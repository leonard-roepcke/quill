#pragma once

#include "penoverlay.h"
#include <optional>

class OnyxPenOverlay : public PenOverlay {
    Q_OBJECT
public:
    explicit OnyxPenOverlay(QObject* parent = nullptr);
    ~OnyxPenOverlay() override;

    bool available() const override;
    void set_region(const OverlayRegion& region) override;
    void set_style(const OverlayStyle& style) override;
    void set_mode(OverlayMode mode) override;
    void set_fast_refresh(bool fast) override;
    void refresh() override;
    void set_available_inplace(bool available);

private:
    bool m_available = false;
    std::optional<OverlayRegion> m_region;
    std::optional<OverlayStyle> m_style;
    OverlayMode m_mode = OverlayMode::Closed;
};
