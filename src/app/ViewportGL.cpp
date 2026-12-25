// SlicerStudio - 3D viewport rendered with OpenGL 2.0 (GLSL 1.20 shaders, VBOs)
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ViewportGL.hpp"

#include "AppStyle.hpp"
#include "GL2Api.hpp"

#include <QFont>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLWidget>
#include <QOffscreenSurface>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QSurfaceFormat>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#ifndef _WIN32
#include <dlfcn.h>
#endif

namespace ssgui {

// ---------------------------------------------------------------------------------------
// Vertex and batch helpers
// ---------------------------------------------------------------------------------------

struct Vtx {
    float x, y, z;
    float r, g, b, a;
};

struct VtxBatch {
    std::vector<Vtx> v;
    GLenum mode = GL_TRIANGLES;
    float width = 1.0f;
    bool depthTest = false;
    bool screenSpace = false;
    // Marker for the cached completed-layers preview buffer (no vertices in v).
    bool previewCache = false;
};

namespace {

inline Vtx mk(const ss::Vec3& p, int r, int g, int b, int a = 255) {
    Vtx v;
    v.x = (float)p.x; v.y = (float)p.y; v.z = (float)p.z;
    v.r = r / 255.0f; v.g = g / 255.0f; v.b = b / 255.0f; v.a = a / 255.0f;
    return v;
}

inline void pushSeg(VtxBatch& b, const ss::Vec3& p, const ss::Vec3& q, int r, int g, int bl, int a = 255) {
    b.v.push_back(mk(p, r, g, bl, a));
    b.v.push_back(mk(q, r, g, bl, a));
}

inline void pushTri(VtxBatch& b, const ss::Vec3& p, const ss::Vec3& q, const ss::Vec3& r,
    int cr, int cg, int cb, int a = 255) {
    b.v.push_back(mk(p, cr, cg, cb, a));
    b.v.push_back(mk(q, cr, cg, cb, a));
    b.v.push_back(mk(r, cr, cg, cb, a));
}

GLuint compileShader(GL2Api& api, GLenum type, const char* src) {
    GLuint sh = api.createShader(type);
    if (!sh) return 0;
    api.shaderSource(sh, 1, &src, nullptr);
    api.compileShader(sh);
    GLint ok = 0;
    api.getShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        GLsizei n = 0;
        api.getShaderInfoLog(sh, (GLsizei)sizeof(log) - 1, &n, log);
        log[n < (GLsizei)sizeof(log) ? n : (GLsizei)sizeof(log) - 1] = 0;
        std::fprintf(stderr, "OpenGL 2.0 shader compile error: %s\n", log);
        api.deleteShader(sh);
        return 0;
    }
    return sh;
}

// Creates the GL 2.0 / GLSL 1.20 program and the streaming vertex buffer.
bool initGLResources(GL2Api& api, GLuint& program, GLuint& vbo, GLint& uMVP) {
    static const char* vs =
        "#version 120\n"
        "attribute vec3 aPos;\n"
        "attribute vec4 aColor;\n"
        "varying vec4 vColor;\n"
        "uniform mat4 uMVP;\n"
        "void main() {\n"
        "    vColor = aColor;\n"
        "    gl_Position = uMVP * vec4(aPos, 1.0);\n"
        "}\n";
    static const char* fs =
        "#version 120\n"
        "varying vec4 vColor;\n"
        "void main() {\n"
        "    gl_FragColor = vColor;\n"
        "}\n";
    GLuint vsh = compileShader(api, GL_VERTEX_SHADER, vs);
    GLuint fsh = compileShader(api, GL_FRAGMENT_SHADER, fs);
    if (!vsh || !fsh) return false;
    program = api.createProgram();
    if (!program) return false;
    api.attachShader(program, vsh);
    api.attachShader(program, fsh);
    api.bindAttribLocation(program, 0, "aPos");
    api.bindAttribLocation(program, 1, "aColor");
    api.linkProgram(program);
    GLint ok = 0;
    api.getProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        GLsizei n = 0;
        api.getProgramInfoLog(program, (GLsizei)sizeof(log) - 1, &n, log);
        log[n < (GLsizei)sizeof(log) ? n : (GLsizei)sizeof(log) - 1] = 0;
        std::fprintf(stderr, "OpenGL 2.0 program link error: %s\n", log);
        return false;
    }
    uMVP = api.getUniformLocation(program, "uMVP");
    api.genBuffers(1, &vbo);
    api.deleteShader(vsh);
    api.deleteShader(fsh);
    if (!vbo) return false;
    api.enableVertexAttribArray(0);
    api.enableVertexAttribArray(1);
    return true;
}

// Draws all batches with the GL 2.0 pipeline: per-vertex colour, one MVP matrix,
// depth test only for the model pass, alpha blending on.
void drawBatches(GL2Api& api, GLuint program, GLuint vbo, GLint uMVP,
    const std::vector<VtxBatch>& batches, const float mvp[16], float dpr) {
    static const float identity[16] = {
        1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1
    };
    api.useProgram(program);
    api.bindBuffer(GL_ARRAY_BUFFER, vbo);
    api.enableVertexAttribArray(0);
    api.enableVertexAttribArray(1);
    api.enable(GL_BLEND);
    api.blendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    api.depthFunc(GL_LEQUAL);
    for (const VtxBatch& b : batches) {
        if (b.v.empty()) continue;
        api.uniformMatrix4fv(uMVP, 1, GL_FALSE, b.screenSpace ? identity : mvp);
        float w = (float)(b.width * dpr);
        if (w < 1.0f) w = 1.0f;
        api.lineWidth(w);
        if (b.depthTest) {
            api.enable(GL_DEPTH_TEST);
            api.depthMask(GL_TRUE);
        } else {
            api.disable(GL_DEPTH_TEST);
            api.depthMask(GL_FALSE);
        }
        api.bufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(b.v.size() * sizeof(Vtx)), b.v.data(), GL_STREAM_DRAW);
        api.vertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(Vtx), (const void*)offsetof(Vtx, x));
        api.vertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(Vtx), (const void*)offsetof(Vtx, r));
        api.drawArrays(b.mode, 0, (GLsizei)b.v.size());
    }
    api.depthMask(GL_TRUE);
    api.disable(GL_DEPTH_TEST);
    api.disableVertexAttribArray(0);
    api.disableVertexAttribArray(1);
    api.bindBuffer(GL_ARRAY_BUFFER, 0);
    api.useProgram(0);
}

// Same draw as drawBatches, but the vertices of all batches are packed into one VBO and
// uploaded only when the scene changes (uploadNeeded). Camera moves then draw from the
// existing buffer without any CPU-to-GPU copy.
void drawBatchesCached(GL2Api& api, GLuint program, GLuint vbo, GLint uMVP,
    const std::vector<VtxBatch>& batches, const std::vector<GLsizei>& firsts,
    const std::vector<Vtx>& packed, bool& uploadNeeded, const float mvp[16], float dpr,
    GLuint previewVbo, GLsizei previewCount) {
    static const float identity[16] = {
        1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1
    };
    api.bindBuffer(GL_ARRAY_BUFFER, vbo);
    if (uploadNeeded) {
        api.bufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(packed.size() * sizeof(Vtx)),
            packed.empty() ? nullptr : packed.data(), GL_DYNAMIC_DRAW);
        uploadNeeded = false;
    }
    api.useProgram(program);
    api.enableVertexAttribArray(0);
    api.enableVertexAttribArray(1);
    api.enable(GL_BLEND);
    api.blendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    api.depthFunc(GL_LEQUAL);
    for (size_t i = 0; i < batches.size(); ++i) {
        const VtxBatch& b = batches[i];
        if (b.previewCache) {
            if (previewCount <= 0 || !previewVbo) continue;
            api.bindBuffer(GL_ARRAY_BUFFER, previewVbo);
            api.uniformMatrix4fv(uMVP, 1, GL_FALSE, mvp);
            api.lineWidth(1.0f);
            api.enable(GL_DEPTH_TEST);
            api.depthMask(GL_TRUE);
            api.vertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(Vtx), (const void*)offsetof(Vtx, x));
            api.vertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(Vtx), (const void*)offsetof(Vtx, r));
            api.drawArrays(GL_TRIANGLES, 0, previewCount);
            api.bindBuffer(GL_ARRAY_BUFFER, vbo);
            continue;
        }
        if (b.v.empty()) continue;
        api.uniformMatrix4fv(uMVP, 1, GL_FALSE, b.screenSpace ? identity : mvp);
        float w = (float)(b.width * dpr);
        if (w < 1.0f) w = 1.0f;
        api.lineWidth(w);
        if (b.depthTest) {
            api.enable(GL_DEPTH_TEST);
            api.depthMask(GL_TRUE);
        } else {
            api.disable(GL_DEPTH_TEST);
            api.depthMask(GL_FALSE);
        }
        api.vertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(Vtx), (const void*)offsetof(Vtx, x));
        api.vertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(Vtx), (const void*)offsetof(Vtx, r));
        api.drawArrays(b.mode, firsts[i], (GLsizei)b.v.size());
    }
    api.depthMask(GL_TRUE);
    api.disable(GL_DEPTH_TEST);
    api.disableVertexAttribArray(0);
    api.disableVertexAttribArray(1);
    api.bindBuffer(GL_ARRAY_BUFFER, 0);
    api.useProgram(0);
}

