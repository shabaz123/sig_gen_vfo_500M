#include "model/config_engine.h"
#include "model/memory_model.h"
#include "hal/board_pins.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace vfo {

namespace {

const EnumOption OPT_TX_POLARITY[] = {
    { static_cast<int32_t>(TxPolarity::HIGH_TX),  "HIGH=TX"  },
    { static_cast<int32_t>(TxPolarity::LOW_TX),   "LOW=TX"   },
    { static_cast<int32_t>(TxPolarity::DISABLED), "DISABLED" }
};

const EnumOption OPT_OUTPUT_ENABLE[] = {
    { static_cast<int32_t>(OutputEnableMode::SOFT_OFF),  "START OFF" },
    { static_cast<int32_t>(OutputEnableMode::SOFT_ON),   "START ON"  },
    { static_cast<int32_t>(OutputEnableMode::EXT_HIGH),  "EXT: HIGH" },
    { static_cast<int32_t>(OutputEnableMode::EXT_LOW),   "EXT: LOW"  },
    { static_cast<int32_t>(OutputEnableMode::ALWAYS_ON), "ALWAYS ON" }
};

const EnumOption OPT_POWER[] = {
    { static_cast<int32_t>(PowerLevel::LOW),  "L" },
    { static_cast<int32_t>(PowerLevel::MED),  "M" },
    { static_cast<int32_t>(PowerLevel::HIGH), "H" }
};

const EnumOption OPT_TX_TUNING[] = {
    { 0, "LOCKED"  },
    { 1, "ALLOWED" }
};

const EnumOption OPT_ENC_DIR[] = {
    { 0, "NORMAL"  },
    { 1, "REVERSE" }
};

const EnumOption OPT_STARTUP_VIEW[] = {
    { static_cast<int32_t>(StartupView::FREQ), "FREQ" },
    { static_cast<int32_t>(StartupView::MEM),  "MEM"  },
    { static_cast<int32_t>(StartupView::MENU), "MENU" }
};

const EnumOption OPT_BOOL[] = {
    { 0, "OFF" },
    { 1, "ON"  }
};

const EnumOption OPT_XTAL[] = {
    { 25000000, "25 MHz" },
    { 27000000, "27 MHz" }
};

const EnumOption OPT_AUX_MODE[] = {
    { static_cast<int32_t>(AuxOutputMode::OFF),         "OFF"         },
    { static_cast<int32_t>(AuxOutputMode::ON_WITH_VFO), "ON WITH VFO" },
    { static_cast<int32_t>(AuxOutputMode::ALWAYS_ON),   "ALWAYS ON"   }
};

const EnumOption OPT_MULT[] = {
    { 1, "x1" },
    { 2, "x2" },
    { 3, "x3" },
    { 4, "x4" }
};

bool vis_tx_enabled(const ConfigEngine& e) {
    return e.values.tx_polarity != TxPolarity::DISABLED;
}
bool vis_backlight(const ConfigEngine& e) {
    return e.has_backlight;
}
bool vis_si5351(const ConfigEngine& e) {
    return e.has_si5351 || e.demo_mode;
}
bool vis_cmt2300(const ConfigEngine& e) {
    return e.has_cmt2300a || e.demo_mode;
}
bool vis_aux_freq(const ConfigEngine& e) {
    return (e.has_si5351 || e.demo_mode) && (e.values.aux_output_mode != AuxOutputMode::OFF);
}
bool en_is_rx(const ConfigEngine& e) {
    return !e.tx_locked();
}

} // namespace

