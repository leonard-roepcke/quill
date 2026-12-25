#include "storage.h"

#include "pdfengine.h"
#include "systemfiles.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtEndian>
#include <cstring>

namespace {

constexpr int floats_per_point = 3;

QString template_name(PageTemplate page_template)
{
    switch (page_template) {
    case PageTemplate::Lined:
        return "lined";
    case PageTemplate::Grid:
        return "grid";
    case PageTemplate::Dotted:
        return "dotted";
    case PageTemplate::Blank:
        break;
    }
    return "blank";
}

PageTemplate template_from_name(const QString& name)
{
    if (name == "lined")
        return PageTemplate::Lined;
    if (name == "grid")
        return PageTemplate::Grid;
    if (name == "dotted")
        return PageTemplate::Dotted;
    return PageTemplate::Blank;
}

QString kind_name(StrokeKind kind)
{
    switch (kind) {
    case StrokeKind::Highlighter:
        return "highlighter";
    case StrokeKind::Fill:
        return "fill";
    case StrokeKind::Pen:
        break;
    }
    return "pen";
}

StrokeKind kind_from_name(const QString& name)
{
    if (name == "highlighter")
        return StrokeKind::Highlighter;
    if (name == "fill")
        return StrokeKind::Fill;
    return StrokeKind::Pen;
}

QString shape_kind_name(ShapeKind kind)
{
    switch (kind) {
    case ShapeKind::Rectangle:
        return "rectangle";
    case ShapeKind::Ellipse:
        return "ellipse";
    case ShapeKind::Triangle:
        return "triangle";
    case ShapeKind::Line:
        break;
    }
    return "line";
}

std::optional<ShapeKind> shape_kind_from_name(const QString& name)
{
    if (name == "line")
        return ShapeKind::Line;
    if (name == "rectangle")
        return ShapeKind::Rectangle;
    if (name == "ellipse")
        return ShapeKind::Ellipse;
    if (name == "triangle")
        return ShapeKind::Triangle;
    return std::nullopt;
}

std::size_t anchor_count(ShapeKind kind)
{
    switch (kind) {
    case ShapeKind::Rectangle:
        return 4;
    case ShapeKind::Ellipse:
    case ShapeKind::Triangle:
        return 3;
    case ShapeKind::Line:
        break;
    }
    return 2;
}

QJsonObject shape_to_json(const ShapeGeometry& shape)
{
    QJsonArray anchors;
    for (const QPointF& anchor : shape.anchors) {
        anchors.append(anchor.x());
        anchors.append(anchor.y());
    }
    return { { "kind", shape_kind_name(shape.kind) }, { "anchors", anchors } };
}

std::optional<ShapeGeometry> shape_from_json(const QJsonValue& value)
{
    if (!value.isObject())
        return std::nullopt;
    const QJsonObject object = value.toObject();
    const std::optional<ShapeKind> kind = shape_kind_from_name(object.value("kind").toString());
    const QJsonArray coordinates = object.value("anchors").toArray();
    if (!kind || std::size_t(coordinates.size()) != 2 * anchor_count(*kind))
        return std::nullopt;
    ShapeGeometry shape { *kind, {} };
    for (qsizetype i = 0; i + 1 < coordinates.size(); i += 2)
        shape.anchors.emplace_back(coordinates[i].toDouble(), coordinates[i + 1].toDouble());
    return shape;
}

QJsonObject stroke_to_json(const Stroke& stroke)
{
    QJsonObject object {
        { "id", static_cast<double>(stroke.id) },
        { "kind", kind_name(stroke.kind) },
        { "argb", static_cast<double>(stroke.argb) },
        { "width", stroke.width },
        { "points", QString::fromLatin1(encode_points(stroke.points)) },
    };
    if (stroke.shape)
        object.insert("shape", shape_to_json(*stroke.shape));
    return object;
}

Stroke stroke_from_json(const QJsonObject& object)
{
    Stroke stroke;
    stroke.id = static_cast<std::uint64_t>(object.value("id").toDouble());
    stroke.kind = kind_from_name(object.value("kind").toString());
    stroke.argb = static_cast<std::uint32_t>(object.value("argb").toDouble(0xff000000));
    stroke.width = static_cast<float>(object.value("width").toDouble(1.5));
    stroke.points = decode_points(object.value("points").toString().toLatin1());
    stroke.shape = shape_from_json(object.value("shape"));
    return stroke;
}

QJsonObject image_to_json(const PageImage& image)
{
    return {
        { "id", static_cast<double>(image.id) },
        { "x", image.rect_pt.x() },
        { "y", image.rect_pt.y() },
        { "width", image.rect_pt.width() },
        { "height", image.rect_pt.height() },
        { "png", QString::fromLatin1(image.png.toBase64()) },
    };
}

PageImage image_from_json(const QJsonObject& object)
{
    PageImage image;
    image.id = static_cast<std::uint64_t>(object.value("id").toDouble());
    image.rect_pt = QRectF(object.value("x").toDouble(), object.value("y").toDouble(), object.value("width").toDouble(),
        object.value("height").toDouble());
    image.png = QByteArray::fromBase64(object.value("png").toString().toLatin1());
    return image;
}

QJsonObject page_to_json(const Page& page)
{
    QJsonArray strokes;
    for (const auto& stroke : page.strokes)
        strokes.append(stroke_to_json(stroke));
    QJsonObject object {
        { "pdf_index", page.pdf_index },
        { "template", template_name(page.page_template) },
        { "width_pt", page.width_pt },
        { "height_pt", page.height_pt },
        { "strokes", strokes },
    };
    if (page.images.empty())
        return object;
    QJsonArray images;
    for (const auto& image : page.images)
        images.append(image_to_json(image));
    object.insert("images", images);
    return object;
}

Page page_from_json(const QJsonObject& object)
{
    Page page;
    page.pdf_index = object.value("pdf_index").toInt(-1);
    page.page_template = template_from_name(object.value("template").toString());
    page.width_pt = static_cast<float>(object.value("width_pt").toDouble(595.0));
    page.height_pt = static_cast<float>(object.value("height_pt").toDouble(842.0));
    for (const auto& value : object.value("strokes").toArray())
        page.strokes.push_back(stroke_from_json(value.toObject()));
    for (const auto& value : object.value("images").toArray()) {
        PageImage image = image_from_json(value.toObject());
        if (!image.png.isEmpty() && !image.rect_pt.isEmpty())
            page.images.push_back(std::move(image));
    }
    return page;
}

std::uint64_t highest_stroke_id(const Document& document)
{
    std::uint64_t highest = 0;
    for (const auto& page : document.pages)
        for (const auto& stroke : page.strokes)
            highest = std::max(highest, stroke.id);
    for (const auto& page : document.pages)
        for (const auto& image : page.images)
            highest = std::max(highest, image.id);
    return highest;
}

std::optional<Document> load_pdf(const QString& pdf_path)
{
    const QString sidecar = sidecar_path_for(pdf_path);
    if (QFileInfo::exists(sidecar))
        return load_document(sidecar);
    const auto info = load_pdf_info(pdf_path);
    if (!info || info->page_sizes_pt.empty())
        return std::nullopt;
    return document_from_pdf_sizes(pdf_path, info->page_sizes_pt);
}

#ifdef Q_OS_ANDROID
QString state_directory()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}
#else
QString state_directory()
{
    const QString xdg = qEnvironmentVariable("XDG_STATE_HOME");
    return (xdg.isEmpty() ? QDir::homePath() + "/.local/state" : xdg) + "/quill";
}
#endif

}

