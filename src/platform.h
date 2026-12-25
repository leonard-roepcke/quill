#pragma once

#include <QObject>
#include <QRectF>
#include <QString>

struct PlatformTraits {
    bool eink = false;
    bool touch_first = false;
    bool android = false;
};

bool is_eink_maker(const QString& manufacturer, const QString& brand);
PlatformTraits detect_platform();
qreal keyboard_inset(const QRectF& keyboard, qreal window_height, qreal device_pixel_ratio);

class Platform : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool eink READ eink CONSTANT)
    Q_PROPERTY(bool touchFirst READ touch_first CONSTANT)
    Q_PROPERTY(bool android READ android CONSTANT)

public:
    explicit Platform(PlatformTraits traits = detect_platform(), QObject* parent = nullptr);

    bool eink() const;
    bool touch_first() const;
    bool android() const;

    Q_INVOKABLE qreal keyboardInset(const QRectF& keyboard, qreal window_height, qreal device_pixel_ratio) const;

private:
    PlatformTraits m_traits;
};