int firstIndexOfLayer(const std::vector<ss::ToolMove>& moves, int layer) {
    int lo = 0, hi = (int)moves.size();
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (moves[mid].layer < layer) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

// One extrusion move becomes a round solid strand: a full circular/elliptical
// cross-section across the line width and layer height, closed with end caps.
void appendBead(VtxBatch& batch, const ss::SliceResult* preview, const ss::Settings& settings,
    double ls, const ss::Vec3& fwd, const ss::ToolMove& mv, double bright) {
    double dx = mv.to.x - mv.from.x;
    double dy = mv.to.y - mv.from.y;
    double len = std::sqrt(dx * dx + dy * dy);
    if (len < 1e-9) return;
    ss::Vec3 side(-dy / len, dx / len, 0.0);
    const double baseW = std::max(0.05, (double)settings.lineWidth);
    const double outerW = (double)settings.outerWallWidth > 1e-6
        ? (double)settings.outerWallWidth : baseW;
    const double fallbackH = std::max(0.03, (double)settings.layerHeight);
    double w = (mv.feature == ss::Feature::PerimeterOuter ? outerW : baseW) * ls;
    w = std::max(0.05, std::min(w, 4.0));
    double h = fallbackH;
    double zTop = mv.to.z;
    if (preview && mv.layer >= 0 && mv.layer < (int)preview->layers.size()) {
        h = preview->layers[mv.layer].height;
        zTop = preview->layers[mv.layer].z;
    }
    h = std::max(0.02, h);
    // Round strands overlap their neighbors a little in X and Z. The overlap is
    // large enough to close the corners between four neighboring strands, so the
    // object stays sealed and you cannot see through between layers.
    const double rx = w * 0.73;
    const double rz = h * 0.73;
    const double zc = zTop - h * 0.5;
    const int N = 8;
    ss::Vec3 aTop[N + 1], aBot[N + 1], bTop[N + 1], bBot[N + 1];
    for (int k = 0; k <= N; ++k) {
        double u = -1.0 + 2.0 * (double)k / (double)N;
        double off = u * rx;
        double prof = std::sqrt(std::max(0.0, 1.0 - u * u));
        double zt = std::max(0.0, zc + rz * prof);
        double zb = std::max(0.0, zc - rz * prof);
        aTop[k] = ss::Vec3(mv.from.x + side.x * off, mv.from.y + side.y * off, zt);
        aBot[k] = ss::Vec3(mv.from.x + side.x * off, mv.from.y + side.y * off, zb);
        bTop[k] = ss::Vec3(mv.to.x + side.x * off, mv.to.y + side.y * off, zt);
        bBot[k] = ss::Vec3(mv.to.x + side.x * off, mv.to.y + side.y * off, zb);
    }
    QColor c = Viewport::featureColor(mv.feature);
    int r = c.red(), g = c.green(), b = c.blue();
    const ss::Vec3 light = ss::Vec3(0.35, -0.55, 0.76).normalized();
    auto addTri = [&](const ss::Vec3& p0, const ss::Vec3& p1, const ss::Vec3& p2) {
        ss::Vec3 n = (p1 - p0).cross(p2 - p0);
        double nl = n.length();
        double shade = 0.55;
        if (nl > 1e-12) {
            n = n / nl;
            shade = 0.52 + 0.48 * std::abs(n.dot(light));
        }
        shade *= bright;
        pushTri(batch, p0, p1, p2,
            std::min(255, (int)(r * shade)), std::min(255, (int)(g * shade)),
            std::min(255, (int)(b * shade)));
    };
    auto addQuad = [&](const ss::Vec3& p0, const ss::Vec3& p1, const ss::Vec3& p2,
        const ss::Vec3& p3) {
        ss::Vec3 n = (p1 - p0).cross(p2 - p0);
        double nl = n.length();
        double shade = 0.55;
        if (nl > 1e-12) {
            n = n / nl;
            shade = 0.52 + 0.48 * std::abs(n.dot(light));
        }
        shade *= bright;
        int cr = std::min(255, (int)(r * shade));
        int cg = std::min(255, (int)(g * shade));
        int cb = std::min(255, (int)(b * shade));
        pushTri(batch, p0, p1, p2, cr, cg, cb);
        pushTri(batch, p0, p2, p3, cr, cg, cb);
    };
    (void)fwd;
    for (int k = 0; k < N; ++k) {
        addQuad(aTop[k], aTop[k + 1], bTop[k + 1], bTop[k]);
        addQuad(aBot[k], bBot[k], bBot[k + 1], aBot[k + 1]);
    }
    // Round end caps, built as a fan from the center of each ellipse.
    std::vector<ss::Vec3> ringA, ringB;
    ringA.reserve(2 * N);
    ringB.reserve(2 * N);
    for (int k = 0; k <= N; ++k) {
        ringA.push_back(aTop[k]);
        ringB.push_back(bTop[k]);
    }
    for (int k = N - 1; k >= 1; --k) {
        ringA.push_back(aBot[k]);
        ringB.push_back(bBot[k]);
    }
    ss::Vec3 ca(mv.from.x, mv.from.y, std::max(0.0, zc));
    ss::Vec3 cb(mv.to.x, mv.to.y, std::max(0.0, zc));
    const int nr = (int)ringA.size();
    for (int k = 0; k < nr; ++k) {
        int kn = (k + 1) % nr;
        addTri(ca, ringA[k], ringA[kn]);
        addTri(cb, ringB[kn], ringB[k]);
    }
}

// Builds the completed-layers preview geometry once. layerEnds[l] is the vertex count
// after all moves of layers 0..l-1, so any layer range can be drawn from the cache.
void buildPreviewLayerCache(const ss::SliceResult* preview, const ss::Settings& settings,
    double scale, const ss::Vec3& fwd, const bool* featureVisible,
    std::vector<Vtx>& packed, std::vector<GLsizei>& layerEnds) {
    packed.clear();
    layerEnds.clear();
    if (!preview) return;
    int nl = (int)preview->layers.size();
    layerEnds.assign((size_t)nl + 1, 0);
    const auto& moves = preview->moves;
    VtxBatch batch;
    batch.mode = GL_TRIANGLES;
    batch.depthTest = true;
    for (int l = 0; l < nl; ++l) {
        int lo = firstIndexOfLayer(moves, l);
        int hi = firstIndexOfLayer(moves, l + 1);
        batch.v.clear();
        for (int i = lo; i < hi; ++i) {
            const ss::ToolMove& mv = moves[i];
            if (mv.feature == ss::Feature::Travel) continue;
            if (!featureVisible[(int)mv.feature]) continue;
            if (mv.extrusion <= 0.0 && std::abs(mv.from.x - mv.to.x) < 1e-9 &&
                std::abs(mv.from.y - mv.to.y) < 1e-9)
                continue;
            appendBead(batch, preview, settings, scale, fwd, mv, 1.0);
        }
        packed.insert(packed.end(), batch.v.begin(), batch.v.end());
        layerEnds[(size_t)l + 1] = (GLsizei)packed.size();
    }
}

// ---------------------------------------------------------------------------------------
// Offscreen OpenGL 2.0 context (Qt offscreen surface first, EGL surfaceless on Linux)
// ---------------------------------------------------------------------------------------

bool makeOffscreenCurrent(GL2Api& outApi);

struct OffscreenGL {
    bool tried = false;
    bool ok = false;
    bool useQt = false;
    GL2Api api;

    // Qt offscreen surface context
    QOffscreenSurface* qtSurface = nullptr;
    QOpenGLContext* qtCtx = nullptr;

#ifndef _WIN32
    void* eglLib = nullptr;
    void* glLib = nullptr;
    void* eglDisplay = nullptr;
    void* eglSurface = nullptr;
    void* eglContext = nullptr;
    void* (*eglGetProcAddress)(const char*) = nullptr;
    unsigned int (*eglMakeCurrent)(void*, void*, void*, void*) = nullptr;
#endif

    bool init();
};

OffscreenGL& offscreen() {
    static OffscreenGL o;
    if (!o.tried) {
        o.tried = true;
        o.ok = o.init();
    }
    return o;
}

bool OffscreenGL::init() {
    // 1) Qt offscreen surface (works on Windows and on Linux with a display).
    {
        QSurfaceFormat fmt;
        fmt.setVersion(2, 0);
        fmt.setProfile(QSurfaceFormat::NoProfile);
        fmt.setDepthBufferSize(24);
        qtSurface = new QOffscreenSurface();
        qtSurface->setFormat(fmt);
        qtSurface->create();
        qtCtx = new QOpenGLContext();
        qtCtx->setFormat(fmt);
        if (qtSurface->isValid() && qtCtx->create() && qtCtx->makeCurrent(qtSurface)) {
            GL2Api a;
            auto resolve = [this](const char* name) -> void* {
                QFunctionPointer fp = qtCtx->getProcAddress(name);
                void* p = nullptr;
                std::memcpy(&p, &fp, sizeof(p));
                return p;
            };
            if (a.load(resolve)) {
                api = a;
                useQt = true;
                return true;
            }
            qtCtx->doneCurrent();
        }
        delete qtCtx;
        qtCtx = nullptr;
        delete qtSurface;
        qtSurface = nullptr;
    }
#ifndef _WIN32
    // 2) EGL surfaceless (headless Linux, no X server).
    {
        eglLib = dlopen("libEGL.so.1", RTLD_LAZY | RTLD_GLOBAL);
        if (!eglLib) eglLib = dlopen("libEGL.so", RTLD_LAZY | RTLD_GLOBAL);
        if (!eglLib) return false;
        eglGetProcAddress = (void* (*)(const char*))dlsym(eglLib, "eglGetProcAddress");
        void* (*getPlatformDisplay)(unsigned int, void*, const int*) =
            (void* (*)(unsigned int, void*, const int*))dlsym(eglLib, "eglGetPlatformDisplay");
        if (!getPlatformDisplay && eglGetProcAddress) {
            getPlatformDisplay = (void* (*)(unsigned int, void*, const int*))
                eglGetProcAddress("eglGetPlatformDisplayEXT");
        }
        void* (*getDisplay)(void*) = (void* (*)(void*))dlsym(eglLib, "eglGetDisplay");
        unsigned int (*initialize)(void*, int*, int*) =
            (unsigned int (*)(void*, int*, int*))dlsym(eglLib, "eglInitialize");
        unsigned int (*bindAPI)(unsigned int) =
            (unsigned int (*)(unsigned int))dlsym(eglLib, "eglBindAPI");
        unsigned int (*chooseConfig)(void*, const int*, void**, int, int*) =
            (unsigned int (*)(void*, const int*, void**, int, int*))dlsym(eglLib, "eglChooseConfig");
        void* (*createPbuffer)(void*, void*, const int*) =
            (void* (*)(void*, void*, const int*))dlsym(eglLib, "eglCreatePbufferSurface");
        void* (*createContext)(void*, void*, void*, const int*) =
            (void* (*)(void*, void*, void*, const int*))dlsym(eglLib, "eglCreateContext");
        eglMakeCurrent = (unsigned int (*)(void*, void*, void*, void*))dlsym(eglLib, "eglMakeCurrent");
        if (!getPlatformDisplay || !initialize || !bindAPI || !chooseConfig || !createPbuffer ||
            !createContext || !eglMakeCurrent || !eglGetProcAddress) {
            return false;
        }

        // EGL_PLATFORM_SURFACELESS_MESA = 0x31DD
        void* dpy = getPlatformDisplay(0x31DD, nullptr, nullptr);
        if (!dpy && getDisplay) dpy = getDisplay(nullptr);
        if (!dpy) return false;
        int maj = 0, min = 0;
        if (!initialize(dpy, &maj, &min)) return false;
        if (!bindAPI(0x30A2 /* EGL_OPENGL_API */)) return false;
        const int cfgAttr[] = {
            0x3033 /* EGL_SURFACE_TYPE */, 0x0001 /* EGL_PBUFFER_BIT */,
            0x3040 /* EGL_RENDERABLE_TYPE */, 0x0008 /* EGL_OPENGL_BIT */,
            0x3024 /* EGL_RED_SIZE */, 8,
            0x3023 /* EGL_GREEN_SIZE */, 8,
            0x3022 /* EGL_BLUE_SIZE */, 8,
            0x3025 /* EGL_DEPTH_SIZE */, 24,
            0x3038 /* EGL_NONE */
        };
        void* cfg = nullptr;
        int numCfg = 0;
        if (!chooseConfig(dpy, cfgAttr, &cfg, 1, &numCfg) || numCfg < 1) return false;
        const int pbAttr[] = { 0x3057 /* EGL_WIDTH */, 1, 0x3056 /* EGL_HEIGHT */, 1, 0x3038 };
        void* surf = createPbuffer(dpy, cfg, pbAttr);
        if (!surf) return false;
        const int ctxAttr[] = {
            0x3098 /* EGL_CONTEXT_MAJOR_VERSION */, 2,
            0x30FB /* EGL_CONTEXT_MINOR_VERSION */, 0,
            0x3038
        };
        void* ctx = createContext(dpy, cfg, nullptr, ctxAttr);
        if (!ctx) return false;
        if (!eglMakeCurrent(dpy, surf, surf, ctx)) return false;
        eglDisplay = dpy;
        eglSurface = surf;
        eglContext = ctx;

        glLib = dlopen("libGL.so.1", RTLD_LAZY | RTLD_GLOBAL);
        GL2Api a;
        auto resolve = [this](const char* name) -> void* {
            void* p = eglGetProcAddress(name);
            if (!p && glLib) p = dlsym(glLib, name);
            return p;
        };
        if (a.load(resolve)) {
            api = a;
            return true;
        }
    }
#endif
    return false;
}

bool makeOffscreenCurrent(GL2Api& outApi) {
    OffscreenGL& o = offscreen();
    if (!o.ok) return false;
#ifndef _WIN32
    if (o.eglContext && o.eglMakeCurrent) {
        if (!o.eglMakeCurrent(o.eglDisplay, o.eglSurface, o.eglSurface, o.eglContext)) return false;
    }
#endif
    if (o.useQt && o.qtCtx && o.qtSurface) {
        if (QOpenGLContext::currentContext() != o.qtCtx) {
            if (!o.qtCtx->makeCurrent(o.qtSurface)) return false;
        }
    }
    outApi = o.api;
    return outApi.valid;
}

} // namespace

