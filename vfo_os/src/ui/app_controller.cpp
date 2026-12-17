#include "ui/app_state.h"
#include "graphics/graphics.h"
#include "storage/nvram.h"
#ifdef PICO_BUILD
#include "rf/synth_manager.h"
#include "rf/sweep_engine.h"
#endif
#include <cstring>
#include <algorithm>

namespace vfo {

AppController::AppController(const HardwareCapabilities& caps, NvramManager& nvram,
                             SynthManager* synth, SweepEngine* sweep)
    : caps_(caps),
      nvram_(nvram),
      synth_(synth),
      sweep_(sweep) {
    config.has_backlight = caps.has_backlight_pwm;
    config.has_si5351    = caps.has_si5351;
    config.has_cmt2300a  = caps.has_cmt2300a;
    config.demo_mode     = caps.demo_mode;
}

void AppController::startup(bool raw_tx_gpio, bool raw_ext_out_gpio, uint32_t now_ms) {
    raw_tx_gpio_  = raw_tx_gpio;
    raw_ext_gpio_ = raw_ext_out_gpio;
    rng_state_   ^= (now_ms * 2654435761UL) + 0x9E3779B9UL;

    // 1. Load persistent NVRAM (or initialize factory defaults & repair any corrupted mirror)
    nvram_.load_or_init(config, themes, if_profiles, memories);

    // 2. Configure operating bands and default power/tuning state
    tuning.configure_bands(caps_.has_si5351, caps_.has_cmt2300a, caps_.demo_mode,
                           config.values.si5351_min_hz, config.values.si5351_max_hz);
    tuning.power_level  = config.values.default_power;
    tuning.tx_tuning_ok = config.values.tx_tuning_allowed;

    // 3. Startup frequency: recall MEM# 000 if valid & inside bands, else 160.000000 MHz
    const MemoryEntry& m0 = memories.slot(0);
    if (m0.valid && tuning.is_in_bands(m0.rx_hz)) {
        memories.recall(0, tuning);
    } else {
        int64_t f0 = config.resolve_startup_frequency(memories, tuning);
        tuning.rx_hz = f0;
        tuning.tx_hz = f0;
        tuning.scroll_to_cursor();
    }

    // 4. Initial TX/RX line and Output Enable state
    update_tx_line_state(raw_tx_gpio, now_ms, false);
    tuning.output_on = config.compute_initial_output_on(raw_ext_out_gpio);

    if (on_backlight_change)   on_backlight_change(config.values.backlight_pct);
    if (on_encoder_dir_change) on_encoder_dir_change(config.values.encoder_reverse);

#ifdef PICO_BUILD
    if (synth_) {
        synth_->init(caps_, config.values);
    }
#endif
    refresh_rf_chain();

    // 5. Initial Screen (optional Splash -> STARTUP_VIEW: FREQ / MEM / MENU)
    if (config.values.splash_enabled) {
        screen_          = ScreenId::SPLASH;
        splash_until_ms_ = now_ms + 1300;
    } else {
        StartupView sv = config.values.startup_view;
        if (sv == StartupView::FREQ) {
            menu.last_main_view = ScreenId::FREQ_VIEW;
            switch_screen(ScreenId::FREQ_VIEW);
        } else if (sv == StartupView::MEM) {
            menu.last_main_view = ScreenId::MEM_VIEW;
            switch_screen(ScreenId::MEM_VIEW);
        } else {
            menu.last_main_view = ScreenId::FREQ_VIEW;
            menu.has_main_origin = false;
            enter_menu(ScreenId::MENU);
        }
    }

    tft_dirty_ = true;
    tui_dirty_ = true;
}

const ColorScheme& AppController::active_scheme() const {
    if (screen_ == ScreenId::COLOR_SCHEMES) {
        return get_monochrome_scheme();
    }
    if (screen_ == ScreenId::MEM_VIEW) {
        return get_color_scheme(themes.mem_view);
    }
    if (screen_ == ScreenId::SPECTRUM) {
        return get_color_scheme(themes.spectrum);
    }
    if (screen_ == ScreenId::MENU) {
        return get_color_scheme(themes.menu);
    }
    return get_color_scheme(themes.freq_view);
}

void AppController::switch_screen(ScreenId next) {
    if (screen_ == ScreenId::FREQ_VIEW && next != ScreenId::FREQ_VIEW) {
        vfo_view.tui_num_active = false;
        vfo_view.tui_num_buf[0] = '\0';
        tuning.split_edit       = false;
        tuning.adj_mode         = AdjustmentMode::NORMAL;
    }
    if (next == ScreenId::FREQ_VIEW || next == ScreenId::MEM_VIEW) {
        menu.last_main_view = next;
    }
    screen_    = next;
    tft_dirty_ = true;
    tui_dirty_ = true;
}

void AppController::enter_menu(ScreenId from) {
    menu.entered_from    = from;
    menu.has_main_origin = (from == ScreenId::FREQ_VIEW || from == ScreenId::MEM_VIEW);
    if (menu.has_main_origin) {
        menu.last_main_view = from;
    }
    menu.popup_open = false;
    switch_screen(ScreenId::MENU);
}

void AppController::open_text_entry(const char* title, const char* initial, ScreenId ret_scr,
                                    TextEntryPurpose purpose, int cursor_override) {
    text_entry.begin(title, initial, ret_scr, purpose, cursor_override);
    switch_screen(ScreenId::TEXT_ENTRY);
}

void AppController::complete_text_entry() {
    char result[TextEntryState::FIELD_LEN + 1]{};
    text_entry.extract_visible_trimmed(result);

    switch (text_entry.purpose) {
        case TextEntryPurpose::MEM_EDIT_DESC:
            std::strcpy(mem_edit.draft.desc, result);
            switch_screen(text_entry.return_screen);
            break;

        case TextEntryPurpose::MEM_MULTI_DESC:
            std::strcpy(mem_multi.base_desc, result);
            switch_screen(text_entry.return_screen);
            break;

        case TextEntryPurpose::MEM_EDIT_NEW_GROUP:
        case TextEntryPurpose::MEM_VIEW_NEW_GROUP:
        case TextEntryPurpose::MENU_NEW_GROUP: {
            int gid = memories.create_group(result);
            if (gid < 0) {
                text_entry.error_popup = true;
                std::strcpy(text_entry.error_msg, "INVALID / DUP GROUP");
                return;
            }
            commit_metadata_nvram();
            if (text_entry.purpose == TextEntryPurpose::MEM_EDIT_NEW_GROUP) {
                mem_edit.draft.groups |= (1UL << gid);
            } else if (text_entry.purpose == TextEntryPurpose::MEM_VIEW_NEW_GROUP) {
                memories.active_filter = { GroupFilterKind::GROUP_ID, static_cast<uint8_t>(gid) };
            }
            switch_screen(text_entry.return_screen);
            break;
        }

        case TextEntryPurpose::IF_NEW_PROFILE: {
            if (!if_profiles.is_valid_new_name(result)) {
                text_entry.error_popup = true;
                std::strcpy(text_entry.error_msg, "INVALID PROFILE NAME");
                return;
            }
            if_screen.editing_slot = -1;
            if_screen.draft = IfProfile{};
            if_screen.draft.active = true;
            std::strcpy(if_screen.draft.name, result);
            if_screen.draft.low_hz  = 127000000LL;
            if_screen.draft.high_hz = 148000000LL;
            if_screen.draft.rx.mode = IfConvMode::HI_SIDE;
            if_screen.draft.rx.if_hz = 10700000LL;
            if_screen.draft.tx.mode = IfConvMode::HI_SIDE;
            if_screen.draft.tx.if_hz = 10700000LL;
            if_screen.tx_side   = false;
            if_screen.focus_idx = 0;
            if_screen.sub       = IfProfScreenState::Sub::REVIEW;
            switch_screen(ScreenId::IF_PROFILES);
            break;
        }
    }
}

void AppController::refresh_rf_chain() {
    config.line_tx   = tuning.line_tx;
    config.output_on = tuning.output_on;
    // Clear manual fault inhibit once user turns output back on or re-enters valid range
    synth_status = SynthChainPlanner::evaluate(
        tuning, if_profiles, config.values,
        caps_.has_si5351, caps_.has_cmt2300a, caps_.demo_mode);

#ifdef PICO_BUILD
    if (synth_) {
        if (synth_status.in_range && tuning.output_on) {
            synth_->set_fault_inhibit(false);
        }
        synth_status = synth_->update(tuning, if_profiles, config.values);
    }
#endif

    // Trigger OUT OF RANGE popup on Freq/Mem View when cursor lands where synth cannot generate output
    if (!synth_status.in_range) {
        if (!vfo_view.oor_dismissed || vfo_view.last_oor_synth_hz != synth_status.synth_hz) {
            vfo_view.out_of_range_popup = true;
        }
#ifdef PICO_BUILD
        if (synth_ && vfo_view.oor_dismissed) {
            synth_->set_fault_inhibit(true);
            synth_->update(tuning, if_profiles, config.values);
        }
#endif
    } else {
        vfo_view.out_of_range_popup = false;
        vfo_view.oor_dismissed      = false;
    }
}

void AppController::update_tx_line_state(bool raw_gpio_high, uint32_t now_ms, bool is_transition) {
    bool raw_changed = (raw_gpio_high != raw_tx_gpio_);
    raw_tx_gpio_ = raw_gpio_high;
    bool next_tx = false;
    if (config.values.tx_polarity == TxPolarity::HIGH_TX)     next_tx = raw_gpio_high;
    else if (config.values.tx_polarity == TxPolarity::LOW_TX) next_tx = !raw_gpio_high;
    else                                                      next_tx = false;

    if (next_tx != tuning.line_tx || !is_transition) {
        tuning.line_tx   = next_tx;
        config.line_tx   = next_tx;
        config.output_on = tuning.output_on;
#ifdef PICO_BUILD
        if (is_transition && synth_) {
            synth_->notify_tx_line_transition(now_ms, config.values);
        }
#else
        (void)now_ms;
#endif
        refresh_rf_chain();
        tft_dirty_ = true;
        tui_dirty_ = true;
    } else if (raw_changed && screen_ == ScreenId::STATUS) {
        tft_dirty_ = true;
        tui_dirty_ = true;
    }
}

void AppController::update_ext_out_state(bool raw_gpio_high) {
    bool raw_changed = (raw_gpio_high != raw_ext_gpio_);
    raw_ext_gpio_ = raw_gpio_high;
    if (!config.output_softkey_enabled()) {
        tuning.output_on = config.compute_initial_output_on(raw_gpio_high);
        refresh_rf_chain();
        tft_dirty_ = true;
        tui_dirty_ = true;
    } else if (raw_changed && screen_ == ScreenId::STATUS) {
        tft_dirty_ = true;
        tui_dirty_ = true;
    }
}

uint32_t AppController::next_rng() {
    rng_state_ ^= rng_state_ << 13;
    rng_state_ ^= rng_state_ >> 17;
    rng_state_ ^= rng_state_ << 5;
    return rng_state_;
}

void AppController::commit_single_memory(int slot) {
    nvram_.save_single_memory(slot, config, themes, if_profiles, memories);
}

void AppController::commit_all_nvram() {
    nvram_.save_all(config, themes, if_profiles, memories);
}

void AppController::commit_metadata_nvram() {
    nvram_.save_metadata(config, themes, if_profiles, memories);
}

void AppController::commit_reset_scope(ConfigId action_id) {
    nvram_.execute_reset_scope(action_id, config, themes, if_profiles, memories);

    tuning.configure_bands(caps_.has_si5351, caps_.has_cmt2300a, caps_.demo_mode,
                           config.values.si5351_min_hz, config.values.si5351_max_hz);
    tuning.tx_tuning_ok = config.values.tx_tuning_allowed;
    tuning.output_on    = config.compute_initial_output_on(raw_ext_gpio_);
    update_tx_line_state(raw_tx_gpio_, 0, false);

    if (on_backlight_change)   on_backlight_change(config.values.backlight_pct);
    if (on_encoder_dir_change) on_encoder_dir_change(config.values.encoder_reverse);
    refresh_rf_chain();
}

void AppController::set_calibration_live(ActiveSynth target, int64_t ref_hz, int32_t cal_ppb, bool rf_on) {
#ifdef PICO_BUILD
    if (synth_) {
        synth_->enter_calibration_mode(target, ref_hz, cal_ppb, rf_on, config.values);
    }
#else
    (void)target; (void)ref_hz; (void)cal_ppb; (void)rf_on;
#endif
}

void AppController::end_calibration_live() {
#ifdef PICO_BUILD
    if (synth_) {
        synth_->exit_calibration_mode();
    }
#endif
}

void AppController::start_spectrum_hw() {
#ifdef PICO_BUILD
    if (synth_) {
        synth_->suspend_for_spectrum(config.values);
    }
    if (sweep_) {
        sweep_->init(caps_.has_cmt2300a);
        double center = static_cast<double>(tuning.rx_hz) * 1e-6;
        if (center < 127.0) center = 433.920; // Default UHF ISM view if VFO was on HF
        sweep_->set_center_span_mhz(center, 10.0, 1);
    }
#endif
}

void AppController::stop_spectrum_hw() {
#ifdef PICO_BUILD
    if (sweep_) {
        sweep_->stop();
    }
#endif
}

void AppController::handle_event(const UiEvent& ev, uint32_t now_ms) {
    last_now_ms_ = now_ms;
    rng_state_ ^= (now_ms + static_cast<uint32_t>(ev.type) * 31U);

    if (ev.type == EventType::TUI_REDRAW) {
        // Reconnected serial terminal: redraw TUI only without forcing TFT redraw!
        tui_dirty_ = true;
        return;
    }
    if (ev.type == EventType::LINE_TX_CHANGED) {
        update_tx_line_state(ev.active, now_ms, true);
        return;
    }
    if (ev.type == EventType::EXT_OUT_CHANGED) {
        update_ext_out_state(ev.active);
        return;
    }
    if (ev.type == EventType::ENCODER_STEP) {
        knob_phase_ = (knob_phase_ + ev.delta) & 7;
    }

    switch (screen_) {
        case ScreenId::SPLASH:           handle_splash_event(*this, ev);       break;
        case ScreenId::FREQ_VIEW:
        case ScreenId::MEM_VIEW:         handle_vfo_mem_event(*this, ev);      break;
        case ScreenId::MENU:             handle_menu_event(*this, ev);         break;
        case ScreenId::TEXT_ENTRY:       handle_text_entry_event(*this, ev);   break;
        case ScreenId::MEM_EDIT:         handle_mem_edit_event(*this, ev);     break;
        case ScreenId::BROWSER:          handle_browser_event(*this, ev);      break;
        case ScreenId::MEM_CREATE_MULTI: handle_mem_multi_event(*this, ev);    break;
        case ScreenId::GROUP_DELETE:     handle_group_del_event(*this, ev);    break;
        case ScreenId::IF_PROFILES:      handle_if_prof_event(*this, ev);      break;
        case ScreenId::COLOR_SCHEMES:    handle_color_scheme_event(*this, ev); break;
        case ScreenId::CONFIG:           handle_config_event(*this, ev);       break;
        case ScreenId::CALIBRATION:      handle_calibration_event(*this, ev);  break;
        case ScreenId::SPECTRUM:         handle_spectrum_event(*this, ev);     break;
        case ScreenId::STATUS:           handle_status_event(*this, ev);       break;
    }

    tft_dirty_ = true;
    tui_dirty_ = true;
}

void AppController::tick(uint32_t now_ms) {
    last_now_ms_ = now_ms;
    // 1. Splash screen auto-advance
    if (screen_ == ScreenId::SPLASH && static_cast<int32_t>(now_ms - splash_until_ms_) >= 0) {
        StartupView sv = config.values.startup_view;
        if (sv == StartupView::FREQ)     switch_screen(ScreenId::FREQ_VIEW);
        else if (sv == StartupView::MEM) switch_screen(ScreenId::MEM_VIEW);
        else                             enter_menu(ScreenId::MENU);
    }

    // 2. TX_SETTLE timer completion
#ifdef PICO_BUILD
    if (synth_) {
        synth_->tick(now_ms, tuning, if_profiles, config.values);
    }
#endif

    // 3. Smooth pixel-row scrolling animation on Config Screen (~60 Hz step)
    if (screen_ == ScreenId::CONFIG && cfg_screen.smooth_scroll &&
        cfg_screen.scroll_px != cfg_screen.target_px &&
        static_cast<uint32_t>(now_ms - last_anim_ms_) >= 14) {
        last_anim_ms_ = now_ms;
        int diff = cfg_screen.target_px - cfg_screen.scroll_px;
        int step = diff / 2;
        if (step == 0) step = (diff > 0) ? 1 : -1;
        cfg_screen.scroll_px += step;
        tft_dirty_ = true; // Animate TFT smoothly without spamming serial TUI!
    }

    // 4. Spectrum EXIT button 5-second auto-hide & live sweep frame update
    if (screen_ == ScreenId::SPECTRUM && spec_screen.exit_visible &&
        static_cast<int32_t>(now_ms - spec_screen.exit_hide_ms) >= 0) {
        spec_screen.exit_visible = false;
        tft_dirty_ = true;
    }
#ifdef PICO_BUILD
    if (screen_ == ScreenId::SPECTRUM && sweep_) {
        if (sweep_->perform_sweep()) {
            tft_dirty_ = true;
        }
    }
#endif
}

void AppController::render_tft(Graphics& gfx) {
    gfx.reset_clip();
    switch (screen_) {
        case ScreenId::SPLASH:           render_splash_tft(*this, gfx);       break;
        case ScreenId::FREQ_VIEW:
        case ScreenId::MEM_VIEW:         render_vfo_mem_tft(*this, gfx);      break;
        case ScreenId::MENU:             render_menu_tft(*this, gfx);         break;
        case ScreenId::TEXT_ENTRY:       render_text_entry_tft(*this, gfx);   break;
        case ScreenId::MEM_EDIT:         render_mem_edit_tft(*this, gfx);     break;
        case ScreenId::BROWSER:          render_browser_tft(*this, gfx);      break;
        case ScreenId::MEM_CREATE_MULTI: render_mem_multi_tft(*this, gfx);    break;
        case ScreenId::GROUP_DELETE:     render_group_del_tft(*this, gfx);    break;
        case ScreenId::IF_PROFILES:      render_if_prof_tft(*this, gfx);      break;
        case ScreenId::COLOR_SCHEMES:    render_color_scheme_tft(*this, gfx); break;
        case ScreenId::CONFIG:           render_config_tft(*this, gfx);       break;
        case ScreenId::CALIBRATION:      render_calibration_tft(*this, gfx);  break;
        case ScreenId::SPECTRUM:         render_spectrum_tft(*this, gfx);     break;
        case ScreenId::STATUS:           render_status_tft(*this, gfx);       break;
    }
}

} // namespace vfo
