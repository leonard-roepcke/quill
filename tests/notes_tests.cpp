#include "notes_tests.h"

#include "../src/backend.h"
#include "../src/colormemory.h"
#include "../src/documentstore.h"
#include "../src/exporter.h"
#include "../src/pdfengine.h"
#include "../src/storage.h"
#include "../src/syncfolder.h"
#include "../src/tabsmodel.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

namespace {

struct GitResult {
    int exit_code = -1;
    QString output;
};

GitResult git(const QString& directory, const QStringList& arguments)
{
    QProcess process;
    process.setWorkingDirectory(directory);
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start("git", arguments);
    process.waitForFinished(20000);
    return { process.exitCode(), QString::fromUtf8(process.readAll()).trimmed() };
}

bool write_bytes(const QString& path, const QByteArray& bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QByteArray file_hash(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
}

Document pdf_like_document(const std::vector<QSizeF>& sizes)
{
    return document_from_pdf_sizes("/nonexistent/source.pdf", sizes);
}

std::unique_ptr<DocumentStore> store_with(Document document)
{
    auto store = std::make_unique<DocumentStore>();
    store->set_autosave_delay_inplace(60000);
    store->reset_inplace(std::move(document));
    return store;
}

Stroke dot_stroke()
{
    Stroke stroke;
    stroke.points = { { 10, 10, 1 }, { 20, 20, 1 } };
    return stroke;
}

bool make_repo_with_remote(const QString& root)
{
    const QString remote = root + "/remote.git";
    const QString work = root + "/work";
    QDir().mkpath(work);
    const bool ok = git(root, { "init", "-q", "--bare", "-b", "main", remote }).exit_code == 0
        && git(work, { "init", "-q", "-b", "main" }).exit_code == 0
        && write_bytes(work + "/README", "notes\n")
        && git(work, { "add", "-A" }).exit_code == 0
        && git(work, { "commit", "-q", "-m", "init" }).exit_code == 0
        && git(work, { "remote", "add", "origin", remote }).exit_code == 0;
    return ok && git(work, { "push", "-q", "-u", "origin", "main" }).exit_code == 0;
}

QString remote_subject(const QString& root)
{
    return git(root, { "--git-dir", root + "/remote.git", "log", "-1", "--format=%s", "main" }).output;
}

std::unique_ptr<SyncFolder> sync_in(const QTemporaryDir& dir, const QString& folder, int debounce_ms)
{
    auto sync = std::make_unique<SyncFolder>(dir.filePath("settings.json"));
    sync->set_sync_on_exit_inplace(false);
    sync->set_debounce_inplace(debounce_ms);
    sync->setFolder(folder);
    return sync;
}

}

void NotesTests::initTestCase()
{
    static QTemporaryDir config_dir;
    const QString config = config_dir.filePath("gitconfig");
    QVERIFY(write_bytes(config, "[user]\n\tname = Quill Test\n\temail = test@example.invalid\n[commit]\n\tgpgsign = false\n"));
    qputenv("GIT_CONFIG_GLOBAL", QFile::encodeName(config));
    qputenv("GIT_CONFIG_NOSYSTEM", "1");
}

void NotesTests::color_normalization()
{
    QCOMPARE(normalized_color("#FFAA00"), QString("#ffaa00"));
    QCOMPARE(normalized_color(" ffaa00 "), QString("#ffaa00"));
    QCOMPARE(normalized_color("#abc"), QString("#aabbcc"));
    QCOMPARE(normalized_color("red"), QString("#ff0000"));
    QVERIFY(normalized_color("#12345").isEmpty());
    QVERIFY(normalized_color("nope").isEmpty());
}

void NotesTests::recent_colors_move_to_front_dedupe_and_cap()
{
    QStringList recent;
    for (const auto* color : { "#111111", "#222222", "#333333", "#444444", "#555555" })
        recent = with_recent_color(recent, color);
    QCOMPARE(recent, QStringList({ "#555555", "#444444", "#333333", "#222222", "#111111" }));
    recent = with_recent_color(recent, "#333333");
    QCOMPARE(recent, QStringList({ "#333333", "#555555", "#444444", "#222222", "#111111" }));
    recent = with_recent_color(recent, "#ABCDEF");
    QCOMPARE(recent.size(), recent_color_limit);
    QCOMPARE(recent.first(), QString("#abcdef"));
    QVERIFY(!recent.contains("#111111"));
    QCOMPARE(with_recent_color(recent, "garbage"), recent);
}

void NotesTests::tool_colors_are_remembered_per_tool()
{
    QStringList tools = with_tool_color({}, 1, "#ffe14d");
    QCOMPARE(tools, QStringList({ "", "#ffe14d" }));
    tools = with_tool_color(tools, 0, "#1F5FD6");
    QCOMPARE(tools, QStringList({ "#1f5fd6", "#ffe14d" }));
    QCOMPARE(with_tool_color(tools, -1, "#000000"), tools);
    QCOMPARE(with_tool_color(tools, 0, "zzz"), tools);
}

void NotesTests::color_memory_persists()
{
    QTemporaryDir dir;
    const QString path = dir.filePath("state/colors.json");
    {
        ColorMemory memory(path);
        QSignalSpy changed(&memory, &ColorMemory::changed);
        memory.addRecent("#123456");
        memory.addRecent("#654321");
        memory.addRecent("#123456");
        memory.setToolColor(1, "#7ce38b");
        QCOMPARE(changed.count(), 4);
        QCOMPARE(memory.toolColor(0, "#111111"), QString("#111111"));
    }
    ColorMemory reloaded(path);
    QCOMPARE(reloaded.recent_colors(), QStringList({ "#123456", "#654321" }));
    QCOMPARE(reloaded.toolColor(1, "#000000"), QString("#7ce38b"));
    QCOMPARE(deserialize_color_state("{\"recent\":[\"#1\",\"#aaaaaa\",\"#aaaaaa\"]}").recent, QStringList({ "#aaaaaa" }));
}

void NotesTests::inserted_page_matches_current_size()
{
    auto store = store_with(pdf_like_document({ { 600, 800 }, { 842, 595 } }));
    store->insertBlankPage(1, int(PageTemplate::Grid));
    QCOMPARE(store->page_count(), 3);
    const Page& inserted = store->document().pages[2];
    QCOMPARE(inserted.pdf_index, -1);
    QCOMPARE(inserted.page_template, PageTemplate::Grid);
    QCOMPARE(inserted.width_pt, 842.0f);
    QCOMPARE(inserted.height_pt, 595.0f);
    store->insertBlankPage(0, int(PageTemplate::Lined));
    QCOMPARE(store->document().pages[1].width_pt, 600.0f);
    QCOMPARE(store->document().pages[2].pdf_index, 1);
    const Page empty_reference = inserted_page_after(Document {}, 0, PageTemplate::Blank);
    QCOMPARE(empty_reference.width_pt, 595.0f);
    QCOMPARE(empty_reference.height_pt, 842.0f);
}

void NotesTests::delete_page_only_for_blank_pages_with_undo()
{
    auto store = store_with(pdf_like_document({ { 600, 800 }, { 600, 800 } }));
    store->insertBlankPage(0, int(PageTemplate::Lined));
    QVERIFY(store->add_stroke_inplace(1, dot_stroke()) != 0);
    QVERIFY(!store->canDeletePage(0));
    QVERIFY(!store->canDeletePage(2));
    QVERIFY(store->canDeletePage(1));
    store->deletePage(0);
    QCOMPARE(store->page_count(), 3);
    QSignalSpy pages_changed(store.get(), &DocumentStore::pagesChanged);
    store->deletePage(1);
    QCOMPARE(store->page_count(), 2);
    QCOMPARE(store->document().pages[1].pdf_index, 1);
    QCOMPARE(pages_changed.count(), 1);
    store->undo();
    QCOMPARE(store->page_count(), 3);
    QCOMPARE(store->document().pages[1].pdf_index, -1);
    QCOMPARE(store->document().pages[1].page_template, PageTemplate::Lined);
    QCOMPARE(int(store->document().pages[1].strokes.size()), 1);
    store->redo();
    QCOMPARE(store->page_count(), 2);
    auto notebook = store_with(new_notebook({}, PageTemplate::Blank));
    QVERIFY(!notebook->canDeletePage(0));
    notebook->insertBlankPage(0, int(PageTemplate::Grid));
    QVERIFY(notebook->canDeletePage(0));
    notebook->deletePage(0);
    QCOMPARE(notebook->page_count(), 1);
    QCOMPARE(notebook->document().pages[0].page_template, PageTemplate::Grid);
}

void NotesTests::export_keeps_inserted_page_order()
{
    QTemporaryDir dir;
    Document source = new_notebook(dir.filePath("source.quill"), PageTemplate::Blank);
    source.pages[0].width_pt = 300;
    source.pages[0].height_pt = 400;
    source.pages.push_back(source.pages[0]);
    source.pages[1].width_pt = 500;
    source.pages[1].height_pt = 250;
    const QString pdf = dir.filePath("source.pdf");
    QVERIFY(!export_pdf(source, pdf));
    const auto info = load_pdf_info(pdf);
    QVERIFY(info);
    auto store = store_with(document_from_pdf_sizes(pdf, info->page_sizes_pt));
    store->insertBlankPage(0, int(PageTemplate::Grid));
    store->insertBlankPage(2, int(PageTemplate::Lined));
    QCOMPARE(store->page_count(), 4);
    const QString out = dir.filePath("out.pdf");
    QVERIFY(!export_pdf(store->document(), out));
    const auto exported = load_pdf_info(out);
    QVERIFY(exported);
    const std::vector<QSizeF> expected { { 300, 400 }, { 300, 400 }, { 500, 250 }, { 500, 250 } };
    QCOMPARE(exported->page_sizes_pt.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i)
        QCOMPARE(exported->page_sizes_pt[i].toSize(), expected[i].toSize());
}

void NotesTests::commit_message_lists_files()
{
    QCOMPARE(commit_message_for({}), QString("notes: update"));
    QCOMPARE(commit_message_for({ "a/b.quill", "b.quill", "c.pdf" }), QString("notes: b.quill, c.pdf"));
    QCOMPARE(commit_message_for({ "1.quill", "2.quill", "3.quill", "4.quill", "5.quill" }),
        QString("notes: 1.quill, 2.quill, 3.quill +2 more"));
    QCOMPARE(split_nul_list(QByteArray("a.quill\0dir/b c.pdf\0", 20)), QStringList({ "a.quill", "dir/b c.pdf" }));
    QCOMPARE(last_line("hint\nerror: boom\n\n"), QString("error: boom"));
}

void NotesTests::sync_ignores_non_git_folder()
{
    QTemporaryDir dir;
    const QString folder = dir.filePath("plain");
    auto sync = sync_in(dir, folder, 10);
    QVERIFY(QFileInfo(folder).isDir());
    QVERIFY(!sync->is_git());
    QVERIFY(write_bytes(folder + "/note.quill", "{}"));
    QSignalSpy state_changed(sync.get(), &SyncFolder::stateChanged);
    sync->noteSaved();
    sync->syncNow();
    QTest::qWait(100);
    QCOMPARE(state_changed.count(), 0);
    QCOMPARE(sync->state(), int(SyncFolder::Idle));
    QVERIFY(!QFileInfo::exists(folder + "/.git"));
}

void NotesTests::sync_commits_and_pushes_after_debounce()
{
    QTemporaryDir dir;
    QVERIFY(make_repo_with_remote(dir.path()));
    const QString work = dir.filePath("work");
    auto sync = sync_in(dir, work, 300);
    QVERIFY(sync->is_git());
    QSignalSpy synced(sync.get(), &SyncFolder::synced);
    QSignalSpy failed(sync.get(), &SyncFolder::failed);
    QVERIFY(write_bytes(work + "/Lecture 1.quill", "{}"));
    sync->noteSaved();
    QCOMPARE(sync->state(), int(SyncFolder::Pending));
    QTest::qWait(100);
    QVERIFY(write_bytes(work + "/paper.pdf", "%PDF"));
    sync->noteSaved();
    QTest::qWait(150);
    QCOMPARE(remote_subject(dir.path()), QString("init"));
    QTRY_COMPARE_WITH_TIMEOUT(synced.count(), 1, 15000);
    QCOMPARE(failed.count(), 0);
    QCOMPARE(sync->state(), int(SyncFolder::Synced));
    QCOMPARE(remote_subject(dir.path()), QString("notes: Lecture 1.quill, paper.pdf"));
    QVERIFY(git(work, { "status", "--porcelain" }).output.isEmpty());
    sync->syncNow();
    QTRY_COMPARE_WITH_TIMEOUT(synced.count(), 2, 15000);
    QCOMPARE(git(work, { "rev-list", "--count", "HEAD" }).output, QString("2"));
}

void NotesTests::sync_reports_push_failure()
{
    QTemporaryDir dir;
    QVERIFY(make_repo_with_remote(dir.path()));
    const QString work = dir.filePath("work");
    QVERIFY(git(work, { "remote", "set-url", "origin", dir.filePath("missing.git") }).exit_code == 0);
    auto sync = sync_in(dir, work, 50);
    QSignalSpy failed(sync.get(), &SyncFolder::failed);
    QVERIFY(write_bytes(work + "/note.quill", "{}"));
    sync->noteSaved();
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 15000);
    QVERIFY(failed.first().first().toString().startsWith("Sync failed:"));
    QCOMPARE(sync->state(), int(SyncFolder::Failed));
    QVERIFY(!sync->last_error().isEmpty());
    QCOMPARE(git(work, { "log", "-1", "--format=%s" }).output, QString("notes: note.quill"));
    QVERIFY(git(work, { "remote", "set-url", "origin", dir.filePath("remote.git") }).exit_code == 0);
    QSignalSpy synced(sync.get(), &SyncFolder::synced);
    sync->syncNow();
    QTRY_COMPARE_WITH_TIMEOUT(synced.count(), 1, 15000);
    QCOMPARE(remote_subject(dir.path()), QString("notes: note.quill"));
}

