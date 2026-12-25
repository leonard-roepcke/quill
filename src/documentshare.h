#pragma once

#include "backend.h"
#include "systemfiles.h"
#include <QObject>
#include <functional>

struct FileSender {
    std::function<bool()> available = can_send_files;
    std::function<bool(const QString&)> send = send_file;
};

class DocumentShare : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)

public:
    explicit DocumentShare(FileSender sender = {}, QObject* parent = nullptr);

    bool available() const;
    Q_INVOKABLE bool share(const QString& path);
    Q_INVOKABLE void exportAndShare(Backend* backend);

private:
    void share_from_inplace(Backend* backend, const QString& path);

    FileSender m_sender;
};
