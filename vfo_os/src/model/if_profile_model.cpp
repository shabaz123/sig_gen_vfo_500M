#include "model/if_profile_model.h"
#include <cstring>
#include <cctype>
#include <algorithm>

namespace vfo {

const char* if_mode_to_str(IfConvMode m) {
    switch (m) {
        case IfConvMode::HI_SIDE:  return "HI-SIDE";
        case IfConvMode::LO_SIDE:  return "LO-SIDE";
        case IfConvMode::DIRECT:   return "DIRECT";
        case IfConvMode::REV_TUNE: return "REV-TUNE";
    }
    return "DIRECT";
}

namespace {
int trimmed_len(const char* s) {
    if (!s) return 0;
    int len = static_cast<int>(std::strlen(s));
    while (len > 0 && s[len - 1] == ' ') --len;
    return len;
}
} // namespace

int natural_compare(const char* a, const char* b) {
    if (!a) a = "";
    if (!b) b = "";
    while (*a == ' ') ++a;
    while (*b == ' ') ++b;
    int la = trimmed_len(a);
    int lb = trimmed_len(b);
    int ia = 0, ib = 0;

    while (ia < la && ib < lb) {
        bool da = std::isdigit(static_cast<unsigned char>(a[ia])) != 0;
        bool db = std::isdigit(static_cast<unsigned char>(b[ib])) != 0;

        if (da != db) {
            // Digits sort before letters (matching Python mockup (0, int) < (1, str))
            return da ? -1 : 1;
        }

        if (da && db) {
            uint64_t va = 0, vb = 0;
            while (ia < la && std::isdigit(static_cast<unsigned char>(a[ia]))) {
                va = va * 10 + static_cast<uint64_t>(a[ia] - '0');
                ++ia;
            }
            while (ib < lb && std::isdigit(static_cast<unsigned char>(b[ib]))) {
                vb = vb * 10 + static_cast<uint64_t>(b[ib] - '0');
                ++ib;
            }
            if (va != vb) return (va < vb) ? -1 : 1;
        } else {
            char ca = static_cast<char>(std::toupper(static_cast<unsigned char>(a[ia])));
            char cb = static_cast<char>(std::toupper(static_cast<unsigned char>(b[ib])));
            if (ca != cb) return (ca < cb) ? -1 : 1;
            ++ia;
            ++ib;
        }
    }

    if (la != lb) return (la < lb) ? -1 : 1;
    return 0;
}

IfProfileManager::IfProfileManager() {
    reset_to_factory();
}

void IfProfileManager::reset_to_factory() {
    for (int i = 0; i < MAX_PROFILES; ++i) {
        profiles_[i] = IfProfile{};
    }
    // Slot 0 is always DEFAULT: DIRECT mode with 10.700 MHz pre-loaded
    profiles_[0].active = true;
    std::strcpy(profiles_[0].name, "DEFAULT");
    profiles_[0].low_hz     = RF_MIN_HZ;
    profiles_[0].high_hz    = RF_MAX_HZ;
    profiles_[0].rx.mode    = IfConvMode::DIRECT;
    profiles_[0].rx.if_hz   = 10700000LL;
    profiles_[0].tx.mode    = IfConvMode::DIRECT;
    profiles_[0].tx.if_hz   = 10700000LL;
}

int64_t IfProfileManager::compute_vfo_hz(int64_t op_hz, const IfConversion& conv) {
    switch (conv.mode) {
        case IfConvMode::HI_SIDE:  return op_hz + conv.if_hz;
        case IfConvMode::LO_SIDE:  return op_hz - conv.if_hz;
        case IfConvMode::DIRECT:   return op_hz;
        case IfConvMode::REV_TUNE: return conv.if_hz - op_hz;
    }
    return op_hz;
}

void IfProfileManager::compute_if_limits(int64_t lo_hz, int64_t hi_hz, IfConvMode mode,
                                         int64_t& out_min_if, int64_t& out_max_if) {
    int64_t a = -VFO_MAX_HZ, b = VFO_MAX_HZ;
    switch (mode) {
        case IfConvMode::HI_SIDE:
            a = VFO_MIN_HZ - lo_hz;
            b = VFO_MAX_HZ - hi_hz;
            break;
        case IfConvMode::LO_SIDE:
            a = hi_hz - VFO_MAX_HZ;
            b = lo_hz - VFO_MIN_HZ;
            break;
        case IfConvMode::REV_TUNE:
            a = VFO_MIN_HZ + hi_hz;
            b = VFO_MAX_HZ + lo_hz;
            break;
        case IfConvMode::DIRECT:
            a = -VFO_MAX_HZ;
            b = VFO_MAX_HZ;
            break;
    }
    // Round inward to 1 kHz steps
    auto ceil_1k = [](int64_t x) -> int64_t {
        if (x >= 0) return ((x + 999LL) / 1000LL) * 1000LL;
        return (x / 1000LL) * 1000LL;
    };
    auto floor_1k = [](int64_t x) -> int64_t {
        if (x >= 0) return (x / 1000LL) * 1000LL;
        return ((x - 999LL) / 1000LL) * 1000LL;
    };
    out_min_if = std::max<int64_t>(-VFO_MAX_HZ, ceil_1k(a));
    out_max_if = std::min<int64_t>(VFO_MAX_HZ, floor_1k(b));
}

bool IfProfileManager::valid_conv_range(const IfProfile& p, const IfConversion& c) {
    if (p.low_hz >= p.high_hz) return false;
    int64_t v_lo = compute_vfo_hz(p.low_hz, c);
    int64_t v_hi = compute_vfo_hz(p.high_hz, c);
    return (v_lo >= VFO_MIN_HZ && v_lo <= VFO_MAX_HZ &&
            v_hi >= VFO_MIN_HZ && v_hi <= VFO_MAX_HZ);
}

int IfProfileManager::count() const {
    int n = 0;
    for (int i = 0; i < MAX_PROFILES; ++i) {
        if (profiles_[i].active) ++n;
    }
    return n;
}

int IfProfileManager::sorted_slots(int out_indices[MAX_PROFILES]) const {
    int n = 0;
    out_indices[n++] = 0; // DEFAULT always first
    for (int i = 1; i < MAX_PROFILES; ++i) {
        if (profiles_[i].active) out_indices[n++] = i;
    }
    for (int i = 1; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
            int cmp = natural_compare(profiles_[out_indices[i]].name,
                                      profiles_[out_indices[j]].name);
            if (cmp > 0 || (cmp == 0 && out_indices[i] > out_indices[j])) {
                std::swap(out_indices[i], out_indices[j]);
            }
        }
    }
    return n;
}

