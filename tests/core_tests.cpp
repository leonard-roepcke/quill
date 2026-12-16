#include "core_tests.h"

#include "../src/backend.h"
#include "../src/cli.h"
#include "../src/documentstore.h"
#include "../src/geometry.h"
#include "../src/pagetemplate.h"
#include "../src/shaperecognition.h"
#include "../src/storage.h"
#include "../src/theme.h"
#include "../src/translator.h"
#include "crossing_lines.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>
#include <ctime>
#include <limits>
#include <numbers>
#include <random>

namespace {

class RecordingPicker : public FilePicker {
public:
    void open_document() override { }
    void save_notebook(const QString& folder, const QString& file_name) override
    {
        save_folder = folder;
        save_name = file_name;
    }

    QString save_folder;
    QString save_name;
};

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

using Points = std::vector<InkPoint>;

Points jittered(const std::vector<QPointF>& path, double amplitude, unsigned seed)
{
    std::mt19937 generator(seed);
    std::uniform_real_distribution<double> noise(-amplitude, amplitude);
    std::uniform_real_distribution<float> pressure(0.4f, 0.6f);
    Points points;
    for (const QPointF& point : path)
        points.push_back({ float(point.x() + noise(generator)), float(point.y() + noise(generator)), pressure(generator) });
    return points;
}

std::vector<QPointF> polyline(const std::vector<QPointF>& corners, int per_edge)
{
    std::vector<QPointF> path;
    for (std::size_t i = 0; i + 1 < corners.size(); ++i)
        for (int step = 0; step < per_edge; ++step)
            path.push_back(corners[i] + (corners[i + 1] - corners[i]) * (double(step) / per_edge));
    path.push_back(corners.back());
    return path;
}

std::vector<QPointF> closed_polygon(std::vector<QPointF> corners, double overshoot, int per_edge)
{
    const QPointF start = (corners[0] + corners[1]) / 2;
    std::vector<QPointF> loop { start };
    loop.insert(loop.end(), corners.begin() + 1, corners.end());
    loop.insert(loop.end(), corners.begin(), corners.begin() + 1);
    loop.push_back(start + (corners[1] - corners[0]) * overshoot);
    return polyline(loop, per_edge);
}

std::vector<QPointF> rotated_rect(QPointF center, double width, double height, double degrees)
{
    const double angle = degrees * std::numbers::pi / 180;
    std::vector<QPointF> corners;
    for (const QPointF local : { QPointF(-width / 2, -height / 2), QPointF(width / 2, -height / 2),
             QPointF(width / 2, height / 2), QPointF(-width / 2, height / 2) })
        corners.push_back(center + QPointF(local.x() * std::cos(angle) - local.y() * std::sin(angle),
                              local.x() * std::sin(angle) + local.y() * std::cos(angle)));
    return corners;
}

std::vector<QPointF> arc_path(QPointF center, double radius_x, double radius_y, double from_degrees, double to_degrees, int count)
{
    std::vector<QPointF> path;
    for (int i = 0; i <= count; ++i) {
        const double angle = (from_degrees + (to_degrees - from_degrees) * i / count) * std::numbers::pi / 180;
        path.emplace_back(center.x() + radius_x * std::cos(angle), center.y() + radius_y * std::sin(angle));
    }
    return path;
}

std::vector<QPointF> joined(std::vector<QPointF> first, const std::vector<QPointF>& second)
{
    first.insert(first.end(), second.begin(), second.end());
    return first;
}

std::vector<QPointF> spiral_path(QPointF center, double max_radius, double turns)
{
    std::vector<QPointF> path;
    const int count = int(turns * 64);
    for (int i = 0; i <= count; ++i) {
        const double along = double(i) / count;
        const double angle = along * turns * 2 * std::numbers::pi;
        path.push_back(center + QPointF(std::cos(angle), std::sin(angle)) * (max_radius * (0.1 + 0.9 * along)));
    }
    return path;
}

std::vector<QPointF> zigzag_path(QRectF area, int passes)
{
    std::vector<QPointF> corners;
    for (int i = 0; i <= passes; ++i)
        corners.emplace_back(i % 2 == 0 ? area.left() : area.right(), area.top() + area.height() * i / passes);
    return polyline(corners, 20);
}

std::vector<QPointF> letter_s()
{
    return joined(arc_path({ 50, 25 }, 25, 25, -30, -270, 40), arc_path({ 50, 75 }, 25, 25, -90, 150, 40));
}

std::vector<QPointF> letter_m()
{
    std::vector<QPointF> path = polyline({ { 0, 40 }, { 0, 10 } }, 15);
    path = joined(std::move(path), arc_path({ 10, 10 }, 10, 10, 180, 360, 20));
    path = joined(std::move(path), polyline({ { 20, 10 }, { 20, 40 }, { 20, 10 } }, 15));
    path = joined(std::move(path), arc_path({ 30, 10 }, 10, 10, 180, 360, 20));
    return joined(std::move(path), polyline({ { 40, 10 }, { 40, 40 } }, 15));
}

QRectF bounds_of(const Points& points)
{
    Stroke stroke;
    stroke.width = 0;
    stroke.points = points;
    return stroke_bounds(stroke).adjusted(0.01, 0.01, -0.01, -0.01);
}

double edge_degrees(const Points& points)
{
    const double degrees = std::atan2(points[1].y - points[0].y, points[1].x - points[0].x) * 180 / std::numbers::pi;
    return std::fmod(degrees + 360, 90);
}

bool near(double value, double expected, double tolerance)
{
    return std::abs(value - expected) <= tolerance;
}

std::optional<ShapeKind> kind_of(const Points& points)
{
    const auto shape = recognize_shape(points);
    return shape ? std::optional(shape->kind) : std::nullopt;
}

Stroke stroke_of(const Points& points, std::uint64_t id, StrokeKind kind = StrokeKind::Pen)
{
    Stroke stroke;
    stroke.id = id;
    stroke.kind = kind;
    stroke.points = points;
    return stroke;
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

void CoreTests::dotted_template_roundtrips_and_draws_dots()
{
    QTemporaryDir dir;
    const QString path = dir.filePath("dots.quill");
    QVERIFY(!save_document(new_notebook(path, PageTemplate::Dotted)).has_value());
    const auto loaded = load_document(path);
    QVERIFY(loaded.has_value());
    QCOMPARE(loaded->pages[0].page_template, PageTemplate::Dotted);
    const std::vector<QLineF> marks = template_lines(PageTemplate::Dotted, QSizeF(40, 40));
    QCOMPARE(int(marks.size()), 8);
    for (const QLineF& mark : marks)
        QVERIFY(mark.length() <= 2 * dot_radius_pt + 1e-9);
    QCOMPARE(marks.front().center(), QPointF(dot_spacing_pt, dot_spacing_pt));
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
    QCOMPARE(store->document().pages[2].page_template, PageTemplate::Dotted);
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

void CoreTests::backend_new_notebook_asks_where_to_save()
{
    QTemporaryDir dir;
    RecordingPicker picker;
    Backend backend(&picker, { dir.filePath("recent.json"), dir.filePath("notebooks") });
    QVERIFY(backend.newNotebook(int(PageTemplate::Dotted)));
    QCOMPARE(picker.save_folder, dir.filePath("notebooks"));
    QVERIFY(picker.save_name.endsWith(".quill"));
    QVERIFY(!backend.has_document());
    QVERIFY(!QFileInfo::exists(dir.filePath("notebooks")));
    emit picker.saveSelected(QUrl::fromLocalFile(dir.filePath("chosen/Physics")));
    QCOMPARE(backend.document_path(), dir.filePath("chosen/Physics.quill"));
    QCOMPARE(load_document(backend.document_path())->pages[0].page_template, PageTemplate::Dotted);
    QCOMPARE(notebook_file_path(dir.filePath("a.QUILL")), dir.filePath("a.QUILL"));
}

void CoreTests::backend_new_notebook_saves_file()
{
    QTemporaryDir dir;
    Backend backend(nullptr, { dir.filePath("recent.json"), dir.filePath("notebooks") });
    QVERIFY(!backend.newNotebook(int(PageTemplate::Grid)));
    QVERIFY(!backend.status_message().isEmpty());
    QVERIFY(backend.createNotebook(dir.filePath("notebooks/a.quill"), int(PageTemplate::Grid)));
    const QString path = backend.document_path();
    QVERIFY(path.endsWith(".quill"));
    QVERIFY(QFileInfo::exists(path));
    QCOMPARE(load_document(path)->pages[0].page_template, PageTemplate::Grid);
    QVERIFY(backend.createNotebook(dir.filePath("notebooks/b"), 0));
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

void CoreTests::recognizes_hand_drawn_line()
{
    const auto shape = recognize_shape(jittered(polyline({ { 10, 10 }, { 200, 60 } }, 80), 1.0, 1));
    QVERIFY(shape.has_value());
    QCOMPARE(shape->kind, ShapeKind::Line);
    QVERIFY(near(shape->points.front().x, 10, 2) && near(shape->points.front().y, 10, 2));
    QVERIFY(near(shape->points.back().x, 200, 2) && near(shape->points.back().y, 60, 2));
    QVERIFY(near(shape->points.front().pressure, 0.5, 0.05));
    QVERIFY(shape->points.size() >= 16);
}

void CoreTests::recognizes_square_and_rectangles()
{
    const auto square = recognize_shape(jittered(closed_polygon(rotated_rect({ 100, 100 }, 100, 96, 0), 0.08, 30), 1.2, 2));
    QVERIFY(square.has_value());
    QCOMPARE(square->kind, ShapeKind::Rectangle);
    const QRectF square_bounds = bounds_of(square->points);
    QVERIFY(near(square_bounds.width(), square_bounds.height(), 0.01));
    QVERIFY(near(square_bounds.width(), 98, 4));
    QVERIFY(near(edge_degrees(square->points), 0, 0.01) || near(edge_degrees(square->points), 90, 0.01));
    QVERIFY(square->points.size() >= 16);

    const auto tilted = recognize_shape(jittered(closed_polygon(rotated_rect({ 200, 150 }, 160, 70, 6), 0.0, 30), 1.0, 3));
    QVERIFY(tilted.has_value());
    QCOMPARE(tilted->kind, ShapeKind::Rectangle);
    const QRectF tilted_bounds = bounds_of(tilted->points);
    QVERIFY(near(tilted_bounds.width(), 160, 6) && near(tilted_bounds.height(), 70, 6));

    const auto rotated = recognize_shape(jittered(closed_polygon(rotated_rect({ 200, 200 }, 160, 80, 30), 0.05, 30), 1.0, 4));
    QVERIFY(rotated.has_value());
    QCOMPARE(rotated->kind, ShapeKind::Rectangle);
    QVERIFY(near(edge_degrees(rotated->points), 30, 4) || near(edge_degrees(rotated->points), 60, 4));
}

void CoreTests::recognizes_circle_and_ellipse()
{
    const auto circle = recognize_shape(jittered(arc_path({ 150, 150 }, 50, 48, 200, 570, 120), 1.0, 5));
    QVERIFY(circle.has_value());
    QCOMPARE(circle->kind, ShapeKind::Ellipse);
    QVERIFY(circle->points.size() >= 64);
    const QRectF circle_bounds = bounds_of(circle->points);
    QVERIFY(near(circle_bounds.width(), circle_bounds.height(), 0.01));
    for (const InkPoint& point : circle->points)
        QVERIFY(near(std::hypot(point.x - circle_bounds.center().x(), point.y - circle_bounds.center().y()), circle_bounds.width() / 2, 0.01));

    const auto ellipse = recognize_shape(jittered(arc_path({ 200, 100 }, 90, 40, 0, 365, 160), 1.0, 6));
    QVERIFY(ellipse.has_value());
    QCOMPARE(ellipse->kind, ShapeKind::Ellipse);
    const QRectF ellipse_bounds = bounds_of(ellipse->points);
    QVERIFY(near(ellipse_bounds.width(), 180, 6) && near(ellipse_bounds.height(), 80, 6));
}

void CoreTests::recognizes_triangle()
{
    const std::vector<QPointF> corners { { 100, 20 }, { 180, 160 }, { 20, 150 } };
    const auto triangle = recognize_shape(jittered(closed_polygon(corners, 0.05, 40), 1.0, 7));
    QVERIFY(triangle.has_value());
    QCOMPARE(triangle->kind, ShapeKind::Triangle);
    const QRectF bounds = bounds_of(triangle->points);
    QVERIFY(near(bounds.left(), 20, 5) && near(bounds.right(), 180, 5) && near(bounds.top(), 20, 5));
}

void CoreTests::does_not_snap_handwriting_or_scribbles()
{
    QCOMPARE(kind_of(jittered(letter_s(), 0.6, 8)), std::nullopt);
    QCOMPARE(kind_of(jittered(letter_m(), 0.4, 9)), std::nullopt);
    QCOMPARE(kind_of(jittered(spiral_path({ 100, 100 }, 60, 2.5), 0.6, 10)), std::nullopt);
    QCOMPARE(kind_of(jittered(spiral_path({ 100, 100 }, 60, 1.2), 0.6, 11)), std::nullopt);
    QCOMPARE(kind_of(jittered(zigzag_path({ 0, 0, 100, 40 }, 8), 1.0, 12)), std::nullopt);
    QCOMPARE(kind_of(jittered(polyline({ { 0, 0 }, { 3, 2 } }, 5), 0.1, 13)), std::nullopt);
    QCOMPARE(kind_of(jittered(arc_path({ 100, 100 }, 50, 50, 0, 200, 60), 0.6, 14)), std::nullopt);
    QCOMPARE(kind_of({}), std::nullopt);
}

void CoreTests::detects_scribbles()
{
    QVERIFY(is_scribble(jittered(zigzag_path({ 0, 0, 100, 40 }, 8), 1.0, 15)));
    QVERIFY(is_scribble(jittered(zigzag_path({ 50, 50, 30, 80 }, 12), 0.8, 16)));
    QVERIFY(!is_scribble(jittered(polyline({ { 10, 10 }, { 200, 60 } }, 80), 1.0, 17)));
    QVERIFY(!is_scribble(jittered(arc_path({ 150, 150 }, 50, 50, 0, 360, 120), 1.0, 18)));
    QVERIFY(!is_scribble(jittered(letter_m(), 0.4, 19)));
    QVERIFY(!is_scribble(jittered(letter_s(), 0.4, 20)));
    QVERIFY(!is_scribble(jittered(zigzag_path({ 0, 0, 100, 40 }, 2), 0.5, 21)));
    QVERIFY(!is_scribble({}));
}

void CoreTests::scribble_fills_smallest_enclosing_shape()
{
    const Stroke small_box = stroke_of(jittered(closed_polygon(rotated_rect({ 100, 100 }, 100, 100, 0), 0.05, 30), 1.0, 22), 1);
    const Stroke big_circle = stroke_of(jittered(arc_path({ 100, 100 }, 150, 150, 0, 360, 200), 1.0, 23), 2);
    const Stroke open_line = stroke_of(jittered(polyline({ { 0, 0 }, { 300, 0 } }, 50), 0.5, 24), 3);
    const Points scribble = jittered(zigzag_path({ 70, 70, 60, 60 }, 10), 1.0, 25);
    const auto region = scribble_fill_region({ big_circle, small_box, open_line }, scribble);
    QVERIFY(region.has_value());
    const QRectF bounds = bounds_of(*region);
    QVERIFY(near(bounds.left(), 50, 4) && near(bounds.right(), 150, 4) && near(bounds.bottom(), 150, 4));

    const auto inside_circle = scribble_fill_region({ big_circle, small_box }, jittered(zigzag_path({ 170, 170, 40, 40 }, 10), 1.0, 26));
    QVERIFY(inside_circle.has_value());
    QVERIFY(near(bounds_of(*inside_circle).width(), 300, 6));

    const Stroke filled = stroke_of(small_box.points, 4, StrokeKind::Fill);
    QVERIFY(scribble_fill_region({ filled }, scribble).has_value());
}

void CoreTests::scribble_without_shape_fills_hull()
{
    const Points scribble = jittered(zigzag_path({ 300, 300, 80, 40 }, 8), 1.0, 27);
    const Stroke open_line = stroke_of(jittered(polyline({ { 0, 0 }, { 500, 500 } }, 50), 0.5, 28), 1);
    const auto region = scribble_fill_region({ open_line }, scribble);
    QVERIFY(region.has_value());
    QVERIFY(region->size() >= 3 && region->size() < scribble.size());
    const QRectF hull_bounds = bounds_of(*region);
    const QRectF scribble_bounds = bounds_of(scribble);
    QVERIFY(near(hull_bounds.left(), scribble_bounds.left(), 0.01) && near(hull_bounds.right(), scribble_bounds.right(), 0.01));
    QVERIFY(near(hull_bounds.top(), scribble_bounds.top(), 0.01) && near(hull_bounds.bottom(), scribble_bounds.bottom(), 0.01));
    QPolygonF polygon;
    for (const InkPoint& point : *region)
        polygon.append(QPointF(point.x, point.y));
    QVERIFY(polygon.containsPoint(scribble_bounds.center(), Qt::OddEvenFill));
    QVERIFY(!scribble_fill_region({}, jittered(polyline({ { 0, 0 }, { 10, 10 } }, 20), 0, 29)).has_value());
    QVERIFY(!scribble_fill_region({}, {}).has_value());
}

void CoreTests::storage_roundtrips_fill()
{
    QTemporaryDir dir;
    const QString path = dir.filePath("fill.quill");
    Document document = sample_document(path);
    Stroke fill = stroke_of(jittered(rotated_rect({ 50, 50 }, 40, 30, 0), 0, 30), 9, StrokeKind::Fill);
    fill.argb = 0x8033cc66;
    document.pages[0].strokes.push_back(fill);
    document.next_stroke_id = 10;
    QVERIFY(!save_document(document).has_value());
    QVERIFY(read_bytes(path).contains("\"fill\""));
    const auto loaded = load_document(path);
    QVERIFY(loaded.has_value());
    QVERIFY(same_document(*loaded, document));
    QCOMPARE(loaded->pages[0].strokes.back().kind, StrokeKind::Fill);
}

void CoreTests::undo_redo_batch_add()
{
    auto store = store_with(new_notebook({}, PageTemplate::Blank));
    store->add_stroke_inplace(0, line_stroke({ 0, 0 }, { 1, 1 }));
    QSignalSpy history(store.get(), &DocumentStore::historyChanged);
    const auto ids = store->add_strokes_inplace(0, { line_stroke({ 0, 5 }, { 9, 5 }), Stroke {}, line_stroke({ 0, 7 }, { 9, 7 }) });
    QCOMPARE(int(ids.size()), 2);
    QVERIFY(ids[0] != ids[1]);
    QCOMPARE(history.count(), 1);
    QCOMPARE(int(store->document().pages[0].strokes.size()), 3);
    QCOMPARE(store->document().pages[0].strokes[2].id, ids[1]);
    store->undo();
    QCOMPARE(int(store->document().pages[0].strokes.size()), 1);
    store->redo();
    QCOMPARE(stroke_ids(store->document().pages[0]), (std::vector<std::uint64_t> { 1, ids[0], ids[1] }));
    QVERIFY(store->add_strokes_inplace(0, {}).empty());
    QVERIFY(store->add_strokes_inplace(5, { line_stroke({ 0, 0 }, { 1, 1 }) }).empty());
    QVERIFY(store->can_redo() == false);
}

void CoreTests::undo_redo_duplicate()
{
    Document document = new_notebook({}, PageTemplate::Blank);
    for (std::uint64_t id = 1; id <= 3; ++id)
        document.pages[0].strokes.push_back(with_id(line_stroke({ 0, double(id) }, { 9, double(id) }), id));
    document.pages[0].strokes[2].kind = StrokeKind::Fill;
    document.next_stroke_id = 4;
    auto store = store_with(document);
    const auto copies = store->duplicate_strokes_inplace(0, { 3, 1 }, QPointF(10, 20));
    QCOMPARE(copies, (std::vector<std::uint64_t> { 4, 5 }));
    const auto& strokes = store->document().pages[0].strokes;
    QCOMPARE(int(strokes.size()), 5);
    QCOMPARE(strokes[3].points[0].x, 10.0f);
    QCOMPARE(strokes[3].points[0].y, 21.0f);
    QCOMPARE(strokes[4].kind, StrokeKind::Fill);
    QCOMPARE(strokes[0].points[0].y, 1.0f);
    store->undo();
    QCOMPARE(stroke_ids(store->document().pages[0]), (std::vector<std::uint64_t> { 1, 2, 3 }));
    store->redo();
    QCOMPARE(int(store->document().pages[0].strokes.size()), 5);
    QVERIFY(store->duplicate_strokes_inplace(0, { 99 }, QPointF(1, 1)).empty());
}

void CoreTests::eraser_and_lasso_handle_fills()
{
    Stroke fill = stroke_of(jittered(rotated_rect({ 50, 50 }, 40, 40, 0), 0, 31), 1, StrokeKind::Fill);
    fill.width = 50;
    const std::vector<Stroke> strokes { fill };
    QCOMPARE(strokes_hit_by_segment(strokes, { 48, 48 }, { 52, 52 }, 0.5), std::vector<std::uint64_t> { 1 });
    QCOMPARE(strokes_hit_by_segment(strokes, { 75, 0 }, { 75, 100 }, 6.0), std::vector<std::uint64_t> { 1 });
    QVERIFY(strokes_hit_by_segment(strokes, { 75, 0 }, { 75, 100 }, 4.0).empty());
    QVERIFY(strokes_hit_by_segment(strokes, { 0, 0 }, { 25, 0 }, 1.0).empty());
    QCOMPARE(stroke_bounds(fill), QRectF(30, 30, 40, 40).adjusted(-0.01, -0.01, 0.01, 0.01));
    const QPolygonF lasso { QPointF(20, 20), QPointF(80, 20), QPointF(80, 80), QPointF(20, 80) };
    QCOMPARE(strokes_in_lasso(strokes, lasso), std::vector<std::uint64_t> { 1 });
    QCOMPARE(strokes_in_rect(strokes, QRectF(80, 80, -60, -60)), std::vector<std::uint64_t> { 1 });
}

void CoreTests::rect_selects_strokes_mostly_inside()
{
    const std::vector<Stroke> strokes { with_id(line_stroke({ 10, 10 }, { 90, 90 }), 1),
        with_id(line_stroke({ 50, 50 }, { 250, 50 }, 2.0f, 11), 2), with_id(line_stroke({ 300, 300 }, { 400, 400 }), 3),
        with_id(line_stroke({ 60, 50 }, { 120, 50 }, 2.0f, 7), 4), with_id(line_stroke({ 100, 100 }, { 100, 100 }, 2.0f, 1), 5) };
    const QRectF rect(0, 0, 100, 100);
    QCOMPARE(strokes_in_rect(strokes, rect), (std::vector<std::uint64_t> { 1, 4, 5 }));
    QCOMPARE(strokes_in_rect(strokes, rect, 1.0), (std::vector<std::uint64_t> { 1, 5 }));
    QCOMPARE(strokes_in_rect(strokes, QRectF(100, 100, -100, -100)), (std::vector<std::uint64_t> { 1, 4, 5 }));
    QVERIFY(strokes_in_rect(strokes, QRectF(0, 0, 0, 100)).empty());
}

namespace {

std::vector<QPointF> wobbly_loop(QPointF center, double radius_x, double radius_y, double gap_pt)
{
    const int count = 400;
    const double circumference = std::numbers::pi * (radius_x + radius_y);
    const double sweep = 2 * std::numbers::pi * (1 - gap_pt / circumference);
    std::vector<QPointF> path;
    for (int i = 0; i <= count; ++i) {
        const double angle = sweep * i / count;
        const double wobble = 1 + 0.1 * std::sin(3 * angle) + 0.05 * std::sin(7 * angle);
        path.push_back(center + QPointF(radius_x * std::cos(angle), radius_y * std::sin(angle)) * wobble);
    }
    return path;
}

QPolygonF polygon_of(const Points& points)
{
    QPolygonF polygon;
    for (const InkPoint& point : points)
        polygon.append(QPointF(point.x, point.y));
    return polygon;
}

Stroke shape_stroke(const ShapeGeometry& geometry, std::uint64_t id)
{
    Stroke stroke = stroke_of(shape_points(geometry, 0.5f), id);
    stroke.shape = geometry;
    return stroke;
}

bool near_point(QPointF point, QPointF expected, double tolerance)
{
    return std::hypot(point.x() - expected.x(), point.y() - expected.y()) <= tolerance;
}

double side_ratio(const ShapeGeometry& rectangle)
{
    const auto& corners = rectangle.anchors;
    const double first = std::hypot(corners[1].x() - corners[0].x(), corners[1].y() - corners[0].y());
    const double second = std::hypot(corners[3].x() - corners[0].x(), corners[3].y() - corners[0].y());
    return std::min(first, second) / std::max(first, second);
}

double axis_ratio(const ShapeGeometry& ellipse)
{
    const QPointF first = ellipse.anchors[1] - ellipse.anchors[0];
    const QPointF second = ellipse.anchors[2] - ellipse.anchors[0];
    const double first_length = std::hypot(first.x(), first.y());
    const double second_length = std::hypot(second.x(), second.y());
    return std::min(first_length, second_length) / std::max(first_length, second_length);
}

double thread_cpu_ms()
{
    timespec now {};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now);
    return double(now.tv_sec) * 1e3 + double(now.tv_nsec) / 1e6;
}

double fastest_fill_ms(const std::vector<Stroke>& strokes, const Points& scribble)
{
    double fastest = std::numeric_limits<double>::max();
    for (int run = 0; run < 5; ++run) {
        const double start = thread_cpu_ms();
        const auto region = scribble_fill_region(strokes, scribble);
        fastest = std::min(fastest, thread_cpu_ms() - start);
        if (!region)
            return std::numeric_limits<double>::max();
    }
    return fastest;
}

Points zigzag_points(QRectF area, int passes, unsigned seed)
{
    return jittered(zigzag_path(area, passes), 0.5, seed);
}

}

void CoreTests::snaps_near_squares_and_circles()
{
    const auto square = recognize_shape(jittered(closed_polygon(rotated_rect({ 200, 200 }, 100, 84, 0), 0.05, 30), 1.0, 40));
    QVERIFY(square && square->kind == ShapeKind::Rectangle);
    QVERIFY(near(side_ratio(square->geometry), 1, 1e-6));
    const auto rectangle = recognize_shape(jittered(closed_polygon(rotated_rect({ 200, 200 }, 100, 70, 0), 0.05, 30), 1.0, 41));
    QVERIFY(rectangle && rectangle->kind == ShapeKind::Rectangle);
    QVERIFY(side_ratio(rectangle->geometry) < 0.8);
    const auto circle = recognize_shape(jittered(arc_path({ 150, 150 }, 50, 42, 0, 365, 160), 1.0, 42));
    QVERIFY(circle && circle->kind == ShapeKind::Ellipse);
    QVERIFY(near(axis_ratio(circle->geometry), 1, 1e-6));
    const auto ellipse = recognize_shape(jittered(arc_path({ 150, 150 }, 50, 35, 0, 365, 160), 1.0, 43));
    QVERIFY(ellipse && ellipse->kind == ShapeKind::Ellipse);
    QVERIFY(axis_ratio(ellipse->geometry) < 0.8);
}

void CoreTests::recognized_shapes_carry_geometry()
{
    const auto line = recognize_shape(jittered(polyline({ { 10, 10 }, { 200, 60 } }, 80), 1.0, 44));
    QVERIFY(line && line->geometry.kind == ShapeKind::Line && line->geometry.anchors.size() == 2);
    QVERIFY(near_point(line->geometry.anchors[0], { 10, 10 }, 2) && near_point(line->geometry.anchors[1], { 200, 60 }, 2));
    QCOMPARE(int(line->points.size()), 32);
    const auto rectangle = recognize_shape(jittered(closed_polygon(rotated_rect({ 200, 150 }, 160, 70, 0), 0.0, 30), 1.0, 45));
    QVERIFY(rectangle && rectangle->geometry.anchors.size() == 4);
    QVERIFY(near_point(QPointF(rectangle->points[0].x, rectangle->points[0].y), rectangle->geometry.anchors[0], 1e-3));
    const auto ellipse = recognize_shape(jittered(arc_path({ 200, 100 }, 90, 40, 0, 365, 160), 1.0, 46));
    QVERIFY(ellipse && ellipse->geometry.anchors.size() == 3);
    QVERIFY(near_point(ellipse->geometry.anchors[0], { 200, 100 }, 3));
    const QPointF first = ellipse->geometry.anchors[1] - ellipse->geometry.anchors[0];
    const QPointF second = ellipse->geometry.anchors[2] - ellipse->geometry.anchors[0];
    QVERIFY(near(QPointF::dotProduct(first, second), 0, 1e-6));
    QVERIFY(near(std::hypot(first.x(), first.y()), 90, 5) && near(std::hypot(second.x(), second.y()), 40, 5));
    const auto triangle = recognize_shape(jittered(closed_polygon({ { 100, 20 }, { 180, 160 }, { 20, 150 } }, 0.05, 40), 1.0, 47));
    QVERIFY(triangle && triangle->geometry.anchors.size() == 3);
}

void CoreTests::scribbles_and_shapes_never_mix()
{
    for (unsigned seed = 0; seed < 8; ++seed) {
        const Points scribble = zigzag_points(QRectF(50, 50, 40 + 10 * seed, 30 + 5 * seed), 5 + int(seed), 50 + seed);
        QVERIFY(is_scribble(scribble));
        QCOMPARE(kind_of(scribble), std::nullopt);
    }
    const std::vector<QPointF> triangle { { 100, 20 }, { 140, 160 }, { 60, 160 } };
    const std::vector<Points> shapes { jittered(closed_polygon(triangle, 0.05, 40), 0.8, 60),
        jittered(joined(closed_polygon(triangle, 0.0, 40), closed_polygon(triangle, 0.05, 40)), 0.8, 61),
        jittered(arc_path({ 150, 150 }, 50, 50, 0, 720, 200), 0.8, 62),
        jittered(closed_polygon(rotated_rect({ 100, 100 }, 30, 120, 0), 0.05, 30), 0.8, 63) };
    for (const Points& shape : shapes)
        QVERIFY(!is_scribble(shape));
}

void CoreTests::flood_fills_whole_hand_drawn_shape_from_corner()
{
    const Stroke blob = stroke_of(jittered(wobbly_loop({ 300, 400 }, 200, 150, 1.2), 0.3, 70), 1);
    QVERIFY(!recognize_shape(blob.points).has_value());
    const Points scribble = zigzag_points(QRectF(420, 300, 20, 15), 6, 71);
    const auto region = scribble_fill_region({ blob }, scribble);
    QVERIFY(region.has_value());
    const QRectF expected = bounds_of(blob.points);
    const QRectF filled = bounds_of(*region);
    QVERIFY(near(filled.left(), expected.left(), 3) && near(filled.right(), expected.right(), 3));
    QVERIFY(near(filled.top(), expected.top(), 3) && near(filled.bottom(), expected.bottom(), 3));
    QVERIFY(polygon_of(*region).containsPoint(QPointF(300, 400), Qt::OddEvenFill));
    QVERIFY(polygon_of(*region).containsPoint(QPointF(150, 450), Qt::OddEvenFill));
}

void CoreTests::flood_fill_splits_rect_divided_by_line()
{
    const Stroke box = shape_stroke({ ShapeKind::Rectangle, { { 100, 100 }, { 300, 100 }, { 300, 300 }, { 100, 300 } } }, 1);
    const Stroke divider = stroke_of(jittered(polyline({ { 200, 96 }, { 201, 304 } }, 60), 0.3, 72), 2);
    const auto left = scribble_fill_region({ box, divider }, zigzag_points(QRectF(110, 250, 30, 30), 6, 73));
    QVERIFY(left.has_value());
    const QRectF left_bounds = bounds_of(*left);
    QVERIFY(near(left_bounds.left(), 100, 2.5) && near(left_bounds.right(), 200, 2.5));
    QVERIFY(near(left_bounds.top(), 100, 2.5) && near(left_bounds.bottom(), 300, 2.5));
    const auto right = scribble_fill_region({ box, divider }, zigzag_points(QRectF(230, 120, 30, 30), 6, 74));
    QVERIFY(right.has_value());
    QVERIFY(near(bounds_of(*right).left(), 200, 2.5) && near(bounds_of(*right).right(), 300, 2.5));
}

void CoreTests::flood_fill_leak_falls_back_to_hull()
{
    const Stroke cup = stroke_of(jittered(polyline({ { 100, 100 }, { 100, 300 }, { 300, 300 }, { 300, 100 } }, 50), 0.3, 75), 1);
    const Points scribble = zigzag_points(QRectF(180, 200, 40, 30), 6, 76);
    const auto region = scribble_fill_region({ cup }, scribble);
    QVERIFY(region.has_value());
    const QRectF hull_bounds = bounds_of(*region);
    const QRectF scribble_bounds = bounds_of(scribble);
    QVERIFY(near(hull_bounds.left(), scribble_bounds.left(), 0.01) && near(hull_bounds.bottom(), scribble_bounds.bottom(), 0.01));
    const Stroke gap = stroke_of(jittered(wobbly_loop({ 300, 400 }, 200, 150, 12), 0.3, 77), 2);
    const auto leaked = scribble_fill_region({ gap }, zigzag_points(QRectF(280, 380, 40, 30), 6, 78));
    QVERIFY(leaked.has_value());
    QVERIFY(bounds_of(*leaked).width() < 45);
}

void CoreTests::flood_fill_of_shape_keeps_geometry()
{
    const ShapeGeometry circle { ShapeKind::Ellipse, { { 200, 200 }, { 260, 200 }, { 200, 260 } } };
    const std::vector<Stroke> strokes { shape_stroke(circle, 1) };
    const auto region = scribble_fill_region(strokes, zigzag_points(QRectF(220, 220, 20, 15), 6, 79));
    QVERIFY(region.has_value());
    QVERIFY(same_points(*region, shape_points(circle, 1)));
    const auto geometry = region_shape(strokes, *region);
    QVERIFY(geometry && geometry->kind == ShapeKind::Ellipse);
    QVERIFY(!region_shape(strokes, zigzag_points(QRectF(220, 220, 20, 15), 6, 79)).has_value());
}

void CoreTests::flood_fill_is_fast_on_dense_page()
{
    std::vector<Stroke> strokes;
    std::mt19937 generator(80);
    std::uniform_real_distribution<double> wiggle(-4, 4);
    for (int line = 0; line < 40; ++line)
        for (int word = 0; word < 12; ++word) {
            std::vector<QPointF> path;
            for (int i = 0; i < 40; ++i)
                path.emplace_back(30 + word * 45 + i, 30 + line * 20 + wiggle(generator));
            strokes.push_back(stroke_of(jittered(path, 0.2, unsigned(line * 12 + word)), std::uint64_t(strokes.size() + 1)));
        }
    strokes.push_back(stroke_of(jittered(wobbly_loop({ 297, 421 }, 260, 380, 1.0), 0.3, 81), 999));
    const Points scribble = zigzag_points(QRectF(280, 400, 6, 6), 6, 82);
    const double enclosed_ms = fastest_fill_ms(strokes, scribble);
    QVERIFY(scribble_fill_region(strokes, scribble).has_value());
    QVERIFY(bounds_of(*scribble_fill_region(strokes, scribble)).width() > 400);
    strokes.pop_back();
    const double leak_ms = fastest_fill_ms(strokes, scribble);
    strokes.push_back(stroke_of(jittered(polyline({ { 150, 250 }, { 450, 250 }, { 450, 550 }, { 150, 550 }, { 150, 250 } }, 100), 0.3, 83), 1000));
    const double box_ms = fastest_fill_ms(strokes, scribble);
    QVERIFY(bounds_of(*scribble_fill_region(strokes, scribble)).width() > 295);
    qInfo("flood fill cpu time: enclosed %.1f ms, leak %.1f ms, sharp box %.1f ms", enclosed_ms, leak_ms, box_ms);
    QVERIFY(enclosed_ms < 60);
    QVERIFY(leak_ms < 60);
    QVERIFY(box_ms < 60);
}

void CoreTests::flood_fill_reaches_acute_corners_of_crossing_lines()
{
    const std::vector<Stroke> strokes = crossing::strokes();
    const double half = crossing::half_width();
    for (const crossing::Region& area : crossing::regions()) {
        const auto region = scribble_fill_region(strokes, zigzag_points(area.scribble_area, 7, 90));
        QVERIFY(region.has_value());
        const QPolygonF fill = polygon_of(*region);
        for (const QPointF& sample : crossing::corner_samples(area, 1.0))
            QVERIFY2(fill.containsPoint(sample, Qt::OddEvenFill), qPrintable(QString("corner %1,%2").arg(sample.x()).arg(sample.y())));
        for (const QPointF& sample : crossing::edge_samples(area, half + 0.4, 12))
            QVERIFY2(fill.containsPoint(sample, Qt::OddEvenFill), qPrintable(QString("edge %1,%2").arg(sample.x()).arg(sample.y())));
        for (const QPointF& sample : crossing::edge_samples(area, -(half + 0.75), 12))
            QVERIFY2(!fill.containsPoint(sample, Qt::OddEvenFill), qPrintable(QString("beyond %1,%2").arg(sample.x()).arg(sample.y())));
        for (const QPointF& sample : crossing::corners(area, -(half + 0.75)))
            QVERIFY2(!fill.containsPoint(sample, Qt::OddEvenFill), qPrintable(QString("beyond corner %1,%2").arg(sample.x()).arg(sample.y())));
    }
}

void CoreTests::storage_roundtrips_shape_and_loads_version_one()
{
    QTemporaryDir dir;
    const QString path = dir.filePath("shape.quill");
    Document document = sample_document(path);
    const ShapeGeometry box { ShapeKind::Rectangle, { { 10, 10 }, { 60, 10 }, { 60, 40.5 }, { 10, 40.5 } } };
    document.pages[0].strokes.push_back(shape_stroke(box, 9));
    Stroke fill = shape_stroke(box, 10);
    fill.kind = StrokeKind::Fill;
    document.pages[0].strokes.push_back(fill);
    document.next_stroke_id = 11;
    QVERIFY(!save_document(document).has_value());
    const auto loaded = load_document(path);
    QVERIFY(loaded && same_document(*loaded, document));
    for (std::size_t index : { std::size_t(2), std::size_t(3) }) {
        const auto& shape = loaded->pages[0].strokes[index].shape;
        QVERIFY(shape && shape->kind == ShapeKind::Rectangle);
        QCOMPARE(shape->anchors, box.anchors);
    }
    QVERIFY(!loaded->pages[0].strokes[0].shape.has_value());
    const QString old_path = dir.filePath("old.quill");
    QVERIFY(write_bytes(old_path, R"({"format":"quill","version":1,"next_stroke_id":3,"pages":[{"strokes":[{"id":2,"kind":"pen","width":2,"points":""}]}]})"));
    const auto old = load_document(old_path);
    QVERIFY(old && old->pages[0].strokes.size() == 1 && !old->pages[0].strokes[0].shape);
}

void CoreTests::snaps_shapes_to_strokes()
{
    const Stroke box = shape_stroke({ ShapeKind::Rectangle, { { 100, 100 }, { 200, 100 }, { 200, 200 }, { 100, 200 } } }, 1);
    const Stroke scrawl = stroke_of(jittered(polyline({ { 400, 400 }, { 450, 430 } }, 10), 0, 83), 2);
    const std::vector<Stroke> strokes { box, scrawl };
    const auto to_corner = snap_shape_to_strokes({ ShapeKind::Line, { { 203, 97 }, { 300, 40 } } }, strokes, 6);
    QCOMPARE(to_corner.anchors[0], QPointF(200, 100));
    QCOMPARE(to_corner.anchors[1], QPointF(300, 40));
    const auto to_edge = snap_shape_to_strokes({ ShapeKind::Line, { { 30, 151 }, { 96, 150 } } }, strokes, 6);
    QVERIFY(near_point(to_edge.anchors[1], { 100, 151 }, 0.01));
    QVERIFY(near(to_edge.anchors[0].y(), to_edge.anchors[1].y(), 1e-9));
    const auto to_raw_end = snap_shape_to_strokes({ ShapeKind::Line, { { 454, 433 }, { 600, 600 } } }, strokes, 6);
    QVERIFY(near_point(to_raw_end.anchors[0], QPointF(strokes[1].points.back().x, strokes[1].points.back().y), 1e-4));
    const auto vertical = snap_shape_to_strokes({ ShapeKind::Line, { { 500, 50 }, { 505, 150 } } }, strokes, 6);
    QVERIFY(near(vertical.anchors[1].x(), 500, 1e-9) && near(vertical.anchors[1].y(), 50 + std::hypot(5, 100), 1e-9));
    const auto slanted = snap_shape_to_strokes({ ShapeKind::Line, { { 500, 50 }, { 520, 150 } } }, strokes, 6);
    QCOMPARE(slanted.anchors[1], QPointF(520, 150));
    const ShapeGeometry near_box { ShapeKind::Rectangle, { { 203, 104 }, { 263, 104 }, { 263, 154 }, { 203, 154 } } };
    const auto snapped_box = snap_shape_to_strokes(near_box, strokes, 6);
    QCOMPARE(snapped_box.anchors[0], QPointF(200, 100));
    QCOMPARE(snapped_box.anchors[2], QPointF(260, 150));
    const auto snapped_ellipse = snap_shape_to_strokes({ ShapeKind::Ellipse, { { 98, 103 }, { 128, 103 }, { 98, 123 } } }, strokes, 6);
    QCOMPARE(snapped_ellipse.anchors[0], QPointF(100, 100));
    QCOMPARE(snapped_ellipse.anchors[1], QPointF(130, 100));
    const auto snapped_triangle = snap_shape_to_strokes({ ShapeKind::Triangle, { { 202, 202 }, { 300, 300 }, { 250, 350 } } }, strokes, 6);
    QCOMPARE(snapped_triangle.anchors[0], QPointF(200, 200));
    QCOMPARE(snapped_triangle.anchors[1], QPointF(300, 300));
    const auto far = snap_shape_to_strokes({ ShapeKind::Line, { { 30, 30 }, { 60, 70 } } }, strokes, 6);
    QCOMPARE(far.anchors, (std::vector<QPointF> { { 30, 30 }, { 60, 70 } }));
}

void CoreTests::moves_shape_anchors()
{
    const ShapeGeometry line { ShapeKind::Line, { { 0, 0 }, { 10, 0 } } };
    QCOMPARE(shape_handles(line), line.anchors);
    QCOMPARE(move_shape_anchor(line, 1, { 20, 5 }).anchors[1], QPointF(20, 5));
    const ShapeGeometry box { ShapeKind::Rectangle, { { 0, 0 }, { 100, 0 }, { 100, 50 }, { 0, 50 } } };
    QCOMPARE(shape_handles(box), box.anchors);
    QCOMPARE(move_shape_anchor(box, 2, { 120, 80 }).anchors, (std::vector<QPointF> { { 0, 0 }, { 120, 0 }, { 120, 80 }, { 0, 80 } }));
    QCOMPARE(move_shape_anchor(box, 0, { 10, 20 }).anchors, (std::vector<QPointF> { { 10, 20 }, { 100, 20 }, { 100, 50 }, { 10, 50 } }));
    QTransform rotation;
    rotation.rotate(30);
    ShapeGeometry tilted = box;
    for (QPointF& corner : tilted.anchors)
        corner = rotation.map(corner);
    const auto moved = move_shape_anchor(tilted, 2, rotation.map(QPointF(150, 70)));
    QVERIFY(near_point(moved.anchors[0], tilted.anchors[0], 1e-9));
    QVERIFY(near_point(moved.anchors[1], rotation.map(QPointF(150, 0)), 1e-9));
    QVERIFY(near_point(moved.anchors[3], rotation.map(QPointF(0, 70)), 1e-9));
    const ShapeGeometry triangle { ShapeKind::Triangle, { { 0, 0 }, { 10, 0 }, { 5, 8 } } };
    QCOMPARE(move_shape_anchor(triangle, 2, { 5, 20 }).anchors[2], QPointF(5, 20));
    const ShapeGeometry ellipse { ShapeKind::Ellipse, { { 50, 50 }, { 80, 50 }, { 50, 70 } } };
    QCOMPARE(shape_handles(ellipse), (std::vector<QPointF> { { 80, 50 }, { 50, 70 }, { 20, 50 }, { 50, 30 } }));
    QCOMPARE(move_shape_anchor(ellipse, 0, { 100, 57 }).anchors, (std::vector<QPointF> { { 60, 50 }, { 100, 50 }, { 60, 70 } }));
    QCOMPARE(move_shape_anchor(ellipse, 3, { 40, 10 }).anchors, (std::vector<QPointF> { { 50, 40 }, { 80, 40 }, { 50, 70 } }));
    QCOMPARE(move_shape_anchor(ellipse, 4, { 0, 0 }).anchors, ellipse.anchors);
}

void CoreTests::transforms_strokes_and_shapes()
{
    Stroke stroke = shape_stroke({ ShapeKind::Ellipse, { { 10, 10 }, { 20, 10 }, { 10, 15 } } }, 3);
    stroke.width = 2;
    QTransform scale;
    scale.translate(5, 0);
    scale.scale(2, 8);
    const Stroke scaled = transform_stroke(stroke, scale);
    QCOMPARE(scaled.width, 8.0f);
    QCOMPARE(scaled.shape->anchors, (std::vector<QPointF> { { 25, 80 }, { 45, 80 }, { 25, 120 } }));
    QCOMPARE(scaled.points[0].x, 45.0f);
    QCOMPARE(scaled.points[0].y, 80.0f);
    QCOMPARE(scaled.points[0].pressure, 0.5f);
    const Points regenerated = shape_points(*scaled.shape, 0.5f);
    QCOMPARE(regenerated.size(), scaled.points.size());
    for (std::size_t i = 0; i < regenerated.size(); ++i)
        QVERIFY(near(regenerated[i].x, scaled.points[i].x, 1e-3) && near(regenerated[i].y, scaled.points[i].y, 1e-3));
    Stroke fill = stroke;
    fill.kind = StrokeKind::Fill;
    QCOMPARE(transform_stroke(fill, scale).width, 2.0f);
    Stroke raw = line_stroke({ 0, 0 }, { 10, 10 });
    QVERIFY(!transform_stroke(raw, scale).shape.has_value());
}

void CoreTests::replace_and_transform_undo_in_one_step()
{
    Document document = new_notebook({}, PageTemplate::Blank);
    document.pages[0].strokes = { shape_stroke({ ShapeKind::Line, { { 0, 0 }, { 10, 0 } } }, 1), with_id(line_stroke({ 0, 5 }, { 9, 5 }), 2) };
    document.next_stroke_id = 3;
    auto store = store_with(document);
    QSignalSpy history(store.get(), &DocumentStore::historyChanged);
    Stroke edited = store->document().pages[0].strokes[0];
    edited.shape = move_shape_anchor(*edited.shape, 1, { 20, 0 });
    edited.points = shape_points(*edited.shape, 0.5f);
    Stroke unknown = edited;
    unknown.id = 77;
    store->replace_strokes_inplace(0, { edited, unknown });
    QCOMPARE(history.count(), 1);
    QCOMPARE(store->document().pages[0].strokes[0].shape->anchors[1], QPointF(20, 0));
    QCOMPARE(stroke_ids(store->document().pages[0]), (std::vector<std::uint64_t> { 1, 2 }));
    store->undo();
    QCOMPARE(store->document().pages[0].strokes[0].shape->anchors[1], QPointF(10, 0));
    store->redo();
    QCOMPARE(store->document().pages[0].strokes[0].shape->anchors[1], QPointF(20, 0));
    QTransform doubling;
    doubling.scale(2, 2);
    store->transform_strokes_inplace(0, { 1, 2 }, doubling);
    QCOMPARE(history.count(), 4);
    QCOMPARE(store->document().pages[0].strokes[0].shape->anchors[1], QPointF(40, 0));
    QCOMPARE(store->document().pages[0].strokes[1].points[0].y, 10.0f);
    store->undo();
    QCOMPARE(store->document().pages[0].strokes[1].points[0].y, 5.0f);
    QCOMPARE(store->document().pages[0].strokes[0].shape->anchors[1], QPointF(20, 0));
    store->move_strokes_inplace(0, { 1 }, QPointF(3, 4));
    QCOMPARE(store->document().pages[0].strokes[0].shape->anchors[0], QPointF(3, 4));
    const auto copies = store->duplicate_strokes_inplace(0, { 1 }, QPointF(1, 1));
    QCOMPARE(store->document().pages[0].strokes.back().shape->anchors[0], QPointF(4, 5));
    QCOMPARE(int(copies.size()), 1);
    const int steps = int(history.count());
    store->replace_strokes_inplace(0, { unknown });
    store->transform_strokes_inplace(0, { 1 }, QTransform());
    QCOMPARE(int(history.count()), steps);
}
