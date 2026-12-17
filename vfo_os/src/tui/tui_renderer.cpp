#include "tui/tui_renderer.h"
#include <cstdio>
#include <cstdarg>
#include <cstring>

#ifdef PICO_BUILD
#include "pico/stdlib.h"
#include "pico/stdio_usb.h"
#endif

namespace {

constexpr size_t TUI_BUF_CAP = 12288;
char   g_tui_buf[TUI_BUF_CAP];
size_t g_tui_len = 0;

void append_raw(const char* s, size_t n) {
    if (!s || n == 0) return;
    if (g_tui_len + n >= TUI_BUF_CAP) {
        // Flush partial chunk if frame approaches buffer capacity
        TUI_EndFrame();
    }
    if (n < TUI_BUF_CAP - g_tui_len) {
        std::memcpy(g_tui_buf + g_tui_len, s, n);
        g_tui_len += n;
    }
}

void append_str(const char* s) {
    if (s) append_raw(s, std::strlen(s));
}

} // namespace

extern "C" {

void TUI_BeginFrame(void) {
    g_tui_len = 0;
}

void TUI_EndFrame(void) {
    if (g_tui_len == 0) return;
#ifdef PICO_BUILD
    if (stdio_usb_connected()) {
        fwrite(g_tui_buf, 1, g_tui_len, stdout);
        fflush(stdout);
    }
#endif
    g_tui_len = 0;
}

void TUI_Clear(void) {
    append_str("\x1b[0m\x1b[2J\x1b[H");
}

void TUI_Goto(uint8_t row, uint8_t col) {
    char seq[24];
    int n = std::snprintf(seq, sizeof(seq), "\x1b[%u;%uH",
                          static_cast<unsigned>(row), static_cast<unsigned>(col));
    if (n > 0) append_raw(seq, static_cast<size_t>(n));
}

void TUI_SetForeground(uint32_t rgb) {
    char seq[28];
    unsigned r = (rgb >> 16) & 0xFFU;
    unsigned g = (rgb >> 8)  & 0xFFU;
    unsigned b =  rgb        & 0xFFU;
    int n = std::snprintf(seq, sizeof(seq), "\x1b[38;2;%u;%u;%um", r, g, b);
    if (n > 0) append_raw(seq, static_cast<size_t>(n));
}

void TUI_SetBackground(uint32_t rgb) {
    char seq[28];
    unsigned r = (rgb >> 16) & 0xFFU;
    unsigned g = (rgb >> 8)  & 0xFFU;
    unsigned b =  rgb        & 0xFFU;
    int n = std::snprintf(seq, sizeof(seq), "\x1b[48;2;%u;%u;%um", r, g, b);
    if (n > 0) append_raw(seq, static_cast<size_t>(n));
}

void TUI_SetInverse(bool enable) {
    append_str(enable ? "\x1b[7m" : "\x1b[27m");
}

void TUI_SetBold(bool enable) {
    append_str(enable ? "\x1b[1m" : "\x1b[22m");
}

void TUI_SetUnderline(bool enable) {
    append_str(enable ? "\x1b[4m" : "\x1b[24m");
}

void TUI_ResetAttributes(void) {
    append_str("\x1b[0m");
}

void TUI_Print(const char *text) {
    append_str(text);
}

void TUI_Printf(const char *fmt, ...) {
    char tmp[256];
    va_list ap;
    va_start(ap, fmt);
    int n = std::vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n > 0) {
        size_t len = (static_cast<size_t>(n) < sizeof(tmp)) ? static_cast<size_t>(n) : (sizeof(tmp) - 1);
        append_raw(tmp, len);
    }
}

void TUI_ClearLine(void) {
    append_str("\x1b[2K");
}

void TUI_ShowCursor(bool enable) {
    append_str(enable ? "\x1b[?25h" : "\x1b[?25l");
}

} // extern "C"