QString sidecar_path_for(const QString& pdf_path)
{
    return pdf_path + ".quill";
}

QString pdf_path_for_sidecar(const QString& sidecar_path)
{
    if (!sidecar_path.endsWith(".pdf.quill", Qt::CaseInsensitive))
        return {};
    return sidecar_path.chopped(QString(".quill").size());
}

bool is_pdf_path(const QString& path)
{
    return path.endsWith(".pdf", Qt::CaseInsensitive);
}

QString export_path_for(const Document& document)
{
    if (!document.pdf_path.isEmpty()) {
        const QFileInfo info(document.pdf_path);
        return info.dir().filePath(info.completeBaseName() + ".annotated.pdf");
    }
    const QFileInfo info(document.sidecar_path);
    return info.dir().filePath(info.completeBaseName() + ".pdf");
}

Page blank_page(PageTemplate page_template)
{
    Page page;
    page.page_template = page_template;
    return page;
}

Document new_notebook(const QString& sidecar_path, PageTemplate page_template)
{
    Document document;
    document.sidecar_path = sidecar_path;
    document.pages.push_back(blank_page(page_template));
    return document;
}

Document document_from_pdf_sizes(const QString& pdf_path, const std::vector<QSizeF>& sizes_pt)
{
    Document document;
    document.pdf_path = pdf_path;
    document.sidecar_path = sidecar_path_for(pdf_path);
    for (std::size_t i = 0; i < sizes_pt.size(); ++i) {
        Page page;
        page.pdf_index = static_cast<int>(i);
        page.width_pt = static_cast<float>(sizes_pt[i].width());
        page.height_pt = static_cast<float>(sizes_pt[i].height());
        document.pages.push_back(page);
    }
    return document;
}

QByteArray encode_points(const std::vector<InkPoint>& points)
{
    QByteArray raw(static_cast<qsizetype>(points.size() * floats_per_point * sizeof(float)), Qt::Uninitialized);
    auto* cursor = reinterpret_cast<uchar*>(raw.data());
    for (const auto& point : points) {
        for (const float value : { point.x, point.y, point.pressure }) {
            qToLittleEndian(value, cursor);
            cursor += sizeof(float);
        }
    }
    return raw.toBase64();
}

