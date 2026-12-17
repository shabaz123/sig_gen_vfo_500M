#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

#include "pico/stdlib.h"
#include "hardware/gpio.h"

#include "display/st7789p3.h"
#include "graphics/graphics.h"
#include "radio/sweep_engine.h"
#include "ui/spectrum_ui.h"
#include "menu/serial_menu.h"

// -----------------------------------------------------------------------------
// TFT Pin Configuration
// -----------------------------------------------------------------------------
constexpr uint PIN_TFT_CS    = 17;
constexpr uint PIN_TFT_SCK   = 18;
constexpr uint PIN_TFT_MOSI  = 19;
constexpr uint PIN_TFT_DC    = 20;
constexpr uint PIN_TFT_RST   = 21;
constexpr uint PIN_TFT_PWM   = 22;

constexpr uint PIN_LED       = 25;

// -----------------------------------------------------------------------------
// Display Framebuffer Scratch Buffer (284 * 76 * 2 = 43,168 bytes, zero heap)
// -----------------------------------------------------------------------------
alignas(4) static uint16_t scratch_buf[284 * 76];

int main() {
    // Initialize standard I/O (USB CDC)
    stdio_init_all();

    // Initialize Status LED
    gpio_init(PIN_LED);
    gpio_set_dir(PIN_LED, GPIO_OUT);
    gpio_put(PIN_LED, 1);

    // Initialize ST7789P3 Display Driver
    ST7789P3::Config config;
    config.spi           = spi0;
    config.pin_sck       = PIN_TFT_SCK;
    config.pin_mosi      = PIN_TFT_MOSI;
    config.pin_miso      = -1;
    config.pin_cs        = PIN_TFT_CS;
    config.pin_dc        = PIN_TFT_DC;
    config.pin_reset     = PIN_TFT_RST;
    config.pin_backlight = PIN_TFT_PWM;
    config.pin_te        = -1;
    config.width         = 284;
    config.height        = 76;
    config.x_offset      = 18;
    config.y_offset      = 82;
    config.baudrate      = 33000000;
    config.rotation      = ST7789P3::Rotation::DEG_90;
    config.bgr           = false;
    config.inverted      = false;

    ST7789P3 driver(config);
    driver.init();
    driver.set_brightness(100);

    Graphics gfx(scratch_buf, 284, 76);
    ui::SpectrumUi spectrum_ui;
    radio::SweepEngine sweeper;

    // Initialize Radio
    bool radio_ok = sweeper.init();

    // Initialize Serial Menu
    menu::SerialMenu serial_menu(sweeper, spectrum_ui);

    // Initial clear & display splash
    gfx.fill(0x0000);
    spectrum_ui.render(gfx, sweeper);
    driver.blit(scratch_buf, 0, 0, 284, 76, 284);

    uint32_t led_timer = 0;
    bool led_state = true;

    // Main Loop
    while (true) {
        // Poll USB serial CLI
        serial_menu.poll();

        // Perform RF sweep if enabled
        if (sweeper.is_running() && radio_ok) {
            sweeper.perform_sweep();
        } else if (!radio_ok) {
            // Retry init periodically if failed on cold boot
            static uint32_t last_retry = 0;
            uint32_t now = to_ms_since_boot(get_absolute_time());
            if (now - last_retry > 2000) {
                last_retry = now;
                radio_ok = sweeper.init();
            }
        }

        // Render current spectrum frame
        spectrum_ui.render(gfx, sweeper);

        // Blit to ST7789P3 over 33MHz SPI DMA
        driver.blit(scratch_buf, 0, 0, 284, 76, 284);

        // Heartbeat LED
        uint32_t now_ms = to_ms_since_boot(get_absolute_time());
        if (now_ms - led_timer > 500) {
            led_timer = now_ms;
            led_state = !led_state;
            gpio_put(PIN_LED, led_state);
        }

        if (!sweeper.is_running()) {
            sleep_ms(20);
        }
    }

    return 0;
}
