#pragma once

#include <QObject>
#include <QProcess>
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
ImportResult import_pdf_into(const QString& pdf_path, const QString& folder);

struct DeleteLater {
    void operator()(QObject* object) const;
};

using ProcessPtr = std::unique_ptr<QProcess, DeleteLater>;

class SyncFolder : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY folderChanged)
    Q_PROPERTY(QString defaultFolder READ default_folder CONSTANT)
    Q_PROPERTY(bool isGit READ is_git NOTIFY folderChanged)
    Q_PROPERTY(int state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString lastError READ last_error NOTIFY stateChanged)

public:
    enum State { Idle, Pending, Syncing, Synced, Failed };
    Q_ENUM(State)

    explicit SyncFolder(QString settings_path = default_settings_path(), QObject* parent = nullptr);
    ~SyncFolder() override;

    QString folder() const;
    QString default_folder() const;
    bool is_git() const;
    int state() const;
    QString last_error() const;
    void set_debounce_inplace(int milliseconds);
    void set_sync_on_exit_inplace(bool enabled);
    ImportResult import_pdf(const QString& pdf_path) const;

    Q_INVOKABLE void setFolder(const QString& folder);
    Q_INVOKABLE void noteSaved();
    Q_INVOKABLE void syncNow();

signals:
    void folderChanged();
    void stateChanged();
    void synced();
    void failed(const QString& message);

private:
    enum class Step { Add, Staged, Commit, Push };

    void run_inplace(Step step, const QStringList& arguments);
    void step_finished_inplace(int exit_code, QProcess::ExitStatus status);
    void advance_inplace(Step step, const QByteArray& output);
    void finish_inplace(State state, const QString& error);
    void set_state_inplace(State state, const QString& error);
    void sync_detached() const;

    QString m_settings_path;
    QString m_folder;
    QTimer m_debounce;
    QTimer m_timeout;
    ProcessPtr m_process;
    Step m_step = Step::Add;
    State m_state = Idle;
    QString m_error;
    bool m_again = false;
    bool m_push_owed = false;
    bool m_sync_on_exit = true;
};
