#include "syncfolder.h"

#include "storage.h"
#include "systemfiles.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

namespace {

constexpr int default_debounce_ms = 30000;
constexpr int step_timeout_ms = 90000;
constexpr int connect_timeout_ms = 30 * 60000;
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

QString step_name(int step)
{
    static const QStringList names { "add", "diff", "commit", "push", "connect", "fetch", "merge" };
    return names.value(step, "git");
}

QString account_path_beside(const QString& settings_path)
{
    return QFileInfo(settings_path).dir().filePath("sync_account.json");
}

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

RemoteChanges parse_remote_changes(const QByteArray& output, const QString& folder)
{
    RemoteChanges changes;
    for (const QString& entry : split_nul_list(output)) {
        if (entry.startsWith('M'))
            changes.files.append(QDir(folder).filePath(entry.mid(1)));
        if (entry.startsWith('C'))
            changes.conflict_copies.append(QFileInfo(entry.mid(1)).fileName());
    }
    return changes;
}

ImportResult import_pdf_into(const QString& pdf_path, const QString& folder)
{
    return import_file_as(pdf_path, QFileInfo(pdf_path).fileName(), folder);
}

ImportResult import_file_as(const QString& path, const QString& file_name, const QString& folder)
{
    if (!QDir().mkpath(folder))
        return { {}, QObject::tr("Cannot create %1").arg(folder) };
    const QString same_name = QDir(folder).filePath(file_name);
    if (QFileInfo::exists(same_name) && same_file_content(path, same_name))
        return { same_name, {} };
    const QString target = unique_import_path(folder, file_name);
    if (!QFile::copy(path, target))
        return { {}, QObject::tr("Cannot copy %1 into %2").arg(file_name, folder) };
    QFile::setPermissions(target, QFile::permissions(target) | QFileDevice::WriteOwner);
    announce_written_file(target);
    return { target, {} };
}

SyncFolder::SyncFolder(QString settings_path, QObject* parent, std::unique_ptr<GitRunner> runner)
    : QObject(parent)
    , m_settings_path(std::move(settings_path))
    , m_folder(load_sync_folder(m_settings_path))
    , m_runner(std::move(runner))
    , m_account_path(account_path_beside(m_settings_path))
{
    if (m_runner->uses_account())
        m_account = load_account(m_account_path);
    m_runner->use_account(m_account);
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(default_debounce_ms);
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(step_timeout_ms);
    connect(&m_debounce, &QTimer::timeout, this, &SyncFolder::syncNow);
    connect(&m_timeout, &QTimer::timeout, m_runner.get(), &GitRunner::cancel);
    connect(m_runner.get(), &GitRunner::finished, this, &SyncFolder::step_finished_inplace);
}

SyncFolder::~SyncFolder()
{
    m_runner->disconnect(this);
    m_runner->stop_before_exit();
    if (m_sync_on_exit && (m_state == Pending || m_again))
        m_runner->sync_detached(m_folder);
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

bool SyncFolder::account_supported() const
{
    return m_runner->uses_account();
}

QString SyncFolder::remote_url() const
{
    return m_account.remote_url;
}

QString SyncFolder::user_name() const
{
    return m_account.user_name;
}

QString SyncFolder::author_name() const
{
    return m_account.author_name;
}

QString SyncFolder::author_email() const
{
    return m_account.author_email;
}

bool SyncFolder::has_token() const
{
    return m_runner->has_token(m_account);
}

bool SyncFolder::connecting() const
{
    return m_connecting;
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
    if (m_running) {
        m_again = true;
        return;
    }
    m_quiet = false;
    set_state_inplace(Syncing, {});
    run_inplace(Step::Add, { "add", "-A" });
}

void SyncFolder::syncQuietly()
{
    if (m_running)
        return;
    syncNow();
    m_quiet = m_running;
}

QString SyncFolder::saveAccount(const QString& remote_url, const QString& user_name, const QString& token,
    const QString& author_name, const QString& author_email)
{
    const SyncAccount account = trimmed_account({ remote_url, user_name, author_name, author_email });
    if (const auto problem = account_problem(account))
        return *problem;
    if (const auto error = save_account(m_account_path, account))
        return *error;
    m_account = account;
    m_runner->use_account(m_account);
    const QString secret = token.trimmed();
    const bool stored = secret.isEmpty() || m_runner->save_token(m_account, secret);
    emit accountChanged();
    return stored ? QString() : tr("The token could not be stored safely");
}

void SyncFolder::connectRemote()
{
    if (m_running || !account_supported() || account_problem(m_account))
        return;
    m_debounce.stop();
    m_quiet = false;
    m_connecting = true;
    m_first_integration = !is_git();
    QDir().mkpath(m_folder);
    set_state_inplace(Syncing, {});
    run_inplace(Step::Connect, { "connect", m_account.remote_url });
}

void SyncFolder::forgetToken()
{
    m_runner->clear_token();
    emit accountChanged();
}

void SyncFolder::run_inplace(Step step, const QStringList& arguments)
{
    m_step = step;
    m_running = true;
    m_timeout.start(m_connecting ? connect_timeout_ms : step_timeout_ms);
    m_runner->start(m_folder, arguments);
}

void SyncFolder::step_finished_inplace(const GitOutcome& outcome)
{
    m_timeout.stop();
    if (!m_running)
        return;
    m_running = false;
    if (outcome.success) {
        advance_inplace(m_step, outcome.output);
        return;
    }
    const QString detail = last_line(outcome.errors.isEmpty() ? outcome.output : outcome.errors);
    const QString reason = detail.isEmpty() ? tr("git %1 failed").arg(step_name(static_cast<int>(m_step))) : detail;
    finish_inplace(Failed, tr("Sync failed: %1").arg(reason));
}

void SyncFolder::advance_inplace(Step step, const QByteArray& output)
{
    switch (step) {
    case Step::Connect:
        emit folderChanged();
        run_inplace(Step::Add, { "add", "-A" });
        return;
    case Step::Add:
        run_inplace(Step::Staged, { "diff", "--cached", "--name-only", "-z" });
        return;
    case Step::Staged: {
        const QStringList files = split_nul_list(output);
        if (files.isEmpty())
            publish_inplace();
        else
            run_inplace(Step::Commit, { "commit", "-q", "-m", commit_message_for(files) });
        return;
    }
    case Step::Commit:
        m_push_owed = true;
        publish_inplace();
        return;
    case Step::Fetch:
        if (output.isEmpty())
            run_inplace(Step::Push, { "push", "-q" });
        else
            integrate_inplace();
        return;
    case Step::Integrate:
        announce_remote_changes_inplace(output);
        run_inplace(Step::Push, { "push", "-q" });
        return;
    case Step::Push:
        push_finished_inplace();
        return;
    }
}

void SyncFolder::publish_inplace()
{
    if (m_runner->uses_account())
        run_inplace(Step::Fetch, { "fetch" });
    else if (m_push_owed)
        run_inplace(Step::Push, { "push", "-q" });
    else
        finish_inplace(Synced, {});
}

void SyncFolder::integrate_inplace()
{
    emit aboutToIntegrate();
    if (m_first_integration) {
        run_inplace(Step::Integrate, { "integrate" });
        return;
    }
    m_step = Step::Integrate;
    m_running = true;
    step_finished_inplace(m_runner->run_now(m_folder, { "integrate" }));
}

void SyncFolder::announce_remote_changes_inplace(const QByteArray& output)
{
    const RemoteChanges changes = parse_remote_changes(output, m_folder);
    if (!changes.files.isEmpty())
        emit filesChanged(changes.files);
    if (!changes.conflict_copies.isEmpty())
        emit conflictsKept(tr("Changed on two devices, both versions kept: %1").arg(changes.conflict_copies.join(", ")));
}

void SyncFolder::push_finished_inplace()
{
    m_push_owed = false;
    m_runner->tidy(m_folder);
    finish_inplace(Synced, {});
}

void SyncFolder::finish_inplace(State state, const QString& error)
{
    m_connecting = false;
    m_first_integration = false;
    set_state_inplace(state, error);
    if (state == Failed && !m_quiet)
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
