#include "gesture_tests.h"

#include "documentstore.h"
#include "gpuwindow.h"
#include "inkcanvas.h"
#include "laser.h"
#include "touchgestures.h"
#include <QPointingDevice>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTabletEvent>
#include <QTest>
#include <private/qquickitem_p.h>
#include <cstring>
#include <memory>

namespace {

TapResult feed(TapGesture gesture, const std::vector<std::vector<TouchContact>>& frames, qint64 step_ms,
    bool pen_busy = false)
{
    TapResult result {std::move(gesture), TapAction::None};
    qint64 now = 1000;
    for (const auto& frame : frames) {
        result = tap_step(std::move(result.gesture), frame, now, pen_busy);
        now += step_ms;
    }
    return result;
}

std::vector<TouchContact> fingers(const std::vector<QPointF>& positions, bool released)
{
    std::vector<TouchContact> contacts;
    for (std::size_t i = 0; i < positions.size(); ++i)
        contacts.push_back({static_cast<int>(i), positions[i], released});
    return contacts;
}

std::vector<std::vector<TouchContact>> tap_frames(const std::vector<QPointF>& positions)
{
    return {fingers(positions, false), fingers(positions, false), fingers(positions, true)};
}

Document blank_document(int pages)
{
    Document document;
    for (int i = 0; i < pages; ++i)
        document.pages.push_back(Page {});
    return document;
}

struct Fixture {
    DocumentStore store;
    std::unique_ptr<GpuWindow> gpu;
    InkCanvas* canvas = nullptr;
};

std::unique_ptr<Fixture> make_fixture(Document document)
{
    auto fixture = std::make_unique<Fixture>();
    fixture->gpu = make_gpu_window(QSize(600, 800));
    if (!fixture->gpu)
        return nullptr;
    fixture->canvas = new InkCanvas(fixture->gpu->window.contentItem());
    fixture->canvas->setSize(QSizeF(600, 800));
    fixture->store.reset_inplace(std::move(document));
    fixture->canvas->set_store(&fixture->store);
    grab_gpu_window(*fixture->gpu);
    return fixture;
}

void mouse_line(QWindow* window, QPoint start, int length)
{
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
    for (int i = 1; i <= 20; ++i)
        QTest::mouseMove(window, start + QPoint(length * i / 20, (i % 2) * 3));
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, start + QPoint(length, 0));
}

void touch_tap(QWindow* window, QPointingDevice* screen, const std::vector<QPoint>& points)
{
    auto press = QTest::touchEvent(window, screen);
    for (std::size_t i = 0; i < points.size(); ++i)
        press.press(static_cast<int>(i), points[i]);
    press.commit();
    auto release = QTest::touchEvent(window, screen);
    for (std::size_t i = 0; i < points.size(); ++i)
        release.release(static_cast<int>(i), points[i]);
}

const LaserNode* find_laser(const QSGNode* node)
{
    if (const auto* laser = dynamic_cast<const LaserNode*>(node))
        return laser;
    for (const QSGNode* child = node->firstChild(); child; child = child->nextSibling())
        if (const LaserNode* found = find_laser(child))
            return found;
    return nullptr;
}

const LaserNode* canvas_laser(InkCanvas* canvas)
{
    const QSGNode* root = QQuickItemPrivate::get(canvas)->paintNode;
    return root ? find_laser(root) : nullptr;
}

int max_alpha(const QSGGeometryNode& node)
{
    const auto* data = static_cast<const LaserVertex*>(node.geometry()->vertexData());
    int alpha = 0;
    for (int i = 0; i < node.geometry()->vertexCount(); ++i)
        alpha = std::max(alpha, static_cast<int>(data[i].a));
    return alpha;
}

int red_pixels(const QImage& image)
{
    int count = 0;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) {
            const QRgb pixel = image.pixel(x, y);
            count += qRed(pixel) > 180 && qGreen(pixel) < 140 && qBlue(pixel) < 140 ? 1 : 0;
        }
    return count;
}

