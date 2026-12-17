#include "st7789p3.h"
#include "tft_hal.h"
#include <algorithm>

using namespace tft;

const ST7789P3::OrientationConfig ST7789P3::orientations_[4] = {
    {  76, 284, 82, 18, 0x00 }, // DEG_0: portrait
    { 284,  76, 18, 82, 0x70 }, // DEG_90: landscape (default ER-TFT2.25-1)
    {  76, 284, 82, 18, 0xC0 }, // DEG_180: portrait reversed
    { 284,  76, 18, 82, 0xA0 }  // DEG_270: landscape reversed
};

ST7789P3::ST7789P3(const Config& config)
    : config_(config),
      width_(config.width),
      height_(config.height),
      x_offset_(config.x_offset),
      y_offset_(config.y_offset) {
}

void ST7789P3::cs_low() {
    Hal::gpio_set(config_.pin_cs, false);
}

void ST7789P3::cs_high() {
    Hal::gpio_set(config_.pin_cs, true);
}

void ST7789P3::dc_command() {
    Hal::gpio_set(config_.pin_dc, false);
}

void ST7789P3::dc_data() {
    Hal::gpio_set(config_.pin_dc, true);
}

void ST7789P3::write_command(uint8_t command, const uint8_t* data, size_t length) {
    Hal::set_spi_8bit(config_.spi);
    dc_command();
    cs_low();
    Hal::write8(config_.spi, &command, 1);
    if (data && length > 0) {
        dc_data();
        Hal::write8(config_.spi, data, length);
    }
    cs_high();
}

bool ST7789P3::init() {
    // GPIO initialisation
    Hal::gpio_init_out(config_.pin_cs, true);
    Hal::gpio_init_out(config_.pin_dc, true);
    if (config_.pin_reset >= 0) {
        Hal::gpio_init_out(config_.pin_reset, true);
    }
    if (config_.pin_te >= 0) {
        Hal::gpio_init_in(config_.pin_te, true, false);
    }

    // SPI initialisation
    Hal::init_spi(config_.spi, config_.baudrate, config_.pin_sck, config_.pin_mosi, config_.pin_miso);

    // Backlight initialisation
    if (config_.pin_backlight >= 0) {
        Hal::pwm_init(config_.pin_backlight, 2000);
        Hal::pwm_set_duty(config_.pin_backlight, 100);
    }

    // Hardware Reset
    hard_reset();

    // Exact supplier initialisation sequence for ER-TFT2.25-1
    // Sleep out
    write_command(0x11);
    Hal::delay_ms(120);

    // Porch setting (0xB2)
    static const uint8_t porch[] = { 0x0C, 0x0C, 0x00, 0x33, 0x33 };
    write_command(0xB2, porch, sizeof(porch));

    // RAM control (0xB0)
    static const uint8_t ramctrl[] = { 0x00, 0xE0 };
    write_command(0xB0, ramctrl, sizeof(ramctrl));

    // Apply orientation
    set_rotation(config_.rotation);

    // 16-bit RGB565 interface (0x3A)
    static const uint8_t colmod[] = { 0x05 };
    write_command(0x3A, colmod, sizeof(colmod));

    // Gate control (0xB7)
    static const uint8_t gctrl[] = { 0x45 };
    write_command(0xB7, gctrl, sizeof(gctrl));

    // VCOMS setting (0xBB)
    static const uint8_t vcoms[] = { 0x1D };
    write_command(0xBB, vcoms, sizeof(vcoms));

    // Power control (0xC0)
    static const uint8_t lcmctrl[] = { 0x2C };
    write_command(0xC0, lcmctrl, sizeof(lcmctrl));

    // VDV and VRH command enable (0xC2)
    static const uint8_t vdvvrhen[] = { 0x01 };
    write_command(0xC2, vdvvrhen, sizeof(vdvvrhen));

    // VRH set (0xC3)
    static const uint8_t vrhset[] = { 0x19 };
    write_command(0xC3, vrhset, sizeof(vrhset));

    // VDV set (0xC4)
    static const uint8_t vdvset[] = { 0x20 };
    write_command(0xC4, vdvset, sizeof(vdvset));

    // Frame rate configuration (0xC6) - 60 Hz
    static const uint8_t frctrl[] = { 0x0F };
    write_command(0xC6, frctrl, sizeof(frctrl));

    // Power control 1 (0xD0)
    static const uint8_t pwctrl[] = { 0xA4, 0xA1 };
    write_command(0xD0, pwctrl, sizeof(pwctrl));

    // Command 0xD6
    static const uint8_t cmd_d6[] = { 0xA1 };
    write_command(0xD6, cmd_d6, sizeof(cmd_d6));

    // Positive gamma settings (0xE0)
    static const uint8_t pvgamma[] = {
        0xD0, 0x10, 0x21, 0x14, 0x15, 0x2D, 0x41,
        0x44, 0x4F, 0x28, 0x0E, 0x0C, 0x1D, 0x1F
    };
    write_command(0xE0, pvgamma, sizeof(pvgamma));

    // Negative gamma settings (0xE1)
    static const uint8_t nvgamma[] = {
        0xD0, 0x0F, 0x1B, 0x0D, 0x0D, 0x26, 0x42,
        0x54, 0x50, 0x3E, 0x1A, 0x18, 0x22, 0x25
    };
    write_command(0xE1, nvgamma, sizeof(nvgamma));

    if (config_.inverted) {
        write_command(0x21); // Display inversion on
    } else {
        write_command(0x20); // Display inversion off
    }

    // Sleep out again per supplier code
    write_command(0x11);
    Hal::delay_ms(120);

    // Display on
    write_command(0x29);
    Hal::delay_ms(20);

    // Allocate DMA channel
    Hal::dma_init(dma_channel_);

    return true;
}

