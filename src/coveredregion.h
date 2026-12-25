#pragma once

#include "penoverlay.h"

class QQuickItem;

OverlayRegion canvas_region(const QQuickItem* root, const QQuickItem* canvas, double pixel_ratio);
