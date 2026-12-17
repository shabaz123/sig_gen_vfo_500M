#include "pico/stdlib.h"
#include "hardware/spi.h"

#include "hal/board_pins.h"
#include "hal/hw_probe.h"
#include "hal/input_driver.h"
#include "drivers/st7789p3.h"
#include "graphics/graphics.h"
#include "storage/nvram.h"
#include "rf/synth_manager.h"
#include "rf/sweep_engine.h"
#include "ui/app_state.h"
#include "tui/tui_input.h"
#include "tui/tui_views.h"

namespace {

alignas(4) uint16_t g_tft_buffer[vfo::Graphics::TFT_W * vfo::Graphics::TFT_H];

ST7789P3*          g_display_ptr = nullptr;
vfo::InputDriver*  g_input_ptr   = nullptr;

void handle_backlight_change(uint8_t pct) {
    if (g_display_ptr) {
        g_display_ptr->set_brightness(pct);
    }
}

void handle_encoder_dir_change(bool reverse) {
    if (g_input_ptr) {
        g_input_ptr->set_encoder_reverse(reverse);
    }
}

} // namespace

int main() {
    stdio_init_all();

    // 1. Fast non-blocking startup hardware check (safe on bare Pico with no hardware attached)
    vfo::HardwareCapabilities caps = vfo::probe_hardware();

    // 2. Initialize ST7789P3 284x76 TFT over hardware SPI0 + DMA (write-only, never blocks on MISO)
    ST7789P3::Config tft_cfg{};
    tft_cfg.spi           = spi0;
    tft_cfg.pin_sck       = vfo::PIN_TFT_SCK;
    tft_cfg.pin_mosi      = vfo::PIN_TFT_MOSI;
    tft_cfg.pin_miso      = -1;
    tft_cfg.pin_cs        = vfo::PIN_TFT_CS;
    tft_cfg.pin_dc        = vfo::PIN_TFT_DC;
    tft_cfg.pin_reset     = vfo::PIN_TFT_RST;
    tft_cfg.pin_backlight = vfo::PIN_TFT_PWM;
    tft_cfg.pin_te        = -1;
    tft_cfg.width         = vfo::Graphics::TFT_W;
    tft_cfg.height        = vfo::Graphics::TFT_H;
    tft_cfg.x_offset      = 18;
    tft_cfg.y_offset      = 82;
    tft_cfg.baudrate      = vfo::TFT_SPI_HZ;
    tft_cfg.rotation      = ST7789P3::Rotation::DEG_90;
    tft_cfg.bgr           = false;
    tft_cfg.inverted      = false;

    ST7789P3 display(tft_cfg);
    display.init(100);
    g_display_ptr = &display;

    // 3. Initialize Input Driver, Dual-Bank Flash NVRAM, RF Synth Manager, Sweep Engine, and AppController
    static vfo::InputDriver        input_driver;
    static vfo::Rp2040FlashStorage flash_storage;
    static vfo::NvramManager       nvram(flash_storage);
    static vfo::SynthManager       synth_mgr;
    static vfo::SweepEngine        sweep_engine;
    static vfo::AppController      app(caps, nvram, &synth_mgr, &sweep_engine);
    static vfo::TuiInputParser     tui_input;
    static vfo::EventQueue         event_queue;

    g_input_ptr = &input_driver;
    app.on_backlight_change   = handle_backlight_change;
    app.on_encoder_dir_change = handle_encoder_dir_change;

    input_driver.init(caps);

    uint32_t boot_ms = to_ms_since_boot(get_absolute_time());
    app.startup(input_driver.raw_tx_gpio(), input_driver.raw_ext_out_gpio(), boot_ms);

    vfo::Graphics gfx(g_tft_buffer, vfo::Graphics::TFT_W, vfo::Graphics::TFT_H);

    // 4. Single-core sequential main loop (physical + USB Serial TUI share identical UI state)
    while (true) {
        uint32_t now_us = time_us_32();
        uint32_t now_ms = now_us / 1000U;

        input_driver.poll(now_us, event_queue);
        tui_input.poll_usb(now_ms, event_queue);

        vfo::UiEvent ev{};
        while (event_queue.pop(ev)) {
            app.handle_event(ev, now_ms);
        }

        app.tick(now_ms);

        // Update TFT via non-blocking SPI DMA
        if (app.tft_dirty()) {
            display.wait(); // Ensure previous async DMA frame has completed before rendering into buffer
            app.clear_tft_dirty();
            app.render_tft(gfx);
            display.blit_async(gfx.data(), 0, 0, vfo::Graphics::TFT_W, vfo::Graphics::TFT_H);
        }

        // Independently update USB Serial TUI only when tui_dirty is set
        if (app.tui_dirty()) {
            app.clear_tui_dirty();
            vfo::render_tui_screen(app);
        }
    }

    return 0;
}
