#pragma once

#include <cstdint>
#include "hardware/i2c.h"
#include "drivers/si5351_solver.h"

namespace vfo {

class Si5351Driver {
public:
    static bool probe(i2c_inst_t* i2c, uint8_t addr);

    bool init(i2c_inst_t* i2c, uint8_t addr, uint32_t xtal_hz = 25000000);

    void set_xtal_hz(uint32_t xtal_hz);
    void set_calibration_ppb(int32_t cal_ppb);

    // Main VFO output on CLK0 (using PLLA + MS0)
    bool set_vfo_frequency(int64_t freq_hz, PowerLevel power);
    bool set_vfo_enabled(bool enable);

    // Independent Auxiliary output on CLK1 (using PLLB + MS1, 8 mA drive)
    bool set_aux_frequency(int64_t freq_hz);
    bool set_aux_enabled(bool enable);

    bool fault() const { return i2c_fault_; }

private:
    bool write_reg(uint8_t reg, uint8_t val);
    bool write_bulk(uint8_t start_reg, const uint8_t* data, uint8_t len);
    bool update_output_enable_mask();

    i2c_inst_t* i2c_          = nullptr;
    uint8_t     addr_         = 0x60;
    uint32_t    xtal_hz_      = 25000000;
    int32_t     cal_ppb_      = 0;
    bool        initialized_  = false;
    bool        i2c_fault_    = false;

    bool        vfo_enabled_  = false;
    bool        aux_enabled_  = false;
    int64_t     last_vfo_hz_  = 0;
    int64_t     last_aux_hz_  = 0;
    PowerLevel  vfo_power_    = PowerLevel::HIGH;
    uint32_t    last_ms0_div_ = 0;
    uint8_t     last_ms0_r_   = 0xFF;
    uint32_t    last_ms1_div_ = 0;
    uint8_t     last_ms1_r_   = 0xFF;
};

} // namespace vfo
