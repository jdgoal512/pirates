// The OpenGL ES side of libd3d9gles as the Direct3D side sees it: plain C++, opaque handles, no GLES types here (the
// implementation is gl_backend.cpp, which includes the NDK's GLES3 headers). The state enums below carry Direct3D 9's
// numeric values (D3DBLEND_*, D3DCMP_*, ...), so the Direct3D side hands states over without translating them and the
// GL side does the one mapping. This is the GLES counterpart of macos/d3d9metal's metal_backend.h: the same contract,
// the same DrawCall and state blocks, implemented against a state-machine API instead of Metal's encoders.
//
// The differences that shape the implementation:
// - GL is immediate mode: there is no command buffer, and no shared memory with the GPU either. Buffers keep their
//   contents on the CPU (a shadow) as the single source of truth: locks hand out the shadow, writes mark it dirty,
//   and the next draw uploads it (orphaning the old allocation for DISCARD, glBufferSubData otherwise). The pointer a
//   lock returned stays valid until the buffer is destroyed, whatever the GPU is still doing.
// - The back buffer is an offscreen RGBA8 texture in a framebuffer object, scaled to the window's default framebuffer
//   at Present (as on Metal): Reset can change its size under the same EGL surface, and reads (GetRenderTargetData,
//   screenshots) are uniform with every other texture.
// - There are no pipeline state objects: a draw binds the program, the samplers and the raster state it needs. The
//   fixed-function pipeline and the translated shaders are programs like any other; the FF pipeline's per-state
//   variants are cached here by their FFKey, as Metal's function specialisations were.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "ff_shared.h"
#include "sm1_translate.h"

