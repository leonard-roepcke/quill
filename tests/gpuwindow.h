#pragma once

#include <QImage>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <memory>
#include <rhi/qrhi.h>

struct OffscreenTarget {
    std::unique_ptr<QRhiTexture> texture;
    std::unique_ptr<QRhiRenderBuffer> depth_stencil;
    std::unique_ptr<QRhiTextureRenderTarget> target;
    std::unique_ptr<QRhiRenderPassDescriptor> pass;
};

struct GpuWindow {
    QQuickRenderControl control;
    QQuickWindow window {&control};
    OffscreenTarget offscreen;
};

std::unique_ptr<GpuWindow> make_gpu_window(QSize size);
void render_gpu_frame_inplace(GpuWindow& gpu);
QImage grab_gpu_window(GpuWindow& gpu);
void host_window_content_inplace(QQuickWindow* source, QQuickWindow* host);
