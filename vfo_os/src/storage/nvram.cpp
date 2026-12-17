#include "storage/nvram.h"
#include <cstring>
#include <algorithm>

#ifdef PICO_BUILD
#include "pico/stdlib.h"
#include "hardware/flash.h"
#include "hardware/sync.h"
#endif

namespace vfo {

uint32_t crc32_compute(const void* data, size_t len, uint32_t crc) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < len; ++i) {
        crc ^= p[i];
        for (int b = 0; b < 8; ++b) {
            if (crc & 1U) crc = (crc >> 1) ^ 0xEDB88320UL;
            else          crc >>= 1;
        }
    }
    return ~crc;
}

#ifdef PICO_BUILD
namespace {
constexpr uint32_t FLASH_NVRAM_BASE = PICO_FLASH_SIZE_BYTES - IFlashStorage::TOTAL_BYTES;
}

void Rp2040FlashStorage::read(uint32_t rel_offset, void* dst, size_t len) const {
    const uint8_t* xip_ptr = reinterpret_cast<const uint8_t*>(XIP_BASE + FLASH_NVRAM_BASE + rel_offset);
    std::memcpy(dst, xip_ptr, len);
}

void Rp2040FlashStorage::erase_sector(uint32_t rel_sector_offset) {
    uint32_t ints = save_and_disable_interrupts();
    flash_range_erase(FLASH_NVRAM_BASE + rel_sector_offset, SECTOR_SIZE);
    restore_interrupts(ints);
}

void Rp2040FlashStorage::program_pages(uint32_t rel_offset, const void* src, size_t len) {
    uint32_t ints = save_and_disable_interrupts();
    flash_range_program(FLASH_NVRAM_BASE + rel_offset, static_cast<const uint8_t*>(src), len);
    restore_interrupts(ints);
}
#endif

namespace {

constexpr uint32_t NVRAM_MAGIC   = 0x56464F31UL; // 'VFO1'
constexpr uint16_t NVRAM_VERSION = 1;
constexpr int      MEMS_PER_SEC  = 100;          // 100 * 40 B = 4000 B <= 4096 B

struct __attribute__((packed)) IfProfileRaw {
    uint8_t  flags;        // bit 0 = active
    char     name[10];     // space-padded
    uint8_t  rx_mode;
    uint8_t  tx_mode;
    uint8_t  reserved[3];
    int64_t  low_hz;
    int64_t  high_hz;
    int64_t  rx_if_hz;
    int64_t  tx_if_hz;
};
static_assert(sizeof(IfProfileRaw) == 48, "IfProfileRaw size check");

struct __attribute__((packed)) ConfigBlobRaw {
    uint8_t  tx_polarity;
    uint8_t  output_enable;
    uint8_t  default_power;
    uint8_t  tx_tuning_allowed;
    uint8_t  encoder_reverse;
    uint8_t  startup_view;
    uint8_t  backlight_pct;
    uint8_t  splash_enabled;
    uint16_t tx_settle_ms;
    uint8_t  aux_output_mode;
    uint8_t  output_multiplier;
    uint32_t si5351_xtal_hz;
    int64_t  si5351_min_hz;
    int64_t  si5351_max_hz;
    int32_t  si5351_cal_ppb;
    int32_t  cmt2300_cal_ppb;
    int64_t  aux_freq_hz;
    uint8_t  theme_freq;
    uint8_t  theme_mem;
    uint8_t  theme_spec;
    uint8_t  theme_menu;
    uint8_t  reserved[16];
};

struct __attribute__((packed)) Sector0Layout {
    uint32_t       magic;
    uint16_t       version;
    uint16_t       reserved0;
    uint32_t       sequence;
    uint32_t       mem_table_crc32; // CRC32 over all 800 MemoryRecordRaw structs (32,000 bytes)
    ConfigBlobRaw  cfg;
    IfProfileRaw   if_profiles[IfProfileManager::MAX_PROFILES]; // 16 * 48 = 768 B
    GroupRecordRaw groups[MemoryBank::MAX_GROUPS];              // 32 * 12 = 384 B
    uint32_t       sector0_crc32;                               // CRC32 of bytes [0 .. offsetof(sector0_crc32))
};
static_assert(sizeof(Sector0Layout) <= IFlashStorage::SECTOR_SIZE, "Sector0Layout must fit in 4 KB");

void pack_if_profile(const IfProfile& src, IfProfileRaw& dst) {
    std::memset(&dst, 0, sizeof(dst));
    if (!src.active) return;
    dst.flags = 0x01U;
    bool ended = false;
    for (int i = 0; i < 10; ++i) {
        if (!ended && src.name[i] != '\0') dst.name[i] = src.name[i];
        else { ended = true; dst.name[i] = ' '; }
    }
    dst.rx_mode  = static_cast<uint8_t>(src.rx.mode);
    dst.tx_mode  = static_cast<uint8_t>(src.tx.mode);
    dst.low_hz   = src.low_hz;
    dst.high_hz  = src.high_hz;
    dst.rx_if_hz = src.rx.if_hz;
    dst.tx_if_hz = src.tx.if_hz;
}

void unpack_if_profile(const IfProfileRaw& src, IfProfile& dst) {
    dst = IfProfile{};
    if ((src.flags & 0x01U) == 0) return;
    dst.active = true;
    int len = 0;
    for (int i = 0; i < 10; ++i) dst.name[len++] = src.name[i];
    while (len > 0 && dst.name[len - 1] == ' ') --len;
    dst.name[len] = '\0';
    dst.rx.mode  = (src.rx_mode <= 3) ? static_cast<IfConvMode>(src.rx_mode) : IfConvMode::DIRECT;
    dst.tx.mode  = (src.tx_mode <= 3) ? static_cast<IfConvMode>(src.tx_mode) : IfConvMode::DIRECT;
    dst.low_hz   = src.low_hz;
    dst.high_hz  = src.high_hz;
    dst.rx.if_hz = src.rx_if_hz;
    dst.tx.if_hz = src.tx_if_hz;
}

uint32_t bank_base_offset(int bank_idx) {
    return (bank_idx == 0) ? 0U : IFlashStorage::BANK_BYTES;
}

} // namespace

