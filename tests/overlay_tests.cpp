#include "overlay_tests.h"

#include "coveredregion.h"
#include "documentstore.h"
#include "einkrender.h"
#include "gpuwindow.h"
#include "inkcanvas.h"
#include "overlaystate.h"
#include "pdfengine.h"
#include "penoverlay.h"
#include <QFile>
#include <QPointingDevice>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTabletEvent>
#include <QTemporaryDir>
#include <QTest>
#include <memory>

namespace {

class FakePenOverlay : public PenOverlay {
public:
    bool available() const override { return usable; }
    void set_region(const OverlayRegion& next) override { region = next; }
    void set_style(const OverlayStyle& next) override { style = next; }
    void set_mode(OverlayMode next) override
    {
        mode = next;
        modes.push_back(next);
    }
    void set_fast_refresh(bool next) override { fast = next; }
    void refresh() override { ++refreshes; }

    bool usable = true;
    OverlayRegion region;
    OverlayStyle style;
    OverlayMode mode = OverlayMode::Closed;
    std::vector<OverlayMode> modes;
    bool fast = false;
    int refreshes = 0;
};

struct Fixture {
    FakePenOverlay overlay;
    DocumentStore store;
    std::unique_ptr<GpuWindow> gpu;
    InkCanvas* canvas = nullptr;
};

const QPointingDevice& stylus()
{
    static const QPointingDevice device("pen", 9101, QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Pen,
        QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 2);
    return device;
}

Document blank_document(int pages)
{
    Document document;
    document.pages.resize(static_cast<std::size_t>(pages));
    return document;
}

void present_inplace(Fixture& fixture)
{
    emit fixture.gpu->window.afterAnimating();
    grab_gpu_window(*fixture.gpu);
    emit fixture.gpu->window.frameSwapped();
}

bool arm_inplace(Fixture& fixture)
{
    return QTest::qWaitFor([&fixture] {
        present_inplace(fixture);
        return fixture.overlay.mode == OverlayMode::Inking;
    }, 3000);
}

std::unique_ptr<Fixture> make_fixture(int pages, bool with_overlay = true)
{
    auto fixture = std::make_unique<Fixture>();
    fixture->gpu = make_gpu_window(QSize(600, 800));
    if (!fixture->gpu)
        return nullptr;
    InkCanvas::set_shared_pen_overlay(with_overlay ? &fixture->overlay : nullptr);
    fixture->canvas = new InkCanvas(fixture->gpu->window.contentItem());
    fixture->canvas->setSize(QSizeF(600, 800));
    fixture->store.reset_inplace(blank_document(pages));
    fixture->canvas->set_store(&fixture->store);
    present_inplace(*fixture);
    if (with_overlay && !arm_inplace(*fixture))
        return nullptr;
    return fixture;
}

std::vector<PenSample> pen_samples(const std::vector<QPointF>& path, bool eraser = false)
{
    std::vector<PenSample> samples;
    for (std::size_t i = 0; i < path.size(); ++i) {
        const auto index = static_cast<float>(i);
        const SamplePhase phase = i == 0 ? SamplePhase::Begin : SamplePhase::Move;
        samples.push_back({phase, eraser, path[i], 0.3f + 0.02f * index, static_cast<qint64>(i) * 4});
    }
    samples.push_back({SamplePhase::End, eraser, path.back(), 0, static_cast<qint64>(path.size()) * 4});
    return samples;
}

std::vector<PenSample> without_end(std::vector<PenSample> samples)
{
    samples.pop_back();
    return samples;
}

std::vector<PenSample> shifted(std::vector<PenSample> samples, qint64 delay_ms)
{
    for (PenSample& sample : samples)
        sample.time_ms += delay_ms;
    return samples;
}

std::vector<QPointF> wave(QPointF start)
{
    std::vector<QPointF> path;
    for (int i = 0; i < 25; ++i)
        path.push_back(start + QPointF(i * 6.25, 8.5 * (i % 3)));
    return path;
}

std::vector<QPointF> rectangle_path(const QRectF& rect)
{
    std::vector<QPointF> path;
    const std::vector<QPointF> corners {rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft(), rect.topLeft()};
    for (std::size_t i = 0; i + 1 < corners.size(); ++i)
        for (int step = 0; step < 12; ++step)
            path.push_back(corners[i] + (corners[i + 1] - corners[i]) * (step / 12.0));
    path.push_back(rect.topLeft());
    return path;
}

void send_tablet(QWindow* window, QEvent::Type type, QPointF position, double pressure, qint64 time_ms = 0)
{
    const Qt::MouseButtons buttons = type == QEvent::TabletRelease ? Qt::NoButton : Qt::LeftButton;
    QTabletEvent event(type, &stylus(), position, window->mapToGlobal(position), pressure, 0, 0, 0, 0, 0, Qt::NoModifier,
        Qt::LeftButton, buttons);
    event.setTimestamp(static_cast<quint64>(time_ms));
    QCoreApplication::sendEvent(window, &event);
}

void send_as_tablet(QWindow* window, const std::vector<PenSample>& samples)
{
    for (const PenSample& sample : samples) {
        const QEvent::Type type = sample.phase == SamplePhase::Begin ? QEvent::TabletPress
            : sample.phase == SamplePhase::Move                      ? QEvent::TabletMove
                                                                     : QEvent::TabletRelease;
        send_tablet(window, type, sample.position_px, sample.pressure, sample.time_ms);
    }
}

const std::vector<Stroke>& strokes_of(const Fixture& fixture, int page = 0)
{
    return fixture.store.document().pages[static_cast<std::size_t>(page)].strokes;
}

bool same_points(const std::vector<InkPoint>& first, const std::vector<InkPoint>& second)
{
    return std::equal(first.begin(), first.end(), second.begin(), second.end(), [](const InkPoint& left, const InkPoint& right) {
        return left.x == right.x && left.y == right.y && left.pressure == right.pressure;
    });
}

OverlayState in_phase(OverlayPhase phase, qint64 deadline_ms = -1)
{
    return {.phase = phase, .deadline_ms = deadline_ms};
}

void write_line_pdf(const QString& path)
{
    const QByteArray content = "0 0 0 rg 100.3 300.7 3.1 300 re f 0.7 w 0 0 m 500 700 l S\n";
    const QList<QByteArray> objects = {"<< /Type /Catalog /Pages 2 0 R >>", "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] /Contents 4 0 R /Resources << >> >>",
        "<< /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "endstream"};
    QByteArray pdf = "%PDF-1.4\n";
    for (int i = 0; i < objects.size(); ++i)
        pdf += QByteArray::number(i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
    QFile file(path);
    if (file.open(QIODevice::WriteOnly))
        file.write(pdf + "trailer << /Root 1 0 R /Size 5 >>\n%%EOF\n");
}

int largest_difference(const QImage& first, const QImage& second)
{
    int largest = first.size() == second.size() ? 0 : 255;
    for (int y = 0; y < first.height() && largest < 255; ++y)
        for (int x = 0; x < first.width(); ++x)
            largest = std::max(largest, std::abs(qGray(first.pixel(x, y)) - qGray(second.pixel(x, y))));
    return largest;
}

QQuickItem* add_panel(Fixture& fixture, const QRectF& rect)
{
    auto* panel = new QQuickItem(fixture.gpu->window.contentItem());
    panel->setPosition(rect.topLeft());
    panel->setSize(rect.size());
    panel->setAcceptedMouseButtons(Qt::LeftButton);
    return panel;
}

}

void OverlayTests::cleanup()
{
    InkCanvas::set_shared_pen_overlay(nullptr);
}

void OverlayTests::state_arms_only_after_the_frame_is_shown()
{
    const OverlayTiming timing;
    const OverlayStep enabled = overlay_step({}, OverlayEvent::Enable, 0, timing);
    QCOMPARE(enabled.state.phase, OverlayPhase::Handover);
    QVERIFY(enabled.actions.release && enabled.actions.request_frame && !enabled.actions.arm);
    const OverlayStep shown = overlay_step(enabled.state, OverlayEvent::FramePresented, 10, timing);
    QCOMPARE(shown.state.phase, OverlayPhase::Dwelling);
    QCOMPARE(shown.actions, OverlayActions {});
    QCOMPARE(overlay_step(shown.state, OverlayEvent::Tick, 10 + timing.dwell_ms - 1, timing).actions, OverlayActions {});
    const OverlayStep armed = overlay_step(shown.state, OverlayEvent::Tick, 10 + timing.dwell_ms, timing);
    QCOMPARE(armed.state.phase, OverlayPhase::Armed);
    QCOMPARE(armed.actions, OverlayActions {.arm = true});
}

void OverlayTests::state_never_refreshes_while_writing()
{
    for (const OverlayEvent event : {OverlayEvent::ContentChanged, OverlayEvent::BackgroundChanged, OverlayEvent::FramePresented,
             OverlayEvent::Tick, OverlayEvent::Enable, OverlayEvent::PenDown}) {
        const OverlayStep step = overlay_step(in_phase(OverlayPhase::Writing), event, 100000);
        QCOMPARE(step.state.phase, OverlayPhase::Writing);
        QCOMPARE(step.actions, OverlayActions {});
    }
}

void OverlayTests::state_next_pen_down_restarts_idle_delay()
{
    const OverlayTiming timing;
    const OverlayStep lifted = overlay_step(in_phase(OverlayPhase::Writing), OverlayEvent::PenUp, 1000, timing);
    QCOMPARE(lifted.state.deadline_ms, 1000 + timing.idle_ms);
    QCOMPARE(lifted.actions, OverlayActions {});
    const OverlayStep background = overlay_step(lifted.state, OverlayEvent::BackgroundChanged, 1100, timing);
    QCOMPARE(background.state.deadline_ms, lifted.state.deadline_ms);
    const OverlayStep resumed = overlay_step(background.state, OverlayEvent::PenDown, 1200, timing);
    QCOMPARE(resumed.actions, OverlayActions {});
    QCOMPARE(resumed.state.deadline_ms, -1);
    const OverlayStep lifted_again = overlay_step(resumed.state, OverlayEvent::PenUp, 1500, timing);
    const OverlayStep idle = overlay_step(lifted_again.state, OverlayEvent::Tick, 1500 + timing.idle_ms, timing);
    QCOMPARE(idle.state.phase, OverlayPhase::Handover);
    QVERIFY(idle.actions.release && idle.actions.request_frame);
}

void OverlayTests::state_idle_pen_keeps_firmware_ink()
{
    const OverlayTiming timing;
    const OverlayStep lifted = overlay_step(in_phase(OverlayPhase::Writing), OverlayEvent::PenUp, 1000, timing);
    const OverlayStep idle = overlay_step(lifted.state, OverlayEvent::Tick, 1000 + timing.idle_ms, timing);
    QCOMPARE(idle.state, in_phase(OverlayPhase::Armed));
    QCOMPARE(idle.actions, OverlayActions {.request_frame = true});
    QCOMPARE(overlay_step(idle.state, OverlayEvent::FramePresented, 1700, timing).actions, OverlayActions {});
}

void OverlayTests::state_new_background_is_shown_once_pen_rests()
{
    const OverlayTiming timing;
    const OverlayStep loaded = overlay_step(in_phase(OverlayPhase::Writing), OverlayEvent::BackgroundChanged, 900, timing);
    QCOMPARE(loaded.actions, OverlayActions {});
    const OverlayStep lifted = overlay_step(loaded.state, OverlayEvent::PenUp, 1000, timing);
    const OverlayStep idle = overlay_step(lifted.state, OverlayEvent::Tick, 1000 + timing.idle_ms, timing);
    QCOMPARE(idle.actions, (OverlayActions {.release = true, .request_frame = true}));
    QVERIFY(!idle.state.stale);
}

void OverlayTests::state_content_change_releases_then_rearms()
{
    for (const OverlayPhase phase : {OverlayPhase::Armed, OverlayPhase::Settling}) {
        const OverlayStep step = overlay_step(in_phase(phase, 5000), OverlayEvent::ContentChanged, 10);
        QCOMPARE(step.state.phase, OverlayPhase::Handover);
        QCOMPARE(step.actions, (OverlayActions {.release = true, .request_frame = true}));
    }
    const OverlayStep again = overlay_step(in_phase(OverlayPhase::Dwelling, 50), OverlayEvent::ContentChanged, 10);
    QCOMPARE(again.actions, OverlayActions {.request_frame = true});
    QCOMPARE(overlay_step({}, OverlayEvent::ContentChanged, 10).actions, OverlayActions {});
}

void OverlayTests::state_pen_down_during_handover_inks_at_once()
{
    for (const OverlayPhase phase : {OverlayPhase::Handover, OverlayPhase::Dwelling}) {
        const OverlayStep step = overlay_step(in_phase(phase, 50), OverlayEvent::PenDown, 10);
        QCOMPARE(step.state.phase, OverlayPhase::Writing);
        QVERIFY(step.actions.arm);
        QVERIFY(!step.actions.quality_refresh);
    }
}

void OverlayTests::state_live_gesture_ends_with_one_quality_refresh()
{
    for (const OverlayPhase phase : {OverlayPhase::Off, OverlayPhase::Armed}) {
        const OverlayStep started = overlay_step(in_phase(phase), OverlayEvent::LiveStart, 0);
        QVERIFY(started.actions.fast_on);
        QCOMPARE(started.actions.release, phase == OverlayPhase::Armed);
        const OverlayStep ended = overlay_step(started.state, OverlayEvent::LiveEnd, 100);
        QVERIFY(ended.actions.request_frame && !ended.actions.quality_refresh);
        const OverlayStep shown = overlay_step(ended.state, OverlayEvent::FramePresented, 120);
        QVERIFY(shown.actions.fast_off && shown.actions.quality_refresh);
        const OverlayStep later = overlay_step(shown.state, OverlayEvent::FramePresented, 140);
        QVERIFY(!later.actions.quality_refresh);
    }
}

void OverlayTests::state_disable_closes_and_stops_fast_mode()
{
    const OverlayStep live = overlay_step(in_phase(OverlayPhase::Armed), OverlayEvent::LiveStart, 0);
    const OverlayStep ended = overlay_step(live.state, OverlayEvent::PenUp, 10);
    const OverlayStep disabled = overlay_step(ended.state, OverlayEvent::Disable, 20);
    QCOMPARE(disabled.state.phase, OverlayPhase::Off);
    QVERIFY(disabled.actions.close);
    const OverlayStep timed_out = overlay_step(disabled.state, OverlayEvent::Tick, disabled.state.deadline_ms);
    QVERIFY(timed_out.actions.fast_off);
    QCOMPARE(timed_out.state, OverlayState {});
}

void OverlayTests::state_missing_frame_does_not_block_ink()
{
    const OverlayStep waiting = overlay_step({}, OverlayEvent::Enable, 0);
    const OverlayStep timed_out = overlay_step(waiting.state, OverlayEvent::Tick, waiting.state.deadline_ms);
    QCOMPARE(timed_out.state.phase, OverlayPhase::Dwelling);
    QVERIFY(overlay_step(timed_out.state, OverlayEvent::Tick, timed_out.state.deadline_ms).actions.arm);
}

void OverlayTests::ink_gray_keeps_highlighter_light()
{
    QCOMPARE(overlay_color(Qt::black, OverlayPen::Pen), QColor(0, 0, 0));
    QCOMPARE(overlay_color(QColor("#111111"), OverlayPen::Pen), QColor(0, 0, 0));
    QCOMPARE(overlay_color(QColor(0, 0, 0, 0x66), OverlayPen::Highlighter), QColor(153, 153, 153));
    const QColor blue = overlay_color(QColor("#1f5fd6"), OverlayPen::Pen);
    QVERIFY(blue.red() == blue.green() && blue.green() == blue.blue());
}

void OverlayTests::region_excludes_items_above_canvas()
{
    QQuickItem root;
    root.setSize(QSizeF(600, 800));
    auto* below = new QQuickItem(&root);
    below->setSize(QSizeF(600, 800));
    below->setAcceptedMouseButtons(Qt::LeftButton);
    auto* canvas = new QQuickItem(&root);
    canvas->setPosition(QPointF(0, 40));
    canvas->setSize(QSizeF(600, 760));
    auto* group = new QQuickItem(&root);
    auto* toolbar = new QQuickItem(group);
    toolbar->setPosition(QPointF(100, 60));
    toolbar->setSize(QSizeF(200, 50));
    toolbar->setFlag(QQuickItem::ItemHasContents);
    auto* hidden = new QQuickItem(&root);
    hidden->setSize(QSizeF(600, 800));
    hidden->setAcceptedMouseButtons(Qt::LeftButton);
    hidden->setVisible(false);
    auto* strip = new QQuickItem(&root);
    strip->setSize(QSizeF(600, 30));
    strip->setAcceptedMouseButtons(Qt::LeftButton);
    const OverlayRegion region = canvas_region(&root, canvas, 1.0);
    QCOMPARE(region.active, QRect(0, 40, 600, 760));
    QCOMPARE(region.excluded.size(), 1u);
    QVERIFY(region.excluded[0].contains(QRect(100, 60, 200, 50)));
    QVERIFY(!region_contains(region, QPointF(150, 80)));
    QVERIFY(region_contains(region, QPointF(400, 80)));
    QVERIFY(region_is_open(region));
    hidden->setVisible(true);
    QVERIFY(!region_is_open(canvas_region(&root, canvas, 1.0)));
}

void OverlayTests::region_scales_with_pixel_ratio()
{
    QQuickItem root;
    root.setSize(QSizeF(992, 744));
    auto* canvas = new QQuickItem(&root);
    canvas->setPosition(QPointF(0, 40));
    canvas->setSize(QSizeF(992, 704));
    auto* bar = new QQuickItem(&root);
    bar->setPosition(QPointF(100.5, 52));
    bar->setSize(QSizeF(301, 52));
    bar->setAcceptedMouseButtons(Qt::LeftButton);
    const OverlayRegion region = canvas_region(&root, canvas, 2.5);
    QCOMPARE(region.active, QRect(0, 100, 2480, 1760));
    QCOMPARE(region.excluded.size(), 1u);
    QVERIFY(QRectF(region.excluded[0]).contains(QRectF(100.5 * 2.5, 130, 301 * 2.5, 130)));
    QVERIFY(region.excluded[0].width() <= 301 * 2.5 + 8);
}

void OverlayTests::eink_raster_is_exact_and_bounded()
{
    const QSizeF a4(595, 842);
    const double landscape = 2480.0 / 595.0;
    QCOMPARE(eink_raster_ppp(landscape, a4, true, 2), landscape);
    QCOMPARE(eink_raster_ppp(landscape, a4, false, 2), landscape);
    const double zoomed = eink_raster_ppp(20, a4, true, 1);
    QVERIFY(zoomed * zoomed * a4.width() * a4.height() <= eink_visible_pixels * 1.001);
    QCOMPARE(surface_samples(false), 4);
    QVERIFY(surface_samples(true) < 4);
    QCOMPARE(pixel_snapped(QPointF(10.3, 7.1), 2.0), QPointF(10.5, 7.0));
}

void OverlayTests::eink_pdf_pixels_match_raster()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("lines.pdf"));
    write_line_pdf(path);
    auto fixture = make_fixture(1, false);
    QVERIFY(fixture);
    fixture->canvas->set_eink(true);
    Document document = blank_document(1);
    document.pdf_path = path;
    document.pages[0].pdf_index = 0;
    fixture->store.reset_inplace(std::move(document));
    const QImage raster = render_pdf_page(path, 0, static_cast<float>(fixture->canvas->zoom()));
    QVERIFY(!raster.isNull());
    const QPoint corner = fixture->canvas->page_layout().rects[0].topLeft().toPoint();
    const QRect area(QPoint(0, 0), raster.size().boundedTo(QSize(600 - corner.x(), 800 - corner.y())));
    const auto difference = [&] {
        return largest_difference(grab_gpu_window(*fixture->gpu).copy(area.translated(corner)), raster.copy(area));
    };
    QVERIFY2(QTest::qWaitFor([&] { return difference() <= 2; }, 3000), qPrintable(QString::number(difference())));
}

