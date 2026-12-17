#include "rf/synth_manager.h"
#include "hal/board_pins.h"

#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "hardware/i2c.h"

extern "C" {
#include "cmt2300a.h"
#include "cmt2300a_defs.h"
#include "cmt2300a_hal.h"
#include "cmt2300a_params.h"
}

namespace vfo {

void SynthManager::init(const HardwareCapabilities& caps, const ConfigValues& cfg) {
    caps_ = caps;
    cmt_vfo_configured_ = false;
    cmt_tx_enabled_     = false;
    hw_active_synth_    = ActiveSynth::NONE;

    if (caps_.has_si5351) {
        si5351_.init(i2c1, I2C_ADDR_SI5351, cfg.si5351_xtal_hz);
        si5351_.set_calibration_ppb(cfg.si5351_cal_ppb);
        si5351_.set_aux_frequency(cfg.aux_freq_hz);
    }

    if (caps_.has_cmt2300a) {
        ensure_cmt_vfo_configured();
        set_cmt_standby();
    }

    update_aux_output(cfg, false);
}

void SynthManager::ensure_cmt_vfo_configured() {
    if (!caps_.has_cmt2300a || cmt_vfo_configured_) return;

    gpio_put(PIN_CMT_IO3, 0);
    CMT2300A_Init();

    CMT2300A_ConfigRegBank(CMT2300A_CMT_BANK_ADDR,       g_cmt2300aCmtBank,          CMT2300A_CMT_BANK_SIZE);
    CMT2300A_ConfigRegBank(CMT2300A_SYSTEM_BANK_ADDR,    g_cmt2300aSystemBank,       CMT2300A_SYSTEM_BANK_SIZE);
    CMT2300A_ConfigRegBank(CMT2300A_FREQUENCY_BANK_ADDR, g_cmt2300aFrequencyBank,    CMT2300A_FREQUENCY_BANK_SIZE);
    CMT2300A_ConfigRegBank(CMT2300A_DATA_RATE_BANK_ADDR, g_cmt2300aDataRateBank_FSK, CMT2300A_DATA_RATE_BANK_SIZE);
    CMT2300A_ConfigRegBank(CMT2300A_BASEBAND_BANK_ADDR,  g_cmt2300aBasebandBank,     CMT2300A_BASEBAND_BANK_SIZE);
    CMT2300A_ConfigRegBank(CMT2300A_TX_BANK_ADDR,        g_cmt2300aTxBank,           CMT2300A_TX_BANK_SIZE);

    CMT2300A_GoStby();
    CMT2300A_EnableAntennaSwitch(0);

    // Direct TX mode with GPIO3 (Pico GPIO6) as DIN
    uint8_t pkt1 = CMT2300A_ReadReg(CMT2300A_CUS_PKT1);
    pkt1 = static_cast<uint8_t>((pkt1 & ~0x03U) | CMT2300A_DATA_MODE_DIRECT);
    CMT2300A_WriteReg(CMT2300A_CUS_PKT1, pkt1);

    uint8_t io_sel = CMT2300A_ReadReg(CMT2300A_CUS_IO_SEL);
    io_sel = static_cast<uint8_t>((io_sel & ~0x30U) | CMT2300A_GPIO3_SEL_DIN);
    CMT2300A_WriteReg(CMT2300A_CUS_IO_SEL, io_sel);

    uint8_t fifo_ctl = CMT2300A_ReadReg(CMT2300A_CUS_FIFO_CTL);
    fifo_ctl |= (CMT2300A_MASK_TX_DIN_SEL | CMT2300A_MASK_TX_DIN_EN);
    CMT2300A_WriteReg(CMT2300A_CUS_FIFO_CTL, fifo_ctl);

    uint8_t int2_ctl = CMT2300A_ReadReg(CMT2300A_CUS_INT2_CTL);
    int2_ctl &= static_cast<uint8_t>(~CMT2300A_MASK_TX_DIN_INV);
    CMT2300A_WriteReg(CMT2300A_CUS_INT2_CTL, int2_ctl);

    // Zero-deviation FSK CW carrier mode with DIN from GPIO3
    uint8_t tx1 = CMT2300A_ReadReg(CMT2300A_CUS_TX1);
    tx1 = static_cast<uint8_t>((tx1 | CMT2300A_MASK_TX_DIN_SOURCE) & ~CMT2300A_MASK_TX_MOD_TYPE);
    CMT2300A_WriteReg(CMT2300A_CUS_TX1, tx1);
    CMT2300A_WriteReg(CMT2300A_CUS_TX2, 0x00);
    CMT2300A_WriteReg(CMT2300A_CUS_TX3, 0x00);

    cmt_vfo_configured_ = true;
    cmt_tx_enabled_     = false;
    last_cmt_hz_        = 0;
}

void SynthManager::set_cmt_standby() {
    if (!caps_.has_cmt2300a) return;
    gpio_put(PIN_CMT_IO3, 0);
    CMT2300A_GoStby();
    cmt_tx_enabled_ = false;
}

void SynthManager::set_cmt_vfo_freq_and_power(int64_t freq_hz, int32_t cal_ppb, PowerLevel power, bool tx_enable) {
    if (!caps_.has_cmt2300a) return;
    ensure_cmt_vfo_configured();

    if (!tx_enable) {
        if (cmt_tx_enabled_) set_cmt_standby();
        return;
    }

    bool params_changed = (freq_hz != last_cmt_hz_) || (cal_ppb != last_cmt_cal_) || (power != last_cmt_pwr_);
    if (!params_changed && cmt_tx_enabled_) {
        return;
    }

    Cmt2300PllPlan plan = Cmt2300Solver::solve(freq_hz, cal_ppb);
    if (!plan.valid) {
        set_cmt_standby();
        return;
    }

    // Step safely through STBY when changing PLL or PA registers
    gpio_put(PIN_CMT_IO3, 0);
    CMT2300A_GoStby();

    // Write RX + TX PLL registers 0x18..0x1F
    CMT2300A_WriteReg(CMT2300A_CUS_RF1, plan.n);
    CMT2300A_WriteReg(CMT2300A_CUS_RF2, static_cast<uint8_t>(plan.k & 0xFFU));
    CMT2300A_WriteReg(CMT2300A_CUS_RF3, static_cast<uint8_t>((plan.k >> 8) & 0xFFU));
    uint8_t rf4 = static_cast<uint8_t>(plan.paldo | (plan.divx << 4) | ((plan.k >> 16) & 0x0FU));
    CMT2300A_WriteReg(CMT2300A_CUS_RF4, rf4);

    CMT2300A_WriteReg(CMT2300A_CUS_RF5, plan.n);
    CMT2300A_WriteReg(CMT2300A_CUS_RF6, static_cast<uint8_t>(plan.k & 0xFFU));
    CMT2300A_WriteReg(CMT2300A_CUS_RF7, static_cast<uint8_t>((plan.k >> 8) & 0xFFU));
    uint8_t old_rf8 = CMT2300A_ReadReg(CMT2300A_CUS_RF8);
    uint8_t rf8 = static_cast<uint8_t>((old_rf8 & 0x80U) | (plan.vco_bank << 4) | ((plan.k >> 16) & 0x0FU));
    CMT2300A_WriteReg(CMT2300A_CUS_RF8, rf8);

    // Apply calibrated PA power profile (L=-10 dBm, M=+13 dBm, H=+20 dBm)
    uint8_t cmt4 = CMT2300A_ReadReg(CMT2300A_CUS_CMT4);
    if (power == PowerLevel::HIGH) {
        cmt4 |= CMT2300A_MASK_PAN_SEL;
        CMT2300A_WriteReg(CMT2300A_CUS_CMT4, cmt4);
        CMT2300A_WriteReg(CMT2300A_CUS_TX5,  0x42);
        CMT2300A_WriteReg(CMT2300A_CUS_TX8,  0x7F);
        CMT2300A_WriteReg(CMT2300A_CUS_TX9,  0x0A);
        CMT2300A_WriteReg(CMT2300A_CUS_TX10, 0x3F);
    } else if (power == PowerLevel::MED) {
        cmt4 &= static_cast<uint8_t>(~CMT2300A_MASK_PAN_SEL);
        CMT2300A_WriteReg(CMT2300A_CUS_CMT4, cmt4);
        CMT2300A_WriteReg(CMT2300A_CUS_TX5,  0x42);
        CMT2300A_WriteReg(CMT2300A_CUS_TX8,  0x37);
        CMT2300A_WriteReg(CMT2300A_CUS_TX9,  0x0A);
        CMT2300A_WriteReg(CMT2300A_CUS_TX10, 0x3F);
    } else {
        cmt4 &= static_cast<uint8_t>(~CMT2300A_MASK_PAN_SEL);
        CMT2300A_WriteReg(CMT2300A_CUS_CMT4, cmt4);
        CMT2300A_WriteReg(CMT2300A_CUS_TX5,  0x2E);
        CMT2300A_WriteReg(CMT2300A_CUS_TX8,  0x0D);
        CMT2300A_WriteReg(CMT2300A_CUS_TX9,  0x01);
        CMT2300A_WriteReg(CMT2300A_CUS_TX10, 0x16);
    }

    gpio_put(PIN_CMT_IO3, 1);
    CMT2300A_GoTx();

    last_cmt_hz_    = freq_hz;
    last_cmt_cal_   = cal_ppb;
    last_cmt_pwr_   = power;
    cmt_tx_enabled_ = true;
}

void SynthManager::update_aux_output(const ConfigValues& cfg, bool vfo_rf_active) {
    if (!caps_.has_si5351) return;
    si5351_.set_xtal_hz(cfg.si5351_xtal_hz);
    si5351_.set_calibration_ppb(cfg.si5351_cal_ppb);

    bool aux_on = false;
    if (!si5351_.fault()) {
        if (cfg.aux_output_mode == AuxOutputMode::ALWAYS_ON) {
            aux_on = true;
        } else if (cfg.aux_output_mode == AuxOutputMode::ON_WITH_VFO && vfo_rf_active) {
            aux_on = true;
        }
    }
    if (aux_on) {
        si5351_.set_aux_frequency(cfg.aux_freq_hz);
    }
    si5351_.set_aux_enabled(aux_on);
}

SynthChainResult SynthManager::update(const TuningModel& tuning,
                                      const IfProfileManager& if_mgr,
                                      const ConfigValues& cfg) {
    if (cal_mode_active_) {
        return last_result_;
    }

    SynthChainResult res = SynthChainPlanner::evaluate(
        tuning, if_mgr, cfg, caps_.has_si5351, caps_.has_cmt2300a, caps_.demo_mode);
    last_result_ = res;

    bool should_emit_rf = tuning.output_on && !fault_inhibit_ && !settling_ && res.in_range;
    update_aux_output(cfg, should_emit_rf);

    if (!res.in_range || !should_emit_rf) {
        // Turn off both VFO outputs cleanly
        if (caps_.has_si5351) si5351_.set_vfo_enabled(false);
        if (caps_.has_cmt2300a) set_cmt_standby();
        hw_active_synth_ = ActiveSynth::NONE;
        return res;
    }

    if (res.target_synth == ActiveSynth::SI5351A) {
        // Break-before-make: shut down CMT2300A before turning on Si5351A CLK0
        if (hw_active_synth_ == ActiveSynth::CMT2300A && caps_.has_cmt2300a) {
            set_cmt_standby();
        }
        if (caps_.has_si5351) {
            si5351_.set_vfo_enabled(true);
            si5351_.set_vfo_frequency(res.synth_hz, tuning.power_level);
        }
        hw_active_synth_ = ActiveSynth::SI5351A;
    } else if (res.target_synth == ActiveSynth::CMT2300A) {
        // Break-before-make: shut down Si5351A CLK0 (leaving CLK1 AUX running if ALWAYS_ON)
        if (hw_active_synth_ == ActiveSynth::SI5351A && caps_.has_si5351) {
            si5351_.set_vfo_enabled(false);
        }
        if (caps_.has_cmt2300a) {
            set_cmt_vfo_freq_and_power(res.synth_hz, cfg.cmt2300_cal_ppb, tuning.power_level, true);
        }
        hw_active_synth_ = ActiveSynth::CMT2300A;
    }

    return res;
}

void SynthManager::notify_tx_line_transition(uint32_t now_ms, const ConfigValues& cfg) {
    if (cfg.tx_settle_ms > 0) {
        settling_ = true;
        settle_deadline_ms_ = now_ms + cfg.tx_settle_ms;
        if (caps_.has_si5351) si5351_.set_vfo_enabled(false);
        if (caps_.has_cmt2300a) set_cmt_standby();
        hw_active_synth_ = ActiveSynth::NONE;
    }
}

void SynthManager::tick(uint32_t now_ms, const TuningModel& tuning,
                        const IfProfileManager& if_mgr, const ConfigValues& cfg) {
    if (settling_ && static_cast<int32_t>(now_ms - settle_deadline_ms_) >= 0) {
        settling_ = false;
        update(tuning, if_mgr, cfg);
    }
}

void SynthManager::suspend_for_spectrum(const ConfigValues& cfg) {
    cal_mode_active_ = false;
    if (caps_.has_si5351) {
        si5351_.set_vfo_enabled(false);
    }
    if (caps_.has_cmt2300a) {
        set_cmt_standby();
        // Mark CMT2300A TX config dirty because SweepEngine reconfigures CMT2300A registers for RX!
        cmt_vfo_configured_ = false;
    }
    hw_active_synth_ = ActiveSynth::NONE;
    update_aux_output(cfg, false);
}

void SynthManager::enter_calibration_mode(ActiveSynth target, int64_t ref_freq_hz, int32_t cal_ppb,
                                          bool rf_on, const ConfigValues& cfg) {
    cal_mode_active_ = true;
    if (target == ActiveSynth::SI5351A) {
        if (caps_.has_cmt2300a) set_cmt_standby();
        if (caps_.has_si5351) {
            si5351_.set_xtal_hz(cfg.si5351_xtal_hz);
            si5351_.set_calibration_ppb(cal_ppb);
            if (rf_on) {
                si5351_.set_vfo_enabled(true);
                si5351_.set_vfo_frequency(ref_freq_hz, PowerLevel::HIGH);
            } else {
                si5351_.set_vfo_enabled(false);
            }
        }
    } else if (target == ActiveSynth::CMT2300A) {
        if (caps_.has_si5351) si5351_.set_vfo_enabled(false);
        if (caps_.has_cmt2300a) {
            set_cmt_vfo_freq_and_power(ref_freq_hz, cal_ppb, PowerLevel::HIGH, rf_on);
        }
    }
}

void SynthManager::exit_calibration_mode() {
    cal_mode_active_ = false;
    if (caps_.has_si5351) si5351_.set_vfo_enabled(false);
    if (caps_.has_cmt2300a) set_cmt_standby();
    hw_active_synth_ = ActiveSynth::NONE;
}

} // namespace vfo
