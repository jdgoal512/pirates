// SM1.x d3dbc -> MSL / GLSL ES 3.00 translator. Interface and binding layout: sm1_translate.h.
//
// One front end and one set of semantic decisions, two spellings (Sm1Options::dialect): the MSL output is
// what macos/d3d9metal compiles; the GLSL ES 3.00 output is what android/d3d9gles compiles. The GLSL side
// differs only where ESSL 3.00 forces it (no layout(binding), so constants and the per-draw block are
// plain uniforms; no vector comparisons or select, so lessThan()/mix(); no per-sample variant, rejected).
//
// The semantics of the individual instructions come from DXVK's SM3 converter
// (subprojects/dxbc-spirv/sm3/sm3_converter.cpp, MIT licence, Copyright (c) 2025 Philip Rebohle; see LICENSES.md), which is the reference that is known to render this
// game's shaders correctly: rcp/rsq/exp/log clamp to +-FLT_MAX instead of producing infinities (its
// "fastFloatEmulation"), lit clamps the power to +-127.9961, mov to a0 floors (vs_1_x), cnd compares against 0.5 per
// component (r0.a replicated in ps_1_x), texbem adds the stage's 2x2 bump matrix times the source's xy to the
// stage's coordinates, texbeml additionally multiplies the sample by saturate(src.z * LSCALE + LOFFSET), texcoord
// saturates the coordinates and sets w = 1, texkill discards when any of xyz is below zero. The code is written for
// this backend; DXVK's structure is not copied.
//
// Decisions beyond DXVK, documented where they matter:
//  * ps_1_x arithmetic runs in full float; there is no per-instruction clamp to the old fixed-point range (modern GPUs
//    do not have one either). The things that are saturated: ps_1_x constants when read (Direct3D clamps them to
//    [-1, 1] when they are set), the final colour, texcoord, and whatever _sat asks for.
//  * oD0/oD1/oFog are saturated at the end of the vertex shader (Direct3D clamps them in the rasteriser).
//  * c[a0.x + n] outside 0..255 reads zero (Direct3D 9).
//  * Everything is computed as float4 and the write mask only selects what is stored.
//  * Co-issued instructions (the "+" pairs of ps_1_x) read their sources before either result is written.
#include "sm1_translate.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>

