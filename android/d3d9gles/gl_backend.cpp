// The OpenGL ES 3.0 backend of libd3d9gles: gl_backend.h's contract implemented against a state-machine API.
//
// The shape macos/d3d9metal's Metal side forced is kept (the same DrawCall, the same state blocks, the same
// top-first orientation), but GL is immediate mode with no shared memory, so:
// - Buffers are CPU shadows: locks hand the shadow out, writes mark it dirty, draws upload it (orphaning for
//   DISCARD, glBufferSubData otherwise -- GL's in-order execution makes both safe against frames in flight).
// - There are no pipeline state objects: a draw binds the program, the samplers and the raster state it needs.
//   The fixed-function uber-shader and a (vs, ps, colorMask) program cache stand in for Metal's pipelines.
// - Every render target and the back buffer is stored top-first (Direct3D order); the vertex shaders' Y flip
//   and clip-z remap put the picture there, viewports/scissors/clears take the Direct3D rects as they are, and
//   the blit program's UV rect carries the v swap for target copies (the default framebuffer is Y-up, so
//   Present passes the unswapped full rect).
// - The 32-bit colors are not GL_BGRA (not a safe GLES 3.0 upload/readback path): they store as RGBA8 with
//   each texel's R and B swapped on the CPU on upload and readback. R5G6B5 keeps GL_RGB565.
// - The BC (DXT) formats always decode to RGBA8 on upload: the NDK's GLES3 headers carry no compressed-upload entry
//   points, and the Rust port validated the CPU-decode path on device. A decoded texture is never readable back.

#include "gl_internal.h"

#include "ff_glsl.h"

#include <GLES3/gl3.h>
#include <SDL3/SDL.h>

#include <dlfcn.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

// The BC (DXT) block decoder (Public Domain; vendored at linux/d3dx/wine/d3dx9_36/bcdec.h, the build reuses that
// copy). The game's .dds textures are DXT1/DXT5; this backend decodes them to RGBA8 on the CPU rather than leaning on
// GL_EXT_texture_compression_s3tc (the NDK's GLES3 headers carry no compressed-upload entry points, and the Rust port
// validated the CPU-decode path on device). The decoder writes 0xAABBGGRR little-endian, so its output bytes are
// R, G, B, A: decoded blocks upload with no byte swap.
#define BCDEC_IMPLEMENTATION
#define BCDEC_STATIC
#include "bcdec.h"

// The S3TC compressed-texture and anisotropic-filtering enums (the GL_EXT_texture_compression_s3tc and
// GL_EXT_texture_filter_anisotropic extensions; their names are in the ES 3.0 glGetStringi list, the values are
// not in the NDK's GLES3 headers). Anisotropy is applied through the texture's GL_TEXTURE_MAX_ANISOTROPY_EXT.
#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#endif
#ifndef GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT1_EXT 0x83F1
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT3_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT3_EXT 0x83F2
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT5_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3
#endif
// GL_TIME_ELAPSED (GLES 3.0 core) is missing from the NDK's GLES3 headers, like the enums above; the 64-bit query
// result read is missing from the headers AND the NDK's stub libGLESv3.so, so its entry point is resolved from the
// device's libGLESv3 at runtime (GetQueryObjectui64v below). A stack without it turns the GPU timer off.
#ifndef GL_TIME_ELAPSED
// 0x88BF per the GL spec (the ARB_timer_query value, core in GL 3.3 / GLES 3.0); earlier builds had 0x88F9 here,
// and every stack answered the glBeginQuery with INVALID_ENUM (the tablet's "gpu off(begin)" and the emulator's
// 0x500) -- the timer was never broken on either device, our define was.
#define GL_TIME_ELAPSED 0x88BF
#endif

namespace d3d9gles::gl {

namespace {

// ---- Small helpers ------------------------------------------------------------------------------------------------

bool HasError(const char* what) {
    GLenum err = glGetError();
    if (err == GL_NO_ERROR) {
        return false;
    }
    Log("%s: GL error 0x%x", what, (unsigned)err);
    return true;
}

// The GPU timer's query-result reads, resolved at runtime. The NDK's GLES3 headers declare neither and its stub
// libGLESv3.so carries only the 32-bit one; the tablet's diagnostics (2026-12-21) showed the 64-bit entry point
// missing from every conventional route -- SDL answered "undefined symbol: _glGetQueryObjectui64v" (it tries the
// underscore-prefixed vendor spelling too), and dlsym on both libGLESv3.so and libGLESv2.so was null, while
// glGenQueries/glBeginQuery/glEndQuery (linked directly) all work. So: a generic multi-route search (the process
// symbol table, SDL, dlopen of each GLES lib under both spellings, then eglGetProcAddress itself), and a 32-bit
// read as the fallback -- a frame is never 4.3 s long, so its low 32 ns fit any window we measure. glGetQuery-
// Objectuiv is declared weak here: where the system lib lacks it the reference is simply null, not a load failure.
typedef void (*PFN_glGetQueryObjectui64v)(GLuint id, GLenum pname, GLuint64* params);
typedef void (*PFN_glGetQueryObjectuiv)(GLuint id, GLenum pname, GLuint* params);
extern "C" {
__attribute__((weak)) void glGetQueryObjectuiv(GLuint id, GLenum pname, GLuint* params);
}

// Every route a GL entry point can hide behind on Android, in cost order; each verdict logs, because on this
// tablet the interesting fact has been "which route, and why not the others" all along.
void* ResolveGLProc(const char* name) {
    char underscored[64];
    snprintf(underscored, sizeof(underscored), "_%s", name);
    if (void* sym = dlsym(RTLD_DEFAULT, name)) {
        Log("gl proc %s: found in the process symbol table", name);
        return sym;
    }
    if (SDL_FunctionPointer sym = SDL_GL_GetProcAddress(name)) {
        Log("gl proc %s: found via SDL", name);
        return (void*)sym;
    }
    Log("gl proc %s: SDL has none (%s)", name, SDL_GetError());
    for (const char* libName : {"libGLESv3.so", "libGLESv2.so"}) {
        void* lib = dlopen(libName, RTLD_NOW);
        if (lib == nullptr) {
            Log("gl proc %s: dlopen(%s) failed: %s", name, libName, dlerror());
            continue;
        }
        for (const char* candidate : {name, (const char*)underscored}) {
            if (void* sym = dlsym(lib, candidate)) {
                Log("gl proc %s: found via dlopen(%s) as %s", name, libName, candidate);
                return sym;
            }
        }
    }
    // eglGetProcAddress itself: the loader every GL extension goes through, asked directly rather than via SDL.
    void* egl = dlopen("libEGL.so", RTLD_NOW);
    if (egl != nullptr) {
        void* (*eglGetProcAddress)(const char*) =
            (void* (*)(const char*))dlsym(egl, "eglGetProcAddress");
        if (eglGetProcAddress != nullptr) {
            for (const char* candidate : {name, (const char*)underscored}) {
                if (void* sym = eglGetProcAddress(candidate)) {
                    Log("gl proc %s: found via eglGetProcAddress as %s", name, candidate);
                    return sym;
                }
            }
            Log("gl proc %s: eglGetProcAddress has none", name);
        }
    }
    Log("gl proc %s: no route has it", name);
    return nullptr;
}

PFN_glGetQueryObjectui64v GetQueryObjectui64v() {
    static PFN_glGetQueryObjectui64v fn =
        (PFN_glGetQueryObjectui64v)ResolveGLProc("glGetQueryObjectui64v");
    return fn;
}

// The 32-bit read: the weak direct reference first (the app links the system GLESv3, so where the runtime lib
// exports it the linker has already bound it), then the generic search.
PFN_glGetQueryObjectuiv GetQueryObjectuiv() {
    static PFN_glGetQueryObjectuiv fn = [] {
        if (&glGetQueryObjectuiv != nullptr) {
            Log("gl proc glGetQueryObjectuiv: bound directly by the linker");
            return &glGetQueryObjectuiv;
        }
        return (PFN_glGetQueryObjectuiv)ResolveGLProc("glGetQueryObjectuiv");
    }();
    return fn;
}

// g_glThread is the device-creating (render) thread: GL object names only come out of glGen* on a thread with
// the context current (OnGlThread), so a create elsewhere is a bug the logs below catch under a trace.
static pid_t g_glThread = 0;
static std::set<pid_t> s_offThreadLogged;

// Under a trace: which threads touch GL texture create/upload (a create/upload on another thread has no current
// context and its glGenTextures returns 0).
static void LogOffThread(const char* what) {
    if (!Trace()) {
        return;
    }
    pid_t tid = gettid();
    if (g_glThread != 0 && tid != g_glThread && s_offThreadLogged.insert(tid).second) {
        Log("diag: %s on non-GL thread tid=%d (glthread=%d)", what, (int)tid, (int)g_glThread);
    }
}

GLuint GenTexture() {
    GLuint tex = 0;
    glGenTextures(1, &tex);
    if (tex == 0) {
        Log("GenTexture FAILED: glGenTextures returned 0 on tid=%d (glthread=%d)", (int)gettid(), (int)g_glThread);
    }
    return tex;
}

// What the texture actually stores for a PixFmt (the glReadPixels format and the bytes a texel takes). The 32-bit
// colors store as RGBA8 (read back as GL_RGBA, R/B swapped on the CPU); R5G6B5 keeps GL_RGB565; the luma and
// 4-bit formats expand to RGBA8; A8 has no ES 3.0 packing so it stores RGBA8 with the alpha under; V8U8 is Rg8Snorm.
void StoreInfoFor(PixFmt format, GLenum* storeFormat, unsigned* storeBytes) {
    switch (format) {
        case PixFmt::Rgba8: *storeFormat = GL_RGBA; *storeBytes = 4; break;
        case PixFmt::Bgr565: *storeFormat = GL_RGB565; *storeBytes = 2; break;
        case PixFmt::Rgb5A1: *storeFormat = GL_RGBA; *storeBytes = 4; break;
        case PixFmt::A8: *storeFormat = GL_RGBA; *storeBytes = 4; break;  // (0, 0, 0, a)
        case PixFmt::R8: *storeFormat = GL_RED; *storeBytes = 1; break;
        case PixFmt::Rg8: *storeFormat = GL_RG; *storeBytes = 2; break;
        case PixFmt::Rg8Snorm: *storeFormat = GL_RG; *storeBytes = 2; break;
        case PixFmt::Bc1: *storeFormat = GL_RGBA; *storeBytes = 4; break;  // decoded (no S3TC): RGBA8
        case PixFmt::Bc2: *storeFormat = GL_RGBA; *storeBytes = 4; break;
        case PixFmt::Bc3: *storeFormat = GL_RGBA; *storeBytes = 4; break;
        case PixFmt::Depth24Stencil8: *storeFormat = GL_DEPTH24_STENCIL8; *storeBytes = 4; break;
        case PixFmt::Depth16: *storeFormat = GL_DEPTH_COMPONENT16; *storeBytes = 2; break;
        default: *storeFormat = GL_RGBA; *storeBytes = 4; break;
    }
}

// The level's size in texels (block aligned for the BC formats, which are stored 4x4).
void LevelSize(uint32_t width, uint32_t height, unsigned level, uint32_t* w, uint32_t* h) {
    *w = std::max(1u, width >> level);
    *h = std::max(1u, height >> level);
}

// ---- The context's capabilities ----------------------------------------------------------------------------------
//
// DeviceName, SupportsSampleCount and the caps queries can run before a device exists (the game asks
// GetAdapterIdentifier and CheckDeviceMultiSampleType at startup), so they lazily create a hidden 1x1 window and
// an ES 3.0 context on it, query once, and tear it down. The real device context (Create) refreshes the same
// cache, so the values are the ones the game actually renders with. One GPU, so the cache is process-wide.

struct Caps {
    bool queried = false;
    std::string name;
    unsigned maxSamples = 0;
    bool aniso = false;
    unsigned maxAniso = 0;
    bool s3tc = false;
    unsigned maxVertexUniformVectors = 0, maxFragmentUniformVectors = 0;
};

Caps g_caps;

void QueryCapsInto(Caps* caps) {
    const GLubyte* renderer = glGetString(GL_RENDERER);
    caps->name = renderer != nullptr ? reinterpret_cast<const char*>(renderer) : "";
    GLint value = 0;
    glGetIntegerv(GL_MAX_SAMPLES, &value);
    caps->maxSamples = value > 0 ? (unsigned)value : 0;
    glGetIntegerv(GL_MAX_VERTEX_UNIFORM_VECTORS, &value);
    caps->maxVertexUniformVectors = value > 0 ? (unsigned)value : 0;
    glGetIntegerv(GL_MAX_FRAGMENT_UNIFORM_VECTORS, &value);
    caps->maxFragmentUniformVectors = value > 0 ? (unsigned)value : 0;
    caps->s3tc = false;
    caps->aniso = false;
    GLint extCount = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &extCount);
    for (GLint i = 0; i < extCount; i++) {
        const GLubyte* name = glGetStringi(GL_EXTENSIONS, (unsigned)i);
        if (name == nullptr) {
            continue;
        }
        const char* s = reinterpret_cast<const char*>(name);
        if (strcmp(s, "GL_EXT_texture_compression_s3tc") == 0) {
            caps->s3tc = true;
        } else if (strcmp(s, "GL_EXT_texture_filter_anisotropic") == 0) {
            caps->aniso = true;
        }
    }
    caps->maxAniso = 0;
    if (caps->aniso) {
        glGetIntegerv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &value);
        caps->maxAniso = value > 0 ? (unsigned)value : 0;
    }
}

// Runs `fn` with a temporary ES 3.0 context current (a hidden 1x1 window), then tears it down. False if no
// context could be made (the caller keeps its defaults).
template <class Fn>
bool WithTempContext(Fn fn) {
    SDL_Window* window = SDL_CreateWindow("", 1, 1, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    if (window == nullptr) {
        return false;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GLContext context = SDL_GL_CreateContext(window);
    if (context == nullptr) {
        SDL_DestroyWindow(window);
        return false;
    }
    SDL_GL_MakeCurrent(window, context);
    fn();
    SDL_GL_MakeCurrent(window, nullptr);
    SDL_GL_DestroyContext(context);
    SDL_DestroyWindow(window);
    return true;
}

const Caps& GlobalCaps() {
    if (!g_caps.queried) {
        g_caps.queried = true;  // a failed attempt is cached too (one window, not one per call)
        WithTempContext([] { QueryCapsInto(&g_caps); });
    }
    return g_caps;
}

// ---- Shader and program compilation ------------------------------------------------------------------------------

// Compiles one stage; on failure logs the info log once and returns 0. `stage` is GL_VERTEX_SHADER / GL_FRAGMENT_SHADER.
GLuint CompileStage(GLenum stage, const char* source, const char* what) {
    GLuint shader = glCreateShader(stage);
    if (shader == 0) {
        return 0;
    }
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled == GL_TRUE) {
        return shader;
    }
    char log[2048] = "";
    glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
    Log("%s: compile failed: %s", what, log);
    glDeleteShader(shader);
    return 0;
}

// Links a program from its (already compiled) stage objects; detaches and deletes them either way. On failure logs
// once and returns 0.
GLuint LinkProgram(GLuint vertex, GLuint fragment, const char* what) {
    GLuint program = glCreateProgram();
    if (program == 0) {
        glDeleteShader(vertex);
        glDeleteShader(fragment);
        return 0;
    }
    glAttachShader(program, vertex);
    glAttachShader(program, fragment);
    glLinkProgram(program);
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked == GL_TRUE) {
        return program;
    }
    char log[2048] = "";
    glGetProgramInfoLog(program, sizeof(log), nullptr, log);
    Log("%s: link failed: %s", what, log);
    glDeleteProgram(program);
    return 0;
}

}  // namespace

bool OnGlThread() {
    return g_glThread == 0 || gettid() == g_glThread;
}

namespace {

// The lens probe switch (PIRATES_LENSDBG, the /lensdbg cmdline line). The spyglass lens is the game's only large
// render target that is also sampled (X8R8G8B8, so sampled through its alpha-one shadow), and on the tablet the
// lens renders black with a gray square around it (2026-12-22, sea and message box alike). With the probe on, the
// sample of a 1024x1024 render target reads its storage and its shadow back and logs their statistics: the
// storage black with a good shadow says the draws never filled it, a black shadow with a good storage says the
// blit, both black says the attachment or the draws. Inert otherwise.
bool LensDbg() {
    static const bool on = getenv("PIRATES_LENSDBG") != nullptr;
    return on;
}

// ---- Framebuffers ---------------------------------------------------------------------------------
//
// drawFbo is the framebuffer the draws, clears and copies go through; it is re-attached when the targets change.
// The utility framebuffers (texFbo, resolveFbo, copyFbo) are single-attachment, for reads, resolves and the blit
// program's destinations. Every render target and the back buffer is stored top-first, so a fragment's framebuffer
// y (from the bottom) equals its picture row (from the top): viewports, scissors and clear rects take the
// Direct3D rectangles as they are, and the vertex shaders' Y flip puts the picture there.

// (Re)binds drawFbo for a draw into color/depth. A multisampled colour target draws into its renderbuffer (its
// `tex` is the resolve target); the depth renderbuffer goes with it when the sample counts match (one log, as on
// Metal, when they do not). The depth attachment is DEPTH_STENCIL for D24S8 and DEPTH otherwise; both slots are
// cleared on a re-attach so a switch between them cannot leave two depth attachments (an incomplete framebuffer).
void AttachDrawFbo(Device* d, Texture* color, Texture* depth) {
    GLuint colorAtt = 0;
    if (color != nullptr) {
        colorAtt = color->msaa != 0 ? color->msaa : color->tex;
    }
    GLuint depthAtt = 0;
    bool stencil = false;
    if (depth != nullptr && depth->tex != 0) {
        unsigned colorSamples = color != nullptr ? (color->msaa != 0 ? color->samples : 1u) : 1u;
        if (color != nullptr && depth->samples != colorSamples) {
            if (!d->loggedNoDepth) {
                d->loggedNoDepth = true;
                Log("draw into a %u-sample colour target with a %u-sample depth target: drawing without depth",
                    colorSamples, depth->samples);
            }
        } else {
            depthAtt = depth->tex;
            stencil = depth->hasStencil;
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, d->drawFbo);
    if (colorAtt == d->fboColor && depthAtt == d->fboDepth && stencil == d->fboStencil) {
        return;   // the attachments are already right (drawFbo is bound either way)
    }
    d->statFboSwitches++;  // a re-attachment ends and restarts the render pass on a tile-based GPU
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorAtt, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
    if (depthAtt != 0) {
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, stencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT,
                                  GL_RENDERBUFFER, depthAtt);
    }
    d->fboColor = colorAtt;
    d->fboDepth = depthAtt;
    d->fboStencil = stencil;
    if (LensDbg()) {
        // The probe's framebuffer check: an incomplete attachment makes every draw into it drop silently (the
        // lens's black could be this), so a re-attach that is not complete logs once per status.
        GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (status != GL_FRAMEBUFFER_COMPLETE) {
            static GLenum lastStatus = 0;
            if (lastStatus != status) {
                lastStatus = status;
                Log("draw FBO incomplete 0x%x: color %u depth %u stencil %u", (unsigned)status, colorAtt, depthAtt,
                    (unsigned)stencil);
            }
        }
    }
}

// Binds the utility FBO pair for a resolve or a copy: resolveFbo reads `msaa`, copyFbo writes `tex`. Re-attached
// when either side changes.
void EnsureResolveFbos(Device* d, GLuint msaa, GLuint tex) {
    if (d->resolveMsaa != msaa || d->resolveTex != tex) {
        glBindFramebuffer(GL_FRAMEBUFFER, d->resolveFbo);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, msaa);
        glBindFramebuffer(GL_FRAMEBUFFER, d->copyFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        d->resolveMsaa = msaa;
        d->resolveTex = tex;
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, d->resolveFbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, d->copyFbo);
}

// Resolves a multisampled colour target into its texture, before anything reads, copies or presents it. GLES
// resolves through a blit (a multisampled renderbuffer cannot be sampled); NEAREST is the resolve filter.
void ResolveIfPending(Device* d, Texture* t) {
    if (t == nullptr || t->msaa == 0 || !t->needsResolve) {
        return;
    }
    EnsureResolveFbos(d, t->msaa, t->tex);
    glBlitFramebuffer(0, 0, (GLsizei)t->width, (GLsizei)t->height, 0, 0, (GLsizei)t->width, (GLsizei)t->height,
                      GL_COLOR_BUFFER_BIT, GL_NEAREST);
    t->needsResolve = false;
    d->statResolves++;
    HasError("resolve");
}

// ---- The blit program ------------------------------------------------------------------------------

// Compiles the blit program once (the first copy, present or shadow fill that needs it).
void EnsureBlitProgram(Device* d) {
    if (d->blitTried) {
        return;
    }
    d->blitTried = true;
    GLuint vertex = CompileStage(GL_VERTEX_SHADER, kBlitVertexGlsl, "blit program");
    GLuint fragment = CompileStage(GL_FRAGMENT_SHADER, kBlitPixelGlsl, "blit program");
    if (vertex != 0 && fragment != 0) {
        d->blitProgram = LinkProgram(vertex, fragment, "blit program");
    } else {
        if (vertex != 0) glDeleteShader(vertex);
        if (fragment != 0) glDeleteShader(fragment);
    }
    if (d->blitProgram != 0) {
        d->blitSrc = glGetUniformLocation(d->blitProgram, "uSrc");
        d->blitUvRect = glGetUniformLocation(d->blitProgram, "uUvRect");
        d->blitAlphaOne = glGetUniformLocation(d->blitProgram, "uAlphaOne");
        d->stats.psoCreated++;
        d->stats.vertexFunctions++;
        d->stats.fragmentFunctions++;
    }
}

// The fullscreen-triangle blit: samples `source` over the whole currently bound draw framebuffer (the caller binds
// the framebuffer, the viewport and the scissor). `throughShadow` samples the X8R8G8B8 sample shadow (an alpha-one
// render target); else the texture itself, resolved when multisampled. uvRect is in the blit program's convention
// (ff_glsl.h): for a target-to-target copy the v endpoints are swapped, because the program does not flip y. The
// source's filter is set to `linear`/point and its sampler cache invalidated (the blit's filter is not D3D state).
void BlitFullscreen(Device* d, Texture* source, bool throughShadow, bool linear, const float uvRect[4], bool alphaOne) {
    EnsureBlitProgram(d);
    if (d->blitProgram == 0 || source == nullptr) {
        return;
    }
    // A pending resolve rebinds the read/draw framebuffers for its blit; the draw below must land on the
    // framebuffer the caller bound, so remember it and restore it (the caller binds GL_FRAMEBUFFER, so that
    // is the binding to put back for both read and draw).
    GLint fbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
    ResolveIfPending(d, source);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    GLuint object = throughShadow ? source->shadowTex : source->tex;
    if (object == 0) {
        return;
    }
    glUseProgram(d->blitProgram);
    glBindVertexArray(d->emptyVao);
    // A copy is never occluded, culled, stencil-rejected, blended or channel-masked, and it does not set any of that
    // itself -- the last draw's state is still in effect. The draw path runs with glFrontFace(GL_CW) (the Y flip
    // mirrors the picture) and may leave culling on, which turns this triangle's CCW winding into a back face and
    // culls the whole blit; a back-buffer draw also leaves the alpha colour write masked. And the spyglass's stencil
    // mask leaves blending on with src ZERO / dst ONE (Sky.cpp:295-298): the lens's X8R8G8B8 sample-shadow fill runs
    // from the lens draw's sampler prep, before that draw sets its own state, so with the mask's factors still in
    // effect the fill contributes nothing and the lens reads black (2026-12-22 device diagnosis: RT storage fully
    // drawn, sample shadow all zero). Set the state a texel copy needs.
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glStencilMask(0xFF);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, object);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    source->samplerValid = false;   // the object's filter no longer matches its cached D3D sampler state
    glUniform1i(d->blitSrc, 0);
    glUniform4fv(d->blitUvRect, 1, uvRect);
    glUniform1i(d->blitAlphaOne, alphaOne ? 1 : 0);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    HasError("blit");
}

