#include "hal/hw_probe.h"
#include "hal/board_pins.h"
#include "drivers/tca9554.h"
#include "drivers/si5351.h"

#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "hardware/i2c.h"

extern "C" {
#include "cmt2300a.h"
#include "cmt2300a_hal.h"
}

namespace vfo {

HardwareCapabilities probe_hardware() {
    HardwareCapabilities caps{};
    caps.has_backlight_pwm = true;

    // Brief 10 ms startup delay to allow external rail voltages to settle
    sleep_ms(10);

    // 1. Check I2C bus idle level before enabling the I2C peripheral.
    // On a bare Pico with no external I2C pull-ups, weak pull-downs (RP2040 reset default)
    // keep GPIO26/27 low. Checking GPIO state first avoids any bus hang.
    gpio_init(PIN_I2C_SDA);
    gpio_set_dir(PIN_I2C_SDA, GPIO_IN);
    gpio_disable_pulls(PIN_I2C_SDA);

    gpio_init(PIN_I2C_SCL);
    gpio_set_dir(PIN_I2C_SCL, GPIO_IN);
    gpio_disable_pulls(PIN_I2C_SCL);

    sleep_us(50);
    bool sda_high = gpio_get(PIN_I2C_SDA);
    bool scl_high = gpio_get(PIN_I2C_SCL);
    caps.i2c_lines_high = (sda_high && scl_high);

    if (caps.i2c_lines_high) {
        i2c_init(i2c1, I2C_BAUD_HZ);
        gpio_set_function(PIN_I2C_SDA, GPIO_FUNC_I2C);
        gpio_set_function(PIN_I2C_SCL, GPIO_FUNC_I2C);
        // Keep internal pull-ups enabled as gentle backup alongside external pull-ups
        gpio_pull_up(PIN_I2C_SDA);
        gpio_pull_up(PIN_I2C_SCL);

        gpio_init(PIN_TCA_INT);
        gpio_set_dir(PIN_TCA_INT, GPIO_IN);
        gpio_pull_up(PIN_TCA_INT);

        caps.has_tca9554 = Tca9554::probe_and_init(i2c1, I2C_ADDR_TCA9554);
        caps.has_si5351  = Si5351Driver::probe(i2c1, I2C_ADDR_SI5351);
    }

    // 2. Check CMT2300A over 3-wire SPI (fast register write/readback test).
    // First configure GPIOs and perform non-blocking existence check before full 20 ms reset;
    // if not immediately responding, issue soft reset and check once more.
    CMT2300A_InitGpio();
    gpio_init(PIN_CMT_IO3);
    gpio_set_dir(PIN_CMT_IO3, GPIO_OUT);
    gpio_put(PIN_CMT_IO3, 0);

    if (CMT2300A_IsExist()) {
        caps.has_cmt2300a = true;
    } else {
        CMT2300A_SoftReset();
        sleep_ms(5);
        CMT2300A_GoStby();
        caps.has_cmt2300a = (CMT2300A_IsExist() != 0);
    }

    caps.demo_mode = (!caps.has_si5351 && !caps.has_cmt2300a);
    return caps;
}

} // namespace vfo
