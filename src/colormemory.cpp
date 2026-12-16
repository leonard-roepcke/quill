#include "colormemory.h"

#include "storage.h"
#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace {

QStringList valid_colors(const QJsonArray& values)
{
    QStringList colors;
    for (const auto& value : values)
        colors.append(normalized_color(value.toString()));
    return colors;
}

QStringList without_empty(QStringList colors)
{
    colors.removeAll(QString());
    return colors;
}

}

QString normalized_color(const QString& color)
{
    const QString trimmed = color.trimmed();
    const QString prefixed = trimmed.startsWith('#') || !QColor::isValidColorName("#" + trimmed) ? trimmed : "#" + trimmed;
    if (!QColor::isValidColorName(prefixed))
        return {};
    return QColor::fromString(prefixed).name(QColor::HexRgb).toLower();
}

QStringList with_recent_color(QStringList recent, const QString& color, int limit)
{
    const QString normalized = normalized_color(color);
    if (normalized.isEmpty())
        return recent;
    recent.removeAll(normalized);
    recent.prepend(normalized);
    while (recent.size() > limit)
        recent.removeLast();
    return recent;
}

QStringList with_tool_color(QStringList tool_colors, int tool, const QString& color)
{
    const QString normalized = normalized_color(color);
    if (tool < 0 || normalized.isEmpty())
        return tool_colors;
    while (tool_colors.size() <= tool)
        tool_colors.append(QString());
    tool_colors[tool] = normalized;
    return tool_colors;
}

QByteArray serialize_color_state(const ColorState& state)
{
    const QJsonObject root {
        { "version", 1 },
        { "recent", QJsonArray::fromStringList(state.recent) },
        { "tools", QJsonArray::fromStringList(state.tool_colors) },
    };
    return QJsonDocument(root).toJson();
}

ColorState deserialize_color_state(const QByteArray& bytes)
{
    const QJsonObject root = QJsonDocument::fromJson(bytes).object();
    QStringList recent = without_empty(valid_colors(root.value("recent").toArray()));
    recent.removeDuplicates();
    while (recent.size() > recent_color_limit)
        recent.removeLast();
    return { recent, valid_colors(root.value("tools").toArray()) };
}

QString default_colors_path()
{
    return QFileInfo(default_recent_path()).dir().filePath("colors.json");
}

ColorState load_color_state(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return deserialize_color_state(file.readAll());
}

std::optional<QString> save_color_state(const QString& path, const ColorState& state)
{
    return write_file_atomically(path, serialize_color_state(state));
}

ColorMemory::ColorMemory(QString path, QObject* parent)
    : QObject(parent)
    , m_path(std::move(path))
    , m_state(load_color_state(m_path))
{
}

QStringList ColorMemory::recent_colors() const
{
    return m_state.recent;
}

QStringList ColorMemory::tool_colors() const
{
    return m_state.tool_colors;
}

void ColorMemory::store_inplace(ColorState state)
{
    if (state.recent == m_state.recent && state.tool_colors == m_state.tool_colors)
        return;
    m_state = std::move(state);
    emit changed();
    if (const auto error = save_color_state(m_path, m_state))
        emit saveFailed(*error);
}

void ColorMemory::addRecent(const QString& color)
{
    store_inplace({ with_recent_color(m_state.recent, color), m_state.tool_colors });
}

void ColorMemory::setToolColor(int tool, const QString& color)
{
    store_inplace({ m_state.recent, with_tool_color(m_state.tool_colors, tool, color) });
}

QString ColorMemory::toolColor(int tool, const QString& fallback) const
{
    if (tool < 0 || tool >= m_state.tool_colors.size() || m_state.tool_colors[tool].isEmpty())
        return fallback;
    return m_state.tool_colors[tool];
}

bool ColorMemory::isValidColor(const QString& color) const
{
    return !normalized_color(color).isEmpty();
}

QString ColorMemory::normalized(const QString& color) const
{
    return normalized_color(color);
}