LaserTrail zigzag_trail(int count)
{
    LaserTrail trail = laser_pressed({}, QPointF(10, 10), 1.0, 0);
    for (int i = 1; i <= count; ++i)
        trail = laser_moved(std::move(trail), QPointF(10 + i * 4, 10 + (i % 3) * 5));
    return trail;
}

}

void GestureTests::two_finger_tap_is_undo()
{
    const TapResult result = feed({}, tap_frames({QPointF(100, 100), QPointF(160, 110)}), 40);
    QCOMPARE(result.action, TapAction::Undo);
    QVERIFY(!result.gesture.tracking);
}

void GestureTests::three_finger_tap_is_redo()
{
    const TapResult result = feed({}, tap_frames({QPointF(100, 100), QPointF(160, 110), QPointF(220, 100)}), 40);
    QCOMPARE(result.action, TapAction::Redo);
}

void GestureTests::slow_tap_is_ignored()
{
    const TapResult result = feed({}, tap_frames({QPointF(100, 100), QPointF(160, 110)}), 140);
    QCOMPARE(result.action, TapAction::None);
}

void GestureTests::pinch_is_not_a_tap()
{
    const TapResult result = feed({},
        {fingers({QPointF(100, 100), QPointF(160, 100)}, false), fingers({QPointF(90, 100), QPointF(170, 100)}, false),
            fingers({QPointF(80, 100), QPointF(180, 100)}, true)},
        30);
    QCOMPARE(result.action, TapAction::None);
}

void GestureTests::scroll_is_not_a_tap()
{
    const TapResult result = feed({},
        {fingers({QPointF(100, 100), QPointF(160, 100)}, false), fingers({QPointF(100, 112), QPointF(160, 112)}, false),
            fingers({QPointF(100, 112), QPointF(160, 112)}, true)},
        30);
    QCOMPARE(result.action, TapAction::None);
    const TapResult small = feed({},
        {fingers({QPointF(100, 100), QPointF(160, 100)}, false), fingers({QPointF(104, 105), QPointF(163, 104)}, false),
            fingers({QPointF(104, 105), QPointF(163, 104)}, true)},
        30);
    QCOMPARE(small.action, TapAction::Undo);
}

void GestureTests::pen_proximity_blocks_tap()
{
    const std::vector<QPointF> points = {QPointF(100, 100), QPointF(160, 110)};
    QCOMPARE(feed({}, tap_frames(points), 40, true).action, TapAction::None);
    TapResult result = tap_step({}, fingers(points, false), 0, false);
    result = tap_step(std::move(result.gesture), fingers(points, false), 30, true);
    result = tap_step(std::move(result.gesture), fingers(points, true), 60, false);
    QCOMPARE(result.action, TapAction::None);
}

void GestureTests::one_or_four_fingers_do_nothing()
{
    QCOMPARE(feed({}, tap_frames({QPointF(100, 100)}), 40).action, TapAction::None);
    QCOMPARE(feed({}, tap_frames({QPointF(10, 10), QPointF(60, 10), QPointF(110, 10), QPointF(160, 10)}), 40).action,
        TapAction::None);
}

void GestureTests::separate_single_taps_do_not_combine()
{
    TapResult result = feed({}, tap_frames({QPointF(100, 100)}), 20);
    QCOMPARE(result.action, TapAction::None);
    result = feed(std::move(result.gesture), {{TouchContact {1, QPointF(200, 100), false}}, {TouchContact {1, QPointF(200, 100), true}}}, 20);
    QCOMPARE(result.action, TapAction::None);
    const TapResult cleared = tap_step({}, {}, 0, false);
    QVERIFY(!cleared.gesture.tracking);
    QCOMPARE(cleared.action, TapAction::None);
}

