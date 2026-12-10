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
project(haltz_gpu C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
pico_sdk_init()

add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../../shared/haltz_proto haltz_proto)

# Pins (src/board_pins.h): 2 = HDMI-ready wiring of docs/gpu-hdmi-3d-v1.md section 2,
# 1 = the original wiring-v1 pins. Use 1 until the wires are moved.
set(HALTZ_GPU_WIRING 2 CACHE STRING "GPU board wiring: 2 (HDMI-ready) or 1 (original)")
set_property(CACHE HALTZ_GPU_WIRING PROPERTY STRINGS 1 2)
# System clock (src/clock_setup.h): 252 MHz for HDMI (640 x 480 needs 252 Mbit/s per lane),
# or the RP2350's standard 150 MHz.
set(HALTZ_GPU_SYS_MHZ 252 CACHE STRING "GPU system clock in MHz: 252 or 150")
set_property(CACHE HALTZ_GPU_SYS_MHZ PROPERTY STRINGS 150 252)
if(HALTZ_GPU_SYS_MHZ EQUAL 252)
    # SDK runtime init: PLL 12 MHz x 126 = 1512 MHz / 6 / 1; core voltage at least 1.15 V.
    set(HALTZ_GPU_CLOCK_DEFS
        SYS_CLK_HZ=252000000
        PLL_SYS_VCO_FREQ_HZ=1512000000
        PLL_SYS_POSTDIV1=6
        PLL_SYS_POSTDIV2=1
        SYS_CLK_VREG_VOLTAGE_AUTO_ADJUST=1
        SYS_CLK_VREG_VOLTAGE_MIN=VREG_VOLTAGE_1_15)
elseif(HALTZ_GPU_SYS_MHZ EQUAL 150)
    set(HALTZ_GPU_CLOCK_DEFS SYS_CLK_HZ=150000000)
else()
    message(FATAL_ERROR "HALTZ_GPU_SYS_MHZ must be 150 or 252")
endif()
if(NOT (HALTZ_GPU_WIRING EQUAL 1 OR HALTZ_GPU_WIRING EQUAL 2))
    message(FATAL_ERROR "HALTZ_GPU_WIRING must be 1 or 2")
endif()
# HDMI output (docs/gpu-hdmi-3d-v1.md): needs wiring 2 and 252 MHz. With it the picture is on
# HDMI and the TFT mirrors it; without it the TFT alone, as before.
if(HALTZ_GPU_WIRING EQUAL 2 AND HALTZ_GPU_SYS_MHZ EQUAL 252)
    option(HALTZ_GPU_HDMI "GPU firmware drives HDMI (TFT as mirror)" ON)
else()
    set(HALTZ_GPU_HDMI OFF)
endif()
if(HALTZ_GPU_HDMI)
    set(HALTZ_GPU_HDMI_SRCS src/hdmi.c src/screen_hdmi.c)
    set(HALTZ_GPU_HDMI_DEF 1)
else()
    set(HALTZ_GPU_HDMI_SRCS)
    set(HALTZ_GPU_HDMI_DEF 0)
endif()
# HZI+, the exhibition build (docs/hziplus-v1.md): the GPU knob on GP28 caps the frame rate.
option(HALTZ_PLUS "HZI+ exhibition build (GPU speed knob)" OFF)
if(HALTZ_PLUS)
    set(HALTZ_PLUS_DEF 1)
else()
    set(HALTZ_PLUS_DEF 0)
endif()
message(STATUS "HALTZ GPU: wiring ${HALTZ_GPU_WIRING}, ${HALTZ_GPU_SYS_MHZ} MHz, HDMI ${HALTZ_GPU_HDMI}, HZI+ ${HALTZ_PLUS}")

# The GPU firmware (docs/gpu-protocol-v1.md). gpu_state/gpu_render/gpu_scenes are portable
# C with PC tests in test/ (they build without the Pico SDK).
add_executable(haltz_gpu
    src/main.c
    src/clock_setup.c
    src/link.c
    src/tft.c
    src/gpu_state.c
    src/gpu_render.c
    src/gpu_3d.c
    src/gpu_scenes.c
    src/gpu_scene3d.c
    src/gpu_speed.c
    src/gpu_leds.c
    ${HALTZ_GPU_HDMI_SRCS})
target_compile_options(haltz_gpu PRIVATE -Wall -Wextra)
target_compile_definitions(haltz_gpu PRIVATE
    ${HALTZ_GPU_CLOCK_DEFS}
    HALTZ_GPU_WIRING=${HALTZ_GPU_WIRING}
    HALTZ_GPU_HDMI=${HALTZ_GPU_HDMI_DEF}
    HALTZ_PLUS=${HALTZ_PLUS_DEF}
    PICO_STACK_SIZE=0x1000                 # core 0: 4 KB
    GPU_RENDER_IN_RAM=1                    # gpu_render.c runs from RAM, not the flash cache
    PICO_STDIO_USB_STDOUT_TIMEOUT_US=2000) # a stalled terminal must not stall the link
