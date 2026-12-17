#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// Custom lightweight ANSI/VT100 terminal rendering API per vfo_project_requirements.md
void TUI_BeginFrame(void);
void TUI_EndFrame(void);

void TUI_Clear(void);
void TUI_Goto(uint8_t row, uint8_t col);
void TUI_SetForeground(uint32_t rgb);
void TUI_SetBackground(uint32_t rgb);
void TUI_SetInverse(bool enable);
void TUI_SetBold(bool enable);
void TUI_SetUnderline(bool enable);
void TUI_ResetAttributes(void);
void TUI_Print(const char *text);
void TUI_Printf(const char *fmt, ...);
void TUI_ClearLine(void);
void TUI_ShowCursor(bool enable);

#ifdef __cplusplus
}
#endif
