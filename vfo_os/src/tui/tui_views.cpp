#include "tui/tui_views.h"
#include "tui/tui_renderer.h"
#include "hal/board_pins.h"
#include "ui/app_state.h"
#include "ui/ui_widgets.h"
#include "rf/sweep_engine.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <algorithm>

namespace vfo {

namespace {

constexpr int TUI_COLS       = 80;
constexpr int TUI_TABLE_ROWS = 16; // Expanded visible list rows on terminal (vs 3 on TFT!)

int step_hz_to_pow10(int64_t step_hz) {
    int p = 0;
    for (int64_t s = step_hz; s >= 10LL; s /= 10LL) ++p;
    return p;
}

void tui_print_with_digit_cursor(const char* text, int hi_start, int hi_end) {
    if (!text) return;
    for (int i = 0; text[i] != '\0'; ++i) {
        bool inv = (hi_start >= 0 && i >= hi_start && i <= hi_end);
        if (inv) {
            TUI_SetBold(true);
            TUI_SetInverse(true);
        }
        char ch_s[2] = { text[i], '\0' };
        TUI_Print(ch_s);
        if (inv) {
            TUI_SetInverse(false);
            TUI_SetBold(false);
        }
    }
}

void tui_goto_centered(uint8_t row, int text_len) {
    int col = 1 + std::max(0, (TUI_COLS - text_len) / 2);
    TUI_Goto(row, static_cast<uint8_t>(col));
}

void draw_tui_banner(const ColorScheme& sc, const char* left, const char* right) {
    uint32_t bg = rgb565_to_rgb888(sc.banner_bg);
    uint32_t fg = rgb565_to_rgb888(sc.banner_text);
    TUI_Goto(1, 1);
    TUI_SetBackground(bg);
    TUI_SetForeground(fg);

    char line[84];
    std::memset(line, ' ', TUI_COLS);
    line[TUI_COLS] = '\0';

    if (left) {
        size_t l = std::min<size_t>(std::strlen(left), 48);
        std::memcpy(line + 1, left, l);
    }
    if (right) {
        size_t r = std::min<size_t>(std::strlen(right), 28);
        std::memcpy(line + (TUI_COLS - 1 - r), right, r);
    }
    TUI_Print(line);
    TUI_ResetAttributes();
}

void draw_tui_footer(const ColorScheme& sc, const char* f1, const char* f2,
                     const char* f3, const char* f4, const char* extra_hint) {
    uint32_t bg = rgb565_to_rgb888(sc.button_bg);
    uint32_t fg = rgb565_to_rgb888(sc.button_text);
    uint32_t ac = rgb565_to_rgb888(sc.accent);

    TUI_Goto(22, 1);
    TUI_ResetAttributes();
    TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
    TUI_ClearLine();
    if (extra_hint && *extra_hint) {
        TUI_Printf(" %s", extra_hint);
    }

    TUI_Goto(23, 1);
    TUI_SetBackground(bg);
    TUI_SetForeground(fg);
    TUI_Printf(" [F1:%-10s] [F2:%-10s] [F3:%-10s] [F4:%-10s]                ",
               (f1 && *f1) ? f1 : "---",
               (f2 && *f2) ? f2 : "---",
               (f3 && *f3) ? f3 : "---",
               (f4 && *f4) ? f4 : "---");
    TUI_ResetAttributes();

    TUI_Goto(24, 1);
    TUI_SetForeground(ac);
    TUI_ClearLine();
    TUI_Print(" Keys: F1-F4=SW1-4 | Shift+F1-F4=Hold | Left/Right=SW5/6 | Up/Down=Encoder | Ctrl+L=Redraw");
    TUI_ResetAttributes();
}

const char* synth_name(ActiveSynth s, bool demo) {
    if (s == ActiveSynth::OUT_OF_RANGE) return "OUT OF RANGE!";
    if (demo)                           return "DEMO SYNTH";
    if (s == ActiveSynth::SI5351A)      return "Si5351A (CLK0)";
    if (s == ActiveSynth::CMT2300A)     return "CMT2300A";
    return "IDLE";
}

void render_vfo_mem_tui(AppController& app, const ColorScheme& sc) {
    const bool is_mem = (app.screen() == ScreenId::MEM_VIEW);
    const TuningModel& t = app.tuning;
    const VfoViewState& vs = app.vfo_view;

    char right_hdr[36]{};
    bool rf_live = t.output_on && app.synth_status.in_range;
    std::snprintf(right_hdr, sizeof(right_hdr), "POW:%c LINE:%s        ",
                  power_to_char(t.power_level),
                  t.line_tx ? "TX" : "RX");
    draw_tui_banner(sc, is_mem ? "MEMORY VIEW [Shift+F1 -> FREQ VIEW]" : "FREQUENCY VIEW [Shift+F1 -> MEM VIEW]", right_hdr);
    // Bold RF:ON / normal RF:OFF badge at right edge of top banner
    TUI_Goto(1, 74);
    TUI_SetBackground(rgb565_to_rgb888(sc.banner_bg));
    if (rf_live) {
        TUI_SetBold(true);
        TUI_SetForeground(rgb565_to_rgb888(sc.power_status_on));
        TUI_Print("RF:ON ");
    } else {
        TUI_SetForeground(rgb565_to_rgb888(sc.banner_text));
        TUI_Print("RF:OFF");
    }
    TUI_ResetAttributes();

    int matched = app.memories.match_tuning(t);
    char op_str[24]{}, rx_str[24]{}, tx_str[24]{}, synth_str[24]{};
    ui::format_freq_spaced(t.effective_operating_hz(), op_str, sizeof(op_str), false);
    ui::format_freq_spaced(t.rx_hz, rx_str, sizeof(rx_str), false);
    ui::format_freq_spaced(t.tx_hz, tx_str, sizeof(tx_str), false);
    ui::format_freq_spaced(app.synth_status.synth_hz, synth_str, sizeof(synth_str), false);

    TUI_Goto(3, 2);
    TUI_SetForeground(rgb565_to_rgb888(sc.frequency));
    if (is_mem) {
        char badge[12]{};
        if (matched >= 0) std::snprintf(badge, sizeof(badge), "#%03d", matched);
        else              std::strcpy(badge, "#---");

        if (!t.line_tx && matched >= 0 && app.memories.slot(matched).desc[0] != '\0') {
            TUI_Printf("  [%s]   %-12s   (%s MHz)", badge, app.memories.slot(matched).desc, op_str);
        } else {
            TUI_Printf("  [%s]   %s MHz%s", badge, op_str, t.line_tx ? "  [TX ACTIVE]" : "");
        }
    } else {
        const char* mode_tag = (t.adj_mode == AdjustmentMode::FINE) ? "FINE (1 Hz)" :
                               (t.adj_mode == AdjustmentMode::RIT  ? "RIT TRIM" :
                               (t.adj_mode == AdjustmentMode::XIT  ? "XIT TRIM" :
                                TuningModel::ZOOM_LEVELS[t.zoom_level].label));
        int hi_s = -1, hi_e = -1;
        if (!t.in_trim_mode() && !t.split_edit && (!t.tx_locked() || t.tx_tuning_ok)) {
            ui::find_step_digit_span(op_str, step_hz_to_pow10(t.step_size_hz()),
                                     (t.adj_mode == AdjustmentMode::FINE) ? 2 : 1,
                                     hi_s, hi_e);
        }
        TUI_Print("  OPERATING:  ");
        tui_print_with_digit_cursor(op_str, hi_s, hi_e);
        TUI_Printf(" MHz     [Step/Mode: %s]", mode_tag);
    }

    TUI_Goto(5, 2);
    TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
    const char* sp_lbl = (t.split_mode == SplitMode::OFF) ? "OFF" :
                         (t.split_mode == SplitMode::LINKED ? "LINKED" : "INDEPENDENT");
    TUI_Printf("  Nominal RX: %s MHz  |  TX: %s MHz  |  Split: %s", rx_str, tx_str, sp_lbl);

    TUI_Goto(6, 2);
    TUI_Printf("  RIT: %+d Hz  |  XIT: %+d Hz  |  IF Profile: %s  |  Mult: x%u",
               t.rit_hz, t.xit_hz,
               app.if_profiles.profile(app.synth_status.profile_slot).name,
               static_cast<unsigned>(app.config.values.output_multiplier));

    TUI_Goto(7, 2);
    TUI_Printf("  Synth Out:  %s MHz  ->  %s", synth_str,
               synth_name(app.synth_status.target_synth, app.caps().demo_mode));

    // ASCII Zoomed Ruler Bar (60 chars wide)
    TUI_Goto(9, 2);
    int64_t vl = t.view_left_hz(), vr = t.view_right_hz(), vsp = t.visible_span_hz();
    char el[16]{}, er[16]{};
    ui::format_ruler_edge(vl, el, sizeof(el));
    ui::format_ruler_edge(vr, er, sizeof(er));
    char ruler[61];
    for (int i = 0; i < 60; ++i) {
        int64_t f_bin = vl + (vsp * i) / 59;
        ruler[i] = t.is_in_bands(f_bin) ? '=' : '.';
    }
    if (t.rx_hz >= vl && t.rx_hz <= vr && vsp > 0) {
        int cpos = static_cast<int>(std::clamp<int64_t>(((t.rx_hz - vl) * 59) / vsp, 0, 59));
        ruler[cpos] = '|';
    }
    ruler[60] = '\0';
    TUI_SetForeground(rgb565_to_rgb888(sc.accent));
    TUI_Printf("  %-9s [%s] %9s", el, ruler, er);
    TUI_ResetAttributes();

    // Active Popups / Direct Numeric Input
    if (vs.out_of_range_popup) {
        TUI_Goto(12, 6);
        TUI_SetForeground(rgb565_to_rgb888(sc.tx));
        TUI_Print("========================================================");
        TUI_Goto(13, 6);
        TUI_Print("  ! OUT OF RANGE - CHECK IF PROFILE and CONFIG !   ");
        TUI_Goto(14, 6);
        TUI_Print("    Press F3 for CONFIG, or F4 to Acknowledge    ");
        TUI_Goto(15, 6);
        TUI_Print("========================================================");
        draw_tui_footer(sc, "", "", "CONFIG", "OK", "Synthesizer cannot generate requested output frequency.");
        return;
    }

    if (vs.tui_num_active) {
        TUI_Goto(12, 4);
        TUI_SetForeground(rgb565_to_rgb888(sc.accent));
        TUI_Printf(">> Direct Frequency Entry (MHz): %s_   [Enter=Apply, Backspace, Esc=Cancel]", vs.tui_num_buf);
    }

    if (is_mem && vs.group_wheel_open) {
        TUI_Goto(12, 4);
        TUI_SetForeground(rgb565_to_rgb888(sc.accent));
        TUI_Printf(">> GROUP FILTER WHEEL OPEN (Index %d) - Use Up/Down + F2 (OK) or F1 (CANCEL)", vs.group_wheel_idx);
        draw_tui_footer(sc, "CANCEL", "OK", "", "", "Select group filter (ALL / Group / UNGROUPED / + NEW)");
        return;
    }

    if (!is_mem && t.split_edit) {
        char stx[24]{};
        ui::format_freq_spaced(t.cand_tx_hz, stx, sizeof(stx), false);
        int64_t cand_step = t.cand_fine ? 1LL : TuningModel::ZOOM_LEVELS[t.cand_zoom].step_hz;
        int hi_s = -1, hi_e = -1;
        if (!t.tx_locked()) {
            ui::find_step_digit_span(stx, step_hz_to_pow10(cand_step), t.cand_fine ? 2 : 1, hi_s, hi_e);
        }

        TUI_Goto(12, 4);
        TUI_SetForeground(rgb565_to_rgb888(sc.accent));
        TUI_Print(">> SPLIT EDIT: Candidate TX = ");
        tui_print_with_digit_cursor(stx, hi_s, hi_e);
        TUI_Printf(" MHz | Mode = %s %s",
                   t.cand_mode == SplitMode::OFF ? "OFF" : (t.cand_mode == SplitMode::LINKED ? "LINKED" : "INDEP"),
                   t.tx_locked() ? "[TX ACTIVE - WAIT FOR RX]" : "");

        TUI_Goto(14, 4);
        TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
        if (vs.tui_num_active) {
            TUI_Printf("   Direct TX Entry (MHz): %s_   [Enter=Apply TX, Backspace, Esc=Cancel]", vs.tui_num_buf);
        } else {
            TUI_Print("   Tip: Type TX freq in MHz + Enter, or use Left/Right (cursor) + Up/Down");
        }
        const char* sw2 = (t.cand_mode == SplitMode::OFF) ? "OK" :
                          (t.cand_mode == SplitMode::LINKED ? "OK (OO)" : "OK (O-O)");
        draw_tui_footer(sc, "BACK", sw2, "", "MODE", "");
        return;
    }

    const char* out_lbl = app.config.output_softkey_enabled() ? (t.output_on ? "TURN OFF" : "TURN ON") : "";
    if (is_mem) {
        if (app.memories.occupied_count() == 0) {
            const char* empty_msg = "NO SAVED MEMORIES (Press Shift+F1 for Frequency View, or F1 MENU -> M+)";
            tui_goto_centered(13, static_cast<int>(std::strlen(empty_msg)));
            TUI_SetForeground(rgb565_to_rgb888(sc.accent));
            TUI_Print(empty_msg);
        }
        const char* grp_lbl = (app.memories.active_filter.kind == GroupFilterKind::ALL) ? "GROUP" :
                              (app.memories.active_filter.kind == GroupFilterKind::UNGROUPED ? "UNGROUPED" :
                               app.memories.group(app.memories.active_filter.group_id).name);
        const char* tip = "Hold Shift+F1 to switch to Frequency View | Left/Right zooms ruler";
        tui_goto_centered(15, static_cast<int>(std::strlen(tip)));
        TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
        TUI_Print(tip);
        draw_tui_footer(sc, "MENU", grp_lbl, (matched >= 0) ? "EDIT" : "SAVE..", out_lbl, "");
    } else {
        if (t.in_trim_mode()) {
            const char* trim_msg = (t.adj_mode == AdjustmentMode::RIT)
                ? "RIT TRIM ACTIVE (Up/Down adjusts RX trim 1 Hz | Press F2 to return to NORMAL)"
                : "XIT TRIM ACTIVE (Up/Down adjusts TX trim 1 Hz | Press F2 to return to NORMAL)";
            tui_goto_centered(13, static_cast<int>(std::strlen(trim_msg)));
            TUI_SetForeground(rgb565_to_rgb888(sc.accent));
            TUI_Print(trim_msg);
        }
        const char* sw2 = t.in_trim_mode() ? "DONE" : "SPLIT";
        const char* sw3 = (t.adj_mode == AdjustmentMode::XIT) ? "RIT [XIT]" :
                          (t.adj_mode == AdjustmentMode::RIT ? "[RIT] XIT" : "RIT/XIT");
        const char* sw4 = t.in_trim_mode() ? "ZERO" :
                          (app.config.output_softkey_enabled() ? out_lbl : "SAVE..");
        const char* tip = "Tip: Type digits directly (e.g. 145.500 + Enter) to jump to a frequency!";
        tui_goto_centered(15, static_cast<int>(std::strlen(tip)));
        TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
        TUI_Print(tip);
        draw_tui_footer(sc, "MENU", sw2, sw3, sw4, "");
    }
}

void render_browser_tui(AppController& app, const ColorScheme& sc) {
    const BrowserState& br = app.browser;
    uint16_t matches[MemoryBank::MAX_MEMORIES];
    int match_n = br.build_matching_slots(app.memories, matches);
    int cur = (match_n > 0) ? std::clamp(br.cursor_row, 0, match_n - 1) : 0;

    char r_stat[28]{};
    std::snprintf(r_stat, sizeof(r_stat), "%d MATCH | %d CHK", match_n, br.checked_count());
    const char* hdr = (br.mode == BrowserMode::MEM_DELETE) ? "MEMORY BROWSER: DELETE" :
                      (br.mode == BrowserMode::MEM_COPY   ? "MEMORY BROWSER: COPY" : "MEMORY BROWSER: EDIT");
    draw_tui_banner(sc, hdr, r_stat);

    if (br.sub == BrowserSubScreen::FILTER_LIST || br.sub == BrowserSubScreen::FILTER_DRAFT) {
        bool editing_draft = (br.sub == BrowserSubScreen::FILTER_DRAFT);
        TUI_Goto(3, 4);
        TUI_SetBold(true);
        TUI_SetForeground(rgb565_to_rgb888(sc.banner_text));
        TUI_Print("MODIFY FILTER");
        TUI_SetBold(false);

        char v0[24]{}, v1[24]{}, v2[36]{};
        if (br.working_filter.mem_any) std::strcpy(v0, "ANY");
        else std::snprintf(v0, sizeof(v0), "%03d - %03d", br.working_filter.mem_lo, br.working_filter.mem_hi);

        if (br.working_filter.group.kind == GroupFilterKind::ALL) std::strcpy(v1, "ALL");
        else if (br.working_filter.group.kind == GroupFilterKind::UNGROUPED) std::strcpy(v1, "UNGROUPED");
        else std::snprintf(v1, sizeof(v1), "%s", app.memories.group(br.working_filter.group.group_id).name);

        if (br.working_filter.rx_any) std::strcpy(v2, "ANY");
        else std::snprintf(v2, sizeof(v2), "%lld - %lld MHz",
                           static_cast<long long>(br.working_filter.rx_lo_hz / 1000000LL),
                           static_cast<long long>(br.working_filter.rx_hi_hz / 1000000LL));

        const char* r_lbl[3] = { "MEM#:", "GROUP:", "RX FREQ:" };
        const char* r_val[3] = { v0, v1, v2 };
        for (int r = 0; r < 3; ++r) {
            bool foc = (br.filter_row == r);
            TUI_Goto(static_cast<uint8_t>(5 + r * 2), 4);
            if (foc) TUI_SetInverse(true);
            TUI_SetForeground(rgb565_to_rgb888(foc ? sc.field_focused : (editing_draft ? sc.field_dimmed : sc.field_idle)));
            TUI_Printf(" %s %-9s %-18s ", foc ? ">" : " ", r_lbl[r], r_val[r]);
            if (foc) TUI_SetInverse(false);
        }

        if (editing_draft) {
            TUI_Goto(3, 38);
            TUI_SetForeground(rgb565_to_rgb888(sc.accent));
            if (br.filter_row == 0) {
                TUI_Print("MEM# RANGE (Left/Right=LO/HI, Up/Down=+/-1, PgUp/Dn=+/-100)");
                TUI_Goto(5, 38);
                TUI_SetForeground(rgb565_to_rgb888(sc.frequency));
                if (br.draft_endpoint == 0) TUI_SetInverse(true);
                TUI_Printf(" %03d ", br.working_filter.mem_lo);
                if (br.draft_endpoint == 0) TUI_SetInverse(false);
                TUI_Print(" - ");
                if (br.draft_endpoint == 1) TUI_SetInverse(true);
                TUI_Printf(" %03d ", br.working_filter.mem_hi);
                if (br.draft_endpoint == 1) TUI_SetInverse(false);
            } else if (br.filter_row == 1) {
                TUI_Print("SELECT GROUP (Up/Down, Enter=SET)");
                int gids[MemoryBank::MAX_GROUPS];
                int gn = app.memories.sorted_group_ids(gids);
                int total_g = gn + 2; // ALL + groups + UNGROUPED
                int cur_g = std::clamp(br.draft_grp_idx, 0, total_g - 1);
                int g_start = std::clamp(cur_g - 7, 0, std::max(0, total_g - 15));
                int g_end   = std::min(total_g, g_start + 15);
                for (int gi = g_start; gi < g_end; ++gi) {
                    const char* gname = (gi == 0) ? "ALL" : (gi == total_g - 1 ? "UNGROUPED" : app.memories.group(gids[gi - 1]).name);
                    bool gsel = (gi == cur_g);
                    TUI_Goto(static_cast<uint8_t>(5 + (gi - g_start)), 38);
                    if (gsel) TUI_SetInverse(true);
                    TUI_SetForeground(rgb565_to_rgb888(gsel ? sc.field_focused : sc.field_idle));
                    TUI_Printf(" %s %-18s ", gsel ? ">" : " ", gname);
                    if (gsel) TUI_SetInverse(false);
                }
            } else {
                TUI_Print("RX FREQ RANGE (Left/Right=LO/HI, Up/Down=+/-1M, PgUp/Dn=+/-100M)");
                TUI_Goto(9, 38);
                TUI_SetForeground(rgb565_to_rgb888(sc.frequency));
                if (br.draft_endpoint == 0) TUI_SetInverse(true);
                TUI_Printf(" %3lld MHz ", static_cast<long long>(br.working_filter.rx_lo_hz / 1000000LL));
                if (br.draft_endpoint == 0) TUI_SetInverse(false);
                TUI_Print(" - ");
                if (br.draft_endpoint == 1) TUI_SetInverse(true);
                TUI_Printf(" %3lld MHz ", static_cast<long long>(br.working_filter.rx_hi_hz / 1000000LL));
                if (br.draft_endpoint == 1) TUI_SetInverse(false);
            }
        }
        TUI_ResetAttributes();
        draw_tui_footer(sc, "CANCEL", editing_draft ? (br.filter_row == 1 ? "" : "LO/HI") : "CLEAR",
                        editing_draft ? "SET" : "MODIFY",
                        editing_draft ? "" : "DONE",
                        editing_draft ? "Adjust filter value on the right | Enter/F3=SET" : "Up/Down selects row | Enter/F3=MODIFY | Shift+F2 clears all");
        return;
    }

    // 16-Row Expanded Table View sharing exact selected cursor_row with TFT!
    TUI_Goto(2, 2);
    TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
    TUI_Printf("  %-4s %-6s %-12s %-16s %-6s %-8s",
               br.mode == BrowserMode::MEM_DELETE ? "CHK" : "   ",
               "MEM#", "DESCRIPTION", "RX FREQ (MHz)", "PWR", "SPLIT");

    if (match_n == 0) {
        TUI_Goto(6, 10);
        TUI_Print("--- NO MATCHING MEMORIES ---");
    } else {
        int start = std::clamp(cur - TUI_TABLE_ROWS / 2, 0, std::max(0, match_n - TUI_TABLE_ROWS));
        int end   = std::min(match_n, start + TUI_TABLE_ROWS);
        for (int i = start; i < end; ++i) {
            int row_y = 3 + (i - start);
            int slot  = matches[i];
            const MemoryEntry& e = app.memories.slot(slot);
            bool sel = (i == cur);

            TUI_Goto(static_cast<uint8_t>(row_y), 2);
            if (sel) TUI_SetInverse(true);
            TUI_SetForeground(rgb565_to_rgb888(sel ? sc.field_focused : sc.field_idle));

            char fs[20]{};
            ui::format_freq_spaced(e.rx_hz, fs, sizeof(fs), false);
            const char* chk = (br.mode == BrowserMode::MEM_DELETE) ? (br.is_checked(slot) ? "[x]" : "[ ]") : "   ";
            const char* sp  = (e.split == SplitMode::OFF) ? "OFF" : (e.split == SplitMode::LINKED ? "LINK" : "INDEP");
            TUI_Printf(" %s %s  #%03d   %-12s %-16s   %c    %-8s ",
                       sel ? ">" : " ", chk, slot, e.desc[0] ? e.desc : "---", fs,
                       power_to_char(e.power), sp);
            if (sel) TUI_SetInverse(false);
        }
    }
    TUI_ResetAttributes();

    if (br.sub == BrowserSubScreen::CONFIRM_DEL) {
        TUI_Goto(20, 6);
        TUI_SetForeground(rgb565_to_rgb888(sc.tx));
        TUI_Printf(">> CONFIRM DELETE OF %d CHECKED MEMORY RECORD(S)? (F2=CONFIRM, F1=CANCEL)", br.checked_count());
        draw_tui_footer(sc, "CANCEL", "CONFIRM", "", "", "Destructive action confirmation");
        return;
    }

    if (br.mode == BrowserMode::MEM_DELETE) {
        draw_tui_footer(sc, "EXIT", "CHK/UNCHK", br.checked_count() > 0 ? "DELETE" : "", "FILTER",
                        "PageUp/PageDown jumps 10 rows | Home/End jumps first/last | Left/Right=Sort");
    } else if (br.mode == BrowserMode::MEM_EDIT) {
        draw_tui_footer(sc, "EXIT", match_n > 0 ? "EDIT" : "", "", "FILTER",
                        "PageUp/PageDown jumps 10 rows | Home/End jumps first/last | Left/Right=Sort");
    } else {
        draw_tui_footer(sc, "EXIT", "", match_n > 0 ? "COPY" : "", "FILTER",
                        "PageUp/PageDown jumps 10 rows | Home/End jumps first/last | Left/Right=Sort");
    }
}

void render_config_tui(AppController& app, const ColorScheme& sc) {
    const ConfigScreenState& cs = app.cfg_screen;
    int vis[ConfigEngine::DESCRIPTOR_COUNT];
    int vn = app.config.visible_descriptors(vis);

    draw_tui_banner(sc, app.tuning.tx_locked() ? "SYSTEM CONFIGURATION (TX LOCK)" : "SYSTEM CONFIGURATION",
                    app.tuning.tx_locked() ? "LINE: TX (RF LOCKED)"
                                           : (app.tuning.line_tx ? "LINE: TX (OUT OFF)" : "LINE: RX"));

    // 16-Row Expanded Configuration List!
    int start = std::clamp(cs.selected_row - TUI_TABLE_ROWS / 2, 0, std::max(0, vn - TUI_TABLE_ROWS));
    int end   = std::min(vn, start + TUI_TABLE_ROWS);

    for (int i = start; i < end; ++i) {
        int row_y = 3 + (i - start);
        const ConfigDescriptor& d = ConfigEngine::DESCRIPTORS[vis[i]];
        bool sel = (i == cs.selected_row);
        bool en  = app.config.is_enabled(d);

        char val_s[32]{};
        int64_t v = (sel && cs.editing) ? cs.draft_val : app.config.get_value(d.id);
        bool show_digit_cur = false;
        int hi_s = -1, hi_e = -1;
        if (sel && cs.editing && !d.options && d.type == CfgFieldType::CFG_FREQ) {
            int64_t khz = v / 1000LL;
            int64_t tenths = (v / 100LL) % 10LL;
            std::snprintf(val_s, sizeof(val_s), "%03lld.%03lld%lld MHz",
                          static_cast<long long>(khz / 1000LL),
                          static_cast<long long>(khz % 1000LL),
                          static_cast<long long>(tenths));
            ui::find_step_digit_span(val_s, 6 - std::clamp(cs.digit_idx, 0, 6), 1, hi_s, hi_e);
            show_digit_cur = true;
        } else if (sel && cs.editing && !d.options && d.type == CfgFieldType::CFG_UINT) {
            int w = 1;
            for (int64_t mv = d.max_val; mv >= 10; mv /= 10) ++w;
            if (d.id == ConfigId::BACKLIGHT) std::snprintf(val_s, sizeof(val_s), "%0*lld%%", w, static_cast<long long>(v));
            else                             std::snprintf(val_s, sizeof(val_s), "%0*lld", w, static_cast<long long>(v));
            ui::find_step_digit_span(val_s, cs.digit_idx, 1, hi_s, hi_e);
            show_digit_cur = true;
        } else {
            app.config.format_value(d.id, v, val_s, sizeof(val_s));
        }

        TUI_Goto(static_cast<uint8_t>(row_y), 3);
        if (sel && !show_digit_cur) TUI_SetInverse(true);
        TUI_SetForeground(rgb565_to_rgb888(!en ? sc.field_dimmed : (sel ? sc.field_focused : sc.field_idle)));
        if (show_digit_cur) {
            TUI_Printf(" %s %-24s   ", sel ? ">" : " ", d.label);
            int pad = std::max(0, 28 - static_cast<int>(std::strlen(val_s)));
            for (int p = 0; p < pad; ++p) TUI_Print(" ");
            tui_print_with_digit_cursor(val_s, hi_s, hi_e);
            TUI_Print(" <EDIT> ");
        } else {
            TUI_Printf(" %s %-24s   %28s %s ",
                       sel ? ">" : " ", d.label,
                       val_s[0] ? val_s : "[ACTION]",
                       (sel && cs.editing) ? "<EDIT>" : "      ");
        }
        if (sel && !show_digit_cur) TUI_SetInverse(false);
    }
    TUI_ResetAttributes();

    if (cs.confirm_open) {
        const ConfigDescriptor& pd = ConfigEngine::DESCRIPTORS[static_cast<int>(cs.pending_action)];
        TUI_Goto(20, 6);
        TUI_SetForeground(rgb565_to_rgb888(sc.tx));
        TUI_Printf(">> CONFIRM: %s  [F2=CONFIRM, F1=BACK]", pd.confirm_text);
        draw_tui_footer(sc, "BACK", "CONFIRM", "", "", "Confirm reset operation");
        return;
    }

    if (cs.error_open) {
        TUI_Goto(20, 6);
        TUI_SetForeground(rgb565_to_rgb888(sc.tx));
        TUI_Printf(">> ERROR: %s  [Press F1 / Esc]", cs.error_msg);
        draw_tui_footer(sc, "BACK", "", "", "", "");
        return;
    }

    if (cs.editing) {
        draw_tui_footer(sc, "CANCEL", "DONE", "", "", "Use Up/Down to adjust value, Left/Right to change step");
    } else {
        const ConfigDescriptor& d = ConfigEngine::DESCRIPTORS[vis[cs.selected_row]];
        const char* sw2 = app.config.is_enabled(d) ? (d.type == CfgFieldType::CFG_ACTION ? "SELECT" : "EDIT") : "";
        const char* sw4 = cs.modified_since_open ? "" : "STATUS";
        draw_tui_footer(sc, "EXIT", sw2, "", sw4, "Up/Down scrolls | PageUp/PageDown/Home/End | Enter=Edit");
    }
}

} // namespace

void render_tui_screen(AppController& app) {
    const ColorScheme& sc = app.active_scheme();

    TUI_BeginFrame();
    TUI_ShowCursor(false);
    TUI_Clear();

    switch (app.screen()) {
        case ScreenId::SPLASH:
            draw_tui_banner(sc, "RP2040 DUAL-SYNTH VFO", FW_VERSION_STR);
            TUI_Goto(8, 12);
            TUI_SetForeground(rgb565_to_rgb888(sc.frequency));
            TUI_Print("Si5351A + CMT2300A Frequency Synthesizer / VFO");
            draw_tui_footer(sc, "CONTINUE", "", "", "", "Press any key to continue...");
            break;

        case ScreenId::FREQ_VIEW:
        case ScreenId::MEM_VIEW:
            render_vfo_mem_tui(app, sc);
            break;

        case ScreenId::MENU: {
            static const char* NAMES[MenuState::ITEM_COUNT] = {
                "M+  Memory Create Entry",
                "G+  Group Create",
                "M-  Memory Delete",
                "G-  Group Delete",
                "M++ Memory Create Multiple",
                "    Memory Copy",
                "    Memory Edit",
                "    IF Profile Manager",
                "    Color Theme",
                "    Spectrum View",
                "    Settings / Configuration"
            };
            draw_tui_banner(sc, "MAIN MENU", "");
            for (int i = 0; i < MenuState::ITEM_COUNT; ++i) {
                TUI_Goto(static_cast<uint8_t>(2 + i), 6);
                bool sel = (i == app.menu.selected);
                if (sel) TUI_SetInverse(true);
                TUI_SetForeground(rgb565_to_rgb888(sel ? sc.frequency : sc.field_idle));
                TUI_Printf(" %s %-36s ", sel ? "->" : "  ", NAMES[i]);
                if (sel) TUI_SetInverse(false);
            }
            if (app.menu.popup_open) {
                TUI_Goto(17, 6);
                TUI_SetForeground(rgb565_to_rgb888(sc.tx));
                TUI_Printf(">> %s - %s [Press F1/Enter]", app.menu.popup_line1, app.menu.popup_line2);
            } else {
                const auto& c = app.caps();
                char hw_buf[64]{};
                int hw_n = 0;
                auto add_hw = [&](const char* nm) {
                    if (hw_n > 0) std::strncat(hw_buf, ", ", sizeof(hw_buf) - std::strlen(hw_buf) - 1);
                    std::strncat(hw_buf, nm, sizeof(hw_buf) - std::strlen(hw_buf) - 1);
                    ++hw_n;
                };
                if (c.has_cmt2300a) add_hw("CMT2300A");
                if (c.has_si5351)   add_hw("Si5351a");
                if (c.has_tca9554)  add_hw("TCA9554");
                if (hw_n == 0)      std::strcpy(hw_buf, "None (Demo Mode)");

                char l1[96]{};
                std::snprintf(l1, sizeof(l1), "Firmware Rev: %s Hardware: %s", FW_VERSION_STR, hw_buf);

                TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
                TUI_Goto(14, 10); TUI_Print(l1);
                TUI_Goto(15, 10); TUI_Print("Use the above menu for storage / config tasks.");
                TUI_Goto(17, 10); TUI_Print("Refer to the F1-F4 keys description below to use the instrument!");
                TUI_Goto(19, 10); TUI_Print("Troubleshooting: If F1-F4 are not responsive, check your PC:");
                TUI_Goto(20, 10); TUI_Print("Some laptops/keyboards have dual functions on those keys!");
            }
            draw_tui_footer(sc, "EXIT", "FREQ VIEW", "MEM VIEW", "SELECT",
                            "Up/Down or Left/Right selects menu icon | Enter/F4 opens");
            break;
        }

        case ScreenId::TEXT_ENTRY: {
            const TextEntryState& te = app.text_entry;
            draw_tui_banner(sc, "TEXT ENTRY (10 CHARS)", te.title);
            TUI_Goto(6, 8);
            TUI_SetForeground(rgb565_to_rgb888(sc.frequency));
            TUI_Print("Enter up to 10 characters:  [ ");
            for (int i = 0; i < TextEntryState::FIELD_LEN; ++i) {
                char c = te.buf[te.window_start + i];
                if (i == te.cursor) TUI_SetInverse(true);
                TUI_Printf("%c", c == ' ' ? '_' : c);
                if (i == te.cursor) TUI_SetInverse(false);
            }
            TUI_Print(" ]");
            TUI_Goto(9, 8);
            static const char* CS_TAGS[3] = { "ABC", "123", ":/@" };
            TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
            TUI_Print("Type directly, or use cursor keys and press F4: ");
            for (int m = 0; m < 3; ++m) {
                bool act = (te.charset_mode == m);
                if (act) {
                    TUI_SetBold(true);
                    TUI_SetInverse(true);
                    TUI_SetForeground(rgb565_to_rgb888(sc.accent));
                } else {
                    TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
                }
                TUI_Printf(" %s ", CS_TAGS[m]);
                if (act) {
                    TUI_SetInverse(false);
                    TUI_SetBold(false);
                }
                TUI_Print(" ");
            }
            if (te.error_popup) {
                TUI_Goto(12, 8);
                TUI_SetForeground(rgb565_to_rgb888(sc.tx));
                TUI_Printf("ERROR: %s [Press F1/Esc]", te.error_msg);
            }
            draw_tui_footer(sc, "CANCEL", "DEL CHAR", "DONE", "CHARSET",
                            "Tip: Type letters/numbers directly! Backspace/Delete edits | Enter=DONE | Ctrl+R=Clear");
            break;
        }

        case ScreenId::MEM_EDIT: {
            const MemEditState& me = app.mem_edit;
            draw_tui_banner(sc, me.origin == MemEditOrigin::EDIT_EXISTING ? "MEMORY EDIT" : "MEMORY SAVE / CREATE",
                            me.editing_field ? "EDITING FIELD" : "REVIEW FIELDS");
            char rx_s[20]{}, tx_s[20]{}, mem_s[20]{}, grp_s[32]{};
            ui::format_freq_spaced(me.draft.rx_hz, rx_s, sizeof(rx_s), false);
            ui::format_freq_spaced(me.draft.tx_hz, tx_s, sizeof(tx_s), false);
            bool in_use = (me.origin != MemEditOrigin::EDIT_EXISTING && app.memories.slot(me.slot_number).valid);
            std::snprintf(mem_s, sizeof(mem_s), "#%03d%s", me.slot_number, in_use ? " (IN USE)" : "");

            int grp_cnt = 0;
            for (int i = 0; i < 32; ++i) if (me.draft.groups & (1UL << i)) ++grp_cnt;
            if (app.memories.group_count() == 0) std::strcpy(grp_s, "Create");
            else std::snprintf(grp_s, sizeof(grp_s), "%d selected", grp_cnt);

            const char* sp_s = (me.draft.split == SplitMode::OFF) ? "OFF (NSP)" :
                               (me.draft.split == SplitMode::LINKED ? "LINKED" : "INDEPENDENT");

            // Active field mapping matching PAGE0_FIELDS / PAGE1_FIELDS
            int active_row = 0;
            if (me.page == 0) active_row = std::clamp(me.focus_idx, 0, 2);
            else {
                static const int P1_ROW[7] = { 4, 5, 6, 3, 7, 8, 4 };
                active_row = P1_ROW[std::clamp(me.focus_idx, 0, 6)];
            }

            auto draw_me_row = [&](int r, int y, const char* lbl, const char* val, int hi_s, int hi_e) {
                bool foc = (r == active_row);
                TUI_Goto(static_cast<uint8_t>(y), 6);
                if (foc && !me.editing_field) TUI_SetInverse(true);
                TUI_SetForeground(rgb565_to_rgb888(foc ? sc.field_focused : (me.editing_field ? sc.field_dimmed : sc.field_idle)));
                TUI_Printf(" %s %-12s : ", foc ? ">" : " ", lbl);
                if (foc && me.editing_field && hi_s >= 0) {
                    tui_print_with_digit_cursor(val, hi_s, hi_e);
                    TUI_Print("  <EDITING>");
                } else {
                    TUI_Printf("%-26s%s", val, (foc && me.editing_field) ? " <EDITING>" : "");
                }
                if (foc && !me.editing_field) TUI_SetInverse(false);
            };

            TUI_Goto(3, 6);
            TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
            TUI_Printf("Page %d/2  (Use Up/Down to move focus, F4 to switch Page)", me.page + 1);

            int hi_num_s = (me.editing_field && active_row == 0) ? 1 : -1;
            int hi_num_e = (me.editing_field && active_row == 0) ? 3 : -1;
            int hi_f_s = -1, hi_f_e = -1;
            if (me.editing_field && (active_row == 3 || active_row == 4)) {
                ui::find_step_digit_span(active_row == 3 ? rx_s : tx_s, 7 - std::clamp(me.step_idx, 0, 7), 1, hi_f_s, hi_f_e);
            }

            char desc_v[16]{}, rx_v[28]{}, tx_v[28]{}, pwr_v[4]{}, rit_v[16]{}, xit_v[16]{};
            std::snprintf(desc_v, sizeof(desc_v), "[%-10s]", me.draft.desc[0] ? me.draft.desc : "----------");
            std::snprintf(rx_v, sizeof(rx_v), "%s MHz", rx_s);
            std::snprintf(tx_v, sizeof(tx_v), "%s MHz", tx_s);
            std::snprintf(pwr_v, sizeof(pwr_v), "%c", power_to_char(me.draft.power));
            std::snprintf(rit_v, sizeof(rit_v), "%+d Hz", me.draft.rit_hz);
            std::snprintf(xit_v, sizeof(xit_v), "%+d Hz", me.draft.xit_hz);

            draw_me_row(0, 5,  "Mem #",  mem_s,  hi_num_s, hi_num_e);
            draw_me_row(1, 6,  "Desc",   desc_v, -1, -1);
            draw_me_row(2, 7,  "Group",  grp_s,  -1, -1);
            draw_me_row(3, 9,  "RX",     rx_v,   active_row == 3 ? hi_f_s : -1, active_row == 3 ? hi_f_e : -1);
            draw_me_row(4, 10, "TX",     tx_v,   active_row == 4 ? hi_f_s : -1, active_row == 4 ? hi_f_e : -1);
            draw_me_row(5, 11, "Split",  sp_s,   -1, -1);
            draw_me_row(6, 12, "Power",  pwr_v,  -1, -1);
            draw_me_row(7, 13, "RIT",    rit_v,  -1, -1);
            draw_me_row(8, 14, "XIT",    xit_v,  -1, -1);
            TUI_ResetAttributes();

            draw_tui_footer(sc, "CANCEL", me.editing_field ? "DONE" : "EDIT FLD",
                            me.editing_field ? "" : "SAVE", me.editing_field ? "" : "PAGE",
                            "Up/Down selects/edits field | Left/Right shifts step digit | F4 switches Page");
            break;
        }

        case ScreenId::BROWSER:
            render_browser_tui(app, sc);
            break;

        case ScreenId::MEM_CREATE_MULTI: {
            const MemMultiState& mm = app.mem_multi;
            draw_tui_banner(sc, "MEMORY CREATE MULTIPLE (M++)",
                            mm.step == MemMultiState::Step::FIELDS ? "SETUP" : "REVIEW QUANTITY");

            int active_row = (mm.step == MemMultiState::Step::FIELDS)
                             ? (mm.page == 0 ? mm.focus_idx : 5 + mm.focus_idx)
                             : 8;

            char mem_v[16]{}, grp_v[24]{}, desc_v[16]{}, pwr_v[4]{}, inc_v[12]{};
            char rx_s[20]{}, rxi_s[20]{}, txo_s[20]{}, rx_v[28]{}, rxi_v[28]{}, txo_v[28]{}, qty_v[12]{};
            if (mm.start_mem < 0) std::strcpy(mem_v, "ANY");
            else                  std::snprintf(mem_v, sizeof(mem_v), "#%03d", mm.start_mem);
            const char* gn = (mm.group_id >= 0 && app.memories.group(mm.group_id).active)
                             ? app.memories.group(mm.group_id).name : "UNGROUPED";
            std::snprintf(grp_v, sizeof(grp_v), "%s", gn);
            std::snprintf(desc_v, sizeof(desc_v), "[%-10s]", mm.base_desc[0] ? mm.base_desc : "----------");
            std::snprintf(pwr_v, sizeof(pwr_v), "%c", power_to_char(mm.power));
            std::snprintf(inc_v, sizeof(inc_v), "+%d", mm.desc_inc);

            ui::format_freq_spaced(mm.rx_start_hz, rx_s, sizeof(rx_s), false);
            ui::format_freq_spaced(std::llabs(mm.rx_inc_hz), rxi_s, sizeof(rxi_s), true);
            ui::format_freq_spaced(std::llabs(mm.tx_offset_hz), txo_s, sizeof(txo_s), true);
            std::snprintf(rx_v, sizeof(rx_v), "%s MHz", rx_s);
            std::snprintf(rxi_v, sizeof(rxi_v), "%c%s MHz", mm.rx_inc_hz < 0 ? '-' : '+', rxi_s);
            std::snprintf(txo_v, sizeof(txo_v), "%c%s MHz", mm.tx_offset_hz < 0 ? '-' : '+', txo_s);
            std::snprintf(qty_v, sizeof(qty_v), "%d", mm.quantity);

            int hi_s = -1, hi_e = -1;
            if (mm.editing_field && mm.page == 1) {
                const char* target_s = (mm.focus_idx == 0) ? rx_s : (mm.focus_idx == 1 ? rxi_v : txo_v);
                ui::find_step_digit_span(target_s, 7 - std::clamp(mm.freq_step_idx, 0, 7), 1, hi_s, hi_e);
            }

            auto draw_mm_row = [&](int r, int y, const char* lbl, const char* val, int hs, int he) {
                bool foc = (r == active_row);
                TUI_Goto(static_cast<uint8_t>(y), 6);
                if (foc && !mm.editing_field) TUI_SetInverse(true);
                TUI_SetForeground(rgb565_to_rgb888(foc ? sc.field_focused : (mm.editing_field ? sc.field_dimmed : sc.field_idle)));
                TUI_Printf(" %s %-12s : ", foc ? ">" : " ", lbl);
                if (foc && mm.editing_field && hs >= 0) {
                    tui_print_with_digit_cursor(val, hs, he);
                    TUI_Print("  <EDITING>");
                } else {
                    TUI_Printf("%-26s%s", val, (foc && mm.editing_field) ? " <EDITING>" : "");
                }
                if (foc && !mm.editing_field) TUI_SetInverse(false);
            };

            TUI_Goto(3, 6);
            TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
            TUI_Printf("Page %d/2  (F4 switches Page | F3 enters Review Quantity)", mm.page + 1);

            draw_mm_row(0, 5,  "Mem #",     mem_v,  -1, -1);
            draw_mm_row(1, 6,  "Group",     grp_v,  -1, -1);
            draw_mm_row(2, 7,  "Base Desc", desc_v, -1, -1);
            draw_mm_row(3, 8,  "Power",     pwr_v,  -1, -1);
            draw_mm_row(4, 9,  "Desc Inc",  inc_v,  -1, -1);
            draw_mm_row(5, 11, "RX Start",  rx_v,   active_row == 5 ? hi_s : -1, active_row == 5 ? hi_e : -1);
            draw_mm_row(6, 12, "RX Step",   rxi_v,  active_row == 6 ? hi_s : -1, active_row == 6 ? hi_e : -1);
            draw_mm_row(7, 13, "TX Offset", txo_v,  active_row == 7 ? hi_s : -1, active_row == 7 ? hi_e : -1);
            draw_mm_row(8, 15, "Quantity",  qty_v,  -1, -1);
            TUI_ResetAttributes();

            draw_tui_footer(sc, mm.step == MemMultiState::Step::FIELDS ? "CANCEL" : "BACK",
                            mm.editing_field ? "SET" : (mm.step == MemMultiState::Step::CONFIRM ? "CONFIRM" : "EDIT"),
                            mm.step == MemMultiState::Step::FIELDS ? "REVIEW" : "CREATE",
                            mm.step == MemMultiState::Step::FIELDS ? "PAGE" : "",
                            "Batch creates non-overlapping memory entries atomically");
            break;
        }

        case ScreenId::GROUP_DELETE: {
            draw_tui_banner(sc, "GROUP DELETE (G-)", app.group_del.focus_pane == 0 ? "SELECT SOURCE" : "ASSIGN TARGET");
            if (app.memories.group_count() == 0) {
                TUI_Goto(6, 4);
                TUI_SetForeground(rgb565_to_rgb888(sc.frequency));
                TUI_Print("No groups remaining.");
                draw_tui_footer(sc, "EXIT", "", "", "", "");
            } else {
                int gids[MemoryBank::MAX_GROUPS];
                int gn = app.memories.sorted_group_ids(gids);
                int s_idx = std::clamp(app.group_del.src_idx, 0, gn - 1);
                int s_gid = gids[s_idx];

                // Destination list: 0 = NONE, 1..gn-1 = sorted groups excluding s_gid
                int dst_ids[MemoryBank::MAX_GROUPS + 1];
                int dst_n = 0;
                dst_ids[dst_n++] = -1; // NONE
                for (int i = 0; i < gn; ++i) {
                    if (gids[i] != s_gid) dst_ids[dst_n++] = gids[i];
                }
                int d_idx = std::clamp(app.group_del.dst_idx, 0, dst_n - 1);
                int d_gid = dst_ids[d_idx];

                const char* src_name = app.memories.group(s_gid).name;
                const char* dst_name = (d_gid < 0) ? "NONE" : app.memories.group(d_gid).name;
                bool pane0 = (app.group_del.focus_pane == 0);

                // Dynamic changing headings matching group_delete_demo_v3.py with theme colors
                TUI_Goto(3, 3);
                if (pane0) { TUI_SetBold(true); TUI_SetInverse(true); }
                TUI_SetForeground(rgb565_to_rgb888(pane0 ? sc.field_focused : sc.secondary_text));
                TUI_Printf(" DELETE GROUP: %-14s ", src_name);
                if (pane0) { TUI_SetInverse(false); TUI_SetBold(false); }

                TUI_Goto(3, 42);
                if (!pane0) { TUI_SetBold(true); TUI_SetInverse(true); }
                TUI_SetForeground(rgb565_to_rgb888(!pane0 ? sc.field_focused : sc.secondary_text));
                TUI_Printf(" ASSIGN MEMBERS TO: %-12s ", dst_name);
                if (!pane0) { TUI_SetInverse(false); TUI_SetBold(false); }

                TUI_Goto(4, 3);
                TUI_SetForeground(rgb565_to_rgb888(sc.scale_border));
                TUI_Print("------------------------------         ----------------------------------");

                // Centered 11-row window (mid = 5) with ----> arrow at center row (no <empty> rows)
                constexpr int WIN_H = 11;
                constexpr int MID   = 5;
                for (int r = 0; r < WIN_H; ++r) {
                    int li = s_idx + (r - MID);
                    int ri = d_idx + (r - MID);
                    uint8_t row_y = static_cast<uint8_t>(5 + r);

                    TUI_Goto(row_y, 3);
                    if (li >= 0 && li < gn) {
                        bool l_sel = (li == s_idx);
                        if (l_sel) {
                            TUI_SetBold(true);
                            TUI_SetInverse(true);
                            TUI_SetForeground(rgb565_to_rgb888(pane0 ? sc.field_focused : sc.field_idle));
                        } else {
                            TUI_SetForeground(rgb565_to_rgb888(pane0 ? sc.field_idle : sc.field_dimmed));
                        }
                        TUI_Printf(" %-14s %3d mem       ",
                                   app.memories.group(gids[li]).name,
                                   app.memories.group_member_count(gids[li]));
                        if (l_sel) { TUI_SetInverse(false); TUI_SetBold(false); }
                    } else {
                        TUI_Print("                              ");
                    }

                    TUI_Goto(row_y, 33);
                    if (r == MID) {
                        TUI_SetBold(true);
                        TUI_SetForeground(rgb565_to_rgb888(sc.accent));
                        TUI_Print("  ---->  ");
                        TUI_SetBold(false);
                    } else {
                        TUI_Print("         ");
                    }

                    TUI_Goto(row_y, 42);
                    if (ri >= 0 && ri < dst_n) {
                        bool r_sel = (ri == d_idx);
                        const char* dn = (dst_ids[ri] < 0) ? "NONE" : app.memories.group(dst_ids[ri]).name;
                        if (r_sel) {
                            TUI_SetBold(true);
                            TUI_SetInverse(true);
                            TUI_SetForeground(rgb565_to_rgb888(!pane0 ? sc.field_focused : sc.field_idle));
                        } else {
                            TUI_SetForeground(rgb565_to_rgb888(!pane0 ? sc.field_idle : sc.field_dimmed));
                        }
                        TUI_Printf(" %-32s ", dn);
                        if (r_sel) { TUI_SetInverse(false); TUI_SetBold(false); }
                    } else {
                        TUI_Print("                                  ");
                    }
                }

                // Bottom summary in theme colors
                int src_mem = app.memories.group_member_count(s_gid);
                int new_added = 0;
                if (d_gid >= 0) {
                    for (int m = 0; m < MemoryBank::MAX_MEMORIES; ++m) {
                        const MemoryEntry& e = app.memories.slot(m);
                        if (e.valid && (e.groups & (1UL << s_gid)) && !(e.groups & (1UL << d_gid))) {
                            ++new_added;
                        }
                    }
                }
                TUI_Goto(17, 3);
                TUI_SetForeground(rgb565_to_rgb888(sc.frequency));
                TUI_Printf("Delete %s (%d members)  -->  %s", src_name, src_mem, dst_name);
                TUI_Goto(18, 3);
                TUI_SetForeground(rgb565_to_rgb888(sc.accent));
                if (d_gid >= 0) TUI_Printf("%d new memberships added.", new_added);
                else            TUI_Print("Remove source membership only.");
                TUI_Goto(19, 3);
                TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
                TUI_Print("No memories deleted. Other memberships retained.");

                if (app.group_del.confirm_open) {
                    TUI_Goto(20, 3);
                    TUI_SetBold(true);
                    TUI_SetForeground(rgb565_to_rgb888(sc.tx));
                    TUI_Printf(">> CONFIRM GROUP DELETION OF [%s]? [F2=CONFIRM, F1=BACK, Enter=CONFIRM]", src_name);
                    TUI_SetBold(false);
                }
                TUI_ResetAttributes();
                draw_tui_footer(sc, app.group_del.confirm_open ? "BACK" : "CANCEL",
                                app.group_del.confirm_open ? "CONFIRM" : "PANE <->",
                                app.group_del.confirm_open ? "" : "DEL GRP", "",
                                "Left/Right: column | Up/Down: select | Enter/F3: delete");
            }
            break;
        }

        case ScreenId::IF_PROFILES: {
            const IfProfScreenState& ifs = app.if_screen;
            if (ifs.sub == IfProfScreenState::Sub::MANAGER || ifs.sub == IfProfScreenState::Sub::CONFIRM_DEL ||
                (ifs.sub == IfProfScreenState::Sub::ERROR_MODAL && ifs.error_return == IfProfScreenState::Sub::MANAGER)) {
                draw_tui_banner(sc, "IF PROFILE MGR", "");
                int slots[IfProfileManager::MAX_PROFILES];
                int sn = app.if_profiles.sorted_slots(slots);
                int w_slots[IfProfileManager::MAX_PROFILES + 1];
                int wn = 0;
                for (int i = 0; i < sn; ++i) w_slots[wn++] = slots[i];
                if (sn < IfProfileManager::MAX_PROFILES) w_slots[wn++] = -1; // + NEW
                int cur = std::clamp(ifs.wheel_idx, 0, wn - 1);

                // Left pane: 7-row centered SELECT PROFILE wheel (matching if_profile_demo_v3.py)
                TUI_Goto(3, 4);
                TUI_SetForeground(rgb565_to_rgb888(sc.accent));
                TUI_Print("SELECT PROFILE");

                for (int off = -3; off <= 3; ++off) {
                    int idx = cur + off;
                    if (idx < 0 || idx >= wn) continue;
                    int s = w_slots[idx];
                    const char* pname = (s < 0) ? "+ NEW" : app.if_profiles.profile(s).name;
                    TUI_Goto(static_cast<uint8_t>(8 + off), 4);
                    if (off == 0) {
                        TUI_SetBackground(rgb565_to_rgb888(sc.field_digit_bg));
                        TUI_SetForeground(rgb565_to_rgb888(sc.field_digit_text));
                        TUI_SetBold(true);
                    } else {
                        TUI_SetForeground(rgb565_to_rgb888(sc.field_idle));
                    }
                    TUI_Printf("  %-22s", pname);
                    if (off == 0) TUI_ResetAttributes();
                }

                // Right pane: RX CONVERSION & TX CONVERSION preview for selected profile
                int sel_s = w_slots[cur];
                if (sel_s >= 0) {
                    const IfProfile& p = app.if_profiles.profile(sel_s);
                    bool is_def = (std::strcmp(p.name, "DEFAULT") == 0);
                    char rng_s[48]{};
                    if (is_def) {
                        std::strcpy(rng_s, "ANY");
                    } else {
                        std::snprintf(rng_s, sizeof(rng_s), "%lld.%lld - %lld.%lld MHz",
                                      static_cast<long long>(p.low_hz / 1000000LL),
                                      static_cast<long long>((p.low_hz / 100000LL) % 10LL),
                                      static_cast<long long>(p.high_hz / 1000000LL),
                                      static_cast<long long>((p.high_hz / 100000LL) % 10LL));
                    }
                    auto draw_conv_preview = [&](uint8_t row, const char* title, const IfConversion& cv) {
                        TUI_Goto(row, 36);
                        TUI_SetForeground(rgb565_to_rgb888(sc.accent));
                        TUI_Print(title);
                        TUI_Goto(static_cast<uint8_t>(row + 1), 36);
                        TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
                        TUI_Print(rng_s);
                        TUI_Goto(static_cast<uint8_t>(row + 2), 36);
                        TUI_SetForeground(rgb565_to_rgb888(sc.frequency));
                        if (cv.mode == IfConvMode::DIRECT) {
                            TUI_Print("DIRECT");
                        } else {
                            TUI_Printf("%s / %lld.%03lld MHz",
                                       if_mode_to_str(cv.mode),
                                       static_cast<long long>(cv.if_hz / 1000000LL),
                                       static_cast<long long>((cv.if_hz / 1000LL) % 1000LL));
                        }
                    };
                    draw_conv_preview(6,  "RX CONVERSION", p.rx);
                    draw_conv_preview(10, "TX CONVERSION", p.tx);
                } else {
                    TUI_Goto(8, 36);
                    TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
                    TUI_Print("Press Enter or F3 to create a new IF profile.");
                }
                TUI_ResetAttributes();

                if (ifs.sub == IfProfScreenState::Sub::CONFIRM_DEL) {
                    TUI_Goto(16, 4);
                    TUI_SetForeground(rgb565_to_rgb888(sc.tx));
                    TUI_Printf("DELETE %s? Frequencies will use DEFAULT.", app.if_profiles.profile(sel_s).name);
                    draw_tui_footer(sc, "BACK", "CONFIRM", "", "", "Press F2 or Enter to confirm deletion");
                } else {
                    draw_tui_footer(sc, "EXIT", (sel_s > 0) ? "DELETE" : "", (sel_s < 0) ? "CREATE" : "EDIT", "",
                                    "Up/Down selects profile | Enter/F3 opens");
                }
            } else {
                bool editing = (ifs.sub == IfProfScreenState::Sub::FIELD_EDIT);
                char hdr[32]{};
                std::snprintf(hdr, sizeof(hdr), "IF PROFILE: %s", ifs.draft.name);
                draw_tui_banner(sc, hdr, editing ? "*** EDITING ***" : "");

                const IfConversion& c = ifs.tx_side ? ifs.draft.tx : ifs.draft.rx;
                bool is_def = (std::strcmp(ifs.draft.name, "DEFAULT") == 0);

                // Map focus_idx to logical field (0=LOW, 1=HIGH, 2=IF, 3=MODE)
                int vis_rows[4];
                int vn = 0;
                if (!is_def) { vis_rows[vn++] = 0; vis_rows[vn++] = 1; }
                if (c.mode != IfConvMode::DIRECT) vis_rows[vn++] = 2;
                vis_rows[vn++] = 3;
                int active_f = vis_rows[std::clamp(ifs.focus_idx, 0, vn - 1)];

                char title[48]{};
                std::snprintf(title, sizeof(title), "%s CONVERSION%s",
                              ifs.tx_side ? "TX" : "RX",
                              editing ? "" : " (F4 to change view)");
                tui_goto_centered(3, static_cast<int>(std::strlen(title)));
                TUI_SetForeground(rgb565_to_rgb888(sc.accent));
                TUI_Print(title);

                TUI_Goto(5, 12); TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text)); TUI_Print("RF RANGE (MHz)");
                TUI_Goto(5, 51); TUI_Print("IF (MHz)");

                char lo_s[20]{}, hi_s[20]{}, if_s[24]{};
                int64_t lo_t = (std::llabs(ifs.draft.low_hz) + 50000LL) / 100000LL;
                int64_t hi_t = (std::llabs(ifs.draft.high_hz) + 50000LL) / 100000LL;
                int64_t if_k = (std::llabs(c.if_hz) + 500LL) / 1000LL;
                std::snprintf(lo_s, sizeof(lo_s), "%03lld.%lld", static_cast<long long>(lo_t / 10), static_cast<long long>(lo_t % 10));
                std::snprintf(hi_s, sizeof(hi_s), "%03lld.%lld", static_cast<long long>(hi_t / 10), static_cast<long long>(hi_t % 10));
                std::snprintf(if_s, sizeof(if_s), "%03lld.%03lld", static_cast<long long>(if_k / 1000), static_cast<long long>(if_k % 1000));

                auto print_if_field = [&](uint8_t row, uint8_t col, const char* val, int f_id, int max_d) {
                    bool foc = (active_f == f_id);
                    TUI_Goto(row, col);
                    if (foc && editing && max_d >= 0) {
                        TUI_SetBackground(rgb565_to_rgb888(sc.scale_highlight));
                        TUI_SetForeground(rgb565_to_rgb888(sc.field_focused));
                        int hs = -1, he = -1;
                        ui::find_step_digit_span(val, max_d - std::clamp(ifs.digit_idx, 0, max_d), 1, hs, he);
                        tui_print_with_digit_cursor(val, hs, he);
                        TUI_ResetAttributes();
                    } else if (foc && editing) {
                        TUI_SetBackground(rgb565_to_rgb888(sc.field_digit_bg));
                        TUI_SetForeground(rgb565_to_rgb888(sc.field_digit_text));
                        TUI_Printf(" %s ", val);
                        TUI_ResetAttributes();
                    } else if (foc) {
                        TUI_SetBackground(rgb565_to_rgb888(sc.scale_highlight));
                        TUI_SetForeground(rgb565_to_rgb888(sc.field_focused));
                        TUI_Printf(" %s ", val);
                        TUI_ResetAttributes();
                    } else {
                        TUI_SetForeground(rgb565_to_rgb888(editing ? sc.field_dimmed : sc.field_idle));
                        TUI_Printf(" %s ", val);
                    }
                };

                if (is_def) {
                    TUI_Goto(7, 17);
                    TUI_SetForeground(rgb565_to_rgb888(sc.frequency));
                    TUI_Print("ANY");
                } else {
                    print_if_field(7, 5,  lo_s, 0, 3);
                    TUI_Goto(7, 13); TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text)); TUI_Print("-");
                    print_if_field(7, 15, hi_s, 1, 3);
                }