void OverlayTests::overlay_stroke_equals_tablet_stroke()
{
    const std::vector<PenSample> samples = pen_samples(wave(QPointF(120.25, 300.5)));
    for (const Tool tool : {Tool::Pen, Tool::Highlighter}) {
        auto by_tablet = make_fixture(1, false);
        QVERIFY(by_tablet);
        by_tablet->canvas->set_tool(static_cast<int>(tool));
        send_as_tablet(&by_tablet->gpu->window, samples);
        auto by_overlay = make_fixture(1);
        QVERIFY(by_overlay);
        by_overlay->canvas->set_tool(static_cast<int>(tool));
        emit by_overlay->overlay.sampled(samples);
        QCOMPARE(strokes_of(*by_tablet).size(), 1u);
        QCOMPARE(strokes_of(*by_overlay).size(), 1u);
        const Stroke& expected = strokes_of(*by_tablet)[0];
        const Stroke& actual = strokes_of(*by_overlay)[0];
        QVERIFY(same_points(expected.points, actual.points));
        QCOMPARE(actual.argb, expected.argb);
        QCOMPARE(actual.width, expected.width);
        QCOMPARE(actual.kind, expected.kind);
    }
}

void OverlayTests::overlay_stroke_equals_tablet_stroke_when_zoomed_and_scrolled()
{
    const std::vector<PenSample> samples = pen_samples(wave(QPointF(200, 400)));
    auto by_tablet = make_fixture(3, false);
    auto by_overlay = make_fixture(3);
    QVERIFY(by_tablet && by_overlay);
    for (Fixture* fixture : {by_tablet.get(), by_overlay.get()}) {
        fixture->canvas->zoomBy(1.7, QPointF(300, 400));
        fixture->canvas->set_content_y(fixture->canvas->content_y() + 333);
    }
    send_as_tablet(&by_tablet->gpu->window, samples);
    emit by_overlay->overlay.sampled(samples);
    const int page = by_tablet->canvas->current_page();
    QCOMPARE(strokes_of(*by_tablet, page).size(), 1u);
    QCOMPARE(strokes_of(*by_overlay, page).size(), 1u);
    QVERIFY(same_points(strokes_of(*by_tablet, page)[0].points, strokes_of(*by_overlay, page)[0].points));
}

