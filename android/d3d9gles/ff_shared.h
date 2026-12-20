// What the fixed-function pipeline's C++ (ff_state.cpp, both backends) and its shaders (shaders/fixedfunc.metal on
// macOS, ff_glsl.h on Android) share: the pipeline key (the Metal function constants / the GL kw[] uniform) and the
// per-draw constants block (the Metal buffer / the GL fc[] uniform). The logic they carry is ported from DXVK's d3d9
// fixed-function shaders (zlib licence; Copyright (c) 2017 Philip Rebohle, 2019 Joshua Ashton, 2019 Robin Kertels,
// 2023 Jeffrey Ellison and the DXVK contributors; see LICENSES.md).
#pragma once

#define FF_STAGES 8
#define FF_LIGHTS 8
#define FF_BLEND_MATRICES 4

// One uint32 per function constant (Metal) / kw[] element (GL). fixedfunc.metal declares constant i as `kWordN`;
// the GL stages read the same word i as kw[i] (vs[] 0..9, ps[] 10..26).
//   vs[0]  flags: bit 0 pre-transformed (XYZRHW), 1 has colour 0, 2 has colour 1, 3 fog enabled, 4-5 vertex fog mode
//          (D3DFOG_*), 6 range fog, 7 vertex has a fog coordinate, 8 lighting, 9 normalize normals, 10 local viewer,
//          11 specular enabled, 12-13 diffuse / 14-15 ambient / 16-17 specular / 18-19 emissive material source
//          (0 material, 1 vertex colour 0, 2 vertex colour 1; already resolved against COLORVERTEX and the vertex
//          format), 20-23 unused (the light count is data: see lights[]), 24 vertex blend, 25-26 vertex blend weights (0-3), 27 indexed
//          vertex blend
//   vs[1..8] per texture stage: bits 0-2 texcoord index, 3-5 TCI (0 pass-through, 1 camera normal, 2 camera position,
//          3 reflection vector, 4 sphere map), 6-8 transform count (D3DTTFF_COUNTn), 9 projected
//   vs[9]  three bits per texcoord index: the component count the vertex declares
//   ps[0]  flags: bit 0 specular added, 1 fog enabled, 2-3 pixel fog mode, 4 fog from z (not w), 8-10 alpha test
//          compare (D3DCMP_ - 1; 7 = always), 11 alpha test enabled, 16-23 stage projected
//   ps[1..8]  per stage: bits 0-4 colour op, 8-12 alpha op, 15 result goes to TEMP
//   ps[9..16] per stage: colour args 0-2 in bits 0-14 (5 bits each), alpha args 0-2 in bits 16-30
#define FF_VS_WORDS 10
#define FF_PS_WORDS 17

#ifdef __METAL_VERSION__
#include <metal_stdlib>
typedef metal::float4x4 ffmat4;
typedef metal::float4 ffvec4;
#else
#include <cstdint>
#include <cstring>
struct alignas(16) ffmat4 {
    float m[16];  // a Direct3D matrix as it lies in memory: the shader reads it as float4x4 and multiplies N * v
};
struct alignas(16) ffvec4 {
    float v[4];
};
struct FFKey {
    uint32_t vs[FF_VS_WORDS];
    uint32_t ps[FF_PS_WORDS];
};
constexpr unsigned kFFStages = FF_STAGES;
#endif


// One enabled light, transformed to view space (DXVK's D3D9Light).
struct FFLight {
    ffvec4 diffuse;
    ffvec4 specular;
    ffvec4 ambient;
    ffvec4 position;
    ffvec4 direction;
    ffvec4 params0;  // type (D3DLIGHT_*), range, falloff, theta (cos of half the angle)
    ffvec4 params1;  // attenuation 0, 1, 2, phi (cos of half the angle)
};

// Per draw, through setVertexBytes and setFragmentBytes (the same block).
struct FFConstants {
    ffmat4 worldView;
    ffmat4 projection;
    ffmat4 worldViewProj;
    ffmat4 texMatrix[FF_STAGES];
    ffvec4 halfPixel;              // (1/width, -1/height): Direct3D 9's half-pixel shift in clip space, times w
    ffvec4 viewportInverseExtent;  // pre-transformed vertices: x * ex + ox
    ffvec4 viewportInverseOffset;
    ffvec4 textureFactor;
    ffvec4 fogColor;
    ffvec4 fogParams;              // x 1/(end-start), y end, z density, w alpha reference (0..255)
    ffvec4 lodBias[FF_STAGES / 4];
    ffvec4 stageConstant[FF_STAGES];
    // Lighting (view space, as DXVK's D3D9Light), materials and vertex blending.
    ffmat4 normalMatrix;           // inverse of world-view: the shader multiplies the normal as a row vector by it
    ffmat4 blendWorldView[FF_BLEND_MATRICES];
    ffvec4 materialDiffuse;
    ffvec4 materialAmbient;
    ffvec4 materialSpecular;
    ffvec4 materialEmissive;       // w: specular power
    ffvec4 globalAmbient;
    FFLight lights[FF_LIGHTS];     // enabled lights from slot 0, types 1-3; params0.x == 0 ends the list (not part of the key)
};

#ifndef __METAL_VERSION__
// setVertexBytes takes at most 4 KB.
static_assert(sizeof(FFConstants) <= 4096, "FFConstants must fit setVertexBytes");
#endif
