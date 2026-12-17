#pragma once

#include <cstdint>
#include <cstddef>

class Graphics {
public:
    Graphics(uint16_t* buffer, int width, int height, int stride = 0);
    Graphics(uint16_t* buffer, size_t capacity_pixels);

    bool set_region(int width, int height);

    int width() const;
    int height() const;
    int stride() const;

    size_t capacity() const;
    size_t pixel_count() const;

    uint16_t* data();
    const uint16_t* data() const;

    void fill(uint16_t color);
    void pixel(int x, int y, uint16_t color);
    uint16_t get_pixel(int x, int y) const;

    void line(int x0, int y0, int x1, int y1, uint16_t color);
    void hline(int x, int y, int length, uint16_t color);
    void vline(int x, int y, int length, uint16_t color);

    void rect(int x, int y, int w, int h, uint16_t color);
    void fill_rect(int x, int y, int w, int h, uint16_t color);

    void circle(int x, int y, int radius, uint16_t color);
    void fill_circle(int x, int y, int radius, uint16_t color);

private:
    uint16_t* buffer_;
    int width_;
    int height_;
    int stride_;
    size_t capacity_pixels_;
};