namespace {

enum Op : uint32_t {
    OP_NOP = 0, OP_MOV, OP_ADD, OP_SUB, OP_MAD, OP_MUL, OP_RCP, OP_RSQ, OP_DP3, OP_DP4, OP_MIN, OP_MAX, OP_SLT, OP_SGE,
    OP_EXP, OP_LOG, OP_LIT, OP_DST, OP_LRP, OP_FRC, OP_M4x4, OP_M4x3, OP_M3x4, OP_M3x3, OP_M3x2,
    OP_DCL = 31, OP_MOVA = 46,
    OP_TEXCOORD = 64, OP_TEXKILL, OP_TEX, OP_TEXBEM, OP_TEXBEML,
    OP_EXPP = 78, OP_LOGP, OP_CND, OP_DEF, OP_CMP = 88,
    OP_PHASE = 0xFFFD, OP_COMMENT = 0xFFFE, OP_END = 0xFFFF,
};

enum RegType {
    R_TEMP = 0, R_INPUT = 1, R_CONST = 2, R_ADDR = 3 /* = texture in a pixel shader */, R_RASTOUT = 4, R_ATTROUT = 5,
    R_TEXCRDOUT = 6,
};

struct OpInfo { const char* name; bool dst; int src; };

const OpInfo* GetOpInfo(uint32_t op) {
    static const std::map<uint32_t, OpInfo> table = {
        {OP_NOP, {"nop", false, 0}},   {OP_MOV, {"mov", true, 1}},     {OP_ADD, {"add", true, 2}},
        {OP_SUB, {"sub", true, 2}},    {OP_MAD, {"mad", true, 3}},     {OP_MUL, {"mul", true, 2}},
        {OP_RCP, {"rcp", true, 1}},    {OP_RSQ, {"rsq", true, 1}},     {OP_DP3, {"dp3", true, 2}},
        {OP_DP4, {"dp4", true, 2}},    {OP_MIN, {"min", true, 2}},     {OP_MAX, {"max", true, 2}},
        {OP_SLT, {"slt", true, 2}},    {OP_SGE, {"sge", true, 2}},     {OP_EXP, {"exp", true, 1}},
        {OP_LOG, {"log", true, 1}},    {OP_LIT, {"lit", true, 1}},     {OP_DST, {"dst", true, 2}},
        {OP_LRP, {"lrp", true, 3}},    {OP_FRC, {"frc", true, 1}},     {OP_M4x4, {"m4x4", true, 2}},
        {OP_M4x3, {"m4x3", true, 2}},  {OP_M3x4, {"m3x4", true, 2}},   {OP_M3x3, {"m3x3", true, 2}},
        {OP_M3x2, {"m3x2", true, 2}},  {OP_MOVA, {"mova", true, 1}},   {OP_EXPP, {"expp", true, 1}},
        {OP_LOGP, {"logp", true, 1}},  {OP_CND, {"cnd", true, 3}},     {OP_CMP, {"cmp", true, 3}},
        {OP_TEXCOORD, {"texcoord", true, 0}}, {OP_TEXKILL, {"texkill", true, 0}}, {OP_TEX, {"tex", true, 0}},
        {OP_TEXBEM, {"texbem", true, 1}},     {OP_TEXBEML, {"texbeml", true, 1}},
    };
    auto it = table.find(op);
    return it == table.end() ? nullptr : &it->second;
}

struct Dst {
    int type = 0, idx = 0;
    uint32_t mask = 0xF;   // bit 0 = x
    bool sat = false;
    int shift = 0;
};

struct Src {
    int type = 0, idx = 0;
    bool rel = false;
    uint8_t swz[4] = {0, 1, 2, 3};
    int mod = 0;
};

struct Inst {
    uint32_t op = 0;
    bool coissue = false;
    Dst dst;
    Src src[3];
    int nsrc = 0;
};

std::string Float(float v, bool glsl) {
    if (!std::isfinite(v)) {
        uint32_t bits;
        std::memcpy(&bits, &v, 4);
        std::ostringstream o;
        if (glsl) o << "intBitsToFloat(int(0x" << std::hex << bits << "u))";
        else o << "as_type<float>(0x" << std::hex << bits << "u)";
        return o.str();
    }
    std::ostringstream o;
    o << std::setprecision(9) << v;
    std::string s = o.str();
    if (s.find_first_of(".en") == std::string::npos) s += ".0";
    return s + "f";
}

std::string Num(int v) { return std::to_string(v); }

const char* kComp[4] = {"x", "y", "z", "w"};

std::string MaskString(uint32_t mask) {
    std::string s;
    for (int i = 0; i < 4; ++i)
        if (mask & (1u << i)) s += kComp[i];
    return s;
}

const char* kInterfaceMsl =
    "#include <metal_stdlib>\n"
    "using namespace metal;\n"
    "struct Sm1VsExtra { float2 halfPixel; float pointSize; float pad; };\n"
    "struct Sm1PsExtra { float4 bumpMat[8]; float2 bumpLum[8]; float4 fogColor; float4 fogParams; uint4 misc; };\n"
    "struct Sm1VsOut {\n"
    "    float4 pos [[position]];\n"
    "    float4 d0 [[user(d0)]]; float4 d1 [[user(d1)]];\n"
    "    float4 t0 [[user(t0)]]; float4 t1 [[user(t1)]]; float4 t2 [[user(t2)]]; float4 t3 [[user(t3)]];\n"
    "    float4 t4 [[user(t4)]]; float4 t5 [[user(t5)]]; float4 t6 [[user(t6)]]; float4 t7 [[user(t7)]];\n"
    "    float fog [[user(fog)]];\n"
    "    float pts [[point_size]];\n"
    "};\n"
    "struct Sm1PsIn {\n"
    "    float4 pos [[position]];\n"
    "    float4 d0 [[user(d0)]]; float4 d1 [[user(d1)]];\n"
    "    float4 t0 [[user(t0)]]; float4 t1 [[user(t1)]]; float4 t2 [[user(t2)]]; float4 t3 [[user(t3)]];\n"
    "    float4 t4 [[user(t4)]]; float4 t5 [[user(t5)]]; float4 t6 [[user(t6)]]; float4 t7 [[user(t7)]];\n"
    "    float fog [[user(fog)]];\n"
    "};\n"
    // What a pixel shader reads of its per-draw block that decides which code runs. A build for one draw state
    // (SM1_SPECIALISED, the device's) has it as a function constant: with it in the block, every pixel paid for the
    // fog, the alpha test (and its discard) and the projected divides of states it does not use.
    "#ifdef SM1_SPECIALISED\n"
    "constant uint kSm1Spec [[function_constant(0)]];\n"
    "#define SM1_PROJECTED (kSm1Spec & 0xffu)\n"
    "#define SM1_ALPHAFUNC ((kSm1Spec >> 8) & 0xfu)\n"
    "#define SM1_FOGMODE ((kSm1Spec >> 12) & 7u)\n"
    "#define SM1_FOGZ ((kSm1Spec >> 15) & 1u)\n"
    "#define SM1_A2C ((kSm1Spec >> 16) & 1u)\n"
    "#else\n"
    "#define SM1_PROJECTED ex.misc.z\n"
    "#define SM1_ALPHAFUNC ex.misc.x\n"
    "#define SM1_FOGMODE uint(ex.fogParams.w)\n"
    "#define SM1_FOGZ ex.misc.w\n"
    "#define SM1_A2C 0u\n"
    "#endif\n"
    "#ifdef SM1_SSAA\n"
    // Supersampling: per-sample inputs for the _ss entry point and the sample helper with the LOD bias, selected by
    // kSm1Spec bits 18-19 (-0.5, -1, -1.5: upstream's DXVK samplerLodBias at 2x, 4x, 8x).
    "struct Sm1SsOff {};\n"
    "struct Sm1SsOn {};\n"
    "struct Sm1PsInSS {\n"
    "    float4 pos [[position]];\n"
    "    float4 d0 [[user(d0), sample_perspective]]; float4 d1 [[user(d1), sample_perspective]];\n"
    "    float4 t0 [[user(t0), sample_perspective]]; float4 t1 [[user(t1), sample_perspective]];\n"
    "    float4 t2 [[user(t2), sample_perspective]]; float4 t3 [[user(t3), sample_perspective]];\n"
    "    float4 t4 [[user(t4), sample_perspective]]; float4 t5 [[user(t5), sample_perspective]];\n"
    "    float4 t6 [[user(t6), sample_perspective]]; float4 t7 [[user(t7), sample_perspective]];\n"
    "    float fog [[user(fog), sample_perspective]];\n"
    "};\n"
    "#ifdef SM1_SPECIALISED\n"
    "inline float sm1_ssbias() { uint s = (kSm1Spec >> 18) & 3u; return s == 1u ? -0.5f : s == 2u ? -1.0f : -1.5f; }\n"
    "#else\n"
    "inline float sm1_ssbias() { return -1.0f; }\n"
    "#endif\n"
    "template <typename T, typename C> inline float4 sm1_smp(Sm1SsOff, T t, sampler s, C c) { return t.sample(s, c); }\n"
    "template <typename T, typename C> inline float4 sm1_smp(Sm1SsOn, T t, sampler s, C c) { return t.sample(s, c, bias(sm1_ssbias())); }\n"
    "#endif\n"
    "inline float sm1_rcp(float x) { return min(1.0f / x, FLT_MAX); }\n"
    "inline float sm1_rsq(float x) { return min(rsqrt(fabs(x)), FLT_MAX); }\n"
    "inline float sm1_exp(float x) { return min(exp2(x), FLT_MAX); }\n"
    "inline float sm1_log(float x) { return max(log2(fabs(x)), -FLT_MAX); }\n"
    "inline float4 sm1_expp(float x) { return float4(min(exp2(floor(x)), FLT_MAX), x - floor(x), min(exp2(x), FLT_MAX), 1.0f); }\n"
    "inline float4 sm1_lit(float4 s) {\n"
    "    float p = clamp(s.w, -127.9961f, 127.9961f);\n"
    "    float z = (s.x >= 0.0f && s.y >= 0.0f) ? pow(s.y, p) : 0.0f;\n"
    "    return float4(1.0f, max(s.x, 0.0f), z, 1.0f);\n"
    "}\n"
    "inline float4 sm1_rel(constant float4* c, int i) { return (i >= 0 && i < 256) ? c[i] : float4(0.0f); }\n"
    "inline float2 sm1_bump(float2 uv, float4 m, float2 d) {\n"
    "    return float2(uv.x + m.x * d.x + m.z * d.y, uv.y + m.y * d.x + m.w * d.y);\n"
    "}\n";

// The GLSL ES 3.00 preludes (Sm1InterfaceGlsl below). Everything after the device's "#version 300 es\n".
// ESSL 3.00 has no layout(binding) (glslang rejects it), so the per-draw block and the constants are plain
// uniforms; the stages match by name, hence the sm1o_* interface; the generated bodies are written with the
// MSL type names, which the macros at the end map onto ESSL's. sm1_rel reads a constant with an a0-relative
// index: out-of-range reads zero (Direct3D 9), and the clamped index keeps the read inside c[] even when
// the mask zeroes the result (ESSL does not guarantee that ?: evaluates only one side).
const char* kInterfaceGlslVs =
    "precision highp float;\n"
    "precision highp int;\n"
    "precision highp sampler2D;\n"
    "\n"
    "struct Sm1VsExtra { vec2 halfPixel; float pointSize; float pad; };\n"
    "struct Sm1VsIn {\n"
    "    vec4 v0; vec4 v1; vec4 v2; vec4 v3; vec4 v4; vec4 v5; vec4 v6; vec4 v7;\n"
    "    vec4 v8; vec4 v9; vec4 v10; vec4 v11; vec4 v12; vec4 v13; vec4 v14; vec4 v15;\n"
    "};\n"
    "\n"
    "// The vertex-to-pixel interface: the pixel shaders (and the fixed-function shaders) declare the same\n"
    "// names as inputs. The vertex stage writes all of them, so any VS pairs with any PS.\n"
    "out vec4 sm1o_pos;\n"
    "out vec4 sm1o_d0;\n"
    "out vec4 sm1o_d1;\n"
    "out vec4 sm1o_t0;\n"
    "out vec4 sm1o_t1;\n"
    "out vec4 sm1o_t2;\n"
    "out vec4 sm1o_t3;\n"
    "out vec4 sm1o_t4;\n"
    "out vec4 sm1o_t5;\n"
    "out vec4 sm1o_t6;\n"
    "out vec4 sm1o_t7;\n"
    "out float sm1o_fog;\n"
    "\n"
    // The two stages link into one program, so a uniform each stage declares for itself is named per
    // stage and aliased back with a macro: the generated body (shared verbatim with the MSL side) keeps
    // writing ex.*, and a linked program sees exVs here. ESSL rejects same-name uniforms of different
    // types or array sizes across the stages of one program.
    "uniform Sm1VsExtra exVs;\n"
    "#define ex exVs\n"
    "\n"
    "const float SM1_FLT_MAX = 3.40282346e+38;\n"
    "float sm1_rcp(float x) { return min(1.0 / x, SM1_FLT_MAX); }\n"
    "float sm1_rsq(float x) { return min(inversesqrt(abs(x)), SM1_FLT_MAX); }\n"
    "float sm1_exp(float x) { return min(exp2(x), SM1_FLT_MAX); }\n"
    "float sm1_log(float x) { return max(log2(abs(x)), -SM1_FLT_MAX); }\n"
    "vec4 sm1_expp(float x) { return vec4(min(exp2(floor(x)), SM1_FLT_MAX), x - floor(x), min(exp2(x), SM1_FLT_MAX), 1.0); }\n"
    "vec4 sm1_lit(vec4 s) {\n"
    "    float p = clamp(s.w, -127.9961, 127.9961);\n"
    "    float z = (s.x >= 0.0 && s.y >= 0.0) ? pow(s.y, p) : 0.0;\n"
    "    return vec4(1.0, max(s.x, 0.0), z, 1.0);\n"
    "}\n"
    "vec2 sm1_bump(vec2 uv, vec4 m, vec2 d) {\n"
    "    return vec2(uv.x + m.x * d.x + m.z * d.y, uv.y + m.y * d.x + m.w * d.y);\n"
    "}\n"
    "\n"
    "#define float2 vec2\n"
    "#define float3 vec3\n"
    "#define float4 vec4\n"
    "#define sm1_rel(c_arr, i) (c_arr[clamp(i, 0, 255)] * vec4(float((i) >= 0 && (i) < 256)))\n";

const char* kInterfaceGlslPs =
    "precision highp float;\n"
    "precision highp int;\n"
    "precision highp sampler2D;\n"
    "precision highp samplerCube;\n"
    "precision highp sampler3D;\n"
    "\n"
    "struct Sm1PsExtra { vec4 bumpMat[8]; vec2 bumpLum[8]; vec4 fogColor; vec4 fogParams; uvec4 misc; };\n"
    "struct Sm1PsIn {\n"
    "    vec4 pos;\n"
    "    vec4 d0; vec4 d1;\n"
    "    vec4 t0; vec4 t1; vec4 t2; vec4 t3;\n"
    "    vec4 t4; vec4 t5; vec4 t6; vec4 t7;\n"
    "    float fog;\n"
    "};\n"
    "\n"
    "// The vertex-to-pixel interface (the vertex stage's sm1o_* outputs, matched by name).\n"
    "in vec4 sm1o_pos;\n"
    "in vec4 sm1o_d0;\n"
    "in vec4 sm1o_d1;\n"
    "in vec4 sm1o_t0;\n"
    "in vec4 sm1o_t1;\n"
    "in vec4 sm1o_t2;\n"
    "in vec4 sm1o_t3;\n"
    "in vec4 sm1o_t4;\n"
    "in vec4 sm1o_t5;\n"
    "in vec4 sm1o_t6;\n"
    "in vec4 sm1o_t7;\n"
    "in float sm1o_fog;\n"
    "\n"
    "out vec4 sm1o_color;\n"
    "\n"
    // Per-stage name, aliased back to ex (see the vertex prelude): the body keeps writing ex.*.
    "uniform Sm1PsExtra exPs;\n"
    "#define ex exPs\n"
    "\n"
    // What the pixel shader reads of its per-draw block that decides which code runs. ESSL 3.00 has no
    // specialization constants, so this is always the uniform path (the MSL backend's SM1_SPECIALISED is a
    // Metal-only optimization). Alpha-to-coverage and the per-sample LOD bias are macOS-only: 0 here.
    "#define SM1_PROJECTED ex.misc.z\n"
    "#define SM1_ALPHAFUNC ex.misc.x\n"
    "#define SM1_FOGMODE uint(ex.fogParams.w)\n"
    "#define SM1_FOGZ ex.misc.w\n"
    "#define SM1_A2C 0u\n"
    "\n"
    "const float SM1_FLT_MAX = 3.40282346e+38;\n"
    "float sm1_rcp(float x) { return min(1.0 / x, SM1_FLT_MAX); }\n"
    "float sm1_rsq(float x) { return min(inversesqrt(abs(x)), SM1_FLT_MAX); }\n"
    "float sm1_exp(float x) { return min(exp2(x), SM1_FLT_MAX); }\n"
    "float sm1_log(float x) { return max(log2(abs(x)), -SM1_FLT_MAX); }\n"
    "vec4 sm1_expp(float x) { return vec4(min(exp2(floor(x)), SM1_FLT_MAX), x - floor(x), min(exp2(x), SM1_FLT_MAX), 1.0); }\n"
    "vec4 sm1_lit(vec4 s) {\n"
    "    float p = clamp(s.w, -127.9961, 127.9961);\n"
    "    float z = (s.x >= 0.0 && s.y >= 0.0) ? pow(s.y, p) : 0.0;\n"
    "    return vec4(1.0, max(s.x, 0.0), z, 1.0);\n"
    "}\n"
    "vec2 sm1_bump(vec2 uv, vec4 m, vec2 d) {\n"
    "    return vec2(uv.x + m.x * d.x + m.z * d.y, uv.y + m.y * d.x + m.w * d.y);\n"
    "}\n"
    "\n"
    "#define float2 vec2\n"
    "#define float3 vec3\n"
    "#define float4 vec4\n";

class Translator {
public:
    Translator(const Sm1Options& o, Sm1Result* r, std::string* e) : opt(o), res(r), err(e) {}