// ---- The back buffer ------------------------------------------------------------------------------

void DestroyBackBuffer(Device* d) {
    if (d->backBuffer != nullptr) {
        TextureDestroy(d, d->backBuffer);
        d->backBuffer = nullptr;
    }
    // The draw framebuffer's attachments referenced it: force a re-attach.
    d->fboColor = 0;
    d->fboDepth = 0;
    d->fboStencil = false;
}

// The back buffer: an offscreen RGBA8 texture (scaled to the window's default framebuffer at Present), the sample
// count the device was given. device.cpp's Surface carries the Direct3D format for its own pitch and readback;
// the GL side is always RGBA8 (the 32-bit colours read back with their R and B swapped).
void BuildBackBuffer(Device* d, int width, int height, unsigned samples) {
    DestroyBackBuffer(d);
    TextureDesc desc = {};
    desc.format = PixFmt::Rgba8;
    desc.swizzle = Swizzle::None;
    desc.width = (uint32_t)width;
    desc.height = (uint32_t)height;
    desc.levels = 1;
    desc.renderTarget = true;
    desc.samples = samples;
    d->backBuffer = TextureCreate(d, desc);
    d->width = width;
    d->height = height;
    d->samples = samples;
}

}  // namespace

namespace {

// ---- Textures ---------------------------------------------------------------------------------
//
// A texture is its GL object plus what it really stores. The 32-bit colors store as RGBA8 (the CPU rows are BGRA and
// the upload swaps each texel's R and B; readback swaps back), R5G6B5 keeps GL_RGB565, the 5-5-5 and 4-4-4 colors and
// the luma formats expand to RGBA8 through their Conv, A8 has no ES 3.0 packing so it stores (0, 0, 0, a) as RGBA8,
// V8U8 is RG8 signed-normalized, and the BC formats decode to RGBA8 on upload (bcDecoded, never readable back).
// Depth is a renderbuffer (multisampled when samples > 1), never sampled and never read back.

bool IsBc(PixFmt f) {
    return f == PixFmt::Bc1 || f == PixFmt::Bc2 || f == PixFmt::Bc3;
}

// The glTexStorage2D internal format of a color texture's PixFmt (depth uses its own below).
GLenum InternalFormatFor(PixFmt f) {
    switch (f) {
        case PixFmt::Bgr565: return GL_RGB565;
        case PixFmt::R8: return GL_R8;
        case PixFmt::Rg8:
        case PixFmt::Rg8Snorm: return GL_RG8;
        default: return GL_RGBA8;  // Rgba8, Rgb5A1, A8 and the decoded BC formats
    }
}

GLenum DepthInternalFormat(PixFmt f) {
    return f == PixFmt::Depth24Stencil8 ? GL_DEPTH24_STENCIL8 : GL_DEPTH_COMPONENT16;
}

// The 5/4-bit channel expansions GL itself uses (replicating the top bits), so a readback's re-pack is lossless.
inline uint8_t Expand5(uint8_t v5) { return (uint8_t)((v5 << 3) | (v5 >> 2)); }
inline uint8_t Expand4(uint8_t v4) { return (uint8_t)(v4 * 17); }

// Expands the CPU rows of a 16-bit or luma Direct3D format into tightly packed RGBA8 (`conv`'s destination). The 5-5-5
// and 4-4-4 colors keep GL's own bit replication; the luma formats put the luma under the channels sampling needs.
// (L8, A8L8 and A4L4 are for the format enum's history -- the game's textures are 32-bit colors, the DXT formats and
// depth -- so their byte order follows the format names rather than a device check.)
void ExpandToRgba8(Conv conv, const uint8_t* rows, unsigned pitch, uint8_t* dst, unsigned width, unsigned height) {
    // The CPU rows are 1 or 2 bytes a texel depending on the format (the 16-bit colors and A8L8 are two bytes, the
    // 8-bit L8 and A4L4 one); the destination is always tightly packed RGBA8.
    unsigned srcBytes = (conv == Conv::L8ToRgba8 || conv == Conv::A4L4ToRgba8) ? 1u : 2u;
    for (unsigned y = 0; y < height; y++) {
        const uint8_t* src = rows + (size_t)y * pitch;
        uint8_t* out = dst + (size_t)y * width * 4;
        for (unsigned x = 0; x < width; x++) {
            switch (conv) {
                case Conv::X1R5G5B5ToRgba8: {
                    uint16_t v = (uint16_t)(src[0] | (src[1] << 8));
                    out[0] = Expand5((uint8_t)((v >> 10) & 0x1f));
                    out[1] = Expand5((uint8_t)((v >> 5) & 0x1f));
                    out[2] = Expand5((uint8_t)(v & 0x1f));
                    out[3] = 0xff;
                    break;
                }
                case Conv::A1R5G5B5ToRgba8: {
                    uint16_t v = (uint16_t)(src[0] | (src[1] << 8));
                    out[0] = Expand5((uint8_t)((v >> 10) & 0x1f));
                    out[1] = Expand5((uint8_t)((v >> 5) & 0x1f));
                    out[2] = Expand5((uint8_t)(v & 0x1f));
                    out[3] = (v & 0x8000) ? 0xff : 0x00;
                    break;
                }
                case Conv::A4R4G4B4ToRgba8: {
                    uint16_t v = (uint16_t)(src[0] | (src[1] << 8));
                    out[0] = Expand4((uint8_t)((v >> 8) & 0xf));
                    out[1] = Expand4((uint8_t)((v >> 4) & 0xf));
                    out[2] = Expand4((uint8_t)(v & 0xf));
                    out[3] = Expand4((uint8_t)((v >> 12) & 0xf));
                    break;
                }
                case Conv::L8ToRgba8:
                    out[0] = out[1] = out[2] = src[0];
                    out[3] = 0xff;
                    break;
                case Conv::A8L8ToRgba8:
                    out[0] = out[1] = out[2] = src[0];  // luma
                    out[3] = src[1];                    // alpha
                    break;
                case Conv::A4L4ToRgba8: {
                    uint8_t v = src[0];
                    out[0] = out[1] = out[2] = Expand4((uint8_t)(v & 0xf));    // luma
                    out[3] = Expand4((uint8_t)((v >> 4) & 0xf));               // alpha
                    break;
                }
                default:
                    break;  // not reached: the caller only passes the expansion conversions
            }
            src += srcBytes;
            out += 4;
        }
    }
}

// Decodes a rectangle of BC blocks into tightly packed RGBA8. The rows are the compressed blocks (blockBytes each,
// `pitch` bytes per block row); each 4x4 block lands at its texel position. The decoder's output is RGBA-ordered, so
// no swap follows. A rect that is not block aligned (the Direct3D side keeps BC rects block aligned) decodes its edge
// blocks whole and the caller uploads only the width x height it asked for.
void DecodeBc(PixFmt format, const uint8_t* rows, unsigned pitch, unsigned width, unsigned height,
              std::vector<uint8_t>* out, unsigned* outPitch) {
    unsigned blockBytes = format == PixFmt::Bc1 ? 8u : 16u;
    unsigned blocksX = (width + 3) / 4, blocksY = (height + 3) / 4;
    unsigned pw = blocksX * 4;
    out->resize((size_t)pw * blocksY * 4 * 4);
    unsigned tempPitch = pw * 4;
    for (unsigned by = 0; by < blocksY; by++) {
        for (unsigned bx = 0; bx < blocksX; bx++) {
            const void* block = rows + (size_t)by * pitch + (size_t)bx * blockBytes;
            void* dst = out->data() + (size_t)(by * 4) * tempPitch + (size_t)(bx * 4) * 4;
            switch (format) {
                case PixFmt::Bc1: bcdec_bc1(block, dst, (int)tempPitch); break;
                case PixFmt::Bc2: bcdec_bc2(block, dst, (int)tempPitch); break;
                default: bcdec_bc3(block, dst, (int)tempPitch); break;
            }
        }
    }
    *outPitch = tempPitch;
}

}  // namespace

Texture* TextureCreate(Device* d, const TextureDesc& desc) {
    LogOffThread("TextureCreate");
    if (d == nullptr || desc.width == 0 || desc.height == 0) {
        return nullptr;
    }
    Texture* t = new Texture();
    t->format = desc.format;
    t->swizzle = desc.swizzle;
    t->width = desc.width;
    t->height = desc.height;
    t->levels = desc.levels != 0 ? desc.levels : 1;
    t->renderTarget = desc.renderTarget;
    t->samples = desc.samples != 0 ? desc.samples : 1;
    t->isDepth = desc.format == PixFmt::Depth24Stencil8 || desc.format == PixFmt::Depth16;
    t->hasStencil = desc.format == PixFmt::Depth24Stencil8;
    StoreInfoFor(desc.format, &t->storeFormat, &t->storeBytes);
    if (IsBc(desc.format)) {
        // No S3TC upload path on this context: the formats store decoded RGBA8 and are never readable back.
        t->bcDecoded = true;
        t->storeFormat = GL_RGBA;
        t->storeBytes = 4;
    } else if (desc.format == PixFmt::A8) {
        t->storeFormat = GL_RGBA;  // (0, 0, 0, a)
        t->storeBytes = 4;
    }
    // An X8R8G8B8 target's stored alpha is whatever the draws leave there, so it samples through an alpha-one shadow
    // that starts unfilled: mark it dirty so the first sample fills it (Draw and Clear mark it again after writing).
    t->dirtyShadow = desc.swizzle == Swizzle::AlphaOne;
    if (t->isDepth) {
        glGenRenderbuffers(1, &t->tex);
        glBindRenderbuffer(GL_RENDERBUFFER, t->tex);
        GLenum internal = DepthInternalFormat(desc.format);
        if (t->samples > 1) {
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, (GLsizei)t->samples, internal, (GLsizei)t->width,
                                             (GLsizei)t->height);
        } else {
            glRenderbufferStorage(GL_RENDERBUFFER, internal, (GLsizei)t->width, (GLsizei)t->height);
        }
    } else {
        t->tex = GenTexture();
        glBindTexture(GL_TEXTURE_2D, t->tex);
        glTexStorage2D(GL_TEXTURE_2D, (GLsizei)t->levels, InternalFormatFor(desc.format), (GLsizei)t->width,
                       (GLsizei)t->height);
        // glTexStorage2D leaves the contents undefined, and a driver is free to leave whatever was in that VRAM
        // there -- on Adreno that is greenish noise, so any texture sampled before its first upload rendered as a
        // bright green field (the green ocean after a departure). Initialize every level to transparent black so an
        // unwritten read is harmless. This is what the zeroed CPU shadow would upload and what the engine already
        // assumes (Texture::EnsureGpu: "a level never unlocked stays zeroed, as GL allocates it"); doing it here
        // covers every path -- deferred materialization, render-thread creation, any pool -- and the real uploads
        // that follow simply overwrite it. One-time cost at materialization.
        {
            GLenum zfFormat = GL_RGBA;
            GLenum zfType = GL_UNSIGNED_BYTE;
            switch (t->storeFormat) {
                case GL_RGB565: zfFormat = GL_RGB; zfType = GL_UNSIGNED_SHORT_5_6_5; break;
                case GL_RED: zfFormat = GL_RED; break;
                case GL_RG: zfFormat = GL_RG; break;
                default: zfFormat = GL_RGBA; zfType = GL_UNSIGNED_BYTE; break;
            }
            std::vector<uint8_t> zeros((size_t)t->width * (size_t)t->height * 4, 0);
            for (unsigned lev = 0; lev < t->levels; lev++) {
                unsigned lw = std::max(1u, t->width >> lev);
                unsigned lh = std::max(1u, t->height >> lev);
                glTexSubImage2D(GL_TEXTURE_2D, (GLsizei)lev, 0, 0, (GLsizei)lw, (GLsizei)lh, zfFormat, zfType,
                                zeros.data());
            }
        }
        if (t->renderTarget && t->samples > 1) {
            // A multisampled color target draws into the renderbuffer; `tex` is what everything else reads (the
            // resolve target). The draw framebuffer attaches the renderbuffer (AttachDrawFbo).
            glGenRenderbuffers(1, &t->msaa);
            glBindRenderbuffer(GL_RENDERBUFFER, t->msaa);
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, (GLsizei)t->samples, InternalFormatFor(desc.format),
                                             (GLsizei)t->width, (GLsizei)t->height);
        }
        HasError("texture create");
        if (t->bcDecoded && Trace()) {
            Log("BC create: %p fmt=%u %ux%u levels=%u tex=%u", (void*)t, (unsigned)desc.format, desc.width,
                desc.height, t->levels, t->tex);
        }
    }
    return t;
}

void TextureDestroy(Device* d, Texture* t) {
    if (t == nullptr) {
        return;
    }
    if (t->tex != 0) {
        if (t->isDepth) {
            glDeleteRenderbuffers(1, &t->tex);
        } else {
            glDeleteTextures(1, &t->tex);
        }
        t->tex = 0;
    }
    if (t->msaa != 0) {
        glDeleteRenderbuffers(1, &t->msaa);
        t->msaa = 0;
    }
    if (t->shadowTex != 0) {
        glDeleteTextures(1, &t->shadowTex);
        t->shadowTex = 0;
    }
    if (d != nullptr) {
        // Anything holding the destroyed objects must re-attach (a GL name could be reused by a fresh object).
        if (d->fboColor == t->tex || (t->msaa != 0 && d->fboColor == t->msaa)) {
            d->fboColor = 0;
        }
        if (d->fboDepth == t->tex) {
            d->fboDepth = 0;
            d->fboStencil = false;
        }
        if ((t->msaa != 0 && d->resolveMsaa == t->msaa) || d->resolveTex == t->tex) {
            d->resolveMsaa = 0;
            d->resolveTex = 0;
        }
        if (d->backBuffer == t) {
            d->backBuffer = nullptr;
        }
    }
    delete t;
}

