#include "platform_tests.h"
#include "gpuwindow.h"

#include "../src/documentshare.h"
#include "../src/filebrowser.h"
#include "../src/heldsaves.h"
#include "../src/incomingfiles.h"
#include "../src/inkcanvas.h"
#include "../src/storage.h"
#include "../src/storageaccess.h"
#include "../src/syncfolder.h"
#include "../src/tabsmodel.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QtConcurrent>
#include <functional>
#include <map>

namespace {

struct FakeGit {
    QStringList steps;
    int merge_ms = 0;
    std::map<QString, GitOutcome> outcomes;
    std::function<void()> while_integrating = [] { };
    SyncAccount account;
    QString token;
};

class FakeRunner : public GitRunner {
public:
    explicit FakeRunner(FakeGit* git)
        : m_git(git)
    {
    }

    void start(const QString&, const QStringList& arguments) override
    {
        m_git->steps.append(arguments.first());
        const GitOutcome outcome = outcome_of(arguments.first());
        const bool merging = arguments.first() == "integrate";
        m_work = QtConcurrent::run([this, outcome, merging, git = m_git] {
            if (merging) {
                QThread::msleep(static_cast<unsigned long>(git->merge_ms));
                git->while_integrating();
            }
            QMetaObject::invokeMethod(this, [this, outcome] { emit finished(outcome); }, Qt::QueuedConnection);
        });
    }

    ~FakeRunner() override { m_work.waitForFinished(); }

    void cancel() override { }
    void stop_before_exit() override { }
    void sync_detached(const QString&) override { }
    bool uses_account() const override { return true; }
    void use_account(const SyncAccount& account) override { m_git->account = account; }
    bool has_token(const SyncAccount&) const override { return !m_git->token.isEmpty(); }
    void clear_token() override { m_git->token.clear(); }

    bool save_token(const SyncAccount&, const QString& token) override
    {
        m_git->token = token;
        return true;
    }

private:
    GitOutcome outcome_of(const QString& step) const
    {
        const auto found = m_git->outcomes.find(step);
        return found == m_git->outcomes.end() ? GitOutcome { true, {}, {} } : found->second;
    }

