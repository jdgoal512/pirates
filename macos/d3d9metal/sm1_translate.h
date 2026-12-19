// Shader Model 1.x (vs_1_0/vs_1_1, ps_1_0..ps_1_3) Direct3D 9 byte code to Metal Shading Language.
//
// Pure C++ with no Metal or Windows headers, so that it can be unit tested without a device
// (macos/tests/sm1check.cpp) and included from either half of the backend. It turns the token stream that
// D3DXAssembleShader / the game's effect files produce into the source of one MSL function, plus a description of
// what that function needs bound. The device compiles the MSL (newLibraryWithSource, fast math OFF) and keeps the
// generated text only; the byte code itself is never stored.
//
// Semantics follow DXVK's SM3 converter (dxbc-spirv, MIT licence, Copyright (c) 2025 Philip Rebohle; src/d3d9/d3d9_shader.cpp; see LICENSES.md), see sm1_translate.cpp.
//
// ---------------------------------------------------------------------------------------------------------------
// BINDING LAYOUT (the device and the fixed-function shaders must follow it)
// ---------------------------------------------------------------------------------------------------------------
//  Vertex stage
//    [[attribute(n)]]     input register vn (n = 0..15) as float4. The device maps vertex declaration elements to
//                         registers with Sm1Result::inputs (usage, usage index -> register); a register that the
//                         declaration lacks must still get an attribute (a zero-stride buffer holding 0,0,0,1).
//                         The attribute format decides the conversion (UBYTE4 -> UChar4 not normalised,
//                         D3DCOLOR -> UChar4Normalized_BGRA, ...).
//    buffer(0..15)        vertex streams (Direct3D stream number = buffer index).
//    buffer(16)           constant float4 vsConst[256]        (c0..c255; 4096 bytes)
//    buffer(17)           constant Sm1VsExtra                  (below)
//  Pixel stage
//    buffer(16)           constant float4 psConst[8]           (c0..c7, 128 bytes)
//    buffer(17)           constant Sm1PsExtra                  (below)
//    texture(n)/sampler(n)  Direct3D stage n (n = 0..7). The texture type (2D / cube / volume) is fixed per
//                         generated function by Sm1Options::samplerType (the bound texture's type is part of the
//                         device's shader key). The sampler is the device's MTLSamplerState for stage n.
//
//  Vertex to pixel interface (identical for every vertex shader, translated or fixed function, and every pixel
//  shader: any VS pairs with any PS). Fields are matched by [[user(name)]]; the text is Sm1InterfaceMsl().
//      float4 pos [[position]]; float4 d0 [[user(d0)]]; float4 d1 [[user(d1)]];
//      float4 t0..t7 [[user(t0)]]..[[user(t7)]]; float fog [[user(fog)]];   (+ float pts [[point_size]] in the VS out)
//  Written by a translated VS: oPos (with the half pixel shift applied), oD0/oD1 saturated to 0..1 (0 when not
//  written), oT0..oT7 (0 when not written), oFog saturated (1 = no fog when not written), oPts (Sm1VsExtra::pointSize
//  when not written). The PS interpolates all of them; v0/v1 read d0/d1, tn read tn.
// ---------------------------------------------------------------------------------------------------------------
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

constexpr uint32_t kSm1VsConstBuffer = 16;   // float4[256]
constexpr uint32_t kSm1PsConstBuffer = 16;   // float4[8]
constexpr uint32_t kSm1VsExtraBuffer = 17;
constexpr uint32_t kSm1PsExtraBuffer = 17;
constexpr uint32_t kSm1VsConstCount = 256;
constexpr uint32_t kSm1PsConstCount = 8;
constexpr uint32_t kSm1MaxStages = 8;
constexpr uint32_t kSm1TranslatorVersion = 5;   // part of the device's cache key, with the layout version below
constexpr uint32_t kSm1LayoutVersion = 1;

