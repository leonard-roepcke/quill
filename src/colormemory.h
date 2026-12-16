#pragma once

#include <QObject>
#include <QStringList>
#include <optional>

inline constexpr int recent_color_limit = 5;

struct ColorState {
    QStringList recent;
    QStringList tool_colors;
};

QString normalized_color(const QString& color);
QStringList with_recent_color(QStringList recent, const QString& color, int limit = recent_color_limit);
QStringList with_tool_color(QStringList tool_colors, int tool, const QString& color);
QByteArray serialize_color_state(const ColorState& state);
ColorState deserialize_color_state(const QByteArray& bytes);
QString default_colors_path();
ColorState load_color_state(const QString& path);
std::optional<QString> save_color_state(const QString& path, const ColorState& state);

class ColorMemory : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList recentColors READ recent_colors NOTIFY changed)
    Q_PROPERTY(QStringList toolColors READ tool_colors NOTIFY changed)

public:
    explicit ColorMemory(QString path = default_colors_path(), QObject* parent = nullptr);

    QStringList recent_colors() const;
    QStringList tool_colors() const;

    Q_INVOKABLE void addRecent(const QString& color);
    Q_INVOKABLE void setToolColor(int tool, const QString& color);
    Q_INVOKABLE QString toolColor(int tool, const QString& fallback) const;
    Q_INVOKABLE bool isValidColor(const QString& color) const;
    Q_INVOKABLE QString normalized(const QString& color) const;

signals:
    void changed();
    void saveFailed(const QString& message);

private:
    void store_inplace(ColorState state);

    QString m_path;
    ColorState m_state;
};
