// IDirect3DDevice9 on Metal. Every method of the interface exists: the state setters store into DeviceState, draws go to
// Metal (device_draw.cpp). The methods the game does not use are in device_stubs.inc: they log once and return a code
// the engine survives. State blocks capture and apply the whole DeviceState (CreateStateBlock / Apply; no recording).
#pragma once

#include "common.h"
#include "resources.h"
#include "state.h"

namespace d3d9gles {

class Direct3D;

class D3D9Device final : public Refcounted<IDirect3DDevice9> {
public:
    D3D9Device(Direct3D* parent, UINT adapter, HWND focusWindow, DWORD behaviorFlags);
    ~D3D9Device() override;
    // After construction: the Metal device and the back buffer for the (already filled in) present parameters.
    HRESULT Init(D3DPRESENT_PARAMETERS* parameters);

#include "device_methods.inc"

    // For StateBlock.
    void CaptureState(DeviceState* into);
    // Lights follow DXVK: a block holds lights only when it is not PIXELSTATE; Apply sets the block's defined lights and
    // then LightEnable for the indices that hold a light (below its ceiling).
    void ApplyState(const DeviceState* from, bool lights, size_t lightCeiling);
    size_t LightCeiling() const { return m_state.lightCeiling; }
    void ReleaseStateObjects(DeviceState* state);

    unsigned long DrawCalls() const { return m_drawCalls; }

protected:
    bool Matches(REFIID riid) const override;

private:
    HRESULT BuildBackBuffer(const D3DPRESENT_PARAMETERS* parameters);
    void RetainStateObjects(DeviceState* state);
    void DropSurfaces();
    gl::Texture* GpuOf(IDirect3DSurface9* surface);
    bool BuildDraw(gl::DrawCall* draw, D3DPRIMITIVETYPE type, UINT primitives, const UINT* streamStride);

    Direct3D* m_parent;
    UINT m_adapter;
    HWND m_window;
    DWORD m_behavior;
    D3DPRESENT_PARAMETERS m_parameters;
    unsigned m_samples = 1;   // of the back buffer and the automatic depth buffer (gl::EffectiveSamples)
    DeviceLink* m_link;
    gl::Device* m_gles = nullptr;

    DeviceState m_state;
    Surface* m_backBuffer = nullptr;
    Surface* m_depthStencil = nullptr;       // the auto depth/stencil surface, if there is one
    IDirect3DSurface9* m_renderTarget = nullptr;
    IDirect3DSurface9* m_depthTarget = nullptr;
    bool m_inScene = false;
    unsigned long m_drawCalls = 0;
    unsigned long m_frames = 0;
    D3DCOLOR m_lastClearColor = 0;
    float m_vsScratch[kVertexConstants][4];   // the constants with a shader's def'd ones overlaid (relative addressing)
    unsigned m_clearColorsLogged = 0;
};

}  // namespace d3d9gles
