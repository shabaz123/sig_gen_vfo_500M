#ifndef FONT_2BPP_H
#define FONT_2BPP_H
#include <stdint.h>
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
#endif
