#include "ui/rf_ui.h"
#include "graphics/aa_font.h"
#include "graphics/fonts/smallwide_10.h"
#include "graphics/fonts/dejavu_sans_bold_12.h"
#include "graphics/fonts/inconsolata_bold_22.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

using namespace gfx;

namespace tft {

static constexpr int16_t MAIN_WIDTH = 256;
static constexpr const char* STATUS_TEXT = "POWER: HIGH";

RfUi::RfUi() {}

void RfUi::render_full(Graphics& gfx, const TuningState& state, const ColorScheme& scheme, float encoder_angle) {
    gfx.fill(scheme.background);
    render_status(gfx, state, scheme);
    render_frequency(gfx, state, scheme);
    render_knob(gfx, state, scheme, encoder_angle);
    render_ruler(gfx, state, scheme);
    render_softkeys(gfx, state, scheme);
}

void RfUi::render_status(Graphics& gfx, const TuningState& state, const ColorScheme& scheme) {
    // Status banner background: 0, 0, width 208, height 12
    int16_t sx = 0, sy = 0, sw = 208, sh = 12;
    gfx.fill_rect(sx, sy, sw, sh, scheme.banner_bg);

    // Centered status text in banner
    int16_t text_w = measure_string(smallwide_10, STATUS_TEXT);
    int16_t tx = sx + (sw - text_w) / 2;
    int16_t ty = sy + (sh + 10) / 2; // Baseline at y=11
    draw_string(gfx, smallwide_10, tx, ty, STATUS_TEXT, scheme.banner_text, scheme.banner_bg);

    // RF Power Indicator circle
    int16_t ind_x = sx + sw + 8; // 216
    int16_t ind_y = sy + sh / 2;  // 6
    uint16_t power_color = state.output_on ? scheme.power_status_on : scheme.power_status_off;
    gfx.fill_circle(ind_x, ind_y, 4, power_color);

    // RF Power Indicator text "ON" / "OFF"
    const char* pwr_text = state.output_on ? "ON" : "OFF";
    int16_t pwr_tx = ind_x + 8; // 224
    // Clear area behind indicator text
    gfx.fill_rect(pwr_tx, 0, 256 - pwr_tx, 14, scheme.background);
    draw_string(gfx, smallwide_10, pwr_tx, ty, pwr_text, scheme.secondary_text, scheme.background);
}

void RfUi::render_frequency(Graphics& gfx, const TuningState& state, const ColorScheme& scheme) {
    // Clear frequency region
    gfx.fill_rect(0, 14, MAIN_WIDTH, 23, scheme.background);

    char text[32];
    char units[8];
    TuningController::format_frequency(state.frequency_hz, text, sizeof(text), units, sizeof(units));

    int64_t step = state.fine_mode ? FINE_STEP_HZ : ZOOM_LEVELS[state.zoom_level].step_hz;
    int count = state.fine_mode ? 2 : 1;

    // Calculate highlighted digit indices (power of 10)
    int power = 0;
    int64_t s = step;
    while (s > 1 && (s % 10 == 0)) {
        s /= 10;
        power++;
    }

    // Count digit characters and find positions
    int digit_positions[16];
    int num_digits = 0;
    for (int i = 0; text[i] != '\0'; ++i) {
        if (text[i] >= '0' && text[i] <= '9') {
            if (num_digits < 16) {
                digit_positions[num_digits++] = i;
            }
        }
    }

    int highlight_mask = 0;
    if (s == 1 && power < num_digits) {
        int end_d = num_digits - power;
        int start_d = end_d - count;
        if (start_d < 0) start_d = 0;
        for (int d = start_d; d < end_d; ++d) {
            highlight_mask |= (1 << digit_positions[d]);
        }
    }

    int16_t x = 2;
    int16_t baseline = 36;

    for (int i = 0; text[i] != '\0'; ++i) {
        char c = text[i];
        int16_t width = 0;
        if (c == ' ') {
            width = 9;
        } else {
            const glyph_2bpp_t* g = find_glyph(inconsolata_bold_22, static_cast<uint8_t>(c));
            width = g ? g->advance : 18;
        }

        uint16_t fg = scheme.frequency;
        uint16_t bg = scheme.background;

        bool highlighted = (highlight_mask & (1 << i)) != 0;
        if (highlighted) {
            // Inverse colors
            fg = scheme.background;
            bg = scheme.frequency;
            gfx.fill_rect(x, baseline - 22, width, 23, bg);
        }

        if (c != ' ') {
            draw_char(gfx, inconsolata_bold_22, x, baseline, c, fg, bg);
        }
        x += width;
    }

    // Units "MHz"
    draw_string(gfx, dejavu_sans_bold_12, x + 9, baseline, units, scheme.frequency, scheme.background);
}

void RfUi::render_knob(Graphics& gfx, const TuningState& state, const ColorScheme& scheme, float encoder_angle) {
    int16_t kx = 256;
    int16_t kw = 284 - kx; // 28
    int16_t kh = 64;

    gfx.fill_rect(kx, 0, kw, kh, scheme.background);
    gfx.vline(kx, 0, kh, scheme.scale_highlight);

    int16_t cx = (kx + 1 + 284) / 2; // 270

    // Centered label "FREQ" at y=3
    int16_t flen = 4 * 6 - 1; // 23
    draw_5x7_string(gfx, cx - flen / 2, 3, "FREQ", scheme.secondary_text);

    // Knob circle
    int16_t cy = 22;
    int16_t radius = 6;
    gfx.fill_circle(cx, cy, radius, scheme.knob_bg);

    // Knob pointer line
    float rad = (encoder_angle - 90.0f) * (3.14159265f / 180.0f);
    int16_t px = cx + static_cast<int16_t>(roundf(radius * cosf(rad)));
    int16_t py = cy + static_cast<int16_t>(roundf(radius * sinf(rad)));
    gfx.line(cx, cy, px, py, scheme.knob_marker);

    // Centered label "STEP" at y=36
    draw_5x7_string(gfx, cx - flen / 2, 36, "STEP", scheme.secondary_text);

    // Step value at y=47
    const char* step_label = state.fine_mode ? "1" : ZOOM_LEVELS[state.zoom_level].short_label;
    int slen = static_cast<int>(strlen(step_label)) * 6 - 1;
    uint16_t step_color = state.fine_mode ? scheme.tuning_marker : scheme.secondary_text;
    draw_5x7_string(gfx, cx - slen / 2, 47, step_label, step_color);
}

void RfUi::render_ruler(Graphics& gfx, const TuningState& state, const ColorScheme& scheme) {
    int16_t ox = 8, oy = 38, ow = MAIN_WIDTH - 16, oh = 6;
    int16_t rx = 8, ry = 47, rw = MAIN_WIDTH - 16, rh = 13;

    // --- Overview Strip (ox, oy, ow, oh) ---
    gfx.fill_rect(ox, oy, ow, oh, scheme.scale_bg);

    int64_t left = state.view_center_hz - state.visible_span_hz / 2;
    int64_t right = left + state.visible_span_hz;
    int64_t total_span = VIEW_MAX - VIEW_MIN;

    if (state.zoom_level > 0) {
        int16_t xa = ox + static_cast<int16_t>((left - VIEW_MIN) * (ow - 1) / total_span);
        int16_t xb = ox + static_cast<int16_t>((right - VIEW_MIN) * (ow - 1) / total_span);
        if (xa < ox) xa = ox;
        if (xa > ox + ow - 1) xa = ox + ow - 1;
        if (xb < ox) xb = ox;
        if (xb > ox + ow - 1) xb = ox + ow - 1;
        int16_t box_w = (xb >= xa) ? (xb - xa + 1) : 1;
        gfx.rect(xa, oy - 1, xa + box_w - 1, oy + oh, scheme.scale_border);
    }

    // Overview miniature cursor
    int16_t ov_cursor = ox + static_cast<int16_t>((state.frequency_hz - VIEW_MIN) * (ow - 1) / total_span);
    if (ov_cursor < ox) ov_cursor = ox;
    if (ov_cursor > ox + ow - 1) ov_cursor = ox + ow - 1;
    gfx.vline(ov_cursor, oy, oh, scheme.tuning_marker);

    // --- Main Zoomed Ruler (rx, ry, rw, rh) ---
    gfx.fill_rect(rx, ry, rw, rh, scheme.scale_bg);

    // Band highlights
    for (size_t i = 0; i < NUM_BANDS; ++i) {
        int64_t a = (BANDS[i].min_hz > left) ? BANDS[i].min_hz : left;
        int64_t b = (BANDS[i].max_hz < right) ? BANDS[i].max_hz : right;
        if (a <= b) {
            int16_t xa = rx + static_cast<int16_t>((a - left) * (rw - 1) / state.visible_span_hz);
            int16_t xb = rx + static_cast<int16_t>((b - left) * (rw - 1) / state.visible_span_hz);
            gfx.fill_rect(xa, ry + 1, xb - xa + 1, rh - 2, scheme.scale_highlight);
        }
    }

    // Ruler outline
    gfx.rect(rx, ry, rx + rw - 1, ry + rh - 1, scheme.scale_border);

    // Edge labels in 5x7 font
    char left_buf[16];
    char right_buf[16];
    TuningController::format_edge(left, left_buf, sizeof(left_buf));
    TuningController::format_edge(right, right_buf, sizeof(right_buf));

    int16_t labels_y = ry + (rh - 7) / 2; // 50
    draw_5x7_string(gfx, rx + 3, labels_y, left_buf, scheme.scale_text);

    int16_t rlen = static_cast<int16_t>(strlen(right_buf)) * 6 - 1;
    draw_5x7_string(gfx, rx + rw - 3 - rlen, labels_y, right_buf, scheme.scale_text);

    // Memory markers
    int16_t marker_h = 9;
    int16_t marker_y = ry + (rh - marker_h) / 2; // 49
    for (size_t i = 0; i < NUM_MEMORY_FREQUENCIES; ++i) {
        int64_t m_freq = MEMORY_FREQUENCIES[i];
        if (m_freq >= left && m_freq <= right) {
            int16_t mx = rx + static_cast<int16_t>((m_freq - left) * (rw - 1) / state.visible_span_hz);
            gfx.vline(mx, marker_y, marker_h, scheme.memory_marker);
        }
    }

    // Ruler Tuning Cursor (takes priority)
    int16_t cursor = rx + static_cast<int16_t>((state.frequency_hz - left) * (rw - 1) / state.visible_span_hz);
    if (cursor < rx) cursor = rx;
    if (cursor > rx + rw - 1) cursor = rx + rw - 1;
    gfx.vline(cursor, ry, rh, scheme.tuning_marker);
}

void RfUi::render_softkeys(Graphics& gfx, const TuningState& state, const ColorScheme& scheme) {
    constexpr int16_t edges[] = { 0, 71, 142, 213, 284 };
    const char* labels[4] = {
        "MENU",
        "MEMORY",
        "FINE",
        state.output_on ? "TURN OFF" : "TURN ON"
    };

    for (int i = 0; i < 4; ++i) {
        int16_t a = edges[i];
        int16_t b = edges[i + 1];
        int16_t btn_x = a + 1;
        int16_t btn_w = (b - 2) - btn_x + 1;
        int16_t btn_y = 64;
        int16_t btn_h = 76 - 64; // 12

        gfx.fill_rect(btn_x, btn_y, btn_w, btn_h, scheme.button_bg);

        int16_t text_w = measure_string(smallwide_10, labels[i]);
        int16_t tx = a + (b - a - text_w) / 2;
        int16_t ty = btn_y + (btn_h + 10) / 2; // 64 + 11 = 75
        draw_string(gfx, smallwide_10, tx, ty, labels[i], scheme.button_text, scheme.button_bg);
    }
}

} // namespace tft
