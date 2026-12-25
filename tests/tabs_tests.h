#pragma once

#include <QObject>

class TabsTests : public QObject {
    Q_OBJECT
private slots:
    void session_roundtrips_and_rejects_garbage();
    void document_key_matches_pdf_and_sidecar();
    void wrapped_index_cycles();
    void save_dialog_result_goes_to_asking_tab();
    void open_reuses_empty_tab_and_appends();
    void open_dedupes_to_existing_tab();
    void reopening_an_imported_pdf_switches_to_its_tab();
    void backend_open_of_open_file_switches_tab();
    void failed_open_drops_new_tab();
    void switch_next_previous_and_move();
    void closing_tab_flushes_autosave();
    void session_restores_tabs();
    void three_tabs_show_one_canvas();
    void scrolled_page_never_covers_tab_strip();
    void pen_region_leaves_toolbar_and_popups_free();
    void editor_shows_shape_selection_image_and_color_menu();
};
