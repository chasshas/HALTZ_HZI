# PC tests for the HZI+ keyboard's portable key logic (kbd_keys.c). No Pico SDK.
#   cmake -S firmware/kbd-pico/test -B build-kbd-test
#   cmake --build build-kbd-test
#   ./build-kbd-test/kbd_keys_tests
cmake_minimum_required(VERSION 3.13)
project(haltz_kbd_tests C)

add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../../../shared/haltz_proto haltz_proto)

add_executable(kbd_keys_tests test_keys.c ../src/kbd_keys.c)
target_include_directories(kbd_keys_tests PRIVATE ../src)
target_link_libraries(kbd_keys_tests haltz_proto)
set_target_properties(kbd_keys_tests PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_compile_options(kbd_keys_tests PRIVATE -Wall -Wextra)
