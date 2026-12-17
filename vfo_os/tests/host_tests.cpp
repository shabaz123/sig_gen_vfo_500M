#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <cassert>

#include "drivers/si5351_solver.h"
#include "rf/synth_math.h"
#include "model/tuning_model.h"
#include "model/if_profile_model.h"
#include "model/memory_model.h"
#include "model/config_engine.h"
#include "storage/nvram.h"
#include "graphics/graphics.h"
#include "ui/app_state.h"
#include "ui/ui_widgets.h"
#include "hal/board_pins.h"
#include "tui/tui_input.h"
#include "tui/tui_views.h"

namespace {

int g_tests_run    = 0;
int g_tests_failed = 0;

#define CHECK(cond) do { \
    ++g_tests_run; \
    if (!(cond)) { \
        std::printf("[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        ++g_tests_failed; \
    } \
} while (0)

// In-memory 72 KB mock Flash for testing NVRAM dual-bank persistence & corruption recovery
class MockFlashStorage : public vfo::IFlashStorage {
public:
    uint8_t mem[TOTAL_BYTES];
    int     erase_count   = 0;
    int     program_count = 0;

    MockFlashStorage() { std::memset(mem, 0xFF, sizeof(mem)); }

    void read(uint32_t rel_offset, void* dst, size_t len) const override {
        assert(rel_offset + len <= TOTAL_BYTES);
        std::memcpy(dst, mem + rel_offset, len);
    }

    void erase_sector(uint32_t rel_sector_offset) override {
        assert(rel_sector_offset % SECTOR_SIZE == 0);
        assert(rel_sector_offset + SECTOR_SIZE <= TOTAL_BYTES);
        std::memset(mem + rel_sector_offset, 0xFF, SECTOR_SIZE);
        ++erase_count;
    }

    void program_pages(uint32_t rel_offset, const void* src, size_t len) override {
        assert(rel_offset % PAGE_SIZE == 0);
        assert(len % PAGE_SIZE == 0);
        assert(rel_offset + len <= TOTAL_BYTES);
        const uint8_t* s = static_cast<const uint8_t*>(src);
        // Emulate real NOR flash: programming only clears bits (1 -> 0)
        for (size_t i = 0; i < len; ++i) {
            mem[rel_offset + i] &= s[i];
        }
        ++program_count;
    }

    void corrupt_byte(uint32_t rel_offset) {
        mem[rel_offset] ^= 0x5AU;
    }
};

void test_si5351_and_cmt2300_solvers() {
    using namespace vfo;

    // 10 kHz (R-divider active), 7.1 MHz, 10 MHz, 127 MHz, 145.5 MHz, 180 MHz (div-by-4)
    const int64_t freqs[] = { 10000LL, 500000LL, 7100000LL, 10000000LL, 127000000LL, 145500000LL, 180000000LL };
    for (int64_t f : freqs) {
        Si5351Plan p25 = Si5351Solver::solve(f, 25000000, 0);
        CHECK(p25.valid);
        CHECK(std::fabs(p25.actual_hz - static_cast<double>(f)) < 5.0);
        if (f > 150000000LL) {
            CHECK(p25.div_by_4 && p25.ms_div == 4);
        } else {
            CHECK(!p25.div_by_4 && (p25.ms_div % 2 == 0));
        }

        Si5351Plan p27 = Si5351Solver::solve(f, 27000000, 0);
        CHECK(p27.valid);
        CHECK(std::fabs(p27.actual_hz - static_cast<double>(f)) < 5.0);
    }

    // Calibration direction check (+10 ppm = +10000 ppb on 10 MHz -> +100 Hz)
    Si5351Plan p_cal = Si5351Solver::solve(10000000LL, 25000000, 10000);
    CHECK(p_cal.valid);
    CHECK(std::fabs(p_cal.actual_hz - 10000100.0) < 1.0);

    // CMT2300A solver across Bands 5, 4, 3, 2 and gaps
    CHECK(Cmt2300Solver::is_in_vfo_bands(145500000LL));
    CHECK(Cmt2300Solver::is_in_vfo_bands(225123010LL));
    CHECK(Cmt2300Solver::is_in_vfo_bands(433920000LL));
    CHECK(!Cmt2300Solver::is_in_vfo_bands(175000000LL)); // In 169-190 MHz gap
    CHECK(!Cmt2300Solver::is_in_vfo_bands(868000000LL)); // Band 1 omitted per spec

    Cmt2300PllPlan cp = Cmt2300Solver::solve(145500000LL, 0);
    CHECK(cp.valid && cp.divider == 12);
    CHECK(std::fabs(cp.actual_hz - 145500000.0) < 5.0);
}

void test_synth_chain_handover_and_multiplier() {
    using namespace vfo;
    TuningModel t;
    IfProfileManager ifm;
    ConfigValues cfg;

    // Default IF = DIRECT, MULT = x1:
    // 14.200 MHz -> Si5351A
    t.rx_hz = 14200000LL;
    auto r1 = SynthChainPlanner::evaluate(t, ifm, cfg, true, true, false);
    CHECK(r1.in_range && r1.target_synth == ActiveSynth::SI5351A && r1.synth_hz == 14200000LL);

    // Boundary 127.000 MHz -> Si5351A (since si5351_max_hz defaults to 127 MHz)
    t.rx_hz = 127000000LL;
    auto r2 = SynthChainPlanner::evaluate(t, ifm, cfg, true, true, false);
    CHECK(r2.in_range && r2.target_synth == ActiveSynth::SI5351A);

    // 127.000 100 MHz -> hands over to CMT2300A!
    t.rx_hz = 127000100LL;
    auto r3 = SynthChainPlanner::evaluate(t, ifm, cfg, true, true, false);
    CHECK(r3.in_range && r3.target_synth == ActiveSynth::CMT2300A);

    // Factory 160.000 MHz -> valid in CMT2300A with DEFAULT=DIRECT!
    t.rx_hz = 160000000LL;
    auto r4 = SynthChainPlanner::evaluate(t, ifm, cfg, true, true, false);
    CHECK(r4.in_range && r4.target_synth == ActiveSynth::CMT2300A && r4.synth_hz == 160000000LL);

    // OUTPUT_MULT = x4 (e.g. quadrature SDR mixer):
    // 7.050 MHz * 4 = 28.200 MHz -> Si5351A
    cfg.output_multiplier = 4;
    t.rx_hz = 7050000LL;
    auto r5 = SynthChainPlanner::evaluate(t, ifm, cfg, true, true, false);
    CHECK(r5.in_range && r5.synth_hz == 28200000LL && r5.target_synth == ActiveSynth::SI5351A);

    // 145.000 MHz * 4 = 580.000 MHz -> OUT OF RANGE!
    t.rx_hz = 145000000LL;
    auto r6 = SynthChainPlanner::evaluate(t, ifm, cfg, true, true, false);
    CHECK(!r6.in_range && r6.target_synth == ActiveSynth::OUT_OF_RANGE && r6.synth_hz == 580000000LL);

    // Partial hardware: only CMT2300A attached -> 14.2 MHz is OUT OF RANGE, 145 MHz x1 is CMT2300A
    cfg.output_multiplier = 1;
    t.rx_hz = 14200000LL;
    CHECK(!SynthChainPlanner::evaluate(t, ifm, cfg, false, true, false).in_range);
    t.rx_hz = 145000000LL;
    CHECK(SynthChainPlanner::evaluate(t, ifm, cfg, false, true, false).target_synth == ActiveSynth::CMT2300A);
}

void test_tuning_split_fine_and_trims() {
    using namespace vfo;
    TuningModel t;
    t.configure_bands(true, true, false, 10000LL, 127000000LL);
    // Continuous [10 kHz..169 MHz], [190..339 MHz], [380..509 MHz]
    CHECK(t.band_count() == 3);
    CHECK(t.bands()[0].low_hz == 10000LL && t.bands()[0].high_hz == 169000000LL);

    // Band jumping across 169..190 MHz gap
    t.rx_hz = 168950000LL;
    t.tx_hz = t.rx_hz;
    t.zoom_level = 2; // 100 kHz step
    t.tune(+1);
    CHECK(t.rx_hz == 190000000LL);
    t.tune(-1);
    CHECK(t.rx_hz == 169000000LL);

    // Linked split with +5 MHz offset: RX at 164 MHz -> TX = 169 MHz; next +1M jumps RX to 185 MHz?
    // Wait: RX=185M is in gap! Both RX and RX+5M must be in bands -> jumps RX to 190 MHz (TX = 195 MHz)!
    t.rx_hz = 164000000LL;
    t.begin_split();
    t.cand_tx_hz = 169000000LL;
    t.cand_mode  = SplitMode::LINKED;
    t.commit_split();
    CHECK(t.split_mode == SplitMode::LINKED && t.tx_hz == 169000000LL);
    t.zoom_level = 1; // 1 MHz step
    t.tune(+1);
    CHECK(t.rx_hz == 190000000LL && t.tx_hz == 195000000LL);

    // Linked split with zero offset collapses to OFF
    t.begin_split();
    t.cand_tx_hz = t.rx_hz;
    t.cand_mode  = SplitMode::LINKED;
    t.commit_split();
    CHECK(t.split_mode == SplitMode::OFF);

    // FINE mode clear last 2 displayed digits (preserving RIT!)
    t.rx_hz      = 145500123LL;
    t.tx_hz      = t.rx_hz;
    t.rit_hz     = 15; // effective = 145500138 -> rem 38 -> rx becomes 145500085 -> effective = 145500100!
    t.adj_mode   = AdjustmentMode::FINE;
    t.reset_fine_digits();
    CHECK(t.rit_hz == 15);
    CHECK(t.effective_operating_hz() == 145500100LL);
}

void test_memory_groups_and_descriptions() {
    using namespace vfo;

    // Natural sort check: 2M < 10M < 70CM < AIRBAND
    CHECK(natural_compare("2M", "10M") < 0);
    CHECK(natural_compare("10M", "70CM") < 0);
    CHECK(natural_compare("70CM", "AIRBAND") < 0);

    // Description auto-increment (pseudocode + user space rules!)
    char d[11]{};
    CHECK(generate_description("JIM 0", 5, 0, d) && std::strcmp(d, "JIM 0") == 0);
    CHECK(generate_description("JIM 0", 5, 1, d) && std::strcmp(d, "JIM 5") == 0);
    CHECK(generate_description("JIM 2", 5, 3, d) && std::strcmp(d, "JIM 17") == 0);
    CHECK(generate_description("JAMES", 1, 0, d) && std::strcmp(d, "JAMES1") == 0);
    CHECK(generate_description("JAMES", 1, 1, d) && std::strcmp(d, "JAMES2") == 0);
    CHECK(generate_description("CH009", 1, 1, d) && std::strcmp(d, "CH010") == 0);
    CHECK(!generate_description("ABCDEFGHIJ", 1, 0, d)); // 11 chars -> ERROR!
    CHECK(generate_description("ABCDEFGHIJ", 0, 0, d) && std::strcmp(d, "ABCDEFGHIJ") == 0);

    // Duplicate RX frequency directional navigation tie-breaking!
    MemoryBank bank;
    TuningModel t;
    MemoryEntry m{};
    m.valid = true; m.rx_hz = 145500000LL; m.tx_hz = 145500000LL;
    std::strcpy(m.desc, "FIRST");  bank.write_slot(5, m);
    std::strcpy(m.desc, "SECOND"); bank.write_slot(12, m);
    std::strcpy(m.desc, "THIRD");  bank.write_slot(20, m);

    t.rx_hz = 145000000LL; t.tx_hz = 145000000LL;
    CHECK(bank.navigate(t, +1) && bank.selected_slot == 5);
    CHECK(bank.navigate(t, +1) && bank.selected_slot == 12);
    CHECK(bank.navigate(t, +1) && bank.selected_slot == 20);
    CHECK(!bank.navigate(t, +1)); // End stop
    CHECK(bank.navigate(t, -1) && bank.selected_slot == 12);
    CHECK(bank.navigate(t, -1) && bank.selected_slot == 5);

    // Locked during TX when output is ON!
    t.line_tx   = true;
    t.output_on = true;
    CHECK(!bank.navigate(t, +1) && bank.selected_slot == 5);
    t.line_tx   = false;
    t.output_on = false;

    // Sticky M+ Memory Create rules
    MemoryEntry c_def{};
    int cur_hint = -1;
    bank.prepare_mplus_defaults(t, c_def, cur_hint);
    CHECK(c_def.desc[0] == '\0' && c_def.power == PowerLevel::LOW && c_def.rx_hz == t.min_allowed_hz());

    c_def.rx_hz = 145650010LL;
    c_def.power = PowerLevel::MED;
    std::strcpy(c_def.desc, "21BOB");
    bank.record_mplus_created(c_def);

    bank.prepare_mplus_defaults(t, c_def, cur_hint);
    CHECK(c_def.rx_hz == 145000000LL && c_def.power == PowerLevel::MED);
    CHECK(std::strcmp(c_def.desc, "22") == 0 && cur_hint == 2);

    std::strcpy(c_def.desc, "SALLY10");
    bank.record_mplus_created(c_def);
    bank.prepare_mplus_defaults(t, c_def, cur_hint);
    CHECK(std::strcmp(c_def.desc, " 11") == 0 && cur_hint == 0);
}

void test_nvram_dual_bank_and_reset_scopes() {
    using namespace vfo;
    MockFlashStorage flash;
    NvramManager nv(flash);

    ConfigEngine cfg;
    ThemeAssignments themes;
    IfProfileManager ifm;
    MemoryBank mems;

    // First boot formats both Bank A and Bank B
    nv.load_or_init(cfg, themes, ifm, mems);
    CHECK(nv.active_sequence() == 1);
    CHECK(themes.freq_view == ThemeId::CYBERPUNK && themes.mem_view == ThemeId::ICE_BLUE);
    CHECK(ifm.profile(0).rx.mode == IfConvMode::DIRECT && ifm.profile(0).rx.if_hz == 10700000LL);

    // Populate user data across all categories
    cfg.values.si5351_cal_ppb    = -12345;
    cfg.values.output_multiplier = 2;
    themes.freq_view             = ThemeId::AMBER;
    int gid = mems.create_group("2M FM");
    CHECK(gid == 0);

    MemoryEntry me{};
    me.valid  = true;
    me.rx_hz  = 145525000LL;
    me.tx_hz  = 145525000LL;
    me.groups = (1UL << gid);
    std::strcpy(me.desc, "CALL CH");
    mems.write_slot(799, me); // Last slot (799)!

    IfProfile uprof{};
    uprof.active = true;
    std::strcpy(uprof.name, "VHF RIG");
    uprof.low_hz = 144000000LL; uprof.high_hz = 148000000LL;
    uprof.rx.mode = IfConvMode::HI_SIDE; uprof.rx.if_hz = 10700000LL;
    uprof.tx.mode = IfConvMode::HI_SIDE; uprof.tx.if_hz = 10700000LL;
    ifm.create_profile(uprof);

    nv.save_all(cfg, themes, ifm, mems);
    CHECK(nv.active_sequence() == 2);

    // Corrupt Bank A Sector 0 AND Bank A Memory Sector 8 -> verify load_or_init heals Bank A from Bank B!
    flash.corrupt_byte(12);
    flash.corrupt_byte(8 * IFlashStorage::SECTOR_SIZE + 400);

    ConfigEngine cfg2;
    ThemeAssignments themes2;
    IfProfileManager ifm2;
    MemoryBank mems2;
    nv.load_or_init(cfg2, themes2, ifm2, mems2);
    CHECK(nv.repaired_on_boot());
    CHECK(cfg2.values.si5351_cal_ppb == -12345 && cfg2.values.output_multiplier == 2);
    CHECK(themes2.freq_view == ThemeId::AMBER);
    CHECK(mems2.slot(799).valid && std::strcmp(mems2.slot(799).desc, "CALL CH") == 0);
    CHECK(ifm2.count() == 2);

    // Now corrupt Bank B -> verify healed Bank A rescues Bank B!
    flash.corrupt_byte(IFlashStorage::BANK_BYTES + 20);
    nv.load_or_init(cfg2, themes2, ifm2, mems2);
    CHECK(nv.repaired_on_boot());
    CHECK(mems2.slot(799).valid);

    // Scoped Reset 1: RESET_CONFIG retains Calibration, Themes, IF Profiles, and Memories!
    nv.execute_reset_scope(ConfigId::RESET_CONFIG, cfg2, themes2, ifm2, mems2);
    CHECK(cfg2.values.output_multiplier == 1);     // Reset
    CHECK(cfg2.values.si5351_cal_ppb == -12345);   // Retained!
    CHECK(themes2.freq_view == ThemeId::AMBER);    // Retained!
    CHECK(mems2.slot(799).valid);                  // Retained!
    CHECK(ifm2.count() == 2);                      // Retained!

    // Scoped Reset 2: FACTORY_RESET wipes everything including Calibration & Themes!
    nv.execute_reset_scope(ConfigId::FACTORY_RESET, cfg2, themes2, ifm2, mems2);
    CHECK(cfg2.values.si5351_cal_ppb == 0);
    CHECK(themes2.freq_view == ThemeId::CYBERPUNK);
    CHECK(mems2.occupied_count() == 0 && mems2.group_count() == 0);
    CHECK(ifm2.count() == 1);
}

void test_synchronized_app_controller_and_tui() {
    using namespace vfo;
    MockFlashStorage flash;
    NvramManager nv(flash);
    HardwareCapabilities caps{};
    caps.demo_mode = true; // Bare Pico simulation

    AppController app(caps, nv);
    app.startup(false, false, 100);
    CHECK(app.screen() == ScreenId::MENU); // Default STARTUP_VIEW = MENU
    CHECK(app.tuning.rx_hz == 160000000LL);

    // MENU buttons: F2 (SW2) -> FREQ VIEW, F3 (SW3) -> MEM VIEW, F1 (SW1) -> EXIT
    TuiInputParser parser;
    EventQueue q;
    for (char c : {'\x1b', 'O', 'R'}) parser.feed_byte(static_cast<uint8_t>(c), 105, q); // F3 -> MEM_VIEW
    UiEvent ev{};
    while (q.pop(ev)) app.handle_event(ev, 105);
    CHECK(app.screen() == ScreenId::MEM_VIEW);

    // Re-enter MENU from MEM_VIEW -> F2 (SW2) -> FREQ VIEW
    app.enter_menu(ScreenId::MEM_VIEW);
    CHECK(app.menu.has_main_origin);
    for (char c : {'\x1b', 'O', 'Q'}) parser.feed_byte(static_cast<uint8_t>(c), 110, q); // F2 -> FREQ_VIEW
    while (q.pop(ev)) app.handle_event(ev, 110);
    CHECK(app.screen() == ScreenId::FREQ_VIEW);

    // SW6 from 100 Hz enters FINE, SW5 exits FINE; SW3 (RIT/XIT) skips FINE -> XIT -> RIT -> NORMAL
    app.tuning.zoom_level = 5;
    app.tuning.zoom(+1);
    CHECK(app.tuning.adj_mode == AdjustmentMode::FINE);
    app.tuning.zoom(-1);
    CHECK(app.tuning.adj_mode == AdjustmentMode::NORMAL && app.tuning.zoom_level == 5);

    for (char c : {'\x1b', 'O', 'R'}) parser.feed_byte(static_cast<uint8_t>(c), 112, q); // F3 -> XIT
    while (q.pop(ev)) app.handle_event(ev, 112);
    CHECK(app.tuning.adj_mode == AdjustmentMode::XIT);
    for (char c : {'\x1b', 'O', 'R'}) parser.feed_byte(static_cast<uint8_t>(c), 113, q); // F3 -> RIT
    while (q.pop(ev)) app.handle_event(ev, 113);
    CHECK(app.tuning.adj_mode == AdjustmentMode::RIT);
    for (char c : {'\x1b', 'O', 'R'}) parser.feed_byte(static_cast<uint8_t>(c), 113, q); // F3 -> XIT (toggles!)
    while (q.pop(ev)) app.handle_event(ev, 113);
    CHECK(app.tuning.adj_mode == AdjustmentMode::XIT);
    app.tuning.adjust_trim(250);
    CHECK(app.tuning.xit_hz == 250);
    for (char c : {'\x1b', 'O', 'S'}) parser.feed_byte(static_cast<uint8_t>(c), 114, q); // F4 (ZERO)
    while (q.pop(ev)) app.handle_event(ev, 114);
    CHECK(app.tuning.xit_hz == 0);
    for (char c : {'\x1b', 'O', 'Q'}) parser.feed_byte(static_cast<uint8_t>(c), 116, q); // F2 (DONE)
    while (q.pop(ev)) app.handle_event(ev, 116);
    CHECK(app.tuning.adj_mode == AdjustmentMode::NORMAL);

    // SW4 in Freq View opens SAVE.. when output softkey is disabled
    app.config.values.output_enable = OutputEnableMode::ALWAYS_ON;
    for (char c : {'\x1b', 'O', 'S'}) parser.feed_byte(static_cast<uint8_t>(c), 118, q); // F4 (SAVE..)
    while (q.pop(ev)) app.handle_event(ev, 118);
    CHECK(app.screen() == ScreenId::MEM_EDIT && app.mem_edit.return_screen == ScreenId::FREQ_VIEW);
    app.switch_screen(ScreenId::FREQ_VIEW);
    app.config.values.output_enable = OutputEnableMode::SOFT_OFF;

    // Direct frequency typing on TUI: "145.525\r"
    const char* typed = "145.525\r";
    for (int i = 0; typed[i] != '\0'; ++i) {
        parser.feed_byte(static_cast<uint8_t>(typed[i]), 120, q);
    }
    while (q.pop(ev)) app.handle_event(ev, 120);
    CHECK(app.tuning.rx_hz == 145525000LL);

    // Split Edit TUI direct numeric entry ("145.650\r") updates cand_tx_hz and Enter commits
    for (char c : {'\x1b', 'O', 'Q'}) parser.feed_byte(static_cast<uint8_t>(c), 122, q); // F2 = SPLIT
    while (q.pop(ev)) app.handle_event(ev, 122);
    CHECK(app.tuning.split_edit);
    const char* tx_typed = "145.650\r";
    for (int i = 0; tx_typed[i] != '\0'; ++i) {
        parser.feed_byte(static_cast<uint8_t>(tx_typed[i]), 124, q);
    }
    while (q.pop(ev)) app.handle_event(ev, 124);
    CHECK(app.tuning.split_edit && app.tuning.cand_tx_hz == 145650000LL);
    parser.feed_byte('\r', 126, q);
    while (q.pop(ev)) app.handle_event(ev, 126);
    CHECK(!app.tuning.split_edit && app.tuning.tx_hz == 145650000LL);

    // Shared step-digit locator accuracy
    int hs = -1, he = -1;
    ui::find_step_digit_span("145.500 000", 5, 1, hs, he); // 100 kHz -> '5' at index 4
    CHECK(hs == 4 && he == 4);
    ui::find_step_digit_span("145.500 000", 0, 2, hs, he); // FINE 2-digit -> indices 9..10
    CHECK(hs == 9 && he == 10);
    ui::find_step_digit_span("+001.250", 3, 1, hs, he); // 1 ppm -> '1' at index 3
    CHECK(hs == 3 && he == 3);

    // MEM_EDIT TUI linear field order updates TFT page & focus_idx
    begin_mem_edit_screen(app, MemEditOrigin::CREATE_M_PLUS, ScreenId::MENU);
    CHECK(app.mem_edit.page == 0 && app.mem_edit.focus_idx == 1); // Starts on DESC
    for (char c : {'\x1b', '[', 'B'}) parser.feed_byte(static_cast<uint8_t>(c), 130, q); // Down -> GROUPS
    while (q.pop(ev)) app.handle_event(ev, 130);
    CHECK(app.mem_edit.page == 0 && app.mem_edit.focus_idx == 2);
    for (char c : {'\x1b', '[', 'B'}) parser.feed_byte(static_cast<uint8_t>(c), 132, q); // Down -> RX (Page 1, focus 3)
    while (q.pop(ev)) app.handle_event(ev, 132);
    CHECK(app.mem_edit.page == 1 && app.mem_edit.focus_idx == 3);
    for (char c : {'\x1b', '[', 'B'}) parser.feed_byte(static_cast<uint8_t>(c), 134, q); // Down -> TX (Page 1, focus 0)
    while (q.pop(ev)) app.handle_event(ev, 134);
    CHECK(app.mem_edit.page == 1 && app.mem_edit.focus_idx == 0);

    // MEM_CREATE_MULTI TUI linear field order crosses Page 0 -> Page 1 seamlessly
    begin_mem_multi_screen(app);
    app.mem_multi.page = 0; app.mem_multi.focus_idx = 4;
    for (char c : {'\x1b', '[', 'B'}) parser.feed_byte(static_cast<uint8_t>(c), 136, q); // Down -> RX Start (Page 1, focus 0)
    while (q.pop(ev)) app.handle_event(ev, 136);
    CHECK(app.mem_multi.page == 1 && app.mem_multi.focus_idx == 0);

    // Spectrum EXIT button appears for 5s and hides on SW2-SW6 or 5000ms tick
    begin_spectrum_screen(app);
    CHECK(app.spec_screen.exit_visible);
    app.tick(app.spec_screen.exit_hide_ms - 1);
    CHECK(app.spec_screen.exit_visible);
    app.tick(app.spec_screen.exit_hide_ms);
    CHECK(!app.spec_screen.exit_visible);

    // Enter in MEM_EDIT & MEM_CREATE_MULTI enters field editing mode
    begin_mem_edit_screen(app, MemEditOrigin::CREATE_M_PLUS, ScreenId::MENU);
    app.mem_edit.focus_idx = 0; // NUMBER
    parser.feed_byte('\r', 140, q);
    while (q.pop(ev)) app.handle_event(ev, 140);
    CHECK(app.mem_edit.editing_field);

    // Filter draft resets to ANY when set to limits (0..799)
    begin_browser_screen(app, BrowserMode::MEM_EDIT);
    app.browser.sub = BrowserSubScreen::FILTER_LIST;
    app.browser.filter_row = 0;
    parser.feed_byte('\r', 142, q); // Enter -> FILTER_DRAFT
    while (q.pop(ev)) app.handle_event(ev, 142);
    CHECK(app.browser.sub == BrowserSubScreen::FILTER_DRAFT && !app.browser.working_filter.mem_any);
    parser.feed_byte('\r', 144, q); // Enter -> SET at 0..799 -> reverts to ANY
    while (q.pop(ev)) app.handle_event(ev, 144);
    CHECK(app.browser.sub == BrowserSubScreen::FILTER_LIST && app.browser.working_filter.mem_any);

    // HAL inverting buffer flag defaults to true
    CHECK(HW_LINE_INVERTING_BUFFERS == true);

    // Config SW4 opens STATUS when unedited, hides after edit, reappears on re-entry
    begin_config_screen(app, ScreenId::MENU, 0);
    CHECK(!app.cfg_screen.modified_since_open);
    for (char c : {'\x1b', 'O', 'S'}) parser.feed_byte(static_cast<uint8_t>(c), 146, q); // F4 -> STATUS
    while (q.pop(ev)) app.handle_event(ev, 146);
    CHECK(app.screen() == ScreenId::STATUS);
    for (char c : {'\x1b', 'O', 'Q'}) parser.feed_byte(static_cast<uint8_t>(c), 147, q); // F2 -> TXLINE popup
    while (q.pop(ev)) app.handle_event(ev, 147);
    CHECK(app.status_screen.popup == 1);
    for (char c : {'\x1b', 'O', 'P'}) parser.feed_byte(static_cast<uint8_t>(c), 148, q); // F1 (BACK) -> close popup
    while (q.pop(ev)) app.handle_event(ev, 148);
    CHECK(app.status_screen.popup == 0 && app.screen() == ScreenId::STATUS);

    // Status screen still updates raw levels & redraws even when lines are disabled by config
    {
        auto saved_pol = app.config.values.tx_polarity;
        auto saved_en  = app.config.values.output_enable;
        app.config.values.tx_polarity   = TxPolarity::DISABLED;
        app.config.values.output_enable = OutputEnableMode::SOFT_OFF;
        app.clear_tft_dirty();
        app.clear_tui_dirty();

        UiEvent tx_ev{}; tx_ev.type = EventType::LINE_TX_CHANGED; tx_ev.active = !app.raw_tx_gpio();
        app.handle_event(tx_ev, 148);
        CHECK(app.raw_tx_gpio() == tx_ev.active);
        CHECK(app.tft_dirty());
        CHECK(app.tui_dirty());

        app.clear_tft_dirty();
        app.clear_tui_dirty();

        UiEvent en_ev{}; en_ev.type = EventType::EXT_OUT_CHANGED; en_ev.active = !app.raw_ext_gpio();
        app.handle_event(en_ev, 148);
        CHECK(app.raw_ext_gpio() == en_ev.active);
        CHECK(app.tft_dirty());
        CHECK(app.tui_dirty());

        app.config.values.tx_polarity   = saved_pol;
        app.config.values.output_enable = saved_en;
    }

    // TX line active does NOT inhibit Config or SPLIT when VFO output is OFF; DOES inhibit when output is ON
    {
        auto saved_pol = app.config.values.tx_polarity;
        auto saved_en  = app.config.values.output_enable;
        bool saved_out = app.tuning.output_on;
        app.config.values.tx_polarity   = TxPolarity::HIGH_TX;
        app.config.values.output_enable = OutputEnableMode::SOFT_OFF;
        app.tuning.output_on = false;
        UiEvent tx_hi{}; tx_hi.type = EventType::LINE_TX_CHANGED; tx_hi.active = true;
        app.handle_event(tx_hi, 149);
        CHECK(app.tuning.line_tx && !app.tuning.tx_locked());
        CHECK(app.config.is_enabled(ConfigEngine::DESCRIPTORS[static_cast<int>(ConfigId::TX_POLARITY)]));
        app.switch_screen(ScreenId::FREQ_VIEW);
        app.tuning.begin_split();
        CHECK(app.tuning.split_edit);
        app.tuning.cancel_split();

        // Turn output ON while TX line is active -> now inhibited
        app.tuning.output_on = true;
        app.refresh_rf_chain();
        CHECK(app.tuning.tx_locked());
        CHECK(!app.config.is_enabled(ConfigEngine::DESCRIPTORS[static_cast<int>(ConfigId::TX_POLARITY)]));
        app.tuning.begin_split();
        CHECK(!app.tuning.split_edit);

        // Restore RX + original settings
        UiEvent tx_lo{}; tx_lo.type = EventType::LINE_TX_CHANGED; tx_lo.active = false;
        app.handle_event(tx_lo, 149);
        app.tuning.output_on = saved_out;
        app.config.values.tx_polarity   = saved_pol;
        app.config.values.output_enable = saved_en;
        app.refresh_rf_chain();
        app.switch_screen(ScreenId::STATUS);
    }

    // Out-of-Range popup: SW4 (OK) preserves output_on; ENCODER_STEP & TUI digit close popup & tune
    {
        app.switch_screen(ScreenId::FREQ_VIEW);
        bool saved_out = app.tuning.output_on;
        app.tuning.output_on = true;
        app.vfo_view.out_of_range_popup = true;
        app.vfo_view.oor_dismissed = false;
        for (char c : {'\x1b', 'O', 'S'}) parser.feed_byte(static_cast<uint8_t>(c), 151, q); // F4 (OK)
        while (q.pop(ev)) app.handle_event(ev, 151);
        CHECK(!app.vfo_view.out_of_range_popup);
        CHECK(app.tuning.output_on == true);

        // ENCODER_STEP closes OOR popup and adjusts frequency
        int64_t f_before = app.tuning.rx_hz;
        app.vfo_view.out_of_range_popup = true;
        app.handle_event(UiEvent{EventType::ENCODER_STEP, 0, 1}, 152);
        CHECK(app.tuning.rx_hz != f_before);

        // TUI_CHAR digit closes OOR popup and starts direct entry
        app.vfo_view.out_of_range_popup = true;
        UiEvent dig{}; dig.type = EventType::TUI_CHAR; dig.ch = '1';
        app.handle_event(dig, 153);
        CHECK(!app.vfo_view.out_of_range_popup && app.vfo_view.tui_num_active);
        app.handle_event(UiEvent{EventType::TUI_ESC}, 154);

        app.tuning.output_on = saved_out;
        app.vfo_view.out_of_range_popup = false;
        app.vfo_view.oor_dismissed = false;
        app.refresh_rf_chain();
        app.switch_screen(ScreenId::STATUS);
    }

    for (char c : {'\x1b', 'O', 'P'}) parser.feed_byte(static_cast<uint8_t>(c), 149, q); // F1 (EXIT) -> CONFIG
    while (q.pop(ev)) app.handle_event(ev, 149);
    CHECK(app.screen() == ScreenId::CONFIG);
    for (char c : {'\x1b', 'O', 'Q'}) parser.feed_byte(static_cast<uint8_t>(c), 150, q); // F2 (EDIT) -> hides STATUS
    while (q.pop(ev)) app.handle_event(ev, 150);
    CHECK(app.cfg_screen.modified_since_open);

    // Shift+F1 ("\x1b[1;2P") flips Frequency View -> Memory View!
    app.switch_screen(ScreenId::FREQ_VIEW);
    const char* sf1 = "\x1b[1;2P";
    for (int i = 0; sf1[i] != '\0'; ++i) {
        parser.feed_byte(static_cast<uint8_t>(sf1[i]), 130, q);
    }
    while (q.pop(ev)) app.handle_event(ev, 130);
    CHECK(app.screen() == ScreenId::MEM_VIEW);

    // Render both TFT framebuffer and TUI frame across screens without crashing
    uint16_t fb[Graphics::TFT_W * Graphics::TFT_H]{};
    Graphics gfx(fb, Graphics::TFT_W, Graphics::TFT_H);
    const ScreenId all_screens[] = {
        ScreenId::SPLASH, ScreenId::FREQ_VIEW, ScreenId::MEM_VIEW, ScreenId::MENU,
        ScreenId::TEXT_ENTRY, ScreenId::MEM_EDIT, ScreenId::BROWSER,
        ScreenId::MEM_CREATE_MULTI, ScreenId::GROUP_DELETE, ScreenId::IF_PROFILES,
        ScreenId::COLOR_SCHEMES, ScreenId::CONFIG, ScreenId::CALIBRATION, ScreenId::SPECTRUM, ScreenId::STATUS
    };
    for (ScreenId sid : all_screens) {
        app.switch_screen(sid);
        app.render_tft(gfx);
        render_tui_screen(app);
    }
}

void dump_tft_ppm(vfo::AppController& app, vfo::Graphics& gfx, const char* path) {
    app.render_tft(gfx);
    FILE* f = std::fopen(path, "wb");
    if (!f) return;
    std::fprintf(f, "P6\n%d %d\n255\n", gfx.width(), gfx.height());
    for (int y = 0; y < gfx.height(); ++y) {
        for (int x = 0; x < gfx.width(); ++x) {
            uint32_t rgb = vfo::rgb565_to_rgb888(gfx.get_pixel(x, y));
            uint8_t px[3] = {
                static_cast<uint8_t>((rgb >> 16) & 0xFFU),
                static_cast<uint8_t>((rgb >> 8)  & 0xFFU),
                static_cast<uint8_t>( rgb        & 0xFFU)
            };
            std::fwrite(px, 1, 3, f);
        }
    }
    std::fclose(f);
}

} // namespace

int main(int argc, char** argv) {
    std::printf("Running VFO Host Unit Tests...\n");
    test_si5351_and_cmt2300_solvers();
    test_synth_chain_handover_and_multiplier();
    test_tuning_split_fine_and_trims();
    test_memory_groups_and_descriptions();
    test_nvram_dual_bank_and_reset_scopes();
    test_synchronized_app_controller_and_tui();

    if (argc >= 3 && std::strcmp(argv[1], "--dump-screens") == 0) {
        using namespace vfo;
        MockFlashStorage flash;
        NvramManager nv(flash);
        HardwareCapabilities caps{};
        caps.demo_mode = true;
        AppController app(caps, nv);
        app.startup(false, false, 100);

        // Seed sample memories & groups for realistic screen renders
        int g2m = app.memories.create_group("2M FM");
        app.memories.create_group("70CM");
        app.memories.create_group("10M");
        MemoryEntry m1{}; m1.valid = true; m1.rx_hz = 145500000LL; m1.tx_hz = 145500000LL;
        m1.groups = (1UL << g2m); std::strcpy(m1.desc, "2M CALL");
        app.memories.write_slot(19, m1);

        uint16_t fb[Graphics::TFT_W * Graphics::TFT_H]{};
        Graphics gfx(fb, Graphics::TFT_W, Graphics::TFT_H);
        char path[512]{};

        // 1. Frequency View
        app.tuning.rx_hz = 145500000LL; app.tuning.tx_hz = 145500000LL;
        app.tuning.output_on = true; app.tuning.scroll_to_cursor(); app.refresh_rf_chain();
        app.switch_screen(ScreenId::FREQ_VIEW);
        std::snprintf(path, sizeof(path), "%s/freq_view.ppm", argv[2]);
        dump_tft_ppm(app, gfx, path);

        // 2. Memory View (distinct Ice Blue default theme + matched #019 "2M CALL")
        app.memories.recall(19, app.tuning);
        app.switch_screen(ScreenId::MEM_VIEW);
        std::snprintf(path, sizeof(path), "%s/mem_view.ppm", argv[2]);
        dump_tft_ppm(app, gfx, path);

        // 3. Main Menu
        app.enter_menu(ScreenId::FREQ_VIEW);
        std::snprintf(path, sizeof(path), "%s/menu_view.ppm", argv[2]);
        dump_tft_ppm(app, gfx, path);

        // 4. Text Entry Drum
        app.open_text_entry("MEM 019: DESC", "GB3VFO", ScreenId::MEM_EDIT, TextEntryPurpose::MEM_EDIT_DESC, 3);
        std::snprintf(path, sizeof(path), "%s/text_entry.ppm", argv[2]);
        dump_tft_ppm(app, gfx, path);

        // 5. IF Profile Block-Diagram Editor
        begin_if_prof_screen(app, ScreenId::MENU);
        app.if_screen.editing_slot = -1;
        app.if_screen.draft.active = true;
        std::strcpy(app.if_screen.draft.name, "VHF RIG");
        app.if_screen.draft.low_hz = 144000000LL; app.if_screen.draft.high_hz = 148000000LL;
        app.if_screen.draft.rx.mode = IfConvMode::HI_SIDE; app.if_screen.draft.rx.if_hz = 10700000LL;
        app.if_screen.sub = IfProfScreenState::Sub::REVIEW;
        std::snprintf(path, sizeof(path), "%s/if_profile.ppm", argv[2]);
        dump_tft_ppm(app, gfx, path);

        // 6. Color Schemes Monochrome Editor
        begin_color_scheme_screen(app);
        std::snprintf(path, sizeof(path), "%s/color_scheme.ppm", argv[2]);
        dump_tft_ppm(app, gfx, path);

        // 7. Config Screen & 8. Live Calibration Screen
        begin_config_screen(app, ScreenId::MENU, 0);
        std::snprintf(path, sizeof(path), "%s/config_view.ppm", argv[2]);
        dump_tft_ppm(app, gfx, path);

        begin_calibration_screen(app, ConfigId::SI5351_CAL);
        app.cal_screen.draft_ppb = -1250;
        std::snprintf(path, sizeof(path), "%s/calibration.ppm", argv[2]);
        dump_tft_ppm(app, gfx, path);

        // 9. Split Edit Popup with digit cursor
        app.tuning.rx_hz = 145500000LL; app.tuning.tx_hz = 145500000LL;
        app.tuning.begin_split();
        app.tuning.cand_tx_hz = 145600000LL;
        app.switch_screen(ScreenId::FREQ_VIEW);
        std::snprintf(path, sizeof(path), "%s/freq_split_popup.ppm", argv[2]);
        dump_tft_ppm(app, gfx, path);
        app.tuning.cancel_split();

        // 10. Memory Edit Page 0 (focus-only box) & Page 1 (RX editing with digit cursor)
        begin_mem_edit_screen(app, MemEditOrigin::EDIT_EXISTING, ScreenId::MENU, 19);
        std::snprintf(path, sizeof(path), "%s/mem_edit_p0.ppm", argv[2]);
        dump_tft_ppm(app, gfx, path);
        app.mem_edit.page = 1;
        app.mem_edit.focus_idx = 3; // RX
        app.mem_edit.editing_field = true;
        std::snprintf(path, sizeof(path), "%s/mem_edit_p1.ppm", argv[2]);
        dump_tft_ppm(app, gfx, path);

        // 11. Memory Create Multiple Page 1 RX editing popup
        begin_mem_multi_screen(app);
        app.mem_multi.page = 1;
        app.mem_multi.focus_idx = 0;
        app.mem_multi.editing_field = true;
        std::snprintf(path, sizeof(path), "%s/mem_multi_p1.ppm", argv[2]);
        dump_tft_ppm(app, gfx, path);

        // 12. IF Profile Field Edit with digit cursor
        begin_if_prof_screen(app, ScreenId::MENU);
        app.if_screen.editing_slot = -1;
        app.if_screen.draft.active = true;
        std::strcpy(app.if_screen.draft.name, "VHF RIG");
        app.if_screen.draft.low_hz = 144000000LL; app.if_screen.draft.high_hz = 148000000LL;
        app.if_screen.draft.rx.mode = IfConvMode::HI_SIDE; app.if_screen.draft.rx.if_hz = 10700000LL;
        app.if_screen.focus_idx = 2;
        app.if_screen.digit_idx = 2;
        app.if_screen.sub = IfProfScreenState::Sub::FIELD_EDIT;
        std::snprintf(path, sizeof(path), "%s/if_profile_edit.ppm", argv[2]);
        dump_tft_ppm(app, gfx, path);

        // 13. Config Frequency Editing with single-digit cursor
        begin_config_screen(app, ScreenId::MENU, app.config.find_visible_index(ConfigId::SI5351_MIN));
        app.cfg_screen.editing = true;
        app.cfg_screen.editing_id = ConfigId::SI5351_MIN;
        app.cfg_screen.draft_val = app.config.get_value(ConfigId::SI5351_MIN);
        app.cfg_screen.digit_idx = 2;
        std::snprintf(path, sizeof(path), "%s/config_freq_edit.ppm", argv[2]);
        dump_tft_ppm(app, gfx, path);

        // 14. Freq View XIT Popup & RIT Set Done
        app.switch_screen(ScreenId::FREQ_VIEW);
        app.tuning.rit_hz = 120;
        app.tuning.xit_hz = 0;
        app.tuning.adj_mode = AdjustmentMode::XIT;
        std::snprintf(path, sizeof(path), "%s/freq_xit_popup.ppm", argv[2]);
        dump_tft_ppm(app, gfx, path);
        app.tuning.adj_mode = AdjustmentMode::NORMAL;
        std::snprintf(path, sizeof(path), "%s/freq_rit_set.ppm", argv[2]);
        dump_tft_ppm(app, gfx, path);

        // 15. Status Screen & TXLINE Popup
        app.tuning.rx_hz = 191500000LL;
        app.tuning.output_on = true;
        app.refresh_rf_chain();
        begin_status_screen(app);
        std::snprintf(path, sizeof(path), "%s/status_screen.ppm", argv[2]);
        dump_tft_ppm(app, gfx, path);
        app.status_screen.popup = 1;
        std::snprintf(path, sizeof(path), "%s/status_tx_popup.ppm", argv[2]);
        dump_tft_ppm(app, gfx, path);
    }

    std::printf("Completed %d checks, %d failures.\n", g_tests_run, g_tests_failed);
    return (g_tests_failed == 0) ? 0 : 1;
}
