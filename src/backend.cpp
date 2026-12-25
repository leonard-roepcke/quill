#include "backend.h"

#include "exporter.h"
#include "heldsaves.h"
#include "storage.h"
#include "systemfiles.h"
#include <QDateTime>
#include <QFileInfo>
#include <QUrl>
#include <QtConcurrent>

BackendPaths default_backend_paths()
{
    return { default_recent_path(), default_notebook_directory() };
}

QString local_path_from(const QString& path_or_url)
{
    const QUrl url(path_or_url);
    if (url.isLocalFile())
        return QFileInfo(url.toLocalFile()).absoluteFilePath();
    return QFileInfo(path_or_url).absoluteFilePath();
}

QString notebook_file_path(const QString& path_or_url)
{
    const QString local = local_path_from(path_or_url);
    return local.endsWith(".quill", Qt::CaseInsensitive) ? local : local + ".quill";
}

QString document_title(const Document& document)
{
    const QString path = document.pdf_path.isEmpty() ? document.sidecar_path : document.pdf_path;
    const QFileInfo info(path);
    return document.pdf_path.isEmpty() ? info.completeBaseName() : info.fileName();
}

Backend::Backend(FilePicker* picker, BackendPaths paths, QObject* parent)
    : QObject(parent)
    , m_picker(picker)
    , m_paths(std::move(paths))
    , m_recent(load_recent(m_paths.recent_file))
{
    m_status_clear.setSingleShot(true);
    m_status_clear.setInterval(4000);
    connect(&m_status_clear, &QTimer::timeout, this, [this] { report({}); });
    connect(&m_store, &DocumentStore::saveFailed, this, &Backend::report);
    connect(&m_export_watcher, &QFutureWatcher<std::optional<QString>>::finished, this,
        &Backend::finish_export_inplace);
    if (!m_picker)
        return;
    connect(m_picker, &FilePicker::openSelected, this, [this](const QUrl& url) { open(url.toString()); });
    connect(m_picker, &FilePicker::saveSelected, this,
        [this](const QUrl& url) { createNotebook(url.toString(), m_pending_template); });
    connect(m_picker, &FilePicker::failed, this, &Backend::report);
}

Backend::~Backend()
{
    m_export_watcher.waitForFinished();
    m_store.flush();
}

DocumentStore* Backend::store()
{
    return &m_store;
}

bool Backend::has_document() const
{
    return m_has_document;
}

QString Backend::title() const
{
    return m_has_document ? document_title(m_store.document()) : QStringLiteral("Quill");
}

QString Backend::document_path() const
{
    return m_document_path;
}

QStringList Backend::recent_files() const
{
    return m_recent;
}

QString Backend::status_message() const
{
    return m_status;
}

bool Backend::exporting() const
{
    return m_export_watcher.isRunning();
}

void Backend::report(const QString& message)
{
    if (!message.isEmpty())
        m_status_clear.start();
    if (message == m_status)
        return;
    m_status = message;
    emit statusMessageChanged();
}

void Backend::remember_inplace(const QString& path)
{
    m_recent = with_recent(m_recent, path);
    if (const auto error = save_recent(m_paths.recent_file, m_recent))
        report(*error);
    emit recentFilesChanged();
}

void Backend::forgetRecent(const QString& path)
{
    m_recent.removeAll(path);
    save_recent(m_paths.recent_file, m_recent);
    emit recentFilesChanged();
}

void Backend::set_sync_folder_inplace(SyncFolder* sync_folder)
{
    m_sync = sync_folder;
}

void Backend::set_held_saves_inplace(HeldSaves* held_saves)
{
    m_held_saves = held_saves;
    m_store.set_save_function_inplace([this](const Document& document) { return save_now(document); });
}

std::optional<QString> Backend::save_now(const Document& document) const
{
    return m_held_saves ? m_held_saves->save_inplace(document) : save_document(document);
}

std::optional<Document> Backend::loaded_document(const QString& path) const
{
    if (!m_held_saves)
        return load_document(path);
    const QString sidecar = is_pdf_path(path) ? sidecar_path_for(path) : path;
    m_held_saves->watch_inplace(sidecar);
    auto pending = m_held_saves->pending_document(sidecar);
    return pending ? std::move(pending) : load_document(path);
}

QString Backend::notebook_directory() const
{
    return m_sync ? m_sync->folder() : m_paths.notebook_directory;
}

std::optional<QString> Backend::imported_path(const QString& path)
{
    if (!m_sync)
        return path;
    const ImportResult result = m_sync->import_pdf(path);
    if (!result.error.isEmpty()) {
        report(result.error);
        return std::nullopt;
    }
    return result.path;
}

bool Backend::open(const QString& path_or_url)
{
    const QString requested = local_path_from(path_or_url);
    if (!QFileInfo::exists(requested)) {
        report(tr("%1 does not exist").arg(requested));
        return false;
    }
    const auto imported = imported_path(requested);
    if (!imported)
        return false;
    const QString path = *imported;
    auto document = loaded_document(path);
    if (!document) {
        report(tr("Cannot open %1").arg(QFileInfo(path).fileName()));
        return false;
    }
    m_store.reset_inplace(std::move(*document));
    m_has_document = true;
    m_document_path = path;
    remember_inplace(path);
    emit documentChanged();
    return true;
}

bool Backend::reload_inplace()
{
    if (!m_has_document || m_store.dirty())
        return false;
    auto document = load_document(m_document_path);
    if (!document)
        return false;
    m_store.reset_inplace(std::move(*document));
    return true;
}

bool Backend::newNotebook(int page_template)
{
    if (!m_picker) {
        report(tr("No file picker is available."));
        return false;
    }
    m_pending_template = page_template;
    const QString stem = tr("Notebook %1").arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HHmm"));
    const QString folder = notebook_directory();
    m_picker->save_notebook(folder, QFileInfo(unique_notebook_path(folder, stem)).fileName());
    return true;
}

bool Backend::createNotebook(const QString& path_or_url, int page_template)
{
    const auto clamped = std::clamp(page_template, 0, static_cast<int>(PageTemplate::Dotted));
    const QString path = notebook_file_path(path_or_url);
    const Document document = new_notebook(path, static_cast<PageTemplate>(clamped));
    if (const auto error = save_now(document)) {
        report(*error);
        return false;
    }
    m_store.reset_inplace(document);
    m_has_document = true;
    m_document_path = path;
    remember_inplace(path);
    emit documentChanged();
    return true;
}

void Backend::openPicker()
{
    if (!m_picker) {
        report(tr("No file picker is available."));
        return;
    }
    m_picker->open_document();
}

void Backend::exportPdf()
{
    if (!m_has_document || exporting())
        return;
    m_store.flush();
    m_export_path = export_path_for(m_store.document());
    const Document snapshot = m_store.document();
    const QString target = m_export_path;
    report(tr("Exporting…"));
    m_export_watcher.setFuture(QtConcurrent::run([snapshot, target] { return export_pdf(snapshot, target); }));
    emit exportingChanged();
}

void Backend::finish_export_inplace()
{
    const auto error = m_export_watcher.result();
    emit exportingChanged();
    if (error) {
        report(tr("Export failed: %1").arg(*error));
        emit exportFailed(*error);
        return;
    }
    announce_written_file(m_export_path);
    report(tr("Exported to %1").arg(QFileInfo(m_export_path).fileName()));
    emit exported(m_export_path);
}

void Backend::closeDocument()
{
    m_store.flush();
    m_has_document = false;
    m_document_path.clear();
    emit documentChanged();
}