const ConfigDescriptor ConfigEngine::DESCRIPTORS[ConfigEngine::DESCRIPTOR_COUNT] = {
    { ConfigId::TX_POLARITY,   "TX LINE POLARITY", CfgFieldType::CFG_ENUM,     0, 2, 1, "",    OPT_TX_POLARITY,   3, CFG_FLAG_RF | CFG_FLAG_RX, nullptr, nullptr, nullptr },
    { ConfigId::OUTPUT_ENABLE, "OUTPUT ENABLE",    CfgFieldType::CFG_ENUM,     0, 4, 1, "",    OPT_OUTPUT_ENABLE, 5, CFG_FLAG_RF | CFG_FLAG_RX, nullptr, nullptr, nullptr },
    { ConfigId::DEFAULT_POWER, "DEFAULT POWER",    CfgFieldType::CFG_ENUM,     0, 2, 1, "",    OPT_POWER,         3, 0,                         nullptr, nullptr, nullptr },
    { ConfigId::TX_TUNING,     "TX TUNING",        CfgFieldType::CFG_ENUM,     0, 1, 1, "",    OPT_TX_TUNING,     2, CFG_FLAG_RX,               nullptr, vis_tx_enabled, nullptr },
    { ConfigId::ENCODER_DIR,   "ENCODER DIR",      CfgFieldType::CFG_ENUM,     0, 1, 1, "",    OPT_ENC_DIR,       2, 0,                         nullptr, nullptr, nullptr },
    { ConfigId::STARTUP_VIEW,  "STARTUP VIEW",     CfgFieldType::CFG_ENUM,     0, 2, 1, "",    OPT_STARTUP_VIEW,  3, 0,                         nullptr, nullptr, nullptr },
    { ConfigId::BACKLIGHT,     "BACKLIGHT",        CfgFieldType::CFG_UINT,    10, 100, 5, "%", nullptr,           0, 0,                         nullptr, vis_backlight, nullptr },
    { ConfigId::SPLASH,        "SPLASH SCREEN",    CfgFieldType::CFG_BOOL,     0, 1, 1, "",    OPT_BOOL,          2, 0,                         nullptr, nullptr, nullptr },
    { ConfigId::TX_SETTLE,     "TX SETTLE",        CfgFieldType::CFG_UINT,     0, 1000, 1, "ms", nullptr,         0, CFG_FLAG_RX,               nullptr, vis_tx_enabled, nullptr },
    { ConfigId::SI5351_XTAL,   "SI5351A XTAL",     CfgFieldType::CFG_ENUM, 25000000, 27000000, 1, "", OPT_XTAL,   2, CFG_FLAG_RF | CFG_FLAG_RX, nullptr, vis_si5351, nullptr },
    { ConfigId::SI5351_MIN,    "SI5351A MIN",      CfgFieldType::CFG_FREQ, 10000, 200000000, 1000, "MHz", nullptr, 0, CFG_FLAG_RF | CFG_FLAG_RX, nullptr, vis_si5351, nullptr },
    { ConfigId::SI5351_MAX,    "SI5351A MAX",      CfgFieldType::CFG_FREQ, 10000, 200000000, 1000000, "MHz", nullptr, 0, CFG_FLAG_RF | CFG_FLAG_RX, nullptr, vis_si5351, nullptr },
    { ConfigId::SI5351_CAL,    "SI5351A CAL",      CfgFieldType::CFG_CUSTOM, -200000, 200000, 100, "ppm", nullptr, 0, CFG_FLAG_RF | CFG_FLAG_RX, nullptr, vis_si5351, en_is_rx },
    { ConfigId::CMT2300A_CAL,  "CMT2300A CAL",     CfgFieldType::CFG_CUSTOM, -200000, 200000, 100, "ppm", nullptr, 0, CFG_FLAG_RF | CFG_FLAG_RX, nullptr, vis_cmt2300, en_is_rx },
    { ConfigId::AUX_OUTPUT,    "AUX OUTPUT",       CfgFieldType::CFG_ENUM,     0, 2, 1, "",    OPT_AUX_MODE,      3, CFG_FLAG_RF | CFG_FLAG_RX, nullptr, vis_si5351, nullptr },
    { ConfigId::AUX_FREQ,      "AUX FREQ",         CfgFieldType::CFG_FREQ, 10000, 200000000, 1000000, "MHz", nullptr, 0, CFG_FLAG_RF | CFG_FLAG_RX, nullptr, vis_aux_freq, nullptr },
    { ConfigId::OUTPUT_MULT,   "OUTPUT MULT",      CfgFieldType::CFG_ENUM,     1, 4, 1, "",    OPT_MULT,          4, CFG_FLAG_RF | CFG_FLAG_RX, nullptr, nullptr, nullptr },
    { ConfigId::FW_VERSION,    "FIRMWARE VER",     CfgFieldType::CFG_READONLY, 0, 0, 0, "",    nullptr,           0, CFG_FLAG_RO,               nullptr, nullptr, nullptr },
    { ConfigId::ERASE_MEM_GRP, "ERASE MEM+GRP",    CfgFieldType::CFG_ACTION,   0, 0, 0, "",    nullptr,           0, CFG_FLAG_CONF | CFG_FLAG_RX, "ERASE ALL MEM + GRP?", nullptr, en_is_rx },
    { ConfigId::ERASE_IF,      "ERASE IF PROFILES",CfgFieldType::CFG_ACTION,   0, 0, 0, "",    nullptr,           0, CFG_FLAG_CONF | CFG_FLAG_RF | CFG_FLAG_RX, "ERASE ALL IF PROFILES?", nullptr, en_is_rx },
    { ConfigId::RESET_CONFIG,  "DEFAULT SETTINGS", CfgFieldType::CFG_ACTION,   0, 0, 0, "",    nullptr,           0, CFG_FLAG_CONF | CFG_FLAG_RF | CFG_FLAG_RX, "RESTORE DEFAULT SETTINGS?", nullptr, en_is_rx },
    { ConfigId::FACTORY_RESET, "FACTORY RESET",    CfgFieldType::CFG_ACTION,   0, 0, 0, "",    nullptr,           0, CFG_FLAG_CONF | CFG_FLAG_RF | CFG_FLAG_RX, "ERASE ALL USER DATA?", nullptr, en_is_rx }
};

