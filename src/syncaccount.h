#pragma once

#include <QByteArray>
#include <QString>
#include <optional>

struct SyncAccount {
    QString remote_url;
    QString user_name;
    QString author_name;
    QString author_email;

    bool operator==(const SyncAccount&) const = default;
};

QByteArray serialize_account(const SyncAccount& account);
SyncAccount parse_account(const QByteArray& bytes);
SyncAccount load_account(const QString& path);
std::optional<QString> save_account(const QString& path, const SyncAccount& account);
SyncAccount trimmed_account(const SyncAccount& account);
std::optional<QString> account_problem(const SyncAccount& account);
