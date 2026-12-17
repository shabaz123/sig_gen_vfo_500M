#pragma once

#include <cstdint>
#include "hardware/i2c.h"

namespace vfo {

class Tca9554 {
public:
    static constexpr uint8_t REG_INPUT    = 0x00;
    static constexpr uint8_t REG_OUTPUT   = 0x01;
    static constexpr uint8_t REG_POLARITY = 0x02;
    static constexpr uint8_t REG_CONFIG   = 0x03;

    // Configures P0..P7 as non-inverted inputs (enabling TCA9554 internal ~100k pull-ups).
    // Returns true if chip ACKs within 2 ms.
    static bool probe_and_init(i2c_inst_t* i2c, uint8_t addr);

    // Reads raw 8-bit Input Port register (bit = 0 when switch pressed to GND).
    // Returns true on success; leaves out_port unchanged on I2C timeout/NACK.
    static bool read_inputs(i2c_inst_t* i2c, uint8_t addr, uint8_t& out_port);
};

} // namespace vfo