void OverlayTests::overlay_ignores_duplicate_tablet_events()
{
    auto fixture = make_fixture(1);
    QVERIFY(fixture);
    const std::vector<PenSample> samples = pen_samples(wave(QPointF(120, 300)));
    for (const PenSample& sample : samples) {
        send_as_tablet(&fixture->gpu->window, {sample});
        emit fixture->overlay.sampled({sample});
    }
    QCOMPARE(strokes_of(*fixture).size(), 1u);
    QCOMPARE(strokes_of(*fixture)[0].points.size(), samples.size() - 1);
    emit fixture->overlay.sampled(samples);
    send_as_tablet(&fixture->gpu->window, samples);
    QCOMPARE(strokes_of(*fixture).size(), 2u);
}

void OverlayTests::overlay_eraser_removes_strokes()
{
    auto fixture = make_fixture(1);
    QVERIFY(fixture);
    emit fixture->overlay.sampled(pen_samples(wave(QPointF(120, 300))));
    QCOMPARE(strokes_of(*fixture).size(), 1u);
    const std::vector<PenSample> erase = pen_samples({QPointF(180, 280), QPointF(180, 300), QPointF(180, 330)}, true);
    emit fixture->overlay.sampled(without_end(erase));
    QCOMPARE(fixture->overlay.mode, OverlayMode::Listening);
    QVERIFY(fixture->overlay.fast);
    emit fixture->overlay.sampled({erase.back()});
    QCOMPARE(strokes_of(*fixture).size(), 0u);
    QVERIFY(arm_inplace(*fixture));
    QVERIFY(!fixture->overlay.fast);
    QCOMPARE(fixture->overlay.refreshes, 1);
}

