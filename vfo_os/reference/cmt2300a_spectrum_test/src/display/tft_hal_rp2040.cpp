#include "tft_hal.h"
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
    // ST7789 SPI mode 0: CPOL=0, CPHA=0, 8-bit default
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
        &spi_get_hw(spi)->dr, // write address
        data,                  // read address
        count,                 // transfer count in halfwords
        true                   // start immediately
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

void Hal::pwm_init(int pin, uint32_t freq_hz) {
    if (pin < 0) return;
    gpio_set_function(pin, GPIO_FUNC_PWM);
    uint slice_num = pwm_gpio_to_slice_num(pin);

    // Calculate clock divider for desired frequency
    uint32_t clock_freq = clock_get_hz(clk_sys);
    uint32_t wrap = 10000;
    float div = (float)clock_freq / (float)(freq_hz * wrap);
    if (div < 1.0f) div = 1.0f;
    if (div > 255.0f) div = 255.0f;

    pwm_set_clkdiv(slice_num, div);
    pwm_set_wrap(slice_num, wrap);
    pwm_set_gpio_level(pin, wrap); // Default 100% duty
    pwm_set_enabled(slice_num, true);
}

void Hal::pwm_set_duty(int pin, uint8_t percent) {
    if (pin < 0) return;
    if (percent > 100) percent = 100;
    uint slice_num = pwm_gpio_to_slice_num(pin);
    uint32_t wrap = 10000;
    uint32_t level = (wrap * percent) / 100;
    pwm_set_gpio_level(pin, level);
}

void Hal::delay_ms(uint32_t ms) {
    sleep_ms(ms);
}

void Hal::delay_us(uint32_t us) {
    sleep_us(us);
}

} // namespace tft
