#include "pdf_tests.h"

#include "../src/exporter.h"
#include "../src/mupdfcontext.h"
#include "../src/pdfengine.h"
#include "../src/strokeoutline.h"

#include <QCryptographicHash>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <algorithm>
#include <array>
#include <string>
#include <thread>

namespace {

struct PageSpec {
    fz_rect mediabox;
    std::optional<fz_rect> cropbox;
    int rotate = 0;
};

const std::vector<PageSpec> sample_pages{
    {{0, 0, 595, 842}, std::nullopt, 0},
    {{0, 0, 595, 842}, std::nullopt, 90},
    {{0, 0, 600, 800}, fz_rect{50, 100, 350, 500}, 0},
};

const std::string sample_text = "BT /F1 24 Tf 72 700 Td (Hello Quill) Tj ET\n";

void add_spec_page_inplace(fz_context* ctx, pdf_document* document, const PageSpec& spec, fz_buffer* contents)
{
    pdf_obj* resources = pdf_new_dict(ctx, document, 1);
    pdf_obj* fonts = pdf_dict_put_dict(ctx, resources, PDF_NAME(Font), 1);
    pdf_obj* font = pdf_dict_puts_dict(ctx, fonts, "F1", 4);
    pdf_dict_put(ctx, font, PDF_NAME(Type), PDF_NAME(Font));
    pdf_dict_put(ctx, font, PDF_NAME(Subtype), PDF_NAME(Type1));
    pdf_dict_put_name(ctx, font, PDF_NAME(BaseFont), "Helvetica");
    pdf_dict_put(ctx, font, PDF_NAME(Encoding), PDF_NAME(WinAnsiEncoding));
    pdf_obj* page = pdf_add_page(ctx, document, spec.mediabox, spec.rotate, resources, contents);
    if (spec.cropbox)
        pdf_dict_put_rect(ctx, page, PDF_NAME(CropBox), *spec.cropbox);
    pdf_insert_page(ctx, document, -1, page);
    pdf_drop_obj(ctx, page);
    pdf_drop_obj(ctx, resources);
}

bool write_sample_pdf(const QString& path)
{
    fz_context* ctx = thread_context();
    const QByteArray encoded = QFile::encodeName(path);
    const auto bytes = reinterpret_cast<const unsigned char*>(sample_text.data());
    pdf_document* raw_document = nullptr;
    fz_buffer* raw_contents = nullptr;
    const auto error = fz_guarded(ctx, [&] {
        raw_document = pdf_create_document(ctx);
        raw_contents = fz_new_buffer_from_copied_data(ctx, bytes, sample_text.size());
        for (const PageSpec& spec : sample_pages)
            add_spec_page_inplace(ctx, raw_document, spec, raw_contents);
        pdf_save_document(ctx, raw_document, encoded.constData(), &pdf_default_write_options);
    });
    const auto contents = fz_own<fz_drop_buffer>(ctx, raw_contents);
    const auto document = fz_own<pdf_drop_document>(ctx, raw_document);
    return !error;
}

QString page_text(const QString& path, int page_index)
{
    fz_context* ctx = thread_context();
    const QByteArray encoded = QFile::encodeName(path);
    fz_document* raw_document = nullptr;
    fz_page* raw_page = nullptr;
    fz_stext_page* raw_text = nullptr;
    fz_buffer* raw_buffer = nullptr;
    QString text;
    fz_guarded(ctx, [&] {
        raw_document = fz_open_document(ctx, encoded.constData());
        raw_page = fz_load_page(ctx, raw_document, page_index);
        raw_text = fz_new_stext_page_from_page(ctx, raw_page, nullptr);
        raw_buffer = fz_new_buffer_from_stext_page(ctx, raw_text);
    });
    if (raw_buffer != nullptr)
        text = QString::fromUtf8(fz_string_from_buffer(ctx, raw_buffer));
    const auto buffer = fz_own<fz_drop_buffer>(ctx, raw_buffer);
    const auto stext = fz_own<fz_drop_stext_page>(ctx, raw_text);
    const auto page = fz_own<fz_drop_page>(ctx, raw_page);
    const auto document = fz_own<fz_drop_document>(ctx, raw_document);
    return text;
}

QByteArray file_hash(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
}

int darkest_gray_near(const QImage& image, QPoint center)
{
    int darkest = 255;
    for (int dy = -2; dy <= 2; ++dy) {
        for (int dx = -2; dx <= 2; ++dx) {
            const QPoint point = center + QPoint(dx, dy);
            if (image.rect().contains(point))
                darkest = std::min(darkest, qGray(image.pixel(point)));
        }
    }
    return darkest;
}

bool has_dark_pixel(const QImage& image)
{
    for (int row = 0; row < image.height(); ++row) {
        for (int column = 0; column < image.width(); ++column) {
            if (qGray(image.pixel(column, row)) < 100)
                return true;
        }
    }
    return false;
}

Stroke line_stroke(QPointF from, QPointF to, StrokeKind kind, std::uint32_t argb, float width)
{
    Stroke stroke;
    stroke.kind = kind;
    stroke.argb = argb;
    stroke.width = width;
    for (int i = 0; i <= 10; ++i) {
        const QPointF point = from + (to - from) * (i / 10.0);
        stroke.points.push_back({float(point.x()), float(point.y()), 1.0f});
    }
    return stroke;
}

Page source_page(int index, QSizeF size, std::vector<Stroke> strokes)
{
    return Page{index, PageTemplate::Blank, float(size.width()), float(size.height()), std::move(strokes)};
}

Document sample_document(const QString& pdf_path)
{
    Document document;
    document.pdf_path = pdf_path;
    document.pages.push_back(source_page(0, {595, 842}, {line_stroke({100, 100}, {300, 100}, StrokeKind::Pen, 0xff000000, 4)}));
    document.pages.push_back(Page{-1, PageTemplate::Lined, 595, 842, {line_stroke({50, 50}, {200, 50}, StrokeKind::Pen, 0xff0000ff, 4)}});
    document.pages.push_back(source_page(1, {842, 595}, {line_stroke({100, 500}, {400, 500}, StrokeKind::Pen, 0xff000000, 4)}));
    document.pages.push_back(source_page(2, {300, 400}, {
        line_stroke({20, 30}, {200, 30}, StrokeKind::Pen, 0xff000000, 4),
        line_stroke({20, 200}, {200, 200}, StrokeKind::Highlighter, 0xffffff00, 12),
    }));
    return document;
}

struct Fixture {
    QTemporaryDir dir;
    QString pdf_path = dir.filePath(QStringLiteral("sample.pdf"));
    QString out_path = dir.filePath(QStringLiteral("sample.annotated.pdf"));
    bool ready = write_sample_pdf(pdf_path);
};

}

