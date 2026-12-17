#pragma once

#include <cstdint>
#include <cstddef>
#include "model/memory_model.h"
#include "model/if_profile_model.h"
#include "model/config_engine.h"
#include "ui/color_schemes.h"

namespace vfo {

// Abstract flash storage interface so NvramManager runs identically on RP2040 XIP flash
// and on a 72 KB RAM buffer in host unit tests.
class IFlashStorage {
public:
    static constexpr uint32_t SECTOR_SIZE  = 4096;
    static constexpr uint32_t PAGE_SIZE    = 256;
    static constexpr uint32_t BANK_SECTORS = 9; // Sector 0 = Meta/Cfg/IF/Grp, Sectors 1..8 = 800 Memories
    static constexpr uint32_t BANK_BYTES   = BANK_SECTORS * SECTOR_SIZE; // 36,864 bytes
    static constexpr uint32_t TOTAL_BYTES  = 2 * BANK_BYTES;             // 73,728 bytes (72 KB)

    virtual ~IFlashStorage() = default;
    virtual void read(uint32_t rel_offset, void* dst, size_t len) const = 0;
    virtual void erase_sector(uint32_t rel_sector_offset) = 0;
    virtual void program_pages(uint32_t rel_offset, const void* src, size_t len) = 0;
};

#ifdef PICO_BUILD
// Real RP2040 hardware flash implementation anchored at the top 72 KB of 2 MB Flash
class Rp2040FlashStorage : public IFlashStorage {
public:
    void read(uint32_t rel_offset, void* dst, size_t len) const override;
    void erase_sector(uint32_t rel_sector_offset) override;
    void program_pages(uint32_t rel_offset, const void* src, size_t len) override;
};
#endif

// IEEE 802.3 CRC32 utility
uint32_t crc32_compute(const void* data, size_t len, uint32_t init = 0xFFFFFFFFUL);

class NvramManager {
public:
    explicit NvramManager(IFlashStorage& flash) : flash_(flash) {}

    // Loads from Bank A / Bank B. Automatically repairs a corrupted bank from the valid mirror,
    // or initializes both banks to factory defaults if neither is valid.
    void load_or_init(ConfigEngine& cfg, ThemeAssignments& themes,
                      IfProfileManager& if_mgr, MemoryBank& mem_bank);

    // Commits only metadata sector (Config, Calibrations, Themes, IF Profiles, and 32 Groups) to both banks
    void save_metadata(const ConfigEngine& cfg, const ThemeAssignments& themes,
                       const IfProfileManager& if_mgr, const MemoryBank& mem_bank);

    // Commits a single modified memory slot (only erases/programs 1 memory sector + Sector 0 per bank)
    void save_single_memory(int mem_slot, const ConfigEngine& cfg, const ThemeAssignments& themes,
                            const IfProfileManager& if_mgr, const MemoryBank& mem_bank);

    // Commits all dirty memory sectors + metadata to both banks (used by Create Multiple, Delete, Group Delete, Resets)
    void save_all(const ConfigEngine& cfg, const ThemeAssignments& themes,
                  const IfProfileManager& if_mgr, const MemoryBank& mem_bank);

    // Executes one of the 4 scoped resets from configuration_requirements.md and persists to both banks
    void execute_reset_scope(ConfigId action_id, ConfigEngine& cfg, ThemeAssignments& themes,
                             IfProfileManager& if_mgr, MemoryBank& mem_bank);

    uint32_t active_sequence() const { return sequence_; }
    bool     repaired_on_boot() const { return repaired_on_boot_; }

private:
    bool validate_bank(int bank_idx, uint32_t& out_seq) const;
    void unpack_bank(int bank_idx, ConfigEngine& cfg, ThemeAssignments& themes,
                     IfProfileManager& if_mgr, MemoryBank& mem_bank) const;
    void write_full_bank(int bank_idx, uint32_t seq, const ConfigEngine& cfg,
                         const ThemeAssignments& themes, const IfProfileManager& if_mgr,
                         const MemoryBank& mem_bank);
    void write_metadata_sector(int bank_idx, uint32_t seq, uint32_t mem_crc,
                               const ConfigEngine& cfg, const ThemeAssignments& themes,
                               const IfProfileManager& if_mgr, const MemoryBank& mem_bank);
    void write_memory_sector(int bank_idx, int mem_sec_idx_0_to_7, const MemoryBank& mem_bank);
    uint32_t compute_ram_mem_crc(const MemoryBank& mem_bank) const;

    IFlashStorage& flash_;
    uint32_t       sequence_         = 0;
    bool           repaired_on_boot_ = false;
};

} // namespace vfo