// ---------------------------------------------------------------------------------------
// Viewport GL resources
// ---------------------------------------------------------------------------------------

struct Viewport::GLCtx {
    GL2Api api;
    GLuint program = 0;
    GLuint vbo = 0;
    GLuint previewVbo = 0;
    GLint uMVP = -1;
    bool resources = false;
    std::vector<VtxBatch> batches;
    std::vector<Vtx> packed;
    std::vector<GLsizei> firsts;
    bool uploadNeeded = true;
    // Completed-layers toolpath cache: built once per slice/visibility/scale change.
    bool previewCacheDirty = true;
    std::vector<GLsizei> previewLayerEnds;
    GLsizei previewDrawCount = 0;
};

// Inner QOpenGLWidget that hosts the OpenGL 2.0 context on desktop platforms. Mouse and
// keyboard input pass through to the parent Viewport, which owns all camera and tool logic.
class Viewport::GLView : public QOpenGLWidget {
public:
    explicit GLView(Viewport* owner) : QOpenGLWidget(owner), owner_(owner) {
        QSurfaceFormat fmt = format();
        fmt.setVersion(2, 0);
        fmt.setProfile(QSurfaceFormat::NoProfile);
        fmt.setDepthBufferSize(24);
        setFormat(fmt);
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::ArrowCursor);
    }
    Viewport* owner() const { return owner_; }

protected:
    void initializeGL() override { owner_->initGLWidget(); }
    void paintGL() override { owner_->paintGLWidget(); }
    void resizeGL(int w, int h) override { owner_->resizeGLWidget(w, h); }

private:
    Viewport* owner_;
};

Viewport::Viewport(QWidget* parent) : QWidget(parent) {
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(300, 220);
    setCursor(Qt::ArrowCursor);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    // Show all feature types by default (travel moves stay off), like Simplify3D.
    for (int i = 0; i < ss::FEATURE_COUNT; ++i) featureVisible_[i] = i != (int)ss::Feature::Travel;
    updateCameraBasis();

    // QOpenGLWidget needs a real windowing system. On the headless/offscreen platform the
    // viewport paints an OpenGL 2.0 image rendered through the offscreen context instead.
    const QString plat = QGuiApplication::platformName();
    const bool canGL = plat != QStringLiteral("offscreen") && plat != QStringLiteral("minimal") &&
        plat != QStringLiteral("minimalegl") && plat != QStringLiteral("vnc") &&
        plat != QStringLiteral("linuxfb");
    if (canGL) {
        glView_ = new GLView(this);
        glView_->setGeometry(rect());
        glView_->lower();
    }
}

Viewport::~Viewport() {
    if (glctx_ && glctx_->resources && glView_) {
        glView_->makeCurrent();
        if (glctx_->vbo) glctx_->api.deleteBuffers(1, &glctx_->vbo);
        if (glctx_->previewVbo) glctx_->api.deleteBuffers(1, &glctx_->previewVbo);
        glView_->doneCurrent();
    }
}

void Viewport::paintEvent(QPaintEvent*) {
    if (glView_) return;
    QImage img = renderOffscreenGL(width(), height(), devicePixelRatioF());
    if (img.isNull()) {
        QPainter p(this);
        p.fillRect(rect(), QColor(18, 20, 26));
        return;
    }
    QPainter p(this);
    p.drawImage(QPoint(0, 0), img);
}

void Viewport::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    if (glView_) glView_->setGeometry(rect());
    viewW_ = width();
    viewH_ = height();
    dirty_ = true;
    redraw();
}

QColor Viewport::featureColor(ss::Feature f) {
    switch (f) {
        case ss::Feature::Travel: return QColor(150, 156, 166);
        case ss::Feature::Skirt: return QColor(46, 196, 182);
        case ss::Feature::Brim: return QColor(27, 153, 139);
        case ss::Feature::PerimeterOuter: return QColor(255, 122, 24);
        case ss::Feature::PerimeterInner: return QColor(255, 190, 70);
        case ss::Feature::SolidInfill: return QColor(226, 70, 70);
        case ss::Feature::Infill: return QColor(240, 208, 70);
        case ss::Feature::Bridge: return QColor(70, 140, 255);
        case ss::Feature::Support: return QColor(150, 125, 255);
        case ss::Feature::SupportInterface: return QColor(185, 160, 255);
        case ss::Feature::GapFill: return QColor(90, 220, 160);
        case ss::Feature::Ironing: return QColor(120, 190, 235);
        case ss::Feature::PrimeTower: return QColor(200, 120, 255);
        default: return QColor(230, 230, 230);
    }
}

void Viewport::markDirty() {
    dirty_ = true;
    redraw();
}

void Viewport::redraw() {
    if (glView_) glView_->update();
    update();
}

void Viewport::refresh() { markDirty(); }

void Viewport::setObjects(std::vector<ss::SceneObject>* objects) {
    objects_ = objects;
    markDirty();
}

void Viewport::setBed(ss::Vec3 bed) {
    bed_ = bed;
    markDirty();
}

void Viewport::setSelected(int index) {
    if (selected_ != index) {
        selected_ = index;
        markDirty();
    }
}

void Viewport::setTool(ViewTool t) {
    tool_ = t;
    if (t == ViewTool::Move) setCursor(Qt::PointingHandCursor);
    else if (t == ViewTool::Measure || t == ViewTool::PaintSupport || t == ViewTool::PaintSeam ||
             t == ViewTool::PaintMaterial) setCursor(Qt::CrossCursor);
    else setCursor(Qt::ArrowCursor);
    if (glView_) glView_->setCursor(cursor());
    redraw();
}

void Viewport::setToolhead(bool visible, const ss::Vec3& pos) {
    if (toolheadVisible_ == visible && (!visible || (toolheadPos_ - pos).lengthSq() < 1e-12)) return;
    toolheadVisible_ = visible;
    toolheadPos_ = pos;
    markDirty();
}

void Viewport::setOverhangHeat(bool on, double thresholdAngleDeg) {
    overhangHeat_ = on;
    heatAngle_ = ss::Math::clamp(thresholdAngleDeg, 1.0, 89.0);
    markDirty();
}

void Viewport::setMode(ViewMode m) {
    mode_ = m;
    markDirty();
}

void Viewport::setPreview(const ss::SliceResult* result, const ss::Settings& settings) {
    preview_ = result;
    previewSettings_ = settings.clone();
    currentLayer_ = -1;
    moveLimit_ = -1;
    lastLayerCount_ = result ? (int)result->layers.size() : -1;
    lastMoveCount_ = result ? (int)result->moves.size() : -1;
    previewCacheDirty_ = true;
    markDirty();
}

