#include "tui/tui_input.h"
#include <cstring>
#include <cstdlib>

#ifdef PICO_BUILD
#include "pico/stdlib.h"
#include "pico/stdio_usb.h"
#endif

namespace vfo {

namespace {
void emit_sw_short(EventQueue& q, uint8_t btn) {
    UiEvent ev{}; ev.type = EventType::SW_SHORT; ev.button = btn; ev.from_tui = true; q.push(ev);
}
void emit_sw_long(EventQueue& q, uint8_t btn) {
    UiEvent ev{}; ev.type = EventType::SW_LONG; ev.button = btn; ev.from_tui = true; q.push(ev);
}
void emit_enc(EventQueue& q, int16_t delta) {
    UiEvent ev{}; ev.type = EventType::ENCODER_STEP; ev.delta = delta; ev.from_tui = true; q.push(ev);
}
void emit_simple(EventQueue& q, EventType t) {
    UiEvent ev{}; ev.type = t; ev.from_tui = true; q.push(ev);
}
} // namespace

void TuiInputParser::feed_byte(uint8_t b, uint32_t now_ms, EventQueue& queue) {
    if (esc_state_ == EscState::IDLE) {
        if (b == 0x1B) {
            esc_state_    = EscState::GOT_ESC;
            esc_start_ms_ = now_ms;
            csi_len_      = 0;
            return;
        }
        if (b == '\r' || b == '\n') {
            emit_simple(queue, EventType::TUI_ENTER);
        } else if (b == 0x7F || b == 0x08) {
            emit_simple(queue, EventType::TUI_BACKSPACE);
        } else if (b == 0x0C) { // Ctrl+L -> Redraw terminal
            emit_simple(queue, EventType::TUI_REDRAW);
        } else if (b == 0x12) { // Ctrl+R -> SW5+SW6 chord convenience
            emit_simple(queue, EventType::CHORD_SW5_SW6);
        } else if (b >= 32 && b <= 126) {
            UiEvent ev{};
            ev.type     = EventType::TUI_CHAR;
            ev.ch       = static_cast<char>(b);
            ev.from_tui = true;
            queue.push(ev);
        }
        return;
    }

    if (esc_state_ == EscState::GOT_ESC) {
        if (b == '[') {
            esc_state_ = EscState::CSI;
            csi_len_   = 0;
            return;
        }
        if (b == 'O') {
            esc_state_ = EscState::SS3;
            csi_len_   = 0;
            return;
        }
        // Double ESC or ESC + char -> emit ESC and re-process byte
        esc_state_ = EscState::IDLE;
        emit_simple(queue, EventType::TUI_ESC);
        if (b != 0x1B) feed_byte(b, now_ms, queue);
        return;
    }

    if (esc_state_ == EscState::SS3) {
        // SS3 sequences: \x1bOP..OS (F1..F4) or \x1bO2P..O2S (Shift+F1..F4)
        if (b == '2' && csi_len_ == 0) {
            csi_buf_[csi_len_++] = '2';
            return;
        }
        bool shift = (csi_len_ == 1 && csi_buf_[0] == '2');
        esc_state_ = EscState::IDLE;
        if (b >= 'P' && b <= 'S') {
            uint8_t sw = static_cast<uint8_t>(1 + (b - 'P'));
            if (shift) emit_sw_long(queue, sw);
            else       emit_sw_short(queue, sw);
        } else if (b == 'H') {
            emit_simple(queue, EventType::TUI_HOME);
        } else if (b == 'F') {
            emit_simple(queue, EventType::TUI_END);
        }
        return;
    }

    // EscState::CSI (\x1b[ ...)
    if (b >= 0x40 && b <= 0x7E) {
        // Final byte of CSI sequence!
        csi_buf_[csi_len_] = '\0';
        esc_state_ = EscState::IDLE;

        // Arrow keys (per vfo_project_requirements.md: Up=CCW(-1), Down=CW(+1), Left=SW5, Right=SW6)
        if (b == 'A')      { emit_enc(queue, -1); return; }
        if (b == 'B')      { emit_enc(queue, +1); return; }
        if (b == 'D')      { emit_sw_short(queue, 5); return; }
        if (b == 'C')      { emit_sw_short(queue, 6); return; }
        if (b == 'H')      { emit_simple(queue, EventType::TUI_HOME); return; }
        if (b == 'F')      { emit_simple(queue, EventType::TUI_END); return; }

        // xterm Shift+F1..F4: \x1b[1;2P .. \x1b[1;2S
        if (b >= 'P' && b <= 'S') {
            uint8_t sw = static_cast<uint8_t>(1 + (b - 'P'));
            if (std::strstr(csi_buf_, ";2") != nullptr) emit_sw_long(queue, sw);
            else                                        emit_sw_short(queue, sw);
            return;
        }

        // Tilde sequences: \x1b[<num>~ or \x1b[<num>;2~
        if (b == '~') {
            bool shift = (std::strstr(csi_buf_, ";2") != nullptr);
            int code = std::atoi(csi_buf_);
            switch (code) {
                case 1:
                case 7:  emit_simple(queue, EventType::TUI_HOME); break;
                case 3:  emit_simple(queue, EventType::TUI_DELETE); break;
                case 4:
                case 8:  emit_simple(queue, EventType::TUI_END); break;
                case 5:  emit_simple(queue, EventType::TUI_PAGE_UP); break;
                case 6:  emit_simple(queue, EventType::TUI_PAGE_DOWN); break;
                case 11: if (shift) emit_sw_long(queue, 1); else emit_sw_short(queue, 1); break;
                case 12: if (shift) emit_sw_long(queue, 2); else emit_sw_short(queue, 2); break;
                case 13: if (shift) emit_sw_long(queue, 3); else emit_sw_short(queue, 3); break;
                case 14: if (shift) emit_sw_long(queue, 4); else emit_sw_short(queue, 4); break;
                // VT220 Shift+F1..F4 (23~, 24~, 25~, 26~)
                case 23: emit_sw_long(queue, 1); break;
                case 24: emit_sw_long(queue, 2); break;
                case 25: emit_sw_long(queue, 3); break;
                case 26: emit_sw_long(queue, 4); break;
                default: break;
            }
        }
        return;
    }

    if (csi_len_ < 15) {
        csi_buf_[csi_len_++] = static_cast<char>(b);
    } else {
        esc_state_ = EscState::IDLE;
    }
}

void TuiInputParser::flush_timeout(uint32_t now_ms, EventQueue& queue) {
    if (esc_state_ == EscState::GOT_ESC && static_cast<uint32_t>(now_ms - esc_start_ms_) >= 35) {
        esc_state_ = EscState::IDLE;
        emit_simple(queue, EventType::TUI_ESC);
    }
}

#ifdef PICO_BUILD
void TuiInputParser::poll_usb(uint32_t now_ms, EventQueue& queue) {
    bool connected = stdio_usb_connected();
    if (connected && !was_connected_) {
        // USB reconnected -> trigger clean TUI redraw without forcing TFT redraw!
        emit_simple(queue, EventType::TUI_REDRAW);
    }
    was_connected_ = connected;
    if (!connected) return;

    for (int i = 0; i < 32; ++i) {
        int ch = getchar_timeout_us(0);
        if (ch == PICO_ERROR_TIMEOUT) break;
        feed_byte(static_cast<uint8_t>(ch & 0xFF), now_ms, queue);
    }
    flush_timeout(now_ms, queue);
}
#endif

} // namespace vfo
