cmake_minimum_required(VERSION 3.13)

include(pico_sdk_import.cmake)

project(tft_test_225 C CXX ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

add_executable(tft_test_225
    main.cpp
    drivers/tft_hal_rp2040.cpp
    drivers/st7789p3.cpp
    graphics/graphics.cpp
    graphics/aa_font.cpp
    graphics/fonts/smallwide_10.cpp
    graphics/fonts/dejavu_sans_12.cpp
    graphics/fonts/dejavu_sans_bold_12.cpp
    graphics/fonts/inconsolata_bold_22.cpp
    tuning_model/tuning_model.cpp
    ui/rf_ui.cpp
)

target_include_directories(tft_test_225 PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
)

target_link_libraries(tft_test_225 PRIVATE
    pico_stdlib
    hardware_spi
    hardware_dma
    hardware_pwm
    hardware_gpio
)

pico_enable_stdio_usb(tft_test_225 1)
pico_enable_stdio_uart(tft_test_225 0)

pico_add_extra_outputs(tft_test_225)
