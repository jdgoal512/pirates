// IDirect3D9: the one adapter (the Metal device), its display modes (from SDL) and what it can do.
#pragma once

#include "common.h"

namespace d3d9gles {

class Direct3D final : public Refcounted<IDirect3D9> {
public:
    STDMETHOD(RegisterSoftwareDevice)(void*) override;
    STDMETHOD_(UINT, GetAdapterCount)() override;
    STDMETHOD(GetAdapterIdentifier)(UINT adapter, DWORD flags, D3DADAPTER_IDENTIFIER9* identifier) override;
    STDMETHOD_(UINT, GetAdapterModeCount)(UINT adapter, D3DFORMAT format) override;
    STDMETHOD(EnumAdapterModes)(UINT adapter, D3DFORMAT format, UINT mode, D3DDISPLAYMODE* displayMode) override;
    STDMETHOD(GetAdapterDisplayMode)(UINT adapter, D3DDISPLAYMODE* mode) override;
    STDMETHOD(CheckDeviceType)(UINT adapter, D3DDEVTYPE type, D3DFORMAT displayFormat, D3DFORMAT backBufferFormat,
                               BOOL windowed) override;
    STDMETHOD(CheckDeviceFormat)(UINT adapter, D3DDEVTYPE type, D3DFORMAT adapterFormat, DWORD usage,
                                 D3DRESOURCETYPE resourceType, D3DFORMAT checkFormat) override;
    STDMETHOD(CheckDeviceMultiSampleType)(UINT adapter, D3DDEVTYPE type, D3DFORMAT format, BOOL windowed,
                                          D3DMULTISAMPLE_TYPE multiSample, DWORD* qualityLevels) override;
    STDMETHOD(CheckDepthStencilMatch)(UINT adapter, D3DDEVTYPE type, D3DFORMAT adapterFormat,
                                      D3DFORMAT renderTargetFormat, D3DFORMAT depthStencilFormat) override;
    STDMETHOD(CheckDeviceFormatConversion)(UINT adapter, D3DDEVTYPE type, D3DFORMAT source,
                                           D3DFORMAT target) override;
    STDMETHOD(GetDeviceCaps)(UINT adapter, D3DDEVTYPE type, D3DCAPS9* caps) override;
    STDMETHOD_(HMONITOR, GetAdapterMonitor)(UINT adapter) override;
    STDMETHOD(CreateDevice)(UINT adapter, D3DDEVTYPE type, HWND focusWindow, DWORD behaviorFlags,
                            D3DPRESENT_PARAMETERS* parameters, IDirect3DDevice9** device) override;

protected:
    bool Matches(REFIID riid) const override;
};

// The capability table (also IDirect3DDevice9::GetDeviceCaps'), and the desktop's mode in pixels.
void FillCaps(UINT adapter, D3DDEVTYPE type, D3DCAPS9* caps);
bool DesktopMode(D3DDISPLAYMODE* mode);

}  // namespace d3d9gles
