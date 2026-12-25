#pragma once

#include "backend.h"
#include "filepicker.h"
#include "heldsaves.h"
#include "syncfolder.h"
#include <QAbstractListModel>
#include <QPointer>
#include <QTimer>
#include <functional>
#include <memory>
#include <vector>

struct Session {
    QStringList paths;
    int current = 0;
};

QByteArray serialize_session(const Session& session);
Session parse_session(const QByteArray& bytes);
Session load_session(const QString& path);
QString default_session_path();
QString document_key(const QString& path_or_url);
int wrapped_index(int index, int count);

class TabPicker : public FilePicker {
    Q_OBJECT
public:
    using SaveRequest = std::function<void(TabPicker*, const QString&, const QString&)>;
    TabPicker(std::function<void()> request, SaveRequest save_request, QObject* parent = nullptr);
    void open_document() override;
    void save_notebook(const QString& folder, const QString& file_name) override;

private:
    std::function<void()> m_request;
    SaveRequest m_save_request;
};

struct LaterDeleter {
    void operator()(QObject* object) const;
};

struct Tab {
    std::unique_ptr<TabPicker, LaterDeleter> picker;
    std::unique_ptr<Backend, LaterDeleter> backend;
};

class TabsModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int currentIndex READ current_index WRITE activate NOTIFY currentChanged)
    Q_PROPERTY(Backend* current READ current NOTIFY currentChanged)

public:
    enum Role { BackendRole = Qt::UserRole + 1, TitleRole, PathRole, HasDocumentRole };

    explicit TabsModel(FilePicker* picker, BackendPaths paths = default_backend_paths(),
        QString session_path = default_session_path(), QObject* parent = nullptr);
    ~TabsModel() override;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const;
    int current_index() const;
    Backend* current() const;
    Session session() const;
    void restore_inplace();
    void hold_session_inplace();
    void set_sync_folder_inplace(SyncFolder* sync_folder);

    Q_INVOKABLE int newTab();
    Q_INVOKABLE void closeTab(int index);
    Q_INVOKABLE void closeCurrent();
    Q_INVOKABLE void activate(int index);
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void moveTab(int from, int to);
    Q_INVOKABLE bool open(const QString& path_or_url);
    Q_INVOKABLE int indexOfPath(const QString& path_or_url) const;
    Q_INVOKABLE Backend* backendAt(int index) const;
    Q_INVOKABLE void flushAll();
    Q_INVOKABLE bool saveSession() const;

signals:
    void countChanged();
    void currentChanged();

private:
    int index_of(const Backend* backend) const;
    int index_of_key(const QString& key, const Backend* except) const;
    void append_tab_inplace();
    void hold_saves_inplace();
    void integration_finished_inplace();
    void settle_saves_inplace();
    void reload_inplace(const QStringList& paths);
    void attach_sync_inplace(Backend* backend);
    void remove_tab_inplace(int index);
    void document_changed_inplace(Backend* backend);
    void picker_requested_inplace();
    void picker_selected_inplace(const QUrl& url);
    void save_requested_inplace(TabPicker* requester, const QString& folder, const QString& file_name);
    void schedule_save_inplace();

    QPointer<FilePicker> m_picker;
    QPointer<TabPicker> m_save_requester;
    QPointer<SyncFolder> m_sync;
    BackendPaths m_paths;
    QString m_session_path;
    std::vector<Tab> m_tabs;
    int m_current = 0;
    bool m_restoring = false;
    bool m_session_held = false;
    HeldSaves m_held_saves;
    bool m_integrating = false;
    QTimer m_settle_timer;
    QTimer m_save_timer;
};
