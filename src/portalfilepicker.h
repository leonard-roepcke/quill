#pragma once

#include <QVariantMap>

#include "filepicker.h"

class QDBusPendingCallWatcher;

class PortalFilePicker : public FilePicker {
    Q_OBJECT

public:
    explicit PortalFilePicker(QObject* parent = nullptr);
    ~PortalFilePicker() override;

    void open_document() override;
    void save_notebook(const QString& folder, const QString& file_name) override;

private slots:
    void handleResponse(uint response, const QVariantMap& results);

private:
    void request_file(const QString& method, const QString& title, QVariantMap options);
    void handle_reply(QDBusPendingCallWatcher* watcher, int generation);
    bool connect_to_request_path(const QString& path);
    void disconnect_request_path();
    void clear_pending();
    void close_pending_request();

    QString m_pending_path;
    bool m_pending = false;
    bool m_pending_save = false;
    int m_pending_generation = 0;
    QDBusPendingCallWatcher* m_pending_watcher = nullptr;
};
