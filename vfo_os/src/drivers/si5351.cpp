#include "drivers/si5351.h"

namespace vfo {

namespace {
constexpr uint32_t I2C_TIMEOUT_US = 3000;

constexpr uint8_t REG_DEV_STATUS   = 0x00;
constexpr uint8_t REG_OUT_EN_CTRL  = 0x03; // Bit = 0 enables output, Bit = 1 disables
constexpr uint8_t REG_CLK0_CTRL    = 0x10;
constexpr uint8_t REG_CLK1_CTRL    = 0x11;
constexpr uint8_t REG_CLK2_CTRL    = 0x12;
constexpr uint8_t REG_PLLA_PARAMS  = 0x1A; // 26..33
constexpr uint8_t REG_PLLB_PARAMS  = 0x22; // 34..41
constexpr uint8_t REG_MS0_PARAMS   = 0x2A; // 42..49
constexpr uint8_t REG_MS1_PARAMS   = 0x32; // 50..57
constexpr uint8_t REG_PLL_RESET    = 0xB1; // 177: 0x20=PLLA_RST, 0x80=PLLB_RST
constexpr uint8_t REG_XTAL_LOAD    = 0xB7; // 183: Crystal load capacitance (0xD2 = 10pF, 0x92 = 8pF)

uint8_t drive_bits(PowerLevel p) {
    switch (p) {
        case PowerLevel::LOW:  return 0x00; // 2 mA
        case PowerLevel::MED:  return 0x01; // 4 mA
        case PowerLevel::HIGH: return 0x03; // 8 mA
    }
    return 0x03;
}
} // namespace

bool Si5351Driver::probe(i2c_inst_t* i2c, uint8_t addr) {
    uint8_t reg = REG_DEV_STATUS;
    if (i2c_write_timeout_us(i2c, addr, &reg, 1, true, I2C_TIMEOUT_US) != 1) {
        return false;
    }
    uint8_t status = 0;
    if (i2c_read_timeout_us(i2c, addr, &status, 1, false, I2C_TIMEOUT_US) != 1) {
        return false;
    }
    return true;
}

bool Si5351Driver::write_reg(uint8_t reg, uint8_t val) {
    if (!i2c_) return false;
    uint8_t buf[2] = { reg, val };
    bool ok = (i2c_write_timeout_us(i2c_, addr_, buf, 2, false, I2C_TIMEOUT_US) == 2);
    if (!ok) i2c_fault_ = true;
    return ok;
}

bool Si5351Driver::write_bulk(uint8_t start_reg, const uint8_t* data, uint8_t len) {
    if (!i2c_ || len > 16) return false;
    uint8_t buf[17];
    buf[0] = start_reg;
    for (uint8_t i = 0; i < len; ++i) buf[i + 1] = data[i];
    bool ok = (i2c_write_timeout_us(i2c_, addr_, buf, len + 1, false, I2C_TIMEOUT_US) == (len + 1));
    if (!ok) i2c_fault_ = true;
    return ok;
}

bool Si5351Driver::init(i2c_inst_t* i2c, uint8_t addr, uint32_t xtal_hz) {
    i2c_         = i2c;
    addr_        = addr;
    xtal_hz_     = (xtal_hz == 27000000) ? 27000000 : 25000000;
    i2c_fault_   = false;
    vfo_enabled_ = false;
    aux_enabled_ = false;
    last_ms0_div_ = 0;
    last_ms1_div_ = 0;

    // Disable all outputs initially
    if (!write_reg(REG_OUT_EN_CTRL, 0xFF)) return false;

    // Power down all CLK0..CLK7
    for (uint8_t r = 0x10; r <= 0x17; ++r) {
        if (!write_reg(r, 0x80)) return false;
    }

    // Set 8 pF internal crystal load capacitance (standard for Si5351A breakout modules)
    if (!write_reg(REG_XTAL_LOAD, 0x92)) return false;

    initialized_ = true;
    return true;
}

void Si5351Driver::set_xtal_hz(uint32_t xtal_hz) {
    uint32_t clean = (xtal_hz == 27000000) ? 27000000 : 25000000;
    if (clean != xtal_hz_) {
        xtal_hz_ = clean;
        last_ms0_div_ = 0;
        last_ms1_div_ = 0;
        if (initialized_ && last_vfo_hz_ > 0) set_vfo_frequency(last_vfo_hz_, vfo_power_);
        if (initialized_ && last_aux_hz_ > 0) set_aux_frequency(last_aux_hz_);
    }
}

void Si5351Driver::set_calibration_ppb(int32_t cal_ppb) {
    if (cal_ppb != cal_ppb_) {
        cal_ppb_ = cal_ppb;
        if (initialized_ && last_vfo_hz_ > 0) set_vfo_frequency(last_vfo_hz_, vfo_power_);
        if (initialized_ && last_aux_hz_ > 0) set_aux_frequency(last_aux_hz_);
    }
}

bool Si5351Driver::update_output_enable_mask() {
    if (!initialized_) return false;
    uint8_t mask = 0xFF;
    if (vfo_enabled_) mask &= static_cast<uint8_t>(~0x01U); // CLK0 = bit 0
    if (aux_enabled_) mask &= static_cast<uint8_t>(~0x02U); // CLK1 = bit 1
    return write_reg(REG_OUT_EN_CTRL, mask);
}

bool Si5351Driver::set_vfo_frequency(int64_t freq_hz, PowerLevel power) {
    last_vfo_hz_ = freq_hz;
    vfo_power_   = power;
    if (!initialized_) return false;

    Si5351Plan plan = Si5351Solver::solve(freq_hz, xtal_hz_, cal_ppb_);
    if (!plan.valid) return false;

    bool divider_changed = (plan.ms_div != last_ms0_div_) || (plan.r_div_exp != last_ms0_r_);

    if (!write_bulk(REG_PLLA_PARAMS, plan.pll_regs, 8)) return false;
    if (divider_changed) {
        if (!write_bulk(REG_MS0_PARAMS, plan.ms_regs, 8)) return false;
    }

    // CLK0_CTRL: powered up when vfo_enabled_, MS0_INT=1 (0x40), PLLA source (0x00), MS0 src (0x0C), drive bits
    uint8_t clk0_ctrl = (vfo_enabled_ ? 0x00 : 0x80) | 0x40 | 0x0C | drive_bits(power);
    if (!write_reg(REG_CLK0_CTRL, clk0_ctrl)) return false;

    if (divider_changed) {
        write_reg(REG_PLL_RESET, 0x20); // Reset PLLA only when MultiSynth divider changes
        last_ms0_div_ = plan.ms_div;
        last_ms0_r_   = plan.r_div_exp;
    }
    return update_output_enable_mask();
}

bool Si5351Driver::set_vfo_enabled(bool enable) {
    vfo_enabled_ = enable;
    if (!initialized_) return false;
    if (enable && last_vfo_hz_ > 0) {
        return set_vfo_frequency(last_vfo_hz_, vfo_power_);
    }
    write_reg(REG_CLK0_CTRL, 0x80); // Power down CLK0 stage when disabled for high isolation
    return update_output_enable_mask();
}

bool Si5351Driver::set_aux_frequency(int64_t freq_hz) {
    last_aux_hz_ = freq_hz;
    if (!initialized_) return false;

    Si5351Plan plan = Si5351Solver::solve(freq_hz, xtal_hz_, cal_ppb_);
    if (!plan.valid) return false;

    bool divider_changed = (plan.ms_div != last_ms1_div_) || (plan.r_div_exp != last_ms1_r_);

    if (!write_bulk(REG_PLLB_PARAMS, plan.pll_regs, 8)) return false;
    if (divider_changed) {
        if (!write_bulk(REG_MS1_PARAMS, plan.ms_regs, 8)) return false;
    }

    // CLK1_CTRL: MS1_INT=1 (0x40), PLLB source (0x20), MS1 src (0x0C), 8 mA drive (0x03)
    uint8_t clk1_ctrl = (aux_enabled_ ? 0x00 : 0x80) | 0x40 | 0x20 | 0x0C | 0x03;
    if (!write_reg(REG_CLK1_CTRL, clk1_ctrl)) return false;

    // Ensure CLK2 stays powered down
    write_reg(REG_CLK2_CTRL, 0x80);

    if (divider_changed) {
        write_reg(REG_PLL_RESET, 0x80); // Reset PLLB only
        last_ms1_div_ = plan.ms_div;
        last_ms1_r_   = plan.r_div_exp;
    }
    return update_output_enable_mask();
}

bool Si5351Driver::set_aux_enabled(bool enable) {
    aux_enabled_ = enable;
    if (!initialized_) return false;
    if (enable && last_aux_hz_ > 0) {
        return set_aux_frequency(last_aux_hz_);
    }
    write_reg(REG_CLK1_CTRL, 0x80);
    return update_output_enable_mask();
}

} // namespace vfo
