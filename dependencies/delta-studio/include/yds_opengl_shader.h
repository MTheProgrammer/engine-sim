#ifndef YDS_OPENGL_SHADER_H
#define YDS_OPENGL_SHADER_H

#include "yds_shader.h"

#include <string>
#include <utility>
#include <vector>

class ysOpenGLShader : public ysShader {
    friend class ysOpenGLDevice;

public:
    ysOpenGLShader();
    virtual ~ysOpenGLShader();

protected:
    unsigned int m_handle;

    // The binding points its source asked for with layout(binding = N), applied when the program is linked
    // (ysOpenGLDevice::PrepareShaderSource): uniform block name or sampler name, and N.
    std::vector<std::pair<std::string, int>> m_blockBindings;
    std::vector<std::pair<std::string, int>> m_samplerBindings;
};

#endif /* YDS_OPENGL_SHADER_H */
