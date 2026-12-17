#include "tuning_model/tuning_model.h"
#include <stdio.h>

namespace tft {

TuningController::TuningController() {
    clamp_view();
}

void TuningController::get_edges(int64_t& left, int64_t& right) const {
    left = state_.view_center_hz - state_.visible_span_hz / 2;
    right = left + state_.visible_span_hz;
}

void TuningController::clamp_view() {
    int64_t half = state_.visible_span_hz / 2;
    int64_t min_c = VIEW_MIN + half;
    int64_t max_c = VIEW_MAX - (state_.visible_span_hz - half);
    if (state_.view_center_hz < min_c) state_.view_center_hz = min_c;
    if (state_.view_center_hz > max_c) state_.view_center_hz = max_c;
}

int64_t TuningController::allowed(int64_t target, int direction) const {
    if (direction > 0) {
        for (size_t i = 0; i < NUM_BANDS; ++i) {
            if (target <= BANDS[i].max_hz) {
                return (target > BANDS[i].min_hz) ? target : BANDS[i].min_hz;
            }
        }
        return BANDS[NUM_BANDS - 1].max_hz;
    } else {
        for (int i = static_cast<int>(NUM_BANDS) - 1; i >= 0; --i) {
            if (target >= BANDS[i].min_hz) {
                return (target < BANDS[i].max_hz) ? target : BANDS[i].max_hz;
            }
        }
        return BANDS[0].min_hz;
    }
}

void TuningController::tune(int direction, int count) {
    if (direction == 0) return;
    int64_t step = state_.fine_mode ? FINE_STEP_HZ : ZOOM_LEVELS[state_.zoom_level].step_hz;
    for (int c = 0; c < count; ++c) {
        int64_t old_f = state_.frequency_hz;
        int64_t target = 0;
        if (!state_.fine_mode) {
            if (direction > 0) {
                target = ((old_f / step) + 1) * step;
            } else {
                target = ((old_f - 1) / step) * step;
            }
        } else {
            target = old_f + (direction > 0 ? step : -step);
        }
        state_.frequency_hz = allowed(target, direction);
        scroll_to_cursor();
    }
}

void TuningController::scroll_to_cursor() {
    int64_t left, right;
    get_edges(left, right);
    int64_t shift = (state_.visible_span_hz * 10) / 100; // 0.10
    if (shift < 1) shift = 1;
    if (state_.frequency_hz > right) {
        int64_t n = (state_.frequency_hz - right + shift - 1) / shift;
        state_.view_center_hz += n * shift;
    } else if (state_.frequency_hz < left) {
        int64_t n = (left - state_.frequency_hz + shift - 1) / shift;
        state_.view_center_hz -= n * shift;
    }
    clamp_view();
}

void TuningController::zoom(int delta) {
    int level = state_.zoom_level + delta;
    if (level < 0) level = 0;
    if (level >= static_cast<int>(NUM_ZOOM_LEVELS)) level = static_cast<int>(NUM_ZOOM_LEVELS) - 1;
    if (level == state_.zoom_level) return;

    int64_t left, right;
    get_edges(left, right);
    int64_t oldspan = state_.visible_span_hz;
    int64_t span = ZOOM_LEVELS[level].span_hz;

    // Keep cursor at the same normalized horizontal position
    int64_t newleft = state_.frequency_hz - ((state_.frequency_hz - left) * span + oldspan / 2) / oldspan;
    state_.zoom_level = level;
    state_.visible_span_hz = span;
    state_.view_center_hz = newleft + span / 2;
    clamp_view();
}

void TuningController::toggle_output() {
    state_.output_on = !state_.output_on;
}

void TuningController::toggle_fine() {
    state_.fine_mode = !state_.fine_mode;
}

void TuningController::set_frequency(int64_t hz) {
    state_.frequency_hz = allowed(hz, 1);
    scroll_to_cursor();
}

void TuningController::format_frequency(int64_t hz, char* text_buf, size_t text_sz, char* unit_buf, size_t unit_sz) {
    int64_t whole = hz / MHZ;
    int64_t fraction = hz % MHZ;
    if (fraction < 0) fraction = -fraction;
    snprintf(text_buf, text_sz, "%lld.%03lld %03lld", (long long)whole, (long long)(fraction / 1000), (long long)(fraction % 1000));
    snprintf(unit_buf, unit_sz, "MHz");
}

void TuningController::format_edge(int64_t hz, char* out_buf, size_t out_sz) {
    int64_t khz = (hz + 500) / 1000;
    snprintf(out_buf, out_sz, "%lld.%03lldM", (long long)(khz / 1000), (long long)(khz % 1000));
}

} // namespace tft