void OverlayTests::overlay_eraser_tool_and_lasso_use_qt_input()
{
    auto fixture = make_fixture(1);
    QVERIFY(fixture);
    emit fixture->overlay.sampled(pen_samples(wave(QPointF(120, 300))));
    fixture->canvas->set_tool(static_cast<int>(Tool::Lasso));
    QCOMPARE(fixture->overlay.mode, OverlayMode::Closed);
    fixture->canvas->set_lasso_mode(static_cast<int>(LassoMode::Rectangle));
    send_as_tablet(&fixture->gpu->window, without_end(pen_samples({QPointF(80, 250), QPointF(200, 300), QPointF(400, 400)})));
    QVERIFY(fixture->overlay.fast);
    send_tablet(&fixture->gpu->window, QEvent::TabletRelease, QPointF(400, 400), 0);
    QVERIFY(fixture->canvas->has_selection());
    fixture->canvas->set_tool(static_cast<int>(Tool::Eraser));
    send_as_tablet(&fixture->gpu->window, pen_samples({QPointF(180, 280), QPointF(180, 330)}));
    QCOMPARE(strokes_of(*fixture).size(), 0u);
    fixture->canvas->set_tool(static_cast<int>(Tool::Pen));
    QVERIFY(arm_inplace(*fixture));
}

