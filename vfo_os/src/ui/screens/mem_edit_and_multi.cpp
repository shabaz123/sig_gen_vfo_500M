#include "ui/app_state.h"
#include "ui/ui_widgets.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>

namespace vfo {

namespace {

constexpr int64_t EDIT_FREQ_STEPS[8] = {
    10000000LL, 1000000LL, 100000LL, 10000LL, 1000LL, 100LL, 10LL, 1LL
};
constexpr const char* EDIT_FREQ_STEP_LABELS[8] = {
    "10M", "1M", "100k", "10k", "1k", "100", "10", "1Hz"
};

enum class MeField : uint8_t {
    NUMBER = 0,
    DESC,
    GROUPS,
    TX,
    SPLIT,
    POWER,
    RX,
    RIT,
    XIT
};

// Page 0: [number, description, groups] (in EDIT_EXISTING mode, number cannot be focused -> starts at 1)
// Page 1: [tx, split, power, rx, rit, xit, tx] (matching mem_save_edit_screen_mockup.py!)
constexpr MeField PAGE0_FIELDS[3] = { MeField::NUMBER, MeField::DESC, MeField::GROUPS };
constexpr MeField PAGE1_FIELDS[7] = {
    MeField::TX, MeField::SPLIT, MeField::POWER, MeField::RX, MeField::RIT, MeField::XIT, MeField::TX
};

MeField active_me_field(const MemEditState& me) {
    if (me.page == 0) return PAGE0_FIELDS[std::clamp(me.focus_idx, 0, 2)];
    return PAGE1_FIELDS[std::clamp(me.focus_idx, 0, 6)];
}

constexpr MeField TUI_ME_FIELD_ORDER[9] = {
    MeField::NUMBER, MeField::DESC, MeField::GROUPS,
    MeField::RX, MeField::TX, MeField::SPLIT,
    MeField::POWER, MeField::RIT, MeField::XIT
};

void set_mem_edit_focus(MemEditState& me, MeField target) {
    switch (target) {
        case MeField::NUMBER: me.page = 0; me.focus_idx = 0; break;
        case MeField::DESC:   me.page = 0; me.focus_idx = 1; break;
        case MeField::GROUPS: me.page = 0; me.focus_idx = 2; break;
        case MeField::TX:     me.page = 1; me.focus_idx = 0; break;
        case MeField::SPLIT:  me.page = 1; me.focus_idx = 1; break;
        case MeField::POWER:  me.page = 1; me.focus_idx = 2; break;
        case MeField::RX:     me.page = 1; me.focus_idx = 3; break;
        case MeField::RIT:    me.page = 1; me.focus_idx = 4; break;
        case MeField::XIT:    me.page = 1; me.focus_idx = 5; break;
    }
}

void step_mem_edit_focus_tui(MemEditState& me, int delta) {
    MeField cur = active_me_field(me);
    int cur_i = 0;
    for (int i = 0; i < 9; ++i) {
        if (TUI_ME_FIELD_ORDER[i] == cur) { cur_i = i; break; }
    }
    int min_i = (me.origin == MemEditOrigin::EDIT_EXISTING) ? 1 : 0;
    int next_i = std::clamp(cur_i + delta, min_i, 8);
    set_mem_edit_focus(me, TUI_ME_FIELD_ORDER[next_i]);
}

const char* me_field_short_name(MeField f) {
    switch (f) {
        case MeField::NUMBER: return "EDIT #";
        case MeField::DESC:   return "EDIT DESC";
        case MeField::GROUPS: return "EDIT GRP";
        case MeField::TX:     return "EDIT TX";
        case MeField::SPLIT:  return "EDIT SPL";
        case MeField::POWER:  return "EDIT POW";
        case MeField::RX:     return "EDIT RX";
        case MeField::RIT:    return "EDIT RIT";
        case MeField::XIT:    return "EDIT XIT";
    }
    return "EDIT";
}

int count_checked_bits(uint32_t mask) {
    int c = 0;
    for (int i = 0; i < 32; ++i) {
        if (mask & (1UL << i)) ++c;
    }
    return c;
}

int build_edit_group_wheel(const MemoryBank& bank, int out_ids[MemoryBank::MAX_GROUPS + 1]) {
    int gids[MemoryBank::MAX_GROUPS];
    int gn = bank.sorted_group_ids(gids);
    int n = 0;
    for (int i = 0; i < gn; ++i) out_ids[n++] = gids[i];
    if (gn < MemoryBank::MAX_GROUPS) {
        out_ids[n++] = -1; // -1 represents "+ NEW"
    }
    return n;
}

} // namespace

// ============================================================================
// MEMORY SAVE / EDIT / COPY / CREATE (M+)
// ============================================================================

void begin_mem_edit_screen(AppController& app, MemEditOrigin origin, ScreenId ret_scr, int slot_num) {
    MemEditState& me = app.mem_edit;
    me = MemEditState{};
    me.origin        = origin;
    me.return_screen = ret_scr;
    me.page          = 0;
    me.editing_field = false;
    me.step_idx      = 5; // 100 Hz

    if (origin == MemEditOrigin::EDIT_EXISTING) {
        me.slot_number = std::clamp(slot_num, 0, MemoryBank::MAX_MEMORIES - 1);
        me.draft       = app.memories.slot(me.slot_number);
        me.draft.valid = true;
        me.saved_tx_hz = me.draft.tx_hz;
        me.focus_idx   = 1; // Slot number cannot be edited in EDIT mode -> focus description!
    } else if (origin == MemEditOrigin::COPY_FROM_BROWSER) {
        int free_s = app.memories.lowest_free_slot(0);
        me.slot_number = (free_s >= 0) ? free_s : slot_num;
        me.draft       = app.memories.slot(slot_num);
        me.draft.valid = true;
        me.saved_tx_hz = me.draft.tx_hz;
        me.focus_idx   = 0; // Focus new slot # so user can review/change destination
    } else if (origin == MemEditOrigin::CREATE_M_PLUS) {
        int free_s = app.memories.lowest_free_slot(0);
        me.slot_number = (free_s >= 0) ? free_s : 0;
        app.memories.prepare_mplus_defaults(app.tuning, me.draft, me.mplus_cursor_hint);
        me.saved_tx_hz = me.draft.tx_hz;
        me.focus_idx   = 1; // Focus description
    } else {
        // SAVE_FROM_MEM_VIEW
        int free_s = app.memories.lowest_free_slot(0);
        me.slot_number = (free_s >= 0) ? free_s : 0;
        me.draft.valid       = true;
        me.draft.rx_hz       = app.tuning.rx_hz;
        me.draft.tx_hz       = app.tuning.tx_hz;
        me.draft.rit_hz      = static_cast<int16_t>(app.tuning.rit_hz);
        me.draft.xit_hz      = static_cast<int16_t>(app.tuning.xit_hz);
        me.draft.power       = app.tuning.power_level;
        me.draft.split       = app.tuning.split_mode;
        me.draft.tuning_step = static_cast<uint8_t>(app.tuning.zoom_level);
        me.draft.groups      = 0;
        if (app.memories.active_filter.kind == GroupFilterKind::GROUP_ID) {
            me.draft.groups = (1UL << app.memories.active_filter.group_id);
        }
        app.memories.generate_auto_word_desc(app.next_rng(), me.draft.desc);
        me.saved_tx_hz = me.draft.tx_hz;
        me.focus_idx   = 1;
    }

    app.switch_screen(ScreenId::MEM_EDIT);
}

void handle_mem_edit_event(AppController& app, const UiEvent& ev) {
    MemEditState& me = app.mem_edit;
    MeField f = active_me_field(me);

    if (!me.editing_field) {
        // Review Mode
        int min_f = (me.page == 0 && me.origin == MemEditOrigin::EDIT_EXISTING) ? 1 : 0;
        int max_f = (me.page == 0) ? 2 : 6;

        if (ev.type == EventType::ENCODER_STEP) {
            if (ev.from_tui) {
                step_mem_edit_focus_tui(me, static_cast<int>(ev.delta));
            } else {
                me.focus_idx = std::clamp(me.focus_idx + static_cast<int>(ev.delta), min_f, max_f);
            }
        } else if (ev.type == EventType::SW_SHORT) {
            if (ev.button == 1) { // CANCEL
                app.switch_screen(me.return_screen);
            } else if (ev.button == 2 || ev.button == 7) { // EDIT <FIELD>
                if (f == MeField::TX && me.draft.split == SplitMode::OFF) {
                    return; // TX cannot be edited directly when NSP (No Split)
                }
                if (f == MeField::DESC) {
                    char ttl[28]{};
                    std::snprintf(ttl, sizeof(ttl), "MEM %03d: DESC", me.slot_number);
                    int cur_hint = (me.origin == MemEditOrigin::CREATE_M_PLUS) ? me.mplus_cursor_hint : -1;
                    app.open_text_entry(ttl, me.draft.desc, ScreenId::MEM_EDIT,
                                        TextEntryPurpose::MEM_EDIT_DESC, cur_hint);
                    me.mplus_cursor_hint = -1;
                } else if (f == MeField::GROUPS && app.memories.group_count() == 0) {
                    // 0 groups exist -> jump straight to creating a group
                    app.open_text_entry("NEW: GROUP", "", ScreenId::MEM_EDIT,
                                        TextEntryPurpose::MEM_EDIT_NEW_GROUP);
                } else {
                    me.field_backup  = me.draft;
                    me.slot_backup   = me.slot_number;
                    me.editing_field = true;
                }
            } else if (ev.button == 3) {
                if (f == MeField::GROUPS && app.memories.group_count() == 0) {
                    app.open_text_entry("NEW: GROUP", "", ScreenId::MEM_EDIT,
                                        TextEntryPurpose::MEM_EDIT_NEW_GROUP);
                    return;
                }
                // SAVE / OVERWR commit!
                if (me.draft.split == SplitMode::OFF) {
                    me.draft.tx_hz = me.draft.rx_hz;
                } else if (me.draft.split == SplitMode::LINKED && me.draft.tx_hz == me.draft.rx_hz) {
                    me.draft.split = SplitMode::OFF;
                }
                app.memories.write_slot(me.slot_number, me.draft);
                app.memories.selected_slot = me.slot_number;
                if (me.origin == MemEditOrigin::CREATE_M_PLUS) {
                    app.memories.record_mplus_created(me.draft);
                }
                app.commit_single_memory(me.slot_number);
                app.switch_screen(me.return_screen);
            } else if (ev.button == 4) { // PAGE toggle (0 <-> 1)
                me.page = 1 - me.page;
                if (me.page == 0) {
                    me.focus_idx = (me.origin == MemEditOrigin::EDIT_EXISTING) ? 1 : 0;
                } else {
                    me.focus_idx = 3; // Focus RX on Page 1
                }
            }
        } else if (ev.type == EventType::TUI_ENTER) {
            UiEvent ed_ev{}; ed_ev.type = EventType::SW_SHORT; ed_ev.button = 2; ed_ev.from_tui = ev.from_tui;
            handle_mem_edit_event(app, ed_ev);
        } else if (ev.type == EventType::TUI_ESC) {
            app.switch_screen(me.return_screen);
        }
        return;
    }

    // Active Field Editing Mode
    int g_wheel[MemoryBank::MAX_GROUPS + 1];
    int g_count = build_edit_group_wheel(app.memories, g_wheel);

    switch (ev.type) {
        case EventType::ENCODER_STEP: {
            int d = ev.delta;
            if (f == MeField::NUMBER) {
                int step = (ev.mod_sw5 || ev.mod_sw6) ? 100 : 1;
                me.slot_number = std::clamp(me.slot_number + d * step, 0, MemoryBank::MAX_MEMORIES - 1);
            } else if (f == MeField::GROUPS) {
                me.group_wheel_idx = std::clamp(me.group_wheel_idx + d, 0, std::max(0, g_count - 1));
            } else if (f == MeField::POWER) {
                int p = std::clamp(static_cast<int>(me.draft.power) + d, 0, 2);
                me.draft.power = static_cast<PowerLevel>(p);
            } else if (f == MeField::SPLIT) {
                int sp = std::clamp(static_cast<int>(me.draft.split) + d, 0, 2);
                SplitMode next_sp = static_cast<SplitMode>(sp);
                if (next_sp == SplitMode::OFF && me.draft.split != SplitMode::OFF) {
                    me.saved_tx_hz = me.draft.tx_hz;
                    me.draft.tx_hz = me.draft.rx_hz;
                } else if (next_sp != SplitMode::OFF && me.draft.split == SplitMode::OFF) {
                    me.draft.tx_hz = me.saved_tx_hz;
                }
                me.draft.split = next_sp;
            } else if (f == MeField::RX) {
                int dir = (d >= 0) ? 1 : -1;
                int64_t next_rx = app.tuning.snap_to_bands(me.draft.rx_hz + d * EDIT_FREQ_STEPS[me.step_idx], dir);
                if (me.draft.split == SplitMode::LINKED) {
                    int64_t delta = me.draft.tx_hz - me.draft.rx_hz;
                    if (app.tuning.is_in_bands(next_rx + delta)) {
                        me.draft.rx_hz = next_rx;
                        me.draft.tx_hz = next_rx + delta;
                    }
                } else {
                    me.draft.rx_hz = next_rx;
                    if (me.draft.split == SplitMode::OFF) me.draft.tx_hz = next_rx;
                }
            } else if (f == MeField::TX) {
                int dir = (d >= 0) ? 1 : -1;
                me.draft.tx_hz = app.tuning.snap_to_bands(me.draft.tx_hz + d * EDIT_FREQ_STEPS[me.step_idx], dir);
            } else if (f == MeField::RIT || f == MeField::XIT) {
                int step = (ev.mod_sw5 || ev.mod_sw6) ? 100 : 1;
                int16_t& target = (f == MeField::RIT) ? me.draft.rit_hz : me.draft.xit_hz;
                target = static_cast<int16_t>(std::clamp<int>(target + d * step, -10000, 10000));
            }
            break;
        }

        case EventType::CHORD_SW5_SW6:
            if (f == MeField::RIT)      me.draft.rit_hz = 0;
            else if (f == MeField::XIT) me.draft.xit_hz = 0;
            break;

        case EventType::SW_SHORT:
            if (ev.button == 1) { // CANCEL field edit
                me.draft         = me.field_backup;
                me.slot_number   = me.slot_backup;
                me.editing_field = false;
            } else if (ev.button == 2 || (ev.button == 7 && f != MeField::GROUPS)) { // DONE
                me.editing_field = false;
            } else if (ev.button == 3 || (ev.button == 7 && f == MeField::GROUPS)) {
                if (f == MeField::GROUPS && g_count > 0) {
                    int sel_gid = g_wheel[std::clamp(me.group_wheel_idx, 0, g_count - 1)];
                    if (sel_gid < 0) { // "+ NEW"
                        app.open_text_entry("NEW: GROUP", "", ScreenId::MEM_EDIT,
                                            TextEntryPurpose::MEM_EDIT_NEW_GROUP);
                    } else {
                        me.draft.groups ^= (1UL << sel_gid);
                    }
                }
            } else if (ev.button == 5 || ev.button == 6) {
                int dir = (ev.button == 6) ? 1 : -1;
                if (f == MeField::NUMBER) {
                    me.slot_number = std::clamp(me.slot_number + dir * 100, 0, MemoryBank::MAX_MEMORIES - 1);
                } else if (f == MeField::RX || f == MeField::TX) {
                    me.step_idx = std::clamp(me.step_idx + dir, 0, 7);
                } else if (f == MeField::RIT || f == MeField::XIT) {
                    int16_t& target = (f == MeField::RIT) ? me.draft.rit_hz : me.draft.xit_hz;
                    target = static_cast<int16_t>(std::clamp<int>(target + dir * 100, -10000, 10000));
                } else if (f == MeField::POWER) {
                    me.draft.power = static_cast<PowerLevel>(std::clamp(static_cast<int>(me.draft.power) + dir, 0, 2));
                } else if (f == MeField::SPLIT) {
                    UiEvent step_ev{}; step_ev.type = EventType::ENCODER_STEP; step_ev.delta = static_cast<int16_t>(dir);
                    handle_mem_edit_event(app, step_ev);
                }
            }
            break;

        case EventType::TUI_ENTER:
            me.editing_field = false;
            break;

        case EventType::TUI_ESC:
            me.draft         = me.field_backup;
            me.slot_number   = me.slot_backup;
            me.editing_field = false;
            break;

        default:
            break;
    }
}

void render_mem_edit_tft(AppController& app, Graphics& gfx) {
    const ColorScheme& sc = app.active_scheme();
    const MemEditState& me = app.mem_edit;
    MeField f = active_me_field(me);

    gfx.fill(sc.background);

    // Top Banner
    char banner_l[32]{};
    if (!me.editing_field) {
        std::strcpy(banner_l, (me.origin == MemEditOrigin::EDIT_EXISTING) ? "EDIT: REVIEW FIELDS" : "SAVE: REVIEW FIELDS");
    } else if (f == MeField::GROUPS) {
        std::snprintf(banner_l, sizeof(banner_l), "SELECT GROUPS (%d)", count_checked_bits(me.draft.groups));
    } else {
        std::snprintf(banner_l, sizeof(banner_l), "%s", me_field_short_name(f));
    }
    ui::draw_top_banner(gfx, sc, banner_l);

    // Sidebar
    const char* sb_top = "SEL";
    const char* sb_b1  = nullptr;
    const char* sb_b2  = nullptr;
    if (me.editing_field) {
        if (f == MeField::RX || f == MeField::TX) {
            sb_top = "FREQ";
            sb_b1  = "STEP";
            sb_b2  = EDIT_FREQ_STEP_LABELS[me.step_idx];
        } else if (f == MeField::RIT || f == MeField::XIT) {
            sb_top = "TRIM";
            sb_b1  = "STEP";
            sb_b2  = "100";
        } else if (f == MeField::NUMBER) {
            sb_top = "#";
            sb_b1  = "STEP";
            sb_b2  = "100";
        } else {
            sb_top = "#";
        }
    }
    ui::draw_encoder_sidebar(gfx, sc, app.knob_phase(), sb_top, sb_b1, sb_b2, app.tuning.line_tx);

    if (me.page == 0) {
        // Page 0: Mem #, Description, Groups Wheel
        bool f_num  = (f == MeField::NUMBER);
        bool f_desc = (f == MeField::DESC);
        bool f_grp  = (f == MeField::GROUPS);

        uint16_t bb_num = ui::draw_focus_box(gfx, sc, 4, 15, 52, 34, f_num, me.editing_field);
        uint16_t fg_num = ui::focus_field_color(sc, f_num, me.editing_field);
        draw_string(gfx, barlow_semicondensed_medium_15, 7, 30, "#", fg_num, bb_num);
        char num_s[8]{};
        std::snprintf(num_s, sizeof(num_s), "%03d", me.slot_number);
        if (f_num && me.editing_field) {
            gfx.rect_incl(18, 17, 49, 32, sc.field_digit_bg, true);
            draw_string_center(gfx, barlow_semicondensed_medium_15, 18, 49, 30, num_s,
                               sc.field_digit_text, sc.field_digit_bg);
        } else {
            draw_string_center(gfx, barlow_semicondensed_medium_15, 18, 49, 30, num_s, fg_num, bb_num);
        }

        bool slot_in_use = (me.origin != MemEditOrigin::EDIT_EXISTING) && app.memories.slot(me.slot_number).valid;
        if (slot_in_use) {
            draw_string(gfx, smallwide_10, 56, 29, "IN USE",
                        me.editing_field ? sc.field_dimmed : sc.accent, sc.background);
        }

        uint16_t bb_desc = ui::draw_focus_box(gfx, sc, 4, 37, 121, 61, f_desc, me.editing_field);
        const char* d_str = (me.draft.desc[0] != '\0') ? me.draft.desc : "----------";
        draw_string_center(gfx, barlow_semicondensed_medium_15, 5, 120, 55, d_str,
                           ui::focus_field_color(sc, f_desc, me.editing_field), bb_desc);

        // Groups checklist box (x=125..253, y=15..61)
        uint16_t bb_grp = ui::draw_focus_box(gfx, sc, 125, 15, 253, 61, f_grp, me.editing_field);
        if (app.memories.group_count() == 0) {
            draw_string_center(gfx, barlow_semicondensed_medium_15, 126, 252, 43, "NO GROUPS",
                               ui::focus_field_color(sc, f_grp, me.editing_field), bb_grp);
        } else {
            int g_wheel[MemoryBank::MAX_GROUPS + 1];
            int g_count = build_edit_group_wheel(app.memories, g_wheel);
            int idx = std::clamp(me.group_wheel_idx, 0, g_count - 1);
            uint16_t nb_fg = ui::blend_rgb565_weight(sc.field_idle, bb_grp, 96);

            gfx.set_clip(127, 16, 251, 60);
            for (int off = -1; off <= 1; ++off) {
                int k = idx + off;
                if (k < 0 || k >= g_count) continue;
                int row_base = 44 + off * 18;
                int gid = g_wheel[k];
                uint16_t fg = (off == 0) ? ui::focus_field_color(sc, f_grp, me.editing_field) : nb_fg;
                if (gid < 0) {
                    draw_string(gfx, barlow_semicondensed_medium_15, 144, row_base, "+ NEW", fg, bb_grp, true);
                } else {
                    int cy = row_base - 10;
                    gfx.rect_incl(130, cy, 138, cy + 8, fg, false);
                    if (me.draft.groups & (1UL << gid)) {
                        uint16_t tick_c = (off == 0 && f_grp && me.editing_field) ? sc.power_status_on : fg;
                        gfx.rect_incl(132, cy + 2, 136, cy + 6, tick_c, true);
                    }
                    draw_string(gfx, barlow_semicondensed_medium_15, 143, row_base,
                                app.memories.group(gid).name, fg, bb_grp, true);
                }
            }
            gfx.reset_clip();
        }
    } else {
        // Page 1: Power, Split, RX, TX, RIT, XIT
        bool f_pwr = (f == MeField::POWER);
        bool f_spl = (f == MeField::SPLIT);
        bool f_rx  = (f == MeField::RX);
        bool f_tx  = (f == MeField::TX);
        bool f_rit = (f == MeField::RIT);
        bool f_xit = (f == MeField::XIT);

        // Power box (2..30, 15..38)
        uint16_t bb_pwr = ui::draw_focus_box(gfx, sc, 2, 15, 30, 38, f_pwr, me.editing_field);
        char p_s[2] = { power_to_char(me.draft.power), '\0' };
        draw_string_center(gfx, barlow_semicondensed_medium_15, 2, 30, 32, p_s,
                           ui::focus_field_color(sc, f_pwr, me.editing_field), bb_pwr);

        // Split box (2..30, 40..62)
        uint16_t bb_spl = ui::draw_focus_box(gfx, sc, 2, 40, 30, 62, f_spl, me.editing_field);
        uint16_t fg_spl = ui::focus_field_color(sc, f_spl, me.editing_field);
        if (me.draft.split == SplitMode::OFF) {
            draw_string_center(gfx, smallwide_10, 2, 30, 55, "NSP", fg_spl, bb_spl);
        } else {
            int sep = (me.draft.split == SplitMode::LINKED) ? 7 : 12;
            int sx = 2 + (29 - (10 + sep)) / 2;
            ui::draw_split_circles(gfx, sx, 46, me.draft.split, fg_spl, bb_spl);
        }

        // RX box (32..205, 15..38) & TX box (32..205, 40..62) with active step-digit cursor when editing
        auto draw_me_freq = [&](int y0, int y1, int baseline, int64_t hz, bool foc) {
            uint16_t bb = ui::draw_focus_box(gfx, sc, 32, y0, 205, y1, foc, me.editing_field);
            uint16_t fg = ui::focus_field_color(sc, foc, me.editing_field);
            char fs[24]{};
            ui::format_freq_spaced(hz, fs, sizeof(fs), false);
            int num_w = measure_string(inconsolata_70_bold_22, fs);
            int mhz_w = measure_string(dejavu_sans_bold_12, "MHz");
            int tot_w = num_w + 4 + mhz_w;
            int fx = 33 + (171 - tot_w) / 2;

            int hi_s = -1, hi_e = -1;
            if (foc && me.editing_field) {
                int pow10 = 7 - std::clamp(me.step_idx, 0, 7);
                ui::find_step_digit_span(fs, pow10, 1, hi_s, hi_e);
            }
            ui::draw_aa_with_cursor(gfx, inconsolata_70_bold_22, fx, baseline, fs, fg, bb,
                                    hi_s, hi_e, sc.field_digit_text, sc.field_digit_bg,
                                    y0 + 2, y1 - 2);
            draw_string(gfx, dejavu_sans_bold_12, fx + num_w + 4, baseline, "MHz", fg, bb);
        };

        draw_me_freq(15, 38, 35, me.draft.rx_hz, f_rx);
        draw_me_freq(40, 62, 60, me.draft.tx_hz, f_tx);

        // RIT box (207..253, 15..38) & XIT box (207..253, 40..62)
        uint16_t bb_rit = ui::draw_focus_box(gfx, sc, 207, 15, 253, 38, f_rit, me.editing_field);
        char rit_s[12]{};
        std::snprintf(rit_s, sizeof(rit_s), "%+d", me.draft.rit_hz);
        draw_string_center(gfx, smallwide_10, 207, 253, 31, rit_s,
                           ui::focus_field_color(sc, f_rit, me.editing_field), bb_rit);

        uint16_t bb_xit = ui::draw_focus_box(gfx, sc, 207, 40, 253, 62, f_xit, me.editing_field);
        char xit_s[12]{};
        std::snprintf(xit_s, sizeof(xit_s), "%+d", me.draft.xit_hz);
        draw_string_center(gfx, smallwide_10, 207, 253, 55, xit_s,
                           ui::focus_field_color(sc, f_xit, me.editing_field), bb_xit);
    }

    // Softkeys
    static const int ME_EDGES[5] = { 0, 65, 149, 213, 284 };
    if (!me.editing_field) {
        bool slot_in_use = (me.origin != MemEditOrigin::EDIT_EXISTING) && app.memories.slot(me.slot_number).valid;
        const char* sw2 = me_field_short_name(f);
        const char* sw3 = slot_in_use ? "OVERWR" : "SAVE";
        if (f == MeField::TX && me.draft.split == SplitMode::OFF) sw2 = "";
        if (f == MeField::GROUPS && app.memories.group_count() == 0) {
            sw2 = "";
            sw3 = "CREATE";
        }
        const char* labels[4] = { "CANCEL", sw2, sw3, "" };
        const bool  hi[4]     = { false, false, true, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi, ME_EDGES);

        // Shift "PAGE" left by 4 px from button center so 'E' has clean margin before the two squares
        draw_string(gfx, barlow_semicondensed_medium_15, 224, 75, "PAGE", sc.button_text, sc.button_bg);
        gfx.rect_incl(262, 67, 267, 72, sc.button_text, me.page == 0);
        gfx.rect_incl(271, 67, 276, 72, sc.button_text, me.page == 1);
    } else if (f == MeField::GROUPS) {
        int g_wheel[MemoryBank::MAX_GROUPS + 1];
        int g_count = build_edit_group_wheel(app.memories, g_wheel);
        const char* sw3 = "";
        if (g_count > 0) {
            int sel_gid = g_wheel[std::clamp(me.group_wheel_idx, 0, g_count - 1)];
            if (sel_gid < 0) sw3 = "CREATE";
            else             sw3 = (me.draft.groups & (1UL << sel_gid)) ? "UNCHECK" : "CHECK";
        }
        const char* labels[4] = { "CANCEL", "DONE", sw3, "" };
        const bool  hi[4]     = { false, true, false, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi, ME_EDGES);
    } else {
        const char* labels[4] = { "CANCEL", "DONE", "", "" };
        const bool  hi[4]     = { false, true, false, ""[0] != 0 };
        ui::draw_softkey_bar(gfx, sc, labels, hi, ME_EDGES);
    }
}

// ============================================================================
// MEMORY CREATE MULTIPLE (M++)
// ============================================================================

namespace {

// Validates batch creation plan; returns nullptr if valid, else error message!
const char* evaluate_multi_plan(const AppController& app, int* out_slots = nullptr) {
    const MemMultiState& mm = app.mem_multi;
    int start_search = (mm.start_mem < 0) ? 0 : mm.start_mem;

    // 1. Check free slots from start_search..799 (never overwrites occupied memories!)
    int found = 0;
    for (int s = start_search; s < MemoryBank::MAX_MEMORIES && found < mm.quantity; ++s) {
        if (!app.memories.slot(s).valid) {
            if (out_slots) out_slots[found] = s;
            ++found;
        }
    }
    if (found < mm.quantity) {
        return "NOT ENOUGH FREE MEM!";
    }

    // 2. Check description length and RX/TX frequency band validity for every index 0..quantity-1
    char tmp_desc[11]{};
    for (int i = 0; i < mm.quantity; ++i) {
        if (!generate_description(mm.base_desc, mm.desc_inc, i, tmp_desc)) {
            return "DESC TOO LONG!";
        }
        int64_t rx = mm.rx_start_hz + static_cast<int64_t>(i) * mm.rx_inc_hz;
        int64_t tx = rx + mm.tx_offset_hz;
        if (!app.tuning.is_in_bands(rx) || !app.tuning.is_in_bands(tx)) {
            return "FREQ OUT OF RANGE!";
        }
    }
    return nullptr;
}

} // namespace

void begin_mem_multi_screen(AppController& app) {
    MemMultiState& mm = app.mem_multi;
    mm = MemMultiState{};
    mm.step          = MemMultiState::Step::FIELDS;
    mm.page          = 0;
    mm.focus_idx     = 0;
    mm.editing_field = false;
    mm.start_mem     = -1; // ANY
    mm.group_id      = -1; // UNGROUPED
    mm.power         = app.config.values.default_power;
    mm.desc_inc      = 1;
    mm.rx_start_hz   = app.tuning.snap_to_bands(145000000LL, 1);
    mm.rx_inc_hz     = 25000LL;
    mm.tx_offset_hz  = 0LL;
    mm.freq_step_idx = 3; // 10 kHz
    mm.quantity      = 1;
    std::strcpy(mm.base_desc, "CH01");
    app.switch_screen(ScreenId::MEM_CREATE_MULTI);
}

void handle_mem_multi_event(AppController& app, const UiEvent& ev) {
    MemMultiState& mm = app.mem_multi;

    if (mm.step == MemMultiState::Step::CONFIRM) {
        if (ev.type == EventType::SW_SHORT) {
            if (ev.button == 1) { // BACK
                mm.step = MemMultiState::Step::REVIEW_QTY;
            } else if (ev.button == 2 || ev.button == 7) { // CONFIRM atomic batch creation!
                int slots[99]{};
                if (evaluate_multi_plan(app, slots) == nullptr) {
                    uint32_t gmask = (mm.group_id >= 0 && mm.group_id < 32) ? (1UL << mm.group_id) : 0UL;
                    for (int i = 0; i < mm.quantity; ++i) {
                        MemoryEntry e{};
                        e.valid  = true;
                        e.rx_hz  = mm.rx_start_hz + static_cast<int64_t>(i) * mm.rx_inc_hz;
                        e.tx_hz  = e.rx_hz + mm.tx_offset_hz;
                        e.split  = (mm.tx_offset_hz == 0) ? SplitMode::OFF : SplitMode::LINKED;
                        e.power  = mm.power;
                        e.groups = gmask;
                        generate_description(mm.base_desc, mm.desc_inc, i, e.desc);
                        app.memories.write_slot(slots[i], e);
                    }
                    app.commit_all_nvram();
                    app.switch_screen(ScreenId::MENU);
                } else {
                    mm.step = MemMultiState::Step::REVIEW_QTY;
                }
            }
        } else if (ev.type == EventType::TUI_ENTER) {
            UiEvent c_ev{}; c_ev.type = EventType::SW_SHORT; c_ev.button = 2; c_ev.from_tui = ev.from_tui;
            handle_mem_multi_event(app, c_ev);
        } else if (ev.type == EventType::TUI_ESC) {
            mm.step = MemMultiState::Step::REVIEW_QTY;
        }
        return;
    }

    if (mm.step == MemMultiState::Step::REVIEW_QTY) {
        const char* err = evaluate_multi_plan(app, nullptr);
        if (ev.type == EventType::ENCODER_STEP) {
            mm.quantity = std::clamp(mm.quantity + static_cast<int>(ev.delta), 1, 99);
        } else if (ev.type == EventType::SW_SHORT) {
            if (ev.button == 1) { // BACK
                mm.step = MemMultiState::Step::FIELDS;
            } else if ((ev.button == 3 || ev.button == 7) && err == nullptr) { // CREATE <qty>
                mm.step = MemMultiState::Step::CONFIRM;
            } else if (ev.button == 5) {
                mm.quantity = std::max(1, mm.quantity - 10);
            } else if (ev.button == 6) {
                mm.quantity = std::min(99, mm.quantity + 10);
            }
        } else if (ev.type == EventType::TUI_ENTER && err == nullptr) {
            mm.step = MemMultiState::Step::CONFIRM;
        } else if (ev.type == EventType::TUI_ESC) {
            mm.step = MemMultiState::Step::FIELDS;
        }
        return;
    }

    // Step::FIELDS (Page 0: [0=MEM#, 1=GROUP, 2=DESC, 3=POW, 4=DESC_INC], Page 1: [0=RX, 1=RX_INC, 2=TX_OFS])
    int max_f = (mm.page == 0) ? 4 : 2;
    if (!mm.editing_field) {
        if (ev.type == EventType::ENCODER_STEP) {
            if (ev.from_tui) {
                int linear = (mm.page == 0) ? mm.focus_idx : (5 + mm.focus_idx);
                linear = std::clamp(linear + static_cast<int>(ev.delta), 0, 7);
                if (linear < 5) { mm.page = 0; mm.focus_idx = linear; }
                else            { mm.page = 1; mm.focus_idx = linear - 5; }
            } else {
                mm.focus_idx = std::clamp(mm.focus_idx + static_cast<int>(ev.delta), 0, max_f);
            }
        } else if (ev.type == EventType::SW_SHORT) {
            if (ev.button == 1) { // CANCEL
                app.switch_screen(ScreenId::MENU);
            } else if (ev.button == 2 || ev.button == 7) { // EDIT field
                if (mm.page == 0 && mm.focus_idx == 2) {
                    app.open_text_entry("MULTI: BASE DESC", mm.base_desc,
                                        ScreenId::MEM_CREATE_MULTI, TextEntryPurpose::MEM_MULTI_DESC);
                } else {
                    mm.editing_field = true;
                    if (mm.page == 0) {
                        if (mm.focus_idx == 0)      mm.field_backup = mm.start_mem;
                        else if (mm.focus_idx == 1) mm.field_backup = mm.group_id;
                        else if (mm.focus_idx == 3) mm.field_backup = static_cast<int64_t>(mm.power);
                        else if (mm.focus_idx == 4) mm.field_backup = mm.desc_inc;
                    } else {
                        if (mm.focus_idx == 0)      mm.field_backup = mm.rx_start_hz;
                        else if (mm.focus_idx == 1) mm.field_backup = mm.rx_inc_hz;
                        else if (mm.focus_idx == 2) mm.field_backup = mm.tx_offset_hz;
                    }
                }
            } else if (ev.button == 3) { // REVIEW
                mm.step = MemMultiState::Step::REVIEW_QTY;
            } else if (ev.button == 4) { // PAGE
                mm.page = 1 - mm.page;
                mm.focus_idx = 0;
            }
        } else if (ev.type == EventType::TUI_ENTER) {
            UiEvent ed_ev{}; ed_ev.type = EventType::SW_SHORT; ed_ev.button = 2; ed_ev.from_tui = ev.from_tui;
            handle_mem_multi_event(app, ed_ev);
        } else if (ev.type == EventType::TUI_ESC) {
            app.switch_screen(ScreenId::MENU);
        }
        return;
    }

    // Active field editing in FIELDS
    int gids[MemoryBank::MAX_GROUPS];
    int gn = app.memories.sorted_group_ids(gids);

    if (ev.type == EventType::ENCODER_STEP) {
        int d = ev.delta;
        if (mm.page == 0) {
            if (mm.focus_idx == 0) {
                mm.start_mem = std::clamp(mm.start_mem + d, -1, 799);
            } else if (mm.focus_idx == 1) {
                mm.grp_wheel_idx = std::clamp(mm.grp_wheel_idx + d, 0, gn);
                mm.group_id = (mm.grp_wheel_idx == 0) ? -1 : gids[mm.grp_wheel_idx - 1];
            } else if (mm.focus_idx == 3) {
                mm.power = static_cast<PowerLevel>(std::clamp(static_cast<int>(mm.power) + d, 0, 2));
            } else if (mm.focus_idx == 4) {
                mm.desc_inc = std::clamp(mm.desc_inc + d, 0, 99);
            }
        } else {
            int64_t stp = EDIT_FREQ_STEPS[mm.freq_step_idx];
            if (mm.focus_idx == 0) {
                mm.rx_start_hz = app.tuning.snap_to_bands(mm.rx_start_hz + d * stp, (d >= 0) ? 1 : -1);
            } else if (mm.focus_idx == 1) {
                mm.rx_inc_hz = std::clamp<int64_t>(mm.rx_inc_hz + d * stp, -99999999LL, 99999999LL);
            } else if (mm.focus_idx == 2) {
                mm.tx_offset_hz = std::clamp<int64_t>(mm.tx_offset_hz + d * stp, -99999999LL, 99999999LL);
            }
        }
    } else if (ev.type == EventType::SW_SHORT) {
        if (ev.button == 1) { // CANCEL
            if (mm.page == 0) {
                if (mm.focus_idx == 0)      mm.start_mem = static_cast<int>(mm.field_backup);
                else if (mm.focus_idx == 1) mm.group_id  = static_cast<int>(mm.field_backup);
                else if (mm.focus_idx == 3) mm.power     = static_cast<PowerLevel>(mm.field_backup);
                else if (mm.focus_idx == 4) mm.desc_inc  = static_cast<int>(mm.field_backup);
            } else {
                if (mm.focus_idx == 0)      mm.rx_start_hz  = mm.field_backup;
                else if (mm.focus_idx == 1) mm.rx_inc_hz    = mm.field_backup;
                else if (mm.focus_idx == 2) mm.tx_offset_hz = mm.field_backup;
            }
            mm.editing_field = false;
        } else if (ev.button == 2 || ev.button == 7) { // SET
            mm.editing_field = false;
        } else if (ev.button == 5 || ev.button == 6) {
            int dir = (ev.button == 6) ? 1 : -1;
            if (mm.page == 0 && mm.focus_idx == 0) {
                mm.start_mem = std::clamp(mm.start_mem + dir * 100, -1, 799);
            } else if (mm.page == 1) {
                mm.freq_step_idx = std::clamp(mm.freq_step_idx + dir, 0, 7);
            }
        }
    } else if (ev.type == EventType::TUI_ENTER) {
        mm.editing_field = false;
    } else if (ev.type == EventType::TUI_ESC) {
        mm.editing_field = false;
    }
}

void render_mem_multi_tft(AppController& app, Graphics& gfx) {
    const ColorScheme& sc  = app.active_scheme();
    const MemMultiState& mm = app.mem_multi;
    gfx.fill(sc.background);

    if (mm.step == MemMultiState::Step::REVIEW_QTY || mm.step == MemMultiState::Step::CONFIRM) {
        ui::draw_top_banner(gfx, sc, "MEMORY: REVIEW QUANTITY");
        ui::draw_encoder_sidebar(gfx, sc, app.knob_phase(), "QTY", nullptr, nullptr, app.tuning.line_tx);

        // Quantity box (3..32, 16..34)
        gfx.rect_incl(3, 16, 32, 34, sc.field_edit_bg, true);
        gfx.rect_incl(3, 16, 32, 34, sc.field_focus_border, false);
        char q_s[8]{};
        std::snprintf(q_s, sizeof(q_s), "%d", mm.quantity);
        draw_string_center(gfx, barlow_semicondensed_medium_15, 3, 32, 31, q_s, sc.field_focused, sc.field_edit_bg);

        // Description preview range (36..252, y=30)
        char d_first[11]{}, d_last[11]{}, d_range[32]{};
        bool ok1 = generate_description(mm.base_desc, mm.desc_inc, 0, d_first);
        bool ok2 = generate_description(mm.base_desc, mm.desc_inc, mm.quantity - 1, d_last);
        if (ok1 && ok2) {
            std::snprintf(d_range, sizeof(d_range), "%s -> %s", d_first, d_last);
        } else {
            std::strcpy(d_range, "DESC OVERFLOW");
        }
        draw_string(gfx, barlow_semicondensed_medium_15, 38, 30, d_range, sc.banner_text, sc.background);

        // RX & TX range preview
        int64_t rx_end = mm.rx_start_hz + static_cast<int64_t>(mm.quantity - 1) * mm.rx_inc_hz;
        char r1[20]{}, r2[20]{}, rx_line[52]{};
        ui::format_freq_spaced(mm.rx_start_hz, r1, sizeof(r1), false);
        ui::format_freq_spaced(rx_end, r2, sizeof(r2), false);
        std::snprintf(rx_line, sizeof(rx_line), "RX %s - %s", r1, r2);
        draw_string(gfx, smallwide_10, 4, 47, rx_line, sc.frequency, sc.background);

        if (mm.tx_offset_hz == 0) {
            draw_string(gfx, smallwide_10, 4, 59, "TX SAME AS RX", sc.secondary_text, sc.background);
        } else {
            char tx_line[44]{};
            char sign = (mm.tx_offset_hz < 0) ? '-' : '+';
            int64_t ao = std::llabs(mm.tx_offset_hz);
            std::snprintf(tx_line, sizeof(tx_line), "TX OFFSET %c%lld.%06lld MHz",
                          sign, static_cast<long long>(ao / 1000000LL), static_cast<long long>(ao % 1000000LL));
            draw_string(gfx, smallwide_10, 4, 59, tx_line, sc.secondary_text, sc.background);
        }

        const char* err = evaluate_multi_plan(app, nullptr);
        if (err) {
            gfx.rect_incl(45, 36, 246, 61, sc.field_edit_bg, true);
            gfx.rect_incl(45, 36, 246, 61, sc.tx, false);
            draw_string_center(gfx, barlow_semicondensed_medium_15, 46, 245, 53, err, sc.tx, sc.field_edit_bg);
        }

        if (mm.step == MemMultiState::Step::CONFIRM) {
            char c_msg[28]{};
            std::snprintf(c_msg, sizeof(c_msg), "CREATE %d MEM?", mm.quantity);
            ui::draw_modal_popup(gfx, sc, 39, 19, 216, 58, c_msg, nullptr, false);
            const char* labels[4] = { "BACK", "CONFIRM", "", "" };
            const bool  hi[4]     = { false, true, false, false };
            ui::draw_softkey_bar(gfx, sc, labels, hi);
            return;
        }

        char cr_btn[16]{};
        if (!err) std::snprintf(cr_btn, sizeof(cr_btn), "CREATE %d", mm.quantity);
        const char* labels[4] = { "BACK", "", cr_btn, "" };
        const bool  hi[4]     = { false, false, err == nullptr, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
        return;
    }

    // Step::FIELDS
    ui::draw_top_banner(gfx, sc, mm.page == 0 ? "CREATE MULTI: PAGE 1" : "CREATE MULTI: PAGE 2");
    const char* sb_top = "SEL";
    const char* sb_b1  = nullptr;
    const char* sb_b2  = nullptr;
    if (mm.editing_field) {
        if (mm.page == 1) {
            sb_top = (mm.focus_idx == 0) ? "FREQ" : (mm.focus_idx == 1 ? "INC" : "OFST");
            sb_b1  = "STEP";
            sb_b2  = EDIT_FREQ_STEP_LABELS[mm.freq_step_idx];
        } else if (mm.focus_idx == 0) {
            sb_top = "#";
            sb_b1  = "STEP";
            sb_b2  = "100";
        } else {
            sb_top = "#";
        }
    }
    ui::draw_encoder_sidebar(gfx, sc, app.knob_phase(), sb_top, sb_b1, sb_b2, app.tuning.line_tx);

    if (mm.page == 0) {
        // 5 fields: MEM#, GROUP, DESC, POW, DESC INC (focus-only outline!)
        uint16_t bb0 = ui::draw_focus_box(gfx, sc, 3, 15, 62, 36, mm.focus_idx == 0, mm.editing_field);
        uint16_t fg0 = ui::focus_field_color(sc, mm.focus_idx == 0, mm.editing_field);
        char m_s[16]{};
        if (mm.start_mem < 0) std::strcpy(m_s, "#:ANY");
        else                  std::snprintf(m_s, sizeof(m_s), "#:%03d", mm.start_mem);
        if (mm.focus_idx == 0 && mm.editing_field) {
            gfx.rect_incl(5, 17, 60, 34, sc.field_digit_bg, true);
            draw_string_center(gfx, smallwide_10, 5, 60, 29, m_s, sc.field_digit_text, sc.field_digit_bg);
        } else {
            draw_string_center(gfx, smallwide_10, 3, 62, 29, m_s, fg0, bb0);
        }

        uint16_t bb1 = ui::draw_focus_box(gfx, sc, 66, 15, 252, 36, mm.focus_idx == 1, mm.editing_field);
        const char* g_name = (mm.group_id >= 0 && app.memories.group(mm.group_id).active)
                             ? app.memories.group(mm.group_id).name : "UNGROUPED";
        char g_s[24]{};
        std::snprintf(g_s, sizeof(g_s), "GRP: %s", g_name);
        draw_string_center(gfx, smallwide_10, 66, 252, 29, g_s,
                           ui::focus_field_color(sc, mm.focus_idx == 1, mm.editing_field), bb1);

        uint16_t bb2 = ui::draw_focus_box(gfx, sc, 3, 39, 136, 61, mm.focus_idx == 2, mm.editing_field);
        draw_string_center(gfx, barlow_semicondensed_medium_15, 4, 135, 56,
                           mm.base_desc[0] ? mm.base_desc : "(BLANK)",
                           ui::focus_field_color(sc, mm.focus_idx == 2, mm.editing_field), bb2);

        uint16_t bb3 = ui::draw_focus_box(gfx, sc, 140, 39, 184, 61, mm.focus_idx == 3, mm.editing_field);
        char p_s[10]{};
        std::snprintf(p_s, sizeof(p_s), "P:%c", power_to_char(mm.power));
        draw_string_center(gfx, smallwide_10, 140, 184, 54, p_s,
                           ui::focus_field_color(sc, mm.focus_idx == 3, mm.editing_field), bb3);

        uint16_t bb4 = ui::draw_focus_box(gfx, sc, 188, 39, 252, 61, mm.focus_idx == 4, mm.editing_field);
        char inc_s[14]{};
        std::snprintf(inc_s, sizeof(inc_s), "INC:+%d", mm.desc_inc);
        draw_string_center(gfx, smallwide_10, 188, 252, 54, inc_s,
                           ui::focus_field_color(sc, mm.focus_idx == 4, mm.editing_field), bb4);

        if (mm.editing_field && mm.focus_idx == 1) {
            int gids[MemoryBank::MAX_GROUPS];
            int gn = app.memories.sorted_group_ids(gids);
            int idx = std::clamp(mm.grp_wheel_idx, 0, gn);
            auto gw_lbl = [&](int k) -> const char* {
                if (k < 0 || k > gn) return nullptr;
                return (k == 0) ? "UNGROUPED" : app.memories.group(gids[k - 1]).name;
            };
            ui::draw_3row_wheel(gfx, sc, 63, 15, 253, 61, true,
                                gw_lbl(idx - 1), gw_lbl(idx), gw_lbl(idx + 1));
        }
    } else {
        // Page 1: RX start, RX INC, TX Offset (focus-only outline, popup freq editor with digit cursor)
        const char* row_lbl[3] = { "RX", "INC", "TXd" };
        int64_t vals[3] = { mm.rx_start_hz, mm.rx_inc_hz, mm.tx_offset_hz };
        for (int r = 0; r < 3; ++r) {
            int y0 = 14 + r * 16;
            bool foc = (mm.focus_idx == r);
            uint16_t bb = ui::draw_focus_box(gfx, sc, 3, y0, 252, y0 + 14, foc, false);
            uint16_t fg = ui::focus_field_color(sc, foc, mm.editing_field);
            draw_string(gfx, smallwide_10, 7, y0 + 11, row_lbl[r],
                        mm.editing_field ? sc.field_dimmed : sc.secondary_text, bb, true);
            char fs[24]{};
            if (r == 0) {
                ui::format_freq_spaced(vals[r], fs, sizeof(fs), false);
            } else {
                char raw[20]{};
                ui::format_freq_spaced(std::llabs(vals[r]), raw, sizeof(raw), false);
                std::snprintf(fs, sizeof(fs), "%c%s", vals[r] < 0 ? '-' : '+', raw);
            }
            draw_string_right(gfx, barlow_semicondensed_medium_15, 248, y0 + 13, fs, fg, bb, true);
        }

        if (mm.editing_field) {
            static const int POP_Y[3] = { 15, 24, 34 };
            int py = POP_Y[std::clamp(mm.focus_idx, 0, 2)];
            gfx.rect_incl(2, py, 254, py + 27, sc.field_edit_bg, true);
            gfx.rect_incl(2, py, 254, py + 27, sc.field_focus_border, false);

            int64_t v = vals[mm.focus_idx];
            char fs[24]{};
            if (mm.focus_idx == 0) {
                ui::format_freq_spaced(v, fs, sizeof(fs), false);
            } else {
                char raw[20]{};
                ui::format_freq_spaced(std::llabs(v), raw, sizeof(raw), true);
                std::snprintf(fs, sizeof(fs), "%c%s", v < 0 ? '-' : '+', raw);
            }
            int num_w = measure_string(inconsolata_bold_22, fs);
            int mhz_w = measure_string(dejavu_sans_bold_12, "MHz");
            int fx = 2 + (252 - (num_w + 6 + mhz_w)) / 2;
            int pow10 = 7 - std::clamp(mm.freq_step_idx, 0, 7);
            int hi_s = -1, hi_e = -1;
            ui::find_step_digit_span(fs, pow10, 1, hi_s, hi_e);
            ui::draw_aa_with_cursor(gfx, inconsolata_bold_22, fx, py + 24, fs,
                                    sc.field_focused, sc.field_edit_bg,
                                    hi_s, hi_e, sc.field_digit_text, sc.field_digit_bg,
                                    py + 2, py + 25);
            draw_string(gfx, dejavu_sans_bold_12, fx + num_w + 6, py + 24, "MHz",
                        sc.field_focused, sc.field_edit_bg);
        }
    }

    if (mm.editing_field) {
        const char* labels[4] = { "CANCEL", "SET", "", "" };
        const bool  hi[4]     = { false, true, false, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
    } else {
        const char* labels[4] = { "CANCEL", "EDIT", "REVIEW", "" };
        const bool  hi[4]     = { false, false, true, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
        draw_string(gfx, barlow_semicondensed_medium_15, 224, 75, "PAGE", sc.button_text, sc.button_bg);
        gfx.rect_incl(262, 67, 267, 72, sc.button_text, mm.page == 0);
        gfx.rect_incl(271, 67, 276, 72, sc.button_text, mm.page == 1);
    }
}

} // namespace vfo