ConfigEngine::ConfigEngine() = default;

void ConfigEngine::restore_defaults(bool reset_cal) {
    int32_t saved_si_cal  = values.si5351_cal_ppb;
    int32_t saved_cmt_cal = values.cmt2300_cal_ppb;
    values = ConfigValues{};
    if (!reset_cal) {
        values.si5351_cal_ppb  = saved_si_cal;
        values.cmt2300_cal_ppb = saved_cmt_cal;
    }
}

bool ConfigEngine::is_visible(const ConfigDescriptor& d) const {
    return !d.visible_fn || d.visible_fn(*this);
}

bool ConfigEngine::is_enabled(const ConfigDescriptor& d) const {
    if (d.type == CfgFieldType::CFG_READONLY || (d.flags & CFG_FLAG_RO)) return false;
    if ((d.flags & CFG_FLAG_RX) && tx_locked()) return false;
    if (d.enabled_fn && !d.enabled_fn(*this)) return false;
    return true;
}

int ConfigEngine::visible_descriptors(int out_indices[DESCRIPTOR_COUNT]) const {
    int n = 0;
    for (int i = 0; i < DESCRIPTOR_COUNT; ++i) {
        if (is_visible(DESCRIPTORS[i])) {
            out_indices[n++] = i;
        }
    }
    return n;
}

int ConfigEngine::find_visible_index(ConfigId id) const {
    int vis[DESCRIPTOR_COUNT];
    int n = visible_descriptors(vis);
    for (int i = 0; i < n; ++i) {
        if (DESCRIPTORS[vis[i]].id == id) return i;
    }
    return 0;
}

