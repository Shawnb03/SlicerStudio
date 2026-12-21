// SlicerStudio - OpenGL 2.0 function table loaded at run time (no link-time OpenGL dependency)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <GL/gl.h>

#include <functional>
#include <string>

#ifndef APIENTRY
#define APIENTRY
#endif

// GL 2.0 and FBO constants that old (GL 1.1) system headers do not declare.
#ifndef GL_ARRAY_BUFFER
#define GL_ARRAY_BUFFER 0x8892
#endif
#ifndef GL_STREAM_DRAW
#define GL_STREAM_DRAW 0x88E0
#endif
#ifndef GL_DYNAMIC_DRAW
#define GL_DYNAMIC_DRAW 0x88E8
#endif
#ifndef GL_VERTEX_SHADER
#define GL_VERTEX_SHADER 0x8B31
#endif
#ifndef GL_FRAGMENT_SHADER
#define GL_FRAGMENT_SHADER 0x8B30
#endif
#ifndef GL_COMPILE_STATUS
#define GL_COMPILE_STATUS 0x8B81
#endif
#ifndef GL_LINK_STATUS
#define GL_LINK_STATUS 0x8B82
#endif
#ifndef GL_INFO_LOG_LENGTH
#define GL_INFO_LOG_LENGTH 0x8B84
#endif
#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#endif
#ifndef GL_RENDERBUFFER
#define GL_RENDERBUFFER 0x8D41
#endif
#ifndef GL_COLOR_ATTACHMENT0
#define GL_COLOR_ATTACHMENT0 0x8CE0
#endif
#ifndef GL_DEPTH_ATTACHMENT
#define GL_DEPTH_ATTACHMENT 0x8D00
#endif
#ifndef GL_DEPTH_COMPONENT24
#define GL_DEPTH_COMPONENT24 0x81A6
#endif
#ifndef GL_FRAMEBUFFER_COMPLETE
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#endif
#ifndef GL_RGBA8
#define GL_RGBA8 0x8058
#endif
#ifndef GL_DEPTH_COMPONENT
#define GL_DEPTH_COMPONENT 0x1902
#endif
#ifndef GL_MULTISAMPLE
#define GL_MULTISAMPLE 0x809D
#endif

namespace ssgui {

// OpenGL 2.0 entry points used by the viewport renderer.
struct GL2Api {
    bool valid = false;
    std::string vendor;

    const GLubyte* (APIENTRY* getString)(GLenum) = nullptr;
    void (APIENTRY* viewport)(GLint, GLint, GLsizei, GLsizei) = nullptr;
    void (APIENTRY* clearColor)(GLfloat, GLfloat, GLfloat, GLfloat) = nullptr;
    void (APIENTRY* clear)(GLbitfield) = nullptr;
    void (APIENTRY* clearDepth)(GLdouble) = nullptr;
    void (APIENTRY* enable)(GLenum) = nullptr;
    void (APIENTRY* disable)(GLenum) = nullptr;
    void (APIENTRY* blendFunc)(GLenum, GLenum) = nullptr;
    void (APIENTRY* depthFunc)(GLenum) = nullptr;
    void (APIENTRY* depthMask)(GLboolean) = nullptr;
    void (APIENTRY* lineWidth)(GLfloat) = nullptr;

    void (APIENTRY* genBuffers)(GLsizei, GLuint*) = nullptr;
    void (APIENTRY* deleteBuffers)(GLsizei, const GLuint*) = nullptr;
    void (APIENTRY* bindBuffer)(GLenum, GLuint) = nullptr;
    void (APIENTRY* bufferData)(GLenum, GLsizeiptr, const void*, GLenum) = nullptr;
    void (APIENTRY* enableVertexAttribArray)(GLuint) = nullptr;
    void (APIENTRY* disableVertexAttribArray)(GLuint) = nullptr;
    void (APIENTRY* vertexAttribPointer)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*) = nullptr;

    GLuint (APIENTRY* createShader)(GLenum) = nullptr;
    void (APIENTRY* shaderSource)(GLuint, GLsizei, const GLchar* const*, const GLint*) = nullptr;
    void (APIENTRY* compileShader)(GLuint) = nullptr;
    void (APIENTRY* getShaderiv)(GLuint, GLenum, GLint*) = nullptr;
    void (APIENTRY* getShaderInfoLog)(GLuint, GLsizei, GLsizei*, GLchar*) = nullptr;
    void (APIENTRY* deleteShader)(GLuint) = nullptr;
    GLuint (APIENTRY* createProgram)() = nullptr;
    void (APIENTRY* attachShader)(GLuint, GLuint) = nullptr;
    void (APIENTRY* bindAttribLocation)(GLuint, GLuint, const GLchar*) = nullptr;
    void (APIENTRY* linkProgram)(GLuint) = nullptr;
    void (APIENTRY* getProgramiv)(GLuint, GLenum, GLint*) = nullptr;
    void (APIENTRY* getProgramInfoLog)(GLuint, GLsizei, GLsizei*, GLchar*) = nullptr;
    void (APIENTRY* useProgram)(GLuint) = nullptr;
    GLint (APIENTRY* getUniformLocation)(GLuint, const GLchar*) = nullptr;
    void (APIENTRY* uniformMatrix4fv)(GLint, GLsizei, GLboolean, const GLfloat*) = nullptr;
    void (APIENTRY* drawArrays)(GLenum, GLint, GLsizei) = nullptr;

    void (APIENTRY* genFramebuffers)(GLsizei, GLuint*) = nullptr;
    void (APIENTRY* deleteFramebuffers)(GLsizei, const GLuint*) = nullptr;
    void (APIENTRY* bindFramebuffer)(GLenum, GLuint) = nullptr;
    void (APIENTRY* genRenderbuffers)(GLsizei, GLuint*) = nullptr;
    void (APIENTRY* deleteRenderbuffers)(GLsizei, const GLuint*) = nullptr;
    void (APIENTRY* bindRenderbuffer)(GLenum, GLuint) = nullptr;
    void (APIENTRY* renderbufferStorage)(GLenum, GLenum, GLsizei, GLsizei) = nullptr;
    void (APIENTRY* framebufferRenderbuffer)(GLenum, GLenum, GLenum, GLuint) = nullptr;
    void (APIENTRY* genTextures)(GLsizei, GLuint*) = nullptr;
    void (APIENTRY* deleteTextures)(GLsizei, const GLuint*) = nullptr;
    void (APIENTRY* bindTexture)(GLenum, GLuint) = nullptr;
    void (APIENTRY* texImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*) = nullptr;
    void (APIENTRY* texParameteri)(GLenum, GLenum, GLint) = nullptr;
    void (APIENTRY* framebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint) = nullptr;
    GLenum (APIENTRY* checkFramebufferStatus)(GLenum) = nullptr;
    void (APIENTRY* readPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*) = nullptr;
    void (APIENTRY* finish)() = nullptr;
    void (APIENTRY* pixelStorei)(GLenum, GLint) = nullptr;

    // Loads all entry points through the resolver. Returns true when the GL 2.0 set is complete.
    bool load(const std::function<void*(const char*)>& resolve);
};

} // namespace ssgui
