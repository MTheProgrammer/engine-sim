# Standalone check of the turbocharger model and its sound (no engine): spool lag, wastegate, blow-off valve,
# surge, and rendered audio. From this directory (CXX picks the compiler, e.g. CXX=clang++-18):
#   cmake --preset release && cmake --build --preset release && ctest --preset release
# -DENGINE_SIM_WERROR=ON makes the strict warnings (../../cmake/Warnings.cmake) errors, as CI does.
cmake_minimum_required(VERSION 3.16)
project(turbo_test CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif ()

set(ENGINE_SIM_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
include(${ENGINE_SIM_ROOT}/cmake/Warnings.cmake)

add_executable(turbo_test
    main.cpp
    ${ENGINE_SIM_ROOT}/src/turbocharger.cpp
    ${ENGINE_SIM_ROOT}/src/gas_system.cpp
    ${ENGINE_SIM_ROOT}/src/turbo_sound.cpp
)
target_link_libraries(turbo_test PRIVATE engine_sim_warnings)
if (NOT MSVC)
    target_compile_options(turbo_test PRIVATE $<$<CONFIG:Release>:-O3>)
endif ()

enable_testing()
add_test(NAME turbo_test COMMAND turbo_test ${CMAKE_CURRENT_BINARY_DIR})