int64_t ConfigEngine::get_value(ConfigId id) const {
    switch (id) {
        case ConfigId::TX_POLARITY:   return static_cast<int64_t>(values.tx_polarity);
        case ConfigId::OUTPUT_ENABLE: return static_cast<int64_t>(values.output_enable);
        case ConfigId::DEFAULT_POWER: return static_cast<int64_t>(values.default_power);
        case ConfigId::TX_TUNING:     return values.tx_tuning_allowed ? 1 : 0;
        case ConfigId::ENCODER_DIR:   return values.encoder_reverse ? 1 : 0;
        case ConfigId::STARTUP_VIEW:  return static_cast<int64_t>(values.startup_view);
        case ConfigId::BACKLIGHT:     return values.backlight_pct;
        case ConfigId::SPLASH:        return values.splash_enabled ? 1 : 0;
        case ConfigId::TX_SETTLE:     return values.tx_settle_ms;
        case ConfigId::SI5351_XTAL:   return values.si5351_xtal_hz;
        case ConfigId::SI5351_MIN:    return values.si5351_min_hz;
        case ConfigId::SI5351_MAX:    return values.si5351_max_hz;
        case ConfigId::SI5351_CAL:    return values.si5351_cal_ppb;
        case ConfigId::CMT2300A_CAL:  return values.cmt2300_cal_ppb;
        case ConfigId::AUX_OUTPUT:    return static_cast<int64_t>(values.aux_output_mode);
        case ConfigId::AUX_FREQ:      return values.aux_freq_hz;
        case ConfigId::OUTPUT_MULT:   return values.output_multiplier;
        default:                      return 0;
    }
}

void ConfigEngine::set_value_raw(ConfigId id, int64_t val) {
    switch (id) {
        case ConfigId::TX_POLARITY:   values.tx_polarity       = static_cast<TxPolarity>(val); break;
        case ConfigId::OUTPUT_ENABLE: values.output_enable     = static_cast<OutputEnableMode>(val); break;
        case ConfigId::DEFAULT_POWER: values.default_power     = static_cast<PowerLevel>(val); break;
        case ConfigId::TX_TUNING:     values.tx_tuning_allowed = (val != 0); break;
        case ConfigId::ENCODER_DIR:   values.encoder_reverse   = (val != 0); break;
        case ConfigId::STARTUP_VIEW:  values.startup_view      = static_cast<StartupView>(val); break;
        case ConfigId::BACKLIGHT:     values.backlight_pct     = static_cast<uint8_t>(val); break;
        case ConfigId::SPLASH:        values.splash_enabled    = (val != 0); break;
        case ConfigId::TX_SETTLE:     values.tx_settle_ms      = static_cast<uint16_t>(val); break;
        case ConfigId::SI5351_XTAL:   values.si5351_xtal_hz    = static_cast<uint32_t>(val); break;
        case ConfigId::SI5351_MIN:    values.si5351_min_hz     = val; break;
        case ConfigId::SI5351_MAX:    values.si5351_max_hz     = val; break;
        case ConfigId::SI5351_CAL:    values.si5351_cal_ppb    = static_cast<int32_t>(val); break;
        case ConfigId::CMT2300A_CAL:  values.cmt2300_cal_ppb   = static_cast<int32_t>(val); break;
        case ConfigId::AUX_OUTPUT:    values.aux_output_mode   = static_cast<AuxOutputMode>(val); break;
        case ConfigId::AUX_FREQ:      values.aux_freq_hz       = val; break;
        case ConfigId::OUTPUT_MULT:   values.output_multiplier = static_cast<uint8_t>(val); break;
        default: break;
    }
}