    bool Run(const uint32_t* t, size_t n);

private:
    const Sm1Options& opt;
    Sm1Result* res;
    std::string* err;
    bool vs = true;
    int major = 0, minor = 0;
    std::vector<Inst> insts;
    std::map<int, Sm1Def> defs;
    std::map<int, std::pair<int, int>> dcls;   // register -> usage, index
    std::set<int> inputsUsed, constsUsed;
    int relBase = -1;                          // lowest base of a relative constant read
    int maxTemp = -1, maxTex = -1;
    bool usesA0 = false;
    uint32_t outTexMask = 0;
    bool wPos = false, wFog = false, wPts = false, wD0 = false, wD1 = false;
    std::string body;
    int tmpCounter = 0;

    bool Fail(const std::string& m) {
        if (err) *err = m;
        return false;
    }

    bool glsl() const { return opt.dialect == Sm1Dialect::GlslEs300; }

    // The stage-input variable's name. MSL spells it 'in' -- that is the text the macOS sources and
    // their compiled cache expect, so the MSL dialect keeps it. ESSL 3.00 reserves 'in' as a
    // qualifier keyword, so the GLSL dialect's variable is sm1_in; every generated reference to the
    // stage inputs goes through here, and the body text is otherwise the same.
    const char* InVar() const { return glsl() ? "sm1_in" : "in"; }

    // Per-component select. ESSL 3.00 has no select() and the ?: operator takes a scalar condition, so the
    // GLSL side is mix() with the boolean selector as 0.0/1.0: exact for the finite values this translator
    // produces (its fast-float emulation keeps rcp/rsq/exp/log finite), unlike an inf source.
    std::string Select(const std::string& a, const std::string& b, const std::string& mslCond,
                       const std::string& glslCond) {
        if (glsl()) return "mix(" + a + ", " + b + ", vec4(" + glslCond + "))";
        return "select(" + a + ", " + b + ", " + mslCond + ")";
    }
    std::string Sat(const std::string& e) {
        return glsl() ? "clamp(" + e + ", 0.0f, 1.0f)" : "saturate(" + e + ")";
    }
    std::string Rint(const std::string& e) { return glsl() ? "roundEven(" + e + ")" : "rint(" + e + ")"; }
    std::string Discard() { return glsl() ? "discard;" : "discard_fragment();"; }

