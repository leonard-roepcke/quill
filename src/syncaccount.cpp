#include "syncaccount.h"

#include "storage.h"
#include <QCoreApplication>
#include <QFile>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

namespace {

bool is_loopback(const QString& host)
{
    return host == "localhost" || QHostAddress(host).isLoopback();
}

bool is_encrypted_or_local(const QUrl& url)
{
    return url.scheme() == "https" || (url.scheme() == "http" && is_loopback(url.host()));
}

QString message(const char* text)
{
    return QCoreApplication::translate("SyncAccount", text);
}

}

QByteArray serialize_account(const SyncAccount& account)
{
    const QJsonObject root { { "version", 1 }, { "remote_url", account.remote_url }, { "user_name", account.user_name },
        { "author_name", account.author_name }, { "author_email", account.author_email } };
    return QJsonDocument(root).toJson();
}

SyncAccount parse_account(const QByteArray& bytes)
{
    const QJsonObject root = QJsonDocument::fromJson(bytes).object();
    return { root.value("remote_url").toString(), root.value("user_name").toString(),
        root.value("author_name").toString(), root.value("author_email").toString() };
}

SyncAccount load_account(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return parse_account(file.readAll());
}

std::optional<QString> save_account(const QString& path, const SyncAccount& account)
{
    return write_file_atomically(path, serialize_account(account));
}

SyncAccount trimmed_account(const SyncAccount& account)
{
    return { account.remote_url.trimmed(), account.user_name.trimmed(), account.author_name.trimmed(),
        account.author_email.trimmed() };
}

std::optional<QString> account_problem(const SyncAccount& account)
{
    const QUrl url(account.remote_url, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || url.path().size() < 2 || !is_encrypted_or_local(url))
        return message("Enter the https:// address of the repository");
    if (!url.userInfo().isEmpty())
        return message("Leave user name and token out of the address, they have their own fields");
    if (account.author_name.isEmpty() || account.author_email.isEmpty())
        return message("Enter an author name and email for the commits");
    return std::nullopt;
}
