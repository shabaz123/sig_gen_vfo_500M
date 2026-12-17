#include "ui/app_state.h"
#include "ui/ui_widgets.h"
#include <cstdio>
#include <cstring>
#include <algorithm>

namespace vfo {

// ============================================================================
// MEMORY BROWSER (M- Delete / Copy / Edit) — matching browser_mockup.py
// ============================================================================

void BrowserState::clear_checked() {
    std::memset(checked_bits, 0, sizeof(checked_bits));
}

bool BrowserState::is_checked(int slot) const {
    if (slot < 0 || slot >= MemoryBank::MAX_MEMORIES) return false;
    return (checked_bits[slot >> 5] & (1UL << (slot & 31))) != 0;
}

void BrowserState::toggle_checked(int slot) {
    if (slot < 0 || slot >= MemoryBank::MAX_MEMORIES) return;
    checked_bits[slot >> 5] ^= (1UL << (slot & 31));
}

int BrowserState::checked_count() const {
    int n = 0;
    for (int i = 0; i < MemoryBank::MAX_MEMORIES; ++i) {
        if (is_checked(i)) ++n;
    }
    return n;
}

int BrowserState::build_matching_slots(const MemoryBank& bank,
                                       uint16_t out_slots[MemoryBank::MAX_MEMORIES]) const {
    int n = 0;
    for (int i = 0; i < MemoryBank::MAX_MEMORIES; ++i) {
        const MemoryEntry& e = bank.slot(i);
        if (!e.valid) continue;
        if (!applied_filter.mem_any && (i < applied_filter.mem_lo || i > applied_filter.mem_hi)) continue;
        if (!bank.is_eligible(i, applied_filter.group)) continue;
        if (!applied_filter.rx_any && (e.rx_hz < applied_filter.rx_lo_hz || e.rx_hz > applied_filter.rx_hi_hz)) continue;
        out_slots[n++] = static_cast<uint16_t>(i);
    }

    int col = sort_col;
    bool asc = sort_asc;
    std::sort(out_slots, out_slots + n, [&bank, col, asc](uint16_t a, uint16_t b) {
        int cmp = 0;
        if (col == 0) {
            cmp = (a < b) ? -1 : (a > b ? 1 : 0);
        } else if (col == 1) {
            cmp = natural_compare(bank.slot(a).desc, bank.slot(b).desc);
        } else {
            int64_t fa = bank.slot(a).rx_hz, fb = bank.slot(b).rx_hz;
            cmp = (fa < fb) ? -1 : (fa > fb ? 1 : 0);
        }
        if (!asc) cmp = -cmp;
        if (cmp != 0) return cmp < 0;
        return a < b;
    });

    return n;
}

namespace {

int build_browser_group_wheel(const MemoryBank& bank, GroupFilter out[MemoryBank::MAX_GROUPS + 2],
                              const char* out_labels[MemoryBank::MAX_GROUPS + 2]) {
    int n = 0;
    out[n] = { GroupFilterKind::ALL, 0 };
    out_labels[n++] = "ALL";

    int gids[MemoryBank::MAX_GROUPS];
    int gn = bank.sorted_group_ids(gids);
    for (int i = 0; i < gn; ++i) {
        out[n] = { GroupFilterKind::GROUP_ID, static_cast<uint8_t>(gids[i]) };
        out_labels[n++] = bank.group(gids[i]).name;
    }

    out[n] = { GroupFilterKind::UNGROUPED, 0 };
    out_labels[n++] = "UNGROUPED";
    return n;
}

} // namespace

void begin_browser_screen(AppController& app, BrowserMode mode) {
    BrowserState& br = app.browser;
    br.mode       = mode;
    br.sub        = BrowserSubScreen::LIST;
    br.cursor_row = 0;
    br.sort_col   = 0;
    br.sort_asc   = true;
    br.applied_filter = BrowserFilterSpec{};
    br.applied_filter.rx_lo_hz = app.tuning.min_allowed_hz();
    br.applied_filter.rx_hi_hz = app.tuning.max_allowed_hz();
    br.working_filter = br.applied_filter;
    br.clear_checked();
    app.switch_screen(ScreenId::BROWSER);
}

void handle_browser_event(AppController& app, const UiEvent& ev) {
    BrowserState& br = app.browser;
    uint16_t matches[MemoryBank::MAX_MEMORIES];
    int match_n = br.build_matching_slots(app.memories, matches);
    if (match_n > 0) br.cursor_row = std::clamp(br.cursor_row, 0, match_n - 1);
    else             br.cursor_row = 0;

    // 1. Delete Confirmation Modal
    if (br.sub == BrowserSubScreen::CONFIRM_DEL) {
        if (ev.type == EventType::SW_SHORT) {
            if (ev.button == 1) { // CANCEL
                br.sub = BrowserSubScreen::LIST;
            } else if (ev.button == 2 || ev.button == 7) { // CONFIRM delete!
                for (int i = 0; i < MemoryBank::MAX_MEMORIES; ++i) {
                    if (br.is_checked(i)) {
                        app.memories.delete_slot(i);
                    }
                }
                br.clear_checked();
                app.commit_all_nvram();
                br.sub = BrowserSubScreen::LIST;
            }
        } else if (ev.type == EventType::TUI_ESC) {
            br.sub = BrowserSubScreen::LIST;
        }
        return;
    }

    // 2. Column & Direction Sort Sub-Screen (entered via SW5/SW6 in LIST)
    if (br.sub == BrowserSubScreen::SORT) {
        int pinned_slot = (match_n > 0) ? matches[br.cursor_row] : -1;
        if (ev.type == EventType::ENCODER_STEP) {
            br.draft_sort_asc = (ev.delta > 0);
        } else if (ev.type == EventType::SW_SHORT) {
            if (ev.button == 1) { // CANCEL
                br.sub = BrowserSubScreen::LIST;
            } else if (ev.button == 3) { // Toggle asc/desc
                br.draft_sort_asc = !br.draft_sort_asc;
            } else if (ev.button == 4 || ev.button == 7) { // SORT commit
                br.sort_col = br.draft_sort_col;
                br.sort_asc = br.draft_sort_asc;
                br.sub      = BrowserSubScreen::LIST;
                if (pinned_slot >= 0) {
                    int new_n = br.build_matching_slots(app.memories, matches);
                    for (int i = 0; i < new_n; ++i) {
                        if (matches[i] == pinned_slot) { br.cursor_row = i; break; }
                    }
                }
            } else if (ev.button == 5) {
                br.draft_sort_col = std::max(0, br.draft_sort_col - 1);
            } else if (ev.button == 6) {
                br.draft_sort_col = std::min(2, br.draft_sort_col + 1);
            }
        } else if (ev.type == EventType::TUI_ESC) {
            br.sub = BrowserSubScreen::LIST;
        }
        return;
    }

    // 3. Filter List Sub-Screen
    if (br.sub == BrowserSubScreen::FILTER_LIST) {
        if (ev.type == EventType::ENCODER_STEP) {
            br.filter_row = std::clamp(br.filter_row + static_cast<int>(ev.delta), 0, 2);
        } else if (ev.type == EventType::SW_SHORT) {
            if (ev.button == 1) { // CANCEL
                br.sub = BrowserSubScreen::LIST;
            } else if (ev.button == 2) { // Short CLEAR: reset focused filter row
                if (br.filter_row == 0) {
                    br.working_filter.mem_any = true;
                    br.working_filter.mem_lo  = 0;
                    br.working_filter.mem_hi  = 799;
                } else if (br.filter_row == 1) {
                    br.working_filter.group = { GroupFilterKind::ALL, 0 };
                } else {
                    br.working_filter.rx_any   = true;
                    br.working_filter.rx_lo_hz = app.tuning.min_allowed_hz();
                    br.working_filter.rx_hi_hz = app.tuning.max_allowed_hz();
                }
            } else if (ev.button == 3 || ev.button == 7) { // MODIFY
                br.filter_backup = br.working_filter;
                br.draft_endpoint = 0;
                if (br.filter_row == 0 && br.working_filter.mem_any) {
                    br.working_filter.mem_any = false;
                    br.working_filter.mem_lo  = 0;
                    br.working_filter.mem_hi  = 799;
                } else if (br.filter_row == 2 && br.working_filter.rx_any) {
                    br.working_filter.rx_any   = false;
                    br.working_filter.rx_lo_hz = app.tuning.min_allowed_hz();
                    br.working_filter.rx_hi_hz = app.tuning.max_allowed_hz();
                }
                br.sub = BrowserSubScreen::FILTER_DRAFT;
            } else if (ev.button == 4) { // DONE
                if (!br.working_filter.equals(br.applied_filter)) {
                    br.clear_checked();
                    br.cursor_row = 0;
                }
                br.applied_filter = br.working_filter;
                br.sub = BrowserSubScreen::LIST;
            }
        } else if (ev.type == EventType::SW_LONG && ev.button == 2) {
            // Long CLEAR (1000 ms): reset ALL working filters!
            br.working_filter = BrowserFilterSpec{};
            br.working_filter.rx_lo_hz = app.tuning.min_allowed_hz();
            br.working_filter.rx_hi_hz = app.tuning.max_allowed_hz();
        } else if (ev.type == EventType::TUI_ENTER) {
            UiEvent mod_ev{}; mod_ev.type = EventType::SW_SHORT; mod_ev.button = 3; mod_ev.from_tui = ev.from_tui;
            handle_browser_event(app, mod_ev);
        } else if (ev.type == EventType::TUI_ESC) {
            br.sub = BrowserSubScreen::LIST;
        }
        return;
    }

    // 4. Filter Endpoint / Group Draft Sub-Screen
    if (br.sub == BrowserSubScreen::FILTER_DRAFT) {
        GroupFilter gw[MemoryBank::MAX_GROUPS + 2];
        const char* gw_lbl[MemoryBank::MAX_GROUPS + 2];
        int gw_n = build_browser_group_wheel(app.memories, gw, gw_lbl);

        if (ev.type == EventType::ENCODER_STEP) {
            int d = ev.delta;
            int mult = (ev.mod_sw5 || ev.mod_sw6) ? 100 : 1;
            if (br.filter_row == 0) {
                if (br.draft_endpoint == 0) {
                    br.working_filter.mem_lo = std::clamp(br.working_filter.mem_lo + d * mult, 0, br.working_filter.mem_hi);
                } else {
                    br.working_filter.mem_hi = std::clamp(br.working_filter.mem_hi + d * mult, br.working_filter.mem_lo, 799);
                }
            } else if (br.filter_row == 1) {
                br.draft_grp_idx = std::clamp(br.draft_grp_idx + d, 0, gw_n - 1);
                br.working_filter.group = gw[br.draft_grp_idx];
            } else {
                int64_t fstep = 1000000LL * mult; // 1 MHz (or 100 MHz with SW5/SW6)
                if (br.draft_endpoint == 0) {
                    br.working_filter.rx_lo_hz = std::clamp(br.working_filter.rx_lo_hz + d * fstep,
                                                            app.tuning.min_allowed_hz(), br.working_filter.rx_hi_hz);
                } else {
                    br.working_filter.rx_hi_hz = std::clamp(br.working_filter.rx_hi_hz + d * fstep,
                                                            br.working_filter.rx_lo_hz, app.tuning.max_allowed_hz());
                }
            }
        } else if (ev.type == EventType::SW_SHORT) {
            if (ev.button == 1) { // CANCEL -> restore pre-draft filter (including ANY!)
                br.working_filter = br.filter_backup;
                br.sub = BrowserSubScreen::FILTER_LIST;
            } else if (ev.button == 2 && br.filter_row != 1) { // Toggle low vs high endpoint
                br.draft_endpoint = 1 - br.draft_endpoint;
            } else if (ev.button == 3 || ev.button == 7) { // SET -> revert to ANY if at full limits
                if (br.filter_row == 0 && br.working_filter.mem_lo <= 0 && br.working_filter.mem_hi >= 799) {
                    br.working_filter.mem_any = true;
                } else if (br.filter_row == 2 &&
                           br.working_filter.rx_lo_hz <= app.tuning.min_allowed_hz() &&
                           br.working_filter.rx_hi_hz >= app.tuning.max_allowed_hz()) {
                    br.working_filter.rx_any = true;
                }
                br.sub = BrowserSubScreen::FILTER_LIST;
            } else if (ev.button == 5 || ev.button == 6) {
                if (ev.from_tui && br.filter_row != 1) {
                    br.draft_endpoint = (ev.button == 5) ? 0 : 1; // Left=LO, Right=HI on TUI
                } else if (br.filter_row != 1) {
                    UiEvent big{}; big.type = EventType::ENCODER_STEP;
                    big.delta = (ev.button == 6) ? 1 : -1;
                    big.mod_sw5 = true;
                    handle_browser_event(app, big);
                }
            }
        } else if (ev.type == EventType::TUI_PAGE_UP || ev.type == EventType::TUI_PAGE_DOWN) {
            if (br.filter_row != 1) {
                UiEvent big{}; big.type = EventType::ENCODER_STEP;
                big.delta = (ev.type == EventType::TUI_PAGE_UP) ? 1 : -1;
                big.mod_sw5 = true;
                handle_browser_event(app, big);
            }
        } else if (ev.type == EventType::TUI_ENTER) {
            UiEvent set_ev{}; set_ev.type = EventType::SW_SHORT; set_ev.button = 3; set_ev.from_tui = ev.from_tui;
            handle_browser_event(app, set_ev);
        } else if (ev.type == EventType::TUI_ESC) {
            br.working_filter = br.filter_backup;
            br.sub = BrowserSubScreen::FILTER_LIST;
        }
        return;
    }

    // 5. Main 3-Row Table (`LIST`)
    switch (ev.type) {
        case EventType::ENCODER_STEP:
            if (match_n > 0) {
                br.cursor_row = std::clamp(br.cursor_row + static_cast<int>(ev.delta), 0, match_n - 1);
            }
            break;

        case EventType::TUI_PAGE_UP:
            if (match_n > 0) br.cursor_row = std::max(0, br.cursor_row - 10);
            break;

        case EventType::TUI_PAGE_DOWN:
            if (match_n > 0) br.cursor_row = std::min(match_n - 1, br.cursor_row + 10);
            break;

        case EventType::TUI_HOME:
            br.cursor_row = 0;
            break;

        case EventType::TUI_END:
            if (match_n > 0) br.cursor_row = match_n - 1;
            break;

        case EventType::SW_SHORT:
            if (ev.button == 1) { // EXIT
                app.switch_screen(ScreenId::MENU);
            } else if (ev.button == 2) {
                if (match_n > 0) {
                    int slot = matches[br.cursor_row];
                    if (br.mode == BrowserMode::MEM_DELETE) {
                        br.toggle_checked(slot);
                    } else if (br.mode == BrowserMode::MEM_EDIT) {
                        begin_mem_edit_screen(app, MemEditOrigin::EDIT_EXISTING, ScreenId::BROWSER, slot);
                    }
                }
            } else if (ev.button == 3) {
                if (br.mode == BrowserMode::MEM_DELETE && br.checked_count() > 0) {
                    br.sub = BrowserSubScreen::CONFIRM_DEL;
                } else if (br.mode == BrowserMode::MEM_COPY && match_n > 0) {
                    begin_mem_edit_screen(app, MemEditOrigin::COPY_FROM_BROWSER, ScreenId::BROWSER, matches[br.cursor_row]);
                }
            } else if (ev.button == 4) { // FILTER
                br.working_filter = br.applied_filter;
                br.sub = BrowserSubScreen::FILTER_LIST;
            } else if (ev.button == 5 || ev.button == 6) { // Enter SORT sub-screen!
                br.draft_sort_col = br.sort_col;
                br.draft_sort_asc = br.sort_asc;
                br.sub = BrowserSubScreen::SORT;
            } else if (ev.button == 7 && match_n > 0) {
                int slot = matches[br.cursor_row];
                if (br.mode == BrowserMode::MEM_DELETE)    br.toggle_checked(slot);
                else if (br.mode == BrowserMode::MEM_EDIT) begin_mem_edit_screen(app, MemEditOrigin::EDIT_EXISTING, ScreenId::BROWSER, slot);
                else if (br.mode == BrowserMode::MEM_COPY) begin_mem_edit_screen(app, MemEditOrigin::COPY_FROM_BROWSER, ScreenId::BROWSER, slot);
            }
            break;

        case EventType::TUI_ENTER:
            if (match_n > 0) {
                UiEvent act_ev{}; act_ev.type = EventType::SW_SHORT; act_ev.button = 7; act_ev.from_tui = ev.from_tui;
                handle_browser_event(app, act_ev);
            }
            break;

        case EventType::TUI_ESC:
            app.switch_screen(ScreenId::MENU);
            break;

        default:
            break;
    }
}

void render_browser_tft(AppController& app, Graphics& gfx) {
    const ColorScheme& sc  = app.active_scheme();
    const BrowserState& br = app.browser;

    uint16_t matches[MemoryBank::MAX_MEMORIES];
    int match_n = br.build_matching_slots(app.memories, matches);
    int cur = (match_n > 0) ? std::clamp(br.cursor_row, 0, match_n - 1) : 0;

    gfx.fill(sc.background);

    // Filter Sub-Screens
    if (br.sub == BrowserSubScreen::FILTER_LIST || br.sub == BrowserSubScreen::FILTER_DRAFT) {
        ui::draw_top_banner(gfx, sc, br.sub == BrowserSubScreen::FILTER_LIST ? "FILTER MEMORIES" : "MODIFY FILTER");
        ui::draw_encoder_sidebar(gfx, sc, app.knob_phase(), "SEL", nullptr, nullptr, app.tuning.line_tx);

        if (br.sub == BrowserSubScreen::FILTER_DRAFT && br.filter_row == 1) {
            GroupFilter gw[MemoryBank::MAX_GROUPS + 2];
            const char* gw_lbl[MemoryBank::MAX_GROUPS + 2];
            int gw_n = build_browser_group_wheel(app.memories, gw, gw_lbl);
            int idx = std::clamp(br.draft_grp_idx, 0, gw_n - 1);
            ui::draw_3row_wheel(gfx, sc, 60, 15, 224, 61, true,
                                idx > 0 ? gw_lbl[idx - 1] : nullptr,
                                gw_lbl[idx],
                                idx + 1 < gw_n ? gw_lbl[idx + 1] : nullptr);
            const char* labels[4] = { "CANCEL", "", "SET", "" };
            const bool  hi[4]     = { false, false, true, false };
            ui::draw_softkey_bar(gfx, sc, labels, hi);
            return;
        }

        char v0[24]{}, v1[24]{}, v2[40]{};
        if (br.working_filter.mem_any) std::strcpy(v0, "ANY");
        else std::snprintf(v0, sizeof(v0), "%03d - %03d", br.working_filter.mem_lo, br.working_filter.mem_hi);

        if (br.working_filter.group.kind == GroupFilterKind::ALL) std::strcpy(v1, "ALL");
        else if (br.working_filter.group.kind == GroupFilterKind::UNGROUPED) std::strcpy(v1, "UNGROUPED");
        else std::snprintf(v1, sizeof(v1), "%s", app.memories.group(br.working_filter.group.group_id).name);

        if (br.working_filter.rx_any) std::strcpy(v2, "ANY");
        else std::snprintf(v2, sizeof(v2), "%lld - %lld MHz",
                           static_cast<long long>(br.working_filter.rx_lo_hz / 1000000LL),
                           static_cast<long long>(br.working_filter.rx_hi_hz / 1000000LL));

        const char* r_names[3] = { "MEM#", "GROUP", "RX FREQ" };
        const char* r_vals[3]  = { v0, v1, v2 };
        for (int r = 0; r < 3; ++r) {
            int y0 = 14 + r * 16;
            bool foc = (br.filter_row == r);
            gfx.rect_incl(2, y0, 250, y0 + 14, foc ? sc.field_edit_bg : sc.background, true);
            if (foc) gfx.rect_incl(2, y0, 250, y0 + 14, sc.field_focus_border, false);
            draw_string(gfx, barlow_semicondensed_medium_15, 6, y0 + 13, r_names[r],
                        foc ? sc.field_focused : sc.field_idle, foc ? sc.field_edit_bg : sc.background);
            draw_string_right(gfx, barlow_semicondensed_medium_15, 246, y0 + 13, r_vals[r],
                              foc ? sc.frequency : sc.secondary_text, foc ? sc.field_edit_bg : sc.background);
        }

        if (br.sub == BrowserSubScreen::FILTER_DRAFT) {
            const char* labels[4] = { "CANCEL", "", "SET", "" };
            const bool  hi[4]     = { false, false, true, false };
            ui::draw_softkey_bar(gfx, sc, labels, hi);
            // Two endpoint boxes in SW2 showing active lo vs hi endpoint
            gfx.rect_incl(88,  67, 96,  73, sc.button_text, br.draft_endpoint == 0);
            gfx.rect_incl(116, 67, 124, 73, sc.button_text, br.draft_endpoint == 1);
        } else {
            const char* labels[4] = { "CANCEL", "CLEAR", "MODIFY", "DONE" };
            const bool  hi[4]     = { false, false, true, false };
            ui::draw_softkey_bar(gfx, sc, labels, hi);
        }
        return;
    }

    // Main List & Sort View
    const char* hdr = (br.mode == BrowserMode::MEM_DELETE) ? "SELECT MEM TO DEL" :
                      (br.mode == BrowserMode::MEM_COPY   ? "MEMORY COPY" : "MEMORY EDIT");
    char right_stat[20]{};
    int chk_n = br.checked_count();
    if (br.mode == BrowserMode::MEM_DELETE && chk_n > 0) {
        std::snprintf(right_stat, sizeof(right_stat), "%d CHECKED", chk_n);
    } else {
        std::snprintf(right_stat, sizeof(right_stat), "%d MATCH", match_n);
    }
    ui::draw_top_banner(gfx, sc, br.sub == BrowserSubScreen::SORT ? "SORT COLUMN / ORDER" : hdr, right_stat);
    ui::draw_encoder_sidebar(gfx, sc, app.knob_phase(), "SEL", "BTN:", "SORT", app.tuning.line_tx);

    if (match_n == 0) {
        draw_string_center(gfx, barlow_semicondensed_medium_15, 2, 250, 42,
                           "NO MATCHING MEMORIES", sc.secondary_text, sc.background);
    } else {
        // 3 visible rows centered around cur (j = -1, 0, +1)
        for (int j = -1; j <= 1; ++j) {
            int idx = cur + j;
            int y0  = 14 + (j + 1) * 16;
            if (idx < 0 || idx >= match_n) continue;

            int slot = matches[idx];
            const MemoryEntry& e = app.memories.slot(slot);
            bool sel = (j == 0);
            uint16_t bg = sel ? sc.field_edit_bg : sc.background;
            uint16_t fg = sel ? sc.field_focused : sc.field_idle;
            gfx.rect_incl(2, y0, 251, y0 + 14, bg, true);
            if (sel) gfx.rect_incl(2, y0, 251, y0 + 14, sc.field_focus_border, false);

            int x_num = 5;
            if (br.mode == BrowserMode::MEM_DELETE) {
                gfx.rect_incl(5, y0 + 3, 13, y0 + 11, fg, false);
                if (br.is_checked(slot)) {
                    gfx.rect_incl(7, y0 + 5, 11, y0 + 9, sc.power_status_on, true);
                }
                x_num = 17;
            }

            char num_s[8]{};
            std::snprintf(num_s, sizeof(num_s), "#%03d", slot);
            draw_string(gfx, barlow_semicondensed_medium_15, x_num, y0 + 13, num_s, sc.banner_text, bg, true);

            draw_string(gfx, barlow_semicondensed_medium_15, x_num + 36, y0 + 13,
                        e.desc[0] ? e.desc : "---", fg, bg, true);

            char f_s[20]{};
            ui::format_freq_spaced(e.rx_hz, f_s, sizeof(f_s), false);
            draw_string_right(gfx, barlow_semicondensed_medium_15, 248, y0 + 13, f_s, sc.frequency, bg, true);
        }

        if (br.sub == BrowserSubScreen::SORT) {
            // Highlight selected sort column (0=MEM#, 1=DESC, 2=RX FREQ)
            static const int COL_X0[3] = {  2,  50, 155 };
            static const int COL_X1[3] = { 49, 154, 251 };
            gfx.rect_incl(COL_X0[br.draft_sort_col], 14, COL_X1[br.draft_sort_col], 61, sc.accent, false);
        }
    }

    if (br.sub == BrowserSubScreen::CONFIRM_DEL) {
        const char* l1 = (chk_n == 1) ? "DELETE MEMORY?" : "DELETE MEMORIES?";
        char l2[28]{};
        if (chk_n == 1) {
            int only_s = 0;
            for (int i = 0; i < MemoryBank::MAX_MEMORIES; ++i) {
                if (br.is_checked(i)) { only_s = i; break; }
            }
            std::snprintf(l2, sizeof(l2), "#%03d %s", only_s, app.memories.slot(only_s).desc);
        } else {
            std::snprintf(l2, sizeof(l2), "%d MEMORIES", chk_n);
        }
        ui::draw_modal_popup(gfx, sc, 36, 16, 220, 58, l1, l2, true);
        const char* labels[4] = { "CANCEL", "CONFIRM", "", "" };
        const bool  hi[4]     = { false, true, false, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
        return;
    }

    if (br.sub == BrowserSubScreen::SORT) {
        const char* labels[4] = { "CANCEL", "", br.draft_sort_asc ? "ASC ^" : "DESC v", "SORT" };
        const bool  hi[4]     = { false, false, false, true };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
        return;
    }

    if (br.mode == BrowserMode::MEM_DELETE) {
        const char* sw2 = "";
        if (match_n > 0) sw2 = br.is_checked(matches[cur]) ? "UNCHECK" : "CHECK";
        const char* labels[4] = { "EXIT", sw2, chk_n > 0 ? "DELETE" : "", "FILTER" };
        const bool  hi[4]     = { false, false, chk_n > 0, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
    } else if (br.mode == BrowserMode::MEM_EDIT) {
        const char* labels[4] = { "EXIT", match_n > 0 ? "EDIT" : "", "", "FILTER" };
        const bool  hi[4]     = { false, match_n > 0, false, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
    } else {
        const char* labels[4] = { "EXIT", "", match_n > 0 ? "COPY" : "", "FILTER" };
        const bool  hi[4]     = { false, false, match_n > 0, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
    }
}

// ============================================================================
// GROUP DELETE SCREEN (G-) — matching group_del_screen.py
// ============================================================================

namespace {
int build_dest_groups(const MemoryBank& bank, int src_gid, int out_ids[MemoryBank::MAX_GROUPS + 1]) {
    int n = 0;
    out_ids[n++] = -1; // -1 = "NONE"
    int gids[MemoryBank::MAX_GROUPS];
    int gn = bank.sorted_group_ids(gids);
    for (int i = 0; i < gn; ++i) {
        if (gids[i] != src_gid) out_ids[n++] = gids[i];
    }
    return n;
}
} // namespace

void begin_group_del_screen(AppController& app) {
    app.group_del = GroupDelState{};
    app.switch_screen(ScreenId::GROUP_DELETE);
}

void handle_group_del_event(AppController& app, const UiEvent& ev) {
    GroupDelState& gd = app.group_del;
    int gids[MemoryBank::MAX_GROUPS];
    int gn = app.memories.sorted_group_ids(gids);

    if (gn == 0) {
        if (ev.type == EventType::SW_SHORT || ev.type == EventType::TUI_ESC || ev.type == EventType::TUI_ENTER) {
            app.switch_screen(ScreenId::MENU);
        }
        return;
    }

    gd.src_idx = std::clamp(gd.src_idx, 0, gn - 1);
    int src_gid = gids[gd.src_idx];
    int dst_ids[MemoryBank::MAX_GROUPS + 1];
    int dst_n = build_dest_groups(app.memories, src_gid, dst_ids);
    gd.dst_idx = std::clamp(gd.dst_idx, 0, dst_n - 1);

    if (gd.confirm_open) {
        if (ev.type == EventType::SW_SHORT) {
            if (ev.button == 1) { // BACK
                gd.confirm_open = false;
            } else if (ev.button == 2 || ev.button == 7) { // CONFIRM
                app.memories.delete_group(src_gid, dst_ids[gd.dst_idx]);
                app.commit_all_nvram();
                gd.confirm_open = false;
                gd.src_idx = 0;
                gd.dst_idx = 0;
                if (app.memories.group_count() == 0) {
                    app.switch_screen(ScreenId::MENU);
                }
            }
        } else if (ev.type == EventType::TUI_ENTER) {
            UiEvent c_ev{}; c_ev.type = EventType::SW_SHORT; c_ev.button = 2; c_ev.from_tui = ev.from_tui;
            handle_group_del_event(app, c_ev);
        } else if (ev.type == EventType::TUI_ESC) {
            gd.confirm_open = false;
        }
        return;
    }

    switch (ev.type) {
        case EventType::ENCODER_STEP:
            if (gd.focus_pane == 0) {
                int next_s = std::clamp(gd.src_idx + static_cast<int>(ev.delta), 0, gn - 1);
                if (next_s != gd.src_idx) {
                    gd.src_idx = next_s;
                    gd.dst_idx = 0; // Reset destination to NONE when source changes
                }
            } else {
                gd.dst_idx = std::clamp(gd.dst_idx + static_cast<int>(ev.delta), 0, dst_n - 1);
            }
            break;

        case EventType::SW_SHORT:
            if (ev.button == 1) { // CANCEL
                app.switch_screen(ScreenId::MENU);
            } else if (ev.button == 2) { // Toggle focus pane
                gd.focus_pane = 1 - gd.focus_pane;
            } else if (ev.button == 5 || ev.button == 6) {
                if (ev.from_tui) {
                    gd.focus_pane = (ev.button == 5) ? 0 : 1; // Left=ASSIGN FROM, Right=ASSIGN TO
                } else {
                    gd.focus_pane = 1 - gd.focus_pane;
                }
            } else if (ev.button == 3 || ev.button == 7) { // DEL GRP
                gd.confirm_open = true;
            }
            break;

        case EventType::TUI_ENTER:
            gd.confirm_open = true;
            break;

        case EventType::TUI_ESC:
            app.switch_screen(ScreenId::MENU);
            break;

        default:
            break;
    }
}

void render_group_del_tft(AppController& app, Graphics& gfx) {
    const ColorScheme& sc  = app.active_scheme();
    const GroupDelState& gd = app.group_del;
    gfx.fill(sc.background);

    int gids[MemoryBank::MAX_GROUPS];
    int gn = app.memories.sorted_group_ids(gids);
    if (gn == 0) {
        ui::draw_modal_popup(gfx, sc, 24, 18, 259, 54, "NO GROUPS TO DELETE", nullptr, false);
        const char* labels[4] = { "EXIT", "", "", "" };
        const bool  hi[4]     = { true, false, false, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
        return;
    }

    int s_idx   = std::clamp(gd.src_idx, 0, gn - 1);
    int src_gid = gids[s_idx];
    int members = app.memories.group_member_count(src_gid);

    char mem_stat[20]{};
    std::snprintf(mem_stat, sizeof(mem_stat), "MEMBERS: %d", members);
    ui::draw_top_banner(gfx, sc, gd.focus_pane == 0 ? "DELETE GROUP" : "ASSIGN TO", mem_stat);
    ui::draw_encoder_sidebar(gfx, sc, app.knob_phase(), "SEL", nullptr, nullptr, app.tuning.line_tx);

    // Left Wheel: Source group (3..118, 17..61)
    ui::draw_3row_wheel(gfx, sc, 3, 17, 118, 61, gd.focus_pane == 0,
                        s_idx > 0 ? app.memories.group(gids[s_idx - 1]).name : nullptr,
                        app.memories.group(src_gid).name,
                        s_idx + 1 < gn ? app.memories.group(gids[s_idx + 1]).name : nullptr);

    ui::draw_arrow_right(gfx, 122, 35, sc.secondary_text);

    // Right Wheel: Destination group ("NONE" + other groups) (137..252, 17..61)
    int dst_ids[MemoryBank::MAX_GROUPS + 1];
    int dst_n = build_dest_groups(app.memories, src_gid, dst_ids);
    int d_idx = std::clamp(gd.dst_idx, 0, dst_n - 1);
    auto dst_lbl = [&](int k) -> const char* {
        if (k < 0 || k >= dst_n) return nullptr;
        return (dst_ids[k] < 0) ? "NONE" : app.memories.group(dst_ids[k]).name;
    };
    ui::draw_3row_wheel(gfx, sc, 137, 17, 252, 61, gd.focus_pane == 1,
                        dst_lbl(d_idx - 1), dst_lbl(d_idx), dst_lbl(d_idx + 1));

    if (gd.confirm_open) {
        char l1[28]{}, l2[28]{};
        const char* sname = app.memories.group(src_gid).name;
        if (members == 0) {
            std::snprintf(l1, sizeof(l1), "DELETE %s?", sname);
            std::strcpy(l2, "GROUP HAS ZERO MEMBERS");
        } else if (dst_ids[d_idx] < 0) {
            std::snprintf(l1, sizeof(l1), "DELETE %s", sname);
            std::strcpy(l2, "WITH NO ASSIGNMENT?");
        } else {
            std::snprintf(l1, sizeof(l1), "DELETE %s?", sname);
            std::snprintf(l2, sizeof(l2), "ASSIGN TO %s", app.memories.group(dst_ids[d_idx]).name);
        }
        ui::draw_modal_popup(gfx, sc, 7, 17, 248, 59, l1, l2, true);
        const char* labels[4] = { "BACK", "CONFIRM", "", "" };
        const bool  hi[4]     = { false, true, false, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
        return;
    }

    const char* labels[4] = { "CANCEL", "", "DEL GRP", "" };
    const bool  hi[4]     = { false, false, true, false };
    ui::draw_softkey_bar(gfx, sc, labels, hi);
    ui::draw_dual_focus_softkey_icon(gfx, sc, 72, 140, gd.focus_pane);
}

} // namespace vfo
