cmake_minimum_required(VERSION 3.13)

include(pico_sdk_import.cmake)

project(cmt2300a_spectrum C CXX ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

add_executable(cmt2300a_spectrum
    src/main.cpp
    src/radio/cmt2300a_hal.c
    src/radio/cmt2300a.c
    src/radio/sweep_engine.cpp
    src/display/tft_hal_rp2040.cpp
    src/display/st7789p3.cpp
    src/graphics/graphics.cpp
    src/graphics/aa_font.cpp
    src/graphics/fonts/smallwide_10.cpp
    src/ui/spectrum_ui.cpp
    src/menu/serial_menu.cpp
)

target_include_directories(cmt2300a_spectrum PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src
)

target_link_libraries(cmt2300a_spectrum PRIVATE
    pico_stdlib
    hardware_spi
    hardware_dma
    hardware_pwm
    hardware_gpio
)

pico_enable_stdio_usb(cmt2300a_spectrum 1)
pico_enable_stdio_uart(cmt2300a_spectrum 0)

pico_add_extra_outputs(cmt2300a_spectrum)
