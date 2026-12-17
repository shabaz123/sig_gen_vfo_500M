#pragma once

#include <cstdint>
#include <cstddef>

namespace vfo {

constexpr size_t SPECTRUM_NUM_POINTS = 142; // 2 px per bin across 284 px TFT

class SweepEngine {
public:
    SweepEngine();

    bool init(bool has_cmt2300a);
    void stop();

    // Sets center & span (snapping center across CMT2300A band gaps if stepped via encoder/SW5/SW6)
    void set_center_span_mhz(double center_mhz, double span_mhz, int step_dir = 1);
    void step_center_mhz(double delta_mhz);

    double center_mhz() const { return (start_mhz_ + stop_mhz_) * 0.5; }
    double start_mhz() const { return start_mhz_; }
    double stop_mhz() const { return stop_mhz_; }
    double span_mhz() const { return stop_mhz_ - start_mhz_; }
    uint32_t active_rbw_hz() const { return active_rbw_hz_; }
    float actual_fps() const { return actual_fps_; }

    const int8_t* rssi_dbm() const { return rssi_dbm_; }
    int8_t peak_dbm() const { return peak_dbm_; }
    double peak_freq_mhz() const { return peak_freq_mhz_; }
    bool has_hardware() const { return has_hw_; }

    // Runs one sweep frame (real CMT2300A RX sweep or synthetic demo trace in Demo Mode)
    bool perform_sweep();

private:
    bool apply_base_pll_freq(double f_rf_mhz);
    void configure_sweep_mode();
    void apply_rbw_hz(uint32_t rbw_hz);

    bool     has_hw_              = false;
    bool     ready_               = false;
    bool     use_fast_hopping_    = false;
    uint8_t  fh_offset_           = 0;
    double   actual_step_mhz_     = 0.0;

    double   start_mhz_           = 430.000;
    double   stop_mhz_            = 440.000;
    uint32_t dwell_us_            = 350;
    uint32_t active_rbw_hz_       = 50000; // Target 50 kHz RBW per requirements

    int8_t   rssi_dbm_[SPECTRUM_NUM_POINTS]{};
    int8_t   peak_dbm_            = -120;
    double   peak_freq_mhz_       = 435.0;
    float    actual_fps_          = 8.0f;
    uint32_t last_frame_us_       = 0;
    uint32_t demo_phase_          = 0;
};

} // namespace vfo