namespace d3d9gles::gl {

struct Device;
struct Texture;
struct Buffer;
struct Shader;   // a translated vs_1_x / ps_1_x program, or a fixed-function variant

// Whether this machine has a GLES 3 context to work with, and its name (GL_RENDERER; "" if there is none).
const char* DeviceName();

// Whether the calling thread is the one that created the context (the render thread): GL object names only come
// out of glGen* on a thread with the context current, so resources made on another thread (the game streams
// textures in on loader threads) defer their GPU side to a call from this one. True before a device exists.
bool OnGlThread();

// The context for the window a Direct3D device was created on (sdlWindow is the SDL_Window* the game passes as HWND):
// an EGL surface and a GLES 3.0 context on it, and the back buffer -- a private RGBA8 texture of width x height pixels
// in a framebuffer object, scaled to the window's default framebuffer at Present. presentInterval is
// D3DPRESENT_INTERVAL_*: only IMMEDIATE (0x80000000) turns display sync off (eglSwapBuffers with the default swap
// behavior either way; the interval is reported, not enforced). samples: the back buffer's sample count, 1 for none
// (multisampling comes with the scene milestones; 1 is all Present needs).
Device* Create(void* sdlWindow, int width, int height, unsigned samples, unsigned presentInterval, char* error,
               size_t errorSize);
void Destroy(Device* device);

// Resizes the back buffer and applies the interval. The back buffer's Texture handle changes: ask for it again.
bool Resize(Device* device, int width, int height, unsigned samples, unsigned presentInterval);

// Whether the context can render with this many samples per pixel (2, 4 or 8; 1 is always true).
bool SupportsSampleCount(unsigned samples);
// The sample count the back buffer gets for an already-counted sample count (the device passes what
// SampleCountOf produced): PIRATES_D3D9GLES_MSAA replaces the request, then the count is lowered to the nearest
// one the context supports. 1: no multisampling.
unsigned EffectiveSamples(unsigned requested);
Texture* BackBuffer(Device* device);

// Ends the frame: scales the back buffer to the window's default framebuffer and swaps.
void Present(Device* device);

// The back buffer read back as RGBA8, rows top-first (Direct3D's order: row 0 is the top). Waits for the GPU.
// Screenshots and the headless script.
bool ReadBackBuffer(Device* device, void* destination, size_t pitch);

uint64_t FramesPresented(const Device* device);

// ---- Textures --------------------------------------------------------------------------------------------------

enum class PixFmt : uint8_t {
    // The channel order a sampler sees, not a byte order: Rgba8 is what D3DFMT_X8R8G8B8 / A8R8G8B8 become (the CPU
    // rows are BGRA-ordered and Conv says so). The 5-6-5 and 5-5-5-1 formats keep GL's own packings.
    None, Rgba8, Bgr565, Rgb5A1, A8, R8, Rg8, Rg8Snorm, Bc1, Bc2, Bc3, Depth24Stencil8, Depth16,
};
// What sampling returns for the channels the Direct3D format lacks. Every case but one is folded into the stored
// channels by the upload-time conversions below; an X8R8G8B8 render target is written by the GPU (its stored alpha is
// whatever the draws left there) and must sample as alpha 1, so the backend keeps such a target a sample-shadow copy
// (blitted with alpha forced to 1) and binds the shadow when a shader samples it. L8 and A8L8 are for the enum's
// history: formats.cpp promotes those formats to RGBA8 at upload now, and nothing stores them.
enum class Swizzle : uint8_t { None, AlphaOne, L8, A8L8 };
// How the CPU rows of a Direct3D format become the texture's contents on upload. The 32-bit colors need no entry
// here, but they are not GL_BGRA either (not a safe GLES 3.0 upload/readback path): they store as RGBA8 and the
// backend swaps each texel's R and B on the CPU on upload and readback. R5G6B5 is the one color that keeps GL's own
// packing (GL_RGB565). What is left is the formats GL has no packing for: the 5-5-5-1 and 4-4-4-4 colors expand to
// RGBA8, and the luma formats promote to RGBA8 with the channels sampling needs (L8 reads as rrr1, A8L8 and A4L4 as
// the luma under the alpha). Readback inverts these (the backend keeps the conversion a texture was last uploaded
// with); the shadow is kept when this is not None.
enum class Conv : uint8_t {
    None,
    BgraAlphaOne,       // X8R8G8B8: force each texel's alpha byte to 0xFF (the X byte is not part of the format)
    X1R5G5B5ToRgba8,    // expand the 16-bit 5-5-5 color, alpha 1
    A1R5G5B5ToRgba8,    // expand the 16-bit color
    A4R4G4B4ToRgba8,    // expand the 16-bit color (nibbles to bytes, x17)
    L8ToRgba8,          // (l, l, l, 1)
    A8L8ToRgba8,        // (l, l, l, a)
    A4L4ToRgba8,        // expand the nibbles: (l, l, l, a)
};

struct TextureDesc {
    PixFmt format;
    Swizzle swizzle;
    uint32_t width, height, levels;
    bool renderTarget;  // also usable as a color attachment
    // Above 1 (render targets and depth only, one level): a color target keeps a multisampled framebuffer it draws
    // into and resolves into the ordinary texture below it (everything that reads the target reads that one); a depth
    // target is multisampled itself (nothing samples or reads it).
    uint32_t samples = 1;
};

Texture* TextureCreate(Device* device, const TextureDesc& desc);
void TextureDestroy(Device* device, Texture* texture);
// Rows of a level's rectangle (texels; block aligned for the BC formats), converted by `conv` and uploaded in place.
// GL draws read a texture's current contents when they execute, and the engine never updates a texture it sampled
// earlier in the same frame, so no copy is needed (the Metal side renames there because its encoders are deferred).
void TextureUpload(Device* device, Texture* texture, unsigned level, unsigned x, unsigned y, unsigned width,
                   unsigned height, const void* rows, unsigned pitch, Conv conv);
// Waits for the GPU, then copies the whole level out (rows tightly at `pitch`), in the Direct3D format's own order
// (the backend inverts the upload conversion; the 32-bit colors read back as GL_RGBA and get their R and B swapped
// on the CPU back to BGRA order). False if it is not readable (depth, or a BC texture this context had to decode to
// RGBA8 because it lacks S3TC).
bool TextureReadback(Device* device, Texture* texture, unsigned level, void* destination, unsigned pitch);

// ---- Buffers ---------------------------------------------------------------------------------------------------

enum class LockMode : uint8_t { Normal, Discard, NoOverwrite, ReadOnly };

Buffer* BufferCreate(Device* device, size_t length);
void BufferDestroy(Device* device, Buffer* buffer);
// A pointer to the buffer's contents at offset -- the CPU shadow, the single source of truth (the game only ever
// writes through locks, so it is always current). Write modes mark the shadow dirty and the next Draw uploads it: a
// fresh GL allocation for Discard, glBufferSubData into the live one otherwise; GL's in-order execution makes both
// safe against frames still in flight, so there is no retire list and no frame ring here (the Metal side renames
// because its encoders are deferred). The pointer stays valid until BufferDestroy, in every mode; ReadOnly locks need
// no readback because nothing ever writes the GPU copy alone. `size` is the D3D9 Lock's byte count (0 = to the end of
// the buffer): the census counts it to tell whole-buffer rewrites from partial ones -- the uploads themselves still
// cover the whole buffer today; whether a dirty-range upload is worth it is what the census decides.
void* BufferLock(Device* device, Buffer* buffer, size_t offset, size_t size, LockMode mode);
// The current contents, for the debug scan of strip indices (CPU reads of a buffer the GPU only reads).
const void* BufferData(const Buffer* buffer);

// ---- Shaders ---------------------------------------------------------------------------------------------------

// Translates a vs_1_x / ps_1_x token stream with sm1_translate's GLSL ES 3.00 dialect and compiles it (the runtime
// cache under the app's cache dir keeps the generated source, PIRATES_D3D9GLES_CACHE=0 turns it off). A translation
// error returns false with *error; a compile error shows at the first draw that uses the shader (the draw is skipped).
bool ShaderCreate(Device* device, const uint32_t* tokens, size_t count, Sm1Result* result, Shader** shader,
                  std::string* error);
void ShaderDestroy(Device* device, Shader* shader);
uint64_t ShaderId(const Shader* shader);
// The pixel shader's Sm1Result::coordMask (which stages' coordinates it reads: the only projected stages that matter).
uint32_t ShaderCoordMask(const Shader* shader);

// ---- Drawing ---------------------------------------------------------------------------------------------------

enum Primitive : uint8_t {
    PrimPointList = 1, PrimLineList = 2, PrimLineStrip = 3, PrimTriangleList = 4, PrimTriangleStrip = 5,
    PrimTriangleFan = 6,
};

// The vertex attribute locations of the programs, one per D3DDECLUSAGE that is used, in the order of the plan (the
// layout(location = n) of the generated shaders' sm1_attrN).
enum Attr : uint8_t {
    AttrPosition = 0, AttrNormal = 1, AttrTexcoord0 = 2 /* 2..9 */, AttrColor0 = 10, AttrColor1 = 11, AttrFog = 12,
    AttrPointSize = 13, AttrBlendWeight = 14, AttrBlendIndices = 15, AttrCount = 16,
};
// Vertex element types (what the shader sees as float4).
enum class VtxFmt : uint8_t {
    Float1, Float2, Float3, Float4, Color, UByte4, Short2, Short4, UByte4N, Short2N, Short4N, UShort2N, UShort4N,
    Half2, Half4,
};
constexpr unsigned kMaxStreams = 8;

struct VertexElement {
    uint8_t attr;    // Attr
    uint8_t stream;
    uint16_t offset;
    VtxFmt format;
};
struct VertexLayout {
    VertexElement elements[AttrCount];
    uint8_t count;
    uint32_t strides[kMaxStreams];
    uint64_t hash;   // of the elements and strides
};

struct StreamBinding {
    Buffer* buffer;          // null: no stream (or UP data)
    uint32_t offset;         // bytes
    const void* data;        // DrawPrimitiveUP: copied into a transient buffer
    uint32_t dataSize;
};

struct SamplerDesc {         // D3DSAMP_* values
    uint8_t minFilter, magFilter, mipFilter, addressU, addressV, maxAnisotropy, maxMipLevel, pad;
    uint32_t borderColor;
};

struct BlendState {
    uint8_t enable, srcColor, dstColor, opColor, srcAlpha, dstAlpha, opAlpha;
    uint8_t writeMask;       // D3DCOLORWRITEENABLE_*
    uint32_t factor;         // D3DRS_BLENDFACTOR
};

struct DepthStencilState {
    uint8_t depthEnable, depthWrite, depthFunc;
    uint8_t stencilEnable, stencilFunc, stencilFail, stencilZFail, stencilPass;
    uint8_t stencilMask, stencilWriteMask;
    uint8_t twoSided, ccwFunc, ccwFail, ccwZFail, ccwPass, pad;
};

struct DrawCall {
    uint8_t primitive;
    uint32_t vertexCount;
    uint32_t vertexStart;    // DrawPrimitive
    bool indexed;
    uint32_t indexStart;     // in indices
    int32_t baseVertex;
    bool index32;
    Buffer* indexBuffer;
    const void* indexData;   // DrawIndexedPrimitiveUP
    uint32_t indexDataSize;

