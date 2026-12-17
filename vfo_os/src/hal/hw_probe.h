#pragma once

#include <cstdint>

namespace vfo {

struct HardwareCapabilities {
    bool i2c_lines_high   = false;
    bool has_tca9554      = false;
    bool has_si5351       = false;
    bool has_cmt2300a     = false;
    bool has_backlight_pwm = true;
    bool demo_mode        = false; // True when neither Si5351A nor CMT2300A responds
};

// Runs a fast (~10-35 ms total) non-blocking startup check for attached peripherals.
// Never hangs even on a completely bare Pi Pico with floating/low I2C pins.
HardwareCapabilities probe_hardware();

} // namespace vfo
