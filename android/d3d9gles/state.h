// The Direct3D 9 device state, as plain data: every setter stores into it, and the draw path reads it (M1 on). Copying
// it is how a state block captures and applies.
#pragma once

#include <map>

#include "common.h"

namespace d3d9gles {

constexpr unsigned kMaxStreams = 16;
constexpr unsigned kMaxSamplers = 16;
constexpr unsigned kTextureStages = 8;
constexpr unsigned kRenderStateCount = 256;
constexpr unsigned kStageStateCount = 33;
constexpr unsigned kSamplerStateCount = 14;
constexpr unsigned kVertexConstants = 256;
constexpr unsigned kPixelConstants = 8;
constexpr unsigned kWorldMatrices = 4;
// VIEW, PROJECTION, TEXTURE0-7 and WORLDMATRIX(0..3): see TransformSlot.
constexpr unsigned kTransformSlots = 4 + 8 + kWorldMatrices;

// -1 for a transform the library does not keep.
inline int TransformSlot(D3DTRANSFORMSTATETYPE state) {
    if (state == D3DTS_VIEW) {
        return 0;
    }
    if (state == D3DTS_PROJECTION) {
        return 1;
    }
    if (state >= D3DTS_TEXTURE0 && state <= D3DTS_TEXTURE7) {
        return 4 + (int)(state - D3DTS_TEXTURE0);
    }
    if (state >= D3DTS_WORLDMATRIX(0) && state < D3DTS_WORLDMATRIX(kWorldMatrices)) {
        return 12 + (int)(state - D3DTS_WORLDMATRIX(0));
    }
    return -1;
}

struct StreamSource {
    IDirect3DVertexBuffer9* buffer;  // the device holds a reference on each object in the state
    UINT offset;
    UINT stride;
    UINT divider;
};

struct LightEntry {
    D3DLIGHT9 light;
    bool defined;
    bool enabled;
};

struct DeviceState {
    DWORD renderStates[kRenderStateCount];
    DWORD stageStates[kTextureStages][kStageStateCount];
    DWORD samplerStates[kMaxSamplers][kSamplerStateCount];
    D3DMATRIX transforms[kTransformSlots];
    D3DMATERIAL9 material;
    // By Direct3D light index, which is sparse and unbounded: Gamebryo numbers its lights from a counter every light
    // it makes takes the next of, never reused, and it only calls SetLight again when a light changed (a light that is
    // switched off and on keeps its definition). Ordered, so the shader's light order is the same every run.
    // Only lights that were defined (SetLight) or enabled are in it: LightEnable(FALSE) of an unknown index adds nothing.
    std::map<DWORD, LightEntry> lights;
    // The indices of the enabled lights, ascending (the order the fixed-function shader gets them in): what a draw walks
    // instead of every light the game ever defined. Kept by LightEnable and ApplyState; meaningless in a state block.
    std::vector<DWORD> enabledLights;
    // One above the highest light index touched since the device was reset (what the map's last key plus one used to be
    // when LightEnable also added the lights it switched off): the range a state block's Apply switches lights off in.
    size_t lightCeiling = 0;
    D3DVIEWPORT9 viewport;
    RECT scissor;
    float vertexConstants[kVertexConstants][4];
    float pixelConstants[kPixelConstants][4];
    StreamSource streams[kMaxStreams];
    DWORD fvf;
    IDirect3DIndexBuffer9* indices;
    IDirect3DVertexDeclaration9* declaration;
    IDirect3DVertexShader9* vertexShader;
    IDirect3DPixelShader9* pixelShader;
    IDirect3DBaseTexture9* textures[kMaxSamplers];
};

// What a new device starts from (the Direct3D 9 defaults the game relies on; the rest is zero).
void ResetState(DeviceState* state, UINT width, UINT height);

}  // namespace d3d9gles
