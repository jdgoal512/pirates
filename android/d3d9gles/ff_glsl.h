// The fixed-function pipeline as one uber-shader pair and the utility blit program, in OpenGL ES 3.00. The FF pair
// is the GLES counterpart of macos/d3d9metal/shaders/fixedfunc.metal (itself ported from DXVK's d3d9 fixed-function
// shaders; zlib licence; Copyright (c) 2017 Philip Rebohle, 2019 Joshua Ashton, 2019 Robin Kertels, 2023 Jeffrey
// Ellison and the DXVK contributors; see LICENSES.md): the same pipeline states, the same stage logic, read at
// runtime from uniforms instead of Metal function constants (ESSL 3.00 has no specialization constants).
//
// The state arrives as:
//   uniform vec4 fc[141];   the FFConstants block (ff_shared.h), one float4 per element, declared by BOTH stages
//                           (same name, type and size = one shared storage; one glProgramUniform4fv per draw)
//   uniform uint kw[27];    the FFKey words (vs[] 0..9, ps[] 10..26), declared by BOTH stages, uploaded on key change
//   uniform int ccFmt;      vertex stage only: bit 0 = the color0 element is a D3DCOLOR (binds BGRA bytes, needs the
//                           .bgra swizzle), bit 1 = the same for color1. The FF program serves every FF draw, and a
//                           draw's layout can carry the color registers as Float4 or as D3DCOLOR, so the swizzle is
//                           a runtime pick here (the translated-shader path bakes it per program instead).
//
// The vertex-to-pixel interface is the translator's, matched exactly (sm1_translate's GLSL preludes): the FF vertex
// stage's outputs are the names a translated pixel shader reads, and the FF pixel stage's inputs are the names a
// translated vertex stage writes, so an FF stage pairs with a programmable one of the other stage (BuildDraw allows
// either half alone). The tail matches the translator's: the half-pixel shift in Direct3D orientation, then the Y
// flip and clip-z remap (row 0 of a top-first target ends up the top of the picture).
//
// Two deliberate divergences from fixedfunc.metal, both forced by ESSL:
// - No supersampling: GLSL has no per-sample inputs here and the backend rejects SSAA, so ssBias is 0 and the
//   PS_FLAGS bits 14-15 selector is never read.
// - No sampling LOD bias: ESSL has no derivative-plus-bias texture() (textureLod takes an explicit level), and the
//   game never sets D3DSAMP_MIPMAPLODBIAS (so fc[50..51] are always 0), which makes plain texture() the exact
//   sampling fixedfunc.metal's bias(0) variant performs.
#pragma once

#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

