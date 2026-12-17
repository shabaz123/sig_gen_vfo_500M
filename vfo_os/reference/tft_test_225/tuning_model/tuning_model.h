#pragma once

#include <stdint.h>
#include <stddef.h>

namespace tft {

constexpr int64_t MHZ = 1000000LL;

struct Band {
    int64_t min_hz;
    int64_t max_hz;
};

constexpr Band BANDS[] = {
    { 127 * MHZ, 169 * MHZ },
    { 190 * MHZ, 339 * MHZ },
    { 380 * MHZ, 509 * MHZ }
};
constexpr size_t NUM_BANDS = sizeof(BANDS) / sizeof(BANDS[0]);

constexpr int64_t VIEW_MIN = 120 * MHZ;
constexpr int64_t VIEW_MAX = 510 * MHZ;

struct ZoomLevel {
    int64_t span_hz;
    int64_t step_hz;
    const char* label;
    const char* short_label;
};

constexpr ZoomLevel ZOOM_LEVELS[] = {
    { 390 * MHZ, 10 * MHZ, "10 MHz", "10M" },
    { 100 * MHZ,  1 * MHZ,  "1 MHz",  "1M" },
    {  10 * MHZ,   100000, "100 kHz", "100k" },
    {   1 * MHZ,    10000,  "10 kHz",  "10k" },
    {    100000,     1000,   "1 kHz",   "1k" },
    {     10000,      100,  "100 Hz",  "100" }
};
constexpr size_t NUM_ZOOM_LEVELS = sizeof(ZOOM_LEVELS) / sizeof(ZOOM_LEVELS[0]);

constexpr int64_t FINE_STEP_HZ = 1;

constexpr int64_t MEMORY_FREQUENCIES[] = {
    144300000LL, 144800000LL, 145200000LL, 145500000LL, 145800000LL,
    432200000LL, 433400000LL, 433450000LL, 433500000LL, 433550000LL
};
constexpr size_t NUM_MEMORY_FREQUENCIES = sizeof(MEMORY_FREQUENCIES) / sizeof(MEMORY_FREQUENCIES[0]);

struct TuningState {
    int64_t frequency_hz    = 225123010LL;
    int64_t visible_span_hz = ZOOM_LEVELS[0].span_hz;
    int64_t view_center_hz  = (VIEW_MIN + VIEW_MAX) / 2;
    int zoom_level          = 0;
    bool fine_mode          = false;
    bool output_on          = false;
};

class TuningController {
public:
    TuningController();

    const TuningState& state() const { return state_; }
    TuningState& state() { return state_; }

    void get_edges(int64_t& left, int64_t& right) const;
    void clamp_view();
    int64_t allowed(int64_t target, int direction) const;
    void tune(int direction, int count = 1);
    void scroll_to_cursor();
    void zoom(int delta);
    void toggle_output();
    void toggle_fine();
    void set_frequency(int64_t hz);

    static void format_frequency(int64_t hz, char* text_buf, size_t text_sz, char* unit_buf, size_t unit_sz);
    static void format_edge(int64_t hz, char* out_buf, size_t out_sz);

private:
    TuningState state_;
};

} // namespace tft