void OverlayTests::overlay_hold_snaps_shape()
{
    auto fixture = make_fixture(1);
    QVERIFY(fixture);
    const std::vector<PenSample> samples = pen_samples(rectangle_path(QRectF(120, 200, 200, 140)));
    emit fixture->overlay.sampled(without_end(samples));
    QCOMPARE(fixture->overlay.mode, OverlayMode::Inking);
    QTRY_COMPARE_WITH_TIMEOUT(fixture->overlay.mode, OverlayMode::Listening, 1500);
    QCOMPARE(strokes_of(*fixture).size(), 0u);
    emit fixture->overlay.sampled({samples.back()});
    QCOMPARE(strokes_of(*fixture).size(), 1u);
    QVERIFY(strokes_of(*fixture)[0].shape);
    QCOMPARE(strokes_of(*fixture)[0].shape->kind, ShapeKind::Rectangle);
    QVERIFY(arm_inplace(*fixture));
}

void OverlayTests::overlay_stays_silent_while_writing()
{
    auto fixture = make_fixture(1);
    QVERIFY(fixture);
    fixture->overlay.modes.clear();
    QTest::qWait(100);
    present_inplace(*fixture);
    QSignalSpy redraws(&fixture->gpu->control, &QQuickRenderControl::sceneChanged);
    for (int i = 0; i < 6; ++i) {
        emit fixture->overlay.sampled(pen_samples(wave(QPointF(100, 200 + i * 40))));
        QTest::qWait(150);
    }
    QCOMPARE(redraws.count(), 0);
    QCOMPARE(strokes_of(*fixture).size(), 6u);
    QVERIFY(fixture->overlay.modes.empty());
    QCOMPARE(fixture->overlay.refreshes, 0);
    QTRY_VERIFY_WITH_TIMEOUT(redraws.count() > 0, 1500);
    present_inplace(*fixture);
    QTest::qWait(700);
    QVERIFY(fixture->overlay.modes.empty());
}

