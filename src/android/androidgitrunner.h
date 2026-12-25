#pragma once

#include "../gitrunner.h"

class AndroidGitRunner : public GitRunner {
    Q_OBJECT

public:
    explicit AndroidGitRunner(QObject* parent = nullptr);

    void start(const QString& folder, const QStringList& arguments) override;
    void cancel() override;
    void stop_before_exit() override;
    void sync_detached(const QString& folder) override;

    bool uses_account() const override;
    GitOutcome run_now(const QString& folder, const QStringList& arguments) override;
    void tidy(const QString& folder) override;
    void use_account(const SyncAccount& account) override;
    bool save_token(const SyncAccount& account, const QString& token) override;
    bool has_token(const SyncAccount& account) const override;
    void clear_token() override;

private:
    void deliver_inplace(qint64 request, const GitOutcome& outcome);

    qint64 m_request = 0;
    bool m_waiting = false;
};