    Texture* color;
    Texture* depth;
    VertexLayout layout;
    StreamBinding streams[kMaxStreams];

    FFKey key;               // the fixed-function pipeline (when vs or ps is null)
    uint8_t ffStages;        // the fixed-function pixel stage's active-stage count (0..kFFStages): the draw's chain
                             // ends at its first disabled stage, so this picks the uber-shader variant (ffPrograms).
                             // Meaningless when ps is a translated shader; 0 by the memset in BuildDraw.
    FFConstants constants;
    Shader* vs;              // translated shaders: null means the fixed-function stage
    Shader* ps;
    uint32_t psSpec;         // Sm1PixelSpec of the translated pixel shader for this draw state. Not part of the
                             // program key here: the GLSL path reads every switch it carries from exPs at runtime
                             // (the MSL side's specialization is Metal-only), so keying on it would recompile
                             // whenever the fog or alpha state moves.
    uint64_t vsId, psId;     // the shaders' ids (ShaderId), 0 for the fixed-function stage
    const float* vsConstants;  // float4[256] and float4[8]; valid during the Draw call
    const float* psConstants;
    Sm1VsExtra vsExtra;
    Sm1PsExtra psExtra;
    Texture* textures[kFFStages];
    SamplerDesc samplers[kFFStages];