namespace {

// The lens probe's readback: one GL texture as RGBA8, its statistics logged, and -- with PIRATES_D3D9GLES_DUMP set
// -- the pixels written to <dir>/lens_<what>.raw under a width/height/pitch header, as the draw dump's files. The
// statistics tell the black lens apart: the storage black with a good shadow says the draws never filled it; a
// black shadow with a good storage says the blit; both black says the attachment or the draws.
void LensProbeRead(Device* d, const char* what, GLuint tex, unsigned w, unsigned h, unsigned fmt) {
    std::vector<uint8_t> rgba((size_t)w * h * 4, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, d->texFbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glReadPixels(0, 0, (GLsizei)w, (GLsizei)h, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    bool ok = glGetError() == GL_NO_ERROR;
    unsigned long long sum[3] = {0, 0, 0};
    unsigned long long sumA = 0;
    unsigned long long nonBlack = 0;
    unsigned maxChannel = 0;
    size_t n = (size_t)w * h;
    for (size_t i = 0; i < n; i++) {
        const uint8_t* p = &rgba[i * 4];
        for (int c = 0; c < 3; c++) {
            sum[c] += p[c];
            if (p[c] > maxChannel) {
                maxChannel = p[c];
            }
        }
        sumA += p[3];
        if ((unsigned)(p[0] + p[1] + p[2]) > 12) {
            nonBlack++;
        }
    }
    Log("lens probe %s: %ux%u fmt %u obj %u readback %u mean rgb %.1f %.1f %.1f alpha %.1f max %u, non-black %.1f%%",
        what, w, h, fmt, tex, (unsigned)ok, (double)sum[0] / (double)n, (double)sum[1] / (double)n,
        (double)sum[2] / (double)n, (double)sumA / (double)n, maxChannel, 100.0 * (double)nonBlack / (double)n);
    const char* dir = getenv("PIRATES_D3D9GLES_DUMP");
    if (ok && dir != nullptr && *dir != 0) {
        std::string make = std::string("mkdir -p '") + dir + "'";
        if (system(make.c_str()) == 0) {
            std::string path = std::string(dir) + "/lens_" + what + ".raw";
            if (FILE* file = fopen(path.c_str(), "wb")) {
                uint32_t head[3] = {w, h, w * 4};
                fwrite(head, 1, sizeof(head), file);
                fwrite(rgba.data(), 1, rgba.size(), file);
                fclose(file);
            }
        }
    }
}

// The X8R8G8B8 sample shadow: a render target whose stored alpha is whatever the draws left there must sample as
// alpha 1 (Direct3D's X8R8G8B8), which GLES cannot swizzle, so such a target keeps a copy blitted with the alpha
// forced to 1 and the shadow is what a shader samples. Filled on the first sample after a draw or clear.
void EnsureSampleShadow(Device* d, Texture* t) {
    if (t->shadowTex == 0) {
        t->shadowTex = GenTexture();
        glBindTexture(GL_TEXTURE_2D, t->shadowTex);
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, (GLsizei)t->width, (GLsizei)t->height);
    }
    if (!t->dirtyShadow) {
        return;
    }
    t->dirtyShadow = false;
    d->statShadows++;
    // The fill needs the shadow's own size as the viewport, but a caller may have one set for its own draw already
    // (the stretch quad path sets the destination rect's before sampling the source): the caller's comes back, or
    // the draw that follows it rasterizes into the shadow's rectangle -- the movie's 640x480 box in the corner.
    GLint vp[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_VIEWPORT, vp);
    glBindFramebuffer(GL_FRAMEBUFFER, d->texFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->shadowTex, 0);
    glViewport(0, 0, (GLsizei)t->width, (GLsizei)t->height);
    glDisable(GL_SCISSOR_TEST);
    // The shadow is an FBO-texture destination, so the blit program's v endpoints are swapped (the program does
    // not flip y): {0, 1, 1, 0} maps the target's top row to the shadow's top row.
    const float full[4] = {0.0f, 1.0f, 1.0f, 0.0f};
    BlitFullscreen(d, t, false, true, full, true);  // sample the target itself, alpha forced to 1
    // The blit disturbed the draw framebuffer's binding: the next draw re-attaches it (AttachDrawFbo binds drawFbo).
    glBindFramebuffer(GL_FRAMEBUFFER, d->drawFbo);
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    // The lens probe: the spyglass lens is the game's only 1024x1024 render target that is sampled (the sea
    // telescope and the message box's ship picture share it). One probe per 60 samples; it flags the frame so
    // Present dumps the back buffer beside the probe's readbacks.
    if (LensDbg() && t->renderTarget && t->width == 1024 && t->height == 1024) {
        static unsigned probeSamples = 0;
        if ((probeSamples++ % 60) == 0) {
            d->lensProbePending = true;
            LensProbeRead(d, "rt", t->tex, t->width, t->height, (unsigned)t->format);
            LensProbeRead(d, "shadow", t->shadowTex, t->width, t->height, (unsigned)t->format);
        }
    }
}

}  // namespace

// ---- Uploads --------------------------------------------------------------------------------

void TextureUpload(Device* d, Texture* t, unsigned level, unsigned x, unsigned y, unsigned w, unsigned h,
                   const void* rows, unsigned pitch, Conv conv) {
    LogOffThread("TextureUpload");
    if (t == nullptr || t->isDepth || rows == nullptr || level >= t->levels) {
        return;
    }
    unsigned lw = t->width >> level, lh = t->height >> level;
    if (x >= lw || y >= lh || w == 0 || h == 0) {
        return;
    }
    if (x + w > lw) w = lw - x;
    if (y + h > lh) h = lh - y;
    d->statTexUploads++;
    d->statTexBytes += (unsigned long long)w * h * 4;  // every upload stores RGBA8
    // `rows` are the rectangle's own rows: the caller has already positioned them at the rectangle's top left (a full
    // level passes x = y = 0), so no source offset is added -- (x, y) is where they land in the texture.
    const uint8_t* src = (const uint8_t*)rows;

    glBindTexture(GL_TEXTURE_2D, t->tex);
    if (t->bcDecoded) {
        // The rows are a block-aligned rectangle of compressed blocks; decode it to tightly packed RGBA8 and upload
        // that at the texel rectangle. The decoder's output is RGBA-ordered: no byte swap.
        std::vector<uint8_t> decoded;
        unsigned decodedPitch = 0;
        DecodeBc(t->format, src, pitch, w, h, &decoded, &decodedPitch);
        glTexSubImage2D(GL_TEXTURE_2D, (GLsizei)level, (GLsizei)x, (GLsizei)y, (GLsizei)w, (GLsizei)h, GL_RGBA,
                        GL_UNSIGNED_BYTE, decoded.data());
    } else if (conv == Conv::BgraAlphaOne) {
        // X8R8G8B8: the CPU rows are BGRA; swap R and B and force the alpha byte to 1 (the X byte is not part of the
        // format), into the RGBA8 store.
        std::vector<uint8_t> swapped((size_t)w * 4 * h);
        for (unsigned row = 0; row < h; row++) {
            const uint8_t* s = src + (size_t)row * pitch;
            uint8_t* o = swapped.data() + (size_t)row * w * 4;
            for (unsigned i = 0; i < w; i++) { o[0] = s[2]; o[1] = s[1]; o[2] = s[0]; o[3] = 0xff; s += 4; o += 4; }
        }
        glTexSubImage2D(GL_TEXTURE_2D, (GLsizei)level, (GLsizei)x, (GLsizei)y, (GLsizei)w, (GLsizei)h, GL_RGBA,
                        GL_UNSIGNED_BYTE, swapped.data());
    } else if (conv == Conv::None && t->format == PixFmt::Rgba8) {
        // A8R8G8B8: the CPU rows are BGRA, the store is RGBA8: swap each texel's R and B.
        std::vector<uint8_t> swapped((size_t)w * 4 * h);
        for (unsigned row = 0; row < h; row++) {
            const uint8_t* s = src + (size_t)row * pitch;
            uint8_t* o = swapped.data() + (size_t)row * w * 4;
            for (unsigned i = 0; i < w; i++) { o[0] = s[2]; o[1] = s[1]; o[2] = s[0]; o[3] = s[3]; s += 4; o += 4; }
        }
        glTexSubImage2D(GL_TEXTURE_2D, (GLsizei)level, (GLsizei)x, (GLsizei)y, (GLsizei)w, (GLsizei)h, GL_RGBA,
                        GL_UNSIGNED_BYTE, swapped.data());
    } else if (conv == Conv::None && t->format == PixFmt::Bgr565) {
        glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
        glTexSubImage2D(GL_TEXTURE_2D, (GLsizei)level, (GLsizei)x, (GLsizei)y, (GLsizei)w, (GLsizei)h, GL_RGB,
                        GL_UNSIGNED_SHORT_5_6_5, src);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    } else if (conv != Conv::None) {
        // The 5-5-5 and 4-4-4 colors and the luma formats expand to the RGBA8 store through their conversion.
        std::vector<uint8_t> expanded((size_t)w * 4 * h);
        ExpandToRgba8(conv, src, pitch, expanded.data(), w, h);
        glTexSubImage2D(GL_TEXTURE_2D, (GLsizei)level, (GLsizei)x, (GLsizei)y, (GLsizei)w, (GLsizei)h, GL_RGBA,
                        GL_UNSIGNED_BYTE, expanded.data());
    } else if (t->format == PixFmt::A8) {
        // D3DFMT_A8 has no ES 3.0 packing: store (0, 0, 0, a) as RGBA8, what Direct3D samples it as.
        std::vector<uint8_t> rgba((size_t)w * 4 * h);
        for (unsigned row = 0; row < h; row++) {
            const uint8_t* s = src + (size_t)row * pitch;
            uint8_t* o = rgba.data() + (size_t)row * w * 4;
            for (unsigned i = 0; i < w; i++) { o[0] = 0; o[1] = 0; o[2] = 0; o[3] = s[i]; o += 4; }
        }
        glTexSubImage2D(GL_TEXTURE_2D, (GLsizei)level, (GLsizei)x, (GLsizei)y, (GLsizei)w, (GLsizei)h, GL_RGBA,
                        GL_UNSIGNED_BYTE, rgba.data());
    } else {
        // V8U8 (RG8 signed-normalized) and the plain R/G formats upload their packed rows as-is.
        GLenum glFormat = t->storeFormat == GL_RG ? GL_RG : t->storeFormat == GL_RED ? GL_RED : GL_RGBA;
        GLenum glType = t->format == PixFmt::Rg8Snorm ? GL_BYTE : GL_UNSIGNED_BYTE;
        glTexSubImage2D(GL_TEXTURE_2D, (GLsizei)level, (GLsizei)x, (GLsizei)y, (GLsizei)w, (GLsizei)h, glFormat,
                        glType, src);
    }
    t->lastConv = conv;
    if (t->swizzle == Swizzle::AlphaOne) {
        t->dirtyShadow = true;   // the sample shadow is stale after a direct write to the target
    }
    if (d != nullptr) {
        d->stats.textureUploads++;
    }
    {
        // A failed upload, once per failure mode (format, conv, store, level): world-load uploads the same
        // format many times, so the dedup keeps the log to the distinct causes.
        GLenum err = glGetError();
        if (err != GL_NO_ERROR) {
            static std::set<uint64_t> seen;
            uint64_t key = ((uint64_t)t->format << 40) | ((uint64_t)t->storeFormat << 24) |
                           ((uint64_t)conv << 16) | (uint64_t)level;
            if (seen.insert(key).second) {
                Log("texture upload FAIL: GL 0x%x fmt=%u store=0x%x conv=%u level=%u %ux%u tex=%u obj=%p",
                    (unsigned)err, (unsigned)t->format, (unsigned)t->storeFormat, (unsigned)conv,
                    level, w, h, t->tex, (void*)t);
            }
        }
    }
}

// ---- Readback ------------------------------------------------------------------------------

namespace {

// Reads back one level as tightly packed RGBA8. Returns false when the format cannot be read back (depth, or a BC
// texture decoded to RGBA8). A multisampled target's samples live in its renderbuffer, so they are resolved into `tex`
// first (a targeted blit; EnsureResolveFbos re-attaches the utility pair when the target changes). Multisampled
// targets are the device's render targets and the back buffer, always a single level.
bool ReadLevelAsRgba8(Device* d, Texture* t, unsigned level, std::vector<uint8_t>* out, unsigned* outPitch) {
    if (t->isDepth || t->bcDecoded) {
        return false;
    }
    unsigned lw = t->width >> level, lh = t->height >> level;
    out->assign((size_t)lw * lh * 4, 0);
    *outPitch = lw * 4;
    if (t->msaa != 0) {
        EnsureResolveFbos(d, t->msaa, t->tex);
        glBlitFramebuffer(0, 0, (GLsizei)t->width, (GLsizei)t->height, 0, 0, (GLsizei)t->width, (GLsizei)t->height,
                          GL_COLOR_BUFFER_BIT, GL_NEAREST);
        t->needsResolve = false;
        HasError("readback resolve");
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, d->texFbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->tex, level);
    glReadPixels(0, 0, (GLsizei)lw, (GLsizei)lh, GL_RGBA, GL_UNSIGNED_BYTE, out->data());
    return !HasError("texture readback");
}

}  // namespace

bool TextureReadback(Device* d, Texture* t, unsigned level, void* dest, unsigned pitch) {
    LogOffThread("TextureReadback");
    if (t == nullptr || dest == nullptr) {
        return false;
    }
    if (t->isDepth) {
        return false;
    }
    // Resolve a pending MSAA write before sampling the resolved texture.
    if (t->msaa != 0) {
        ResolveIfPending(d, t);
    }
    std::vector<uint8_t> rgba;
    unsigned srcPitch = 0;
    if (!ReadLevelAsRgba8(d, t, level, &rgba, &srcPitch)) {
        return false;
    }
    unsigned lw = t->width >> level, lh = t->height >> level;
    uint8_t* dst = (uint8_t*)dest;
    if (t->format == PixFmt::Rgba8) {
        // The 32-bit colors swap R and B back to the caller's BGRA. The 16-bit and luma formats also store RGBA8
        // (formats.cpp promotes them), so the conversion the last upload ran says how to pack the rows back: the
        // stored format alone does not tell X1R5G5B5 from A1R5G5B5 from A4R4G4B4 from L8.
        switch (t->lastConv) {
            case Conv::None:         // A8R8G8B8
            case Conv::BgraAlphaOne: {  // X8R8G8B8: the X byte comes back as whatever the draws left in it
                for (unsigned y = 0; y < lh; y++) {
                    const uint8_t* s = rgba.data() + (size_t)y * srcPitch;
                    uint8_t* o = dst + (size_t)y * pitch;
                    for (unsigned x = 0; x < lw; x++) { o[0] = s[2]; o[1] = s[1]; o[2] = s[0]; o[3] = s[3]; s += 4; o += 4; }
                }
                break;
            }
            case Conv::X1R5G5B5ToRgba8: {  // 15 bits; the X byte is not part of the format
                uint16_t* o = (uint16_t*)dst;
                for (unsigned y = 0; y < lh; y++) {
                    const uint8_t* s = rgba.data() + (size_t)y * srcPitch;
                    uint16_t* r = o + (size_t)y * (pitch / 2);
                    for (unsigned x = 0; x < lw; x++) {
                        r[x] = (uint16_t)(((s[0] >> 3) << 10) | ((s[1] >> 3) << 5) | (s[2] >> 3));
                        s += 4;
                    }
                }
                break;
            }
            case Conv::A1R5G5B5ToRgba8: {  // 16 bits, alpha included
                uint16_t* o = (uint16_t*)dst;
                for (unsigned y = 0; y < lh; y++) {
                    const uint8_t* s = rgba.data() + (size_t)y * srcPitch;
                    uint16_t* r = o + (size_t)y * (pitch / 2);
                    for (unsigned x = 0; x < lw; x++) {
                        r[x] = (uint16_t)((s[3] ? 0x8000 : 0) | ((s[0] >> 3) << 10) | ((s[1] >> 3) << 5) | (s[2] >> 3));
                        s += 4;
                    }
                }
                break;
            }
            case Conv::A4R4G4B4ToRgba8: {  // 4-4-4-4: the upload expanded each nibble by * 17, so / 17 is exact
                uint16_t* o = (uint16_t*)dst;
                for (unsigned y = 0; y < lh; y++) {
                    const uint8_t* s = rgba.data() + (size_t)y * srcPitch;
                    uint16_t* r = o + (size_t)y * (pitch / 2);
                    for (unsigned x = 0; x < lw; x++) {
                        r[x] = (uint16_t)(((s[3] / 17) << 12) | ((s[2] / 17) << 8) | ((s[1] / 17) << 4) | (s[0] / 17));
                        s += 4;
                    }
                }
                break;
            }
            case Conv::L8ToRgba8: {  // one byte: the luma under all three channels
                for (unsigned y = 0; y < lh; y++) {
                    const uint8_t* s = rgba.data() + (size_t)y * srcPitch;
                    uint8_t* o = dst + (size_t)y * pitch;
                    for (unsigned x = 0; x < lw; x++) { o[0] = s[0]; s += 4; o += 1; }
                }
                break;
            }
            case Conv::A8L8ToRgba8: {  // two bytes: luma, alpha
                for (unsigned y = 0; y < lh; y++) {
                    const uint8_t* s = rgba.data() + (size_t)y * srcPitch;
                    uint8_t* o = dst + (size_t)y * pitch;
                    for (unsigned x = 0; x < lw; x++) { o[0] = s[0]; o[1] = s[3]; s += 4; o += 2; }
                }
                break;
            }
            case Conv::A4L4ToRgba8: {  // one byte: (alpha << 4) | luma, nibbles re-packed
                for (unsigned y = 0; y < lh; y++) {
                    const uint8_t* s = rgba.data() + (size_t)y * srcPitch;
                    uint8_t* o = dst + (size_t)y * pitch;
                    for (unsigned x = 0; x < lw; x++) { o[0] = (uint8_t)(((s[3] / 17) << 4) | (s[0] / 17)); s += 4; o += 1; }
                }
                break;
            }
        }
    } else if (t->format == PixFmt::Bgr565) {
        // Re-quantize the expanded RGBA8 read back to RGB565.
        for (unsigned y = 0; y < lh; y++) {
            const uint8_t* s = rgba.data() + (size_t)y * srcPitch;
            uint16_t* o = (uint16_t*)(dst + (size_t)y * pitch);
            for (unsigned x = 0; x < lw; x++) {
                uint8_t r = (uint8_t)(s[0] >> 3), g = (uint8_t)(s[1] >> 2), b = (uint8_t)(s[2] >> 3);
                o[x] = (uint16_t)((r << 11) | (g << 5) | b);
                s += 4;
            }
        }
    } else if (t->format == PixFmt::A8) {
        // The (0, 0, 0, a) store: the alpha byte is the format.
        for (unsigned y = 0; y < lh; y++) {
            const uint8_t* s = rgba.data() + (size_t)y * srcPitch;
            uint8_t* o = dst + (size_t)y * pitch;
            for (unsigned x = 0; x < lw; x++) { o[0] = s[3]; s += 4; o += 1; }
        }
    } else if (t->format == PixFmt::Rg8Snorm) {
        // V8U8: the GL read normalized the signed-normalized pair to 0..255; invert to the format's signed bytes
        // (b/127 was the upload's meaning; the round trip is approximate, which the format's own range allows).
        for (unsigned y = 0; y < lh; y++) {
            const uint8_t* s = rgba.data() + (size_t)y * srcPitch;
            uint8_t* o = dst + (size_t)y * pitch;
            for (unsigned x = 0; x < lw; x++) {
                for (unsigned i = 0; i < 2; i++) {
                    float snorm = (float)s[i] / 255.0f * 2.0f - 1.0f;
                    o[i] = (uint8_t)(int8_t)std::lrint(snorm * 127.0f);
                }
                s += 4; o += 2;
            }
        }
    } else {
        // R8 and Rg8 (the formats nothing maps to today): the first bytes of the RGBA8 read.
        unsigned dstBytes = t->storeBytes;
        for (unsigned y = 0; y < lh; y++) {
            const uint8_t* s = rgba.data() + (size_t)y * srcPitch;
            uint8_t* o = dst + (size_t)y * pitch;
            for (unsigned x = 0; x < lw; x++) {
                for (unsigned i = 0; i < dstBytes; i++) o[i] = s[i];
                s += 4; o += dstBytes;
            }
        }
    }
    return true;
}

// ---- Buffers ---------------------------------------------------------------------------------

// The buffer census's gate (PIRATES_D3D9GLES_BUFTRACE, set by a "buftrace" file in the game folder): the per-buffer
// lock/upload counters and the window's census line. Off by default, the shipped path pays nothing.
bool BufTrace() {
    static const bool on = [] { return getenv("PIRATES_D3D9GLES_BUFTRACE") != nullptr; }();
    return on;
}

Buffer* BufferCreate(Device* d, size_t length) {
    if (d == nullptr || length == 0) {
        return nullptr;
    }
    Buffer* b = new Buffer();
    b->length = length;
    b->shadow.resize(length);
    // No GL allocation yet: the first draw uploads the shadow (a fresh glBufferData for the first Discard lock,
    // glBufferSubData into the live allocation otherwise).
    d->buffers.push_back(b);
    d->statBufCreated++;
    return b;
}

void BufferDestroy(Device* d, Buffer* b) {
    if (b == nullptr) {
        return;
    }
    if (d != nullptr) {
        auto it = std::find(d->buffers.begin(), d->buffers.end(), b);
        if (it != d->buffers.end()) {
            d->buffers.erase(it);
        }
    }
    d->statBufDestroyed++;
    if (b->gl != 0) {
        glDeleteBuffers(1, &b->gl);
        b->gl = 0;
    }
    delete b;
}

// Every mode hands back the CPU shadow (the single source of truth: the game only ever writes through locks, so it is
// current). Write modes mark the shadow dirty; the next draw uploads it (a fresh allocation for the last Discard,
// glBufferSubData otherwise). ReadOnly needs no upload bookkeeping: nothing writes the GPU copy alone.
void* BufferLock(Device* d, Buffer* b, size_t offset, size_t size, LockMode mode) {
    if (b == nullptr || offset > b->length) {
        return nullptr;
    }
    if (mode == LockMode::ReadOnly) {
        return b->shadow.data() + offset;
    }
    // The D3D9 contract: the game writes only [offset, offset + size) (size 0 = to the end) between Lock and Unlock,
    // so the dirty range is that span, merged with whatever is already dirty. The upload moves just the range --
    // whole-shadow uploads moved 17x what the locks wrote (the 2026-12-21 census). A Discard lock replaces the whole
    // contents, so it dirties the whole buffer whatever its span: a later narrower lock must not narrow it back
    // (the GPU copy holds pre-Discard data outside the span, and lastMode alone would have been overwritten).
    size_t locked = size != 0 ? std::min(size, b->length - offset) : b->length - offset;
    if (mode == LockMode::Discard) {
        b->dirtyLo = 0;
        b->dirtyHi = b->length;
    } else if (!b->dirty) {
        b->dirtyLo = offset;
        b->dirtyHi = offset + locked;
    } else {
        b->dirtyLo = std::min(b->dirtyLo, offset);
        b->dirtyHi = std::max(b->dirtyHi, offset + locked);
    }
    b->dirty = true;
    b->lastMode = (uint8_t)mode;
    if (BufTrace()) {
        b->locks++;
        b->lockBytes += locked;
        if (offset == 0 && locked == b->length) {
            b->fullLocks++;
        }
    }
    return b->shadow.data() + offset;
}

const void* BufferData(const Buffer* b) {
    return b != nullptr ? b->shadow.data() : nullptr;
}

// ---- Shaders ---------------------------------------------------------------------------------
//
// ShaderCreate translates the token stream to ESSL 3.00 and keeps the source: the GL program compiles lazily at the
// first draw that uses the pair (device->programs), so the cost lands on the frame that needs it rather than on the
// load. A translation error returns false with *error set; a compile error shows at the first draw that uses the
// shader (the draw is skipped). The runtime source cache (device->cacheDir) is wired for a clean follow-up: every
// translation runs for now.

bool ShaderCreate(Device* d, const uint32_t* tokens, size_t count, Sm1Result* result, Shader** outShader,
                  std::string* error) {
    if (d == nullptr || outShader == nullptr) {
        return false;
    }
    Sm1Options options;
    options.dialect = Sm1Dialect::GlslEs300;
    Sm1Result translated;
    auto t0 = std::chrono::steady_clock::now();
    bool ok = Sm1Translate(tokens, count, options, &translated, error);
    auto t1 = std::chrono::steady_clock::now();
    d->stats.shaderTranslateSeconds += std::chrono::duration<double>(t1 - t0).count();
    if (!ok) {
        return false;
    }
    if (result != nullptr) {
        *result = translated;
    }
    Shader* s = new Shader();
    s->source = std::move(translated.msl);
    s->stage = (uint8_t)translated.stage;
    s->constCount = translated.constCount;
    s->coordMask = translated.coordMask;
    s->samplerMask = translated.samplerMask;
    // The used input registers, one bit each: a register is the layout(location = n) the generated stage declares,
    // and the layout element that feeds it carries the same register (vertex_layout.cpp), so the draw binds by it.
    uint32_t attrMask = 0;
    for (const Sm1Input& input : translated.inputs) {
        if (input.reg < 32) {
            attrMask |= 1u << input.reg;
        }
    }
    s->attrMask = attrMask;
    s->id = ++d->nextShaderId;
    d->stats.shadersCreated++;
    *outShader = s;
    return true;
}

void ShaderDestroy(Device* d, Shader* s) {
    if (s == nullptr) {
        return;
    }
    if (d != nullptr) {
        // Drop any cached program that used this shader (the id is gone with it).
        for (auto it = d->programs.begin(); it != d->programs.end();) {
            if (it->first.vs == s->id || it->first.ps == s->id) {
                if (it->second.program != 0) {
                    glDeleteProgram(it->second.program);
                }
                it = d->programs.erase(it);
            } else {
                ++it;
            }
        }
    }
    delete s;
}

uint64_t ShaderId(const Shader* s) {
    return s != nullptr ? s->id : 0;
}

uint32_t ShaderCoordMask(const Shader* s) {
    return s != nullptr ? s->coordMask : 0;
}

namespace {

// ---- Program choice ---------------------------------------------------------------------------------
//
// A pool of fixed-function pixel-stage variants (device->ffPrograms, one per active-stage count, its state read
// from fc/kw/ccFmt) plus a cache of (vs, ps, colorMask) programs for the translated stages and the mixed draws. A
// program compiles lazily at the first draw that needs it; one that fails is cached with failed = true and its
// draws are skipped.

// The vertex attribute pointer for a VtxFmt. Metal's mapping (pipelines.mm): Color is UBYTE4 normalized and the
// shader swizzles it (.bgra, picked by ccFmt); UByte4 is raw; the N forms normalize; halves are GL_HALF_FLOAT.
void AttributePointer(GLuint location, VtxFmt format, GLsizei stride, const void* pointer) {
    switch (format) {
        case VtxFmt::Float1: glVertexAttribPointer(location, 1, GL_FLOAT, GL_FALSE, stride, pointer); break;
        case VtxFmt::Float2: glVertexAttribPointer(location, 2, GL_FLOAT, GL_FALSE, stride, pointer); break;
        case VtxFmt::Float3: glVertexAttribPointer(location, 3, GL_FLOAT, GL_FALSE, stride, pointer); break;
        case VtxFmt::Float4: glVertexAttribPointer(location, 4, GL_FLOAT, GL_FALSE, stride, pointer); break;
        case VtxFmt::Color: glVertexAttribPointer(location, 4, GL_UNSIGNED_BYTE, GL_TRUE, stride, pointer); break;
        case VtxFmt::UByte4: glVertexAttribPointer(location, 4, GL_UNSIGNED_BYTE, GL_FALSE, stride, pointer); break;
        case VtxFmt::Short2: glVertexAttribPointer(location, 2, GL_SHORT, GL_FALSE, stride, pointer); break;
        case VtxFmt::Short4: glVertexAttribPointer(location, 4, GL_SHORT, GL_FALSE, stride, pointer); break;
        case VtxFmt::UByte4N: glVertexAttribPointer(location, 4, GL_UNSIGNED_BYTE, GL_TRUE, stride, pointer); break;
        case VtxFmt::Short2N: glVertexAttribPointer(location, 2, GL_SHORT, GL_TRUE, stride, pointer); break;
        case VtxFmt::Short4N: glVertexAttribPointer(location, 4, GL_SHORT, GL_TRUE, stride, pointer); break;
        case VtxFmt::UShort2N: glVertexAttribPointer(location, 2, GL_UNSIGNED_SHORT, GL_TRUE, stride, pointer); break;
        case VtxFmt::UShort4N: glVertexAttribPointer(location, 4, GL_UNSIGNED_SHORT, GL_TRUE, stride, pointer); break;
        case VtxFmt::Half2: glVertexAttribPointer(location, 2, GL_HALF_FLOAT, GL_FALSE, stride, pointer); break;
        case VtxFmt::Half4: glVertexAttribPointer(location, 4, GL_HALF_FLOAT, GL_FALSE, stride, pointer); break;
    }
}

// The fixed-function program for a draw with `stages` active texture stages: the uber vertex stage against the
// `stages`-unrolled pixel variant (FFPixelGlslFor), compiled lazily at the first draw that needs that count. The
// vertex stage is the same source for every variant (recompiled per variant -- the counts a scene meets are few,
// and a shared shader object across programs would outlive the links the same way).
bool EnsureFfProgram(Device* d, unsigned stages) {
    Device::FfProgram& ff = d->ffPrograms[stages];
    if (ff.program != 0) {
        return true;
    }
    if (ff.tried) {
        return false;
    }
    ff.tried = true;
    std::string psSrc = FFPixelGlslFor(stages);
    auto t0 = std::chrono::steady_clock::now();
    GLuint vs = CompileStage(GL_VERTEX_SHADER, kFFVertexGlsl, "fixed-function vertex stage");
    GLuint ps = CompileStage(GL_FRAGMENT_SHADER, psSrc.c_str(), "fixed-function pixel stage");
    GLuint program = 0;
    if (vs != 0 && ps != 0) {
        program = LinkProgram(vs, ps, "fixed-function program");
    } else {
        if (vs != 0) glDeleteShader(vs);
        if (ps != 0) glDeleteShader(ps);
    }
    d->stats.shaderCompileSeconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (program == 0) {
        return false;
    }
    ff.program = program;
    ff.fc = glGetUniformLocation(program, "fc");
    ff.kw = glGetUniformLocation(program, "kw");
    ff.ccFmt = glGetUniformLocation(program, "ccFmt");
    ff.dbg = glGetUniformLocation(program, "dbgMode");
    for (int i = 0; i < 8; i++) {
        ff.tex[i] = glGetUniformLocation(program, ("tex" + std::to_string(i)).c_str());
    }
    d->stats.psoCreated++;
    d->stats.vertexFunctions++;
    d->stats.fragmentFunctions++;
    return true;
}

// The (vsId, psId, colorMask) program, compiled on first use. The translated sources are already ESSL 3.00; a
// D3DCOLOR color element rides through Sm1VsColorSwizzle (the .bgra swizzle keyed by colorMask). The fixed-function
// half's fc/kw/ccFmt locations are queried too (present when one half is FF; -1 otherwise).
bool EnsureProgram(Device* d, const DrawCall& draw, uint32_t colorMask, GLuint* out) {
    Device::ProgramKey key{draw.vsId, draw.psId, colorMask};
    auto found = d->programs.find(key);
    if (found != d->programs.end()) {
        if (found->second.failed) {
            return false;
        }
        *out = found->second.program;
        return true;
    }
    Device::Program p = {};
    Shader* vs = draw.vs;
    Shader* ps = draw.ps;
    std::string vsSrc, psSrc;
    if (vs != nullptr) {
        if (colorMask != 0) {
            Sm1VsColorSwizzle(vs->source, colorMask, &vsSrc);
        } else {
            vsSrc = vs->source;
        }
        p.vsConstCount = vs->constCount;
        p.attrMask = vs->attrMask;
    } else {
        vsSrc = kFFVertexGlsl;
        p.attrMask = 0xDFFFu;  // the fixed-function vertex stage declares 0-12, 14, 15
    }
    if (ps != nullptr) {
        psSrc = ps->source;
        p.psConstCount = ps->constCount;
    } else {
        // The mixed draw's fixed-function pixel half: the uber (all eight stages), because the program cache is
        // keyed on (vs, ps, colorMask) and not on the FF chain's length. The stage census (statFfMixed) says
        // whether these are worth keying a variant on too.
        psSrc = FFPixelGlslFor(kFFStages);
    }
    auto t0 = std::chrono::steady_clock::now();
    GLuint glVs = CompileStage(GL_VERTEX_SHADER, vsSrc.c_str(), "vertex stage");
    GLuint glPs = 0, program = 0;
    if (glVs != 0) {
        glPs = CompileStage(GL_FRAGMENT_SHADER, psSrc.c_str(), "pixel stage");
    }
    if (glVs != 0 && glPs != 0) {
        program = LinkProgram(glVs, glPs, "shader program");
    } else {
        if (glVs != 0) glDeleteShader(glVs);
        if (glPs != 0) glDeleteShader(glPs);
    }
    d->stats.shaderCompileSeconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    p.failed = (program == 0);
    if (!p.failed) {
        p.program = program;
        if (vs != nullptr) {
            p.cVs = glGetUniformLocation(program, "cVs");
            p.exVsHalfPixel = glGetUniformLocation(program, "exVs.halfPixel");
            if (p.exVsHalfPixel < 0) {
                p.exVsHalfPixel = glGetUniformLocation(program, "exVs");  // the struct base is its first member
            }
            p.exVsPointSize = glGetUniformLocation(program, "exVs.pointSize");
        }
        if (ps != nullptr) {
            p.cPs = glGetUniformLocation(program, "cPs");
            p.exPsBumpMat = glGetUniformLocation(program, "exPs.bumpMat");
            if (p.exPsBumpMat < 0) {
                p.exPsBumpMat = glGetUniformLocation(program, "exPs");
            }
            p.exPsBumpLum = glGetUniformLocation(program, "exPs.bumpLum");
            p.exPsFogColor = glGetUniformLocation(program, "exPs.fogColor");
            p.exPsFogParams = glGetUniformLocation(program, "exPs.fogParams");
            p.exPsMisc = glGetUniformLocation(program, "exPs.misc");
        }
        p.fc = glGetUniformLocation(program, "fc");
        p.kw = glGetUniformLocation(program, "kw");
        p.ccFmt = glGetUniformLocation(program, "ccFmt");
        for (int i = 0; i < 8; i++) {
            p.tex[i] = glGetUniformLocation(program, ("tex" + std::to_string(i)).c_str());
        }
        d->stats.psoCreated++;
        d->stats.vertexFunctions++;
        d->stats.fragmentFunctions++;
        if (vs != nullptr || ps != nullptr) {
            d->stats.pixelVariants++;
        }
    }
    d->programs.emplace(key, p);
    *out = p.program;
    return !p.failed;
}

// ---- Sampler state ---------------------------------------------------------------------------------
//
// GLES has no sampler objects: the state lives on the texture's GL object, re-applied per draw when it differs
// from the cached last application (per object, so an X8R8G8B8 target's shadow and its target cache separately).

bool SamplerEquals(const SamplerDesc& a, const SamplerDesc& b) {
    return a.minFilter == b.minFilter && a.magFilter == b.magFilter && a.mipFilter == b.mipFilter &&
           a.addressU == b.addressU && a.addressV == b.addressV && a.maxAnisotropy == b.maxAnisotropy &&
           a.maxMipLevel == b.maxMipLevel && a.borderColor == b.borderColor;
}

GLenum AddressMode(uint8_t address) {
    switch (address) {
        case 2: return GL_MIRRORED_REPEAT;   // D3DTADDRESS_MIRROR
        case 3: return GL_CLAMP_TO_EDGE;     // D3DTADDRESS_CLAMP
        case 4: return GL_CLAMP_TO_EDGE;     // D3DTADDRESS_BORDER: ES has no border color, clamp instead
        case 5: return GL_MIRRORED_REPEAT;   // D3DTADDRESS_MIRRORONCE: ES 3.0 has no mirror-clamp
        default: return GL_REPEAT;           // D3DTADDRESS_WRAP
    }
}

void ApplySamplerState(Device* d, Texture* t, const SamplerDesc& s) {
    if (t == nullptr) {
        return;
    }
    GLuint object = (t->swizzle == Swizzle::AlphaOne && t->shadowTex != 0) ? t->shadowTex : t->tex;
    if (object == 0) {
        return;
    }
    if (t->samplerValid && t->samplerAppliedTo == object && SamplerEquals(t->lastSampler, s)) {
        return;
    }
    t->samplerValid = true;
    t->samplerAppliedTo = object;
    t->lastSampler = s;
    glBindTexture(GL_TEXTURE_2D, object);
    bool aniso = d->hasAniso && (s.minFilter == 3 || s.magFilter == 3);  // D3DTEXF_ANISOTROPY
    bool linearMag = s.magFilter >= 2 || aniso;
    bool linearMin = s.minFilter >= 2 || aniso;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linearMag ? GL_LINEAR : GL_NEAREST);
    GLenum minBase = linearMin ? GL_LINEAR : GL_NEAREST;
    GLenum minFilter;
    switch (s.mipFilter) {
        case 1: minFilter = linearMin ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST; break;
        case 2: minFilter = linearMin ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR; break;
        default: minFilter = minBase; break;  // 0: not mipmapped
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minFilter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, AddressMode(s.addressU));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, AddressMode(s.addressV));
    if (aniso) {
        unsigned maxAniso = std::min<unsigned>(std::max<unsigned>(s.maxAnisotropy, 1), d->maxAnisotropy);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, (GLint)maxAniso);
    }
    // D3DSAMP_MAXMIPLEVEL is the most detailed level that may be sampled (a minimum LOD): GL_TEXTURE_MIN_LOD, as
    // the Metal backend's lodMinClamp. Only meaningful with mips (a non-mip filter ignores LOD).
    float minLod = (s.mipFilter != 0 && s.maxMipLevel != 0) ? (float)s.maxMipLevel : 0.0f;
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MIN_LOD, minLod);
}