uint32_t NvramManager::compute_ram_mem_crc(const MemoryBank& mem_bank) const {
    uint32_t crc = 0xFFFFFFFFUL;
    for (int i = 0; i < MemoryBank::MAX_MEMORIES; ++i) {
        MemoryRecordRaw raw = mem_bank.slot(i).to_raw();
        // Incremental CRC step
        const uint8_t* p = reinterpret_cast<const uint8_t*>(&raw);
        for (size_t k = 0; k < sizeof(raw); ++k) {
            crc ^= p[k];
            for (int b = 0; b < 8; ++b) {
                if (crc & 1U) crc = (crc >> 1) ^ 0xEDB88320UL;
                else          crc >>= 1;
            }
        }
    }
    return ~crc;
}

bool NvramManager::validate_bank(int bank_idx, uint32_t& out_seq) const {
    uint32_t base = bank_base_offset(bank_idx);
    Sector0Layout s0{};
    flash_.read(base, &s0, sizeof(s0));

    if (s0.magic != NVRAM_MAGIC || s0.version != NVRAM_VERSION) {
        return false;
    }

    uint32_t calc_s0_crc = crc32_compute(&s0, offsetof(Sector0Layout, sector0_crc32));
    if (calc_s0_crc != s0.sector0_crc32) {
        return false;
    }

    // Verify all 800 MemoryRecordRaw records across Sectors 1..8
    uint32_t crc = 0xFFFFFFFFUL;
    MemoryRecordRaw sec_buf[MEMS_PER_SEC];
    for (int sec = 0; sec < 8; ++sec) {
        uint32_t sec_off = base + static_cast<uint32_t>(sec + 1) * IFlashStorage::SECTOR_SIZE;
        flash_.read(sec_off, sec_buf, sizeof(sec_buf));
        const uint8_t* p = reinterpret_cast<const uint8_t*>(sec_buf);
        for (size_t k = 0; k < sizeof(sec_buf); ++k) {
            crc ^= p[k];
            for (int b = 0; b < 8; ++b) {
                if (crc & 1U) crc = (crc >> 1) ^ 0xEDB88320UL;
                else          crc >>= 1;
            }
        }
    }
    if ((~crc) != s0.mem_table_crc32) {
        return false;
    }

    out_seq = s0.sequence;
    return true;
}

