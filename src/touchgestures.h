#pragma once

#include <QPointF>
#include <QtGlobal>
#include <map>
#include <vector>

enum class TapAction { None, Undo, Redo };

struct TouchContact {
    int id = 0;
    QPointF position;
    bool released = false;
};

struct TapGesture {
    bool tracking = false;
    bool spoiled = false;
    qint64 start_ms = 0;
    int max_fingers = 0;
    std::map<int, QPointF> origins;
};

struct TapResult {
    TapGesture gesture;
    TapAction action = TapAction::None;
};

inline constexpr qint64 tap_max_ms = 250;
inline constexpr double touch_tap_slop_px = 10.0;

TapResult tap_step(TapGesture gesture, const std::vector<TouchContact>& contacts, qint64 now_ms, bool pen_busy);
TapAction tap_action_for(const TapGesture& gesture);