namespace d3d9gles::gl {

// ---- The fixed-function vertex stage --------------------------------------------------------------------------------

inline constexpr const char* kFFVertexGlsl = R"ESSL(#version 300 es
precision highp float;
precision highp int;

uniform vec4 fc[141];
uniform uint kw[27];
uniform int ccFmt;

// The vertex attributes, one per fixed-function slot (the Attr enum of gl_backend.h). Color0/Color1 arrive BGRA-
// ordered when the element is a D3DCOLOR (the device binds GL_UNSIGNED_BYTE normalized); ccFmt picks the swizzle.
layout(location = 0) in vec4 sm1_attr0;
layout(location = 1) in vec4 sm1_attr1;
layout(location = 2) in vec4 sm1_attr2;
layout(location = 3) in vec4 sm1_attr3;
layout(location = 4) in vec4 sm1_attr4;
layout(location = 5) in vec4 sm1_attr5;
layout(location = 6) in vec4 sm1_attr6;
layout(location = 7) in vec4 sm1_attr7;
layout(location = 8) in vec4 sm1_attr8;
layout(location = 9) in vec4 sm1_attr9;
layout(location = 10) in vec4 sm1_attr10;
layout(location = 11) in vec4 sm1_attr11;
layout(location = 12) in float sm1_attr12;
layout(location = 14) in vec4 sm1_attr14;
layout(location = 15) in vec4 sm1_attr15;

#define VC0 ((ccFmt & 1) != 0 ? sm1_attr10.bgra : sm1_attr10)
#define VC1 ((ccFmt & 2) != 0 ? sm1_attr11.bgra : sm1_attr11)

// The vertex-to-pixel interface (sm1_translate's GLSL vertex half): the FF pixel stage and any translated pixel
// shader declare these same names as inputs.
out vec4 sm1o_pos;
out vec4 sm1o_d0;
out vec4 sm1o_d1;
out vec4 sm1o_t0;
out vec4 sm1o_t1;
out vec4 sm1o_t2;
out vec4 sm1o_t3;
out vec4 sm1o_t4;
out vec4 sm1o_t5;
out vec4 sm1o_t6;
out vec4 sm1o_t7;
out float sm1o_fog;

// The key words. vs[] is 0..9, ps[] 10..26 (ff_shared.h).
#define VS_FLAGS kw[0]
uint vsStageWord(int i) { return kw[1 + i]; }
#define VS_DECL_MASK kw[9]

uint bits(uint value, uint offset, uint count) {
    return (value >> offset) & ((1u << count) - 1u);
}
// The key words are read with plain integer literals at nearly every call site; ESSL 3.00 has no implicit
// int->uint conversion, so this overload (casting here) serves those. The uint form above serves the few calls
// that pass uint expressions (transformTexcoord's texcoord count).
uint bits(uint value, int offset, int count) {
    return (value >> uint(offset)) & ((1u << uint(count)) - 1u);
}
// fma() is not core in ESSL 3.00 (it needs GL_EXT_gpu_shader5, which a GLES 3 device is not required to offer);
// a*b+c is the portable equivalent, and the dropped single-rounding is invisible in fixed-function color math.
#define fma(a, b, c) ((a) * (b) + (c))

// The case labels carry the uint suffix: ESSL 3.00 requires a case label's type to match the switch
// expression's, and SwiftShader enforces it (Adreno tolerated bare ints, so the mismatch only surfaced on the
// emulator: the whole vertex stage failed to compile and every fixed-function draw rendered as the clear).
vec4 loadTexcoord(uint index) {
    switch (index) {
        case 0u: return sm1_attr2;
        case 1u: return sm1_attr3;
        case 2u: return sm1_attr4;
        case 3u: return sm1_attr5;
        case 4u: return sm1_attr6;
        case 5u: return sm1_attr7;
        case 6u: return sm1_attr8;
        default: return sm1_attr9;
    }
}

// D3D9 fixed-function fog, vertex part: 'viewPos' is the view-space position. The factor is 1 for no fog.
float vertexFog(vec4 viewPos, bool posT) {
    bool hasSpecular = bits(VS_FLAGS, 2, 1) != 0u;
    if (bits(VS_FLAGS, 3, 1) == 0u) {
        return 1.0;
    }
    uint mode = bits(VS_FLAGS, 4, 2);
    float depth = bits(VS_FLAGS, 6, 1) != 0u ? length(viewPos.xyz)
                                             : (bits(VS_FLAGS, 7, 1) != 0u ? sm1_attr12 : abs(viewPos.z));
    float fogFactor;
    if (posT) {
        fogFactor = hasSpecular ? VC1.w : 1.0;
    } else if (mode == 3u) {  // linear
        fogFactor = clamp((fc[49].y - depth) * fc[49].x, 0.0, 1.0);
    } else if (mode == 1u || mode == 2u) {
        fogFactor = depth * fc[49].z;
        if (mode == 2u) {
            fogFactor *= fogFactor;
        }
        fogFactor = exp(-fogFactor);
    } else {
        fogFactor = hasSpecular ? VC1.w : 1.0;
    }
    return fogFactor;
}

// One texture stage's coordinates (transformTexCoord of DXVK's vertex shader). 'viewVertex' and 'normal' are in
// view space; 'stage' picks the key word and the texMatrix (fc[12 + 4*stage] .. fc[15 + 4*stage]).
vec4 transformTexcoord(int stage, vec4 viewVertex, vec3 normal, bool posT) {
    uint word = vsStageWord(stage);
    uint inputIndex = bits(word, 0, 3);
    uint tci = bits(word, 3, 3);
    uint flags = bits(word, 6, 3);
    bool projected = bits(word, 9, 1) != 0u;
    uint texcoordCount = bits(VS_DECL_MASK, inputIndex * 3u, 3u);

    uint count = min(flags, 4u);
    bool applyTransform = flags > 1u && flags <= 4u;
    uint projIndex = count != 0u ? count - 1u : 4u;
    vec4 transformed = vec4(0.0);

    if (tci == 0u || tci > 4u) {
        transformed = loadTexcoord(inputIndex);
        if (texcoordCount < 4u) {
            // A missing w is 0 for Direct3D 9 (GL's attribute fill would give 1).
            transformed.w = 0.0;
        }
        if (applyTransform && !posT) {
            // The first component after the last one the vertex has is padded to 1.
            if (texcoordCount >= 1u) {
                if (texcoordCount == 1u) transformed.y = 1.0;
                if (texcoordCount == 2u) transformed.z = 1.0;
                if (texcoordCount == 3u) transformed.w = 1.0;
            }
        } else if (texcoordCount != 0u && !applyTransform) {
            count = texcoordCount;
        }
        projIndex = count != 0u ? count - 1u : 4u;
    } else {
        if (tci == 1u) {  // camera-space normal
            transformed = vec4(normal, 1.0);
        } else if (tci == 2u) {  // camera-space position
            transformed = viewVertex;
        } else if (tci == 3u) {  // camera-space reflection vector
            transformed = vec4(reflect(normalize(viewVertex.xyz), normal), 1.0);
        } else {  // sphere map
            vec3 reflection = reflect(normalize(viewVertex.xyz), normal);
            float m = length(reflection + vec3(0.0, 0.0, 1.0)) * 2.0;
            transformed = vec4(reflection.xy / m + 0.5, 0.0, 1.0);
        }
        if (tci != 4u && !applyTransform) {
            count = 3u;
            projIndex = 4u;
        }
    }
    if (applyTransform && !posT) {
        // The texMatrix as the four rows it lies in memory: a column-constructed mat4 is its transpose, and
        // mat4 * v is then v * M in Direct3D's row-vector convention (the same object Metal's m * v reads).
        transformed = mat4(fc[12 + 4 * stage], fc[13 + 4 * stage], fc[14 + 4 * stage], fc[15 + 4 * stage]) * transformed;
    }
    vec4 result = transformed;
    if (count < 1u) result.x = 0.0;
    if (count < 2u) result.y = 0.0;
    if (count < 3u) result.z = 0.0;
    if (count < 4u) result.w = 0.0;
    if (projected && projIndex < 4u) {
        result.w = transformed[projIndex];
    }
    return result;
}

// D3DMCS: 0 the material, 1 vertex color 0, 2 vertex color 1.
vec4 pickMaterial(uint source, vec4 material) {
    if (source == 1u) return VC0;
    if (source == 2u) return VC1;
    return material;
}

struct Lit {
    vec4 diffuse;
    vec4 specular;
};

// computeLighting of DXVK's vertex shader. 'viewPos' and 'normal' are in view space. One light n occupies
// fc[85 + 7n] .. fc[91 + 7n]: diffuse, specular, ambient, position, direction, params0, params1.
Lit computeLighting(vec4 viewPos, vec3 normal) {
    Lit result;
    result.diffuse = bits(VS_FLAGS, 1, 1) != 0u ? VC0 : vec4(1.0);
    result.specular = bits(VS_FLAGS, 2, 1) != 0u ? VC1 : vec4(0.0, 0.0, 0.0, 1.0);
    if (bits(VS_FLAGS, 8, 1) == 0u) {
        return result;
    }
    // Not const: GLSL requires a const declaration's initializer to be a compile-time constant, and these are
    // read from the key words / constant buffer at run time.
    bool localViewer = bits(VS_FLAGS, 10, 1) != 0u;
    float power = fc[83].w;
    vec4 diffuseValue = vec4(0.0);
    vec4 specularValue = vec4(0.0);
    vec4 ambientValue = vec4(0.0);
    const float SM1_FLT_MAX = 3.40282346e+38;
    for (int i = 0; i < 8; i++) {
        vec4 params0 = fc[90 + 7 * i];
        uint type = uint(params0.x);
        if (type == 0u) {
            break;  // the enabled lights fill the slots from 0; a zero type ends the list
        }
        float range = params0.y;
        float falloff = params0.z;
        float theta = params0.w;
        vec4 params1 = fc[91 + 7 * i];
        float phi = params1.w;

        vec3 delta = fc[88 + 7 * i].xyz - viewPos.xyz;
        float dist = length(delta);
        vec3 hitDir = -fc[89 + 7 * i].xyz;
        float atten = 1.0;
        if (type != 3u) {
            // Range-based attenuation
            atten = fma(dist, params1.z, params1.y);
            atten = fma(dist, atten, params1.x);
            atten = 1.0 / atten;
            atten = min(atten, SM1_FLT_MAX);
            atten = dist > range ? 0.0 : atten;
            hitDir = normalize(delta);
        }
        if (type == 2u) {
            // Angle-based attenuation
            float rho = dot(-hitDir, fc[89 + 7 * i].xyz);
            float spotAtten = (rho - phi) / (theta - phi);
            spotAtten = pow(spotAtten, falloff);
            spotAtten = rho > phi ? spotAtten : 0.0;
            spotAtten = rho <= theta ? spotAtten : 1.0;
            atten *= clamp(spotAtten, 0.0, 1.0);
        }
        // Ambient and diffuse
        float hitDot = clamp(dot(normal, hitDir), 0.0, 1.0);
        ambientValue += fc[87 + 7 * i] * atten;
        diffuseValue += fc[85 + 7 * i] * (hitDot * atten);
        // Specular
        vec3 mid = localViewer ? hitDir - normalize(viewPos.xyz) : hitDir - vec3(0.0, 0.0, 1.0);
        float midDot = clamp(dot(normal, normalize(mid)), 0.0, 1.0);
        if (midDot > 0.0 && hitDot > 0.0) {
            specularValue += fc[86 + 7 * i] * (pow(midDot, power) * atten);
        }
    }
    vec4 matDiffuse = pickMaterial(bits(VS_FLAGS, 12, 2), fc[80]);
    vec4 matAmbient = pickMaterial(bits(VS_FLAGS, 14, 2), fc[81]);
    vec4 matSpecular = pickMaterial(bits(VS_FLAGS, 16, 2), fc[82]);
    vec4 matEmissive = pickMaterial(bits(VS_FLAGS, 18, 2), fc[83]);
    vec4 color0 = fma(matAmbient, fc[84], matEmissive);
    color0 = fma(matAmbient, ambientValue, color0);
    color0 = fma(matDiffuse, diffuseValue, color0);
    color0.a = matDiffuse.a;
    result.diffuse = clamp(color0, 0.0, 1.0);
    if (bits(VS_FLAGS, 11, 1) != 0u) {
        result.specular = clamp(matSpecular * specularValue, 0.0, 1.0);
    }
    return result;
}

void main() {
    bool posT = bits(VS_FLAGS, 0, 1) != 0u;
    vec4 viewVertex = vec4(0.0);
    vec3 normal = sm1_attr1.xyz;
    if (!posT) {
        if (bits(VS_FLAGS, 24, 1) != 0u) {
            // Vertex blending: sum of the vertex through each world-view matrix, weighted; the last weight is what
            // is left of 1. Blend matrix n lies at fc[64 + 4n] .. fc[67 + 4n].
            uint matrixCount = bits(VS_FLAGS, 25, 2);
            bool indexed = bits(VS_FLAGS, 27, 1) != 0u;
            float remaining = 1.0;
            vec4 vtxSum = vec4(0.0);
            vec3 nrmSum = vec3(0.0);
            for (uint i = 0u; i <= matrixCount; i++) {
                // int, not uint: it only feeds the fc[] subscripts below, and keeping it int avoids int*uint /
                // int+uint mixing in '64 + 4 * index' (ESSL 3.00 has no implicit int<->uint conversion).
                int index = int(indexed ? min(uint(roundEven(sm1_attr15[i])), 3u) : i);
                mat4 m = mat4(fc[64 + 4 * index], fc[65 + 4 * index], fc[66 + 4 * index], fc[67 + 4 * index]);
                vec4 vtxResult = m * sm1_attr0;
                vec3 nrmResult = mat3(fc[64 + 4 * index].xyz, fc[65 + 4 * index].xyz, fc[66 + 4 * index].xyz) * normal;
                float weight = remaining;
                if (i < matrixCount) {
                    weight = sm1_attr14[i];
                    remaining -= weight;
                }
                vtxSum = fma(vtxResult, vec4(weight), vtxSum);
                nrmSum = fma(nrmResult, vec3(weight), nrmSum);
            }
            viewVertex = vtxSum;
            normal = nrmSum;
            sm1o_pos = mat4(fc[4], fc[5], fc[6], fc[7]) * viewVertex;
        } else {
            sm1o_pos = mat4(fc[8], fc[9], fc[10], fc[11]) * sm1_attr0;
            viewVertex = mat4(fc[0], fc[1], fc[2], fc[3]) * sm1_attr0;
            // The normal is a row vector times the inverse world-view: the mat3's columns are the rows normalMatrix
            // lies in, so vec * mat3 is (normalMatrix * normal) -- the same object Metal's normal * float3x3 reads.
            normal = normal * mat3(fc[60].xyz, fc[61].xyz, fc[62].xyz);
        }
        if (bits(VS_FLAGS, 9, 1) != 0u) {
            float lengthSquared = dot(normal, normal);
            if (lengthSquared > 0.0) {
                normal *= inversesqrt(lengthSquared);
            }
        }
    } else {
        // Pre-transformed vertices: window coordinates to clip space, component-wise (not a matrix multiply).
        vec4 t = sm1_attr0 * fc[45] + fc[46];
        float rhw = t.w == 0.0 ? 1.0 : 1.0 / t.w;
        t.xyz *= rhw;
        t.w = rhw;
        sm1o_pos = t;
        viewVertex = sm1_attr0;
    }
    sm1o_t0 = transformTexcoord(0, viewVertex, normal, posT);
    sm1o_t1 = transformTexcoord(1, viewVertex, normal, posT);
    sm1o_t2 = transformTexcoord(2, viewVertex, normal, posT);
    sm1o_t3 = transformTexcoord(3, viewVertex, normal, posT);
    sm1o_t4 = transformTexcoord(4, viewVertex, normal, posT);
    sm1o_t5 = transformTexcoord(5, viewVertex, normal, posT);
    sm1o_t6 = transformTexcoord(6, viewVertex, normal, posT);
    sm1o_t7 = transformTexcoord(7, viewVertex, normal, posT);
    Lit lit = computeLighting(viewVertex, normal);
    sm1o_d0 = clamp(lit.diffuse, 0.0, 1.0);
    sm1o_d1 = clamp(lit.specular, 0.0, 1.0);
    sm1o_fog = clamp(vertexFog(viewVertex, posT), 0.0, 1.0);
    // Direct3D 9's pixel centres are on the integers: half a pixel to the right and down (the same shift the
    // translated vertex shaders apply; fc[44] is (1/width, -1/height) as it lies). Then the tail every vertex
    // stage of the backend shares: the Y flip and the clip-z remap (see sm1_translate's Finish).
    sm1o_pos.xy += fc[44].xy * sm1o_pos.w;
    gl_Position = vec4(sm1o_pos.x, -sm1o_pos.y, sm1o_pos.z * 2.0 - sm1o_pos.w, sm1o_pos.w);
    gl_PointSize = 1.0;
}
)ESSL";

