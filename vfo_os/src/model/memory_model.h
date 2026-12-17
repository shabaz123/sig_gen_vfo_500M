#pragma once

#include <cstdint>
#include "model/tuning_model.h"
#include "model/if_profile_model.h"

namespace vfo {

constexpr uint8_t IF_PROFILE_AUTO = 0x00;

// Exact 40-byte NVRAM Memory Record format per vfo_project_requirements.md
struct __attribute__((packed)) MemoryRecordRaw {
    uint64_t rx_freq_hz;       // 8 bytes (0xFFFFFFFFFFFFFFFFULL = empty/erased slot)
    uint64_t tx_freq_hz;       // 8 bytes
    int16_t  rit_hz;           // 2 bytes
    int16_t  xit_hz;           // 2 bytes
    uint32_t group_mask;       // 4 bytes
    char     description[10];  // 10 bytes (space-padded ASCII, no NUL required)
    uint8_t  power_synth;      // 1 byte (bits 0..1: PowerLevel 0=L,1=M,2=H)
    uint8_t  flags;            // 1 byte (bit 0 = valid, bits 1..2 = SplitMode)
    uint8_t  tuning_step;      // 1 byte (zoom level 0..5)
    uint8_t  rx_prof_override; // 1 byte (0x00 = IF_PROFILE_AUTO)
    uint8_t  tx_prof_override; // 1 byte (0x00 = IF_PROFILE_AUTO)
    uint8_t  reserved;         // 1 byte (0x00)
};
static_assert(sizeof(MemoryRecordRaw) == 40, "MemoryRecordRaw must be exactly 40 bytes");

// Exact 12-byte NVRAM Group Record format per vfo_project_requirements.md
struct __attribute__((packed)) GroupRecordRaw {
    char    name[10]; // 10 bytes (space-padded ASCII)
    uint8_t flags;    // 1 byte (bit 0 = valid/active)
    uint8_t reserved; // 1 byte
};
static_assert(sizeof(GroupRecordRaw) == 12, "GroupRecordRaw must be exactly 12 bytes");

struct MemoryEntry {
    bool       valid       = false;
    int64_t    rx_hz       = 160000000LL;
    int64_t    tx_hz       = 160000000LL;
    int16_t    rit_hz      = 0;
    int16_t    xit_hz      = 0;
    uint32_t   groups      = 0;
    char       desc[11]{}; // Trimmed NUL-terminated uppercase string (0..10 chars)
    PowerLevel power       = PowerLevel::HIGH;
    SplitMode  split       = SplitMode::OFF;
    uint8_t    tuning_step = 2;

    bool matches(const TuningModel& t) const {
        return valid &&
               rx_hz == t.rx_hz &&
               tx_hz == t.tx_hz &&
               rit_hz == static_cast<int16_t>(t.rit_hz) &&
               xit_hz == static_cast<int16_t>(t.xit_hz) &&
               power == t.power_level &&
               split == t.split_mode;
    }

    MemoryRecordRaw to_raw() const;
    static MemoryEntry from_raw(const MemoryRecordRaw& raw);
};

struct GroupEntry {
    bool active = false;
    char name[11]{}; // Trimmed NUL-terminated uppercase string (1..10 chars)

    GroupRecordRaw to_raw() const;
    static GroupEntry from_raw(const GroupRecordRaw& raw);
};

enum class GroupFilterKind : uint8_t {
    ALL       = 0,
    GROUP_ID  = 1,
    UNGROUPED = 2
};

struct GroupFilter {
    GroupFilterKind kind     = GroupFilterKind::ALL;
    uint8_t         group_id = 0;
};

// Pure stateless description generator per description_increment_pseudocode.txt
// Returns true on success (writing NUL-terminated result <= 10 chars into out_buf[11]),
// or false on overflow / invalid bounds.
bool generate_description(const char* base_desc, int desc_inc, int index, char out_buf[11]);

class MemoryBank {
public:
    static constexpr int MAX_MEMORIES = 800; // 000..799
    static constexpr int MAX_GROUPS   = 32;  // 0..31

    MemoryBank();

    void clear_all();

    // Direct slot access
    const MemoryEntry& slot(int num) const { return records_[num]; }
    MemoryEntry& slot_mut(int num) { return records_[num]; }
    int occupied_count() const;
    int free_count() const { return MAX_MEMORIES - occupied_count(); }
    int lowest_free_slot(int start_from = 0) const;

    void write_slot(int num, const MemoryEntry& entry);
    void delete_slot(int num);

    // Group management
    const GroupEntry& group(int id) const { return groups_[id]; }
    GroupEntry& group_mut(int id) { return groups_[id]; }
    int group_count() const;
    int sorted_group_ids(int out_ids[MAX_GROUPS]) const;
    bool can_create_group_name(const char* raw_name) const;
    int create_group(const char* raw_name);
    int group_member_count(int group_id) const;
    bool delete_group(int source_id, int reassign_to_id = -1); // reassign_to_id < 0 means NONE

    // Active Memory View filter & selection
    GroupFilter active_filter{};
    int         selected_slot = -1; // -1 if none

    bool is_eligible(int num, const GroupFilter& f) const;

    // Returns matched memory number (0..799) or -1 if live VFO does not match any occupied memory
    int match_tuning(const TuningModel& t) const;

    // Recalls memory num into TuningModel
    bool recall(int num, TuningModel& t);

    // Directional Memory View encoder navigation (blocked during TX!)
    // Tie-breaks identical RX frequencies in ascending # order when CW (steps > 0)
    // and descending # order when CCW (steps < 0).
    bool navigate(TuningModel& t, int steps);

    // Generates an unused 8-char random word description ("WORD00".."WORD99")
    void generate_auto_word_desc(uint32_t rng_seed, char out_desc[11]) const;

    // Sticky Memory Create (M+) state & pre-population rules (vfo_project_requirements.md line 222)
    void prepare_mplus_defaults(const TuningModel& t, MemoryEntry& out_entry, int& out_initial_cursor) const;
    void record_mplus_created(const MemoryEntry& created);

private:
    MemoryEntry records_[MAX_MEMORIES]{};
    GroupEntry  groups_[MAX_GROUPS]{};

    // Sticky M+ Create state (RAM-resident across session)
    bool       has_prev_create_ = false;
    int64_t    prev_create_rx_  = 0;
    PowerLevel prev_create_pwr_ = PowerLevel::LOW;
    char       prev_create_desc_[11]{};
};

} // namespace vfo
