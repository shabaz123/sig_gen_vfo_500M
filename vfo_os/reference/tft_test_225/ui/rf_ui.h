#pragma once

#include <stdint.h>
#include "graphics/graphics.h"
#include "ui/color_schemes.h"
#include "tuning_model/tuning_model.h"

namespace tft {

class RfUi {
public:
    RfUi();

    // Full screen rendering to gfx buffer
    void render_full(Graphics& gfx, const TuningState& state, const ColorScheme& scheme, float encoder_angle);

    // Partial region rendering
    void render_status(Graphics& gfx, const TuningState& state, const ColorScheme& scheme);
    void render_frequency(Graphics& gfx, const TuningState& state, const ColorScheme& scheme);
    void render_knob(Graphics& gfx, const TuningState& state, const ColorScheme& scheme, float encoder_angle);
    void render_ruler(Graphics& gfx, const TuningState& state, const ColorScheme& scheme);
    void render_softkeys(Graphics& gfx, const TuningState& state, const ColorScheme& scheme);

    // Bounding rectangles for partial region blitting
    struct Rect {
        int16_t x, y, w, h;
    };
    static constexpr Rect STATUS_RECT    = { 0, 0, 256, 14 };
    static constexpr Rect FREQ_RECT      = { 0, 14, 256, 24 };
    static constexpr Rect RULER_RECT     = { 0, 37, 256, 27 };
    static constexpr Rect KNOB_RECT      = { 256, 0, 28, 64 };
    static constexpr Rect SOFTKEYS_RECT  = { 0, 64, 284, 12 };
};

} // namespace tft
