#pragma once

#include <QObject>
#include <QUrl>

class FilePicker : public QObject {
    Q_OBJECT

public:
    explicit FilePicker(QObject* parent = nullptr)
        : QObject(parent)
    {
    }
    ~FilePicker() override = default;

    virtual void open_document() = 0;
    virtual void save_notebook(const QString& folder, const QString& file_name) = 0;

signals:
    void openSelected(const QUrl& url);
    void saveSelected(const QUrl& url);
    void failed(const QString& message);
};
