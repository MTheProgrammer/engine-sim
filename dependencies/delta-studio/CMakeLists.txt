# delta-studio (Ange Yaghi, MIT): the engine under the GUI application, vendored from
# https://github.com/ange-yaghi/delta-studio at b7d0a046 and cut down to what the application uses. The Direct3D,
# Vulkan, DirectSound and Win32 backends are replaced by SDL2 ones (window, input, audio, OpenGL context), so the
# same code builds on Windows, macOS and Linux. See README.md here for what changed.
#   delta-core   windows, input, audio, the OpenGL device, math, file formats
#   delta-basic  the engine on top: draw queue, shaders, assets, fonts, text and UI rendering

find_package(SDL2 REQUIRED)
find_package(OpenGL REQUIRED)

file(GLOB DELTA_CORE_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp)
file(GLOB DELTA_BASIC_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/engines/basic/src/*.cpp)

add_library(delta-core STATIC ${DELTA_CORE_SOURCES})
target_compile_features(delta-core PUBLIC cxx_std_17)
target_include_directories(delta-core SYSTEM PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/dependencies
    ${CMAKE_CURRENT_SOURCE_DIR}/dependencies/stb
    ${CMAKE_CURRENT_SOURCE_DIR}/dependencies/khronos)
if (TARGET SDL2::SDL2)
    target_link_libraries(delta-core PUBLIC SDL2::SDL2)
else ()
    target_include_directories(delta-core SYSTEM PUBLIC ${SDL2_INCLUDE_DIRS})
    target_link_libraries(delta-core PUBLIC ${SDL2_LIBRARIES})
endif ()
target_link_libraries(delta-core PUBLIC OpenGL::GL)

add_library(delta-basic STATIC ${DELTA_BASIC_SOURCES})
target_link_libraries(delta-basic PUBLIC delta-core)

# Upstream code: its warnings are not ours to fix here.
foreach (target delta-core delta-basic)
    if (MSVC)
        target_compile_options(${target} PRIVATE /w)
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
    else ()
        target_compile_options(${target} PRIVATE -w)
    endif ()
endforeach ()
