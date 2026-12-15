#pragma once

#include <QObject>

class CoreTests : public QObject {
    Q_OBJECT
private slots:
    void points_roundtrip_through_base64();
    void storage_roundtrips_notebook();
    void storage_rejects_garbage_and_newer_versions();
    void storage_builds_pages_from_pdf();
    void storage_prefers_sidecar_over_pdf();
    void save_is_atomic_and_keeps_old_file_on_failure();
    void save_without_path_fails();
    void export_path_follows_source();
    void recent_list_moves_to_front_and_caps();
    void recent_list_roundtrips();
    void undo_redo_add_and_remove();
    void undo_restores_removed_stroke_order();
    void undo_redo_move();
    void new_command_clears_redo();
    void insert_page_undo_redo();
    void store_rejects_invalid_input();
    void autosave_debounces_changes();
    void flush_saves_immediately();
    void eraser_hits_crossing_and_near_strokes();
    void eraser_hits_single_point_stroke();
    void lasso_selects_strokes_mostly_inside();
    void stroke_bounds_include_width();
    void cli_parses_commands();
    void cli_info_and_export_report_json();
    void backend_opens_and_remembers();
    void backend_new_notebook_saves_file();
    void theme_reads_accent();
    void translator_falls_back_and_picks_plurals();
};
