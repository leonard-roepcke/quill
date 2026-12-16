#pragma once

#include <QObject>

class ImageTests : public QObject {
    Q_OBJECT
private slots:
    void cleanupTestCase();
    void storage_roundtrips_image();
    void storage_loads_files_without_images();
    void large_images_are_downscaled_and_fitted();
    void resize_keeps_aspect_from_opposite_corner();
    void undo_redo_image_commands();
    void transform_scales_images_with_strokes_in_one_step();
    void move_and_duplicate_carry_shapes_and_images();
    void storage_roundtrips_shape_and_image();
    void export_draws_images_under_ink();
    void mime_yields_clipboard_and_file_images();
    void canvas_paste_places_image_under_pointer();
    void canvas_paste_without_pointer_uses_visible_page();
    void canvas_tap_selects_moves_resizes_and_deletes_image();
    void canvas_lasso_selects_and_duplicates_images();
    void canvas_eraser_leaves_images_alone();
    void canvas_renders_image_pixels();
    void canvas_corner_resizes_strokes_and_images_together();
};
