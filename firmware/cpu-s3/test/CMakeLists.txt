# PC tests for the CPU's portable code (shadow replay, console terminal, demo scene).
# No ESP-IDF.
#   cmake -S firmware/cpu-s3/test -B build-cpu-test
#   cmake --build build-cpu-test
#   ./build-cpu-test/cpu_gpu_tests
#   ./build-cpu-test/cpu_con_tests
#   ./build-cpu-test/cpu_demo_tests [png_dir]   (with png_dir: demo frames as PNG files)
#   ./build-cpu-test/cpu_io_tests
#   ./build-cpu-test/cpu_cart_tests    (MIFARE and cartridges against a simulated card)
#   ./build-cpu-test/cpu_pace_tests    (the CPU knob's pacing of the VM, HZI+)
#   ./build-cpu-test/cpu_status_tests  (the text of the status line, HZI+)
cmake_minimum_required(VERSION 3.13)
project(haltz_cpu_tests C)

add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../../../shared/haltz_proto haltz_proto)

add_executable(cpu_gpu_tests
    test_replay.c
    ../src/gpu_replay.c
    ../../gpu-pico/src/gpu_state.c)

add_executable(cpu_con_tests
    test_con_term.c
    ../src/con_term.c
    ../../gpu-pico/src/gpu_state.c)

add_executable(cpu_demo_tests
    test_demo.c
    ../src/demo_scene.c
    ../../gpu-pico/src/gpu_state.c
    ../../gpu-pico/src/gpu_render.c
    ../../gpu-pico/src/gpu_3d.c)

add_executable(cpu_io_tests
    test_io_keys.c
    ../src/io_keys.c)

add_executable(cpu_cart_tests
    test_cart.c
    ../src/mifare.c
    ../src/cart_card.c
    ../src/burn_rx.c)

add_executable(cpu_pace_tests
    test_pace.c
    ../src/vm_pace.c)

add_executable(cpu_status_tests
    test_status.c
    ../src/status_fmt.c)

foreach(t cpu_gpu_tests cpu_con_tests cpu_demo_tests cpu_io_tests cpu_cart_tests cpu_pace_tests
          cpu_status_tests)
  target_include_directories(${t} PRIVATE ../src)
  target_link_libraries(${t} haltz_proto)
  if(NOT APPLE AND NOT WIN32)
    target_link_libraries(${t} m)
  endif()
  set_target_properties(${t} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
  target_compile_options(${t} PRIVATE -Wall -Wextra)
endforeach()
