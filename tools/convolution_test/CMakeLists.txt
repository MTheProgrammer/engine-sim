# Standalone check of ConvolutionFilter's FFT path against its direct form (correctness and speed).
# From this directory (CXX picks the compiler, e.g. CXX=clang++-18):
#   cmake --preset release && cmake --build --preset release && ctest --preset release
#   cmake --preset asan    && cmake --build --preset asan    && ctest --preset asan     (AddressSanitizer + UBSan)
# -DENGINE_SIM_WERROR=ON makes the strict warnings (../../cmake/Warnings.cmake) errors, as CI does.
cmake_minimum_required(VERSION 3.16)
project(convolution_test CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif ()

set(ENGINE_SIM_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
include(${ENGINE_SIM_ROOT}/cmake/Warnings.cmake)

add_executable(convolution_test
    main.cpp
    ${ENGINE_SIM_ROOT}/src/convolution_filter.cpp
    ${ENGINE_SIM_ROOT}/src/filter.cpp
)
target_compile_definitions(convolution_test PRIVATE
    ENGINE_SIM_ASSETS_DIR="${ENGINE_SIM_ROOT}/assets")
target_link_libraries(convolution_test PRIVATE engine_sim_warnings)
if (NOT MSVC)
    target_compile_options(convolution_test PRIVATE $<$<CONFIG:Release>:-O3>)
endif ()
if (APPLE)
    target_link_libraries(convolution_test PRIVATE "-framework Accelerate")
endif ()

enable_testing()
add_test(NAME convolution_test COMMAND convolution_test)
