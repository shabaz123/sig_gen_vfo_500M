#pragma once

#include <cstdint>
#include <cmath>

namespace vfo {

enum class PowerLevel : uint8_t {
    LOW  = 0, // 'L' -> Si5351: 2 mA, CMT2300A: -10 dBm
    MED  = 1, // 'M' -> Si5351: 4 mA, CMT2300A: +13 dBm
    HIGH = 2  // 'H' -> Si5351: 8 mA, CMT2300A: +20 dBm
};

inline char power_to_char(PowerLevel p) {
    switch (p) {
        case PowerLevel::LOW:  return 'L';
        case PowerLevel::MED:  return 'M';
        case PowerLevel::HIGH: return 'H';
    }
    return 'H';
}

inline PowerLevel char_to_power(char c) {
    if (c == 'L' || c == 'l') return PowerLevel::LOW;
    if (c == 'M' || c == 'm') return PowerLevel::MED;
    return PowerLevel::HIGH;
}

// Pure portable Si5351A PLL + MultiSynth solver (10 kHz .. 200 MHz)
struct Si5351Plan {
    bool     valid       = false;
    uint32_t pll_a       = 0;       // Integer feedback multiplier (15..90)
    uint32_t pll_b       = 0;       // Numerator (0..1048574)
    uint32_t pll_c       = 1048575; // Denominator (1..1048575)
    uint32_t ms_div      = 0;       // Even integer MultiSynth divider (4, 6, 8..900)
    uint8_t  r_div_exp   = 0;       // Output R divider exponent 0..7 (R = 1 << r_div_exp)
    bool     div_by_4    = false;   // True when ms_div == 4 (150..200 MHz)

    // Encoded 8-byte Si5351 parameter blocks for PLL and MultiSynth
    uint8_t  pll_regs[8]{};
    uint8_t  ms_regs[8]{};

    // Actual synthesized output frequency in Hz (given calibrated crystal)
    double   actual_hz   = 0.0;
};

class Si5351Solver {
public:
    static constexpr int64_t HW_MIN_HZ = 10000;      // 10 kHz
    static constexpr int64_t HW_MAX_HZ = 200000000;  // 200 MHz
    static constexpr uint32_t PLL_DENOM = 1048575;   // 2^20 - 1

    static void pack_params(uint32_t a, uint32_t b, uint32_t c, uint8_t r_div_exp, bool div_by_4, uint8_t out[8]) {
        uint32_t p1 = 0, p2 = 0, p3 = 1;
        if (div_by_4) {
            p1 = 0;
            p2 = 0;
            p3 = 1;
        } else {
            uint64_t floor_128b_c = (128ULL * b) / c;
            p1 = static_cast<uint32_t>(128ULL * a + floor_128b_c - 512ULL);
            p2 = static_cast<uint32_t>(128ULL * b - c * floor_128b_c);
            p3 = c;
        }

        uint8_t r_bits = static_cast<uint8_t>((r_div_exp & 0x07) << 4);
        uint8_t div4_bits = div_by_4 ? 0x0C : 0x00;

        out[0] = static_cast<uint8_t>((p3 >> 8) & 0xFF);
        out[1] = static_cast<uint8_t>(p3 & 0xFF);
        out[2] = static_cast<uint8_t>(((p1 >> 16) & 0x03) | r_bits | div4_bits);
        out[3] = static_cast<uint8_t>((p1 >> 8) & 0xFF);
        out[4] = static_cast<uint8_t>(p1 & 0xFF);
        out[5] = static_cast<uint8_t>(((p3 >> 12) & 0xF0) | ((p2 >> 16) & 0x0F));
        out[6] = static_cast<uint8_t>((p2 >> 8) & 0xFF);
        out[7] = static_cast<uint8_t>(p2 & 0xFF);
    }

    // Solves PLLA/PLLB + integer MultiSynth parameters for clean low-jitter output.
    // cal_ppb: crystal error in parts-per-billion (-200000 .. +200000).
    // Positive cal_ppb increases output frequency (consistent with live counter zero-beating).
    static Si5351Plan solve(int64_t target_hz, uint32_t nominal_xtal_hz = 25000000, int32_t cal_ppb = 0) {
        Si5351Plan plan{};
        if (target_hz < HW_MIN_HZ || target_hz > HW_MAX_HZ) {
            return plan;
        }
        if (nominal_xtal_hz != 25000000 && nominal_xtal_hz != 27000000) {
            nominal_xtal_hz = 25000000;
        }

        // Apply calibration compensation: positive cal_ppb nudges output upward
        double target_adj = static_cast<double>(target_hz) * (1.0 + static_cast<double>(cal_ppb) * 1e-9);
        if (target_adj < 8000.0) return plan;

        // 1. Choose R output divider (1, 2, 4, 8, 16, 32, 64, 128) so f_ms = target * R >= 700 kHz
        uint8_t r_exp = 0;
        double f_ms = target_adj;
        while (f_ms < 700000.0 && r_exp < 7) {
            f_ms *= 2.0;
            ++r_exp;
        }

        // 2. Choose even integer MultiSynth divider (4, 6, or 8..900) keeping VCO inside [600..900 MHz]
        // (Above 150 MHz up to 200 MHz, div = 4 gives VCO 600..800 MHz)
        uint32_t ms_div = 0;
        bool div4 = false;
        if (f_ms > 150000000.0) {
            ms_div = 4;
            div4 = true;
        } else if (f_ms > 112500000.0) {
            ms_div = 6;
        } else {
            // Pick largest even integer <= 900 that keeps VCO <= 900 MHz
            uint32_t max_div = static_cast<uint32_t>(std::floor(900000000.0 / f_ms));
            if (max_div > 900) max_div = 900;
            ms_div = max_div & ~1U; // force even
            if (ms_div < 8) ms_div = 8;
        }

        double f_vco = f_ms * static_cast<double>(ms_div);
        if (f_vco < 580000000.0 || f_vco > 920000000.0) {
            return plan;
        }

        // 3. Solve PLL feedback ratio: f_vco / nominal_xtal_hz = a + b / c
        double ratio = f_vco / static_cast<double>(nominal_xtal_hz);
        if (ratio < 15.0 || ratio > 90.0) {
            return plan;
        }

        uint32_t a = static_cast<uint32_t>(std::floor(ratio));
        double frac = ratio - static_cast<double>(a);
        uint32_t b = static_cast<uint32_t>(std::llround(frac * static_cast<double>(PLL_DENOM)));
        if (b >= PLL_DENOM) {
            b = 0;
            ++a;
        }

        plan.valid     = true;
        plan.pll_a     = a;
        plan.pll_b     = b;
        plan.pll_c     = PLL_DENOM;
        plan.ms_div    = ms_div;
        plan.r_div_exp = r_exp;
        plan.div_by_4  = div4;

        pack_params(a, b, PLL_DENOM, 0, false, plan.pll_regs);
        pack_params(ms_div, 0, 1, r_exp, div4, plan.ms_regs);

        double actual_vco = static_cast<double>(nominal_xtal_hz) *
                            (static_cast<double>(a) + static_cast<double>(b) / static_cast<double>(PLL_DENOM));
        plan.actual_hz = actual_vco / (static_cast<double>(ms_div) * static_cast<double>(1U << r_exp));
        return plan;
    }
};

} // namespace vfo
