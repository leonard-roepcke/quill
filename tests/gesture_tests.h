#pragma once

#include <QObject>

class GestureTests : public QObject {
    Q_OBJECT
private slots:
    void two_finger_tap_is_undo();
    void three_finger_tap_is_redo();
    void slow_tap_is_ignored();
    void pinch_is_not_a_tap();
    void scroll_is_not_a_tap();
    void pen_proximity_blocks_tap();
    void one_or_four_fingers_do_nothing();
    void separate_single_taps_do_not_combine();
    void laser_fades_to_nothing();
    void laser_continues_trail_while_visible();
    void laser_incremental_upload_matches_full();
    void canvas_two_and_three_finger_taps_undo_and_redo();
    void canvas_pinch_does_not_undo();
    void canvas_pen_hover_blocks_tap();
    void canvas_laser_never_touches_store();
};
