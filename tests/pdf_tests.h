#pragma once

#include <QObject>

class PdfTests : public QObject {
    Q_OBJECT
private slots:
    void info_reports_rendered_page_sizes();
    void info_of_missing_file_is_empty();
    void render_has_expected_size_and_content();
    void render_from_three_threads();
    void renderer_emits_latest_request();
    void renderer_cancel_all_drops_results();
    void outline_of_single_point_is_dot();
    void outline_width_follows_pressure();
    void outline_highlighter_ignores_pressure();
    void outline_of_fill_is_its_polygon();
    void export_draws_fills_under_ink();
    void export_mixes_pdf_and_blank_pages();
    void export_draws_strokes_where_model_says();
    void export_keeps_text_and_source();
    void export_refuses_to_overwrite_source();
};