void NvramManager::unpack_bank(int bank_idx, ConfigEngine& cfg, ThemeAssignments& themes,
                               IfProfileManager& if_mgr, MemoryBank& mem_bank) const {
    uint32_t base = bank_base_offset(bank_idx);
    Sector0Layout s0{};
    flash_.read(base, &s0, sizeof(s0));

    ConfigValues& v = cfg.values;
    v.tx_polarity       = (s0.cfg.tx_polarity <= 2)   ? static_cast<TxPolarity>(s0.cfg.tx_polarity) : TxPolarity::HIGH_TX;
    v.output_enable     = (s0.cfg.output_enable <= 4) ? static_cast<OutputEnableMode>(s0.cfg.output_enable) : OutputEnableMode::SOFT_OFF;
    v.default_power     = (s0.cfg.default_power <= 2) ? static_cast<PowerLevel>(s0.cfg.default_power) : PowerLevel::HIGH;
    v.tx_tuning_allowed = (s0.cfg.tx_tuning_allowed != 0);
    v.encoder_reverse   = (s0.cfg.encoder_reverse != 0);
    v.startup_view      = (s0.cfg.startup_view <= 2)  ? static_cast<StartupView>(s0.cfg.startup_view) : StartupView::MENU;
    v.backlight_pct     = std::clamp<uint8_t>(s0.cfg.backlight_pct, 10, 100);
    v.splash_enabled    = (s0.cfg.splash_enabled != 0);
    v.tx_settle_ms      = std::min<uint16_t>(s0.cfg.tx_settle_ms, 1000);
    v.si5351_xtal_hz    = (s0.cfg.si5351_xtal_hz == 27000000U) ? 27000000U : 25000000U;
    v.si5351_min_hz     = std::clamp<int64_t>(s0.cfg.si5351_min_hz, 10000LL, 200000000LL);
    v.si5351_max_hz     = std::clamp<int64_t>(s0.cfg.si5351_max_hz, v.si5351_min_hz, 200000000LL);
    v.si5351_cal_ppb    = std::clamp<int32_t>(s0.cfg.si5351_cal_ppb, -200000, 200000);
    v.cmt2300_cal_ppb   = std::clamp<int32_t>(s0.cfg.cmt2300_cal_ppb, -200000, 200000);
    v.aux_output_mode   = (s0.cfg.aux_output_mode <= 2) ? static_cast<AuxOutputMode>(s0.cfg.aux_output_mode) : AuxOutputMode::OFF;
    v.aux_freq_hz       = std::clamp<int64_t>(s0.cfg.aux_freq_hz, 10000LL, 200000000LL);
    v.output_multiplier = std::clamp<uint8_t>(s0.cfg.output_multiplier, 1, 4);

    auto sanitize_theme = [](uint8_t t, ThemeId fallback) -> ThemeId {
        return (t < static_cast<uint8_t>(ThemeId::COUNT)) ? static_cast<ThemeId>(t) : fallback;
    };
    themes.freq_view = sanitize_theme(s0.cfg.theme_freq, ThemeId::CYBERPUNK);
    themes.mem_view  = sanitize_theme(s0.cfg.theme_mem,  ThemeId::ICE_BLUE);
    themes.spectrum  = sanitize_theme(s0.cfg.theme_spec, ThemeId::CYBERPUNK);
    themes.menu      = sanitize_theme(s0.cfg.theme_menu, ThemeId::CYBERPUNK);

    for (int i = 0; i < IfProfileManager::MAX_PROFILES; ++i) {
        unpack_if_profile(s0.if_profiles[i], if_mgr.profile_mut(i));
    }
    // Guarantee slot 0 DEFAULT is always valid
    if (!if_mgr.profile(0).active) {
        if_mgr.reset_to_factory();
    } else {
        std::strcpy(if_mgr.profile_mut(0).name, "DEFAULT");
        if_mgr.profile_mut(0).low_hz  = IfProfileManager::RF_MIN_HZ;
        if_mgr.profile_mut(0).high_hz = IfProfileManager::RF_MAX_HZ;
    }

    mem_bank.clear_all();
    for (int g = 0; g < MemoryBank::MAX_GROUPS; ++g) {
        mem_bank.group_mut(g) = GroupEntry::from_raw(s0.groups[g]);
    }

    MemoryRecordRaw sec_buf[MEMS_PER_SEC];
    for (int sec = 0; sec < 8; ++sec) {
        uint32_t sec_off = base + static_cast<uint32_t>(sec + 1) * IFlashStorage::SECTOR_SIZE;
        flash_.read(sec_off, sec_buf, sizeof(sec_buf));
        for (int k = 0; k < MEMS_PER_SEC; ++k) {
            int slot = sec * MEMS_PER_SEC + k;
            mem_bank.slot_mut(slot) = MemoryEntry::from_raw(sec_buf[k]);
        }
    }
}

