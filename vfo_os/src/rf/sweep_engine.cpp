#include "rf/sweep_engine.h"
#include "pico/time.h"
#include "pico/stdlib.h"
#include <cmath>
#include <cstring>
#include <algorithm>

extern "C" {
#include "cmt2300a.h"
#include "cmt2300a_defs.h"
#include "cmt2300a_params.h"
}

namespace vfo {

namespace {

struct CmtBand {
    double lo;
    double hi;
};

constexpr CmtBand CMT_SPEC_BANDS[] = {
    { 127.0, 169.0 },
    { 190.0, 339.0 },
    { 380.0, 509.0 }
};

bool calc_pll_params(double f_mhz, uint8_t& n_out, uint32_t& k_out,
                     uint8_t& divx_out, uint8_t& vco_bank_out, uint8_t& paldo_out) {
    uint32_t divider = 0;
    if (f_mhz >= 379.0 && f_mhz <= 510.0) {
        divider = 4; divx_out = 1;
    } else if (f_mhz >= 252.0 && f_mhz <= 340.0) {
        divider = 6; divx_out = 5;
    } else if (f_mhz >= 189.0 && f_mhz < 252.0) {
        divider = 8; divx_out = 2;
    } else if (f_mhz >= 126.0 && f_mhz <= 170.0) {
        divider = 12; divx_out = 3;
    } else {
        return false;
    }

    double f_vco = f_mhz * static_cast<double>(divider);
    vco_bank_out = (f_vco < 1680.0) ? 6 : 1;
    paldo_out    = (f_mhz >= 500.0) ? 0x80 : 0x00;

    double nk = (f_mhz * static_cast<double>(divider)) / 26.0;
    uint32_t n = static_cast<uint32_t>(std::floor(nk));
    uint32_t k = static_cast<uint32_t>(std::llround((nk - static_cast<double>(n)) * 1048576.0));
    if (k >= 1048576U) { ++n; k -= 1048576U; }
    n_out = static_cast<uint8_t>(n & 0xFFU);
    k_out = k;
    return true;
}

int8_t read_safe_rssi() {
    uint8_t dbm_reg = CMT2300A_ReadReg(CMT2300A_CUS_RSSI_DBM);
    uint8_t code    = CMT2300A_ReadReg(CMT2300A_CUS_RSSI_CODE);

    if ((dbm_reg == 0x7F && (code == 0x80 || code == 0x00)) ||
        (dbm_reg == 0 && code == 0) ||
        (code == 0x80)) {
        return -128;
    }
    if (dbm_reg > 0 && dbm_reg < 0x7F) {
        return static_cast<int8_t>(static_cast<int>(dbm_reg) - 128);
    }
    if (code > 0 && code != 0x80 && code < 240) {
        return static_cast<int8_t>(static_cast<int>(code) / 2 - 128);
    }
    return -128;
}

} // namespace

SweepEngine::SweepEngine() {
    std::memset(rssi_dbm_, -110, sizeof(rssi_dbm_));
}

bool SweepEngine::init(bool has_cmt2300a) {
    has_hw_ = has_cmt2300a;
    ready_  = false;
    dwell_us_ = 350;
    active_rbw_hz_ = 50000;
    last_frame_us_ = 0;

    if (!has_hw_) {
        ready_ = true;
        return true;
    }

    CMT2300A_Init();
    if (!CMT2300A_IsExist()) {
        has_hw_ = false;
        ready_  = true;
        return false;
    }

    CMT2300A_ConfigRegBank(CMT2300A_CMT_BANK_ADDR,       g_cmt2300aCmtBank,          CMT2300A_CMT_BANK_SIZE);
    CMT2300A_ConfigRegBank(CMT2300A_SYSTEM_BANK_ADDR,    g_cmt2300aSystemBank,       CMT2300A_SYSTEM_BANK_SIZE);
    CMT2300A_ConfigRegBank(CMT2300A_FREQUENCY_BANK_ADDR, g_cmt2300aFrequencyBank,    CMT2300A_FREQUENCY_BANK_SIZE);
    CMT2300A_ConfigRegBank(CMT2300A_DATA_RATE_BANK_ADDR, g_cmt2300aDataRateBank_FSK, CMT2300A_DATA_RATE_BANK_SIZE);
    CMT2300A_ConfigRegBank(CMT2300A_BASEBAND_BANK_ADDR,  g_cmt2300aBasebandBank,     CMT2300A_BASEBAND_BANK_SIZE);
    CMT2300A_ConfigRegBank(CMT2300A_TX_BANK_ADDR,        g_cmt2300aTxBank,           CMT2300A_TX_BANK_SIZE);

    CMT2300A_GoStby();
    CMT2300A_EnableAntennaSwitch(0);

    uint8_t sys11 = CMT2300A_ReadReg(CMT2300A_CUS_SYS11);
    sys11 &= static_cast<uint8_t>(~(CMT2300A_MASK_RSSI_DET_SEL | CMT2300A_MASK_RSSI_AVG_MODE));
    CMT2300A_WriteReg(CMT2300A_CUS_SYS11, sys11);
    CMT2300A_EnableAfc(false);

    ready_ = true;
    configure_sweep_mode();
    return true;
}

void SweepEngine::stop() {
    if (has_hw_ && ready_) {
        CMT2300A_GoStby();
    }
    ready_ = false;
}

void SweepEngine::set_center_span_mhz(double center_mhz, double span_mhz, int step_dir) {
    if (span_mhz < 0.2) span_mhz = 0.2;
    if (span_mhz > 40.0) span_mhz = 40.0;

    // Snap center into one of the CMT2300A bands, hopping across band gaps when
    // the requested window [center - half, center + half] exceeds the current band edge.
    double half = span_mhz * 0.5;
    int band_idx = -1;
    if (step_dir >= 0) {
        for (int i = 0; i < 3; ++i) {
            double max_c = CMT_SPEC_BANDS[i].hi - std::min(half, (CMT_SPEC_BANDS[i].hi - CMT_SPEC_BANDS[i].lo) * 0.5);
            if (center_mhz <= max_c + 1e-6) {
                double min_c = CMT_SPEC_BANDS[i].lo + std::min(half, (CMT_SPEC_BANDS[i].hi - CMT_SPEC_BANDS[i].lo) * 0.5);
                center_mhz = std::max(min_c, center_mhz);
                band_idx = i;
                break;
            }
        }
        if (band_idx < 0) {
            band_idx = 2;
            center_mhz = CMT_SPEC_BANDS[2].hi - half;
        }
    } else {
        for (int i = 2; i >= 0; --i) {
            double min_c = CMT_SPEC_BANDS[i].lo + std::min(half, (CMT_SPEC_BANDS[i].hi - CMT_SPEC_BANDS[i].lo) * 0.5);
            if (center_mhz >= min_c - 1e-6) {
                double max_c = CMT_SPEC_BANDS[i].hi - std::min(half, (CMT_SPEC_BANDS[i].hi - CMT_SPEC_BANDS[i].lo) * 0.5);
                center_mhz = std::min(max_c, center_mhz);
                band_idx = i;
                break;
            }
        }
        if (band_idx < 0) {
            band_idx = 0;
            center_mhz = CMT_SPEC_BANDS[0].lo + half;
        }
    }

    double b_lo = CMT_SPEC_BANDS[band_idx].lo;
    double b_hi = CMT_SPEC_BANDS[band_idx].hi;
    if (span_mhz > (b_hi - b_lo)) span_mhz = b_hi - b_lo;

    half = span_mhz * 0.5;
    if (center_mhz - half < b_lo) center_mhz = b_lo + half;
    if (center_mhz + half > b_hi) center_mhz = b_hi - half;

    start_mhz_ = center_mhz - half;
    stop_mhz_  = center_mhz + half;

    if (ready_ && has_hw_) {
        configure_sweep_mode();
    }
}

void SweepEngine::step_center_mhz(double delta_mhz) {
    int dir = (delta_mhz >= 0.0) ? 1 : -1;
    set_center_span_mhz(center_mhz() + delta_mhz, span_mhz(), dir);
}

bool SweepEngine::apply_base_pll_freq(double f_rf_mhz) {
    // +282.4 kHz Low-IF RX offset
    uint8_t rx_n, rx_divx, rx_vco, rx_paldo;
    uint32_t rx_k;
    if (!calc_pll_params(f_rf_mhz + 0.2824, rx_n, rx_k, rx_divx, rx_vco, rx_paldo)) return false;

    uint8_t tx_n, tx_divx, tx_vco, tx_paldo;
    uint32_t tx_k;
    if (!calc_pll_params(f_rf_mhz, tx_n, tx_k, tx_divx, tx_vco, tx_paldo)) return false;

    CMT2300A_WriteReg(CMT2300A_CUS_RF1, rx_n);
    CMT2300A_WriteReg(CMT2300A_CUS_RF2, static_cast<uint8_t>(rx_k & 0xFFU));
    CMT2300A_WriteReg(CMT2300A_CUS_RF3, static_cast<uint8_t>((rx_k >> 8) & 0xFFU));
    CMT2300A_WriteReg(CMT2300A_CUS_RF4, static_cast<uint8_t>(rx_paldo | (rx_divx << 4) | ((rx_k >> 16) & 0x0FU)));

    CMT2300A_WriteReg(CMT2300A_CUS_RF5, tx_n);
    CMT2300A_WriteReg(CMT2300A_CUS_RF6, static_cast<uint8_t>(tx_k & 0xFFU));
    CMT2300A_WriteReg(CMT2300A_CUS_RF7, static_cast<uint8_t>((tx_k >> 8) & 0xFFU));
    uint8_t old_rf8 = CMT2300A_ReadReg(CMT2300A_CUS_RF8);
    CMT2300A_WriteReg(CMT2300A_CUS_RF8, static_cast<uint8_t>((old_rf8 & 0x80U) | (tx_vco << 4) | ((tx_k >> 16) & 0x0FU)));
    return true;
}

void SweepEngine::apply_rbw_hz(uint32_t rbw_hz) {
    uint8_t bw_code = CMT2300A_BW_50K;
    active_rbw_hz_ = 50000;
    if (rbw_hz >= 500000)      { bw_code = CMT2300A_BW_500K; active_rbw_hz_ = 500000; }
    else if (rbw_hz >= 200000) { bw_code = CMT2300A_BW_200K; active_rbw_hz_ = 200000; }
    else if (rbw_hz >= 100000) { bw_code = CMT2300A_BW_100K; active_rbw_hz_ = 100000; }

    if (ready_ && has_hw_) {
        uint8_t cur = CMT2300A_ReadReg(CMT2300A_CUS_RF11);
        uint8_t updated = static_cast<uint8_t>((cur & ~CMT2300A_MASK_BANDWIDTH) | (bw_code & CMT2300A_MASK_BANDWIDTH));
        CMT2300A_WriteReg(CMT2300A_CUS_RF11, updated);
    }
}

void SweepEngine::configure_sweep_mode() {
    if (!has_hw_ || !ready_) return;
    double sp = span_mhz();
    double step_khz = (sp * 1000.0) / static_cast<double>(SPECTRUM_NUM_POINTS - 1);
    uint32_t rounded_ofs = static_cast<uint32_t>(std::llround(step_khz / 2.5));

    use_fast_hopping_ = (sp <= 2.0) && (rounded_ofs >= 1) && (rounded_ofs <= 255);
    CMT2300A_GoStby();
    apply_base_pll_freq(start_mhz_);
    if (use_fast_hopping_) {
        fh_offset_ = static_cast<uint8_t>(rounded_ofs);
        actual_step_mhz_ = (static_cast<double>(fh_offset_) * 2.5) / 1000.0;
        CMT2300A_SetFrequencyStep(fh_offset_);
    } else {
        actual_step_mhz_ = sp / static_cast<double>(SPECTRUM_NUM_POINTS - 1);
        CMT2300A_SetFrequencyStep(0);
    }
    CMT2300A_SetFrequencyChannel(0);
    apply_rbw_hz(50000); // Aim for 50 kHz RBW per requirements
    CMT2300A_ClearInterruptFlags();
    CMT2300A_GoRx();
}

bool SweepEngine::perform_sweep() {
    if (!ready_) return false;
    uint32_t t_start = time_us_32();

    if (!has_hw_) {
        // Demo mode synthetic spectrum trace (smooth noise floor + simulated carrier near 433.92 / 145.5 MHz)
        ++demo_phase_;
        int8_t max_r = -128;
        double max_f = start_mhz_;
        double step = span_mhz() / static_cast<double>(SPECTRUM_NUM_POINTS - 1);
        for (size_t i = 0; i < SPECTRUM_NUM_POINTS; ++i) {
            double f = start_mhz_ + static_cast<double>(i) * step;
            uint32_t h = static_cast<uint32_t>(i * 1103515245U + demo_phase_ * 12345U);
            int noise = -108 + static_cast<int>((h >> 24) & 0x05U);
            // Synthetic demo peaks at 145.5 MHz and 433.92 MHz
            double d1 = (f - 145.500) / 0.12;
            double d2 = (f - 433.920) / 0.15;
            int sig1 = static_cast<int>(58.0 * std::exp(-d1 * d1));
            int sig2 = static_cast<int>(65.0 * std::exp(-d2 * d2));
            int val = std::clamp(noise + std::max(sig1, sig2), -120, -25);
            rssi_dbm_[i] = static_cast<int8_t>(val);
            if (rssi_dbm_[i] > max_r) {
                max_r = rssi_dbm_[i];
                max_f = f;
            }
        }
        peak_dbm_ = max_r;
        peak_freq_mhz_ = max_f;
        sleep_ms(50); // ~18 FPS in demo mode
    } else {
        int8_t max_r = -128;
        double max_f = start_mhz_;
        if (use_fast_hopping_) {
            if (CMT2300A_GetChipStatus() != CMT2300A_STA_RX) {
                CMT2300A_GoStby();
                CMT2300A_GoRx();
                sleep_us(300);
            }
            for (size_t i = 0; i < SPECTRUM_NUM_POINTS; ++i) {
                CMT2300A_SetFrequencyChannel(static_cast<uint8_t>(i));
                sleep_us(dwell_us_);
                int8_t r = read_safe_rssi();
                if (r <= -120) {
                    sleep_us(60);
                    r = read_safe_rssi();
                    if (r <= -120) r = (i > 0) ? rssi_dbm_[i - 1] : -108;
                }
                rssi_dbm_[i] = r;
                if (r > max_r) {
                    max_r = r;
                    max_f = start_mhz_ + static_cast<double>(i) * actual_step_mhz_;
                }
            }
        } else {
            double step = span_mhz() / static_cast<double>(SPECTRUM_NUM_POINTS - 1);
            for (size_t i = 0; i < SPECTRUM_NUM_POINTS; ++i) {
                double f = start_mhz_ + static_cast<double>(i) * step;
                CMT2300A_GoStby();
                apply_base_pll_freq(f);
                CMT2300A_ClearInterruptFlags();
                CMT2300A_GoRx();
                uint32_t t_rx = time_us_32();
                while (CMT2300A_GetChipStatus() != CMT2300A_STA_RX && (time_us_32() - t_rx) < 800) {
                    sleep_us(10);
                }
                sleep_us(dwell_us_);
                int8_t r = read_safe_rssi();
                if (r <= -120) {
                    sleep_us(60);
                    r = read_safe_rssi();
                    if (r <= -120) r = (i > 0) ? rssi_dbm_[i - 1] : -108;
                }
                rssi_dbm_[i] = r;
                if (r > max_r) {
                    max_r = r;
                    max_f = f;
                }
            }
        }
        peak_dbm_ = max_r;
        peak_freq_mhz_ = max_f;
    }

    uint32_t t_end = time_us_32();
    if (last_frame_us_ != 0) {
        uint32_t dt = t_end - last_frame_us_;
        if (dt > 0) {
            float inst_fps = 1000000.0f / static_cast<float>(dt);
            actual_fps_ = actual_fps_ * 0.8f + inst_fps * 0.2f;
        }
    }
    last_frame_us_ = t_end;
    (void)t_start;

    // Keep FPS >= 5: trim dwell or widen RBW only if FPS dips below 5.0
    if (has_hw_ && actual_fps_ < 5.0f) {
        if (dwell_us_ > 150) {
            dwell_us_ -= 50;
        } else if (active_rbw_hz_ == 50000) {
            apply_rbw_hz(100000);
        }
    }
    return true;
}

} // namespace vfo
