#include "model/tuning_model.h"
#include <algorithm>

namespace vfo {

const ZoomSpec TuningModel::ZOOM_LEVELS[TuningModel::ZOOM_COUNT] = {
    { 510000000LL, 10000000LL, "10 MHz",  "10M"  },
    { 100000000LL,  1000000LL, "1 MHz",   "1M"   },
    {  10000000LL,   100000LL, "100 kHz", "100k" },
    {   1000000LL,    10000LL, "10 kHz",  "10k"  },
    {    100000LL,     1000LL, "1 kHz",   "1k"   },
    {     10000LL,      100LL, "100 Hz",  "100"  }
};

TuningModel::TuningModel() {
    configure_bands(true, true, false, 10000LL, 127000000LL);
    scroll_to_cursor();
}

void TuningModel::configure_bands(bool has_si5351, bool has_cmt2300a, bool demo_mode,
                                  int64_t si5351_min_hz, int64_t si5351_max_hz) {
    FreqBand raw[MAX_BANDS]{};
    int raw_n = 0;

    bool use_si  = has_si5351  || demo_mode;
    bool use_cmt = has_cmt2300a || demo_mode;

    if (use_si) {
        int64_t lo = std::max<int64_t>(10000LL, si5351_min_hz);
        int64_t hi = std::min<int64_t>(200000000LL, si5351_max_hz);
        if (lo <= hi) {
            raw[raw_n++] = { lo, hi };
        }
    }

    if (use_cmt) {
        raw[raw_n++] = { 127 * MHZ, 169 * MHZ };
        raw[raw_n++] = { 190 * MHZ, 339 * MHZ };
        raw[raw_n++] = { 380 * MHZ, 509 * MHZ };
    }

    // Sort raw intervals by low_hz
    for (int i = 0; i < raw_n; ++i) {
        for (int j = i + 1; j < raw_n; ++j) {
            if (raw[j].low_hz < raw[i].low_hz) {
                std::swap(raw[i], raw[j]);
            }
        }
    }

    // Merge overlapping or touching intervals
    band_count_ = 0;
    for (int i = 0; i < raw_n; ++i) {
        if (band_count_ == 0 || raw[i].low_hz > bands_[band_count_ - 1].high_hz) {
            bands_[band_count_++] = raw[i];
        } else if (raw[i].high_hz > bands_[band_count_ - 1].high_hz) {
            bands_[band_count_ - 1].high_hz = raw[i].high_hz;
        }
    }

    if (band_count_ == 0) {
        bands_[band_count_++] = { 10000LL, 509 * MHZ };
    }

    if (!is_in_bands(rx_hz)) {
        rx_hz = snap_to_bands(rx_hz, 1);
        if (split_mode == SplitMode::OFF) tx_hz = rx_hz;
        scroll_to_cursor();
    }
}

bool TuningModel::is_in_bands(int64_t hz) const {
    for (int i = 0; i < band_count_; ++i) {
        if (hz >= bands_[i].low_hz && hz <= bands_[i].high_hz) return true;
    }
    return false;
}

int64_t TuningModel::snap_to_bands(int64_t target_hz, int direction) const {
    if (band_count_ == 0) return target_hz;
    if (direction >= 0) {
        for (int i = 0; i < band_count_; ++i) {
            if (target_hz <= bands_[i].high_hz) {
                return std::max(bands_[i].low_hz, target_hz);
            }
        }
        return bands_[band_count_ - 1].high_hz;
    } else {
        for (int i = band_count_ - 1; i >= 0; --i) {
            if (target_hz >= bands_[i].low_hz) {
                return std::min(bands_[i].high_hz, target_hz);
            }
        }
        return bands_[0].low_hz;
    }
}

void TuningModel::set_frequency_clamped(int64_t hz) {
    rx_hz = snap_to_bands(hz, 1);
    if (split_mode == SplitMode::OFF) {
        tx_hz = rx_hz;
    }
    scroll_to_cursor();
}

void TuningModel::scroll_to_cursor() {
    int64_t span = visible_span_hz();
    int64_t half = span / 2;
    int64_t left = view_left_hz();
    int64_t right = view_right_hz();
    int64_t shift = std::max<int64_t>(1LL, span / 10);

    if (rx_hz > right) {
        int64_t n = (rx_hz - right + shift - 1) / shift;
        view_center_hz += n * shift;
    } else if (rx_hz < left) {
        int64_t n = (left - rx_hz + shift - 1) / shift;
        view_center_hz -= n * shift;
    }
    view_center_hz = std::clamp(view_center_hz, VIEW_MIN_HZ + half, VIEW_MAX_HZ - half);
}

void TuningModel::zoom(int delta) {
    if (tx_locked() && !tx_tuning_ok) return;
    if (delta > 0 && adj_mode == AdjustmentMode::NORMAL && zoom_level == ZOOM_COUNT - 1) {
        adj_mode = AdjustmentMode::FINE;
        return;
    }
    if (delta < 0 && adj_mode == AdjustmentMode::FINE) {
        adj_mode = AdjustmentMode::NORMAL;
        return;
    }
    int next_level = std::clamp(zoom_level + delta, 0, ZOOM_COUNT - 1);
    if (next_level == zoom_level) return;

    int64_t old_span = visible_span_hz();
    int64_t left = view_left_hz();
    zoom_level = next_level;
    int64_t span = visible_span_hz();
    int64_t half = span / 2;

    // Keep normalized horizontal cursor ratio unchanged
    int64_t new_left = rx_hz - ((rx_hz - left) * span + old_span / 2) / old_span;
    view_center_hz = std::clamp(new_left + half, VIEW_MIN_HZ + half, VIEW_MAX_HZ - half);
    scroll_to_cursor();
}

void TuningModel::cycle_adjustment_mode() {
    if (tx_locked() && !tx_tuning_ok) return;
    if (adj_mode == AdjustmentMode::XIT) {
        adj_mode = AdjustmentMode::RIT;
    } else {
        adj_mode = AdjustmentMode::XIT;
    }
}

void TuningModel::adjust_trim(int32_t delta_hz) {
    if (tx_locked() && !tx_tuning_ok) return;
    if (adj_mode == AdjustmentMode::RIT) {
        rit_hz = std::clamp<int32_t>(rit_hz + delta_hz, -TRIM_LIMIT_HZ, TRIM_LIMIT_HZ);
    } else if (adj_mode == AdjustmentMode::XIT) {
        xit_hz = std::clamp<int32_t>(xit_hz + delta_hz, -TRIM_LIMIT_HZ, TRIM_LIMIT_HZ);
    }
}

void TuningModel::reset_active_trim() {
    if (tx_locked() && !tx_tuning_ok) return;
    if (adj_mode == AdjustmentMode::RIT) rit_hz = 0;
    else if (adj_mode == AdjustmentMode::XIT) xit_hz = 0;
}

void TuningModel::reset_fine_digits() {
    if (tx_locked() && !tx_tuning_ok) return;

    if (split_edit && cand_fine) {
        if (tx_locked()) return;
        int64_t target = (cand_tx_hz / 100LL) * 100LL;
        if (!is_in_bands(target)) return;
        if (cand_mode == SplitMode::OFF && target != cand_tx_hz) {
            cand_mode = last_split_mode;
        }
        cand_tx_hz = target;
        return;
    }

    if (adj_mode != AdjustmentMode::FINE) return;
    int64_t eff_rem = effective_operating_hz() % 100LL;
    if (eff_rem < 0) eff_rem += 100LL;
    int64_t target = rx_hz - eff_rem;
    if (!is_in_bands(target)) return;

    if (split_mode == SplitMode::LINKED) {
        int64_t next_tx = target + (tx_hz - rx_hz);
        if (!is_in_bands(next_tx)) return;
        tx_hz = next_tx;
    } else if (split_mode == SplitMode::OFF) {
        tx_hz = target;
    }
    rx_hz = target;
    scroll_to_cursor();
}

void TuningModel::tune(int steps) {
    if (steps == 0) return;

    // 1. Split Edit mode tuning
    if (split_edit) {
        if (tx_locked()) return;
        int dir = (steps > 0) ? 1 : -1;
        int count = (steps > 0) ? steps : -steps;
        int64_t step = cand_fine ? 1LL : ZOOM_LEVELS[cand_zoom].step_hz;
        for (int k = 0; k < count; ++k) {
            int64_t next_f = snap_to_bands(cand_tx_hz + dir * step, dir);
            if (cand_mode == SplitMode::OFF && next_f != cand_tx_hz) {
                cand_mode = last_split_mode;
            }
            cand_tx_hz = next_f;
        }
        return;
    }

    if (tx_locked() && !tx_tuning_ok) return;

    // 2. RIT / XIT trim tuning (1 Hz per step)
    if (in_trim_mode()) {
        adjust_trim(steps);
        return;
    }

    // 3. Main RX (and linked/off TX) tuning
    int dir = (steps > 0) ? 1 : -1;
    int count = (steps > 0) ? steps : -steps;
    int64_t step = step_size_hz();

    for (int k = 0; k < count; ++k) {
        int64_t target = rx_hz + dir * step;

        if (split_mode == SplitMode::LINKED) {
            int64_t delta = tx_hz - rx_hz;
            // Compute valid RX intervals where both rx and rx + delta lie inside bands_
            FreqBand valid_rx[MAX_BANDS * MAX_BANDS];
            int vn = 0;
            for (int i = 0; i < band_count_; ++i) {
                for (int j = 0; j < band_count_; ++j) {
                    int64_t lo = std::max(bands_[i].low_hz,  bands_[j].low_hz  - delta);
                    int64_t hi = std::min(bands_[i].high_hz, bands_[j].high_hz - delta);
                    if (lo <= hi && vn < MAX_BANDS * MAX_BANDS) {
                        valid_rx[vn++] = { lo, hi };
                    }
                }
            }
            if (vn == 0) break;

            // Sort valid_rx by low_hz
            for (int i = 0; i < vn; ++i) {
                for (int j = i + 1; j < vn; ++j) {
                    if (valid_rx[j].low_hz < valid_rx[i].low_hz) std::swap(valid_rx[i], valid_rx[j]);
                }
            }

            int64_t chosen = rx_hz;
            bool found = false;
            if (dir > 0) {
                for (int i = 0; i < vn; ++i) {
                    if (target <= valid_rx[i].high_hz) {
                        chosen = std::max(valid_rx[i].low_hz, target);
                        found = true;
                        break;
                    }
                }
            } else {
                for (int i = vn - 1; i >= 0; --i) {
                    if (target >= valid_rx[i].low_hz) {
                        chosen = std::min(valid_rx[i].high_hz, target);
                        found = true;
                        break;
                    }
                }
            }
            if (!found) continue;
            rx_hz = chosen;
            tx_hz = rx_hz + delta;
        } else {
            rx_hz = snap_to_bands(target, dir);
            if (split_mode == SplitMode::OFF) {
                tx_hz = rx_hz;
            }
        }
    }

    scroll_to_cursor();
}

void TuningModel::begin_split() {
    if (tx_locked()) return;
    split_edit = true;
    cand_tx_hz = tx_hz;
    cand_mode  = split_mode;
    cand_zoom  = 4; // 1 kHz step
    cand_fine  = false;
}

void TuningModel::cancel_split() {
    split_edit = false;
    cand_fine  = false;
}

void TuningModel::cycle_split_candidate() {
    if (!split_edit || tx_locked()) return;
    switch (cand_mode) {
        case SplitMode::OFF:         cand_mode = SplitMode::INDEPENDENT; break;
        case SplitMode::INDEPENDENT: cand_mode = SplitMode::LINKED;      break;
        case SplitMode::LINKED:      cand_mode = SplitMode::OFF;         break;
    }
}

void TuningModel::toggle_split_fine() {
    if (!split_edit || tx_locked()) return;
    cand_fine = !cand_fine;
}

void TuningModel::zoom_split(int delta) {
    if (!split_edit || tx_locked()) return;
    if (delta > 0) {
        if (!cand_fine && cand_zoom == ZOOM_COUNT - 1) {
            cand_fine = true;
            return;
        }
    } else if (delta < 0) {
        if (cand_fine) {
            cand_fine = false;
            return;
        }
    }
    if (!cand_fine) {
        cand_zoom = std::clamp(cand_zoom + delta, 0, ZOOM_COUNT - 1);
    }
}

void TuningModel::commit_split() {
    if (!split_edit || tx_locked()) return;
    SplitMode mode = cand_mode;
    if (mode != SplitMode::OFF) {
        last_split_mode = mode;
    }
    // Linked split with zero offset collapses cleanly to OFF
    if (mode == SplitMode::LINKED && cand_tx_hz == rx_hz) {
        mode = SplitMode::OFF;
    }
    split_mode = mode;
    tx_hz = (mode == SplitMode::OFF) ? rx_hz : cand_tx_hz;
    split_edit = false;
    cand_fine  = false;
}

} // namespace vfo
