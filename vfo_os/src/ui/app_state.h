#pragma once

#include <cstdint>
#include "hal/hw_probe.h"
#include "hal/ui_events.h"
#include "model/tuning_model.h"
#include "model/memory_model.h"
#include "model/if_profile_model.h"
#include "model/config_engine.h"
#include "ui/color_schemes.h"
#include "rf/synth_math.h"

namespace vfo {

class SynthManager;
class SweepEngine;
class NvramManager;
class Graphics;

enum class ScreenId : uint8_t {
    SPLASH = 0,
    FREQ_VIEW,
    MEM_VIEW,
    MENU,
    TEXT_ENTRY,
    MEM_EDIT,
    BROWSER,
    MEM_CREATE_MULTI,
    GROUP_DELETE,
    IF_PROFILES,
    COLOR_SCHEMES,
    CONFIG,
    CALIBRATION,
    SPECTRUM,
    STATUS
};

// Callback origin when Text Entry finishes
enum class TextEntryPurpose : uint8_t {
    MEM_EDIT_DESC = 0,
    MEM_EDIT_NEW_GROUP,
    MEM_VIEW_NEW_GROUP,
    MENU_NEW_GROUP,
    MEM_MULTI_DESC,
    IF_NEW_PROFILE
};

struct TextEntryState {
    static constexpr int FIELD_LEN   = 10;
    static constexpr int SHIFT_LIMIT = 9;
    static constexpr int BUF_LEN     = SHIFT_LIMIT + FIELD_LEN + SHIFT_LIMIT; // 28 chars

    char             title[28]{};
    char             saved[FIELD_LEN + 1]{};
    char             buf[BUF_LEN]{};
    int              window_start = SHIFT_LIMIT;
    int              cursor       = 0; // 0 .. FIELD_LEN - 1
    uint8_t          charset_mode = 0; // 0=AB, 1=12, 2=:/
    ScreenId         return_screen = ScreenId::FREQ_VIEW;
    TextEntryPurpose purpose       = TextEntryPurpose::MEM_EDIT_DESC;

    bool             error_popup   = false;
    char             error_msg[28]{};

    void begin(const char* hdr_title, const char* initial_text, ScreenId ret_scr,
               TextEntryPurpose purp, int initial_cursor_override = -1);
    char current_char() const { return buf[window_start + cursor]; }
    void set_current_char(char c) { buf[window_start + cursor] = c; }
    void sync_charset_to_char();
    void rotate_drum(int steps);
    void cycle_charset();
    void move_cursor(int delta);
    void clear_current_char();
    void delete_shift_left();
    void clear_all();
    void extract_visible_trimmed(char out_str[FIELD_LEN + 1]) const;
};

struct VfoViewState {
    bool group_wheel_open   = false;
    int  group_wheel_idx    = 0;
    bool out_of_range_popup = false;
    bool oor_dismissed      = false;
    int64_t last_oor_synth_hz = -1;

    // Optional terminal direct frequency entry buffer (e.g. typing "145.500" + Enter)
    bool tui_num_active     = false;
    char tui_num_buf[18]{};
};

struct MenuState {
    static constexpr int ITEM_COUNT = 11;
    int      selected       = 0; // 0..10 in MENU_ORDER
    ScreenId entered_from   = ScreenId::FREQ_VIEW;
    ScreenId last_main_view = ScreenId::FREQ_VIEW; // Tracks FREQ_VIEW vs MEM_VIEW
    bool     has_main_origin = false;
    bool     popup_open     = false;
    char     popup_line1[28]{};
    char     popup_line2[28]{};
};

enum class MemEditOrigin : uint8_t {
    SAVE_FROM_MEM_VIEW = 0,
    EDIT_EXISTING      = 1,
    COPY_FROM_BROWSER  = 2,
    CREATE_M_PLUS      = 3
};

struct MemEditState {
    MemEditOrigin origin        = MemEditOrigin::SAVE_FROM_MEM_VIEW;
    ScreenId      return_screen = ScreenId::MEM_VIEW;
    int           slot_number   = 0;
    MemoryEntry   draft{};
    int64_t       saved_tx_hz   = 160000000LL;
    int           mplus_cursor_hint = -1;

