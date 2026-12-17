#pragma once

#include <cstdint>
#include "drivers/si5351_solver.h"

namespace vfo {

enum class TxPolarity : uint8_t {
    HIGH_TX  = 0,
    LOW_TX   = 1,
    DISABLED = 2
};

enum class OutputEnableMode : uint8_t {
    SOFT_OFF  = 0, // START OFF
    SOFT_ON   = 1, // START ON
    EXT_HIGH  = 2, // EXT: HIGH
    EXT_LOW   = 3, // EXT: LOW
    ALWAYS_ON = 4  // ALWAYS ON
};

enum class StartupView : uint8_t {
    FREQ = 0,
    MEM  = 1,
    MENU = 2
};

enum class AuxOutputMode : uint8_t {
    OFF         = 0,
    ON_WITH_VFO = 1,
    ALWAYS_ON   = 2
};

// Persistent General Configuration + Calibrations structure
struct ConfigValues {
    TxPolarity       tx_polarity       = TxPolarity::HIGH_TX;
    OutputEnableMode output_enable     = OutputEnableMode::SOFT_OFF;
    PowerLevel       default_power     = PowerLevel::HIGH;
    bool             tx_tuning_allowed = true;  // ALLOWED (true) vs LOCKED (false)
    bool             encoder_reverse   = false; // NORMAL (false) vs REVERSE (true)
    StartupView      startup_view      = StartupView::MENU;
    uint8_t          backlight_pct     = 100;   // 10..100 %
    bool             splash_enabled    = false;
    uint16_t         tx_settle_ms      = 10;    // 0..1000 ms
    uint32_t         si5351_xtal_hz    = 25000000; // 25 MHz or 27 MHz
    int64_t          si5351_min_hz     = 10000LL;
    int64_t          si5351_max_hz     = 127000000LL;
    int32_t          si5351_cal_ppb    = 0;     // -200000 .. +200000 ppb
    int32_t          cmt2300_cal_ppb   = 0;     // -200000 .. +200000 ppb
    AuxOutputMode    aux_output_mode   = AuxOutputMode::OFF;
    int64_t          aux_freq_hz       = 10000000LL; // 10.000000 MHz
    uint8_t          output_multiplier = 1;     // 1, 2, 3, 4
};

enum class CfgFieldType : uint8_t {
    CFG_ENUM     = 0,
    CFG_BOOL     = 1,
    CFG_FREQ     = 2,
    CFG_UINT     = 3,
    CFG_INT      = 4,
    CFG_FIXED    = 5,
    CFG_CUSTOM   = 6,
    CFG_ACTION   = 7,
    CFG_READONLY = 8
};

enum class ConfigId : uint8_t {
    TX_POLARITY = 0,
    OUTPUT_ENABLE,
    DEFAULT_POWER,
    TX_TUNING,
    ENCODER_DIR,
    STARTUP_VIEW,
    BACKLIGHT,
    SPLASH,
    TX_SETTLE,
    SI5351_XTAL,
    SI5351_MIN,
    SI5351_MAX,
    SI5351_CAL,
    CMT2300A_CAL,
    AUX_OUTPUT,
    AUX_FREQ,
    OUTPUT_MULT,
    FW_VERSION,
    ERASE_MEM_GRP,
    ERASE_IF,
    RESET_CONFIG,
    FACTORY_RESET,
    COUNT
};

// Descriptor behavioural flags
constexpr uint8_t CFG_FLAG_RF   = 0x01; // Affects RF synthesis
constexpr uint8_t CFG_FLAG_RX   = 0x02; // Prohibited from changing during TX
constexpr uint8_t CFG_FLAG_CONF = 0x04; // Requires confirmation modal
constexpr uint8_t CFG_FLAG_RO   = 0x08; // Read-only item

struct EnumOption {
    int32_t     value;
    const char* label;
};

class ConfigEngine;

struct ConfigDescriptor {
    ConfigId          id;
    const char*       label;
    CfgFieldType      type;
    int64_t           min_val;
    int64_t           max_val;
    int64_t           step_val;
    const char*       unit;
    const EnumOption* options;
    uint8_t           option_count;
    uint8_t           flags;
    const char*       confirm_text;
    bool (*visible_fn)(const ConfigEngine&);
    bool (*enabled_fn)(const ConfigEngine&);
};

class MemoryBank;

class ConfigEngine {
public:
    static constexpr int DESCRIPTOR_COUNT = static_cast<int>(ConfigId::COUNT);
    static const ConfigDescriptor DESCRIPTORS[DESCRIPTOR_COUNT];

    ConfigEngine();

    ConfigValues values{};

    // Runtime context flags updated by hardware probe & GPIO lines
    bool has_backlight = true;
    bool has_si5351    = true;
    bool has_cmt2300a  = true;
    bool demo_mode     = false;
    bool line_tx       = false;
    bool output_on     = false;
    bool tx_locked() const { return line_tx && output_on; }

    // Resets general settings; if reset_cal is true, also zeroes oscillator calibrations
    void restore_defaults(bool reset_cal);

    // Visibility & editability queries
    int visible_descriptors(int out_indices[DESCRIPTOR_COUNT]) const;
    int find_visible_index(ConfigId id) const;
    bool is_visible(const ConfigDescriptor& d) const;
    bool is_enabled(const ConfigDescriptor& d) const;

    // Generic integer accessors for descriptor-driven UI
    int64_t get_value(ConfigId id) const;
    void set_value_raw(ConfigId id, int64_t val);

    // Formats value string (e.g. "HIGH=TX", "100%", "127.000000", "+0.000 ppm")
    void format_value(ConfigId id, int64_t val, char* out_buf, int buf_size) const;

    // Validates candidate value for id against current values; returns nullptr if valid or error text
    const char* validate_value(ConfigId id, int64_t candidate_val) const;

    // Startup frequency rule: MEM# 000 if occupied & valid in bands, else 160.000000 MHz
    int64_t resolve_startup_frequency(const MemoryBank& bank, const class TuningModel& tuning) const;

    bool output_softkey_enabled() const {
        return values.output_enable == OutputEnableMode::SOFT_OFF ||
               values.output_enable == OutputEnableMode::SOFT_ON;
    }

    bool compute_initial_output_on(bool ext_gpio_high) const;
};

} // namespace vfo
