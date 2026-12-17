#pragma once

#include <cstdint>
#include <cstddef>
#include "graphics.h"

// 2bpp glyph and font structures matching generated font tables
typedef struct {
    uint32_t offset;
    uint32_t codepoint;
    uint16_t width, height, advance;
    int16_t x_offset, y_offset;
} glyph_2bpp_t;

typedef struct {
    const uint8_t *bitmap;
    const glyph_2bpp_t *glyphs;
    uint32_t glyph_count;
    uint16_t ascent, descent;
} font_2bpp_t;

namespace gfx {

// Glyph lookup
const glyph_2bpp_t* find_glyph(const font_2bpp_t& font, uint32_t codepoint);

// Measure string width in pixels
int measure_string(const font_2bpp_t& font, const char* text);

// Measure single char width in pixels
int measure_char(const font_2bpp_t& font, char c);

// Draw antialiased string with baseline positioning
// If transparent is true, blends over existing pixels in gfx;
// otherwise uses precalculated 4-color palette for speed.
int draw_string(Graphics& gfx, const font_2bpp_t& font, int x, int baseline,
                const char* text, uint16_t fg, uint16_t bg, bool transparent = false);

// Draw single antialiased char
int draw_char(Graphics& gfx, const font_2bpp_t& font, int x, int baseline,
              char c, uint16_t fg, uint16_t bg, bool transparent = false);

// 5x7 fixed bitmap font (used for scale labels and compact text)
int draw_5x7_char(Graphics& gfx, int x, int y, char c, uint16_t color);
int draw_5x7_string(Graphics& gfx, int x, int y, const char* text, uint16_t color);

} // namespace gfx