void PdfTests::info_reports_rendered_page_sizes()
{
    const Fixture fixture;
    QVERIFY(fixture.ready);
    const std::optional<PdfInfo> info = load_pdf_info(fixture.pdf_path);
    QVERIFY(info.has_value());
    QCOMPARE(info->page_sizes_pt.size(), std::size_t(3));
    QCOMPARE(info->page_sizes_pt[0], QSizeF(595, 842));
    QCOMPARE(info->page_sizes_pt[1], QSizeF(842, 595));
    QCOMPARE(info->page_sizes_pt[2], QSizeF(300, 400));
}

void PdfTests::info_of_missing_file_is_empty()
{
    QVERIFY(!load_pdf_info(QStringLiteral("/nonexistent/quill.pdf")).has_value());
    QVERIFY(render_pdf_page(QStringLiteral("/nonexistent/quill.pdf"), 0, 1).isNull());
}

void PdfTests::render_has_expected_size_and_content()
{
    const Fixture fixture;
    QVERIFY(fixture.ready);
    const QImage image = render_pdf_page(fixture.pdf_path, 0, 2.0f);
    QCOMPARE(image.size(), QSize(1190, 1684));
    QVERIFY(has_dark_pixel(image));
    QCOMPARE(render_pdf_page(fixture.pdf_path, 1, 1.0f).size(), QSize(842, 595));
    QVERIFY(render_pdf_page(fixture.pdf_path, 7, 1.0f).isNull());
}

void PdfTests::render_from_three_threads()
{
    const Fixture fixture;
    QVERIFY(fixture.ready);
    std::array<int, 3> successes{};
    std::vector<std::thread> threads;
    for (int i = 0; i < 3; ++i) {
        threads.emplace_back([&fixture, &successes, i] {
            for (int round = 0; round < 6; ++round) {
                const QImage image = render_pdf_page(fixture.pdf_path, round % 3, 1.0f + 0.25f * i);
                successes.at(i) += image.isNull() ? 0 : 1;
            }
        });
    }
    for (std::thread& thread : threads)
        thread.join();
    QCOMPARE(successes, (std::array<int, 3>{6, 6, 6}));
}

