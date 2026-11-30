# Headless renderer: compiles an engine script, runs the simulator with the dynamometer holding the crank speed (as an
# embedding host does), plays a throttle/rpm scenario and writes the synthesizer's output to a WAV file. Deterministic:
# the audio is rendered on the simulation thread, so two runs of the same build give the same samples.
# Needs bison >= 3.2 and flex (piranha's parser is generated) and the submodules (git submodule update --init).
# macOS ships bison 2.3: brew install bison, then add -DBISON_EXECUTABLE=$(brew --prefix bison)/bin/bison.
# From this directory (CXX picks the compiler, e.g. CXX=clang++-18):
#   cmake --preset release && cmake --build --preset release
#   ../../build/engine_render/release/engine_render engines/atg-video-2/03_2jz.mr out.wav
cmake_minimum_required(VERSION 3.16)
project(engine_render CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif ()

set(ENGINE_SIM_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
get_filename_component(ENGINE_SIM_ROOT ${ENGINE_SIM_ROOT} ABSOLUTE)
include(${ENGINE_SIM_ROOT}/cmake/Warnings.cmake)
set(SUB ${ENGINE_SIM_ROOT}/dependencies/submodules)
if (NOT EXISTS ${SUB}/piranha/src/compiler.cpp)
    message(FATAL_ERROR "engine_render: submodules missing (git submodule update --init --recursive)")
endif ()

find_package(BISON 3.2 REQUIRED)
find_package(FLEX REQUIRED)
set(GEN ${CMAKE_CURRENT_BINARY_DIR}/gen)
file(MAKE_DIRECTORY ${GEN})
BISON_TARGET(piranha_parser ${SUB}/piranha/flex-bison/specification.y ${GEN}/parser.auto.cpp
    DEFINES_FILE ${GEN}/parser.auto.h)
FLEX_TARGET(piranha_scanner ${SUB}/piranha/flex-bison/scanner.l ${GEN}/scanner.auto.cpp
    DEFINES_FILE ${GEN}/scanner.auto.h)
ADD_FLEX_BISON_DEPENDENCY(piranha_scanner piranha_parser)

# The simulator (no UI, no app), the script compiler, and their dependencies.
set(ENGINE_SIM_CORE audio_buffer camshaft combustion_chamber connecting_rod convolution_filter crankshaft
    cylinder_bank cylinder_head delay_filter derivative_filter direct_throttle_linkage dynamometer engine
    exhaust_system feedback_comb_filter filter fuel function gas_system gaussian_filter governor ignition_module
    impulse_response intake jitter_filter leveling_filter low_pass_filter part piston piston_engine_simulator simulator
    standard_valvetrain starter_motor synthesizer throttle transmission turbo_sound turbocharger utilities valvetrain vehicle
    vehicle_drag_constraint vtec_valvetrain)
set(CORE_SOURCES)
foreach (f ${ENGINE_SIM_CORE})
    list(APPEND CORE_SOURCES ${ENGINE_SIM_ROOT}/src/${f}.cpp)
endforeach ()
file(GLOB SCRIPTING_SOURCES ${ENGINE_SIM_ROOT}/scripting/src/*.cpp)
file(GLOB PIRANHA_SOURCES ${SUB}/piranha/src/*.cpp)
list(FILTER PIRANHA_SOURCES EXCLUDE REGEX "/main\\.cpp$")
file(GLOB SOLVER_SOURCES ${SUB}/simple-2d-constraint-solver/src/*.cpp)
set(CSV_SOURCES ${SUB}/csv-io/src/csv_data.cpp ${SUB}/csv-io/src/information.cpp)

# Upstream and submodule code: its own warnings are not ours to fix here.
add_library(engine_sim_headless STATIC ${CORE_SOURCES} ${SCRIPTING_SOURCES} ${PIRANHA_SOURCES} ${SOLVER_SOURCES}
    ${CSV_SOURCES} ${BISON_piranha_parser_OUTPUTS} ${FLEX_piranha_scanner_OUTPUTS})
target_compile_definitions(engine_sim_headless PUBLIC ATG_ENGINE_SIM_PIRANHA_ENABLED)
target_include_directories(engine_sim_headless SYSTEM PUBLIC
    ${ENGINE_SIM_ROOT}/include ${ENGINE_SIM_ROOT}/scripting/include ${SUB} ${SUB}/piranha/include ${GEN}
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
    target_link_libraries(engine_sim_headless PUBLIC "-framework Accelerate")  # ConvolutionFilter's FFT path
endif ()

add_executable(engine_render main.cpp)
target_compile_definitions(engine_render PRIVATE
    ENGINE_SIM_ES_DIR="${ENGINE_SIM_ROOT}/es" ENGINE_SIM_ASSETS_DIR="${ENGINE_SIM_ROOT}/assets")
target_link_libraries(engine_render PRIVATE engine_sim_headless engine_sim_warnings)