// ---- The fixed-function pixel stage --------------------------------------------------------------------------------

inline constexpr const char* kFFPixelGlslTemplate = R"ESSL(#version 300 es
precision highp float;
precision highp int;
precision highp sampler2D;

uniform vec4 fc[141];
uniform uint kw[27];

// All eight stages are statically active (the sample calls sit behind runtime branches over the key), so all eight
// samplers are declared and bound for every draw -- real texture or the backend's dummy.
uniform sampler2D tex0;
uniform sampler2D tex1;
uniform sampler2D tex2;
uniform sampler2D tex3;
uniform sampler2D tex4;
uniform sampler2D tex5;
uniform sampler2D tex6;
uniform sampler2D tex7;

// The vertex-to-pixel interface (sm1_translate's GLSL pixel half): the FF vertex stage and any translated vertex
// shader write these same names.
in vec4 sm1o_pos;
in vec4 sm1o_d0;
in vec4 sm1o_d1;
in vec4 sm1o_t0;
in vec4 sm1o_t1;
in vec4 sm1o_t2;
in vec4 sm1o_t3;
in vec4 sm1o_t4;
in vec4 sm1o_t5;
in vec4 sm1o_t6;
in vec4 sm1o_t7;
in float sm1o_fog;

out vec4 sm1o_color;

