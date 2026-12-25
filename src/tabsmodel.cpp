#include "tabsmodel.h"

#include "storage.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlEngine>
#include <QSet>
#include <algorithm>

namespace {

constexpr int settle_retry_ms = 100;

}

QByteArray serialize_session(const Session& session)
{
    const QJsonObject root { { "version", 1 }, { "tabs", QJsonArray::fromStringList(session.paths) },
        { "current", session.current } };
    return QJsonDocument(root).toJson();
}

Session parse_session(const QByteArray& bytes)
{
    const QJsonObject root = QJsonDocument::fromJson(bytes).object();
    Session session;
    for (const auto& value : root.value("tabs").toArray())
        if (value.isString() && !value.toString().isEmpty())
            session.paths.append(value.toString());
    session.current = std::clamp(root.value("current").toInt(0), 0, std::max(0, int(session.paths.size()) - 1));
    return session;
}

Session load_session(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return parse_session(file.readAll());
}

QString default_session_path()
{
    return QFileInfo(default_recent_path()).absolutePath() + "/session.json";
}

QString document_key(const QString& path_or_url)
{
    const QString local = local_path_from(path_or_url);
    const QString canonical = QFileInfo(local).canonicalFilePath();
    const QString resolved = canonical.isEmpty() ? local : canonical;
    return is_pdf_path(resolved) ? sidecar_path_for(resolved) : resolved;
}

int wrapped_index(int index, int count)
{
    if (count <= 0)
        return 0;
    return ((index % count) + count) % count;
}

TabPicker::TabPicker(std::function<void()> request, SaveRequest save_request, QObject* parent)
    : FilePicker(parent)
    , m_request(std::move(request))
    , m_save_request(std::move(save_request))
{
}

void TabPicker::open_document()
{
    m_request();
}

void TabPicker::save_notebook(const QString& folder, const QString& file_name)
{
    m_save_request(this, folder, file_name);
}

void LaterDeleter::operator()(QObject* object) const
{
    if (object)
        object->deleteLater();
}

TabsModel::TabsModel(FilePicker* picker, BackendPaths paths, QString session_path, QObject* parent)
    : QAbstractListModel(parent)
    , m_picker(picker)
    , m_paths(std::move(paths))
    , m_session_path(std::move(session_path))
    , m_held_saves(QFileInfo(m_paths.recent_file).absolutePath() + "/held-saves")
{
    m_settle_timer.setSingleShot(true);
    m_settle_timer.setInterval(settle_retry_ms);
    connect(&m_settle_timer, &QTimer::timeout, this, &TabsModel::settle_saves_inplace);
    m_save_timer.setSingleShot(true);
    m_save_timer.setInterval(400);
    connect(&m_save_timer, &QTimer::timeout, this, &TabsModel::saveSession);
    append_tab_inplace();
    if (!m_picker)
        return;
    connect(m_picker, &FilePicker::openSelected, this, &TabsModel::picker_selected_inplace);
    connect(m_picker, &FilePicker::saveSelected, this, [this](const QUrl& url) {
        if (m_save_requester)
            emit m_save_requester->saveSelected(url);
    });
    connect(m_picker, &FilePicker::failed, this, [this](const QString& message) { current()->report(message); });
}

TabsModel::~TabsModel()
{
    m_save_timer.stop();
    saveSession();
    flushAll();
    for (const Tab& tab : m_tabs)
        tab.backend->disconnect(this);
    m_tabs.clear();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

int TabsModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : count();
}

QVariant TabsModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= count())
        return {};
    Backend* backend = m_tabs[std::size_t(index.row())].backend.get();
    switch (role) {
    case BackendRole:
        return QVariant::fromValue(backend);
    case TitleRole:
    case Qt::DisplayRole:
        return backend->has_document() ? backend->title() : tr("New tab");
    case PathRole:
        return backend->document_path();
    case HasDocumentRole:
        return backend->has_document();
    default:
        return {};
    }
}

QHash<int, QByteArray> TabsModel::roleNames() const
{
    return { { BackendRole, "backend" }, { TitleRole, "title" }, { PathRole, "path" },
        { HasDocumentRole, "hasDocument" } };
}

int TabsModel::count() const
{
    return int(m_tabs.size());
}

int TabsModel::current_index() const
{
    return m_current;
}

Backend* TabsModel::current() const
{
    return m_tabs[std::size_t(m_current)].backend.get();
}

Backend* TabsModel::backendAt(int index) const
{
    if (index < 0 || index >= count())
        return nullptr;
    return m_tabs[std::size_t(index)].backend.get();
}

