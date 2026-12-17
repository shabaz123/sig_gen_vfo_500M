#include "ui/app_state.h"
#include "ui/ui_widgets.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <algorithm>

namespace vfo {

namespace {

// Builds the Memory View Group Wheel items:
// 0 = ALL, 1..G = sorted group IDs, G+1 = UNGROUPED, G+2 = + NEW (only when group_count < 32)
struct GroupWheelEntry {
    enum Type : uint8_t { ALL = 0, GROUP = 1, UNGROUPED = 2, PLUS_NEW = 3 } type;
    uint8_t group_id;
    const char* label;
};

int build_mem_view_group_wheel(const MemoryBank& bank, GroupWheelEntry out[MemoryBank::MAX_GROUPS + 4]) {
    int n = 0;
    out[n++] = { GroupWheelEntry::ALL, 0, "ALL" };

    int gids[MemoryBank::MAX_GROUPS];
    int gn = bank.sorted_group_ids(gids);
    for (int i = 0; i < gn; ++i) {
        out[n++] = { GroupWheelEntry::GROUP, static_cast<uint8_t>(gids[i]), bank.group(gids[i]).name };
    }

    out[n++] = { GroupWheelEntry::UNGROUPED, 0, "UNGROUPED" };

    if (bank.group_count() < MemoryBank::MAX_GROUPS) {
        out[n++] = { GroupWheelEntry::PLUS_NEW, 0, "+ NEW" };
    }
    return n;
}

int find_active_group_wheel_idx(const MemoryBank& bank, const GroupWheelEntry* list, int count) {
    for (int i = 0; i < count; ++i) {
        if (bank.active_filter.kind == GroupFilterKind::ALL && list[i].type == GroupWheelEntry::ALL) return i;
        if (bank.active_filter.kind == GroupFilterKind::UNGROUPED && list[i].type == GroupWheelEntry::UNGROUPED) return i;
        if (bank.active_filter.kind == GroupFilterKind::GROUP_ID &&
            list[i].type == GroupWheelEntry::GROUP &&
            list[i].group_id == bank.active_filter.group_id) {
            return i;
        }
    }
    return 0;
}

// Parses terminal direct frequency string (e.g. "145.500", "145.500010", or "7050000" Hz if >= 10000)
bool parse_tui_frequency_hz(const char* s, int64_t& out_hz) {
    if (!s || !*s) return false;
    const char* dot = std::strchr(s, '.');
    if (dot) {
        int64_t mhz_part = 0;
        for (const char* p = s; p < dot; ++p) {
            if (!std::isdigit(static_cast<unsigned char>(*p))) return false;
            mhz_part = mhz_part * 10 + (*p - '0');
        }
        int64_t frac_hz = 0;
        int64_t scale = 100000LL;
        for (const char* p = dot + 1; *p != '\0'; ++p) {
            if (*p == ' ') continue;
            if (!std::isdigit(static_cast<unsigned char>(*p))) return false;
            if (scale > 0) {
                frac_hz += (*p - '0') * scale;
                scale /= 10LL;
            }
        }
        out_hz = mhz_part * 1000000LL + frac_hz;
        return true;
    } else {
        int64_t val = 0;
        for (const char* p = s; *p != '\0'; ++p) {
            if (*p == ' ') continue;
            if (!std::isdigit(static_cast<unsigned char>(*p))) return false;
            val = val * 10 + (*p - '0');
        }
        // Values <= 510 treated as MHz (e.g. "145" -> 145 MHz); larger treated as Hz
        out_hz = (val <= 510) ? (val * 1000000LL) : val;
        return out_hz > 0;
    }
}

int map_freq_to_x(int64_t hz, int64_t left_hz, int64_t span_hz, int x0, int w) {
    if (span_hz <= 0) return x0;
    int64_t rel = hz - left_hz;
    int64_t px  = (rel * (w - 1) + span_hz / 2) / span_hz;
    return x0 + static_cast<int>(std::clamp<int64_t>(px, 0, w - 1));
}

// Draws main frequency string "225.123 010" + "MHz" with inverse step-digit box highlight
void draw_freq_readout(Graphics& gfx, const ColorScheme& sc, const font_2bpp_t& num_font,
                       int x_start, int x_right_limit, bool right_align,
                       int64_t freq_hz, int64_t highlight_step_hz, bool fine_2digit,
                       bool show_highlight, bool dimmed) {
    char num_str[20]{};
    ui::format_freq_spaced(freq_hz, num_str, sizeof(num_str), false);

    uint16_t fg = dimmed ? blend_rgb565_2bpp(sc.frequency, sc.background, 1) : sc.frequency;
    int mhz_w = measure_string(dejavu_sans_bold_12, "MHz");
    int num_w = measure_string(num_font, num_str);

    int x = x_start;
    if (right_align) {
        x = x_right_limit - mhz_w - 5 - num_w;
    }

    // Determine which character index(es) in num_str correspond to active tuning step!
    // String ends with ".KKK HHH" (last 8 chars: [len-8]='.', [len-7..len-5]=kHz, [len-4]=' ', [len-3..len-1]=Hz)
    int len = static_cast<int>(std::strlen(num_str));
    int hi_start = -1, hi_end = -1;
    if (show_highlight && len >= 9) {
        if (fine_2digit) {
            hi_start = len - 2; // tens & units of Hz
            hi_end   = len - 1;
        } else {
            switch (highlight_step_hz) {
                case 100LL:      hi_start = hi_end = len - 3; break; // 100 Hz
                case 1000LL:     hi_start = hi_end = len - 5; break; // 1 kHz
                case 10000LL:    hi_start = hi_end = len - 6; break; // 10 kHz
                case 100000LL:   hi_start = hi_end = len - 7; break; // 100 kHz
                case 1000000LL:  hi_start = hi_end = len - 9; break; // 1 MHz
                case 10000000LL:
                    if (len >= 10) { hi_start = hi_end = len - 10; }
                    else           { hi_start = hi_end = 0; }
                    break;
                default: break;
            }
        }
    }

    int cur_x = x;
    for (int i = 0; i < len; ++i) {
        int adv = measure_char(num_font, num_str[i]);
        bool inv = (i >= hi_start && i <= hi_end && hi_start >= 0);
        if (inv) {
            gfx.rect_incl(cur_x, 14, cur_x + adv - 1, 36, sc.frequency, true);
            draw_char(gfx, num_font, cur_x, 35, num_str[i], sc.background, sc.frequency);
        } else {
            draw_char(gfx, num_font, cur_x, 35, num_str[i], fg, sc.background);
        }
        cur_x += adv;
    }

    draw_string(gfx, dejavu_sans_bold_12, cur_x + 5, 35, "MHz", sc.secondary_text, sc.background);
}

} // namespace

void handle_vfo_mem_event(AppController& app, const UiEvent& ev) {
    const bool is_mem_view = (app.screen() == ScreenId::MEM_VIEW);
    VfoViewState& vs = app.vfo_view;
    TuningModel& t   = app.tuning;

    // 1. Out-of-Range Popup intercepts events first!
    if (vs.out_of_range_popup) {
        if (ev.type == EventType::ENCODER_STEP ||
            (!is_mem_view && ev.type == EventType::TUI_CHAR &&
             std::isdigit(static_cast<unsigned char>(ev.ch)))) {
            // Continue tuning / direct entry: dismiss popup and fall through
            vs.out_of_range_popup = false;
        } else {
            if (ev.type == EventType::SW_SHORT) {
                if (ev.button == 3) { // SW3: CONFIG -> smart jump!
                    vs.out_of_range_popup = false;
                    if (app.config.values.output_multiplier != 1) {
                        int idx = app.config.find_visible_index(ConfigId::OUTPUT_MULT);
                        begin_config_screen(app, app.screen(), idx);
                    } else {
                        begin_if_prof_screen(app, app.screen(), app.synth_status.profile_slot);
                    }
                } else if (ev.button == 4) { // SW4: OK (dismiss popup & inhibit RF while out of range)
                    vs.out_of_range_popup = false;
                    vs.oor_dismissed      = true;
                    vs.last_oor_synth_hz  = app.synth_status.synth_hz;
                    app.refresh_rf_chain();
                }
            } else if (ev.type == EventType::TUI_ENTER) {
                vs.out_of_range_popup = false;
                vs.oor_dismissed      = true;
                vs.last_oor_synth_hz  = app.synth_status.synth_hz;
                app.refresh_rf_chain();
            } else if (ev.type == EventType::TUI_ESC) {
                vs.out_of_range_popup = false;
                vs.oor_dismissed      = true;
                vs.last_oor_synth_hz  = app.synth_status.synth_hz;
                app.refresh_rf_chain();
            }
            return;
        }
    }

    // 2. Terminal direct numeric entry mode in Frequency View
    if (!is_mem_view && !t.split_edit && vs.tui_num_active) {
        if (ev.type == EventType::TUI_CHAR &&
            (std::isdigit(static_cast<unsigned char>(ev.ch)) || ev.ch == '.')) {
            int l = static_cast<int>(std::strlen(vs.tui_num_buf));
            if (l < 15) {
                vs.tui_num_buf[l] = ev.ch;
                vs.tui_num_buf[l + 1] = '\0';
            }
            return;
        } else if (ev.type == EventType::TUI_BACKSPACE) {
            int l = static_cast<int>(std::strlen(vs.tui_num_buf));
            if (l > 0) vs.tui_num_buf[l - 1] = '\0';
            if (l <= 1) vs.tui_num_active = false;
            return;
        } else if (ev.type == EventType::TUI_ENTER) {
            int64_t hz = 0;
            if (parse_tui_frequency_hz(vs.tui_num_buf, hz) && (!t.tx_locked() || t.tx_tuning_ok)) {
                t.set_frequency_clamped(hz);
                vs.oor_dismissed = false;
                app.refresh_rf_chain();
            }
            vs.tui_num_active = false;
            vs.tui_num_buf[0] = '\0';
            return;
        } else if (ev.type == EventType::TUI_ESC) {
            vs.tui_num_active = false;
            vs.tui_num_buf[0] = '\0';
            return;
        }
    }

    // 3. Memory View Group Wheel popup
    if (is_mem_view && vs.group_wheel_open) {
        GroupWheelEntry entries[MemoryBank::MAX_GROUPS + 4];
        int count = build_mem_view_group_wheel(app.memories, entries);
        vs.group_wheel_idx = std::clamp(vs.group_wheel_idx, 0, count - 1);

        if (ev.type == EventType::ENCODER_STEP) {
            vs.group_wheel_idx = std::clamp(vs.group_wheel_idx + static_cast<int>(ev.delta), 0, count - 1);
        } else if (ev.type == EventType::SW_SHORT) {
            if (ev.button == 1) { // CANCEL
                vs.group_wheel_open = false;
            } else if (ev.button == 2 || ev.button == 7) { // OK
                const GroupWheelEntry& sel = entries[vs.group_wheel_idx];
                vs.group_wheel_open = false;
                if (sel.type == GroupWheelEntry::PLUS_NEW) {
                    app.open_text_entry("NEW: GROUP", "", ScreenId::MEM_VIEW, TextEntryPurpose::MEM_VIEW_NEW_GROUP);
                } else if (sel.type == GroupWheelEntry::ALL) {
                    app.memories.active_filter = { GroupFilterKind::ALL, 0 };
                } else if (sel.type == GroupWheelEntry::UNGROUPED) {
                    app.memories.active_filter = { GroupFilterKind::UNGROUPED, 0 };
                } else {
                    app.memories.active_filter = { GroupFilterKind::GROUP_ID, sel.group_id };
                }
            }
        } else if (ev.type == EventType::TUI_ENTER) {
            UiEvent ok_ev{}; ok_ev.type = EventType::SW_SHORT; ok_ev.button = 2;
            handle_vfo_mem_event(app, ok_ev);
        } else if (ev.type == EventType::TUI_ESC) {
            vs.group_wheel_open = false;
        }
        return;
    }

    // 4. Frequency View Split Edit popup
    if (!is_mem_view && t.split_edit) {
        if (vs.tui_num_active) {
            if (ev.type == EventType::TUI_CHAR &&
                (std::isdigit(static_cast<unsigned char>(ev.ch)) || ev.ch == '.')) {
                int l = static_cast<int>(std::strlen(vs.tui_num_buf));
                if (l < 15) {
                    vs.tui_num_buf[l] = ev.ch;
                    vs.tui_num_buf[l + 1] = '\0';
                }
                return;
            } else if (ev.type == EventType::TUI_BACKSPACE) {
                int l = static_cast<int>(std::strlen(vs.tui_num_buf));
                if (l > 0) vs.tui_num_buf[l - 1] = '\0';
                if (l <= 1) vs.tui_num_active = false;
                return;
            } else if (ev.type == EventType::TUI_ENTER) {
                int64_t hz = 0;
                if (parse_tui_frequency_hz(vs.tui_num_buf, hz) && (!t.tx_locked() || t.tx_tuning_ok)) {
                    t.cand_tx_hz = t.snap_to_bands(hz, 1);
                    if (t.cand_mode == SplitMode::OFF && t.cand_tx_hz != t.rx_hz) {
                        t.cand_mode = SplitMode::LINKED;
                    }
                }
                vs.tui_num_active = false;
                vs.tui_num_buf[0] = '\0';
                return;
            } else if (ev.type == EventType::TUI_ESC) {
                vs.tui_num_active = false;
                vs.tui_num_buf[0] = '\0';
                return;
            }
        } else if (ev.type == EventType::TUI_CHAR &&
                   (!t.tx_locked() || t.tx_tuning_ok) &&
                   std::isdigit(static_cast<unsigned char>(ev.ch))) {
            vs.tui_num_active = true;
            vs.tui_num_buf[0] = ev.ch;
            vs.tui_num_buf[1] = '\0';
            return;
        }

        switch (ev.type) {
            case EventType::ENCODER_STEP:
                t.tune(ev.delta);
                break;
            case EventType::SW_SHORT:
                if (ev.button == 1) { // BACK
                    vs.tui_num_active = false;
                    vs.tui_num_buf[0] = '\0';
                    t.cancel_split();
                } else if (ev.button == 2) { // OK
                    vs.tui_num_active = false;
                    vs.tui_num_buf[0] = '\0';
                    t.commit_split();
                    vs.oor_dismissed = false;
                    app.refresh_rf_chain();
                } else if (ev.button == 4)   t.cycle_split_candidate();
                else if (ev.button == 5)   t.zoom_split(-1);
                else if (ev.button == 6)   t.zoom_split(1);
                break;
            case EventType::CHORD_SW5_SW6:
                if (t.cand_fine) t.reset_fine_digits();
                break;
            case EventType::TUI_ESC:
                vs.tui_num_active = false;
                vs.tui_num_buf[0] = '\0';
                t.cancel_split();
                break;
            case EventType::TUI_ENTER:
                vs.tui_num_active = false;
                vs.tui_num_buf[0] = '\0';
                t.commit_split();
                vs.oor_dismissed = false;
                app.refresh_rf_chain();
                break;
            default:
                break;
        }
        return;
    }

    // 5. Long-press SW1 toggles between Frequency View and Memory View!
    if (ev.type == EventType::SW_LONG && ev.button == 1) {
        t.adj_mode = AdjustmentMode::NORMAL;
        app.switch_screen(is_mem_view ? ScreenId::FREQ_VIEW : ScreenId::MEM_VIEW);
        return;
    }

    // 6. Normal Frequency View & Memory View controls
    if (is_mem_view) {
        switch (ev.type) {
            case EventType::ENCODER_STEP:
                if (app.memories.navigate(t, ev.delta)) {
                    vs.oor_dismissed = false;
                    app.refresh_rf_chain();
                }
                break;

            case EventType::SW_SHORT:
                if (ev.button == 1) { // MENU
                    app.enter_menu(ScreenId::MEM_VIEW);
                } else if (ev.button == 2) { // GROUP wheel
                    GroupWheelEntry entries[MemoryBank::MAX_GROUPS + 4];
                    int count = build_mem_view_group_wheel(app.memories, entries);
                    vs.group_wheel_idx  = find_active_group_wheel_idx(app.memories, entries, count);
                    vs.group_wheel_open = true;
                } else if (ev.button == 3) { // EDIT or SAVE..
                    if (!t.tx_locked()) {
                        int matched = app.memories.match_tuning(t);
                        if (matched >= 0) {
                            begin_mem_edit_screen(app, MemEditOrigin::EDIT_EXISTING, ScreenId::MEM_VIEW, matched);
                        } else {
                            begin_mem_edit_screen(app, MemEditOrigin::SAVE_FROM_MEM_VIEW, ScreenId::MEM_VIEW);
                        }
                    }
                } else if (ev.button == 4) { // TURN ON / TURN OFF
                    if (app.config.output_softkey_enabled()) {
                        t.output_on = !t.output_on;
                        vs.oor_dismissed = false;
                        app.refresh_rf_chain();
                    }
                } else if (ev.button == 5) {
                    t.zoom(-1);
                } else if (ev.button == 6) {
                    t.zoom(1);
                }
                break;

            default:
                break;
        }
    } else {
        // Frequency View
        switch (ev.type) {
            case EventType::ENCODER_STEP:
                if (t.in_trim_mode()) {
                    if (ev.mod_sw5 && ev.mod_sw6) {
                        t.reset_active_trim();
                    } else if (ev.mod_sw5 || ev.mod_sw6) {
                        t.adjust_trim(ev.delta * 100);
                    } else {
                        t.adjust_trim(ev.delta);
                    }
                } else {
                    t.tune(ev.delta);
                }
                vs.oor_dismissed = false;
                app.refresh_rf_chain();
                break;

            case EventType::CHORD_SW5_SW6:
                if (t.in_trim_mode()) {
                    t.reset_active_trim();
                    app.refresh_rf_chain();
                } else if (t.adj_mode == AdjustmentMode::FINE) {
                    t.reset_fine_digits();
                    app.refresh_rf_chain();
                }
                break;

            case EventType::SW_SHORT:
                if (ev.button == 1) { // MENU
                    app.enter_menu(ScreenId::FREQ_VIEW);
                } else if (ev.button == 2) {
                    if (t.in_trim_mode()) { // DONE: exit RIT/XIT popup
                        t.adj_mode = AdjustmentMode::NORMAL;
                    } else { // SPLIT
                        t.begin_split();
                    }
                } else if (ev.button == 3) { // RIT/XIT -> XIT -> RIT -> NORMAL
                    t.cycle_adjustment_mode();
                } else if (ev.button == 4) {
                    if (t.in_trim_mode()) { // ZERO: reset active trim to +0 Hz
                        t.reset_active_trim();
                        app.refresh_rf_chain();
                    } else if (app.config.output_softkey_enabled()) {
                        t.output_on = !t.output_on;
                        vs.oor_dismissed = false;
                        app.refresh_rf_chain();
                    } else if (!t.tx_locked()) { // SAVE.. quick shortcut when output softkey is disabled
                        begin_mem_edit_screen(app, MemEditOrigin::SAVE_FROM_MEM_VIEW, ScreenId::FREQ_VIEW);
                    }
                } else if (ev.button == 5) {
                    if (t.in_trim_mode()) {
                        t.adjust_trim(-100);
                        app.refresh_rf_chain();
                    } else {
                        t.zoom(-1);
                    }
                } else if (ev.button == 6) {
                    if (t.in_trim_mode()) {
                        t.adjust_trim(100);
                        app.refresh_rf_chain();
                    } else {
                        t.zoom(1);
                    }
                }
                break;

            case EventType::TUI_ENTER:
            case EventType::TUI_ESC:
                if (t.in_trim_mode()) {
                    t.adj_mode = AdjustmentMode::NORMAL;
                }
                break;

            case EventType::TUI_CHAR:
                if ((!t.tx_locked() || t.tx_tuning_ok) &&
                    std::isdigit(static_cast<unsigned char>(ev.ch))) {
                    vs.tui_num_active = true;
                    vs.tui_num_buf[0] = ev.ch;
                    vs.tui_num_buf[1] = '\0';
                }
                break;

            default:
                break;
        }
    }
}

void render_vfo_mem_tft(AppController& app, Graphics& gfx) {
    const bool is_mem_view = (app.screen() == ScreenId::MEM_VIEW);
    const ColorScheme& sc  = app.active_scheme();
    const TuningModel& t   = app.tuning;
    const VfoViewState& vs = app.vfo_view;

    gfx.fill(sc.background);

    // 1. Top Status Bar (x=0..207) + RF Output Status Dot & Label (x=208..255)
    gfx.rect_incl(0, 0, 207, 12, sc.banner_bg, true);
    char banner_txt[32]{};
    std::snprintf(banner_txt, sizeof(banner_txt), "POW: %c  LINE: %s",
                  power_to_char(t.power_level), t.line_tx ? "TX" : "RX");
    draw_string_center(gfx, smallwide_10, 0, 207, 11, banner_txt,
                       t.line_tx ? sc.tx : sc.banner_text, sc.banner_bg);

    bool rf_live = t.output_on && app.synth_status.in_range;
    gfx.fill_circle(216, 6, 4, rf_live ? sc.power_status_on : sc.power_status_off);
    draw_string(gfx, smallwide_10, 224, 11, rf_live ? "ON" : "OFF",
                rf_live ? sc.power_status_on : sc.secondary_text, sc.background);

    // 2. Overview Strip (x=8..247, y=38..43) + Main Zoomed Ruler (x=8..247, y=47..59)
    constexpr int RX0 = 8, RW = 240;
    gfx.fill_rect(RX0, 38, RW, 6, sc.scale_bg);
    for (int b = 0; b < t.band_count(); ++b) {
        int bx0 = map_freq_to_x(t.bands()[b].low_hz,  TuningModel::VIEW_MIN_HZ, TuningModel::VIEW_MAX_HZ, RX0, RW);
        int bx1 = map_freq_to_x(t.bands()[b].high_hz, TuningModel::VIEW_MIN_HZ, TuningModel::VIEW_MAX_HZ, RX0, RW);
        gfx.rect_incl(bx0, 38, bx1, 43, sc.scale_highlight, true);
    }
    gfx.rect(RX0, 38, RW, 6, sc.scale_border);
    if (t.zoom_level > 0) {
        int wx0 = map_freq_to_x(t.view_left_hz(),  TuningModel::VIEW_MIN_HZ, TuningModel::VIEW_MAX_HZ, RX0, RW);
        int wx1 = map_freq_to_x(t.view_right_hz(), TuningModel::VIEW_MIN_HZ, TuningModel::VIEW_MAX_HZ, RX0, RW);
        gfx.rect_incl(wx0, 37, wx1, 44, sc.accent, false);
    }
    int ov_cx = map_freq_to_x(t.rx_hz, TuningModel::VIEW_MIN_HZ, TuningModel::VIEW_MAX_HZ, RX0, RW);
    gfx.vline(ov_cx, 37, 8, sc.tuning_marker);

    // Main zoomed ruler
    int64_t v_left = t.view_left_hz();
    int64_t v_span = t.visible_span_hz();
    int64_t v_right = v_left + v_span;

    gfx.fill_rect(RX0, 47, RW, 13, sc.scale_bg);
    for (int b = 0; b < t.band_count(); ++b) {
        int64_t blo = std::max(v_left,  t.bands()[b].low_hz);
        int64_t bhi = std::min(v_right, t.bands()[b].high_hz);
        if (blo <= bhi) {
            int bx0 = map_freq_to_x(blo, v_left, v_span, RX0, RW);
            int bx1 = map_freq_to_x(bhi, v_left, v_span, RX0, RW);
            gfx.rect_incl(bx0, 48, bx1, 58, sc.scale_highlight, true);
        }
    }
    gfx.rect(RX0, 47, RW, 13, sc.scale_border);

    // Memory tick markers on ruler
    GroupFilter tick_filter = is_mem_view ? app.memories.active_filter : GroupFilter{ GroupFilterKind::ALL, 0 };
    for (int m = 0; m < MemoryBank::MAX_MEMORIES; ++m) {
        if (!app.memories.is_eligible(m, tick_filter)) continue;
        int64_t mrx = app.memories.slot(m).rx_hz;
        if (mrx >= v_left && mrx <= v_right) {
            int mx = map_freq_to_x(mrx, v_left, v_span, RX0, RW);
            gfx.vline(mx, 50, 9, sc.memory_marker);
        }
    }

    // Ruler edge labels
    char left_lbl[16]{}, right_lbl[16]{};
    ui::format_ruler_edge(v_left,  left_lbl,  sizeof(left_lbl));
    ui::format_ruler_edge(v_right, right_lbl, sizeof(right_lbl));
    draw_5x7_string(gfx, RX0 + 3, 50, left_lbl, sc.scale_text);
    draw_5x7_string(gfx, RX0 + RW - 3 - measure_5x7(right_lbl), 50, right_lbl, sc.scale_text);

    // Main cursor marker
    if (t.rx_hz >= v_left && t.rx_hz <= v_right) {
        int cx = map_freq_to_x(t.rx_hz, v_left, v_span, RX0, RW);
        gfx.vline(cx, 47, 13, sc.tuning_marker);
    }

    // 3. Main Frequency / Memory Readout Area + Right Sidebar
    int matched_mem = app.memories.match_tuning(t);

    if (is_mem_view) {
        // Left slot badge (x=6..48, y=16..36)
        gfx.rect_incl(6, 16, 48, 36, sc.scale_bg, true);
        gfx.rect_incl(6, 16, 48, 36, sc.scale_border, false);
        char slot_str[16]{};
        if (matched_mem >= 0) std::snprintf(slot_str, sizeof(slot_str), "#%03d", matched_mem);
        else                  std::strcpy(slot_str, "#---");
        draw_string_center(gfx, barlow_semicondensed_medium_15, 6, 48, 31, slot_str, sc.banner_text, sc.scale_bg);

        // Per requirements line 200: show description in normal font ONLY when matched, non-empty, AND in RX!
        // During TX (line_tx == true), ALWAYS show effective TX frequency in narrower font!
        bool show_desc = (!t.line_tx && matched_mem >= 0 && app.memories.slot(matched_mem).desc[0] != '\0');
        if (show_desc) {
            draw_string_right(gfx, inconsolata_bold_22, 250, 35,
                              app.memories.slot(matched_mem).desc, sc.frequency, sc.background);
        } else {
            draw_freq_readout(gfx, sc, inconsolata_70_bold_22, 52, 250, true,
                              t.effective_operating_hz(), 0, false, false, false);
        }

        ui::draw_encoder_sidebar(gfx, sc, app.knob_phase(), "MEM", "BTN:", "ZOOM", t.line_tx);
    } else {
        bool dim_main = t.in_trim_mode() || t.split_edit;
        bool show_hi  = !dim_main && (!t.tx_locked() || t.tx_tuning_ok);
        draw_freq_readout(gfx, sc, inconsolata_bold_22, 2, 252, false,
                          t.effective_operating_hz(),
                          t.step_size_hz(),
                          t.adj_mode == AdjustmentMode::FINE,
                          show_hi, dim_main);

        if (t.split_edit) {
            const char* st_lbl = t.cand_fine ? "1Hz" : TuningModel::ZOOM_LEVELS[t.cand_zoom].short_label;
            ui::draw_encoder_sidebar(gfx, sc, app.knob_phase(), "FREQ", "STEP", st_lbl, t.line_tx);
        } else if (t.in_trim_mode()) {
            ui::draw_encoder_sidebar(gfx, sc, app.knob_phase(), "TRIM", "100", "Hz", t.line_tx);
        } else if (t.adj_mode == AdjustmentMode::FINE) {
            ui::draw_encoder_sidebar(gfx, sc, app.knob_phase(), "FREQ", "FINE", "1Hz", t.line_tx);
        } else {
            ui::draw_encoder_sidebar(gfx, sc, app.knob_phase(), "FREQ", "STEP",
                                     TuningModel::ZOOM_LEVELS[t.zoom_level].short_label, t.line_tx);
        }
    }

    // 4. Overlay Popups & Softkey Bar
    if (vs.out_of_range_popup) {
        ui::draw_modal_popup(gfx, sc, 24, 15, 232, 58, "HW LIMIT / OUT OF RANGE", "SEE PROFILE + CONFIG MENU", true);
        const char* labels[4] = { "", "", "IF PROF.", "OK" };
        const bool  hi[4]     = { false, false, true, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
        return;
    }

    if (is_mem_view && vs.group_wheel_open) {
        GroupWheelEntry entries[MemoryBank::MAX_GROUPS + 4];
        int count = build_mem_view_group_wheel(app.memories, entries);
        int idx   = std::clamp(vs.group_wheel_idx, 0, count - 1);
        const char* prev_s = (idx > 0)         ? entries[idx - 1].label : nullptr;
        const char* curr_s = entries[idx].label;
        const char* next_s = (idx + 1 < count) ? entries[idx + 1].label : nullptr;

        ui::draw_3row_wheel(gfx, sc, 27, 3, 226, 61, true, prev_s, curr_s, next_s, true);

        const char* labels[4] = { "CANCEL", "OK", "", "" };
        const bool  hi[4]     = { false, true, false, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
        return;
    }

    if (!is_mem_view && t.split_edit) {
        // Split Edit Popup (x=3..252, y=14..62)
        gfx.rect_incl(3, 14, 252, 62, sc.scale_bg, true);
        gfx.rect_incl(3, 14, 252, 62, sc.button_indicator_bg, false);
        draw_string_center(gfx, barlow_semicondensed_medium_15, 4, 251, 28,
                           "TX SPLIT FREQ / MODE", sc.banner_text, sc.scale_bg);

        char tx_num[24]{};
        ui::format_freq_spaced(t.cand_tx_hz, tx_num, sizeof(tx_num), false);
        int64_t cand_step = t.cand_fine ? 1LL : TuningModel::ZOOM_LEVELS[t.cand_zoom].step_hz;
        int pow10 = 0;
        for (int64_t s = cand_step; s >= 10LL; s /= 10LL) ++pow10;
        int hi_start = -1, hi_end = -1;
        if (!t.tx_locked()) {
            ui::find_step_digit_span(tx_num, pow10, t.cand_fine ? 2 : 1, hi_start, hi_end);
        }

        int num_w = measure_string(dejavu_sans_bold_12, tx_num);
        int mhz_w = measure_string(dejavu_sans_bold_12, " MHz");
        int fx = 4 + (248 - (num_w + mhz_w)) / 2;
        ui::draw_aa_with_cursor(gfx, dejavu_sans_bold_12, fx, 44, tx_num,
                                sc.frequency, sc.scale_bg,
                                hi_start, hi_end, sc.scale_bg, sc.frequency,
                                31, 45);
        draw_string(gfx, dejavu_sans_bold_12, fx + num_w, 44, " MHz", sc.secondary_text, sc.scale_bg);

        if (t.tx_locked()) {
            draw_string_center(gfx, smallwide_10, 4, 251, 59,
                               "TX ACTIVE - WAIT FOR RX", sc.tx_wait_text, sc.scale_bg);
        } else {
            int64_t diff = t.cand_tx_hz - t.rx_hz;
            const char* m_str = (t.cand_mode == SplitMode::OFF) ? "OFF" :
                                (t.cand_mode == SplitMode::LINKED ? "LINKED" : "INDEP");
            char diff_str[28]{};
            char sign = (diff < 0) ? '-' : '+';
            int64_t ad = std::llabs(diff);
            if (ad < 1000000LL) {
                std::snprintf(diff_str, sizeof(diff_str), "%c%lld.%03lld kHz",
                              sign, static_cast<long long>(ad / 1000LL), static_cast<long long>(ad % 1000LL));
            } else {
                std::snprintf(diff_str, sizeof(diff_str), "%c%lld.%06lld MHz",
                              sign, static_cast<long long>(ad / 1000000LL), static_cast<long long>(ad % 1000000LL));
            }
            int mw = measure_string(smallwide_10, m_str);
            int dw = measure_string(smallwide_10, diff_str);
            int tot_w = mw + 12 + dw;
            int dx = 4 + (248 - tot_w) / 2;
            dx = draw_string(gfx, smallwide_10, dx, 59, m_str, sc.secondary_text, sc.scale_bg) + 3;
            gfx.line(dx, 58, dx + 3, 51, sc.secondary_text);
            gfx.line(dx + 3, 51, dx + 6, 58, sc.secondary_text);
            gfx.hline(dx, 58, 7, sc.secondary_text);
            draw_string(gfx, smallwide_10, dx + 9, 59, diff_str, sc.secondary_text, sc.scale_bg);
        }

        bool show_ok_icon = (t.cand_mode != SplitMode::OFF);
        const char* labels[4] = { "BACK", show_ok_icon ? "" : "OK", "", "MODE" };
        const bool  hi[4]     = { false, !t.tx_locked(), false, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
        if (show_ok_icon) {
            uint16_t ok_bg = !t.tx_locked() ? sc.button_indicator_bg   : sc.button_bg;
            uint16_t ok_fg = !t.tx_locked() ? sc.button_indicator_text : sc.button_text;
            int ok_w  = measure_string(barlow_semicondensed_medium_15, "OK");
            int sep   = (t.cand_mode == SplitMode::LINKED) ? 7 : 12;
            int cir_w = 11 + sep;
            int tot_w = ok_w + 4 + cir_w;
            int sx    = 72 + (69 - tot_w) / 2;
            draw_string(gfx, barlow_semicondensed_medium_15, sx, 75, "OK", ok_fg, ok_bg);
            ui::draw_split_circles(gfx, sx + ok_w + 4, 64, t.cand_mode, ok_fg, ok_bg);
        }
        return;
    }

    if (!is_mem_view && t.in_trim_mode()) {
        // RIT / XIT Trim Popup (x=126..229, y=34..62)
        gfx.rect_incl(126, 34, 229, 62, sc.scale_bg, true);
        gfx.rect_incl(126, 34, 229, 62, sc.button_indicator_bg, false);
        const char* ttl = (t.adj_mode == AdjustmentMode::RIT) ? "RX TRIM" : "TX TRIM";
        int32_t val = (t.adj_mode == AdjustmentMode::RIT) ? t.rit_hz : t.xit_hz;
        draw_string_center(gfx, smallwide_10, 127, 228, 45, ttl, sc.banner_text, sc.scale_bg);

        char val_str[24]{};
        char sign = (val < 0) ? '-' : '+';
        int av = static_cast<int>(std::abs(val));
        std::snprintf(val_str, sizeof(val_str), "%c%d %03d Hz", sign, av / 1000, av % 1000);
        draw_string_center(gfx, dejavu_sans_bold_12, 127, 228, 59, val_str, sc.frequency, sc.scale_bg);
    }

    // 5. Standard Bottom Softkeys
    const char* out_lbl = "";
    if (app.config.output_softkey_enabled()) {
        out_lbl = t.output_on ? "TURN OFF" : "TURN ON";
    }

    if (is_mem_view) {
        const char* grp_lbl = "GROUP";
        bool grp_hi = false;
        if (app.memories.active_filter.kind == GroupFilterKind::UNGROUPED) {
            grp_lbl = "UNGROUPED";
            grp_hi  = true;
        } else if (app.memories.active_filter.kind == GroupFilterKind::GROUP_ID) {
            int gid = app.memories.active_filter.group_id;
            if (app.memories.group(gid).active) {
                grp_lbl = app.memories.group(gid).name;
                grp_hi  = true;
            }
        }

        static const int WIDE_SW2_EDGES[5] = { 0, 65, 155, 219, 284 };
        const int* edges = (std::strlen(grp_lbl) > 5) ? WIDE_SW2_EDGES : nullptr;

        const char* sw3_lbl = (matched_mem >= 0) ? "EDIT" : "SAVE..";
        const char* labels[4] = { "MENU", grp_lbl, sw3_lbl, out_lbl };
        const bool  hi[4]     = { false, grp_hi, false, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi, edges);
    } else {
        bool in_trim   = t.in_trim_mode();
        bool has_split = !in_trim && (t.split_mode != SplitMode::OFF);
        bool has_trims = (t.rit_hz != 0 || t.xit_hz != 0);

        static const int TRIM_EDGES[5] = { 0, 71, 136, 213, 284 };
        const int* edges = (in_trim || has_trims) ? TRIM_EDGES : nullptr;

        const char* sw2_lbl = in_trim ? "DONE" : (has_split ? "" : "SPLIT");
        const char* sw3_lbl = (in_trim || has_trims) ? "" : "RIT/XIT";
        const char* sw4_lbl = in_trim ? "ZERO" : (app.config.output_softkey_enabled() ? out_lbl : "SAVE..");

        const char* labels[4] = {
            "MENU",
            sw2_lbl,
            sw3_lbl,
            sw4_lbl
        };
        const bool hi[4] = { false, false, false, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi, edges);

        // Custom SW2 content when split is active: left-shifted "SPLIT" + overlapping circles
        if (has_split) {
            int b2 = edges ? edges[2] : 142;
            draw_string_center(gfx, barlow_semicondensed_medium_15, 71, b2 - 25, 75, "SPLIT",
                               sc.button_text, sc.button_bg);
            ui::draw_split_circles(gfx, b2 - 25, 63, t.split_mode, sc.button_indicator_bg, sc.button_bg);
        }

        // Custom SW3 content matching rit_xit_popup_entered.png and example_rit_set.png
        if (in_trim) {
            int a = 136, b = 213;
            int w_rit = measure_string(barlow_semicondensed_medium_15, "RIT");
            int w_xit = measure_string(barlow_semicondensed_medium_15, "XIT");
            int total_w = (w_rit + 11) + (w_xit + 11) + 2;
            int xx = a + (b - a - total_w) / 2;

            struct TrimSub { const char* lbl; int tw; bool sel; int32_t hz; };
            TrimSub subs[2] = {
                { "RIT", w_rit, t.adj_mode == AdjustmentMode::RIT, t.rit_hz },
                { "XIT", w_xit, t.adj_mode == AdjustmentMode::XIT, t.xit_hz }
            };
            for (int k = 0; k < 2; ++k) {
                uint16_t fg = subs[k].sel ? sc.button_indicator_text : sc.button_text;
                uint16_t bb = subs[k].sel ? sc.button_indicator_bg   : sc.button_bg;
                if (subs[k].sel) {
                    gfx.rect_incl(xx, 64, xx + subs[k].tw, 74, bb, true);
                }
                draw_string(gfx, barlow_semicondensed_medium_15, xx, 74, subs[k].lbl, fg, bb);
                int ix = xx + subs[k].tw + 2;
                uint16_t sq_col = subs[k].sel ? sc.button_indicator_bg : sc.button_text;
                gfx.rect_incl(ix, 65, ix + 7, 72, sq_col, subs[k].hz != 0);
                xx += (subs[k].tw + 11) + 2;
            }
        } else if (has_trims) {
            int a = 136, b = 213;
            int ix = b - 21;
            gfx.rect_incl(ix,      65, ix + 7,  72, sc.button_text, t.rit_hz != 0);
            gfx.rect_incl(ix + 10, 65, ix + 17, 72, sc.button_text, t.xit_hz != 0);
            draw_string_center(gfx, barlow_semicondensed_medium_15, a, ix - 1, 75, "RIT/XIT",
                               sc.button_text, sc.button_bg);
        }
    }
}

} // namespace vfo
