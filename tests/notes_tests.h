#pragma once

#include <QObject>

class NotesTests : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void color_normalization();
    void recent_colors_move_to_front_dedupe_and_cap();
    void tool_colors_are_remembered_per_tool();
    void color_memory_persists();
    void inserted_page_matches_current_size();
    void delete_page_only_for_blank_pages_with_undo();
    void export_keeps_inserted_page_order();
    void commit_message_lists_files();
    void sync_ignores_non_git_folder();
    void sync_commits_and_pushes_after_debounce();
    void sync_reports_push_failure();
    void sync_folder_setting_persists();
    void import_copies_pdf_and_keeps_original();
    void backend_uses_sync_folder();
    void every_tab_uses_sync_folder();
};
