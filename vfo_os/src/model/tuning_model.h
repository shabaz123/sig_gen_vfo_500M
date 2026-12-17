#pragma once

#include <cstdint>
#include "drivers/si5351_solver.h"

namespace vfo {

enum class SplitMode : uint8_t {
    OFF         = 0,
    INDEPENDENT = 1,
    LINKED      = 2
};

enum class AdjustmentMode : uint8_t {
    NORMAL = 0,
    FINE   = 1,
    XIT    = 2,
    RIT    = 3
};

struct FreqBand {
    int64_t low_hz  = 0;
    int64_t high_hz = 0;
};

struct ZoomSpec {
    int64_t     span_hz;
    int64_t     step_hz;
    const char* label;
    const char* short_label;
};

class TuningModel {
public:
    static constexpr int64_t MHZ           = 1000000LL;
    static constexpr int64_t VIEW_MIN_HZ   = 0LL;
    static constexpr int64_t VIEW_MAX_HZ   = 510000000LL;
    static constexpr int64_t DEFAULT_HZ    = 160000000LL;
    static constexpr int32_t TRIM_LIMIT_HZ = 10000;
    static constexpr int     ZOOM_COUNT    = 6;
    static constexpr int     MAX_BANDS     = 6;

    static const ZoomSpec ZOOM_LEVELS[ZOOM_COUNT];

    TuningModel();

    // Rebuilds allowed operating bands based on hardware presence and Si5351A limits
    void configure_bands(bool has_si5351, bool has_cmt2300a, bool demo_mode,
                         int64_t si5351_min_hz, int64_t si5351_max_hz);

    int band_count() const { return band_count_; }
    const FreqBand* bands() const { return bands_; }
    int64_t min_allowed_hz() const { return band_count_ > 0 ? bands_[0].low_hz : 10000LL; }
    int64_t max_allowed_hz() const { return band_count_ > 0 ? bands_[band_count_ - 1].high_hz : 509000000LL; }

    bool is_in_bands(int64_t hz) const;
    int64_t snap_to_bands(int64_t target_hz, int direction) const;

    // Live operating state
    int64_t        rx_hz          = DEFAULT_HZ;
    int64_t        tx_hz          = DEFAULT_HZ;
    int32_t        rit_hz         = 0;
    int32_t        xit_hz         = 0;
    PowerLevel     power_level    = PowerLevel::HIGH;
    SplitMode      split_mode     = SplitMode::OFF;
    SplitMode      last_split_mode = SplitMode::INDEPENDENT;
    AdjustmentMode adj_mode       = AdjustmentMode::NORMAL;

    bool           line_tx        = false;
    bool           tx_tuning_ok   = true;
    bool           output_on      = false;
    bool           tx_locked() const { return line_tx && output_on; }

    // Ruler / zoom state
    int            zoom_level     = 2; // Default 10 MHz span / 100 kHz step
    int64_t        view_center_hz = DEFAULT_HZ;

    // Split popup draft state
    bool           split_edit     = false;
    int64_t        cand_tx_hz     = DEFAULT_HZ;
    SplitMode      cand_mode      = SplitMode::OFF;
    int            cand_zoom      = 4; // 1 kHz step
    bool           cand_fine      = false;

    // Computed properties
    int64_t visible_span_hz() const { return ZOOM_LEVELS[zoom_level].span_hz; }
    int64_t step_size_hz() const {
        return (adj_mode == AdjustmentMode::FINE) ? 1LL : ZOOM_LEVELS[zoom_level].step_hz;
    }
    int64_t view_left_hz() const { return view_center_hz - visible_span_hz() / 2; }
    int64_t view_right_hz() const { return view_left_hz() + visible_span_hz(); }

    int64_t effective_rx_hz() const { return rx_hz + rit_hz; }
    int64_t effective_tx_hz() const { return tx_hz + xit_hz; }
    int64_t effective_operating_hz() const {
        return line_tx ? effective_tx_hz() : effective_rx_hz();
    }

    bool in_trim_mode() const {
        return adj_mode == AdjustmentMode::RIT || adj_mode == AdjustmentMode::XIT;
    }

    // Operations
    void set_frequency_clamped(int64_t hz);
    void scroll_to_cursor();
    void zoom(int delta);
    void cycle_adjustment_mode();
    void tune(int steps);
    void adjust_trim(int32_t delta_hz);
    void reset_active_trim();
    void reset_fine_digits();

    // Split popup operations
    void begin_split();
    void cancel_split();
    void cycle_split_candidate();
    void toggle_split_fine();
    void zoom_split(int delta);
    void commit_split();

private:
    FreqBand bands_[MAX_BANDS]{};
    int      band_count_ = 0;
};

} // namespace vfo