void OverlayTests::overlay_highlighter_hands_over_once_pen_rests()
{
    auto fixture = make_fixture(1);
    QVERIFY(fixture);
    fixture->canvas->set_tool(static_cast<int>(Tool::Highlighter));
    QVERIFY(arm_inplace(*fixture));
    emit fixture->overlay.sampled(pen_samples(wave(QPointF(120, 300))));
    QCOMPARE(fixture->overlay.mode, OverlayMode::Inking);
    QTRY_COMPARE_WITH_TIMEOUT(fixture->overlay.mode, OverlayMode::Listening, 1500);
    QVERIFY(arm_inplace(*fixture));
}

void OverlayTests::overlay_undo_releases_and_rearms()
{
    auto fixture = make_fixture(3);
    QVERIFY(fixture);
    emit fixture->overlay.sampled(pen_samples(wave(QPointF(120, 300))));
    QCOMPARE(fixture->overlay.mode, OverlayMode::Inking);
    fixture->store.undo();
    QCOMPARE(fixture->overlay.mode, OverlayMode::Listening);
    QVERIFY(arm_inplace(*fixture));
    fixture->store.redo();
    QCOMPARE(fixture->overlay.mode, OverlayMode::Listening);
    QVERIFY(arm_inplace(*fixture));
    fixture->canvas->scrollToPage(1);
    QCOMPARE(fixture->overlay.mode, OverlayMode::Listening);
    QVERIFY(arm_inplace(*fixture));
    fixture->canvas->zoomBy(1.5, QPointF(300, 300));
    QCOMPARE(fixture->overlay.mode, OverlayMode::Listening);
}

void OverlayTests::overlay_style_follows_tool_zoom_and_keeps_color()
{
    auto fixture = make_fixture(1);
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_color(QColor("#d32f2f"));
    canvas->set_pen_width(3);
    QCOMPARE(fixture->overlay.mode, OverlayMode::Listening);
    QVERIFY(arm_inplace(*fixture));
    QCOMPARE(fixture->overlay.style.width_px, static_cast<float>(3 * canvas->zoom()));
    QCOMPARE(fixture->overlay.style.pen, OverlayPen::Pen);
    canvas->zoomBy(2, QPointF(300, 400));
    QVERIFY(arm_inplace(*fixture));
    QCOMPARE(fixture->overlay.style.width_px, static_cast<float>(3 * canvas->zoom()));
    canvas->set_tool(static_cast<int>(Tool::Highlighter));
    QVERIFY(arm_inplace(*fixture));
    QCOMPARE(fixture->overlay.style.pen, OverlayPen::Highlighter);
    canvas->set_tool(static_cast<int>(Tool::Pen));
    emit fixture->overlay.sampled(pen_samples(wave(QPointF(120, 300))));
    const int page = canvas->current_page();
    QCOMPARE(strokes_of(*fixture, page)[0].argb, QColor("#d32f2f").rgba());
}

