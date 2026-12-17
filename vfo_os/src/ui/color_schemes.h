#pragma once

#include <cstdint>

namespace vfo {

enum class ThemeId : uint8_t {
    AMBER       = 0,
    GRAPHITE    = 1,
    ICE_BLUE    = 2,
    DAYLIGHT    = 3,
    RETRO_GREEN = 4,
    CYBERPUNK   = 5,
    COUNT       = 6
};

enum class ThemeTarget : uint8_t {
    ALL       = 0,
    FREQ_VIEW = 1,
    MEM_VIEW  = 2,
    SPECTRUM  = 3,
    MENU      = 4,
    COUNT     = 5
};

struct ThemeAssignments {
    ThemeId freq_view = ThemeId::CYBERPUNK;
    ThemeId mem_view  = ThemeId::ICE_BLUE;  // Distinct initial Memory View theme per requirements
    ThemeId spectrum  = ThemeId::CYBERPUNK;
    ThemeId menu      = ThemeId::CYBERPUNK;

    ThemeId get_for_target(ThemeTarget t) const {
        switch (t) {
            case ThemeTarget::FREQ_VIEW: return freq_view;
            case ThemeTarget::MEM_VIEW:  return mem_view;
            case ThemeTarget::SPECTRUM:  return spectrum;
            case ThemeTarget::MENU:      return menu;
            case ThemeTarget::ALL:       return freq_view;
            default:                     return freq_view;
        }
    }

    bool is_assigned_to_all(ThemeId id) const {
        return freq_view == id && mem_view == id && spectrum == id && menu == id;
    }

    void assign(ThemeTarget t, ThemeId id) {
        switch (t) {
            case ThemeTarget::ALL:
                freq_view = mem_view = spectrum = menu = id;
                break;
            case ThemeTarget::FREQ_VIEW: freq_view = id; break;
            case ThemeTarget::MEM_VIEW:  mem_view  = id; break;
            case ThemeTarget::SPECTRUM:  spectrum  = id; break;
            case ThemeTarget::MENU:      menu      = id; break;
            default: break;
        }
    }
};

struct ColorScheme {
    const char* name;     // Internal key (e.g. "cyberpunk")
    const char* ui_label; // Uppercase display label (e.g. "CYBERPUNK")

    // RGB565 colors for TFT rendering
    uint16_t background;
    uint16_t frequency;
    uint16_t banner_bg;
    uint16_t banner_text;
    uint16_t button_bg;
    uint16_t button_text;
    uint16_t button_indicator_bg;
    uint16_t button_indicator_text;
    uint16_t scale_bg;
    uint16_t scale_border;
    uint16_t scale_highlight;
    uint16_t scale_text;
    uint16_t tuning_marker;
    uint16_t memory_marker;
    uint16_t secondary_text;
    uint16_t knob_bg;
    uint16_t knob_marker;
    uint16_t accent;
    uint16_t tx;
    uint16_t tx_wait_text;
    uint16_t power_status_on;
    uint16_t power_status_off;

    // Field review and editing keys
    uint16_t field_focused;
    uint16_t field_idle;
    uint16_t field_dimmed;
    uint16_t field_focus_border;
    uint16_t field_edit_bg;
    uint16_t field_digit_bg;
    uint16_t field_digit_text;
};

constexpr uint16_t pack_rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return static_cast<uint16_t>(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

constexpr uint32_t rgb565_to_rgb888(uint16_t c) {
    uint32_t r = (((c >> 11) & 0x1FU) * 255U) / 31U;
    uint32_t g = (((c >> 5)  & 0x3FU) * 255U) / 63U;
    uint32_t b = (( c        & 0x1FU) * 255U) / 31U;
    return (r << 16) | (g << 8) | b;
}

const ColorScheme& get_color_scheme(ThemeId id);
const ColorScheme& get_monochrome_scheme(); // Fixed monochrome chrome for Color Schemes screen
const char* theme_target_label(ThemeTarget t);

} // namespace vfo