// Diagnostic override (PIRATES_D3D9GLES_DBG), 0 = the real pipeline. Localises a wrong picture between the two halves
// of the backend: 1 paints the interpolated clip position (is the transform smooth, and what does the geometry cover?),
// 2 a constant (is any geometry landing here at all, ignoring shading), 3 the raw stage-0 texture sample, 4 the raw
// vertex colour / lighting. Each returns before the stage machine runs.
uniform int dbgMode;
//
// @@VARIANTS@@ This source is the 8-stage template: FFPixelGlslFor(n) below replaces the line-anchored stage-blocks
// marker in main() (the one on its own line, indented) with n unrolled RUN_STAGE blocks -- one program per
// active-stage count, the device's ffPrograms pool. The marker token is spelled out nowhere else in this file: the
// first cut of the comment carried it and find() hit the comment, shipping variants with zero stage blocks (the
// white-fight regression, 2026-12-21). ESSL 3.00 has no specialization constants, and the uber's 8 unrolled stages
// -- every sampler statically live, the 27-case stageOp switch expanded eight times -- cost the fight's fragment
// stage ~4x a constant-color pixel on Adreno (gpu 184 vs 44 ms, the 2026-12-21 battery); a draw's chain ends at
// its first disabled stage (ff_state's active count), so a draw with N active stages never runs stage N and beyond
// and an N-stage unroll is exact.

