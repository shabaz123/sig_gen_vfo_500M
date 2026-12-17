#pragma once

#include <cstdint>
#include <cstddef>

namespace gfx {

constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return static_cast<uint16_t>(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

constexpr uint8_t r8(uint16_t color) {
    return static_cast<uint8_t>(((color >> 11) & 0x1F) * 255 / 31);
}

constexpr uint8_t g8(uint16_t color) {
    return static_cast<uint8_t>(((color >> 5) & 0x3F) * 255 / 63);
}

constexpr uint8_t b8(uint16_t color) {
    return static_cast<uint8_t>((color & 0x1F) * 255 / 31);
}

// 2bpp alpha blend: alpha is 0..3 (0: 100% bg, 1: 33% fg + 67% bg, 2: 67% fg + 33% bg, 3: 100% fg)
constexpr uint16_t blend_2bpp(uint16_t fg, uint16_t bg, uint8_t alpha) {
    if (alpha == 0) return bg;
    if (alpha >= 3) return fg;

    // Unpack 565
    uint32_t fg_r = (fg >> 11) & 0x1F;
    uint32_t fg_g = (fg >> 5) & 0x3F;
    uint32_t fg_b = fg & 0x1F;

    uint32_t bg_r = (bg >> 11) & 0x1F;
    uint32_t bg_g = (bg >> 5) & 0x3F;
    uint32_t bg_b = bg & 0x1F;

    uint32_t r = (bg_r * (3 - alpha) + fg_r * alpha + 1) / 3;
    uint32_t g = (bg_g * (3 - alpha) + fg_g * alpha + 1) / 3;
    uint32_t b = (bg_b * (3 - alpha) + fg_b * alpha + 1) / 3;

    return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

namespace colors {
    constexpr uint16_t BLACK   = 0x0000;
    constexpr uint16_t WHITE   = 0xFFFF;
    constexpr uint16_t RED     = 0xF800;
    constexpr uint16_t GREEN   = 0x07E0;
    constexpr uint16_t BLUE    = 0x001F;
    constexpr uint16_t YELLOW  = 0xFFE0;
    constexpr uint16_t CYAN    = 0x07FF;
    constexpr uint16_t MAGENTA = 0xF81F;
    constexpr uint16_t GRAY    = 0x7BEF;
} // namespace colors

} // namespace gfx
