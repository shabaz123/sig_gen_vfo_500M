#include "graphics.h"
#include <cstdlib>
#include <algorithm>

Graphics::Graphics(uint16_t* buffer, int width, int height, int stride)
    : buffer_(buffer),
      width_(width),
      height_(height),
      stride_(stride > 0 ? stride : width),
      capacity_pixels_(static_cast<size_t>(width) * static_cast<size_t>(height)) {
}

Graphics::Graphics(uint16_t* buffer, size_t capacity_pixels)
    : buffer_(buffer),
      width_(0),
      height_(0),
      stride_(0),
      capacity_pixels_(capacity_pixels) {
}

bool Graphics::set_region(int w, int h) {
    if (w <= 0 || h <= 0) return false;
    if (static_cast<size_t>(w) > capacity_pixels_ / static_cast<size_t>(h)) return false;

    width_ = w;
    height_ = h;
    stride_ = w;
    return true;
}

int Graphics::width() const { return width_; }
int Graphics::height() const { return height_; }
int Graphics::stride() const { return stride_; }
size_t Graphics::capacity() const { return capacity_pixels_; }
size_t Graphics::pixel_count() const { return static_cast<size_t>(width_) * static_cast<size_t>(height_); }

uint16_t* Graphics::data() { return buffer_; }
const uint16_t* Graphics::data() const { return buffer_; }

void Graphics::fill(uint16_t color) {
    if (!buffer_ || width_ <= 0 || height_ <= 0) return;
    size_t count = pixel_count();
    for (size_t i = 0; i < count; ++i) {
        buffer_[i] = color;
    }
}

void Graphics::pixel(int x, int y, uint16_t color) {
    if (x >= 0 && x < width_ && y >= 0 && y < height_ && buffer_) {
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
    if (y < 0 || y >= height_ || !buffer_) return;
    if (x < 0) {
        length += x;
        x = 0;
    }
    if (x + length > width_) {
        length = width_ - x;
    }
    if (length <= 0) return;

    uint16_t* row = &buffer_[y * stride_ + x];
    for (int i = 0; i < length; ++i) {
        row[i] = color;
    }
}

void Graphics::vline(int x, int y, int length, uint16_t color) {
    if (x < 0 || x >= width_ || !buffer_) return;
    if (y < 0) {
        length += y;
        y = 0;
    }
    if (y + length > height_) {
        length = height_ - y;
    }
    if (length <= 0) return;

    uint16_t* ptr = &buffer_[y * stride_ + x];
    for (int i = 0; i < length; ++i) {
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
    int sx = x0 < x1 ? 1 : -1;
    int sy = y0 < y1 ? 1 : -1;
    int err = dx - dy;

    while (true) {
        pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 > -dy) {
            err -= dy;
            x0 += sx;
        }
        if (e2 < dx) {
            err += dx;
            y0 += sy;
        }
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
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > width_) w = width_ - x;
    if (y + h > height_) h = height_ - y;
    if (w <= 0 || h <= 0) return;

    for (int r = 0; r < h; ++r) {
        hline(x, y + r, w, color);
    }
}

void Graphics::circle(int cx, int cy, int radius, uint16_t color) {
    int x = 0;
    int y = radius;
    int d = 3 - 2 * radius;

    while (x <= y) {
        pixel(cx + x, cy + y, color);
        pixel(cx - x, cy + y, color);
        pixel(cx + x, cy - y, color);
        pixel(cx - x, cy - y, color);
        pixel(cx + y, cy + x, color);
        pixel(cx - y, cy + x, color);
        pixel(cx + y, cy - x, color);
        pixel(cx - y, cy - x, color);
        if (d < 0) {
            d += 4 * x + 6;
        } else {
            d += 4 * (x - y) + 10;
            --y;
        }
        ++x;
    }
}

void Graphics::fill_circle(int cx, int cy, int radius, uint16_t color) {
    int x = 0;
    int y = radius;
    int d = 3 - 2 * radius;

    while (x <= y) {
        hline(cx - x, cy + y, 2 * x + 1, color);
        hline(cx - x, cy - y, 2 * x + 1, color);
        hline(cx - y, cy + x, 2 * y + 1, color);
        hline(cx - y, cy - x, 2 * y + 1, color);
        if (d < 0) {
            d += 4 * x + 6;
        } else {
            d += 4 * (x - y) + 10;
            --y;
        }
        ++x;
    }
}