                // Mixer block diagram (matching if_profile_demo_v3.py lines 318-329)
                TUI_SetForeground(rgb565_to_rgb888(sc.frequency));
                TUI_Goto(7, 24); TUI_Print(ifs.tx_side ? "<--------" : "-------->");
                TUI_SetBackground(rgb565_to_rgb888(sc.button_indicator_bg));
                TUI_SetForeground(rgb565_to_rgb888(sc.button_indicator_text));
                TUI_Goto(6, 34); TUI_Print("     ");
                TUI_Goto(7, 34); TUI_Print("  X  ");
                TUI_Goto(8, 34); TUI_Print("     ");
                TUI_ResetAttributes();
                TUI_SetForeground(rgb565_to_rgb888(sc.frequency));
                TUI_Goto(7, 40); TUI_Print(ifs.tx_side ? "<--------" : "-------->");
                TUI_Goto(9, 36);  TUI_Print("^");
                TUI_Goto(10, 36); TUI_Print("|");
                TUI_Goto(11, 36); TUI_Print("|");
                TUI_Goto(12, 33); TUI_SetForeground(rgb565_to_rgb888(sc.accent)); TUI_Print("VFO OUT");

                if (c.mode == IfConvMode::DIRECT) {
                    TUI_Goto(7, 51);
                    TUI_SetForeground(rgb565_to_rgb888(sc.frequency));
                    TUI_Print("BASEBAND");
                } else {
                    print_if_field(7, 51, if_s, 2, 5);
                }

