#include "ui/ui_widgets.h"
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <cmath>
#include <cstring>
#include <algorithm>

namespace vfo {
namespace ui {

void format_freq_spaced(int64_t hz, char* out_buf, int buf_size, bool pad_mhz_3) {
    bool neg = (hz < 0);
    int64_t a = std::llabs(hz);
    int64_t mhz = a / 1000000LL;
    int64_t khz = (a / 1000LL) % 1000LL;
    int64_t sub = a % 1000LL;
    if (pad_mhz_3) {
        std::snprintf(out_buf, static_cast<size_t>(buf_size), "%s%03lld.%03lld %03lld",
                      neg ? "-" : "",
                      static_cast<long long>(mhz),
                      static_cast<long long>(khz),
                      static_cast<long long>(sub));
    } else {
        std::snprintf(out_buf, static_cast<size_t>(buf_size), "%s%lld.%03lld %03lld",
                      neg ? "-" : "",
                      static_cast<long long>(mhz),
                      static_cast<long long>(khz),
                      static_cast<long long>(sub));
    }
}

void format_ruler_edge(int64_t hz, char* out_buf, int buf_size) {
    if (hz < 0) hz = 0;
    int64_t mhz = hz / 1000000LL;
    int64_t khz = (hz / 1000LL) % 1000LL;
    std::snprintf(out_buf, static_cast<size_t>(buf_size), "%lld.%03lldM",
                  static_cast<long long>(mhz), static_cast<long long>(khz));
}

void draw_top_banner(Graphics& gfx, const ColorScheme& sc, const char* left_title,
                     const char* right_status, uint16_t right_color) {
    gfx.rect_incl(0, 0, 254, 13, sc.banner_bg, true);
    if (left_title && *left_title) {
        draw_string(gfx, smallwide_10, 4, 11, left_title, sc.banner_text, sc.banner_bg);
    }
    if (right_status && *right_status) {
        uint16_t rc = (right_color != 0) ? right_color : sc.secondary_text;
        draw_string_right(gfx, smallwide_10, 251, 11, right_status, rc, sc.banner_bg);
    }
}

void draw_encoder_sidebar(Graphics& gfx, const ColorScheme& sc, int knob_phase,
                          const char* top_tag, const char* bot_line1,
                          const char* bot_line2, bool show_tx_badge) {
    gfx.vline(256, 0, 64, sc.scale_border);
    int cx = 270;

    if (top_tag && *top_tag) {
        draw_5x7_center(gfx, cx, 3, top_tag, sc.secondary_text);
    }

    // Encoder knob graphic at (270, 22) radius 6 with rotating indicator line
    int ky = 22;
    gfx.fill_circle(cx, ky, 6, sc.knob_bg);
    gfx.circle(cx, ky, 6, sc.scale_border);

    // 8 discrete pointer angles around the circle
    static const int8_t DX[8] = {  0,  4,  5,  4,  0, -4, -5, -4 };
    static const int8_t DY[8] = { -5, -4,  0,  4,  5,  4,  0, -4 };
    int idx = ((knob_phase % 8) + 8) % 8;
    gfx.line(cx, ky, cx + DX[idx], ky + DY[idx], sc.knob_marker);

    if (bot_line1 && *bot_line1) {
        draw_5x7_center(gfx, cx, 36, bot_line1, sc.secondary_text);
    }
    if (bot_line2 && *bot_line2) {
        draw_5x7_center(gfx, cx, 46, bot_line2, sc.secondary_text);
    }
    (void)show_tx_badge;
}

void draw_softkey_bar(Graphics& gfx, const ColorScheme& sc,
                      const char* const labels[4], const bool highlighted[4],
                      const int custom_edges[5]) {
    static const int DEFAULT_EDGES[5] = { 0, 71, 142, 213, 284 };
    const int* edges = custom_edges ? custom_edges : DEFAULT_EDGES;

    gfx.rect_incl(0, 63, 283, 75, sc.background, true);

    for (int i = 0; i < 4; ++i) {
        int a = edges[i] + 1;
        int b = edges[i + 1] - 2;
        bool hi = highlighted && highlighted[i];
        uint16_t bg = hi ? sc.button_indicator_bg   : sc.button_bg;
        uint16_t fg = hi ? sc.button_indicator_text : sc.button_text;

        gfx.rect_incl(a, 63, b, 75, bg, true);

        const char* txt = labels ? labels[i] : nullptr;
        if (txt && *txt) {
            // Clip inside button bounds and truncate if wider than button
            gfx.set_clip(a + 1, 63, b - 1, 75);
            int max_w = (b - a) - 2;
            if (measure_string(barlow_semicondensed_medium_15, txt) <= max_w) {
                draw_string_center(gfx, barlow_semicondensed_medium_15, a, b, 75, txt, fg, bg);
            } else {
                char trunc[16]{};
                std::strncpy(trunc, txt, 13);
                int len = static_cast<int>(std::strlen(trunc));
                while (len > 1) {
                    trunc[len - 1] = '.';
                    trunc[len]     = '.';
                    trunc[len + 1] = '\0';
                    if (measure_string(barlow_semicondensed_medium_15, trunc) <= max_w) break;
                    --len;
                }
                draw_string_center(gfx, barlow_semicondensed_medium_15, a, b, 75, trunc, fg, bg);
            }
            gfx.reset_clip();
        }
    }
}

uint16_t blend_rgb565_weight(uint16_t fg, uint16_t bg, uint8_t weight) {
    if (weight == 0) return bg;
    if (weight == 255) return fg;
    uint32_t fr = (fg >> 11) & 0x1FU, fg_g = (fg >> 5) & 0x3FU, fb = fg & 0x1FU;
    uint32_t br = (bg >> 11) & 0x1FU, bg_g = (bg >> 5) & 0x3FU, bb = bg & 0x1FU;
    uint32_t w = weight;
    uint32_t inv = 255U - w;
    uint32_t r = (br * inv + fr * w + 127U) / 255U;
    uint32_t g = (bg_g * inv + fg_g * w + 127U) / 255U;
    uint32_t b = (bb * inv + fb * w + 127U) / 255U;
    return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

uint16_t draw_focus_box(Graphics& gfx, const ColorScheme& sc,
                        int x0, int y0, int x1, int y1,
                        bool is_focused, bool is_editing) {
    if (!is_focused) return sc.background;
    if (is_editing) {
        gfx.rect_incl(x0, y0, x1, y1, sc.field_edit_bg, true);
    }
    gfx.rect_incl(x0, y0, x1, y1, sc.field_focus_border, false);
    return is_editing ? sc.field_edit_bg : sc.background;
}

uint16_t focus_field_color(const ColorScheme& sc, bool is_focused, bool any_editing) {
    if (is_focused)  return sc.field_focused;
    if (any_editing) return sc.field_dimmed;
    return sc.field_idle;
}

void find_step_digit_span(const char* str, int power_of_10, int span_digits,
                          int& hi_start, int& hi_end) {
    hi_start = -1;
    hi_end   = -1;
    if (!str || power_of_10 < 0 || span_digits <= 0) return;

    int len = static_cast<int>(std::strlen(str));
    int digit_seen = 0;
    for (int i = len - 1; i >= 0; --i) {
        if (!std::isdigit(static_cast<unsigned char>(str[i]))) continue;
        if (digit_seen == power_of_10) {
            hi_end   = i;
            hi_start = i;
            int rem = span_digits - 1;
            for (int j = i - 1; j >= 0 && rem > 0; --j) {
                if (std::isdigit(static_cast<unsigned char>(str[j]))) {
                    hi_start = j;
                    --rem;
                }
            }
            return;
        }
        ++digit_seen;
    }
}

void draw_aa_with_cursor(Graphics& gfx, const font_2bpp_t& font, int x, int baseline,
                         const char* text, uint16_t fg, uint16_t bg,
                         int hi_start, int hi_end, uint16_t cur_fg, uint16_t cur_bg,
                         int box_top, int box_bot) {
    if (!text) return;
    int cur_x = x;
    for (int i = 0; text[i] != '\0'; ++i) {
        int adv = measure_char(font, text[i]);
        bool inv = (hi_start >= 0 && i >= hi_start && i <= hi_end);
        if (inv) {
            gfx.rect_incl(cur_x, box_top, cur_x + adv - 1, box_bot, cur_bg, true);
            draw_char(gfx, font, cur_x, baseline, text[i], cur_fg, cur_bg);
        } else {
            draw_char(gfx, font, cur_x, baseline, text[i], fg, bg);
        }
        cur_x += adv;
    }
}

void draw_split_circles(Graphics& gfx, int x, int y, SplitMode mode, uint16_t color, uint16_t bg) {
    if (mode == SplitMode::OFF) return;
    int sep = (mode == SplitMode::LINKED) ? 7 : 12;
    int w = 11 + sep;
    // 4x4 supersampled 2-ring outline matching freq_view_mem_view_mockup.py split_icon
    constexpr float cx1 = 5.0f, cy1 = 5.0f, r_out = 4.6f, r_in = 2.6f;
    float cx2 = 5.0f + static_cast<float>(sep);
    for (int py = 0; py < 11; ++py) {
        for (int px = 0; px < w; ++px) {
            int hits = 0;
            for (int sy = 0; sy < 4; ++sy) {
                float fy = static_cast<float>(py) + (sy + 0.5f) * 0.25f;
                for (int sx = 0; sx < 4; ++sx) {
                    float fx = static_cast<float>(px) + (sx + 0.5f) * 0.25f;
                    float d1 = std::hypot(fx - cx1, fy - cy1);
                    float d2 = std::hypot(fx - cx2, fy - cy1);
                    if ((d1 >= r_in && d1 <= r_out) || (d2 >= r_in && d2 <= r_out)) {
                        ++hits;
                    }
                }
            }
            uint8_t cov = static_cast<uint8_t>((hits * 3 + 8) / 16);
            if (cov > 0) {
                uint16_t dst = (bg != 0) ? bg : gfx.get_pixel(x + px, y + py);
                gfx.pixel(x + px, y + py, blend_rgb565_2bpp(color, dst, cov));
            }
        }
    }
}

namespace {
// 13x11 2bpp AA right-arrow coverage map (4x4 supersampled, matching group_del_screen.py)
static const uint8_t ARROW_R_13X11[11][13] = {
    {0,0,0,0,0,0,0,1,1,0,0,0,0},
    {0,0,0,0,0,0,0,3,3,1,0,0,0},
    {0,0,0,0,0,0,0,0,3,3,1,0,0},
    {0,0,0,0,0,0,0,0,0,3,3,1,0},
    {1,1,1,1,1,1,1,1,1,1,3,3,1},
    {3,3,3,3,3,3,3,3,3,3,3,3,3},
    {1,1,1,1,1,1,1,1,1,1,3,3,1},
    {0,0,0,0,0,0,0,0,0,3,3,1,0},
    {0,0,0,0,0,0,0,0,3,3,1,0,0},
    {0,0,0,0,0,0,0,3,3,1,0,0,0},
    {0,0,0,0,0,0,0,1,1,0,0,0,0},
};
} // namespace

void draw_arrow_right(Graphics& gfx, int x, int y, uint16_t color) {
    for (int py = 0; py < 11; ++py) {
        for (int px = 0; px < 13; ++px) {
            uint8_t cov = ARROW_R_13X11[py][px];
            if (cov > 0) {
                gfx.pixel(x + px, y + py, blend_rgb565_2bpp(color, gfx.get_pixel(x + px, y + py), cov));
            }
        }
    }
}

void draw_arrow_left(Graphics& gfx, int x, int y, uint16_t color) {
    for (int py = 0; py < 11; ++py) {
        for (int px = 0; px < 13; ++px) {
            uint8_t cov = ARROW_R_13X11[py][12 - px];
            if (cov > 0) {
                gfx.pixel(x + px, y + py, blend_rgb565_2bpp(color, gfx.get_pixel(x + px, y + py), cov));
            }
        }
    }
}

void draw_dual_focus_softkey_icon(Graphics& gfx, const ColorScheme& sc, int btn_x0, int btn_x1, int active_pane_0_or_1) {
    int cx = (btn_x0 + btn_x1) / 2;
    // Left box, center right-arrow, right box (matching color-scheme-mockup.png & group_del_screen.py)
    int lx0 = cx - 22, lx1 = cx - 12;
    int rx0 = cx + 12, rx1 = cx + 22;
    gfx.rect_incl(lx0, 67, lx1, 73, sc.button_text, active_pane_0_or_1 == 0);
    draw_arrow_right(gfx, cx - 6, 65, sc.button_text);
    gfx.rect_incl(rx0, 67, rx1, 73, sc.button_text, active_pane_0_or_1 == 1);
}

void draw_3row_wheel(Graphics& gfx, const ColorScheme& sc,
                     int x0, int y0, int x1, int y1, bool focused,
                     const char* prev_item, const char* curr_item, const char* next_item,
                     bool right_align) {
    uint16_t bg     = focused ? sc.field_edit_bg : sc.scale_bg;
    uint16_t border = focused ? sc.field_focus_border : sc.scale_border;
    gfx.rect_incl(x0, y0, x1, y1, bg, true);
    gfx.rect_incl(x0, y0, x1, y1, border, false);

    // Visual uppercase cap centering for inconsolata_70_bold_22 (cap ink spans 19 px above baseline).
    // Symmetric clipping keeps equal pixel rows of prev_item (bottom half) and next_item (top half).
    constexpr int CAP_H = 19;
    constexpr int GAP   = 2;
    int iy0 = y0 + 1;
    int iy1 = y1 - 1;
    int ih  = iy1 - iy0 + 1;

    int top_curr  = iy0 + (ih - CAP_H) / 2;
    int bot_curr  = top_curr + CAP_H - 1;
    int curr_base = top_curr + CAP_H;

    int avail_top = (top_curr - GAP - 1) - iy0 + 1;
    int avail_bot = iy1 - (bot_curr + GAP + 1) + 1;
    int vis_rows  = std::max(0, std::min({9, avail_top, avail_bot}));

    // Off-axis safe neighbor color: blend field_idle toward wheel's own background so
    // chopped half-text never looks darker/stronger than center text under off-axis viewing.
    uint16_t neighbor_fg = blend_rgb565_weight(sc.field_idle, bg, 96);
    uint16_t curr_fg     = focused ? sc.field_focused : sc.field_idle;

    if (prev_item && *prev_item && vis_rows > 0) {
        int prev_bot  = top_curr - GAP - 1;
        int prev_top  = prev_bot - vis_rows + 1;
        int prev_base = prev_bot + 1;
        gfx.set_clip(x0 + 2, prev_top, x1 - 2, prev_bot);
        if (right_align) draw_string_right(gfx, inconsolata_70_bold_22, x1 - 5, prev_base, prev_item, neighbor_fg, bg, true);
        else             draw_string_center(gfx, inconsolata_70_bold_22, x0 + 2, x1 - 2, prev_base, prev_item, neighbor_fg, bg, true);
        gfx.reset_clip();
    }

    if (curr_item && *curr_item) {
        gfx.set_clip(x0 + 2, iy0, x1 - 2, iy1);
        if (right_align) draw_string_right(gfx, inconsolata_70_bold_22, x1 - 5, curr_base, curr_item, curr_fg, bg, true);
        else             draw_string_center(gfx, inconsolata_70_bold_22, x0 + 2, x1 - 2, curr_base, curr_item, curr_fg, bg, true);
        gfx.reset_clip();
    }

    if (next_item && *next_item && vis_rows > 0) {
        int next_top  = bot_curr + GAP + 1;
        int next_bot  = next_top + vis_rows - 1;
        int next_base = next_top + CAP_H;
        gfx.set_clip(x0 + 2, next_top, x1 - 2, next_bot);
        if (right_align) draw_string_right(gfx, inconsolata_70_bold_22, x1 - 5, next_base, next_item, neighbor_fg, bg, true);
        else             draw_string_center(gfx, inconsolata_70_bold_22, x0 + 2, x1 - 2, next_base, next_item, neighbor_fg, bg, true);
        gfx.reset_clip();
    }
}

void draw_modal_popup(Graphics& gfx, const ColorScheme& sc,
                      int x0, int y0, int x1, int y1,
                      const char* line1, const char* line2,
                      bool is_error) {
    gfx.dim_rect(0, 0, 283, 63, 9, 20);
    uint16_t border = is_error ? sc.tx : sc.field_focus_border;
    gfx.rect_incl(x0, y0, x1, y1, sc.field_edit_bg, true);
    gfx.rect_incl(x0, y0, x1, y1, border, false);

    uint16_t fg1 = is_error ? sc.tx : sc.field_focused;
    if (line2 && *line2) {
        int mid = (y0 + y1) / 2;
        draw_string_center(gfx, barlow_semicondensed_medium_15, x0 + 2, x1 - 2, mid - 2,
                           line1 ? line1 : "", fg1, sc.field_edit_bg);
        draw_string_center(gfx, barlow_semicondensed_medium_15, x0 + 2, x1 - 2, mid + 15,
                           line2, sc.secondary_text, sc.field_edit_bg);
    } else if (line1 && *line1) {
        draw_string_center(gfx, barlow_semicondensed_medium_15, x0 + 2, x1 - 2, (y0 + y1) / 2 + 5,
                           line1, fg1, sc.field_edit_bg);
    }
}

} // namespace ui
} // namespace vfo
