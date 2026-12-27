#include "drivers/tft_hal.h"
#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "hardware/dma.h"
#include "hardware/pwm.h"
#include "hardware/clocks.h"

namespace tft {

void Hal::init_spi(spi_inst_t* spi, uint32_t baudrate, int pin_sck, int pin_mosi, int pin_miso) {
    spi_init(spi, baudrate);
    gpio_set_function(pin_sck, GPIO_FUNC_SPI);
    gpio_set_function(pin_mosi, GPIO_FUNC_SPI);
    if (pin_miso >= 0) {
        gpio_set_function(pin_miso, GPIO_FUNC_SPI);
    }
    spi_set_format(spi, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
}

uint32_t Hal::set_baudrate(spi_inst_t* spi, uint32_t baudrate) {
    return spi_set_baudrate(spi, baudrate);
}

void Hal::set_spi_16bit(spi_inst_t* spi) {
    spi_set_format(spi, 16, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
}

void Hal::set_spi_8bit(spi_inst_t* spi) {
    spi_set_format(spi, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
}

void Hal::write8(spi_inst_t* spi, const uint8_t* data, size_t length) {
    if (data && length > 0) {
        spi_write_blocking(spi, data, length);
    }
}

void Hal::write8_repeated(spi_inst_t* spi, uint8_t value, size_t count) {
    while (count--) {
        spi_write_blocking(spi, &value, 1);
    }
}

void Hal::write16(spi_inst_t* spi, const uint16_t* data, size_t count) {
    if (data && count > 0) {
        spi_write16_blocking(spi, data, count);
    }
}

void Hal::write16_repeated(spi_inst_t* spi, uint16_t value, size_t count) {
    while (count--) {
        spi_write16_blocking(spi, &value, 1);
    }
}

void Hal::dma_init(int& dma_channel) {
    if (dma_channel < 0) {
        dma_channel = dma_claim_unused_channel(false);
    }
}

void Hal::dma_start_16(int dma_channel, spi_inst_t* spi, const uint16_t* data, size_t count) {
    if (dma_channel < 0 || !data || count == 0) return;

    dma_channel_config c = dma_channel_get_default_config(dma_channel);
    channel_config_set_transfer_data_size(&c, DMA_SIZE_16);
    channel_config_set_dreq(&c, spi_get_dreq(spi, true));
    channel_config_set_read_increment(&c, true);
    channel_config_set_write_increment(&c, false);

    dma_channel_configure(
        dma_channel,
        &c,
        &spi_get_hw(spi)->dr,
        data,
        count,
        true
    );
}

bool Hal::dma_busy(int dma_channel) {
    if (dma_channel < 0) return false;
    return dma_channel_is_busy(dma_channel);
}

void Hal::dma_wait(int dma_channel) {
    if (dma_channel >= 0) {
        dma_channel_wait_for_finish_blocking(dma_channel);
    }
}

void Hal::spi_drain(spi_inst_t* spi) {
    while (spi_is_busy(spi)) {
        tight_loop_contents();
    }
}

void Hal::gpio_init_out(int pin, bool initial_level) {
    if (pin >= 0) {
        gpio_init(pin);
        gpio_set_dir(pin, GPIO_OUT);
        gpio_put(pin, initial_level);
    }
}

void Hal::gpio_init_in(int pin, bool pull_up, bool pull_down) {
    if (pin >= 0) {
        gpio_init(pin);
        gpio_set_dir(pin, GPIO_IN);
        if (pull_up) gpio_pull_up(pin);
        else if (pull_down) gpio_pull_down(pin);
        else gpio_disable_pulls(pin);
    }
}

void Hal::gpio_set(int pin, bool level) {
    if (pin >= 0) {
        gpio_put(pin, level);
    }
}

bool Hal::gpio_get(int pin) {
    if (pin >= 0) {
        return gpio_get(pin);
    }
    return false;
}

namespace {

constexpr uint16_t PWM_PERIOD_COUNTS   = 10000; // Counter runs 0..9999 (10,000 ticks/cycle)
constexpr uint16_t PWM_WRAP            = PWM_PERIOD_COUNTS - 1;
// TLV62569DBV buck EN dimming compensation at 100 Hz (10 ms period, 1 tick = 1 us):
// Internal soft-start (~800 us typ) consumes the first ~1 ms of each EN=HIGH pulse
// before Vout reaches the ~3.1 V TFT LED forward voltage.
constexpr uint32_t PWM_DEADTIME_COUNTS = 1000;

} // namespace

void Hal::pwm_init(int pin, uint32_t freq_hz) {
    if (pin < 0 || freq_hz == 0) return;
    gpio_set_function(pin, GPIO_FUNC_PWM);
    uint slice_num = pwm_gpio_to_slice_num(pin);

    uint32_t clock_freq = clock_get_hz(clk_sys);
    float div = static_cast<float>(clock_freq) /
                static_cast<float>(freq_hz * static_cast<uint32_t>(PWM_PERIOD_COUNTS));
    if (div < 1.0f) div = 1.0f;
    if (div > 255.0f) div = 255.0f;

    pwm_set_clkdiv(slice_num, div);
    pwm_set_wrap(slice_num, PWM_WRAP);
    pwm_set_gpio_level(pin, 0);
    pwm_set_enabled(slice_num, true);
}

void Hal::pwm_set_duty(int pin, uint8_t percent) {
    if (pin < 0) return;
    uint16_t level = 0;
    if (percent >= 100) {
        // level = wrap + 1 (10000 > 9999) holds RP2040 PWM output continuously HIGH (glitch-free DC)
        level = PWM_PERIOD_COUNTS;
    } else if (percent > 0) {
        // Offset active duty above the ~1 ms TLV62569DBV soft-start dead time
        level = static_cast<uint16_t>(
            PWM_DEADTIME_COUNTS +
            ((PWM_PERIOD_COUNTS - PWM_DEADTIME_COUNTS) * static_cast<uint32_t>(percent)) / 100U);
    }
    pwm_set_gpio_level(pin, level);
}

void Hal::delay_ms(uint32_t ms) {
    sleep_ms(ms);
}

void Hal::delay_us(uint32_t us) {
    sleep_us(us);
}

} // namespace tft
