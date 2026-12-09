# hzsim: the HALTZ computer on the PC (SDL2 window, keyboard, mouse, sound).
#   cmake -S tools/hzsim -B build-sim
#   cmake --build build-sim
#   ./build-sim/hzsim [program.hzp]
# Needs SDL2 (macOS: brew install sdl2; Debian/Ubuntu: apt install libsdl2-dev).
#
# It builds the firmware's own portable code with a small ESP-IDF / FreeRTOS shim (shim/,
# shim.c) and puts a simulated GPU and I/O board (sim_gpu.c, sim_io.c) behind the S3's gpu.h
# and io.h, so vm_task.c and vm_sys.c run unchanged.
cmake_minimum_required(VERSION 3.13)
project(hzsim C)

set(HALTZ_ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(CPU ${HALTZ_ROOT}/firmware/cpu-s3)
set(GPU ${HALTZ_ROOT}/firmware/gpu-pico)
set(IO ${HALTZ_ROOT}/firmware/io-esp32)

add_subdirectory(${HALTZ_ROOT}/shared/haltz_proto haltz_proto)
find_package(SDL2 REQUIRED CONFIG)
find_package(Threads REQUIRED)

add_executable(hzsim
    hzsim.c
    sim_gpu.c
    sim_io.c
    sim_cart.c
    sim_save.c
    sim_panel.c
    sim_bus.c
    shim.c
    # CPU firmware (unchanged)
    ${CPU}/src/vm_task.c
    ${CPU}/src/vm_sys.c
    ${CPU}/src/vm_builtin.c
    ${CPU}/src/gpu_cmds.c
    ${CPU}/src/io_cmds.c
    ${CPU}/src/con_term.c
    ${CPU}/src/io_keys.c
    ${CPU}/src/launcher.c
    ${CPU}/src/vm_pace.c
    ${CPU}/src/status_fmt.c
    ${CPU}/src/status_line.c
    # GPU firmware: picture state and renderer
    ${GPU}/src/gpu_state.c
    ${GPU}/src/gpu_render.c
    ${GPU}/src/gpu_3d.c
    # I/O firmware: sound sequencer and LED patterns
    ${IO}/main/tunes.c
    ${IO}/main/ledfx.c)

# shim/ first: its esp_*.h and freertos/*.h stand in for ESP-IDF's.
target_include_directories(hzsim PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/shim
    ${CMAKE_CURRENT_LIST_DIR}
    ${CPU}/src
    ${CPU}/include
    ${GPU}/src
    ${IO}/main)
target_link_libraries(hzsim PRIVATE haltz_proto SDL2::SDL2 Threads::Threads)
# HZI+ (docs/hziplus-v1.md): the sim has no card slot anyway; saves go to sim_save.c.
target_compile_definitions(hzsim PRIVATE HALTZ_PLUS=1)
if(NOT APPLE AND NOT WIN32)
  target_link_libraries(hzsim PRIVATE m)
endif()
set_target_properties(hzsim PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_compile_options(hzsim PRIVATE -Wall -Wextra)
