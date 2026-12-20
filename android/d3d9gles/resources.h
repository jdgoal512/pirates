// The Direct3D 9 resource objects: refcounted, with their contents in CPU memory so that Lock and Unlock work and the
// engine proceeds; resources.mm uploads them to Metal (docs/features/macos_port.md, Metal backend).
#pragma once

#include <string>
#include <vector>

#include "common.h"
#include "formats.h"
#include "gl_backend.h"
#include "state.h"
#include "vertex_layout.h"

namespace d3d9gles {

class D3D9Device;

// What resources know of their device without keeping it alive: a resource may be released after the device is.
// A reference count of its own; the device clears device and metal when it goes.
struct DeviceLink {
    std::atomic<int> refs{1};
    D3D9Device* device = nullptr;
    gl::Device* gles = nullptr;
};

void LinkAddRef(DeviceLink* link);
void LinkRelease(DeviceLink* link);

class ResourceBase {
public:
    explicit ResourceBase(DeviceLink* link);
    ~ResourceBase();
    HRESULT GetDeviceOf(IDirect3DDevice9** device) const;
    DeviceLink* Link() const { return m_link; }

protected:
    DeviceLink* m_link;
    DWORD m_priority = 0;
};

// IDirect3DResource9's methods, for every resource interface below.
#define D3D9METAL_RESOURCE_METHODS(Type)                                                                         \
    STDMETHOD(GetDevice)(IDirect3DDevice9** device) override { return GetDeviceOf(device); }                     \
    STDMETHOD(SetPrivateData)(REFGUID, const void*, DWORD, DWORD) override { return D3D_OK; }                    \
    STDMETHOD(GetPrivateData)(REFGUID, void*, DWORD*) override { return D3DERR_NOTFOUND; }                       \
    STDMETHOD(FreePrivateData)(REFGUID) override { return D3D_OK; }                                              \
    STDMETHOD_(DWORD, SetPriority)(DWORD priority) override {                                                    \
        DWORD old = m_priority;                                                                                  \
        m_priority = priority;                                                                                   \
        return old;                                                                                              \
    }                                                                                                            \
    STDMETHOD_(DWORD, GetPriority)() override { return m_priority; }                                             \
    STDMETHOD_(void, PreLoad)() override {}                                                                      \
    STDMETHOD_(D3DRESOURCETYPE, GetType)() override { return Type; }

// One level's CPU copy of a texture or surface (the lock target), with the bookkeeping to upload it.
struct LevelStore {
    D3DSURFACE_DESC desc = {};
    uint8_t* shadow = nullptr;   // null when none is kept (or after a MANAGED upload freed it)
    bool dirty = false;
    bool locked = false;
    DWORD lockFlags = 0;
};

class Texture;

class Surface final : public Refcounted<IDirect3DSurface9>, public ResourceBase {
public:
    enum class Kind { BackBuffer, RenderTarget, DepthStencil, Offscreen, Level };
    // A surface that owns its storage: lockable render targets read back from the GPU on lock; an offscreen plain
    // surface keeps a CPU copy (and a GPU texture once something on the GPU needs it).
    Surface(DeviceLink* link, const D3DSURFACE_DESC& desc, Kind kind, bool lockable);
    // A level of a texture: storage is the texture's, and it keeps the texture alive.
    Surface(DeviceLink* link, Texture* container, UINT level, const D3DSURFACE_DESC& desc);
    ~Surface() override;

    Kind GetKind() const { return m_kind; }
    const D3DSURFACE_DESC& Desc() const { return m_desc; }
    // The GPU texture to render into or sample from (the device's back buffer for the back buffer); for an offscreen
    // surface it is made, and the CPU copy uploaded to it, on demand.
    gl::Texture* Gpu();
    // The mip level of Gpu() this surface is.
    UINT Level() const { return m_level; }
    // Copies the CPU rows [x,y,w,h] of `source` into this surface's CPU copy and GPU texture (UpdateSurface).
    void UpdateRect(const RECT& rect, const uint8_t* source, UINT sourcePitch);
    // The CPU copy and its pitch, or null (a render target, a freed MANAGED copy).
    const uint8_t* ShadowBits(UINT* pitch);

