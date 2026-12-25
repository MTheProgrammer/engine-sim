#include "../include/yds_opengl_sdl_context.h"

#include "../include/yds_opengl_device.h"
#include "../include/yds_sdl_window_system.h"

#include <SDL.h>

ysOpenGLSdlContext::ysOpenGLSdlContext() : ysOpenGLVirtualContext(ysWindowSystem::Platform::Sdl) {
    m_contextHandle = nullptr;
    m_device = nullptr;
}

ysOpenGLSdlContext::~ysOpenGLSdlContext() {
    /* void */
}

ysError ysOpenGLSdlContext::CreateRenderingContext(ysOpenGLDevice *device, ysWindow *window, int major, int minor) {
    YDS_ERROR_DECLARE("CreateRenderingContext");

    (void)major;
    (void)minor;  // the version is the window's (ysSdlWindow::InitializeWindow)

    if (window->GetPlatform() != ysWindowSystemObject::Platform::Sdl) {
        return YDS_ERROR_RETURN(ysError::IncompatiblePlatforms);
    }

    m_device = nullptr;
    m_targetWindow = nullptr;
    m_contextHandle = nullptr;
    m_isRealContext = false;

    SDL_Window *sdlWindow = static_cast<ysSdlWindow *>(window)->GetSdlWindow();

    // Create a context if one doesn't already exist
    if (device->UpdateContext() == nullptr) {
        SDL_GLContext context = SDL_GL_CreateContext(sdlWindow);
        if (context == nullptr) return YDS_ERROR_RETURN_MSG(ysError::CouldNotCreateContext, SDL_GetError());

        if (SDL_GL_MakeCurrent(sdlWindow, context) != 0) {
            SDL_GL_DeleteContext(context);
            return YDS_ERROR_RETURN(ysError::CouldNotActivateContext);
        }

        SDL_GL_SetSwapInterval(1);

        m_contextHandle = context;
        m_isRealContext = true;

        device->UpdateContext();
    }

    m_device = device;
    m_targetWindow = window;

    LoadAllExtensions();

    return YDS_ERROR_RETURN(ysError::None);
}

ysError ysOpenGLSdlContext::DestroyContext() {
    YDS_ERROR_DECLARE("DestroyContext");

    if (m_contextHandle != nullptr) {
        SDL_GL_MakeCurrent(nullptr, nullptr);
        SDL_GL_DeleteContext((SDL_GLContext)m_contextHandle);
        m_contextHandle = nullptr;
    }

    return YDS_ERROR_RETURN(ysError::None);
}

ysError ysOpenGLSdlContext::TransferContext(ysOpenGLVirtualContext *context) {
    YDS_ERROR_DECLARE("TransferContext");

    if (context->GetPlatform() != ysWindowSystemObject::Platform::Sdl) return YDS_ERROR_RETURN(ysError::IncompatiblePlatforms);

    ysOpenGLSdlContext *sdlContext = static_cast<ysOpenGLSdlContext *>(context);
    sdlContext->m_contextHandle = m_contextHandle;
    sdlContext->m_isRealContext = true;

    m_isRealContext = false;
    m_contextHandle = nullptr;

    return YDS_ERROR_RETURN(ysError::None);
}

ysError ysOpenGLSdlContext::SetContextMode(ContextMode mode) {
    YDS_ERROR_DECLARE("SetContextMode");

    ysWindow *window = GetWindow();

    if (mode == ysRenderingContext::ContextMode::Fullscreen) {
        window->SetWindowStyle(ysWindow::WindowStyle::Fullscreen);
    }
    else if (mode == ysRenderingContext::ContextMode::Windowed) {
        window->SetWindowStyle(ysWindow::WindowStyle::Windowed);
    }

    m_currentMode = mode;

    return YDS_ERROR_RETURN(ysError::None);
}

ysError ysOpenGLSdlContext::SetContext(ysRenderingContext *realContext) {
    YDS_ERROR_DECLARE("SetContext");

    ysOpenGLSdlContext *realOpenglContext = static_cast<ysOpenGLSdlContext *>(realContext);

    if (realContext != nullptr) {
        SDL_Window *sdlWindow = static_cast<ysSdlWindow *>(GetWindow())->GetSdlWindow();
        if (SDL_GL_MakeCurrent(sdlWindow, (SDL_GLContext)realOpenglContext->m_contextHandle) != 0) {
            return YDS_ERROR_RETURN(ysError::CouldNotActivateContext);
        }
    }
    else {
        SDL_GL_MakeCurrent(nullptr, nullptr);
    }

    return YDS_ERROR_RETURN(ysError::None);
}

ysError ysOpenGLSdlContext::Present() {
    YDS_ERROR_DECLARE("Present");

    SDL_GL_SwapWindow(static_cast<ysSdlWindow *>(GetWindow())->GetSdlWindow());

    return YDS_ERROR_RETURN(ysError::None);
}