void NvramManager::write_metadata_sector(int bank_idx, uint32_t seq, uint32_t mem_crc,
                                         const ConfigEngine& cfg, const ThemeAssignments& themes,
                                         const IfProfileManager& if_mgr, const MemoryBank& mem_bank) {
    alignas(4) uint8_t page_buf[IFlashStorage::SECTOR_SIZE];
    std::memset(page_buf, 0xFF, sizeof(page_buf));

    Sector0Layout& s0 = *reinterpret_cast<Sector0Layout*>(page_buf);
    std::memset(&s0, 0, sizeof(s0));
    s0.magic           = NVRAM_MAGIC;
    s0.version         = NVRAM_VERSION;
    s0.sequence        = seq;
    s0.mem_table_crc32 = mem_crc;

    const ConfigValues& v = cfg.values;
    s0.cfg.tx_polarity       = static_cast<uint8_t>(v.tx_polarity);
    s0.cfg.output_enable     = static_cast<uint8_t>(v.output_enable);
    s0.cfg.default_power     = static_cast<uint8_t>(v.default_power);
    s0.cfg.tx_tuning_allowed = v.tx_tuning_allowed ? 1U : 0U;
    s0.cfg.encoder_reverse   = v.encoder_reverse ? 1U : 0U;
    s0.cfg.startup_view      = static_cast<uint8_t>(v.startup_view);
    s0.cfg.backlight_pct     = v.backlight_pct;
    s0.cfg.splash_enabled    = v.splash_enabled ? 1U : 0U;
    s0.cfg.tx_settle_ms      = v.tx_settle_ms;
    s0.cfg.aux_output_mode   = static_cast<uint8_t>(v.aux_output_mode);
    s0.cfg.output_multiplier = v.output_multiplier;
    s0.cfg.si5351_xtal_hz    = v.si5351_xtal_hz;
    s0.cfg.si5351_min_hz     = v.si5351_min_hz;
    s0.cfg.si5351_max_hz     = v.si5351_max_hz;
    s0.cfg.si5351_cal_ppb    = v.si5351_cal_ppb;
    s0.cfg.cmt2300_cal_ppb   = v.cmt2300_cal_ppb;
    s0.cfg.aux_freq_hz       = v.aux_freq_hz;
    s0.cfg.theme_freq        = static_cast<uint8_t>(themes.freq_view);
    s0.cfg.theme_mem         = static_cast<uint8_t>(themes.mem_view);
    s0.cfg.theme_spec        = static_cast<uint8_t>(themes.spectrum);
    s0.cfg.theme_menu        = static_cast<uint8_t>(themes.menu);

    for (int i = 0; i < IfProfileManager::MAX_PROFILES; ++i) {
        pack_if_profile(if_mgr.profile(i), s0.if_profiles[i]);
    }
    for (int g = 0; g < MemoryBank::MAX_GROUPS; ++g) {
        s0.groups[g] = mem_bank.group(g).to_raw();
    }

    s0.sector0_crc32 = crc32_compute(&s0, offsetof(Sector0Layout, sector0_crc32));

    uint32_t base = bank_base_offset(bank_idx);
    flash_.erase_sector(base);
    // Program only the pages covering Sector0Layout (rounded up to 256-byte page boundary)
    size_t prog_bytes = ((sizeof(Sector0Layout) + IFlashStorage::PAGE_SIZE - 1) / IFlashStorage::PAGE_SIZE) *
                        IFlashStorage::PAGE_SIZE;
    flash_.program_pages(base, page_buf, prog_bytes);
}

