#pragma once

#include <cstdint>

namespace vfo {

// Firmware version string shown in Config and Splash
constexpr const char* FW_VERSION_STR = "1.0.0";

// UI timing constants
constexpr uint32_t VIEW_FLIP_PERIOD_MS    = 1000; // Long-press SW1 to toggle Freq/Mem View
constexpr uint32_t LONG_PRESS_PERIOD_MS   = 1000; // General long-press threshold (SW1-SW4)
constexpr uint32_t CHORD_WINDOW_MS        = 35;   // Stagger window for SW5+SW6 chord press

// ST7789P3 284x76 TFT (SPI0)
constexpr int PIN_TFT_CS       = 17;
constexpr int PIN_TFT_SCK      = 18;
constexpr int PIN_TFT_MOSI     = 19;
constexpr int PIN_TFT_DC       = 20;
constexpr int PIN_TFT_RST      = 21;
constexpr int PIN_TFT_PWM      = 22; // External pull-down -> OFF until driven
constexpr uint32_t TFT_SPI_HZ  = 33000000;

// CMT2300A (Bit-banged 3-wire SPI + FIFO CS + Direct TX DIN)
constexpr int PIN_CMT_SCLK     = 2;
constexpr int PIN_CMT_SDIO     = 3;
constexpr int PIN_CMT_CSB      = 4;
constexpr int PIN_CMT_FCSB     = 5;
constexpr int PIN_CMT_IO3      = 6;

// Rotary Encoder (External pull-ups on A/B; internal pull-up required on SW)
constexpr int PIN_ENC_B        = 7;
constexpr int PIN_ENC_A        = 8;
constexpr int PIN_ENC_SW       = 9;

// Shared I2C1 Bus (Si5351A + TCA9554PWR)
constexpr int PIN_I2C_SDA      = 26;
constexpr int PIN_I2C_SCL      = 27;
constexpr int PIN_TCA_INT      = 16; // Active-low open-drain, external pull-up
constexpr uint32_t I2C_BAUD_HZ = 400000;

// 7-bit I2C addresses
constexpr uint8_t I2C_ADDR_TCA9554 = 0x20; // TCA9554PWR (non-A), A2=A1=A0=0
constexpr uint8_t I2C_ADDR_SI5351  = 0x60; // Si5351A default address

// External Control Lines (Internal pull-downs enabled)
constexpr int  PIN_TX_LINE                = 14;   // Configurable HIGH=TX / LOW=TX / DISABLED
constexpr int  PIN_EXT_OUT_EN             = 15;   // Configurable EXT: HIGH / EXT: LOW
constexpr bool HW_LINE_INVERTING_BUFFERS  = true; // Silent HAL inversion for hardware protection buffers

} // namespace vfo
