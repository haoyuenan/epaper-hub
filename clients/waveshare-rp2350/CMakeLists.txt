cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD waveshare_rp2350_epaper_154)
set(PICO_PLATFORM rp2350)
set(PICO_BOARD_HEADER_DIRS ${CMAKE_CURRENT_LIST_DIR}/board)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)

project(epaper_hub_rp2350 C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

add_executable(epaper_hub_rp2350
    src/main.c
    src/ui.c
    src/ui_font_data.c
    src/bsp_epd.c
    src/rtc.c
    src/shtc3.c
    src/battery.c
    src/logbook.c
    src/file_sync.c
    src/audio.c
    src/es8311.c
    src/audio_pio.pio
    src/sd_spi.c
    src/diskio.c
    src/media.c
    src/info_modes.c
    third_party/fatfs/ff.c
    third_party/fatfs/ffunicode.c
)

pico_generate_pio_header(epaper_hub_rp2350 ${CMAKE_CURRENT_LIST_DIR}/src/audio_pio.pio)

target_include_directories(epaper_hub_rp2350 PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src
    ${CMAKE_CURRENT_LIST_DIR}/third_party/fatfs
    ${CMAKE_CURRENT_BINARY_DIR}
)

target_link_libraries(epaper_hub_rp2350
    pico_stdlib
    pico_aon_timer
    hardware_powman
    hardware_spi
    hardware_i2c
    hardware_gpio
    hardware_pio
    hardware_adc
    hardware_irq
    hardware_watchdog
)

pico_enable_stdio_usb(epaper_hub_rp2350 1)
pico_enable_stdio_uart(epaper_hub_rp2350 0)
pico_add_extra_outputs(epaper_hub_rp2350)
