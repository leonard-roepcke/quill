#pragma once

#include <QColor>
#include <QObject>
#include <QPointF>
#include <QRect>
#include <memory>
#include <vector>

enum class SamplePhase { Begin, Move, End };
enum class OverlayPen { Pen, Highlighter };
enum class OverlayMode { Closed, Listening, Inking };

struct PenSample {
    SamplePhase phase = SamplePhase::Move;
    bool eraser = false;
    QPointF position_px;
    float pressure = 1;
    qint64 time_ms = 0;
};

struct OverlayRegion {
    QRect active;
    std::vector<QRect> excluded;

    bool operator==(const OverlayRegion&) const = default;
};

struct OverlayStyle {
    OverlayPen pen = OverlayPen::Pen;
    float width_px = 1;
    QColor color = Qt::black;

    bool operator==(const OverlayStyle&) const = default;
};

class PenOverlay : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;

    virtual bool available() const = 0;
    virtual void set_region(const OverlayRegion& region) = 0;
    virtual void set_style(const OverlayStyle& style) = 0;
    virtual void set_mode(OverlayMode mode) = 0;
    virtual void set_fast_refresh(bool fast) = 0;
    virtual void refresh() = 0;

    const QObject* owner() const { return m_owner; }
    void set_owner(const QObject* owner) { m_owner = owner; }

signals:
    void sampled(const std::vector<PenSample>& samples);
    void hovered();
    void availableChanged();

private:
    const QObject* m_owner = nullptr;
};

bool region_contains(const OverlayRegion& region, QPointF position_px);
bool region_is_open(const OverlayRegion& region);
QColor overlay_color(const QColor& color, OverlayPen pen);

bool is_pen_overlay_device();
std::unique_ptr<PenOverlay> make_pen_overlay();
