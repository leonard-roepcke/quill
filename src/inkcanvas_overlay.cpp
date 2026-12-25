#include "coveredregion.h"
#include "inkcanvas.h"

#include <QQuickWindow>
#include <QTabletEvent>
#include <algorithm>
#include <limits>

namespace {

constexpr OverlayTiming overlay_timing {.idle_ms = 600, .dwell_ms = 80, .frame_timeout_ms = 500};
constexpr int max_missed_strokes = 3;
constexpr auto no_frame = std::numeric_limits<std::uint64_t>::max();

QPointer<PenOverlay>& shared_overlay()
{
    static QPointer<PenOverlay> overlay;
    return overlay;
}

bool is_ink_tool(Tool tool)
{
    return tool == Tool::Pen || tool == Tool::Highlighter;
}

}

void InkCanvas::set_shared_pen_overlay(PenOverlay* overlay)
{
    shared_overlay() = overlay;
}

OverlayPhase InkCanvas::overlay_phase() const
{
    return m_overlay.state.phase;
}

void InkCanvas::overlay_attach_inplace()
{
    m_overlay.awaited_frame = no_frame;
    m_overlay.overlay = shared_overlay();
    if (!m_overlay.overlay)
        return;
    m_overlay_timer.setSingleShot(true);
    m_overlay_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_overlay_timer, &QTimer::timeout, this, [this] { overlay_event_inplace(OverlayEvent::Tick); });
    connect(m_overlay.overlay, &PenOverlay::sampled, this, &InkCanvas::overlay_samples_inplace);
    connect(m_overlay.overlay, &PenOverlay::availableChanged, this, [this] {
        m_overlay.misses = 0;
        overlay_refresh_inplace();
    });
    connect(m_overlay.overlay, &PenOverlay::hovered, this, [this] { m_last_tablet_ms = m_clock.elapsed(); });
}

double InkCanvas::pixel_ratio() const
{
    return m_window ? m_window->effectiveDevicePixelRatio() : 1.0;
}

bool InkCanvas::overlay_owned() const
{
    return m_overlay.overlay && m_overlay.overlay->owner() == this;
}

bool InkCanvas::overlay_wanted() const
{
    return m_overlay.overlay && m_overlay.overlay->available() && m_overlay.misses < max_missed_strokes && m_window && m_store
        && isVisible() && isEnabled() && is_ink_tool(m_tool) && region_is_open(m_overlay.region);
}

OverlayStyle InkCanvas::overlay_style() const
{
    const OverlayPen pen = m_tool == Tool::Highlighter ? OverlayPen::Highlighter : OverlayPen::Pen;
    return {pen, static_cast<float>(m_pen_width * m_zoom * pixel_ratio()), overlay_color(ink_color(), pen)};
}

void InkCanvas::overlay_event_inplace(OverlayEvent event)
{
    if (!m_overlay.overlay)
        return;
    const OverlayStep step = overlay_step(m_overlay.state, event, m_clock.elapsed(), overlay_timing);
    m_overlay.state = step.state;
    overlay_apply_inplace(step.actions);
    overlay_schedule_inplace();
}

void InkCanvas::overlay_apply_inplace(const OverlayActions& actions)
{
    PenOverlay& overlay = *m_overlay.overlay;
    if (actions.fast_on || actions.fast_off)
        overlay.set_fast_refresh(actions.fast_on);
    if (actions.quality_refresh)
        overlay.refresh();
    if (actions.release || actions.arm) {
        overlay.set_owner(this);
        overlay.set_region(m_overlay.region);
        overlay.set_style(overlay_style());
        overlay.set_mode(actions.arm ? OverlayMode::Inking : OverlayMode::Listening);
    }
    if (actions.close && overlay_owned())
        overlay.set_mode(OverlayMode::Closed);
    if (!actions.request_frame)
        return;
    m_overlay.awaited_frame = m_overlay.synced_frames + 1;
    update();
}

void InkCanvas::overlay_schedule_inplace()
{
    if (m_overlay.state.deadline_ms < 0) {
        m_overlay_timer.stop();
        return;
    }
    const qint64 wait = m_overlay.state.deadline_ms - m_clock.elapsed();
    m_overlay_timer.start(static_cast<int>(std::max<qint64>(wait, 0)));
}