#define PS_FLAGS kw[10]
uint psOpsWord(int i) { return kw[11 + i]; }
uint psArgsWord(int i) { return kw[19 + i]; }

uint bits(uint value, uint offset, uint count) {
    return (value >> offset) & ((1u << count) - 1u);
}
// See the vertex stage: ESSL 3.00 has no implicit int->uint conversion, and the RUN_STAGE macro reads the
// op/arg words with plain integer literals, so this overload serves those.
uint bits(uint value, int offset, int count) {
    return (value >> uint(offset)) & ((1u << uint(count)) - 1u);
}
// fma() is not core in ESSL 3.00 (it needs GL_EXT_gpu_shader5); a*b+c is the portable equivalent.
#define fma(a, b, c) ((a) * (b) + (c))

// D3DTOP_* (the Direct3D values).
const uint TOP_DISABLE = 1u, TOP_SELECTARG1 = 2u, TOP_SELECTARG2 = 3u, TOP_MODULATE = 4u, TOP_MODULATE2X = 5u,
           TOP_MODULATE4X = 6u, TOP_ADD = 7u, TOP_ADDSIGNED = 8u, TOP_ADDSIGNED2X = 9u, TOP_SUBTRACT = 10u,
           TOP_ADDSMOOTH = 11u, TOP_BLENDDIFFUSEALPHA = 12u, TOP_BLENDTEXTUREALPHA = 13u,
           TOP_BLENDFACTORALPHA = 14u, TOP_BLENDTEXTUREALPHAPM = 15u, TOP_BLENDCURRENTALPHA = 16u,
           TOP_PREMODULATE = 17u, TOP_MODULATEALPHA_ADDCOLOR = 18u, TOP_MODULATECOLOR_ADDALPHA = 19u,
           TOP_MODULATEINVALPHA_ADDCOLOR = 20u, TOP_MODULATEINVCOLOR_ADDALPHA = 21u, TOP_BUMPENVMAP = 22u,
           TOP_BUMPENVMAPLUMINANCE = 23u, TOP_DOTPRODUCT3 = 24u, TOP_MULTIPLYADD = 25u, TOP_LERP = 26u;
// Arguments as ff_state.cpp packs them: the selector in bits 0-2, complement 8, alpha replicate 16.
const uint TA_DIFFUSE = 0u, TA_CURRENT = 1u, TA_TEXTURE = 2u, TA_TFACTOR = 3u, TA_SPECULAR = 4u, TA_TEMP = 5u,
           TA_CONSTANT = 6u;

struct StageArgValues {
    vec4 arg0, arg1, arg2;
};

struct StageState {
    vec4 current;
    vec4 temp;
    bool premodulateColor;
    bool premodulateAlpha;
};

vec4 readArg(uint arg, int stage, vec4 diffuse, vec4 specular, vec4 current, vec4 temp, vec4 textureVal,
             bool premodulate) {
    vec4 reg = vec4(1.0);
    switch (arg & 7u) {
        case TA_CONSTANT: reg = fc[52 + stage]; break;
        case TA_CURRENT: reg = premodulate ? current * textureVal : current; break;
        case TA_DIFFUSE: reg = diffuse; break;
        case TA_SPECULAR: reg = specular; break;
        case TA_TEMP: reg = temp; break;
        case TA_TEXTURE: reg = textureVal; break;
        case TA_TFACTOR: reg = fc[47]; break;
    }
    if ((arg & 8u) != 0u) reg = vec4(1.0) - reg;
    if ((arg & 16u) != 0u) reg = reg.aaaa;
    return reg;
}

