#pragma once

#include <cstdint>
#include <cstddef>
#include "hardware/spi.h"

class ST7789P3 {
public:
    enum class Rotation : uint8_t {
        DEG_0,   // Portrait (76x284)
        DEG_90,  // Landscape (284x76) - Default for ER-TFT2.25-1
        DEG_180, // Portrait reversed (76x284)
        DEG_270  // Landscape reversed (284x76)
    };

    enum class FillMode : uint8_t {
        STANDARD,
        COMPRESSED,
        AUTO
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

    // Initialisation
    bool init();
    void deinit();
    void hard_reset();
    void soft_reset();

    // Configuration
    void set_rotation(Rotation rotation);
    void set_inversion(bool enabled);
    uint32_t set_baudrate(uint32_t baudrate);
    void set_brightness(uint8_t percent);

    // Display dimensions
    uint16_t width() const;
    uint16_t height() const;

    // Basic drawing operations
    void fill(uint16_t color);
    void fill_rect(int x, int y, int w, int h, uint16_t color);
    void pixel(int x, int y, uint16_t color);
    void hline(int x, int y, int length, uint16_t color);
    void vline(int x, int y, int length, uint16_t color);
    void rect(int x, int y, int w, int h, uint16_t color);

    // Rectangular framebuffer transfer. stride = 0 means tightly packed rows (stride == w).
    void blit(const uint16_t* pixels, int x, int y, int w, int h, int stride = 0);

    // Low-level streaming
    void set_window(int x, int y, int w, int h);
    void begin_write();
    void write_pixels(const uint16_t* pixels, size_t count);
    void write_color(uint16_t color, size_t count);
    void end_write();

    // Asynchronous DMA transfer
    bool blit_async(const uint16_t* pixels, int x, int y, int w, int h);
    bool busy() const;
    void wait();

    // P3-specific acceleration
    void set_fill_mode(FillMode mode);
    void fill_gram(uint16_t color);
    void begin_compressed_write(int x, int y, int w, int h);
    void write_run(uint16_t color, size_t count);
    void end_compressed_write();

    // Display control
    void display_on();
    void display_off();
    void sleep_in();
    void sleep_out();

    // Hardware scrolling
    void set_scroll_area(uint16_t top, uint16_t scroll, uint16_t bottom);
    void set_scroll_position(uint16_t position);
    void reset_scroll();

    // Tearing-effect synchronisation
    void set_tearing_effect(bool enabled, bool scanline = false);
    bool wait_vsync(uint32_t timeout_us);

    // Raw controller access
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
    FillMode fill_mode_ = FillMode::AUTO;
    bool in_compressed_mode_ = false;
    bool is_first_compressed_run_ = false;
};
