#include "model/memory_model.h"
#include "memory_words.h"
#include <cstring>
#include <cctype>
#include <cstdio>
#include <algorithm>

namespace vfo {

namespace {
void trim_copy_10(const char* src, int max_n, char out[11]) {
    int len = 0;
    for (int i = 0; i < max_n && src[i] != '\0'; ++i) {
        out[len++] = src[i];
    }
    while (len > 0 && out[len - 1] == ' ') --len;
    out[len] = '\0';
}

void space_pad_10(const char* src, char out[10]) {
    bool ended = false;
    for (int i = 0; i < 10; ++i) {
        if (!ended && src && src[i] != '\0') {
            out[i] = src[i];
        } else {
            ended = true;
            out[i] = ' ';
        }
    }
}
} // namespace

MemoryRecordRaw MemoryEntry::to_raw() const {
    MemoryRecordRaw raw{};
    if (!valid) {
        std::memset(&raw, 0xFF, sizeof(raw));
        return raw;
    }
    raw.rx_freq_hz       = static_cast<uint64_t>(rx_hz);
    raw.tx_freq_hz       = static_cast<uint64_t>(tx_hz);
    raw.rit_hz           = rit_hz;
    raw.xit_hz           = xit_hz;
    raw.group_mask       = groups;
    space_pad_10(desc, raw.description);
    raw.power_synth      = static_cast<uint8_t>(power) & 0x03U;
    raw.flags            = static_cast<uint8_t>(0x01U | ((static_cast<uint8_t>(split) & 0x03U) << 1));
    raw.tuning_step      = tuning_step;
    raw.rx_prof_override = IF_PROFILE_AUTO;
    raw.tx_prof_override = IF_PROFILE_AUTO;
    raw.reserved         = 0x00;
    return raw;
}

MemoryEntry MemoryEntry::from_raw(const MemoryRecordRaw& raw) {
    MemoryEntry e{};
    if (raw.rx_freq_hz == 0xFFFFFFFFFFFFFFFFULL || (raw.flags & 0x01U) == 0) {
        e.valid = false;
        return e;
    }
    e.valid       = true;
    e.rx_hz       = static_cast<int64_t>(raw.rx_freq_hz);
    e.tx_hz       = static_cast<int64_t>(raw.tx_freq_hz);
    e.rit_hz      = raw.rit_hz;
    e.xit_hz      = raw.xit_hz;
    e.groups      = raw.group_mask;
    trim_copy_10(raw.description, 10, e.desc);
    uint8_t p     = raw.power_synth & 0x03U;
    e.power       = (p <= 2) ? static_cast<PowerLevel>(p) : PowerLevel::HIGH;
    uint8_t sp    = (raw.flags >> 1) & 0x03U;
    e.split       = (sp <= 2) ? static_cast<SplitMode>(sp) : SplitMode::OFF;
    e.tuning_step = (raw.tuning_step < TuningModel::ZOOM_COUNT) ? raw.tuning_step : 2;
    return e;
}

GroupRecordRaw GroupEntry::to_raw() const {
    GroupRecordRaw raw{};
    if (!active) {
        std::memset(&raw, 0xFF, sizeof(raw));
        return raw;
    }
    space_pad_10(name, raw.name);
    raw.flags    = 0x01U;
    raw.reserved = 0x00U;
    return raw;
}

GroupEntry GroupEntry::from_raw(const GroupRecordRaw& raw) {
    GroupEntry g{};
    if (raw.flags == 0xFFU || (raw.flags & 0x01U) == 0) {
        g.active = false;
        return g;
    }
    trim_copy_10(raw.name, 10, g.name);
    g.active = (g.name[0] != '\0');
    return g;
}

bool generate_description(const char* base_desc, int desc_inc, int index, char out_buf[11]) {
    if (!base_desc || !out_buf) return false;
    if (desc_inc < 0 || desc_inc > 99) return false;
    if (index < 0 || index > 98) return false;

    int len = static_cast<int>(std::strlen(base_desc));
    while (len > 0 && base_desc[len - 1] == ' ') --len;
    if (len > 10) return false;

    if (desc_inc == 0) {
        std::memcpy(out_buf, base_desc, static_cast<size_t>(len));
        out_buf[len] = '\0';
        return true;
    }

    // Split base_desc[0..len) into prefix + trailing ASCII digits suffix
    int split_pos = len;
    while (split_pos > 0 && std::isdigit(static_cast<unsigned char>(base_desc[split_pos - 1]))) {
        --split_pos;
    }

    int suffix_len = len - split_pos;
    int start_num = 1;
    int min_digits = 1;

    if (suffix_len > 0) {
        start_num = 0;
        for (int i = split_pos; i < len; ++i) {
            start_num = start_num * 10 + (base_desc[i] - '0');
        }
        min_digits = suffix_len;
    }

    int new_num = start_num + index * desc_inc;
    char num_str[16]{};
    std::snprintf(num_str, sizeof(num_str), "%0*d", min_digits, new_num);
    int num_len = static_cast<int>(std::strlen(num_str));

    if (split_pos + num_len > 10) {
        return false; // "DESC TOO LONG!"
    }

    std::memcpy(out_buf, base_desc, static_cast<size_t>(split_pos));
    std::memcpy(out_buf + split_pos, num_str, static_cast<size_t>(num_len));
    out_buf[split_pos + num_len] = '\0';
    return true;
}

MemoryBank::MemoryBank() {
    clear_all();
}

void MemoryBank::clear_all() {
    for (int i = 0; i < MAX_MEMORIES; ++i) records_[i] = MemoryEntry{};
    for (int i = 0; i < MAX_GROUPS; ++i)   groups_[i]  = GroupEntry{};
    active_filter = GroupFilter{};
    selected_slot = -1;
}

int MemoryBank::occupied_count() const {
    int n = 0;
    for (int i = 0; i < MAX_MEMORIES; ++i) {
        if (records_[i].valid) ++n;
    }
    return n;
}

int MemoryBank::lowest_free_slot(int start_from) const {
    int s = std::max(0, start_from);
    for (int i = s; i < MAX_MEMORIES; ++i) {
        if (!records_[i].valid) return i;
    }
    return -1;
}

void MemoryBank::write_slot(int num, const MemoryEntry& entry) {
    if (num < 0 || num >= MAX_MEMORIES) return;
    records_[num] = entry;
    records_[num].valid = true;
}

void MemoryBank::delete_slot(int num) {
    if (num < 0 || num >= MAX_MEMORIES) return;
    records_[num] = MemoryEntry{};
    if (selected_slot == num) selected_slot = -1;
}

int MemoryBank::group_count() const {
    int n = 0;
    for (int i = 0; i < MAX_GROUPS; ++i) {
        if (groups_[i].active) ++n;
    }
    return n;
}

int MemoryBank::sorted_group_ids(int out_ids[MAX_GROUPS]) const {
    int n = 0;
    for (int i = 0; i < MAX_GROUPS; ++i) {
        if (groups_[i].active) out_ids[n++] = i;
    }
    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
            int cmp = natural_compare(groups_[out_ids[i]].name, groups_[out_ids[j]].name);
            if (cmp > 0 || (cmp == 0 && out_ids[i] > out_ids[j])) {
                std::swap(out_ids[i], out_ids[j]);
            }
        }
    }
    return n;
}

