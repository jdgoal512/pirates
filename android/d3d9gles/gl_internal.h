// What gl_backend.cpp holds: the GL objects behind the opaque handles of gl_backend.h, in the shape of
// macos/d3d9metal's mtl_internal.h. The differences the GLES side forces:
// - No encoders and no shared memory: a Buffer is its CPU shadow (the single source of truth) plus a GL
//   allocation that is (re)filled at the next draw; a Texture is uploaded in place and read back with
//   glReadPixels. There is no frame ring, no retire list and no upload ring here.
// - No sampler objects and no pipeline state objects: sampler state lives on the textures (a per-texture
//   cache of the last-applied D3D parameters, re-applied per draw when it differs) and program state is
//   bound per draw. The fixed-function uber-shader and the translated-shader program cache stand in for
//   Metal's function specialisations and pipelines.
// - The back buffer and every render target are stored top-first (Direct3D order); the vertex shaders'
//   Y flip and z remap (sm1_translate's GLSL tail) put the picture there, and Present scales it back onto
//   the window. Viewports, scissors and clears therefore take the Direct3D rectangles as they are.
#pragma once

#include <GLES3/gl3.h>
#include <SDL3/SDL.h>

#include <string>
#include <unordered_map>
#include <vector>

#include "ff_shared.h"
#include "gl_backend.h"
#include "log.h"
#include "pso_cache.h"

namespace d3d9gles::gl {

struct Texture {
    GLuint tex = 0;               // where the contents live: a colour texture (the resolve target of a multisampled
                                  // one), or -- for depth -- the renderbuffer itself, multisampled when samples > 1
    GLuint msaa = 0;              // a multisampled colour renderbuffer (samples > 1 only); `tex` resolves from it
    PixFmt format = PixFmt::None;
    Swizzle swizzle = Swizzle::None;
    uint32_t width = 0, height = 0, levels = 1;
    bool renderTarget = false;
    uint32_t samples = 1;
    bool isDepth = false;
    bool hasStencil = false;
    // What the texture actually stores, which is not always what it was created as: a BC format this context had
    // no S3TC for became RGBA8 (decoded on upload, never readable), and D3DFMT_A8 has no ES 3.0 packing, so it
    // stores RGBA8 with the alpha under (0, 0, 0, a) -- what Direct3D samples it as. Readback uses these.
    GLenum storeFormat = 0;       // the GL format glReadPixels takes (the 32-bit colours read back as GL_RGBA,
                                  // R/B swapped on the CPU back to Direct3D's BGRA order)
    unsigned storeBytes = 0;      // bytes per texel of the stored form
    Conv lastConv = Conv::None;   // the conversion the last upload ran (readback inverts it)
    bool bcDecoded = false;       // a BC format stored as decoded RGBA8 (no S3TC): never readable back
    bool dirtyShadow = false;     // an X8R8G8B8 target was drawn into or cleared since the sample shadow was filled
    GLuint shadowTex = 0;         // the X8R8G8B8 sample shadow (alpha forced to 1); 0 until first sampled
    bool needsResolve = false;    // the multisampled samples hold a frame `tex` does not have yet
    // The sampler parameters this texture's GL object last got (GLES has no sampler objects: every draw re-checks
    // and re-applies what differs from the stage state it is about to sample with). samplerAppliedTo is the object
    // the cached parameters are on: an X8R8G8B8 target samples through its shadow, so the two differ.
    bool samplerValid = false;
    GLuint samplerAppliedTo = 0;
    SamplerDesc lastSampler = {};
};

struct Buffer {
    std::vector<uint8_t> shadow;  // the contents, the single source of truth; locks hand these out
    GLuint gl = 0;                // 0 until the first upload
    bool dirty = false;           // the shadow changed since the last upload
    size_t dirtyLo = 0, dirtyHi = 0;  // the byte range written since the last upload (locks merge into it); the
                                      // upload moves just this -- the census showed locks moving 583 KB/window while
                                      // whole-shadow uploads moved 10 MB (a 42 KB buffer locked ~1 KB at a time)
    uint8_t lastMode = 0;         // LockMode of the last write lock: Discard orphanes the upload, the rest subdata
    size_t length = 0;
    // The buffer census (PIRATES_D3D9GLES_BUFTRACE): per stats-window lock and upload counts, so the fight's
    // 80-100 uploads/frame can be attributed -- which buffers, how big, how often, and whether the locks are
    // whole-buffer rewrites (fullLocks ~= locks: the uploads are mandatory and the lever is elsewhere) or partial
    // (a dirty-range upload then pays). Accumulated only with the trace on; reset at each window's census line.
    unsigned long long locks = 0, lockBytes = 0, fullLocks = 0;
    unsigned long long uploads = 0, uploadBytes = 0;
};

// A translated vs_1_x / ps_1_x stage: self-contained (a device-less ShaderDestroy only needs this), the compiled
// program living in the device's cache under (vsId, psId, colorMask).
struct Shader {
    std::string source;           // the complete GLSL ES 3.00 source (the runtime cache's value, error reports)
    uint8_t stage = 0;            // Sm1Stage
    uint32_t constCount = 0;      // how many cVs/cPs vectors the source declares
    uint32_t coordMask = 0;       // a pixel shader's Sm1Result::coordMask
    uint32_t attrMask = 0;        // a vertex shader's used input registers (bit r: layout(location = r))
    uint32_t samplerMask = 0;     // a pixel shader's Sm1Result::samplerMask (bit n: it samples texture unit n)
    uint64_t id = 0;
};

struct Device {
    SDL_Window* window = nullptr;
    SDL_GLContext context = nullptr;  // the one Create made, when it made one (ownsContext)
    bool ownsContext = false;
    int width = 0, height = 0;    // the back buffer's
    unsigned samples = 1;
    unsigned presentInterval = 0;

