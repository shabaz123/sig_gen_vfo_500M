#include "ui/app_state.h"
#include "ui/ui_widgets.h"
#include "rf/sweep_engine.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>

namespace vfo {

// ============================================================================
// 1. IF PROFILE MANAGER SCREEN — matching if_prof_mockup.py
// ============================================================================

namespace {

int build_if_wheel_slots(const IfProfileManager& mgr, int out_slots[IfProfileManager::MAX_PROFILES + 1]) {
    int slots[IfProfileManager::MAX_PROFILES];
    int n = mgr.sorted_slots(slots);
    for (int i = 0; i < n; ++i) out_slots[i] = slots[i];
    if (n < IfProfileManager::MAX_PROFILES) {
        out_slots[n++] = -1; // -1 = "+ NEW"
    }
    return n;
}

enum class IfField : uint8_t { LOW_RF = 0, HIGH_RF = 1, IF_FREQ = 2, MODE = 3 };

int build_if_review_fields(const IfProfile& draft, bool tx_side, IfField out[4]) {
    int n = 0;
    bool is_def = (std::strcmp(draft.name, "DEFAULT") == 0);
    const IfConversion& c = tx_side ? draft.tx : draft.rx;
    if (!is_def) {
        out[n++] = IfField::LOW_RF;
        out[n++] = IfField::HIGH_RF;
    }
    if (c.mode != IfConvMode::DIRECT) {
        out[n++] = IfField::IF_FREQ;
    }
    out[n++] = IfField::MODE;
    return n;
}

constexpr int64_t IF_RF_STEPS[4]   = { 100000000LL, 10000000LL, 1000000LL, 100000LL };
constexpr int64_t IF_FREQ_STEPS[6] = { 100000000LL, 10000000LL, 1000000LL, 100000LL, 10000LL, 1000LL };

void format_mhz_1dp(int64_t hz, char* out, int sz) {
    int64_t tenths = (std::llabs(hz) + 50000LL) / 100000LL;
    std::snprintf(out, static_cast<size_t>(sz), "%s%lld.%lld",
                  hz < 0 ? "-" : "", static_cast<long long>(tenths / 10LL), static_cast<long long>(tenths % 10LL));
}

void format_mhz_3dp(int64_t hz, char* out, int sz) {
    int64_t khz = (std::llabs(hz) + 500LL) / 1000LL;
    std::snprintf(out, static_cast<size_t>(sz), "%s%lld.%03lld",
                  hz < 0 ? "-" : "", static_cast<long long>(khz / 1000LL), static_cast<long long>(khz % 1000LL));
}

} // namespace

void begin_if_prof_screen(AppController& app, ScreenId ret_scr, int jump_to_slot) {
    IfProfScreenState& ifs = app.if_screen;
    ifs = IfProfScreenState{};
    ifs.return_screen = ret_scr;
    ifs.sub = IfProfScreenState::Sub::MANAGER;

    if (jump_to_slot >= 0 && jump_to_slot < IfProfileManager::MAX_PROFILES &&
        app.if_profiles.profile(jump_to_slot).active) {
        int w_slots[IfProfileManager::MAX_PROFILES + 1];
        int wn = build_if_wheel_slots(app.if_profiles, w_slots);
        for (int i = 0; i < wn; ++i) {
            if (w_slots[i] == jump_to_slot) { ifs.wheel_idx = i; break; }
        }
    }
    app.switch_screen(ScreenId::IF_PROFILES);
}

void handle_if_prof_event(AppController& app, const UiEvent& ev) {
    IfProfScreenState& ifs = app.if_screen;
    int w_slots[IfProfileManager::MAX_PROFILES + 1];
    int wn = build_if_wheel_slots(app.if_profiles, w_slots);
    ifs.wheel_idx = std::clamp(ifs.wheel_idx, 0, wn - 1);

    if (ifs.sub == IfProfScreenState::Sub::ERROR_MODAL) {
        if (ev.type == EventType::SW_SHORT || ev.type == EventType::TUI_ESC || ev.type == EventType::TUI_ENTER) {
            ifs.sub = ifs.error_return;
        }
        return;
    }

    if (ifs.sub == IfProfScreenState::Sub::CONFIRM_DEL) {
        if (ev.type == EventType::SW_SHORT) {
            if (ev.button == 1) ifs.sub = IfProfScreenState::Sub::MANAGER;
            else if (ev.button == 2 || ev.button == 7) {
                int slot = w_slots[ifs.wheel_idx];
                if (slot > 0) {
                    app.if_profiles.delete_profile(slot);
                    app.commit_metadata_nvram();
                    app.refresh_rf_chain();
                }
                ifs.wheel_idx = 0;
                ifs.sub = IfProfScreenState::Sub::MANAGER;
            }
        } else if (ev.type == EventType::TUI_ENTER) {
            UiEvent c_ev{}; c_ev.type = EventType::SW_SHORT; c_ev.button = 2; c_ev.from_tui = ev.from_tui;
            handle_if_prof_event(app, c_ev);
        } else if (ev.type == EventType::TUI_ESC) {
            ifs.sub = IfProfScreenState::Sub::MANAGER;
        }
        return;
    }

    if (ifs.sub == IfProfScreenState::Sub::CONFIRM_SAVE) {
        if (ev.type == EventType::SW_SHORT) {
            if (ev.button == 1) ifs.sub = IfProfScreenState::Sub::REVIEW;
            else if (ev.button == 2 || ev.button == 7) {
                int saved_slot = ifs.editing_slot;
                if (saved_slot < 0) {
                    saved_slot = app.if_profiles.create_profile(ifs.draft);
                } else {
                    app.if_profiles.profile_mut(saved_slot) = ifs.draft;
                }
                app.commit_metadata_nvram();
                app.refresh_rf_chain();

                int new_wn = build_if_wheel_slots(app.if_profiles, w_slots);
                for (int i = 0; i < new_wn; ++i) {
                    if (w_slots[i] == saved_slot) { ifs.wheel_idx = i; break; }
                }
                ifs.sub = IfProfScreenState::Sub::MANAGER;
            }
        } else if (ev.type == EventType::TUI_ENTER) {
            UiEvent s_ev{}; s_ev.type = EventType::SW_SHORT; s_ev.button = 2; s_ev.from_tui = ev.from_tui;
            handle_if_prof_event(app, s_ev);
        } else if (ev.type == EventType::TUI_ESC) {
            ifs.sub = IfProfScreenState::Sub::REVIEW;
        }
        return;
    }

    if (ifs.sub == IfProfScreenState::Sub::MANAGER) {
        int sel_slot = w_slots[ifs.wheel_idx];
        if (ev.type == EventType::ENCODER_STEP) {
            ifs.wheel_idx = std::clamp(ifs.wheel_idx + static_cast<int>(ev.delta), 0, wn - 1);
        } else if (ev.type == EventType::SW_SHORT) {
            if (ev.button == 1) { // BACK
                app.vfo_view.oor_dismissed = false;
                app.refresh_rf_chain();
                app.switch_screen(ifs.return_screen);
            } else if (ev.button == 2 && sel_slot > 0) { // DELETE user profile
                ifs.sub = IfProfScreenState::Sub::CONFIRM_DEL;
            } else if (ev.button == 3 || ev.button == 7) { // EDIT or CREATE
                if (sel_slot < 0) {
                    app.open_text_entry("NEW: IF PROFILE", "", ScreenId::IF_PROFILES,
                                        TextEntryPurpose::IF_NEW_PROFILE);
                } else {
                    ifs.editing_slot = sel_slot;
                    ifs.draft        = app.if_profiles.profile(sel_slot);
                    ifs.tx_side      = false;
                    ifs.focus_idx    = 0;
                    ifs.sub          = IfProfScreenState::Sub::REVIEW;
                }
            }
        } else if (ev.type == EventType::TUI_ENTER) {
            UiEvent o_ev{}; o_ev.type = EventType::SW_SHORT; o_ev.button = 3; o_ev.from_tui = ev.from_tui;
            handle_if_prof_event(app, o_ev);
        } else if (ev.type == EventType::TUI_ESC) {
            app.vfo_view.oor_dismissed = false;
            app.refresh_rf_chain();
            app.switch_screen(ifs.return_screen);
        }
        return;
    }

    IfField fields[4];
    int fn = build_if_review_fields(ifs.draft, ifs.tx_side, fields);
    ifs.focus_idx = std::clamp(ifs.focus_idx, 0, fn - 1);
    IfField cur_f = fields[ifs.focus_idx];

    if (ifs.sub == IfProfScreenState::Sub::REVIEW) {
        if (ev.type == EventType::ENCODER_STEP) {
            ifs.focus_idx = std::clamp(ifs.focus_idx + static_cast<int>(ev.delta), 0, fn - 1);
        } else if (ev.type == EventType::SW_SHORT) {
            if (ev.button == 1) { // CANCEL
                ifs.sub = IfProfScreenState::Sub::MANAGER;
            } else if (ev.button == 2 || ev.button == 7) { // EDIT focused field
                ifs.field_snapshot = ifs.draft;
                ifs.digit_idx      = 2; // 1 MHz default step
                ifs.sub            = IfProfScreenState::Sub::FIELD_EDIT;
            } else if (ev.button == 3) { // SAVE
                const char* conflict = nullptr;
                const char* err = app.if_profiles.validate_candidate(ifs.draft, ifs.editing_slot, &conflict);
                if (err) {
                    std::strncpy(ifs.err_line1, err, sizeof(ifs.err_line1) - 1);
                    std::strncpy(ifs.err_line2, conflict ? conflict : "", sizeof(ifs.err_line2) - 1);
                    ifs.error_return = IfProfScreenState::Sub::REVIEW;
                    ifs.sub = IfProfScreenState::Sub::ERROR_MODAL;
                } else {
                    ifs.sub = IfProfScreenState::Sub::CONFIRM_SAVE;
                }
            } else if (ev.button == 4) { // Toggle RX <-> TX view
                ifs.tx_side   = !ifs.tx_side;
                ifs.focus_idx = 0;
            }
        } else if (ev.type == EventType::TUI_ENTER) {
            UiEvent c_ev{}; c_ev.type = EventType::SW_SHORT; c_ev.button = 2; c_ev.from_tui = ev.from_tui;
            handle_if_prof_event(app, c_ev);
        } else if (ev.type == EventType::TUI_ESC) {
            ifs.sub = IfProfScreenState::Sub::MANAGER;
        }
        return;
    }

    // Sub::FIELD_EDIT
    IfConversion& conv = ifs.tx_side ? ifs.draft.tx : ifs.draft.rx;
    if (ev.type == EventType::ENCODER_STEP) {
        int d = ev.delta;
        if (cur_f == IfField::MODE) {
            int m = std::clamp(static_cast<int>(conv.mode) + d, 0, 3);
            conv.mode = static_cast<IfConvMode>(m);
            int new_fn = build_if_review_fields(ifs.draft, ifs.tx_side, fields);
            ifs.focus_idx = new_fn - 1;
        } else if (cur_f == IfField::IF_FREQ) {
            int s_idx = std::clamp(ifs.digit_idx, 0, 5);
            int64_t lo_lim = 0, hi_lim = 0;
            IfProfileManager::compute_if_limits(ifs.draft.low_hz, ifs.draft.high_hz, conv.mode, lo_lim, hi_lim);
            if (lo_lim <= hi_lim) {
                conv.if_hz = std::clamp(conv.if_hz + d * IF_FREQ_STEPS[s_idx], lo_lim, hi_lim);
            }
        } else if (cur_f == IfField::LOW_RF) {
            int s_idx = std::clamp(ifs.digit_idx, 0, 3);
            ifs.draft.low_hz = std::clamp(ifs.draft.low_hz + d * IF_RF_STEPS[s_idx],
                                          IfProfileManager::RF_MIN_HZ, ifs.draft.high_hz);
        } else if (cur_f == IfField::HIGH_RF) {
            int s_idx = std::clamp(ifs.digit_idx, 0, 3);
            ifs.draft.high_hz = std::clamp(ifs.draft.high_hz + d * IF_RF_STEPS[s_idx],
                                           ifs.draft.low_hz, IfProfileManager::RF_MAX_HZ);
        }
    } else if (ev.type == EventType::SW_SHORT) {
        if (ev.button == 1) { // CANCEL field edit
            ifs.draft = ifs.field_snapshot;
            ifs.sub   = IfProfScreenState::Sub::REVIEW;
        } else if (ev.button == 2 || ev.button == 7) { // DONE
            ifs.sub = IfProfScreenState::Sub::REVIEW;
        } else if (ev.button == 5 || ev.button == 6) {
            int dir = (ev.button == 6) ? 1 : -1;
            if (cur_f == IfField::MODE) {
                int m = std::clamp(static_cast<int>(conv.mode) + dir, 0, 3);
                conv.mode = static_cast<IfConvMode>(m);
                int new_fn = build_if_review_fields(ifs.draft, ifs.tx_side, fields);
                ifs.focus_idx = new_fn - 1;
            } else {
                int max_d = (cur_f == IfField::IF_FREQ) ? 5 : 3;
                ifs.digit_idx = std::clamp(ifs.digit_idx + dir, 0, max_d);
            }
        }
    } else if (ev.type == EventType::TUI_ENTER || ev.type == EventType::TUI_ESC) {
        ifs.sub = IfProfScreenState::Sub::REVIEW;
    }
}

void render_if_prof_tft(AppController& app, Graphics& gfx) {
    const ColorScheme& sc     = app.active_scheme();
    const IfProfScreenState& ifs = app.if_screen;
    gfx.fill(sc.background);

    if (ifs.sub == IfProfScreenState::Sub::MANAGER || ifs.sub == IfProfScreenState::Sub::CONFIRM_DEL ||
        (ifs.sub == IfProfScreenState::Sub::ERROR_MODAL && ifs.error_return == IfProfScreenState::Sub::MANAGER)) {
        ui::draw_top_banner(gfx, sc, "IF PROFILE MANAGER");
        ui::draw_encoder_sidebar(gfx, sc, app.knob_phase(), "SEL", nullptr, nullptr, app.tuning.line_tx);

        draw_string(gfx, barlow_semicondensed_medium_15, 6, 44, "PROFILE NAME", sc.secondary_text, sc.background);

        int w_slots[IfProfileManager::MAX_PROFILES + 1];
        int wn = build_if_wheel_slots(app.if_profiles, w_slots);
        int idx = std::clamp(ifs.wheel_idx, 0, wn - 1);
        auto w_lbl = [&](int k) -> const char* {
            if (k < 0 || k >= wn) return nullptr;
            return (w_slots[k] < 0) ? "+ NEW" : app.if_profiles.profile(w_slots[k]).name;
        };

        ui::draw_3row_wheel(gfx, sc, 118, 17, 250, 61, true,
                            w_lbl(idx - 1), w_lbl(idx), w_lbl(idx + 1));

        if (ifs.sub == IfProfScreenState::Sub::CONFIRM_DEL) {
            char l1[28]{};
            std::snprintf(l1, sizeof(l1), "DELETE %s?", w_lbl(idx));
            ui::draw_modal_popup(gfx, sc, 10, 17, 246, 59, l1, "DEFAULT PROFILE WILL APPLY", true);
            const char* labels[4] = { "BACK", "CONFIRM", "", "" };
            const bool  hi[4]     = { false, true, false, false };
            ui::draw_softkey_bar(gfx, sc, labels, hi);
            return;
        }
        if (ifs.sub == IfProfScreenState::Sub::ERROR_MODAL) {
            ui::draw_modal_popup(gfx, sc, 16, 18, 244, 56, ifs.err_line1, ifs.err_line2, true);
            const char* labels[4] = { "BACK", "", "", "" };
            const bool  hi[4]     = { true, false, false, false };
            ui::draw_softkey_bar(gfx, sc, labels, hi);
            return;
        }

        int sel_s = w_slots[idx];
        const char* sw2 = (sel_s > 0) ? "DELETE" : "";
        const char* sw3 = (sel_s < 0) ? "CREATE" : "EDIT";
        const char* labels[4] = { "BACK", sw2, sw3, "" };
        const bool  hi[4]     = { false, false, true, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
        return;
    }

    // Mixer Block Diagram Review / Field Edit Screen
    bool is_def = (std::strcmp(ifs.draft.name, "DEFAULT") == 0);
    char hdr[32]{};
    if (is_def) std::strcpy(hdr, "DEF. (FALLBACK) EDIT");
    else        std::snprintf(hdr, sizeof(hdr), "IF PROFILE: %s", ifs.draft.name);
    ui::draw_top_banner(gfx, sc, hdr, ifs.tx_side ? "SIDE: TX" : "SIDE: RX");

    bool in_field = (ifs.sub == IfProfScreenState::Sub::FIELD_EDIT);
    IfField fields[4];
    int fn = build_if_review_fields(ifs.draft, ifs.tx_side, fields);
    IfField cur_f = fields[std::clamp(ifs.focus_idx, 0, fn - 1)];
    const IfConversion& conv = ifs.tx_side ? ifs.draft.tx : ifs.draft.rx;

    const char* sb_top = "SEL";
    const char* sb_b1  = nullptr;
    const char* sb_b2  = nullptr;
    if (in_field && cur_f != IfField::MODE) {
        static const char* IF_STEP_LBL[6] = { "100M", "10M", "1M", "100k", "10k", "1k" };
        sb_top = "FREQ";
        sb_b1  = "STEP";
        sb_b2  = IF_STEP_LBL[std::clamp(ifs.digit_idx, 0, (cur_f == IfField::IF_FREQ) ? 5 : 3)];
    } else if (in_field) {
        sb_top = "#";
    }
    ui::draw_encoder_sidebar(gfx, sc, app.knob_phase(), sb_top, sb_b1, sb_b2, app.tuning.line_tx);

    auto draw_if_num_field = [&](int x0, int y0, int x1, int y1, int64_t hz, int dp, bool foc) {
        uint16_t bb = ui::draw_focus_box(gfx, sc, x0, y0, x1, y1, foc, in_field);
        uint16_t fg = ui::focus_field_color(sc, foc, in_field);
        char s[24]{};
        if (foc && in_field) {
            if (dp == 1) {
                int64_t tenths = (std::llabs(hz) + 50000LL) / 100000LL;
                std::snprintf(s, sizeof(s), "%03lld.%lld",
                              static_cast<long long>(tenths / 10LL), static_cast<long long>(tenths % 10LL));
            } else {
                int64_t khz = (std::llabs(hz) + 500LL) / 1000LL;
                std::snprintf(s, sizeof(s), "%03lld.%03lld",
                              static_cast<long long>(khz / 1000LL), static_cast<long long>(khz % 1000LL));
            }
            int max_d = (dp == 1) ? 3 : 5;
            int pow10 = max_d - std::clamp(ifs.digit_idx, 0, max_d);
            int hi_s = -1, hi_e = -1;
            ui::find_step_digit_span(s, pow10, 1, hi_s, hi_e);
            int w = measure_string(barlow_semicondensed_medium_15, s);
            int tx = x0 + ((x1 - x0 + 1) - w) / 2;
            ui::draw_aa_with_cursor(gfx, barlow_semicondensed_medium_15, tx, y1 - 2, s, fg, bb,
                                    hi_s, hi_e, sc.field_digit_text, sc.field_digit_bg,
                                    y0 + 2, y1 - 2);
        } else {
            if (dp == 1) format_mhz_1dp(hz, s, sizeof(s));
            else         format_mhz_3dp(hz, s, sizeof(s));
            draw_string_center(gfx, barlow_semicondensed_medium_15, x0 + 1, x1 - 1, y1 - 2, s, fg, bb);
        }
    };

    // Left of mixer: RF range (or RX ANY / TX ANY for DEFAULT)
    if (is_def) {
        draw_string(gfx, barlow_semicondensed_medium_15, 64, 30,
                    ifs.tx_side ? "TX ANY" : "RX ANY",
                    in_field ? sc.field_dimmed : sc.field_idle, sc.background);
    } else {
        bool foc_lo = (cur_f == IfField::LOW_RF);
        bool foc_hi = (cur_f == IfField::HIGH_RF);
        draw_string(gfx, smallwide_10, 3, 27, ifs.tx_side ? "TX" : "RX",
                    in_field ? sc.field_dimmed : sc.secondary_text, sc.background);

        draw_if_num_field(21, 16, 61, 31, ifs.draft.low_hz, 1, foc_lo);
        draw_string(gfx, barlow_semicondensed_medium_15, 63, 29, "-",
                    in_field ? sc.field_dimmed : sc.secondary_text, sc.background);
        draw_if_num_field(71, 16, 111, 31, ifs.draft.high_hz, 1, foc_hi);
    }

    // Center RF Mixer Symbol: circle at (136, 25, r=9) with X cross, LO arrow up, and signal flow arrows!
    int mcx = 136, mcy = 25;
    uint16_t mix_c = in_field ? sc.field_dimmed : sc.accent;
    uint16_t arr_c = in_field ? sc.field_dimmed : sc.secondary_text;
    gfx.circle(mcx, mcy, 9, mix_c);
    gfx.line(mcx - 5, mcy - 5, mcx + 5, mcy + 5, mix_c);
    gfx.line(mcx - 5, mcy + 5, mcx + 5, mcy - 5, mix_c);
    // LO injection arrow pointing up from bottom into mixer
    gfx.vline(mcx, 35, 11, mix_c);
    gfx.line(mcx - 3, 38, mcx, 35, mix_c);
    gfx.line(mcx + 3, 38, mcx, 35, mix_c);
    // Horizontal signal flow arrows: -> in RX, <- in TX!
    if (!ifs.tx_side) {
        ui::draw_arrow_right(gfx, 113, 20, arr_c);
        ui::draw_arrow_right(gfx, 148, 20, arr_c);
    } else {
        ui::draw_arrow_left(gfx, 113, 20, arr_c);
        ui::draw_arrow_left(gfx, 148, 20, arr_c);
    }

    // Right of mixer: IF frequency (or BASEBAND) + Mode
    if (conv.mode == IfConvMode::DIRECT) {
        draw_string(gfx, barlow_semicondensed_medium_15, 164, 29, "BASEBAND",
                    in_field ? sc.field_dimmed : sc.field_idle, sc.background);
    } else {
        bool foc_if = (cur_f == IfField::IF_FREQ);
        draw_string(gfx, smallwide_10, 163, 27, "IF",
                    in_field ? sc.field_dimmed : sc.secondary_text, sc.background);
        draw_if_num_field(178, 16, 251, 31, conv.if_hz, 3, foc_if);
    }

    bool foc_mode = (cur_f == IfField::MODE);
    uint16_t bb_mode = ui::draw_focus_box(gfx, sc, 163, 34, 251, 49, foc_mode, in_field);
    draw_string_center(gfx, barlow_semicondensed_medium_15, 164, 250, 47,
                       if_mode_to_str(conv.mode),
                       ui::focus_field_color(sc, foc_mode, in_field), bb_mode);

    // Bottom VFO summary formula / range (y=61)
    if (!IfProfileManager::valid_conv_range(ifs.draft, conv)) {
        draw_string_center(gfx, smallwide_10, 2, 252, 61, "VFO: INVALID", sc.tx, sc.background);
    } else if (is_def) {
        char f_sum[48]{};
        char ifs_m[24]{};
        format_mhz_3dp(conv.if_hz, ifs_m, sizeof(ifs_m));
        const char* s_tag = ifs.tx_side ? "TX" : "RX";
        if (conv.mode == IfConvMode::DIRECT)        std::snprintf(f_sum, sizeof(f_sum), "VFO = %s", s_tag);
        else if (conv.mode == IfConvMode::HI_SIDE)  std::snprintf(f_sum, sizeof(f_sum), "VFO = %s + %s MHz", s_tag, ifs_m);
        else if (conv.mode == IfConvMode::LO_SIDE)  std::snprintf(f_sum, sizeof(f_sum), "VFO = %s - %s MHz", s_tag, ifs_m);
        else                                        std::snprintf(f_sum, sizeof(f_sum), "VFO = %s - %s MHz", ifs_m, s_tag);
        draw_string_center(gfx, smallwide_10, 2, 252, 61, f_sum, sc.secondary_text, sc.background);
    } else {
        int64_t v1 = IfProfileManager::compute_vfo_hz(ifs.draft.low_hz,  conv);
        int64_t v2 = IfProfileManager::compute_vfo_hz(ifs.draft.high_hz, conv);
        if (v1 > v2) std::swap(v1, v2);
        char vs1[24]{}, vs2[24]{}, v_sum[64]{};
        format_mhz_1dp(v1, vs1, sizeof(vs1));
        format_mhz_1dp(v2, vs2, sizeof(vs2));
        std::snprintf(v_sum, sizeof(v_sum), "VFO %s - %s MHz", vs1, vs2);
        draw_string_center(gfx, smallwide_10, 2, 252, 61, v_sum, sc.secondary_text, sc.background);
    }

    if (ifs.sub == IfProfScreenState::Sub::CONFIRM_SAVE) {
        char l1[28]{};
        std::snprintf(l1, sizeof(l1), "SAVE %s?", ifs.draft.name);
        ui::draw_modal_popup(gfx, sc, 12, 17, 244, 59, l1, "SAVE RX AND TX SETTINGS", false);
        const char* labels[4] = { "BACK", "CONFIRM", "", "" };
        const bool  hi[4]     = { false, true, false, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
        return;
    }

    if (ifs.sub == IfProfScreenState::Sub::ERROR_MODAL) {
        ui::draw_modal_popup(gfx, sc, 12, 17, 244, 59, ifs.err_line1, ifs.err_line2, true);
        const char* labels[4] = { "BACK", "", "", "" };
        const bool  hi[4]     = { true, false, false, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
        return;
    }

    if (in_field) {
        const char* labels[4] = { "CANCEL", "DONE", "", "" };
        const bool  hi[4]     = { false, true, false, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
    } else {
        bool valid = (app.if_profiles.validate_candidate(ifs.draft, ifs.editing_slot) == nullptr);
        const char* labels[4] = { "CANCEL", "EDIT", "SAVE", "" };
        const bool  hi[4]     = { false, false, valid, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);

        // Split Half-Button SW4: left half "RX" (214..247), right half "TX" (249..282)
        uint16_t rx_bg = !ifs.tx_side ? sc.button_indicator_bg   : sc.button_bg;
        uint16_t rx_fg = !ifs.tx_side ? sc.button_indicator_text : sc.button_text;
        uint16_t tx_bg =  ifs.tx_side ? sc.button_indicator_bg   : sc.button_bg;
        uint16_t tx_fg =  ifs.tx_side ? sc.button_indicator_text : sc.button_text;
        gfx.rect_incl(214, 63, 247, 75, rx_bg, true);
        gfx.rect_incl(249, 63, 282, 75, tx_bg, true);
        draw_string_center(gfx, barlow_semicondensed_medium_15, 214, 247, 75, "RX", rx_fg, rx_bg);
        draw_string_center(gfx, barlow_semicondensed_medium_15, 249, 282, 75, "TX", tx_fg, tx_bg);
    }
}

// ============================================================================
// 2. COLOR SCHEMES SCREEN — matching color-scheme-mockup.png & spec lines 251-269
// ============================================================================

void begin_color_scheme_screen(AppController& app) {
    ColorSchemeScreenState& cs = app.color_screen;
    cs.focus_pane  = 0;
    cs.target_idx  = static_cast<int>(ThemeTarget::FREQ_VIEW);
    cs.scheme_idx  = static_cast<int>(app.themes.freq_view);
    cs.dirty_nvram = false;
    app.switch_screen(ScreenId::COLOR_SCHEMES);
}

void handle_color_scheme_event(AppController& app, const UiEvent& ev) {
    ColorSchemeScreenState& cs = app.color_screen;

    switch (ev.type) {
        case EventType::ENCODER_STEP:
            if (cs.focus_pane == 0) {
                cs.scheme_idx = std::clamp(cs.scheme_idx + static_cast<int>(ev.delta),
                                           0, static_cast<int>(ThemeId::COUNT) - 1);
            } else {
                cs.target_idx = std::clamp(cs.target_idx + static_cast<int>(ev.delta),
                                           0, static_cast<int>(ThemeTarget::COUNT) - 1);
            }
            break;

        case EventType::SW_SHORT:
            if (ev.button == 1) { // EXIT -> save to Flash if any theme changes were made!
                if (cs.dirty_nvram) {
                    app.commit_metadata_nvram();
                    cs.dirty_nvram = false;
                }
                app.switch_screen(ScreenId::MENU);
            } else if (ev.button == 2) {
                cs.focus_pane = 1 - cs.focus_pane;
            } else if (ev.button == 5 || ev.button == 6) {
                cs.focus_pane = ev.from_tui ? ((ev.button == 5) ? 0 : 1) : (1 - cs.focus_pane);
            } else if (ev.button == 3 || ev.button == 7) { // SET
                ThemeId tid     = static_cast<ThemeId>(cs.scheme_idx);
                ThemeTarget tgt = static_cast<ThemeTarget>(cs.target_idx);
                app.themes.assign(tgt, tid);
                cs.dirty_nvram = true;
            }
            break;

        case EventType::TUI_ENTER: {
            ThemeId tid     = static_cast<ThemeId>(cs.scheme_idx);
            ThemeTarget tgt = static_cast<ThemeTarget>(cs.target_idx);
            app.themes.assign(tgt, tid);
            cs.dirty_nvram = true;
            break;
        }

        case EventType::TUI_ESC:
            if (cs.dirty_nvram) {
                app.commit_metadata_nvram();
                cs.dirty_nvram = false;
            }
            app.switch_screen(ScreenId::MENU);
            break;

        default:
            break;
    }
}

void render_color_scheme_tft(AppController& app, Graphics& gfx) {
    // Always rendered in monochrome chrome so swatch colors stand out cleanly!
    const ColorScheme& mono = get_monochrome_scheme();
    const ColorSchemeScreenState& cs = app.color_screen;

    ThemeId     sel_theme  = static_cast<ThemeId>(cs.scheme_idx);
    ThemeTarget sel_target = static_cast<ThemeTarget>(cs.target_idx);

    bool already_assigned = (sel_target == ThemeTarget::ALL)
                            ? app.themes.is_assigned_to_all(sel_theme)
                            : (app.themes.get_for_target(sel_target) == sel_theme);

    gfx.fill(mono.background);
    ui::draw_top_banner(gfx, mono, "THEME: ASSIGN TO", already_assigned ? "ASSIGNED" : nullptr);
    ui::draw_encoder_sidebar(gfx, mono, app.knob_phase(), "SEL", nullptr, nullptr, false);

    // Left Wheel: Scheme Name (4..120, 15..48)
    auto scheme_lbl = [](int idx) -> const char* {
        if (idx < 0 || idx >= static_cast<int>(ThemeId::COUNT)) return nullptr;
        return get_color_scheme(static_cast<ThemeId>(idx)).ui_label;
    };
    ui::draw_3row_wheel(gfx, mono, 4, 15, 120, 49, cs.focus_pane == 0,
                        scheme_lbl(cs.scheme_idx - 1),
                        scheme_lbl(cs.scheme_idx),
                        scheme_lbl(cs.scheme_idx + 1));

    // 6-Swatch Preview Bar below Left Wheel (4..120, 51..61):
    // Pos 1 (background) = double width (34 px), Pos 2..6 = 16 px each (total interior = 114 px)
    const ColorScheme& preview = get_color_scheme(sel_theme);
    uint16_t swatches[6] = {
        preview.background,
        preview.banner_bg,
        preview.banner_text,
        preview.frequency,
        preview.secondary_text,
        preview.accent
    };
    gfx.rect_incl(4, 51, 120, 61, mono.scale_border, false);
    int sx = 5;
    for (int i = 0; i < 6; ++i) {
        int sw = (i == 0) ? 35 : 16;
        gfx.fill_rect(sx, 52, sw, 9, swatches[i]);
        sx += sw;
    }

    // Center Arrow
    ui::draw_arrow_right(gfx, 123, 28, mono.secondary_text);

    // Right Wheel: Target (ALL, FREQ VIEW, MEM VIEW, SPECTRUM, MENU) (136..252, 15..48)
    auto target_lbl = [](int idx) -> const char* {
        if (idx < 0 || idx >= static_cast<int>(ThemeTarget::COUNT)) return nullptr;
        return theme_target_label(static_cast<ThemeTarget>(idx));
    };
    ui::draw_3row_wheel(gfx, mono, 136, 15, 252, 49, cs.focus_pane == 1,
                        target_lbl(cs.target_idx - 1),
                        target_lbl(cs.target_idx),
                        target_lbl(cs.target_idx + 1));

    // Status Box below Right Wheel: "NOW: <SCHEME>" (136..252, 51..61)
    gfx.rect_incl(136, 51, 252, 61, mono.scale_bg, true);
    char now_txt[28]{};
    if (sel_target == ThemeTarget::ALL && !app.themes.is_assigned_to_all(app.themes.freq_view)) {
        std::strcpy(now_txt, "NOW: MIXED");
    } else {
        ThemeId cur_t = app.themes.get_for_target(sel_target);
        std::snprintf(now_txt, sizeof(now_txt), "NOW: %s", get_color_scheme(cur_t).ui_label);
    }
    draw_string_center(gfx, barlow_condensed_semibold_10, 137, 251, 60, now_txt, mono.secondary_text, mono.scale_bg);

    const char* labels[4] = { "EXIT", "", "SET", "" };
    const bool  hi[4]     = { false, false, !already_assigned, false };
    ui::draw_softkey_bar(gfx, mono, labels, hi);
    ui::draw_dual_focus_softkey_icon(gfx, mono, 72, 140, cs.focus_pane);
}

// ============================================================================
// 3. CONFIG SCREEN (with Smooth Pixel-Row Scrolling!) & LIVE CALIBRATION SCREEN
// ============================================================================

namespace {
constexpr int64_t CFG_FREQ_STEPS[7] = {
    100000000LL, 10000000LL, 1000000LL, 100000LL, 10000LL, 1000LL, 100LL
};
} // namespace

void begin_config_screen(AppController& app, ScreenId ret_scr, int jump_to_vis_idx) {
    ConfigScreenState& cs = app.cfg_screen;
    cs.return_screen       = ret_scr;
    cs.editing             = false;
    cs.confirm_open        = false;
    cs.error_open          = false;
    cs.modified_since_open = false;

    int vis[ConfigEngine::DESCRIPTOR_COUNT];
    int vn = app.config.visible_descriptors(vis);
    if (jump_to_vis_idx >= 0 && jump_to_vis_idx < vn) {
        cs.selected_row = jump_to_vis_idx;
    } else {
        cs.selected_row = std::clamp(cs.selected_row, 0, std::max(0, vn - 1));
    }
    cs.target_px = cs.selected_row * 16;
    cs.scroll_px = cs.target_px;
    app.switch_screen(ScreenId::CONFIG);
}

void handle_config_event(AppController& app, const UiEvent& ev) {
    ConfigScreenState& cs = app.cfg_screen;
    int vis[ConfigEngine::DESCRIPTOR_COUNT];
    int vn = app.config.visible_descriptors(vis);
    if (vn == 0) return;
    cs.selected_row = std::clamp(cs.selected_row, 0, vn - 1);

    if (cs.error_open) {
        if (ev.type == EventType::SW_SHORT || ev.type == EventType::TUI_ESC || ev.type == EventType::TUI_ENTER) {
            cs.error_open = false;
        }
        return;
    }

    if (cs.confirm_open) {
        if (ev.type == EventType::SW_SHORT) {
            if (ev.button == 1) {
                cs.confirm_open = false;
            } else if (ev.button == 2 || ev.button == 7) {
                cs.confirm_open = false;
                if (!app.tuning.tx_locked()) {
                    app.commit_reset_scope(cs.pending_action);
                    int new_vn = app.config.visible_descriptors(vis);
                    cs.selected_row = std::clamp(cs.selected_row, 0, std::max(0, new_vn - 1));
                    cs.target_px = cs.selected_row * 16;
                    cs.scroll_px = cs.target_px;
                }
            }
        } else if (ev.type == EventType::TUI_ESC) {
            cs.confirm_open = false;
        }
        return;
    }

    const ConfigDescriptor& d = ConfigEngine::DESCRIPTORS[vis[cs.selected_row]];

    if (!cs.editing) {
        auto move_row = [&](int next_row) {
            cs.selected_row = std::clamp(next_row, 0, vn - 1);
            cs.target_px    = cs.selected_row * 16;
            if (!cs.smooth_scroll) cs.scroll_px = cs.target_px;
        };

        switch (ev.type) {
            case EventType::ENCODER_STEP:
                move_row(cs.selected_row + ev.delta);
                break;
            case EventType::TUI_PAGE_UP:
                move_row(cs.selected_row - 5);
                break;
            case EventType::TUI_PAGE_DOWN:
                move_row(cs.selected_row + 5);
                break;
            case EventType::TUI_HOME:
                move_row(0);
                break;
            case EventType::TUI_END:
                move_row(vn - 1);
                break;
            case EventType::SW_SHORT:
                if (ev.button == 1) { // EXIT
                    app.vfo_view.oor_dismissed = false;
                    app.refresh_rf_chain();
                    app.switch_screen(cs.return_screen);
                } else if ((ev.button == 2 || ev.button == 7) && app.config.is_enabled(d)) {
                    if (d.type == CfgFieldType::CFG_ACTION) {
                        cs.pending_action = d.id;
                        cs.confirm_open   = true;
                        cs.modified_since_open = true;
                    } else if (d.type == CfgFieldType::CFG_CUSTOM) {
                        // Launch dedicated live oscillator calibration screen!
                        cs.modified_since_open = true;
                        begin_calibration_screen(app, d.id);
                    } else {
                        cs.editing    = true;
                        cs.modified_since_open = true;
                        cs.editing_id = d.id;
                        cs.draft_val  = app.config.get_value(d.id);
                        if (d.type == CfgFieldType::CFG_FREQ) {
                            cs.digit_idx = 2; // 1 MHz default step
                        } else if (d.type == CfgFieldType::CFG_UINT && !d.options) {
                            cs.digit_idx = 0; // Units digit default for UINT
                        } else {
                            cs.digit_idx = 0;
                        }
                    }
                } else if (ev.button == 4 && !cs.modified_since_open) { // STATUS (only when unedited)
                    begin_status_screen(app);
                } else if (ev.button == 5) { // Page up by 3 rows
                    move_row(cs.selected_row - 3);
                } else if (ev.button == 6) { // Page down by 3 rows
                    move_row(cs.selected_row + 3);
                }
                break;
            case EventType::TUI_ENTER:
                if (app.config.is_enabled(d)) {
                    UiEvent e2{}; e2.type = EventType::SW_SHORT; e2.button = 2;
                    handle_config_event(app, e2);
                }
                break;
            case EventType::TUI_ESC:
                app.vfo_view.oor_dismissed = false;
                app.refresh_rf_chain();
                app.switch_screen(cs.return_screen);
                break;
            default:
                break;
        }
        return;
    }

    // Inline Editing Mode (ENUM, BOOL, UINT, FREQ)
    const ConfigDescriptor& ed = ConfigEngine::DESCRIPTORS[static_cast<int>(cs.editing_id)];
    if (!app.config.is_enabled(ed)) {
        cs.editing = false;
        return;
    }

    auto adjust_draft = [&](int dir) {
        if (ed.options && ed.option_count > 0) {
            int cur_i = 0;
            for (uint8_t i = 0; i < ed.option_count; ++i) {
                if (ed.options[i].value == cs.draft_val) { cur_i = i; break; }
            }
            cur_i = std::clamp(cur_i + dir, 0, static_cast<int>(ed.option_count) - 1);
            cs.draft_val = ed.options[cur_i].value;
        } else if (ed.type == CfgFieldType::CFG_FREQ) {
            int s = std::clamp(cs.digit_idx, 0, 6);
            cs.draft_val = std::clamp(cs.draft_val + dir * CFG_FREQ_STEPS[s], ed.min_val, ed.max_val);
        } else if (ed.type == CfgFieldType::CFG_UINT && !ed.options) {
            int64_t step = 1;
            for (int k = 0; k < cs.digit_idx; ++k) step *= 10;
            if (step < ed.step_val) step = ed.step_val;
            cs.draft_val = std::clamp(cs.draft_val + dir * step, ed.min_val, ed.max_val);
            if (cs.editing_id == ConfigId::BACKLIGHT && app.on_backlight_change) {
                app.on_backlight_change(static_cast<uint8_t>(cs.draft_val));
            }
        } else {
            cs.draft_val = std::clamp(cs.draft_val + dir * ed.step_val, ed.min_val, ed.max_val);
        }
    };

    if (ev.type == EventType::ENCODER_STEP) {
        adjust_draft(ev.delta);
    } else if (ev.type == EventType::SW_SHORT) {
        if (ev.button == 1) { // CANCEL
            if (cs.editing_id == ConfigId::BACKLIGHT && app.on_backlight_change) {
                app.on_backlight_change(app.config.values.backlight_pct);
            }
            cs.editing = false;
        } else if (ev.button == 2 || ev.button == 7) { // DONE -> validate & apply!
            const char* err = app.config.validate_value(cs.editing_id, cs.draft_val);
            if (err) {
                std::strncpy(cs.error_msg, err, sizeof(cs.error_msg) - 1);
                cs.error_open = true;
            } else {
                app.config.set_value_raw(cs.editing_id, cs.draft_val);
                cs.editing = false;

                // Apply side effects immediately
                if (cs.editing_id == ConfigId::BACKLIGHT && app.on_backlight_change) {
                    app.on_backlight_change(app.config.values.backlight_pct);
                }
                if (cs.editing_id == ConfigId::ENCODER_DIR && app.on_encoder_dir_change) {
                    app.on_encoder_dir_change(app.config.values.encoder_reverse);
                }
                if (cs.editing_id == ConfigId::SI5351_MIN || cs.editing_id == ConfigId::SI5351_MAX) {
                    app.tuning.configure_bands(app.caps().has_si5351, app.caps().has_cmt2300a,
                                               app.caps().demo_mode,
                                               app.config.values.si5351_min_hz,
                                               app.config.values.si5351_max_hz);
                }
                if (cs.editing_id == ConfigId::TX_TUNING) {
                    app.tuning.tx_tuning_ok = app.config.values.tx_tuning_allowed;
                }
                if (cs.editing_id == ConfigId::OUTPUT_ENABLE) {
                    app.tuning.output_on = app.config.compute_initial_output_on(false);
                }

                // Re-clamp selected_row if conditional visibility changed (e.g. AUX_OUTPUT toggled AUX_FREQ)
                int new_vn = app.config.visible_descriptors(vis);
                cs.selected_row = std::clamp(cs.selected_row, 0, std::max(0, new_vn - 1));
                cs.target_px = cs.selected_row * 16;

                app.commit_metadata_nvram();
                app.refresh_rf_chain();
            }
        } else if (ev.button == 5 || ev.button == 6) {
            int dir = (ev.button == 6) ? 1 : -1;
            if (ed.type == CfgFieldType::CFG_FREQ) {
                cs.digit_idx = std::clamp(cs.digit_idx + dir, 0, 6);
            } else if (ed.type == CfgFieldType::CFG_UINT && !ed.options && ed.max_val >= 10) {
                int max_p = 0;
                for (int64_t mv = ed.max_val; mv >= 10; mv /= 10) ++max_p;
                // Left (SW5, dir=-1) -> higher place value; Right (SW6, dir=+1) -> lower place value
                cs.digit_idx = std::clamp(cs.digit_idx - dir, 0, max_p);
            } else {
                adjust_draft(dir);
            }
        }
    } else if (ev.type == EventType::TUI_ENTER) {
        UiEvent d_ev{}; d_ev.type = EventType::SW_SHORT; d_ev.button = 2;
        handle_config_event(app, d_ev);
    } else if (ev.type == EventType::TUI_ESC) {
        UiEvent c_ev{}; c_ev.type = EventType::SW_SHORT; c_ev.button = 1;
        handle_config_event(app, c_ev);
    }
}

void render_config_tft(AppController& app, Graphics& gfx) {
    const ColorScheme& sc       = app.active_scheme();
    const ConfigScreenState& cs = app.cfg_screen;

    int vis[ConfigEngine::DESCRIPTOR_COUNT];
    int vn = app.config.visible_descriptors(vis);
    gfx.fill(sc.background);

    ui::draw_top_banner(gfx, sc, app.tuning.tx_locked() ? "CONFIGURATION (TX LOCK)" : "CONFIGURATION");

    const char* sb_top = cs.editing ? ((ConfigEngine::DESCRIPTORS[static_cast<int>(cs.editing_id)].type == CfgFieldType::CFG_FREQ) ? "FREQ" : "#") : "SEL";
    const char* sb_b1  = cs.editing ? "< >" : "PAGE";
    ui::draw_encoder_sidebar(gfx, sc, app.knob_phase(), sb_top, sb_b1, nullptr, app.tuning.line_tx);

    // Smooth pixel-scrolled 3-row viewport (x = 2..247, y = 14..61)
    // Center highlight slot is fixed at y = 30..45 while rows glide smoothly via cs.scroll_px!
    gfx.set_clip(2, 14, 248, 61);
    for (int i = 0; i < vn; ++i) {
        int row_y = 30 + (i * 16 - cs.scroll_px);
        if (row_y + 15 < 14 || row_y > 61) continue;

        const ConfigDescriptor& d = ConfigEngine::DESCRIPTORS[vis[i]];
        bool sel = (i == cs.selected_row);
        bool en  = app.config.is_enabled(d);

        uint16_t bg = sel ? sc.field_edit_bg : sc.background;
        if (sel) {
            gfx.rect_incl(2, row_y, 247, row_y + 15, bg, true);
            gfx.rect_incl(2, row_y, 247, row_y + 15, sc.field_focus_border, false);
        }

        uint16_t lbl_fg = (!en || (cs.editing && !sel)) ? sc.field_dimmed : (sel ? sc.field_focused : sc.field_idle);
        draw_string(gfx, barlow_semicondensed_medium_15, 6, row_y + 13, d.label, lbl_fg, bg, true);

        char val_s[28]{};
        int64_t v = (sel && cs.editing) ? cs.draft_val : app.config.get_value(d.id);
        if (sel && cs.editing && !d.options && d.type == CfgFieldType::CFG_FREQ) {
            int64_t khz = v / 1000LL;
            int64_t tenths = (v / 100LL) % 10LL;
            std::snprintf(val_s, sizeof(val_s), "%03lld.%03lld%lld MHz",
                          static_cast<long long>(khz / 1000LL),
                          static_cast<long long>(khz % 1000LL),
                          static_cast<long long>(tenths));
        } else if (sel && cs.editing && !d.options && d.type == CfgFieldType::CFG_UINT) {
            int w = 1;
            for (int64_t mv = d.max_val; mv >= 10; mv /= 10) ++w;
            if (d.id == ConfigId::BACKLIGHT) {
                std::snprintf(val_s, sizeof(val_s), "%0*lld%%", w, static_cast<long long>(v));
            } else {
                std::snprintf(val_s, sizeof(val_s), "%0*lld", w, static_cast<long long>(v));
            }
        } else {
            app.config.format_value(d.id, v, val_s, sizeof(val_s));
        }

        if (val_s[0] != '\0') {
            if (sel && cs.editing && (d.options || d.type == CfgFieldType::CFG_BOOL)) {
                int vw = measure_string(barlow_semicondensed_medium_15, val_s);
                gfx.rect_incl(244 - vw - 2, row_y + 2, 245, row_y + 14, sc.field_digit_bg, true);
                draw_string_right(gfx, barlow_semicondensed_medium_15, 244, row_y + 13,
                                  val_s, sc.field_digit_text, sc.field_digit_bg);
            } else if (sel && cs.editing) {
                int pow10 = (d.type == CfgFieldType::CFG_FREQ) ? (6 - std::clamp(cs.digit_idx, 0, 6)) : cs.digit_idx;
                int hi_s = -1, hi_e = -1;
                ui::find_step_digit_span(val_s, pow10, 1, hi_s, hi_e);
                int vw = measure_string(barlow_semicondensed_medium_15, val_s);
                ui::draw_aa_with_cursor(gfx, barlow_semicondensed_medium_15, 244 - vw, row_y + 13,
                                        val_s, sc.field_focused, bg,
                                        hi_s, hi_e, sc.field_digit_text, sc.field_digit_bg,
                                        row_y + 2, row_y + 13);
            } else {
                uint16_t v_fg = (!en || cs.editing) ? sc.field_dimmed : (sel ? sc.frequency : sc.secondary_text);
                draw_string_right(gfx, barlow_semicondensed_medium_15, 244, row_y + 13, val_s, v_fg, bg, true);
            }
        }
    }
    gfx.reset_clip();

    // Proportional Vertical Scrollbar (x = 250..251, y = 14..61)
    gfx.vline(250, 14, 48, sc.scale_bg);
    gfx.vline(251, 14, 48, sc.scale_bg);
    if (vn > 0) {
        int thumb_h = std::max(6, (48 * 3) / std::max(3, vn));
        int max_px  = std::max(1, (vn - 1) * 16);
        int thumb_y = 14 + ((48 - thumb_h) * std::clamp(cs.scroll_px, 0, max_px)) / max_px;
        gfx.fill_rect(250, thumb_y, 2, thumb_h, sc.accent);
    }

    if (cs.confirm_open) {
        const ConfigDescriptor& pd = ConfigEngine::DESCRIPTORS[static_cast<int>(cs.pending_action)];
        ui::draw_modal_popup(gfx, sc, 10, 18, 273, 55, pd.confirm_text, nullptr, true);
        const char* labels[4] = { "BACK", "CONFIRM", "", "" };
        const bool  hi[4]     = { false, true, false, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
        return;
    }

    if (cs.error_open) {
        ui::draw_modal_popup(gfx, sc, 16, 18, 267, 55, cs.error_msg, nullptr, true);
        const char* labels[4] = { "BACK", "", "", "" };
        const bool  hi[4]     = { true, false, false, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
        return;
    }

    if (cs.editing) {
        const char* labels[4] = { "CANCEL", "DONE", "", "" };
        const bool  hi[4]     = { false, true, false, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
    } else {
        const ConfigDescriptor& d = ConfigEngine::DESCRIPTORS[vis[cs.selected_row]];
        const char* sw2 = "";
        if (app.config.is_enabled(d)) {
            sw2 = (d.type == CfgFieldType::CFG_ACTION) ? "SELECT" : "EDIT";
        }
        const char* sw4 = cs.modified_since_open ? "" : "STATUS";
        const char* labels[4] = { "EXIT", sw2, "", sw4 };
        const bool  hi[4]     = { false, sw2[0] != '\0', false, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
    }
}

// ============================================================================
// 4. DEDICATED LIVE OSCILLATOR CALIBRATION SCREEN (EditSi5351Cal / EditCmt2300Cal)
// ============================================================================

namespace {
constexpr int32_t CAL_PPB_STEPS[6] = { 100000, 10000, 1000, 100, 10, 1 };
constexpr const char* CAL_STEP_LABELS[6] = { "100p", "10p", "1ppm", ".1p", ".01p", "1ppb" };
} // namespace

void begin_calibration_screen(AppController& app, ConfigId cal_id) {
    CalibrationState& cal = app.cal_screen;
    cal.cal_id       = cal_id;
    cal.synth_target = (cal_id == ConfigId::SI5351_CAL) ? ActiveSynth::SI5351A : ActiveSynth::CMT2300A;
    cal.ref_freq_hz  = (cal_id == ConfigId::SI5351_CAL) ? 10000000LL : 160000000LL;
    cal.orig_ppb     = static_cast<int32_t>(app.config.get_value(cal_id));
    cal.draft_ppb    = cal.orig_ppb;
    cal.step_idx     = 3; // 0.100 ppm (100 ppb) initial step
    cal.rf_output_on = true;

    app.set_calibration_live(cal.synth_target, cal.ref_freq_hz, cal.draft_ppb, cal.rf_output_on);
    app.switch_screen(ScreenId::CALIBRATION);
}

void handle_calibration_event(AppController& app, const UiEvent& ev) {
    CalibrationState& cal = app.cal_screen;

    // If TX line activates with output enabled during calibration, immediately exit safely
    if (app.tuning.tx_locked()) {
        app.end_calibration_live();
        app.refresh_rf_chain();
        app.switch_screen(ScreenId::CONFIG);
        return;
    }

    switch (ev.type) {
        case EventType::ENCODER_STEP: {
            int s = std::clamp(cal.step_idx, 0, 5);
            cal.draft_ppb = std::clamp<int32_t>(cal.draft_ppb + ev.delta * CAL_PPB_STEPS[s], -200000, 200000);
            app.set_calibration_live(cal.synth_target, cal.ref_freq_hz, cal.draft_ppb, cal.rf_output_on);
            break;
        }

        case EventType::CHORD_SW5_SW6:
            cal.draft_ppb = 0;
            app.set_calibration_live(cal.synth_target, cal.ref_freq_hz, cal.draft_ppb, cal.rf_output_on);
            break;

        case EventType::SW_SHORT:
            if (ev.button == 1) { // CANCEL -> restore original calibration!
                app.end_calibration_live();
                app.refresh_rf_chain();
                app.switch_screen(ScreenId::CONFIG);
            } else if (ev.button == 2 || ev.button == 7) { // SAVE -> commit to Config & NVRAM!
                app.config.set_value_raw(cal.cal_id, cal.draft_ppb);
                app.end_calibration_live();
                app.commit_metadata_nvram();
                app.refresh_rf_chain();
                app.switch_screen(ScreenId::CONFIG);
            } else if (ev.button == 4) { // Toggle RF test tone ON/OFF
                cal.rf_output_on = !cal.rf_output_on;
                app.set_calibration_live(cal.synth_target, cal.ref_freq_hz, cal.draft_ppb, cal.rf_output_on);
            } else if (ev.button == 5) {
                cal.step_idx = std::max(0, cal.step_idx - 1);
            } else if (ev.button == 6) {
                cal.step_idx = std::min(5, cal.step_idx + 1);
            }
            break;

        case EventType::TUI_ENTER: {
            UiEvent s_ev{}; s_ev.type = EventType::SW_SHORT; s_ev.button = 2;
            handle_calibration_event(app, s_ev);
            break;
        }

        case EventType::TUI_ESC: {
            UiEvent c_ev{}; c_ev.type = EventType::SW_SHORT; c_ev.button = 1;
            handle_calibration_event(app, c_ev);
            break;
        }

        default:
            break;
    }
}

void render_calibration_tft(AppController& app, Graphics& gfx) {
    const ColorScheme& sc       = app.active_scheme();
    const CalibrationState& cal = app.cal_screen;

    gfx.fill(sc.background);

    const char* title = (cal.cal_id == ConfigId::SI5351_CAL) ? "SI5351A LIVE CAL" : "CMT2300A LIVE CAL";
    gfx.rect_incl(0, 0, 207, 12, sc.banner_bg, true);
    draw_string(gfx, smallwide_10, 4, 11, title, sc.banner_text, sc.banner_bg);
    gfx.fill_circle(216, 6, 4, cal.rf_output_on ? sc.power_status_on : sc.power_status_off);
    draw_string(gfx, smallwide_10, 224, 11, cal.rf_output_on ? "ON" : "OFF",
                cal.rf_output_on ? sc.power_status_on : sc.secondary_text, sc.background);

    ui::draw_encoder_sidebar(gfx, sc, app.knob_phase(), "CAL", "STEP",
                             CAL_STEP_LABELS[std::clamp(cal.step_idx, 0, 5)], false);

    // Reference test frequency line
    char ref_s[36]{};
    std::snprintf(ref_s, sizeof(ref_s), "REF OUT: %lld.000 000 MHz",
                  static_cast<long long>(cal.ref_freq_hz / 1000000LL));
    draw_string_center(gfx, smallwide_10, 4, 252, 26, ref_s, sc.secondary_text, sc.background);

    // Large editable signed ppm readout: "+000.000 ppm" with active digit highlighted!
    char sign = (cal.draft_ppb < 0) ? '-' : '+';
    int ap = static_cast<int>(std::abs(cal.draft_ppb));
    char ppm_num[24]{};
    std::snprintf(ppm_num, sizeof(ppm_num), "%c%03d.%03d", sign, ap / 1000, ap % 1000);
    // Character index of active step_idx (0..5) inside "+000.000":
    // [0]=sign, [1]=100ppm, [2]=10ppm, [3]=1ppm, [4]='.', [5]=0.1ppm, [6]=0.01ppm, [7]=0.001ppm
    static const int DIGIT_CHAR_IDX[6] = { 1, 2, 3, 5, 6, 7 };
    int hi_pos = DIGIT_CHAR_IDX[std::clamp(cal.step_idx, 0, 5)];

    int x = 32;
    for (int i = 0; ppm_num[i] != '\0'; ++i) {
        int adv = measure_char(inconsolata_bold_22, ppm_num[i]);
        if (i == hi_pos) {
            gfx.rect_incl(x, 32, x + adv - 1, 56, sc.field_digit_bg, true);
            draw_char(gfx, inconsolata_bold_22, x, 53, ppm_num[i], sc.field_digit_text, sc.field_digit_bg);
        } else {
            draw_char(gfx, inconsolata_bold_22, x, 53, ppm_num[i], sc.frequency, sc.background);
        }
        x += adv;
    }
    draw_string(gfx, dejavu_sans_bold_12, x + 6, 53, "ppm", sc.secondary_text, sc.background);

    const char* labels[4] = { "CANCEL", "SAVE", "", cal.rf_output_on ? "TURN OFF" : "TURN ON" };
    const bool  hi[4]     = { false, true, false, false };
    ui::draw_softkey_bar(gfx, sc, labels, hi);
}

// ============================================================================
// 5. SPECTRUM VIEW SCREEN — matching cmt2300a_spectrum_test & spec lines 275-283
// ============================================================================

void begin_spectrum_screen(AppController& app) {
    // Per requirements line 281-283: turn off VFO output when entering Spectrum View,
    // and do NOT revert to VFO ON on exit if VFO is controlled by soft button!
    app.spec_screen.saved_soft_output_on = app.tuning.output_on;
    if (app.config.output_softkey_enabled()) {
        app.tuning.output_on = false;
    }
    app.spec_screen.exit_visible = true;
    app.spec_screen.exit_hide_ms = app.last_now_ms() + 5000U;
    app.start_spectrum_hw();
    app.switch_screen(ScreenId::SPECTRUM);
}

void handle_spectrum_event(AppController& app, const UiEvent& ev) {
    SweepEngine* sw = app.sweep_engine();

    if (ev.type == EventType::SW_SHORT) {
        if (ev.button == 1) { // SW1: EXIT Spectrum View
            app.stop_spectrum_hw();
            if (!app.config.output_softkey_enabled()) {
                app.tuning.output_on = app.config.compute_initial_output_on(false);
            }
            app.refresh_rf_chain();
            app.switch_screen(ScreenId::MENU);
            return;
        }
        // Pressing any other button (SW2-SW6) immediately hides the EXIT overlay
        if (ev.button >= 2 && ev.button <= 6) {
            app.spec_screen.exit_visible = false;
        }
        if (ev.button == 5 && sw) { // Move -5 MHz chunk
#ifdef PICO_BUILD
            sw->step_center_mhz(-5.0);
#endif
        } else if (ev.button == 6 && sw) { // Move +5 MHz chunk
#ifdef PICO_BUILD
            sw->step_center_mhz(5.0);
#endif
        }
    } else if (ev.type == EventType::ENCODER_STEP && sw) {
        app.spec_screen.exit_visible = false;
#ifdef PICO_BUILD
        sw->step_center_mhz(ev.delta * app.spec_screen.step_mhz);
#endif
    } else if (ev.type == EventType::TUI_ESC) {
        UiEvent x_ev{}; x_ev.type = EventType::SW_SHORT; x_ev.button = 1;
        handle_spectrum_event(app, x_ev);
    }
}

void render_spectrum_tft(AppController& app, Graphics& gfx) {
    const ColorScheme& sc = app.active_scheme();
    SweepEngine* sw = app.sweep_engine();

    gfx.fill(sc.background);

    // Full 284x76 spectrum chart area (SW1 exits directly per spec line 283)
    constexpr int W = 284, H = 76;
    constexpr int MIN_DBM = -120, MAX_DBM = -20;

    gfx.rect(0, 0, W, H, sc.scale_border);

    // Dotted horizontal dBm grid lines (-100, -80, -60, -40 dBm)
    for (int dbm = -100; dbm <= -40; dbm += 20) {
        int y = H - 1 - ((dbm - MIN_DBM) * (H - 1)) / (MAX_DBM - MIN_DBM);
        for (int x = 2; x < W - 2; x += 4) {
            gfx.pixel(x, y, sc.scale_highlight);
        }
    }
    // Dotted vertical quarter-span grid lines
    for (int q = 1; q <= 3; ++q) {
        int x = (W * q) / 4;
        for (int y = 2; y < H - 2; y += 4) {
            gfx.pixel(x, y, sc.scale_highlight);
        }
    }

    if (!sw) {
        draw_string_center(gfx, barlow_semicondensed_medium_15, 4, 279, 42,
                           "SPECTRUM UNAVAILABLE", sc.secondary_text, sc.background);
        return;
    }

    // Connected RSSI polyline trace across 142 points (2 px per bin)
    const int8_t* data = sw->rssi_dbm();
    auto dbm_to_y = [&](int dbm) -> int {
        int c = std::clamp(dbm, MIN_DBM, MAX_DBM);
        return H - 2 - ((c - MIN_DBM) * (H - 4)) / (MAX_DBM - MIN_DBM);
    };

    int prev_x = 0, prev_y = dbm_to_y(data[0]);
    int peak_x = 0, peak_y = prev_y;
    int max_r  = -128;

    for (size_t i = 0; i < SPECTRUM_NUM_POINTS; ++i) {
        int x = static_cast<int>((i * (W - 1)) / (SPECTRUM_NUM_POINTS - 1));
        int y = dbm_to_y(data[i]);
        if (i > 0) {
            gfx.line(prev_x, prev_y, x, y, sc.frequency);
        }
        if (data[i] > max_r) {
            max_r  = data[i];
            peak_x = x;
            peak_y = y;
        }
        prev_x = x;
        prev_y = y;
    }

    // 5x5 Diamond Peak Marker
    gfx.pixel(peak_x,     peak_y - 2, sc.accent);
    gfx.hline(peak_x - 1, peak_y - 1, 3, sc.accent);
    gfx.hline(peak_x - 2, peak_y,     5, sc.accent);
    gfx.hline(peak_x - 1, peak_y + 1, 3, sc.accent);
    gfx.pixel(peak_x,     peak_y + 2, sc.accent);

    // Translucent pill helper so overlays stay crisp over grid/trace without visual clutter
    auto draw_pill_text = [&](int x, int base_y, const char* txt, uint16_t fg) {
        int tw = measure_string(smallwide_10, txt);
        gfx.dim_rect(std::max(1, x - 2), std::max(1, base_y - 9),
                     std::min(W - 2, x + tw + 1), std::min(H - 2, base_y + 1), 6, 20);
        draw_string(gfx, smallwide_10, x, base_y, txt, fg, sc.background, true);
    };

    // (9e) Top-left 2-line Peak readout:
    // PK  -79dBm
    //    132.40M
    char pk_l1[24]{}, pk_l2[24]{};
    std::snprintf(pk_l1, sizeof(pk_l1), "PK %4ddBm", sw->peak_dbm());
    std::snprintf(pk_l2, sizeof(pk_l2), "   %.2fM", sw->peak_freq_mhz());
    draw_pill_text(3, 11, pk_l1, sc.banner_text);
    draw_pill_text(3, 22, pk_l2, sc.banner_text);

    // (9a) Top-right RBW only (e.g., "50k"), no FPS
    char rbw_s[16]{};
    std::snprintf(rbw_s, sizeof(rbw_s), "%luk", static_cast<unsigned long>(sw->active_rbw_hz() / 1000));
    int rbw_w = measure_string(smallwide_10, rbw_s);
    draw_pill_text(W - 3 - rbw_w, 11, rbw_s, sc.secondary_text);

    // (9b) Bottom-left & bottom-right integer MHz labels; (9c) Center integer Span "SP 10M"
    char bot_l[16]{}, bot_c[16]{}, bot_r[16]{};
    std::snprintf(bot_l, sizeof(bot_l), "%dM", static_cast<int>(std::llround(sw->start_mhz())));
    std::snprintf(bot_r, sizeof(bot_r), "%dM", static_cast<int>(std::llround(sw->stop_mhz())));
    double sp_m = sw->span_mhz();
    if (sp_m >= 1.0) std::snprintf(bot_c, sizeof(bot_c), "SP %dM", static_cast<int>(std::llround(sp_m)));
    else             std::snprintf(bot_c, sizeof(bot_c), "SP %dk", static_cast<int>(std::llround(sp_m * 1000.0)));

    int bl_y = app.spec_screen.exit_visible ? 60 : (H - 3);
    draw_pill_text(3, bl_y, bot_l, sc.scale_text);

    int bc_w = measure_string(smallwide_10, bot_c);
    draw_pill_text((W - bc_w) / 2, H - 3, bot_c, sc.accent);

    int br_w = measure_string(smallwide_10, bot_r);
    draw_pill_text(W - 3 - br_w, H - 3, bot_r, sc.scale_text);

    // (9d) Temporary EXIT softkey at lower-left (SW1 position) for 5s or until SW2-SW6/encoder
    if (app.spec_screen.exit_visible) {
        gfx.rect_incl(1, 63, 69, 75, sc.button_bg, true);
        gfx.rect_incl(1, 63, 69, 75, sc.scale_border, false);
        draw_string_center(gfx, barlow_semicondensed_medium_15, 1, 69, 75, "EXIT", sc.button_text, sc.button_bg);
    }
}

// ============================================================================
// 6. STATUS SCREEN (Actual Output Frequencies & Line Levels) — matching status_mockup.py
// ============================================================================

namespace {

struct StatusOutRow {
    const char* channel;
    int64_t     hz;
    bool        enabled;
    char        power;
};

void build_status_rows(const AppController& app, StatusOutRow out[3]) {
    bool rf_live = app.tuning.output_on && app.synth_status.in_range;
    bool vfo_si  = (app.synth_status.target_synth == ActiveSynth::SI5351A);
    bool vfo_cmt = (app.synth_status.target_synth == ActiveSynth::CMT2300A);

    out[0] = { "CH0", vfo_si  ? app.synth_status.synth_hz : 0LL, vfo_si  && rf_live, '\0' };

    bool aux_on = false;
    if (app.caps().has_si5351 || app.caps().demo_mode) {
        if (app.config.values.aux_output_mode == AuxOutputMode::ALWAYS_ON) aux_on = true;
        else if (app.config.values.aux_output_mode == AuxOutputMode::ON_WITH_VFO) aux_on = rf_live;
    }
    out[1] = { "CH1", app.config.values.aux_freq_hz, aux_on, '\0' };

    out[2] = { "CH3", vfo_cmt ? app.synth_status.synth_hz : 0LL, vfo_cmt && rf_live,
               power_to_char(app.tuning.power_level) };
}

} // namespace

void begin_status_screen(AppController& app) {
    app.status_screen.popup = 0;
    app.switch_screen(ScreenId::STATUS);
}

void handle_status_event(AppController& app, const UiEvent& ev) {
    StatusScreenState& st = app.status_screen;
    if (ev.type == EventType::SW_SHORT) {
        if (ev.button == 1) {
            if (st.popup != 0) st.popup = 0;
            else               app.switch_screen(ScreenId::CONFIG);
        } else if (ev.button == 2 || ev.button == 3) {
            uint8_t target = (ev.button == 2) ? 1 : 2;
            st.popup = (st.popup == target) ? 0 : target;
        }
    } else if (ev.type == EventType::TUI_ESC) {
        if (st.popup != 0) st.popup = 0;
        else               app.switch_screen(ScreenId::CONFIG);
    }
}

void render_status_tft(AppController& app, Graphics& gfx) {
    const ColorScheme& sc = app.active_scheme();
    const StatusScreenState& st = app.status_screen;
    gfx.fill(sc.background);

    // Top banner (full 284 px width matching status_mockup.py)
    gfx.rect_incl(1, 0, 282, 12, sc.banner_bg, true);
    draw_string(gfx, smallwide_10, 4, 11, "STATUS (ACTUAL OUTPUT FREQ)", sc.banner_text, sc.banner_bg);

    StatusOutRow rows[3];
    build_status_rows(app, rows);

    bool has_pop = (st.popup != 0);
    for (int i = 0; i < 3; ++i) {
        int y = 27 + i * 16;
        draw_string(gfx, barlow_semicondensed_medium_15, 5, y, rows[i].channel,
                    has_pop ? sc.field_dimmed : sc.banner_text, sc.background);

        char val[24]{};
        ui::format_freq_spaced(rows[i].hz, val, sizeof(val), true);
        uint16_t f_col = has_pop ? sc.field_dimmed : (rows[i].enabled ? sc.frequency : sc.power_status_off);
        draw_string(gfx, dejavu_sans_bold_12, 40, y, val, f_col, sc.background);
        draw_string(gfx, barlow_semicondensed_medium_15, 161, y, "MHz", f_col, sc.background);

        if (rows[i].enabled && rows[i].power != '\0') {
            char ps[8]{};
            std::snprintf(ps, sizeof(ps), "POW:%c", rows[i].power);
            draw_string(gfx, barlow_semicondensed_medium_15, 193, y, ps,
                        has_pop ? sc.field_dimmed : sc.banner_text, sc.background);
        }

        uint16_t st_col = rows[i].enabled ? sc.power_status_on : sc.power_status_off;
        gfx.fill_circle(244, y - 5, 4, st_col);
        draw_string(gfx, barlow_semicondensed_medium_15, 254, y, rows[i].enabled ? "ON" : "OFF",
                    st_col, sc.background);
    }

    if (has_pop) {
        bool is_tx = (st.popup == 1);
        char l1[40]{}, l2[28]{};
        if (is_tx) {
            if (app.config.values.tx_polarity == TxPolarity::DISABLED) {
                std::strcpy(l1, "TX LINE: DISABLED IN CONFIG");
            } else {
                std::snprintf(l1, sizeof(l1), "TX LINE POLARITY: %s=TX",
                              app.config.values.tx_polarity == TxPolarity::HIGH_TX ? "HIGH" : "LOW");
            }
            std::snprintf(l2, sizeof(l2), "CURRENT LEVEL: %s", app.raw_tx_gpio() ? "HIGH" : "LOW");
        } else {
            OutputEnableMode om = app.config.values.output_enable;
            if (om == OutputEnableMode::EXT_HIGH || om == OutputEnableMode::EXT_LOW) {
                std::snprintf(l1, sizeof(l1), "VFO EN LINE: %s=EN",
                              om == OutputEnableMode::EXT_HIGH ? "HIGH" : "LOW");
            } else {
                std::strcpy(l1, "VFO EN LINE: DISABLED BY CONFIG");
            }
            std::snprintf(l2, sizeof(l2), "CURRENT LEVEL: %s", app.raw_ext_gpio() ? "HIGH" : "LOW");
        }

        int w1 = measure_string(barlow_semicondensed_medium_15, l1);
        int w2 = measure_string(barlow_semicondensed_medium_15, l2);
        int w  = std::max(180, std::max(w1, w2) + 12);
        int x  = std::min(is_tx ? 8 : 48, 283 - w);
        gfx.rect_incl(x, 27, x + w - 1, 61, sc.field_edit_bg, true);
        gfx.rect_incl(x, 27, x + w - 1, 61, sc.accent, false);
        draw_string_center(gfx, barlow_semicondensed_medium_15, x, x + w - 1, 41, l1, sc.banner_text, sc.field_edit_bg);
        draw_string_center(gfx, barlow_semicondensed_medium_15, x, x + w - 1, 56, l2, sc.banner_text, sc.field_edit_bg);
    }

    // Softkey bar with TXLINE & EN-LINE horizontal level bars (matching status_mockup.py lines 83-94)
    const char* labels[4] = { has_pop ? "BACK" : "EXIT", "", "", "" };
    const bool  hi[4]     = { false, false, false, false };
    ui::draw_softkey_bar(gfx, sc, labels, hi);

    bool tx_dis = (app.config.values.tx_polarity == TxPolarity::DISABLED);
    bool en_dis = (app.config.values.output_enable != OutputEnableMode::EXT_HIGH &&
                   app.config.values.output_enable != OutputEnableMode::EXT_LOW);

    draw_string_center(gfx, barlow_semicondensed_medium_15, 71, 125, 75, "TXLINE", sc.button_text, sc.button_bg);
    int ty = app.raw_tx_gpio() ? 66 : 72;
    gfx.fill_rect(130, ty, 7, 2, tx_dis ? sc.field_dimmed : sc.accent);

    draw_string_center(gfx, barlow_semicondensed_medium_15, 142, 196, 75, "EN-LINE", sc.button_text, sc.button_bg);
    int ey = app.raw_ext_gpio() ? 66 : 72;
    gfx.fill_rect(201, ey, 7, 2, en_dis ? sc.field_dimmed : sc.accent);
}

} // namespace vfo
