#include "ui/spectrum_ui.h"
#include "graphics/aa_font.h"
#include <cstdio>
#include <algorithm>

namespace ui {

SpectrumUi::SpectrumUi()
    : scheme_idx_(5) // Cyberpunk default
    , show_softkeys_(false)
    , min_dbm_(-120)
    , max_dbm_(-20)
{
}

void SpectrumUi::set_color_scheme(size_t index) {
    if (index < tft::NUM_SCHEMES) {
        scheme_idx_ = index;
    }
}

void SpectrumUi::render(Graphics& gfx, const radio::SweepEngine& sweeper) {
    const tft::ColorScheme& scheme = tft::SCHEMES[scheme_idx_];

    int full_w = gfx.width();
    int full_h = gfx.height();

    int chart_y = 0;
    int chart_h = show_softkeys_ ? (full_h - 12) : full_h;
    int chart_w = full_w;

    // Clear entire frame with background color
    gfx.fill(scheme.background);

    // If sweeper is not initialized or had an error, display error message
    if (!sweeper.is_ready()) {
        gfx.rect(0, 0, chart_w, chart_h, scheme.tx);
        char err_buf[48];
        snprintf(err_buf, sizeof(err_buf), "CMT2300A Error: %s", sweeper.error_message());
        gfx::draw_5x7_string(gfx, 10, chart_h / 2 - 4, err_buf, scheme.tx);
        return;
    }

    // Render chart background grid
    render_grid(gfx, 0, chart_y, chart_w, chart_h);

    // Render spectrum trace
    render_spectrum_trace(gfx, 0, chart_y, chart_w, chart_h, sweeper);

    // Render inside annotations (frequencies, peak, FPS)
    render_inner_annotations(gfx, 0, chart_y, chart_w, chart_h, sweeper);

    // Render soft buttons if enabled
    if (show_softkeys_) {
        render_softkeys(gfx, 0, chart_h, chart_w, 12);
    }
}

void SpectrumUi::render_grid(Graphics& gfx, int x, int y, int w, int h) {
    const tft::ColorScheme& scheme = tft::SCHEMES[scheme_idx_];

    // Bounding rectangle
    gfx.rect(x, y, w, h, scheme.scale_border);

    // Horizontal grid lines: -40, -60, -80, -100 dBm
    const int dbm_levels[] = {-40, -60, -80, -100};
    for (int dbm : dbm_levels) {
        if (dbm > min_dbm_ && dbm < max_dbm_) {
            int gy = y + (max_dbm_ - dbm) * (h - 2) / (max_dbm_ - min_dbm_) + 1;
            // Draw dotted line
            for (int gx = x + 1; gx < x + w - 1; gx += 4) {
                gfx.pixel(gx, gy, scheme.scale_highlight);
            }
        }
    }

    // Vertical grid lines: 4 equal divisions
    for (int div = 1; div < 4; ++div) {
        int gx = x + div * (w - 1) / 4;
        for (int gy = y + 1; gy < y + h - 1; gy += 4) {
            gfx.pixel(gx, gy, scheme.scale_highlight);
        }
    }
}

void SpectrumUi::render_spectrum_trace(Graphics& gfx, int x, int y, int w, int h, const radio::SweepEngine& sweeper) {
    const tft::ColorScheme& scheme = tft::SCHEMES[scheme_idx_];
    uint16_t n = sweeper.point_count();
    const int8_t* rssi = sweeper.rssi_data();

    if (n < 2 || !rssi) return;

    auto dbm_to_y = [=](int8_t dbm) -> int {
        int clamped = std::clamp((int)dbm, min_dbm_, max_dbm_);
        return y + (max_dbm_ - clamped) * (h - 4) / (max_dbm_ - min_dbm_) + 2;
    };

    int prev_x = x;
    int prev_y = dbm_to_y(rssi[0]);

    for (uint16_t i = 1; i < n; ++i) {
        int cur_x = x + (int)i * (w - 1) / (int)(n - 1);
        int cur_y = dbm_to_y(rssi[i]);

        // Draw spectrum line
        gfx.line(prev_x, prev_y, cur_x, cur_y, scheme.frequency);

        prev_x = cur_x;
        prev_y = cur_y;
    }

    // Draw peak indicator marker
    int8_t peak_dbm = sweeper.peak_dbm();
    if (peak_dbm > min_dbm_) {
        double f_start = sweeper.config().start_freq_mhz;
        double f_stop = sweeper.config().stop_freq_mhz;
        double f_span = f_stop - f_start;
        if (f_span > 0.001) {
            int pk_x = x + (int)((sweeper.peak_freq_mhz() - f_start) / f_span * (w - 1));
            int pk_y = dbm_to_y(peak_dbm);
            pk_x = std::clamp(pk_x, x + 2, x + w - 3);
            pk_y = std::clamp(pk_y, y + 2, y + h - 3);

            // Small diamond marker for peak
            gfx.pixel(pk_x, pk_y - 2, scheme.accent);
            gfx.pixel(pk_x - 1, pk_y - 1, scheme.accent);
            gfx.pixel(pk_x + 1, pk_y - 1, scheme.accent);
            gfx.pixel(pk_x - 2, pk_y, scheme.accent);
            gfx.pixel(pk_x + 2, pk_y, scheme.accent);
            gfx.pixel(pk_x - 1, pk_y + 1, scheme.accent);
            gfx.pixel(pk_x + 1, pk_y + 1, scheme.accent);
            gfx.pixel(pk_x, pk_y + 2, scheme.accent);
        }
    }
}

void SpectrumUi::render_inner_annotations(Graphics& gfx, int x, int y, int w, int h, const radio::SweepEngine& sweeper) {
    const tft::ColorScheme& scheme = tft::SCHEMES[scheme_idx_];
    char buf[40];

    // Top-Left: Peak dBm and Peak Frequency
    if (sweeper.peak_dbm() > min_dbm_) {
        snprintf(buf, sizeof(buf), "Pk:%ddBm @ %.3fM", (int)sweeper.peak_dbm(), sweeper.peak_freq_mhz());
        gfx::draw_5x7_string(gfx, x + 4, y + 3, buf, scheme.accent);
    } else {
        snprintf(buf, sizeof(buf), "CF: %.3fM", sweeper.center_freq_mhz());
        gfx::draw_5x7_string(gfx, x + 4, y + 3, buf, scheme.scale_text);
    }

    // Top-Right: Frame rate and state
    int text_w = 0;
    if (!sweeper.is_running()) {
        snprintf(buf, sizeof(buf), "[PAUSED] %.1fF", sweeper.actual_fps());
        text_w = 15 * 6; // ~15 chars
        gfx::draw_5x7_string(gfx, x + w - text_w - 4, y + 3, buf, scheme.tx);
    } else {
        snprintf(buf, sizeof(buf), "%.1f FPS", sweeper.actual_fps());
        int len = 0;
        while (buf[len]) len++;
        text_w = len * 6;
        gfx::draw_5x7_string(gfx, x + w - text_w - 4, y + 3, buf, scheme.secondary_text);
    }

    // Top: RBW indicator just left of FPS
    char rbw_buf[16];
    if (sweeper.rbw_mode() == radio::RbwMode::AUTO) {
        snprintf(rbw_buf, sizeof(rbw_buf), "%luk", (unsigned long)(sweeper.active_rbw_hz() / 1000));
    } else {
        snprintf(rbw_buf, sizeof(rbw_buf), "%luk(M)", (unsigned long)(sweeper.active_rbw_hz() / 1000));
    }
    int rbw_len = 0;
    while (rbw_buf[rbw_len]) rbw_len++;
    int rbw_w = rbw_len * 6;
    int rbw_x = x + w - text_w - rbw_w - 10;
    if (rbw_x > x + 140) {
        gfx::draw_5x7_string(gfx, rbw_x, y + 3, rbw_buf, scheme.scale_text);
    }

    // Bottom-Left: Start frequency
    snprintf(buf, sizeof(buf), "%.3fM", sweeper.config().start_freq_mhz);
    gfx::draw_5x7_string(gfx, x + 4, y + h - 10, buf, scheme.scale_text);

    // Bottom-Center: Span
    snprintf(buf, sizeof(buf), "SP:%.2fM", sweeper.span_mhz());
    int sp_len = 0;
    while (buf[sp_len]) sp_len++;
    int sp_x = x + (w - sp_len * 6) / 2;
    gfx::draw_5x7_string(gfx, sp_x, y + h - 10, buf, scheme.scale_text);

    // Bottom-Right: Stop frequency
    snprintf(buf, sizeof(buf), "%.3fM", sweeper.config().stop_freq_mhz);
    int stop_len = 0;
    while (buf[stop_len]) stop_len++;
    int stop_x = x + w - stop_len * 6 - 4;
    gfx::draw_5x7_string(gfx, stop_x, y + h - 10, buf, scheme.scale_text);
}

void SpectrumUi::render_softkeys(Graphics& gfx, int x, int y, int w, int h) {
    const tft::ColorScheme& scheme = tft::SCHEMES[scheme_idx_];

    // Background bar
    gfx.fill_rect(x, y, w, h, scheme.button_bg);
    gfx.hline(x, y, w, scheme.scale_border);

    // 5 softkey buttons across width
    const char* labels[] = {"FREQ", "SPAN", "PTS", "PAL", "RUN"};
    int num_keys = 5;
    int key_w = w / num_keys;

    for (int i = 0; i < num_keys; ++i) {
        int btn_x = x + i * key_w;
        if (i > 0) {
            gfx.vline(btn_x, y, h, scheme.scale_border);
        }
        int text_len = 0;
        while (labels[i][text_len]) text_len++;
        int text_x = btn_x + (key_w - text_len * 6) / 2;
        int text_y = y + 3;
        gfx::draw_5x7_string(gfx, text_x, text_y, labels[i], scheme.button_text);
    }
}

} // namespace ui