bool MemoryBank::can_create_group_name(const char* raw_name) const {
    if (!raw_name || group_count() >= MAX_GROUPS) return false;

    char clean[16]{};
    int s = 0;
    while (raw_name[s] == ' ') ++s;
    int len = 0;
    for (int i = s; raw_name[i] != '\0' && len < 12; ++i) {
        clean[len++] = static_cast<char>(std::toupper(static_cast<unsigned char>(raw_name[i])));
    }
    while (len > 0 && clean[len - 1] == ' ') clean[--len] = '\0';
    if (len == 0 || len > 10) return false;

    // Strip punctuation/spaces like mockup's create_group check for reserved names
    char stripped[16]{};
    int slen = 0;
    for (int i = 0; i < len; ++i) {
        char c = clean[i];
        if (c != ' ' && c != '+' && c != '_' && c != '-') {
            stripped[slen++] = c;
        }
    }
    stripped[slen] = '\0';
    if (slen == 0 ||
        std::strcmp(stripped, "ALL") == 0 ||
        std::strcmp(stripped, "NEW") == 0 ||
        std::strcmp(stripped, "UNGROUPED") == 0 ||
        std::strcmp(stripped, "NONE") == 0 ||
        std::strcmp(stripped, "NOGROUPS") == 0) {
        return false;
    }

    for (int i = 0; i < MAX_GROUPS; ++i) {
        if (!groups_[i].active) continue;
        if (std::strlen(groups_[i].name) == static_cast<size_t>(len)) {
            bool eq = true;
            for (int k = 0; k < len; ++k) {
                if (std::toupper(static_cast<unsigned char>(groups_[i].name[k])) != clean[k]) eq = false;
            }
            if (eq) return false;
        }
    }
    return true;
}

int MemoryBank::create_group(const char* raw_name) {
    if (!can_create_group_name(raw_name)) return -1;
    char clean[11]{};
    int s = 0;
    while (raw_name[s] == ' ') ++s;
    int len = 0;
    for (int i = s; raw_name[i] != '\0' && len < 10; ++i) {
        clean[len++] = static_cast<char>(std::toupper(static_cast<unsigned char>(raw_name[i])));
    }
    while (len > 0 && clean[len - 1] == ' ') clean[--len] = '\0';

    for (int i = 0; i < MAX_GROUPS; ++i) {
        if (!groups_[i].active) {
            groups_[i].active = true;
            std::strcpy(groups_[i].name, clean);
            return i;
        }
    }
    return -1;
}

