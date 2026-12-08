# PC tests for the GPU's portable core (picture state, renderer, scenes). No Pico SDK.
#   cmake -S firmware/gpu-pico/test -B build-gpu-test
#   cmake --build build-gpu-test
#   ./build-gpu-test/gpu_render_tests [png_dir]
#   ./build-gpu-test/gpu_state3d_tests
#   ./build-gpu-test/gpu_3d_tests [png_dir]
#   ./build-gpu-test/gpu_speed_tests
# With png_dir they also write pictures (boot.png, demo frames, 3D scenes) to look at.
cmake_minimum_required(VERSION 3.13)
project(haltz_gpu_tests C)

add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../../../shared/haltz_proto haltz_proto)

add_executable(gpu_render_tests
    test_render.c
    render_reference.c
    ../src/gpu_state.c
    ../src/gpu_render.c
    ../src/gpu_3d.c
    ../src/gpu_scenes.c)

# 3D messages applied to the picture state (gpu_state.c): every test_state3d*.c file.
file(GLOB STATE3D_TEST_SRCS CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/test_state3d*.c)
add_executable(gpu_state3d_tests
    ${STATE3D_TEST_SRCS}
    ../src/gpu_state.c
    ../src/gpu_3d.c)

# 3D renderer (gpu_3d.c): every test_3d*.c file.
file(GLOB R3D_TEST_SRCS CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/test_3d*.c)
add_executable(gpu_3d_tests
    ${R3D_TEST_SRCS}
    ../src/gpu_state.c
    ../src/gpu_render.c
    ../src/gpu_3d.c
    ../src/gpu_scenes.c)

# The GPU knob (HZI+): gpu_speed.c.
add_executable(gpu_speed_tests
    test_speed.c
    ../src/gpu_speed.c)

foreach(t gpu_render_tests gpu_state3d_tests gpu_3d_tests gpu_speed_tests)
  target_include_directories(${t} PRIVATE ../src)
  target_link_libraries(${t} haltz_proto m)
  set_target_properties(${t} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
  target_compile_options(${t} PRIVATE -Wall -Wextra)
endforeach()