    FakeGit* m_git;
    QFuture<void> m_work;
};

bool write_bytes(const QString& path, const QByteArray& bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QByteArray bytes_of(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QStringList names_in(const std::vector<BrowserEntry>& entries)
{
    QStringList names;
    for (const BrowserEntry& entry : entries)
        names.append(entry.name);
    return names;
}

BrowserPlaces places_in(const QTemporaryDir& dir)
{
    const QString root = dir.filePath("storage");
    QDir().mkpath(root + "/Documents");
    return { root, dir.filePath("browser.json"), { { "Documents", root + "/Documents" }, { "Missing", root + "/None" } } };
}

int row_of(const FileBrowser& browser, const QString& name)
{
    for (int i = 0; i < browser.count(); ++i)
        if (browser.data(browser.index(i), FileBrowser::NameRole).toString() == name)
            return i;
    return -1;
}

std::unique_ptr<SyncFolder> sync_with(FakeGit* git, const QTemporaryDir& dir, const QString& folder)
{
    auto sync = std::make_unique<SyncFolder>(dir.filePath("settings.json"), nullptr, std::make_unique<FakeRunner>(git));
    sync->set_sync_on_exit_inplace(false);
    sync->set_debounce_inplace(60000);
    sync->setFolder(folder);
    return sync;
}

Stroke dot_stroke()
{
    Stroke stroke;
    stroke.points = { { 10, 10, 1 }, { 20, 20, 1 } };
    return stroke;
}

QByteArray notebook_bytes(int pages)
{
    Document document = new_notebook("x.quill", PageTemplate::Blank);
    while (int(document.pages.size()) < pages)
        document.pages.push_back(blank_page(PageTemplate::Grid));
    return serialize_document(document);
}

struct MergeScene {
    QTemporaryDir dir;
    QString work = dir.filePath("work");
    QString note = work + "/a.quill";
    FakeGit git;
    std::unique_ptr<SyncFolder> sync;
    std::unique_ptr<TabsModel> tabs;

    TabsModel* reopened_inplace()
    {
        tabs.reset();
        tabs = std::make_unique<TabsModel>(nullptr, BackendPaths { dir.filePath("recent.json"), dir.path() }, dir.filePath("session.json"));
        tabs->restore_inplace();
        return tabs.get();
    }

    DocumentStore* store() const { return tabs->current()->store(); }
    int strokes_on_disk() const { return int(load_document(note)->pages[0].strokes.size()); }
    int pages_on_disk() const { return int(load_document(note)->pages.size()); }
    QStringList files() const { return QDir(work).entryList(QDir::Files, QDir::Name); }
    QStringList journals() const { return QDir(dir.filePath("held-saves")).entryList(QDir::Files); }
};

std::unique_ptr<MergeScene> merge_scene()
{
    auto scene = std::make_unique<MergeScene>();
    QDir().mkpath(scene->work + "/.git");
    write_bytes(scene->note, notebook_bytes(1));
    scene->git.outcomes["fetch"] = { true, "remote-changes", {} };
    scene->git.merge_ms = 300;
    scene->sync = sync_with(&scene->git, scene->dir, scene->work);
    scene->reopened_inplace();
    scene->tabs->set_sync_folder_inplace(scene->sync.get());
    scene->tabs->open(scene->note);
    return scene;
}

bool merge_started(const MergeScene& scene)
{
    return QTest::qWaitFor([&scene] { return scene.git.steps.contains("integrate"); }, 3000);
}

bool sync_done(const MergeScene& scene)
{
    return QTest::qWaitFor([&scene] { return scene.sync->state() == SyncFolder::Synced; }, 5000);
}

QString copy_name(const QString& stem)
{
    return QString("%1 (conflict %2).quill").arg(stem, QDate::currentDate().toString(Qt::ISODate));
}

void save_shot(GpuWindow& gpu, const QString& name)
{
    render_gpu_frame_inplace(gpu);
    const QImage image = grab_gpu_window(gpu);
    const QString directory = qEnvironmentVariable("QUILL_SHOTS");
    if (!directory.isEmpty())
        image.save(QString("%1/%2.png").arg(directory, name));
}

}

void PlatformTests::entries_are_filtered_and_sorted()
{
    QTemporaryDir dir;
    for (const char* name : { "b 10.pdf", "B 9.PDF", "a.quill", "photo.png", ".hidden.pdf", "zeta/x.pdf", "Alpha/x.pdf" })
        QVERIFY(write_bytes(dir.filePath(name), "x"));
    QCOMPARE(names_in(browser_entries(dir.path(), { ".pdf", ".quill" })),
        QStringList({ "Alpha", "zeta", "a.quill", "B 9.PDF", "b 10.pdf" }));
    QVERIFY(browser_entries(dir.filePath("missing"), { ".pdf" }).empty());
}

void PlatformTests::sidecars_hide_behind_their_pdf()
{
    QTemporaryDir dir;
    for (const char* name : { "paper.pdf", "paper.pdf.quill", "orphan.pdf.quill" })
        QVERIFY(write_bytes(dir.filePath(name), "x"));
    QCOMPARE(names_in(browser_entries(dir.path(), { ".pdf", ".quill" })), QStringList({ "orphan.pdf.quill", "paper.pdf" }));
}

void PlatformTests::browser_opens_and_remembers_folder()
{
    QTemporaryDir dir;
    const BrowserPlaces places = places_in(dir);
    QVERIFY(write_bytes(places.root + "/Books/one.pdf", "%PDF"));
    {
        FileBrowser browser(places);
        QSignalSpy chosen(&browser, &FileBrowser::documentChosen);
        browser.open_document_inplace();
        QVERIFY(browser.active());
        QCOMPARE(browser.folder(), places.root + "/Documents");
        QCOMPARE(browser.shortcuts().size(), 1);
        browser.goUp();
        browser.choose(row_of(browser, "Books"));
        QCOMPARE(browser.folder_name(), QString("Books"));
        browser.choose(row_of(browser, "one.pdf"));
        QCOMPARE(chosen.count(), 1);
        QCOMPARE(chosen.first().first().toString(), places.root + "/Books/one.pdf");
        QVERIFY(!browser.active());
    }
    FileBrowser again(places);
    again.open_document_inplace();
    QCOMPARE(again.folder(), places.root + "/Books");
    QCOMPARE(again.shortcuts().size(), 2);
    QVERIFY(QDir(places.root + "/Books").removeRecursively());
    again.open_document_inplace();
    QCOMPARE(again.folder(), places.root);
}

void PlatformTests::browser_stays_below_root()
{
    QTemporaryDir dir;
    const BrowserPlaces places = places_in(dir);
    QVERIFY(QDir().mkpath(dir.filePath("storage-other")));
    FileBrowser browser(places);
    browser.open_document_inplace();
    browser.enter(places.root + "/..");
    QCOMPARE(browser.folder(), places.root + "/Documents");
    QVERIFY(!browser.error().isEmpty());
    browser.enter(dir.filePath("storage-other"));
    QCOMPARE(browser.folder(), places.root + "/Documents");
    browser.enter(places.root);
    QVERIFY(browser.error().isEmpty());
    QVERIFY(!browser.can_go_up());
    browser.goUp();
    QCOMPARE(browser.folder(), places.root);
}

void PlatformTests::browser_saves_with_overwrite_check()
{
    QTemporaryDir dir;
    const BrowserPlaces places = places_in(dir);
    const QString folder = places.root + "/Documents/Quill";
    QVERIFY(write_bytes(folder + "/taken.quill", "{}"));
    FileBrowser browser(places);
    QSignalSpy saved(&browser, &FileBrowser::saveChosen);
    browser.save_notebook_inplace(folder, "Notebook 1.quill");
    QCOMPARE(browser.folder(), folder);
    QCOMPARE(browser.file_name(), QString("Notebook 1.quill"));
    browser.setFileName("  ");
    browser.save();
    QVERIFY(!browser.error().isEmpty());
    browser.setFileName("taken");
    browser.save();
    QVERIFY(browser.overwriting());
    QCOMPARE(saved.count(), 0);
    browser.declineOverwrite();
    browser.confirmOverwrite();
    QCOMPARE(saved.count(), 0);
    browser.save();
    browser.confirmOverwrite();
    QCOMPARE(saved.takeFirst().first().toString(), folder + "/taken.quill");
    browser.save_notebook_inplace(folder, "../../escape");
    browser.save();
    QCOMPARE(saved.takeFirst().first().toString(), folder + "/escape.quill");
}

void PlatformTests::browser_creates_folders()
{
    QTemporaryDir dir;
    const BrowserPlaces places = places_in(dir);
    FileBrowser browser(places);
    browser.save_notebook_inplace(places.root + "/New/Deep", "a.quill");
    QCOMPARE(browser.folder(), places.root + "/New/Deep");
    QVERIFY(browser.createFolder("Maths"));
    QCOMPARE(browser.folder(), places.root + "/New/Deep/Maths");
    browser.goUp();
    QVERIFY(!browser.createFolder("Maths"));
    QVERIFY(!browser.createFolder(" .. "));
    QCOMPARE(browser.folder(), places.root + "/New/Deep");
}

void PlatformTests::browser_chooses_images()
{
    QTemporaryDir dir;
    const BrowserPlaces places = places_in(dir);
    QVERIFY(write_bytes(places.root + "/Documents/photo.JPG", "x"));
    QVERIFY(write_bytes(places.root + "/Documents/paper.pdf", "x"));
    FileBrowser browser(places);
    QSignalSpy chosen(&browser, &FileBrowser::imageChosen);
    browser.chooseImage();
    QCOMPARE(browser.mode(), int(FileBrowser::ChooseImage));
    QCOMPARE(browser.count(), 1);
    browser.choose(0);
    QCOMPARE(chosen.first().first().toString(), places.root + "/Documents/photo.JPG");
}

void PlatformTests::notebook_names_are_safe()
{
    QCOMPARE(notebook_name("Lecture 1"), QString("Lecture 1.quill"));
    QCOMPARE(notebook_name("Lecture.QUILL"), QString("Lecture.quill"));
    QCOMPARE(notebook_name("a/b:c"), QString("b_c.quill"));
    QVERIFY(notebook_name(".quill").size() > 0);
    QVERIFY(notebook_name("  ").isEmpty());
    QVERIFY(notebook_name("..").isEmpty());
}

void PlatformTests::provider_names_are_sanitized_data()
{
    QTest::addColumn<QString>("given");
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<QString>("expected");
    const QByteArray pdf = "%PDF-1.7";
    QTest::newRow("plain") << "paper.pdf" << pdf << "paper.pdf";
    QTest::newRow("traversal") << "../../../data/evil.pdf" << pdf << "evil.pdf";
    QTest::newRow("backslash") << "..\\..\\evil.pdf" << pdf << "evil.pdf";
    QTest::newRow("only dots") << ".." << pdf << "Document.pdf";
    QTest::newRow("empty") << "" << pdf << "Document.pdf";
    QTest::newRow("hidden") << ".git" << pdf << "git.pdf";
    QTest::newRow("newline") << "a\nb.pdf" << pdf << "a_b.pdf";
    QTest::newRow("no extension") << "scan" << pdf << "scan.pdf";
    QTest::newRow("notebook") << "note.quill" << QByteArray("{\"format\":\"quill\"}") << "note.quill";
    QTest::newRow("wrong type") << "note.quill" << pdf << "note.quill.pdf";
    QTest::newRow("unknown") << "song.mp3" << QByteArray("ID3") << "";
    QTest::newRow("long") << QString(300, 'a') + ".pdf" << pdf << QString(80, 'a') + ".pdf";
}

void PlatformTests::provider_names_are_sanitized()
{
    QFETCH(QString, given);
    QFETCH(QByteArray, content);
    QFETCH(QString, expected);
    QCOMPARE(incoming_file_name(given, content), expected);
}

void PlatformTests::incoming_files_never_overwrite()
{
    QTemporaryDir dir;
    const QString folder = dir.filePath("Quill");
    QVERIFY(write_bytes(folder + "/paper.pdf", "%PDF-1.4 mine"));
    QVERIFY(write_bytes(dir.filePath("incoming1"), "%PDF-1.4 other"));
    QVERIFY(write_bytes(dir.filePath("incoming2"), "%PDF-1.4 mine"));
    QVERIFY(write_bytes(dir.filePath("incoming3"), "nothing"));
    QCOMPARE(adopt_incoming_file(dir.filePath("incoming1"), "../paper.pdf", folder).path, folder + "/paper 2.pdf");
    QCOMPARE(adopt_incoming_file(dir.filePath("incoming2"), "paper.pdf", folder).path, folder + "/paper.pdf");
    QCOMPARE(bytes_of(folder + "/paper.pdf"), QByteArray("%PDF-1.4 mine"));
    QVERIFY(!adopt_incoming_file(dir.filePath("incoming3"), "paper.pdf", folder).error.isEmpty());
}

void PlatformTests::storage_access_is_rechecked()
{
    bool allowed = false;
    int requests = 0;
    StorageAccess access({ [&allowed] { return allowed; }, [&requests] { ++requests; } });
    QSignalSpy changed(&access, &StorageAccess::grantedChanged);
    QVERIFY(!access.granted());
    access.request();
    QCOMPARE(requests, 1);
    allowed = true;
    access.refresh();
    access.refresh();
    QVERIFY(access.granted());
    QCOMPARE(changed.count(), 1);
    access.request();
    QCOMPARE(requests, 1);
    QVERIFY(StorageAccess().granted());
}

void PlatformTests::session_survives_missing_permission()
{
    QTemporaryDir dir;
    const QString note = dir.filePath("a.quill");
    const QString session = dir.filePath("session.json");
    QVERIFY(write_bytes(note, notebook_bytes(1)));
    QVERIFY(write_bytes(session, serialize_session({ { note }, 0 })));
    const QByteArray before = bytes_of(session);
    const BackendPaths paths { dir.filePath("recent.json"), dir.path() };
    {
        TabsModel tabs(nullptr, paths, session);
        tabs.hold_session_inplace();
        QVERIFY(tabs.saveSession());
    }
    QCOMPARE(bytes_of(session), before);
    TabsModel tabs(nullptr, paths, session);
    tabs.hold_session_inplace();
    tabs.restore_inplace();
    QCOMPARE(tabs.current()->document_path(), note);
    QVERIFY(tabs.saveSession());
    QCOMPARE(load_session(session).paths, QStringList({ note }));
}

void PlatformTests::share_sends_the_exported_file()
{
    QTemporaryDir dir;
    QStringList sent;
    bool accepted = true;
    DocumentShare share({ [] { return true; }, [&](const QString& path) { sent.append(path); return accepted; } });
    Backend backend(nullptr, { dir.filePath("recent.json"), dir.path() });
    share.exportAndShare(&backend);
    QVERIFY(backend.createNotebook(dir.filePath("note.quill"), int(PageTemplate::Lined)));
    share.exportAndShare(&backend);
    QTRY_COMPARE(sent, QStringList({ dir.filePath("note.pdf") }));
    QSignalSpy exported(&backend, &Backend::exported);
    backend.exportPdf();
    QTRY_COMPARE(exported.count(), 1);
    QCOMPARE(sent.size(), 1);
    accepted = false;
    share.exportAndShare(&backend);
    QTRY_COMPARE(sent.size(), 2);
    QCOMPARE(backend.status_message(), QString("No app can receive this file"));
    QVERIFY(!DocumentShare().available());
}

void PlatformTests::image_file_is_inserted()
{
    QTemporaryDir dir;
    QImage image(40, 20, QImage::Format_RGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(dir.filePath("photo.png")));
    DocumentStore store;
    store.set_autosave_delay_inplace(60000);
    store.reset_inplace(new_notebook(dir.filePath("a.quill"), PageTemplate::Blank));
    InkCanvas canvas;
    canvas.setSize({ 800, 600 });
    canvas.setProperty("store", QVariant::fromValue(&store));
    QVERIFY(!canvas.insertImageFile(dir.filePath("missing.png")));
    QVERIFY(canvas.insertImageFile(dir.filePath("photo.png")));
    QCOMPARE(int(store.document().pages[0].images.size()), 1);
}

void PlatformTests::account_validation_data()
{
    QTest::addColumn<QString>("url");
    QTest::addColumn<QString>("email");
    QTest::addColumn<bool>("valid");
    QTest::newRow("https") << "https://git.example.invalid/me/notes.git" << "a@example.invalid" << true;
    QTest::newRow("loopback") << "http://127.0.0.1:8080/notes.git" << "a@example.invalid" << true;
    QTest::newRow("plain http") << "http://git.example.invalid/notes.git" << "a@example.invalid" << false;
    QTest::newRow("ssh") << "git@git.example.invalid:me/notes.git" << "a@example.invalid" << false;
    QTest::newRow("token inside") << "https://me:secret@git.example.invalid/notes.git" << "a@example.invalid" << false;
    QTest::newRow("no path") << "https://git.example.invalid/" << "a@example.invalid" << false;
    QTest::newRow("no email") << "https://git.example.invalid/me/notes.git" << "" << false;
    QTest::newRow("empty") << "" << "a@example.invalid" << false;
}

void PlatformTests::account_validation()
{
    QFETCH(QString, url);
    QFETCH(QString, email);
    QFETCH(bool, valid);
    QCOMPARE(!account_problem({ url, "me", "Quill Test", email }).has_value(), valid);
}

void PlatformTests::account_is_saved_without_token()
{
    QTemporaryDir dir;
    FakeGit git;
    const QString url = "https://git.example.invalid/me/notes.git";
    {
        auto sync = sync_with(&git, dir, dir.filePath("work"));
        QVERIFY(sync->account_supported());
        QVERIFY(!sync->saveAccount("nonsense", "me", "secret", "Quill Test", "a@example.invalid").isEmpty());
        QVERIFY(git.token.isEmpty());
        QCOMPARE(sync->saveAccount(" " + url, "me", " secret ", "Quill Test", "a@example.invalid"), QString());
        QCOMPARE(git.token, QString("secret"));
        QCOMPARE(sync->saveAccount(url, "me", "", "Quill Test", "a@example.invalid"), QString());
        QCOMPARE(git.token, QString("secret"));
    }
    for (const QFileInfo& file : QDir(dir.path()).entryInfoList(QDir::Files))
        QVERIFY(!bytes_of(file.filePath()).contains("secret"));
    git.account = {};
    auto sync = sync_with(&git, dir, dir.filePath("work"));
    QCOMPARE(git.account.remote_url, url);
    QCOMPARE(sync->author_name(), QString("Quill Test"));
    QVERIFY(sync->has_token());
    sync->forgetToken();
    QVERIFY(!sync->has_token());
    QVERIFY(!SyncFolder(dir.filePath("settings.json")).account_supported());
}

void PlatformTests::account_sync_fetches_before_push()
{
    QTemporaryDir dir;
    const QString work = dir.filePath("work");
    QVERIFY(QDir().mkpath(work + "/.git"));
    FakeGit git;
    auto sync = sync_with(&git, dir, work);
    QSignalSpy synced(sync.get(), &SyncFolder::synced);
    sync->syncNow();
    QTRY_COMPARE(synced.count(), 1);
    QCOMPARE(git.steps, QStringList({ "add", "diff", "fetch", "push" }));
    git.steps.clear();
    git.outcomes["diff"] = { true, QByteArray("a.quill"), {} };
    sync->syncNow();
    QTRY_COMPARE(synced.count(), 2);
    QCOMPARE(git.steps, QStringList({ "add", "diff", "commit", "fetch", "push" }));
}

void PlatformTests::remote_changes_reload_open_tabs()
{
    QTemporaryDir dir;
    const QString work = dir.filePath("work");
    QVERIFY(QDir().mkpath(work + "/.git"));
    QVERIFY(write_bytes(work + "/a.quill", notebook_bytes(1)));
    QVERIFY(write_bytes(work + "/b.quill", notebook_bytes(1)));
    FakeGit git;
    git.outcomes["fetch"] = { true, "remote-changes", {} };
    git.outcomes["integrate"] = { true, QByteArray("Ma.quill\0Cb (conflict 2030-01-02).quill", 40), {} };
    git.while_integrating = [&work] { write_bytes(work + "/a.quill", notebook_bytes(3)); };
    auto sync = sync_with(&git, dir, work);
    TabsModel tabs(nullptr, { dir.filePath("recent.json"), dir.path() }, {});
    tabs.set_sync_folder_inplace(sync.get());
    QVERIFY(tabs.open(work + "/a.quill"));
    QVERIFY(tabs.open(work + "/b.quill"));
    QSignalSpy synced(sync.get(), &SyncFolder::synced);
    sync->syncNow();
    QTRY_COMPARE(synced.count(), 1);
    QCOMPARE(git.steps, QStringList({ "add", "diff", "fetch", "integrate", "push" }));
    QCOMPARE(tabs.backendAt(0)->store()->page_count(), 3);
    QCOMPARE(tabs.backendAt(1)->store()->page_count(), 1);
    QVERIFY(tabs.current()->status_message().contains("b (conflict 2030-01-02).quill"));
}

void PlatformTests::unsaved_ink_is_flushed_before_integrating()
{
    QTemporaryDir dir;
    const QString work = dir.filePath("work");
    QVERIFY(QDir().mkpath(work + "/.git"));
    QVERIFY(write_bytes(work + "/a.quill", notebook_bytes(1)));
    const QByteArray before = bytes_of(work + "/a.quill");
    FakeGit git;
    git.outcomes["fetch"] = { true, "remote-changes", {} };
    QByteArray seen;
    git.while_integrating = [&] { seen = bytes_of(work + "/a.quill"); };
    auto sync = sync_with(&git, dir, work);
    TabsModel tabs(nullptr, { dir.filePath("recent.json"), dir.path() }, {});
    tabs.set_sync_folder_inplace(sync.get());
    QVERIFY(tabs.open(work + "/a.quill"));
    tabs.current()->store()->set_autosave_delay_inplace(60000);
    tabs.current()->store()->add_stroke_inplace(0, dot_stroke());
    QSignalSpy synced(sync.get(), &SyncFolder::synced);
    sync->syncNow();
    QTRY_COMPARE(synced.count(), 1);
    QVERIFY(!seen.isEmpty() && seen != before);
    QCOMPARE(int(tabs.current()->store()->document().pages[0].strokes.size()), 1);
}

void PlatformTests::connecting_runs_every_step()
{
    QTemporaryDir dir;
    FakeGit git;
    git.outcomes["fetch"] = { true, "remote-changes", {} };
    auto sync = sync_with(&git, dir, dir.filePath("work"));
    QSignalSpy synced(sync.get(), &SyncFolder::synced);
    sync->connectRemote();
    QVERIFY(git.steps.isEmpty());
    QCOMPARE(sync->saveAccount("https://git.example.invalid/n.git", "", "secret", "Quill Test", "a@example.invalid"), QString());
    sync->connectRemote();
    QVERIFY(sync->connecting());
    QCOMPARE(sync->state(), int(SyncFolder::Syncing));
    QTRY_COMPARE(synced.count(), 1);
    QVERIFY(!sync->connecting());
    QCOMPARE(git.steps, QStringList({ "connect", "add", "diff", "fetch", "integrate", "push" }));
}

void PlatformTests::quiet_sync_reports_no_failure()
{
    QTemporaryDir dir;
    const QString work = dir.filePath("work");
    QVERIFY(QDir().mkpath(work + "/.git"));
    FakeGit git;
    git.outcomes["fetch"] = { false, {}, "offline" };
    auto sync = sync_with(&git, dir, work);
    QSignalSpy failed(sync.get(), &SyncFolder::failed);
    sync->syncQuietly();
    QTRY_COMPARE(sync->state(), int(SyncFolder::Failed));
    QCOMPARE(failed.count(), 0);
    QCOMPARE(sync->last_error(), QString("Sync failed: offline"));
    sync->syncNow();
    QTRY_COMPARE(failed.count(), 1);
}

void PlatformTests::editing_during_merge_saves_afterwards()
{
    const auto scene = merge_scene();
    scene->sync->syncNow();
    QVERIFY(merge_started(*scene));
    scene->store()->add_stroke_inplace(0, dot_stroke());
    QVERIFY(scene->store()->flush());
    QCOMPARE(scene->strokes_on_disk(), 0);
    QCOMPARE(scene->journals().size(), 1);
    QVERIFY(sync_done(*scene));
    QCOMPARE(scene->strokes_on_disk(), 1);
    QCOMPARE(scene->files(), QStringList({ "a.quill" }));
    QVERIFY(scene->journals().isEmpty());
    QCOMPARE(int(scene->store()->document().pages[0].strokes.size()), 1);
    QVERIFY(scene->store()->can_undo());
}

void PlatformTests::editing_during_merge_keeps_both_versions()
{
    const auto scene = merge_scene();
    scene->git.while_integrating = [note = scene->note] { write_bytes(note, notebook_bytes(3)); };
    scene->sync->syncNow();
    QVERIFY(merge_started(*scene));
    scene->store()->add_stroke_inplace(0, dot_stroke());
    QVERIFY(sync_done(*scene));
    QCOMPARE(scene->files(), QStringList({ copy_name("a"), "a.quill" }));
    QCOMPARE(scene->strokes_on_disk(), 1);
    QCOMPARE(scene->pages_on_disk(), 1);
    QCOMPARE(bytes_of(scene->work + "/" + copy_name("a")), notebook_bytes(3));
    QCOMPARE(scene->store()->page_count(), 1);
    QVERIFY(scene->tabs->current()->status_message().contains(copy_name("a")));
}

void PlatformTests::failed_merge_still_saves()
{
    const auto scene = merge_scene();
    scene->git.outcomes["integrate"] = { false, {}, "broken" };
    scene->sync->syncNow();
    QVERIFY(merge_started(*scene));
    scene->store()->add_stroke_inplace(0, dot_stroke());
    QTRY_COMPARE(scene->sync->state(), int(SyncFolder::Failed));
    QCOMPARE(scene->strokes_on_disk(), 1);
    QVERIFY(scene->journals().isEmpty());
}

void PlatformTests::tab_closed_and_reopened_during_merge()
{
    const auto scene = merge_scene();
    scene->sync->syncNow();
    QVERIFY(merge_started(*scene));
    scene->store()->add_stroke_inplace(0, dot_stroke());
    scene->tabs->closeCurrent();
    QVERIFY(scene->tabs->open(scene->note));
    QCOMPARE(int(scene->store()->document().pages[0].strokes.size()), 1);
    scene->tabs->closeCurrent();
    QVERIFY(sync_done(*scene));
    QCOMPARE(scene->strokes_on_disk(), 1);
}

void PlatformTests::reload_waits_for_the_pen()
{
    const auto scene = merge_scene();
    bool drawing = true;
    scene->store()->set_edit_probe_inplace([&drawing] { return drawing; });
    scene->git.while_integrating = [note = scene->note] { write_bytes(note, notebook_bytes(3)); };
    scene->sync->syncNow();
    QVERIFY(sync_done(*scene));
    QCOMPARE(scene->store()->page_count(), 1);
    scene->store()->add_stroke_inplace(0, dot_stroke());
    drawing = false;
    QTRY_COMPARE(scene->files().size(), 2);
    QCOMPARE(scene->strokes_on_disk(), 1);
    QCOMPARE(int(scene->store()->document().pages[0].strokes.size()), 1);
}

void PlatformTests::ink_survives_a_kill_during_merge_data()
{
    QTest::addColumn<bool>("changed_remotely");
    QTest::newRow("remote unchanged") << false;
    QTest::newRow("remote changed") << true;
}

void PlatformTests::ink_survives_a_kill_during_merge()
{
    QFETCH(bool, changed_remotely);
    const auto scene = merge_scene();
    scene->sync->syncNow();
    QVERIFY(merge_started(*scene));
    scene->store()->add_stroke_inplace(0, dot_stroke());
    QVERIFY(scene->tabs->saveSession());
    scene->tabs->flushAll();
    scene->sync->disconnect(scene->tabs.get());
    QVERIFY(sync_done(*scene));
    if (changed_remotely)
        QVERIFY(write_bytes(scene->note, notebook_bytes(3)));
    QCOMPARE(scene->strokes_on_disk(), 0);
    scene->reopened_inplace();
    QCOMPARE(scene->strokes_on_disk(), 1);
    QCOMPARE(int(scene->store()->document().pages[0].strokes.size()), 1);
    QCOMPARE(scene->files().size(), changed_remotely ? 2 : 1);
    QVERIFY(scene->journals().isEmpty());
}

void PlatformTests::gui_stays_responsive_during_merge()
{
    const auto scene = merge_scene();
    scene->git.merge_ms = 700;
    qint64 longest = 0;
    int ticks = 0;
    QElapsedTimer since;
    QTimer ticker;
    connect(&ticker, &QTimer::timeout, this, [&] {
        longest = std::max(longest, since.restart());
        ++ticks;
    });
    scene->sync->syncNow();
    QVERIFY(merge_started(*scene));
    since.start();
    ticker.start(10);
    QVERIFY(sync_done(*scene));
    QVERIFY2(longest < 350, qPrintable(QString("blocked for %1 ms").arg(longest)));
    QVERIFY(ticks > 15);
}

void PlatformTests::settling_twice_makes_one_copy()
{
    QTemporaryDir dir;
    const QString note = dir.filePath("paper.pdf.quill");
    QVERIFY(write_bytes(dir.filePath("paper.pdf"), "%PDF"));
    QVERIFY(write_bytes(note, "remote"));
    const HeldSave save { note, content_stamp(dir.filePath("missing")), "local" };
    const auto parsed = parse_held_save(serialize_held_save(save));
    QVERIFY(parsed && parsed->target == note && parsed->bytes == "local");
    QVERIFY(!parse_held_save("garbage"));
    QVERIFY(!settle_save(save, "2030-01-02").error);
    QCOMPARE(bytes_of(dir.filePath("paper (conflict 2030-01-02).pdf.quill")), QByteArray("remote"));
    QCOMPARE(bytes_of(dir.filePath("paper (conflict 2030-01-02).pdf")), QByteArray("%PDF"));
    QVERIFY(settle_save(save, "2030-01-02").conflict_copy.isEmpty());
    QVERIFY(write_bytes(note, "remote"));
    settle_save(save, "2030-01-02");
    QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(), 4);
    QVERIFY(write_bytes(note, "newer"));
    settle_save(save, "2030-01-02");
    QCOMPARE(bytes_of(dir.filePath("paper (conflict 2030-01-02 2).pdf.quill")), QByteArray("newer"));
    QCOMPARE(bytes_of(note), QByteArray("local"));
}

void PlatformTests::platform_qml_loads()
{
    QTemporaryDir dir;
    const BrowserPlaces places = places_in(dir);
    for (int i = 0; i < 40; ++i)
        QVERIFY(write_bytes(places.root + QString("/Documents/note %1.quill").arg(i), "{}"));
    FileBrowser browser(places);
    StorageAccess storage({ [] { return false; }, [] { } });
    FakeGit git;
    auto sync = sync_with(&git, dir, dir.filePath("work"));
    QQmlEngine engine;
    QStringList warnings;
    connect(&engine, &QQmlEngine::warnings, this, [&warnings](const QList<QQmlError>& errors) {
        for (const QQmlError& error : errors)
            warnings.append(error.toString());
    });
    engine.rootContext()->setContextProperty("fileBrowser", &browser);
    engine.rootContext()->setContextProperty("storageAccess", &storage);
    engine.rootContext()->setContextProperty("syncFolder", sync.get());
    for (const char* name : { "FileBrowser", "SyncAccount", "StorageAccessNotice" }) {
        QQmlComponent component(&engine, QUrl(QString("qrc:/%1.qml").arg(name)));
        const auto gpu = make_gpu_window({ 930, 1240 });
        const std::unique_ptr<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto* item = qobject_cast<QQuickItem*>(object.get());
        item->setParentItem(gpu->window.contentItem());
        item->setSize({ 930, item->implicitHeight() > 0 ? item->implicitHeight() : 1240 });
        browser.open_document_inplace();
        save_shot(*gpu, name);
        browser.save_notebook_inplace(places.root + "/Documents", "note 3.quill");
        browser.save();
        save_shot(*gpu, QString(name) + "-overwrite");
        browser.cancel();
    }
    QCOMPARE(warnings, QStringList());
}
