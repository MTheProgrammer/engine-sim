# The headless build: the simulator, synthesizer and script compiler without the GUI application.
#   engine_render     compiles an engine script, runs it with the dynamometer holding the crank speed (as an
#                     embedding host does) through a throttle/rpm scenario, and writes the audio to a WAV file
#   engine_sim_tests  the unit tests and end-to-end engine runs (test/*.cpp, googletest; ctest runs them)
# Deterministic: the audio is rendered on the simulation thread, so two runs of the same build and seed give the
# same samples.
# Needs bison >= 3.2 and flex (piranha's parser is generated) and the submodules (git submodule update --init).
# macOS ships bison 2.3: brew install bison, then add -DBISON_EXECUTABLE=$(brew --prefix bison)/bin/bison.
# From this directory (CXX picks the compiler, e.g. CXX=clang++-18):
#   cmake --preset release && cmake --build --preset release && ctest --preset release
#   ../../build/engine_render/release/engine_render engines/atg-video-2/03_2jz.mr out.wav
cmake_minimum_required(VERSION 3.16)
project(engine_render CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)  # scripts/check_licenses.py reads which files the build compiles
if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif ()

set(ENGINE_SIM_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
get_filename_component(ENGINE_SIM_ROOT ${ENGINE_SIM_ROOT} ABSOLUTE)
include(${ENGINE_SIM_ROOT}/cmake/Warnings.cmake)
set(SUB ${ENGINE_SIM_ROOT}/dependencies/submodules)
set(PIRANHA ${ENGINE_SIM_ROOT}/dependencies/piranha)  # the script compiler: our copy, see its README
if (NOT EXISTS ${SUB}/simple-2d-constraint-solver/include/scs.h)
    message(FATAL_ERROR "engine_render: submodules missing (git submodule update --init --recursive)")
endif ()

find_package(BISON 3.2 REQUIRED)
find_package(FLEX REQUIRED)
if (NOT FLEX_INCLUDE_DIR)
    # FlexLexer.h beside the executable: winflexbison, unpacked or from Chocolatey (whose bin/ holds only a launcher)
    get_filename_component(FLEX_FOLDER ${FLEX_EXECUTABLE} DIRECTORY)
    find_path(FLEX_INCLUDE_DIR FlexLexer.h REQUIRED
        HINTS ${FLEX_FOLDER} ${FLEX_FOLDER}/../lib/winflexbison3/tools ${FLEX_FOLDER}/../lib/winflexbison/tools)
    set(FLEX_INCLUDE_DIRS ${FLEX_INCLUDE_DIR})
endif ()
set(GEN ${CMAKE_CURRENT_BINARY_DIR}/gen)
file(MAKE_DIRECTORY ${GEN})
BISON_TARGET(piranha_parser ${PIRANHA}/flex-bison/specification.y ${GEN}/parser.auto.cpp
    DEFINES_FILE ${GEN}/parser.auto.h)
FLEX_TARGET(piranha_scanner ${PIRANHA}/flex-bison/scanner.l ${GEN}/scanner.auto.cpp
    DEFINES_FILE ${GEN}/scanner.auto.h)
ADD_FLEX_BISON_DEPENDENCY(piranha_scanner piranha_parser)

# The simulator (no UI, no app), the script compiler, and their dependencies.
include(${ENGINE_SIM_ROOT}/cmake/Sources.cmake)
set(CORE_SOURCES ${ENGINE_SIM_CORE_SOURCES})
file(GLOB SCRIPTING_SOURCES ${ENGINE_SIM_ROOT}/scripting/src/*.cpp)
file(GLOB PIRANHA_SOURCES ${PIRANHA}/src/*.cpp)
file(GLOB SOLVER_SOURCES ${SUB}/simple-2d-constraint-solver/src/*.cpp)
set(CSV_SOURCES ${SUB}/csv-io/src/csv_data.cpp ${SUB}/csv-io/src/information.cpp)

# Upstream and submodule code: its own warnings are not ours to fix here.
add_library(engine_sim_headless STATIC ${CORE_SOURCES} ${SCRIPTING_SOURCES} ${PIRANHA_SOURCES} ${SOLVER_SOURCES}
    ${CSV_SOURCES} ${BISON_piranha_parser_OUTPUTS} ${FLEX_piranha_scanner_OUTPUTS})
target_compile_definitions(engine_sim_headless PUBLIC ATG_ENGINE_SIM_PIRANHA_ENABLED)
target_include_directories(engine_sim_headless SYSTEM PUBLIC
    ${ENGINE_SIM_ROOT}/include ${ENGINE_SIM_ROOT}/scripting/include ${ENGINE_SIM_ROOT}/dependencies ${PIRANHA}/include ${GEN}
    ${CMAKE_CURRENT_SOURCE_DIR}/shim ${FLEX_INCLUDE_DIRS})  # FlexLexer.h (Homebrew's flex is keg-only)
if (MSVC)
    target_compile_options(engine_sim_headless PRIVATE /w)
else ()
    target_compile_options(engine_sim_headless PRIVATE -w)
    # MSVC keywords in the submodules: the constraint solver's __forceinline, piranha's unsigned __int64.
    target_compile_definitions(engine_sim_headless PUBLIC "__forceinline=inline" "__int64=long long")
    # The constraint solver relies on MSVC leniency: memset/memcpy without <cstring>, and sparse_matrix.h's templates
    # using Matrix while it is only forward-declared. Include both up front (the submodule itself is not ours to edit).
    target_compile_options(engine_sim_headless PRIVATE
        "SHELL:-include cstring" "SHELL:-include ${SUB}/simple-2d-constraint-solver/include/matrix.h")
endif ()
find_package(Threads REQUIRED)
target_link_libraries(engine_sim_headless PUBLIC Threads::Threads)
if (APPLE)
    target_include_directories(engine_sim_headless SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/shim/macos)  # malloc.h
    target_link_libraries(engine_sim_headless PUBLIC "-framework Accelerate")  # ConvolutionFilter's FFT path
endif ()

# The run itself (script -> simulator -> audio), shared by the renderer and the end-to-end tests.
add_library(engine_sim_headless_run STATIC headless_run.cpp)
target_link_libraries(engine_sim_headless_run PUBLIC engine_sim_headless PRIVATE engine_sim_warnings)

add_executable(engine_render main.cpp)
target_compile_definitions(engine_render PRIVATE
    ENGINE_SIM_ES_DIR="${ENGINE_SIM_ROOT}/es" ENGINE_SIM_ASSETS_DIR="${ENGINE_SIM_ROOT}/assets")
target_link_libraries(engine_render PRIVATE engine_sim_headless_run engine_sim_warnings)

add_executable(engine_torque torque.cpp)
target_compile_definitions(engine_torque PRIVATE
    ENGINE_SIM_ES_DIR="${ENGINE_SIM_ROOT}/es" ENGINE_SIM_ASSETS_DIR="${ENGINE_SIM_ROOT}/assets")
target_link_libraries(engine_torque PRIVATE engine_sim_headless_run engine_sim_warnings)

# The unit tests (test/*.cpp, googletest) against the same headless core, and end-to-end runs of real engines.
# -DENGINE_SIM_TESTS=OFF builds the renderer alone (googletest is downloaded at configure time).
option(ENGINE_SIM_TESTS "Build the unit and end-to-end tests" ON)
if (ENGINE_SIM_TESTS)
    include(FetchContent)
    FetchContent_Declare(googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)

    # test/headless_tests.cpp is this project's only (the root build's test target has no script compiler).
    file(GLOB TEST_SOURCES ${ENGINE_SIM_ROOT}/test/*.cpp)
    add_executable(engine_sim_tests ${TEST_SOURCES})
    target_compile_definitions(engine_sim_tests PRIVATE
        ENGINE_SIM_ES_DIR="${ENGINE_SIM_ROOT}/es" ENGINE_SIM_ASSETS_DIR="${ENGINE_SIM_ROOT}/assets")
    target_include_directories(engine_sim_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(engine_sim_tests PRIVATE engine_sim_headless_run gtest_main)

    enable_testing()
    include(GoogleTest)
    gtest_discover_tests(engine_sim_tests DISCOVERY_TIMEOUT 60)
endif ()

# No GPL or LGPL code in what ships (dependencies/licenses.toml): this build's compiled files and options checked.
find_package(Python3 3.11 COMPONENTS Interpreter)
if (Python3_FOUND)
    add_test(NAME licenses_self_test COMMAND Python3::Interpreter ${ENGINE_SIM_ROOT}/scripts/check_licenses.py --self-test)
    add_test(NAME licenses COMMAND Python3::Interpreter ${ENGINE_SIM_ROOT}/scripts/check_licenses.py
        --build ${CMAKE_BINARY_DIR} --binary $<TARGET_FILE:engine_render>)
else ()
    message(WARNING "engine_render: no Python >= 3.11, the licence check (scripts/check_licenses.py) is not a test")
endif ()
