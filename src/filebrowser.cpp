#include "filebrowser.h"

#include "incomingfiles.h"
#include "storage.h"
#include <QCollator>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <algorithm>

namespace {

const QString notebook_suffix = QStringLiteral(".quill");

QStringList suffixes_for(int mode)
{
    if (mode == FileBrowser::ChooseImage)
        return { ".png", ".jpg", ".jpeg", ".webp", ".gif", ".bmp" };
    if (mode == FileBrowser::SaveNotebook)
        return { notebook_suffix };
    return { ".pdf", notebook_suffix };
}

bool has_suffix(const QString& name, const QStringList& suffixes)
{
    return std::any_of(suffixes.begin(), suffixes.end(),
        [&name](const QString& suffix) { return name.endsWith(suffix, Qt::CaseInsensitive); });
}

bool is_shown(const QFileInfo& info, const QStringList& suffixes)
{
    if (info.isDir())
        return true;
    if (!has_suffix(info.fileName(), suffixes))
        return false;
    const QString pdf = pdf_path_for_sidecar(info.filePath());
    return pdf.isEmpty() || !suffixes.contains(".pdf") || !QFileInfo::exists(pdf);
}

QString detail_of(const BrowserEntry& entry)
{
    if (entry.is_folder)
        return {};
    const QLocale locale;
    return locale.formattedDataSize(entry.size, 1, QLocale::DataSizeTraditionalFormat) + " · "
        + locale.toString(entry.modified, QLocale::ShortFormat);
}

QString clean(const QString& path)
{
    const QString canonical = QFileInfo(path).canonicalFilePath();
    return canonical.isEmpty() ? QDir::cleanPath(path) : canonical;
}

}

std::vector<BrowserEntry> browser_entries(const QString& folder, const QStringList& suffixes)
{
    std::vector<BrowserEntry> entries;
    for (const QFileInfo& info : QDir(folder).entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot, QDir::NoSort))
        if (is_shown(info, suffixes))
            entries.push_back({ info.fileName(), info.filePath(), info.isDir(), info.size(), info.lastModified() });
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(entries.begin(), entries.end(), [&collator](const BrowserEntry& first, const BrowserEntry& second) {
        if (first.is_folder != second.is_folder)
            return first.is_folder;
        const int order = collator.compare(first.name, second.name);
        return order != 0 ? order < 0 : first.name < second.name;
    });
    return entries;
}

bool is_within_root(const QString& path, const QString& root)
{
    const QString cleaned = clean(path);
    const QString cleaned_root = clean(root);
    return cleaned == cleaned_root || cleaned.startsWith(cleaned_root.endsWith('/') ? cleaned_root : cleaned_root + "/");
}

QString nearest_folder(const QString& folder, const QString& root)
{
    QString candidate = QDir::cleanPath(folder);
    while (is_within_root(candidate, root) && candidate != QDir::cleanPath(root)) {
        if (QFileInfo(candidate).isDir())
            return candidate;
        candidate = QFileInfo(candidate).path();
    }
    return root;
}

QString notebook_name(const QString& typed)
{
    const QString name = safe_file_name(typed);
    const bool complete = name.endsWith(notebook_suffix, Qt::CaseInsensitive);
    const QString stem = (complete ? name.chopped(notebook_suffix.size()) : name).trimmed();
    return stem.isEmpty() ? QString() : stem + notebook_suffix;
}

FileBrowser::FileBrowser(BrowserPlaces places, QObject* parent)
    : QAbstractListModel(parent)
    , m_places(std::move(places))
    , m_folder(m_places.root)
{
}

int FileBrowser::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : count();
}

QVariant FileBrowser::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= count())
        return {};
    const BrowserEntry& entry = m_entries[std::size_t(index.row())];
    switch (role) {
    case NameRole:
    case Qt::DisplayRole:
        return entry.name;
    case PathRole:
        return entry.path;
    case IsFolderRole:
        return entry.is_folder;
    case DetailRole:
        return detail_of(entry);
    default:
        return {};
    }
}

QHash<int, QByteArray> FileBrowser::roleNames() const
{
    return { { NameRole, "name" }, { PathRole, "path" }, { IsFolderRole, "isFolder" }, { DetailRole, "detail" } };
}

int FileBrowser::mode() const
{
    return m_mode;
}

bool FileBrowser::active() const
{
    return m_active;
}

bool FileBrowser::saving() const
{
    return m_mode == SaveNotebook;
}

QString FileBrowser::folder() const
{
    return m_folder;
}

QString FileBrowser::folder_name() const
{
    return m_folder == m_places.root ? tr("Internal storage") : QFileInfo(m_folder).fileName();
}

bool FileBrowser::can_go_up() const
{
    return m_folder != m_places.root;
}

int FileBrowser::count() const
{
    return int(m_entries.size());
}

