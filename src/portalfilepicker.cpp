#include "portalfilepicker.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QRandomGenerator>
#include <QStandardPaths>

namespace {

struct PortalFilterRule {
    uint type;
    QString pattern;
};

using PortalFilterRules = QList<PortalFilterRule>;

struct PortalFileFilter {
    QString name;
    PortalFilterRules rules;
};

using PortalFileFilters = QList<PortalFileFilter>;

QDBusArgument& operator<<(QDBusArgument& argument, const PortalFilterRule& rule)
{
    argument.beginStructure();
    argument << rule.type << rule.pattern;
    argument.endStructure();
    return argument;
}

const QDBusArgument& operator>>(const QDBusArgument& argument, PortalFilterRule& rule)
{
    argument.beginStructure();
    argument >> rule.type >> rule.pattern;
    argument.endStructure();
    return argument;
}

QDBusArgument& operator<<(QDBusArgument& argument, const PortalFileFilter& filter)
{
    argument.beginStructure();
    argument << filter.name << filter.rules;
    argument.endStructure();
    return argument;
}

const QDBusArgument& operator>>(const QDBusArgument& argument, PortalFileFilter& filter)
{
    argument.beginStructure();
    argument >> filter.name >> filter.rules;
    argument.endStructure();
    return argument;
}

void register_portal_types()
{
    static const bool registered = [] {
        qDBusRegisterMetaType<PortalFilterRule>();
        qDBusRegisterMetaType<PortalFilterRules>();
        qDBusRegisterMetaType<PortalFileFilter>();
        qDBusRegisterMetaType<PortalFileFilters>();
        return true;
    }();
    Q_UNUSED(registered);
}

PortalFileFilter document_filter()
{
    return {
        QCoreApplication::translate("PortalFilePicker", "PDFs and notebooks"),
        {
            { 1, QStringLiteral("application/pdf") },
            { 0, QStringLiteral("*.pdf") },
            { 0, QStringLiteral("*.PDF") },
            { 0, QStringLiteral("*.quill") },
        },
    };
}

PortalFileFilters document_filters()
{
    return {
        document_filter(),
        { QCoreApplication::translate("PortalFilePicker", "All files"), { { 0, QStringLiteral("*") } } },
    };
}

PortalFileFilter notebook_filter()
{
    return {
        QCoreApplication::translate("PortalFilePicker", "Notebooks"),
        { { 0, QStringLiteral("*.quill") } },
    };
}

QString portal_token()
{
    return QStringLiteral("quill_%1").arg(QRandomGenerator::global()->generate());
}

QByteArray portal_path_bytes(const QString& path)
{
    QByteArray bytes = path.toUtf8();
    bytes.append('\0');
    return bytes;
}

QString open_folder()
{
    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QDir(documents).exists() ? documents : QDir::homePath();
}

const QString portal_service = QStringLiteral("org.freedesktop.portal.Desktop");
const QString request_interface = QStringLiteral("org.freedesktop.portal.Request");

}

PortalFilePicker::PortalFilePicker(QObject* parent)
    : FilePicker(parent)
{
    register_portal_types();
}

PortalFilePicker::~PortalFilePicker()
{
    close_pending_request();
}

void PortalFilePicker::open_document()
{
    QVariantMap options;
    options.insert(QStringLiteral("accept_label"), tr("Open"));
    options.insert(QStringLiteral("modal"), true);
    options.insert(QStringLiteral("multiple"), false);
    options.insert(QStringLiteral("current_folder"), portal_path_bytes(open_folder()));
    options.insert(QStringLiteral("filters"), QVariant::fromValue(document_filters()));
    options.insert(QStringLiteral("current_filter"), QVariant::fromValue(document_filter()));
    m_pending_save = false;
    request_file(QStringLiteral("OpenFile"), tr("Open PDF or Notebook"), options);
}

