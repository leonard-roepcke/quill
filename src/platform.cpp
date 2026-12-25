#include "platform.h"

#include <algorithm>

#ifdef Q_OS_ANDROID
#include <QJniObject>
#endif

namespace {

constexpr qreal physical_pixel_tolerance = 1.05;

bool env_flag(const char* name, bool fallback)
{
    const QString value = qEnvironmentVariable(name);
    return value.isEmpty() ? fallback : value != "0";
}

#ifdef Q_OS_ANDROID
QString build_field(const char* name)
{
    return QJniObject::getStaticObjectField<jstring>("android/os/Build", name).toString();
}

PlatformTraits native_traits()
{
    return { is_eink_maker(build_field("MANUFACTURER"), build_field("BRAND")), true, true };
}
#else
PlatformTraits native_traits()
{
    return {};
}
#endif

}

bool is_eink_maker(const QString& manufacturer, const QString& brand)
{
    const auto matches = [](const QString& name) {
        return name.contains("onyx", Qt::CaseInsensitive) || name.contains("boox", Qt::CaseInsensitive);
    };
    return matches(manufacturer) || matches(brand);
}

PlatformTraits detect_platform()
{
    const PlatformTraits native = native_traits();
    return { env_flag("QUILL_EINK", native.eink), env_flag("QUILL_TOUCH", native.touch_first), native.android };
}

qreal keyboard_inset(const QRectF& keyboard, qreal window_height, qreal device_pixel_ratio)
{
    if (keyboard.height() <= 0 || device_pixel_ratio <= 0)
        return 0;
    const bool physical = keyboard.bottom() > window_height * physical_pixel_tolerance;
    const qreal top = physical ? keyboard.top() / device_pixel_ratio : keyboard.top();
    return std::clamp(window_height - top, 0.0, window_height);
}

Platform::Platform(PlatformTraits traits, QObject* parent)
    : QObject(parent)
    , m_traits(traits)
{
}

bool Platform::eink() const
{
    return m_traits.eink;
}

bool Platform::touch_first() const
{
    return m_traits.touch_first;
}

bool Platform::android() const
{
    return m_traits.android;
}

qreal Platform::keyboardInset(const QRectF& keyboard, qreal window_height, qreal device_pixel_ratio) const
{
    return keyboard_inset(keyboard, window_height, device_pixel_ratio);
}
