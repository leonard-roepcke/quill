#include "incomingfiles.h"

#include "storage.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace {

constexpr int inspected_bytes = 1024;
constexpr int longest_stem = 80;

bool is_forbidden(QChar character)
{
    return character.category() == QChar::Other_Control || QStringView(u":*?\"<>|").contains(character);
}

QString without_leading_dots(const QString& name)
{
    qsizetype start = 0;
    while (start < name.size() && (name[start] == '.' || name[start].isSpace()))
        ++start;
    return name.mid(start);
}

QString shortened(const QString& name)
{
    const qsizetype dot = name.lastIndexOf('.');
    const QString extension = dot > 0 && name.size() - dot <= 10 ? name.mid(dot) : QString();
    const QString stem = name.chopped(extension.size());
    return stem.size() > longest_stem ? stem.left(longest_stem).trimmed() + extension : name;
}

QString extension_of_content(const QByteArray& content_start)
{
    if (content_start.contains("%PDF-"))
        return ".pdf";
    return content_start.trimmed().startsWith('{') ? ".quill" : QString();
}

QByteArray start_of(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.read(inspected_bytes) : QByteArray();
}

}

QString safe_file_name(const QString& name)
{
    QString last = name.mid(std::max(name.lastIndexOf('/'), name.lastIndexOf('\\')) + 1);
    for (QChar& character : last)
        if (is_forbidden(character))
            character = '_';
    return shortened(without_leading_dots(last).trimmed());
}

QString incoming_file_name(const QString& display_name, const QByteArray& content_start)
{
    const QString extension = extension_of_content(content_start);
    if (extension.isEmpty())
        return {};
    const QString safe = safe_file_name(display_name);
    if (safe.isEmpty() || safe.compare(extension, Qt::CaseInsensitive) == 0)
        return QCoreApplication::translate("IncomingFiles", "Document") + extension;
    return safe.endsWith(extension, Qt::CaseInsensitive) ? safe : safe + extension;
}

ImportResult adopt_incoming_file(const QString& temporary_path, const QString& display_name, const QString& folder)
{
    const QString name = incoming_file_name(display_name, start_of(temporary_path));
    if (name.isEmpty())
        return { {}, QCoreApplication::translate("IncomingFiles", "%1 is neither a PDF nor a notebook").arg(display_name) };
    return import_file_as(temporary_path, name, folder);
}