void PdfTests::renderer_emits_latest_request()
{
    const Fixture fixture;
    QVERIFY(fixture.ready);
    PageRenderer renderer;
    QSignalSpy spy(&renderer, &PageRenderer::rendered);
    renderer.request(fixture.pdf_path, 0, 0.5f);
    renderer.request(fixture.pdf_path, 0, 0.75f);
    renderer.request(fixture.pdf_path, 0, 1.0f);
    QTRY_VERIFY(!spy.isEmpty() && spy.last().at(2).toFloat() == 1.0f);
    QVERIFY(spy.size() <= 2);
    const QImage image = spy.last().at(3).value<QImage>();
    QCOMPARE(image.size(), QSize(595, 842));
}

void PdfTests::renderer_cancel_all_drops_results()
{
    const Fixture fixture;
    QVERIFY(fixture.ready);
    PageRenderer renderer;
    QSignalSpy spy(&renderer, &PageRenderer::rendered);
    for (int i = 0; i < 3; ++i)
        renderer.request(fixture.pdf_path, i, 1.0f);
    renderer.cancel_all();
    QTest::qWait(300);
    QCOMPARE(spy.size(), 0);
}

void PdfTests::outline_of_single_point_is_dot()
{
    Stroke stroke;
    stroke.width = 4;
    stroke.points.push_back({10, 10, 1});
    const std::vector<QPointF> outline = stroke_outline(stroke);
    QVERIFY(outline.size() > 8);
    for (const QPointF& point : outline)
        QVERIFY(qAbs(QLineF(QPointF(10, 10), point).length() - 2.0) < 1e-4);
    QVERIFY(stroke_outline(Stroke{}).empty());
}

void PdfTests::outline_width_follows_pressure()
{
    Stroke stroke = line_stroke({0, 0}, {100, 0}, StrokeKind::Pen, 0xff000000, 4);
    for (InkPoint& point : stroke.points)
        point.pressure = 0.5f;
    const std::vector<QPointF> outline = stroke_outline(stroke);
    const auto [low, high] = std::ranges::minmax(outline, {}, [](const QPointF& point) { return point.y(); });
    QVERIFY(qAbs(low.y() + 1.0) < 1e-4);
    QVERIFY(qAbs(high.y() - 1.0) < 1e-4);
}

void PdfTests::outline_highlighter_ignores_pressure()
{
    Stroke stroke = line_stroke({0, 0}, {100, 0}, StrokeKind::Highlighter, 0xffffff00, 10);
    for (InkPoint& point : stroke.points)
        point.pressure = 0.2f;
    const std::vector<QPointF> outline = stroke_outline(stroke);
    const auto [low, high] = std::ranges::minmax(outline, {}, [](const QPointF& point) { return point.y(); });
    QVERIFY(qAbs(high.y() - low.y() - 10.0) < 1e-4);
}

void PdfTests::export_mixes_pdf_and_blank_pages()
{
    const Fixture fixture;
    QVERIFY(fixture.ready);
    const std::optional<QString> error = export_pdf(sample_document(fixture.pdf_path), fixture.out_path);
    QVERIFY2(!error, qPrintable(error.value_or(QString())));
    QVERIFY(!QFile::exists(fixture.out_path + QStringLiteral(".tmp")));
    const std::optional<PdfInfo> info = load_pdf_info(fixture.out_path);
    QVERIFY(info.has_value());
    const std::vector<QSizeF> expected{{595, 842}, {595, 842}, {842, 595}, {300, 400}};
    QCOMPARE(info->page_sizes_pt, expected);
    const QImage lined = render_pdf_page(fixture.out_path, 1, 4.0f);
    const int line_gray = qGray(lined.pixel(1200, int((72 + 24) * 4)));
    QVERIFY(line_gray < 240 && line_gray > 120);
    QCOMPARE(qGray(lined.pixel(1200, int((72 + 12) * 4))), 255);
}

