# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
cmake_minimum_required(VERSION 3.13)

# Board: Waveshare RP2350B-Plus-W (header in ./boards)
set(PICO_BOARD waveshare_rp2350b_plus_w CACHE STRING "Board type")
set(PICO_BOARD_HEADER_DIRS ${CMAKE_CURRENT_LIST_DIR}/boards)
set(PICO_PLATFORM rp2350-arm-s CACHE STRING "Platform")

include(pico_sdk_import.cmake)
project(wheelwriter_interface C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

# Option-ROM image to serve in the 0x80000 window.
#   (empty)  the dump module, module8088/dump.bin (default)
#   rpc      the remote-call module, module8088/rpc.bin
#   none     nothing: the window reads 0xFF
#   a path   any image, e.g. -DWW_ROM_IMAGE=/path/to/printer_option.bin
# (IBM's ROM is copyrighted: keep it out of the repository.)
set(WW_ROM_IMAGE "" CACHE STRING "Option ROM image to serve")
if(WW_ROM_IMAGE STREQUAL "")
    set(ROM_FILE ${CMAKE_CURRENT_LIST_DIR}/../module8088/dump.bin)
elseif(WW_ROM_IMAGE STREQUAL "rpc")
    set(ROM_FILE ${CMAKE_CURRENT_LIST_DIR}/../module8088/rpc.bin)
elseif(WW_ROM_IMAGE STREQUAL "none")
    set(ROM_FILE "")
else()
    set(ROM_FILE ${WW_ROM_IMAGE})
endif()

set(GEN_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
set(BIN2C ${CMAKE_CURRENT_LIST_DIR}/tools/bin2c.py)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

# Generate rom_image.c/.h once at configure time, so the header exists before
# the first build (and for the editor's IntelliSense)...
execute_process(
    COMMAND ${Python3_EXECUTABLE} ${BIN2C} ${GEN_DIR} ${ROM_FILE}
    RESULT_VARIABLE BIN2C_RESULT)
if(NOT BIN2C_RESULT EQUAL 0)
    message(FATAL_ERROR "bin2c.py failed for '${ROM_FILE}'")
endif()

# ...and again at build time whenever the image or the script changes.
set(ROM_DEPENDS ${BIN2C})
if(ROM_FILE)
    list(APPEND ROM_DEPENDS ${ROM_FILE})
endif()
add_custom_command(
    OUTPUT ${GEN_DIR}/rom_image.c ${GEN_DIR}/rom_image.h
    COMMAND ${Python3_EXECUTABLE} ${BIN2C} ${GEN_DIR} ${ROM_FILE}
    DEPENDS ${ROM_DEPENDS}
    COMMENT "Embedding option ROM image: ${ROM_FILE}")

add_executable(wheelwriter_interface
    src/main.c
    src/ww_bus.c
    src/ww_dump.c
    src/ww_module.c
    src/ww_lpt.c
    src/ww_rpc.c
    src/ww_usbkbd.c
    src/ww_usb_descriptors.c
    ${GEN_DIR}/rom_image.c
    ${GEN_DIR}/rom_image.h)

pico_generate_pio_header(wheelwriter_interface ${CMAKE_CURRENT_LIST_DIR}/src/ww_bus.pio)
target_include_directories(wheelwriter_interface PRIVATE src ${GEN_DIR})

# Listen-only: never drive the bus. DIR stays high and the drive and
# transceiver state machines are not started; write capture still runs.
# GPIO that drives the JP1-8 interrupt MOSFET (Rev B bodge), or -1 for none.
set(WW_IRQ_PIN "-1" CACHE STRING "GPIO for the JP1-8 interrupt MOSFET, -1 = none")
target_compile_definitions(wheelwriter_interface PRIVATE WW_IRQ_PIN=${WW_IRQ_PIN})

option(WW_LISTEN_ONLY "Never drive AD0-7 (bring-up)" OFF)
if(WW_LISTEN_ONLY)
    target_compile_definitions(wheelwriter_interface PRIVATE WW_LISTEN_ONLY=1)
endif()

target_link_libraries(wheelwriter_interface
    pico_stdlib
    tinyusb_device
    hardware_pio
    hardware_dma
    hardware_watchdog
    pico_multicore)

# Console on USB CDC; UART pins are bus pins on this board.
# USB is a composite device: the CDC console plus a HID keyboard (usbkbd), so
# the firmware supplies TinyUSB's configuration and descriptors (src/
# tusb_config.h, src/ww_usb_descriptors.c). The SDK still runs TinyUSB in the
# background and keeps picotool reset working, as it does for plain stdio.
pico_enable_stdio_usb(wheelwriter_interface 1)
target_compile_definitions(wheelwriter_interface PRIVATE
    PICO_STDIO_USB_ENABLE_TINYUSB_INIT=1
    PICO_STDIO_USB_ENABLE_IRQ_BACKGROUND_TASK=1
    PICO_STDIO_USB_ENABLE_RESET_VIA_BAUD_RATE=1
    PICO_STDIO_USB_ENABLE_RESET_VIA_VENDOR_INTERFACE=1
    PICO_STDIO_USB_RESET_INTERFACE_SUPPORT_MS_OS_20_DESCRIPTOR=1
    PICO_USB_RESET_MS_OS_20_DESCRIPTOR_ITF=2)
pico_enable_stdio_uart(wheelwriter_interface 0)

pico_add_extra_outputs(wheelwriter_interface)