void ST7789P3::deinit() {
    display_off();
    sleep_in();
    if (config_.pin_backlight >= 0) {
        set_brightness(0);
    }
}

void ST7789P3::hard_reset() {
    if (config_.pin_reset >= 0) {
        cs_high();
        Hal::gpio_set(config_.pin_reset, true);
        Hal::delay_ms(5);
        Hal::gpio_set(config_.pin_reset, false);
        Hal::delay_ms(10);
        Hal::gpio_set(config_.pin_reset, true);
        Hal::delay_ms(50);
    }
}

void ST7789P3::soft_reset() {
    write_command(0x01); // SWRESET
    Hal::delay_ms(150);
}

void ST7789P3::set_rotation(Rotation rotation) {
    uint8_t idx = static_cast<uint8_t>(rotation) & 0x03;
    const auto& o = orientations_[idx];
    width_ = o.width;
    height_ = o.height;
    x_offset_ = o.x_offset;
    y_offset_ = o.y_offset;

    uint8_t madctl = o.madctl;
    if (config_.bgr) {
        madctl |= 0x08;
    }
    write_command(0x36, &madctl, 1);
}

void ST7789P3::set_inversion(bool enabled) {
    config_.inverted = enabled;
    write_command(enabled ? 0x21 : 0x20);
}

uint32_t ST7789P3::set_baudrate(uint32_t baudrate) {
    config_.baudrate = baudrate;
    return Hal::set_baudrate(config_.spi, baudrate);
}

void ST7789P3::set_brightness(uint8_t percent) {
    if (config_.pin_backlight >= 0) {
        Hal::pwm_set_duty(config_.pin_backlight, percent);
    }
}

uint16_t ST7789P3::width() const {
    return width_;
}

uint16_t ST7789P3::height() const {
    return height_;
}

void ST7789P3::set_window(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) return;

    uint16_t x0 = x + x_offset_;
    uint16_t y0 = y + y_offset_;
    uint16_t x1 = x0 + w - 1;
    uint16_t y1 = y0 + h - 1;

    uint8_t cols[4] = {
        static_cast<uint8_t>(x0 >> 8),
        static_cast<uint8_t>(x0 & 0xFF),
        static_cast<uint8_t>(x1 >> 8),
        static_cast<uint8_t>(x1 & 0xFF)
    };

    uint8_t rows[4] = {
        static_cast<uint8_t>(y0 >> 8),
        static_cast<uint8_t>(y0 & 0xFF),
        static_cast<uint8_t>(y1 >> 8),
        static_cast<uint8_t>(y1 & 0xFF)
    };

    write_command(0x2A, cols, 4);
    write_command(0x2B, rows, 4);
}

void ST7789P3::begin_write() {
    Hal::set_spi_8bit(config_.spi);
    dc_command();
    cs_low();
    uint8_t ramwr = 0x2C;
    Hal::write8(config_.spi, &ramwr, 1);
    dc_data();
    Hal::set_spi_16bit(config_.spi);
}

