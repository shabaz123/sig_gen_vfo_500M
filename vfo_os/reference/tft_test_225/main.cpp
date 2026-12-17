#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"
#include "hardware/gpio.h"

#include "drivers/tft_hal.h"
#include "drivers/st7789p3.h"
#include "graphics/graphics.h"
#include "ui/color_schemes.h"
#include "tuning_model/tuning_model.h"
#include "ui/rf_ui.h"

using namespace tft;

// -----------------------------------------------------------------------------
// Pin Configuration
// -----------------------------------------------------------------------------
constexpr uint PIN_TFT_CS    = 17;
constexpr uint PIN_TFT_SCK   = 18;
constexpr uint PIN_TFT_MOSI  = 19;
constexpr uint PIN_TFT_DC    = 20;
constexpr uint PIN_TFT_RST   = 21;
constexpr uint PIN_TFT_PWM   = 22;

constexpr uint PIN_LED       = 25;

constexpr uint PIN_ENC_B     = 7;
constexpr uint PIN_ENC_A     = 8;
constexpr uint PIN_ENC_SW    = 9;

constexpr uint PIN_SW1       = 10; // Menu / Scheme
constexpr uint PIN_SW2       = 11; // Memory
constexpr uint PIN_SW3       = 12; // Fine
constexpr uint PIN_SW4       = 13; // Output On/Off
constexpr uint PIN_SW5       = 14; // Zoom Out
constexpr uint PIN_SW6       = 15; // Zoom In

// -----------------------------------------------------------------------------
// Framebuffer Scratch Buffer (284 * 76 * 2 = 43,168 bytes, zero heap)
// -----------------------------------------------------------------------------
alignas(4) static uint16_t scratch_buf[284 * 76];

// -----------------------------------------------------------------------------
// Button Debounce Structure
// -----------------------------------------------------------------------------
struct DebouncedButton {
    uint pin;
    uint8_t history;
    bool pressed;
};

static DebouncedButton buttons[] = {
    { PIN_SW1,    0xFF, false },
    { PIN_SW2,    0xFF, false },
    { PIN_SW3,    0xFF, false },
    { PIN_SW4,    0xFF, false },
    { PIN_SW5,    0xFF, false },
    { PIN_SW6,    0xFF, false },
    { PIN_ENC_SW, 0xFF, false },
};
constexpr size_t NUM_BUTTONS = sizeof(buttons) / sizeof(buttons[0]);