    int           page          = 0;     // 0 or 1
    int           focus_idx     = 0;     // Field index on current page
    bool          editing_field = false; // True when actively adjusting focused field
    MemoryEntry   field_backup{};
    int           slot_backup   = 0;
    int           step_idx      = 5;     // 0..7: 10M, 1M, 100k, 10k, 1k, 100, 10, 1 Hz
    int           group_wheel_idx = 0;
};

enum class BrowserMode : uint8_t {
    MEM_DELETE = 0,
    MEM_EDIT   = 1,
    MEM_COPY   = 2
};

enum class BrowserSubScreen : uint8_t {
    LIST = 0,
    SORT,
    FILTER_LIST,
    FILTER_DRAFT,
    CONFIRM_DEL
};

struct BrowserFilterSpec {
    bool        mem_any   = true;
    int         mem_lo    = 0;
    int         mem_hi    = 799;
    GroupFilter group{};
    bool        rx_any    = true;
    int64_t     rx_lo_hz  = 10000LL;
    int64_t     rx_hi_hz  = 509000000LL;

    bool equals(const BrowserFilterSpec& o) const {
        return mem_any == o.mem_any && mem_lo == o.mem_lo && mem_hi == o.mem_hi &&
               group.kind == o.group.kind && group.group_id == o.group.group_id &&
               rx_any == o.rx_any && rx_lo_hz == o.rx_lo_hz && rx_hi_hz == o.rx_hi_hz;
    }
};

struct BrowserState {
    BrowserMode       mode       = BrowserMode::MEM_EDIT;
    BrowserSubScreen  sub        = BrowserSubScreen::LIST;
    int               cursor_row = 0;
    int               sort_col   = 0;    // 0=MEM#, 1=DESC, 2=RX FREQ
    bool              sort_asc   = true;
    int               draft_sort_col = 0;
    bool              draft_sort_asc = true;

    BrowserFilterSpec applied_filter{};
    BrowserFilterSpec working_filter{};
    BrowserFilterSpec filter_backup{};
    int               filter_row     = 0; // 0=MEM#, 1=GROUP, 2=RX FREQ
    int               draft_endpoint = 0; // 0=lo, 1=hi
    int               draft_grp_idx  = 0;

    // Bitset of checked memory slots (800 bits = 25 x uint32_t = 100 bytes)
    uint32_t          checked_bits[25]{};
    bool              smooth_scroll  = false; // Configurable per-screen pixel scrolling toggle
    int               scroll_px      = 0;

    void clear_checked();
    bool is_checked(int slot) const;
    void toggle_checked(int slot);
    int  checked_count() const;
    int  build_matching_slots(const MemoryBank& bank, uint16_t out_slots[MemoryBank::MAX_MEMORIES]) const;
};

struct MemMultiState {
    enum class Step : uint8_t { FIELDS = 0, REVIEW_QTY, CONFIRM } step = Step::FIELDS;
    int         page          = 0;    // 0 or 1
    int         focus_idx     = 0;
    bool        editing_field = false;

    int         start_mem     = -1;   // -1 = ANY, else 0..799
    int         group_id      = -1;   // -1 = UNGROUPED, else 0..31
    int         grp_wheel_idx = 0;
    char        base_desc[11]{};
    PowerLevel  power         = PowerLevel::HIGH;
    int         desc_inc      = 1;    // 0..99 (defaults to 1)
    int64_t     rx_start_hz   = 145000000LL;
    int64_t     rx_inc_hz     = 25000LL;
    int64_t     tx_offset_hz  = 0LL;
    int         freq_step_idx = 2;    // 0..7
    int         quantity      = 1;    // 1..99

    // Snapshot for CANCEL during field edit
    int64_t     field_backup  = 0;
};

struct GroupDelState {
    bool confirm_open = false;
    int  focus_pane   = 0; // 0 = source group wheel, 1 = destination wheel
    int  src_idx      = 0;
    int  dst_idx      = 0; // 0 = NONE, 1..N = other groups
};

struct IfProfScreenState {
    enum class Sub : uint8_t {
        MANAGER = 0,
        REVIEW,
        FIELD_EDIT,
        CONFIRM_SAVE,
        CONFIRM_DEL,
        ERROR_MODAL
    } sub = Sub::MANAGER;

    ScreenId return_screen  = ScreenId::MENU;
    int      wheel_idx      = 0;
    int      editing_slot   = 0; // -1 when creating a brand-new user profile
    IfProfile draft{};
    IfProfile field_snapshot{};
    bool     tx_side        = false; // false = RX, true = TX
    int      focus_idx      = 0;
    int      digit_idx      = 2;
    Sub      error_return   = Sub::REVIEW;
    char     err_line1[28]{};
    char     err_line2[28]{};
};

struct ColorSchemeScreenState {
    int  focus_pane   = 0; // 0 = scheme wheel (left), 1 = target wheel (right)
    int  scheme_idx   = static_cast<int>(ThemeId::CYBERPUNK);
    int  target_idx   = static_cast<int>(ThemeTarget::FREQ_VIEW);
    bool dirty_nvram  = false;
};

struct ConfigScreenState {
    ScreenId return_screen  = ScreenId::MENU;
    int      selected_row   = 0;
    bool     editing        = false;
    ConfigId editing_id     = ConfigId::TX_POLARITY;
    int64_t  draft_val      = 0;
    int      digit_idx      = 2;