// Per draw block for the vertex stage (16 bytes). MSL twin: Sm1VsExtra.
struct Sm1VsExtra {
    float halfPixel[2];   // (1/viewport width, 1/viewport height): clip xy += (+hx, -hy) * w, half a pixel right and down (DXVK's viewport offset)
    float pointSize;      // D3DRS_POINTSIZE (clamped), used when the shader does not write oPts
    float pad;
};

// Per draw block for the pixel stage (240 bytes, 16 byte aligned members). MSL twin: Sm1PsExtra.
struct Sm1PsExtra {
    float bumpMat[8][4];    // per stage: D3DTSS_BUMPENVMAT00, 01, 10, 11  (texbem: u += 00*x + 10*y; v += 01*x + 11*y)
    float bumpLum[8][2];    // per stage: D3DTSS_BUMPENVLSCALE, LOFFSET (texbeml)
    float fogColor[4];      // D3DRS_FOGCOLOR rgb (a unused)
    float fogParams[4];     // start, end, density, mode: 0 off, 1 vertex fog (the interpolated oFog is the factor),
                            //   2 exp, 3 exp2, 4 linear table fog; the depth is the fragment's z when misc[3] is set, else its w (the
                            //   view distance, 1 / position.w)
    uint32_t misc[4];       // [0] alpha test function (D3DCMP 1..8, 0 or 8 = no test), [1] alpha reference 0..255,
                            // [2] bit n: stage n's coordinates are divided by w for tex/texbem (D3DTTFF_PROJECTED),
                            // [3] table fog depth: 1 z, 0 w
};
static_assert(sizeof(Sm1VsExtra) == 16, "Sm1VsExtra layout");
static_assert(sizeof(Sm1PsExtra) == 128 + 64 + 16 + 16 + 16, "Sm1PsExtra layout");

// The pixel shader's draw state as its function constant (index 0, built with SM1_SPECIALISED): bits 0-7 projected
// stages, 8-11 alpha test function (0 none), 12-14 fog mode (Sm1PsExtra::fogParams[3]), 15 table fog by z, 17 per-sample variant and 18-19 its LOD bias (added by the pipeline code, SsaaSpecBits), 16 alpha-to-coverage (added by
// the pipeline code, UsesAlphaToCoverage: no alpha-test discard, the sharpened alpha instead). Normalised
// so states that cannot change the code are equal: stages the shader does not read coordinates of (coordMask), the
// always function, the fog depth unless the mode is exp, exp2 or linear. Reference, colour and range stay uniforms.
uint32_t Sm1PixelSpec(const Sm1PsExtra& extra, uint32_t coordMask);

enum class Sm1Stage { Vertex, Pixel };
enum class Sm1SamplerType : uint8_t { Tex2D = 0, TexCube = 1, Tex3D = 2 };
// The shader language the generated source is in. Msl is what macos/d3d9metal compiles; GlslEs300 is what
// android/d3d9gles compiles (OpenGL ES 3.0 / GLSL ES 3.00, the floor the Rust port validated on device).
// The two share the DXBC front end and every semantic decision; they differ in the source's spelling:
// MSL binds constants and the per-draw block as [[buffer]] arguments and samples through texture objects,
// while ESSL 3.00 has no layout(binding) (glslang rejects it), so the GLSL output declares them as plain
// uniform arrays and structs (Sm1Result::constCount says how many constant vectors c[] has), matches the
// stage interface by name, and has no per-sample variant (opt.ssaa is rejected). Sm1InterfaceGlsl(vertex)
// is the GLSL prelude (without its "#version 300 es" line, which the source and the device's own shaders
// prepend) so that the fixed-function shaders share the interface.
enum class Sm1Dialect : uint8_t { Msl = 0, GlslEs300 = 1 };

struct Sm1Options {
    Sm1SamplerType samplerType[kSm1MaxStages] = {};   // per stage, default 2D
    bool clampPsConstants = true;                     // ps_1_x constants are read clamped to [-1, 1], like Direct3D 9
    bool ssaa = false;                                // PS: also emit entryName + "_ss", the per-sample variant (supersampling)
    const char* entryName = nullptr;                  // default "vs_main" / "ps_main"
    Sm1Dialect dialect = Sm1Dialect::Msl;
};

