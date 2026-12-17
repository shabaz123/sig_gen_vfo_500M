#pragma once

#include <cstdint>
#include "graphics/graphics.h"
#include "graphics/aa_font.h"
#include "ui/color_schemes.h"
#include "model/tuning_model.h"

namespace vfo {

namespace ui {

// Formats Hz as "225.123 010" (always 3-digit MHz or 1..3-digit MHz + ".XXX XXX")
void format_freq_spaced(int64_t hz, char* out_buf, int buf_size, bool pad_mhz_3 = false);

// Formats ruler edge frequency e.g. "0.000M", "120.000M", "510.000M"
void format_ruler_edge(int64_t hz, char* out_buf, int buf_size);

// Standard top banner (x = 0..254, y = 0..12) with left title and optional right status
void draw_top_banner(Graphics& gfx, const ColorScheme& sc, const char* left_title,
                     const char* right_status = nullptr, uint16_t right_color = 0);

// Right encoder sidebar (divider at x = 256, y = 0..63; knob at (270, 22) rotated by knob_angle_step)
void draw_encoder_sidebar(Graphics& gfx, const ColorScheme& sc, int knob_phase,
                          const char* top_tag, const char* bot_line1 = nullptr,
                          const char* bot_line2 = nullptr, bool show_tx_badge = false);

// Standard 4-button softkey bar (y = 64..75) with customizable x edges
void draw_softkey_bar(Graphics& gfx, const ColorScheme& sc,
                      const char* const labels[4], const bool highlighted[4],
                      const int edges[5] = nullptr);

// Blends fg toward bg with weight in [0..255] (255 = pure fg, 0 = pure bg)
uint16_t blend_rgb565_weight(uint16_t fg, uint16_t bg, uint8_t weight);

// Focus-only field box helper: draws border ONLY when focused, fills field_edit_bg ONLY when editing.
// Returns the effective background color inside the field (field_edit_bg or sc.background).
uint16_t draw_focus_box(Graphics& gfx, const ColorScheme& sc,
                        int x0, int y0, int x1, int y1,
                        bool is_focused, bool is_editing);

// Standard field foreground color across all edit/review screens
uint16_t focus_field_color(const ColorScheme& sc, bool is_focused, bool any_editing);

// Shared step-digit locator: finds character index range [hi_start..hi_end] for decimal place
// power_of_10 from the right (0 = units digit, 1 = tens, ...) spanning span_digits digits.
void find_step_digit_span(const char* str, int power_of_10, int span_digits,
                          int& hi_start, int& hi_end);

// Renders AA text with an inverse digit cursor box over character indices [hi_start..hi_end]
void draw_aa_with_cursor(Graphics& gfx, const font_2bpp_t& font, int x, int baseline,
                         const char* text, uint16_t fg, uint16_t bg,
                         int hi_start, int hi_end, uint16_t cur_fg, uint16_t cur_bg,
                         int box_top, int box_bot);

// Overlapping circles icon for Split mode (independent vs linked)
void draw_split_circles(Graphics& gfx, int x, int y, SplitMode mode, uint16_t color, uint16_t bg = 0);

// Right-pointing arrow icon `->` (11x9) used in Dual-Wheel screens and SW2 `[ ] -> [X]` toggle
void draw_arrow_right(Graphics& gfx, int x, int y, uint16_t color);
void draw_arrow_left(Graphics& gfx, int x, int y, uint16_t color);

// Draws the `[ ] -> [X]` dual-pane focus toggle icon inside softkey button 2 (edges[1]..edges[2])
void draw_dual_focus_softkey_icon(Graphics& gfx, const ColorScheme& sc, int btn_x0, int btn_x1, int active_pane_0_or_1);

// Clipped 3-row vertical drum wheel used in Group Delete, Color Schemes, IF Manager, and Memory Group popup
void draw_3row_wheel(Graphics& gfx, const ColorScheme& sc,
                     int x0, int y0, int x1, int y1, bool focused,
                     const char* prev_item, const char* curr_item, const char* next_item,
                     bool right_align = false);

// Dimmed backdrop + centered 2-line confirmation/error modal box
void draw_modal_popup(Graphics& gfx, const ColorScheme& sc,
                      int x0, int y0, int x1, int y1,
                      const char* line1, const char* line2 = nullptr,
                      bool is_error = false);

} // namespace ui
} // namespace vfo