// -----------------------------------------------------------------------------
// Main Application
// -----------------------------------------------------------------------------
int main() {
    stdio_init_all();

    // Status LED
    gpio_init(PIN_LED);
    gpio_set_dir(PIN_LED, GPIO_OUT);
    gpio_put(PIN_LED, 1);

    // Initialize button pins with internal pull-ups (active low)
    for (size_t i = 0; i < NUM_BUTTONS; ++i) {
        gpio_init(buttons[i].pin);
        gpio_set_dir(buttons[i].pin, GPIO_IN);
        gpio_pull_up(buttons[i].pin);
    }

    // Encoder pins (ENC_A, ENC_B have external pull-ups, enable internal as well)
    gpio_init(PIN_ENC_A);
    gpio_set_dir(PIN_ENC_A, GPIO_IN);
    gpio_pull_up(PIN_ENC_A);

    gpio_init(PIN_ENC_B);
    gpio_set_dir(PIN_ENC_B, GPIO_IN);
    gpio_pull_up(PIN_ENC_B);

    // Display Driver Configuration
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
    driver.set_brightness(100); // 100% duty cycle

    Graphics gfx(scratch_buf, 284, 76);
    TuningController tuning;
    RfUi ui;

    size_t scheme_index = 5; // Default to Cyberpunk (scheme 5)
    size_t memory_index = 0;
    float encoder_angle = 0.0f;

    // Initial full render and blit
    ui.render_full(gfx, tuning.state(), SCHEMES[scheme_index], encoder_angle);
    driver.blit(scratch_buf, 0, 0, 284, 76, 284);

    // Encoder state tracking
    uint8_t enc_last = (gpio_get(PIN_ENC_A) ? 2 : 0) | (gpio_get(PIN_ENC_B) ? 1 : 0);
    int8_t enc_accum = 0;

    static const int8_t QUAD_TABLE[16] = {
         0, -1,  1,  0,
         1,  0,  0, -1,
        -1,  0,  0,  1,
         0,  1, -1,  0
    };

    uint32_t last_poll_time = time_us_32();
    uint32_t last_led_time = last_poll_time;
    bool led_state = false;

    // Rendering dirty flags
    bool full_dirty     = false;
    bool freq_dirty     = false;
    bool ruler_dirty    = false;
    bool knob_dirty     = false;
    bool status_dirty   = false;
    bool softkeys_dirty = false;

    while (true) {
        uint32_t now = time_us_32();

        // 1 ms polling interval for encoder and switches
        if (now - last_poll_time >= 1000) {
            last_poll_time += 1000;

            // Quadrature encoder decode
            uint8_t enc_curr = (gpio_get(PIN_ENC_A) ? 2 : 0) | (gpio_get(PIN_ENC_B) ? 1 : 0);
            if (enc_curr != enc_last) {
                uint8_t trans = (enc_last << 2) | enc_curr;
                enc_accum += QUAD_TABLE[trans];
                enc_last = enc_curr;

                if (enc_accum >= 4) {
                    tuning.tune(1, 1);
                    encoder_angle += 18.0f;
                    if (encoder_angle >= 360.0f) encoder_angle -= 360.0f;
                    freq_dirty = true;
                    ruler_dirty = true;
                    knob_dirty = true;
                    enc_accum = 0;
                } else if (enc_accum <= -4) {
                    tuning.tune(-1, 1);
                    encoder_angle -= 18.0f;
                    if (encoder_angle < 0.0f) encoder_angle += 360.0f;
                    freq_dirty = true;
                    ruler_dirty = true;
                    knob_dirty = true;
                    enc_accum = 0;
                }
            }

            // Switch debouncing (8 consecutive samples)
            for (size_t i = 0; i < NUM_BUTTONS; ++i) {
                bool pin_val = gpio_get(buttons[i].pin);
                buttons[i].history = (buttons[i].history << 1) | (pin_val ? 1 : 0);

                // Detect button falling edge (pressed event)
                if (buttons[i].history == 0x00 && !buttons[i].pressed) {
                    buttons[i].pressed = true;

                    switch (buttons[i].pin) {
                        case PIN_SW1: // MENU: cycle color scheme
                            scheme_index = (scheme_index + 1) % NUM_SCHEMES;
                            full_dirty = true;
                            break;

                        case PIN_SW2: // MEMORY: cycle through amateur radio preset frequencies
                            memory_index = (memory_index + 1) % NUM_MEMORY_FREQUENCIES;
                            tuning.set_frequency(MEMORY_FREQUENCIES[memory_index]);
                            freq_dirty = true;
                            ruler_dirty = true;
                            break;

                        case PIN_SW3: // FINE: toggle 1 Hz fine tuning
                            tuning.toggle_fine();
                            freq_dirty = true;
                            knob_dirty = true;
                            break;

                        case PIN_SW4: // TURN ON / TURN OFF: toggle RF output
                            tuning.toggle_output();
                            status_dirty = true;
                            softkeys_dirty = true;
                            break;

                        case PIN_SW5: // ZOOM OUT
                            tuning.zoom(-1);
                            ruler_dirty = true;
                            knob_dirty = true;
                            freq_dirty = true;
                            break;

                        case PIN_SW6: // ZOOM IN
                            tuning.zoom(1);
                            ruler_dirty = true;
                            knob_dirty = true;
                            freq_dirty = true;
                            break;

                        case PIN_ENC_SW: // ENC_SW: quick fine mode toggle
                            tuning.toggle_fine();
                            freq_dirty = true;
                            knob_dirty = true;
                            break;

                        default:
                            break;
                    }
                } else if (buttons[i].history == 0xFF && buttons[i].pressed) {
                    buttons[i].pressed = false;
                }
            }
        }

        // Heartbeat LED (500 ms)
        if (now - last_led_time >= 500000) {
            last_led_time = now;
            led_state = !led_state;
            gpio_put(PIN_LED, led_state);
        }

        // Render & Blit updates
        if (full_dirty) {
            ui.render_full(gfx, tuning.state(), SCHEMES[scheme_index], encoder_angle);
            driver.wait();
            driver.blit(scratch_buf, 0, 0, 284, 76, 284);
            full_dirty = false;
            freq_dirty = false;
            ruler_dirty = false;
            knob_dirty = false;
            status_dirty = false;
            softkeys_dirty = false;
        } else {
            if (status_dirty) {
                ui.render_status(gfx, tuning.state(), SCHEMES[scheme_index]);
                driver.wait();
                driver.blit(&scratch_buf[0 * 284 + 0], 0, 0, 256, 14, 284);
                status_dirty = false;
            }
            if (freq_dirty) {
                ui.render_frequency(gfx, tuning.state(), SCHEMES[scheme_index]);
                driver.wait();
                driver.blit(&scratch_buf[14 * 284 + 0], 0, 14, 256, 23, 284);
                freq_dirty = false;
            }
            if (ruler_dirty) {
                ui.render_ruler(gfx, tuning.state(), SCHEMES[scheme_index]);
                driver.wait();
                driver.blit(&scratch_buf[37 * 284 + 0], 0, 37, 256, 27, 284);
                ruler_dirty = false;
            }
            if (knob_dirty) {
                ui.render_knob(gfx, tuning.state(), SCHEMES[scheme_index], encoder_angle);
                driver.wait();
                driver.blit(&scratch_buf[0 * 284 + 256], 256, 0, 28, 64, 284);
                knob_dirty = false;
            }
            if (softkeys_dirty) {
                ui.render_softkeys(gfx, tuning.state(), SCHEMES[scheme_index]);
                driver.wait();
                driver.blit(&scratch_buf[64 * 284 + 0], 0, 64, 284, 12, 284);
                softkeys_dirty = false;
            }
        }

        tight_loop_contents();
    }

    return 0;
}
