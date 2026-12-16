#include "inkcanvas.h"

#include <QTouchEvent>

namespace {

std::vector<TouchContact> touch_contacts(const QList<QEventPoint>& points)
{
    std::vector<TouchContact> contacts;
    contacts.reserve(static_cast<std::size_t>(points.size()));
    for (const QEventPoint& point : points)
        contacts.push_back({point.id(), point.position(), point.state() == QEventPoint::Released});
    return contacts;
}

}

void InkCanvas::tap_track_inplace(const QTouchEvent& event)
{
    if (event.type() == QEvent::TouchCancel) {
        m_tap = {};
        return;
    }
    TapResult result = tap_step(std::move(m_tap), touch_contacts(event.points()), m_clock.elapsed(),
        pen_near() || pointer_active());
    m_tap = std::move(result.gesture);
    apply_tap_inplace(result.action);
}

void InkCanvas::apply_tap_inplace(TapAction action)
{
    if (!m_store || action == TapAction::None)
        return;
    if (action == TapAction::Undo && m_store->can_undo()) {
        m_store->undo();
        emit gestureUndo();
    }
    if (action == TapAction::Redo && m_store->can_redo()) {
        m_store->redo();
        emit gestureRedo();
    }
}
