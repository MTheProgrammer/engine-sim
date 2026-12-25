# Engine Simulator: the simulator library, the GUI application, the headless renderer and the tests, on Windows,
# macOS and Linux.
#
#   engine-sim-app       the application (SDL2 + OpenGL 4.1, through the vendored delta-studio)
#   engine_sim_headless  the simulator, synthesizer and script compiler as a library (no UI)
#   engine_render        renders an engine script to a WAV file
#   engine_sim_tests     unit tests and end-to-end engine runs (ctest)
#
# Needs: a C++17 compiler, CMake >= 3.25, flex and bison >= 3.2 (the script language's parser is generated), SDL2 and
# OpenGL for the application, and the submodules (git submodule update --init).
#   macOS:   brew install sdl2 bison flex   (add -DBISON_EXECUTABLE=$(brew --prefix bison)/bin/bison: macOS ships 2.3)
#   Linux:   apt install clang libsdl2-dev libgl-dev bison flex libfl-dev   (CXX=clang++: piranha does not
#            compile with GCC)
#   Windows: vcpkg install sdl2; choco install winflexbison3
# Then:
#   cmake --preset release && cmake --build --preset release && ctest --preset release
#   build/app/release/engine-sim-app [engine.mr]
# -DENGINE_SIM_GUI=OFF leaves the application (and SDL2, OpenGL) out; tools/engine_render configures the same
# headless targets on its own.
cmake_minimum_required(VERSION 3.25)

option(ENGINE_SIM_GUI "Build the GUI application (needs SDL2 and OpenGL)" ON)
option(DTV "Video capture in the application (Windows; links FFmpeg, which is LGPL/GPL: not for anything that ships)" OFF)
option(DISCORD_ENABLED "Discord Rich Presence in the application (Windows; a prebuilt library)" OFF)

set_property(GLOBAL PROPERTY USE_FOLDERS ON)
set_property(GLOBAL PROPERTY PREDEFINED_TARGETS_FOLDER "cmake")

project(engine-sim CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)  # scripts/check_licenses.py reads which files the build compiles

enable_testing()

# The simulator, the script compiler, engine_render and the tests.
add_subdirectory(tools/engine_render)

if (ENGINE_SIM_GUI)
    find_package(SDL2 REQUIRED)  # here too: its targets (SDL2main, below) are seen only in the folder that finds them
    add_subdirectory(dependencies/delta-studio)

    set(ENGINE_SIM_APP_NAMES
        accessory_object afr_cluster turbo_cluster combustion_chamber_object connecting_rod_object crankshaft_object cylinder_bank_object
        cylinder_head_object cylinder_pressure_gauge cylinder_temperature_gauge engine_sim_application engine_view
        firing_order_display fuel_cluster gauge geometry_generator info_cluster injection_pump_object labeled_gauge load_simulation_cluster
        main mixer_cluster oscilloscope oscilloscope_cluster performance_cluster pipes_object piston_object right_gauge_cluster
        shaders simulation_object throttle_display timing_drive_object turbocharger_object ui_button ui_element ui_manager ui_math ui_utilities)
    set(ENGINE_SIM_APP_SOURCES)
    foreach (name ${ENGINE_SIM_APP_NAMES})
        list(APPEND ENGINE_SIM_APP_SOURCES src/${name}.cpp)
    endforeach ()

    add_executable(engine-sim-app WIN32 ${ENGINE_SIM_APP_SOURCES})
    target_include_directories(engine-sim-app PRIVATE dependencies)  # <delta-studio/...>
    target_link_libraries(engine-sim-app PRIVATE engine_sim_headless delta-basic)
    if (TARGET SDL2::SDL2main)
        target_link_libraries(engine-sim-app PRIVATE SDL2::SDL2main)  # WinMain on Windows
    endif ()
    # Where a development build finds assets/, es/ and delta-studio's shaders and fonts when they are not beside it.
    target_compile_definitions(engine-sim-app PRIVATE ENGINE_SIM_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    if (MSVC)
        target_compile_options(engine-sim-app PRIVATE /W3)
        target_compile_definitions(engine-sim-app PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    else ()
        target_compile_options(engine-sim-app PRIVATE -Wall -Wno-unused-variable -Wno-unused-but-set-variable
            -Wno-reorder -Wno-sign-compare -Wno-unused-private-field -Wno-unknown-warning-option)
    endif ()

    if (DTV)
        if (NOT WIN32)
            message(FATAL_ERROR "DTV (video capture) builds on Windows only")
        endif ()
        add_subdirectory(dependencies/submodules/direct-to-video)
        target_compile_definitions(engine-sim-app PRIVATE ATG_ENGINE_SIM_VIDEO_CAPTURE)
        target_link_libraries(engine-sim-app PRIVATE direct-to-video)
    endif ()

    if (DISCORD_ENABLED)
        if (NOT WIN32)
            message(FATAL_ERROR "DISCORD_ENABLED builds on Windows only (dependencies/discord/lib is a Windows library)")
        endif ()
        add_library(discord STATIC dependencies/discord/Discord.cpp)
        add_library(discord-rpc STATIC IMPORTED)
        set_property(TARGET discord-rpc PROPERTY IMPORTED_LOCATION
            ${PROJECT_SOURCE_DIR}/dependencies/discord/lib/discord-rpc.lib)
        target_compile_definitions(engine-sim-app PRIVATE ATG_ENGINE_SIM_DISCORD_ENABLED)
        target_link_libraries(engine-sim-app PRIVATE discord discord-rpc)
    endif ()

    # The application starts in a window and draws frames (hidden where there is no display: see --help).
    add_test(NAME app_smoke COMMAND engine-sim-app --hidden --frames 30 --start)
    set_tests_properties(app_smoke PROPERTIES TIMEOUT 120 LABELS gui)
endif ()