                print_if_field(9, 51, if_mode_to_str(c.mode), 3, -1);
                if (!editing && active_f == 3) {
                    TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
                    TUI_Print("  (F2/Enter to Edit)");
                }

                // Bottom computed VFO formula / range
                char vfo_s[56]{};
                if (!IfProfileManager::valid_conv_range(ifs.draft, c)) {
                    std::strcpy(vfo_s, "VFO: INVALID");
                    TUI_SetForeground(rgb565_to_rgb888(sc.tx));
                } else if (is_def) {
                    const char* st = ifs.tx_side ? "TX" : "RX";
                    if (c.mode == IfConvMode::DIRECT)       std::snprintf(vfo_s, sizeof(vfo_s), "VFO = SAME AS %s", st);
                    else if (c.mode == IfConvMode::HI_SIDE) std::snprintf(vfo_s, sizeof(vfo_s), "VFO = %s + %s MHz", st, if_s);
                    else if (c.mode == IfConvMode::LO_SIDE) std::snprintf(vfo_s, sizeof(vfo_s), "VFO = %s - %s MHz", st, if_s);
                    else                                    std::snprintf(vfo_s, sizeof(vfo_s), "VFO = %s - %s MHz", if_s, st);
                    TUI_SetForeground(rgb565_to_rgb888(sc.frequency));
                } else {
                    int64_t v1 = IfProfileManager::compute_vfo_hz(ifs.draft.low_hz,  c);
                    int64_t v2 = IfProfileManager::compute_vfo_hz(ifs.draft.high_hz, c);
                    if (v1 > v2) std::swap(v1, v2);
                    int64_t t1 = (std::llabs(v1) + 50000LL) / 100000LL;
                    int64_t t2 = (std::llabs(v2) + 50000LL) / 100000LL;
                    std::snprintf(vfo_s, sizeof(vfo_s), "VFO %lld.%lld - %lld.%lld MHz",
                                  static_cast<long long>(t1 / 10), static_cast<long long>(t1 % 10),
                                  static_cast<long long>(t2 / 10), static_cast<long long>(t2 % 10));
                    TUI_SetForeground(rgb565_to_rgb888(sc.frequency));
                }
                TUI_Goto(14, static_cast<uint8_t>(std::max<int>(4, 36 - static_cast<int>(std::strlen(vfo_s)) / 2)));
                TUI_Print(vfo_s);