void InkCanvas::overlay_refresh_inplace()
{
    if (!m_overlay.overlay)
        return;
    if (m_window)
        m_overlay.region = canvas_region(m_window->contentItem(), this, pixel_ratio());
    const bool active = m_overlay.state.phase != OverlayPhase::Off;
    const bool wanted = overlay_wanted();
    if (wanted == active)
        return;
    if (!wanted)
        overlay_finish_inplace();
    overlay_event_inplace(wanted ? OverlayEvent::Enable : OverlayEvent::Disable);
}

void InkCanvas::overlay_region_changed_inplace()
{
    if (!isVisible() || !m_window)
        return;
    const OverlayRegion region = canvas_region(m_window->contentItem(), this, pixel_ratio());
    if (region == m_overlay.region)
        return;
    overlay_refresh_inplace();
    overlay_event_inplace(OverlayEvent::ContentChanged);
}

void InkCanvas::overlay_samples_inplace(const std::vector<PenSample>& samples)
{
    if (samples.empty() || !overlay_owned())
        return;
    m_last_tablet_ms = m_clock.elapsed();
    m_last_input_ms = m_last_tablet_ms;
    for (const PenSample& sample : samples)
        overlay_sample_inplace(sample);
    if (pointer_active())
        repaint_inplace();
}

void InkCanvas::overlay_sample_inplace(const PenSample& sample)
{
    const QPointF item_point = mapFromScene(sample.position_px / pixel_ratio());
    if (sample.phase == SamplePhase::Begin) {
        overlay_begin_inplace(sample, item_point);
        return;
    }
    if (!m_overlay.drawing)
        return;
    if (sample.phase == SamplePhase::Move) {
        pointer_move_inplace(item_point, sample.pressure);
        return;
    }
    overlay_finish_inplace();
}

void InkCanvas::overlay_begin_inplace(const PenSample& sample, QPointF item_point)
{
    m_overlay.misses = 0;
    m_overlay.heard_since_press = true;
    overlay_finish_inplace();
    if (pointer_active() || m_overlay.state.phase == OverlayPhase::Off)
        return;
    m_overlay.drawing = true;
    m_modifiers = {};
    pointer_press_inplace(item_point, sample.pressure, sample.eraser ? PointerRole::Erase : PointerRole::Draw);
    overlay_event_inplace(sample.eraser ? OverlayEvent::LiveStart : OverlayEvent::PenDown);
}

void InkCanvas::overlay_finish_inplace()
{
    if (!m_overlay.drawing)
        return;
    m_overlay.drawing = false;
    pointer_release_inplace();
    overlay_event_inplace(OverlayEvent::PenUp);
}

bool InkCanvas::overlay_swallows_inplace(const QTabletEvent& event)
{
    if (event.type() == QEvent::TabletPress) {
        m_overlay.heard_since_press = m_overlay.drawing;
        m_overlay.swallowing = m_overlay.state.phase != OverlayPhase::Off && !m_tablet_drawing
            && accepts_pen_at(event.scenePosition())
            && region_contains(m_overlay.region, event.scenePosition() * pixel_ratio());
        return m_overlay.swallowing;
    }
    if (!m_overlay.swallowing)
        return false;
    if (event.type() != QEvent::TabletRelease)
        return true;
    m_overlay.swallowing = false;
    m_overlay.misses += m_overlay.heard_since_press ? 0 : 1;
    overlay_refresh_inplace();
    return true;
}

void InkCanvas::overlay_frame_swapped_inplace()
{
    std::uint64_t awaited = m_overlay.awaited_frame;
    if (m_overlay.synced_frames < awaited || !m_overlay.awaited_frame.compare_exchange_strong(awaited, no_frame))
        return;
    QMetaObject::invokeMethod(this, [this] {
        if (m_overlay.awaited_frame == no_frame)
            overlay_event_inplace(OverlayEvent::FramePresented);
    }, Qt::QueuedConnection);
}

void InkCanvas::gesture_start_inplace()
{
    if (pointer_active())
        overlay_event_inplace(OverlayEvent::LiveStart);
}

void InkCanvas::gesture_end_inplace()
{
    if (laser_next_tick_ms(m_laser, m_clock.elapsed()) < 0)
        overlay_event_inplace(OverlayEvent::LiveEnd);
}
