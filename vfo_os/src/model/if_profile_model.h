#pragma once

#include <cstdint>

namespace vfo {

enum class IfConvMode : uint8_t {
    HI_SIDE  = 0, // VFO = RF + IF
    LO_SIDE  = 1, // VFO = RF - IF
    DIRECT   = 2, // VFO = RF
    REV_TUNE = 3  // VFO = IF - RF
};

const char* if_mode_to_str(IfConvMode m);

struct IfConversion {
    IfConvMode mode  = IfConvMode::DIRECT;
    int64_t    if_hz = 10700000LL; // 10.700 MHz pre-loaded when switched out of DIRECT
};

struct IfProfile {
    bool         active = false;
    char         name[11]{};       // Up to 10 uppercase chars + NUL
    int64_t      low_hz  = 127000000LL;
    int64_t      high_hz = 148000000LL;
    IfConversion rx{};
    IfConversion tx{};
};

// Natural alphanumeric comparator shared across Groups, Memories, and IF Profiles
int natural_compare(const char* a, const char* b);

class IfProfileManager {
public:
    static constexpr int MAX_PROFILES = 16; // Index 0 = DEFAULT + up to 15 user profiles
    static constexpr int64_t VFO_MIN_HZ = 1LL;
    static constexpr int64_t VFO_MAX_HZ = 999999000LL;
    static constexpr int64_t RF_MIN_HZ  = 10000LL;
    static constexpr int64_t RF_MAX_HZ  = 509000000LL;

    IfProfileManager();

    void reset_to_factory();

    static int64_t compute_vfo_hz(int64_t op_hz, const IfConversion& conv);
    static void compute_if_limits(int64_t lo_hz, int64_t hi_hz, IfConvMode mode,
                                  int64_t& out_min_if, int64_t& out_max_if);
    static bool valid_conv_range(const IfProfile& p, const IfConversion& c);

    int count() const;
    const IfProfile& profile(int slot) const { return profiles_[slot]; }
    IfProfile& profile_mut(int slot) { return profiles_[slot]; }

    // Fills out_indices with [0 (DEFAULT), ...natural-sorted user profile slots...]
    int sorted_slots(int out_indices[MAX_PROFILES]) const;

    // Returns slot index of matching user profile (low_hz <= hz <= high_hz, natural order) or 0 (DEFAULT)
    int lookup_slot(int64_t op_hz) const;
    const IfProfile& lookup(int64_t op_hz) const { return profiles_[lookup_slot(op_hz)]; }

    bool is_valid_new_name(const char* name) const;

    // Validates candidate profile (ignoring ignore_slot for self-edits).
    // Returns nullptr if valid, or error message (and optional conflict_name).
    const char* validate_candidate(const IfProfile& cand, int ignore_slot, const char** conflict_name = nullptr) const;

    int create_profile(const IfProfile& cand);
    bool delete_profile(int slot);

private:
    IfProfile profiles_[MAX_PROFILES]{};
};

} // namespace vfo
