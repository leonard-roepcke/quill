#include "syncfolder.h"

#include "storage.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QSet>

namespace {

constexpr int default_debounce_ms = 30000;
constexpr int step_timeout_ms = 90000;
constexpr int listed_files = 3;

QString expanded_folder(const QString& folder)
{
    const QString trimmed = folder.trimmed();
    if (trimmed.isEmpty())
        return default_notebook_directory();
    const QString home_relative = trimmed == "~" || trimmed.startsWith("~/") ? QDir::homePath() + trimmed.mid(1) : trimmed;
    return QDir::cleanPath(QFileInfo(home_relative).absoluteFilePath());
}

QByteArray file_digest(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(&file);
    return hash.result();
}

bool same_file_content(const QString& first, const QString& second)
{
    if (QFileInfo(first).size() != QFileInfo(second).size())
        return false;
    return file_digest(first) == file_digest(second);
}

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

QString step_name(int step)
{
    static const QStringList names { "add", "diff", "commit", "push" };
    return names.value(step, "git");
}

}

void DeleteLater::operator()(QObject* object) const
{
    object->deleteLater();
}

QString default_settings_path()
{
    return QFileInfo(default_recent_path()).dir().filePath("settings.json");
}

QString load_sync_folder(const QString& settings_path)
{
    QFile file(settings_path);
    if (!file.open(QIODevice::ReadOnly))
        return default_notebook_directory();
    return expanded_folder(QJsonDocument::fromJson(file.readAll()).object().value("sync_folder").toString());
}

std::optional<QString> save_sync_folder(const QString& settings_path, const QString& folder)
{
    const QJsonObject root { { "version", 1 }, { "sync_folder", folder } };
    return write_file_atomically(settings_path, QJsonDocument(root).toJson());
}

bool is_git_repository(const QString& folder)
{
    return !folder.isEmpty() && QFileInfo::exists(QDir(folder).filePath(".git"));
}

bool is_inside_folder(const QString& path, const QString& folder)
{
    const QString canonical_folder = QDir(folder).canonicalPath();
    const QString canonical_path = QFileInfo(path).canonicalFilePath();
    if (canonical_folder.isEmpty() || canonical_path.isEmpty())
        return false;
    return canonical_path.startsWith(canonical_folder + "/");
}

bool should_import_pdf(const QString& pdf_path, const QString& folder)
{
    if (!is_pdf_path(pdf_path) || folder.isEmpty() || is_inside_folder(pdf_path, folder))
        return false;
    return !QFileInfo::exists(sidecar_path_for(pdf_path));
}

QString unique_import_path(const QString& folder, const QString& file_name)
{
    const QDir dir(folder);
    const QFileInfo info(file_name);
    QString candidate = dir.filePath(file_name);
    for (int i = 2; QFileInfo::exists(candidate); ++i)
        candidate = dir.filePath(QString("%1 %2.%3").arg(info.completeBaseName()).arg(i).arg(info.suffix()));
    return candidate;
}

QString commit_message_for(const QStringList& files)
{
    QStringList names;
    QSet<QString> seen;
    for (const auto& file : files) {
        const QString name = QFileInfo(file).fileName();
        if (name.isEmpty() || seen.contains(name))
            continue;
        seen.insert(name);
        names.append(name);
    }
    if (names.isEmpty())
        return "notes: update";
    const QString listed = names.mid(0, listed_files).join(", ");
    const qsizetype rest = names.size() - listed_files;
    return rest > 0 ? QString("notes: %1 +%2 more").arg(listed).arg(rest) : "notes: " + listed;
}

QStringList split_nul_list(const QByteArray& output)
{
    QStringList entries;
    for (const auto& entry : output.split('\0'))
        if (!entry.isEmpty())
            entries.append(QString::fromUtf8(entry));
    return entries;
}

QString last_line(const QByteArray& output)
{
    const QStringList lines = QString::fromUtf8(output).split('\n', Qt::SkipEmptyParts);
    return lines.isEmpty() ? QString() : lines.last().trimmed();
}

ImportResult import_pdf_into(const QString& pdf_path, const QString& folder)
{
    if (!QDir().mkpath(folder))
        return { {}, QObject::tr("Cannot create %1").arg(folder) };
    const QString file_name = QFileInfo(pdf_path).fileName();
    const QString same_name = QDir(folder).filePath(file_name);
    if (QFileInfo::exists(same_name) && same_file_content(pdf_path, same_name))
        return { same_name, {} };
    const QString target = unique_import_path(folder, file_name);
    if (!QFile::copy(pdf_path, target))
        return { {}, QObject::tr("Cannot copy %1 into %2").arg(file_name, folder) };
    QFile::setPermissions(target, QFile::permissions(target) | QFileDevice::WriteOwner);
    return { target, {} };
}

