#pragma once

#include <QObject>

class OverlayTests : public QObject {
    Q_OBJECT
private slots:
    void cleanup();
    void state_arms_only_after_the_frame_is_shown();
    void state_never_refreshes_while_writing();
    void state_next_pen_down_restarts_idle_delay();
    void state_idle_pen_keeps_firmware_ink();
    void state_new_background_is_shown_once_pen_rests();
    void state_content_change_releases_then_rearms();
    void state_pen_down_during_handover_inks_at_once();
    void state_live_gesture_ends_with_one_quality_refresh();
    void state_disable_closes_and_stops_fast_mode();
    void state_missing_frame_does_not_block_ink();
    void ink_gray_keeps_highlighter_light();
    void region_excludes_items_above_canvas();
    void region_scales_with_pixel_ratio();
    void eink_raster_is_exact_and_bounded();
    void eink_pdf_pixels_match_raster();
    void overlay_stroke_equals_tablet_stroke();
    void overlay_stroke_equals_tablet_stroke_when_zoomed_and_scrolled();
    void overlay_ignores_duplicate_tablet_events();
    void overlay_eraser_removes_strokes();
    void overlay_eraser_tool_and_lasso_use_qt_input();
    void overlay_hold_snaps_shape();
    void overlay_stays_silent_while_writing();
    void overlay_highlighter_hands_over_once_pen_rests();
    void overlay_undo_releases_and_rearms();
    void overlay_style_follows_tool_zoom_and_keeps_color();
    void overlay_popup_blocks_canvas();
    void overlay_toolbar_press_reaches_qt();
    void overlay_losing_availability_commits_stroke();
    void overlay_hover_blocks_palm();
    void overlay_that_never_reports_falls_back_to_tablet();
    void missed_stroke_is_recovered_from_tablet_events();
    void missed_stroke_survives_tool_change_and_new_ink();
    void late_sdk_stroke_is_not_doubled();
    void delivered_stroke_is_not_doubled_by_recovery();
    void overlay_follows_visible_canvas();
    void eink_touch_scrolls_in_steps_and_lands_at_finger();
    void eink_flick_jumps_once();
};
