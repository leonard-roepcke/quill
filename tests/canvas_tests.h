#pragma once

#include <QObject>

class CanvasTests : public QObject {
    Q_OBJECT
private slots:
    void single_point_is_a_disc();
    void straight_line_has_no_joins();
    void tessellation_has_no_nan();
    void width_scales_with_pressure();
    void highlighter_ignores_pressure();
    void incremental_equals_batch();
    void pressure_smoothing_converges();
    void layout_scales_with_zoom();
    void fit_width_fills_viewport();
    void hit_page_from_content_point();
    void chunks_survive_removal();
    void chunks_skip_hidden_strokes();
    void dashed_lines_alternate();
    void canvas_mouse_draws_stroke();
    void canvas_eraser_is_one_undo_step();
    void canvas_lasso_moves_selection();
    void canvas_zoom_keeps_anchor();
    void canvas_tablet_pen_draws_and_eraser_end_erases();
    void canvas_touch_scrolls_without_drawing();
    void canvas_shows_pdf_raster();
    void canvas_live_ink_renders_mid_stroke();
    void canvas_every_tool_previews_mid_gesture();
    void triangulation_covers_concave_polygons();
    void canvas_hold_snaps_shape();
    void canvas_no_hold_keeps_raw_stroke();
    void canvas_scribble_fills_closed_stroke();
    void canvas_rect_lasso_selects();
    void canvas_duplicate_selection_is_one_undo_step();
    void canvas_selection_rect_follows_view();
    void canvas_fill_renders_pixels();
    void canvas_tap_selects_stroke();
    void canvas_rectangle_handle_keeps_rectangle();
    void canvas_ellipse_handle_resizes();
    void canvas_line_endpoint_drag();
    void canvas_corner_handles_scale_selection();
    void canvas_held_line_snaps_to_rectangle_corner();
    void canvas_scribble_fills_drawn_circle();
    void canvas_scribble_fill_meets_crossing_lines();
    void benchmark_tessellation();
    void benchmark_page_render();
};
