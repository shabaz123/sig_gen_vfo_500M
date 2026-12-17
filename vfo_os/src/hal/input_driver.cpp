#include "hal/input_driver.h"
#include "hal/board_pins.h"
#include "drivers/tca9554.h"

#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "hardware/i2c.h"

namespace vfo {

namespace {
// Full Gray-code quadrature state transition table (4 quarter-steps per detent)
constexpr int8_t QUAD_TABLE[16] = {
     0, -1,  1,  0,
     1,  0,  0, -1,
    -1,  0,  0,  1,
     0,  1, -1,  0
};

inline bool read_control_line_level(int gpio_pin) {
    bool raw = gpio_get(gpio_pin);
    return HW_LINE_INVERTING_BUFFERS ? !raw : raw;
}
} // namespace

void InputDriver::init(const HardwareCapabilities& caps) {
    caps_ = caps;

    // Encoder A, B (external pull-ups + internal backup) and SW (internal pull-up required)
    gpio_init(PIN_ENC_A);
    gpio_set_dir(PIN_ENC_A, GPIO_IN);
    gpio_pull_up(PIN_ENC_A);

    gpio_init(PIN_ENC_B);
    gpio_set_dir(PIN_ENC_B, GPIO_IN);
    gpio_pull_up(PIN_ENC_B);

    gpio_init(PIN_ENC_SW);
    gpio_set_dir(PIN_ENC_SW, GPIO_IN);
    gpio_pull_up(PIN_ENC_SW);

    // External TX/RX line and External Output Enable line:
    // Pull toward the inactive raw state so an undriven pin defaults to logical LOW
    // (pull-up when an inverting buffer is present, pull-down otherwise).
    auto set_ctrl_pull = [](int pin) {
        gpio_init(pin);
        gpio_set_dir(pin, GPIO_IN);
        if (HW_LINE_INVERTING_BUFFERS) {
            gpio_pull_up(pin);
        } else {
            gpio_pull_down(pin);
        }
    };
    set_ctrl_pull(PIN_TX_LINE);
    set_ctrl_pull(PIN_EXT_OUT_EN);

    sleep_us(20);
    enc_last_ = (static_cast<uint8_t>(gpio_get(PIN_ENC_A)) << 1) |
                 static_cast<uint8_t>(gpio_get(PIN_ENC_B));

    tx_gpio_debounced_  = read_control_line_level(PIN_TX_LINE);
    ext_out_debounced_  = read_control_line_level(PIN_EXT_OUT_EN);
    tx_hist_            = tx_gpio_debounced_ ? 0xFF : 0x00;
    ext_out_hist_       = ext_out_debounced_ ? 0xFF : 0x00;

    if (caps_.has_tca9554) {
        Tca9554::read_inputs(i2c1, I2C_ADDR_TCA9554, cached_tca_port_);
    }

    last_tick_us_ = time_us_32();
}

void InputDriver::poll(uint32_t now_us, EventQueue& queue) {
    // Catch up up to 10 ms at a time so flash writes never cause huge loops
    int guard = 0;
    while (static_cast<uint32_t>(now_us - last_tick_us_) >= 1000 && guard < 12) {
        last_tick_us_ += 1000;
        tick_1ms(last_tick_us_ / 1000, queue);
        ++guard;
    }
    if (static_cast<uint32_t>(now_us - last_tick_us_) >= 10000) {
        last_tick_us_ = now_us;
    }
}

void InputDriver::tick_1ms(uint32_t now_ms, EventQueue& queue) {
    // 1. Poll TCA9554 when *TCA_INT is low OR every 4 ms as safe fallback
    if (caps_.has_tca9554) {
        ++tca_poll_div_;
        if (!gpio_get(PIN_TCA_INT) || (tca_poll_div_ >= 4)) {
            tca_poll_div_ = 0;
            Tca9554::read_inputs(i2c1, I2C_ADDR_TCA9554, cached_tca_port_);
        }
    }

    // 2. Quadrature Encoder (GPIO8 = A, GPIO7 = B)
    uint8_t enc_curr = (static_cast<uint8_t>(gpio_get(PIN_ENC_A)) << 1) |
                        static_cast<uint8_t>(gpio_get(PIN_ENC_B));
    uint8_t trans = (enc_last_ << 2) | enc_curr;
    enc_accum_ += QUAD_TABLE[trans & 0x0F];
    enc_last_ = enc_curr;

    int16_t step_delta = 0;
    if (enc_accum_ >= 4) {
        step_delta = 1;
        enc_accum_ = 0;
    } else if (enc_accum_ <= -4) {
        step_delta = -1;
        enc_accum_ = 0;
    }

    if (step_delta != 0) {
        if (encoder_reverse_) step_delta = -step_delta;
        bool mod5 = btn_[4].pressed;
        bool mod6 = btn_[5].pressed;
        // If SW5 or SW6 was held while turning the encoder, suppress its single-tap on release
        if (mod5) { btn_[4].suppressed = true; sw5_pending_tap_ = false; }
        if (mod6) { btn_[5].suppressed = true; sw6_pending_tap_ = false; }

        UiEvent ev{};
        ev.type    = EventType::ENCODER_STEP;
        ev.delta   = step_delta;
        ev.mod_sw5 = mod5;
        ev.mod_sw6 = mod6;
        queue.push(ev);
    }

    // 3. Debounce SW1..SW6 (P0..P5 of TCA9554) and ENC_SW (GPIO9)
    uint8_t raw_sw[7];
    for (int i = 0; i < 6; ++i) {
        raw_sw[i] = ((cached_tca_port_ >> i) & 0x01);
    }
    raw_sw[6] = gpio_get(PIN_ENC_SW) ? 1 : 0;

    for (int i = 0; i < 7; ++i) {
        ButtonState& b = btn_[i];
        b.history = static_cast<uint8_t>((b.history << 1) | (raw_sw[i] ? 1 : 0));

        if (b.history == 0x00 && !b.pressed) {
            b.pressed    = true;
            b.long_fired = false;
            b.suppressed = false;
            b.press_ms   = now_ms;

            if (i == 4) { // SW5 pressed
                sw5_press_ms_ = now_ms;
                if (btn_[5].pressed && !chord_latched_) {
                    // SW6 already down -> fire SW5+SW6 chord!
                    chord_latched_   = true;
                    b.suppressed     = true;
                    btn_[5].suppressed = true;
                    sw5_pending_tap_ = false;
                    sw6_pending_tap_ = false;
                    UiEvent cev{};
                    cev.type = EventType::CHORD_SW5_SW6;
                    queue.push(cev);
                } else {
                    sw5_pending_tap_ = true;
                }
            } else if (i == 5) { // SW6 pressed
                sw6_press_ms_ = now_ms;
                if (btn_[4].pressed && !chord_latched_) {
                    // SW5 already down -> fire SW5+SW6 chord!
                    chord_latched_   = true;
                    b.suppressed     = true;
                    btn_[4].suppressed = true;
                    sw5_pending_tap_ = false;
                    sw6_pending_tap_ = false;
                    UiEvent cev{};
                    cev.type = EventType::CHORD_SW5_SW6;
                    queue.push(cev);
                } else {
                    sw6_pending_tap_ = true;
                }
            } else if (i == 6) {
                // Encoder switch immediate short press
                UiEvent ev{};
                ev.type   = EventType::SW_SHORT;
                ev.button = 7;
                queue.push(ev);
                b.suppressed = true;
            }
        } else if (b.history == 0xFF && b.pressed) {
            b.pressed = false;
            if (!btn_[4].pressed && !btn_[5].pressed) {
                chord_latched_ = false;
            }

            if (i < 4) {
                // SW1..SW4 fire short press on release if long press did not fire
                if (!b.long_fired && !b.suppressed) {
                    UiEvent ev{};
                    ev.type   = EventType::SW_SHORT;
                    ev.button = static_cast<uint8_t>(i + 1);
                    queue.push(ev);
                }
            } else if (i == 4) {
                if (sw5_pending_tap_ && !b.suppressed) {
                    sw5_pending_tap_ = false;
                    UiEvent ev{};
                    ev.type   = EventType::SW_SHORT;
                    ev.button = 5;
                    queue.push(ev);
                }
            } else if (i == 5) {
                if (sw6_pending_tap_ && !b.suppressed) {
                    sw6_pending_tap_ = false;
                    UiEvent ev{};
                    ev.type   = EventType::SW_SHORT;
                    ev.button = 6;
                    queue.push(ev);
                }
            }
        } else if (b.pressed) {
            // Check long-press on SW1..SW4
            if (i < 4 && !b.long_fired && !b.suppressed) {
                uint32_t threshold = (i == 0) ? VIEW_FLIP_PERIOD_MS : LONG_PRESS_PERIOD_MS;
                if (static_cast<uint32_t>(now_ms - b.press_ms) >= threshold) {
                    b.long_fired = true;
                    UiEvent ev{};
                    ev.type   = EventType::SW_LONG;
                    ev.button = static_cast<uint8_t>(i + 1);
                    queue.push(ev);
                }
            }
            // Flush SW5 / SW6 tap once chord stagger window expires (responsive feel while still catching chords)
            if (i == 4 && sw5_pending_tap_ && !b.suppressed &&
                static_cast<uint32_t>(now_ms - sw5_press_ms_) >= CHORD_WINDOW_MS) {
                sw5_pending_tap_ = false;
                UiEvent ev{};
                ev.type   = EventType::SW_SHORT;
                ev.button = 5;
                queue.push(ev);
            }
            if (i == 5 && sw6_pending_tap_ && !b.suppressed &&
                static_cast<uint32_t>(now_ms - sw6_press_ms_) >= CHORD_WINDOW_MS) {
                sw6_pending_tap_ = false;
                UiEvent ev{};
                ev.type   = EventType::SW_SHORT;
                ev.button = 6;
                queue.push(ev);
            }
        }
    }

    // 4. External TX/RX line (GPIO14) and External Output Enable line (GPIO15)
    tx_hist_ = static_cast<uint8_t>((tx_hist_ << 1) | (read_control_line_level(PIN_TX_LINE) ? 1 : 0));
    if (tx_hist_ == 0xFF && !tx_gpio_debounced_) {
        tx_gpio_debounced_ = true;
        UiEvent ev{};
        ev.type   = EventType::LINE_TX_CHANGED;
        ev.active = true;
        queue.push(ev);
    } else if (tx_hist_ == 0x00 && tx_gpio_debounced_) {
        tx_gpio_debounced_ = false;
        UiEvent ev{};
        ev.type   = EventType::LINE_TX_CHANGED;
        ev.active = false;
        queue.push(ev);
    }

    ext_out_hist_ = static_cast<uint8_t>((ext_out_hist_ << 1) | (read_control_line_level(PIN_EXT_OUT_EN) ? 1 : 0));
    if (ext_out_hist_ == 0xFF && !ext_out_debounced_) {
        ext_out_debounced_ = true;
        UiEvent ev{};
        ev.type   = EventType::EXT_OUT_CHANGED;
        ev.active = true;
        queue.push(ev);
    } else if (ext_out_hist_ == 0x00 && ext_out_debounced_) {
        ext_out_debounced_ = false;
        UiEvent ev{};
        ev.type   = EventType::EXT_OUT_CHANGED;
        ev.active = false;
        queue.push(ev);
    }
}

} // namespace vfo