int MemoryBank::group_member_count(int group_id) const {
    if (group_id < 0 || group_id >= MAX_GROUPS || !groups_[group_id].active) return 0;
    uint32_t mask = (1UL << group_id);
    int n = 0;
    for (int i = 0; i < MAX_MEMORIES; ++i) {
        if (records_[i].valid && (records_[i].groups & mask) != 0) ++n;
    }
    return n;
}

bool MemoryBank::delete_group(int source_id, int reassign_to_id) {
    if (source_id < 0 || source_id >= MAX_GROUPS || !groups_[source_id].active) return false;
    uint32_t src_mask = (1UL << source_id);
    uint32_t dst_mask = (reassign_to_id >= 0 && reassign_to_id < MAX_GROUPS &&
                         reassign_to_id != source_id && groups_[reassign_to_id].active)
                        ? (1UL << reassign_to_id) : 0UL;

    for (int i = 0; i < MAX_MEMORIES; ++i) {
        if (records_[i].valid && (records_[i].groups & src_mask) != 0) {
            records_[i].groups = (records_[i].groups & ~src_mask) | dst_mask;
        }
    }
    groups_[source_id] = GroupEntry{};

    if (active_filter.kind == GroupFilterKind::GROUP_ID && active_filter.group_id == source_id) {
        active_filter.kind = GroupFilterKind::ALL;
        active_filter.group_id = 0;
    }
    return true;
}

bool MemoryBank::is_eligible(int num, const GroupFilter& f) const {
    if (num < 0 || num >= MAX_MEMORIES || !records_[num].valid) return false;
    switch (f.kind) {
        case GroupFilterKind::ALL:
            return true;
        case GroupFilterKind::UNGROUPED:
            return records_[num].groups == 0;
        case GroupFilterKind::GROUP_ID:
            if (f.group_id >= MAX_GROUPS || !groups_[f.group_id].active) return true;
            return (records_[num].groups & (1UL << f.group_id)) != 0;
    }
    return true;
}

int MemoryBank::match_tuning(const TuningModel& t) const {
    if (selected_slot >= 0 && selected_slot < MAX_MEMORIES && records_[selected_slot].matches(t)) {
        return selected_slot;
    }
    for (int i = 0; i < MAX_MEMORIES; ++i) {
        if (records_[i].matches(t)) return i;
    }
    return -1;
}

bool MemoryBank::recall(int num, TuningModel& t) {
    if (num < 0 || num >= MAX_MEMORIES || !records_[num].valid) return false;
    const MemoryEntry& r = records_[num];
    selected_slot = num;
    t.rx_hz       = r.rx_hz;
    t.tx_hz       = r.tx_hz;
    t.rit_hz      = r.rit_hz;
    t.xit_hz      = r.xit_hz;
    t.power_level = r.power;
    t.split_mode  = r.split;
    if (r.split != SplitMode::OFF) {
        t.last_split_mode = r.split;
    }
    t.scroll_to_cursor();
    return true;
}

bool MemoryBank::navigate(TuningModel& t, int steps) {
    if (steps == 0 || t.tx_locked()) return false;

    // Collect eligible memory numbers sorted by (rx_hz, number)
    uint16_t sorted[MAX_MEMORIES];
    int n = 0;
    for (int i = 0; i < MAX_MEMORIES; ++i) {
        if (is_eligible(i, active_filter)) {
            sorted[n++] = static_cast<uint16_t>(i);
        }
    }
    if (n == 0) return false;

    std::sort(sorted, sorted + n, [this](uint16_t a, uint16_t b) {
        if (records_[a].rx_hz != records_[b].rx_hz) {
            return records_[a].rx_hz < records_[b].rx_hz;
        }
        return a < b;
    });

    int dir = (steps > 0) ? 1 : -1;
    int count = (steps > 0) ? steps : -steps;

    int cur_match = match_tuning(t);
    int64_t key_rx = t.rx_hz;
    int key_num = (cur_match >= 0) ? cur_match : (dir > 0 ? -1 : MAX_MEMORIES);

    int target_idx = -1;
    if (dir > 0) {
        // bisect_right on (rx_hz, num)
        int idx = 0;
        while (idx < n) {
            int s = sorted[idx];
            if (records_[s].rx_hz > key_rx ||
                (records_[s].rx_hz == key_rx && s > key_num)) {
                break;
            }
            ++idx;
        }
        if (idx >= n) return false; // End-stop (do not wrap)
        target_idx = std::min(n - 1, idx + (count - 1));
    } else {
        // bisect_left - 1 on (rx_hz, num)
        int idx = 0;
        while (idx < n) {
            int s = sorted[idx];
            if (records_[s].rx_hz > key_rx ||
                (records_[s].rx_hz == key_rx && s >= key_num)) {
                break;
            }
            ++idx;
        }
        int prev = idx - 1;
        if (prev < 0) return false; // End-stop
        target_idx = std::max(0, prev - (count - 1));
    }

    return recall(sorted[target_idx], t);
}

