#include "androidservices.h"

#include "../incomingfiles.h"
#include <QFile>
#include <QGuiApplication>
#include <QJniEnvironment>
#include <QJniObject>
#include <chrono>
#include <utility>

Q_DECLARE_JNI_CLASS(IncomingDocuments, "io/github/leonardroepcke/quill/IncomingDocuments")

namespace {

using namespace std::chrono_literals;

constexpr auto refresh_interval = 2min;

class IncomingSignals : public QObject {
    Q_OBJECT
signals:
    void received(const IncomingDocument& document);
};

IncomingSignals& incoming_signals()
{
    static IncomingSignals instance;
    return instance;
}

}

static void received(JNIEnv*, jclass, jstring path, jstring display_name, jboolean temporary)
{
    const IncomingDocument document { QJniObject(path).toString(), QJniObject(display_name).toString(), temporary != 0 };
    QMetaObject::invokeMethod(
        qApp, [document] { emit incoming_signals().received(document); }, Qt::QueuedConnection);
}
Q_DECLARE_JNI_NATIVE_METHOD(received)

namespace {

void listen_for_documents()
{
    using Incoming = QtJniTypes::IncomingDocuments;
    if (Incoming::registerNativeMethods({ Q_JNI_NATIVE_METHOD(received) }))
        Incoming::callStaticMethod<void>("listen");
}

}

AndroidServices::AndroidServices(TabsModel* tabs, SyncFolder* sync_folder, StorageAccess* storage, QObject* parent)
    : QObject(parent)
    , m_tabs(tabs)
    , m_sync(sync_folder)
    , m_storage(storage)
{
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, &AndroidServices::state_changed_inplace);
    connect(m_storage, &StorageAccess::grantedChanged, this, &AndroidServices::open_waiting_inplace);
    connect(&incoming_signals(), &IncomingSignals::received, this, &AndroidServices::receive_inplace);
    listen_for_documents();
}

void AndroidServices::state_changed_inplace(Qt::ApplicationState state)
{
    if (state == Qt::ApplicationActive)
        return_inplace();
    else
        leave_inplace();
}

void AndroidServices::leave_inplace()
{
    m_tabs->flushAll();
    m_tabs->saveSession();
    if (m_sync->state() == SyncFolder::Pending)
        m_sync->syncQuietly();
}

void AndroidServices::return_inplace()
{
    m_storage->refresh();
    if (!m_storage->granted() || !m_next_refresh.hasExpired())
        return;
    m_next_refresh = QDeadlineTimer(refresh_interval);
    m_sync->syncQuietly();
}

void AndroidServices::receive_inplace(const IncomingDocument& document)
{
    m_waiting.push_back(document);
    open_waiting_inplace();
}

void AndroidServices::open_waiting_inplace()
{
    if (!m_storage->granted())
        return;
    for (const IncomingDocument& document : std::exchange(m_waiting, {}))
        open_inplace(document);
}

void AndroidServices::open_inplace(const IncomingDocument& document)
{
    if (document.path.isEmpty()) {
        m_tabs->current()->report(tr("Cannot open %1").arg(document.display_name));
        return;
    }
    if (!document.temporary) {
        m_tabs->open(document.path);
        return;
    }
    const ImportResult adopted = adopt_incoming_file(document.path, document.display_name, m_sync->folder());
    QFile::remove(document.path);
    if (adopted.error.isEmpty())
        m_tabs->open(adopted.path);
    else
        m_tabs->current()->report(adopted.error);
}

#include "androidservices.moc"