// ---- Buffer and transient uploads ------------------------------------------------------------------

// Uploads a dirty buffer's shadow and returns the bytes moved (0 when nothing was dirty): the callers add it to the
// window's statBufBytes, the census line's KB beside the vbuf count. The range written since the last upload is all
// that moves (glBufferSubData into the dirty span), except for the first upload (the allocation does not exist yet)
// and a Discard lock (the game replaces the contents; the upload orphanes a fresh allocation of the whole buffer).
size_t UploadBuffer(Buffer* b) {
    if (b == nullptr || !b->dirty) {
        return 0;
    }
    size_t moved;
    if (b->gl == 0 || b->lastMode == (uint8_t)LockMode::Discard) {
        if (b->gl == 0) {
            glGenBuffers(1, &b->gl);
        }
        glBindBuffer(GL_ARRAY_BUFFER, b->gl);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)b->shadow.size(), b->shadow.data(), GL_DYNAMIC_DRAW);
        moved = b->shadow.size();
    } else {
        size_t lo = std::min(b->dirtyLo, b->shadow.size());
        size_t hi = std::min(std::max(b->dirtyHi, lo), b->shadow.size());
        glBindBuffer(GL_ARRAY_BUFFER, b->gl);
        glBufferSubData(GL_ARRAY_BUFFER, (GLsizeiptr)lo, (GLsizeiptr)(hi - lo), b->shadow.data() + lo);
        moved = hi - lo;
    }
    if (BufTrace()) {
        b->uploads++;
        b->uploadBytes += moved;
    }
    b->dirty = false;
    return moved;
}

// A transient buffer (a UP stream or the fan expansion): grown to `size` and filled with `data`.
GLuint UploadTransient(Device::Transient* tr, const void* data, size_t size) {
    if (tr->buffer == 0 || tr->capacity < size) {
        if (tr->buffer != 0) {
            glDeleteBuffers(1, &tr->buffer);
        }
        glGenBuffers(1, &tr->buffer);
        glBindBuffer(GL_ARRAY_BUFFER, tr->buffer);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)size, data, GL_DYNAMIC_DRAW);
        tr->capacity = size;
    } else {
        glBindBuffer(GL_ARRAY_BUFFER, tr->buffer);
        glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)size, data);
    }
    return tr->buffer;
}

// ---- Diagnostic dump (PIRATES_D3D9GLES_DUMP) ------------------------------------------------------------------------
// With the draw trace on, the first kDumpWindow draws write their vertex bytes, indices and a one-time readback of
// every texture they bind to <dir>, so a wrong picture can be triaged offline: correct vertices over a correct texture
// storage but a wrong picture is the shader or a transform; wrong vertices or a corrupted storage is the layout or the
// upload. The manifest records each draw's layout (so the vertex bytes can be decoded) and each texture's file.
constexpr unsigned kDumpWindow = 40;

