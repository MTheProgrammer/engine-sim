#ifndef OPENGL_H
#define OPENGL_H

// OpenGL's core profile, from Khronos' own header on every platform (the system headers differ too much: Windows'
// stops at 1.1, macOS' omits the function-pointer types). Functions newer than 1.1 are called through the pointers
// ysOpenGLVirtualContext holds; the 1.0 / 1.1 ones are linked from the system's library.

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

#define GL_GLEXT_PROTOTYPES
#include <GL/glcorearb.h>

#endif /* OPENGL_H */