void Viewport::clearPreview() {
    preview_ = nullptr;
    currentLayer_ = -1;
    moveLimit_ = -1;
    previewCacheDirty_ = true;
    markDirty();
}

void Viewport::setCurrentLayer(int layer, int moveLimit) {
    currentLayer_ = layer;
    moveLimit_ = moveLimit;
    markDirty();
}

void Viewport::setShowModelInPreview(bool v) {
    showModelInPreview_ = v;
    markDirty();
}

void Viewport::setLayerLineScale(double scale) {
    double s = ss::Math::clamp(scale, 0.4, 5.0);
    if (std::abs(layerLineScale_ - s) < 1e-9) return;
    layerLineScale_ = s;
    previewCacheDirty_ = true;
    markDirty();
}

void Viewport::setFeatureVisible(ss::Feature f, bool v) {
    int i = (int)f;
    if (i < 0 || i >= ss::FEATURE_COUNT) return;
    if (featureVisible_[i] == v) return;
    featureVisible_[i] = v;
    previewCacheDirty_ = true;
    markDirty();
}

void Viewport::clearMeasure() {
    measure_.clear();
    if (measureChanged) measureChanged(QString());
    redraw();
}

void Viewport::resetView() {
    target_ = ss::Vec3(-bed_.x * 0.05, 0, std::min(bed_.z * 0.12, 45.0));
    yaw_ = -55.0;
    pitch_ = 27.0;
    distance_ = std::max(bed_.x, bed_.y) * 1.75 + 40.0;
    updateCameraBasis();
    redraw();
}

void Viewport::frameBounds(const ss::Aabb& b) {
    if (!b.valid()) return;
    target_ = b.center();
    ss::Vec3 s = b.size();
    double r = std::max(s.x, std::max(s.y, s.z));
    distance_ = std::max(40.0, r * 2.3 + 50.0);
    updateCameraBasis();
    redraw();
}

void Viewport::viewIso() { yaw_ = -55.0; pitch_ = 28.0; updateCameraBasis(); redraw(); }
void Viewport::viewTop() { yaw_ = -90.0; pitch_ = 89.0; updateCameraBasis(); redraw(); }
void Viewport::viewFront() { yaw_ = -90.0; pitch_ = 2.0; updateCameraBasis(); redraw(); }
void Viewport::viewRight() { yaw_ = 0.0; pitch_ = 2.0; updateCameraBasis(); redraw(); }

void Viewport::updateCameraBasis() {
    double yaw = yaw_ * ss::Math::PI / 180.0;
    double pitch = pitch_ * ss::Math::PI / 180.0;
    pitch = ss::Math::clamp(pitch, -1.5, 1.5533);
    ss::Vec3 dir(std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch));
    eye_ = target_ + dir * distance_;
    fwd_ = (target_ - eye_).normalized();
    ss::Vec3 up(0, 0, 1);
    if (std::abs(fwd_.dot(up)) > 0.999) up = ss::Vec3(0, 1, 0);
    right_ = fwd_.cross(up).normalized();
    up_ = right_.cross(fwd_).normalized();
}

bool Viewport::projectWith(const ss::Vec3& world, double w, double h, QPointF& screen) const {
    if (w < 1.0 || h < 1.0) return false;
    ss::Vec3 d = world - eye_;
    double xc = d.dot(right_), yc = d.dot(up_), zc = d.dot(fwd_);
    if (zc < 0.1) return false;
    double focal = h / (2.0 * std::tan(kFov * ss::Math::PI / 360.0));
    screen = QPointF(w * 0.5 + focal * xc / zc, h * 0.5 - focal * yc / zc);
    return true;
}

bool Viewport::project(const ss::Vec3& world, QPointF& screen) const {
    double w = viewW_ > 0 ? viewW_ : (double)width();
    double h = viewH_ > 0 ? viewH_ : (double)height();
    return projectWith(world, w, h, screen);
}

void Viewport::computeViewProj(float out[16], double w, double h) const {
    if (w < 1.0) w = 1.0;
    if (h < 1.0) h = 1.0;
    const double nearZ = 0.5, farZ = 20000.0;
    const double t = std::tan(kFov * ss::Math::PI / 360.0);
    const double aspect = w / h;
    double P[4][4] = {};
    P[0][0] = 1.0 / (aspect * t);
    P[1][1] = 1.0 / t;
    P[2][2] = -(farZ + nearZ) / (farZ - nearZ);
    P[2][3] = -2.0 * farZ * nearZ / (farZ - nearZ);
    P[3][2] = -1.0;

    double V[4][4] = {};
    V[0][0] = right_.x; V[0][1] = right_.y; V[0][2] = right_.z; V[0][3] = -right_.dot(eye_);
    V[1][0] = up_.x;    V[1][1] = up_.y;    V[1][2] = up_.z;    V[1][3] = -up_.dot(eye_);
    V[2][0] = -fwd_.x;  V[2][1] = -fwd_.y;  V[2][2] = -fwd_.z;  V[2][3] = fwd_.dot(eye_);
    V[3][3] = 1.0;

    // Column-major result (P * V).
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 4; ++r) {
            double s = 0;
            for (int k = 0; k < 4; ++k) s += P[r][k] * V[k][c];
            out[c * 4 + r] = (float)s;
        }
    }
}

