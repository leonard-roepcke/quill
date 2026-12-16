#include "touchgestures.h"

#include <algorithm>
#include <cmath>

namespace {

bool moved_beyond_slop(QPointF origin, QPointF position)
{
    const QPointF delta = position - origin;
    return std::hypot(delta.x(), delta.y()) > touch_tap_slop_px;
}

TapGesture with_contacts(TapGesture gesture, const std::vector<TouchContact>& contacts)
{
    for (const TouchContact& contact : contacts) {
        const QPointF origin = gesture.origins.try_emplace(contact.id, contact.position).first->second;
        gesture.spoiled = gesture.spoiled || moved_beyond_slop(origin, contact.position);
    }
    gesture.max_fingers = std::max(gesture.max_fingers, static_cast<int>(contacts.size()));
    return gesture;
}

bool all_released(const std::vector<TouchContact>& contacts)
{
    return std::all_of(contacts.begin(), contacts.end(), [](const TouchContact& contact) { return contact.released; });
}

}

TapAction tap_action_for(const TapGesture& gesture)
{
    if (gesture.spoiled)
        return TapAction::None;
    if (gesture.max_fingers == 2)
        return TapAction::Undo;
    if (gesture.max_fingers == 3)
        return TapAction::Redo;
    return TapAction::None;
}

TapResult tap_step(TapGesture gesture, const std::vector<TouchContact>& contacts, qint64 now_ms, bool pen_busy)
{
    if (contacts.empty())
        return {};
    if (!gesture.tracking) {
        gesture = {};
        gesture.tracking = true;
        gesture.start_ms = now_ms;
    }
    gesture.spoiled = gesture.spoiled || pen_busy || now_ms - gesture.start_ms > tap_max_ms;
    gesture = with_contacts(std::move(gesture), contacts);
    if (!all_released(contacts))
        return {std::move(gesture), TapAction::None};
    return {{}, tap_action_for(gesture)};
}