Session TabsModel::session() const
{
    Session result;
    for (int i = 0; i < count(); ++i) {
        const Backend* backend = m_tabs[std::size_t(i)].backend.get();
        if (!backend->has_document())
            continue;
        if (i <= m_current)
            result.current = int(result.paths.size());
        result.paths.append(backend->document_path());
    }
    return result;
}

bool TabsModel::saveSession() const
{
    if (m_session_path.isEmpty() || m_restoring || m_session_held)
        return true;
    return !write_file_atomically(m_session_path, serialize_session(session())).has_value();
}

void TabsModel::schedule_save_inplace()
{
    if (!m_restoring)
        m_save_timer.start();
}

void TabsModel::restore_inplace()
{
    const Session saved = load_session(m_session_path);
    m_session_held = false;
    const SettledSaves recovered = m_held_saves.recover_inplace();
    if (!recovered.conflict_copies.isEmpty())
        current()->report(kept_versions_message(recovered.conflict_copies));
    m_restoring = true;
    for (const QString& path : saved.paths)
        if (QFileInfo::exists(path))
            open(path);
    m_restoring = false;
    if (!saved.paths.isEmpty())
        activate(indexOfPath(saved.paths[saved.current]));
}

void TabsModel::set_sync_folder_inplace(SyncFolder* sync_folder)
{
    if (m_sync)
        m_sync->disconnect(this);
    m_sync = sync_folder;
    for (const Tab& tab : m_tabs)
        attach_sync_inplace(tab.backend.get());
    if (!m_sync)
        return;
    const auto report = [this](const QString& message) { current()->report(message); };
    connect(m_sync, &SyncFolder::failed, this, report);
    connect(m_sync, &SyncFolder::conflictsKept, this, report);
    connect(m_sync, &SyncFolder::aboutToIntegrate, this, &TabsModel::hold_saves_inplace);
    connect(m_sync, &SyncFolder::integrationFinished, this, &TabsModel::integration_finished_inplace);
}

void TabsModel::hold_saves_inplace()
{
    m_integrating = true;
    m_settle_timer.stop();
    flushAll();
    m_held_saves.begin_inplace(m_sync->folder());
    for (const Tab& tab : m_tabs) {
        const Document& document = tab.backend->store()->document();
        m_held_saves.watch_inplace(document.sidecar_path);
        m_held_saves.watch_inplace(document.pdf_path);
    }
}

void TabsModel::integration_finished_inplace()
{
    m_integrating = false;
    settle_saves_inplace();
}

void TabsModel::settle_saves_inplace()
{
    if (m_integrating || !m_held_saves.holding())
        return;
    const bool editing = std::any_of(m_tabs.begin(), m_tabs.end(),
        [](const Tab& tab) { return tab.backend->store()->being_edited(); });
    if (editing) {
        m_settle_timer.start();
        return;
    }
    flushAll();
    const SettledSaves settled = m_held_saves.finish_inplace();
    reload_inplace(settled.changed);
    if (!settled.conflict_copies.isEmpty())
        current()->report(kept_versions_message(settled.conflict_copies));
    if (!settled.errors.isEmpty())
        current()->report(settled.errors.first());
    if (m_sync && !settled.written.isEmpty())
        m_sync->noteSaved();
}

void TabsModel::reload_inplace(const QStringList& paths)
{
    QSet<QString> changed;
    for (const QString& path : paths)
        changed.insert(document_key(path));
    for (const Tab& tab : m_tabs)
        if (tab.backend->has_document() && changed.contains(document_key(tab.backend->document_path())))
            tab.backend->reload_inplace();
}

void TabsModel::hold_session_inplace()
{
    m_session_held = true;
}

void TabsModel::attach_sync_inplace(Backend* backend)
{
    backend->set_sync_folder_inplace(m_sync);
    if (m_sync)
        connect(backend->store(), &DocumentStore::saved, m_sync, &SyncFolder::noteSaved, Qt::UniqueConnection);
}

void TabsModel::flushAll()
{
    for (const Tab& tab : m_tabs)
        tab.backend->store()->flush();
}

int TabsModel::index_of(const Backend* backend) const
{
    const auto found = std::find_if(m_tabs.begin(), m_tabs.end(),
        [backend](const Tab& tab) { return tab.backend.get() == backend; });
    return found == m_tabs.end() ? -1 : int(found - m_tabs.begin());
}

int TabsModel::index_of_key(const QString& key, const Backend* except) const
{
    for (int i = 0; i < count(); ++i) {
        const Backend* backend = m_tabs[std::size_t(i)].backend.get();
        if (backend != except && backend->has_document() && document_key(backend->document_path()) == key)
            return i;
    }
    return -1;
}