void GestureTests::laser_fades_to_nothing()
{
    LaserTrail trail = laser_pressed({}, QPointF(10, 10), 1.0, 0);
    trail = laser_moved(std::move(trail), QPointF(60, 20));
    QCOMPARE(laser_alpha(trail, 5000), 1.0f);
    QCOMPARE(laser_next_tick_ms(trail, 100), -1);
    trail = laser_lifted(std::move(trail), 100);
    QCOMPARE(laser_alpha(trail, 100 + laser_hold_ms - 1), 1.0f);
    QCOMPARE(laser_next_tick_ms(trail, 100), laser_hold_ms);
    const float middle = laser_alpha(trail, 100 + laser_hold_ms + laser_fade_ms / 2);
    QVERIFY(middle > 0.0f && middle < 1.0f);
    QVERIFY(laser_next_tick_ms(trail, 100 + laser_hold_ms + 10) > 0);
    QCOMPARE(laser_alpha(trail, 100 + laser_hold_ms + laser_fade_ms), 0.0f);
    QCOMPARE(laser_next_tick_ms(trail, 100 + laser_hold_ms + laser_fade_ms), -1);
    LaserNode node;
    sync_laser_node_inplace(node, trail, laser_alpha(trail, 100 + laser_hold_ms + laser_fade_ms));
    QVERIFY(node.geometry()->vertexCount() >= laser_min_capacity);
    QCOMPARE(max_alpha(node), 0);
    QCOMPARE(laser_alpha(LaserTrail {}, 0), 0.0f);
}

void GestureTests::laser_continues_trail_while_visible()
{
    LaserTrail trail = laser_lifted(zigzag_trail(10), 100);
    const std::uint64_t generation = trail.generation;
    const std::size_t body = trail.body.size();
    trail = laser_pressed(std::move(trail), QPointF(300, 300), 1.0, 300);
    QCOMPARE(trail.generation, generation);
    QCOMPARE(trail.body.size(), body);
    trail = laser_lifted(laser_moved(std::move(trail), QPointF(340, 300)), 400);
    QVERIFY(trail.body.size() > body);
    trail = laser_pressed(std::move(trail), QPointF(10, 10), 1.0, 400 + laser_hold_ms + laser_fade_ms);
    QVERIFY(trail.generation > generation);
    QVERIFY(trail.body.empty());
    QCOMPARE(laser_moved(trail, QPointF(10.5, 10)).body.size(), 0u);
}

void GestureTests::laser_incremental_upload_matches_full()
{
    LaserNode incremental;
    LaserTrail trail = laser_pressed({}, QPointF(10, 10), 1.0, 0);
    sync_laser_node_inplace(incremental, trail, 1.0f);
    for (int i = 1; i <= 400; ++i) {
        trail = laser_moved(std::move(trail), QPointF(10 + i * 4, 10 + (i % 3) * 5));
        if (i % 3 == 0)
            sync_laser_node_inplace(incremental, trail, 1.0f);
    }
    sync_laser_node_inplace(incremental, trail, 1.0f);
    LaserNode full;
    sync_laser_node_inplace(full, trail, 1.0f);
    const int used = static_cast<int>(trail.head.size() + trail.body.size());
    QVERIFY(used > laser_min_capacity);
    QCOMPARE(incremental.written, used);
    QVERIFY(incremental.geometry()->vertexCount() >= used);
    QCOMPARE(std::memcmp(incremental.geometry()->vertexData(), full.geometry()->vertexData(),
                 static_cast<std::size_t>(used) * sizeof(LaserVertex)),
        0);
    QVERIFY(max_alpha(full) > 200);
}

void GestureTests::canvas_two_and_three_finger_taps_undo_and_redo()
{
    auto fixture = make_fixture(blank_document(1));
    QVERIFY(fixture);
    QSignalSpy undo_spy(fixture->canvas, &InkCanvas::gestureUndo);
    QSignalSpy redo_spy(fixture->canvas, &InkCanvas::gestureRedo);
    mouse_line(&fixture->gpu->window, QPoint(150, 200), 200);
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 1u);
    QPointingDevice* screen = QTest::createTouchDevice();
    touch_tap(&fixture->gpu->window, screen, {QPoint(200, 400), QPoint(280, 410)});
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 0u);
    QCOMPARE(undo_spy.count(), 1);
    touch_tap(&fixture->gpu->window, screen, {QPoint(200, 400), QPoint(280, 410), QPoint(360, 400)});
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 1u);
    QCOMPARE(redo_spy.count(), 1);
}

