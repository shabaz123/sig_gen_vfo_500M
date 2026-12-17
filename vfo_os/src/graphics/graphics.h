#pragma once

#include <cstdint>
#include <cstddef>

namespace vfo {

struct ClipRect {
    int x0 = 0;
    int y0 = 0;
    int x1 = 283; // inclusive
    int y1 = 75;  // inclusive
};

inline uint16_t blend_rgb565_2bpp(uint16_t fg, uint16_t bg, uint8_t alpha_0_to_3) {
    if (alpha_0_to_3 == 0) return bg;
    if (alpha_0_to_3 >= 3) return fg;

    uint32_t fr = (fg >> 11) & 0x1FU, fg_g = (fg >> 5) & 0x3FU, fb = fg & 0x1FU;
    uint32_t br = (bg >> 11) & 0x1FU, bg_g = (bg >> 5) & 0x3FU, bb = bg & 0x1FU;
    uint32_t inv = 3U - alpha_0_to_3;

    uint32_t r = (br * inv + fr * alpha_0_to_3 + 1U) / 3U;
    uint32_t g = (bg_g * inv + fg_g * alpha_0_to_3 + 1U) / 3U;
    uint32_t b = (bb * inv + fb * alpha_0_to_3 + 1U) / 3U;
    return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

class Graphics {
public:
    static constexpr int TFT_W = 284;
    static constexpr int TFT_H = 76;

    Graphics(uint16_t* buffer, int width = TFT_W, int height = TFT_H, int stride = 0);

    int width() const { return width_; }
    int height() const { return height_; }
    int stride() const { return stride_; }
    uint16_t* data() { return buffer_; }
    const uint16_t* data() const { return buffer_; }

    // Clipping rectangle (inclusive x0..x1, y0..y1)
    void set_clip(int x0, int y0, int x1, int y1);
    void reset_clip();
    ClipRect clip() const { return clip_; }

    void fill(uint16_t color);
    void pixel(int x, int y, uint16_t color);
    uint16_t get_pixel(int x, int y) const;

    void hline(int x, int y, int length, uint16_t color);
    void vline(int x, int y, int length, uint16_t color);
    void line(int x0, int y0, int x1, int y1, uint16_t color);

    // Width/height rectangle API
    void rect(int x, int y, int w, int h, uint16_t color);
    void fill_rect(int x, int y, int w, int h, uint16_t color);

    // Inclusive endpoint rectangle API matching Python mockups' fb.rect(x1, y1, x2, y2, fill=...)
    void rect_incl(int x0, int y0, int x1, int y1, uint16_t color, bool filled = false);

    void circle(int cx, int cy, int radius, uint16_t color);
    void fill_circle(int cx, int cy, int radius, uint16_t color);

    // Dims an inclusive rectangular region (default ~45% brightness, num=9/den=20) for modal backdrops
    void dim_rect(int x0, int y0, int x1, int y1, uint32_t num = 9, uint32_t den = 20);

private:
    uint16_t* buffer_;
    int       width_;
    int       height_;
    int       stride_;
    ClipRect  clip_;
};

} // namespace vfo
