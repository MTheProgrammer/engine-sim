# delta-studio (vendored, modified)

The part of [ange-yaghi/delta-studio](https://github.com/ange-yaghi/delta-studio) (MIT, Copyright Ange Yaghi; see
`LICENSE`) that the Engine Simulator application uses, copied from commit `b7d0a04` and changed so that it runs on
Windows, macOS and Linux. Upstream's window, input, audio and OpenGL-context code is Win32 only.

## What was removed

- The Direct3D 10/11 and Vulkan devices, the DirectSound audio backend, the Win32 window, input and OpenGL (WGL)
  context code, and the libraries they needed (the DirectX SDK import libraries, the Vulkan loader, Boost,
  SDL2_image).
- The physics library and the engine's references to it, the wave-file reader, the fonts and console font bitmaps
  the application does not use.

## What was added

| File | What |
|---|---|
| `src/yds_sdl_window_system.cpp` | windows, monitors and the event loop on SDL2 |
| `src/yds_sdl_input_system.cpp` | keyboard and mouse from SDL events |
| `src/yds_opengl_sdl_context.cpp` | an OpenGL 4.1 core context from SDL; the function loader |
| `src/yds_sdl_audio.cpp` | audio device, buffers and sources mixed in an SDL audio callback |
| `include/yds_platform.h` | the few MSVC names the code uses (`sprintf_s`, `_aligned_malloc`, ...) elsewhere |
| `dependencies/khronos` | Khronos' `glcorearb.h` and `khrplatform.h` (MIT) |
| `dependencies/sse2neon` | SSE intrinsics on ARM (MIT), for `yds_math` |

## What was changed

- OpenGL: core profile only, at 4.1 (what macOS offers). The shaders are written for GLSL 4.20;
  `ysOpenGLDevice::PrepareShaderSource` takes them to 4.10 when they are loaded and applies their
  `layout(binding = N)` when the program is linked. Compatibility-profile constants are gone.
- `ysOpenGLDevice::EditBufferData` gives a buffer new storage instead of writing in place (on macOS the in-place
  write flushed the driver once per object drawn), and `ReadRenderTarget` is implemented.
- `DeltaEngine::CaptureNextFrame` copies a frame's pixels before it is presented (screenshots, tests).
- `yds_math`: no access to the members of `__m128`; constants are `inline const`.
- `yds_timing` on `std::chrono`, `dbasic::Path` on `std::filesystem`, the module path from `SDL_GetBasePath`.
- Fixed: `ysAudioDevice::DestroyAudioSource` deleted from the list of buffers; `DeltaEngine::Destroy` destroyed
  shaders before the programs that hold them.

`CMakeLists.txt` builds `delta-core` and `delta-basic`; they need SDL2 and OpenGL.