void Viewport::buildBatches(std::vector<VtxBatch>& out, bool includeCompleted) const {
    out.clear();
    const double w = viewW_ > 0 ? viewW_ : (double)width();
    const double h = viewH_ > 0 ? viewH_ : (double)height();
    const double worldPerPx = (2.0 * distance_ * std::tan(kFov * ss::Math::PI / 360.0)) / std::max(1.0, h);

    // 1. Background gradient (draws in clip space, no depth).
    {
        VtxBatch bg;
        bg.mode = GL_TRIANGLES;
        bg.width = 1.0f;
        bg.depthTest = false;
        bg.screenSpace = true;
        auto push = [&bg](float x, float y, int r, int g, int b) {
            Vtx v;
            v.x = x; v.y = y; v.z = 0;
            v.r = r / 255.0f; v.g = g / 255.0f; v.b = b / 255.0f; v.a = 1.0f;
            bg.v.push_back(v);
        };
        const int tr = 30, tg = 34, tb = 42;
        const int br = 18, bgc = 20, bb = 26;
        push(-1, -1, br, bgc, bb);
        push(1, -1, br, bgc, bb);
        push(1, 1, tr, tg, tb);
        push(-1, -1, br, bgc, bb);
        push(1, 1, tr, tg, tb);
        push(-1, 1, tr, tg, tb);
        out.push_back(std::move(bg));
    }

    // 2. Bed plate, grid, border, axes.
    {
        const double hx = bed_.x * 0.5, hy = bed_.y * 0.5;
        ss::Vec3 c0(-hx, -hy, 0), c1(hx, -hy, 0), c2(hx, hy, 0), c3(-hx, hy, 0);
        VtxBatch plate;
        plate.mode = GL_TRIANGLES;
        plate.width = 1.0f;
        plate.depthTest = false;
        pushTri(plate, c0, c1, c2, 40, 46, 58, 210);
        pushTri(plate, c0, c2, c3, 40, 46, 58, 210);
        out.push_back(std::move(plate));

        VtxBatch grid;
        grid.mode = GL_LINES;
        grid.width = 1.0f;
        grid.depthTest = false;
        const double step = 10.0;
        for (double x = -hx; x <= hx + 1e-6; x += step)
            pushSeg(grid, ss::Vec3(x, -hy, 0), ss::Vec3(x, hy, 0), 74, 84, 102, 150);
        for (double y = -hy; y <= hy + 1e-6; y += step)
            pushSeg(grid, ss::Vec3(-hx, y, 0), ss::Vec3(hx, y, 0), 74, 84, 102, 150);
        out.push_back(std::move(grid));

        VtxBatch border;
        border.mode = GL_LINES;
        border.width = 2.0f;
        border.depthTest = false;
        pushSeg(border, c0, c1, 120, 170, 255);
        pushSeg(border, c1, c2, 120, 170, 255);
        pushSeg(border, c2, c3, 120, 170, 255);
        pushSeg(border, c3, c0, 120, 170, 255);
        out.push_back(std::move(border));

        VtxBatch axes;
        axes.mode = GL_LINES;
        axes.width = 2.0f;
        axes.depthTest = false;
        // Printer origin: X0 Y0 at the bottom-left (front-left) corner of the bed.
        ss::Vec3 o(-hx, -hy, 0);
        pushSeg(axes, o, ss::Vec3(o.x + 30, o.y, 0), 255, 90, 90);
        pushSeg(axes, o, ss::Vec3(o.x, o.y + 30, 0), 90, 220, 120);
        pushSeg(axes, o, ss::Vec3(o.x, o.y, 30), 90, 150, 255);
        out.push_back(std::move(axes));
    }

    // 3. Models (flat shaded triangles) and the selected bounding box.
    if ((mode_ == ViewMode::Prepare || showModelInPreview_) && objects_) {
        VtxBatch tris;
        tris.mode = GL_TRIANGLES;
        tris.width = 1.0f;
        tris.depthTest = true;
        ss::Vec3 light = ss::Vec3(0.35, -0.55, 0.76).normalized();
        const double cosT = std::cos(heatAngle_ * ss::Math::PI / 180.0);
        for (int oi = 0; oi < (int)objects_->size(); ++oi) {
            const ss::SceneObject& o = (*objects_)[oi];
            if (!o.visible || o.mesh.empty()) continue;
            ss::Mat4 m = o.matrix();
            bool mirrored = m.determinant3() < 0;
            int br = o.color.r, bg = o.color.g, bb = o.color.b;
            if (oi == selected_) { br = 255; bg = 160; bb = 70; }
            const auto& verts = o.mesh.vertices;
            for (const ss::Triangle& t : o.mesh.triangles) {
                ss::Vec3 a = m.apply(verts[t.a]);
                ss::Vec3 b = m.apply(verts[t.b]);
                ss::Vec3 c = m.apply(verts[t.c]);
                ss::Vec3 n = (b - a).cross(c - a);
                double nl = n.length();
                if (nl < 1e-14) continue;
                n = n / nl;
                if (mirrored) n = -n;
                double diff = std::abs(n.dot(light));
                double shade = 0.32 + 0.68 * diff;
                int cr, cg, cb;
                if (overhangHeat_) {
                    if (n.z <= -cosT - 1e-9) {
                        double sev = ss::Math::clamp((-n.z - cosT) / std::max(1e-6, 1.0 - cosT), 0.0, 1.0);
                        int hr = 255;
                        int hg = (int)(170 - 150 * sev);
                        int hb = (int)(40 - 30 * sev);
                        cr = (int)(hr * (0.55 + 0.45 * shade));
                        cg = (int)(hg * (0.55 + 0.45 * shade));
                        cb = (int)(hb * (0.55 + 0.45 * shade));
                    } else if (n.z < 0.0) {
                        cr = 120; cg = 90; cb = 60;
                    } else {
                        int g = (int)(70 + 90 * shade);
                        cr = g; cg = g; cb = g + 12;
                    }
                } else {
                    cr = (int)(br * shade);
                    cg = (int)(bg * shade);
                    cb = (int)(bb * shade);
                }
                pushTri(tris, a, b, c, cr, cg, cb);
            }
        }
        if (!tris.v.empty()) out.push_back(std::move(tris));

        if (selected_ >= 0 && selected_ < (int)objects_->size()) {
            const ss::SceneObject& o = (*objects_)[selected_];
            if (o.visible) {
                ss::Aabb b = o.worldBounds();
                if (b.valid()) {
                    ss::Vec3 cs[8] = {
                        ss::Vec3(b.min.x, b.min.y, b.min.z), ss::Vec3(b.max.x, b.min.y, b.min.z),
                        ss::Vec3(b.max.x, b.max.y, b.min.z), ss::Vec3(b.min.x, b.max.y, b.min.z),
                        ss::Vec3(b.min.x, b.min.y, b.max.z), ss::Vec3(b.max.x, b.min.y, b.max.z),
                        ss::Vec3(b.max.x, b.max.y, b.max.z), ss::Vec3(b.min.x, b.max.y, b.max.z)
                    };
                    static const int edges[12][2] = {
                        {0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6}, {6, 7}, {7, 4},
                        {0, 4}, {1, 5}, {2, 6}, {3, 7}
                    };
                    VtxBatch box;
                    box.mode = GL_LINES;
                    box.width = 1.4f;
                    box.depthTest = false;
                    const double dashOn = 4.0 * worldPerPx;
                    const double dashOff = 3.0 * worldPerPx;
                    for (const auto& e : edges) {
                        ss::Vec3 p1 = cs[e[0]], p2 = cs[e[1]];
                        ss::Vec3 d = p2 - p1;
                        double len = d.length();
                        if (len < 1e-9) continue;
                        ss::Vec3 dir = d / len;
                        double t = 0;
                        while (t < len) {
                            double te = std::min(len, t + dashOn);
                            pushSeg(box, p1 + dir * t, p1 + dir * te, 255, 190, 90);
                            t = te + dashOff;
                        }
                    }
                    if (!box.v.empty()) out.push_back(std::move(box));
                }
            }
        }
    }

    // 4. Toolpath preview.
    if (mode_ == ViewMode::Preview && preview_ && !preview_->moves.empty()) {
        const auto& moves = preview_->moves;
        const int n = (int)moves.size();
        const bool hasCurrent = currentLayer_ >= 0;
        int curStart = n, curEnd = n;
        if (hasCurrent) {
            curStart = firstIndexOfLayer(moves, currentLayer_);
            curEnd = firstIndexOfLayer(moves, currentLayer_ + 1);
        }
        int curLimit = moveLimit_ >= 0 ? std::min(curEnd, curStart + moveLimit_) : curEnd;
        int lower = hasCurrent ? std::min(currentLayer_, (int)preview_->layers.size()) : (int)preview_->layers.size();

        VtxBatch bSolid, bTravel, bEmph;
        const float ls = (float)layerLineScale_;
        const float travelPx = 1.6f * ls;
        // Extruded moves are solid 3D strands with their real line width and layer height,
        // depth tested and shaded, so stacked layers look like a solid printed object.
        bSolid.mode = GL_TRIANGLES; bSolid.width = 1.0f; bSolid.depthTest = true;
        bTravel.mode = GL_TRIANGLES; bTravel.width = 1.0f; bTravel.depthTest = false;
        bEmph.mode = GL_TRIANGLES; bEmph.width = 1.0f; bEmph.depthTest = true;
        auto pushThick = [&](VtxBatch& batch, const ss::Vec3& a, const ss::Vec3& b, float px, int r, int g, int bl) {
            ss::Vec3 d = b - a;
            double len = d.length();
            if (len < 1e-9) return;
            d = d / len;
            ss::Vec3 side = d.cross(fwd_);
            if (side.lengthSq() < 1e-12) side = right_;
            ss::Vec3 s = side.normalized();
            const double da = std::max(0.05, (a - eye_).dot(fwd_));
            const double db = std::max(0.05, (b - eye_).dot(fwd_));
            const double ha = (px * 0.5) * worldPerPx * (da / std::max(1e-6, distance_));
            const double hb = (px * 0.5) * worldPerPx * (db / std::max(1e-6, distance_));
            ss::Vec3 a1 = a + s * ha, a2 = a - s * ha;
            ss::Vec3 b1 = b + s * hb, b2 = b - s * hb;
            pushTri(batch, a1, b1, b2, r, g, bl);
            pushTri(batch, a1, b2, a2, r, g, bl);
        };

        auto colorOf = [](ss::Feature f, int& r, int& g, int& b) {
            QColor c = Viewport::featureColor(f);
            r = c.red(); g = c.green(); b = c.blue();
        };
        auto usable = [this](const ss::ToolMove& mv) {
            if (!featureVisible_[(int)mv.feature]) return false;
            if (mv.extrusion <= 0.0 && std::abs(mv.from.x - mv.to.x) < 1e-9 &&
                std::abs(mv.from.y - mv.to.y) < 1e-9)
                return false; // pure retract / Z move
            return true;
        };

        // Completed layers below the current one (no travels). In the live viewport they
        // come from a GPU cache built once per slice; offscreen rendering builds them here.
        if (includeCompleted) {
            for (int l = 0; l < lower; ++l) {
                int lo = firstIndexOfLayer(moves, l);
                int hi = firstIndexOfLayer(moves, l + 1);
                for (int i = lo; i < hi; ++i) {
                    const ss::ToolMove& mv = moves[i];
                    if (mv.feature == ss::Feature::Travel) continue;
                    if (!usable(mv)) continue;
                    appendBead(bSolid, preview_, previewSettings_, layerLineScale_, fwd_, mv, 1.0);
                }
            }
        } else {
            VtxBatch cacheMarker;
            cacheMarker.previewCache = true;
            out.push_back(std::move(cacheMarker));
        }

        // Current layer: travels first (dashed), then its extrusions highlighted on top.
        const double dashOn = 2.0 * worldPerPx;
        const double dashOff = 2.0 * worldPerPx;
        for (int i = curStart; i < curLimit; ++i) {
            const ss::ToolMove& mv = moves[i];
            if (mv.feature != ss::Feature::Travel) continue;
            if (!featureVisible_[(int)ss::Feature::Travel]) continue;
            ss::Vec3 d = mv.to - mv.from;
            double len = d.length();
            if (len < 1e-9) continue;
            ss::Vec3 dir = d / len;
            int r, g, b;
            colorOf(mv.feature, r, g, b);
            double t = 0;
            while (t < len) {
                double te = std::min(len, t + dashOn);
                pushThick(bTravel, mv.from + dir * t, mv.from + dir * te, travelPx, r, g, b);
                t = te + dashOff;
            }
        }
        for (int i = curStart; i < curLimit; ++i) {
            const ss::ToolMove& mv = moves[i];
            if (mv.feature == ss::Feature::Travel) continue;
            if (!usable(mv)) continue;
            appendBead(bEmph, preview_, previewSettings_, layerLineScale_, fwd_, mv, 1.14);
        }
        if (!bSolid.v.empty()) out.push_back(std::move(bSolid));
        if (!bTravel.v.empty()) out.push_back(std::move(bTravel));
        if (!bEmph.v.empty()) out.push_back(std::move(bEmph));
    }

    // 5. Machine simulation toolhead marker.
    if (mode_ == ViewMode::Preview && toolheadVisible_) {
        VtxBatch th;
        th.mode = GL_LINES;
        th.width = 2.0f;
        th.depthTest = false;
        const ss::Vec3 p = toolheadPos_;
        pushSeg(th, p + ss::Vec3(-1.8, 0, 0), p + ss::Vec3(1.8, 0, 0), 255, 255, 255);
        pushSeg(th, p + ss::Vec3(0, -1.8, 0), p + ss::Vec3(0, 1.8, 0), 255, 255, 255);
        pushSeg(th, p + ss::Vec3(0, 0, -1.8), p + ss::Vec3(0, 0, 1.8), 255, 255, 255);
        pushSeg(th, p, p + ss::Vec3(0, 0, 6), 255, 90, 90);
        if (!th.v.empty()) out.push_back(std::move(th));
    }
}

// ---------------------------------------------------------------------------------------
// OpenGL 2.0 widget rendering
// ---------------------------------------------------------------------------------------

void Viewport::initGLWidget() {
    glctx_ = std::make_unique<GLCtx>();
    updateCameraBasis();
    auto resolve = [](const char* name) -> void* {
        QOpenGLContext* ctx = QOpenGLContext::currentContext();
        if (!ctx) return nullptr;
        QFunctionPointer fp = ctx->getProcAddress(name);
        void* p = nullptr;
        std::memcpy(&p, &fp, sizeof(p));
        return p;
    };
    glctx_->api.load(resolve);
    if (glctx_->api.valid) {
        glctx_->resources = initGLResources(glctx_->api, glctx_->program, glctx_->vbo, glctx_->uMVP);
    }
    viewW_ = width();
    viewH_ = height();
}