void GestureTests::canvas_pinch_does_not_undo()
{
    auto fixture = make_fixture(blank_document(1));
    QVERIFY(fixture);
    mouse_line(&fixture->gpu->window, QPoint(150, 200), 200);
    QPointingDevice* screen = QTest::createTouchDevice();
    QTest::touchEvent(&fixture->gpu->window, screen).press(0, QPoint(250, 400)).press(1, QPoint(350, 400));
    for (int i = 1; i <= 5; ++i)
        QTest::touchEvent(&fixture->gpu->window, screen).move(0, QPoint(250 - i * 10, 400)).move(1, QPoint(350 + i * 10, 400));
    QTest::touchEvent(&fixture->gpu->window, screen).release(0, QPoint(200, 400)).release(1, QPoint(400, 400));
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 1u);
}

void GestureTests::canvas_pen_hover_blocks_tap()
{
    auto fixture = make_fixture(blank_document(1));
    QVERIFY(fixture);
    mouse_line(&fixture->gpu->window, QPoint(150, 200), 200);
    const QPointingDevice pen("pen", 9101, QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Pen,
        QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 2);
    QTabletEvent hover(QEvent::TabletMove, &pen, QPointF(300, 300), fixture->gpu->window.mapToGlobal(QPointF(300, 300)), 0, 0,
        0, 0, 0, 0, Qt::NoModifier, Qt::NoButton, Qt::NoButton);
    QCoreApplication::sendEvent(&fixture->gpu->window, &hover);
    touch_tap(&fixture->gpu->window, QTest::createTouchDevice(), {QPoint(200, 400), QPoint(280, 410)});
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 1u);
}

void GestureTests::canvas_laser_never_touches_store()
{
    auto fixture = make_fixture(blank_document(1));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    QSignalSpy changed(&fixture->store, &DocumentStore::changed);
    canvas->set_tool(static_cast<int>(Tool::Laser));
    QCOMPARE(canvas->tool(), static_cast<int>(Tool::Laser));
    const QPoint start(150, 200);
    QTest::mousePress(&fixture->gpu->window, Qt::LeftButton, Qt::NoModifier, start);
    for (int i = 1; i <= 30; ++i)
        QTest::mouseMove(&fixture->gpu->window, start + QPoint(i * 8, (i % 4) * 6));
    QVERIFY(red_pixels(grab_gpu_window(*fixture->gpu)) > 200);
    const LaserNode* laser = canvas_laser(canvas);
    QVERIFY(laser);
    QVERIFY(laser->geometry()->vertexCount() > 0);
    QVERIFY(max_alpha(*laser) > 200);
    QTest::qWait(static_cast<int>(laser_hold_ms + laser_fade_ms));
    grab_gpu_window(*fixture->gpu);
    QVERIFY(max_alpha(*laser) > 200);
    QTest::mouseRelease(&fixture->gpu->window, Qt::LeftButton, Qt::NoModifier, start + QPoint(240, 0));
    grab_gpu_window(*fixture->gpu);
    QVERIFY(max_alpha(*laser) > 200);
    QTRY_VERIFY_WITH_TIMEOUT((grab_gpu_window(*fixture->gpu), max_alpha(*canvas_laser(canvas)) == 0), 3000);
    QCOMPARE(red_pixels(grab_gpu_window(*fixture->gpu)), 0);
    QVERIFY(canvas_laser(canvas)->geometry()->vertexCount() > 0);
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 0u);
    QVERIFY(!fixture->store.can_undo());
    QCOMPARE(changed.count(), 0);
}
