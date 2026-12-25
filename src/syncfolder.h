#pragma once

#include "gitrunner.h"
#include "syncaccount.h"
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <memory>
#include <optional>

struct ImportResult {
    QString path;
    QString error;
};

QString default_settings_path();
QString load_sync_folder(const QString& settings_path);
std::optional<QString> save_sync_folder(const QString& settings_path, const QString& folder);
bool is_git_repository(const QString& folder);
bool is_inside_folder(const QString& path, const QString& folder);
bool should_import_pdf(const QString& pdf_path, const QString& folder);
QString unique_import_path(const QString& folder, const QString& file_name);
QString commit_message_for(const QStringList& files);
QStringList split_nul_list(const QByteArray& output);
QString last_line(const QByteArray& output);
ImportResult import_file_as(const QString& path, const QString& file_name, const QString& folder);
ImportResult import_pdf_into(const QString& pdf_path, const QString& folder);

struct RemoteChanges {
    QStringList files;
    QStringList conflict_copies;
};

RemoteChanges parse_remote_changes(const QByteArray& output, const QString& folder);

class SyncFolder : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY folderChanged)
    Q_PROPERTY(QString defaultFolder READ default_folder CONSTANT)
    Q_PROPERTY(bool isGit READ is_git NOTIFY folderChanged)
    Q_PROPERTY(int state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString lastError READ last_error NOTIFY stateChanged)
    Q_PROPERTY(bool accountSupported READ account_supported CONSTANT)
    Q_PROPERTY(QString remoteUrl READ remote_url NOTIFY accountChanged)
    Q_PROPERTY(QString userName READ user_name NOTIFY accountChanged)
    Q_PROPERTY(QString authorName READ author_name NOTIFY accountChanged)
    Q_PROPERTY(QString authorEmail READ author_email NOTIFY accountChanged)
    Q_PROPERTY(bool hasToken READ has_token NOTIFY accountChanged)
    Q_PROPERTY(bool connecting READ connecting NOTIFY stateChanged)

public:
    enum State { Idle, Pending, Syncing, Synced, Failed };
    Q_ENUM(State)

    explicit SyncFolder(QString settings_path = default_settings_path(), QObject* parent = nullptr,
        std::unique_ptr<GitRunner> runner = default_git_runner());
    ~SyncFolder() override;

    QString folder() const;
    QString default_folder() const;
    bool is_git() const;
    int state() const;
    QString last_error() const;
    bool account_supported() const;
    QString remote_url() const;
    QString user_name() const;
    QString author_name() const;
    QString author_email() const;
    bool has_token() const;
    bool connecting() const;
    void set_debounce_inplace(int milliseconds);
    void set_sync_on_exit_inplace(bool enabled);
    ImportResult import_pdf(const QString& pdf_path) const;

    Q_INVOKABLE void setFolder(const QString& folder);
    Q_INVOKABLE void noteSaved();
    Q_INVOKABLE void syncNow();
    Q_INVOKABLE void syncQuietly();
    Q_INVOKABLE QString saveAccount(const QString& remote_url, const QString& user_name, const QString& token,
        const QString& author_name, const QString& author_email);
    Q_INVOKABLE void connectRemote();
    Q_INVOKABLE void forgetToken();

signals:
    void folderChanged();
    void stateChanged();
    void synced();
    void failed(const QString& message);
    void accountChanged();
    void aboutToIntegrate();
    void filesChanged(const QStringList& paths);
    void conflictsKept(const QString& message);

private:
    enum class Step { Add, Staged, Commit, Push, Connect, Fetch, Integrate };

    void run_inplace(Step step, const QStringList& arguments);
    void step_finished_inplace(const GitOutcome& outcome);
    void advance_inplace(Step step, const QByteArray& output);
    void publish_inplace();
    void integrate_inplace();
    void announce_remote_changes_inplace(const QByteArray& output);
    void push_finished_inplace();
    void finish_inplace(State state, const QString& error);
    void set_state_inplace(State state, const QString& error);

    QString m_settings_path;
    QString m_folder;
    QTimer m_debounce;
    QTimer m_timeout;
    std::unique_ptr<GitRunner> m_runner;
    QString m_account_path;
    SyncAccount m_account;
    bool m_running = false;
    bool m_connecting = false;
    bool m_first_integration = false;
    bool m_quiet = false;
    Step m_step = Step::Add;
    State m_state = Idle;
    QString m_error;
    bool m_again = false;
    bool m_push_owed = false;
    bool m_sync_on_exit = true;
};
