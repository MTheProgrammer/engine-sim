#ifndef YDS_OPENGL_SDL_CONTEXT_H
#define YDS_OPENGL_SDL_CONTEXT_H

#include "yds_opengl_context.h"

class ysOpenGLDevice;

// An OpenGL context made by SDL for an ysSdlWindow.
class ysOpenGLSdlContext : public ysOpenGLVirtualContext {
    friend ysOpenGLDevice;

public:
    ysOpenGLSdlContext();
    virtual ~ysOpenGLSdlContext();

    ysError CreateRenderingContext(ysOpenGLDevice *device, ysWindow *window, int major, int minor);
    virtual ysError DestroyContext() override;
    virtual ysError TransferContext(ysOpenGLVirtualContext *context) override;
    virtual ysError SetContextMode(ContextMode mode) override;
    virtual ysError SetContext(ysRenderingContext *realContext) override;
    virtual ysError Present() override;

protected:
    void LoadAllExtensions();

    void *m_contextHandle;  // SDL_GLContext
    ysOpenGLDevice *m_device;
};

#endif /* YDS_OPENGL_SDL_CONTEXT_H */
