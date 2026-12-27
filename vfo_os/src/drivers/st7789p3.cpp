#include "drivers/st7789p3.h"
#include "drivers/tft_hal.h"
#include <algorithm>

using namespace tft;

const ST7789P3::OrientationConfig ST7789P3::orientations_[4] = {
    {  76, 284, 82, 18, 0x00 }, // DEG_0
    { 284,  76, 18, 82, 0x70 }, // DEG_90: landscape (ER-TFT2.25-1)
    {  76, 284, 82, 18, 0xC0 }, // DEG_180
    { 284,  76, 18, 82, 0xA0 }  // DEG_270
};

ST7789P3::ST7789P3(const Config& config)
    : config_(config),
      width_(config.width),
      height_(config.height),
      x_offset_(config.x_offset),
      y_offset_(config.y_offset) {
}

void ST7789P3::cs_low()     { Hal::gpio_set(config_.pin_cs, false); }
void ST7789P3::cs_high()    { Hal::gpio_set(config_.pin_cs, true); }
void ST7789P3::dc_command() { Hal::gpio_set(config_.pin_dc, false); }
void ST7789P3::dc_data()    { Hal::gpio_set(config_.pin_dc, true); }

void ST7789P3::write_command(uint8_t command, const uint8_t* data, size_t length) {
    wait();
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

bool ST7789P3::init(uint8_t initial_brightness) {
    Hal::gpio_init_out(config_.pin_cs, true);
    Hal::gpio_init_out(config_.pin_dc, true);
    if (config_.pin_reset >= 0) {
        Hal::gpio_init_out(config_.pin_reset, true);
    }
    if (config_.pin_te >= 0) {
        Hal::gpio_init_in(config_.pin_te, true, false);
    }

    Hal::init_spi(config_.spi, config_.baudrate, config_.pin_sck, config_.pin_mosi, config_.pin_miso);

    // Keep backlight off during GRAM init to avoid startup flash, then set brightness at end.
    // Use 100 Hz (10 ms period) because PIN_TFT_PWM drives a TLV62569DBV EN pin (~800 us soft-start).
    if (config_.pin_backlight >= 0) {
        Hal::pwm_init(config_.pin_backlight, 100);
        Hal::pwm_set_duty(config_.pin_backlight, 0);
    }

    hard_reset();

    write_command(0x11);
    Hal::delay_ms(120);

    static const uint8_t porch[]   = { 0x0C, 0x0C, 0x00, 0x33, 0x33 };
    static const uint8_t ramctrl[] = { 0x00, 0xE0 };
    static const uint8_t colmod[]  = { 0x05 };
    static const uint8_t gctrl[]   = { 0x45 };
    static const uint8_t vcoms[]   = { 0x1D };
    static const uint8_t lcmctrl[] = { 0x2C };
    static const uint8_t vdvvrh[]  = { 0x01 };
    static const uint8_t vrhset[]  = { 0x19 };
    static const uint8_t vdvset[]  = { 0x20 };
    static const uint8_t frctrl[]  = { 0x0F };
    static const uint8_t pwctrl[]  = { 0xA4, 0xA1 };
    static const uint8_t cmd_d6[]  = { 0xA1 };
    static const uint8_t pvgamma[] = {
        0xD0, 0x10, 0x21, 0x14, 0x15, 0x2D, 0x41,
        0x44, 0x4F, 0x28, 0x0E, 0x0C, 0x1D, 0x1F
    };
    static const uint8_t nvgamma[] = {
        0xD0, 0x0F, 0x1B, 0x0D, 0x0D, 0x26, 0x42,
        0x54, 0x50, 0x3E, 0x1A, 0x18, 0x22, 0x25
    };

    write_command(0xB2, porch, sizeof(porch));
    write_command(0xB0, ramctrl, sizeof(ramctrl));
    set_rotation(config_.rotation);
    write_command(0x3A, colmod, sizeof(colmod));
    write_command(0xB7, gctrl, sizeof(gctrl));
    write_command(0xBB, vcoms, sizeof(vcoms));
    write_command(0xC0, lcmctrl, sizeof(lcmctrl));
    write_command(0xC2, vdvvrh, sizeof(vdvvrh));
    write_command(0xC3, vrhset, sizeof(vrhset));
    write_command(0xC4, vdvset, sizeof(vdvset));
    write_command(0xC6, frctrl, sizeof(frctrl));
    write_command(0xD0, pwctrl, sizeof(pwctrl));
    write_command(0xD6, cmd_d6, sizeof(cmd_d6));
    write_command(0xE0, pvgamma, sizeof(pvgamma));
    write_command(0xE1, nvgamma, sizeof(nvgamma));
    write_command(config_.inverted ? 0x21 : 0x20);

    write_command(0x11);
    Hal::delay_ms(120);

    fill(0x0000);
    write_command(0x29);
    Hal::delay_ms(20);

    Hal::dma_init(dma_channel_);

    if (config_.pin_backlight >= 0) {
        Hal::pwm_set_duty(config_.pin_backlight, initial_brightness);
    }

    return true;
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

void ST7789P3::set_rotation(Rotation rotation) {
    uint8_t idx = static_cast<uint8_t>(rotation) & 0x03;
    const auto& o = orientations_[idx];
    width_ = o.width;
    height_ = o.height;
    x_offset_ = o.x_offset;
    y_offset_ = o.y_offset;

    uint8_t madctl = o.madctl;
    if (config_.bgr) madctl |= 0x08;
    write_command(0x36, &madctl, 1);
}

void ST7789P3::set_brightness(uint8_t percent) {
    if (config_.pin_backlight >= 0) {
        Hal::pwm_set_duty(config_.pin_backlight, percent);
    }
}

void ST7789P3::set_window(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) return;

    uint16_t x0 = static_cast<uint16_t>(x + x_offset_);
    uint16_t y0 = static_cast<uint16_t>(y + y_offset_);
    uint16_t x1 = static_cast<uint16_t>(x0 + w - 1);
    uint16_t y1 = static_cast<uint16_t>(y0 + h - 1);

    uint8_t cols[4] = {
        static_cast<uint8_t>(x0 >> 8), static_cast<uint8_t>(x0 & 0xFF),
        static_cast<uint8_t>(x1 >> 8), static_cast<uint8_t>(x1 & 0xFF)
    };
    uint8_t rows[4] = {
        static_cast<uint8_t>(y0 >> 8), static_cast<uint8_t>(y0 & 0xFF),
        static_cast<uint8_t>(y1 >> 8), static_cast<uint8_t>(y1 & 0xFF)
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

void ST7789P3::end_write() {
    Hal::spi_drain(config_.spi);
    cs_high();
    Hal::set_spi_8bit(config_.spi);
}

void ST7789P3::fill(uint16_t color) {
    fill_rect(0, 0, width_, height_, color);
}

void ST7789P3::fill_rect(int x, int y, int w, int h, uint16_t color) {
    wait();
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > width_) w = width_ - x;
    if (y + h > height_) h = height_ - y;
    if (w <= 0 || h <= 0) return;

    set_window(x, y, w, h);
    begin_write();
    Hal::write16_repeated(config_.spi, color, static_cast<size_t>(w) * static_cast<size_t>(h));
    end_write();
}

void ST7789P3::blit(const uint16_t* pixels, int x, int y, int w, int h, int stride) {
    wait();
    if (x < 0 || y < 0 || x + w > width_ || y + h > height_ || w <= 0 || h <= 0 || !pixels) return;

    set_window(x, y, w, h);
    begin_write();

    if (stride == 0 || stride == w) {
        Hal::write16(config_.spi, pixels, static_cast<size_t>(w) * static_cast<size_t>(h));
    } else {
        const uint16_t* row_ptr = pixels;
        for (int r = 0; r < h; ++r) {
            Hal::write16(config_.spi, row_ptr, static_cast<size_t>(w));
            row_ptr += stride;
        }
    }

    end_write();
}

bool ST7789P3::blit_async(const uint16_t* pixels, int x, int y, int w, int h) {
    if (dma_channel_ < 0 || !pixels || w <= 0 || h <= 0) {
        blit(pixels, x, y, w, h, w);
        return false;
    }
    wait();

    set_window(x, y, w, h);
    begin_write();

    dma_active_ = true;
    Hal::dma_start_16(dma_channel_, config_.spi, pixels, static_cast<size_t>(w) * static_cast<size_t>(h));
    return true;
}

bool ST7789P3::busy() const {
    return dma_active_ && Hal::dma_busy(dma_channel_);
}

void ST7789P3::wait() {
    if (dma_active_) {
        Hal::dma_wait(dma_channel_);
        Hal::spi_drain(config_.spi);
        cs_high();
        Hal::set_spi_8bit(config_.spi);
        dma_active_ = false;
    }
}
