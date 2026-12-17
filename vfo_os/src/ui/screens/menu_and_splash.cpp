#include "ui/app_state.h"
#include "ui/ui_widgets.h"
#include "ui/menu_icons_data.h"
#include "hal/board_pins.h"
#include <cstdio>
#include <cstring>
#include <algorithm>

namespace vfo {

// ============================================================================
// SPLASH SCREEN
// ============================================================================

void handle_splash_event(AppController& app, const UiEvent& ev) {
    if (ev.type == EventType::SW_SHORT || ev.type == EventType::SW_LONG ||
        ev.type == EventType::ENCODER_STEP || ev.type == EventType::TUI_ENTER ||
        ev.type == EventType::TUI_ESC || ev.type == EventType::TUI_CHAR) {
        StartupView sv = app.config.values.startup_view;
        if (sv == StartupView::FREQ)     app.switch_screen(ScreenId::FREQ_VIEW);
        else if (sv == StartupView::MEM) app.switch_screen(ScreenId::MEM_VIEW);
        else                             app.enter_menu(ScreenId::MENU);
    }
}

void render_splash_tft(AppController& app, Graphics& gfx) {
    const ColorScheme& sc = get_color_scheme(app.themes.freq_view);
    gfx.fill(sc.background);
    gfx.rect_incl(0, 0, 283, 75, sc.scale_border, false);
    gfx.rect_incl(2, 2, 281, 16, sc.banner_bg, true);

    char ver_str[32]{};
    std::snprintf(ver_str, sizeof(ver_str), "FW %s", FW_VERSION_STR);
    draw_string(gfx, smallwide_10, 6, 13, "DUAL-SYNTH RF VFO", sc.banner_text, sc.banner_bg);
    draw_string_right(gfx, smallwide_10, 277, 13, ver_str, sc.secondary_text, sc.banner_bg);

    draw_string_center(gfx, inconsolata_bold_22, 4, 279, 44, "SI5351 + CMT2300", sc.frequency, sc.background);

    const auto& c = app.caps();
    char hw_line[48]{};
    if (c.demo_mode) {
        std::strcpy(hw_line, "MODE: DEMO (NO RF SYNTH DETECTED)");
    } else {
        std::snprintf(hw_line, sizeof(hw_line), "SI5351:%s  CMT2300:%s  IO:%s",
                      c.has_si5351 ? "OK" : "--",
                      c.has_cmt2300a ? "OK" : "--",
                      c.has_tca9554 ? "OK" : "--");
    }
    draw_string_center(gfx, smallwide_10, 4, 279, 68, hw_line, sc.accent, sc.background);
}

// ============================================================================
// MAIN MENU SCREEN (11 Icons matching menu_mockup.py & nav-chart2.png)
// ============================================================================

namespace {

struct MenuItemSpec {
    const char* key;
    const char* title;
    int x, y, w, h;
    bool large_icon;
};

// Exact MENU_ORDER and bounding boxes from menu_mockup.py
const MenuItemSpec MENU_ITEMS[MenuState::ITEM_COUNT] = {
    { "M+",       "MEMORY: CREATE ENTRY",    7,  39, 26, 19, false },
    { "G+",       "GROUP: CREATE",           7,  17, 24, 19, false },
    { "M-",       "MEMORY: DELETE",         36,  39, 26, 19, false },
    { "G-",       "GROUP: DELETE",          36,  17, 24, 19, false },
    { "M++",      "MEMORY: CREATE MULTIPLE",66,  17, 45, 19, false },
    { "copy",     "MEMORY: COPY",           68,  39, 19, 19, false },
    { "edit",     "MEMORY: EDIT",           94,  39, 19, 19, false },
    { "mixer",    "IF PROFILE MANAGER",    117,  22, 30, 32, true  },
    { "palette",  "COLOR THEME",           151,  22, 32, 32, true  },
    { "spectrum", "SPECTRUM VIEW",         187,  22, 32, 32, true  },
    { "settings", "SETTINGS",              223,  22, 30, 32, true  }
};

void draw_menu_icon(Graphics& gfx, const ColorScheme& sc, int idx, bool selected) {
    const MenuIconBitmap& bm = MENU_ICON_BITMAPS[idx];
    uint16_t bg = sc.background;
    uint16_t base = selected ? sc.frequency : sc.accent;
    uint16_t p1 = ui::blend_rgb565_weight(base, bg, 122);               // ~0.48 toward base
    uint16_t p2 = base;
    uint16_t p3 = ui::blend_rgb565_weight(sc.button_text, base, 107);   // ~0.42 toward button_text

    auto ch565 = [](uint16_t c, int& r, int& g, int& b) {
        r = (c >> 11) & 0x1F;
        g = (c >> 5)  & 0x3F;
        b = c & 0x1F;
    };
    int r1, g1, b1, r2, g2, b2, r3, g3, b3;
    ch565(p1, r1, g1, b1);
    ch565(p2, r2, g2, b2);
    ch565(p3, r3, g3, b3);

    const uint16_t* px = &MENU_ICON_PIXELS[bm.offset];
    for (int py = 0; py < bm.h; ++py) {
        for (int px_x = 0; px_x < bm.w; ++px_x) {
            uint16_t v = *px++;
            uint8_t cov = static_cast<uint8_t>((v >> 12) & 0x3U);
            if (cov == 0) continue;
            uint32_t w1 = (v >> 6) & 0x3FU;
            uint32_t w3 = v & 0x3FU;
            uint32_t w2 = 63U - w1 - w3;
            uint32_t rf = (w1 * r1 + w2 * r2 + w3 * r3 + 31U) / 63U;
            uint32_t gf = (w1 * g1 + w2 * g2 + w3 * g3 + 31U) / 63U;
            uint32_t bf = (w1 * b1 + w2 * b2 + w3 * b3 + 31U) / 63U;
            uint16_t fg = static_cast<uint16_t>((rf << 11) | (gf << 5) | bf);
            gfx.pixel(bm.x + px_x, bm.y + py, blend_rgb565_2bpp(fg, bg, cov));
        }
    }
}

void draw_menu_focus_outline(Graphics& gfx, const ColorScheme& sc, int idx) {
    const MenuItemSpec& it = MENU_ITEMS[idx];
    int l = it.x - 2, t = it.y - 2;
    int r = it.x + it.w + 1, b = it.y + it.h + 1;
    uint16_t col = sc.scale_border;

    for (int yy = t; yy <= b; ++yy) {
        for (int xx = l; xx <= r; ++xx) {
            if (!(xx == l || xx == r || yy == t || yy == b)) continue;
            if (it.large_icon && yy != t && yy != b && yy > t + 7 && yy < b - 7) continue;
            bool overlaps_other = false;
            for (int k = 0; k < MenuState::ITEM_COUNT; ++k) {
                if (k == idx) continue;
                const MenuItemSpec& o = MENU_ITEMS[k];
                if (xx >= o.x && xx < o.x + o.w && yy >= o.y && yy < o.y + o.h) {
                    overlaps_other = true;
                    break;
                }
            }
            if (!overlaps_other) {
                gfx.pixel(xx, yy, col);
            }
        }
    }
}

void activate_selected_menu_item(AppController& app) {
    switch (app.menu.selected) {
        case 0: // M+ (Memory Create)
            begin_mem_edit_screen(app, MemEditOrigin::CREATE_M_PLUS, ScreenId::MENU);
            break;
        case 1: // G+ (Group Create)
            if (app.memories.group_count() >= MemoryBank::MAX_GROUPS) {
                app.menu.popup_open = true;
                std::strcpy(app.menu.popup_line1, "MAX 32 GROUPS");
                std::strcpy(app.menu.popup_line2, "LIMIT REACHED");
            } else {
                app.open_text_entry("NEW: GROUP", "", ScreenId::MENU, TextEntryPurpose::MENU_NEW_GROUP);
            }
            break;
        case 2: // M- (Memory Delete)
            begin_browser_screen(app, BrowserMode::MEM_DELETE);
            break;
        case 3: // G- (Group Delete)
            begin_group_del_screen(app);
            break;
        case 4: // M++ (Memory Create Multiple)
            begin_mem_multi_screen(app);
            break;
        case 5: // copy (Memory Copy)
            begin_browser_screen(app, BrowserMode::MEM_COPY);
            break;
        case 6: // edit (Memory Edit)
            begin_browser_screen(app, BrowserMode::MEM_EDIT);
            break;
        case 7: // mixer (IF Profile Manager)
            begin_if_prof_screen(app, ScreenId::MENU);
            break;
        case 8: // palette (Color Scheme Editor)
            begin_color_scheme_screen(app);
            break;
        case 9: // spectrum (Spectrum View)
            begin_spectrum_screen(app);
            break;
        case 10: // settings (Config Screen)
            begin_config_screen(app, ScreenId::MENU);
            break;
    }
}

// Per requirements line 179:
// - Entered from FREQ_VIEW -> SW2 shows "MEM VIEW" (switches to MEM_VIEW)
// - Entered from MEM_VIEW  -> SW2 shows "FREQ VIEW" (switches to FREQ_VIEW)
// - Entered from startup/other -> SW2 shows last active main view ("FREQ VIEW" by default)
ScreenId menu_exit_target(const MenuState& ms) {
    if (ms.entered_from == ScreenId::FREQ_VIEW || ms.entered_from == ScreenId::MEM_VIEW) {
        return ms.entered_from;
    }
    return ms.last_main_view;
}

} // namespace

void handle_menu_event(AppController& app, const UiEvent& ev) {
    MenuState& ms = app.menu;

    if (ms.popup_open) {
        if (ev.type == EventType::SW_SHORT || ev.type == EventType::TUI_ENTER || ev.type == EventType::TUI_ESC) {
            ms.popup_open = false;
        }
        return;
    }

    switch (ev.type) {
        case EventType::ENCODER_STEP:
            ms.selected = std::clamp(ms.selected + static_cast<int>(ev.delta), 0, MenuState::ITEM_COUNT - 1);
            break;

        case EventType::TUI_HOME:
            ms.selected = 0;
            break;

        case EventType::TUI_END:
            ms.selected = MenuState::ITEM_COUNT - 1;
            break;

        case EventType::SW_SHORT:
            if (ev.button == 1) { // EXIT
                app.switch_screen(menu_exit_target(ms));
            } else if (ev.button == 2) { // FREQ VIEW
                app.switch_screen(ScreenId::FREQ_VIEW);
            } else if (ev.button == 3) { // MEM VIEW
                app.switch_screen(ScreenId::MEM_VIEW);
            } else if (ev.button == 4 || ev.button == 7) { // SELECT
                activate_selected_menu_item(app);
            } else if (ev.button == 5) {
                ms.selected = std::max(0, ms.selected - 1);
            } else if (ev.button == 6) {
                ms.selected = std::min(MenuState::ITEM_COUNT - 1, ms.selected + 1);
            }
            break;

        case EventType::TUI_ENTER:
            activate_selected_menu_item(app);
            break;

        case EventType::TUI_ESC:
            app.switch_screen(menu_exit_target(ms));
            break;

        default:
            break;
    }
}

void render_menu_tft(AppController& app, Graphics& gfx) {
    const ColorScheme& sc = app.active_scheme();
    const MenuState& ms   = app.menu;

    gfx.fill(sc.background);

    ui::draw_top_banner(gfx, sc, MENU_ITEMS[ms.selected].title);
    ui::draw_encoder_sidebar(gfx, sc, app.knob_phase(), "SEL", nullptr, nullptr, app.tuning.line_tx);

    draw_menu_focus_outline(gfx, sc, ms.selected);
    for (int i = 0; i < MenuState::ITEM_COUNT; ++i) {
        draw_menu_icon(gfx, sc, i, i == ms.selected);
    }

    if (ms.popup_open) {
        ui::draw_modal_popup(gfx, sc, 30, 17, 226, 56, ms.popup_line1, ms.popup_line2, true);
        const char* labels[4] = { "OK", "", "", "" };
        const bool  hi[4]     = { true, false, false, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
        return;
    }

    const char* labels[4] = { "EXIT", "FREQ VIEW", "MEM VIEW", "SELECT" };
    const bool  hi[4]     = { false, false, false, true };
    ui::draw_softkey_bar(gfx, sc, labels, hi);
}

} // namespace vfo
