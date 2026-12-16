#include "gpuwindow.h"

#include <QQuickItem>
#include <QQuickRenderTarget>
#include <QSGRendererInterface>
#include <QTimer>
#include <qpa/qwindowsysteminterface.h>
#include <private/qwindow_p.h>

namespace {

OffscreenTarget make_target(QRhi* rhi, QSize size)
{
    OffscreenTarget result;
    result.texture.reset(rhi->newTexture(QRhiTexture::RGBA8, size, 1, QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
    if (!result.texture->create())
        return {};
    result.depth_stencil.reset(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, size, 1));
    if (!result.depth_stencil->create())
        return {};
    QRhiTextureRenderTargetDescription description {QRhiColorAttachment(result.texture.get())};
    description.setDepthStencilBuffer(result.depth_stencil.get());
    result.target.reset(rhi->newTextureRenderTarget(description));
    result.pass.reset(result.target->newCompatibleRenderPassDescriptor());
    result.target->setRenderPassDescriptor(result.pass.get());
    if (!result.target->create())
        return {};
    return result;
}

}

std::unique_ptr<GpuWindow> make_gpu_window(QSize size)
{
    auto gpu = std::make_unique<GpuWindow>();
    gpu->window.setGeometry(QRect(QPoint(0, 0), size));
    if (!gpu->control.initialize())
        return nullptr;
    if (gpu->window.rendererInterface()->graphicsApi() != QSGRendererInterface::OpenGL)
        return nullptr;
    gpu->offscreen = make_target(gpu->window.rhi(), size);
    if (!gpu->offscreen.target)
        return nullptr;
    gpu->window.setRenderTarget(QQuickRenderTarget::fromRhiRenderTarget(gpu->offscreen.target.get()));
    GpuWindow* raw = gpu.get();
    const auto schedule = [raw] { QTimer::singleShot(0, &raw->window, [raw] { render_gpu_frame_inplace(*raw); }); };
    QObject::connect(&gpu->control, &QQuickRenderControl::renderRequested, &gpu->window, schedule);
    QObject::connect(&gpu->control, &QQuickRenderControl::sceneChanged, &gpu->window, schedule);
    QWindowPrivate::get(&gpu->window)->visible = true;
    render_gpu_frame_inplace(*gpu);
    return gpu;
}

void render_gpu_frame_inplace(GpuWindow& gpu)
{
    gpu.control.polishItems();
    gpu.control.beginFrame();
    gpu.control.sync();
    gpu.control.render();
    gpu.control.endFrame();
}

QImage grab_gpu_window(GpuWindow& gpu)
{
    render_gpu_frame_inplace(gpu);
    QRhi* rhi = gpu.window.rhi();
    QRhiCommandBuffer* buffer = nullptr;
    if (rhi->beginOffscreenFrame(&buffer) != QRhi::FrameOpSuccess)
        return {};
    QRhiReadbackResult result;
    QRhiResourceUpdateBatch* batch = rhi->nextResourceUpdateBatch();
    batch->readBackTexture(QRhiReadbackDescription(gpu.offscreen.texture.get()), &result);
    buffer->resourceUpdate(batch);
    rhi->endOffscreenFrame();
    const QImage image(reinterpret_cast<const uchar*>(result.data.constData()), result.pixelSize.width(),
        result.pixelSize.height(), QImage::Format_RGBA8888_Premultiplied);
    const QImage upright = rhi->isYUpInFramebuffer() ? image.flipped(Qt::Vertical) : image.copy();
    return upright.convertToFormat(QImage::Format_ARGB32);
}

namespace {

void rehome_popups_inplace(QQuickItem* item)
{
    for (QObject* child : item->children()) {
        if (!child->inherits("QQuickPopup"))
            continue;
        const QVariant parent = child->property("parent");
        child->setProperty("parent", QVariant::fromValue<QQuickItem*>(nullptr));
        child->setProperty("parent", parent);
    }
    for (QQuickItem* child : item->childItems())
        rehome_popups_inplace(child);
}

}

void host_window_content_inplace(QQuickWindow* source, QQuickWindow* host)
{
    host->setColor(source->color());
    const QList<QQuickItem*> children = source->contentItem()->childItems();
    for (QQuickItem* child : children)
        child->setParentItem(host->contentItem());
    rehome_popups_inplace(host->contentItem());
    QWindowSystemInterface::handleFocusWindowChanged<QWindowSystemInterface::SynchronousDelivery>(host);
}