void DumpDraw(Device* d, const DrawCall& draw, unsigned index) {
    static const char* dir = []() -> const char* {
        const char* value = getenv("PIRATES_D3D9GLES_DUMP");
        if (value == nullptr || *value == 0) {
            return nullptr;
        }
        std::string make = std::string("mkdir -p '") + value + "'";
        return system(make.c_str()) == 0 ? value : nullptr;
    }();
    if (dir == nullptr) {
        return;
    }
    char path[600];
    snprintf(path, sizeof(path), "%s/manifest.txt", dir);
    FILE* manifest = fopen(path, "a");
    if (manifest == nullptr) {
        return;
    }
    fprintf(manifest, "draw %u prim %u vcount %u indexed %u istart %u stride0 %u vp %.0f,%.0f %.0fx%.0f blend %u %u %u vs %llu ps %llu\n",
            index, (unsigned)draw.primitive, draw.vertexCount, (unsigned)draw.indexed, draw.indexStart,
            draw.layout.strides[0], draw.viewport[0], draw.viewport[1], draw.viewport[2], draw.viewport[3],
            (unsigned)draw.blend.enable, (unsigned)draw.blend.srcColor, (unsigned)draw.blend.dstColor,
            (unsigned long long)draw.vsId, (unsigned long long)draw.psId);
    for (unsigned i = 0; i < draw.layout.count; i++) {
        const VertexElement& e = draw.layout.elements[i];
        fprintf(manifest, "  elem attr %u stream %u off %u fmt %u\n", (unsigned)e.attr, (unsigned)e.stream,
                (unsigned)e.offset, (unsigned)e.format);
    }
    // The fixed-function constant block and key exactly as the draw uploads them: the matrices (worldView, projection,
    // worldViewProj, texMatrix), the material/fog/stage colors and the stage configuration. A wrong picture with
    // correct geometry and texture storage is these.
    {
        snprintf(path, sizeof(path), "%s/d%u_c.raw", dir, index);
        if (FILE* file = fopen(path, "wb")) {
            fwrite(&draw.constants, 1, sizeof(draw.constants), file);
            fclose(file);
        }
        snprintf(path, sizeof(path), "%s/d%u_k.raw", dir, index);
        if (FILE* file = fopen(path, "wb")) {
            fwrite(&draw.key, 1, sizeof(draw.key), file);
            fclose(file);
        }
    }
    // Stream 0's vertices (UP data or the buffer shadow), capped.
    const uint8_t* verts = nullptr;
    unsigned vertBytes = 0;
    if (draw.streams[0].data != nullptr) {
        verts = (const uint8_t*)draw.streams[0].data;
        vertBytes = draw.streams[0].dataSize;
    } else if (draw.streams[0].buffer != nullptr) {
        verts = draw.streams[0].buffer->shadow.data();
        vertBytes = (unsigned)draw.streams[0].buffer->shadow.size();
    }
    if (verts != nullptr) {
        unsigned count = std::min(vertBytes, 2048u);
        snprintf(path, sizeof(path), "%s/d%u_v.raw", dir, index);
        if (FILE* file = fopen(path, "wb")) {
            fwrite(verts, 1, count, file);
            fclose(file);
        }
    }
    // The indices this draw reads, capped.
    if (draw.indexed) {
        const uint8_t* indices = nullptr;
        unsigned indexBytes = 0;
        if (draw.indexData != nullptr) {
            indices = (const uint8_t*)draw.indexData;
            indexBytes = draw.indexDataSize;
        } else if (draw.indexBuffer != nullptr) {
            indices = draw.indexBuffer->shadow.data();
            indexBytes = (unsigned)draw.indexBuffer->shadow.size();
        }
        unsigned elemSize = draw.index32 ? 4u : 2u;
        size_t from = (size_t)draw.indexStart * elemSize;
        if (indices != nullptr && from < indexBytes) {
            unsigned count = (unsigned)std::min<size_t>(indexBytes - from, 1024);
            snprintf(path, sizeof(path), "%s/d%u_i.raw", dir, index);
            if (FILE* file = fopen(path, "wb")) {
                fwrite(indices + from, 1, count, file);
                fclose(file);
            }
        }
    }
    // Every texture this draw binds, read back once (the GPU storage, true RGBA), keyed by a slot number.
    static std::set<Texture*> seen;
    static unsigned slot = 0;
    for (unsigned i = 0; i < kFFStages; i++) {
        Texture* t = draw.textures[i];
        if (t == nullptr || seen.count(t) != 0) {
            continue;
        }
        seen.insert(t);
        unsigned which = slot++;
        std::vector<uint8_t> rgba;
        unsigned pitch = 0;
        bool ok;
        if (t->bcDecoded) {
            // A decoded BC texture is a plain RGBA8 in GL: the API-level readback refuses it, but the dump reads
            // the real storage, which is what the draw samples.
            glBindFramebuffer(GL_READ_FRAMEBUFFER, d->texFbo);
            glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->tex, 0);
            rgba.assign((size_t)t->width * t->height * 4, 0);
            pitch = t->width * 4;
            glReadPixels(0, 0, (GLsizei)t->width, (GLsizei)t->height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
            ok = glGetError() == GL_NO_ERROR;
        } else {
            ok = ReadLevelAsRgba8(d, t, 0, &rgba, &pitch);
        }
        snprintf(path, sizeof(path), "%s/tex%u.raw", dir, which);
        if (FILE* file = fopen(path, "wb")) {
            uint32_t header[3] = {pitch, t->width, t->height};
            fwrite(header, 4, 3, file);
            if (ok) {
                fwrite(rgba.data(), 1, (unsigned)rgba.size(), file);
            }
            fclose(file);
        }
        fprintf(manifest, "  tex stage %u -> tex%u.raw %ux%u pitch %u readback %u storeFmt %u fmt %u\n", i, which,
                t->width, t->height, pitch, (unsigned)ok, (unsigned)t->storeFormat, (unsigned)t->format);
    }
    fclose(manifest);
}

// ---- Per-draw GPU bisect (PIRATES_D3D9GLES_GPUDRAW, the /gpudraw cmdline line) -------------------------
// A glFinish on both sides of a draw's issue makes the delta that draw's own GPU time: the finish at the start
// empties the queue, so no earlier work hides inside it. Every draw accumulates into a per-signature row; at
// each stats window's end the top rows log as a ranking, per frame -- the frame's wall time under this is
// meaningless (every draw waits), the ranking is the point. The signature is the pixel shader, every colour
// stage's texture size and the blend/depth state: draws that differ only in triangle count group together.
// The render thread only; no lock.
// The signature key: ps, every colour stage's texture size, blend enable/factors and depth test/write. Triangle
// count is not part of it -- draws that differ only in size group into one row.
uint64_t DrawCostKey(const DrawCall& draw) {
    uint64_t key = 1469598103934665603ULL;
    auto mix = [&key](uint64_t value) {
        key ^= value;
        key *= 1099511628211ULL;
    };
    mix(draw.psId);
    for (unsigned i = 0; i < kFFStages; i++) {
        const Texture* t = draw.textures[i];
        mix(t != nullptr ? ((uint64_t)t->width << 20) ^ t->height : 0);
    }
    mix(draw.blend.enable);
    mix(((uint64_t)draw.blend.srcColor << 8) | draw.blend.dstColor);
    mix(((uint64_t)draw.depthStencil.depthEnable << 1) | draw.depthStencil.depthWrite);
    return key;
}

struct DrawCostEntry {
    uint64_t key = 0;
    unsigned count = 0;
    double totalMs = 0.0;
    double maxMs = 0.0;
    unsigned long long totalTris = 0;
    unsigned long long maxTris = 0;
    char desc[144] = {0};  // the signature, built on first hit: rt, ps, tex sizes, blend, depth
};
// 256: a fight scene measured more than 64 distinct signatures and the top row logged as "?" (the desc buffer
// only fills for rows that survive the table); 256 covers the census of both scenes with room to spare.
constexpr unsigned kDrawCostEntries = 256;
DrawCostEntry s_drawCost[kDrawCostEntries];
// The CPU bisect's table (PIRATES_D3D9GLES_CPUDRAW, the /cpudraw cmdline line): the same rows and signatures,
// filled with the draw's wall time on the render thread instead of its GPU time.
DrawCostEntry s_cpuDrawCost[kDrawCostEntries];

// The draw's triangle count (both bisects report it beside the time).
unsigned long long DrawCostTris(const DrawCall& draw) {
    switch (draw.primitive) {
        case PrimTriangleList: return draw.vertexCount / 3;
        case PrimTriangleStrip:
        case PrimTriangleFan: return draw.vertexCount >= 3 ? draw.vertexCount - 2 : 0;
        default: return 0;
    }
}

// The row for a signature: the matching one, a free one, or -- the table full -- slot 0 recycled with a "?" desc.
DrawCostEntry* FindOrCreateDrawCostEntry(DrawCostEntry* table, uint64_t key) {
    for (unsigned i = 0; i < kDrawCostEntries; i++) {
        if (table[i].key == key) {
            return &table[i];
        }
    }
    for (unsigned i = 0; i < kDrawCostEntries; i++) {
        if (table[i].key == 0) {
            table[i].key = key;
            return &table[i];
        }
    }
    table[0].key = key;
    table[0].desc[0] = '?';
    table[0].desc[1] = 0;
    return &table[0];
}

// The signature description, on the row's first hit: rt, ps, tex sizes, blend, depth.
void FillDrawCostDesc(DrawCostEntry* entry, const DrawCall& draw) {
    char texText[96];
    texText[0] = 0;
    size_t used = 0;
    for (unsigned i = 0; i < kFFStages; i++) {
        const Texture* t = draw.textures[i];
        int n = snprintf(texText + used, sizeof(texText) - used, "%s%ux%u", used != 0 ? "," : "",
                         t != nullptr ? (unsigned)t->width : 0u, t != nullptr ? (unsigned)t->height : 0u);
        if (n < 0 || (size_t)n >= sizeof(texText) - used) {
            break;
        }
        used += (size_t)n;
    }
    snprintf(entry->desc, sizeof(entry->desc), "rt %ux%u, ps %llx, tex %s, blend %u %u/%u, depth %u wr%u",
             (unsigned)draw.color->width, (unsigned)draw.color->height, (unsigned long long)draw.psId, texText,
             (unsigned)draw.blend.enable, (unsigned)draw.blend.srcColor, (unsigned)draw.blend.dstColor,
             (unsigned)draw.depthStencil.depthEnable, (unsigned)draw.depthStencil.depthWrite);
}

// The accumulator step both bisects share: the row's count, time and triangle totals.
void AddDrawCostSample(DrawCostEntry* entry, double ms, unsigned long long tris) {
    entry->count++;
    entry->totalMs += ms;
    entry->totalTris += tris;
    if (ms > entry->maxMs) {
        entry->maxMs = ms;
    }
    if (tris > entry->maxTris) {
        entry->maxTris = tris;
    }
}

struct DrawCostScope {
    Device* device;
    const DrawCall& draw;
    uint64_t begin = 0;
    bool active = false;

    explicit DrawCostScope(Device* d, const DrawCall& call) : device(d), draw(call) {
        static const bool on = getenv("PIRATES_D3D9GLES_GPUDRAW") != nullptr;
        if (!on) {
            return;
        }
        glFinish();  // the queue empty: what follows measures this draw alone
        active = true;
        begin = SDL_GetPerformanceCounter();
    }
    ~DrawCostScope() {
        if (!active) {
            return;
        }
        glFinish();
        const uint64_t freq = SDL_GetPerformanceFrequency();
        const double ms = (double)(SDL_GetPerformanceCounter() - begin) * 1000.0 / (freq != 0 ? freq : 1);
        uint64_t key = DrawCostKey(draw);
        DrawCostEntry* entry = FindOrCreateDrawCostEntry(s_drawCost, key);
        if (entry->desc[0] == 0) {
            FillDrawCostDesc(entry, draw);
        }
        AddDrawCostSample(entry, ms, DrawCostTris(draw));
    }
};

// The CPU bisect's guard: the wall time the draw's submission costs the render thread -- command writing, state
// and uniform setup, the upload calls, and any driver blocking when the command queue is full. No glFinish: a
// finish here would replace that with the GPU's time and hide the very stalls this bisect exists to surface. The
// frame stays meaningful under it, so a real fight can run with /cpudraw on and its ranking is its real cost.
struct CpuDrawCostScope {
    const DrawCall& draw;
    uint64_t begin = 0;
    bool active = false;

    explicit CpuDrawCostScope(const DrawCall& call) : draw(call) {
        static const bool on = getenv("PIRATES_D3D9GLES_CPUDRAW") != nullptr;
        if (!on) {
            return;
        }
        active = true;
        begin = SDL_GetPerformanceCounter();
    }
    ~CpuDrawCostScope() {
        if (!active) {
            return;
        }
        const uint64_t freq = SDL_GetPerformanceFrequency();
        const double ms = (double)(SDL_GetPerformanceCounter() - begin) * 1000.0 / (freq != 0 ? freq : 1);
        uint64_t key = DrawCostKey(draw);
        DrawCostEntry* entry = FindOrCreateDrawCostEntry(s_cpuDrawCost, key);
        if (entry->desc[0] == 0) {
            FillDrawCostDesc(entry, draw);
        }
        AddDrawCostSample(entry, ms, DrawCostTris(draw));
    }
};

// The ranking at a stats window's end: the ten heaviest signatures by total time, per-frame normalised, then the
// accumulators clear for the next window. Nothing logs when the flag is off (no rows ever fill).
void LogDrawCostRanking(Device* d, double frames) {
    if (frames <= 0.0) {
        return;
    }
    for (int rank = 0; rank < 10; rank++) {
        DrawCostEntry* best = nullptr;
        for (unsigned i = 0; i < kDrawCostEntries; i++) {
            if (s_drawCost[i].count != 0 && (best == nullptr || s_drawCost[i].totalMs > best->totalMs)) {
                best = &s_drawCost[i];
            }
        }
        if (best == nullptr) {
            break;
        }
        Log("gpu cost #%d: %.2f ms/frame (%.0f ms total, %u draws, max %.2f, %llu tris/frame, max draw %llu), "
            "sig %016llx, %s",
            rank + 1, best->totalMs / frames, best->totalMs, best->count, best->maxMs,
            best->totalTris / (unsigned long long)frames, best->maxTris, (unsigned long long)best->key, best->desc);
        best->count = 0;
        best->totalMs = 0.0;
        best->maxMs = 0.0;
        best->totalTris = 0;
        best->maxTris = 0;
    }
    // Rows past the top ten clear too: the ranking is per window, and a row that never makes the top must not keep
    // accumulating and re-enter it later with an inflated total. (The in-loop reset marks the logged rows as
    // picked; this pass is idempotent for them.)
    for (unsigned i = 0; i < kDrawCostEntries; i++) {
        s_drawCost[i].count = 0;
        s_drawCost[i].totalMs = 0.0;
        s_drawCost[i].maxMs = 0.0;
        s_drawCost[i].totalTris = 0;
        s_drawCost[i].maxTris = 0;
    }
}

// The CPU ranking at a stats window's end: the ten heaviest signatures by wall time, per-frame normalised, then
// the total -- the submission's whole share of the window, which is what the game-logic-vs-submission split is
// made of. Nothing logs when the flag is off (no rows ever fill).
void LogCpuDrawCostRanking(Device* d, double frames) {
    if (frames <= 0.0) {
        return;
    }
    double totalMs = 0.0;
    unsigned long long totalCount = 0;
    unsigned sigs = 0;
    for (unsigned i = 0; i < kDrawCostEntries; i++) {
        if (s_cpuDrawCost[i].count != 0) {
            sigs++;
        }
        totalMs += s_cpuDrawCost[i].totalMs;
        totalCount += s_cpuDrawCost[i].count;
    }
    for (int rank = 0; rank < 10; rank++) {
        DrawCostEntry* best = nullptr;
        for (unsigned i = 0; i < kDrawCostEntries; i++) {
            if (s_cpuDrawCost[i].count != 0 && (best == nullptr || s_cpuDrawCost[i].totalMs > best->totalMs)) {
                best = &s_cpuDrawCost[i];
            }
        }
        if (best == nullptr) {
            break;
        }
        Log("cpu cost #%d: %.2f ms/frame (%.0f ms total, %u draws, max %.2f, %llu tris/frame, max draw %llu), "
            "sig %016llx, %s",
            rank + 1, best->totalMs / frames, best->totalMs, best->count, best->maxMs,
            best->totalTris / (unsigned long long)frames, best->maxTris, (unsigned long long)best->key, best->desc);
        best->count = 0;
        best->totalMs = 0.0;
        best->maxMs = 0.0;
        best->totalTris = 0;
        best->maxTris = 0;
    }
    if (totalCount != 0) {
        Log("cpu cost total: %.2f ms/frame (%.0f ms total, %llu draws, %u sigs)", totalMs / frames, totalMs,
            totalCount, sigs);
    }
    for (unsigned i = 0; i < kDrawCostEntries; i++) {
        s_cpuDrawCost[i].count = 0;
        s_cpuDrawCost[i].totalMs = 0.0;
        s_cpuDrawCost[i].maxMs = 0.0;
        s_cpuDrawCost[i].totalTris = 0;
        s_cpuDrawCost[i].maxTris = 0;
    }
}

}  // namespace

// ---- Drawing --------------------------------------------------------------------------------------

// The interface-pass draw probe (PIRATES_ZCLEARDBG, the /zcleardbg cmdline line). The ship-over-panel question,
// answered where it happens: the shipwright's menu panel quads carry no NiZBufferProperty, so they rasterize in the
// interface pass -- after the interface Z-clear -- with whatever depth state the device carries, while the wood is a
// world model rasterized in the world pass, before that clear. This logs, on sampled frames, the world pass's
// model-sized draws and the interface pass's draws with each one's depth state, scissor, targets and first texture:
// the panel's own depth test, and any world geometry turning up in the interface pass (a draw-order cause), side by
// side. Sampled -- the first few frames, then every 32nd -- so a steady screen stays readable. Inert otherwise.
static bool ifaceProbe() {
    static const bool on = getenv("PIRATES_ZCLEARDBG") != nullptr;
    return on;
}
static int s_pass = 0;             // 1: the world pass, 2: the interface pass
static unsigned s_frame = 0;       // world clears seen, one per frame
static unsigned s_probeDraw = 0;   // draws logged in the current pass
static bool s_probeFrame = false;  // log this frame's passes
constexpr unsigned kIfaceProbeWindow = 512;
constexpr unsigned kWorldProbeWindow = 128;
constexpr unsigned kWorldProbeMinVerts = 64;

// The probe's screen-space bounds for one draw: every vertex it references through the world-view-projection (the
// matrix as the shader reads it -- a D3D row-major matrix, so the translation lies in m[12..14] and the clip is
// v0*m[0]+v1*m[4]+v2*m[8]+v3*m[12] per component), perspective-divided and mapped to render-target pixels. False when
// the layout carries no position the probe can read (any format but float3/float4, or vertex or index data it cannot
// reach), so the log line says "bb none" for those. Every read is bounds-checked against the storage -- a diagnostic
// must not fault the renderer.
static bool DrawScreenBounds(const DrawCall& draw, float rtW, float rtH, float* outX0, float* outY0, float* outX1,
                             float* outY1) {
    const VertexElement* pos = nullptr;
    for (unsigned i = 0; i < draw.layout.count; i++) {
        if (draw.layout.elements[i].attr == AttrPosition) {
            pos = &draw.layout.elements[i];
            break;
        }
    }
    if (pos == nullptr || pos->stream >= kMaxStreams) {
        return false;
    }
    const bool f3 = pos->format == VtxFmt::Float3;
    const bool f4 = pos->format == VtxFmt::Float4;
    if (!f3 && !f4) {
        return false;
    }
    const unsigned elemBytes = f4 ? 16u : 12u;
    const StreamBinding& sb = draw.streams[pos->stream];
    const uint8_t* base = nullptr;
    size_t baseSize = 0;
    if (sb.data != nullptr) {
        base = (const uint8_t*)sb.data;
        baseSize = sb.dataSize;
    } else if (sb.buffer != nullptr) {
        base = sb.buffer->shadow.data();
        baseSize = sb.buffer->shadow.size();
    }
    if (base == nullptr || baseSize == 0) {
        return false;
    }
    const uint32_t stride = draw.layout.strides[pos->stream];
    if (stride == 0) {
        return false;
    }
    const uint32_t count = draw.vertexCount;
    if (count == 0 || count > (1u << 20)) {
        return false;
    }
    // The index storage for an indexed draw (a triangle list, strip or fan: vertexCount counts the elements drawn).
    const uint8_t* indexBase = nullptr;
    size_t indexSize = 0;
    const uint32_t indexStride = draw.index32 ? 4u : 2u;
    if (draw.indexed) {
        if (draw.indexData != nullptr) {
            indexBase = (const uint8_t*)draw.indexData;
            indexSize = draw.indexDataSize;
        } else if (draw.indexBuffer != nullptr) {
            indexBase = draw.indexBuffer->shadow.data();
            indexSize = draw.indexBuffer->shadow.size();
        }
        if (indexBase == nullptr || indexSize == 0) {
            return false;
        }
    }
    const int32_t baseBake = (draw.indexed && draw.baseVertex > 0) ? draw.baseVertex : 0;
    const float* m = draw.constants.worldViewProj.m;
    float minX = 1e30f, minY = 1e30f, maxX = -1e30f, maxY = -1e30f;
    unsigned seen = 0;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t index = i;
        if (draw.indexed) {
            const size_t ip = (size_t)(draw.indexStart + i) * indexStride;
            if (ip + indexStride > indexSize) {
                break;
            }
            index = draw.index32 ? *(const uint32_t*)(indexBase + ip) : *(const uint16_t*)(indexBase + ip);
        }
        const uint64_t vertex = draw.indexed ? (uint64_t)(uint32_t)baseBake + index : (uint64_t)draw.vertexStart + i;
        const size_t vp = (size_t)sb.offset + pos->offset + vertex * stride;
        if (vp + elemBytes > baseSize) {
            break;
        }
        float vx, vy, vz, vw = 1.0f;
        memcpy(&vx, base + vp, 4);
        memcpy(&vy, base + vp + 4, 4);
        memcpy(&vz, base + vp + 8, 4);
        if (f4) {
            memcpy(&vw, base + vp + 12, 4);
        }
        const float cw = vx * m[3] + vy * m[7] + vz * m[11] + vw * m[15];
        if (cw <= 1e-6f) {
            continue;  // behind the camera or a zero w: no screen position
        }
        const float cx = vx * m[0] + vy * m[4] + vz * m[8] + vw * m[12];
        const float cy = vx * m[1] + vy * m[5] + vz * m[9] + vw * m[13];
        const float px = (cx / cw * 0.5f + 0.5f) * rtW;
        const float py = (cy / cw * 0.5f + 0.5f) * rtH;
        if (px < minX) minX = px;
        if (px > maxX) maxX = px;
        if (py < minY) minY = py;
        if (py > maxY) maxY = py;
        seen++;
    }
    if (seen == 0) {
        return false;
    }
    *outX0 = minX;
    *outY0 = minY;
    *outX1 = maxX;
    *outY1 = maxY;
    return true;
}

