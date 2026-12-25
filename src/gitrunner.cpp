#include "gitrunner.h"

#include <QProcessEnvironment>

namespace {

QProcessEnvironment git_environment()
{
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert("GIT_TERMINAL_PROMPT", "0");
    environment.insert("GCM_INTERACTIVE", "never");
    environment.insert("GIT_ASKPASS", "true");
    environment.insert("SSH_ASKPASS", "true");
    if (!environment.contains("GIT_SSH_COMMAND"))
        environment.insert("GIT_SSH_COMMAND", "ssh -o BatchMode=yes");
    return environment;
}

ProcessPtr git_process(const QString& folder, const QString& program, const QStringList& arguments)
{
    ProcessPtr process(new QProcess);
    process->setProgram(program);
    process->setArguments(arguments);
    process->setWorkingDirectory(folder);
    process->setProcessEnvironment(git_environment());
    process->setStandardInputFile(QProcess::nullDevice());
    return process;
}

}

void DeleteLater::operator()(QObject* object) const
{
    object->deleteLater();
}

bool GitRunner::uses_account() const
{
    return false;
}

GitOutcome GitRunner::run_now(const QString&, const QStringList&)
{
    return {};
}

void GitRunner::tidy(const QString&)
{
}

void GitRunner::use_account(const SyncAccount&)
{
}

bool GitRunner::save_token(const SyncAccount&, const QString&)
{
    return false;
}

bool GitRunner::has_token(const SyncAccount&) const
{
    return false;
}

void GitRunner::clear_token()
{
}

void ProcessGitRunner::start(const QString& folder, const QStringList& arguments)
{
    m_process = git_process(folder, "git", arguments);
    connect(m_process.get(), &QProcess::finished, this, &ProcessGitRunner::process_finished_inplace);
    connect(m_process.get(), &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            process_finished_inplace(-1, QProcess::CrashExit);
    });
    m_process->start();
}

void ProcessGitRunner::cancel()
{
    if (m_process)
        m_process->kill();
}

void ProcessGitRunner::stop_before_exit()
{
    if (!m_process)
        return;
    m_process->disconnect(this);
    if (!m_process->waitForFinished(3000))
        m_process->kill();
    m_process->waitForFinished(1000);
}

void ProcessGitRunner::sync_detached(const QString& folder)
{
    const QString script = "git add -A && { git diff --cached --quiet || git commit -q -m \"$1\"; } && git push -q";
    const ProcessPtr process = git_process(folder, "sh", { "-c", script, "sh", "notes: update" });
    process->startDetached();
}

void ProcessGitRunner::process_finished_inplace(int exit_code, QProcess::ExitStatus status)
{
    if (!m_process)
        return;
    const ProcessPtr process = std::move(m_process);
    process->disconnect(this);
    const bool success = status == QProcess::NormalExit && exit_code == 0;
    emit finished({ success, process->readAllStandardOutput(), process->readAllStandardError() });
}

#ifndef Q_OS_ANDROID
std::unique_ptr<GitRunner> default_git_runner()
{
    return std::make_unique<ProcessGitRunner>();
}
#endif
