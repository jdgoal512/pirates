// d3d9gles' one export, Direct3DCreate9, and IDirect3D9 on the OpenGL ES device — the Android twin of
// macos/d3d9metal/d3d9_entry.cpp, with the same capability table (its header carries the DXVK attribution and
// the plan's changes: shader versions exactly 1.1, multisampling only on the back buffer, render targets and
// depth surfaces, no cube or volume textures).
// No INITGUID here, unlike the macOS one: d3d9gles is a static library linked into the game, and the game's
// src/platform/D3DXGuids.cpp defines the whole GUID closure of d3dx9.h — every D3D9 interface GUID this
// library references included — so defining them again would be a duplicate symbol at the link. The macOS
// d3d9metal is a dylib with its own symbol namespace, so it defines its own.
#include "direct3d.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <vector>

#include "device.h"
#include "formats.h"
#include "gl_backend.h"

namespace d3d9gles {

namespace {

// A mode of the primary display as SDL reports it (points; DXVK's SDL3 backend does the same and ignores pixel_density,
// so the game's mode list, and the Video Settings resolution slider position, come out the same on both renderers).
struct Mode {
    UINT width, height, refresh;
};

std::vector<Mode> DisplayModes() {
    std::vector<Mode> modes;
    auto add = [&modes](Mode mode) {
        for (const Mode& other : modes) {
            if (other.width == mode.width && other.height == mode.height && other.refresh == mode.refresh) {
                return;
            }
        }
        modes.push_back(mode);
    };
    SDL_DisplayID display = SDL_GetPrimaryDisplay();
    int count = 0;
    SDL_DisplayMode** list = SDL_GetFullscreenDisplayModes(display, &count);
    for (int i = 0; list != nullptr && i < count; i++) {
        add({(UINT)list[i]->w, (UINT)list[i]->h, (UINT)(list[i]->refresh_rate + 0.5f)});
    }
    SDL_free(list);
#ifdef __ANDROID__
    // Android: SDL enumerates the panel's own mode only, so the game's resolution slider would have exactly one
    // step and the back buffer could never be smaller than the panel. The present blit stretches the back buffer
    // to the window and ScaleMouseToBackBuffer maps input, so common sizes below the panel's are a real
    // fill-rate lever; the desktop's own size still sorts first (the game's BuildModeList).
    static const Mode kSmallerModes[] = {
        {1920, 1080, 60}, {1600, 900, 60}, {1366, 768, 60}, {1280, 720, 60}, {1024, 768, 60}, {800, 600, 60},
        // 640x480 and 480x360: the fill-rate bisect's low end (the GPU timer's first real numbers on the tablet
        // put the fight's draw phase at ~90 ms for 50k tris at 800x600 -- if that is fill, these modes show it).
        {640, 480, 60}, {480, 360, 60},
    };
    for (const Mode& mode : kSmallerModes) {
        add(mode);
    }
#endif
    return modes;
}

void CopyString(char* destination, size_t size, const char* text) {
    size_t length = std::min(strlen(text), size - 1);
    memcpy(destination, text, length);
    destination[length] = '\0';
}

bool IsDisplayFormat(D3DFORMAT format) {
    return format == D3DFMT_X8R8G8B8 || format == D3DFMT_A8R8G8B8;
}

bool IsBackBufferFormat(D3DFORMAT format) {
    return format == D3DFMT_X8R8G8B8 || format == D3DFMT_A8R8G8B8 || format == D3DFMT_R5G6B5 ||
           format == D3DFMT_UNKNOWN;
}

}  // namespace

bool DesktopMode(D3DDISPLAYMODE* mode) {
    const SDL_DisplayMode* desktop = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
    if (desktop == nullptr) {
        return false;
    }
    // In points, as DXVK reports it (getCurrentDisplayMode); Gamebryo and D3DX read only the format.
    mode->Width = (UINT)desktop->w;
    mode->Height = (UINT)desktop->h;
    mode->RefreshRate = (UINT)(desktop->refresh_rate + 0.5f);
    mode->Format = D3DFMT_X8R8G8B8;
    return true;
}

void FillCaps(UINT adapter, D3DDEVTYPE type, D3DCAPS9* caps) {
    memset(caps, 0, sizeof(*caps));
    caps->DeviceType = type;
    caps->AdapterOrdinal = adapter;
    caps->Caps = D3DCAPS_READ_SCANLINE;
    caps->Caps2 = D3DCAPS2_FULLSCREENGAMMA | D3DCAPS2_DYNAMICTEXTURES;
    caps->Caps3 = D3DCAPS3_ALPHA_FULLSCREEN_FLIP_OR_DISCARD | D3DCAPS3_COPY_TO_VIDMEM | D3DCAPS3_COPY_TO_SYSTEMMEM;
    caps->PresentationIntervals = D3DPRESENT_INTERVAL_DEFAULT | D3DPRESENT_INTERVAL_ONE | D3DPRESENT_INTERVAL_IMMEDIATE;
    caps->CursorCaps = D3DCURSORCAPS_COLOR;
    caps->DevCaps = D3DDEVCAPS_EXECUTESYSTEMMEMORY | D3DDEVCAPS_EXECUTEVIDEOMEMORY | D3DDEVCAPS_TLVERTEXSYSTEMMEMORY |
                    D3DDEVCAPS_TLVERTEXVIDEOMEMORY | D3DDEVCAPS_TEXTUREVIDEOMEMORY | D3DDEVCAPS_DRAWPRIMTLVERTEX |
                    D3DDEVCAPS_CANRENDERAFTERFLIP | D3DDEVCAPS_TEXTURENONLOCALVIDMEM | D3DDEVCAPS_DRAWPRIMITIVES2 |
                    D3DDEVCAPS_DRAWPRIMITIVES2EX | D3DDEVCAPS_HWTRANSFORMANDLIGHT | D3DDEVCAPS_CANBLTSYSTONONLOCAL |
                    D3DDEVCAPS_HWRASTERIZATION | D3DDEVCAPS_PUREDEVICE;
    caps->PrimitiveMiscCaps = D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW | D3DPMISCCAPS_CULLCCW |
                              D3DPMISCCAPS_COLORWRITEENABLE | D3DPMISCCAPS_CLIPPLANESCALEDPOINTS |
                              D3DPMISCCAPS_CLIPTLVERTS | D3DPMISCCAPS_TSSARGTEMP | D3DPMISCCAPS_BLENDOP |
                              D3DPMISCCAPS_PERSTAGECONSTANT | D3DPMISCCAPS_FOGANDSPECULARALPHA |
                              D3DPMISCCAPS_SEPARATEALPHABLEND | D3DPMISCCAPS_FOGVERTEXCLAMPED;
    caps->RasterCaps = D3DPRASTERCAPS_DITHER | D3DPRASTERCAPS_ZTEST | D3DPRASTERCAPS_FOGVERTEX |
                       D3DPRASTERCAPS_FOGTABLE | D3DPRASTERCAPS_MIPMAPLODBIAS | D3DPRASTERCAPS_FOGRANGE |
                       D3DPRASTERCAPS_ANISOTROPY | D3DPRASTERCAPS_WFOG | D3DPRASTERCAPS_ZFOG |
                       D3DPRASTERCAPS_COLORPERSPECTIVE | D3DPRASTERCAPS_SCISSORTEST |
                       D3DPRASTERCAPS_SLOPESCALEDEPTHBIAS | D3DPRASTERCAPS_DEPTHBIAS;
    caps->ZCmpCaps = D3DPCMPCAPS_NEVER | D3DPCMPCAPS_LESS | D3DPCMPCAPS_EQUAL | D3DPCMPCAPS_LESSEQUAL |
                     D3DPCMPCAPS_GREATER | D3DPCMPCAPS_NOTEQUAL | D3DPCMPCAPS_GREATEREQUAL | D3DPCMPCAPS_ALWAYS;
    caps->SrcBlendCaps = D3DPBLENDCAPS_ZERO | D3DPBLENDCAPS_ONE | D3DPBLENDCAPS_SRCCOLOR | D3DPBLENDCAPS_INVSRCCOLOR |
                         D3DPBLENDCAPS_SRCALPHA | D3DPBLENDCAPS_INVSRCALPHA | D3DPBLENDCAPS_DESTALPHA |
                         D3DPBLENDCAPS_INVDESTALPHA | D3DPBLENDCAPS_DESTCOLOR | D3DPBLENDCAPS_INVDESTCOLOR |
                         D3DPBLENDCAPS_SRCALPHASAT | D3DPBLENDCAPS_BOTHSRCALPHA | D3DPBLENDCAPS_BOTHINVSRCALPHA |
                         D3DPBLENDCAPS_BLENDFACTOR;
    caps->DestBlendCaps = caps->SrcBlendCaps;
    caps->AlphaCmpCaps = caps->ZCmpCaps;
    caps->ShadeCaps = D3DPSHADECAPS_COLORGOURAUDRGB | D3DPSHADECAPS_SPECULARGOURAUDRGB |
                      D3DPSHADECAPS_ALPHAGOURAUDBLEND | D3DPSHADECAPS_FOGGOURAUD;
    // No CUBEMAP, VOLUMEMAP or their mip flags: the library has neither.
    caps->TextureCaps = D3DPTEXTURECAPS_PERSPECTIVE | D3DPTEXTURECAPS_ALPHA | D3DPTEXTURECAPS_TEXREPEATNOTSCALEDBYSIZE |
                        D3DPTEXTURECAPS_PROJECTED | D3DPTEXTURECAPS_MIPMAP;
    caps->TextureFilterCaps = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR | D3DPTFILTERCAPS_MINFANISOTROPIC |
                              D3DPTFILTERCAPS_MIPFPOINT | D3DPTFILTERCAPS_MIPFLINEAR | D3DPTFILTERCAPS_MAGFPOINT |
                              D3DPTFILTERCAPS_MAGFLINEAR | D3DPTFILTERCAPS_MAGFANISOTROPIC;
    caps->TextureAddressCaps = D3DPTADDRESSCAPS_WRAP | D3DPTADDRESSCAPS_MIRROR | D3DPTADDRESSCAPS_CLAMP |
                               D3DPTADDRESSCAPS_BORDER | D3DPTADDRESSCAPS_INDEPENDENTUV |
                               D3DPTADDRESSCAPS_MIRRORONCE;
    caps->LineCaps = D3DLINECAPS_TEXTURE | D3DLINECAPS_ZTEST | D3DLINECAPS_BLEND | D3DLINECAPS_ALPHACMP |
                     D3DLINECAPS_FOG;
    caps->MaxTextureWidth = 16384;
    caps->MaxTextureHeight = 16384;
    caps->MaxVolumeExtent = 0;
    caps->MaxTextureRepeat = 8192;
    caps->MaxTextureAspectRatio = 8192;
    caps->MaxAnisotropy = 16;
    caps->MaxVertexW = 1e10f;
    caps->GuardBandLeft = -32768.0f;
    caps->GuardBandTop = -32768.0f;
    caps->GuardBandRight = 32768.0f;
    caps->GuardBandBottom = 32768.0f;
    caps->StencilCaps = D3DSTENCILCAPS_KEEP | D3DSTENCILCAPS_ZERO | D3DSTENCILCAPS_REPLACE | D3DSTENCILCAPS_INCRSAT |
                        D3DSTENCILCAPS_DECRSAT | D3DSTENCILCAPS_INVERT | D3DSTENCILCAPS_INCR | D3DSTENCILCAPS_DECR |
                        D3DSTENCILCAPS_TWOSIDED;
    caps->FVFCaps = (8 & D3DFVFCAPS_TEXCOORDCOUNTMASK) | D3DFVFCAPS_PSIZE;
    caps->TextureOpCaps = D3DTEXOPCAPS_DISABLE | D3DTEXOPCAPS_SELECTARG1 | D3DTEXOPCAPS_SELECTARG2 |
                          D3DTEXOPCAPS_MODULATE | D3DTEXOPCAPS_MODULATE2X | D3DTEXOPCAPS_MODULATE4X |
                          D3DTEXOPCAPS_ADD | D3DTEXOPCAPS_ADDSIGNED | D3DTEXOPCAPS_ADDSIGNED2X |
                          D3DTEXOPCAPS_SUBTRACT | D3DTEXOPCAPS_ADDSMOOTH | D3DTEXOPCAPS_BLENDDIFFUSEALPHA |
                          D3DTEXOPCAPS_BLENDTEXTUREALPHA | D3DTEXOPCAPS_BLENDFACTORALPHA |
                          D3DTEXOPCAPS_BLENDTEXTUREALPHAPM | D3DTEXOPCAPS_BLENDCURRENTALPHA |
                          D3DTEXOPCAPS_PREMODULATE | D3DTEXOPCAPS_MODULATEALPHA_ADDCOLOR |
                          D3DTEXOPCAPS_MODULATECOLOR_ADDALPHA | D3DTEXOPCAPS_MODULATEINVALPHA_ADDCOLOR |
                          D3DTEXOPCAPS_MODULATEINVCOLOR_ADDALPHA | D3DTEXOPCAPS_DOTPRODUCT3 |
                          D3DTEXOPCAPS_MULTIPLYADD | D3DTEXOPCAPS_LERP;
    // BUMPENVMAP / BUMPENVMAPLUMINANCE are not reported (DXVK reports them): the game's fixed-function stages never use
    // them (its bump mapping is the ps_1_x texbem), and the combiner is not implemented here.
    caps->MaxTextureBlendStages = 8;
    caps->MaxSimultaneousTextures = 8;
    caps->VertexProcessingCaps = D3DVTXPCAPS_TEXGEN | D3DVTXPCAPS_MATERIALSOURCE7 | D3DVTXPCAPS_DIRECTIONALLIGHTS |
                                 D3DVTXPCAPS_POSITIONALLIGHTS | D3DVTXPCAPS_LOCALVIEWER | D3DVTXPCAPS_TWEENING |
                                 D3DVTXPCAPS_TEXGEN_SPHEREMAP;
    caps->MaxActiveLights = 8;
    caps->MaxUserClipPlanes = 6;
    caps->MaxVertexBlendMatrices = 4;
    caps->MaxVertexBlendMatrixIndex = 0;
    caps->MaxPointSize = 256.0f;
    caps->MaxPrimitiveCount = 0x00555555;
    caps->MaxVertexIndex = 0x00ffffff;
    caps->MaxStreams = 16;
    caps->MaxStreamStride = 508;
    // Exactly 1.1: the game picks its shader variants from these (ShaderChoice, FLandscapeCells), and 2.0 would choose
    // ones that do not exist.
    caps->VertexShaderVersion = D3DVS_VERSION(1, 1);
    caps->PixelShaderVersion = D3DPS_VERSION(1, 1);
    caps->MaxVertexShaderConst = 256;
    caps->PixelShader1xMaxValue = 3.402823466e38f;
    caps->DevCaps2 = D3DDEVCAPS2_STREAMOFFSET | D3DDEVCAPS2_CAN_STRETCHRECT_FROM_TEXTURES |
                     D3DDEVCAPS2_VERTEXELEMENTSCANSHARESTREAMOFFSET;
    caps->MasterAdapterOrdinal = 0;
    caps->AdapterOrdinalInGroup = 0;
    caps->NumberOfAdaptersInGroup = 1;
    caps->DeclTypes = D3DDTCAPS_UBYTE4 | D3DDTCAPS_UBYTE4N | D3DDTCAPS_SHORT2N | D3DDTCAPS_SHORT4N |
                      D3DDTCAPS_USHORT2N | D3DDTCAPS_USHORT4N | D3DDTCAPS_UDEC3 | D3DDTCAPS_DEC3N |
                      D3DDTCAPS_FLOAT16_2 | D3DDTCAPS_FLOAT16_4;
    caps->NumSimultaneousRTs = 1;
    caps->StretchRectFilterCaps = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR |
                                  D3DPTFILTERCAPS_MAGFPOINT | D3DPTFILTERCAPS_MAGFLINEAR;
}

bool Direct3D::Matches(REFIID riid) const {
    return IsEqualGUID(riid, IID_IDirect3D9);
}

HRESULT Direct3D::RegisterSoftwareDevice(void*) {
    return D3DERR_INVALIDCALL;
}

UINT Direct3D::GetAdapterCount() {
    return 1;
}

HRESULT Direct3D::GetAdapterIdentifier(UINT adapter, DWORD, D3DADAPTER_IDENTIFIER9* identifier) {
    if (adapter != 0 || identifier == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    memset(identifier, 0, sizeof(*identifier));
    CopyString(identifier->Driver, sizeof(identifier->Driver), "d3d9gles");
    CopyString(identifier->Description, sizeof(identifier->Description), gl::DeviceName());
    CopyString(identifier->DeviceName, sizeof(identifier->DeviceName), "\\\\.\\DISPLAY1");
    identifier->VendorId = 0x106b;  // Apple's PCI vendor id
    identifier->DeviceId = 0;
    identifier->SubSysId = 0;
    identifier->Revision = 0;
    identifier->DriverVersion.QuadPart = 0x0001000000000000ll;
    identifier->WHQLLevel = 1;
    return D3D_OK;
}

UINT Direct3D::GetAdapterModeCount(UINT adapter, D3DFORMAT format) {
    return adapter == 0 && IsDisplayFormat(format) ? (UINT)DisplayModes().size() : 0;
}

HRESULT Direct3D::EnumAdapterModes(UINT adapter, D3DFORMAT format, UINT index, D3DDISPLAYMODE* mode) {
    if (adapter != 0 || mode == nullptr || !IsDisplayFormat(format)) {
        return D3DERR_INVALIDCALL;
    }
    std::vector<Mode> modes = DisplayModes();
    if (index >= modes.size()) {
        return D3DERR_INVALIDCALL;
    }
    mode->Width = modes[index].width;
    mode->Height = modes[index].height;
    mode->RefreshRate = modes[index].refresh;
    mode->Format = format;
    return D3D_OK;
}

HRESULT Direct3D::GetAdapterDisplayMode(UINT adapter, D3DDISPLAYMODE* mode) {
    if (adapter != 0 || mode == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    return DesktopMode(mode) ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT Direct3D::CheckDeviceType(UINT adapter, D3DDEVTYPE type, D3DFORMAT displayFormat, D3DFORMAT backBufferFormat,
                                  BOOL) {
    if (adapter != 0 || type != D3DDEVTYPE_HAL) {
        return D3DERR_INVALIDCALL;
    }
    return IsDisplayFormat(displayFormat) && IsBackBufferFormat(backBufferFormat) ? D3D_OK : D3DERR_NOTAVAILABLE;
}

HRESULT Direct3D::CheckDeviceFormat(UINT adapter, D3DDEVTYPE type, D3DFORMAT, DWORD usage, D3DRESOURCETYPE resourceType,
                                    D3DFORMAT checkFormat) {
    if (adapter != 0 || type != D3DDEVTYPE_HAL) {
        return D3DERR_INVALIDCALL;
    }
    return CheckFormat(usage, resourceType, checkFormat);
}

HRESULT Direct3D::CheckDeviceMultiSampleType(UINT adapter, D3DDEVTYPE, D3DFORMAT surfaceFormat, BOOL, D3DMULTISAMPLE_TYPE multiSample,
                                             DWORD* qualityLevels) {
    if (adapter != 0) {
        return D3DERR_INVALIDCALL;
    }
    if (multiSample != D3DMULTISAMPLE_NONE) {
        // 2, 4 and 8 samples for the back buffer's and render targets' formats and the depth formats, when the GPU has
        // them; one quality level (MultiSampleQuality is ignored).
        const FormatInfo* info = FindFormat(surfaceFormat);
        unsigned samples = SampleCountOf(multiSample);
        if (samples == 0 || info == nullptr || (!info->renderTarget && !info->depthStencil) ||
            !gl::SupportsSampleCount(samples)) {
            return D3DERR_NOTAVAILABLE;
        }
    }
    if (qualityLevels != nullptr) {
        *qualityLevels = 1;
    }
    return D3D_OK;
}

HRESULT Direct3D::CheckDepthStencilMatch(UINT adapter, D3DDEVTYPE, D3DFORMAT, D3DFORMAT renderTargetFormat,
                                         D3DFORMAT depthStencilFormat) {
    if (adapter != 0) {
        return D3DERR_INVALIDCALL;
    }
    const FormatInfo* target = FindFormat(renderTargetFormat);
    const FormatInfo* depth = FindFormat(depthStencilFormat);
    bool match = target != nullptr && target->renderTarget && depth != nullptr && depth->depthStencil;
    TraceEvent("CheckDepthStencilMatch render target format %d depth format %d: %s", (int)renderTargetFormat,
               (int)depthStencilFormat, match ? "ok" : "NOT AVAILABLE");
    return match ? D3D_OK : D3DERR_NOTAVAILABLE;
}

HRESULT Direct3D::CheckDeviceFormatConversion(UINT adapter, D3DDEVTYPE, D3DFORMAT, D3DFORMAT) {
    return adapter == 0 ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT Direct3D::GetDeviceCaps(UINT adapter, D3DDEVTYPE type, D3DCAPS9* caps) {
    if (adapter != 0 || caps == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    if (type != D3DDEVTYPE_HAL) {
        return D3DERR_NOTAVAILABLE;
    }
    FillCaps(adapter, type, caps);
    return D3D_OK;
}

HMONITOR Direct3D::GetAdapterMonitor(UINT adapter) {
    // The game's monitors (SdlHost) are SDL display ids; nothing else looks inside the handle.
    return adapter == 0 ? (HMONITOR)(uintptr_t)SDL_GetPrimaryDisplay() : nullptr;
}

HRESULT Direct3D::CreateDevice(UINT adapter, D3DDEVTYPE type, HWND focusWindow, DWORD behaviorFlags,
                               D3DPRESENT_PARAMETERS* parameters, IDirect3DDevice9** device) {
    if (adapter != 0 || type != D3DDEVTYPE_HAL || parameters == nullptr || device == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    D3D9Device* created = new D3D9Device(this, adapter, focusWindow, behaviorFlags);
    HRESULT result = created->Init(parameters);
    if (FAILED(result)) {
        created->Release();
        *device = nullptr;
        return result;
    }
    *device = created;
    return D3D_OK;
}

}  // namespace d3d9gles

extern "C" __attribute__((visibility("default"))) IDirect3D9* Direct3DCreate9(UINT sdkVersion) {
    if (sdkVersion != D3D_SDK_VERSION) {
        d3d9gles::Log("Direct3DCreate9(%u): the SDK version is %u", sdkVersion, (unsigned)D3D_SDK_VERSION);
    }
    return new d3d9gles::Direct3D();
}