vec4 stageOp(uint op, vec4 dst, StageArgValues a, vec4 current, vec4 textureVal, vec4 diffuse) {
    switch (op) {
        case TOP_SELECTARG1: return a.arg1;
        case TOP_SELECTARG2: return a.arg2;
        case TOP_MODULATE4X: return clamp(a.arg1 * a.arg2 * 4.0, 0.0, 1.0);
        case TOP_MODULATE2X: return clamp(a.arg1 * a.arg2 * 2.0, 0.0, 1.0);
        case TOP_MODULATE: return clamp(a.arg1 * a.arg2, 0.0, 1.0);
        case TOP_ADDSIGNED2X: return clamp(2.0 * (a.arg1 + (a.arg2 - vec4(0.5))), 0.0, 1.0);
        case TOP_ADDSIGNED: return clamp(a.arg1 + (a.arg2 - vec4(0.5)), 0.0, 1.0);
        case TOP_ADD: return clamp(a.arg1 + a.arg2, 0.0, 1.0);
        case TOP_SUBTRACT: return clamp(a.arg1 - a.arg2, 0.0, 1.0);
        case TOP_ADDSMOOTH: return clamp(fma(vec4(1.0) - a.arg1, a.arg2, a.arg1), 0.0, 1.0);
        case TOP_BLENDDIFFUSEALPHA: return mix(a.arg2, a.arg1, diffuse.aaaa);
        case TOP_BLENDTEXTUREALPHA: return mix(a.arg2, a.arg1, textureVal.aaaa);
        case TOP_BLENDFACTORALPHA: return mix(a.arg2, a.arg1, fc[47].aaaa);
        case TOP_BLENDTEXTUREALPHAPM: return clamp(fma(a.arg2, vec4(1.0) - textureVal.aaaa, a.arg1), 0.0, 1.0);
        case TOP_BLENDCURRENTALPHA: return mix(a.arg2, a.arg1, current.aaaa);
        case TOP_PREMODULATE: return a.arg1;
        case TOP_MODULATEALPHA_ADDCOLOR: return clamp(fma(a.arg1.aaaa, a.arg2, a.arg1), 0.0, 1.0);
        case TOP_MODULATECOLOR_ADDALPHA: return clamp(fma(a.arg1, a.arg2, a.arg1.aaaa), 0.0, 1.0);
        case TOP_MODULATEINVALPHA_ADDCOLOR: return clamp(fma(vec4(1.0) - a.arg1.aaaa, a.arg2, a.arg1), 0.0, 1.0);
        case TOP_MODULATEINVCOLOR_ADDALPHA: return clamp(fma(vec4(1.0) - a.arg1, a.arg2, a.arg1.aaaa), 0.0, 1.0);
        case TOP_BUMPENVMAPLUMINANCE:
        case TOP_BUMPENVMAP: return dst;  // M4
        case TOP_DOTPRODUCT3: return clamp(vec4(dot(a.arg1.rgb - vec3(0.5), a.arg2.rgb - vec3(0.5)) * 4.0), 0.0, 1.0);
        case TOP_MULTIPLYADD: return clamp(fma(a.arg1, a.arg2, a.arg0), 0.0, 1.0);
        case TOP_LERP: return mix(a.arg2, a.arg1, a.arg0);
        default: return dst;
    }
}

// The sample itself. Plain texture(): the stage lodBias (fc[50..51]) is always 0 (the game never sets
// D3DSAMP_MIPMAPLODBIAS) and there is no SSAA bias here, which makes this the exact sampling of fixedfunc.metal's
// bias(0) variant (ESSL has no derivative-plus-bias form; see the header comment).
vec4 sampleStage(int stage, vec4 coord, bool projected) {
    if (projected) {
        coord /= coord.w;
    }
    // Each sampler is named outright rather than reached through a tex##i paste macro: the Adreno preprocessor
    // rejects the token-paste here (it reports a bogus "preprocessor command" error plus 'tex' undeclared).
    switch (stage) {
        case 0: return texture(tex0, coord.xy);
        case 1: return texture(tex1, coord.xy);
        case 2: return texture(tex2, coord.xy);
        case 3: return texture(tex3, coord.xy);
        case 4: return texture(tex4, coord.xy);
        case 5: return texture(tex5, coord.xy);
        case 6: return texture(tex6, coord.xy);
        default: return texture(tex7, coord.xy);
    }
}

