#pragma once

#include "model.h"
#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>
#include <optional>

struct HeldSave {
    QString target;
    QByteArray base;
    QByteArray bytes;
};

struct SettledSave {
    QString conflict_copy;
    std::optional<QString> error;
};

struct SettledSaves {
    QStringList written;
    QStringList changed;
    QStringList conflict_copies;
    QStringList errors;
};

QByteArray content_stamp(const QString& path);
QString conflict_path(const QString& sidecar_path, const QString& date, int number);
QByteArray serialize_held_save(const HeldSave& save);
std::optional<HeldSave> parse_held_save(const QByteArray& bytes);
SettledSave settle_save(const HeldSave& save, const QString& date);

class HeldSaves {
public:
    explicit HeldSaves(QString journal_directory);

    bool holding() const;
    std::optional<Document> pending_document(const QString& sidecar_path) const;
    std::optional<QString> save_inplace(const Document& document);
    void begin_inplace(const QString& folder);
    void watch_inplace(const QString& path);
    SettledSaves finish_inplace();
    SettledSaves recover_inplace();

private:
    bool holds(const QString& path) const;
    QString journal_path(const QString& target) const;
    SettledSaves settle_all_inplace();

    QString m_journal_directory;
    QString m_folder;
    QHash<QString, HeldSave> m_watched;
    bool m_holding = false;
};