void NotesTests::sync_folder_setting_persists()
{
    QTemporaryDir dir;
    const QString settings = dir.filePath("settings.json");
    QCOMPARE(load_sync_folder(settings), default_notebook_directory());
    {
        SyncFolder sync(settings);
        QSignalSpy changed(&sync, &SyncFolder::folderChanged);
        sync.setFolder(dir.filePath("notes") + "/");
        QCOMPARE(changed.count(), 1);
        sync.setFolder(dir.filePath("notes"));
        QCOMPARE(changed.count(), 1);
    }
    QCOMPARE(SyncFolder(settings).folder(), dir.filePath("notes"));
    QVERIFY(save_sync_folder(settings, "~/Somewhere") == std::nullopt);
    QCOMPARE(load_sync_folder(settings), QDir::homePath() + "/Somewhere");
}

void NotesTests::import_copies_pdf_and_keeps_original()
{
    QTemporaryDir dir;
    const QString folder = dir.filePath("notes");
    const QString original = dir.filePath("downloads/paper.pdf");
    QVERIFY(write_bytes(original, "%PDF-1.4 one"));
    const QByteArray before = file_hash(original);
    QVERIFY(should_import_pdf(original, folder));
    const ImportResult first = import_pdf_into(original, folder);
    QVERIFY(first.error.isEmpty());
    QCOMPARE(first.path, folder + "/paper.pdf");
    QCOMPARE(file_hash(first.path), before);
    QCOMPARE(file_hash(original), before);
    QVERIFY(!should_import_pdf(first.path, folder));
    QCOMPARE(import_pdf_into(original, folder).path, first.path);
    const QString other = dir.filePath("elsewhere/paper.pdf");
    QVERIFY(write_bytes(other, "%PDF-1.4 two"));
    QCOMPARE(import_pdf_into(other, folder).path, folder + "/paper 2.pdf");
    const QString annotated = dir.filePath("legacy/old.pdf");
    QVERIFY(write_bytes(annotated, "%PDF"));
    QVERIFY(write_bytes(sidecar_path_for(annotated), "{}"));
    QVERIFY(!should_import_pdf(annotated, folder));
    QVERIFY(!should_import_pdf(dir.filePath("note.quill"), folder));
    QVERIFY(!QFileInfo::exists(sidecar_path_for(original)));
}

