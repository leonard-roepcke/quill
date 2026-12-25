#pragma once

#include "documentstore.h"
#include "filepicker.h"
#include "syncfolder.h"
#include <QFutureWatcher>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <optional>

struct BackendPaths {
    QString recent_file;
    QString notebook_directory;
};

BackendPaths default_backend_paths();
QString local_path_from(const QString& path_or_url);
QString notebook_file_path(const QString& path_or_url);
QString document_title(const Document& document);

class HeldSaves;

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(DocumentStore* store READ store CONSTANT)
    Q_PROPERTY(bool hasDocument READ has_document NOTIFY documentChanged)
    Q_PROPERTY(QString title READ title NOTIFY documentChanged)
    Q_PROPERTY(QString documentPath READ document_path NOTIFY documentChanged)
    Q_PROPERTY(QStringList recentFiles READ recent_files NOTIFY recentFilesChanged)
    Q_PROPERTY(QString statusMessage READ status_message NOTIFY statusMessageChanged)
    Q_PROPERTY(bool exporting READ exporting NOTIFY exportingChanged)

public:
    explicit Backend(FilePicker* picker, BackendPaths paths = default_backend_paths(), QObject* parent = nullptr);
    ~Backend() override;

    DocumentStore* store();
    bool has_document() const;
    QString title() const;
    QString document_path() const;
    QStringList recent_files() const;
    QString status_message() const;
    bool exporting() const;
    void set_sync_folder_inplace(SyncFolder* sync_folder);
    void set_held_saves_inplace(HeldSaves* held_saves);
    bool reload_inplace();

    Q_INVOKABLE bool open(const QString& path_or_url);
    Q_INVOKABLE bool newNotebook(int page_template);
    Q_INVOKABLE bool createNotebook(const QString& path_or_url, int page_template);
    Q_INVOKABLE void openPicker();
    Q_INVOKABLE void exportPdf();
    Q_INVOKABLE void closeDocument();
    Q_INVOKABLE void forgetRecent(const QString& path);
    Q_INVOKABLE void report(const QString& message);

signals:
    void documentChanged();
    void recentFilesChanged();
    void statusMessageChanged();
    void exportingChanged();
    void exported(const QString& path);
    void exportFailed(const QString& message);

private:
    void remember_inplace(const QString& path);
    void finish_export_inplace();
    QString notebook_directory() const;
    std::optional<Document> loaded_document(const QString& path) const;
    std::optional<QString> save_now(const Document& document) const;
    std::optional<QString> imported_path(const QString& path);

    FilePicker* m_picker;
    SyncFolder* m_sync = nullptr;
    HeldSaves* m_held_saves = nullptr;
    BackendPaths m_paths;
    DocumentStore m_store;
    bool m_has_document = false;
    int m_pending_template = 0;
    QString m_document_path;
    QStringList m_recent;
    QString m_status;
    QTimer m_status_clear;
    QFutureWatcher<std::optional<QString>> m_export_watcher;
    QString m_export_path;
};
