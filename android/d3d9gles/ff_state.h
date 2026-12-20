// The fixed-function pipeline's key and constants, from the device state (ported from DXVK's UpdateFixedFunctionPS
// and UpdateFixedFunctionVS; zlib licence; Copyright (c) 2017 Philip Rebohle, 2019 Joshua Ashton, 2019 Robin Kertels, 2023 Jeffrey Ellison and the DXVK contributors; see LICENSES.md).
#pragma once

#include "common.h"
#include "gl_backend.h"
#include "state.h"
#include "vertex_layout.h"

namespace d3d9gles {

D3DMATRIX MultiplyMatrices(const D3DMATRIX& a, const D3DMATRIX& b);
// The general 4x4 inverse; false (and the identity) for a singular matrix.
bool InvertMatrix(const D3DMATRIX& in, D3DMATRIX* out);

struct FFBuild {
    unsigned activeStages;       // stages that run (the chain ends at the first disabled one)
    unsigned textureStageMask;   // stages whose texture the combiners may sample
    bool bumpUnimplemented;      // BUMPENVMAP through the fixed function (not implemented; caps do not offer it)
    bool tweenUnimplemented;     // D3DVBF_TWEENING (needs the second position stream): not used by the game so far
};

// textureBound: which of the stages have a texture set. renderTargetAlpha: whether the colour target has alpha.
// vertexHalf / pixelHalf: which halves of the key are filled (the other stage is a translated shader, which reads no key).
void BuildFFKey(const DeviceState& state, const VertexFlags& vertex, unsigned textureBound, FFKey* key, FFBuild* build,
                bool vertexHalf = true, bool pixelHalf = true);
// The vertex blend matrices are only computed when the state asks for vertex blending.
void BuildFFConstants(const DeviceState& state, const VertexFlags& vertex, FFConstants* constants);

uint64_t HashKey(const FFKey& key, bool vertexSide);

}  // namespace d3d9gles