    bool Parse(const uint32_t* t, size_t n);
    bool ParseDst(uint32_t tok, Dst* d);
    bool ParseSrc(const uint32_t* t, size_t n, size_t* pos, Src* s);
    bool EmitGroup(size_t first, size_t last);
    bool SrcExpr(const Src& s, int rowOffset, std::string* out);
    bool Compute(const Inst& in, const std::vector<std::string>& s, std::string* value, std::string* pre);
    bool Store(const Inst& in, const std::string& var, std::string* out);
    std::string Sample(int stage, const std::string& coordExpr);
    std::string SampleAt(int stage, const std::string& at);
    std::string Finish();
};

bool Translator::ParseDst(uint32_t tok, Dst* d) {
    d->type = ((tok & 0x70000000) >> 28) | ((tok & 0x1800) >> 8);
    d->idx = tok & 0x7FF;
    d->mask = (tok >> 16) & 0xF;
    if (!d->mask) d->mask = 0xF;
    int mod = (tok >> 20) & 0xF;
    d->sat = (mod & 1) != 0;
    int shift = (tok >> 24) & 0xF;
    d->shift = shift >= 8 ? shift - 16 : shift;
    return true;
}

bool Translator::ParseSrc(const uint32_t* t, size_t n, size_t* pos, Src* s) {
    if (*pos >= n) return Fail("truncated source parameter");
    uint32_t tok = t[(*pos)++];
    s->type = ((tok & 0x70000000) >> 28) | ((tok & 0x1800) >> 8);
    s->idx = tok & 0x7FF;
    s->rel = (tok & 0x2000) != 0;
    for (int i = 0; i < 4; ++i) s->swz[i] = (tok >> (16 + 2 * i)) & 3;
    s->mod = (tok >> 24) & 0xF;
    // vs_1_x: relative addressing is always a0.x and has no token of its own (the extra token starts with vs_2_0)
    if (s->rel && !vs) return Fail("relative addressing in a pixel shader");
    return true;
}

bool Translator::Parse(const uint32_t* t, size_t n) {
    if (n < 1) return Fail("empty shader");
    uint32_t hi = t[0] >> 16;
    if (hi != 0xFFFE && hi != 0xFFFF) return Fail("bad version token");
    vs = hi == 0xFFFE;
    major = (t[0] >> 8) & 0xFF;
    minor = t[0] & 0xFF;
    if (major != 1 || (vs && minor > 1) || (!vs && minor > 3))
        return Fail(std::string("unsupported shader version ") + (vs ? "vs_" : "ps_") + Num(major) + "_" + Num(minor));
    size_t pos = 1;
    while (pos < n) {
        uint32_t tok = t[pos];
        uint32_t op = tok & 0xFFFF;
        if (op == OP_END) break;
        if (op == OP_COMMENT) {
            pos += 1 + ((tok >> 16) & 0x7FFF);
            continue;
        }
        if (op == OP_PHASE) {
            ++pos;
            continue;
        }
        bool coissue = (tok & 0x40000000) != 0;
        ++pos;
        if (op == OP_DCL) {
            if (pos + 2 > n) return Fail("truncated dcl");
            uint32_t usageTok = t[pos++];
            Dst d;
            ParseDst(t[pos++], &d);
            if (d.type == R_INPUT) dcls[d.idx] = {int(usageTok & 0x1F), int((usageTok >> 16) & 0xF)};
            continue;
        }
        if (op == OP_DEF) {
            if (pos + 5 > n) return Fail("truncated def");
            Dst d;
            ParseDst(t[pos++], &d);
            if (d.type != R_CONST) return Fail("def of a non-constant register");
            Sm1Def def{};
            def.reg = uint16_t(d.idx);
            for (int i = 0; i < 4; ++i) std::memcpy(&def.value[i], &t[pos++], 4);
            defs[d.idx] = def;
            continue;
        }
        const OpInfo* info = GetOpInfo(op);
        if (!info) return Fail("unsupported opcode " + Num(int(op)));
        Inst in;
        in.op = op;
        in.coissue = coissue;
        if (info->dst) {
            if (pos >= n) return Fail(std::string("truncated ") + info->name);
            ParseDst(t[pos++], &in.dst);
        }
        in.nsrc = info->src;
        for (int i = 0; i < info->src; ++i)
            if (!ParseSrc(t, n, &pos, &in.src[i])) return false;
        bool isPsOp = op >= OP_TEXCOORD && op <= OP_TEXBEML;
        if (isPsOp && vs) return Fail(std::string(info->name) + " in a vertex shader");
        if ((op == OP_CND || op == OP_CMP) && vs) return Fail(std::string(info->name) + " in a vertex shader");
        if ((op == OP_EXPP || op == OP_LOGP || op == OP_LIT || op == OP_DST || op == OP_RCP || op == OP_RSQ ||
             op == OP_EXP || op == OP_LOG || op == OP_FRC || op == OP_SLT || op == OP_SGE || op == OP_MOVA ||
             (op >= OP_M4x4 && op <= OP_M3x2)) && !vs)
            return Fail(std::string(info->name) + " in a pixel shader");
        insts.push_back(in);
    }
    return true;
}

// float4 expression of a source operand: register, swizzle, then modifier.
bool Translator::SrcExpr(const Src& s, int rowOffset, std::string* out) {
    std::string base;
    int idx = s.idx + rowOffset;
    switch (s.type) {
    case R_TEMP:
        maxTemp = std::max(maxTemp, idx);
        base = "r" + Num(idx);
        break;
    case R_INPUT:
        if (vs) {
            if (idx > 15) return Fail("input register out of range");
            inputsUsed.insert(idx);
            base = std::string(InVar()) + ".v" + Num(idx);
        } else {
            if (idx > 1) return Fail("colour register v" + Num(idx) + " is not in ps_1_x");
            base = std::string(InVar()) + ".d" + Num(idx);
        }
        break;
    case R_CONST:
        if (s.rel) {
            if (idx > 255) return Fail("relative constant base out of range");
            usesA0 = true;
            relBase = relBase < 0 ? idx : std::min(relBase, idx);
            base = "sm1_rel(c, a0 + " + Num(idx) + ")";
        } else if (idx >= int(vs ? kSm1VsConstCount : kSm1PsConstCount)) {
            return Fail("constant register c" + Num(idx) + " out of range");
        } else if (auto d = defs.find(idx); d != defs.end()) {
            std::ostringstream o;
            o << "float4(";
            for (int i = 0; i < 4; ++i) {
                float v = d->second.value[i];
                if (!vs && opt.clampPsConstants) v = std::min(1.0f, std::max(-1.0f, v));
                o << (i ? ", " : "") << Float(v, glsl());
            }
            o << ")";
            base = o.str();
        } else {
            constsUsed.insert(idx);
            base = vs || !opt.clampPsConstants ? "c[" + Num(idx) + "]" : "clamp(c[" + Num(idx) + "], -1.0f, 1.0f)";
        }
        break;
    case R_ADDR:   // t# in a pixel shader
        if (vs) return Fail("address register as a source");
        if (idx > 7) return Fail("texture register out of range");
        maxTex = std::max(maxTex, idx);
        base = "t" + Num(idx);
        break;
    default:
        return Fail("unsupported source register type " + Num(s.type));
    }
    std::string e = base;
    if (s.swz[0] != 0 || s.swz[1] != 1 || s.swz[2] != 2 || s.swz[3] != 3) {
        e += ".";
        for (int i = 0; i < 4; ++i) e += kComp[s.swz[i]];
    }
    switch (s.mod) {
    case 0: break;
    case 1: e = "(-" + e + ")"; break;                                 // neg
    case 2: e = "(" + e + " - 0.5f)"; break;                           // bias
    case 3: e = "(-(" + e + " - 0.5f))"; break;                       // bias + neg
    case 4: e = "((" + e + " - 0.5f) * 2.0f)"; break;                 // sign (bx2)
    case 5: e = "(-((" + e + " - 0.5f) * 2.0f))"; break;              // sign + neg
    case 6: e = "(1.0f - " + e + ")"; break;                           // comp
    case 7: e = "(" + e + " * 2.0f)"; break;                           // x2
    case 8: e = "(-(" + e + " * 2.0f))"; break;                       // x2 + neg
    case 11: e = "abs(" + e + ")"; break;
    case 12: e = "(-abs(" + e + "))"; break;
    default: return Fail("unsupported source modifier " + Num(s.mod));
    }
    *out = e;
    return true;
}

// The sample itself: ESSL's texture() over the stage's sampler uniform, MSL's texture object (or the
// ssaa template, Metal only). 'at' is the coordinate expression already at the sampler's dimensionality.
std::string Translator::SampleAt(int stage, const std::string& at) {
    if (opt.ssaa) return "sm1_smp(ss, tex" + Num(stage) + ", smp" + Num(stage) + ", " + at + ")";
    if (glsl()) return "texture(tex" + Num(stage) + ", " + at + ")";
    return "tex" + Num(stage) + ".sample(smp" + Num(stage) + ", " + at + ")";
}

std::string Translator::Sample(int stage, const std::string& coord) {
    // coord: a float4 expression of the stage's (unprojected) coordinates
    res->samplerMask |= 1u << stage;
    res->coordMask |= 1u << stage;
    std::string c = "(((SM1_PROJECTED >> " + Num(stage) + "u) & 1u) != 0u ? " + coord + " / " + coord + ".w : " + coord + ")";
    std::string at = opt.samplerType[stage] == Sm1SamplerType::Tex2D ? c + ".xy" : c + ".xyz";
    return SampleAt(stage, at);
}

// The float4 value of the instruction (before the destination modifiers) from its sources s[].
bool Translator::Compute(const Inst& in, const std::vector<std::string>& s, std::string* v, std::string* pre) {
    auto rows = [&](int count, int width, std::string* out) {
        // dot products of s[0] with the rows c[n + i]
        std::string comp[4] = {"0.0f", "0.0f", "0.0f", "0.0f"};
        for (int i = 0; i < count; ++i) {
            std::string row;
            if (!SrcExpr(in.src[1], i, &row)) return false;
            std::string a = s[0], rowVar = "m" + Num(tmpCounter) + "_" + Num(i);
            *pre += "float4 " + rowVar + " = " + row + ";\n";
            comp[i] = width == 4 ? "dot(" + a + ", " + rowVar + ")" : "dot(" + a + ".xyz, " + rowVar + ".xyz)";
        }
        *out = "float4(" + comp[0] + ", " + comp[1] + ", " + comp[2] + ", " + comp[3] + ")";
        return true;
    };
    switch (in.op) {
    case OP_MOV: *v = s[0]; return true;
    case OP_MOVA: *v = s[0]; return true;
    case OP_ADD: *v = s[0] + " + " + s[1]; return true;
    case OP_SUB: *v = s[0] + " - " + s[1]; return true;
    case OP_MUL: *v = s[0] + " * " + s[1]; return true;
    case OP_MAD: *v = s[0] + " * " + s[1] + " + " + s[2]; return true;
    case OP_DP3: *v = "float4(dot(" + s[0] + ".xyz, " + s[1] + ".xyz))"; return true;
    case OP_DP4: *v = "float4(dot(" + s[0] + ", " + s[1] + "))"; return true;
    case OP_RCP: *v = "float4(sm1_rcp(" + s[0] + ".x))"; return true;
    case OP_RSQ: *v = "float4(sm1_rsq(" + s[0] + ".x))"; return true;
    case OP_MIN: *v = "min(" + s[0] + ", " + s[1] + ")"; return true;
    case OP_MAX: *v = "max(" + s[0] + ", " + s[1] + ")"; return true;
    case OP_SLT: *v = Select("float4(0.0f)", "float4(1.0f)", s[0] + " < " + s[1],
                             "lessThan(" + s[0] + ", " + s[1] + ")"); return true;
    case OP_SGE: *v = Select("float4(0.0f)", "float4(1.0f)", s[0] + " >= " + s[1],
                             "greaterThanEqual(" + s[0] + ", " + s[1] + ")"); return true;
    case OP_EXP: *v = "float4(sm1_exp(" + s[0] + ".x))"; return true;
    case OP_LOG:
    case OP_LOGP: *v = "float4(sm1_log(" + s[0] + ".x))"; return true;
    case OP_EXPP: *v = "sm1_expp(" + s[0] + ".x)"; return true;
    case OP_LIT: *v = "sm1_lit(" + s[0] + ")"; return true;
    case OP_DST: *v = "float4(1.0f, " + s[0] + ".y * " + s[1] + ".y, " + s[0] + ".z, " + s[1] + ".w)"; return true;
    case OP_FRC: *v = "fract(" + s[0] + ")"; return true;
    case OP_LRP: *v = s[0] + " * (" + s[1] + " - " + s[2] + ") + " + s[2]; return true;
    case OP_CND: *v = Select(s[2], s[1], s[0] + " > 0.5f", "greaterThan(" + s[0] + ", float4(0.5f))"); return true;
    case OP_CMP: *v = Select(s[2], s[1], s[0] + " >= 0.0f",
                             "greaterThanEqual(" + s[0] + ", float4(0.0f))"); return true;
    case OP_M4x4: return rows(4, 4, v);
    case OP_M4x3: return rows(3, 4, v);
    case OP_M3x4: return rows(4, 3, v);
    case OP_M3x3: return rows(3, 3, v);
    case OP_M3x2: return rows(2, 3, v);
    default: break;
    }
    // pixel shader texture instructions; the destination register number is the stage
    int n = in.dst.idx;
    if (in.dst.type != R_ADDR || n > 7) return Fail("texture instruction with a non-texture destination");
    maxTex = std::max(maxTex, n);
    std::string coord = std::string(InVar()) + ".t" + Num(n);
    switch (in.op) {
    case OP_TEX: *v = Sample(n, coord); return true;
    case OP_TEXCOORD:
        res->coordMask |= 1u << n;
        *v = "float4(clamp(" + coord + ".xyz, 0.0f, 1.0f), 1.0f)";
        return true;
    case OP_TEXKILL:
        res->coordMask |= 1u << n;
        res->usesTexkill = true;
        *pre += "if (any(" + (glsl() ? "lessThan(" + coord + ".xyz, float3(0.0f))" : coord + ".xyz < 0.0f") +
                ")) " + Discard() + "\n";
        *v = "";
        return true;
    case OP_TEXBEM:
    case OP_TEXBEML: {
        res->bumpMask |= 1u << n;
        res->samplerMask |= 1u << n;
        res->coordMask |= 1u << n;
        std::string proj = "(((SM1_PROJECTED >> " + Num(n) + "u) & 1u) != 0u ? " + coord + " / " + coord + ".w : " + coord + ")";
        *pre += "float4 bc = " + proj + ";\n";
        *pre += "bc.xy = sm1_bump(bc.xy, ex.bumpMat[" + Num(n) + "], " + s[0] + ".xy);\n";
        std::string at = opt.samplerType[n] == Sm1SamplerType::Tex2D ? "bc.xy" : "bc.xyz";
        std::string sample = SampleAt(n, at);
        if (in.op == OP_TEXBEM) {
            *v = sample;
        } else {
            res->lumMask |= 1u << n;
            *v = sample + " * " + Sat(s[0] + ".z * ex.bumpLum[" + Num(n) + "].x + ex.bumpLum[" + Num(n) + "].y");
        }
        return true;
    }
    default: break;
    }
    return Fail("unsupported instruction");
}

// The statement(s) that write variable 'var' into the destination.
bool Translator::Store(const Inst& in, const std::string& var, std::string* out) {
    const Dst& d = in.dst;
    std::string m = MaskString(d.mask);
    std::string reg;
    switch (d.type) {
    case R_TEMP:
        maxTemp = std::max(maxTemp, d.idx);
        reg = "r" + Num(d.idx);
        break;
    case R_ADDR:
        if (vs) {
            usesA0 = true;
            // vs_1_x mov a0 floors (what DXVK does against the documentation); mova rounds to nearest even
            *out = "a0 = int(" + (in.op == OP_MOVA ? Rint(var + ".x") : "floor(" + var + ".x)") + ");\n";
            return true;
        }
        maxTex = std::max(maxTex, d.idx);
        reg = "t" + Num(d.idx);
        break;
    case R_RASTOUT:
        if (!vs) return Fail("rasteriser output in a pixel shader");
        if (d.idx == 0) { reg = "o_pos"; wPos = true; }
        else if (d.idx == 1) { reg = "o_fog"; wFog = true; }
        else if (d.idx == 2) { reg = "o_pts"; wPts = true; }
        else return Fail("bad rasteriser output register");
        break;
    case R_ATTROUT:
        if (!vs || d.idx > 1) return Fail("bad colour output register");
        reg = "o_d" + Num(d.idx);
        (d.idx ? wD1 : wD0) = true;
        break;
    case R_TEXCRDOUT:
        if (!vs || d.idx > 7) return Fail("bad texture coordinate output register");
        reg = "o_t" + Num(d.idx);
        outTexMask |= 1u << d.idx;
        break;
    default:
        return Fail("unsupported destination register type " + Num(d.type));
    }
    *out = reg + "." + m + " = " + var + (m.size() == 4 ? "" : "." + m) + ";\n";
    return true;
}

bool Translator::EmitGroup(size_t first, size_t last) {
    // [first, last]: one instruction, or an instruction with its co-issued followers. Sources of all are read before
    // any result is written.
    std::string computes, stores;
    for (size_t i = first; i <= last; ++i) {
        const Inst& in = insts[i];
        if (in.op == OP_NOP) continue;
        std::vector<std::string> s;
        std::string pre;
        for (int k = 0; k < in.nsrc; ++k) {
            std::string e;
            if (!SrcExpr(in.src[k], 0, &e)) return false;
            std::string name = "s" + Num(int(i - first)) + "_" + Num(k);
            computes += "float4 " + name + " = " + e + ";\n";
            s.push_back(name);
        }
        std::string value;
        ++tmpCounter;
        if (!Compute(in, s, &value, &pre)) return false;
        computes += pre;
        if (value.empty()) continue;   // texkill
        std::string var = "v" + Num(int(i - first));
        std::string e = value;
        if (in.dst.shift) {
            float k = in.dst.shift > 0 ? float(1 << in.dst.shift) : 1.0f / float(1 << -in.dst.shift);
            e = "(" + e + ") * " + Float(k, glsl());
        }
        if (in.dst.sat) e = "clamp(" + e + ", 0.0f, 1.0f)";
        computes += "float4 " + var + " = " + e + ";\n";
        std::string st;
        if (!Store(in, var, &st)) return false;
        stores += st;
    }
    body += "{\n" + computes + stores + "}\n";
    return true;
}

std::string Translator::Finish() {
    std::ostringstream o;
    if (glsl()) {
        // GLSL ES 3.00. The entry point is always main(); ESSL 3.00 has no specialization constants, so the
        // per-draw switches are read from ex through the prelude's SM1_* macros (the uniform path), and there
        // is no per-sample variant (opt.ssaa is rejected in Run). Constants and the per-draw block are plain
        // uniforms (ESSL 3.00 has no layout(binding)), named per stage -- cVs/cPs, exVs/exPs -- because one
        // program links both stages and a shared name at two sizes or types is a link error; each c[] is
        // sized to what its shader reads. The body text is the same as the MSL one, written with the MSL
        // type names the prelude's macros map onto ESSL's (and c/ex with the macros below).
        res->entry = "main";
        uint32_t cc;
        if (relBase >= 0) {
            cc = kSm1VsConstCount;   // a0-relative reads can reach any of the 256 vectors
        } else {
            int hi = -1;
            for (int i : constsUsed) hi = std::max(hi, i);
            cc = uint32_t(hi + 1);
            if (cc == 0) cc = 1;
        }
        res->constCount = cc;
        o << "#version 300 es\n" << Sm1InterfaceGlsl(vs);
        const char* cName = vs ? "cVs" : "cPs";
        o << "\nuniform vec4 " << cName << "[" << cc << "];\n"
          << "#define c " << cName << "\n";
        if (vs) {
            // reflection (the device binds attribute r to input register r)
            for (int r : inputsUsed) {
                Sm1Input in{uint8_t(r), 0xFF, 0};
                auto d = dcls.find(r);
                if (d != dcls.end()) {
                    in.usage = uint8_t(d->second.first);
                    in.usageIndex = uint8_t(d->second.second);
                }
                res->inputs.push_back(in);
            }
            for (int r : inputsUsed) o << "layout(location = " << r << ") in vec4 sm1_attr" << r << ";\n";
            o << "\nvoid main() {\n";
            if (!inputsUsed.empty()) {
                o << "Sm1VsIn " << InVar() << ";\n";
                for (int r : inputsUsed) o << InVar() << ".v" << r << " = sm1_attr" << r << ";\n";
            }
            for (int i = 0; i <= maxTemp; ++i) o << "float4 r" << i << " = float4(0.0f);\n";
            o << "int a0 = 0;\n"
                 "float4 o_pos = float4(0.0f), o_d0 = float4(0.0f), o_d1 = float4(0.0f), o_fog = float4(1.0f), "
                 "o_pts = float4(ex.pointSize);\n"
                 "float4 o_t0 = float4(0.0f), o_t1 = float4(0.0f), o_t2 = float4(0.0f), o_t3 = float4(0.0f), "
                 "o_t4 = float4(0.0f), o_t5 = float4(0.0f), o_t6 = float4(0.0f), o_t7 = float4(0.0f);\n";
            o << body;
            o << "sm1o_pos = o_pos;\n"
                 "sm1o_pos.xy += float2(ex.halfPixel.x, -ex.halfPixel.y) * o_pos.w;\n"
                 // GL window space is Y-up and clip z spans [-w, w], but every render target (the back
                 // buffer included) is stored top-first like Direct3D's and Direct3D's clip z spans [0, w]:
                 // clip Y is inverted and clip z remapped here, so row 0 of a target ends up the top of the
                 // picture and Present maps it back onto the window, and the depth buffer sees the same
                 // near..far the Direct3D viewport's MinZ/MaxZ assume. The half-pixel shift above is in
                 // Direct3D's orientation and stays as it is (the same screen-space shift the Metal side
                 // applies). sm1o_pos keeps the Direct3D values: the pixel shaders read its z and w of it
                 // (fog depth), which neither remap touches.
                 "gl_Position = vec4(sm1o_pos.x, -sm1o_pos.y, sm1o_pos.z * 2.0 - sm1o_pos.w, sm1o_pos.w);\n"
                 "sm1o_d0 = clamp(o_d0, 0.0f, 1.0f); sm1o_d1 = clamp(o_d1, 0.0f, 1.0f);\n"
                 "sm1o_t0 = o_t0; sm1o_t1 = o_t1; sm1o_t2 = o_t2; sm1o_t3 = o_t3; sm1o_t4 = o_t4; sm1o_t5 = o_t5; "
                 "sm1o_t6 = o_t6; sm1o_t7 = o_t7;\n"
                 "sm1o_fog = clamp(o_fog.x, 0.0f, 1.0f);\n"
                 "gl_PointSize = o_pts.x;\n"
                 "}\n";
            res->writesFog = wFog;
            res->writesPts = wPts;
            res->writesD0 = wD0;
            res->writesD1 = wD1;
            res->texcoordOutMask = outTexMask;
        } else {
            for (int n = 0; n < int(kSm1MaxStages); ++n) {
                if (!(res->samplerMask & (1u << n))) continue;
                const char* type = opt.samplerType[n] == Sm1SamplerType::Tex2D     ? "sampler2D"
                                   : opt.samplerType[n] == Sm1SamplerType::TexCube ? "samplerCube"
                                                                                   : "sampler3D";
                o << "uniform " << type << " tex" << n << ";\n";
            }
            o << "\nvoid main() {\n";
            o << "Sm1PsIn " << InVar() << ";\n"
                 << InVar() << ".pos = sm1o_pos;\n"
                 << InVar() << ".d0 = sm1o_d0; " << InVar() << ".d1 = sm1o_d1;\n"
                 << InVar() << ".t0 = sm1o_t0; " << InVar() << ".t1 = sm1o_t1; " << InVar() << ".t2 = sm1o_t2; "
                 << InVar() << ".t3 = sm1o_t3; " << InVar() << ".t4 = sm1o_t4; " << InVar() << ".t5 = sm1o_t5; "
                 << InVar() << ".t6 = sm1o_t6; " << InVar() << ".t7 = sm1o_t7;\n"
                 << InVar() << ".fog = sm1o_fog;\n";
            for (int i = 0; i <= std::max(maxTemp, 1); ++i) o << "float4 r" << i << " = float4(0.0f);\n";
            for (int i = 0; i <= maxTex; ++i) o << "float4 t" << i << " = " << InVar() << ".t" << i << ";\n";
            o << body;
            o << "float4 outc = clamp(r0, 0.0f, 1.0f);\n"
                 "uint af = SM1_ALPHAFUNC;\n"
                 "if (af != 0u && af != 8u) {\n"
                 "    float a = " + Rint("outc.a * 255.0f") + ", ref = float(ex.misc.y);\n"
                 "    bool pass = af == 1u ? false : af == 2u ? a < ref : af == 3u ? a == ref : af == 4u ? a <= ref :\n"
                 "                af == 5u ? a > ref : af == 6u ? a != ref : a >= ref;\n"
                 "    if (SM1_A2C != 0u) {\n"
                 "        float w = fwidth(outc.a);\n"
                 "        outc.a = w < 1e-5f ? (pass ? 1.0f : 0.0f) : " + Sat("(outc.a - ref / 255.0f) / w + 0.5f") + ";\n"
                 "    } else if (!pass) " + Discard() + "\n"
                 "}\n"
                 "uint fm = SM1_FOGMODE;\n"
                 "if (fm != 0u) {\n"
                 "    float z = SM1_FOGZ != 0u ? " + std::string(InVar()) + ".pos.z : 1.0f / " + InVar() + ".pos.w, f;\n"
                 "    if (fm == 1u) f = " + InVar() + ".fog;\n"
                 "    else if (fm == 2u) f = exp(-ex.fogParams.z * z);\n"
                 "    else if (fm == 3u) f = exp(-(ex.fogParams.z * z) * (ex.fogParams.z * z));\n"
                 "    else f = (ex.fogParams.y - z) / (ex.fogParams.y - ex.fogParams.x);\n"
                 "    outc.rgb = mix(ex.fogColor.rgb, outc.rgb, " + Sat("f") + ");\n"
                 "}\n"
                 "sm1o_color = outc;\n"
                 "}\n";
        }
        return o.str();
    }
    std::string entry = opt.entryName ? opt.entryName : (vs ? "vs_main" : "ps_main");
    res->entry = entry;
    o << Sm1InterfaceMsl();
    if (vs) {
        // reflection
        for (int r : inputsUsed) {
            Sm1Input in{uint8_t(r), 0xFF, 0};
            auto d = dcls.find(r);
            if (d != dcls.end()) {
                in.usage = uint8_t(d->second.first);
                in.usageIndex = uint8_t(d->second.second);
            }
            res->inputs.push_back(in);
        }
        if (!inputsUsed.empty()) {
            o << "struct Sm1VsIn {\n";
            for (int r : inputsUsed) o << "    float4 v" << r << " [[attribute(" << r << ")]];\n";
            o << "};\n";
        }
        o << "vertex Sm1VsOut " << entry << "(";
        if (!inputsUsed.empty()) o << "Sm1VsIn in [[stage_in]], ";
        o << "constant float4* c [[buffer(" << kSm1VsConstBuffer << ")]], constant Sm1VsExtra& ex [[buffer("
          << kSm1VsExtraBuffer << ")]]) {\n";
        for (int i = 0; i <= maxTemp; ++i) o << "float4 r" << i << " = float4(0.0f);\n";
        o << "int a0 = 0;\n"
             "float4 o_pos = float4(0.0f), o_d0 = float4(0.0f), o_d1 = float4(0.0f), o_fog = float4(1.0f), "
             "o_pts = float4(ex.pointSize);\n"
             "float4 o_t0 = float4(0.0f), o_t1 = float4(0.0f), o_t2 = float4(0.0f), o_t3 = float4(0.0f), "
             "o_t4 = float4(0.0f), o_t5 = float4(0.0f), o_t6 = float4(0.0f), o_t7 = float4(0.0f);\n";
        o << body;
        o << "Sm1VsOut out;\n"
             "out.pos = o_pos;\n"
             "out.pos.xy += float2(ex.halfPixel.x, -ex.halfPixel.y) * o_pos.w;\n"
             "out.d0 = clamp(o_d0, 0.0f, 1.0f); out.d1 = clamp(o_d1, 0.0f, 1.0f);\n"
             "out.t0 = o_t0; out.t1 = o_t1; out.t2 = o_t2; out.t3 = o_t3; out.t4 = o_t4; out.t5 = o_t5; "
             "out.t6 = o_t6; out.t7 = o_t7;\n"
             "out.fog = clamp(o_fog.x, 0.0f, 1.0f);\n"
             "out.pts = o_pts.x;\n"
             "return out;\n}\n";
        res->writesFog = wFog;
        res->writesPts = wPts;
        res->writesD0 = wD0;
        res->writesD1 = wD1;
        res->texcoordOutMask = outTexMask;
    } else {
        // opt.ssaa (supersampling): the body is a template over a tag (Sm1SsOn: the samples' LOD bias) and the
        // input struct, with two entry points: entry (Sm1PsIn, as without it) and entry_ss (sample_perspective inputs, which make it
        // per-sample, for a multisampled pass). Without opt.ssaa the text is the single plain function as before.
        std::string params, args;
        for (int n = 0; n < int(kSm1MaxStages); ++n) {
            if (!(res->samplerMask & (1u << n))) continue;
            const char* type = opt.samplerType[n] == Sm1SamplerType::Tex2D     ? "texture2d<float>"
                               : opt.samplerType[n] == Sm1SamplerType::TexCube ? "texturecube<float>"
                                                                               : "texture3d<float>";
            params += std::string(", ") + type + " tex" + Num(n) + " [[texture(" + Num(n) + ")]], sampler smp" + Num(n) +
                      " [[sampler(" + Num(n) + ")]]";
            args += ", tex" + Num(n) + ", smp" + Num(n);
        }
        std::string plain;   // the parameter list without attributes (the template body's)
        for (int n = 0; n < int(kSm1MaxStages); ++n) {
            if (!(res->samplerMask & (1u << n))) continue;
            const char* type = opt.samplerType[n] == Sm1SamplerType::Tex2D     ? "texture2d<float>"
                               : opt.samplerType[n] == Sm1SamplerType::TexCube ? "texturecube<float>"
                                                                               : "texture3d<float>";
            plain += std::string(", ") + type + " tex" + Num(n) + ", sampler smp" + Num(n);
        }
        const std::string common = "constant float4* c [[buffer(" + Num(kSm1PsConstBuffer) + ")]], constant Sm1PsExtra& ex [[buffer(" +
                                   Num(kSm1PsExtraBuffer) + ")]]" + params + ")";
        if (opt.ssaa) {
            o << "template <typename Ss, typename In> inline float4 " << entry << "_body(Ss ss, In in, constant float4* c, constant Sm1PsExtra& ex"
              << plain << ") {\n";
        } else {
            o << "fragment float4 " << entry << "(Sm1PsIn in [[stage_in]], " << common << " {\n";
        }
        for (int i = 0; i <= std::max(maxTemp, 1); ++i) o << "float4 r" << i << " = float4(0.0f);\n";
        for (int i = 0; i <= maxTex; ++i) o << "float4 t" << i << " = in.t" << i << ";\n";
        o << body;
        o << "float4 outc = clamp(r0, 0.0f, 1.0f);\n"
             "uint af = SM1_ALPHAFUNC;\n"
             "if (af != 0u && af != 8u) {\n"
             "    float a = rint(outc.a * 255.0f), ref = float(ex.misc.y);\n"
             "    bool pass = af == 1u ? false : af == 2u ? a < ref : af == 3u ? a == ref : af == 4u ? a <= ref :\n"
             "                af == 5u ? a > ref : af == 6u ? a != ref : a >= ref;\n"
             "    if (SM1_A2C != 0u) {\n"
             "        float w = fwidth(outc.a);\n"
             "        outc.a = w < 1e-5f ? (pass ? 1.0f : 0.0f) : saturate((outc.a - ref / 255.0f) / w + 0.5f);\n"
             "    } else if (!pass) discard_fragment();\n"
             "}\n"
             "uint fm = SM1_FOGMODE;\n"
             "if (fm != 0u) {\n"
             "    float z = SM1_FOGZ != 0u ? in.pos.z : 1.0f / in.pos.w, f;\n"
             "    if (fm == 1u) f = in.fog;\n"
             "    else if (fm == 2u) f = exp(-ex.fogParams.z * z);\n"
             "    else if (fm == 3u) f = exp(-(ex.fogParams.z * z) * (ex.fogParams.z * z));\n"
             "    else f = (ex.fogParams.y - z) / (ex.fogParams.y - ex.fogParams.x);\n"
             "    outc.rgb = mix(ex.fogColor.rgb, outc.rgb, saturate(f));\n"
             "}\n"
             "return outc;\n}\n";
        if (opt.ssaa) {
            o << "fragment float4 " << entry << "(Sm1PsIn in [[stage_in]], " << common << " { return " << entry
              << "_body(Sm1SsOff(), in, c, ex" << args << "); }\n"
              << "fragment float4 " << entry << "_ss(Sm1PsInSS in [[stage_in]], " << common
              << " { return " << entry << "_body(Sm1SsOn(), in, c, ex" << args << "); }\n";
        }
    }
    return o.str();
}

bool Translator::Run(const uint32_t* t, size_t n) {
    // Supersampling needs the per-sample variant (sample_perspective inputs), which ESSL 3.00 has no
    // equivalent of; d3d9gles supersamples by rendering to a larger FBO instead, so the shader stays plain.
    if (opt.ssaa && glsl()) return Fail("ssaa (supersampling) is not available in the GLSL dialect");
    if (!Parse(t, n)) return false;
    res->stage = vs ? Sm1Stage::Vertex : Sm1Stage::Pixel;
    res->major = uint8_t(major);
    res->minor = uint8_t(minor);
    for (size_t i = 0; i < insts.size();) {
        size_t last = i;
        while (last + 1 < insts.size() && insts[last + 1].coissue) ++last;
        if (!EmitGroup(i, last)) return false;
        i = last + 1;
    }
    res->msl = Finish();

    // constant ranges
    std::set<int> used = constsUsed;
    if (relBase >= 0) {
        res->relativeConstants = true;
        for (int i = relBase; i < int(kSm1VsConstCount); ++i) used.insert(i);
    }
    for (auto it = used.begin(); it != used.end();) {
        int first = *it, count = 0;
        while (it != used.end() && *it == first + count) {
            ++count;
            ++it;
        }
        res->constRanges.push_back({uint16_t(first), uint16_t(count)});
    }
    for (auto& d : defs) res->defs.push_back(d.second);
    return true;
}

}  // namespace

