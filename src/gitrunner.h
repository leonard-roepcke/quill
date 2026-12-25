#pragma once

#include "syncaccount.h"
#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <memory>

struct GitOutcome {
    bool success = false;
    QByteArray output;
    QByteArray errors;
};

class GitRunner : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    virtual void start(const QString& folder, const QStringList& arguments) = 0;
    virtual void cancel() = 0;
    virtual void stop_before_exit() = 0;
    virtual void sync_detached(const QString& folder) = 0;

    virtual bool uses_account() const;
    virtual GitOutcome run_now(const QString& folder, const QStringList& arguments);
    virtual void tidy(const QString& folder);
    virtual void use_account(const SyncAccount& account);
    virtual bool save_token(const SyncAccount& account, const QString& token);
    virtual bool has_token(const SyncAccount& account) const;
    virtual void clear_token();

signals:
    void finished(const GitOutcome& outcome);
};

struct DeleteLater {
    void operator()(QObject* object) const;
};

using ProcessPtr = std::unique_ptr<QProcess, DeleteLater>;

class ProcessGitRunner : public GitRunner {
    Q_OBJECT
public:
    using GitRunner::GitRunner;

    void start(const QString& folder, const QStringList& arguments) override;
    void cancel() override;
    void stop_before_exit() override;
    void sync_detached(const QString& folder) override;

private:
    void process_finished_inplace(int exit_code, QProcess::ExitStatus status);

    ProcessPtr m_process;
};

std::unique_ptr<GitRunner> default_git_runner();
