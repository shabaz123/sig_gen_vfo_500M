#include "ui/color_schemes.h"

namespace vfo {

namespace {

constexpr uint16_t hex565(uint32_t rgb) {
    return pack_rgb565(static_cast<uint8_t>((rgb >> 16) & 0xFF),
                       static_cast<uint8_t>((rgb >> 8)  & 0xFF),
                       static_cast<uint8_t>( rgb        & 0xFF));
}

const ColorScheme SCHEMES[static_cast<int>(ThemeId::COUNT)] = {
    // AMBER
    {
        "amber", "AMBER",
        hex565(0x111210), hex565(0xFFC45C), hex565(0x30291C), hex565(0xD7B579),
        hex565(0x30291C), hex565(0xE5CFAB), hex565(0xFFD991), hex565(0x111210),
        hex565(0x24231D), hex565(0x615239), hex565(0x493D27), hex565(0xC0AD8B),
        hex565(0xFFD991), hex565(0xB17C42), hex565(0xC0AD8B), hex565(0x493D27),
        hex565(0xFFC45C), hex565(0xFFD991), hex565(0xFF5544), hex565(0xFF8050),
        hex565(0x8DE65A), hex565(0x51483A),
        hex565(0xFFC45C), hex565(0xC0AD8B), hex565(0x7A6F5A), hex565(0xFFD991),
        hex565(0x221F17), hex565(0xFFC45C), hex565(0x111210)
    },
    // GRAPHITE
    {
        "graphite", "GRAPHITE",
        hex565(0x141719), hex565(0xF3F5F6), hex565(0x282E32), hex565(0xB9E878),
        hex565(0x282E32), hex565(0xD7DEE2), hex565(0xB9E878), hex565(0x141719),
        hex565(0x22282C), hex565(0x515B61), hex565(0x3B454A), hex565(0xA5B0B6),
        hex565(0xB9E878), hex565(0x709FB8), hex565(0xA5B0B6), hex565(0x3B454A),
        hex565(0xB9E878), hex565(0xB9E878), hex565(0xFF5544), hex565(0xFF9966),
        hex565(0x42E88A), hex565(0x454D50),
        hex565(0xF3F5F6), hex565(0xA5B0B6), hex565(0x6B7377), hex565(0xB9E878),
        hex565(0x1F2427), hex565(0xF3F5F6), hex565(0x141719)
    },
    // ICE BLUE
    {
        "ice_blue", "ICE BLUE",
        hex565(0x080F22), hex565(0xA8DCFF), hex565(0x192B4D), hex565(0xE9F3FF),
        hex565(0x192B4D), hex565(0xD5E5FA), hex565(0xFFBC62), hex565(0x080F22),
        hex565(0x14213B), hex565(0x405E91), hex565(0x29446D), hex565(0x94AFD5),
        hex565(0xFFBC62), hex565(0x628FC9), hex565(0x94AFD5), hex565(0x29446D),
        hex565(0xFFBC62), hex565(0xFFBC62), hex565(0xFF5544), hex565(0xFFAD70),
        hex565(0x39F5A0), hex565(0x354360),
        hex565(0xA8DCFF), hex565(0x94AFD5), hex565(0x5C6F8D), hex565(0xFFBC62),
        hex565(0x111E3A), hex565(0xA8DCFF), hex565(0x080F22)
    },
    // DAYLIGHT
    {
        "daylight", "DAYLIGHT",
        hex565(0xE4E9ED), hex565(0x102632), hex565(0xC6D3DC), hex565(0x20465C),
        hex565(0xBFCED8), hex565(0x183442), hex565(0x007D9C), hex565(0xFFFFFF),
        hex565(0xCFD9DF), hex565(0x8298A6), hex565(0xB1C2CD), hex565(0x354E5D),
        hex565(0x007D9C), hex565(0x927044), hex565(0x354E5D), hex565(0xB1C2CD),
        hex565(0x007D9C), hex565(0x007D9C), hex565(0xC02020), hex565(0xA83C00),
        hex565(0x008A45), hex565(0xA0ADB5),
        hex565(0x102632), hex565(0x354E5D), hex565(0x7B8C97), hex565(0x007D9C),
        hex565(0xD4DDE4), hex565(0x102632), hex565(0xE4E9ED)
    },
    // RETRO GREEN
    {
        "retro_green", "RETRO GREEN",
        hex565(0x020C05), hex565(0x79FF83), hex565(0x102C18), hex565(0x79FF83),
        hex565(0x102C18), hex565(0xA0DDA5), hex565(0xC1FF9A), hex565(0x020C05),
        hex565(0x091E10), hex565(0x326B3C), hex565(0x194C25), hex565(0x569F60),
        hex565(0xC1FF9A), hex565(0x399E70), hex565(0x569F60), hex565(0x194C25),
        hex565(0x79FF83), hex565(0xC1FF9A), hex565(0xFF6644), hex565(0xFFAA55),
        hex565(0xFFF5D6), hex565(0x294D32),
        hex565(0x79FF83), hex565(0x569F60), hex565(0x34643C), hex565(0xC1FF9A),
        hex565(0x0A1E0F), hex565(0x79FF83), hex565(0x020C05)
    },
    // CYBERPUNK
    {
        "cyberpunk", "CYBERPUNK",
        hex565(0x130B24), hex565(0x56F5FF), hex565(0x302047), hex565(0xFF79D6),
        hex565(0x302047), hex565(0xE4CFFF), hex565(0xFF49C6), hex565(0x130B24),
        hex565(0x211435), hex565(0x754D9C), hex565(0x4A286B), hex565(0xB29ACF),
        hex565(0xFF49C6), hex565(0x8178DB), hex565(0xB29ACF), hex565(0x4A286B),
        hex565(0xFF49C6), hex565(0xFF49C6), hex565(0xFF4055), hex565(0xFF9955),
        hex565(0xB6FF35), hex565(0x49375E),
        hex565(0x56F5FF), hex565(0xB29ACF), hex565(0x72618B), hex565(0xFF49C6),
        hex565(0x231737), hex565(0x56F5FF), hex565(0x130B24)
    }
};

// Neutral monochrome scheme used exclusively for the Color Schemes screen chrome
const ColorScheme MONOCHROME_SCHEME = {
    "mono", "MONO",
    hex565(0x050505), hex565(0xF0F0F0), hex565(0x242424), hex565(0xDCDCDC),
    hex565(0x222222), hex565(0xC8C8C8), hex565(0xEAEAEA), hex565(0x080808),
    hex565(0x121212), hex565(0x5A5A5A), hex565(0x2C2C2C), hex565(0x9A9A9A),
    hex565(0xFFFFFF), hex565(0x888888), hex565(0xA8A8A8), hex565(0x444444),
    hex565(0xFFFFFF), hex565(0xFFFFFF), hex565(0xFF4444), hex565(0xFF8844),
    hex565(0xE0E0E0), hex565(0x404040),
    hex565(0xFFFFFF), hex565(0xB4B4B4), hex565(0x646464), hex565(0xFFFFFF),
    hex565(0x141414), hex565(0xFFFFFF), hex565(0x050505)
};

} // namespace

const ColorScheme& get_color_scheme(ThemeId id) {
    int idx = static_cast<int>(id);
    if (idx < 0 || idx >= static_cast<int>(ThemeId::COUNT)) {
        return SCHEMES[static_cast<int>(ThemeId::CYBERPUNK)];
    }
    return SCHEMES[idx];
}

const ColorScheme& get_monochrome_scheme() {
    return MONOCHROME_SCHEME;
}

const char* theme_target_label(ThemeTarget t) {
    switch (t) {
        case ThemeTarget::ALL:       return "ALL";
        case ThemeTarget::FREQ_VIEW: return "FREQ VIEW";
        case ThemeTarget::MEM_VIEW:  return "MEM VIEW";
        case ThemeTarget::SPECTRUM:  return "SPECTRUM";
        case ThemeTarget::MENU:      return "MENU";
        default:                     return "FREQ VIEW";
    }
}

} // namespace vfo
