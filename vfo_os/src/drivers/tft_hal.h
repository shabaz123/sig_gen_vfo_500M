#pragma once

#include <cstdint>
#include <cstddef>
#include "hardware/spi.h"

namespace tft {

class Hal {
public:
    static void init_spi(spi_inst_t* spi, uint32_t baudrate, int pin_sck, int pin_mosi, int pin_miso);
    static uint32_t set_baudrate(spi_inst_t* spi, uint32_t baudrate);
    static void set_spi_16bit(spi_inst_t* spi);
    static void set_spi_8bit(spi_inst_t* spi);

    static void write8(spi_inst_t* spi, const uint8_t* data, size_t length);
    static void write8_repeated(spi_inst_t* spi, uint8_t value, size_t count);

    static void write16(spi_inst_t* spi, const uint16_t* data, size_t count);
    static void write16_repeated(spi_inst_t* spi, uint16_t value, size_t count);

    // Non-blocking DMA transfer (16-bit)
    static void dma_init(int& dma_channel);
    static void dma_start_16(int dma_channel, spi_inst_t* spi, const uint16_t* data, size_t count);
    static bool dma_busy(int dma_channel);
    static void dma_wait(int dma_channel);
    static void spi_drain(spi_inst_t* spi);

    // GPIO
    static void gpio_init_out(int pin, bool initial_level = false);
    static void gpio_init_in(int pin, bool pull_up = true, bool pull_down = false);
    static void gpio_set(int pin, bool level);
    static bool gpio_get(int pin);

    // Backlight PWM (100 Hz default so period >> TLV62569DBV ~800 us soft-start)
    static void pwm_init(int pin, uint32_t freq_hz = 100);
    static void pwm_set_duty(int pin, uint8_t percent);

    // Delays
    static void delay_ms(uint32_t ms);
    static void delay_us(uint32_t us);
};

} // namespace tft
