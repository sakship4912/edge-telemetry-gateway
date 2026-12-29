cmake_minimum_required(VERSION 3.16)
project(edge_telemetry_gateway LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(SANITIZE "" CACHE STRING "Sanitizers to enable, e.g. address,undefined or thread")
if(SANITIZE)
  add_compile_options(-fsanitize=${SANITIZE} -fno-sanitize-recover=all -g)
  add_link_options(-fsanitize=${SANITIZE})
endif()

find_package(Threads REQUIRED)

add_library(etg src/frame.cpp src/parser.cpp src/device_stats.cpp src/gateway.cpp)
target_include_directories(etg PUBLIC include)
target_compile_options(etg PRIVATE -Wall -Wextra -Wpedantic -Werror)
target_link_libraries(etg PUBLIC Threads::Threads)

add_executable(gateway src/main.cpp)
target_link_libraries(gateway PRIVATE etg)

add_executable(sensor_sim device/sensor_sim.c)
set_target_properties(sensor_sim PROPERTIES C_STANDARD 11)
target_compile_options(sensor_sim PRIVATE -Wall -Wextra -Wpedantic -Werror)

# The firmware's hardware-independent code, built for Linux so it can be tested.
add_library(fw_core firmware/telemetry.c)
set_target_properties(fw_core PROPERTIES C_STANDARD 11)
target_include_directories(fw_core PUBLIC firmware)
target_compile_options(fw_core PRIVATE -Wall -Wextra -Wpedantic -Werror)

include(FetchContent)
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()
FetchContent_Declare(googletest
  URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

enable_testing()
include(GoogleTest)
add_executable(etg_tests tests/test_etg.cpp tests/test_firmware.cpp)
target_link_libraries(etg_tests PRIVATE etg fw_core GTest::gtest_main)
gtest_discover_tests(etg_tests)