    BlendState blend;
    DepthStencilState depthStencil;
    uint8_t cull;            // D3DCULL_*
    uint8_t wireframe;
    uint8_t scissorEnable;
    uint8_t stencilRef;
    int32_t scissor[4];      // left, top, right, bottom
    float viewport[6];       // x, y, width, height, minZ, maxZ
    float depthBias, slopeScaleDepthBias;
    int32_t alphaTestCompare;  // unused: in the key
};

// Draws with the fixed-function pipeline or the translated shaders into draw.color/depth.
void Draw(Device* device, const DrawCall& draw);

constexpr unsigned kClearTarget = 1, kClearZ = 2, kClearStencil = 4;
// D3DClear with the viewport and scissor already intersected into rects (left, top, right, bottom quadruples; none:
// the whole target). Rects are scissor + clear loops (GLES clears whole surfaces); a full-target clear of the color
// and depth of an empty framebuffer is just glClear.
void Clear(Device* device, Texture* color, Texture* depth, unsigned flags, uint32_t colorArgb, float z, unsigned stencil,
           const int32_t* rects, unsigned rectCount);

// Texel rectangle copy between textures: same format and size is a blit, otherwise a quad pass (linear or point).
bool StretchRect(Device* device, Texture* source, const int32_t* sourceRect, Texture* destination,
                 const int32_t* destinationRect, bool linear);

// For every level of both: GPU to GPU copy of a whole level (same format and size).
bool CopyTexture(Device* device, Texture* source, unsigned sourceLevel, Texture* destination, unsigned destinationLevel);

// Debug counters for the report at device release. The shape is macos/d3d9metal's Stats so device.cpp's report reads
// the same on both backends; the GL meanings of the Metal-shaped fields:
//   drawsSkippedNoPso  draws skipped because their program failed to compile (the error was logged once)
//   passes             render passes begun (an FBO bound for drawing; GL has no encoders, so one per draw at most)
//   psoCreated         programs compiled (GL's stand-in for pipeline state objects)
//   textureRenames     always 0: GL textures upload in place (Metal renames because its encoders are deferred)
//   bufferRenames      always 0: buffers keep a CPU shadow; no GL allocation is ever renamed
//   clearQuads         scissor + clear rects issued (Metal drew clear quads where a pass was already open)
//   vertexFunctions /
//   fragmentFunctions  vertex / fragment shaders compiled (one each per program here)
//   pipelineCount      programs alive
//   pixelVariants      translated-shader programs made, one per (vs, ps, colorMask) draw state
struct Stats {
    uint64_t draws, drawsSkippedNoPso, passes, psoCreated, textureUploads, textureRenames, bufferRenames, clearQuads;
    uint64_t vertexFunctions, fragmentFunctions, pipelineCount;  // shaders and programs alive
    uint64_t shadersCreated, shaderCacheHits, shaderCacheWrites;
    uint64_t pixelVariants;   // translated shader programs made, one per shader pair and draw state
    double shaderTranslateSeconds, shaderCompileSeconds, psoCreateSeconds;
};
Stats GetStats(const Device* device);

}  // namespace d3d9gles::gl