#define RUN_STAGE(i, coordVec)                                                                                    \
    if (!stopped) {                                                                                               \
        uint ops = psOpsWord(i);                                                                                  \
        uint args = psArgsWord(i);                                                                                \
        uint colorOp = bits(ops, 0, 5);                                                                           \
        uint alphaOp = bits(ops, 8, 5);                                                                           \
        if (colorOp == TOP_DISABLE) {                                                                             \
            stopped = true;                                                                                       \
        } else {                                                                                                  \
            bool storeToTemp = bits(ops, 15, 1) != 0u;                                                             \
            vec4 prev = storeToTemp ? state.temp : state.current;                                                 \
            vec4 next = prev;                                                                                      \
            bool projected = bits(PS_FLAGS, 16 + i, 1) != 0u;                                                      \
            vec4 textureVal = sampleStage(i, coordVec, projected);                                                 \
            uint ca0 = bits(args, 0, 5), ca1 = bits(args, 5, 5), ca2 = bits(args, 10, 5);                          \
            uint aa0 = bits(args, 16, 5), aa1 = bits(args, 21, 5), aa2 = bits(args, 26, 5);                        \
            bool fastPath = colorOp == alphaOp && ca0 == aa0 && ca1 == aa1 && ca2 == aa2 &&                        \
                            state.premodulateColor == state.premodulateAlpha;                                      \
            StageArgValues cv;                                                                                     \
            cv.arg0 = readArg(ca0, i, sm1o_d0, sm1o_d1, state.current, state.temp, textureVal,                    \
                              state.premodulateColor);                                                             \
            cv.arg1 = readArg(ca1, i, sm1o_d0, sm1o_d1, state.current, state.temp, textureVal,                    \
                              state.premodulateColor);                                                             \
            cv.arg2 = readArg(ca2, i, sm1o_d0, sm1o_d1, state.current, state.temp, textureVal,                    \
                              state.premodulateColor);                                                             \
            if (fastPath || colorOp == TOP_DOTPRODUCT3) {                                                           \
                next = stageOp(colorOp, prev, cv, state.current, textureVal, sm1o_d0);                             \
            } else {                                                                                               \
                next.rgb = stageOp(colorOp, prev, cv, state.current, textureVal, sm1o_d0).rgb;                      \
                if (alphaOp != TOP_DISABLE) {                                                                      \
                    StageArgValues av;                                                                             \
                    av.arg0 = readArg(aa0, i, sm1o_d0, sm1o_d1, state.current, state.temp, textureVal,              \
                                      state.premodulateAlpha);                                                     \
                    av.arg1 = readArg(aa1, i, sm1o_d0, sm1o_d1, state.current, state.temp, textureVal,              \
                                      state.premodulateAlpha);                                                     \
                    av.arg2 = readArg(aa2, i, sm1o_d0, sm1o_d1, state.current, state.temp, textureVal,              \
                                      state.premodulateAlpha);                                                     \
                    next.a = stageOp(alphaOp, prev, av, state.current, textureVal, sm1o_d0).a;                      \
                }                                                                                                   \
            }                                                                                                       \
            if (storeToTemp) {                                                                                      \
                state.temp = next;                                                                                 \
            } else {                                                                                               \
                state.current = next;                                                                              \
            }                                                                                                       \
            state.premodulateColor = colorOp == TOP_PREMODULATE;                                                   \
            state.premodulateAlpha = alphaOp == TOP_PREMODULATE;                                                   \
        }                                                                                                           \
    }

vec3 pixelFog(vec3 color, float vertexFogFactor, vec4 position) {
    if (bits(PS_FLAGS, 1, 1) == 0u) {
        return color;
    }
    uint mode = bits(PS_FLAGS, 2, 2);
    float depth = bits(PS_FLAGS, 4, 1) != 0u ? position.z : 1.0 / position.w;
    float fogFactor;
    if (mode == 3u) {
        fogFactor = (fc[49].y - depth) * fc[49].x;
    } else if (mode == 1u || mode == 2u) {
        fogFactor = depth * fc[49].z;
        if (mode == 2u) {
            fogFactor *= fogFactor;
        }
        fogFactor = exp(-fogFactor);
    } else {
        fogFactor = vertexFogFactor;
    }
    fogFactor = max(min(fogFactor, 1.0), 0.0);
    return mix(fc[48].rgb, color, fogFactor);
}

void main() {
    if (dbgMode == 1) {
        float w = abs(sm1o_pos.w) < 1e-6 ? 1e-6 : sm1o_pos.w;
        sm1o_color = vec4(clamp(sm1o_pos.xyz / w * 0.5 + 0.5, 0.0, 1.0), 1.0);
        return;
    }
    if (dbgMode == 2) {
        sm1o_color = vec4(1.0, 0.0, 0.0, 1.0);
        return;
    }
    if (dbgMode == 3) {
        sm1o_color = texture(tex0, sm1o_t0.xy);
        return;
    }
    if (dbgMode == 4) {
        sm1o_color = sm1o_d0;
        return;
    }
    StageState state;
    state.current = sm1o_d0;
    state.temp = vec4(0.0);
    state.premodulateColor = false;
    state.premodulateAlpha = false;
    bool stopped = false;
    //@@FF_STAGE_BLOCKS@@

    if (bits(PS_FLAGS, 0, 1) != 0u) {
        state.current.rgb += sm1o_d1.rgb;
    }
    state.current.rgb = pixelFog(state.current.rgb, sm1o_fog, sm1o_pos);

    if (bits(PS_FLAGS, 11, 1) != 0u) {
        uint compare = bits(PS_FLAGS, 8, 3);
        if (compare < 7u) {
            float alpha = roundEven(clamp(state.current.a, 0.0, 1.0) * 255.0);
            float reference = fc[49].w;
            bool pass;
            switch (compare) {
                case 0u: pass = false; break;
                case 1u: pass = alpha < reference; break;
                case 2u: pass = alpha == reference; break;
                case 3u: pass = alpha <= reference; break;
                case 4u: pass = alpha > reference; break;
                case 5u: pass = alpha != reference; break;
                default: pass = alpha >= reference; break;
            }
            if (bits(PS_FLAGS, 12, 1) != 0u) {
                // Alpha-to-coverage: never set on this backend (the caps do not offer it and ff_state never packs
                // the bit); kept so the stage logic stays identical to fixedfunc.metal's.
                float a = clamp(state.current.a, 0.0, 1.0);
                float w = fwidth(a);
                state.current.a = w < 1e-5 ? (pass ? 1.0 : 0.0) : clamp((a - reference / 255.0) / w + 0.5, 0.0, 1.0);
            } else if (!pass) {
                discard;
            }
        }
    }
    sm1o_color = state.current;
}
)ESSL";