    bool     confirm_open   = false;
    ConfigId pending_action = ConfigId::ERASE_MEM_GRP;
    bool     error_open     = false;
    char     error_msg[28]{};
    bool     modified_since_open = false;

    // Smooth pixel-row scrolling state (enabled on Config screen per requirements!)
    bool     smooth_scroll  = true;
    int      scroll_px      = 0; // Current pixel Y offset (row * 16)
    int      target_px      = 0; // Target pixel Y offset (selected_row * 16)
};

struct CalibrationState {
    ConfigId    cal_id         = ConfigId::SI5351_CAL;
    ActiveSynth synth_target   = ActiveSynth::SI5351A;
    int64_t     ref_freq_hz    = 10000000LL; // 10 MHz for Si5351A, 160 MHz for CMT2300A
    int32_t     orig_ppb       = 0;
    int32_t     draft_ppb      = 0;
    int         step_idx       = 3; // Steps: 100000, 10000, 1000, 100, 10, 1 ppb
    bool        rf_output_on   = true;
};

struct SpectrumState {
    bool     saved_soft_output_on = false;
    double   step_mhz             = 0.100; // Encoder center step
    bool     exit_visible         = false;
    uint32_t exit_hide_ms         = 0;
};

struct StatusScreenState {
    uint8_t popup = 0; // 0 = none, 1 = TXLINE, 2 = EN-LINE
};

// Master single-core application controller shared by TFT and USB Serial TUI
class AppController {
public:
    AppController(const HardwareCapabilities& caps, NvramManager& nvram,
                  SynthManager* synth = nullptr, SweepEngine* sweep = nullptr);

    // Boot sequence: loads NVRAM, resolves startup frequency & startup view
    void startup(bool raw_tx_gpio, bool raw_ext_out_gpio, uint32_t now_ms);

    // Sequential single-core event handler for both physical controls and USB Serial TUI
    void handle_event(const UiEvent& ev, uint32_t now_ms);

    // Periodic tick for splash timeout, smooth scrolling interpolation, TX settle, and Spectrum sweeps
    void tick(uint32_t now_ms);

    // Renders the active screen onto the 284x76 RGB565 TFT framebuffer
    void render_tft(Graphics& gfx);

    // Dirty flags so TFT and TUI draw independently without forcing redundant redraws
    bool tft_dirty() const { return tft_dirty_; }
    bool tui_dirty() const { return tui_dirty_; }
    void clear_tft_dirty() { tft_dirty_ = false; }
    void clear_tui_dirty() { tui_dirty_ = false; }
    void mark_tui_dirty()  { tui_dirty_ = true; }

    // Accessors for TUI renderer & host unit tests
    ScreenId                    screen() const { return screen_; }
    const HardwareCapabilities& caps() const   { return caps_; }
    const ColorScheme&          active_scheme() const;
    int                         knob_phase() const { return knob_phase_; }
    uint32_t                    last_now_ms() const { return last_now_ms_; }
    bool                        raw_tx_gpio() const { return raw_tx_gpio_; }
    bool                        raw_ext_gpio() const { return raw_ext_gpio_; }

    TuningModel                 tuning{};
    MemoryBank                  memories{};
    IfProfileManager            if_profiles{};
    ConfigEngine                config{};
    ThemeAssignments            themes{};
    SynthChainResult            synth_status{};

    // Screen state instances
    TextEntryState              text_entry{};
    VfoViewState                vfo_view{};
    MenuState                   menu{};
    MemEditState                mem_edit{};
    BrowserState                browser{};
    MemMultiState               mem_multi{};
    GroupDelState               group_del{};
    IfProfScreenState           if_screen{};
    ColorSchemeScreenState      color_screen{};
    ConfigScreenState           cfg_screen{};
    CalibrationState            cal_screen{};
    SpectrumState               spec_screen{};
    StatusScreenState           status_screen{};