QVariantList FileBrowser::shortcuts() const
{
    QVariantList result;
    QStringList seen;
    std::vector<BrowserShortcut> places = m_places.shortcuts;
    places.push_back({ tr("Last used"), last_folder() });
    for (const BrowserShortcut& place : places) {
        if (seen.contains(place.path) || !QFileInfo(place.path).isDir())
            continue;
        seen.append(place.path);
        result.append(QVariantMap { { "name", place.name }, { "path", place.path } });
    }
    return result;
}

QString FileBrowser::file_name() const
{
    return m_file_name;
}

bool FileBrowser::overwriting() const
{
    return m_overwriting;
}

QString FileBrowser::error() const
{
    return m_error;
}

void FileBrowser::open_document_inplace()
{
    start_inplace(OpenDocument, last_folder());
}

void FileBrowser::save_notebook_inplace(const QString& folder, const QString& file_name)
{
    QDir().mkpath(folder);
    setFileName(file_name);
    start_inplace(SaveNotebook, folder);
}

void FileBrowser::chooseImage()
{
    start_inplace(ChooseImage, last_folder());
}

void FileBrowser::start_inplace(Mode mode, const QString& folder)
{
    m_mode = mode;
    m_active = true;
    set_overwriting_inplace(false);
    enter(nearest_folder(folder, m_places.root));
    emit activeChanged();
}

void FileBrowser::enter(const QString& folder)
{
    if (!is_within_root(folder, m_places.root) || !QFileInfo(folder).isDir()) {
        set_error_inplace(tr("This folder cannot be opened"));
        return;
    }
    m_folder = QDir::cleanPath(folder);
    set_error_inplace({});
    refresh();
}

void FileBrowser::goUp()
{
    if (can_go_up())
        enter(QFileInfo(m_folder).path());
}

void FileBrowser::refresh()
{
    beginResetModel();
    m_entries = browser_entries(m_folder, suffixes_for(m_mode));
    endResetModel();
    emit folderChanged();
}

void FileBrowser::choose(int row)
{
    if (row < 0 || row >= count())
        return;
    const BrowserEntry entry = m_entries[std::size_t(row)];
    if (entry.is_folder)
        enter(entry.path);
    else if (saving())
        setFileName(entry.name);
    else
        finish_inplace(entry.path);
}

bool FileBrowser::createFolder(const QString& name)
{
    const QString safe = safe_file_name(name);
    if (safe.isEmpty()) {
        set_error_inplace(tr("Enter a folder name"));
        return false;
    }
    const QString path = QDir(m_folder).filePath(safe);
    if (QFileInfo::exists(path) || !QDir().mkdir(path)) {
        set_error_inplace(tr("Cannot create %1").arg(safe));
        return false;
    }
    enter(path);
    return true;
}

void FileBrowser::setFileName(const QString& name)
{
    if (name == m_file_name)
        return;
    m_file_name = name;
    set_overwriting_inplace(false);
    emit fileNameChanged();
}

QString FileBrowser::target_path() const
{
    const QString name = notebook_name(m_file_name);
    return name.isEmpty() ? QString() : QDir(m_folder).filePath(name);
}

void FileBrowser::save()
{
    const QString path = target_path();
    if (path.isEmpty()) {
        set_error_inplace(tr("Enter a file name"));
        return;
    }
    if (QFileInfo(path).isDir()) {
        set_error_inplace(tr("Cannot create %1").arg(QFileInfo(path).fileName()));
        return;
    }
    if (QFileInfo::exists(path)) {
        set_overwriting_inplace(true);
        return;
    }
    finish_inplace(path);
}

void FileBrowser::confirmOverwrite()
{
    if (m_overwriting)
        finish_inplace(target_path());
}

void FileBrowser::declineOverwrite()
{
    set_overwriting_inplace(false);
}

void FileBrowser::cancel()
{
    if (!m_active)
        return;
    m_active = false;
    set_overwriting_inplace(false);
    emit activeChanged();
}

void FileBrowser::finish_inplace(const QString& path)
{
    write_file_atomically(m_places.state_file, QJsonDocument(QJsonObject { { "folder", m_folder } }).toJson());
    const Mode mode = m_mode;
    cancel();
    if (mode == OpenDocument)
        emit documentChosen(path);
    if (mode == SaveNotebook)
        emit saveChosen(path);
    if (mode == ChooseImage)
        emit imageChosen(path);
}

void FileBrowser::set_error_inplace(const QString& error)
{
    if (error == m_error)
        return;
    m_error = error;
    emit errorChanged();
}

void FileBrowser::set_overwriting_inplace(bool overwriting)
{
    if (overwriting == m_overwriting)
        return;
    m_overwriting = overwriting;
    emit overwritingChanged();
}

QString FileBrowser::last_folder() const
{
    QFile file(m_places.state_file);
    if (!file.open(QIODevice::ReadOnly))
        return m_places.shortcuts.empty() ? m_places.root : m_places.shortcuts.front().path;
    return QJsonDocument::fromJson(file.readAll()).object().value("folder").toString();
}
