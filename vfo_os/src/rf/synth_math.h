#pragma once

#include <cstdint>
#include <cmath>
#include <algorithm>
#include "drivers/si5351_solver.h"
#include "model/tuning_model.h"
#include "model/if_profile_model.h"
#include "model/config_engine.h"

namespace vfo {

enum class ActiveSynth : uint8_t {
    NONE         = 0,
    SI5351A      = 1,
    CMT2300A     = 2,
    OUT_OF_RANGE = 3
};

struct Cmt2300PllPlan {
    bool     valid    = false;
    uint32_t divider  = 0;
    uint8_t  divx     = 0;
    uint8_t  vco_bank = 0;
    uint8_t  paldo    = 0;
    uint8_t  n        = 0;
    uint32_t k        = 0; // 20-bit fractional numerator (0..1048575)
    double   actual_hz = 0.0;
};

class Cmt2300Solver {
public:
    static constexpr double XTAL_HZ = 26000000.0;

    // Checks nominal VFO CMT2300A operating bands (Bands 5, 4/3, 2; omitting 759-1019 MHz per spec)
    static bool is_in_vfo_bands(int64_t freq_hz) {
        return (freq_hz >= 127000000LL && freq_hz <= 169000000LL) ||
               (freq_hz >= 190000000LL && freq_hz <= 339000000LL) ||
               (freq_hz >= 380000000LL && freq_hz <= 509000000LL);
    }

    // Solves AN199 PLL register values (allowing hardware margin 126..170, 189..340, 379..510 MHz
    // so calibration ppb adjustments at band edges never fail)
    static Cmt2300PllPlan solve(int64_t target_hz, int32_t cal_ppb = 0) {
        Cmt2300PllPlan plan{};
        double adj_hz = static_cast<double>(target_hz) * (1.0 + static_cast<double>(cal_ppb) * 1e-9);
        double f_mhz = adj_hz * 1e-6;

        if (f_mhz >= 379.0 && f_mhz <= 510.0) {
            plan.divider = 4;
            plan.divx    = 1;
        } else if (f_mhz >= 252.0 && f_mhz <= 340.0) {
            plan.divider = 6;
            plan.divx    = 5;
        } else if (f_mhz >= 189.0 && f_mhz < 252.0) {
            plan.divider = 8;
            plan.divx    = 2;
        } else if (f_mhz >= 126.0 && f_mhz <= 170.0) {
            plan.divider = 12;
            plan.divx    = 3;
        } else {
            return plan;
        }

        double f_vco = f_mhz * static_cast<double>(plan.divider);
        plan.vco_bank = (f_vco < 1680.0) ? 6 : 1;
        plan.paldo    = (f_mhz >= 500.0) ? 0x80 : 0x00;

        double nk = (adj_hz * static_cast<double>(plan.divider)) / XTAL_HZ;
        uint32_t n = static_cast<uint32_t>(std::floor(nk));
        double frac = nk - static_cast<double>(n);
        uint32_t k = static_cast<uint32_t>(std::llround(frac * 1048576.0));
        if (k >= 1048576U) {
            ++n;
            k -= 1048576U;
        }

        plan.valid     = true;
        plan.n         = static_cast<uint8_t>(n & 0xFFU);
        plan.k         = k;
        plan.actual_hz = (XTAL_HZ * (static_cast<double>(n) + static_cast<double>(k) / 1048576.0)) /
                         static_cast<double>(plan.divider);
        return plan;
    }
};

struct SynthChainResult {
    int64_t     operating_hz = 0; // Displayed RX+RIT or TX+XIT
    int         profile_slot = 0; // Matched IF profile slot (0 = DEFAULT)
    int64_t     vfo_lo_hz    = 0; // After IF conversion
    int64_t     synth_hz     = 0; // After OUTPUT_MULT (MULT * vfo_lo_hz)
    ActiveSynth target_synth = ActiveSynth::NONE;
    bool        in_range     = false;
};

class SynthChainPlanner {
public:
    static SynthChainResult evaluate(const TuningModel& tuning,
                                     const IfProfileManager& if_mgr,
                                     const ConfigValues& cfg,
                                     bool has_si5351,
                                     bool has_cmt2300a,
                                     bool demo_mode) {
        SynthChainResult res{};
        res.operating_hz = tuning.effective_operating_hz();
        res.profile_slot = if_mgr.lookup_slot(res.operating_hz);
        const IfProfile& prof = if_mgr.profile(res.profile_slot);
        const IfConversion& conv = tuning.line_tx ? prof.tx : prof.rx;

        res.vfo_lo_hz = IfProfileManager::compute_vfo_hz(res.operating_hz, conv);
        int64_t mult = std::clamp<int64_t>(cfg.output_multiplier, 1, 4);
        res.synth_hz = res.vfo_lo_hz * mult;

        if (res.vfo_lo_hz <= 0 || res.synth_hz <= 0) {
            res.target_synth = ActiveSynth::OUT_OF_RANGE;
            res.in_range = false;
            return res;
        }

        bool use_si  = has_si5351  || demo_mode;
        bool use_cmt = has_cmt2300a || demo_mode;

        // Priority 1: Si5351A when synth_hz falls within [si5351_min_hz .. si5351_max_hz]
        if (use_si && res.synth_hz >= cfg.si5351_min_hz && res.synth_hz <= cfg.si5351_max_hz) {
            Si5351Plan sp = Si5351Solver::solve(res.synth_hz, cfg.si5351_xtal_hz, cfg.si5351_cal_ppb);
            if (sp.valid) {
                res.target_synth = ActiveSynth::SI5351A;
                res.in_range = true;
                return res;
            }
        }

        // Priority 2: CMT2300A when synth_hz falls within supported CMT2300A bands
        if (use_cmt && Cmt2300Solver::is_in_vfo_bands(res.synth_hz)) {
            Cmt2300PllPlan cp = Cmt2300Solver::solve(res.synth_hz, cfg.cmt2300_cal_ppb);
            if (cp.valid) {
                res.target_synth = ActiveSynth::CMT2300A;
                res.in_range = true;
                return res;
            }
        }

        res.target_synth = ActiveSynth::OUT_OF_RANGE;
        res.in_range = false;
        return res;
    }
};

} // namespace vfo