void NotesTests::backend_uses_sync_folder()
{
    QTemporaryDir dir;
    auto sync = sync_in(dir, dir.filePath("notes"), 60000);
    Backend backend(nullptr, { dir.filePath("recent.json"), dir.filePath("unused") });
    backend.set_sync_folder_inplace(sync.get());
    QVERIFY(backend.createNotebook(dir.filePath("notes/a.quill"), int(PageTemplate::Lined)));
    QCOMPARE(QFileInfo(backend.document_path()).absolutePath(), dir.filePath("notes"));
    Document source = new_notebook(dir.filePath("x.quill"), PageTemplate::Blank);
    const QString original = dir.filePath("downloads/slides.pdf");
    QDir().mkpath(dir.filePath("downloads"));
    QVERIFY(!export_pdf(source, original));
    const QByteArray before = file_hash(original);
    QVERIFY(backend.open(original));
    QCOMPARE(backend.document_path(), dir.filePath("notes/slides.pdf"));
    QCOMPARE(backend.store()->document().pdf_path, dir.filePath("notes/slides.pdf"));
    backend.store()->add_stroke_inplace(0, dot_stroke());
    QVERIFY(backend.store()->flush());
    QVERIFY(QFileInfo::exists(dir.filePath("notes/slides.pdf.quill")));
    QVERIFY(!QFileInfo::exists(sidecar_path_for(original)));
    QCOMPARE(file_hash(original), before);
    QVERIFY(!QFileInfo::exists(dir.filePath("unused")));
}

