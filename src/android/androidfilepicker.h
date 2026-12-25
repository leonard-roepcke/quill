#pragma once

#include "../filebrowser.h"
#include "../filepicker.h"

class AndroidFilePicker : public FilePicker {
    Q_OBJECT

public:
    explicit AndroidFilePicker(FileBrowser* browser, QObject* parent = nullptr);

    void open_document() override;
    void save_notebook(const QString& folder, const QString& file_name) override;

private:
    FileBrowser* m_browser;
};

BrowserPlaces android_places();
