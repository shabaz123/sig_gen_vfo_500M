#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "graphics/graphics.h"
#include "ui/color_schemes.h"
#include "radio/sweep_engine.h"

namespace ui {

class SpectrumUi {
public:
    SpectrumUi();

    void set_color_scheme(size_t index);
    size_t color_scheme_index() const { return scheme_idx_; }

    void set_show_softkeys(bool show) { show_softkeys_ = show; }
    bool show_softkeys() const { return show_softkeys_; }

    // Render full frame into the 284x76 graphics buffer
    void render(Graphics& gfx, const radio::SweepEngine& sweeper);

private:
    void render_grid(Graphics& gfx, int x, int y, int w, int h);
    void render_spectrum_trace(Graphics& gfx, int x, int y, int w, int h, const radio::SweepEngine& sweeper);
    void render_inner_annotations(Graphics& gfx, int x, int y, int w, int h, const radio::SweepEngine& sweeper);
    void render_softkeys(Graphics& gfx, int x, int y, int w, int h);

    size_t scheme_idx_ = 5; // Default to Cyberpunk (scheme 5)
    bool show_softkeys_ = false;

    // dBm display range: -120 dBm to -20 dBm
    int min_dbm_ = -120;
    int max_dbm_ = -20;
};

} // namespace ui