struct Sm1Input {            // vertex shader input register and its dcl usage
    uint8_t reg;             // v0..v15 = [[attribute(reg)]]
    uint8_t usage;           // D3DDECLUSAGE (0 position, 1 blendweight, 2 blendindices, 3 normal, 4 psize, 5 texcoord,
                             //   6 tangent, 7 binormal, 10 color); 0xFF when the shader has no dcl for the register
    uint8_t usageIndex;
};

struct Sm1ConstRange { uint16_t first, count; };

struct Sm1Def { uint16_t reg; float value[4]; };   // def'd constants are literals in the code; with relative
                                                   // addressing the device must also store them in the buffer

struct Sm1Result {
    Sm1Stage stage = Sm1Stage::Vertex;
    uint8_t major = 0, minor = 0;
    std::string msl;                    // a complete, self-contained source in Sm1Options::dialect: MSL
                                        // (prelude + the one function), or GLSL ES 3.00 starting with its
                                        // "#version 300 es" line (the field keeps its name for the macOS side)
    std::string entry;                  // the function's name ("main" in the GLSL dialect)
    uint32_t constCount = 0;            // how many float4 vectors the generated source's c[] declares
                                        // (256 with relative addressing, else the highest constant read + 1,
                                        // at least 1): the device uploads this many vectors of its shadow
    std::vector<Sm1Input> inputs;       // VS: used input registers, sorted by register
    std::vector<Sm1ConstRange> constRanges;   // constants read from the buffer (def'd ones excluded)
    bool relativeConstants = false;     // c[a0.x + n] used: everything from the lowest base to c255 may be read
    std::vector<Sm1Def> defs;
    uint32_t samplerMask = 0;           // PS: stage n sampled (bit n)
    uint32_t coordMask = 0;             // PS: bit n = tn coordinates read by tex/texbem/texcoord/texkill
    uint32_t bumpMask = 0;              // PS: stages using texbem / texbeml (need Sm1PsExtra::bumpMat)
    uint32_t lumMask = 0;               // PS: stages using texbeml (need bumpLum)
    bool usesTexkill = false;
    bool writesFog = false, writesPts = false, writesD0 = false, writesD1 = false;   // VS
    uint32_t texcoordOutMask = 0;       // VS: bit n = oTn written
};

// The shared interface text (structs and helpers); every function's MSL starts with it. The fixed-function shaders
// should include the same text (or an equal one) so that all stages agree.
const char* Sm1InterfaceMsl();

// The GLSL ES 3.00 counterpart of the interface: everything after the "#version 300 es\n" line, for the
// generated shaders and the fixed-function ones alike. 'vertex' picks the stage's half: the precision
// statements, the per-draw block struct (Sm1VsExtra / Sm1PsExtra) as a uniform, the stage interface (the
// sm1o_* names, matched between the stages by name as ESSL does) and the helper functions. The generated
// source adds the version line, its c[] array and (pixel) the sampler uniforms itself.
std::string Sm1InterfaceGlsl(bool vertex);

// The BGRA vertex-colour variant of a generated GLSL vertex stage: 'colorMask' bit r marks the input
// registers whose vertex elements are D3DCOLOR (a 0xAARRGGBB dword: blue is the first byte in memory).
// Those declarations become sm1_attr<r>_src and sm1_attr<r> is defined as sm1_attr<r>_src.bgra, so the
// device binds the attributes as GL_UNSIGNED_BYTE normalised and the body's reads come out red-first.
// Registers the stage does not read are left alone (there is no declaration to rename). The MSL side has
// no counterpart: Metal converts the attribute format itself (UChar4Normalized_BGRA).
void Sm1VsColorSwizzle(const std::string& source, uint32_t colorMask, std::string* out);

// tokens/count: the DWORD stream (version token first, END last or implied). Returns false with *error set for
// anything that is not supported (the opcode is named). 'out' is only valid on success.
bool Sm1Translate(const uint32_t* tokens, size_t count, const Sm1Options& options, Sm1Result* out, std::string* error);