const char* Sm1InterfaceMsl() { return kInterfaceMsl; }

std::string Sm1InterfaceGlsl(bool vertex) { return vertex ? kInterfaceGlslVs : kInterfaceGlslPs; }

void Sm1VsColorSwizzle(const std::string& source, uint32_t colorMask, std::string* out) {
    *out = source;
    if (colorMask == 0) return;
    std::string& s = *out;
    std::string defines;
    for (int r = 0; r < 16; ++r) {
        if (!((colorMask >> r) & 1u)) continue;
        std::string decl = "layout(location = " + std::to_string(r) + ") in vec4 sm1_attr" + std::to_string(r) + ";";
        size_t at = s.find(decl);
        if (at == std::string::npos) continue;   // the stage does not read this register
        s.replace(at, decl.size(), decl.substr(0, decl.size() - 1) + "_src;");
        defines += "#define sm1_attr" + std::to_string(r) + " sm1_attr" + std::to_string(r) + "_src.bgra\n";
    }
    if (defines.empty()) return;
    size_t at = s.find("void main() {");
    if (at == std::string::npos) return;   // not a generated vertex stage; leave it alone
    s.insert(at, defines);
}

uint32_t Sm1PixelSpec(const Sm1PsExtra& extra, uint32_t coordMask) {
    uint32_t alpha = extra.misc[0];
    alpha = alpha == 8 ? 0 : alpha > 8 ? 7 : alpha;   // the shader's test treats any function above 8 as GREATEREQUAL
    uint32_t mode = (uint32_t)extra.fogParams[3];
    mode = mode > 4 ? 0 : mode;
    uint32_t fogZ = mode >= 2 && (extra.misc[3] & 1) != 0 ? 1u : 0u;   // vertex fog (1) takes no depth
    return (extra.misc[2] & coordMask & 0xffu) | alpha << 8 | mode << 12 | fogZ << 15;
}

bool Sm1Translate(const uint32_t* tokens, size_t count, const Sm1Options& options, Sm1Result* out, std::string* error) {
    *out = Sm1Result();
    if (error) error->clear();
    Translator t(options, out, error);
    return t.Run(tokens, count);
}
