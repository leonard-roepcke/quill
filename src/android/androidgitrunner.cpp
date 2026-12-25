#include "androidgitrunner.h"

#include <QCoreApplication>
#include <QJniArray>
#include <QJniEnvironment>
#include <QJniObject>

Q_DECLARE_JNI_CLASS(GitBridge, "io/github/leonardroepcke/quill/GitBridge")
Q_DECLARE_JNI_CLASS(GitResult, "io/github/leonardroepcke/quill/GitResult")

namespace {

using Bridge = QtJniTypes::GitBridge;

class GitSignals : public QObject {
    Q_OBJECT
signals:
    void finished(qint64 request, const GitOutcome& outcome);
};

GitSignals& git_signals()
{
    static GitSignals instance;
    return instance;
}

GitOutcome outcome_from(int exit_code, const QString& output, const QString& errors)
{
    return { exit_code == 0, output.toUtf8(), errors.toUtf8() };
}

}

static void finished(JNIEnv*, jclass, jlong request, jint exit_code, jstring output, jstring errors)
{
    const GitOutcome outcome = outcome_from(exit_code, QJniObject(output).toString(), QJniObject(errors).toString());
    QMetaObject::invokeMethod(
        qApp, [request, outcome] { emit git_signals().finished(request, outcome); }, Qt::QueuedConnection);
}
Q_DECLARE_JNI_NATIVE_METHOD(finished)

namespace {

void register_natives()
{
    static const bool registered = Bridge::registerNativeMethods({ Q_JNI_NATIVE_METHOD(finished) });
    Q_UNUSED(registered);
}

QtJniTypes::Context context()
{
    return QNativeInterface::QAndroidApplication::context();
}

}

AndroidGitRunner::AndroidGitRunner(QObject* parent)
    : GitRunner(parent)
{
    register_natives();
    connect(&git_signals(), &GitSignals::finished, this, &AndroidGitRunner::deliver_inplace);
}

void AndroidGitRunner::start(const QString& folder, const QStringList& arguments)
{
    m_waiting = true;
    Bridge::callStaticMethod<void>("start", context(), jlong(++m_request), folder, QJniArray<jstring>(arguments));
}

void AndroidGitRunner::cancel()
{
    Bridge::callStaticMethod<void>("cancel");
    const qint64 request = m_request;
    QMetaObject::invokeMethod(
        this, [this, request] { deliver_inplace(request, { false, {}, tr("The sync timed out").toUtf8() }); },
        Qt::QueuedConnection);
}

void AndroidGitRunner::stop_before_exit()
{
    m_waiting = false;
}

void AndroidGitRunner::sync_detached(const QString&)
{
}

bool AndroidGitRunner::uses_account() const
{
    return true;
}

GitOutcome AndroidGitRunner::run_now(const QString& folder, const QStringList& arguments)
{
    const QJniObject result = Bridge::callStaticMethod<QtJniTypes::GitResult>(
        "runNow", context(), folder, QJniArray<jstring>(arguments));
    if (!result.isValid())
        return {};
    return outcome_from(result.getField<jint>("exitCode"), result.getObjectField<jstring>("output").toString(),
        result.getObjectField<jstring>("errors").toString());
}

void AndroidGitRunner::tidy(const QString& folder)
{
    Bridge::callStaticMethod<void>("tidy", context(), folder);
}

void AndroidGitRunner::use_account(const SyncAccount& account)
{
    Bridge::callStaticMethod<void>(
        "configure", account.remote_url, account.user_name, account.author_name, account.author_email);
}

bool AndroidGitRunner::save_token(const SyncAccount& account, const QString& token)
{
    return Bridge::callStaticMethod<jboolean>("saveToken", context(), account.remote_url, token);
}

bool AndroidGitRunner::has_token(const SyncAccount& account) const
{
    return Bridge::callStaticMethod<jboolean>("hasToken", context(), account.remote_url);
}

void AndroidGitRunner::clear_token()
{
    Bridge::callStaticMethod<void>("clearToken", context());
}

void AndroidGitRunner::deliver_inplace(qint64 request, const GitOutcome& outcome)
{
    if (!m_waiting || request != m_request)
        return;
    m_waiting = false;
    emit finished(outcome);
}

std::unique_ptr<GitRunner> default_git_runner()
{
    return std::make_unique<AndroidGitRunner>();
}

#include "androidgitrunner.moc"
