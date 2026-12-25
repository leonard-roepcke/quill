#pragma once

#include <QObject>

class PlatformTests : public QObject {
    Q_OBJECT
private slots:
    void entries_are_filtered_and_sorted();
    void sidecars_hide_behind_their_pdf();
    void browser_opens_and_remembers_folder();
    void browser_stays_below_root();
    void browser_saves_with_overwrite_check();
    void browser_creates_folders();
    void browser_chooses_images();
    void notebook_names_are_safe();
    void provider_names_are_sanitized_data();
    void provider_names_are_sanitized();
    void incoming_files_never_overwrite();
    void storage_access_is_rechecked();
    void session_survives_missing_permission();
    void share_sends_the_exported_file();
    void image_file_is_inserted();
    void account_validation_data();
    void account_validation();
    void account_is_saved_without_token();
    void account_sync_fetches_before_push();
    void remote_changes_reload_open_tabs();
    void unsaved_ink_is_flushed_before_integrating();
    void connecting_runs_every_step();
    void quiet_sync_reports_no_failure();
    void editing_during_merge_saves_afterwards();
    void editing_during_merge_keeps_both_versions();
    void failed_merge_still_saves();
    void tab_closed_and_reopened_during_merge();
    void reload_waits_for_the_pen();
    void ink_survives_a_kill_during_merge_data();
    void ink_survives_a_kill_during_merge();
    void gui_stays_responsive_during_merge();
    void settling_twice_makes_one_copy();
    void platform_qml_loads();
};
