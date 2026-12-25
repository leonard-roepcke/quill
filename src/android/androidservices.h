#pragma once

#include "../storageaccess.h"
#include "../syncfolder.h"
#include "../tabsmodel.h"
#include <QDeadlineTimer>
#include <QObject>
#include <vector>

struct IncomingDocument {
    QString path;
    QString display_name;
    bool temporary = false;
};

class AndroidServices : public QObject {
    Q_OBJECT

public:
    AndroidServices(TabsModel* tabs, SyncFolder* sync_folder, StorageAccess* storage, QObject* parent = nullptr);

private:
    void state_changed_inplace(Qt::ApplicationState state);
    void leave_inplace();
    void return_inplace();
    void receive_inplace(const IncomingDocument& document);
    void open_waiting_inplace();
    void open_inplace(const IncomingDocument& document);

    TabsModel* m_tabs;
    SyncFolder* m_sync;
    StorageAccess* m_storage;
    QDeadlineTimer m_next_refresh;
    std::vector<IncomingDocument> m_waiting;
};