    // Frame statistics, logged every 60 frames (the lag triage): draws since the last log and wall time per frame.
    // The present split: nanoseconds accumulated inside Present (the render blit and the swap -- GPU and stall time)
    // against the total; what is left over is the game's own work between frames (update, scene traversal, state).
    unsigned long long statsFrames = 0;
    unsigned long long frameDraws = 0;
    unsigned long long drawsThisFrame = 0;
    int64_t statsLastMs = 0;
    int64_t statsInPresentNs = 0;
    // The structural counters (the lag triage, second round): what the frame's draws make the driver and GPU do
    // beyond the draws themselves. A tile-based GPU (Adreno, Mali) pays a flush per render-target re-attachment, so
    // fboSwitches matters more than the draw count; the uploads and program switches say what the frame churns.
    // Logged per frame with the frame stats, then reset.
    unsigned long long statFboSwitches = 0;
    unsigned long long statResolves = 0;
    unsigned long long statShadows = 0;
    unsigned long long statUpUploads = 0;
    unsigned long long statBufUploads = 0;
    unsigned long long statBufBytes = 0;  // the bytes the game-buffer uploads moved (the KB beside the vbuf count)
    unsigned long long statBufCreated = 0;  // buffer churn, for the census line: a buffer destroyed mid-window takes
    unsigned long long statBufDestroyed = 0;  // its counters with it, so the census can undercount the vbuf column
    // The live buffers, for the census line (PIRATES_D3D9GLES_BUFTRACE): created and destroyed on the render
    // thread only (the same thread the GL work runs on), so no locking; the erase is O(n) over a few hundred.
    std::vector<Buffer*> buffers;
    unsigned long long statTexUploads = 0;
    unsigned long long statTexBytes = 0;
    unsigned long long statProgSwitches = 0;
    unsigned long long statTris = 0;       // triangles issued (list/3, strip/fan minus two), per stats window
    unsigned long long statMaxTris = 0;    // the largest single draw in the window
    unsigned long long statWindows = 0;    // stats lines emitted (the bisect log dedupes per window)
    GLuint lastProgram = 0;  // the last program bound by Draw (reset at Present: switches are counted within a frame)
    // GPU time (GL_TIME_ELAPSED): one query per frame, begun at a Present and ended at the next one's start, so it
    // spans the frame's draws and nothing of the present blit. The result is read after the swap -- and on a
    // GPU-bound frame that read DOES wait (the tablet's fight: game 115 ms = ~20 ms engine + the ~96 ms the read
    // blocks for), which serialises CPU and GPU: stable for A/B measurement, distorting for "how does it feel".
    // Measured 2026-12-21 (headless land battle, 1200x1892): 90 ms/frame with the timer on, 60 with it off -- the
    // read piles the frame's GPU time onto the CPU's, every frame. So the timer is OFF by default now and
    // /gputimer (PIRATES_D3D9GLES_GPUTIMER) turns it on for measurement runs. A stack that errors on the
    // queries disables them for the run, logged once.
    GLuint gpuQuery = 0;
    bool gpuTimerOn = getenv("PIRATES_D3D9GLES_GPUTIMER") != nullptr;
    char gpuOffReason[48] = "not requested";  // why the timer turned off, for the stats line: the one-shot reason
                                              // line fires at startup and scrolls away before a late logcat capture
                                              // starts; "not requested" is the default-off state
    bool statGpuPending = false;  // a query is live (begun at the last Present) and its result is due
    unsigned long long statGpuNs = 0;
    unsigned long long statGpuDone = 0;

