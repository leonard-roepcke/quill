#include "core_tests.h"

#include "../src/backend.h"
#include "../src/cli.h"
#include "../src/documentstore.h"
#include "../src/geometry.h"
#include "../src/storage.h"
#include "../src/theme.h"
#include "../src/translator.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

namespace {

QByteArray two_page_pdf_bytes()
{
    const QList<QByteArray> objects { "<< /Type /Catalog /Pages 2 0 R >>", "<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] >>", "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] >>" };
    QByteArray pdf = "%PDF-1.4\n";
    QByteArray xref = "xref\n0 5\n0000000000 65535 f \n";
    for (int i = 0; i < objects.size(); ++i) {
        xref += QByteArray::number(pdf.size()).rightJustified(10, '0') + " 00000 n \n";
        pdf += QByteArray::number(i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
    }
    const QByteArray start = QByteArray::number(pdf.size());
    return pdf + xref + "trailer\n<< /Size 5 /Root 1 0 R >>\nstartxref\n" + start + "\n%%EOF\n";
}

const QByteArray two_page_pdf = two_page_pdf_bytes();

bool write_bytes(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QByteArray read_bytes(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

Stroke line_stroke(QPointF from, QPointF to, float width = 2.0f, int samples = 5)
{
    Stroke stroke;
    stroke.width = width;
    for (int i = 0; i < samples; ++i) {
        const double along = samples == 1 ? 0.0 : double(i) / (samples - 1);
        const QPointF point = from + (to - from) * along;
        stroke.points.push_back({ float(point.x()), float(point.y()), 0.5f + 0.1f * float(i) });
    }
    return stroke;
}

Stroke with_id(Stroke stroke, std::uint64_t id)
{
    stroke.id = id;
    return stroke;
}

Document sample_document(const QString& sidecar)
{
    Document document = new_notebook(sidecar, PageTemplate::Lined);
    document.pages.push_back(blank_page(PageTemplate::Grid));
    Stroke pen = with_id(line_stroke({ 10, 10 }, { 100, 50 }), 1);
    pen.argb = 0xff1f5fd6;
    Stroke marker = with_id(line_stroke({ 20, 200 }, { 300, 200 }, 14.0f), 2);
    marker.kind = StrokeKind::Highlighter;
    marker.argb = 0xffffe14d;
    document.pages[0].strokes = { pen, marker };
    document.pages[1].strokes = { with_id(line_stroke({ 1.25, 2.5 }, { 3.75, 4.0 }), 7) };
    document.next_stroke_id = 8;
    return document;
}

bool same_points(const std::vector<InkPoint>& first, const std::vector<InkPoint>& second)
{
    if (first.size() != second.size())
        return false;
    for (std::size_t i = 0; i < first.size(); ++i) {
        const bool equal = first[i].x == second[i].x && first[i].y == second[i].y && first[i].pressure == second[i].pressure;
        if (!equal)
            return false;
    }
    return true;
}

bool same_stroke(const Stroke& first, const Stroke& second)
{
    return first.id == second.id && first.kind == second.kind && first.argb == second.argb
        && first.width == second.width && same_points(first.points, second.points);
}

bool same_document(const Document& first, const Document& second)
{
    if (first.pages.size() != second.pages.size() || first.next_stroke_id != second.next_stroke_id)
        return false;
    for (std::size_t i = 0; i < first.pages.size(); ++i) {
        const Page& left = first.pages[i];
        const Page& right = second.pages[i];
        const bool page_equal = left.pdf_index == right.pdf_index && left.page_template == right.page_template
            && left.width_pt == right.width_pt && left.height_pt == right.height_pt
            && left.strokes.size() == right.strokes.size();
        if (!page_equal)
            return false;
        for (std::size_t stroke = 0; stroke < left.strokes.size(); ++stroke)
            if (!same_stroke(left.strokes[stroke], right.strokes[stroke]))
                return false;
    }
    return true;
}

std::vector<std::uint64_t> stroke_ids(const Page& page)
{
    std::vector<std::uint64_t> ids;
    for (const auto& stroke : page.strokes)
        ids.push_back(stroke.id);
    return ids;
}

std::unique_ptr<DocumentStore> store_with(Document document)
{
    auto store = std::make_unique<DocumentStore>();
    store->reset_inplace(std::move(document));
    return store;
}

}

void CoreTests::points_roundtrip_through_base64()
{
    const std::vector<InkPoint> points { { 1.5f, -2.25f, 0.125f }, { 1e6f, 3.0e-3f, 1.0f } };
    QVERIFY(same_points(decode_points(encode_points(points)), points));
    QVERIFY(decode_points(encode_points({})).empty());
    QVERIFY(decode_points("AAAA").empty());
}

void CoreTests::storage_roundtrips_notebook()
{
    QTemporaryDir dir;
    const QString path = dir.filePath("notes.quill");
    const Document document = sample_document(path);
    QVERIFY(!save_document(document).has_value());
    const auto loaded = load_document(path);
    QVERIFY(loaded.has_value());
    QVERIFY(same_document(*loaded, document));
    QCOMPARE(loaded->sidecar_path, path);
    QVERIFY(loaded->pdf_path.isEmpty());
}

void CoreTests::storage_rejects_garbage_and_newer_versions()
{
    QTemporaryDir dir;
    const QString garbage = dir.filePath("garbage.quill");
    QVERIFY(write_bytes(garbage, "not json"));
    QVERIFY(!load_document(garbage).has_value());
    const QString future = dir.filePath("future.quill");
    QVERIFY(write_bytes(future, R"({"format":"quill","version":99,"pages":[{}]})"));
    QVERIFY(!load_document(future).has_value());
    QVERIFY(!load_document(dir.filePath("missing.quill")).has_value());
    QVERIFY(!deserialize_document(R"({"format":"other","version":1})", "x.quill").has_value());
}

void CoreTests::storage_builds_pages_from_pdf()
{
    QTemporaryDir dir;
    const QString pdf = dir.filePath("paper.pdf");
    QVERIFY(write_bytes(pdf, two_page_pdf));
    const auto document = load_document(pdf);
    QVERIFY(document.has_value());
    QCOMPARE(int(document->pages.size()), 2);
    QCOMPARE(document->pages[1].pdf_index, 1);
    QCOMPARE(qRound(document->pages[1].width_pt), 612);
    QCOMPARE(document->pdf_path, pdf);
    QCOMPARE(document->sidecar_path, pdf + ".quill");
    QVERIFY(!QFileInfo::exists(pdf + ".quill"));
}

void CoreTests::storage_prefers_sidecar_over_pdf()
{
    QTemporaryDir dir;
    const QString pdf = dir.filePath("paper.pdf");
    QVERIFY(write_bytes(pdf, two_page_pdf));
    auto document = *load_document(pdf);
    document.pages[1].strokes.push_back(with_id(line_stroke({ 0, 0 }, { 5, 5 }), 3));
    document.pages.insert(document.pages.begin() + 1, blank_page(PageTemplate::Grid));
    document.next_stroke_id = 4;
    const QByteArray original = read_bytes(pdf);
    QVERIFY(!save_document(document).has_value());
    QCOMPARE(read_bytes(pdf), original);

    for (const QString& entry : { pdf, pdf + ".quill" }) {
        const auto loaded = load_document(entry);
        QVERIFY(loaded.has_value());
        QVERIFY(same_document(*loaded, document));
        QCOMPARE(loaded->pdf_path, pdf);
    }
}

void CoreTests::save_is_atomic_and_keeps_old_file_on_failure()
{
    QTemporaryDir dir;
    const QString path = dir.filePath("notes.quill");
    QVERIFY(!save_document(sample_document(path)).has_value());
    const QByteArray before = read_bytes(path);
    QVERIFY(QFile::setPermissions(dir.path(), QFile::ReadOwner | QFile::ExeOwner));
    Document changed = sample_document(path);
    changed.pages.pop_back();
    const auto error = save_document(changed);
    QVERIFY(QFile::setPermissions(dir.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    QVERIFY(error.has_value());
    QCOMPARE(read_bytes(path), before);
    QCOMPARE(QDir(dir.path()).entryList(QDir::Files), QStringList { "notes.quill" });
}

void CoreTests::save_without_path_fails()
{
    QVERIFY(save_document(Document {}).has_value());
}

void CoreTests::export_path_follows_source()
{
    Document pdf;
    pdf.pdf_path = "/tmp/a/lecture.pdf";
    pdf.sidecar_path = "/tmp/a/lecture.pdf.quill";
    QCOMPARE(export_path_for(pdf), QString("/tmp/a/lecture.annotated.pdf"));
    const Document notebook = new_notebook("/tmp/b/Notebook 1.quill", PageTemplate::Blank);
    QCOMPARE(export_path_for(notebook), QString("/tmp/b/Notebook 1.pdf"));
    QCOMPARE(pdf_path_for_sidecar("/x/y.PDF.quill"), QString("/x/y.PDF"));
    QVERIFY(pdf_path_for_sidecar("/x/y.quill").isEmpty());
}

void CoreTests::recent_list_moves_to_front_and_caps()
{
    const QStringList recent = with_recent({ "a", "b", "c" }, "b", 3);
    QCOMPARE(recent, (QStringList { "b", "a", "c" }));
    QCOMPARE(with_recent(recent, "d", 3), (QStringList { "d", "b", "a" }));
}

void CoreTests::recent_list_roundtrips()
{
    QTemporaryDir dir;
    const QString path = dir.filePath("state/quill/recent.json");
    QVERIFY(load_recent(path).isEmpty());
    QVERIFY(!save_recent(path, { "/x/a.pdf", "/y/b.quill" }).has_value());
    QCOMPARE(load_recent(path), (QStringList { "/x/a.pdf", "/y/b.quill" }));
}

void CoreTests::undo_redo_add_and_remove()
{
    auto store = store_with(new_notebook({}, PageTemplate::Blank));
    QSignalSpy page_changed(store.get(), &DocumentStore::pageChanged);
    QVERIFY(!store->can_undo());
    const auto first = store->add_stroke_inplace(0, line_stroke({ 0, 0 }, { 10, 0 }));
    const auto second = store->add_stroke_inplace(0, line_stroke({ 0, 5 }, { 10, 5 }));
    QVERIFY(first != 0 && second != first);
    QCOMPARE(page_changed.count(), 2);
    store->remove_strokes_inplace(0, { first });
    QCOMPARE(stroke_ids(store->document().pages[0]), std::vector<std::uint64_t> { second });
    store->undo();
    QCOMPARE(stroke_ids(store->document().pages[0]), (std::vector<std::uint64_t> { first, second }));
    store->undo();
    store->undo();
    QVERIFY(store->document().pages[0].strokes.empty());
    QVERIFY(!store->can_undo());
    QVERIFY(store->can_redo());
    store->redo();
    store->redo();
    store->redo();
    QCOMPARE(stroke_ids(store->document().pages[0]), std::vector<std::uint64_t> { second });
    QVERIFY(!store->can_redo());
}

void CoreTests::undo_restores_removed_stroke_order()
{
    Document document = new_notebook({}, PageTemplate::Blank);
    for (std::uint64_t id = 1; id <= 5; ++id)
        document.pages[0].strokes.push_back(with_id(line_stroke({ 0, double(id) }, { 9, double(id) }), id));
    document.next_stroke_id = 6;
    auto store = store_with(document);
    store->remove_strokes_inplace(0, { 4, 2, 5 });
    QCOMPARE(stroke_ids(store->document().pages[0]), (std::vector<std::uint64_t> { 1, 3 }));
    store->undo();
    QCOMPARE(stroke_ids(store->document().pages[0]), (std::vector<std::uint64_t> { 1, 2, 3, 4, 5 }));
}

void CoreTests::undo_redo_move()
{
    auto store = store_with(new_notebook({}, PageTemplate::Blank));
    const auto id = store->add_stroke_inplace(0, line_stroke({ 0, 0 }, { 10, 0 }, 2.0f, 2));
    store->move_strokes_inplace(0, { id }, QPointF(5, -3));
    QCOMPARE(store->document().pages[0].strokes[0].points[1].x, 15.0f);
    QCOMPARE(store->document().pages[0].strokes[0].points[1].y, -3.0f);
    store->undo();
    QCOMPARE(store->document().pages[0].strokes[0].points[1].x, 10.0f);
    QCOMPARE(store->document().pages[0].strokes[0].points[1].y, 0.0f);
    store->redo();
    QCOMPARE(store->document().pages[0].strokes[0].points[0].x, 5.0f);
}

void CoreTests::new_command_clears_redo()
{
    auto store = store_with(new_notebook({}, PageTemplate::Blank));
    store->add_stroke_inplace(0, line_stroke({ 0, 0 }, { 1, 1 }));
    store->undo();
    QVERIFY(store->can_redo());
    store->add_stroke_inplace(0, line_stroke({ 2, 2 }, { 3, 3 }));
    QVERIFY(!store->can_redo());
    QCOMPARE(int(store->document().pages[0].strokes.size()), 1);
}

void CoreTests::insert_page_undo_redo()
{
    auto store = store_with(new_notebook({}, PageTemplate::Lined));
    store->add_stroke_inplace(0, line_stroke({ 0, 0 }, { 1, 1 }));
    QSignalSpy pages_changed(store.get(), &DocumentStore::pagesChanged);
    QSignalSpy count_changed(store.get(), &DocumentStore::pageCountChanged);
    store->insertBlankPage(-1, int(PageTemplate::Grid));
    QCOMPARE(store->page_count(), 2);
    QCOMPARE(store->document().pages[0].page_template, PageTemplate::Grid);
    QCOMPARE(int(store->document().pages[1].strokes.size()), 1);
    QCOMPARE(store->pageTemplateAt(1), int(PageTemplate::Lined));
    store->insertBlankPage(1, 99);
    QCOMPARE(store->page_count(), 3);
    QCOMPARE(store->document().pages[2].page_template, PageTemplate::Grid);
    store->undo();
    store->undo();
    QCOMPARE(store->page_count(), 1);
    QCOMPARE(int(store->document().pages[0].strokes.size()), 1);
    store->redo();
    QCOMPARE(store->page_count(), 2);
    QCOMPARE(pages_changed.count(), 5);
    QCOMPARE(count_changed.count(), 5);
}

void CoreTests::store_rejects_invalid_input()
{
    auto store = store_with(new_notebook({}, PageTemplate::Blank));
    QCOMPARE(store->add_stroke_inplace(3, line_stroke({ 0, 0 }, { 1, 1 })), std::uint64_t(0));
    QCOMPARE(store->add_stroke_inplace(0, Stroke {}), std::uint64_t(0));
    store->remove_strokes_inplace(0, { 42 });
    store->move_strokes_inplace(0, { 42 }, QPointF(1, 1));
    QVERIFY(!store->can_undo());
    store->undo();
    store->redo();
    QCOMPARE(store->page_count(), 1);
}

void CoreTests::autosave_debounces_changes()
{
    QTemporaryDir dir;
    const QString path = dir.filePath("notes.quill");
    auto store = store_with(new_notebook(path, PageTemplate::Blank));
    store->set_autosave_delay_inplace(150);
    QSignalSpy saved(store.get(), &DocumentStore::saved);
    for (int i = 0; i < 4; ++i) {
        store->add_stroke_inplace(0, line_stroke({ 0, double(i) }, { 5, double(i) }));
        QTest::qWait(50);
    }
    QCOMPARE(saved.count(), 0);
    QVERIFY(!QFileInfo::exists(path));
    QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, 2000);
    QTest::qWait(250);
    QCOMPARE(saved.count(), 1);
    QVERIFY(!store->dirty());
    QCOMPARE(int(load_document(path)->pages[0].strokes.size()), 4);
}

void CoreTests::flush_saves_immediately()
{
    QTemporaryDir dir;
    const QString path = dir.filePath("notes.quill");
    {
        auto store = store_with(new_notebook(path, PageTemplate::Blank));
        store->add_stroke_inplace(0, line_stroke({ 0, 0 }, { 5, 5 }));
        QVERIFY(store->dirty());
        QVERIFY(store->flush());
        QVERIFY(!store->dirty());
        store->add_stroke_inplace(0, line_stroke({ 0, 0 }, { 5, 5 }));
    }
    QCOMPARE(int(load_document(path)->pages[0].strokes.size()), 2);
}

void CoreTests::eraser_hits_crossing_and_near_strokes()
{
    const std::vector<Stroke> strokes { with_id(line_stroke({ 0, 0 }, { 100, 0 }, 2.0f), 1),
        with_id(line_stroke({ 0, 20 }, { 100, 20 }, 2.0f), 2), with_id(line_stroke({ 0, 50 }, { 100, 50 }, 2.0f), 3) };
    QCOMPARE(strokes_hit_by_segment(strokes, { 50, -10 }, { 50, 25 }, 1.0), (std::vector<std::uint64_t> { 1, 2 }));
    QCOMPARE(strokes_hit_by_segment(strokes, { 50, 44 }, { 60, 44 }, 5.5), std::vector<std::uint64_t> { 3 });
    QVERIFY(strokes_hit_by_segment(strokes, { 50, 44 }, { 60, 44 }, 4.0).empty());
    QVERIFY(strokes_hit_by_segment(strokes, { 200, 0 }, { 300, 50 }, 3.0).empty());
}

void CoreTests::eraser_hits_single_point_stroke()
{
    const std::vector<Stroke> strokes { with_id(line_stroke({ 10, 10 }, { 10, 10 }, 2.0f, 1), 9) };
    QCOMPARE(strokes_hit_by_segment(strokes, { 13, 10 }, { 13, 10 }, 2.5), std::vector<std::uint64_t> { 9 });
    QVERIFY(strokes_hit_by_segment(strokes, { 14, 10 }, { 14, 10 }, 2.5).empty());
}

void CoreTests::lasso_selects_strokes_mostly_inside()
{
    const QPolygonF lasso { QPointF(0, 0), QPointF(100, 0), QPointF(100, 100), QPointF(0, 100) };
    const std::vector<Stroke> strokes { with_id(line_stroke({ 10, 10 }, { 90, 90 }), 1),
        with_id(line_stroke({ 50, 50 }, { 250, 50 }, 2.0f, 11), 2), with_id(line_stroke({ 300, 300 }, { 400, 400 }), 3),
        with_id(line_stroke({ 60, 50 }, { 120, 50 }, 2.0f, 7), 4) };
    QCOMPARE(strokes_in_lasso(strokes, lasso), (std::vector<std::uint64_t> { 1, 4 }));
    QCOMPARE(strokes_in_lasso(strokes, lasso, 1.0), std::vector<std::uint64_t> { 1 });
    QVERIFY(strokes_in_lasso(strokes, QPolygonF { QPointF(0, 0), QPointF(1, 1) }).empty());
}

void CoreTests::stroke_bounds_include_width()
{
    const Stroke stroke = line_stroke({ 10, 20 }, { 30, 20 }, 4.0f);
    QCOMPARE(stroke_bounds(stroke), QRectF(8, 18, 24, 4));
    QVERIFY(stroke_bounds(Stroke {}).isNull());
    const std::vector<Stroke> strokes { with_id(stroke, 1), with_id(line_stroke({ 0, 0 }, { 1, 1 }, 0.0f), 2) };
    QCOMPARE(selection_bounds(strokes, { 1 }), QRectF(8, 18, 24, 4));
}

void CoreTests::cli_parses_commands()
{
    const CliRequest request = parse_cli({ "quill", "export", "a.pdf", "-o", "out.pdf", "--json" });
    QCOMPARE(request.command, QString("export"));
    QCOMPARE(request.file, QString("a.pdf"));
    QCOMPARE(request.output, QString("out.pdf"));
    QVERIFY(request.json);
    QVERIFY(request.error.isEmpty());
    QVERIFY(!parse_cli({ "quill", "export" }).error.isEmpty());
    QVERIFY(!parse_cli({ "quill", "info", "a.pdf", "--bogus" }).error.isEmpty());
    QVERIFY(!parse_cli({ "quill", "export", "a.pdf", "-o" }).error.isEmpty());
    QVERIFY(is_headless_command({ "quill", "info", "a.pdf" }));
    QVERIFY(!is_headless_command({ "quill", "open", "a.pdf" }));
    QVERIFY(!is_headless_command({ "quill" }));
    QCOMPARE(gui_file_argument({ "quill", "open", "a.pdf" }), QString("a.pdf"));
    QCOMPARE(gui_file_argument({ "quill", "b.quill" }), QString("b.quill"));
    QVERIFY(gui_file_argument({ "quill", "open" }).isEmpty());
    QCOMPARE(run_cli_request(parse_cli({ "quill", "info" })).exit_code, 1);
}

void CoreTests::cli_info_and_export_report_json()
{
    QTemporaryDir dir;
    const QString pdf = dir.filePath("paper.pdf");
    QVERIFY(write_bytes(pdf, two_page_pdf));
    auto document = *load_document(pdf);
    document.pages[0].strokes.push_back(with_id(line_stroke({ 10, 10 }, { 200, 300 }), 1));
    document.next_stroke_id = 2;
    QVERIFY(!save_document(document).has_value());

    const CliResult info = run_cli_request(parse_cli({ "quill", "info", pdf, "--json" }));
    QCOMPARE(info.exit_code, 0);
    const QJsonObject summary = QJsonDocument::fromJson(info.out.toUtf8()).object();
    QCOMPARE(summary.value("page_count").toInt(), 2);
    QCOMPARE(summary.value("stroke_count").toInt(), 1);

    const CliResult exported = run_cli_request(parse_cli({ "quill", "export", pdf + ".quill", "--json" }));
    QCOMPARE(exported.exit_code, 0);
    const QString output = QJsonDocument::fromJson(exported.out.toUtf8()).object().value("output").toString();
    QCOMPARE(output, dir.filePath("paper.annotated.pdf"));
    QVERIFY(QFileInfo(output).size() > 0);

    const CliResult missing = run_cli_request(parse_cli({ "quill", "info", dir.filePath("nope.pdf"), "--json" }));
    QCOMPARE(missing.exit_code, 1);
    QCOMPARE(QJsonDocument::fromJson(missing.out.toUtf8()).object().value("ok").toBool(true), false);
}

void CoreTests::backend_opens_and_remembers()
{
    QTemporaryDir dir;
    const QString pdf = dir.filePath("paper.pdf");
    QVERIFY(write_bytes(pdf, two_page_pdf));
    Backend backend(nullptr, { dir.filePath("recent.json"), dir.filePath("notebooks") });
    QVERIFY(!backend.has_document());
    QVERIFY(!backend.open(dir.filePath("missing.pdf")));
    QVERIFY(!backend.status_message().isEmpty());
    QVERIFY(backend.open(QUrl::fromLocalFile(pdf).toString()));
    QVERIFY(backend.has_document());
    QCOMPARE(backend.title(), QString("paper.pdf"));
    QCOMPARE(backend.store()->page_count(), 2);
    QCOMPARE(backend.recent_files(), QStringList { pdf });
    QCOMPARE(load_recent(dir.filePath("recent.json")), QStringList { pdf });

    QSignalSpy exported(&backend, &Backend::exported);
    backend.exportPdf();
    QTRY_COMPARE_WITH_TIMEOUT(exported.count(), 1, 10000);
    QCOMPARE(exported.first().first().toString(), dir.filePath("paper.annotated.pdf"));
    backend.closeDocument();
    QVERIFY(!backend.has_document());
}

void CoreTests::backend_new_notebook_saves_file()
{
    QTemporaryDir dir;
    Backend backend(nullptr, { dir.filePath("recent.json"), dir.filePath("notebooks") });
    QVERIFY(backend.newNotebook(int(PageTemplate::Grid)));
    const QString path = backend.document_path();
    QVERIFY(path.endsWith(".quill"));
    QVERIFY(QFileInfo::exists(path));
    QCOMPARE(load_document(path)->pages[0].page_template, PageTemplate::Grid);
    QVERIFY(backend.newNotebook(0));
    QVERIFY(backend.document_path() != path);
    QCOMPARE(backend.recent_files().size(), 2);
    backend.openPicker();
    QVERIFY(!backend.status_message().isEmpty());
}

void CoreTests::theme_reads_accent()
{
    QTemporaryDir dir;
    Theme fallback(dir.path());
    QCOMPARE(fallback.accent(), QString("#FFD60A"));
    QCOMPARE(fallback.accentForeground(), QString("black"));
    QVERIFY(QDir(dir.path()).mkpath("theme"));
    QVERIFY(write_bytes(dir.filePath("theme/colors.toml"), "accent = \"#112233\"\n"));
    Theme theme(dir.path());
    QCOMPARE(theme.accent(), QString("#112233"));
    QCOMPARE(theme.accentForeground(), QString("white"));
}

void CoreTests::translator_falls_back_and_picks_plurals()
{
    QTemporaryDir dir;
    Translator english(dir.filePath("language"), dir.path());
    QCOMPARE(english.language(), QString("en"));
    QVERIFY(english.translate("Main", "Save").isNull());
    QVERIFY(write_bytes(dir.filePath("language"), "ru\n"));
    QVERIFY(write_bytes(dir.filePath("ru.json"),
        R"({"%n pages": {"one": "%n one", "few": "%n few", "many": "%n many", "other": "%n other"}, "Save": "Sohranit"})"));
    Translator russian(dir.filePath("language"), dir.path());
    QCOMPARE(russian.translate("Main", "Save"), QString("Sohranit"));
    QCOMPARE(russian.translate("Main", "%n pages", nullptr, 21), QString("%n one"));
    QCOMPARE(russian.translate("Main", "%n pages", nullptr, 22), QString("%n few"));
    QCOMPARE(russian.translate("Main", "%n pages", nullptr, 25), QString("%n many"));
    QCOMPARE(Translator::plural_category("ar", 11), QString("many"));
    QCOMPARE(Translator::plural_category("ja", 1), QString("other"));
    QCOMPARE(Translator::read_catalogs(":/i18n", "de").value("Undo").toString(), QString("Rückgängig"));
}
