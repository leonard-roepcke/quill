#pragma once

#include <QImage>
#include <QObject>
#include <QSizeF>
#include <QString>
#include <memory>
#include <optional>
#include <vector>

struct PdfInfo {
    std::vector<QSizeF> page_sizes_pt;
};

std::optional<PdfInfo> load_pdf_info(const QString& path);

QImage render_pdf_page(const QString& path, int page_index, float pixels_per_point);

class PageRenderer : public QObject {
    Q_OBJECT
public:
    explicit PageRenderer(QObject* parent = nullptr);
    ~PageRenderer() override;
    void request(const QString& path, int page_index, float pixels_per_point);
    void cancel_all();
signals:
    void rendered(QString path, int page_index, float pixels_per_point, QImage image);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
