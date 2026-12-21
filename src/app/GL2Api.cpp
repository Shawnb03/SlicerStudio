// SlicerStudio - OpenGL 2.0 function table loaded at run time (no link-time OpenGL dependency)
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "GL2Api.hpp"

#include <cstring>

namespace ssgui {

bool GL2Api::load(const std::function<void*(const char*)>& resolve) {
    valid = false;
    auto loadOne = [&resolve](const char* name) -> void* {
        void* p = resolve(name);
        return p;
    };
    bool ok = true;
    auto set = [&ok, &loadOne](const char* name, auto& fn) {
        void* p = loadOne(name);
        if (!p) { ok = false; return; }
        std::memcpy(&fn, &p, sizeof(void*));
    };

    set("glGetString", getString);
    set("glViewport", viewport);
    set("glClearColor", clearColor);
    set("glClear", clear);
    set("glClearDepth", clearDepth);
    set("glEnable", enable);
    set("glDisable", disable);
    set("glBlendFunc", blendFunc);
    set("glDepthFunc", depthFunc);
    set("glDepthMask", depthMask);
    set("glLineWidth", lineWidth);

    set("glGenBuffers", genBuffers);
    set("glDeleteBuffers", deleteBuffers);
    set("glBindBuffer", bindBuffer);
    set("glBufferData", bufferData);
    set("glEnableVertexAttribArray", enableVertexAttribArray);
    set("glDisableVertexAttribArray", disableVertexAttribArray);
    set("glVertexAttribPointer", vertexAttribPointer);

    set("glCreateShader", createShader);
    set("glShaderSource", shaderSource);
    set("glCompileShader", compileShader);
    set("glGetShaderiv", getShaderiv);
    set("glGetShaderInfoLog", getShaderInfoLog);
    set("glDeleteShader", deleteShader);
    set("glCreateProgram", createProgram);
    set("glAttachShader", attachShader);
    set("glBindAttribLocation", bindAttribLocation);
    set("glLinkProgram", linkProgram);
    set("glGetProgramiv", getProgramiv);
    set("glGetProgramInfoLog", getProgramInfoLog);
    set("glUseProgram", useProgram);
    set("glGetUniformLocation", getUniformLocation);
    set("glUniformMatrix4fv", uniformMatrix4fv);
    set("glDrawArrays", drawArrays);

    set("glGenFramebuffers", genFramebuffers);
    set("glDeleteFramebuffers", deleteFramebuffers);
    set("glBindFramebuffer", bindFramebuffer);
    set("glGenRenderbuffers", genRenderbuffers);
    set("glDeleteRenderbuffers", deleteRenderbuffers);
    set("glBindRenderbuffer", bindRenderbuffer);
    set("glRenderbufferStorage", renderbufferStorage);
    set("glFramebufferRenderbuffer", framebufferRenderbuffer);
    set("glGenTextures", genTextures);
    set("glDeleteTextures", deleteTextures);
    set("glBindTexture", bindTexture);
    set("glTexImage2D", texImage2D);
    set("glTexParameteri", texParameteri);
    set("glFramebufferTexture2D", framebufferTexture2D);
    set("glCheckFramebufferStatus", checkFramebufferStatus);
    set("glReadPixels", readPixels);
    set("glFinish", finish);
    set("glPixelStorei", pixelStorei);

    valid = ok;
    if (valid && getString) {
        const char* r = reinterpret_cast<const char*>(getString(GL_RENDERER));
        vendor = r ? r : "";
    }
    return valid;
}

} // namespace ssgui