template <typename T_Function>
static void Load(T_Function &target, const char *name) {
    target = reinterpret_cast<T_Function>(SDL_GL_GetProcAddress(name));
}

void ysOpenGLSdlContext::LoadAllExtensions() {
    Load(glGenBuffers, "glGenBuffers");
    Load(glDeleteBuffers, "glDeleteBuffers");
    Load(glBindBuffer, "glBindBuffer");
    Load(glBindBufferRange, "glBindBufferRange");
    Load(glBufferData, "glBufferData");
    Load(glGenVertexArrays, "glGenVertexArrays");
    Load(glDeleteVertexArrays, "glDeleteVertexArrays");
    Load(glBindVertexArray, "glBindVertexArray");
    Load(glEnableVertexAttribArray, "glEnableVertexAttribArray");
    Load(glVertexAttribPointer, "glVertexAttribPointer");
    Load(glVertexAttribIPointer, "glVertexAttribIPointer");
    Load(glVertexAttrib3f, "glVertexAttrib3f");
    Load(glVertexAttrib4f, "glVertexAttrib4f");
    Load(glDeleteShader, "glDeleteShader");
    Load(glDeleteProgram, "glDeleteProgram");
    Load(glCreateShader, "glCreateShader");
    Load(glShaderSource, "glShaderSource");
    Load(glCompileShader, "glCompileShader");
    Load(glCreateProgram, "glCreateProgram");
    Load(glAttachShader, "glAttachShader");
    Load(glDetachShader, "glDetachShader");
    Load(glLinkProgram, "glLinkProgram");
    Load(glUseProgram, "glUseProgram");
    Load(glBindAttribLocation, "glBindAttribLocation");
    Load(glBindFragDataLocation, "glBindFragDataLocation");
    Load(glGetFragDataLocation, "glGetFragDataLocation");
    Load(glGetUniformLocation, "glGetUniformLocation");
    Load(glGetShaderiv, "glGetShaderiv");
    Load(glGetShaderInfoLog, "glGetShaderInfoLog");
    Load(glDrawBuffers, "glDrawBuffers");
    Load(glUniform4fv, "glUniform4fv");
    Load(glUniform3fv, "glUniform3fv");
    Load(glUniform2fv, "glUniform2fv");
    Load(glUniform4f, "glUniform4f");
    Load(glUniform3f, "glUniform3f");
    Load(glUniform2f, "glUniform2f");
    Load(glUniform1f, "glUniform1f");
    Load(glUniform1i, "glUniform1i");
    Load(glUniformMatrix4fv, "glUniformMatrix4fv");
    Load(glUniformMatrix3fv, "glUniformMatrix3fv");
    Load(glGetProgramiv, "glGetProgramiv");
    Load(glGetActiveUniformName, "glGetActiveUniformName");
    Load(glGetActiveUniformsiv, "glGetActiveUniformsiv");
    Load(glGetActiveUniform, "glGetActiveUniform");
    Load(glGetUniformBlockIndex, "glGetUniformBlockIndex");
    Load(glUniformBlockBinding, "glUniformBlockBinding");
    Load(glMapBuffer, "glMapBuffer");
    Load(glMapBufferRange, "glMapBufferRange");
    Load(glUnmapBuffer, "glUnmapBuffer");
    Load(glDrawElementsBaseVertex, "glDrawElementsBaseVertex");
    Load(glActiveTexture, "glActiveTexture");
    Load(glGenerateMipmap, "glGenerateMipmap");
    Load(glTexImage2DMultisample, "glTexImage2DMultisample");
    Load(glGenRenderbuffers, "glGenRenderbuffers");
    Load(glDeleteRenderbuffers, "glDeleteRenderbuffers");
    Load(glBindRenderbuffer, "glBindRenderbuffer");
    Load(glRenderbufferStorage, "glRenderbufferStorage");
    Load(glRenderbufferStorageMultisample, "glRenderbufferStorageMultisample");
    Load(glCopyBufferSubData, "glCopyBufferSubData");
    Load(glBufferSubData, "glBufferSubData");
    Load(glGenFramebuffers, "glGenFramebuffers");
    Load(glDeleteFramebuffers, "glDeleteFramebuffers");
    Load(glBindFramebuffer, "glBindFramebuffer");
    Load(glFramebufferTexture2D, "glFramebufferTexture2D");
    Load(glFramebufferRenderbuffer, "glFramebufferRenderbuffer");
    Load(glCheckFramebufferStatus, "glCheckFramebufferStatus");
    Load(glBlitFramebuffer, "glBlitFramebuffer");
    Load(glBlendEquation, "glBlendEquation");
}