    D3D9METAL_RESOURCE_METHODS(D3DRTYPE_SURFACE)
    STDMETHOD(GetContainer)(REFIID riid, void** container) override;
    STDMETHOD(GetDesc)(D3DSURFACE_DESC* desc) override;
    STDMETHOD(LockRect)(D3DLOCKED_RECT* locked, const RECT* rect, DWORD flags) override;
    STDMETHOD(UnlockRect)() override;
    STDMETHOD(GetDC)(HDC* dc) override;
    STDMETHOD(ReleaseDC)(HDC dc) override;

protected:
    bool Matches(REFIID riid) const override;

private:
    Kind m_kind;
    D3DSURFACE_DESC m_desc;
    bool m_lockable = false;
    LevelStore m_store;              // Offscreen
    gl::Texture* m_gpu = nullptr;   // RenderTarget, DepthStencil, Offscreen (DEFAULT pool)
    std::vector<uint8_t> m_readback; // BackBuffer, RenderTarget: the copy a Lock returns
    Texture* m_container = nullptr;
    UINT m_level = 0;
    bool m_gpuTried = false;
    bool m_gpuDeferred = false;  // a target/depth surface made off the render thread: Gpu() makes it there
};

class Texture final : public Refcounted<IDirect3DTexture9>, public ResourceBase {
public:
    Texture(DeviceLink* link, UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool);
    ~Texture() override;
    bool Created() const { return m_created; }
    UINT LevelCount() const { return (UINT)m_levels.size(); }
    D3DFORMAT Format() const { return m_format; }
    // The GPU texture (null for SYSTEMMEM), with any changed levels uploaded first.
    gl::Texture* Gpu();
    gl::Texture* GpuNoUpload() const { return m_gpu; }
    // The CPU copy of a level, if one is kept (UpdateTexture's source).
    const uint8_t* ShadowBits(UINT level, UINT* pitch);
    // UpdateSurface / UpdateTexture into a level: the rows go to the CPU copy (if kept) and to the GPU.
    void UpdateLevelRect(UINT level, const RECT& rect, const uint8_t* source, UINT sourcePitch);
    DWORD Usage() const { return m_usage; }
    D3DPOOL Pool() const { return m_pool; }

    D3D9METAL_RESOURCE_METHODS(D3DRTYPE_TEXTURE)
    STDMETHOD_(DWORD, SetLOD)(DWORD lod) override {
        DWORD old = m_lod;
        m_lod = lod;
        return old;
    }
    STDMETHOD_(DWORD, GetLOD)() override { return m_lod; }
    STDMETHOD_(DWORD, GetLevelCount)() override { return (DWORD)m_levels.size(); }
    STDMETHOD(SetAutoGenFilterType)(D3DTEXTUREFILTERTYPE) override { return D3D_OK; }
    STDMETHOD_(D3DTEXTUREFILTERTYPE, GetAutoGenFilterType)() override { return D3DTEXF_LINEAR; }
    STDMETHOD_(void, GenerateMipSubLevels)() override {}
    STDMETHOD(GetLevelDesc)(UINT level, D3DSURFACE_DESC* desc) override;
    STDMETHOD(GetSurfaceLevel)(UINT level, IDirect3DSurface9** surface) override;
    STDMETHOD(LockRect)(UINT level, D3DLOCKED_RECT* locked, const RECT* rect, DWORD flags) override;
    STDMETHOD(UnlockRect)(UINT level) override;
    STDMETHOD(AddDirtyRect)(const RECT*) override;

protected:
    bool Matches(REFIID riid) const override;

private:
    bool m_anyDirty = false;         // some level may have a shadow to upload (Gpu() skips its loop when not)
    std::vector<LevelStore> m_levels;
    const FormatInfo* m_info = nullptr;
    D3DFORMAT m_format = D3DFMT_UNKNOWN;
    DWORD m_usage = 0;
    D3DPOOL m_pool = D3DPOOL_DEFAULT;
    DWORD m_lod = 0;
    bool m_created = false;
    bool m_keepShadow = false;   // the CPU copy is the texture's contents for Lock (and stays after upload)
    bool m_freeable = false;     // MANAGED, directly copied: the copy is freed after upload and read back on a lock (until a lock needs one again)
    // Made on a thread without the GL context (the game streams textures in on loader threads): the GPU texture is
    // made by EnsureGpu at the first Gpu()/update from the render thread -- Direct3D's MANAGED contract, the CPU
    // copy is the contents until the GPU needs them.
    bool m_gpuDeferred = false;
    // Makes the deferred GPU texture and marks the kept levels dirty for upload. False: nothing to make (or made).
    bool EnsureGpu();
    gl::Texture* m_gpu = nullptr;
    std::vector<uint8_t> m_readback;
};

class VertexBuffer final : public Refcounted<IDirect3DVertexBuffer9>, public ResourceBase {
public:
    VertexBuffer(DeviceLink* link, UINT length, DWORD usage, DWORD fvf, D3DPOOL pool);
    ~VertexBuffer() override;
    gl::Buffer* Gpu() const { return m_gpu; }
    UINT Length() const { return m_desc.Size; }

    D3D9METAL_RESOURCE_METHODS(D3DRTYPE_VERTEXBUFFER)
    STDMETHOD(Lock)(UINT offset, UINT size, void** data, DWORD flags) override;
    STDMETHOD(Unlock)() override { return D3D_OK; }
    STDMETHOD(GetDesc)(D3DVERTEXBUFFER_DESC* desc) override {
        *desc = m_desc;
        return D3D_OK;
    }

protected:
    bool Matches(REFIID riid) const override;

private:
    D3DVERTEXBUFFER_DESC m_desc;
    gl::Buffer* m_gpu = nullptr;
};

class IndexBuffer final : public Refcounted<IDirect3DIndexBuffer9>, public ResourceBase {
public:
    IndexBuffer(DeviceLink* link, UINT length, DWORD usage, D3DFORMAT format, D3DPOOL pool);
    ~IndexBuffer() override;
    gl::Buffer* Gpu() const { return m_gpu; }
    bool Is32() const { return m_desc.Format == D3DFMT_INDEX32; }
    UINT Length() const { return m_desc.Size; }

