#pragma once

#include <cstdint>
#include "hal/hw_probe.h"
#include "hal/ui_events.h"

namespace vfo {

class InputDriver {
public:
    void init(const HardwareCapabilities& caps);

    // Call frequently from the main loop; internally runs 1 ms quadrature + debounce ticks.
    void poll(uint32_t now_us, EventQueue& queue);

    void set_encoder_reverse(bool reverse) { encoder_reverse_ = reverse; }

    bool is_sw_held(int sw_1_to_7) const {
        if (sw_1_to_7 < 1 || sw_1_to_7 > 7) return false;
        return btn_[sw_1_to_7 - 1].pressed;
    }

    bool raw_tx_gpio() const { return tx_gpio_debounced_; }
    bool raw_ext_out_gpio() const { return ext_out_debounced_; }

private:
    struct ButtonState {
        uint8_t  history     = 0xFF; // 0 = pressed (active-low), 1 = released
        bool     pressed     = false;
        bool     long_fired  = false;
        bool     suppressed  = false; // Suppressed when part of SW5+SW6 chord or modifier turn
        uint32_t press_ms    = 0;
    };

    void tick_1ms(uint32_t now_ms, EventQueue& queue);

    HardwareCapabilities caps_{};
    bool     encoder_reverse_    = false;
    uint32_t last_tick_us_       = 0;
    uint8_t  enc_last_           = 0x03;
    int8_t   enc_accum_          = 0;
    uint8_t  tca_poll_div_       = 0;
    uint8_t  cached_tca_port_    = 0xFF;

    ButtonState btn_[7]{}; // SW1..SW6 (0..5), ENC_SW (6)
    bool     chord_latched_      = false;
    bool     sw5_pending_tap_    = false;
    bool     sw6_pending_tap_    = false;
    uint32_t sw5_press_ms_       = 0;
    uint32_t sw6_press_ms_       = 0;

    uint8_t  tx_hist_            = 0x00;
    uint8_t  ext_out_hist_       = 0x00;
    bool     tx_gpio_debounced_  = false;
    bool     ext_out_debounced_  = false;
};

} // namespace vfo