target_link_libraries(haltz_gpu
    pico_stdlib pico_multicore
    hardware_spi hardware_dma hardware_irq hardware_sync hardware_pwm hardware_vreg hardware_adc
    haltz_proto)
# Console on both: the board's own USB port (no extra wires; also lets picotool reboot it
# into BOOTSEL for flashing) and UART0 on GP0/GP1 (for a debug probe, if one is wired).
pico_enable_stdio_uart(haltz_gpu 1)
pico_enable_stdio_usb(haltz_gpu 1)
pico_add_extra_outputs(haltz_gpu)

# First 8 hex chars of the git commit, or "00000000" without git.
include(${CMAKE_CURRENT_LIST_DIR}/../../shared/haltz_proto/cmake/haltz_git_hash.cmake)
haltz_git_hash_header(haltz_gpu)  # build/haltz_generated/haltz_git_hash.h

# Wiring test firmware (src/wiring_test.c): flash build/haltz_gpu_wiring.uf2 to check the
# TFT (stage 2), the link to the S3 (stage 3) and the probe UART (stage 6).
add_executable(haltz_gpu_wiring src/wiring_test.c)
target_compile_options(haltz_gpu_wiring PRIVATE -Wall -Wextra)
target_compile_definitions(haltz_gpu_wiring PRIVATE HALTZ_GPU_WIRING=${HALTZ_GPU_WIRING}) # 150 MHz
target_link_libraries(haltz_gpu_wiring
    pico_stdlib pico_multicore hardware_spi hardware_pwm
    haltz_proto)
target_include_directories(haltz_gpu_wiring PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/haltz_generated")
pico_enable_stdio_uart(haltz_gpu_wiring 1)
pico_enable_stdio_usb(haltz_gpu_wiring 0)
pico_add_extra_outputs(haltz_gpu_wiring)

# HZI+ all-in-one wiring test, GPU side (src/plus_test.c, docs/wiring-plus-test-ko.md): the test
# agent for the S3's env cpu_plustest. Flash build/haltz_gpu_plustest.uf2. Uses the real TFT
# driver and, with the HDMI-ready wiring at 252 MHz, the real HDMI scanout.
set(HALTZ_PLUSTEST_SRCS src/plus_test.c src/tft.c)
if(HALTZ_GPU_HDMI)
    list(APPEND HALTZ_PLUSTEST_SRCS src/hdmi.c src/clock_setup.c)
endif()
add_executable(haltz_gpu_plustest ${HALTZ_PLUSTEST_SRCS})
target_compile_options(haltz_gpu_plustest PRIVATE -Wall -Wextra)
target_compile_definitions(haltz_gpu_plustest PRIVATE
    ${HALTZ_GPU_CLOCK_DEFS}
    HALTZ_GPU_WIRING=${HALTZ_GPU_WIRING}
    HALTZ_PLUSTEST_HDMI=${HALTZ_GPU_HDMI_DEF}
    PICO_STDIO_USB_STDOUT_TIMEOUT_US=2000) # a stalled terminal must not stall the link
target_link_libraries(haltz_gpu_plustest
    pico_stdlib pico_multicore
    hardware_spi hardware_dma hardware_irq hardware_sync hardware_pwm hardware_vreg hardware_adc
    haltz_proto)
target_include_directories(haltz_gpu_plustest PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/haltz_generated")
pico_enable_stdio_uart(haltz_gpu_plustest 1)
pico_enable_stdio_usb(haltz_gpu_plustest 1)
pico_add_extra_outputs(haltz_gpu_plustest)

# HDMI test firmware (src/hdmi_test.c, docs/gpu-hdmi-3d-v1.md section 9 step 2): test pictures
# on the HDMI cable through the real scanout (src/hdmi.c). Flash build/haltz_gpu_hdmi_test.uf2.
# Needs the HDMI-ready wiring and the 252 MHz clock.
if(HALTZ_GPU_WIRING EQUAL 2 AND HALTZ_GPU_SYS_MHZ EQUAL 252)
    add_executable(haltz_gpu_hdmi_test src/hdmi_test.c src/hdmi.c src/clock_setup.c)
    target_compile_options(haltz_gpu_hdmi_test PRIVATE -Wall -Wextra)
    target_compile_definitions(haltz_gpu_hdmi_test PRIVATE
        ${HALTZ_GPU_CLOCK_DEFS}
        HALTZ_GPU_WIRING=${HALTZ_GPU_WIRING}
        PICO_STDIO_USB_STDOUT_TIMEOUT_US=2000)
    target_link_libraries(haltz_gpu_hdmi_test
        pico_stdlib hardware_dma hardware_irq hardware_sync hardware_vreg
        haltz_proto)
    pico_enable_stdio_uart(haltz_gpu_hdmi_test 1)
    pico_enable_stdio_usb(haltz_gpu_hdmi_test 1)
    pico_add_extra_outputs(haltz_gpu_hdmi_test)
endif()