// The fixed-function pixel stage specialized to `stages` active stages (0..8): the template above with exactly that
// many unrolled RUN_STAGE blocks in place of the marker. A draw's chain ends at its first disabled stage (or at a
// stage whose combiner reads an unbound texture), so a draw with N active stages never executes stage N and beyond
// and the unroll is exact -- the per-stage bodies are the uber's, character for character; only their count differs.
// The device compiles one program per count it meets (gl_backend's ffPrograms pool) and picks by the draw's
// build.activeStages. FFPixelGlslFor(kFFStages) is the old uber, for the mixed draws (translated vertex stage +
// fixed-function pixel stage) whose program cache is not keyed on the stage count.

// The marker as a whole line (newline + indent + token), not the bare token: the first cut searched for the bare
// token and found it in a comment that quoted it, pasting the blocks into the comment and leaving main() with
// none -- every variant rendered only the diffuse term (the white-fight regression, 2026-12-21).
inline constexpr std::string_view kFFStageMarker = "\n    //@@FF_STAGE_BLOCKS@@";

// The template carries the marker exactly once, checked at build time: a missing or duplicated marker would
// generate variants with the wrong stage count (zero blocks render only the diffuse term), and that must fail
// here rather than on a device.
constexpr unsigned CountFFStageMarkers(std::string_view src) {
    unsigned count = 0;
    for (size_t at = src.find(kFFStageMarker); at != std::string_view::npos; at = src.find(kFFStageMarker, at + 1)) {
        count++;
    }
    return count;
}
static_assert(CountFFStageMarkers(kFFPixelGlslTemplate) == 1,
              "the pixel-stage template needs exactly one line-anchored stage-blocks marker");

inline std::string FFPixelGlslFor(unsigned stages) {
    if (stages > kFFStages) {
        stages = kFFStages;
    }
    std::string src(kFFPixelGlslTemplate);
    size_t at = src.find(kFFStageMarker);
    if (at == std::string::npos) {
        return src;  // unreachable: the static_assert above guarantees the marker
    }
    char block[48];
    std::string blocks;
    for (unsigned i = 0; i < stages; i++) {
        snprintf(block, sizeof(block), "    RUN_STAGE(%u, sm1o_t%u)\n", i, i);
        blocks += block;
    }
    // Replace the leading newline too: the blocks carry their own indent and end in one, so main() keeps its shape.
    src.replace(at, kFFStageMarker.size(), blocks);
    return src;
}

// ---- The blit program ----------------------------------------------------------------------------------------------
// One program for every texel-rectangle copy: Present (back buffer to window, alpha forced to 1), StretchRect,
// CopyTexture and the X8R8G8B8 sample-shadow fill (uAlphaOne = 1), and the passthrough copies (uAlphaOne = 0).
// A fullscreen triangle from gl_VertexID (no vertex buffers). The uv rectangle arrives in texel-space endpoints
// (uUvRect.xy = the source rectangle's top-left in UVs, .zw its bottom-right); the y of the fraction is inverted
// (0.5 - 0.5p) because the default framebuffer is Y-up while every render target and the back buffer are stored
// top-first. StretchRect and CopyTexture therefore pass the uv rectangle with its v endpoints swapped (see
// gl_backend.cpp); Present passes (0, 0, 1, 1) and lands unflipped.

inline constexpr const char* kBlitVertexGlsl = R"ESSL(#version 300 es
precision highp float;

uniform vec4 uUvRect;
out vec2 vUv;

void main() {
    vec2 p = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0);
    vUv = mix(uUvRect.xy, uUvRect.zw, vec2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5));
    gl_Position = vec4(p, 0.0, 1.0);
}
)ESSL";

inline constexpr const char* kBlitPixelGlsl = R"ESSL(#version 300 es
precision highp float;
precision highp sampler2D;

uniform sampler2D uSrc;
uniform int uAlphaOne;
in vec2 vUv;
out vec4 sm1o_color;

void main() {
    vec4 c = texture(uSrc, vUv);
    sm1o_color = uAlphaOne != 0 ? vec4(c.rgb, 1.0) : c;
}
)ESSL";

}  // namespace d3d9gles::gl