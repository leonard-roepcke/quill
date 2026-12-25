#include "overlaystate.h"

namespace {

bool is_released(OverlayPhase phase)
{
    return phase == OverlayPhase::Handover || phase == OverlayPhase::Dwelling || phase == OverlayPhase::Live;
}

OverlayStep with_fast_finished(OverlayStep step)
{
    if (!step.state.fast)
        return step;
    step.state.fast = false;
    step.state.fast_ending = false;
    step.actions.fast_off = true;
    return step;
}

OverlayStep armed_as(OverlayStep step, OverlayPhase phase)
{
    step.state.phase = phase;
    step.state.deadline_ms = -1;
    step.actions.arm = true;
    return with_fast_finished(step);
}

OverlayStep handed_over(OverlayStep step, qint64 now_ms, const OverlayTiming& timing)
{
    step.actions.release = !is_released(step.state.phase);
    step.actions.request_frame = true;
    step.state.stale = false;
    step.state.phase = OverlayPhase::Handover;
    step.state.deadline_ms = now_ms + timing.frame_timeout_ms;
    return step;
}

OverlayStep settled(OverlayStep step, qint64 now_ms, const OverlayTiming& timing)
{
    if (step.state.stale)
        return handed_over(step, now_ms, timing);
    step.state.phase = OverlayPhase::Armed;
    step.state.deadline_ms = -1;
    step.actions.request_frame = true;
    return step;
}

OverlayStep on_enable(OverlayStep step, qint64 now_ms, const OverlayTiming& timing)
{
    if (step.state.phase != OverlayPhase::Off)
        return step;
    return handed_over(step, now_ms, timing);
}

OverlayStep on_disable(OverlayStep step, qint64 now_ms, const OverlayTiming& timing)
{
    if (step.state.phase == OverlayPhase::Off)
        return step;
    step.state.phase = OverlayPhase::Off;
    step.state.deadline_ms = step.state.fast_ending ? now_ms + timing.frame_timeout_ms : -1;
    step.state.stale = false;
    step.actions.close = true;
    step.actions.request_frame = true;
    return step;
}

OverlayStep on_pen_down(OverlayStep step)
{
    const OverlayPhase phase = step.state.phase;
    if (phase == OverlayPhase::Off || phase == OverlayPhase::Live || phase == OverlayPhase::Writing)
        return step;
    if (phase == OverlayPhase::Handover || phase == OverlayPhase::Dwelling)
        return armed_as(step, OverlayPhase::Writing);
    step.state.phase = OverlayPhase::Writing;
    step.state.deadline_ms = -1;
    return step;
}

OverlayStep on_live_start(OverlayStep step)
{
    step.actions.fast_on = !step.state.fast;
    step.state.fast = true;
    step.state.fast_ending = false;
    step.state.deadline_ms = -1;
    if (step.state.phase == OverlayPhase::Off)
        return step;
    step.actions.release = !is_released(step.state.phase);
    step.actions.request_frame = true;
    step.state.stale = false;
    step.state.phase = OverlayPhase::Live;
    return step;
}

OverlayStep on_live_end(OverlayStep step, qint64 now_ms, const OverlayTiming& timing)
{
    if (!step.state.fast || step.state.fast_ending)
        return step;
    step.state.fast_ending = true;
    if (step.state.phase != OverlayPhase::Off)
        return handed_over(step, now_ms, timing);
    step.state.deadline_ms = now_ms + timing.frame_timeout_ms;
    step.actions.request_frame = true;
    return step;
}

OverlayStep on_pen_up(OverlayStep step, qint64 now_ms, const OverlayTiming& timing)
{
    if (step.state.phase == OverlayPhase::Live)
        return on_live_end(step, now_ms, timing);
    if (step.state.phase != OverlayPhase::Writing)
        return step;
    step.state.phase = OverlayPhase::Settling;
    step.state.deadline_ms = now_ms + timing.idle_ms;
    return step;
}

OverlayStep on_content_changed(OverlayStep step, qint64 now_ms, const OverlayTiming& timing)
{
    const OverlayPhase phase = step.state.phase;
    if (phase == OverlayPhase::Off || phase == OverlayPhase::Writing || phase == OverlayPhase::Live)
        return step;
    return handed_over(step, now_ms, timing);
}

OverlayStep on_background_changed(OverlayStep step, qint64 now_ms, const OverlayTiming& timing)
{
    if (is_released(step.state.phase))
        return on_content_changed(step, now_ms, timing);
    step.state.stale = step.state.phase != OverlayPhase::Off;
    if (step.state.phase != OverlayPhase::Armed)
        return step;
    step.state.phase = OverlayPhase::Settling;
    step.state.deadline_ms = now_ms + timing.idle_ms;
    return step;
}

OverlayStep on_frame_presented(OverlayStep step, qint64 now_ms, const OverlayTiming& timing)
{
    if (step.state.fast_ending) {
        step = with_fast_finished(step);
        step.actions.quality_refresh = true;
    }
    if (step.state.phase == OverlayPhase::Off && !step.state.fast)
        step.state.deadline_ms = -1;
    if (step.state.phase != OverlayPhase::Handover)
        return step;
    step.state.phase = OverlayPhase::Dwelling;
    step.state.deadline_ms = now_ms + timing.dwell_ms;
    return step;
}

OverlayStep on_tick(OverlayStep step, qint64 now_ms, const OverlayTiming& timing)
{
    if (step.state.deadline_ms < 0 || now_ms < step.state.deadline_ms)
        return step;
    if (step.state.phase == OverlayPhase::Settling)
        return settled(step, now_ms, timing);
    if (step.state.phase == OverlayPhase::Dwelling)
        return armed_as(step, OverlayPhase::Armed);
    return on_frame_presented(step, now_ms, timing);
}

}

OverlayStep overlay_step(const OverlayState& state, OverlayEvent event, qint64 now_ms, const OverlayTiming& timing)
{
    const OverlayStep step {state, {}};
    switch (event) {
    case OverlayEvent::Enable: return on_enable(step, now_ms, timing);
    case OverlayEvent::Disable: return on_disable(step, now_ms, timing);
    case OverlayEvent::PenDown: return on_pen_down(step);
    case OverlayEvent::PenUp: return on_pen_up(step, now_ms, timing);
    case OverlayEvent::LiveStart: return on_live_start(step);
    case OverlayEvent::LiveEnd: return on_live_end(step, now_ms, timing);
    case OverlayEvent::ContentChanged: return on_content_changed(step, now_ms, timing);
    case OverlayEvent::BackgroundChanged: return on_background_changed(step, now_ms, timing);
    case OverlayEvent::FramePresented: return on_frame_presented(step, now_ms, timing);
    case OverlayEvent::Tick: return on_tick(step, now_ms, timing);
    }
    return step;
}
