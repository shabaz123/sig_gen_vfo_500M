cmake_minimum_required(VERSION 3.13)

include(pico_sdk_import.cmake)

project(vfo_project C CXX ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

add_executable(vfo_firmware
    src/main.cpp

    # HAL & Hardware Drivers
    src/hal/hw_probe.cpp
    src/hal/input_driver.cpp
    src/drivers/tca9554.cpp
    src/drivers/tft_hal_rp2040.cpp
    src/drivers/st7789p3.cpp
    src/drivers/si5351.cpp
    reference/cmt2300a_spectrum_test/src/radio/cmt2300a.c
    reference/cmt2300a_spectrum_test/src/radio/cmt2300a_hal.c

    # RF Synthesis & Spectrum Sweep
    src/rf/synth_manager.cpp
    src/rf/sweep_engine.cpp

    # Flash NVRAM & Shared Domain Models
    src/storage/nvram.cpp
    src/model/tuning_model.cpp
    src/model/if_profile_model.cpp
    src/model/memory_model.cpp
    src/model/config_engine.cpp

    # Graphics, 2bpp Anti-Aliased Fonts, Color Themes & UI Screens
    src/graphics/graphics.cpp
    src/graphics/aa_font.cpp
    mockup/aa_fonts/barlow_condensed_semibold_10.c
    mockup/aa_fonts/barlow_semicondensed_medium_15.c
    mockup/aa_fonts/dejavu_sans_12.c
    mockup/aa_fonts/dejavu_sans_bold_12.c
    mockup/aa_fonts/inconsolata_70_bold_22.c
    mockup/aa_fonts/inconsolata_bold_22.c
    mockup/aa_fonts/smallwide_10.c
    src/ui/color_schemes.cpp
    src/ui/ui_widgets.cpp
    src/ui/app_controller.cpp
    src/ui/screens/text_entry.cpp
    src/ui/screens/vfo_mem_view.cpp
    src/ui/screens/menu_and_splash.cpp
    src/ui/screens/mem_edit_and_multi.cpp
    src/ui/screens/browser_and_groups.cpp
    src/ui/screens/if_color_config_spec.cpp

    # Synchronized USB Serial TUI
    src/tui/tui_renderer.cpp
    src/tui/tui_input.cpp
    src/tui/tui_views.cpp
)

target_compile_definitions(vfo_firmware PRIVATE
    PICO_BUILD=1
)

target_compile_options(vfo_firmware PRIVATE
    -Wall
    -Wextra
    -Wno-unused-parameter
)

target_include_directories(vfo_firmware PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src
    ${CMAKE_CURRENT_LIST_DIR}/src/graphics/fonts
    ${CMAKE_CURRENT_LIST_DIR}/mockup/aa_fonts
    ${CMAKE_CURRENT_LIST_DIR}/reference
    ${CMAKE_CURRENT_LIST_DIR}/reference/cmt2300a_spectrum_test/src/radio
)

target_link_libraries(vfo_firmware PRIVATE
    pico_stdlib
    hardware_spi
    hardware_i2c
    hardware_dma
    hardware_pwm
    hardware_gpio
    hardware_flash
    hardware_sync
)

pico_enable_stdio_usb(vfo_firmware 1)
pico_enable_stdio_uart(vfo_firmware 0)

pico_add_extra_outputs(vfo_firmware)