void OverlayTests::overlay_popup_blocks_canvas()
{
    auto fixture = make_fixture(1);
    QVERIFY(fixture);
    std::unique_ptr<QQuickItem> toolbar(add_panel(*fixture, QRectF(100, 10, 300, 52)));
    emit fixture->gpu->window.afterAnimating();
    QCOMPARE(fixture->overlay.mode, OverlayMode::Listening);
    QVERIFY(arm_inplace(*fixture));
    QCOMPARE(fixture->overlay.region.excluded.size(), 1u);
    std::unique_ptr<QQuickItem> popup(add_panel(*fixture, QRectF(0, 0, 600, 800)));
    present_inplace(*fixture);
    QCOMPARE(fixture->overlay.mode, OverlayMode::Closed);
    popup->setVisible(false);
    QVERIFY(arm_inplace(*fixture));
}

void OverlayTests::overlay_toolbar_press_reaches_qt()
{
    auto fixture = make_fixture(1);
    QVERIFY(fixture);
    std::unique_ptr<QQuickItem> toolbar(add_panel(*fixture, QRectF(100, 10, 300, 52)));
    present_inplace(*fixture);
    QVERIFY(arm_inplace(*fixture));
    QTabletEvent press(QEvent::TabletPress, &stylus(), QPointF(200, 30), QPointF(200, 30), 0.5, 0, 0, 0, 0, 0, Qt::NoModifier,
        Qt::LeftButton, Qt::LeftButton);
    press.ignore();
    QCoreApplication::sendEvent(&fixture->gpu->window, &press);
    QVERIFY(!press.isAccepted());
}

void OverlayTests::overlay_losing_availability_commits_stroke()
{
    auto fixture = make_fixture(1);
    QVERIFY(fixture);
    const std::vector<PenSample> samples = pen_samples(wave(QPointF(120, 300)));
    emit fixture->overlay.sampled(without_end(samples));
    fixture->overlay.usable = false;
    emit fixture->overlay.availableChanged();
    QCOMPARE(fixture->overlay.mode, OverlayMode::Closed);
    QCOMPARE(strokes_of(*fixture).size(), 1u);
    emit fixture->overlay.sampled({samples.back()});
    QCOMPARE(strokes_of(*fixture).size(), 1u);
    fixture->overlay.usable = true;
    emit fixture->overlay.availableChanged();
    QVERIFY(arm_inplace(*fixture));
}

void OverlayTests::overlay_hover_blocks_palm()
{
    auto fixture = make_fixture(3);
    QVERIFY(fixture);
    QTest::qWait(650);
    emit fixture->overlay.hovered();
    QPointingDevice* screen = QTest::createTouchDevice();
    QTest::touchEvent(&fixture->gpu->window, screen).press(0, QPoint(300, 600));
    QTest::touchEvent(&fixture->gpu->window, screen).move(0, QPoint(300, 500));
    QTest::touchEvent(&fixture->gpu->window, screen).move(0, QPoint(300, 400));
    QTest::touchEvent(&fixture->gpu->window, screen).release(0, QPoint(300, 400));
    QCOMPARE(fixture->canvas->content_y(), 0.0);
}

void OverlayTests::overlay_that_never_reports_falls_back_to_tablet()
{
    auto fixture = make_fixture(1);
    QVERIFY(fixture);
    const std::vector<PenSample> samples = pen_samples(wave(QPointF(120, 300)));
    for (int i = 0; i < 3; ++i)
        send_as_tablet(&fixture->gpu->window, shifted(samples, i * 1000));
    QTRY_COMPARE(strokes_of(*fixture).size(), 3u);
    QCOMPARE(fixture->overlay.mode, OverlayMode::Closed);
    send_as_tablet(&fixture->gpu->window, shifted(samples, 5000));
    QCOMPARE(strokes_of(*fixture).size(), 4u);
}

void OverlayTests::missed_stroke_is_recovered_from_tablet_events()
{
    const std::vector<PenSample> samples = pen_samples(wave(QPointF(120.25, 300.5)));
    auto plain = make_fixture(1, false);
    auto fixture = make_fixture(1);
    QVERIFY(plain && fixture);
    send_as_tablet(&plain->gpu->window, samples);
    send_as_tablet(&fixture->gpu->window, samples);
    QCOMPARE(strokes_of(*fixture).size(), 0u);
    QTRY_COMPARE(strokes_of(*fixture).size(), 1u);
    QVERIFY(same_points(strokes_of(*fixture)[0].points, strokes_of(*plain)[0].points));
    QCOMPARE(fixture->overlay.mode, OverlayMode::Listening);
    QVERIFY(arm_inplace(*fixture));
    emit fixture->overlay.sampled(shifted(samples, 5000));
    QCOMPARE(strokes_of(*fixture).size(), 2u);
}

