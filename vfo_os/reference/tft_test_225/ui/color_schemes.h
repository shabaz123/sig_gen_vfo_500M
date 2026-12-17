#pragma once

#include <stdint.h>
#include "graphics/rgb565.h"

namespace tft {

struct ColorScheme {
    const char* name;
    uint16_t background;
    uint16_t frequency;
    uint16_t banner_bg;
    uint16_t banner_text;
    uint16_t button_bg;
    uint16_t button_text;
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
    uint16_t power_status_on;
    uint16_t power_status_off;
};

// Helper constexpr for 24-bit hex RGB (0xRRGGBB) to RGB565
constexpr uint16_t hex565(uint32_t rgb) {
    return static_cast<uint16_t>(
        (((rgb >> 16) & 0xF8) << 8) |
        (((rgb >> 8)  & 0xFC) << 3) |
        (((rgb)       & 0xF8) >> 3)
    );
}

// 6 Color Schemes ported from mockup/color_schemes.py
inline constexpr ColorScheme SCHEMES[] = {
    // 0: Amber
    {
        "amber",
        hex565(0x111210), // background
        hex565(0xFFC45C), // frequency
        hex565(0x30291C), // banner_bg
        hex565(0xD7B579), // banner_text
        hex565(0x30291C), // button_bg
        hex565(0xE5CFAB), // button_text
        hex565(0x24231D), // scale_bg
        hex565(0x615239), // scale_border
        hex565(0x493D27), // scale_highlight
        hex565(0xC0AD8B), // scale_text
        hex565(0xFFD991), // tuning_marker
        hex565(0xB17C42), // memory_marker
        hex565(0xC0AD8B), // secondary_text
        hex565(0x493D27), // knob_bg
        hex565(0xFFC45C), // knob_marker
        hex565(0xFFD991), // accent
        hex565(0xFF5544), // tx
        hex565(0x8DE65A), // power_status_on
        hex565(0x51483A), // power_status_off
    },
    // 1: Graphite
    {
        "graphite",
        hex565(0x141719),
        hex565(0xF3F5F6),
        hex565(0x282E32),
        hex565(0xB9E878),
        hex565(0x282E32),
        hex565(0xD7DEE2),
        hex565(0x22282C),
        hex565(0x515B61),
        hex565(0x3B454A),
        hex565(0xA5B0B6),
        hex565(0xB9E878),
        hex565(0x709FB8),
        hex565(0xA5B0B6),
        hex565(0x3B454A),
        hex565(0xB9E878),
        hex565(0xB9E878),
        hex565(0xFF5544),
        hex565(0x42E88A),
        hex565(0x454D50),
    },
    // 2: Ice Blue
    {
        "ice_blue",
        hex565(0x080F22),
        hex565(0xA8DCFF),
        hex565(0x192B4D),
        hex565(0xE9F3FF),
        hex565(0x192B4D),
        hex565(0xD5E5FA),
        hex565(0x14213B),
        hex565(0x405E91),
        hex565(0x29446D),
        hex565(0x94AFD5),
        hex565(0xFFBC62),
        hex565(0x628FC9),
        hex565(0x94AFD5),
        hex565(0x29446D),
        hex565(0xFFBC62),
        hex565(0xFFBC62),
        hex565(0xFF5544),
        hex565(0x39F5A0),
        hex565(0x354360),
    },
    // 3: Daylight
    {
        "daylight",
        hex565(0xE4E9ED),
        hex565(0x102632),
        hex565(0xC6D3DC),
        hex565(0x20465C),
        hex565(0xBFCED8),
        hex565(0x183442),
        hex565(0xCFD9DF),
        hex565(0x8298A6),
        hex565(0xB1C2CD),
        hex565(0x354E5D),
        hex565(0x007D9C),
        hex565(0x927044),
        hex565(0x354E5D),
        hex565(0xB1C2CD),
        hex565(0x007D9C),
        hex565(0x007D9C),
        hex565(0xC02020),
        hex565(0x008A45),
        hex565(0xA0ADB5),
    },
    // 4: Retro Green
    {
        "retro_green",
        hex565(0x020C05),
        hex565(0x79FF83),
        hex565(0x102C18),
        hex565(0x79FF83),
        hex565(0x102C18),
        hex565(0xA0DDA5),
        hex565(0x091E10),
        hex565(0x326B3C),
        hex565(0x194C25),
        hex565(0x569F60),
        hex565(0xC1FF9A),
        hex565(0x399E70),
        hex565(0x569F60),
        hex565(0x194C25),
        hex565(0x79FF83),
        hex565(0xC1FF9A),
        hex565(0xFF6644),
        hex565(0xFFF5D6),
        hex565(0x294D32),
    },
    // 5: Cyberpunk (default in mockup)
    {
        "cyberpunk",
        hex565(0x130B24),
        hex565(0x56F5FF),
        hex565(0x302047),
        hex565(0xFF79D6),
        hex565(0x302047),
        hex565(0xE4CFFF),
        hex565(0x211435),
        hex565(0x754D9C),
        hex565(0x4A286B),
        hex565(0xB29ACF),
        hex565(0xFF49C6),
        hex565(0x8178DB),
        hex565(0xB29ACF),
        hex565(0x4A286B),
        hex565(0xFF49C6),
        hex565(0xFF49C6),
        hex565(0xFF4055),
        hex565(0xB6FF35),
        hex565(0x49375E),
    }
};

inline constexpr size_t NUM_SCHEMES = sizeof(SCHEMES) / sizeof(SCHEMES[0]);

} // namespace tft
