cmake_minimum_required(VERSION 3.13)

if(NOT DEFINED PICO_BOARD)
    set(PICO_BOARD waveshare_rp2350_epaper_154)
endif()
if(NOT DEFINED PICO_PLATFORM)
    set(PICO_PLATFORM rp2350)
endif()
set(PICO_BOARD_HEADER_DIRS ${CMAKE_CURRENT_LIST_DIR}/board)
include(${CMAKE_CURRENT_LIST_DIR}/pico_sdk_import.cmake)

project(epaper_hub_rp2350 C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

# Firmware version comes from the shared ledger (tools/firmware.py) so this
# model stays on the same version sequence as the other clients.
set(LEDGER "${CMAKE_CURRENT_SOURCE_DIR}/../../firmware-versions.json")
set(ALLOCATOR "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/firmware.py")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${LEDGER}" "${ALLOCATOR}")
set(EPHUB_FW_VERSION "")
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    execute_process(COMMAND "${Python3_EXECUTABLE}" "${ALLOCATOR}" current waveshare-rp2350
        OUTPUT_VARIABLE EPHUB_FW_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE PY_RC ERROR_QUIET)
    if(NOT PY_RC EQUAL 0)
        set(EPHUB_FW_VERSION "")
    endif()
endif()
if(NOT EPHUB_FW_VERSION)
    find_program(PY_LAUNCHER NAMES py python3 python)
    if(PY_LAUNCHER)
        if(PY_LAUNCHER MATCHES "py(\\.exe)?$")
            set(PY_ARGS -3)
        else()
            set(PY_ARGS "")
        endif()
        execute_process(COMMAND "${PY_LAUNCHER}" ${PY_ARGS} "${ALLOCATOR}" current waveshare-rp2350
            OUTPUT_VARIABLE EPHUB_FW_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE
            RESULT_VARIABLE PY_RC ERROR_QUIET)
        if(NOT PY_RC EQUAL 0)
            set(EPHUB_FW_VERSION "")
        endif()
    endif()
endif()
if(NOT EPHUB_FW_VERSION)
    message(FATAL_ERROR "Cannot read firmware allocation for waveshare-rp2350 (tools/firmware.py)")
endif()
message(STATUS "ePaper Hub RP2350 firmware version: ${EPHUB_FW_VERSION}")

pico_sdk_init()

add_executable(epaper_hub_rp2350
    src/main.c
    src/ui.c
    src/ui_font_data.c
    src/bsp_epd.c
    src/i2c_bus.c
    src/rtc.c
    src/shtc3.c
    src/battery.c
    src/logbook.c
    src/settings.c
    src/alarm.c
    src/lunar.c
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

option(EPHUB_DEBUG_CONSOLE "Enable low-level debug serial commands (fbstat/aon/alarmtest)" OFF)

target_include_directories(epaper_hub_rp2350 PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src
    ${CMAKE_CURRENT_LIST_DIR}/third_party/fatfs
    ${CMAKE_CURRENT_BINARY_DIR}
)

target_compile_definitions(epaper_hub_rp2350 PRIVATE
    EPHUB_FW_VERSION="${EPHUB_FW_VERSION}"
)
if(EPHUB_DEBUG_CONSOLE)
    target_compile_definitions(epaper_hub_rp2350 PRIVATE EPHUB_DEBUG_CONSOLE=1)
endif()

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