void Viewport::resizeGLWidget(int, int) {
    viewW_ = width();
    viewH_ = height();
    dirty_ = true;
    redraw();
}

void Viewport::paintGLWidget() {
    if (!glctx_ || !glctx_->api.valid || !glctx_->resources || !glView_) return;
    GL2Api& api = glctx_->api;
    const double dpr = devicePixelRatioF();
    const int fbW = std::max(1, (int)(width() * dpr));
    const int fbH = std::max(1, (int)(height() * dpr));
    viewW_ = width();
    viewH_ = height();
    updateCameraBasis();

    if (previewCacheDirty_) {
        glctx_->previewCacheDirty = true;
        previewCacheDirty_ = false;
    }
    if (glctx_->previewCacheDirty) {
        if (!glctx_->previewVbo) api.genBuffers(1, &glctx_->previewVbo);
        std::vector<Vtx> cacheVerts;
        buildPreviewLayerCache(preview_, previewSettings_, layerLineScale_, fwd_, featureVisible_,
            cacheVerts, glctx_->previewLayerEnds);
        if (glctx_->previewVbo) {
            api.bindBuffer(GL_ARRAY_BUFFER, glctx_->previewVbo);
            api.bufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(cacheVerts.size() * sizeof(Vtx)),
                cacheVerts.empty() ? nullptr : cacheVerts.data(), GL_DYNAMIC_DRAW);
            api.bindBuffer(GL_ARRAY_BUFFER, 0);
        }
        glctx_->previewCacheDirty = false;
    }

    if (dirty_) {
        buildBatches(glctx_->batches, false);
        glctx_->packed.clear();
        glctx_->firsts.clear();
        for (const VtxBatch& b : glctx_->batches) {
            if (b.previewCache) {
                glctx_->firsts.push_back(0);
                continue;
            }
            glctx_->firsts.push_back((GLsizei)glctx_->packed.size());
            glctx_->packed.insert(glctx_->packed.end(), b.v.begin(), b.v.end());
        }
        glctx_->uploadNeeded = true;
        dirty_ = false;
    }

    int completedLayers = 0;
    if (preview_ && currentLayer_ >= 0) {
        completedLayers = std::min(currentLayer_, (int)preview_->layers.size());
    } else if (preview_) {
        completedLayers = (int)preview_->layers.size();
    }
    glctx_->previewDrawCount = 0;
    if (completedLayers > 0 && completedLayers < (int)glctx_->previewLayerEnds.size())
        glctx_->previewDrawCount = glctx_->previewLayerEnds[(size_t)completedLayers];

    float mvp[16];
    computeViewProj(mvp, width(), height());

    // QPainter and raw OpenGL 2.0 calls must be separated with beginNativePainting() /
    // endNativePainting() so the paint engine keeps its state.
    QPainter p(glView_);
    p.beginNativePainting();
    api.viewport(0, 0, fbW, fbH);
    api.clearColor(18 / 255.0f, 20 / 255.0f, 26 / 255.0f, 1.0f);
    api.depthMask(GL_TRUE);
    api.clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    drawBatchesCached(api, glctx_->program, glctx_->vbo, glctx_->uMVP, glctx_->batches,
        glctx_->firsts, glctx_->packed, glctx_->uploadNeeded, mvp, (float)dpr,
        glctx_->previewVbo, glctx_->previewDrawCount);
    p.endNativePainting();
    p.setRenderHint(QPainter::Antialiasing, true);
    paintOverlay(p, width(), height());
    p.end();
}

// ---------------------------------------------------------------------------------------
// Overlay: HUD badge, hints, axis letters, measure label
// ---------------------------------------------------------------------------------------

void Viewport::paintOverlay(QPainter& p, int w, int h) const {
    const double savedW = viewW_, savedH = viewH_;
    viewW_ = w;
    viewH_ = h;

    // Axis letters at the bed bottom-left corner (printer X0 Y0), X red, Y green, Z blue.
    const double hx = bed_.x * 0.5, hy = bed_.y * 0.5;
    struct Axis { ss::Vec3 v; QColor c; QString name; };
    const Axis axes[3] = {
        { ss::Vec3(-hx + 30, -hy, 0), QColor(255, 90, 90), QStringLiteral("X") },
        { ss::Vec3(-hx, -hy + 30, 0), QColor(90, 220, 120), QStringLiteral("Y") },
        { ss::Vec3(-hx, -hy, 30), QColor(90, 150, 255), QStringLiteral("Z") }
    };
    QFont f = p.font();
    f.setPixelSize(12);
    f.setBold(false);
    p.setFont(f);
    for (const Axis& ax : axes) {
        QPointF s;
        if (projectWith(ax.v, w, h, s)) {
            p.setPen(ax.c);
            p.drawText(QPointF(s.x() + 4, s.y() - 16), ax.name);
        }
    }

    // Measure points and distance label.
    if (!measure_.empty()) {
        QColor cyan(80, 230, 255);
        QPen pen(cyan, 2.0);
        std::vector<QPointF> pts;
        for (const ss::Vec3& m : measure_) {
            QPointF s;
            if (projectWith(m, w, h, s)) pts.push_back(s);
        }
        if (!pts.empty()) {
            p.setPen(pen);
            p.setBrush(measure_.size() >= 2 ? QBrush(Qt::NoBrush) : QBrush(cyan));
            p.drawEllipse(pts[0], 4.0, 4.0);
        }
        if (pts.size() == 2) {
            p.setBrush(Qt::NoBrush);
            p.setPen(pen);
            p.drawEllipse(pts[1], 4.0, 4.0);
            p.drawLine(pts[0], pts[1]);
            double d = (measure_[1] - measure_[0]).length();
            QString label = QString::number(d, 'f', 2) + QStringLiteral(" mm");
            QFont lf = p.font();
            lf.setPixelSize(12);
            p.setFont(lf);
            QFontMetrics fm(lf);
            double tw = fm.horizontalAdvance(label) + 12;
            double th = fm.height() + 6;
            QPointF mid((pts[0].x() + pts[1].x()) * 0.5, (pts[0].y() + pts[1].y()) * 0.5 - 14.0);
            QRectF r(mid.x() - tw * 0.5, mid.y() - th * 0.5, tw, th);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(15, 20, 28, 220));
            p.drawRoundedRect(r, 4, 4);
            p.setPen(cyan);
            p.drawText(QRectF(r.x() + 6, r.y() + 3, tw - 12, th - 6), Qt::AlignCenter, label);
        }
    }

    // Support paint marks and the brush cursor on the model or build plate.
    if (mode_ == ViewMode::Prepare && objects_) {
        QFont pinFont = p.font();
        pinFont.setPixelSize(9);
        pinFont.setBold(true);
        for (const auto& o : *objects_) {
            if (o.supportPaints.empty()) continue;
            ss::Mat4 m = o.matrix();
            for (const auto& sp : o.supportPaints) {
                const bool hasZ = sp.zs.size() == sp.points.size();
                QPointF lastPin(-1e9, -1e9);
                for (size_t i = 0; i < sp.points.size(); ++i) {
                    double z = (hasZ && sp.zs[i] >= -0.5) ? sp.zs[i] : 0.0;
                    ss::Vec3 wp = m.apply(ss::Vec3(sp.points[i].x, sp.points[i].y, z));
                    QPointF s;
                    if (!projectWith(wp, w, h, s)) continue;
                    QPointF s2;
                    double rpx = 4.0;
                    if (projectWith(wp + right_ * std::max(0.3, sp.radius), w, h, s2)) {
                        double dx = s2.x() - s.x(), dy = s2.y() - s.y();
                        rpx = std::max(2.0, std::sqrt(dx * dx + dy * dy));
                    }
                    QColor c = sp.blocker ? QColor(255, 80, 80) : QColor(70, 235, 120);
                    // Painted area on the model or bed.
                    p.setPen(QPen(QColor(255, 255, 255, 200), 3.0));
                    p.setBrush(Qt::NoBrush);
                    p.drawEllipse(s, rpx, rpx);
                    p.setPen(QPen(c, 2.0));
                    p.setBrush(QColor(c.red(), c.green(), c.blue(), 75));
                    p.drawEllipse(s, rpx, rpx);
                    // Pin marker above the point, spaced out along a stroke.
                    double dxp = s.x() - lastPin.x(), dyp = s.y() - lastPin.y();
                    if (lastPin.x() < -1e8 || std::sqrt(dxp * dxp + dyp * dyp) >= 18.0) {
                        lastPin = s;
                        QPointF top(s.x(), s.y() - 18.0);
                        p.setPen(QPen(QColor(255, 255, 255, 230), 4.0));
                        p.drawLine(s, top);
                        p.setPen(QPen(c, 2.2));
                        p.drawLine(s, top);
                        QRectF badge(top.x() - 7.0, top.y() - 13.0, 14.0, 14.0);
                        p.setPen(QPen(Qt::white, 1.8));
                        p.setBrush(c);
                        p.drawEllipse(badge);
                        p.setFont(pinFont);
                        p.setPen(Qt::white);
                        p.drawText(badge, Qt::AlignCenter, sp.blocker ? QStringLiteral("X") : QStringLiteral("+"));
                    }
                }
            }
        }
        if (tool_ == ViewTool::PaintSupport && paintHover_) {
            QPointF s;
            if (projectWith(paintHoverWorld_, w, h, s)) {
                QPointF s2;
                double rpx = 6.0;
                if (projectWith(paintHoverWorld_ + right_ * std::max(0.3, paintRadius), w, h, s2)) {
                    double dx = s2.x() - s.x(), dy = s2.y() - s.y();
                    rpx = std::max(3.0, std::sqrt(dx * dx + dy * dy));
                }
                QColor c = paintBlocker ? QColor(255, 70, 70) : QColor(70, 240, 120);
                p.setPen(QPen(c, 2.5));
                p.setBrush(QColor(c.red(), c.green(), c.blue(), 55));
                p.drawEllipse(s, rpx, rpx);
                p.setPen(QPen(Qt::white, 1.5));
                p.setBrush(c);
                p.drawEllipse(s, 3.0, 3.0);
            }
        }
    }

    // Mode badge and hint text.
    QString title = mode_ == ViewMode::Prepare ? QStringLiteral("PREPARE") : QStringLiteral("PREVIEW");
    QString sub;
    if (mode_ == ViewMode::Prepare) {
        switch (tool_) {
            case ViewTool::Select:
                sub = QStringLiteral("Select: click a model. Left-drag orbits, middle/shift-drag pans, wheel zooms.");
                break;
            case ViewTool::Move:
                sub = QStringLiteral("Move: drag the selected model on the bed.");
                break;
            case ViewTool::Measure:
                sub = QStringLiteral("Measure: click two points on the model or bed.");
                break;
            case ViewTool::PaintSupport:
                sub = paintBlocker
                    ? QStringLiteral("Remove support: click or drag on a model. Esc stops painting.")
                    : QStringLiteral("Add support: click or drag on a surface to support. Esc stops painting.");
                break;
            case ViewTool::PaintSeam:
                sub = QStringLiteral("Paint seam: click the model where the outer wall seam should go. Esc stops painting.");
                break;
            default:
                sub = QStringLiteral("Left-drag orbits, middle-drag pans, wheel zooms.");
                break;
        }
    } else if (preview_) {
        int li = currentLayer_;
        if (li >= 0 && li < (int)preview_->layers.size()) {
            sub = QStringLiteral("Layer %1 / %2   Z = %3 mm   height = %4 mm")
                .arg(li + 1)
                .arg((int)preview_->layers.size())
                .arg(preview_->layers[li].z, 0, 'f', 2)
                .arg(preview_->layers[li].height, 0, 'f', 2);
        }
    }
    QRectF titleRect(14, 10, 110, 24);
    QColor badge = mode_ == ViewMode::Prepare ? QColor(52, 110, 200, 220) : QColor(200, 120, 30, 220);
    p.setPen(Qt::NoPen);
    p.setBrush(badge);
    p.drawRoundedRect(titleRect, 4, 4);
    QFont tf = p.font();
    tf.setPixelSize(13);
    tf.setBold(true);
    p.setFont(tf);
    p.setPen(Qt::white);
    p.drawText(titleRect, Qt::AlignCenter, title);
    if (!sub.isEmpty()) {
        QFont sf = p.font();
        sf.setPixelSize(12);
        sf.setBold(false);
        p.setFont(sf);
        p.setPen(QColor(190, 200, 214));
        p.drawText(QPointF(134, 26), sub);
    }

    viewW_ = savedW;
    viewH_ = savedH;
}