void ST7789P3::write_pixels(const uint16_t* pixels, size_t count) {
    Hal::write16(config_.spi, pixels, count);
}

void ST7789P3::write_color(uint16_t color, size_t count) {
    Hal::write16_repeated(config_.spi, color, count);
}

void ST7789P3::end_write() {
    cs_high();
    Hal::set_spi_8bit(config_.spi);
}

void ST7789P3::fill(uint16_t color) {
    fill_rect(0, 0, width_, height_, color);
}

void ST7789P3::fill_rect(int x, int y, int w, int h, uint16_t color) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > width_) w = width_ - x;
    if (y + h > height_) h = height_ - y;
    if (w <= 0 || h <= 0) return;

    size_t total_pixels = static_cast<size_t>(w) * static_cast<size_t>(h);

    // If filling full screen and in AUTO or COMPRESSED mode, use hardware FILLRAM
    if (w == width_ && h == height_ && (fill_mode_ == FillMode::AUTO || fill_mode_ == FillMode::COMPRESSED)) {
        fill_gram(color);
        return;
    }

    // For large rectangular areas (> 64 pixels), use ST7789P3 compression if allowed
    if (total_pixels >= 64 && (fill_mode_ == FillMode::AUTO || fill_mode_ == FillMode::COMPRESSED)) {
        begin_compressed_write(x, y, w, h);
        write_run(color, total_pixels);
        end_compressed_write();
        return;
    }

    // Standard fill
    set_window(x, y, w, h);
    begin_write();
    write_color(color, total_pixels);
    end_write();
}

void ST7789P3::pixel(int x, int y, uint16_t color) {
    if (x < 0 || x >= width_ || y < 0 || y >= height_) return;
    set_window(x, y, 1, 1);
    begin_write();
    write_pixels(&color, 1);
    end_write();
}

void ST7789P3::hline(int x, int y, int length, uint16_t color) {
    fill_rect(x, y, length, 1, color);
}

void ST7789P3::vline(int x, int y, int length, uint16_t color) {
    fill_rect(x, y, 1, length, color);
}

void ST7789P3::rect(int x, int y, int w, int h, uint16_t color) {
    if (w <= 0 || h <= 0) return;
    hline(x, y, w, color);
    hline(x, y + h - 1, w, color);
    vline(x, y, h, color);
    vline(x + w - 1, y, h, color);
}

void ST7789P3::blit(const uint16_t* pixels, int x, int y, int w, int h, int stride) {
    if (x < 0 || y < 0 || x + w > width_ || y + h > height_ || w <= 0 || h <= 0 || !pixels) return;

    set_window(x, y, w, h);
    begin_write();

    if (stride == 0 || stride == w) {
        write_pixels(pixels, static_cast<size_t>(w) * static_cast<size_t>(h));
    } else {
        const uint16_t* row_ptr = pixels;
        for (int r = 0; r < h; ++r) {
            write_pixels(row_ptr, w);
            row_ptr += stride;
        }
    }

    end_write();
}

bool ST7789P3::blit_async(const uint16_t* pixels, int x, int y, int w, int h) {
    if (dma_channel_ < 0 || !pixels || w <= 0 || h <= 0) return false;
    wait(); // Wait for any prior transfer to finish

    set_window(x, y, w, h);

    // Prepare SPI for 16-bit transfer and pull CS low
    Hal::set_spi_8bit(config_.spi);
    dc_command();
    cs_low();
    uint8_t ramwr = 0x2C;
    Hal::write8(config_.spi, &ramwr, 1);
    dc_data();
    Hal::set_spi_16bit(config_.spi);

    // Start DMA
    size_t count = static_cast<size_t>(w) * static_cast<size_t>(h);
    Hal::dma_start_16(dma_channel_, config_.spi, pixels, count);
    return true;
}

bool ST7789P3::busy() const {
    return Hal::dma_busy(dma_channel_);
}

void ST7789P3::wait() {
    if (busy()) {
        Hal::dma_wait(dma_channel_);
        cs_high();
        Hal::set_spi_8bit(config_.spi);
    }
}

void ST7789P3::set_fill_mode(FillMode mode) {
    fill_mode_ = mode;
}

