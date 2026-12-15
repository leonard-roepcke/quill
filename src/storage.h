#pragma once

#include "model.h"
#include <QByteArray>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <optional>

inline constexpr int quill_format_version = 1;

QString sidecar_path_for(const QString& pdf_path);
QString pdf_path_for_sidecar(const QString& sidecar_path);
QString export_path_for(const Document& document);
bool is_pdf_path(const QString& path);

Document new_notebook(const QString& sidecar_path, PageTemplate page_template);
Page blank_page(PageTemplate page_template);
Document document_from_pdf_sizes(const QString& pdf_path, const std::vector<QSizeF>& sizes_pt);

QByteArray encode_points(const std::vector<InkPoint>& points);
std::vector<InkPoint> decode_points(const QByteArray& base64);

QByteArray serialize_document(const Document& document);
std::optional<Document> deserialize_document(const QByteArray& bytes, const QString& sidecar_path);

std::optional<Document> load_document(const QString& path);
std::optional<QString> save_document(const Document& document);
std::optional<QString> write_file_atomically(const QString& path, const QByteArray& bytes);

QString default_recent_path();
QString default_notebook_directory();
QString unique_notebook_path(const QString& directory, const QString& stem);
QStringList load_recent(const QString& recent_path);
QStringList with_recent(QStringList recent, const QString& path, int limit = 12);
std::optional<QString> save_recent(const QString& recent_path, const QStringList& recent);