// ---------------------------------------------------------------------------------------
// Offscreen rendering for --screenshot / --self-test
// ---------------------------------------------------------------------------------------

QImage Viewport::renderOffscreenGL(int logicalW, int logicalH, double dpr) {
    if (logicalW < 1 || logicalH < 1) return QImage();
    GL2Api api;
    if (!makeOffscreenCurrent(api)) return QImage();

    savedViewW_ = viewW_;
    savedViewH_ = viewH_;
    viewW_ = logicalW;
    viewH_ = logicalH;
    updateCameraBasis();

    const int fbW = std::max(1, (int)(logicalW * dpr));
    const int fbH = std::max(1, (int)(logicalH * dpr));

    GLuint program = 0, vbo = 0;
    GLint uMVP = -1;
    if (!initGLResources(api, program, vbo, uMVP)) {
        viewW_ = savedViewW_;
        viewH_ = savedViewH_;
        return QImage();
    }

    GLuint fbo = 0, tex = 0, rbo = 0;
    api.genFramebuffers(1, &fbo);
    api.bindFramebuffer(GL_FRAMEBUFFER, fbo);
    api.genTextures(1, &tex);
    api.bindTexture(GL_TEXTURE_2D, tex);
    api.texImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, fbW, fbH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    api.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    api.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    api.framebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    api.genRenderbuffers(1, &rbo);
    api.bindRenderbuffer(GL_RENDERBUFFER, rbo);
    api.renderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, fbW, fbH);
    api.framebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rbo);

    QImage img;
    if (api.checkFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
        api.viewport(0, 0, fbW, fbH);
        api.clearColor(18 / 255.0f, 20 / 255.0f, 26 / 255.0f, 1.0f);
        api.depthMask(GL_TRUE);
        api.clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        std::vector<VtxBatch> batches;
        buildBatches(batches);
        float mvp[16];
        computeViewProj(mvp, logicalW, logicalH);
        drawBatches(api, program, vbo, uMVP, batches, mvp, (float)dpr);
        api.finish();

        img = QImage(fbW, fbH, QImage::Format_RGBA8888);
        api.readPixels(0, 0, fbW, fbH, GL_RGBA, GL_UNSIGNED_BYTE, img.bits());
        img = img.mirrored(false, true);
        img.setDevicePixelRatio(dpr);
    }

    api.bindFramebuffer(GL_FRAMEBUFFER, 0);
    api.deleteFramebuffers(1, &fbo);
    api.deleteRenderbuffers(1, &rbo);
    api.deleteTextures(1, &tex);
    if (vbo) api.deleteBuffers(1, &vbo);

    viewW_ = savedViewW_;
    viewH_ = savedViewH_;

    if (!img.isNull()) {
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing, true);
        paintOverlay(p, logicalW, logicalH);
        p.end();
    }
    return img;
}

// ---------------------------------------------------------------------------------------
// Input: picking, camera, transform drag, painting
// ---------------------------------------------------------------------------------------

void Viewport::screenToRay(const QPointF& pos, ss::Vec3& origin, ss::Vec3& dir) const {
    double w = viewW_ > 0 ? viewW_ : (double)width();
    double h = viewH_ > 0 ? viewH_ : (double)height();
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    double focal = h / (2.0 * std::tan(kFov * ss::Math::PI / 360.0));
    double xc = (pos.x() - w * 0.5) / focal;
    double yc = -(pos.y() - h * 0.5) / focal;
    origin = eye_;
    dir = (fwd_ + right_ * xc + up_ * yc).normalized();
}

bool Viewport::pickPoint(const QPointF& pos, ss::Vec3& hit) const {
    ss::Vec3 origin, dir;
    screenToRay(pos, origin, dir);
    if (objects_) {
        double bestT = 1e300;
        bool found = false;
        ss::Vec3 bestHit;
        for (const ss::SceneObject& obj : *objects_) {
            if (!obj.visible || obj.mesh.empty()) continue;
            ss::Mesh wm = ss::MeshOps::transform(obj.mesh, obj.matrix());
            double t = 0;
            ss::Vec3 hp;
            int tri = 0;
            if (ss::MeshOps::rayMesh(wm, origin, dir, t, hp, tri) && t < bestT) {
                bestT = t;
                bestHit = hp;
                found = true;
            }
        }
        if (found) {
            hit = bestHit;
            return true;
        }
    }
    // Fall back to the bed plane z = 0.
    if (std::abs(dir.z) > 1e-6) {
        double t = -origin.z / dir.z;
        if (t > 0) {
            hit = origin + dir * t;
            return true;
        }
    }
    hit = ss::Vec3();
    return false;
}

bool Viewport::pickObjectSurface(const QPointF& pos, int& index, ss::Vec3& hitPoint) const {
    index = -1;
    hitPoint = ss::Vec3();
    if (!objects_) return false;
    ss::Vec3 origin, dir;
    screenToRay(pos, origin, dir);
    double bestT = 1e300;
    for (int i = 0; i < (int)objects_->size(); ++i) {
        const ss::SceneObject& o = (*objects_)[i];
        if (!o.visible || o.mesh.empty()) continue;
        ss::Mesh wm = ss::MeshOps::transform(o.mesh, o.matrix());
        double t = 0;
        ss::Vec3 hp;
        int tri = 0;
        if (ss::MeshOps::rayMesh(wm, origin, dir, t, hp, tri) && t < bestT) {
            bestT = t;
            index = i;
            hitPoint = hp;
        }
    }
    return index >= 0;
}

// Surface point under the cursor for support painting: the model surface first, then
// the build plate.
bool Viewport::pickPaintSurface(const QPointF& pos, ss::Vec3& hit) const {
    int index = -1;
    ss::Vec3 hp;
    if (pickObjectSurface(pos, index, hp)) { hit = hp; return true; }
    ss::Vec3 origin, dir;
    screenToRay(pos, origin, dir);
    if (std::abs(dir.z) > 1e-6) {
        double t = -origin.z / dir.z;
        if (t > 0) {
            ss::Vec3 p = origin + dir * t;
            if (std::abs(p.x) <= bed_.x * 0.5 && std::abs(p.y) <= bed_.y * 0.5) { hit = p; return true; }
        }
    }
    return false;
}

