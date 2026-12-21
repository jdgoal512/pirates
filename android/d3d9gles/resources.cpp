#include "resources.h"

#include <cstdlib>

#include "device.h"
#include "pso_cache.h"

namespace d3d9gles {

void LinkAddRef(DeviceLink* link) {
    link->refs++;
}

void LinkRelease(DeviceLink* link) {
    if (--link->refs == 0) {
        delete link;
    }
}

UINT FullChainLevels(UINT width, UINT height) {
    UINT levels = 1;
    while (width > 1 || height > 1) {
        width = width > 1 ? width / 2 : 1;
        height = height > 1 ? height / 2 : 1;
        levels++;
    }
    return levels;
}

ResourceBase::ResourceBase(DeviceLink* link) : m_link(link) {
    LinkAddRef(m_link);
}

ResourceBase::~ResourceBase() {
    LinkRelease(m_link);
}

HRESULT ResourceBase::GetDeviceOf(IDirect3DDevice9** device) const {
    if (device == nullptr || m_link->device == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    m_link->device->AddRef();
    *device = m_link->device;
    return D3D_OK;
}

static HRESULT DeviceOf(DeviceLink* link, IDirect3DDevice9** device) {
    if (device == nullptr || link->device == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    link->device->AddRef();
    *device = link->device;
    return D3D_OK;
}

// Shared by Surface and Texture: a level's CPU copy and what moves it to the GPU.

namespace {

// Gives the level a CPU copy (zeroed, or read back from the GPU for a MANAGED texture that freed it).
uint8_t* EnsureShadow(DeviceLink* link, gl::Texture* gpu, const FormatInfo& info, LevelStore& level, unsigned index,
                      bool readBack) {
    if (level.shadow == nullptr) {
        UINT pitch = SurfacePitch(info, level.desc.Width);
        size_t bytes = SurfaceBytes(info, level.desc.Width, level.desc.Height);
        level.shadow = (uint8_t*)calloc(1, bytes);
        if (readBack && gpu != nullptr && link->gles != nullptr) {
            gl::TextureReadback(link->gles, gpu, index, level.shadow, pitch);
        }
    }
    return level.shadow;
}

void UploadLevel(DeviceLink* link, gl::Texture* gpu, const FormatInfo& info, LevelStore& level, unsigned index,
                 bool freeAfter) {
    if (!level.dirty || level.shadow == nullptr || gpu == nullptr || link->gles == nullptr || level.locked) {
        return;
    }
    gl::TextureUpload(link->gles, gpu, index, 0, 0, level.desc.Width, level.desc.Height, level.shadow,
                       SurfacePitch(info, level.desc.Width), info.conv);
    level.dirty = false;
    if (freeAfter) {
        free(level.shadow);
        level.shadow = nullptr;
    }
}

gl::Texture* MakeGpu(DeviceLink* link, const FormatInfo& info, UINT width, UINT height, UINT levels, bool target,
                      unsigned samples = 1) {
    if (link->gles == nullptr || info.gpu == gl::PixFmt::None) {
        return nullptr;
    }
    gl::TextureDesc desc = {info.gpu, info.swizzle, width, height, levels, target, samples};
    return gl::TextureCreate(link->gles, desc);
}

void DestroyGpu(DeviceLink* link, gl::Texture*& gpu) {
    if (gpu != nullptr && link->gles != nullptr) {
        gl::TextureDestroy(link->gles, gpu);
    }
    gpu = nullptr;
}

// Rows [rect] of a level from `source` into a level's CPU copy.
void CopyRect(const FormatInfo& info, LevelStore& level, const RECT& rect, const uint8_t* source, UINT sourcePitch,
              uint8_t* shadow) {
    UINT pitch = SurfacePitch(info, level.desc.Width);
    UINT block = info.blockSize;
    UINT rows = (rect.bottom - rect.top + block - 1) / block;
    UINT bytes = (rect.right - rect.left + block - 1) / block * info.blockBytes;
    uint8_t* to = shadow + (size_t)(rect.top / block) * pitch + (size_t)(rect.left / block) * info.blockBytes;
    for (UINT row = 0; row < rows; row++) {
        memcpy(to + (size_t)row * pitch, source + (size_t)row * sourcePitch, bytes);
    }
}

}  // namespace

// Surface

Surface::Surface(DeviceLink* link, const D3DSURFACE_DESC& desc, Kind kind, bool lockable)
    : ResourceBase(link), m_kind(kind), m_desc(desc), m_lockable(lockable) {
    const FormatInfo* info = FindFormat(desc.Format);
    m_store.desc = desc;
    if (info == nullptr) {
        return;
    }
    if (kind == Kind::RenderTarget || kind == Kind::DepthStencil) {
        if (gl::OnGlThread()) {
            m_gpu = MakeGpu(link, *info, desc.Width, desc.Height, 1, true, SampleCountOf(desc.MultiSampleType));
        } else {
            m_gpuDeferred = true;  // (Gpu() makes it on the render thread)
        }
    } else if (kind == Kind::Offscreen) {
        // The CPU copy is the contents; DEFAULT-pool ones get a GPU texture when something on the GPU reads them.
        m_store.shadow = (uint8_t*)calloc(1, SurfaceBytes(*info, desc.Width, desc.Height));
    }
}

Surface::Surface(DeviceLink* link, Texture* container, UINT level, const D3DSURFACE_DESC& desc)
    : ResourceBase(link), m_kind(Kind::Level), m_desc(desc), m_container(container), m_level(level) {
    m_container->AddRef();
}

Surface::~Surface() {
    free(m_store.shadow);
    DestroyGpu(m_link, m_gpu);
    if (m_container != nullptr) {
        m_container->Release();
    }
}

bool Surface::Matches(REFIID riid) const {
    return IsEqualGUID(riid, IID_IDirect3DSurface9) || IsEqualGUID(riid, IID_IDirect3DResource9);
}

gl::Texture* Surface::Gpu() {
    switch (m_kind) {
        case Kind::BackBuffer: return m_link->gles != nullptr ? gl::BackBuffer(m_link->gles) : nullptr;
        case Kind::Level: return m_container->Gpu();
        case Kind::Offscreen: {
            const FormatInfo* info = FindFormat(m_desc.Format);
            if (m_desc.Pool != D3DPOOL_DEFAULT || info == nullptr) {
                return nullptr;
            }
            if (m_gpu == nullptr && !m_gpuTried) {
                m_gpuTried = true;
                m_gpu = MakeGpu(m_link, *info, m_desc.Width, m_desc.Height, 1, false);
                m_store.dirty = true;
            }
            UploadLevel(m_link, m_gpu, *info, m_store, 0, false);
            return m_gpu;
        }
        case Kind::RenderTarget:
        case Kind::DepthStencil: {
            if (m_gpuDeferred) {
                m_gpuDeferred = false;
                const FormatInfo* info = FindFormat(m_desc.Format);
                if (info != nullptr) {
                    m_gpu = MakeGpu(m_link, *info, m_desc.Width, m_desc.Height, 1, true,
                                    SampleCountOf(m_desc.MultiSampleType));
                }
            }
            return m_gpu;
        }
        default: return m_gpu;
    }
}

const uint8_t* Surface::ShadowBits(UINT* pitch) {
    const FormatInfo* info = FindFormat(m_desc.Format);
    if (info == nullptr) {
        return nullptr;
    }
    *pitch = SurfacePitch(*info, m_desc.Width);
    if (m_kind == Kind::Level) {
        return m_container->ShadowBits(m_level, pitch);
    }
    return m_store.shadow;
}

void Surface::UpdateRect(const RECT& rect, const uint8_t* source, UINT sourcePitch) {
    const FormatInfo* info = FindFormat(m_desc.Format);
    if (info == nullptr) {
        return;
    }
    if (m_kind == Kind::Level) {
        m_container->UpdateLevelRect(m_level, rect, source, sourcePitch);
        return;
    }
    if (m_store.shadow != nullptr) {
        CopyRect(*info, m_store, rect, source, sourcePitch, m_store.shadow);
        m_store.dirty = true;
    } else if (gl::Texture* gpu = Gpu()) {
        gl::TextureUpload(m_link->gles, gpu, 0, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
                           source, sourcePitch, info->conv);
    }
}

HRESULT Surface::GetContainer(REFIID riid, void** container) {
    if (container == nullptr || m_container == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    return m_container->QueryInterface(riid, container);
}

HRESULT Surface::GetDesc(D3DSURFACE_DESC* desc) {
    if (desc == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    *desc = m_desc;
    return D3D_OK;
}

HRESULT Surface::LockRect(D3DLOCKED_RECT* locked, const RECT* rect, DWORD flags) {
    const FormatInfo* format = FindFormat(m_desc.Format);
    if (locked == nullptr || format == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    if (m_kind == Kind::Level) {
        return m_container->LockRect(m_level, locked, rect, flags);
    }
    UINT pitch = SurfacePitch(*format, m_desc.Width);
    uint8_t* base = nullptr;
    if (m_kind == Kind::Offscreen) {
        base = m_store.shadow;
        m_store.lockFlags = flags;
        m_store.locked = true;
    } else if ((m_kind == Kind::BackBuffer || (m_kind == Kind::RenderTarget && m_lockable)) && m_link->gles != nullptr) {
        // A copy of the GPU's contents (a render target the caller writes into is not supported).
        m_readback.resize((size_t)SurfaceBytes(*format, m_desc.Width, m_desc.Height));
        gl::Texture* gpu = Gpu();
        if (gpu == nullptr || !gl::TextureReadback(m_link->gles, gpu, 0, m_readback.data(), pitch)) {
            return D3DERR_INVALIDCALL;
        }
        base = m_readback.data();
    }
    if (base == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    locked->Pitch = (INT)pitch;
    locked->pBits = base;
    if (rect != nullptr) {
        UINT block = format->blockSize;
        locked->pBits = base + (size_t)(rect->top / block) * pitch + (size_t)(rect->left / block) * format->blockBytes;
    }
    return D3D_OK;
}

HRESULT Surface::UnlockRect() {
    if (m_kind == Kind::Level) {
        return m_container->UnlockRect(m_level);
    }
    if (m_kind == Kind::Offscreen) {
        m_store.locked = false;
        if (!(m_store.lockFlags & D3DLOCK_READONLY)) {
            m_store.dirty = true;
        }
    }
    return D3D_OK;
}

HRESULT Surface::GetDC(HDC*) {
    return D3DERR_INVALIDCALL;
}

HRESULT Surface::ReleaseDC(HDC) {
    return D3DERR_INVALIDCALL;
}

// Texture

Texture::Texture(DeviceLink* link, UINT width, UINT height, UINT levels, DWORD usage, D3DFORMAT format, D3DPOOL pool)
    : ResourceBase(link), m_format(format), m_usage(usage), m_pool(pool) {
    const FormatInfo* info = FindFormat(format);
    if (info == nullptr || !info->texture || width == 0 || height == 0) {
        return;
    }
    m_info = info;
    UINT full = FullChainLevels(width, height);
    if (levels == 0 || levels > full) {
        levels = full;
    }
    bool target = (usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL)) != 0;
    bool dynamic = (usage & D3DUSAGE_DYNAMIC) != 0;
    // CPU copies: everything lockable (a DEFAULT-pool texture only if it is DYNAMIC).
    m_keepShadow = !target && (pool != D3DPOOL_DEFAULT || dynamic);
    // The BC formats decode to RGBA8 on upload and are never readable back (gl::TextureReadback refuses them), so
    // their CPU copy must never be freed after upload: a later lock could not read it back.
    bool compressed = info->gpu == gl::PixFmt::Bc1 || info->gpu == gl::PixFmt::Bc2 || info->gpu == gl::PixFmt::Bc3;
    m_freeable = m_keepShadow && pool == D3DPOOL_MANAGED && !dynamic && info->conv == gl::Conv::None && !compressed;
    UINT w = width, h = height;
    for (UINT i = 0; i < levels; i++) {
        LevelStore level;
        level.desc.Format = format;
        level.desc.Type = D3DRTYPE_SURFACE;
        level.desc.Usage = usage;
        level.desc.Pool = pool;
        level.desc.MultiSampleType = D3DMULTISAMPLE_NONE;
        level.desc.Width = w > 1 ? w : 1;
        level.desc.Height = h > 1 ? h : 1;
        if (m_keepShadow) {
            level.shadow = (uint8_t*)calloc(1, SurfaceBytes(*info, level.desc.Width, level.desc.Height));
        }
        m_levels.push_back(level);
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    if (pool != D3DPOOL_SYSTEMMEM) {
        if (gl::OnGlThread()) {
            m_gpu = MakeGpu(link, *info, width, height, levels, target);
            if (m_gpu == nullptr) {
                return;
            }
        } else {
            // The game streams textures in on loader threads: a GL name only comes out of glGenTextures on a
            // thread with the context current, so the GPU texture is deferred to the first Gpu() from the render
            // thread (Direct3D's MANAGED contract: the CPU copy is the contents until the GPU needs them).
            m_gpuDeferred = true;
        }
    }
    m_created = true;
}

Texture::~Texture() {
    for (LevelStore& level : m_levels) {
        free(level.shadow);
    }
    DestroyGpu(m_link, m_gpu);
}

bool Texture::Matches(REFIID riid) const {
    return IsEqualGUID(riid, IID_IDirect3DTexture9) || IsEqualGUID(riid, IID_IDirect3DBaseTexture9) ||
           IsEqualGUID(riid, IID_IDirect3DResource9);
}

bool Texture::EnsureGpu() {
    if (!m_gpuDeferred) {
        return m_gpu != nullptr;
    }
    m_gpuDeferred = false;
    if (m_levels.empty() || m_info == nullptr) {
        return false;
    }
    const D3DSURFACE_DESC& first = m_levels.front().desc;
    m_gpu = MakeGpu(m_link, *m_info, first.Width, first.Height, (UINT)m_levels.size(),
                    (m_usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL)) != 0);
    if (m_gpu != nullptr) {
        // Everything the game wrote before the GPU texture existed goes up now (a level never unlocked stays
        // zeroed, as GL allocates it).
        for (LevelStore& level : m_levels) {
            level.dirty = level.dirty || level.shadow != nullptr;
        }
        m_anyDirty = true;
    }
    return m_gpu != nullptr;
}

gl::Texture* Texture::Gpu() {
    EnsureGpu();
    if (m_anyDirty && m_gpu != nullptr && m_keepShadow) {
        bool left = false;
        for (size_t i = 0; i < m_levels.size(); i++) {
            UploadLevel(m_link, m_gpu, *m_info, m_levels[i], (unsigned)i, m_freeable);
            left = left || m_levels[i].dirty;  // (a level that is locked stays dirty)
        }
        m_anyDirty = left;
    }
    return m_gpu;
}

const uint8_t* Texture::ShadowBits(UINT level, UINT* pitch) {
    if (level >= m_levels.size()) {
        return nullptr;
    }
    *pitch = SurfacePitch(*m_info, m_levels[level].desc.Width);
    return m_levels[level].shadow;
}

void Texture::UpdateLevelRect(UINT level, const RECT& rect, const uint8_t* source, UINT sourcePitch) {
    if (level >= m_levels.size()) {
        return;
    }
    LevelStore& store = m_levels[level];
    if (store.shadow != nullptr) {
        CopyRect(*m_info, store, rect, source, sourcePitch, store.shadow);
        store.dirty = true;
        m_anyDirty = true;
    } else if (m_link->gles != nullptr && EnsureGpu()) {
        gl::TextureUpload(m_link->gles, m_gpu, level, rect.left, rect.top, rect.right - rect.left,
                           rect.bottom - rect.top, source, sourcePitch, m_info->conv);
    }
}

HRESULT Texture::GetLevelDesc(UINT level, D3DSURFACE_DESC* desc) {
    if (desc == nullptr || level >= m_levels.size()) {
        return D3DERR_INVALIDCALL;
    }
    *desc = m_levels[level].desc;
    return D3D_OK;
}

HRESULT Texture::GetSurfaceLevel(UINT level, IDirect3DSurface9** surface) {
    if (surface == nullptr || level >= m_levels.size()) {
        return D3DERR_INVALIDCALL;
    }
    *surface = new Surface(m_link, this, level, m_levels[level].desc);
    return D3D_OK;
}

HRESULT Texture::LockRect(UINT level, D3DLOCKED_RECT* locked, const RECT* rect, DWORD flags) {
    if (locked == nullptr || level >= m_levels.size() || !m_keepShadow) {
        return D3DERR_INVALIDCALL;
    }
    LevelStore& store = m_levels[level];
    bool wasFreed = store.shadow == nullptr && m_freeable;
    // A missing CPU copy was freed after an upload, so the GPU holds the level's contents: read them back unless the
    // caller replaces the whole level (DISCARD without a rect), or a partial lock would upload zeros around its rect.
    bool replaceAll = (flags & D3DLOCK_DISCARD) != 0 && rect == nullptr;
    uint8_t* base = EnsureShadow(m_link, m_gpu, *m_info, store, level, !replaceAll);
    if (wasFreed) {
        // The game locks a texture again every frame (a read back each time stalls on the GPU): from now on it keeps
        // its CPU copies, as Direct3D's MANAGED pool does.
        m_freeable = false;
    }
    store.locked = true;
    store.lockFlags = flags;
    UINT pitch = SurfacePitch(*m_info, store.desc.Width);
    locked->Pitch = (INT)pitch;
    locked->pBits = base;
    if (rect != nullptr) {
        UINT block = m_info->blockSize;
        locked->pBits = base + (size_t)(rect->top / block) * pitch + (size_t)(rect->left / block) * m_info->blockBytes;
    }
    return D3D_OK;
}

HRESULT Texture::UnlockRect(UINT level) {
    if (level >= m_levels.size()) {
        return D3DERR_INVALIDCALL;
    }
    LevelStore& store = m_levels[level];
    store.locked = false;
    if (!(store.lockFlags & D3DLOCK_READONLY)) {
        store.dirty = true;
        m_anyDirty = true;
    }
    return D3D_OK;
}

HRESULT Texture::AddDirtyRect(const RECT*) {
    for (LevelStore& level : m_levels) {
        level.dirty = level.dirty || level.shadow != nullptr;
        m_anyDirty = m_anyDirty || level.dirty;
    }
    return D3D_OK;
}

// Buffers

namespace {

gl::LockMode LockModeOf(DWORD flags) {
    if (flags & D3DLOCK_DISCARD) return gl::LockMode::Discard;
    if (flags & D3DLOCK_NOOVERWRITE) return gl::LockMode::NoOverwrite;
    if (flags & D3DLOCK_READONLY) return gl::LockMode::ReadOnly;
    return gl::LockMode::Normal;
}

}  // namespace

VertexBuffer::VertexBuffer(DeviceLink* link, UINT length, DWORD usage, DWORD fvf, D3DPOOL pool) : ResourceBase(link) {
    m_desc = {D3DFMT_VERTEXDATA, D3DRTYPE_VERTEXBUFFER, usage, pool, length, fvf};
    if (link->gles != nullptr) {
        m_gpu = gl::BufferCreate(link->gles, length);
    }
}

VertexBuffer::~VertexBuffer() {
    if (m_gpu != nullptr && m_link->gles != nullptr) {
        gl::BufferDestroy(m_link->gles, m_gpu);
    }
}

bool VertexBuffer::Matches(REFIID riid) const {
    return IsEqualGUID(riid, IID_IDirect3DVertexBuffer9) || IsEqualGUID(riid, IID_IDirect3DResource9);
}

HRESULT VertexBuffer::Lock(UINT offset, UINT size, void** data, DWORD flags) {
    if (data == nullptr || offset > m_desc.Size || m_gpu == nullptr || m_link->gles == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    *data = gl::BufferLock(m_link->gles, m_gpu, offset, size, LockModeOf(flags));
    return D3D_OK;
}

IndexBuffer::IndexBuffer(DeviceLink* link, UINT length, DWORD usage, D3DFORMAT format, D3DPOOL pool)
    : ResourceBase(link) {
    m_desc = {format, D3DRTYPE_INDEXBUFFER, usage, pool, length};
    if (link->gles != nullptr) {
        m_gpu = gl::BufferCreate(link->gles, length);
    }
}

IndexBuffer::~IndexBuffer() {
    if (m_gpu != nullptr && m_link->gles != nullptr) {
        gl::BufferDestroy(m_link->gles, m_gpu);
    }
}

bool IndexBuffer::Matches(REFIID riid) const {
    return IsEqualGUID(riid, IID_IDirect3DIndexBuffer9) || IsEqualGUID(riid, IID_IDirect3DResource9);
}

HRESULT IndexBuffer::Lock(UINT offset, UINT size, void** data, DWORD flags) {
    if (data == nullptr || offset > m_desc.Size || m_gpu == nullptr || m_link->gles == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    *data = gl::BufferLock(m_link->gles, m_gpu, offset, size, LockModeOf(flags));
    return D3D_OK;
}

// Declarations, shaders and state blocks

VertexDeclaration::VertexDeclaration(DeviceLink* link, const D3DVERTEXELEMENT9* elements, UINT) : m_link(link) {
    LinkAddRef(m_link);
    for (unsigned i = 0; i < 128; i++) {
        m_elements.push_back(elements[i]);
        if (elements[i].Stream == 0xff) {
            break;
        }
    }
    LayoutFromDeclaration(m_elements.data(), &m_layout, &m_flags, nullptr);
}

VertexDeclaration::~VertexDeclaration() {
    LinkRelease(m_link);
}

bool VertexDeclaration::Matches(REFIID riid) const {
    return IsEqualGUID(riid, IID_IDirect3DVertexDeclaration9);
}

HRESULT VertexDeclaration::GetDevice(IDirect3DDevice9** device) {
    return DeviceOf(m_link, device);
}

HRESULT VertexDeclaration::GetDeclaration(D3DVERTEXELEMENT9* elements, UINT* count) {
    if (count == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    if (elements != nullptr) {
        memcpy(elements, m_elements.data(), m_elements.size() * sizeof(D3DVERTEXELEMENT9));
    }
    *count = (UINT)m_elements.size();
    return D3D_OK;
}

// Copies a shader's tokens up to and including D3DSIO_END, skipping the comment blocks' bodies.
static void CopyTokens(const DWORD* tokens, std::vector<DWORD>* into) {
    into->push_back(tokens[0]);
    for (size_t i = 1; i < 1u << 20; i++) {
        DWORD token = tokens[i];
        into->push_back(token);
        if (token == 0x0000ffff) {
            return;
        }
        if ((token & 0xffff) == 0xfffe) {
            DWORD words = (token >> 16) & 0x7fff;
            for (DWORD w = 0; w < words; w++) {
                into->push_back(tokens[++i]);
            }
        }
    }
}

static HRESULT GetFunctionOf(const std::vector<DWORD>& tokens, void* data, UINT* size) {
    if (size == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    UINT bytes = (UINT)(tokens.size() * sizeof(DWORD));
    if (data != nullptr) {
        if (*size < bytes) {
            return D3DERR_INVALIDCALL;
        }
        memcpy(data, tokens.data(), bytes);
    }
    *size = bytes;
    return D3D_OK;
}

VertexShader::VertexShader(DeviceLink* link, const DWORD* tokens) : m_link(link) {
    LinkAddRef(m_link);
    CopyTokens(tokens, &m_tokens);
}

VertexShader::~VertexShader() {
    gl::ShaderDestroy(nullptr, m_shader);
    LinkRelease(m_link);
}

bool VertexShader::Compile() {
    if (m_link->gles == nullptr) {
        m_error = "no device";
        return false;
    }
    return gl::ShaderCreate(m_link->gles, m_tokens.data(), m_tokens.size(), &m_result, &m_shader, &m_error);
}

bool VertexShader::Matches(REFIID riid) const {
    return IsEqualGUID(riid, IID_IDirect3DVertexShader9);
}

HRESULT VertexShader::GetDevice(IDirect3DDevice9** device) {
    return DeviceOf(m_link, device);
}

HRESULT VertexShader::GetFunction(void* data, UINT* size) {
    return GetFunctionOf(m_tokens, data, size);
}

PixelShader::PixelShader(DeviceLink* link, const DWORD* tokens) : m_link(link) {
    LinkAddRef(m_link);
    CopyTokens(tokens, &m_tokens);
    m_hash = gl::HashBytes(m_tokens.data(), m_tokens.size() * sizeof(DWORD));
}

PixelShader::~PixelShader() {
    gl::ShaderDestroy(nullptr, m_shader);
    LinkRelease(m_link);
}

bool PixelShader::Compile() {
    if (m_link->gles == nullptr) {
        m_error = "no device";
        return false;
    }
    bool ok = gl::ShaderCreate(m_link->gles, m_tokens.data(), m_tokens.size(), &m_result, &m_shader, &m_error);
    if (Trace()) {
        size_t n = m_tokens.size();
        // texbem / texbeml (opcodes 67, 68 with no flag bits; a float constant that equals one is a false hit).
        unsigned bem = 0;
        for (size_t i = 1; i < n; i++) {
            bem += m_tokens[i] == 0x43 || m_tokens[i] == 0x44;
        }
        TraceEvent("pixel shader %016llx ps_%u_%u, %zu tokens, %u texbem, first %08x %08x %08x %08x, %s",
                   (unsigned long long)m_hash,
                   n > 0 ? (m_tokens[0] >> 8) & 0xff : 0u, n > 0 ? m_tokens[0] & 0xff : 0u, n, bem, n > 0 ? m_tokens[0] : 0u,
                   n > 1 ? m_tokens[1] : 0u, n > 2 ? m_tokens[2] : 0u, n > 3 ? m_tokens[3] : 0u,
                   ok ? "translated" : "FAILED");
    }
    return ok;
}

bool PixelShader::Matches(REFIID riid) const {
    return IsEqualGUID(riid, IID_IDirect3DPixelShader9);
}

HRESULT PixelShader::GetDevice(IDirect3DDevice9** device) {
    return DeviceOf(m_link, device);
}

HRESULT PixelShader::GetFunction(void* data, UINT* size) {
    return GetFunctionOf(m_tokens, data, size);
}

StateBlock::StateBlock(DeviceLink* link, bool lights) : m_link(link), m_lights(lights) {
    LinkAddRef(m_link);
    m_state = DeviceState();
}

StateBlock::~StateBlock() {
    if (m_captured && m_link->device != nullptr) {
        m_link->device->ReleaseStateObjects(&m_state);
    }
    LinkRelease(m_link);
}

bool StateBlock::Matches(REFIID riid) const {
    return IsEqualGUID(riid, IID_IDirect3DStateBlock9);
}

HRESULT StateBlock::GetDevice(IDirect3DDevice9** device) {
    return DeviceOf(m_link, device);
}

HRESULT StateBlock::Capture() {
    if (m_link->device == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    std::map<DWORD, LightEntry> held;
    if (m_captured) {
        held = std::move(m_state.lights);
        m_link->device->ReleaseStateObjects(&m_state);
    } else {
        m_lightCeiling = m_link->device->LightCeiling();
    }
    m_link->device->CaptureState(&m_state);
    if (m_lights) {
        // Every light the device defines is copied, the enable state only of the recorded indices (DXVK's Capture).
        std::map<DWORD, LightEntry> device = std::move(m_state.lights);
        bool fresh = false;
        if (held.empty()) {
            // Nothing recorded before: the device's lights are the block's (the enable states are set below).
            m_state.lights = std::move(device);
            device.clear();
            fresh = true;
        } else {
            m_state.lights = std::move(held);
            for (const auto& at : device) {
                if (at.second.defined) {
                    LightEntry& entry = m_state.lights[at.first];
                    entry.light = at.second.light;
                    entry.defined = true;
                }
            }
        }
        // The recorded indices below the ceiling take the device's enable state (an index with no entry is off, and
        // no entry is made for it).
        for (auto& at : m_state.lights) {
            if (at.first < m_lightCeiling) {
                if (!fresh) {  // (a block taken whole from the device already has its enable states)
                    auto found = device.find(at.first);
                    at.second.enabled = found != device.end() && found->second.enabled;
                }
            } else if (fresh) {
                at.second.enabled = false;
            }
        }
    } else {
        m_state.lights.clear();
    }
    m_state.enabledLights.clear();
    m_captured = true;
    return D3D_OK;
}

HRESULT StateBlock::Apply() {
    if (!m_captured || m_link->device == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    m_link->device->ApplyState(&m_state, m_lights, m_lightCeiling);
    return D3D_OK;
}

}  // namespace d3d9gles