void ConfigEngine::format_value(ConfigId id, int64_t val, char* out_buf, int buf_size) const {
    if (!out_buf || buf_size <= 0) return;
    const ConfigDescriptor& d = DESCRIPTORS[static_cast<int>(id)];

    if (d.type == CfgFieldType::CFG_ACTION) {
        out_buf[0] = '\0';
        return;
    }
    if (d.type == CfgFieldType::CFG_READONLY) {
        std::snprintf(out_buf, static_cast<size_t>(buf_size), "%s", FW_VERSION_STR);
        return;
    }
    if (d.options && d.option_count > 0) {
        for (uint8_t i = 0; i < d.option_count; ++i) {
            if (d.options[i].value == val) {
                std::snprintf(out_buf, static_cast<size_t>(buf_size), "%s", d.options[i].label);
                return;
            }
        }
    }
    if (d.type == CfgFieldType::CFG_FREQ) {
        int64_t mhz = val / 1000000LL;
        int64_t rem = std::llabs(val % 1000000LL);
        std::snprintf(out_buf, static_cast<size_t>(buf_size), "%lld.%06lld",
                      static_cast<long long>(mhz), static_cast<long long>(rem));
        return;
    }
    if (id == ConfigId::SI5351_CAL || id == ConfigId::CMT2300A_CAL) {
        char sign = (val < 0) ? '-' : '+';
        int64_t a = std::llabs(val);
        std::snprintf(out_buf, static_cast<size_t>(buf_size), "%c%lld.%03lld ppm",
                      sign, static_cast<long long>(a / 1000LL), static_cast<long long>(a % 1000LL));
        return;
    }
    if (d.unit && std::strcmp(d.unit, "%") == 0) {
        std::snprintf(out_buf, static_cast<size_t>(buf_size), "%lld%%", static_cast<long long>(val));
    } else if (d.unit && d.unit[0] != '\0') {
        std::snprintf(out_buf, static_cast<size_t>(buf_size), "%lld %s", static_cast<long long>(val), d.unit);
    } else {
        std::snprintf(out_buf, static_cast<size_t>(buf_size), "%lld", static_cast<long long>(val));
    }
}

const char* ConfigEngine::validate_value(ConfigId id, int64_t candidate_val) const {
    const ConfigDescriptor& d = DESCRIPTORS[static_cast<int>(id)];
    if (!d.options && d.type != CfgFieldType::CFG_ACTION && d.type != CfgFieldType::CFG_READONLY) {
        if (candidate_val < d.min_val || candidate_val > d.max_val) {
            return "OUT OF RANGE";
        }
    }
    if (id == ConfigId::SI5351_MIN && candidate_val > values.si5351_max_hz) {
        return "MIN EXCEEDS MAX";
    }
    if (id == ConfigId::SI5351_MAX && values.si5351_min_hz > candidate_val) {
        return "MIN EXCEEDS MAX";
    }
    if (id == ConfigId::AUX_FREQ) {
        Si5351Plan plan = Si5351Solver::solve(candidate_val, values.si5351_xtal_hz, values.si5351_cal_ppb);
        if (!plan.valid) return "INVALID AUX FREQ";
    }
    if (id == ConfigId::AUX_OUTPUT && static_cast<AuxOutputMode>(candidate_val) != AuxOutputMode::OFF) {
        Si5351Plan plan = Si5351Solver::solve(values.aux_freq_hz, values.si5351_xtal_hz, values.si5351_cal_ppb);
        if (!plan.valid) return "INVALID AUX FREQ";
    }
    if (id == ConfigId::OUTPUT_MULT && (candidate_val < 1 || candidate_val > 4)) {
        return "INVALID MULTIPLIER";
    }
    return nullptr;
}

int64_t ConfigEngine::resolve_startup_frequency(const MemoryBank& bank, const TuningModel& tuning) const {
    const MemoryEntry& m0 = bank.slot(0);
    if (m0.valid && tuning.is_in_bands(m0.rx_hz)) {
        return m0.rx_hz;
    }
    if (tuning.is_in_bands(TuningModel::DEFAULT_HZ)) {
        return TuningModel::DEFAULT_HZ;
    }
    return tuning.min_allowed_hz();
}

bool ConfigEngine::compute_initial_output_on(bool ext_gpio_high) const {
    switch (values.output_enable) {
        case OutputEnableMode::SOFT_OFF:  return false;
        case OutputEnableMode::SOFT_ON:   return true;
        case OutputEnableMode::EXT_HIGH:  return ext_gpio_high;
        case OutputEnableMode::EXT_LOW:   return !ext_gpio_high;
        case OutputEnableMode::ALWAYS_ON: return true;
    }
    return false;
}

} // namespace vfo