    // Brightness callback hook so main.cpp updates hardware PWM when BACKLIGHT changes
    void (*on_backlight_change)(uint8_t pct) = nullptr;
    void (*on_encoder_dir_change)(bool rev)  = nullptr;

    // Navigation & persistence helpers exposed to screen modules
    void switch_screen(ScreenId next);
    void enter_menu(ScreenId from);
    void open_text_entry(const char* title, const char* initial, ScreenId ret_scr,
                         TextEntryPurpose purpose, int cursor_override = -1);
    void complete_text_entry();
    void refresh_rf_chain();
    void update_tx_line_state(bool raw_gpio_high, uint32_t now_ms, bool is_transition);
    void update_ext_out_state(bool raw_gpio_high);
    uint32_t next_rng();

    void commit_single_memory(int slot);
    void commit_all_nvram();
    void commit_metadata_nvram();
    void commit_reset_scope(ConfigId action_id);

    void set_calibration_live(ActiveSynth target, int64_t ref_hz, int32_t cal_ppb, bool rf_on);
    void end_calibration_live();

    void start_spectrum_hw();
    void stop_spectrum_hw();
    SweepEngine* sweep_engine() { return sweep_; }

private:
    HardwareCapabilities caps_{};
    NvramManager&        nvram_;
    SynthManager*        synth_          = nullptr;
    SweepEngine*         sweep_          = nullptr;

    ScreenId             screen_         = ScreenId::FREQ_VIEW;
    bool                 tft_dirty_      = true;
    bool                 tui_dirty_      = true;
    int                  knob_phase_     = 0;
    uint32_t             splash_until_ms_ = 0;
    uint32_t             last_anim_ms_    = 0;
    uint32_t             last_now_ms_     = 0;
    uint32_t             rng_state_      = 0xA53C9E17UL;
    bool                 raw_tx_gpio_    = false;
    bool                 raw_ext_gpio_   = false;
};

// Per-screen event & TFT render functions implemented in src/ui/screens/*.cpp
void handle_splash_event(AppController& app, const UiEvent& ev);
void render_splash_tft(AppController& app, Graphics& gfx);

void handle_menu_event(AppController& app, const UiEvent& ev);
void render_menu_tft(AppController& app, Graphics& gfx);

void handle_text_entry_event(AppController& app, const UiEvent& ev);
void render_text_entry_tft(AppController& app, Graphics& gfx);

void handle_vfo_mem_event(AppController& app, const UiEvent& ev);
void render_vfo_mem_tft(AppController& app, Graphics& gfx);

void begin_mem_edit_screen(AppController& app, MemEditOrigin origin, ScreenId ret_scr, int slot_num = 0);
void handle_mem_edit_event(AppController& app, const UiEvent& ev);
void render_mem_edit_tft(AppController& app, Graphics& gfx);

void begin_mem_multi_screen(AppController& app);
void handle_mem_multi_event(AppController& app, const UiEvent& ev);
void render_mem_multi_tft(AppController& app, Graphics& gfx);

void begin_browser_screen(AppController& app, BrowserMode mode);
void handle_browser_event(AppController& app, const UiEvent& ev);
void render_browser_tft(AppController& app, Graphics& gfx);

void begin_group_del_screen(AppController& app);
void handle_group_del_event(AppController& app, const UiEvent& ev);
void render_group_del_tft(AppController& app, Graphics& gfx);

void begin_if_prof_screen(AppController& app, ScreenId ret_scr, int jump_to_slot = -1);
void handle_if_prof_event(AppController& app, const UiEvent& ev);
void render_if_prof_tft(AppController& app, Graphics& gfx);

void begin_color_scheme_screen(AppController& app);
void handle_color_scheme_event(AppController& app, const UiEvent& ev);
void render_color_scheme_tft(AppController& app, Graphics& gfx);

void begin_config_screen(AppController& app, ScreenId ret_scr, int jump_to_vis_idx = -1);
void handle_config_event(AppController& app, const UiEvent& ev);
void render_config_tft(AppController& app, Graphics& gfx);

void begin_calibration_screen(AppController& app, ConfigId cal_id);
void handle_calibration_event(AppController& app, const UiEvent& ev);
void render_calibration_tft(AppController& app, Graphics& gfx);

void begin_spectrum_screen(AppController& app);
void handle_spectrum_event(AppController& app, const UiEvent& ev);
void render_spectrum_tft(AppController& app, Graphics& gfx);

void begin_status_screen(AppController& app);
void handle_status_event(AppController& app, const UiEvent& ev);
void render_status_tft(AppController& app, Graphics& gfx);

} // namespace vfo
