#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <cstddef>
#include "cmt2300a.h"

namespace radio {

constexpr size_t MAX_SWEEP_POINTS = 284;

enum class RbwMode {
    AUTO,
    MANUAL
};

struct SweepConfig {
    double start_freq_mhz = 428.920;
    double stop_freq_mhz  = 438.920;
    uint16_t num_points   = 142; // Fits 284 screen width (2 px per bin)
    uint32_t dwell_us     = 400; // Settling delay per point in microseconds
};

class SweepEngine {
public:
    SweepEngine();

    // Initialization
    bool init();
    bool is_ready() const { return ready_; }
    const char* error_message() const { return error_msg_; }

    // Configuration
    bool set_frequency_range(double start_mhz, double stop_mhz);
    bool set_center_span(double center_mhz, double span_mhz);
    bool set_points(uint16_t points);
    bool set_dwell_us(uint32_t dwell_us);
    void set_running(bool run) { running_ = run; }
    void set_force_pll(bool force_pll);
    bool force_pll() const { return force_pll_; }
    bool is_fast_hopping_active() const { return use_fast_hopping_ && !force_pll_; }

    // Resolution Bandwidth (RBW)
    RbwMode rbw_mode() const { return rbw_mode_; }
    uint32_t active_rbw_hz() const { return active_rbw_hz_; }
    uint32_t manual_rbw_hz() const { return manual_rbw_hz_; }
    void set_rbw_auto();
    bool set_rbw_manual(uint32_t rbw_hz);
    static uint32_t calculate_auto_rbw(double span_hz, uint16_t num_points);

    const SweepConfig& config() const { return config_; }
    double center_freq_mhz() const { return (config_.start_freq_mhz + config_.stop_freq_mhz) / 2.0; }
    double span_mhz() const { return config_.stop_freq_mhz - config_.start_freq_mhz; }
    bool is_running() const { return running_; }

    // Diagnostic readouts
    uint8_t chip_status() const { return CMT2300A_GetChipStatus(); }
    const char* chip_status_str() const;
    uint8_t raw_rssi_code() const { return CMT2300A_GetRssiCode(); }
    uint8_t raw_rssi_dbm_reg() const { return CMT2300A_ReadReg(CMT2300A_CUS_RSSI_DBM); }
    int current_rssi_dbm() const { return CMT2300A_GetRssiDBm(); }

    // Sweep execution
    // Returns true when a full sweep was completed
    bool perform_sweep();

    // Results
    const int8_t* rssi_data() const { return rssi_dbm_; }
    uint16_t point_count() const { return config_.num_points; }
    int8_t peak_dbm() const { return peak_dbm_; }
    double peak_freq_mhz() const { return peak_freq_mhz_; }
    float actual_fps() const { return actual_fps_; }
    uint32_t last_sweep_time_us() const { return last_sweep_time_us_; }

    // Manual PLL Frequency tuning
    bool apply_base_pll_freq(double f_rf_mhz);

private:
    bool valid_freq(double f) const;
    void configure_sweep_mode();
    void update_rbw();
    bool apply_rbw_hz(uint32_t rbw_hz);

    SweepConfig config_;
    int8_t rssi_dbm_[MAX_SWEEP_POINTS];
    int8_t peak_dbm_ = -128;
    double peak_freq_mhz_ = 0.0;
    float actual_fps_ = 0.0f;
    uint32_t last_sweep_time_us_ = 0;
    uint32_t last_frame_timestamp_ = 0;

    bool ready_ = false;
    bool running_ = true;
    bool force_pll_ = false;
    bool use_fast_hopping_ = false;
    uint8_t fh_offset_ = 0;
    double actual_step_mhz_ = 0.0;
    const char* error_msg_ = "OK";

    RbwMode rbw_mode_ = RbwMode::AUTO;
    uint32_t active_rbw_hz_ = 50000;
    uint32_t manual_rbw_hz_ = 50000;
};

} // namespace radio