int TabsModel::indexOfPath(const QString& path_or_url) const
{
    return index_of_key(document_key(path_or_url), nullptr);
}

void TabsModel::append_tab_inplace()
{
    beginInsertRows({}, count(), count());
    Tab tab;
    tab.picker.reset(new TabPicker([this] { picker_requested_inplace(); },
        [this](TabPicker* requester, const QString& folder, const QString& file_name) {
            save_requested_inplace(requester, folder, file_name);
        }));
    tab.backend.reset(new Backend(tab.picker.get(), m_paths));
    Backend* backend = tab.backend.get();
    QQmlEngine::setObjectOwnership(backend, QQmlEngine::CppOwnership);
    connect(backend, &Backend::documentChanged, this, [this, backend] { document_changed_inplace(backend); });
    backend->set_held_saves_inplace(&m_held_saves);
    attach_sync_inplace(backend);
    m_tabs.push_back(std::move(tab));
    endInsertRows();
    emit countChanged();
}

void TabsModel::remove_tab_inplace(int index)
{
    Backend* removed = m_tabs[std::size_t(index)].backend.get();
    removed->store()->flush();
    removed->disconnect(this);
    beginRemoveRows({}, index, index);
    Tab closing = std::move(m_tabs[std::size_t(index)]);
    m_tabs.erase(m_tabs.begin() + index);
    if (index < m_current || m_current >= count())
        m_current = std::max(0, m_current - 1);
    endRemoveRows();
    closing = {};
    emit countChanged();
    emit currentChanged();
    schedule_save_inplace();
}

int TabsModel::newTab()
{
    append_tab_inplace();
    activate(count() - 1);
    return count() - 1;
}

void TabsModel::closeTab(int index)
{
    if (index < 0 || index >= count())
        return;
    if (count() == 1) {
        current()->closeDocument();
        return;
    }
    remove_tab_inplace(index);
}

void TabsModel::closeCurrent()
{
    closeTab(m_current);
}

void TabsModel::activate(int index)
{
    if (index < 0 || index >= count() || index == m_current)
        return;
    m_current = index;
    emit currentChanged();
    schedule_save_inplace();
}

void TabsModel::next()
{
    activate(wrapped_index(m_current + 1, count()));
}

void TabsModel::previous()
{
    activate(wrapped_index(m_current - 1, count()));
}

void TabsModel::moveTab(int from, int to)
{
    if (from < 0 || to < 0 || from >= count() || to >= count() || from == to)
        return;
    const Backend* active = current();
    beginMoveRows({}, from, from, {}, to > from ? to + 1 : to);
    if (to > from)
        std::rotate(m_tabs.begin() + from, m_tabs.begin() + from + 1, m_tabs.begin() + to + 1);
    else
        std::rotate(m_tabs.begin() + to, m_tabs.begin() + from, m_tabs.begin() + from + 1);
    m_current = index_of(active);
    endMoveRows();
    emit currentChanged();
    schedule_save_inplace();
}

bool TabsModel::open(const QString& path_or_url)
{
    const int existing = indexOfPath(path_or_url);
    if (existing >= 0) {
        activate(existing);
        return true;
    }
    const int previous = m_current;
    const bool reuse = !current()->has_document();
    const int target = reuse ? m_current : count();
    if (!reuse)
        append_tab_inplace();
    Backend* backend = m_tabs[std::size_t(target)].backend.get();
    if (backend->open(path_or_url)) {
        activate(target);
        return true;
    }
    if (reuse)
        return false;
    const QString message = backend->status_message();
    remove_tab_inplace(target);
    m_tabs[std::size_t(previous)].backend->report(message);
    return false;
}

void TabsModel::document_changed_inplace(Backend* backend)
{
    const int index = index_of(backend);
    emit dataChanged(this->index(index), this->index(index));
    schedule_save_inplace();
    if (!backend->has_document())
        return;
    const int duplicate = index_of_key(document_key(backend->document_path()), backend);
    if (duplicate < 0)
        return;
    const bool was_current = index == m_current;
    backend->closeDocument();
    remove_tab_inplace(index);
    if (was_current)
        activate(duplicate > index ? duplicate - 1 : duplicate);
}

void TabsModel::picker_requested_inplace()
{
    if (!m_picker) {
        current()->report(tr("No file picker is available."));
        return;
    }
    m_picker->open_document();
}

void TabsModel::save_requested_inplace(TabPicker* requester, const QString& folder, const QString& file_name)
{
    if (!m_picker) {
        current()->report(tr("No file picker is available."));
        return;
    }
    m_save_requester = requester;
    m_picker->save_notebook(folder, file_name);
}

void TabsModel::picker_selected_inplace(const QUrl& url)
{
    open(url.toString());
}