    Texture* backBuffer = nullptr;  // owned; Resize replaces it (the handle changes)

    // The framebuffer the draws, clears and copies go through: re-attached when the targets change. `fboColor` is
    // what is attached for it (the multisampled renderbuffer of a multisampled colour target), `fboDepth` the depth
    // renderbuffer bound with it (null when the sample counts do not match -- one log, as on Metal).
    GLuint drawFbo = 0;
    GLuint fboColor = 0;
    GLuint fboDepth = 0;
    bool fboStencil = false;     // the depth renderbuffer is attached as DEPTH_STENCIL (D24S8) rather than DEPTH
    // The lens probe (PIRATES_LENSDBG, the /lensdbg cmdline line): draws into a target that is not the back buffer
    // (the spyglass lens pass among them), per stats window; and the flag a probed frame sets so Present dumps its
    // back buffer beside the probe's readbacks.
    unsigned long long statOffTargets = 0;
    bool lensProbePending = false;
    // A single-attachment framebuffer for reads: readbacks, resolves into `tex`, and the alpha-one shadow blits.
    GLuint texFbo = 0;
    // Two more single-attachment utility framebuffers: resolveFbo is the READ side (a multisampled renderbuffer,
    // or a copy's source) and copyFbo the DRAW side (a copy's destination), so a blit never disturbs drawFbo.
    GLuint resolveFbo = 0, copyFbo = 0;
    GLuint resolveMsaa = 0, resolveTex = 0;   // what resolveFbo/copyFbo currently carry (re-attached on change)
    // An empty vertex array for the utility draws (the game draws leave attribute arrays enabled on the default one).
    GLuint emptyVao = 0;
    // The 1x1 transparent-black texture a null stage binds (GLES sampling of an incomplete texture is undefined,
    // so an explicit zero keeps a disabled stage from bleeding whatever was last bound to the unit).
    GLuint dummyTex = 0;
    // Shader ids: unique and non-zero per device (0 is the fixed-function stage's id in a program key).
    uint64_t nextShaderId = 0;

    // The fixed-function pixel-stage variants: one program per active-stage count (0..kFFStages), each compiled
    // lazily at the first FF draw that needs it, its state read from fc/kw/ccFmt. ESSL 3.00 has no specialization
    // constants, so ff_glsl.h's FFPixelGlslFor generates one source per count -- the uber's 8 unrolled stages cost
    // the fight's fragment stage ~4x a constant-color pixel on Adreno (gpu 184 vs 44 ms, the 2026-12-21 battery),
    // and a draw never runs a stage past its chain's end, so an N-stage unroll is exact. The per-stage bodies are
    // the uber's character for character; only their count differs.
    struct FfProgram {
        GLuint program = 0;
        bool tried = false;   // compile attempted; a failure stays failed and its draws are skipped (logged once)
        GLint fc = -1, kw = -1, ccFmt = -1, dbg = -1;
        GLint tex[8] = {};    // the sampler uniform locations tex0..tex7 (-1 where not declared)
        FFKey lastKey = {};   // kw uploads on key change
        bool keyValid = false;
    };
    FfProgram ffPrograms[kFFStages + 1];
    // The stage census (per stats window): how many draws the fixed-function pixel stage serves per active-stage
    // count, and of those how many carry a translated vertex stage (the mixed draws the variant pool does not yet
    // reach -- they take FFPixelGlslFor(kFFStages), the uber). Says what the specialization pays for.
    unsigned long long statFfStages[kFFStages + 1] = {};
    unsigned long long statFfMixed = 0;