void OverlayTests::missed_stroke_survives_tool_change_and_new_ink()
{
    auto fixture = make_fixture(1);
    QVERIFY(fixture);
    const std::vector<PenSample> samples = pen_samples(wave(QPointF(120, 300)));
    send_as_tablet(&fixture->gpu->window, samples);
    const std::vector<PenSample> next = shifted(samples, 1000);
    emit fixture->overlay.sampled(without_end(next));
    QTest::qWait(250);
    QCOMPARE(strokes_of(*fixture).size(), 0u);
    emit fixture->overlay.sampled({next.back()});
    QTRY_COMPARE(strokes_of(*fixture).size(), 2u);
    send_as_tablet(&fixture->gpu->window, shifted(samples, 2000));
    fixture->canvas->set_tool(static_cast<int>(Tool::Highlighter));
    QCOMPARE(strokes_of(*fixture).size(), 3u);
    QCOMPARE(strokes_of(*fixture)[2].kind, StrokeKind::Pen);
}

void OverlayTests::late_sdk_stroke_is_not_doubled()
{
    auto fixture = make_fixture(1);
    QVERIFY(fixture);
    const std::vector<PenSample> samples = pen_samples(wave(QPointF(120, 300)));
    send_as_tablet(&fixture->gpu->window, samples);
    QTRY_COMPARE(strokes_of(*fixture).size(), 1u);
    emit fixture->overlay.sampled(samples);
    QTest::qWait(250);
    QCOMPARE(strokes_of(*fixture).size(), 1u);
    emit fixture->overlay.sampled(shifted(samples, 1000));
    QCOMPARE(strokes_of(*fixture).size(), 2u);
}

void OverlayTests::delivered_stroke_is_not_doubled_by_recovery()
{
    auto fixture = make_fixture(1);
    QVERIFY(fixture);
    const std::vector<PenSample> samples = pen_samples(wave(QPointF(120, 300)));
    emit fixture->overlay.sampled(samples);
    send_as_tablet(&fixture->gpu->window, samples);
    send_as_tablet(&fixture->gpu->window, shifted(samples, 1000));
    emit fixture->overlay.sampled(shifted(samples, 1000));
    QTest::qWait(300);
    QCOMPARE(strokes_of(*fixture).size(), 2u);
}

void OverlayTests::overlay_follows_visible_canvas()
{
    auto fixture = make_fixture(1);
    QVERIFY(fixture);
    DocumentStore other_store;
    other_store.reset_inplace(blank_document(1));
    auto* other = new InkCanvas(fixture->gpu->window.contentItem());
    fixture->canvas->setVisible(false);
    QCOMPARE(fixture->overlay.mode, OverlayMode::Closed);
    other->setSize(QSizeF(600, 800));
    other->set_store(&other_store);
    QVERIFY(arm_inplace(*fixture));
    QCOMPARE(fixture->overlay.owner(), other);
    emit fixture->overlay.sampled(pen_samples(wave(QPointF(120, 300))));
    QCOMPARE(strokes_of(*fixture).size(), 0u);
    QCOMPARE(other_store.document().pages[0].strokes.size(), 1u);
    fixture->canvas->setVisible(true);
    other->setVisible(false);
    QVERIFY(arm_inplace(*fixture));
    QCOMPARE(fixture->overlay.owner(), fixture->canvas);
}

void OverlayTests::eink_touch_scrolls_in_steps_and_lands_at_finger()
{
    auto fixture = make_fixture(3, false);
    QVERIFY(fixture);
    fixture->canvas->set_eink(true);
    QSignalSpy scrolled(fixture->canvas, &InkCanvas::contentYChanged);
    QPointingDevice* screen = QTest::createTouchDevice();
    QTest::touchEvent(&fixture->gpu->window, screen).press(0, QPoint(300, 600));
    for (int i = 1; i <= 40; ++i) {
        QTest::touchEvent(&fixture->gpu->window, screen).move(0, QPoint(300, 600 - i * 5));
        QTest::qWait(8);
    }
    QTest::qWait(100);
    QTest::touchEvent(&fixture->gpu->window, screen).move(0, QPoint(300, 400));
    QTest::touchEvent(&fixture->gpu->window, screen).release(0, QPoint(300, 400));
    QCOMPARE(fixture->canvas->content_y(), 200.0);
    QVERIFY2(scrolled.count() <= 6, qPrintable(QString::number(scrolled.count())));
}

void OverlayTests::eink_flick_jumps_once()
{
    auto fixture = make_fixture(6, false);
    QVERIFY(fixture);
    fixture->canvas->set_eink(true);
    QPointingDevice* screen = QTest::createTouchDevice();
    QTest::touchEvent(&fixture->gpu->window, screen).press(0, QPoint(300, 700));
    for (int i = 1; i <= 8; ++i) {
        QTest::touchEvent(&fixture->gpu->window, screen).move(0, QPoint(300, 700 - i * 20));
        QTest::qWait(8);
    }
    QTest::touchEvent(&fixture->gpu->window, screen).release(0, QPoint(300, 540));
    const double landed = fixture->canvas->content_y();
    QVERIFY(landed > 200);
    QTest::qWait(100);
    QCOMPARE(fixture->canvas->content_y(), landed);
}