    D3D9METAL_RESOURCE_METHODS(D3DRTYPE_INDEXBUFFER)
    STDMETHOD(Lock)(UINT offset, UINT size, void** data, DWORD flags) override;
    STDMETHOD(Unlock)() override { return D3D_OK; }
    STDMETHOD(GetDesc)(D3DINDEXBUFFER_DESC* desc) override {
        *desc = m_desc;
        return D3D_OK;
    }

protected:
    bool Matches(REFIID riid) const override;

private:
    D3DINDEXBUFFER_DESC m_desc;
    gl::Buffer* m_gpu = nullptr;
};

class VertexDeclaration final : public Refcounted<IDirect3DVertexDeclaration9> {
public:
    VertexDeclaration(DeviceLink* link, const D3DVERTEXELEMENT9* elements, UINT count);
    ~VertexDeclaration() override;
    const std::vector<D3DVERTEXELEMENT9>& Elements() const { return m_elements; }
    const gl::VertexLayout& Layout() const { return m_layout; }
    const VertexFlags& Flags() const { return m_flags; }

    STDMETHOD(GetDevice)(IDirect3DDevice9** device) override;
    STDMETHOD(GetDeclaration)(D3DVERTEXELEMENT9* elements, UINT* count) override;

protected:
    bool Matches(REFIID riid) const override;

private:
    DeviceLink* m_link;
    std::vector<D3DVERTEXELEMENT9> m_elements;  // with the D3DDECL_END element
    gl::VertexLayout m_layout;
    VertexFlags m_flags;
};

// The token stream of a vs_1_1 or ps_1_1 shader (translated at first use in M3).
class VertexShader final : public Refcounted<IDirect3DVertexShader9> {
public:
    VertexShader(DeviceLink* link, const DWORD* tokens);
    ~VertexShader() override;
    const std::vector<DWORD>& Tokens() const { return m_tokens; }
    // Translates and compiles the byte code on the device's Metal side (false: the reason is in Error()).
    bool Compile();
    gl::Shader* Gpu() const { return m_shader; }
    const Sm1Result& Info() const { return m_result; }
    const std::string& Error() const { return m_error; }

    STDMETHOD(GetDevice)(IDirect3DDevice9** device) override;
    STDMETHOD(GetFunction)(void* data, UINT* size) override;

protected:
    bool Matches(REFIID riid) const override;

private:
    DeviceLink* m_link;
    std::vector<DWORD> m_tokens;
    Sm1Result m_result;
    gl::Shader* m_shader = nullptr;
    std::string m_error;
};

class PixelShader final : public Refcounted<IDirect3DPixelShader9> {
public:
    PixelShader(DeviceLink* link, const DWORD* tokens);
    ~PixelShader() override;
    const std::vector<DWORD>& Tokens() const { return m_tokens; }
    // Translates and compiles the byte code on the device's Metal side (false: the reason is in Error()).
    bool Compile();
    gl::Shader* Gpu() const { return m_shader; }
    const Sm1Result& Info() const { return m_result; }
    const std::string& Error() const { return m_error; }
    // Hash of the byte code (what the trace and PIRATES_D3D9GLES_SKIP_PS call the shader).
    uint64_t Hash() const { return m_hash; }

    STDMETHOD(GetDevice)(IDirect3DDevice9** device) override;
    STDMETHOD(GetFunction)(void* data, UINT* size) override;

protected:
    bool Matches(REFIID riid) const override;

private:
    DeviceLink* m_link;
    std::vector<DWORD> m_tokens;
    uint64_t m_hash = 0;
    Sm1Result m_result;
    gl::Shader* m_shader = nullptr;
    std::string m_error;
};

class StateBlock final : public Refcounted<IDirect3DStateBlock9> {
public:
    StateBlock(DeviceLink* link, bool lights);
    ~StateBlock() override;

    STDMETHOD(GetDevice)(IDirect3DDevice9** device) override;
    STDMETHOD(Capture)() override;
    STDMETHOD(Apply)() override;

protected:
    bool Matches(REFIID riid) const override;

private:
    DeviceLink* m_link;
    DeviceState m_state;
    bool m_captured = false;
    // Lights, as DXVK: only VERTEXSTATE and ALL blocks hold them; the indices whose enable state is recorded are the
    // ones below the device's light count at creation, and stay so on a later Capture.
    bool m_lights;
    size_t m_lightCeiling = 0;
};

// Number of levels of a full chain for the size.
UINT FullChainLevels(UINT width, UINT height);

}  // namespace d3d9gles