void PdfTests::export_draws_strokes_where_model_says()
{
    const Fixture fixture;
    QVERIFY(fixture.ready);
    QVERIFY(!export_pdf(sample_document(fixture.pdf_path), fixture.out_path));
    const QImage first = render_pdf_page(fixture.out_path, 0, 1.0f);
    QVERIFY(darkest_gray_near(first, {200, 100}) < 60);
    QVERIFY(darkest_gray_near(first, {200, 60}) > 240);
    const QImage blank = render_pdf_page(fixture.out_path, 1, 1.0f);
    QVERIFY(qBlue(blank.pixel(120, 50)) > 200 && qRed(blank.pixel(120, 50)) < 60);
    const QImage rotated = render_pdf_page(fixture.out_path, 2, 1.0f);
    QVERIFY(darkest_gray_near(rotated, {250, 500}) < 60);
    QVERIFY(darkest_gray_near(rotated, {250, 540}) > 240);
    const QImage cropped = render_pdf_page(fixture.out_path, 3, 1.0f);
    QVERIFY(darkest_gray_near(cropped, {100, 30}) < 60);
    const QRgb highlight = cropped.pixel(110, 200);
    QVERIFY(qRed(highlight) > 230 && qGreen(highlight) > 230);
    QVERIFY(qBlue(highlight) > 130 && qBlue(highlight) < 200);
}

void PdfTests::export_keeps_text_and_source()
{
    const Fixture fixture;
    QVERIFY(fixture.ready);
    const QByteArray before = file_hash(fixture.pdf_path);
    QVERIFY(!export_pdf(sample_document(fixture.pdf_path), fixture.out_path));
    QCOMPARE(file_hash(fixture.pdf_path), before);
    QVERIFY(page_text(fixture.out_path, 0).contains(QStringLiteral("Hello Quill")));
    QVERIFY(page_text(fixture.out_path, 2).contains(QStringLiteral("Hello Quill")));
}

void PdfTests::export_refuses_to_overwrite_source()
{
    const Fixture fixture;
    QVERIFY(fixture.ready);
    const QByteArray before = file_hash(fixture.pdf_path);
    QVERIFY(export_pdf(sample_document(fixture.pdf_path), fixture.pdf_path).has_value());
    QCOMPARE(file_hash(fixture.pdf_path), before);
    Document missing_page = sample_document(fixture.pdf_path);
    missing_page.pages.push_back(source_page(9, {595, 842}, {}));
    QVERIFY(export_pdf(missing_page, fixture.out_path).has_value());
    QVERIFY(!QFile::exists(fixture.out_path));
}

void PdfTests::outline_of_fill_is_its_polygon()
{
    Stroke fill;
    fill.kind = StrokeKind::Fill;
    fill.width = 30;
    fill.points = {{0, 0, 1}, {10, 0, 1}, {10, 10, 1}};
    const std::vector<QPointF> expected{{0, 0}, {10, 0}, {10, 10}};
    QCOMPARE(stroke_outline(fill), expected);
}

void PdfTests::export_draws_fills_under_ink()
{
    const Fixture fixture;
    QVERIFY(fixture.ready);
    Stroke opaque;
    opaque.kind = StrokeKind::Fill;
    opaque.argb = 0xffff0000;
    opaque.points = {{100, 100, 1}, {200, 100, 1}, {200, 200, 1}, {100, 200, 1}};
    Stroke translucent = opaque;
    translucent.argb = 0x800000ff;
    translucent.points = {{300, 100, 1}, {400, 100, 1}, {400, 200, 1}, {300, 200, 1}};
    const Stroke ink = line_stroke({90, 150}, {210, 150}, StrokeKind::Pen, 0xff000000, 6);
    Document document = sample_document(fixture.pdf_path);
    document.pages[1].strokes = {ink, opaque, translucent};
    document.pages[0].strokes.push_back(translucent);
    QVERIFY(!export_pdf(document, fixture.out_path));
    const QImage blank = render_pdf_page(fixture.out_path, 1, 1.0f);
    const QRgb red = blank.pixel(150, 120);
    QVERIFY(qRed(red) > 230 && qGreen(red) < 30 && qBlue(red) < 30);
    QVERIFY(darkest_gray_near(blank, {150, 150}) < 40);
    const QRgb blended = blank.pixel(350, 150);
    QVERIFY(qBlue(blended) > 230 && qRed(blended) > 100 && qRed(blended) < 160);
    QCOMPARE(qGray(blank.pixel(250, 150)), 255);
    const QImage source = render_pdf_page(fixture.out_path, 0, 1.0f);
    const QRgb source_blended = source.pixel(350, 150);
    QVERIFY(qBlue(source_blended) > 230 && qRed(source_blended) > 100 && qRed(source_blended) < 160);
}
