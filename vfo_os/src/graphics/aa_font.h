#pragma once

#include <cstdint>
#include "graphics/graphics.h"
#include "graphics/fonts/all_fonts.h"

namespace vfo {

const glyph_2bpp_t* find_glyph(const font_2bpp_t& font, uint32_t codepoint);
int measure_char(const font_2bpp_t& font, char c);
int measure_string(const font_2bpp_t& font, const char* text, int tracking = 0);

int draw_char(Graphics& gfx, const font_2bpp_t& font, int x, int baseline,
              char c, uint16_t fg, uint16_t bg, bool transparent = false);

int draw_string(Graphics& gfx, const font_2bpp_t& font, int x, int baseline,
                const char* text, uint16_t fg, uint16_t bg, bool transparent = false, int tracking = 0);

void draw_string_center(Graphics& gfx, const font_2bpp_t& font, int x0, int x1, int baseline,
                        const char* text, uint16_t fg, uint16_t bg, bool transparent = false);

void draw_string_right(Graphics& gfx, const font_2bpp_t& font, int x_right, int baseline,
                       const char* text, uint16_t fg, uint16_t bg, bool transparent = false);

// Vertically compressed glyph rendering (used for top/bottom curved drum neighbor chars in Text Entry)
void draw_char_drum_neighbor(Graphics& gfx, const font_2bpp_t& font, int cell_x, int top_y,
                             int box_h, char c, uint16_t fg, uint16_t bg);

// Crisp 5x7 pixel font for ruler edge labels, sidebar tags, and spectrum overlays
int measure_5x7(const char* text);
int draw_5x7_char(Graphics& gfx, int x, int y, char c, uint16_t color);
int draw_5x7_string(Graphics& gfx, int x, int y, const char* text, uint16_t color);
void draw_5x7_center(Graphics& gfx, int cx, int y, const char* text, uint16_t color);

} // namespace vfo
