#include "onyxpenoverlay.h"

#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>
#include <QMetaObject>
#include <iterator>
#include <mutex>
#include <utility>

namespace {

constexpr const char* pen_class = "io/github/leonardroepcke/quill/OnyxPen";

struct SampleInbox {
    std::mutex mutex;
    OnyxPenOverlay* overlay = nullptr;
    std::vector<PenSample> samples;
};

SampleInbox& inbox()
{
    static SampleInbox shared;
    return shared;
}

template <typename Function>
void post_to_overlay_locked(const SampleInbox& shared, Function function)
{
    if (shared.overlay)
        QMetaObject::invokeMethod(shared.overlay, std::move(function), Qt::QueuedConnection);
}

std::vector<PenSample> taken_samples()
{
    const std::lock_guard lock(inbox().mutex);
    return std::exchange(inbox().samples, {});
}

std::vector<jint> edges(const std::vector<QRect>& rects)
{
    std::vector<jint> result;
    result.reserve(rects.size() * 4);
    for (const QRect& rect : rects)
        result.insert(result.end(), {rect.left(), rect.top(), rect.left() + rect.width(), rect.top() + rect.height()});
    return result;
}

QJniObject java_ints(const std::vector<jint>& values)
{
    QJniEnvironment env;
    const auto size = static_cast<jsize>(values.size());
    jintArray array = env->NewIntArray(size);
    env->SetIntArrayRegion(array, 0, size, values.data());
    return QJniObject::fromLocalRef(array);
}

}

void OnyxPenOverlay_sampled(JNIEnv*, jclass, jint phase, jboolean eraser, jfloat x, jfloat y, jfloat pressure, jlong time_ms)
{
    SampleInbox& shared = inbox();
    const std::lock_guard lock(shared.mutex);
    const bool idle = shared.samples.empty();
    shared.samples.push_back({static_cast<SamplePhase>(phase), eraser == JNI_TRUE, QPointF(x, y), pressure, time_ms});
    if (idle)
        post_to_overlay_locked(shared, [overlay = shared.overlay] { emit overlay->sampled(taken_samples()); });
}

void OnyxPenOverlay_hovered(JNIEnv*, jclass)
{
    const std::lock_guard lock(inbox().mutex);
    post_to_overlay_locked(inbox(), [overlay = inbox().overlay] { emit overlay->hovered(); });
}

void OnyxPenOverlay_available(JNIEnv*, jclass, jboolean available)
{
    const std::lock_guard lock(inbox().mutex);
    post_to_overlay_locked(inbox(),
        [overlay = inbox().overlay, usable = available == JNI_TRUE] { overlay->set_available_inplace(usable); });
}

namespace {

bool register_natives()
{
    const JNINativeMethod methods[] = {
        {"sampled", "(IZFFFJ)V", reinterpret_cast<void*>(OnyxPenOverlay_sampled)},
        {"hovered", "()V", reinterpret_cast<void*>(OnyxPenOverlay_hovered)},
        {"availableChanged", "(Z)V", reinterpret_cast<void*>(OnyxPenOverlay_available)},
    };
    QJniEnvironment env;
    return env.registerNativeMethods(pen_class, methods, static_cast<int>(std::size(methods)));
}

}

OnyxPenOverlay::OnyxPenOverlay(QObject* parent)
    : PenOverlay(parent)
{
    {
        const std::lock_guard lock(inbox().mutex);
        inbox().overlay = this;
        inbox().samples.clear();
    }
    const QJniObject activity = QNativeInterface::QAndroidApplication::context();
    QJniObject::callStaticMethod<void>(pen_class, "start", "(Landroid/app/Activity;)V", activity.object());
}

OnyxPenOverlay::~OnyxPenOverlay()
{
    set_mode(OverlayMode::Closed);
    const std::lock_guard lock(inbox().mutex);
    inbox().overlay = nullptr;
}

bool OnyxPenOverlay::available() const
{
    return m_available;
}

void OnyxPenOverlay::set_available_inplace(bool available)
{
    if (available == m_available)
        return;
    m_available = available;
    emit availableChanged();
}

void OnyxPenOverlay::set_region(const OverlayRegion& region)
{
    if (m_region == region)
        return;
    m_region = region;
    const QJniObject active = java_ints(edges({region.active}));
    const QJniObject excluded = java_ints(edges(region.excluded));
    QJniObject::callStaticMethod<void>(pen_class, "setRegion", "([I[I)V", active.object<jintArray>(), excluded.object<jintArray>());
}

void OnyxPenOverlay::set_style(const OverlayStyle& style)
{
    if (m_style == style)
        return;
    m_style = style;
    QJniObject::callStaticMethod<void>(pen_class, "setStyle", "(ZFI)V",
        static_cast<jboolean>(style.pen == OverlayPen::Highlighter), style.width_px, static_cast<jint>(style.color.rgb()));
}

void OnyxPenOverlay::set_mode(OverlayMode mode)
{
    if (mode == m_mode)
        return;
    m_mode = mode;
    QJniObject::callStaticMethod<void>(pen_class, "setMode", "(I)V", static_cast<jint>(mode));
}

void OnyxPenOverlay::set_fast_refresh(bool fast)
{
    QJniObject::callStaticMethod<void>(pen_class, "setFastRefresh", "(Z)V", static_cast<jboolean>(fast));
}

void OnyxPenOverlay::refresh()
{
    QJniObject::callStaticMethod<void>(pen_class, "refresh", "()V");
}

bool is_pen_overlay_device()
{
    static const bool onyx = QJniObject::callStaticMethod<jboolean>(pen_class, "isOnyxDevice", "()Z") == JNI_TRUE;
    return onyx;
}

std::unique_ptr<PenOverlay> make_pen_overlay()
{
    if (!is_pen_overlay_device() || !QJniObject::callStaticMethod<jboolean>(pen_class, "isSupported", "()Z"))
        return nullptr;
    if (!register_natives())
        return nullptr;
    return std::make_unique<OnyxPenOverlay>();
}
