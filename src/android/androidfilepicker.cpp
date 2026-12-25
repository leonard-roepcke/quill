#include "androidfilepicker.h"

#include "../storage.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QUrl>

AndroidFilePicker::AndroidFilePicker(FileBrowser* browser, QObject* parent)
    : FilePicker(parent)
    , m_browser(browser)
{
    connect(m_browser, &FileBrowser::documentChosen, this,
        [this](const QString& path) { emit openSelected(QUrl::fromLocalFile(path)); });
    connect(m_browser, &FileBrowser::saveChosen, this,
        [this](const QString& path) { emit saveSelected(QUrl::fromLocalFile(path)); });
}

void AndroidFilePicker::open_document()
{
    m_browser->open_document_inplace();
}

void AndroidFilePicker::save_notebook(const QString& folder, const QString& file_name)
{
    m_browser->save_notebook_inplace(folder, file_name);
}

BrowserPlaces android_places()
{
    const QString root = QStringLiteral("/storage/emulated/0");
    const auto name = [](const char* text) { return QCoreApplication::translate("FileBrowser", text); };
    return { root, QFileInfo(default_recent_path()).path() + "/browser.json",
        { { QStringLiteral("Quill"), default_notebook_directory() }, { name("Documents"), root + "/Documents" },
            { name("Download"), root + "/Download" }, { name("Internal storage"), root } } };
}