void Draw(Device* d, const DrawCall& draw) {
    if (d == nullptr || draw.color == nullptr || draw.vertexCount == 0) {
        return;
    }
    // The bisect's A/B half (PIRATES_D3D9GLES_SKIPSIG, the /skipsig=<16-hex> cmdline line): draws whose signature
    // key matches the ranking's are not issued at all -- a scene's cost dropping with a family skipped says that
    // family was the cost. The skipped draw stays out of the census too, so the frame line reflects the scene
    // without it.
    static const uint64_t skipSig = [] {
        const char* value = getenv("PIRATES_D3D9GLES_SKIPSIG");
        return value != nullptr ? strtoull(value, nullptr, 16) : 0ULL;
    }();
    if (skipSig != 0 && DrawCostKey(draw) == skipSig) {
        static unsigned long long skipped = 0;
        if (++skipped == 1 || skipped % 600 == 0) {
            Log("skipping sig %016llx: %llu draws skipped so far", (unsigned long long)skipSig, skipped);
        }
        return;
    }
    d->drawsThisFrame++;
    // The stage census: the fixed-function pixel stage's draws per active-stage count (and of those, the mixed
    // ones with a translated vertex stage). Says what the variant pool pays for: a scene of 1-2-stage draws gets
    // small shaders; a scene of uber-stage draws does not. Skipped draws stay out, as the rest of the census does.
    if (draw.ps == nullptr) {
        d->statFfStages[draw.ffStages <= kFFStages ? draw.ffStages : 0]++;
        if (draw.vs != nullptr) {
            d->statFfMixed++;
        }
    }
    // The triangle census: a scene with few draws but huge meshes is vertex-bound, one with many tiny draws is
    // per-draw bound; the two look alike in the draw count alone.
    unsigned long long tris = 0;
    switch (draw.primitive) {
        case PrimTriangleList: tris = draw.vertexCount / 3; break;
        case PrimTriangleStrip:
        case PrimTriangleFan: tris = draw.vertexCount >= 3 ? draw.vertexCount - 2 : 0; break;
        default: break;
    }
    d->statTris += tris;
    if (tris > d->statMaxTris) {
        d->statMaxTris = tris;
    }
    if (TraceDraws()) {
        static unsigned dumpIndex = 0;
        if (dumpIndex < kDumpWindow) {
            DumpDraw(d, draw, dumpIndex++);
        }
    }
    // The per-draw GPU bisect (inert unless /gpudraw): the guard's destructor measures this draw's own GPU time
    // and accumulates it into the signature table LogDrawCostRanking prints at each stats window; it covers
    // everything below it, the state prep and the uploads included.
    DrawCostScope drawCost(d, draw);
    // The per-draw CPU bisect (inert unless /cpudraw): the same signature table with the draw's wall time on this
    // thread -- the submission's share of the frame, no glFinish, so the frame itself stays meaningful.
    CpuDrawCostScope cpuDrawCost(draw);
    // The color mask and the D3DCOLOR swizzle come from the layout's color elements.
    uint32_t colorMask = 0;
    int ccFmt = 0;
    for (unsigned i = 0; i < draw.layout.count; i++) {
        const VertexElement& e = draw.layout.elements[i];
        if (e.format == VtxFmt::Color) {
            colorMask |= 1u << e.attr;
            if (e.attr == AttrColor0) ccFmt |= 1;
            if (e.attr == AttrColor1) ccFmt |= 2;
        }
    }
    // Sampler prep first: the sample shadow and any pending resolve disturb the FBO and VAO bindings, so they run
    // before the draw framebuffer is attached.
    for (unsigned i = 0; i < kFFStages; i++) {
        Texture* t = draw.textures[i];
        if (t == nullptr) {
            continue;
        }
        if (t->swizzle == Swizzle::AlphaOne) {
            EnsureSampleShadow(d, t);
        }
        if (t->msaa != 0 && t->needsResolve) {
            ResolveIfPending(d, t);
        }
    }
    // The lens probe's census: draws into a target that is not the back buffer (the spyglass lens pass among them),
    // per stats window. Near zero while the lens is up says the render target never took the draws; the world's
    // own count (~300 at sea) says they landed and the picture is the sample or the blit.
    if (draw.color != d->backBuffer) {
        d->statOffTargets++;
    }
    AttachDrawFbo(d, draw.color, draw.depth);
    // Scissor: inside the target and not empty (the game never enables it; this is the safety net). An empty rect
    // skips the draw. Rects are Direct3D's as they are (framebuffer y from the bottom is the row from the top).
    if (draw.scissorEnable) {
        int x1 = std::max(0, std::min((int)draw.color->width, draw.scissor[0]));
        int y1 = std::max(0, std::min((int)draw.color->height, draw.scissor[1]));
        int x2 = std::max(x1, std::min((int)draw.color->width, draw.scissor[2]));
        int y2 = std::max(y1, std::min((int)draw.color->height, draw.scissor[3]));
        if (x2 == x1 || y2 == y1) {
            return;
        }
        glScissor(x1, y1, x2 - x1, y2 - y1);
        glEnable(GL_SCISSOR_TEST);
    } else {
        glDisable(GL_SCISSOR_TEST);
    }
    glViewport((int)draw.viewport[0], (int)draw.viewport[1], (int)draw.viewport[2], (int)draw.viewport[3]);
    glDepthRangef(std::min(1.0f, std::max(0.0f, draw.viewport[4])), std::min(1.0f, std::max(0.0f, draw.viewport[5])));
    // Vertex streams: UP data goes to a per-slot transient; buffer streams upload their shadow.
    GLuint streamGl[kMaxStreams] = {};
    for (unsigned s = 0; s < kMaxStreams; s++) {
        const StreamBinding& stream = draw.streams[s];
        if (stream.data != nullptr) {
            d->statUpUploads++;
            streamGl[s] = UploadTransient(&d->upStreams[s], stream.data, stream.dataSize);
        } else if (stream.buffer != nullptr) {
            if (stream.buffer->dirty) {
                d->statBufUploads++;
            }
            d->statBufBytes += UploadBuffer(stream.buffer);
            streamGl[s] = stream.buffer->gl;
        }
    }
    // Indices.
    bool fan = (draw.primitive == PrimTriangleFan);
    GLenum indexType = draw.index32 ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT;
    GLuint indexGl = 0;
    GLsizeiptr indexOffset = 0;
    std::vector<uint32_t> fanIndices;
    uint32_t drawCount = draw.vertexCount;
    if (fan) {
        if (draw.vertexCount < 3) {
            return;  // a fan of fewer than three vertices draws nothing
        }
        drawCount = (draw.vertexCount - 2) * 3;
        fanIndices.resize(drawCount);
        // The index source, read on the CPU (a buffer's shadow or the UP data), at indexStart + i.
        const uint8_t* indexSource = nullptr;
        unsigned elemSize = draw.index32 ? 4u : 2u;
        if (draw.indexData != nullptr) {
            indexSource = (const uint8_t*)draw.indexData;
        } else if (draw.indexBuffer != nullptr) {
            indexSource = draw.indexBuffer->shadow.data();
        }
        uint32_t base = draw.indexed ? 0 : draw.vertexStart;  // a non-indexed fan's indices are absolute
        auto fetch = [&](unsigned i) -> uint32_t {
            if (!draw.indexed || indexSource == nullptr) {
                return base + i;
            }
            const uint8_t* p = indexSource + (size_t)(draw.indexStart + i) * elemSize;
            return draw.index32 ? *(const uint32_t*)p : *(const uint16_t*)p;
        };
        uint32_t center = fetch(0);
        for (unsigned i = 0; i + 2 < draw.vertexCount; i++) {
            fanIndices[3 * i + 0] = center;
            fanIndices[3 * i + 1] = fetch(i + 1);
            fanIndices[3 * i + 2] = fetch(i + 2);
        }
        indexGl = UploadTransient(&d->upIndex, fanIndices.data(), drawCount * sizeof(uint32_t));
        indexType = GL_UNSIGNED_INT;
        indexOffset = 0;
    } else if (draw.indexed) {
        if (draw.indexData != nullptr) {
            indexGl = UploadTransient(&d->upIndex, draw.indexData, draw.indexDataSize);
            indexOffset = (GLsizeiptr)draw.indexStart * (draw.index32 ? 4u : 2u);
        } else if (draw.indexBuffer != nullptr) {
            if (draw.indexBuffer->dirty) {
                d->statBufUploads++;
            }
            d->statBufBytes += UploadBuffer(draw.indexBuffer);
            indexGl = draw.indexBuffer->gl;
            indexOffset = (GLsizeiptr)draw.indexStart * (draw.index32 ? 4u : 2u);
        }
    }
    // The program, then its uniforms.
    GLuint program = 0;
    Device::Program* prog = nullptr;
    bool isFf = (draw.vs == nullptr && draw.ps == nullptr);
    // The variant the draw's fixed-function pixel stage compiles to (or would): the chain's length, clamped (the
    // key builder cannot exceed kFFStages; the clamp keeps a malformed draw inside the pool).
    unsigned ffStages = draw.ffStages <= kFFStages ? draw.ffStages : kFFStages;
    Device::FfProgram* ff = isFf ? &d->ffPrograms[ffStages] : nullptr;
    GLint locFc = -1, locKw = -1, locCcFmt = -1, locCVs = -1, locCPs = -1;
    GLint texLoc[8] = {};
    if (isFf) {
        if (!EnsureFfProgram(d, ffStages)) {
            d->stats.drawsSkippedNoPso++;
            return;
        }
        program = ff->program;
        locFc = ff->fc;
        locKw = ff->kw;
        locCcFmt = ff->ccFmt;
        memcpy(texLoc, ff->tex, sizeof(texLoc));
    } else {
        if (!EnsureProgram(d, draw, colorMask, &program)) {
            d->stats.drawsSkippedNoPso++;
            return;
        }
        prog = &d->programs[Device::ProgramKey{draw.vsId, draw.psId, colorMask}];
        locFc = prog->fc;
        locKw = prog->kw;
        locCcFmt = prog->ccFmt;
        locCVs = prog->cVs;
        locCPs = prog->cPs;
        memcpy(texLoc, prog->tex, sizeof(texLoc));
    }
    glUseProgram(program);
    if (program != d->lastProgram) {
        d->lastProgram = program;
        d->statProgSwitches++;
    }
    // The fixed-function constants and key (the whole FFConstants block every draw; the key words on change).
    if (locFc >= 0) {
        glUniform4fv(locFc, 141, (const float*)&draw.constants);
    }
    bool& keyValid = isFf ? ff->keyValid : prog->keyValid;
    FFKey& lastKey = isFf ? ff->lastKey : prog->lastKey;
    if (locKw >= 0 && (!keyValid || memcmp(&lastKey, &draw.key, sizeof(FFKey)) != 0)) {
        glUniform1uiv(locKw, 27, (const GLuint*)&draw.key);
        lastKey = draw.key;
        keyValid = true;
    }
    if (locCcFmt >= 0) {
        glUniform1i(locCcFmt, ccFmt);
    }
    // The diagnostic override (PIRATES_D3D9GLES_DBG): uploaded only when set, so the shipped path is untouched.
    // Every variant declares it (the early returns sit in the template), so any pool entry serves.
    if (isFf && ff->dbg >= 0) {
        static const int dbgMode = [] {
            const char* value = getenv("PIRATES_D3D9GLES_DBG");
            return value != nullptr ? atoi(value) : 0;
        }();
        if (dbgMode != 0) {
            glUniform1i(ff->dbg, dbgMode);
        }
    }
    // The translated stages' constants and per-draw blocks, on change.
    if (prog != nullptr && draw.vs != nullptr && locCVs >= 0 && draw.vsConstants != nullptr) {
        glUniform4fv(locCVs, (GLsizei)std::min<uint32_t>(prog->vsConstCount, 256), draw.vsConstants);
    }
    if (prog != nullptr && draw.ps != nullptr && locCPs >= 0 && draw.psConstants != nullptr) {
        glUniform4fv(locCPs, (GLsizei)std::min<uint32_t>(prog->psConstCount, 8), draw.psConstants);
    }
    if (prog != nullptr && draw.vs != nullptr &&
        (!prog->vsExtraValid || memcmp(&prog->lastVsExtra, &draw.vsExtra, sizeof(Sm1VsExtra)) != 0)) {
        if (prog->exVsHalfPixel >= 0) {
            glUniform2fv(prog->exVsHalfPixel, 1, draw.vsExtra.halfPixel);
        }
        if (prog->exVsPointSize >= 0) {
            glUniform1f(prog->exVsPointSize, draw.vsExtra.pointSize);
        }
        prog->lastVsExtra = draw.vsExtra;
        prog->vsExtraValid = true;
    }
    if (prog != nullptr && draw.ps != nullptr &&
        (!prog->psExtraValid || memcmp(&prog->lastPsExtra, &draw.psExtra, sizeof(Sm1PsExtra)) != 0)) {
        if (prog->exPsBumpMat >= 0) {
            glUniform4fv(prog->exPsBumpMat, 8, &draw.psExtra.bumpMat[0][0]);
        }
        if (prog->exPsBumpLum >= 0) {
            glUniform2fv(prog->exPsBumpLum, 8, &draw.psExtra.bumpLum[0][0]);
        }
        if (prog->exPsFogColor >= 0) {
            glUniform4fv(prog->exPsFogColor, 1, draw.psExtra.fogColor);
        }
        if (prog->exPsFogParams >= 0) {
            glUniform4fv(prog->exPsFogParams, 1, draw.psExtra.fogParams);
        }
        if (prog->exPsMisc >= 0) {
            glUniform4uiv(prog->exPsMisc, 1, &draw.psExtra.misc[0]);
        }
        prog->lastPsExtra = draw.psExtra;
        prog->psExtraValid = true;
    }
    // Sampler binds: each stage's texture (its shadow for an X8R8G8B8 target, the dummy for the draw target or a
    // null stage) on unit n, its sampler state applied. A location the program does not declare (-1) is skipped.
    for (unsigned i = 0; i < kFFStages; i++) {
        if (texLoc[i] < 0) {
            continue;
        }
        glActiveTexture(GL_TEXTURE0 + i);
        Texture* t = draw.textures[i];
        GLuint object = d->dummyTex;
        if (t != nullptr && t != draw.color) {
            object = (t->swizzle == Swizzle::AlphaOne && t->shadowTex != 0) ? t->shadowTex : t->tex;
            if (object != 0) {
                ApplySamplerState(d, t, draw.samplers[i]);
            }
        }
        glBindTexture(GL_TEXTURE_2D, object);
        glUniform1i(texLoc[i], (int)i);
    }
    // Attribute binding on the default VAO (the game's draws leave arrays enabled there). A location the program
    // declares but the layout lacks is defaulted to (0, 0, 0, 1); one the program lacks is disabled.
    uint32_t attrMask = isFf ? 0xDFFFu : (prog != nullptr ? prog->attrMask : 0);
    int32_t baseBake = 0;
    if (draw.indexed && draw.baseVertex != 0) {
        if (draw.baseVertex < 0) {
            static bool loggedNegative = false;
            if (!loggedNegative) {
                loggedNegative = true;
                Log("draw with a negative baseVertex (%d): treated as 0", draw.baseVertex);
            }
        } else {
            baseBake = draw.baseVertex;
        }
    }
    glBindVertexArray(0);
    for (unsigned loc = 0; loc < AttrCount; loc++) {
        bool declared = ((attrMask >> loc) & 1u) != 0;
        const VertexElement* element = nullptr;
        for (unsigned i = 0; i < draw.layout.count; i++) {
            if (draw.layout.elements[i].attr == loc) {
                element = &draw.layout.elements[i];
                break;
            }
        }
        if (declared && element != nullptr && element->stream < kMaxStreams && streamGl[element->stream] != 0) {
            uint32_t stride = draw.layout.strides[element->stream];
            uint32_t offset = draw.streams[element->stream].offset + (uint32_t)(baseBake * (int32_t)stride) +
                              element->offset;
            glBindBuffer(GL_ARRAY_BUFFER, streamGl[element->stream]);
            AttributePointer(loc, element->format, (GLsizei)stride, (const void*)(uintptr_t)offset);
            glEnableVertexAttribArray(loc);
        } else if (declared) {
            glDisableVertexAttribArray(loc);
            glVertexAttrib4f(loc, 0.0f, 0.0f, 0.0f, 1.0f);
        } else {
            glDisableVertexAttribArray(loc);
        }
    }
    // Raster state.
    glFrontFace(GL_CW);  // the Y flip mirrors the picture in GL window space (the Rust oracle's mapping)
    if (draw.cull == 2) {        // D3DCULL_CW
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
    } else if (draw.cull == 3) {  // D3DCULL_CCW
        glEnable(GL_CULL_FACE);
        glCullFace(GL_FRONT);
    } else {
        glDisable(GL_CULL_FACE);
    }
    if (draw.wireframe) {
        static bool loggedWireframe = false;
        if (!loggedWireframe) {
            loggedWireframe = true;
            Log("wireframe requested: GL ES has no polygon mode; drawing filled");
        }
    }
    auto blendFactor = [](uint8_t f) -> GLenum {
        switch (f) {
            case 1: return GL_ZERO;
            case 2: return GL_ONE;
            case 3: return GL_SRC_COLOR;
            case 4: return GL_ONE_MINUS_SRC_COLOR;
            case 5: return GL_SRC_ALPHA;
            case 6: return GL_ONE_MINUS_SRC_ALPHA;
            case 7: return GL_DST_ALPHA;
            case 8: return GL_ONE_MINUS_DST_ALPHA;
            case 9: return GL_DST_COLOR;
            case 10: return GL_ONE_MINUS_DST_COLOR;
            case 11: return GL_SRC_ALPHA_SATURATE;
            default: return GL_ONE;
        }
    };
    auto blendEq = [](uint8_t op) -> GLenum {
        switch (op) {
            case 2: return GL_FUNC_SUBTRACT;
            case 3: return GL_FUNC_REVERSE_SUBTRACT;
            case 4: return GL_MIN;
            case 5: return GL_MAX;
            default: return GL_FUNC_ADD;
        }
    };
    if (draw.blend.enable) {
        glEnable(GL_BLEND);
        glBlendFuncSeparate(blendFactor(draw.blend.srcColor), blendFactor(draw.blend.dstColor),
                            blendFactor(draw.blend.srcAlpha), blendFactor(draw.blend.dstAlpha));
        glBlendEquationSeparate(blendEq(draw.blend.opColor), blendEq(draw.blend.opAlpha));
        uint32_t f = draw.blend.factor;
        glBlendColor(((f >> 16) & 0xff) / 255.0f, ((f >> 8) & 0xff) / 255.0f, (f & 0xff) / 255.0f,
                     ((f >> 24) & 0xff) / 255.0f);
    } else {
        glDisable(GL_BLEND);
    }
    // The color write mask; the back buffer never takes an alpha (Present forces it to 1).
    uint32_t wm = draw.blend.writeMask;
    bool backBuffer = (draw.color == d->backBuffer);
    glColorMask((wm & 0x1) != 0, (wm & 0x2) != 0, (wm & 0x4) != 0, backBuffer ? GL_FALSE : (wm & 0x8) != 0);
    auto compare = [](uint8_t f) -> GLenum {
        unsigned c = f < 1 ? 1 : (f > 8 ? 8 : f);
        return (GLenum)(GL_NEVER + (c - 1));
    };
    auto stencilOp = [](uint8_t op) -> GLenum {
        switch (op) {
            case 2: return GL_ZERO;
            case 3: return GL_REPLACE;
            case 4: return GL_INCR;       // INCRSAT: GL_INCR saturates on ES (the Rust oracle's mapping)
            case 5: return GL_DECR;       // DECRSAT
            case 6: return GL_INVERT;
            case 7: return GL_INCR_WRAP;  // D3D's wrapping increment
            case 8: return GL_DECR_WRAP;
            default: return GL_KEEP;
        }
    };
    const DepthStencilState& ds = draw.depthStencil;
    if (ds.stencilEnable) {
        glEnable(GL_STENCIL_TEST);
        if (ds.twoSided) {
            glStencilFuncSeparate(GL_FRONT, compare(ds.stencilFunc), draw.stencilRef, ds.stencilMask);
            glStencilOpSeparate(GL_FRONT, stencilOp(ds.stencilFail), stencilOp(ds.stencilZFail),
                                stencilOp(ds.stencilPass));
            glStencilFuncSeparate(GL_BACK, compare(ds.ccwFunc), draw.stencilRef, ds.stencilMask);
            glStencilOpSeparate(GL_BACK, stencilOp(ds.ccwFail), stencilOp(ds.ccwZFail), stencilOp(ds.ccwPass));
        } else {
            glStencilFunc(compare(ds.stencilFunc), draw.stencilRef, ds.stencilMask);
            glStencilOp(stencilOp(ds.stencilFail), stencilOp(ds.stencilZFail), stencilOp(ds.stencilPass));
        }
        glStencilMask(ds.stencilMask);
    } else {
        glDisable(GL_STENCIL_TEST);
    }
    if (ds.depthEnable) {
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(compare(ds.depthFunc));
    } else {
        glDisable(GL_DEPTH_TEST);
    }
    glDepthMask(ds.depthWrite != 0);
    float biasScale = (draw.depth != nullptr && draw.depth->format == PixFmt::Depth16) ? 65535.0f : 16777215.0f;
    glPolygonOffset(draw.depthBias * biasScale, draw.slopeScaleDepthBias);
    if (s_probeFrame && s_pass != 0) {
        bool modelDraw = s_pass == 2 || draw.vertexCount >= kWorldProbeMinVerts;
        unsigned cap = s_pass == 2 ? kIfaceProbeWindow : kWorldProbeWindow;
        if (modelDraw && s_probeDraw < cap) {
            s_probeDraw++;
            const Texture* t0 = draw.textures[0];
            // The camera fingerprint: the world-view translation (the model's origin in view space) and the projection's
            // z and w rows -- each camera's near/far encode differently there, so a draw's issuing camera (the world's,
            // the interface's or the widgets') reads off the pair. The dock scene turns up in the interface pass over
            // the shipwright's panel; this says which camera put it there. The bounds say where on the 800x600 target
            // the draw lands, so a draw over the panel's region is told from one beside it.
            char bounds[64];
            float bx0, by0, bx1, by1;
            if (DrawScreenBounds(draw, (float)draw.color->width, (float)draw.color->height, &bx0, &by0, &bx1, &by1)) {
                snprintf(bounds, sizeof(bounds), "bb %.0f,%.0f %.0f,%.0f", bx0, by0, bx1, by1);
            } else {
                snprintf(bounds, sizeof(bounds), "bb none");
            }
            Log("zdraw p%d #%u: prim %u verts %u indexed %u | z %u func %u wr %u | sc %u[%d,%d,%d,%d] | rt %s %ux%u "
                "dt %s %ux%u | tex0 %s %ux%u %p | wv %.0f,%.0f,%.0f | pj %.4f,%.4f,%.4f,%.4f | %s",
                s_pass, s_probeDraw, (unsigned)draw.primitive, draw.vertexCount, draw.indexed ? 1u : 0u,
                (unsigned)draw.depthStencil.depthEnable, (unsigned)draw.depthStencil.depthFunc,
                (unsigned)draw.depthStencil.depthWrite, (unsigned)draw.scissorEnable, draw.scissor[0], draw.scissor[1],
                draw.scissor[2], draw.scissor[3], draw.color == d->backBuffer ? "back" : "off",
                (unsigned)draw.color->width, (unsigned)draw.color->height, draw.depth != nullptr ? "y" : "n",
                draw.depth != nullptr ? (unsigned)draw.depth->width : 0u,
                draw.depth != nullptr ? (unsigned)draw.depth->height : 0u, t0 != nullptr ? "y" : "n",
                t0 != nullptr ? (unsigned)t0->width : 0u, t0 != nullptr ? (unsigned)t0->height : 0u,
                (const void*)t0, draw.constants.worldView.m[12], draw.constants.worldView.m[13],
                draw.constants.worldView.m[14], draw.constants.projection.m[10], draw.constants.projection.m[11],
                draw.constants.projection.m[14], draw.constants.projection.m[15], bounds);
        }
    }
    // The draw.
    GLenum mode;
    switch (draw.primitive) {
        case PrimPointList: mode = GL_POINTS; break;
        case PrimLineList: mode = GL_LINES; break;
        case PrimLineStrip: mode = GL_LINE_STRIP; break;
        case PrimTriangleStrip: mode = GL_TRIANGLE_STRIP; break;
        default: mode = GL_TRIANGLES; break;  // triangle list, and the fan (expanded above)
    }
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexGl);
    if (fan || draw.indexed) {
        glDrawElements(mode, (GLsizei)drawCount, indexType, (const void*)indexOffset);
    } else {
        glDrawArrays(mode, (GLint)draw.vertexStart, (GLsizei)draw.vertexCount);
    }
    d->stats.draws++;
    d->stats.passes++;
    // Post marks: a multisampled target owes a resolve; an X8R8G8B8 target's sample shadow is stale.
    if (draw.color->msaa != 0) {
        draw.color->needsResolve = true;
    }
    if (draw.color->swizzle == Swizzle::AlphaOne) {
        draw.color->dirtyShadow = true;
    }
}

