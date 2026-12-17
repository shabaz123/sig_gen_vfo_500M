#pragma once

#include <cstdint>
#include <cstddef>
#include "hardware/spi.h"

class ST7789P3 {
public:
    enum class Rotation : uint8_t {
        DEG_0,
        DEG_90,  // Landscape (284x76) - Default for ER-TFT2.25-1
        DEG_180,
        DEG_270
    };

    struct Config {
        spi_inst_t* spi;
        int pin_sck;
        int pin_mosi;
        int pin_miso;
        int pin_cs;
        int pin_dc;
        int pin_reset;
        int pin_backlight;
        int pin_te;

        uint16_t width;
        uint16_t height;
        uint16_t x_offset;
        uint16_t y_offset;

        uint32_t baudrate;
        Rotation rotation;
        bool bgr;
        bool inverted;
    };

    explicit ST7789P3(const Config& config);

    bool init(uint8_t initial_brightness = 100);
    void hard_reset();
    void set_rotation(Rotation rotation);
    void set_brightness(uint8_t percent);

    uint16_t width() const { return width_; }
    uint16_t height() const { return height_; }

    void fill(uint16_t color);
    void fill_rect(int x, int y, int w, int h, uint16_t color);
    void blit(const uint16_t* pixels, int x, int y, int w, int h, int stride = 0);

    // Asynchronous full/contiguous DMA transfer
    bool blit_async(const uint16_t* pixels, int x, int y, int w, int h);
    bool busy() const;
    void wait();

    void write_command(uint8_t command, const uint8_t* data = nullptr, size_t length = 0);

private:
    struct OrientationConfig {
        uint16_t width;
        uint16_t height;
        uint16_t x_offset;
        uint16_t y_offset;
        uint8_t madctl;
    };

    static const OrientationConfig orientations_[4];

    void set_window(int x, int y, int w, int h);
    void begin_write();
    void end_write();
    void cs_low();
    void cs_high();
    void dc_command();
    void dc_data();

    Config config_;
    uint16_t width_;
    uint16_t height_;
    uint16_t x_offset_;
    uint16_t y_offset_;
    int dma_channel_ = -1;
    bool dma_active_ = false;
};
