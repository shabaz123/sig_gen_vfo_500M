#include "drivers/tca9554.h"

namespace vfo {

namespace {
constexpr uint32_t I2C_TIMEOUT_US = 2000; // 2 ms max per transaction
}

bool Tca9554::probe_and_init(i2c_inst_t* i2c, uint8_t addr) {
    // Set Polarity Inversion = 0x00 (normal polarity)
    uint8_t pol_cmd[2] = { REG_POLARITY, 0x00 };
    if (i2c_write_timeout_us(i2c, addr, pol_cmd, 2, false, I2C_TIMEOUT_US) != 2) {
        return false;
    }

    // Set Configuration = 0xFF (all P0..P7 as inputs; internal ~100k pull-ups active)
    uint8_t cfg_cmd[2] = { REG_CONFIG, 0xFF };
    if (i2c_write_timeout_us(i2c, addr, cfg_cmd, 2, false, I2C_TIMEOUT_US) != 2) {
        return false;
    }

    uint8_t dummy = 0xFF;
    return read_inputs(i2c, addr, dummy);
}

bool Tca9554::read_inputs(i2c_inst_t* i2c, uint8_t addr, uint8_t& out_port) {
    uint8_t reg = REG_INPUT;
    if (i2c_write_timeout_us(i2c, addr, &reg, 1, true, I2C_TIMEOUT_US) != 1) {
        return false;
    }
    uint8_t val = 0xFF;
    if (i2c_read_timeout_us(i2c, addr, &val, 1, false, I2C_TIMEOUT_US) != 1) {
        return false;
    }
    out_port = val;
    return true;
}

} // namespace vfo