                if (ifs.sub == IfProfScreenState::Sub::CONFIRM_SAVE) {
                    TUI_Goto(17, 6);
                    TUI_SetForeground(rgb565_to_rgb888(sc.accent));
                    TUI_Printf("SAVE %s? (RX & TX settings)  [F2/Enter=CONFIRM, F1=BACK]", ifs.draft.name);
                    draw_tui_footer(sc, "BACK", "CONFIRM", "", "", "Confirm saving IF profile");
                } else if (ifs.sub == IfProfScreenState::Sub::ERROR_MODAL) {
                    TUI_Goto(17, 6);
                    TUI_SetForeground(rgb565_to_rgb888(sc.tx));
                    TUI_Printf("ERROR: %s %s  [F1/Esc=BACK]", ifs.err_line1, ifs.err_line2);
                    draw_tui_footer(sc, "BACK", "", "", "", "");
                } else {
                    draw_tui_footer(sc, "CANCEL", editing ? "DONE" : "EDIT",
                                    editing ? "" : "SAVE", editing ? "" : "RX | TX",
                                    editing ? "Up/Down: adjust | Left/Right: step digit | Enter/F2=DONE"
                                            : "Up/Down: select field | Enter/F2: Edit | F4: RX/TX");
                }
                TUI_ResetAttributes();
            }
            break;
        }

        case ScreenId::COLOR_SCHEMES: {
            const ColorSchemeScreenState& cs = app.color_screen;
            ThemeId tid     = static_cast<ThemeId>(cs.scheme_idx);
            ThemeTarget tgt = static_cast<ThemeTarget>(cs.target_idx);
            const ColorScheme& pv = get_color_scheme(tid);

            draw_tui_banner(sc, cs.focus_pane == 0 ? "COLOR THEME: SELECT" : "COLOR THEME: ASSIGN TO",
                            "vfo_theme_demo");

            auto sch_lbl = [](int idx) -> const char* {
                if (idx < 0 || idx >= static_cast<int>(ThemeId::COUNT)) return "";
                return get_color_scheme(static_cast<ThemeId>(idx)).ui_label;
            };
            auto tgt_lbl = [](int idx) -> const char* {
                if (idx < 0 || idx >= static_cast<int>(ThemeTarget::COUNT)) return "";
                return theme_target_label(static_cast<ThemeTarget>(idx));
            };

            // 3-row Theme & Target Wheel Selector (matching vfo_theme_demo.py)
            TUI_SetForeground(rgb565_to_rgb888(sc.field_dimmed));
            TUI_Goto(3, 12); TUI_Printf("%-16s", sch_lbl(cs.scheme_idx - 1));
            TUI_Goto(3, 49); TUI_Printf("%-16s", tgt_lbl(cs.target_idx - 1));

            TUI_Goto(4, 3);
            TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
            TUI_Print("Theme:  ");
            if (cs.focus_pane == 0) TUI_SetInverse(true);
            TUI_SetForeground(rgb565_to_rgb888(cs.focus_pane == 0 ? sc.field_focused : sc.field_idle));
            TUI_Printf("[ %-12s ]", pv.ui_label);
            if (cs.focus_pane == 0) TUI_SetInverse(false);
            TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
            TUI_Print("   -->   Target: ");
            if (cs.focus_pane == 1) TUI_SetInverse(true);
            TUI_SetForeground(rgb565_to_rgb888(cs.focus_pane == 1 ? sc.field_focused : sc.field_idle));
            TUI_Printf("[ %-12s ]", theme_target_label(tgt));
            if (cs.focus_pane == 1) TUI_SetInverse(false);

            TUI_SetForeground(rgb565_to_rgb888(sc.field_dimmed));
            TUI_Goto(5, 12); TUI_Printf("%-16s", sch_lbl(cs.scheme_idx + 1));
            TUI_Goto(5, 49); TUI_Printf("%-16s", tgt_lbl(cs.target_idx + 1));

            // Preview header & NOW status
            char now_lbl[24]{};
            if (tgt == ThemeTarget::ALL && !app.themes.is_assigned_to_all(app.themes.freq_view)) {
                std::strcpy(now_lbl, "MIXED");
            } else {
                std::strcpy(now_lbl, get_color_scheme(app.themes.get_for_target(tgt)).ui_label);
            }
            TUI_Goto(7, 3);
            TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
            TUI_Printf("PREVIEW                                      NOW: %s", now_lbl);

            // Live 64-col Preview Box rendered in pv's OWN background & foreground RGB888 colors!
            uint32_t pv_bg  = rgb565_to_rgb888(pv.background);
            uint32_t pv_bar = rgb565_to_rgb888(pv.banner_bg);
            uint32_t pv_bt  = rgb565_to_rgb888(pv.banner_text);
            uint32_t pv_frq = rgb565_to_rgb888(pv.frequency);
            uint32_t pv_sec = rgb565_to_rgb888(pv.secondary_text);
            uint32_t pv_acc = rgb565_to_rgb888(pv.accent);

            TUI_Goto(9, 3);  TUI_SetBackground(pv_bg);  TUI_Print("                                                                ");
            TUI_Goto(10, 3); TUI_SetBackground(pv_bar); TUI_SetForeground(pv_bt);
            TUI_Print("  POW:H    LINE:RX    RF:OFF                                    ");
            TUI_Goto(11, 3); TUI_SetBackground(pv_bg);  TUI_Print("                                                                ");
            TUI_Goto(12, 3); TUI_SetBackground(pv_bg);  TUI_SetForeground(pv_frq);
            TUI_Print("  145.500 000 MHz       ");
            TUI_SetForeground(pv_sec);
            TUI_Print("STEP: 100k                              ");
            TUI_Goto(13, 3); TUI_SetBackground(pv_bg);  TUI_SetForeground(pv_sec);
            TUI_Print("  |---------|---------");
            TUI_SetForeground(pv_acc); TUI_Print("^");
            TUI_SetForeground(pv_sec); TUI_Print("---------|---------|                    ");
            TUI_Goto(14, 3); TUI_SetBackground(pv_bg);  TUI_Print("                                                                ");
            TUI_ResetAttributes();

            // Labeled 6-Swatch Bar
            TUI_Goto(16, 5);
            TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
            TUI_Print("BG        BAR     TEXT    FREQ    SEC     ACCENT");
            const uint32_t sw_cols[6] = { pv_bg, pv_bar, pv_bt, pv_frq, pv_sec, pv_acc };
            TUI_Goto(17, 5);
            for (int i = 0; i < 6; ++i) {
                TUI_SetBackground(sw_cols[i]);
                TUI_Print(i == 0 ? "         " : "       ");
                TUI_ResetAttributes();
                TUI_Print(" ");
            }

            draw_tui_footer(sc, "EXIT", "PANE <->", "SET", "", "Left/Right switches pane | Up/Down browses | Enter/F3=SET | Esc=EXIT");
            break;
        }

        case ScreenId::CONFIG:
            render_config_tui(app, sc);
            break;

        case ScreenId::CALIBRATION: {
            const CalibrationState& cal = app.cal_screen;
            draw_tui_banner(sc, cal.cal_id == ConfigId::SI5351_CAL ? "SI5351A LIVE CALIBRATION" : "CMT2300A LIVE CALIBRATION",
                            "            ");
            TUI_Goto(1, 68);
            TUI_SetBackground(rgb565_to_rgb888(sc.banner_bg));
            if (cal.rf_output_on) {
                TUI_SetBold(true);
                TUI_SetForeground(rgb565_to_rgb888(sc.power_status_on));
                TUI_Print("RF TONE: ON ");
            } else {
                TUI_SetForeground(rgb565_to_rgb888(sc.banner_text));
                TUI_Print("RF TONE: OFF");
            }
            TUI_ResetAttributes();

            TUI_Goto(6, 6);
            TUI_SetForeground(rgb565_to_rgb888(sc.frequency));
            char sign = (cal.draft_ppb < 0) ? '-' : '+';
            long ap = static_cast<long>(std::abs(cal.draft_ppb));
            char ppm_s[20]{};
            std::snprintf(ppm_s, sizeof(ppm_s), "%c%03ld.%03ld", sign, ap / 1000L, ap % 1000L);
            int hi_s = -1, hi_e = -1;
            ui::find_step_digit_span(ppm_s, 5 - std::clamp(cal.step_idx, 0, 5), 1, hi_s, hi_e);
            TUI_Printf("Reference Output: %lld.000 000 MHz  |  Correction: ",
                       static_cast<long long>(cal.ref_freq_hz / 1000000LL));
            tui_print_with_digit_cursor(ppm_s, hi_s, hi_e);
            TUI_Print(" ppm");
            draw_tui_footer(sc, "CANCEL", "SAVE", "", cal.rf_output_on ? "TURN OFF" : "TURN ON",
                            "Up/Down adjusts live RF tone | Left/Right selects digit | Ctrl+R zeroes");
            break;
        }

        case ScreenId::SPECTRUM: {
            // Per vfo_project_requirements.md line 103: simple active notice + allow user to exit!
            draw_tui_banner(sc, "SPECTRUM ANALYZER MODE", "VFO OUTPUT OFF");
            TUI_Goto(8, 10);
            TUI_SetForeground(rgb565_to_rgb888(sc.frequency));
            TUI_Print("SPECTRUM MODE IS ACTIVE ON THE TFT SCREEN.");
            if (SweepEngine* sw = app.sweep_engine()) {
                TUI_Goto(10, 10);
                TUI_SetForeground(rgb565_to_rgb888(sc.secondary_text));
                TUI_Printf("Range:  %.3f - %.3f MHz  |  Peak: %d dBm @ %.3f MHz",
                           sw->start_mhz(), sw->stop_mhz(), sw->peak_dbm(), sw->peak_freq_mhz());
                TUI_Goto(11, 10);
                TUI_Printf("Center: %.3f MHz  |  Span: %.1f MHz  |  RBW: %luk Hz",
                           sw->center_mhz(), sw->span_mhz(),
                           static_cast<unsigned long>(sw->active_rbw_hz() / 1000));
            }
            TUI_Goto(13, 10);
            TUI_SetForeground(rgb565_to_rgb888(sc.accent));
            TUI_Print("Press F1 (SW1) or Esc to exit Spectrum View.");
            draw_tui_footer(sc, "EXIT", "", "", "", "Left/Right jumps -/+ 5 MHz | Up/Down tunes center frequency");
            break;
        }

        case ScreenId::STATUS: {
            draw_tui_banner(sc, "STATUS (ACTUAL OUTPUT FREQ)", "");
            bool rf_live = app.tuning.output_on && app.synth_status.in_range;
            bool vfo_si  = (app.synth_status.target_synth == ActiveSynth::SI5351A);
            bool vfo_cmt = (app.synth_status.target_synth == ActiveSynth::CMT2300A);
            bool aux_on  = false;
            if (app.caps().has_si5351 || app.caps().demo_mode) {
                if (app.config.values.aux_output_mode == AuxOutputMode::ALWAYS_ON) aux_on = true;
                else if (app.config.values.aux_output_mode == AuxOutputMode::ON_WITH_VFO) aux_on = rf_live;
            }

            struct TuiStRow { const char* ch; const char* desc; int64_t hz; bool on; char pwr; };
            TuiStRow rows[3] = {
                { "CH0", "Si5351A CLK0 (VFO)", vfo_si ? app.synth_status.synth_hz : 0LL, vfo_si && rf_live, '\0' },
                { "CH1", "Si5351A CLK1 (AUX)", app.config.values.aux_freq_hz,            aux_on,            '\0' },
                { "CH3", "CMT2300A (VFO)",     vfo_cmt ? app.synth_status.synth_hz : 0LL, vfo_cmt && rf_live, power_to_char(app.tuning.power_level) }
            };

            for (int i = 0; i < 3; ++i) {
                char fs[24]{};
                ui::format_freq_spaced(rows[i].hz, fs, sizeof(fs), true);
                TUI_Goto(static_cast<uint8_t>(4 + i * 2), 4);
                TUI_SetForeground(rgb565_to_rgb888(sc.banner_text));
                TUI_Printf("%-4s %-20s  ", rows[i].ch, rows[i].desc);
                TUI_SetForeground(rgb565_to_rgb888(rows[i].on ? sc.frequency : sc.power_status_off));
                TUI_Printf("%s MHz   ", fs);
                TUI_SetForeground(rgb565_to_rgb888(sc.banner_text));
                if (rows[i].on && rows[i].pwr != '\0') TUI_Printf("POW:%c   ", rows[i].pwr);
                else                                   TUI_Print("        ");
                TUI_SetForeground(rgb565_to_rgb888(rows[i].on ? sc.power_status_on : sc.power_status_off));
                TUI_SetBold(rows[i].on);
                TUI_Print(rows[i].on ? "[ON]" : "[OFF]");
                TUI_SetBold(false);
            }

            bool tx_dis = (app.config.values.tx_polarity == TxPolarity::DISABLED);
            bool en_dis = (app.config.values.output_enable != OutputEnableMode::EXT_HIGH &&
                           app.config.values.output_enable != OutputEnableMode::EXT_LOW);
            TUI_Goto(12, 4);
            TUI_SetForeground(rgb565_to_rgb888(tx_dis ? sc.field_dimmed : sc.accent));
            TUI_Printf("TXLINE : %-4s  (%s)",
                       app.raw_tx_gpio() ? "HIGH" : "LOW",
                       tx_dis ? "DISABLED IN CONFIG" : (app.config.values.tx_polarity == TxPolarity::HIGH_TX ? "HIGH=TX" : "LOW=TX"));
            TUI_Goto(13, 4);
            TUI_SetForeground(rgb565_to_rgb888(en_dis ? sc.field_dimmed : sc.accent));
            TUI_Printf("EN-LINE: %-4s  (%s)",
                       app.raw_ext_gpio() ? "HIGH" : "LOW",
                       en_dis ? "DISABLED BY CONFIG" : (app.config.values.output_enable == OutputEnableMode::EXT_HIGH ? "HIGH=EN" : "LOW=EN"));

            if (app.status_screen.popup != 0) {
                bool is_tx = (app.status_screen.popup == 1);
                TUI_Goto(16, 4);
                TUI_SetBold(true);
                TUI_SetForeground(rgb565_to_rgb888(sc.banner_text));
                if (is_tx) {
                    TUI_Printf(">> %s  |  CURRENT LEVEL: %s",
                               tx_dis ? "TX LINE: DISABLED IN CONFIG"
                                      : (app.config.values.tx_polarity == TxPolarity::HIGH_TX ? "TX LINE POLARITY: HIGH=TX" : "TX LINE POLARITY: LOW=TX"),
                               app.raw_tx_gpio() ? "HIGH" : "LOW");
                } else {
                    TUI_Printf(">> %s  |  CURRENT LEVEL: %s",
                               en_dis ? "VFO EN LINE: DISABLED BY CONFIG"
                                      : (app.config.values.output_enable == OutputEnableMode::EXT_HIGH ? "VFO EN LINE: HIGH=EN" : "VFO EN LINE: LOW=EN"),
                               app.raw_ext_gpio() ? "HIGH" : "LOW");
                }
                TUI_SetBold(false);
            }
            TUI_ResetAttributes();
            draw_tui_footer(sc, app.status_screen.popup ? "BACK" : "EXIT", "TXLINE", "EN-LINE", "",
                            "Actual synthesizer output frequencies | F2/F3 toggles line detail popup");
            break;
        }
    }

    TUI_EndFrame();
}

} // namespace vfo