std::vector<InkPoint> decode_points(const QByteArray& base64)
{
    const QByteArray raw = QByteArray::fromBase64(base64);
    const auto stride = static_cast<qsizetype>(floats_per_point * sizeof(float));
    std::vector<InkPoint> points;
    points.reserve(static_cast<std::size_t>(raw.size() / stride));
    const auto* cursor = reinterpret_cast<const uchar*>(raw.constData());
    for (qsizetype offset = 0; offset + stride <= raw.size(); offset += stride) {
        const auto* base = cursor + offset;
        points.push_back({ qFromLittleEndian<float>(base), qFromLittleEndian<float>(base + sizeof(float)),
            qFromLittleEndian<float>(base + 2 * sizeof(float)) });
    }
    return points;
}

QByteArray serialize_document(const Document& document)
{
    QJsonArray pages;
    for (const auto& page : document.pages)
        pages.append(page_to_json(page));
    const QJsonObject root {
        { "format", "quill" },
        { "version", quill_format_version },
        { "pdf", document.pdf_path.isEmpty() ? QString() : QFileInfo(document.pdf_path).fileName() },
        { "next_stroke_id", static_cast<double>(document.next_stroke_id) },
        { "pages", pages },
    };
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

std::optional<Document> deserialize_document(const QByteArray& bytes, const QString& sidecar_path)
{
    QJsonParseError error;
    const QJsonDocument json = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !json.isObject())
        return std::nullopt;
    const QJsonObject root = json.object();
    if (root.value("format").toString() != "quill" || root.value("version").toInt() > quill_format_version)
        return std::nullopt;
    Document document;
    document.sidecar_path = sidecar_path;
    document.pdf_path = pdf_path_for_sidecar(sidecar_path);
    for (const auto& value : root.value("pages").toArray())
        document.pages.push_back(page_from_json(value.toObject()));
    const auto stored_next = static_cast<std::uint64_t>(root.value("next_stroke_id").toDouble(1));
    document.next_stroke_id = std::max(stored_next, highest_stroke_id(document) + 1);
    return document;
}

std::optional<Document> load_document(const QString& path)
{
    const QString absolute = QFileInfo(path).absoluteFilePath();
    if (is_pdf_path(absolute))
        return load_pdf(absolute);
    QFile file(absolute);
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    auto document = deserialize_document(file.readAll(), absolute);
    if (!document || document->pages.empty())
        return std::nullopt;
    return document;
}

std::optional<QString> write_file_atomically(const QString& path, const QByteArray& bytes)
{
    const bool is_new = !QFileInfo::exists(path);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return QObject::tr("Cannot write %1: %2").arg(path, file.errorString());
    if (file.write(bytes) != bytes.size()) {
        file.cancelWriting();
        return QObject::tr("Cannot write %1: %2").arg(path, file.errorString());
    }
    if (!file.commit())
        return QObject::tr("Cannot save %1: %2").arg(path, file.errorString());
    if (is_new)
        announce_written_file(path);
    return std::nullopt;
}

std::optional<QString> save_document(const Document& document)
{
    if (document.sidecar_path.isEmpty())
        return QObject::tr("The document has no file to save to.");
    return write_file_atomically(document.sidecar_path, serialize_document(document));
}

QString default_recent_path()
{
    return state_directory() + "/recent.json";
}

#ifdef Q_OS_ANDROID
QString default_notebook_directory()
{
    return QStringLiteral("/storage/emulated/0/Documents/Quill");
}
#else
QString default_notebook_directory()
{
    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return (documents.isEmpty() ? QDir::homePath() : documents) + "/Quill";
}
#endif

QString unique_notebook_path(const QString& directory, const QString& stem)
{
    const QDir dir(directory);
    QString candidate = dir.filePath(stem + ".quill");
    for (int i = 2; QFileInfo::exists(candidate); ++i)
        candidate = dir.filePath(QString("%1 %2.quill").arg(stem).arg(i));
    return candidate;
}

QStringList load_recent(const QString& recent_path)
{
    QFile file(recent_path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QStringList recent;
    for (const auto& value : QJsonDocument::fromJson(file.readAll()).object().value("recent").toArray())
        if (value.isString() && !value.toString().isEmpty())
            recent.append(value.toString());
    return recent;
}

QStringList with_recent(QStringList recent, const QString& path, int limit)
{
    recent.removeAll(path);
    recent.prepend(path);
    while (recent.size() > limit)
        recent.removeLast();
    return recent;
}

std::optional<QString> save_recent(const QString& recent_path, const QStringList& recent)
{
    const QJsonObject root { { "version", 1 }, { "recent", QJsonArray::fromStringList(recent) } };
    return write_file_atomically(recent_path, QJsonDocument(root).toJson());
}