int IfProfileManager::lookup_slot(int64_t op_hz) const {
    int slots[MAX_PROFILES];
    int n = sorted_slots(slots);
    for (int i = 1; i < n; ++i) {
        int s = slots[i];
        if (op_hz >= profiles_[s].low_hz && op_hz <= profiles_[s].high_hz) {
            return s;
        }
    }
    return 0; // Fallback to DEFAULT
}

bool IfProfileManager::is_valid_new_name(const char* raw_name) const {
    if (!raw_name) return false;
    char clean[16]{};
    int start = 0;
    while (raw_name[start] == ' ') ++start;
    int len = 0;
    for (int i = start; raw_name[i] != '\0' && len < 12; ++i) {
        clean[len++] = static_cast<char>(std::toupper(static_cast<unsigned char>(raw_name[i])));
    }
    while (len > 0 && clean[len - 1] == ' ') clean[--len] = '\0';
    if (len == 0 || len > 10) return false;

    if (std::strcmp(clean, "DEFAULT") == 0 ||
        std::strcmp(clean, "NEW") == 0 ||
        std::strcmp(clean, "+NEW") == 0 ||
        std::strcmp(clean, "+ NEW") == 0) {
        return false;
    }

    for (int i = 0; i < MAX_PROFILES; ++i) {
        if (profiles_[i].active && natural_compare(profiles_[i].name, clean) == 0 &&
            std::strlen(profiles_[i].name) == static_cast<size_t>(len)) {
            bool same = true;
            for (int k = 0; k < len; ++k) {
                if (std::toupper(static_cast<unsigned char>(profiles_[i].name[k])) != clean[k]) same = false;
            }
            if (same) return false;
        }
    }
    return true;
}

const char* IfProfileManager::validate_candidate(const IfProfile& cand, int ignore_slot,
                                                 const char** conflict_name) const {
    if (conflict_name) *conflict_name = nullptr;
    if (cand.low_hz >= cand.high_hz) return "INVALID RF RANGE";
    if (!valid_conv_range(cand, cand.rx)) return "RX VFO OUT OF RANGE";
    if (!valid_conv_range(cand, cand.tx)) return "TX VFO OUT OF RANGE";

    if (ignore_slot != 0) {
        for (int i = 1; i < MAX_PROFILES; ++i) {
            if (!profiles_[i].active || i == ignore_slot) continue;
            if (std::max(cand.low_hz, profiles_[i].low_hz) < std::min(cand.high_hz, profiles_[i].high_hz)) {
                if (conflict_name) *conflict_name = profiles_[i].name;
                return "RANGE CONFLICT WITH";
            }
        }
    }
    return nullptr;
}

int IfProfileManager::create_profile(const IfProfile& cand) {
    for (int i = 1; i < MAX_PROFILES; ++i) {
        if (!profiles_[i].active) {
            profiles_[i] = cand;
            profiles_[i].active = true;
            return i;
        }
    }
    return -1;
}

bool IfProfileManager::delete_profile(int slot) {
    if (slot <= 0 || slot >= MAX_PROFILES || !profiles_[slot].active) return false;
    profiles_[slot] = IfProfile{};
    return true;
}

} // namespace vfo
