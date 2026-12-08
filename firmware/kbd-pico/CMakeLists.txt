cmake_minimum_required(VERSION 3.13)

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
set(PICO_BOARD pico2_w CACHE STRING "Board type")
include(pico_sdk_import.cmake)
project(haltz_kbd C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
pico_sdk_init()

add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../../shared/haltz_proto haltz_proto)

# The HZI+ matrix keyboard on Pico 2 W #2 (docs/hziplus-v1.md section 4, wiring in
# docs/wiring-plus-v1.md): scans 3 key pads and 6 loose keys, talks to the I/O board on UART0.
add_executable(haltz_kbd
    src/main.c
    src/kbd_keys.c)
target_compile_options(haltz_kbd PRIVATE -Wall -Wextra)
target_link_libraries(haltz_kbd
    pico_stdlib hardware_uart hardware_adc
    haltz_proto)
target_include_directories(haltz_kbd PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/haltz_generated")
# Console on the board's USB port only: UART0 (GP0/GP1) is the keyboard link.
pico_enable_stdio_uart(haltz_kbd 0)
pico_enable_stdio_usb(haltz_kbd 1)
pico_add_extra_outputs(haltz_kbd)

include(${CMAKE_CURRENT_LIST_DIR}/../../shared/haltz_proto/cmake/haltz_git_hash.cmake)
haltz_git_hash_header(haltz_kbd)  # build/haltz_generated/haltz_git_hash.h