void NvramManager::write_memory_sector(int bank_idx, int mem_sec_idx_0_to_7, const MemoryBank& mem_bank) {
    alignas(4) uint8_t sec_buf[IFlashStorage::SECTOR_SIZE];
    std::memset(sec_buf, 0xFF, sizeof(sec_buf));

    MemoryRecordRaw* recs = reinterpret_cast<MemoryRecordRaw*>(sec_buf);
    int base_slot = mem_sec_idx_0_to_7 * MEMS_PER_SEC;
    for (int k = 0; k < MEMS_PER_SEC; ++k) {
        recs[k] = mem_bank.slot(base_slot + k).to_raw();
    }

    // Check if flash sector already matches byte-for-byte to avoid redundant erase wear!
    uint32_t flash_off = bank_base_offset(bank_idx) +
                         static_cast<uint32_t>(mem_sec_idx_0_to_7 + 1) * IFlashStorage::SECTOR_SIZE;
    uint8_t existing[IFlashStorage::SECTOR_SIZE];
    flash_.read(flash_off, existing, sizeof(existing));
    if (std::memcmp(existing, sec_buf, MEMS_PER_SEC * sizeof(MemoryRecordRaw)) == 0) {
        return;
    }

    flash_.erase_sector(flash_off);
    flash_.program_pages(flash_off, sec_buf, IFlashStorage::SECTOR_SIZE);
}

void NvramManager::write_full_bank(int bank_idx, uint32_t seq, const ConfigEngine& cfg,
                                   const ThemeAssignments& themes, const IfProfileManager& if_mgr,
                                   const MemoryBank& mem_bank) {
    // Write memory sectors 1..8 first, then commit Sector 0 header + CRCs last so commit is atomic!
    for (int sec = 0; sec < 8; ++sec) {
        write_memory_sector(bank_idx, sec, mem_bank);
    }
    uint32_t mem_crc = compute_ram_mem_crc(mem_bank);
    write_metadata_sector(bank_idx, seq, mem_crc, cfg, themes, if_mgr, mem_bank);
}

void NvramManager::load_or_init(ConfigEngine& cfg, ThemeAssignments& themes,
                                IfProfileManager& if_mgr, MemoryBank& mem_bank) {
    repaired_on_boot_ = false;
    uint32_t seq_a = 0, seq_b = 0;
    bool ok_a = validate_bank(0, seq_a);
    bool ok_b = validate_bank(1, seq_b);

    if (ok_a && ok_b) {
        if (seq_a >= seq_b) {
            sequence_ = seq_a;
            unpack_bank(0, cfg, themes, if_mgr, mem_bank);
            if (seq_a != seq_b) {
                write_full_bank(1, sequence_, cfg, themes, if_mgr, mem_bank);
                repaired_on_boot_ = true;
            }
        } else {
            sequence_ = seq_b;
            unpack_bank(1, cfg, themes, if_mgr, mem_bank);
            write_full_bank(0, sequence_, cfg, themes, if_mgr, mem_bank);
            repaired_on_boot_ = true;
        }
    } else if (ok_a && !ok_b) {
        sequence_ = seq_a;
        unpack_bank(0, cfg, themes, if_mgr, mem_bank);
        write_full_bank(1, sequence_, cfg, themes, if_mgr, mem_bank);
        repaired_on_boot_ = true;
    } else if (!ok_a && ok_b) {
        sequence_ = seq_b;
        unpack_bank(1, cfg, themes, if_mgr, mem_bank);
        write_full_bank(0, sequence_, cfg, themes, if_mgr, mem_bank);
        repaired_on_boot_ = true;
    } else {
        // First boot on blank/unformatted flash: initialize factory state into both banks
        cfg.restore_defaults(true);
        themes = ThemeAssignments{};
        if_mgr.reset_to_factory();
        mem_bank.clear_all();
        sequence_ = 1;
        write_full_bank(0, sequence_, cfg, themes, if_mgr, mem_bank);
        write_full_bank(1, sequence_, cfg, themes, if_mgr, mem_bank);
    }
}

