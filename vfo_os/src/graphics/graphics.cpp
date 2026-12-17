#include "graphics/graphics.h"
#include <cstdlib>
#include <algorithm>

namespace vfo {

Graphics::Graphics(uint16_t* buffer, int width, int height, int stride)
    : buffer_(buffer),
      width_(width),
      height_(height),
      stride_(stride > 0 ? stride : width) {
    reset_clip();
}

void Graphics::set_clip(int x0, int y0, int x1, int y1) {
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    clip_.x0 = std::max(0, x0);
    clip_.y0 = std::max(0, y0);
    clip_.x1 = std::min(width_ - 1, x1);
    clip_.y1 = std::min(height_ - 1, y1);
}

void Graphics::reset_clip() {
    clip_ = { 0, 0, width_ - 1, height_ - 1 };
}

void Graphics::fill(uint16_t color) {
    if (!buffer_) return;
    int count = width_ * height_;
    for (int i = 0; i < count; ++i) buffer_[i] = color;
}

void Graphics::pixel(int x, int y, uint16_t color) {
    if (x >= clip_.x0 && x <= clip_.x1 && y >= clip_.y0 && y <= clip_.y1 && buffer_) {
        buffer_[y * stride_ + x] = color;
    }
}

uint16_t Graphics::get_pixel(int x, int y) const {
    if (x >= 0 && x < width_ && y >= 0 && y < height_ && buffer_) {
        return buffer_[y * stride_ + x];
    }
    return 0;
}

void Graphics::hline(int x, int y, int length, uint16_t color) {
    if (!buffer_ || length <= 0 || y < clip_.y0 || y > clip_.y1) return;
    int x1 = x + length - 1;
    int cx0 = std::max(x, clip_.x0);
    int cx1 = std::min(x1, clip_.x1);
    if (cx0 > cx1) return;

    uint16_t* row = &buffer_[y * stride_ + cx0];
    int n = cx1 - cx0 + 1;
    for (int i = 0; i < n; ++i) row[i] = color;
}

void Graphics::vline(int x, int y, int length, uint16_t color) {
    if (!buffer_ || length <= 0 || x < clip_.x0 || x > clip_.x1) return;
    int y1 = y + length - 1;
    int cy0 = std::max(y, clip_.y0);
    int cy1 = std::min(y1, clip_.y1);
    if (cy0 > cy1) return;

    uint16_t* ptr = &buffer_[cy0 * stride_ + x];
    int n = cy1 - cy0 + 1;
    for (int i = 0; i < n; ++i) {
        *ptr = color;
        ptr += stride_;
    }
}

void Graphics::line(int x0, int y0, int x1, int y1, uint16_t color) {
    if (x0 == x1) {
        if (y0 > y1) std::swap(y0, y1);
        vline(x0, y0, y1 - y0 + 1, color);
        return;
    }
    if (y0 == y1) {
        if (x0 > x1) std::swap(x0, x1);
        hline(x0, y0, x1 - x0 + 1, color);
        return;
    }

    int dx = std::abs(x1 - x0);
    int dy = std::abs(y1 - y0);
    int sx = (x0 < x1) ? 1 : -1;
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;

    while (true) {
        pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 <  dx) { err += dx; y0 += sy; }
    }
}

void Graphics::rect(int x, int y, int w, int h, uint16_t color) {
    if (w <= 0 || h <= 0) return;
    hline(x, y, w, color);
    hline(x, y + h - 1, w, color);
    vline(x, y, h, color);
    vline(x + w - 1, y, h, color);
}

void Graphics::fill_rect(int x, int y, int w, int h, uint16_t color) {
    if (w <= 0 || h <= 0) return;
    int y0 = std::max(y, clip_.y0);
    int y1 = std::min(y + h - 1, clip_.y1);
    for (int r = y0; r <= y1; ++r) {
        hline(x, r, w, color);
    }
}

void Graphics::rect_incl(int x0, int y0, int x1, int y1, uint16_t color, bool filled) {
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    int w = x1 - x0 + 1;
    int h = y1 - y0 + 1;
    if (filled) fill_rect(x0, y0, w, h, color);
    else        rect(x0, y0, w, h, color);
}

void Graphics::circle(int cx, int cy, int radius, uint16_t color) {
    int x = 0, y = radius, d = 3 - 2 * radius;
    while (x <= y) {
        pixel(cx + x, cy + y, color); pixel(cx - x, cy + y, color);
        pixel(cx + x, cy - y, color); pixel(cx - x, cy - y, color);
        pixel(cx + y, cy + x, color); pixel(cx - y, cy + x, color);
        pixel(cx + y, cy - x, color); pixel(cx - y, cy - x, color);
        if (d < 0) d += 4 * x + 6;
        else { d += 4 * (x - y) + 10; --y; }
        ++x;
    }
}

void Graphics::fill_circle(int cx, int cy, int radius, uint16_t color) {
    int x = 0, y = radius, d = 3 - 2 * radius;
    while (x <= y) {
        hline(cx - x, cy + y, 2 * x + 1, color);
        hline(cx - x, cy - y, 2 * x + 1, color);
        hline(cx - y, cy + x, 2 * y + 1, color);
        hline(cx - y, cy - x, 2 * y + 1, color);
        if (d < 0) d += 4 * x + 6;
        else { d += 4 * (x - y) + 10; --y; }
        ++x;
    }
}

void Graphics::dim_rect(int x0, int y0, int x1, int y1, uint32_t num, uint32_t den) {
    if (!buffer_ || den == 0) return;
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    x0 = std::max(x0, clip_.x0);
    y0 = std::max(y0, clip_.y0);
    x1 = std::min(x1, clip_.x1);
    y1 = std::min(y1, clip_.y1);

    for (int y = y0; y <= y1; ++y) {
        uint16_t* row = &buffer_[y * stride_];
        for (int x = x0; x <= x1; ++x) {
            uint16_t c = row[x];
            uint32_t r = (((c >> 11) & 0x1FU) * num) / den;
            uint32_t g = (((c >> 5)  & 0x3FU) * num) / den;
            uint32_t b = (( c        & 0x1FU) * num) / den;
            row[x] = static_cast<uint16_t>((r << 11) | (g << 5) | b);
        }
    }
}

} // namespace vfo
