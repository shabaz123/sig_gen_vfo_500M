#include "ui/app_state.h"
#include "ui/ui_widgets.h"
#include <cstring>
#include <cctype>
#include <algorithm>

namespace vfo {

namespace {
constexpr const char* CHARSET_AB  = " ABCDEFGHIJKLMNOPQRSTUVWXYZ";
constexpr const char* CHARSET_NUM = " 0123456789";
constexpr const char* CHARSET_SYM = " .-/#_+*():,!?&=@";
constexpr const char* CHARSETS[3] = { CHARSET_AB, CHARSET_NUM, CHARSET_SYM };

bool is_allowed_char(char c, uint8_t& out_mode) {
    for (uint8_t m = 0; m < 3; ++m) {
        if (std::strchr(CHARSETS[m], c) != nullptr) {
            out_mode = m;
            return true;
        }
    }
    return false;
}
} // namespace

void TextEntryState::begin(const char* hdr_title, const char* initial_text, ScreenId ret_scr,
                           TextEntryPurpose purp, int initial_cursor_override) {
    std::strncpy(title, hdr_title ? hdr_title : "TEXT ENTRY", sizeof(title) - 1);
    title[sizeof(title) - 1] = '\0';
    return_screen = ret_scr;
    purpose       = purp;
    error_popup   = false;
    error_msg[0]  = '\0';

    std::memset(buf, ' ', sizeof(buf));
    std::memset(saved, 0, sizeof(saved));

    int trimmed_len = 0;
    if (initial_text) {
        for (int i = 0; i < FIELD_LEN && initial_text[i] != '\0'; ++i) {
            char uc = static_cast<char>(std::toupper(static_cast<unsigned char>(initial_text[i])));
            uint8_t dummy = 0;
            if (!is_allowed_char(uc, dummy)) uc = ' ';
            saved[i] = uc;
            buf[SHIFT_LIMIT + i] = uc;
            if (uc != ' ') trimmed_len = i + 1;
        }
    }
    saved[FIELD_LEN] = '\0';

    window_start = SHIFT_LIMIT;
    if (initial_cursor_override >= 0 && initial_cursor_override < FIELD_LEN) {
        cursor = initial_cursor_override;
    } else {
        cursor = std::min(trimmed_len, FIELD_LEN - 1);
    }
    charset_mode = 0;
    sync_charset_to_char();
}

void TextEntryState::sync_charset_to_char() {
    char c = current_char();
    if (c == ' ') return; // Keep current mode on spaces
    uint8_t m = 0;
    if (is_allowed_char(c, m)) {
        charset_mode = m;
    }
}

void TextEntryState::rotate_drum(int steps) {
    if (steps == 0) return;
    const char* cs = CHARSETS[charset_mode];
    int len = static_cast<int>(std::strlen(cs));
    char cur = current_char();
    const char* pos = std::strchr(cs, cur);
    int idx = pos ? static_cast<int>(pos - cs) : 0;
    idx = ((idx + steps) % len + len) % len;
    set_current_char(cs[idx]);
}

void TextEntryState::cycle_charset() {
    charset_mode = static_cast<uint8_t>((charset_mode + 1) % 3);
    // Per text_entry_mockup.py: cycling charset resets current cell to space (index 0 of new charset)
    set_current_char(' ');
}

void TextEntryState::move_cursor(int delta) {
    if (delta < 0) {
        for (int k = 0; k < -delta; ++k) {
            if (cursor > 0) {
                --cursor;
            } else if (window_start > 0) {
                // Pan visible 10-char window left into left margin (shifts visible text right!)
                --window_start;
            }
        }
    } else if (delta > 0) {
        for (int k = 0; k < delta; ++k) {
            if (cursor < FIELD_LEN - 1) {
                ++cursor;
            } else if (window_start < 2 * SHIFT_LIMIT) {
                // Pan visible 10-char window right into right margin (shifts visible text left!)
                ++window_start;
            }
        }
    }
    sync_charset_to_char();
}

void TextEntryState::clear_current_char() {
    set_current_char(' ');
}

void TextEntryState::delete_shift_left() {
    // Shift only visible slots [cursor .. FIELD_LEN-1] left by 1, filling rightmost visible slot with ' '
    for (int i = cursor; i < FIELD_LEN - 1; ++i) {
        buf[window_start + i] = buf[window_start + i + 1];
    }
    buf[window_start + FIELD_LEN - 1] = ' ';
    sync_charset_to_char();
}

void TextEntryState::clear_all() {
    std::memset(buf, ' ', sizeof(buf));
    window_start = SHIFT_LIMIT;
    cursor       = 0;
    charset_mode = 0;
}

void TextEntryState::extract_visible_trimmed(char out_str[FIELD_LEN + 1]) const {
    int end_len = FIELD_LEN;
    while (end_len > 0 && buf[window_start + end_len - 1] == ' ') {
        --end_len;
    }
    for (int i = 0; i < end_len; ++i) {
        out_str[i] = buf[window_start + i];
    }
    out_str[end_len] = '\0';
}

void handle_text_entry_event(AppController& app, const UiEvent& ev) {
    TextEntryState& te = app.text_entry;

    if (te.error_popup) {
        if (ev.type == EventType::SW_SHORT && ev.button == 1) {
            te.error_popup = false;
        } else if (ev.type == EventType::TUI_ESC || ev.type == EventType::TUI_ENTER) {
            te.error_popup = false;
        }
        return;
    }

    switch (ev.type) {
        case EventType::ENCODER_STEP:
            te.rotate_drum(ev.delta);
            break;

        case EventType::SW_SHORT:
            if (ev.button == 1) { // CANCEL
                app.switch_screen(te.return_screen);
            } else if (ev.button == 2) { // Short press Delete -> space
                te.clear_current_char();
            } else if (ev.button == 3) { // DONE
                app.complete_text_entry();
            } else if (ev.button == 4) { // Cycle AB / 12 / :/
                te.cycle_charset();
            } else if (ev.button == 5) { // Cursor left / pan window
                te.move_cursor(-1);
            } else if (ev.button == 6) { // Cursor right / pan window
                te.move_cursor(1);
            }
            break;

        case EventType::SW_LONG:
            if (ev.button == 2) { // Long press Delete -> shift visible chars left
                te.delete_shift_left();
            }
            break;

        case EventType::CHORD_SW5_SW6:
            te.clear_all();
            break;

        // Optional TUI keyboard conveniences (direct typing, Backspace, Delete, Enter, Esc)
        case EventType::TUI_CHAR: {
            char uc = static_cast<char>(std::toupper(static_cast<unsigned char>(ev.ch)));
            uint8_t m = 0;
            if (is_allowed_char(uc, m)) {
                te.charset_mode = m;
                te.set_current_char(uc);
                if (te.cursor < TextEntryState::FIELD_LEN - 1) {
                    ++te.cursor;
                    te.sync_charset_to_char();
                }
            }
            break;
        }
        case EventType::TUI_BACKSPACE:
            if (te.cursor > 0 && te.current_char() == ' ') {
                --te.cursor;
            }
            te.clear_current_char();
            break;

        case EventType::TUI_DELETE:
            te.delete_shift_left();
            break;

        case EventType::TUI_HOME:
            te.cursor = 0;
            te.sync_charset_to_char();
            break;

        case EventType::TUI_END:
            te.cursor = TextEntryState::FIELD_LEN - 1;
            te.sync_charset_to_char();
            break;

        case EventType::TUI_ENTER:
            app.complete_text_entry();
            break;

        case EventType::TUI_ESC:
            app.switch_screen(te.return_screen);
            break;

        default:
            break;
    }
}

void render_text_entry_tft(AppController& app, Graphics& gfx) {
    const ColorScheme& sc = app.active_scheme();
    const TextEntryState& te = app.text_entry;

    gfx.fill(sc.background);

    // Full-width top banner (no right encoder sidebar on Text Entry per text_entry_mockup.py!)
    // Title is right-aligned at x=281 so the vertical character drum at left slots doesn't cover it!
    gfx.rect_incl(0, 0, 283, 12, sc.banner_bg, true);
    draw_string_right(gfx, smallwide_10, 281, 11, te.title, sc.banner_text, sc.banner_bg);

    constexpr int PITCH = 28;
    constexpr int START_X = 2;

    const char* cs = CHARSETS[te.charset_mode];
    int cs_len = static_cast<int>(std::strlen(cs));

    for (int i = 0; i < TextEntryState::FIELD_LEN; ++i) {
        int cell_x = START_X + i * PITCH;
        char ch = te.buf[te.window_start + i];

        if (i == te.cursor) {
            // Active vertical drum column (y = 0..61 overlays banner at cursor slot)
            int left  = cell_x - 2;
            int right = cell_x + 22;
            gfx.rect_incl(left, 0, right, 61, sc.scale_highlight, true);
            gfx.rect_incl(left, 0, right, 61, sc.scale_border, false);

            // Center active character band (y = 17..47) in inverse highlight
            gfx.rect_incl(left, 17, right, 47, sc.frequency, true);
            if (ch == ' ') {
                gfx.hline(cell_x + 3, 44, 13, sc.background);
                gfx.hline(cell_x + 3, 45, 13, sc.background);
            } else {
                draw_char(gfx, inconsolata_bold_22, cell_x + 2, 41, ch, sc.background, sc.frequency);
            }

            // Foreshortened neighbor characters above (y=2..15) and below (y=49..60)
            const char* pos = std::strchr(cs, ch);
            int c_idx = pos ? static_cast<int>(pos - cs) : 0;
            char prev_c = cs[(c_idx - 1 + cs_len) % cs_len];
            char next_c = cs[(c_idx + 1) % cs_len];

            if (prev_c == ' ') {
                gfx.hline(cell_x + 4, 13, 11, sc.secondary_text);
            } else {
                draw_char_drum_neighbor(gfx, inconsolata_bold_22, cell_x + 2, 2, 13, prev_c, sc.secondary_text, sc.scale_highlight);
            }
            if (next_c == ' ') {
                gfx.hline(cell_x + 4, 55, 11, sc.secondary_text);
            } else {
                draw_char_drum_neighbor(gfx, inconsolata_bold_22, cell_x + 2, 49, 12, next_c, sc.secondary_text, sc.scale_highlight);
            }
        } else {
            if (ch == ' ') {
                gfx.hline(cell_x + 3, 48, 12, sc.secondary_text);
            } else {
                draw_char(gfx, inconsolata_bold_22, cell_x + 2, 44, ch, sc.frequency, sc.background);
            }
        }
    }

    if (te.error_popup) {
        ui::draw_modal_popup(gfx, sc, 24, 18, 259, 54, te.error_msg, nullptr, true);
        const char* labels[4] = { "BACK", "", "", "" };
        const bool  hi[4]     = { true, false, false, false };
        ui::draw_softkey_bar(gfx, sc, labels, hi);
        return;
    }

    // Softkey bar: SW1=CANCEL, SW2=[<X] delete icon, SW3=DONE, SW4=[AB|12|:/] 3-segment indicator
    const char* labels[4] = { "CANCEL", "", "DONE", "" };
    const bool  hi[4]     = { false, false, true, false };
    ui::draw_softkey_bar(gfx, sc, labels, hi);

    // Draw [<x] backspace tag icon centered in SW2 (x = 72..140, y = 64..75)
    {
        int ix = 98, iy = 65;
        gfx.line(ix, iy + 5, ix + 5, iy + 1, sc.button_text);
        gfx.line(ix, iy + 5, ix + 5, iy + 9, sc.button_text);
        gfx.hline(ix + 5, iy + 1, 12, sc.button_text);
        gfx.hline(ix + 5, iy + 9, 12, sc.button_text);
        gfx.vline(ix + 16, iy + 1, 9, sc.button_text);
        // Little 'x' inside tag
        gfx.line(ix + 8, iy + 3, ix + 13, iy + 7, sc.button_text);
        gfx.line(ix + 8, iy + 7, ix + 13, iy + 3, sc.button_text);
    }

    // Draw 3-segment charset selector [AB | 12 | :/] inside SW4 (x = 214..282)
    {
        static const char* SEG_TXT[3] = { "AB", "12", ":/" };
        for (int s = 0; s < 3; ++s) {
            int sx0 = 214 + s * 23;
            int sx1 = sx0 + 21;
            bool active = (te.charset_mode == s);
            uint16_t bg = active ? sc.button_indicator_bg   : sc.button_bg;
            uint16_t fg = active ? sc.button_indicator_text : sc.button_text;
            gfx.rect_incl(sx0, 63, sx1, 75, bg, true);
            draw_5x7_center(gfx, (sx0 + sx1) / 2, 66, SEG_TXT[s], fg);
        }
    }
}

} // namespace vfo