void PortalFilePicker::save_notebook(const QString& folder, const QString& file_name)
{
    QDir().mkpath(folder);
    QVariantMap options;
    options.insert(QStringLiteral("accept_label"), tr("Create"));
    options.insert(QStringLiteral("modal"), true);
    options.insert(QStringLiteral("current_name"), file_name);
    options.insert(QStringLiteral("current_folder"), portal_path_bytes(QDir(folder).exists() ? folder : open_folder()));
    options.insert(QStringLiteral("filters"), QVariant::fromValue(PortalFileFilters { notebook_filter() }));
    options.insert(QStringLiteral("current_filter"), QVariant::fromValue(notebook_filter()));
    m_pending_save = true;
    request_file(QStringLiteral("SaveFile"), tr("Save New Notebook"), options);
}

bool PortalFilePicker::connect_to_request_path(const QString& path)
{
    m_pending_path = path;
    return QDBusConnection::sessionBus().connect(portal_service, m_pending_path, request_interface,
        QStringLiteral("Response"), this, SLOT(handleResponse(uint, QVariantMap)));
}

void PortalFilePicker::disconnect_request_path()
{
    if (m_pending_path.isEmpty())
        return;
    QDBusConnection::sessionBus().disconnect(portal_service, m_pending_path, request_interface,
        QStringLiteral("Response"), this, SLOT(handleResponse(uint, QVariantMap)));
}

void PortalFilePicker::close_pending_request()
{
    if (m_pending_path.isEmpty())
        return;
    QDBusConnection::sessionBus().send(
        QDBusMessage::createMethodCall(portal_service, m_pending_path, request_interface, QStringLiteral("Close")));
}

void PortalFilePicker::request_file(const QString& method, const QString& title, QVariantMap options)
{
    if (m_pending) {
        close_pending_request();
        clear_pending();
    }

    QDBusConnection bus = QDBusConnection::sessionBus();
    QDBusInterface portal(portal_service, QStringLiteral("/org/freedesktop/portal/desktop"),
        QStringLiteral("org.freedesktop.portal.FileChooser"), bus);
    if (!portal.isValid()) {
        emit failed(tr("The XDG desktop portal file chooser is not available."));
        return;
    }

    const QString token = portal_token();
    options.insert(QStringLiteral("handle_token"), token);
    QString sender = bus.baseService().mid(1);
    sender.replace(QLatin1Char('.'), QLatin1Char('_'));
    const QString predicted_path = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);

    m_pending = true;
    if (!connect_to_request_path(predicted_path)) {
        clear_pending();
        emit failed(tr("Could not listen for the portal file picker response."));
        return;
    }

    const int generation = ++m_pending_generation;
    auto* watcher = new QDBusPendingCallWatcher(portal.asyncCall(method, QString(), title, options), this);
    m_pending_watcher = watcher;
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, watcher, generation] { handle_reply(watcher, generation); });
}

void PortalFilePicker::handle_reply(QDBusPendingCallWatcher* watcher, int generation)
{
    QDBusPendingReply<QDBusObjectPath> reply = *watcher;
    watcher->deleteLater();
    if (m_pending_watcher == watcher)
        m_pending_watcher = nullptr;
    if (generation != m_pending_generation || !m_pending)
        return;
    if (reply.isError()) {
        clear_pending();
        emit failed(tr("The portal file picker failed: %1").arg(reply.error().message()));
        return;
    }
    const QString actual_path = reply.value().path();
    if (actual_path == m_pending_path)
        return;
    disconnect_request_path();
    if (connect_to_request_path(actual_path))
        return;
    clear_pending();
    emit failed(tr("Could not listen for the portal file picker response."));
}

void PortalFilePicker::handleResponse(uint response, const QVariantMap& results)
{
    const bool save = m_pending_save;
    clear_pending();
    if (response != 0)
        return;
    const QStringList uris = results.value(QStringLiteral("uris")).toStringList();
    if (uris.isEmpty())
        return;
    if (save)
        emit saveSelected(QUrl(uris.first()));
    else
        emit openSelected(QUrl(uris.first()));
}

void PortalFilePicker::clear_pending()
{
    if (m_pending_watcher) {
        m_pending_watcher->deleteLater();
        m_pending_watcher = nullptr;
    }
    disconnect_request_path();
    m_pending_path.clear();
    m_pending = false;
}
