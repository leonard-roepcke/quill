#pragma once

#include <QtGlobal>

enum class OverlayPhase { Off, Armed, Writing, Settling, Handover, Dwelling, Live };

enum class OverlayEvent {
    Enable,
    Disable,
    PenDown,
    PenUp,
    LiveStart,
    LiveEnd,
    ContentChanged,
    BackgroundChanged,
    FramePresented,
    Tick
};

struct OverlayTiming {
    qint64 idle_ms = 600;
    qint64 dwell_ms = 80;
    qint64 frame_timeout_ms = 500;
};

struct OverlayState {
    OverlayPhase phase = OverlayPhase::Off;
    qint64 deadline_ms = -1;
    bool fast = false;
    bool fast_ending = false;
    bool stale = false;

    bool operator==(const OverlayState&) const = default;
};

struct OverlayActions {
    bool arm = false;
    bool release = false;
    bool close = false;
    bool request_frame = false;
    bool fast_on = false;
    bool fast_off = false;
    bool quality_refresh = false;

    bool operator==(const OverlayActions&) const = default;
};

struct OverlayStep {
    OverlayState state;
    OverlayActions actions;
};

OverlayStep overlay_step(const OverlayState& state, OverlayEvent event, qint64 now_ms, const OverlayTiming& timing = {});