void MemoryBank::generate_auto_word_desc(uint32_t rng_seed, char out_desc[11]) const {
    for (int attempt = 0; attempt < 256; ++attempt) {
        uint32_t mix = rng_seed + static_cast<uint32_t>(attempt) * 2654435761UL;
        int w_idx = static_cast<int>(mix % MEMORY_WORD_COUNT);
        int num   = static_cast<int>((mix >> 16) % 100);

        char cand[11]{};
        std::snprintf(cand, sizeof(cand), "%s%02d", memory_words[w_idx], num);

        bool collision = false;
        for (int i = 0; i < MAX_MEMORIES; ++i) {
            if (records_[i].valid && std::strcmp(records_[i].desc, cand) == 0) {
                collision = true;
                break;
            }
        }
        if (!collision) {
            std::strcpy(out_desc, cand);
            return;
        }
    }
    std::strcpy(out_desc, "MEM00");
}

void MemoryBank::prepare_mplus_defaults(const TuningModel& t, MemoryEntry& out_entry, int& out_initial_cursor) const {
    out_entry = MemoryEntry{};
    out_entry.valid       = true;
    out_entry.rit_hz      = 0;
    out_entry.xit_hz      = 0;
    out_entry.split       = SplitMode::OFF;
    out_entry.groups      = 0;
    out_entry.tuning_step = 2;
    out_initial_cursor    = 0;

    if (!has_prev_create_) {
        out_entry.rx_hz = t.min_allowed_hz();
        out_entry.tx_hz = out_entry.rx_hz;
        out_entry.power = PowerLevel::LOW;
        out_entry.desc[0] = '\0';
        return;
    }

    // Pre-populate whole MHz of previous M+ creation (clamped to allowed bands)
    int64_t whole_mhz_hz = (prev_create_rx_ / 1000000LL) * 1000000LL;
    out_entry.rx_hz = t.snap_to_bands(whole_mhz_hz, 1);
    out_entry.tx_hz = out_entry.rx_hz;
    out_entry.power = prev_create_pwr_;

    int len = static_cast<int>(std::strlen(prev_create_desc_));
    if (len == 0) return;

    // Case 1: Leading digits (e.g. "21BOB" -> "22", cursor right after "22" to append)
    if (std::isdigit(static_cast<unsigned char>(prev_create_desc_[0]))) {
        int dlen = 0;
        int val = 0;
        while (dlen < len && std::isdigit(static_cast<unsigned char>(prev_create_desc_[dlen]))) {
            val = val * 10 + (prev_create_desc_[dlen] - '0');
            ++dlen;
        }
        int width = std::clamp(dlen, 1, 10);
        char buf[32]{};
        std::snprintf(buf, sizeof(buf), "%0*d", width, val + 1);
        if (std::strlen(buf) <= 10) {
            std::strcpy(out_entry.desc, buf);
            out_initial_cursor = std::min<int>(9, static_cast<int>(std::strlen(buf)));
        }
        return;
    }

    // Case 2: Trailing digits (e.g. "SALLY10" or "JIM 10" -> " 11" with single leading space, cursor at 0 to prepend)
    if (std::isdigit(static_cast<unsigned char>(prev_create_desc_[len - 1]))) {
        int split_pos = len;
        while (split_pos > 0 && std::isdigit(static_cast<unsigned char>(prev_create_desc_[split_pos - 1]))) {
            --split_pos;
        }
        int dlen = len - split_pos;
        int val = 0;
        for (int i = split_pos; i < len; ++i) {
            val = val * 10 + (prev_create_desc_[i] - '0');
        }
        int width = std::clamp(dlen, 1, 10);
        char buf[32]{};
        std::snprintf(buf, sizeof(buf), " %0*d", width, val + 1);
        if (std::strlen(buf) <= 10) {
            std::strcpy(out_entry.desc, buf);
            out_initial_cursor = 0;
        }
    }
}

void MemoryBank::record_mplus_created(const MemoryEntry& created) {
    has_prev_create_ = true;
    prev_create_rx_  = created.rx_hz;
    prev_create_pwr_ = created.power;
    std::strncpy(prev_create_desc_, created.desc, 10);
    prev_create_desc_[10] = '\0';
}

} // namespace vfo
