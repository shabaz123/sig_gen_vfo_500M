#pragma once

#include <cstdint>

namespace vfo {

enum class EventType : uint8_t {
    NONE = 0,
    SW_SHORT,          // button = 1..6 (SW1..SW6) or 7 (ENC_SW)
    SW_LONG,           // button = 1..4 (SW1..SW4 long hold >= 1000 ms, or Shift+F1..F4)
    CHORD_SW5_SW6,     // Simultaneous press of SW5 + SW6
    ENCODER_STEP,      // delta = +1/-1..N; mod_sw5 / mod_sw6 indicate held buttons
    LINE_TX_CHANGED,   // active = raw GPIO14 state
    EXT_OUT_CHANGED,   // active = raw GPIO15 state

    // Optional terminal-originated conveniences (processed through same sequential handler)
    TUI_CHAR,          // ch = printable ASCII character (direct text or numeric typing)
    TUI_BACKSPACE,     // Backspace key
    TUI_DELETE,        // Delete key
    TUI_ENTER,         // Enter / Return key
    TUI_ESC,           // Escape key
    TUI_PAGE_UP,       // Jump up in lists
    TUI_PAGE_DOWN,     // Jump down in lists
    TUI_HOME,          // First item in list
    TUI_END,           // Last item in list
    TUI_REDRAW         // Ctrl+L or USB reconnect
};

struct UiEvent {
    EventType type    = EventType::NONE;
    uint8_t   button  = 0;     // 1..7 for SW1..SW7
    int16_t   delta   = 0;     // Signed encoder step count
    char      ch      = 0;     // ASCII character for TUI_CHAR
    bool      active   = false; // State for GPIO lines
    bool      mod_sw5  = false; // True if SW5 held during encoder turn
    bool      mod_sw6  = false; // True if SW6 held during encoder turn
    bool      from_tui = false; // True if originated from USB Serial TUI
};

// Simple lock-free single-core ring buffer for sequential UI events
class EventQueue {
public:
    static constexpr int CAPACITY = 64;

    bool push(const UiEvent& ev) {
        int next = (head_ + 1) % CAPACITY;
        if (next == tail_) return false;
        buf_[head_] = ev;
        head_ = next;
        return true;
    }

    bool pop(UiEvent& out) {
        if (tail_ == head_) return false;
        out = buf_[tail_];
        tail_ = (tail_ + 1) % CAPACITY;
        return true;
    }

    bool empty() const { return tail_ == head_; }
    void clear() { tail_ = head_ = 0; }

private:
    UiEvent buf_[CAPACITY]{};
    int head_ = 0;
    int tail_ = 0;
};

} // namespace vfo