void Viewport::paintAt(const QPointF& pos) {
    int index = -1;
    ss::Vec3 hp;
    bool onModel = pickObjectSurface(pos, index, hp);
    if (!onModel) {
        // Support paint also works on the build plate. The stroke belongs to the selected model.
        if (tool_ != ViewTool::PaintSupport || !objects_ || selected_ < 0 || selected_ >= (int)objects_->size()) return;
        ss::Vec3 origin, dir;
        screenToRay(pos, origin, dir);
        if (std::abs(dir.z) <= 1e-6) return;
        double t = -origin.z / dir.z;
        if (t <= 0) return;
        ss::Vec3 p = origin + dir * t;
        if (std::abs(p.x) > bed_.x * 0.5 || std::abs(p.y) > bed_.y * 0.5) return;
        hp = p;
        index = selected_;
    }
    if (!objects_) return;
    paintHover_ = true;
    paintHoverWorld_ = hp;
    ss::SceneObject& o = (*objects_)[index];
    ss::Mat4 inv = o.matrix().invertAffine();
    ss::Vec3 lp = inv.apply(hp);
    ss::Vec2 p2(lp.x, lp.y);
    if (tool_ == ViewTool::PaintSeam) {
        for (const ss::Vec2& q : o.seamPaints)
            if ((q - p2).length() < 0.5) return;
        o.seamPaints.push_back(p2);
    } else if (tool_ == ViewTool::PaintMaterial) {
        if (!materialStroke_) {
            ss::MaterialPaint stroke;
            stroke.tool = materialTool;
            stroke.radius = paintRadius;
            o.materialPaints.push_back(stroke);
            materialStroke_ = &o.materialPaints.back();
        }
        if (materialStroke_->points.empty() ||
            (materialStroke_->points.back() - p2).length() >= std::max(0.3, paintRadius * 0.35)) {
            materialStroke_->points.push_back(p2);
        } else {
            return;
        }
    } else {
        if (!paintStroke_) {
            ss::SupportPaint stroke;
            stroke.blocker = paintBlocker;
            stroke.radius = paintRadius;
            o.supportPaints.push_back(stroke);
            paintStroke_ = &o.supportPaints.back();
        }
        if (paintStroke_->points.empty() ||
            (paintStroke_->points.back() - p2).length() >= std::max(0.3, paintRadius * 0.35)) {
            if (paintStroke_->zs.size() < paintStroke_->points.size())
                paintStroke_->zs.resize(paintStroke_->points.size(), 0.0);
            paintStroke_->points.push_back(p2);
            // Bed hits store -1 so the support column ends at the lowest overhang above.
            paintStroke_->zs.push_back(onModel ? lp.z : -1.0);
        } else {
            return;
        }
    }
    if (paintChanged) paintChanged();
    markDirty();
}

void Viewport::mousePressEvent(QMouseEvent* e) {
    setFocus();
    const QPointF pos = e->position();
    pressed_ = true;
    dragging_ = false;
    dragOrbit_ = dragPan_ = dragObject_ = false;
    pressPos_ = pos;
    lastPos_ = pos;
    const bool shift = e->modifiers().testFlag(Qt::ShiftModifier);
    const bool left = e->button() == Qt::LeftButton;
    const bool middle = e->button() == Qt::MiddleButton;

    if (middle || (left && shift)) {
        dragPan_ = true;
    } else if (left) {
        if ((tool_ == ViewTool::PaintSupport || tool_ == ViewTool::PaintSeam ||
             tool_ == ViewTool::PaintMaterial) && mode_ == ViewMode::Prepare && objects_) {
            // Start a paint stroke. One press = one undo step.
            painting_ = true;
            paintStroke_ = nullptr;
            materialStroke_ = nullptr;
            if (paintStrokeStarting) paintStrokeStarting();
            paintAt(pos);
            e->accept();
            return;
        }
        if (tool_ == ViewTool::Move && mode_ == ViewMode::Prepare && objects_ &&
            selected_ >= 0 && selected_ < (int)objects_->size()) {
            ss::Vec3 origin, dir;
            screenToRay(pos, origin, dir);
            const ss::SceneObject& o = (*objects_)[selected_];
            ss::Mesh wm = ss::MeshOps::transform(o.mesh, o.matrix());
            double t = 0;
            ss::Vec3 hp;
            int tri = 0;
            if (o.visible && ss::MeshOps::rayMesh(wm, origin, dir, t, hp, tri)) {
                // One drag = one undo step. The snapshot is taken before the object moves.
                if (paintStrokeStarting) paintStrokeStarting();
                dragObject_ = true;
                dragStartObjPos_ = o.position;
                dragPlaneZ_ = o.worldBounds().min.z;
                if (std::abs(dir.z) > 1e-6) {
                    double tt = (dragPlaneZ_ - origin.z) / dir.z;
                    ss::Vec3 hit = origin + dir * tt;
                    dragStartHit_ = ss::Vec2(hit.x, hit.y);
                } else {
                    dragStartHit_ = ss::Vec2(o.position.x, o.position.y);
                }
                setCursor(Qt::SizeAllCursor);
            }
        }
        if (!dragObject_) dragOrbit_ = true;
    }
    e->accept();
}

void Viewport::mouseMoveEvent(QMouseEvent* e) {
    const QPointF pos = e->position();
    if (pressed_ && painting_) {
        paintAt(pos);
        lastPos_ = pos;
        return;
    }
    if (pressed_) {
        double dx = pos.x() - lastPos_.x();
        double dy = pos.y() - lastPos_.y();
        if (std::abs(pos.x() - pressPos_.x()) + std::abs(pos.y() - pressPos_.y()) > 3) dragging_ = true;
        if (dragPan_) {
            double h = std::max(1.0, (double)height());
            double scale = distance_ * std::tan(kFov * ss::Math::PI / 360.0) * 2.0 / h;
            target_ = target_ - right_ * (dx * scale) + up_ * (dy * scale);
            updateCameraBasis();
            redraw();
        } else if (dragOrbit_ && dragging_) {
            yaw_ -= dx * 0.4;
            pitch_ += dy * 0.35;
            pitch_ = ss::Math::clamp(pitch_, -20.0, 89.5);
            updateCameraBasis();
            redraw();
        } else if (dragObject_ && objects_ && selected_ >= 0 && selected_ < (int)objects_->size()) {
            ss::Vec3 origin, dir;
            screenToRay(pos, origin, dir);
            if (std::abs(dir.z) > 1e-6) {
                double tt = (dragPlaneZ_ - origin.z) / dir.z;
                ss::Vec3 hp = origin + dir * tt;
                ss::SceneObject& o = (*objects_)[selected_];
                o.position = ss::Vec3(
                    dragStartObjPos_.x + (hp.x - dragStartHit_.x),
                    dragStartObjPos_.y + (hp.y - dragStartHit_.y),
                    o.position.z);
                markDirty();
                if (objectMoved) objectMoved();
            }
        }
        lastPos_ = pos;
    } else {
        // Hover: report bed coordinates.
        ss::Vec3 origin, dir;
        screenToRay(pos, origin, dir);
        if (std::abs(dir.z) > 1e-6) {
            double tt = -origin.z / dir.z;
            if (tt > 0) {
                ss::Vec3 hp = origin + dir * tt;
                if (cursorPosition) {
                    // Report printer coordinates: X0 Y0 at the bed bottom-left corner.
                    cursorPosition(QStringLiteral("X %1  Y %2 mm")
                        .arg(hp.x + bed_.x * 0.5, 0, 'f', 1)
                        .arg(hp.y + bed_.y * 0.5, 0, 'f', 1));
                }
            }
        }
        if (tool_ == ViewTool::PaintSupport && mode_ == ViewMode::Prepare && objects_) {
            ss::Vec3 hp;
            if (pickPaintSurface(pos, hp)) {
                paintHover_ = true;
                paintHoverWorld_ = hp;
            } else {
                paintHover_ = false;
            }
            markDirty();
        }
    }
}

void Viewport::mouseReleaseEvent(QMouseEvent* e) {
    if (painting_) {
        painting_ = false;
        paintStroke_ = nullptr;
        materialStroke_ = nullptr;
        pressed_ = false;
        dragging_ = false;
        if (paintChanged) paintChanged();
        markDirty();
        return;
    }
    const bool wasDragging = dragging_;
    const bool wasObject = dragObject_;
    const bool wasPan = dragPan_;
    pressed_ = false;
    dragging_ = false;
    dragOrbit_ = dragPan_ = dragObject_ = false;
    if (wasObject) {
        setCursor(tool_ == ViewTool::Move ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (objectMoved) objectMoved();
        markDirty();
        return;
    }
    if (e->button() != Qt::LeftButton || wasDragging) return;

    const QPointF pos = e->position();
    if (mode_ != ViewMode::Prepare) return;
    if (tool_ == ViewTool::Measure) {
        ss::Vec3 hit;
        if (pickPoint(pos, hit)) {
            if (measure_.size() >= 2) measure_.clear();
            measure_.push_back(hit);
            if (measure_.size() == 2) {
                ss::Vec3 d = measure_[1] - measure_[0];
                if (measureChanged) {
                    measureChanged(QStringLiteral("Distance: %1 mm   (dX %2, dY %3, dZ %4)")
                        .arg(d.length(), 0, 'f', 2)
                        .arg(d.x, 0, 'f', 2)
                        .arg(d.y, 0, 'f', 2)
                        .arg(d.z, 0, 'f', 2));
                }
            } else {
                if (measureChanged) {
                    measureChanged(QStringLiteral("First point: X %1  Y %2  Z %3 mm. Click a second point.")
                        .arg(hit.x, 0, 'f', 2)
                        .arg(hit.y, 0, 'f', 2)
                        .arg(hit.z, 0, 'f', 2));
                }
            }
            redraw();
        }
        return;
    }
    // Pick an object.
    if (objects_) {
        ss::Vec3 origin, dir;
        screenToRay(pos, origin, dir);
        double bestT = 1e300;
        int best = -1;
        for (int i = 0; i < (int)objects_->size(); ++i) {
            const ss::SceneObject& o = (*objects_)[i];
            if (!o.visible || o.mesh.empty()) continue;
            ss::Mesh wm = ss::MeshOps::transform(o.mesh, o.matrix());
            double t = 0;
            ss::Vec3 hp;
            int tri = 0;
            if (ss::MeshOps::rayMesh(wm, origin, dir, t, hp, tri) && t < bestT) {
                bestT = t;
                best = i;
            }
        }
        selected_ = best;
        markDirty();
        if (objectPicked) objectPicked(best);
    }
    (void)wasPan;
}

void Viewport::wheelEvent(QWheelEvent* e) {
    double steps = e->angleDelta().y() / 120.0;
    distance_ *= std::pow(0.88, steps);
    distance_ = ss::Math::clamp(distance_, 20.0, 5000.0);
    updateCameraBasis();
    redraw();
    e->accept();
}

void Viewport::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Escape) {
        if (tool_ == ViewTool::Measure) clearMeasure();
        else if (objectPicked) objectPicked(-1);
        e->accept();
        return;
    }
    QWidget::keyPressEvent(e);
}

} // namespace ssgui
