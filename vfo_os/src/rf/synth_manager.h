#pragma once

#include <cstdint>
#include "hal/hw_probe.h"
#include "drivers/si5351.h"
#include "rf/synth_math.h"

namespace vfo {

class SynthManager {
public:
    void init(const HardwareCapabilities& caps, const ConfigValues& cfg);

    // Evaluates full signal chain and updates Si5351A / CMT2300A hardware (break-before-make)
    SynthChainResult update(const TuningModel& tuning,
                            const IfProfileManager& if_mgr,
                            const ConfigValues& cfg);

    // Periodic tick for TX_SETTLE blanking window completion
    void tick(uint32_t now_ms, const TuningModel& tuning,
              const IfProfileManager& if_mgr, const ConfigValues& cfg);

    // Notify when TX/RX line flips so TX_SETTLE blanking timer starts if configured
    void notify_tx_line_transition(uint32_t now_ms, const ConfigValues& cfg);

    // Hard inhibit triggered by SW4 "TURN OFF" on OUT OF RANGE popup (overrides EXT/ALWAYS ON until cleared)
    void set_fault_inhibit(bool inhibit) { fault_inhibit_ = inhibit; }
    bool fault_inhibit() const { return fault_inhibit_; }

    // Stops VFO RF output cleanly before entering Spectrum View; marks CMT2300A TX config dirty
    void suspend_for_spectrum(const ConfigValues& cfg);

    // Live Oscillator Calibration Override Mode (used by Calibration Screen)
    void enter_calibration_mode(ActiveSynth target, int64_t ref_freq_hz, int32_t cal_ppb,
                                bool rf_on, const ConfigValues& cfg);
    void exit_calibration_mode();
    bool in_calibration_mode() const { return cal_mode_active_; }

    const SynthChainResult& last_result() const { return last_result_; }

private:
    void ensure_cmt_vfo_configured();
    void set_cmt_vfo_freq_and_power(int64_t freq_hz, int32_t cal_ppb, PowerLevel power, bool tx_enable);
    void set_cmt_standby();
    void update_aux_output(const ConfigValues& cfg, bool vfo_rf_active);

    HardwareCapabilities caps_{};
    Si5351Driver         si5351_{};
    SynthChainResult     last_result_{};

    bool        cmt_vfo_configured_ = false;
    bool        cmt_tx_enabled_     = false;
    int64_t     last_cmt_hz_        = 0;
    int32_t     last_cmt_cal_       = 0;
    PowerLevel  last_cmt_pwr_       = PowerLevel::HIGH;

    ActiveSynth hw_active_synth_    = ActiveSynth::NONE;
    bool        fault_inhibit_      = false;
    bool        settling_           = false;
    uint32_t    settle_deadline_ms_ = 0;

    bool        cal_mode_active_    = false;
};

} // namespace vfo