void Clear(Device* d, Texture* color, Texture* depth, unsigned flags, uint32_t colorArgb, float z, unsigned stencil,
           const int32_t* rects, unsigned rectCount) {
    if (d == nullptr) {
        return;
    }
    // The draw probe's pass tracking and sampling (see its note above Draw): a world clear (colour + Z) opens the
    // world pass and samples the frame; an interface Z-clear (Z, no colour) opens the interface pass.
    if (ifaceProbe() && (flags & kClearZ) != 0) {
        bool world = (flags & kClearTarget) != 0;
        if (world) {
            s_frame++;
            s_probeFrame = s_frame <= 3 || s_frame % 32 == 0;
        }
        s_pass = world ? 1 : 2;
        s_probeDraw = 0;
    }
    AttachDrawFbo(d, color, depth);
    glClearColor(((colorArgb >> 16) & 0xff) / 255.0f, ((colorArgb >> 8) & 0xff) / 255.0f, (colorArgb & 0xff) / 255.0f,
                 ((colorArgb >> 24) & 0xff) / 255.0f);
    glClearDepthf(z);
    glClearStencil((int)stencil);
    GLenum bits = 0;
    if ((flags & kClearTarget) != 0 && color != nullptr) {
        bits |= GL_COLOR_BUFFER_BIT;
    }
    if ((flags & kClearZ) != 0 && depth != nullptr) {
        bits |= GL_DEPTH_BUFFER_BIT;
    }
    if ((flags & kClearStencil) != 0 && depth != nullptr && depth->hasStencil) {
        bits |= GL_STENCIL_BUFFER_BIT;
    }
    // The Z-clear probe (PIRATES_ZCLEARDBG, the /zcleardbg cmdline line): what a Z clear reached -- a null depth
    // target drops the depth bit here without a word, and the scissor test and the viewport scope whatever is
    // left. The attachments are the ones drawFbo has after the re-attach above. Inert otherwise.
    static const bool zClearProbe = getenv("PIRATES_ZCLEARDBG") != nullptr;
    if (zClearProbe && (flags & kClearZ) != 0) {
        static unsigned remaining = 20;
        static unsigned calls = 0;
        calls++;
        if (remaining > 0 || calls % 128 == 0) {
            if (remaining > 0) {
                remaining--;
            }
            GLint viewport[4] = {0, 0, 0, 0};
            glGetIntegerv(GL_VIEWPORT, viewport);
            Log("zclear gl #%u: flags %x bits %x | color %s %ux%u | depth %s %ux%u stencil %u | fboColor %u "
                "fboDepth %u | scissor-test %s | vp %d,%d %dx%d",
                calls, (unsigned)flags, bits, color != nullptr ? "yes" : "null",
                color != nullptr ? (unsigned)color->width : 0u, color != nullptr ? (unsigned)color->height : 0u,
                depth != nullptr ? "yes" : "null", depth != nullptr ? (unsigned)depth->width : 0u,
                depth != nullptr ? (unsigned)depth->height : 0u,
                depth != nullptr && depth->hasStencil ? 1u : 0u, d->fboColor, d->fboDepth,
                glIsEnabled(GL_SCISSOR_TEST) ? "on" : "off", viewport[0], viewport[1], viewport[2], viewport[3]);
        }
    }
    if (bits == 0) {
        return;
    }
    if (rects == nullptr || rectCount == 0) {
        glDisable(GL_SCISSOR_TEST);
        glClear(bits);
    } else {
        glEnable(GL_SCISSOR_TEST);
        for (unsigned i = 0; i < rectCount; i++) {
            int32_t l = std::max(0, rects[4 * i]);
            int32_t t = std::max(0, rects[4 * i + 1]);
            int32_t r = rects[4 * i + 2];
            int32_t b = rects[4 * i + 3];
            if (color != nullptr) {
                r = std::min(r, (int32_t)color->width);
                b = std::min(b, (int32_t)color->height);
            }
            if (r <= l || b <= t) {
                continue;
            }
            glScissor(l, t, r - l, b - t);
            glClear(bits);
            d->stats.clearQuads++;
        }
        glDisable(GL_SCISSOR_TEST);
    }
    if (color != nullptr) {
        if (color->msaa != 0) {
            color->needsResolve = true;
        }
        if (color->swizzle == Swizzle::AlphaOne) {
            color->dirtyShadow = true;
        }
    }
}

// ---- Texel-rectangle copies -------------------------------------------------------------------------

bool StretchRect(Device* d, Texture* source, const int32_t* sourceRect, Texture* destination,
                 const int32_t* destinationRect, bool linear) {
    if (d == nullptr || source == nullptr || destination == nullptr || source == destination || source->isDepth ||
        destination->isDepth) {
        return false;
    }
    int32_t s[4] = {0, 0, (int32_t)source->width, (int32_t)source->height};
    int32_t t[4] = {0, 0, (int32_t)destination->width, (int32_t)destination->height};
    if (sourceRect != nullptr) {
        memcpy(s, sourceRect, sizeof(s));
    }
    if (destinationRect != nullptr) {
        memcpy(t, destinationRect, sizeof(t));
    }
    if (s[2] <= s[0] || s[3] <= s[1] || t[2] <= t[0] || t[3] <= t[1] || s[0] < 0 || s[1] < 0 ||
        s[2] > (int32_t)source->width || s[3] > (int32_t)source->height) {
        return false;
    }
    ResolveIfPending(d, source);
    ResolveIfPending(d, destination);
    bool sameSize = (s[2] - s[0]) == (t[2] - t[0]) && (s[3] - s[1]) == (t[3] - t[1]);
    bool inside = t[0] >= 0 && t[1] >= 0 && t[2] <= (int32_t)destination->width && t[3] <= (int32_t)destination->height;
    if (source->format == destination->format && sameSize && inside && destination->msaa == 0) {
        // A blit: source and destination as the read/draw framebuffers (the utility pair, re-attached and then
        // invalidated so a later resolve re-attaches it).
        GLuint srcTex = source->tex, dstTex = destination->tex;
        glBindFramebuffer(GL_READ_FRAMEBUFFER, d->resolveFbo);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, srcTex, 0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, d->copyFbo);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dstTex, 0);
        glBlitFramebuffer(s[0], s[1], s[2], s[3], t[0], t[1], t[2], t[3], GL_COLOR_BUFFER_BIT, GL_NEAREST);
        d->resolveMsaa = 0;
        d->resolveTex = 0;
        HasError("stretch blit");
        return true;
    }
    if (!destination->renderTarget) {
        if (TraceDraws()) {
            Log("stretch refused: destination renderTarget false (%ux%u)", destination->width, destination->height);
        }
        return false;
    }
    // The quad path: the destination rect as the viewport, the scissor clamped inside it (empty returns true), and
    // the source rectangle sampled through the blit program (its v endpoints swapped for a texture destination).
    AttachDrawFbo(d, destination, nullptr);
    glViewport(t[0], t[1], t[2] - t[0], t[3] - t[1]);
    if (TraceDraws()) {
        // The movie's scaling path, from the GL side: the destination texture's real size against the rect it is
        // scaled into. A 640x480 movie into an 800x600 back buffer with a full-back-buffer viewport must fill it; a
        // picture in a corner box means these numbers disagree with that somewhere.
        static unsigned quadLogs = 0;
        if (quadLogs < 6) {
            quadLogs++;
            Log("stretch quad: dst tex %ux%u msaa %u, src tex %ux%u, viewport %d,%d %dx%d", destination->width,
                destination->height, destination->msaa, source->width, source->height, t[0], t[1], t[2] - t[0],
                t[3] - t[1]);
        }
    }
    int x1 = std::max(0, t[0]), y1 = std::max(0, t[1]);
    int x2 = std::min((int32_t)destination->width, t[2]), y2 = std::min((int32_t)destination->height, t[3]);
    if (x2 <= x1 || y2 <= y1) {
        return true;
    }
    glScissor(x1, y1, x2 - x1, y2 - y1);
    glEnable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    if (source->swizzle == Swizzle::AlphaOne) {
        EnsureSampleShadow(d, source);
    }
    float uv[4] = {(float)s[0] / source->width, (float)s[3] / source->height, (float)s[2] / source->width,
                   (float)s[1] / source->height};
    bool throughShadow = (source->swizzle == Swizzle::AlphaOne && source->shadowTex != 0);
    BlitFullscreen(d, source, throughShadow, linear, uv, false);
    if (TraceDraws()) {
        // One-shot, straight after the draw: the destination's own pixels read back through copyFbo. The centre says
        // whether the draw landed at all; a point past the source's 1:1 box (x past 640 of the 800-wide back buffer,
        // at any y -- the box's x extent does not depend on the y flip) says whether the quad filled the destination
        // or was clipped. The viewport and scissor as GL holds them say whether the calls above took.
        static unsigned probeLogs = 0;
        if (probeLogs < 2) {
            probeLogs++;
            GLint vp[4] = {0, 0, 0, 0};
            glGetIntegerv(GL_VIEWPORT, vp);
            GLint sc[4] = {0, 0, 0, 0};
            glGetIntegerv(GL_SCISSOR_BOX, sc);
            glBindFramebuffer(GL_FRAMEBUFFER, d->copyFbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destination->tex, 0);
            const int probeX[3] = {(int)(destination->width / 2), (int)destination->width - (int)(destination->width / 8),
                                   (int)destination->width - (int)(destination->width / 8)};
            const int probeY[3] = {(int)(destination->height / 2), (int)(destination->height / 2),
                                   (int)destination->height - (int)(destination->height / 8)};
            uint8_t rgb[3][4] = {{0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}};
            for (int i = 0; i < 3; i++) {
                glReadPixels(probeX[i], probeY[i], 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgb[i]);
            }
            Log("stretch probe %u: fboColor %u dst tex %u, vp %d,%d %dx%d, scissor %d,%d %dx%d, "
                "px(%d,%d)=%u,%u,%u px(%d,%d)=%u,%u,%u px(%d,%d)=%u,%u,%u",
                probeLogs, d->fboColor, destination->tex, vp[0], vp[1], vp[2], vp[3], sc[0], sc[1], sc[2], sc[3],
                probeX[0], probeY[0], rgb[0][0], rgb[0][1], rgb[0][2], probeX[1], probeY[1], rgb[1][0], rgb[1][1],
                rgb[1][2], probeX[2], probeY[2], rgb[2][0], rgb[2][1], rgb[2][2]);
        }
    }
    glDisable(GL_SCISSOR_TEST);
    if (destination->msaa != 0) {
        destination->needsResolve = true;
    }
    if (destination->swizzle == Swizzle::AlphaOne) {
        destination->dirtyShadow = true;
    }
    return true;
}

bool CopyTexture(Device* d, Texture* source, unsigned sourceLevel, Texture* destination, unsigned destinationLevel) {
    if (d == nullptr || source == nullptr || destination == nullptr || source->format != destination->format) {
        return false;
    }
    if (destination->msaa != 0) {
        // No blit into samples: the whole level through StretchRect's quad path.
        return sourceLevel == 0 && destinationLevel == 0 && source->width == destination->width &&
               source->height == destination->height && StretchRect(d, source, nullptr, destination, nullptr, false);
    }
    ResolveIfPending(d, source);
    ResolveIfPending(d, destination);
    GLuint w = std::max(1u, source->width >> sourceLevel), h = std::max(1u, source->height >> sourceLevel);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, d->resolveFbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, source->tex, sourceLevel);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, d->copyFbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, destination->tex, destinationLevel);
    glBlitFramebuffer(0, 0, (GLsizei)w, (GLsizei)h, 0, 0, (GLsizei)w, (GLsizei)h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    d->resolveMsaa = 0;
    d->resolveTex = 0;
    HasError("copy texture");
    return true;
}

// ---- Present and readback ----------------------------------------------------------------------------