void NotesTests::every_tab_uses_sync_folder()
{
    QTemporaryDir dir;
    QVERIFY(make_repo_with_remote(dir.path()));
    const QString work = dir.filePath("work");
    auto sync = sync_in(dir, work, 60000);
    QVERIFY(sync->is_git());
    TabsModel tabs(nullptr, { dir.filePath("recent.json"), dir.filePath("unused") }, {});
    tabs.set_sync_folder_inplace(sync.get());
    QVERIFY(tabs.current()->createNotebook(work + "/a.quill", int(PageTemplate::Blank)));
    QCOMPARE(tabs.newTab(), 1);
    QVERIFY(tabs.current()->createNotebook(work + "/b.quill", int(PageTemplate::Grid)));
    QCOMPARE(QFileInfo(tabs.backendAt(1)->document_path()).absolutePath(), work);
    tabs.newTab();
    Document source = new_notebook(dir.filePath("x.quill"), PageTemplate::Blank);
    const QString original = dir.filePath("downloads/paper.pdf");
    QDir().mkpath(dir.filePath("downloads"));
    QVERIFY(!export_pdf(source, original));
    QVERIFY(tabs.open(original));
    QCOMPARE(tabs.count(), 3);
    QCOMPARE(tabs.current()->document_path(), work + "/paper.pdf");
    QCOMPARE(sync->state(), int(SyncFolder::Idle));
    tabs.backendAt(1)->store()->add_stroke_inplace(0, dot_stroke());
    QVERIFY(tabs.backendAt(1)->store()->flush());
    QCOMPARE(sync->state(), int(SyncFolder::Pending));
    QVERIFY(!QFileInfo::exists(dir.filePath("unused")));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}
