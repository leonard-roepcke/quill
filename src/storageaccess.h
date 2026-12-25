#pragma once

#include "systemfiles.h"
#include <QObject>
#include <functional>

struct StorageProbe {
    std::function<bool()> granted = storage_granted;
    std::function<void()> request = request_storage;
};

class StorageAccess : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool granted READ granted NOTIFY grantedChanged)

public:
    explicit StorageAccess(StorageProbe probe = {}, QObject* parent = nullptr);

    bool granted() const;
    Q_INVOKABLE void request();
    Q_INVOKABLE void refresh();

signals:
    void grantedChanged();

private:
    StorageProbe m_probe;
    bool m_granted = false;
};
