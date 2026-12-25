#include "heldsaves.h"

#include "storage.h"
#include <QCryptographicHash>
#include <QDataStream>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <utility>

namespace {

constexpr quint32 journal_magic = 0x514a4831;

std::optional<QByteArray> read_file(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    return file.readAll();
}

QByteArray digest_of(const QByteArray& bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
}

bool is_free_for(const QString& path, const QByteArray& bytes)
{
    return !QFileInfo::exists(path) || read_file(path) == bytes;
}

QString free_conflict_path(const HeldSave& save, const QByteArray& remote, const QString& date)
{
    int number = 1;
    QString candidate = conflict_path(save.target, date, number);
    while (!is_free_for(candidate, remote))
        candidate = conflict_path(save.target, date, ++number);
    return candidate;
}

std::optional<QString> copy_pdf_beside(const QString& sidecar, const QString& conflict_copy)
{
    const QString pdf = pdf_path_for_sidecar(sidecar);
    const QString copy = pdf_path_for_sidecar(conflict_copy);
    if (pdf.isEmpty() || !QFileInfo::exists(pdf) || QFileInfo::exists(copy) || QFile::copy(pdf, copy))
        return std::nullopt;
    return QObject::tr("Cannot copy %1 into %2").arg(QFileInfo(pdf).fileName(), QFileInfo(pdf).path());
}

SettledSave keep_remote_copy(const HeldSave& save, const QByteArray& remote, const QString& date)
{
    const QString copy = free_conflict_path(save, remote, date);
    if (const auto error = write_file_atomically(copy, remote))
        return { {}, error };
    return { copy, copy_pdf_beside(save.target, copy) };
}

QString normalized(const QString& path)
{
    const QFileInfo info(path);
    const QString folder = QDir(info.absolutePath()).canonicalPath();
    return folder.isEmpty() ? QDir::cleanPath(info.absoluteFilePath()) : QDir(folder).filePath(info.fileName());
}

}

QByteArray content_stamp(const QString& path)
{
    const QFileInfo info(path);
    if (!info.exists())
        return {};
    if (is_pdf_path(path))
        return QByteArray::number(info.size()) + ' ' + QByteArray::number(info.lastModified().toMSecsSinceEpoch());
    return digest_of(read_file(path).value_or(QByteArray()));
}

QString conflict_path(const QString& sidecar_path, const QString& date, int number)
{
    const QString extension = pdf_path_for_sidecar(sidecar_path).isEmpty() ? QStringLiteral(".quill") : QStringLiteral(".pdf.quill");
    const QString suffix = number > 1 ? QString(" %1").arg(number) : QString();
    return QString("%1 (conflict %2%3)%4").arg(sidecar_path.chopped(extension.size()), date, suffix, extension);
}

QByteArray serialize_held_save(const HeldSave& save)
{
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_6_0);
    stream << journal_magic << save.target << save.base << save.bytes;
    return bytes;
}

std::optional<HeldSave> parse_held_save(const QByteArray& bytes)
{
    QDataStream stream(bytes);
    stream.setVersion(QDataStream::Qt_6_0);
    quint32 magic = 0;
    HeldSave save;
    stream >> magic >> save.target >> save.base >> save.bytes;
    if (stream.status() != QDataStream::Ok || magic != journal_magic || save.target.isEmpty())
        return std::nullopt;
    return save;
}

SettledSave settle_save(const HeldSave& save, const QString& date)
{
    if (QFileInfo::exists(save.target)) {
        const auto current = read_file(save.target);
        if (!current)
            return { {}, QObject::tr("Cannot open %1").arg(save.target) };
        if (*current == save.bytes)
            return {};
        if (digest_of(*current) != save.base) {
            const SettledSave kept = keep_remote_copy(save, *current, date);
            return kept.error ? kept : SettledSave { kept.conflict_copy, write_file_atomically(save.target, save.bytes) };
        }
    }
    return { {}, write_file_atomically(save.target, save.bytes) };
}

HeldSaves::HeldSaves(QString journal_directory)
    : m_journal_directory(std::move(journal_directory))
{
}

bool HeldSaves::holding() const
{
    return m_holding;
}

bool HeldSaves::holds(const QString& path) const
{
    return m_holding && normalized(path).startsWith(m_folder + "/");
}

QString HeldSaves::journal_path(const QString& target) const
{
    return QDir(m_journal_directory).filePath(QString::fromLatin1(digest_of(target.toUtf8()).toHex()));
}

std::optional<Document> HeldSaves::pending_document(const QString& sidecar_path) const
{
    const auto found = m_watched.constFind(normalized(sidecar_path));
    if (found == m_watched.constEnd() || found->bytes.isEmpty())
        return std::nullopt;
    return deserialize_document(found->bytes, sidecar_path);
}

std::optional<QString> HeldSaves::save_inplace(const Document& document)
{
    const QString target = normalized(document.sidecar_path);
    const bool unsettled = m_watched.contains(target);
    if (document.sidecar_path.isEmpty() || (!unsettled && !holds(target)))
        return save_document(document);
    HeldSave save = m_watched.value(target, { target, content_stamp(target), {} });
    save.bytes = serialize_document(document);
    if (const auto error = write_file_atomically(journal_path(target), serialize_held_save(save)))
        return error;
    m_watched.insert(target, save);
    if (m_holding)
        return std::nullopt;
    const QStringList errors = settle_all_inplace().errors;
    return errors.isEmpty() ? std::nullopt : std::optional(errors.first());
}

void HeldSaves::begin_inplace(const QString& folder)
{
    m_holding = true;
    m_folder = QDir(folder).canonicalPath();
}

void HeldSaves::watch_inplace(const QString& path)
{
    const QString target = normalized(path);
    if (holds(target) && !m_watched.contains(target))
        m_watched.insert(target, { target, content_stamp(target), {} });
}

SettledSaves HeldSaves::finish_inplace()
{
    m_holding = false;
    return settle_all_inplace();
}

SettledSaves HeldSaves::recover_inplace()
{
    for (const QFileInfo& journal : QDir(m_journal_directory).entryInfoList(QDir::Files)) {
        const auto save = parse_held_save(read_file(journal.filePath()).value_or(QByteArray()));
        if (save && !m_watched.contains(save->target))
            m_watched.insert(save->target, *save);
    }
    return m_holding ? SettledSaves {} : settle_all_inplace();
}

SettledSaves HeldSaves::settle_all_inplace()
{
    SettledSaves settled;
    const QString date = QDate::currentDate().toString(Qt::ISODate);
    for (const HeldSave& save : std::exchange(m_watched, {})) {
        if (save.bytes.isEmpty()) {
            if (content_stamp(save.target) != save.base)
                settled.changed.append(save.target);
            continue;
        }
        const SettledSave result = settle_save(save, date);
        if (!result.conflict_copy.isEmpty())
            settled.conflict_copies.append(QFileInfo(result.conflict_copy).fileName());
        if (result.error) {
            settled.errors.append(*result.error);
            m_watched.insert(save.target, save);
            continue;
        }
        settled.written.append(save.target);
        QFile::remove(journal_path(save.target));
    }
    return settled;
}
