#pragma once

#include <QObject>

class TouchTests : public QObject {
    Q_OBJECT
private slots:
    void platform_recognizes_eink_makers();
    void platform_reads_environment();
    void keyboard_inset_handles_physical_and_logical_pixels();
    void eink_theme_is_black_and_white_without_motion();
    void qml_motion_uses_theme_durations();
    void swatch_names_tell_colors_apart();
    void touch_targets_fit_and_are_finger_sized_data();
    void touch_targets_fit_and_are_finger_sized();
    void german_settings_fit_split_screen();
    void every_feature_has_a_touch_control();
    void back_closes_popup_then_selection_then_document();
    void back_closes_file_browser_first();
    void aspect_toggle_drives_canvas();
    void page_buttons_jump_between_pages();
    void eink_never_shows_tooltips_and_toasts_leave_quickly();
};