void ST7789P3::fill_gram(uint16_t color) {
    // ST7789P3 FILLRAM (0xBE):
    // 1st param: 0x01 (FILLEN = 1)
    // 2nd param: R[5:0] << 2
    // 3rd param: G[5:0] << 2
    // 4th param: B[5:0] << 2
    uint8_t r = ((color >> 11) & 0x1F) << 1;
    uint8_t g = (color >> 5) & 0x3F;
    uint8_t b = (color & 0x1F) << 1;

    uint8_t params[4] = {
        0x01,
        static_cast<uint8_t>(r << 2),
        static_cast<uint8_t>(g << 2),
        static_cast<uint8_t>(b << 2)
    };
    write_command(0xBE, params, 4);
}

void ST7789P3::begin_compressed_write(int x, int y, int w, int h) {
    set_window(x, y, w, h);

    // Enable memory compression write: 6Fh with param 0x10 (COMEN=1, COMFMT=0 for 65K color)
    uint8_t enable_param = 0x10;
    write_command(0x6F, &enable_param, 1);

    Hal::set_spi_8bit(config_.spi);
    in_compressed_mode_ = true;
    is_first_compressed_run_ = true;
}

void ST7789P3::write_run(uint16_t color, size_t count) {
    if (!in_compressed_mode_ || count == 0) return;

    // In 65K color mode:
    // 1st param: color high byte (R4..0, G5..3)
    // 2nd param: color low byte (G2..0, B4..0)
    // 3rd param: N - 1 (where N is 1..256)
    // 4th param: 0x00
    uint8_t c_hi = static_cast<uint8_t>(color >> 8);
    uint8_t c_lo = static_cast<uint8_t>(color & 0xFF);

    while (count > 0) {
        size_t run = std::min(count, size_t(256));
        uint8_t n_minus_1 = static_cast<uint8_t>(run - 1);

        uint8_t cmd = is_first_compressed_run_ ? 0x6C : 0x6D; // MEMCOMWR or MEMCOMWRC
        is_first_compressed_run_ = false;

        uint8_t params[4] = { c_hi, c_lo, n_minus_1, 0x00 };

        dc_command();
        cs_low();
        Hal::write8(config_.spi, &cmd, 1);
        dc_data();
        Hal::write8(config_.spi, params, 4);
        cs_high();

        count -= run;
    }
}

void ST7789P3::end_compressed_write() {
    if (in_compressed_mode_) {
        // Disable memory compression: 6Fh with param 0x00
        uint8_t disable_param = 0x00;
        write_command(0x6F, &disable_param, 1);
        in_compressed_mode_ = false;
        is_first_compressed_run_ = false;
    }
}

void ST7789P3::display_on() {
    write_command(0x29);
}

void ST7789P3::display_off() {
    write_command(0x28);
}

void ST7789P3::sleep_in() {
    write_command(0x10);
    Hal::delay_ms(120);
}

void ST7789P3::sleep_out() {
    write_command(0x11);
    Hal::delay_ms(120);
}

void ST7789P3::set_scroll_area(uint16_t top, uint16_t scroll, uint16_t bottom) {
    uint8_t params[6] = {
        static_cast<uint8_t>(top >> 8),
        static_cast<uint8_t>(top & 0xFF),
        static_cast<uint8_t>(scroll >> 8),
        static_cast<uint8_t>(scroll & 0xFF),
        static_cast<uint8_t>(bottom >> 8),
        static_cast<uint8_t>(bottom & 0xFF)
    };
    write_command(0x33, params, 6);
}

void ST7789P3::set_scroll_position(uint16_t position) {
    uint8_t params[2] = {
        static_cast<uint8_t>(position >> 8),
        static_cast<uint8_t>(position & 0xFF)
    };
    write_command(0x37, params, 2);
}

void ST7789P3::reset_scroll() {
    set_scroll_position(0);
}

void ST7789P3::set_tearing_effect(bool enabled, bool scanline) {
    if (enabled) {
        uint8_t mode = scanline ? 0x01 : 0x00;
        write_command(0x35, &mode, 1);
    } else {
        write_command(0x34);
    }
}

bool ST7789P3::wait_vsync(uint32_t timeout_us) {
    if (config_.pin_te < 0) return false;
    uint32_t elapsed = 0;
    while (!Hal::gpio_get(config_.pin_te)) {
        Hal::delay_us(5);
        elapsed += 5;
        if (elapsed >= timeout_us) return false;
    }
    return true;
}