void NvramManager::save_metadata(const ConfigEngine& cfg, const ThemeAssignments& themes,
                                 const IfProfileManager& if_mgr, const MemoryBank& mem_bank) {
    ++sequence_;
    uint32_t mem_crc = compute_ram_mem_crc(mem_bank);
    write_metadata_sector(0, sequence_, mem_crc, cfg, themes, if_mgr, mem_bank);
    write_metadata_sector(1, sequence_, mem_crc, cfg, themes, if_mgr, mem_bank);
}

void NvramManager::save_single_memory(int mem_slot, const ConfigEngine& cfg, const ThemeAssignments& themes,
                                      const IfProfileManager& if_mgr, const MemoryBank& mem_bank) {
    if (mem_slot < 0 || mem_slot >= MemoryBank::MAX_MEMORIES) return;
    ++sequence_;
    int sec = mem_slot / MEMS_PER_SEC;
    uint32_t mem_crc = compute_ram_mem_crc(mem_bank);

    // Update Bank A completely (mem sector then header), then Bank B completely
    write_memory_sector(0, sec, mem_bank);
    write_metadata_sector(0, sequence_, mem_crc, cfg, themes, if_mgr, mem_bank);

    write_memory_sector(1, sec, mem_bank);
    write_metadata_sector(1, sequence_, mem_crc, cfg, themes, if_mgr, mem_bank);
}

void NvramManager::save_all(const ConfigEngine& cfg, const ThemeAssignments& themes,
                            const IfProfileManager& if_mgr, const MemoryBank& mem_bank) {
    ++sequence_;
    write_full_bank(0, sequence_, cfg, themes, if_mgr, mem_bank);
    write_full_bank(1, sequence_, cfg, themes, if_mgr, mem_bank);
}

void NvramManager::execute_reset_scope(ConfigId action_id, ConfigEngine& cfg, ThemeAssignments& themes,
                                       IfProfileManager& if_mgr, MemoryBank& mem_bank) {
    // Exact truth table from configuration_requirements.md lines 95-102:
    // ERASE_MEM_GRP : Erase Memories + Groups
    // ERASE_IF      : Erase User IF Profiles + Reset DEFAULT IF profile
    // RESET_CONFIG  : Reset General Configuration (Retain Calibrations & Themes)
    // FACTORY_RESET : Erase Memories+Groups, Erase+Reset IF, Reset General Config + Calibrations + Themes
    if (action_id == ConfigId::ERASE_MEM_GRP || action_id == ConfigId::FACTORY_RESET) {
        mem_bank.clear_all();
    }
    if (action_id == ConfigId::ERASE_IF || action_id == ConfigId::FACTORY_RESET) {
        if_mgr.reset_to_factory();
    }
    if (action_id == ConfigId::RESET_CONFIG) {
        cfg.restore_defaults(false); // Retain oscillator calibrations
    } else if (action_id == ConfigId::FACTORY_RESET) {
        cfg.restore_defaults(true);  // Reset oscillator calibrations too
        themes = ThemeAssignments{};
    }

    save_all(cfg, themes, if_mgr, mem_bank);
}

} // namespace vfo
