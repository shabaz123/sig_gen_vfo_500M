#include "sweep_engine.h"
#include "cmt2300a.h"
#include "cmt2300a_defs.h"
#include "cmt2300a_params.h"
#include "pico/time.h"
#include <cmath>
#include <cstring>
#include <algorithm>

namespace radio {

SweepEngine::SweepEngine() {
    std::memset(rssi_dbm_, -120, sizeof(rssi_dbm_));
}

const char* SweepEngine::chip_status_str() const {
    switch (CMT2300A_GetChipStatus()) {
        case CMT2300A_STA_IDLE:   return "IDLE";
        case CMT2300A_STA_SLEEP:  return "SLEEP";
        case CMT2300A_STA_STBY:   return "STBY";
        case CMT2300A_STA_RFS:    return "RFS";
        case CMT2300A_STA_TFS:    return "TFS";
        case CMT2300A_STA_RX:     return "RX";
        case CMT2300A_STA_TX:     return "TX";
        case CMT2300A_STA_EEPROM: return "EEPROM";
        case CMT2300A_STA_ERROR:  return "ERROR";
        case CMT2300A_STA_CAL:    return "CAL";
        default:                  return "UNKNOWN";
    }
}

void SweepEngine::set_force_pll(bool force_pll) {
    force_pll_ = force_pll;
    if (ready_) {
        configure_sweep_mode();
    }
}

bool SweepEngine::valid_freq(double f) const {
    return std::isfinite(f) && (
        (f >= 126.0 && f <= 170.0) ||
        (f >= 189.0 && f <= 340.0) ||
        (f >= 379.0 && f <= 510.0) ||
        (f >= 758.0 && f <= 1020.0)
    );
}

static bool calc_pll_params(double f_mhz, uint8_t& n_out, uint32_t& k_out, uint8_t& divx_out, uint8_t& vco_bank_out, uint8_t& paldo_out) {
    uint32_t divider;
    if (f_mhz >= 758.0 && f_mhz <= 1020.0) {
        divider = 2;
        divx_out = 0; // 0b000
    } else if (f_mhz >= 379.0 && f_mhz <= 510.0) {
        divider = 4;
        divx_out = 1; // 0b001
    } else if (f_mhz >= 252.0 && f_mhz <= 340.0) {
        divider = 6;
        divx_out = 5; // 0b101
    } else if (f_mhz >= 189.0 && f_mhz < 252.0) {
        divider = 8;
        divx_out = 2; // 0b010
    } else if (f_mhz >= 126.0 && f_mhz <= 170.0) {
        divider = 12;
        divx_out = 3; // 0b011
    } else {
        return false;
    }

    double f_vco = f_mhz * static_cast<double>(divider);
    vco_bank_out = (f_vco < 1680.0) ? 6 : 1;
    paldo_out = (f_mhz >= 500.0) ? 0x80 : 0x00;

    double nk = (f_mhz * static_cast<double>(divider)) / 26.0;
    uint32_t n = static_cast<uint32_t>(std::floor(nk));
    double frac = nk - static_cast<double>(n);
    uint32_t k = static_cast<uint32_t>(std::round(frac * 1048576.0));
    if (k >= 1048576) {
        n += 1;
        k -= 1048576;
    }

    n_out = static_cast<uint8_t>(n & 0xFF);
    k_out = k;
    return true;
}

bool SweepEngine::apply_base_pll_freq(double f_rf_mhz) {
    // CMT2300A is a Low-IF receiver with IF = +282.4 kHz (0.2824 MHz)
    // RX local oscillator must be tuned to f_rf_mhz + IF
    double f_rx_lo = f_rf_mhz + 0.2824;
    double f_tx_lo = f_rf_mhz;

    uint8_t rx_n, rx_divx, rx_vco, rx_paldo;
    uint32_t rx_k;
    if (!calc_pll_params(f_rx_lo, rx_n, rx_k, rx_divx, rx_vco, rx_paldo)) {
        error_msg_ = "RX Frequency outside supported bands";
        return false;
    }

    uint8_t tx_n, tx_divx, tx_vco, tx_paldo;
    uint32_t tx_k;
    if (!calc_pll_params(f_tx_lo, tx_n, tx_k, tx_divx, tx_vco, tx_paldo)) {
        error_msg_ = "TX Frequency outside supported bands";
        return false;
    }

    // Program RX Frequency registers 0x18..0x1B
    CMT2300A_WriteReg(CMT2300A_CUS_RF1, rx_n);
    CMT2300A_WriteReg(CMT2300A_CUS_RF2, static_cast<uint8_t>(rx_k & 0xFF));
    CMT2300A_WriteReg(CMT2300A_CUS_RF3, static_cast<uint8_t>((rx_k >> 8) & 0xFF));
    uint8_t rf4 = rx_paldo | static_cast<uint8_t>(rx_divx << 4) | static_cast<uint8_t>((rx_k >> 16) & 0x0F);
    CMT2300A_WriteReg(CMT2300A_CUS_RF4, rf4);

    // Program TX Frequency registers 0x1C..0x1F
    CMT2300A_WriteReg(CMT2300A_CUS_RF5, tx_n);
    CMT2300A_WriteReg(CMT2300A_CUS_RF6, static_cast<uint8_t>(tx_k & 0xFF));
    CMT2300A_WriteReg(CMT2300A_CUS_RF7, static_cast<uint8_t>((tx_k >> 8) & 0xFF));
    uint8_t old_rf8 = CMT2300A_ReadReg(CMT2300A_CUS_RF8);
    uint8_t rf8 = static_cast<uint8_t>(old_rf8 & 0x80) | static_cast<uint8_t>(tx_vco << 4) | static_cast<uint8_t>((tx_k >> 16) & 0x0F);
    CMT2300A_WriteReg(CMT2300A_CUS_RF8, rf8);

    return true;
}

void SweepEngine::configure_sweep_mode() {
    double span = config_.stop_freq_mhz - config_.start_freq_mhz;
    if (span <= 0 || config_.num_points < 2) {
        use_fast_hopping_ = false;
        return;
    }

    double step_khz = (span * 1000.0) / static_cast<double>(config_.num_points - 1);
    double offset_val = step_khz / 2.5;
    uint32_t rounded_offset = static_cast<uint32_t>(std::round(offset_val));

    // Fast hopping works if num_points <= 256 and offset fits in 8 bits (1..255)
    // and both start and stop frequencies fall within the same synthesizer divider band
    bool same_band = false;
    auto get_band = [](double f) -> int {
        if (f >= 758.0 && f <= 1020.0) return 1;
        if (f >= 379.0 && f <= 510.0)  return 2;
        if (f >= 189.0 && f <= 340.0)  return 3;
        if (f >= 126.0 && f <= 170.0)  return 4;
        return 0;
    };

    same_band = (get_band(config_.start_freq_mhz) != 0) &&
                (get_band(config_.start_freq_mhz) == get_band(config_.stop_freq_mhz));

    // Fast hopping is only stable within narrow spans (<= 2.0 MHz) around the base carrier,
    // per AN197. Beyond 2 MHz, direct PLL synthesizer retuning is required to avoid
    // IF filter and VCO lock issues across wide spans.
    bool can_fast_hop = (span <= 2.0) && (config_.num_points <= 256) &&
                        (rounded_offset >= 1) && (rounded_offset <= 255) && same_band;

    if (!force_pll_ && can_fast_hop) {
        use_fast_hopping_ = true;
        fh_offset_ = static_cast<uint8_t>(rounded_offset);
        actual_step_mhz_ = (static_cast<double>(fh_offset_) * 2.5) / 1000.0;

        // Set up base frequency on hardware
        CMT2300A_GoStby();
        apply_base_pll_freq(config_.start_freq_mhz);
        CMT2300A_SetFrequencyStep(fh_offset_);
        CMT2300A_SetFrequencyChannel(0);
        CMT2300A_ClearInterruptFlags();
        CMT2300A_GoRx();
        uint32_t t0 = time_us_32();
        while (CMT2300A_GetChipStatus() != CMT2300A_STA_RX && (time_us_32() - t0) < 2000) {
            sleep_us(20);
        }
        sleep_us(300);
    } else {
        use_fast_hopping_ = false;
        actual_step_mhz_ = span / static_cast<double>(config_.num_points - 1);
        CMT2300A_GoStby();
        CMT2300A_SetFrequencyStep(0);
        CMT2300A_SetFrequencyChannel(0);
        apply_base_pll_freq(config_.start_freq_mhz);
        CMT2300A_ClearInterruptFlags();
        CMT2300A_GoRx();
        uint32_t t0 = time_us_32();
        while (CMT2300A_GetChipStatus() != CMT2300A_STA_RX && (time_us_32() - t0) < 2000) {
            sleep_us(20);
        }
        sleep_us(300);
    }

    update_rbw();
}

bool SweepEngine::init() {
    ready_ = false;

    CMT2300A_InitGpio();
    CMT2300A_Init();

    if (!CMT2300A_IsExist()) {
        error_msg_ = "CMT2300A not detected via SPI";
        return false;
    }

    // Load initial register banks from RFPDK baseline
    CMT2300A_ConfigRegBank(CMT2300A_CMT_BANK_ADDR, g_cmt2300aCmtBank, CMT2300A_CMT_BANK_SIZE);
    CMT2300A_ConfigRegBank(CMT2300A_SYSTEM_BANK_ADDR, g_cmt2300aSystemBank, CMT2300A_SYSTEM_BANK_SIZE);
    CMT2300A_ConfigRegBank(CMT2300A_FREQUENCY_BANK_ADDR, g_cmt2300aFrequencyBank, CMT2300A_FREQUENCY_BANK_SIZE);
    CMT2300A_ConfigRegBank(CMT2300A_DATA_RATE_BANK_ADDR, g_cmt2300aDataRateBank_FSK, CMT2300A_DATA_RATE_BANK_SIZE);
    CMT2300A_ConfigRegBank(CMT2300A_BASEBAND_BANK_ADDR, g_cmt2300aBasebandBank, CMT2300A_BASEBAND_BANK_SIZE);
    CMT2300A_ConfigRegBank(CMT2300A_TX_BANK_ADDR, g_cmt2300aTxBank, CMT2300A_TX_BANK_SIZE);

    if (!CMT2300A_GoStby()) {
        error_msg_ = "Failed to enter standby";
        return false;
    }

    // RF Switch: GPIO1=RX_ACTIVE (routes LNA to Antenna), GPIO2=TX_ACTIVE
    CMT2300A_EnableAntennaSwitch(0);

    // Configure RSSI in SYS11: Real-time RSSI output, AVG_MODE = 0 (No Filtering, instantaneous SAR ADC)
    uint8_t sys11 = CMT2300A_ReadReg(CMT2300A_CUS_SYS11);
    sys11 &= ~CMT2300A_MASK_RSSI_DET_SEL;  // 00 = real time output
    sys11 &= ~CMT2300A_MASK_RSSI_AVG_MODE; // 000 = No Filtering (instantaneous conversion)
    CMT2300A_WriteReg(CMT2300A_CUS_SYS11, sys11);

    // Disable AFC so manual frequency tuning is not pulled
    CMT2300A_EnableAfc(false);

    ready_ = true;
    error_msg_ = "OK";

    // Initialize sweep parameters and RBW
    configure_sweep_mode();

    return true;
}

bool SweepEngine::set_frequency_range(double start_mhz, double stop_mhz) {
    if (start_mhz >= stop_mhz) {
        error_msg_ = "Start frequency must be less than stop frequency";
        return false;
    }

    auto get_band = [](double f) -> int {
        if (f >= 758.0 && f <= 1020.0) return 1;
        if (f >= 379.0 && f <= 510.0)  return 2;
        if (f >= 189.0 && f <= 340.0)  return 3;
        if (f >= 126.0 && f <= 170.0)  return 4;
        return 0;
    };

    int b_start = get_band(start_mhz);
    int b_stop = get_band(stop_mhz);

    if (b_start == 0 || b_stop == 0) {
        error_msg_ = "Frequencies must fall within supported bands: 126-170, 189-340, 379-510, 758-1020 MHz";
        return false;
    }

    if (b_start != b_stop) {
        error_msg_ = "Sweep range cannot cross a band gap. Start and stop must fall in the same continuous band.";
        return false;
    }

    config_.start_freq_mhz = start_mhz;
    config_.stop_freq_mhz = stop_mhz;

    if (ready_) {
        configure_sweep_mode();
    }
    return true;
}

bool SweepEngine::set_center_span(double center_mhz, double span_mhz) {
    if (!std::isfinite(center_mhz) || span_mhz <= 0.0) {
        error_msg_ = "Span must be greater than 0";
        return false;
    }

    double b_min = 0, b_max = 0;
    if (center_mhz >= 126.0 && center_mhz <= 170.0) {
        b_min = 126.0; b_max = 170.0;
    } else if (center_mhz >= 189.0 && center_mhz <= 340.0) {
        b_min = 189.0; b_max = 340.0;
    } else if (center_mhz >= 379.0 && center_mhz <= 510.0) {
        b_min = 379.0; b_max = 510.0;
    } else if (center_mhz >= 758.0 && center_mhz <= 1020.0) {
        b_min = 758.0; b_max = 1020.0;
    } else {
        error_msg_ = "Center frequency falls in a gap. Supported bands: 126-170, 189-340, 379-510, 758-1020 MHz";
        return false;
    }

    double half = span_mhz / 2.0;
    double start = center_mhz - half;
    double stop = center_mhz + half;

    // If span would cross outside the band boundary, adapt span to fit within the band
    if (start < b_min || stop > b_max) {
        double max_half = std::min(center_mhz - b_min, b_max - center_mhz);
        if (max_half >= 0.005) { // at least 10 kHz span
            start = center_mhz - max_half;
            stop = center_mhz + max_half;
        } else {
            error_msg_ = "Center frequency too close to band boundary";
            return false;
        }
    }

    return set_frequency_range(start, stop);
}

bool SweepEngine::set_points(uint16_t points) {
    if (points < 10 || points > MAX_SWEEP_POINTS) {
        error_msg_ = "Points must be between 10 and 284";
        return false;
    }
    config_.num_points = points;
    if (ready_) {
        configure_sweep_mode();
    }
    return true;
}

bool SweepEngine::set_dwell_us(uint32_t dwell_us) {
    if (dwell_us < 50 || dwell_us > 10000) {
        error_msg_ = "Dwell time must be between 50 and 10000 us";
        return false;
    }
    config_.dwell_us = dwell_us;
    return true;
}

uint32_t SweepEngine::calculate_auto_rbw(double span_hz, uint16_t num_points) {
    constexpr uint32_t rbw_options[] = {
        50000,
        100000,
        200000,
        500000
    };

    constexpr double overlap = 1.5;

    if (num_points < 2)
        return 500000;

    double step_hz = span_hz / static_cast<double>(num_points - 1);
    double target_rbw = step_hz * overlap;

    for (uint32_t rbw : rbw_options) {
        if (static_cast<double>(rbw) >= target_rbw)
            return rbw;
    }

    return 500000;
}

bool SweepEngine::apply_rbw_hz(uint32_t rbw_hz) {
    uint8_t bw_code;
    if (rbw_hz <= 50000) {
        bw_code = CMT2300A_BW_50K;
        active_rbw_hz_ = 50000;
    } else if (rbw_hz <= 100000) {
        bw_code = CMT2300A_BW_100K;
        active_rbw_hz_ = 100000;
    } else if (rbw_hz <= 200000) {
        bw_code = CMT2300A_BW_200K;
        active_rbw_hz_ = 200000;
    } else {
        bw_code = CMT2300A_BW_500K;
        active_rbw_hz_ = 500000;
    }

    if (ready_) {
        uint8_t cur = CMT2300A_ReadReg(CMT2300A_CUS_RF11);
        uint8_t updated = (cur & ~CMT2300A_MASK_BANDWIDTH) | (bw_code & CMT2300A_MASK_BANDWIDTH);
        CMT2300A_WriteReg(CMT2300A_CUS_RF11, updated);
    }
    return true;
}

void SweepEngine::update_rbw() {
    if (rbw_mode_ == RbwMode::AUTO) {
        double span_hz = (config_.stop_freq_mhz - config_.start_freq_mhz) * 1e6;
        uint32_t auto_rbw = calculate_auto_rbw(span_hz, config_.num_points);
        apply_rbw_hz(auto_rbw);
    } else {
        apply_rbw_hz(manual_rbw_hz_);
    }
}

void SweepEngine::set_rbw_auto() {
    rbw_mode_ = RbwMode::AUTO;
    update_rbw();
}

bool SweepEngine::set_rbw_manual(uint32_t rbw_hz) {
    if (rbw_hz == 50 || rbw_hz == 100 || rbw_hz == 200 || rbw_hz == 500) {
        rbw_hz *= 1000;
    }
    if (rbw_hz != 50000 && rbw_hz != 100000 && rbw_hz != 200000 && rbw_hz != 500000) {
        error_msg_ = "Unsupported RBW. Valid: 50, 100, 200, 500 (kHz) or auto";
        return false;
    }
    rbw_mode_ = RbwMode::MANUAL;
    manual_rbw_hz_ = rbw_hz;
    apply_rbw_hz(manual_rbw_hz_);
    return true;
}

static int8_t read_safe_rssi() {
    uint8_t dbm_reg = CMT2300A_ReadReg(CMT2300A_CUS_RSSI_DBM);
    uint8_t code = CMT2300A_ReadReg(CMT2300A_CUS_RSSI_CODE);

    // Unsettled/power-up/invalid conditions:
    // - dbm_reg == 0x7F (127 = saturation/reset clamp) AND code == 0x80 (128 = power-on reset code)
    // - dbm_reg == 0x00 and code == 0x00
    // - dbm_reg == 0x7F and code == 0x00
    // - code == 0x80 (128 = uninitialized/reset SAR ADC)
    if ((dbm_reg == 0x7F && (code == 0x80 || code == 0x00)) || 
        (dbm_reg == 0 && code == 0) || 
        (code == 0x80)) {
        return -128; // Sentinel for unsettled/invalid
    }

    if (dbm_reg > 0 && dbm_reg < 0x7F) {
        return static_cast<int8_t>((int)dbm_reg - 128);
    }

    if (code > 0 && code != 0x80 && code < 240) {
        return static_cast<int8_t>((int)code / 2 - 128);
    }

    return -128; // Unsettled
}

bool SweepEngine::perform_sweep() {
    if (!ready_ || !running_) return false;

    // Ensure the receiver is in RX mode
    if (CMT2300A_GetChipStatus() != CMT2300A_STA_RX) {
        CMT2300A_GoStby();
        CMT2300A_ClearInterruptFlags();
        CMT2300A_GoRx();
        uint32_t t_init = time_us_32();
        while (CMT2300A_GetChipStatus() != CMT2300A_STA_RX && (time_us_32() - t_init) < 2000) {
            sleep_us(20);
        }
        sleep_us(300);
    }

    uint32_t t_start = time_us_32();
    uint16_t n = config_.num_points;
    int8_t max_rssi = -128;
    double max_freq = config_.start_freq_mhz;

    if (use_fast_hopping_ && !force_pll_) {
        // High-Speed Fast Frequency Hopping in RX mode (narrow spans <= 2 MHz)
        for (uint16_t i = 0; i < n; ++i) {
            CMT2300A_SetFrequencyChannel(static_cast<uint8_t>(i));
            sleep_us(config_.dwell_us);

            int8_t rssi = read_safe_rssi();
            if (rssi <= -120) {
                // If unsettled, retry after brief settling
                sleep_us(80);
                rssi = read_safe_rssi();
                if (rssi <= -120) {
                    // Still unsettled: discard false spike and hold previous valid point
                    rssi = (i > 0) ? rssi_dbm_[i - 1] : -108;
                }
            }

            rssi_dbm_[i] = rssi;

            if (rssi > max_rssi) {
                max_rssi = rssi;
                max_freq = config_.start_freq_mhz + static_cast<double>(i) * actual_step_mhz_;
            }
        }
    } else {
        // Direct Synthesizer PLL Retuning per Point (for wide spans or force PLL)
        double step = (config_.stop_freq_mhz - config_.start_freq_mhz) / static_cast<double>(n - 1);
        for (uint16_t i = 0; i < n; ++i) {
            double f = config_.start_freq_mhz + static_cast<double>(i) * step;
            CMT2300A_GoStby();
            apply_base_pll_freq(f);
            CMT2300A_ClearInterruptFlags();
            CMT2300A_GoRx();
            
            // Wait for chip to transition to STA_RX
            uint32_t t_rx = time_us_32();
            while (CMT2300A_GetChipStatus() != CMT2300A_STA_RX && (time_us_32() - t_rx) < 1000) {
                sleep_us(10);
            }
            
            // Allow receiver frontend and AGC to settle for requested dwell
            sleep_us(config_.dwell_us);

            int8_t rssi = read_safe_rssi();
            if (rssi <= -120) {
                // If unsettled, retry after brief settling
                sleep_us(80);
                rssi = read_safe_rssi();
                if (rssi <= -120) {
                    // Still unsettled: discard false spike and hold previous valid point
                    rssi = (i > 0) ? rssi_dbm_[i - 1] : -108;
                }
            }

            rssi_dbm_[i] = rssi;

            if (rssi > max_rssi) {
                max_rssi = rssi;
                max_freq = f;
            }
        }
    }

    peak_dbm_ = max_rssi;
    peak_freq_mhz_ = max_freq;

    uint32_t t_end = time_us_32();
    last_sweep_time_us_ = t_end - t_start;

    // Calculate rolling FPS
    if (last_frame_timestamp_ > 0) {
        uint32_t delta = t_end - last_frame_timestamp_;
        if (delta > 0) {
            float instant_fps = 1000000.0f / static_cast<float>(delta);
            actual_fps_ = actual_fps_ * 0.8f + instant_fps * 0.2f;
        }
    }
    last_frame_timestamp_ = t_end;

    return true;
}

} // namespace radio