    // The blit program (present, StretchRect, CopyTexture, and the alpha-one shadow blit through its flag).
    GLuint blitProgram = 0;
    bool blitTried = false;
    GLint blitSrc = -1, blitUvRect = -1, blitAlphaOne = -1;

    // Translated-shader programs, one per (vs, ps, BGRA color mask) draw state.
    struct Program {
        GLuint program = 0;
        bool failed = false;      // a compile or link error: the draws that ask for it are skipped (logged once)
        GLint cVs = -1, cPs = -1;
        // The fixed-function half's state, present when one half of the pair is FF (a mixed draw: the FF stage's
        // per-state values come from fc/kw/ccFmt while the translated half uses the fields below).
        GLint fc = -1, kw = -1, ccFmt = -1;
        GLint tex[8] = {};        // the sampler uniform locations tex0..tex7 (-1 where the stage does not declare it)
        GLint exVsHalfPixel = -1, exVsPointSize = -1;
        GLint exPsBumpMat = -1, exPsBumpLum = -1, exPsFogColor = -1, exPsFogParams = -1, exPsMisc = -1;
        uint32_t vsConstCount = 0, psConstCount = 0;
        // The attribute locations the program declares (bit n: layout(location = n)): the fixed-function vertex
        // stage has 0-12, 14, 15; a translated stage has its used input registers. Draw binds or defaults exactly
        // these and disables the rest.
        uint32_t attrMask = 0;
        Sm1VsExtra lastVsExtra = {};
        bool vsExtraValid = false;
        Sm1PsExtra lastPsExtra = {};
        bool psExtraValid = false;
        FFKey lastKey = {};         // a mixed program's fixed-function half: kw uploads on key change
        bool keyValid = false;
    };
    struct ProgramKey {
        uint64_t vs, ps;
        uint32_t mask;
        bool operator==(const ProgramKey& o) const { return vs == o.vs && ps == o.ps && mask == o.mask; }
    };
    struct ProgramKeyHash {
        size_t operator()(const ProgramKey& k) const {
            uint64_t w[3] = {k.vs, k.ps, k.mask};
            return (size_t)HashWords(w, sizeof(w));
        }
    };
    std::unordered_map<ProgramKey, Program, ProgramKeyHash> programs;

    // DrawPrimitiveUP / DrawIndexedPrimitiveUP transient buffers: one per stream slot, subdata'd each draw.
    struct Transient {
        GLuint buffer = 0;
        size_t capacity = 0;
    };
    Transient upStreams[kMaxStreams];
    Transient upIndex;

    bool hasS3tc = false;         // GL_EXT_texture_compression_s3tc: BC textures stay compressed, else decode to RGBA8
    bool hasAniso = false;
    unsigned maxAnisotropy = 1;
    unsigned maxSamples = 1;
    unsigned maxVertexUniformVectors = 0, maxFragmentUniformVectors = 0;

    // The runtime shader-source cache (SDL_GetPrefPath + "/d3d9gles"; PIRATES_D3D9GLES_CACHE=0 turns it off).
    std::string cacheDir;

    Stats stats = {};
    uint64_t presented = 0;
    bool loggedNoDepth = false;   // the mismatched-sample-count draw without depth was logged
};

// gl_backend.cpp's pieces (all in the one file for now; declared here so the shape is visible):
// - The FF uber-shader's ESSL sources (ff_glsl.h) and the blit program's, assembled with the sm1 preludes.
// - Texture create/upload/readback with the Conv conversions and the BC decode; the alpha-one sample shadow.
// - Buffer shadows and their lazy uploads; the UP transients; the fan expansion.
// - Draw: program choice, uniform upload, sampler re-application, attribute binding, raster state, the draw.
// - Present: resolve, scale to the window, swap. Clear: scissor + glClear per rect.

}  // namespace d3d9gles::gl