void Present(Device* d) {
    if (d == nullptr) {
        return;
    }
    // The present split's clock: time inside this call (render, blit, swap) against the game's work between calls.
    const uint64_t enterCounter = SDL_GetPerformanceCounter();
    // The GPU-time query's frame ends here: everything between this and the next Present's restart is the frame's
    // draw work; the present blit and the swap that follows are outside it.
    if (d->gpuTimerOn && d->gpuQuery != 0) {
        glEndQuery(GL_TIME_ELAPSED);
    }
    Texture* back = d->backBuffer;
    // One-shot diagnostic: dump the back buffer and (after the blit) the default framebuffer, so a wrong picture is
    // told apart between "the draws filled the back buffer with this", "the blit changes it" and "the window keeps
    // something else". Selected frames early and late, each its own file.
    const char* dumpDir = TraceDraws() ? getenv("PIRATES_D3D9GLES_DUMP") : nullptr;
    auto wantDump = [&](unsigned long long after) {
        return dumpDir != nullptr && *dumpDir != 0 &&
               (after <= 3 || after == 10 || after == 30 || after == 100 || after == 300);
    };
    auto writeRaw = [&](const char* what, unsigned long long n, const uint8_t* data, unsigned w, unsigned h,
                        unsigned pitch) {
        std::string make = std::string("mkdir -p '") + dumpDir + "'";
        if (system(make.c_str()) != 0) {
            return;
        }
        std::string path = std::string(dumpDir) + "/" + what + "_" + std::to_string(n) + ".raw";
        if (FILE* file = fopen(path.c_str(), "wb")) {
            uint32_t head[3] = {w, h, pitch};
            fwrite(head, 1, sizeof(head), file);
            fwrite(data, 1, (size_t)h * pitch, file);
            fclose(file);
        }
    };
    if (back != nullptr && wantDump(d->presented + 1)) {
        std::vector<uint8_t> rgba;
        unsigned pitch = 0;
        if (ReadLevelAsRgba8(d, back, 0, &rgba, &pitch)) {
            writeRaw("backbuffer", d->presented + 1, rgba.data(), back->width, back->height, pitch);
        }
    }
    if (back != nullptr) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        int pixelWidth = 0, pixelHeight = 0;
        SDL_GetWindowSizeInPixels(d->window, &pixelWidth, &pixelHeight);
        if (pixelWidth <= 0 || pixelHeight <= 0) {
            pixelWidth = d->width;
            pixelHeight = d->height;
        }
        // One-shot, on the first presented frame (a movie frame: the movies present themselves): the back buffer's
        // real texture size against the window's. The movie's StretchRect scales between these two, so a mismatch
        // here is a movie drawn in a corner box instead of across the screen.
        if (d->presented == 0) {
            Log("present 0: backbuffer GL %ux%u %u samples, window %dx%d, device %dx%d", back->width, back->height,
                back->samples, pixelWidth, pixelHeight, d->width, d->height);
        }
        glViewport(0, 0, pixelWidth, pixelHeight);
        glDisable(GL_SCISSOR_TEST);
        // fb0 as it stands before the present blit: if this already shows the wrong picture and the post-blit read
        // shows the same, the blit never reaches fb0 and the window's content comes from somewhere else entirely.
        if (wantDump(d->presented + 1)) {
            std::vector<uint8_t> pre((size_t)pixelWidth * pixelHeight * 4, 0);
            glReadPixels(0, 0, pixelWidth, pixelHeight, GL_RGBA, GL_UNSIGNED_BYTE, pre.data());
            if (!HasError("present pre readback")) {
                writeRaw("windowpre", d->presented + 1, pre.data(), (unsigned)pixelWidth, (unsigned)pixelHeight,
                         (unsigned)pixelWidth * 4);
            }
        }
        const float full[4] = {0.0f, 0.0f, 1.0f, 1.0f};
        BlitFullscreen(d, back, false, true, full, true);  // the default framebuffer is Y-up: unswapped, alpha one
        // The window as the blit left it, before the swap: the back buffer says what the frame was, this says what
        // the window actually received. A difference here is the blit or the surface, not the game's draws.
        if (wantDump(d->presented + 1)) {
            std::vector<uint8_t> rgba((size_t)pixelWidth * pixelHeight * 4, 0);
            glReadPixels(0, 0, pixelWidth, pixelHeight, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
            if (!HasError("present window readback")) {
                writeRaw("window", d->presented + 1, rgba.data(), (unsigned)pixelWidth, (unsigned)pixelHeight,
                         (unsigned)pixelWidth * 4);
            }
        }
        // The lens probe's frame (PIRATES_LENSDBG): the back buffer as the probed frame drew it, so the black lens
        // and any square around it are told apart offline between the draws and the blit (the same raw format as
        // the startup dumps). The flag is consumed either way.
        if (d->lensProbePending) {
            d->lensProbePending = false;
            const char* lensDir = getenv("PIRATES_D3D9GLES_DUMP");
            if (lensDir != nullptr && *lensDir != 0) {
                std::vector<uint8_t> rgba;
                unsigned pitch = 0;
                if (ReadLevelAsRgba8(d, back, 0, &rgba, &pitch)) {
                    std::string make = std::string("mkdir -p '") + lensDir + "'";
                    if (system(make.c_str()) == 0) {
                        std::string path =
                            std::string(lensDir) + "/lens_back_" + std::to_string(d->presented) + ".raw";
                        if (FILE* file = fopen(path.c_str(), "wb")) {
                            uint32_t head[3] = {back->width, back->height, pitch};
                            fwrite(head, 1, sizeof(head), file);
                            fwrite(rgba.data(), 1, (size_t)back->height * pitch, file);
                            fclose(file);
                        }
                    }
                }
            }
        }
    }
    SDL_GL_SwapWindow(d->window);
    d->presented++;
    const uint64_t freq = SDL_GetPerformanceFrequency();
    d->statsInPresentNs += (int64_t)((SDL_GetPerformanceCounter() - enterCounter) * 1000000000LL / (freq ? freq : 1));
    d->lastProgram = 0;  // program switches are counted within a frame; the blit's program does not count as one
    // The GPU-time query: read the frame that just ended (the swap has run the GPU past its end, so this does not
    // wait), then start the next frame's on the same object. Any GL error here turns the timer off for the run.
    if (d->gpuTimerOn) {
        if (d->gpuQuery == 0) {
            glGenQueries(1, &d->gpuQuery);
        }
        if (d->gpuQuery == 0) {
            d->gpuTimerOn = false;
            snprintf(d->gpuOffReason, sizeof(d->gpuOffReason), "gen");
            Log("gpu timer off: query generation failed");
        } else {
            if (d->statGpuPending) {
                PFN_glGetQueryObjectui64v read64 = GetQueryObjectui64v();
                PFN_glGetQueryObjectuiv read32 = read64 != nullptr ? nullptr : GetQueryObjectuiv();
                if (read64 == nullptr && read32 == nullptr) {
                    d->gpuTimerOn = false;
                    snprintf(d->gpuOffReason, sizeof(d->gpuOffReason), "no read");
                    Log("gpu timer off: neither query-result read exists on this stack");
                } else if (read64 != nullptr) {
                    GLuint64 ns = 0;
                    read64(d->gpuQuery, GL_QUERY_RESULT, &ns);
                    if (HasError("gpu query result")) {
                        d->gpuTimerOn = false;
                        snprintf(d->gpuOffReason, sizeof(d->gpuOffReason), "read");
                        Log("gpu timer off: the result read errors on this stack");
                    } else {
                        d->statGpuNs += ns;
                        d->statGpuDone++;
                    }
                } else {
                    // The 32-bit read: the low 32 ns of the elapsed time. A frame would have to run 4.3 s for the
                    // high bits to matter; the stats would show an implausibly small gpu N if they ever did.
                    GLuint ns = 0;
                    read32(d->gpuQuery, GL_QUERY_RESULT, &ns);
                    if (HasError("gpu query result")) {
                        d->gpuTimerOn = false;
                        snprintf(d->gpuOffReason, sizeof(d->gpuOffReason), "read");
                        Log("gpu timer off: the result read errors on this stack");
                    } else {
                        d->statGpuNs += ns;
                        d->statGpuDone++;
                    }
                }
            }
            if (d->gpuTimerOn) {
                glBeginQuery(GL_TIME_ELAPSED, d->gpuQuery);
                if (HasError("gpu query begin")) {
                    d->gpuTimerOn = false;
                    snprintf(d->gpuOffReason, sizeof(d->gpuOffReason), "begin");
                    Log("gpu timer off: the queries error on this stack");
                } else {
                    d->statGpuPending = true;
                }
            }
        }
    }
    // The frame-stats log: every 60 frames, one line -- wall time per frame and draws per frame. CPU-bound shows a
    // high draw count with the wall time tracking it; a low draw count with a long wall time points at the GPU or
    // a stall, and the present split says which: a high "present" share is the blit/swap (GPU or a vsync wait),
    // a high "game" share the engine's own update between frames. (A GL_TIME_ELAPSED GPU timer was tried here and
    // removed: it upset the emulator's ANGLE stack -- INVALID_OPERATION on every blit after the first campaign draw.)
    d->statsFrames++;
    d->frameDraws += d->drawsThisFrame;
    d->drawsThisFrame = 0;
    int64_t nowMs = (int64_t)SDL_GetTicks();  // SDL3's SDL_GetTicks is already 64-bit
    if (d->statsLastMs == 0) {
        d->statsLastMs = nowMs;
    }
    int64_t spanMs = nowMs - d->statsLastMs;
    // Every 60 frames, or every 4 s once a few frames are in (a crawling scene would otherwise log nothing).
    if (d->statsFrames >= 60 || (spanMs >= 4000 && d->statsFrames >= 5)) {
        double msPerFrame = spanMs > 0 ? (double)spanMs / (double)d->statsFrames : 0.0;
        double fps = spanMs > 0 ? (double)d->statsFrames * 1000.0 / (double)spanMs : 0.0;
        double drawsPerFrame = (double)d->frameDraws / (double)d->statsFrames;
        double msInPresent = (double)d->statsInPresentNs / 1e6 / (double)d->statsFrames;
        double msGpu = d->statGpuDone > 0 ? (double)d->statGpuNs / 1e6 / (double)d->statGpuDone : 0.0;
        double f = (double)d->statsFrames;
        // The back buffer's size rides along (the fill-cost questions all hinge on it) and the GPU timer states
        // itself: "gpu off" means the queries errored on this stack at some Present (the one-shot line said why,
        // at startup); "n=" is the reads that landed in this window (0 with the timer on = the reads return nothing).
        Texture* statsBack = d->backBuffer;
        char gpuText[64];
        if (!d->gpuTimerOn) {
            snprintf(gpuText, sizeof(gpuText), "gpu off(%s)", d->gpuOffReason[0] != 0 ? d->gpuOffReason : "?");
        } else {
            snprintf(gpuText, sizeof(gpuText), "gpu %.1f n=%llu", msGpu, d->statGpuDone);
        }
        // The stage census (the variant pool's fuel): the fixed-function pixel stage's draws per active-stage
        // count in the window ("ffst 1:210 2:98"), and of those the mixed ones (translated vertex stage, which
        // take the uber pixel stage). Empty buckets are left out.
        char ffText[192] = "ffst";
        size_t fn = 4;
        for (unsigned i = 0; i <= kFFStages && fn + 24 < sizeof(ffText); i++) {
            if (d->statFfStages[i] == 0) {
                continue;
            }
            char part[24];
            int pn = snprintf(part, sizeof(part), " %u:%llu", i, d->statFfStages[i]);
            if (pn <= 0 || fn + (size_t)pn >= sizeof(ffText)) {
                break;
            }
            memcpy(ffText + fn, part, (size_t)pn);
            fn += (size_t)pn;
        }
        if (d->statFfMixed != 0 && fn + 24 < sizeof(ffText)) {
            char part[24];
            int pn = snprintf(part, sizeof(part), " mixed:%llu", d->statFfMixed);
            if (pn > 0 && fn + (size_t)pn < sizeof(ffText)) {
                memcpy(ffText + fn, part, (size_t)pn);
                fn += (size_t)pn;
            }
        }
        ffText[fn] = '\0';
        Log("frame stats: %.1f ms/frame (%.1f fps), res %ux%u, %.0f draws/frame (%.0f tris, max %.0f), "
            "%.1f ms present / %.1f ms game, %s | "
            "fbo %.1f off %.1f resolve %.1f shadow %.1f up %.1f vbuf %.1f (%.0f KB/frame) tex %.1f (%.0f KB/frame) "
            "prog %.1f | %s",
            msPerFrame, fps, statsBack != nullptr ? statsBack->width : d->width,
            statsBack != nullptr ? statsBack->height : d->height, drawsPerFrame, (double)d->statTris / f,
            (double)d->statMaxTris, msInPresent, msPerFrame - msInPresent, gpuText,
            (double)d->statFboSwitches / f, (double)d->statOffTargets / f, (double)d->statResolves / f,
            (double)d->statShadows / f,
            (double)d->statUpUploads / f, (double)d->statBufUploads / f, (double)d->statBufBytes / f / 1024.0,
            (double)d->statTexUploads / f, (double)d->statTexBytes / f / 1024.0, (double)d->statProgSwitches / f,
            ffText);
        // The buffer census (PIRATES_D3D9GLES_BUFTRACE): the window's top buffers by uploaded bytes, with their lock
        // counts -- whole-buffer rewrites (full ~= locks) say the uploads are mandatory; partial locks say a
        // dirty-range upload pays. Then the per-buffer counters reset for the next window.
        if (BufTrace()) {
            std::vector<Buffer*> active;
            for (Buffer* b : d->buffers) {
                if (b->uploads != 0 || b->locks != 0) {
                    active.push_back(b);
                }
            }
            std::sort(active.begin(), active.end(), [](Buffer* a, Buffer* b) {
                return a->uploadBytes != b->uploadBytes ? a->uploadBytes > b->uploadBytes
                                                        : a->uploads > b->uploads;
            });
            unsigned long long totLocks = 0, totLockBytes = 0, totFull = 0, totUp = 0, totUpBytes = 0;
            for (Buffer* b : d->buffers) {
                totLocks += b->locks;
                totLockBytes += b->lockBytes;
                totFull += b->fullLocks;
                totUp += b->uploads;
                totUpBytes += b->uploadBytes;
            }
            char line[1024];
            int n = snprintf(line, sizeof(line),
                             "bufs: live %zu, %llu frames, +%llu/-%llu, %llu locks (%llu full, %.0f KB) -> "
                             "%llu uploads (%.0f KB) | top:",
                             d->buffers.size(), d->statsFrames, d->statBufCreated, d->statBufDestroyed, totLocks,
                             totFull, (double)totLockBytes / 1024.0, totUp, (double)totUpBytes / 1024.0);
            unsigned shown = 0;
            for (Buffer* b : active) {
                if (shown >= 8 || (size_t)n >= sizeof(line) - 96) {
                    break;
                }
                int pn = snprintf(line + n, sizeof(line) - (size_t)n, " %p sz=%zu up=%llu/%.0fKB lk=%llu/%.0fKB f=%llu",
                                  (void*)b, b->length, b->uploads, (double)b->uploadBytes / 1024.0, b->locks,
                                  (double)b->lockBytes / 1024.0, b->fullLocks);
                if (pn > 0) {
                    n += pn;
                    shown++;
                }
            }
            Log("%s", line);
            for (Buffer* b : d->buffers) {
                b->locks = b->lockBytes = b->fullLocks = b->uploads = b->uploadBytes = 0;
            }
        }
        // The bisect's rankings for this window (inert unless /gpudraw or /cpudraw: no rows ever fill otherwise).
        LogDrawCostRanking(d, f);
        LogCpuDrawCostRanking(d, f);
        d->statWindows++;
        d->statsFrames = 0;
        d->frameDraws = 0;
        d->statsInPresentNs = 0;
        d->statGpuNs = 0;
        d->statGpuDone = 0;
        d->statFboSwitches = 0;
        d->statOffTargets = 0;
        d->statResolves = 0;
        d->statShadows = 0;
        d->statUpUploads = 0;
        d->statBufUploads = 0;
        d->statBufBytes = 0;
        d->statBufCreated = 0;
        d->statBufDestroyed = 0;
        d->statTexUploads = 0;
        d->statTexBytes = 0;
        d->statProgSwitches = 0;
        d->statTris = 0;
        d->statMaxTris = 0;
        memset(d->statFfStages, 0, sizeof(d->statFfStages));
        d->statFfMixed = 0;
        d->statsLastMs = nowMs;
    }
    // A TraceDraws heartbeat: the first frame and then every 300th, so a stalled or crawling render loop is visible
    // in the log even when the draw trace itself has gone quiet.
    if (TraceDraws() && (d->presented == 1 || d->presented % 300 == 0)) {
        Log("present %llu", (unsigned long long)d->presented);
    }
}

Texture* BackBuffer(Device* d) {
    return d != nullptr ? d->backBuffer : nullptr;
}

bool ReadBackBuffer(Device* d, void* destination, size_t pitch) {
    if (d == nullptr || d->backBuffer == nullptr) {
        return false;
    }
    return TextureReadback(d, d->backBuffer, 0, destination, (unsigned)pitch);
}

uint64_t FramesPresented(const Device* d) {
    return d != nullptr ? d->presented : 0;
}

// ---- Lifecycle ------------------------------------------------------------------------------------

const char* DeviceName() {
    return GlobalCaps().name.c_str();
}

bool SupportsSampleCount(unsigned samples) {
    if (samples <= 1) {
        return true;
    }
    return GlobalCaps().maxSamples >= samples;
}

unsigned EffectiveSamples(unsigned requested) {
    const char* env = std::getenv("PIRATES_D3D9GLES_MSAA");
    if (env != nullptr) {
        int forced = std::atoi(env);
        if (forced > 0) {
            requested = (unsigned)forced;
        }
    }
    if (requested <= 1) {
        return 1;
    }
    const Caps& caps = GlobalCaps();
    static const unsigned counts[3] = {8, 4, 2};
    for (unsigned c : counts) {
        if (c <= requested && c <= caps.maxSamples) {
            return c;
        }
    }
    return 1;
}

Device* Create(void* sdlWindow, int width, int height, unsigned samples, unsigned presentInterval, char* error,
               size_t errorSize) {
    SDL_Window* window = (SDL_Window*)sdlWindow;
    if (window == nullptr || width <= 0 || height <= 0) {
        if (error != nullptr && errorSize > 0) {
            snprintf(error, errorSize, "no window or a non-positive size");
        }
        return nullptr;
    }
    Device* d = new Device();
    d->window = window;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GLContext context = SDL_GL_CreateContext(window);
    if (context == nullptr) {
        if (error != nullptr && errorSize > 0) {
            snprintf(error, errorSize, "SDL_GL_CreateContext: %s", SDL_GetError());
        }
        delete d;
        return nullptr;
    }
    d->context = context;
    d->ownsContext = true;
    SDL_GL_MakeCurrent(window, context);
    g_glThread = gettid();
    Log("GL thread tid=%d", (int)g_glThread);
    GLint maxTexUnits = 0;
    glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &maxTexUnits);
    Log("GL_RENDERER=%s GL_VERSION=%s GL_MAX_TEXTURE_IMAGE_UNITS=%d", (const char*)glGetString(GL_RENDERER),
        (const char*)glGetString(GL_VERSION), (int)maxTexUnits);
    // The real context's caps refresh the process cache (the game may have asked DeviceName before this).
    QueryCapsInto(&g_caps);
    g_caps.queried = true;
    d->hasS3tc = g_caps.s3tc;
    d->hasAniso = g_caps.aniso;
    d->maxAnisotropy = g_caps.maxAniso;
    d->maxSamples = g_caps.maxSamples;
    d->maxVertexUniformVectors = g_caps.maxVertexUniformVectors;
    d->maxFragmentUniformVectors = g_caps.maxFragmentUniformVectors;
    if (d->maxFragmentUniformVectors > 0 && d->maxFragmentUniformVectors < 224) {
        Log("the context has only %u fragment uniform vectors; the fixed-function pixel stage wants about 148",
            d->maxFragmentUniformVectors);
    }
    glGenFramebuffers(1, &d->drawFbo);
    glGenFramebuffers(1, &d->texFbo);
    glGenFramebuffers(1, &d->resolveFbo);
    glGenFramebuffers(1, &d->copyFbo);
    glGenVertexArrays(1, &d->emptyVao);
    // The 1x1 transparent-black dummy a null stage binds (sampling an incomplete texture is undefined).
    d->dummyTex = GenTexture();
    glBindTexture(GL_TEXTURE_2D, d->dummyTex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 1);
    const uint8_t zero[4] = {0, 0, 0, 0};
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, zero);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    BuildBackBuffer(d, width, height, samples);
    if (d->backBuffer == nullptr) {
        if (error != nullptr && errorSize > 0) {
            snprintf(error, errorSize, "the back buffer could not be created");
        }
        Destroy(d);
        return nullptr;
    }
    d->presentInterval = presentInterval;
    SDL_GL_SetSwapInterval(presentInterval == 0x80000000u ? 0 : 1);
    const char* cache = std::getenv("PIRATES_D3D9GLES_CACHE");
    if (cache == nullptr || strcmp(cache, "0") != 0) {
        char* path = SDL_GetPrefPath(nullptr, "pirates");
        if (path != nullptr) {
            d->cacheDir = std::string(path) + "d3d9gles";
            SDL_free(path);
        }
    }
    return d;
}

void Destroy(Device* d) {
    if (d == nullptr) {
        return;
    }
    DestroyBackBuffer(d);
    for (auto& ff : d->ffPrograms) {
        if (ff.program != 0) {
            glDeleteProgram(ff.program);
        }
    }
    if (d->blitProgram != 0) {
        glDeleteProgram(d->blitProgram);
    }
    for (auto& kv : d->programs) {
        if (kv.second.program != 0) {
            glDeleteProgram(kv.second.program);
        }
    }
    for (auto& tr : d->upStreams) {
        if (tr.buffer != 0) {
            glDeleteBuffers(1, &tr.buffer);
        }
    }
    if (d->upIndex.buffer != 0) {
        glDeleteBuffers(1, &d->upIndex.buffer);
    }
    if (d->dummyTex != 0) {
        glDeleteTextures(1, &d->dummyTex);
    }
    if (d->emptyVao != 0) {
        glDeleteVertexArrays(1, &d->emptyVao);
    }
    if (d->drawFbo != 0) glDeleteFramebuffers(1, &d->drawFbo);
    if (d->texFbo != 0) glDeleteFramebuffers(1, &d->texFbo);
    if (d->resolveFbo != 0) glDeleteFramebuffers(1, &d->resolveFbo);
    if (d->copyFbo != 0) glDeleteFramebuffers(1, &d->copyFbo);
    if (d->ownsContext && d->context != nullptr) {
        SDL_GL_MakeCurrent(d->window, nullptr);
        SDL_GL_DestroyContext(d->context);
        d->context = nullptr;
    }
    delete d;
}

bool Resize(Device* d, int width, int height, unsigned samples, unsigned presentInterval) {
    if (d == nullptr || width <= 0 || height <= 0) {
        return false;
    }
    BuildBackBuffer(d, width, height, samples);
    if (d->backBuffer == nullptr) {
        return false;
    }
    d->presentInterval = presentInterval;
    SDL_GL_SetSwapInterval(presentInterval == 0x80000000u ? 0 : 1);
    return true;
}

Stats GetStats(const Device* d) {
    Stats s = {};
    if (d == nullptr) {
        return s;
    }
    s = d->stats;
    s.pipelineCount = (d->blitProgram != 0 ? 1 : 0);
    for (const auto& ff : d->ffPrograms) {
        if (ff.program != 0) {
            s.pipelineCount++;
        }
    }
    for (const auto& kv : d->programs) {
        if (kv.second.program != 0) {
            s.pipelineCount++;
        }
    }
    return s;
}

}  // namespace d3d9gles::gl