SyncFolder::SyncFolder(QString settings_path, QObject* parent)
    : QObject(parent)
    , m_settings_path(std::move(settings_path))
    , m_folder(load_sync_folder(m_settings_path))
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(default_debounce_ms);
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(step_timeout_ms);
    connect(&m_debounce, &QTimer::timeout, this, &SyncFolder::syncNow);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        if (m_process)
            m_process->kill();
    });
}

SyncFolder::~SyncFolder()
{
    if (m_process) {
        m_process->disconnect(this);
        if (!m_process->waitForFinished(3000))
            m_process->kill();
        m_process->waitForFinished(1000);
    }
    if (m_sync_on_exit && (m_state == Pending || m_again))
        sync_detached();
}

void SyncFolder::sync_detached() const
{
    const QString script = "git add -A && { git diff --cached --quiet || git commit -q -m \"$1\"; } && git push -q";
    const ProcessPtr process = git_process(m_folder, "sh", { "-c", script, "sh", "notes: update" });
    process->startDetached();
}

QString SyncFolder::folder() const
{
    return m_folder;
}

QString SyncFolder::default_folder() const
{
    return default_notebook_directory();
}

bool SyncFolder::is_git() const
{
    return is_git_repository(m_folder);
}

int SyncFolder::state() const
{
    return m_state;
}

QString SyncFolder::last_error() const
{
    return m_error;
}

void SyncFolder::set_debounce_inplace(int milliseconds)
{
    m_debounce.setInterval(milliseconds);
}

void SyncFolder::set_sync_on_exit_inplace(bool enabled)
{
    m_sync_on_exit = enabled;
}

ImportResult SyncFolder::import_pdf(const QString& pdf_path) const
{
    if (!should_import_pdf(pdf_path, m_folder))
        return { pdf_path, {} };
    return import_pdf_into(pdf_path, m_folder);
}

void SyncFolder::setFolder(const QString& folder)
{
    const QString expanded = expanded_folder(folder);
    if (expanded == m_folder)
        return;
    m_folder = expanded;
    m_debounce.stop();
    QDir().mkpath(m_folder);
    if (const auto error = save_sync_folder(m_settings_path, m_folder))
        emit failed(*error);
    set_state_inplace(Idle, {});
    emit folderChanged();
}

void SyncFolder::noteSaved()
{
    if (!is_git())
        return;
    if (m_state != Syncing)
        set_state_inplace(Pending, {});
    m_debounce.start();
}

void SyncFolder::syncNow()
{
    m_debounce.stop();
    if (!is_git())
        return;
    if (m_process) {
        m_again = true;
        return;
    }
    set_state_inplace(Syncing, {});
    run_inplace(Step::Add, { "add", "-A" });
}

void SyncFolder::run_inplace(Step step, const QStringList& arguments)
{
    m_step = step;
    m_process = git_process(m_folder, "git", arguments);
    connect(m_process.get(), &QProcess::finished, this, &SyncFolder::step_finished_inplace);
    connect(m_process.get(), &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            step_finished_inplace(-1, QProcess::CrashExit);
    });
    m_timeout.start();
    m_process->start();
}

void SyncFolder::step_finished_inplace(int exit_code, QProcess::ExitStatus status)
{
    m_timeout.stop();
    if (!m_process)
        return;
    const ProcessPtr process = std::move(m_process);
    process->disconnect(this);
    const QByteArray output = process->readAllStandardOutput();
    const QByteArray errors = process->readAllStandardError();
    if (status == QProcess::NormalExit && exit_code == 0) {
        advance_inplace(m_step, output);
        return;
    }
    const QString detail = last_line(errors.isEmpty() ? output : errors);
    const QString reason = detail.isEmpty() ? tr("git %1 failed").arg(step_name(static_cast<int>(m_step))) : detail;
    finish_inplace(Failed, tr("Sync failed: %1").arg(reason));
}

void SyncFolder::advance_inplace(Step step, const QByteArray& output)
{
    switch (step) {
    case Step::Add:
        run_inplace(Step::Staged, { "diff", "--cached", "--name-only", "-z" });
        return;
    case Step::Staged: {
        const QStringList files = split_nul_list(output);
        if (!files.isEmpty()) {
            run_inplace(Step::Commit, { "commit", "-q", "-m", commit_message_for(files) });
            return;
        }
        if (m_push_owed) {
            run_inplace(Step::Push, { "push", "-q" });
            return;
        }
        finish_inplace(Synced, {});
        return;
    }
    case Step::Commit:
        m_push_owed = true;
        run_inplace(Step::Push, { "push", "-q" });
        return;
    case Step::Push:
        m_push_owed = false;
        finish_inplace(Synced, {});
        return;
    }
}

void SyncFolder::finish_inplace(State state, const QString& error)
{
    set_state_inplace(state, error);
    if (state == Failed)
        emit failed(error);
    if (state == Synced)
        emit synced();
    if (!m_again)
        return;
    m_again = false;
    noteSaved();
}

void SyncFolder::set_state_inplace(State state, const QString& error)
{
    if (state == m_state && error == m_error)
        return;
    m_state = state;
    m_error = error;
    emit stateChanged();
}
