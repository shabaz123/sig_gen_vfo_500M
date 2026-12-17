#pragma once

#include <cstdint>
#include "hal/ui_events.h"

namespace vfo {

// Non-blocking ANSI/VT100 terminal key & USB connection state parser.
// Testable on host via feed_byte() as well as live over Pico USB CDC via poll_usb().
class TuiInputParser {
public:
    // Feeds a single byte received from the terminal
    void feed_byte(uint8_t ch, uint32_t now_ms, EventQueue& queue);

    // Flushes standalone ESC key if no escape sequence continuation arrived within 35 ms
    void flush_timeout(uint32_t now_ms, EventQueue& queue);

#ifdef PICO_BUILD
    // Polls USB CDC connection status + non-blocking getchar_timeout_us(0)
    void poll_usb(uint32_t now_ms, EventQueue& queue);
#endif

private:
    enum class EscState : uint8_t {
        IDLE = 0,
        GOT_ESC,   // Saw 0x1B
        CSI,       // Saw 0x1B '['
        SS3        // Saw 0x1B 'O'
    };

    EscState esc_state_     = EscState::IDLE;
    char     csi_buf_[16]{};
    int      csi_len_       = 0;
    uint32_t esc_start_ms_  = 0;
    bool     was_connected_ = false;
};

} // namespace vfo
