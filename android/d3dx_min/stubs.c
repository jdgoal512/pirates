// The D3DX surface the Android build provides beyond Wine's math: the SM1 assembly shaders served from
// precompiled bytecode (see Sm1Buffer below), plus stubs for the entry points that still have no
// implementation here. The game's terrain/ocean/ship shaders are SM1 assembly (.vsh/.psh) that the
// engine assembles at runtime through D3DXAssembleShaderFromFile; those are now answered from
// sm1_bytecode.c (assembled on the host by Wine's d3dcompiler_43, android/tools/sm1asm). The three
// .fx HLSL effects (D3DXCreateEffect*) and the texture loading from files are still unimplemented and
// fail cleanly, so reaching one is visible in the log rather than a crash. The signatures are Wine's
// own — the same headers the engine was compiled against — so a mismatch is a compile error.
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <strings.h>
#include "d3dx9_private.h"
#include "sm1_bytecode.h"

static void StubCalled(const char* what) {
    static int said = 0;
    if (!said) {
        said = 1;
        fprintf(stderr, "d3dx: %s is not available on Android (reached at runtime)\n", what);
    }
}

// Temporary diagnosis (zero-D3D-shader / color-corruption investigation): the NSB binary shaders load
// external shader program files that the engine assembles/compiles at runtime, so these stubs ARE reached
// -- the "dead here" note above was wrong. Log every shader/effect load request (which entry point, file,
// entry point, profile, flags) so the exact runtime set can be captured on-device. Written to the game CWD
// (the files/ dir), pulled with run-as.
static void LogD3DX(const char* fmt, ...) {
    FILE* f = fopen("d3dx_params.log", "a");
    if (f == NULL)
        return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static void LogCompileRequest(const char* what, const char* filename, const char* entrypoint,
        const char* profile, DWORD flags) {
    LogD3DX("%s file=%s entry=%s profile=%s flags=0x%08lx", what,
            filename ? filename : "(null)", entrypoint ? entrypoint : "(null)",
            profile ? profile : "(null)", (unsigned long)flags);
}

// ---- Precompiled SM1 shader bytecode ----------------------------------------------------------
//
// The game's SM1 assembly shaders (.vsh/.psh under Assets/Shaders/FX/DX9) are assembled to D3D
// bytecode on the host by Wine's d3dcompiler_43 assembler (android/tools/sm1asm) and embedded in
// sm1_bytecode.c; the device has no bison/flex/assembler. D3DXAssembleShaderFromFileA answers from
// that table, keyed by base name matched case-insensitively (the engine asks for paths like
// "assets\shaders\fx\DX9\VSTerrain_1BP1_11.vsh"). The bytecode is the same stream the native
// Linux/macOS d3dx feeds Sm1Translate, so d3d9gles translates it exactly as those ports do.

// A minimal ID3DXBuffer handing out one slice of the static bytecode. The engine copies the bytes out
// immediately (NiD3DShaderProgramCreatorAsm_DX9.cpp's LoadShaderCodeFromFile) and then Releases, so
// the data pointer can stay in .rodata. 'base' (lpVtbl) is at offset 0, which is what the engine's
// C++ virtual-dispatch view of ID3DXBuffer reads.
typedef struct Sm1Buffer {
    ID3DXBuffer base;
    const unsigned char* data;
    unsigned int size;
    LONG refcount;
} Sm1Buffer;

static HRESULT WINAPI Sm1Buffer_QueryInterface(ID3DXBuffer* This, REFIID riid, void** out) {
    if (out == NULL)
        return D3DERR_INVALIDCALL;
    if (IsEqualGUID(riid, &IID_IUnknown) || IsEqualGUID(riid, &IID_ID3DXBuffer)) {
        *out = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Sm1Buffer_AddRef(ID3DXBuffer* This) {
    Sm1Buffer* self = (Sm1Buffer*)This;
    return (ULONG)__atomic_add_fetch(&self->refcount, 1, __ATOMIC_RELAXED);
}

static ULONG WINAPI Sm1Buffer_Release(ID3DXBuffer* This) {
    Sm1Buffer* self = (Sm1Buffer*)This;
    LONG remaining = __atomic_sub_fetch(&self->refcount, 1, __ATOMIC_ACQ_REL);
    if (remaining == 0)
        free(self);
    return (ULONG)remaining;
}

static void* WINAPI Sm1Buffer_GetBufferPointer(ID3DXBuffer* This) {
    return (void*)((Sm1Buffer*)This)->data;
}

static DWORD WINAPI Sm1Buffer_GetBufferSize(ID3DXBuffer* This) {
    return (DWORD)((Sm1Buffer*)This)->size;
}

static const ID3DXBufferVtbl g_Sm1BufferVtbl = {
    Sm1Buffer_QueryInterface,
    Sm1Buffer_AddRef,
    Sm1Buffer_Release,
    Sm1Buffer_GetBufferPointer,
    Sm1Buffer_GetBufferSize
};

// The engine passes a full path (backslashes, lowercase directories); the table is keyed by the bare
// file name in its original case, so match the base name case-insensitively.
static const struct sm1_shader_entry* Sm1FindShader(const char* path) {
    const char* base = path;
    const char* p;
    int i;
    if (path == NULL)
        return NULL;
    for (p = path; *p != '\0'; ++p) {
        if (*p == '\\' || *p == '/')
            base = p + 1;
    }
    for (i = 0; i < sm1_shader_table_count; ++i) {
        if (strcasecmp(base, sm1_shader_table[i].name) == 0)
            return &sm1_shader_table[i];
    }
    return NULL;
}

static HRESULT Sm1BufferFromEntry(const struct sm1_shader_entry* entry, ID3DXBuffer** out) {
    Sm1Buffer* buf = (Sm1Buffer*)malloc(sizeof(Sm1Buffer));
    if (buf == NULL)
        return E_OUTOFMEMORY;
    buf->base.lpVtbl = &g_Sm1BufferVtbl;
    buf->data = entry->data;
    buf->size = entry->size;
    buf->refcount = 1;
    *out = (ID3DXBuffer*)buf;
    return S_OK;
}

HRESULT WINAPI D3DXAssembleShader(const char *data, UINT data_len, const D3DXMACRO *defines,
        ID3DXInclude *include, DWORD flags, ID3DXBuffer **shader, ID3DXBuffer **error_messages) {
    StubCalled("D3DXAssembleShader");
    LogD3DX("AssembleFromBuffer len=%u flags=0x%08lx", data_len, (unsigned long)flags);
    if (shader != NULL) *shader = NULL;
    if (error_messages != NULL) *error_messages = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXAssembleShaderFromFileA(const char *filename, const D3DXMACRO *defines,
        ID3DXInclude *include, DWORD flags, ID3DXBuffer **shader, ID3DXBuffer **error_messages) {
    const struct sm1_shader_entry* entry;
    LogD3DX("AssembleFromFile file=%s flags=0x%08lx", filename ? filename : "(null)",
            (unsigned long)flags);
    if (shader != NULL) *shader = NULL;
    if (error_messages != NULL) *error_messages = NULL;
    // The precompiled blobs were produced with no macro defines and no #include callback -- the only
    // call site (NiD3DShaderProgramCreatorAsm_DX9.cpp) passes NULL for both. A caller passing either
    // would get the wrong blob, so fail cleanly rather than serve it.
    if (defines != NULL || include != NULL) {
        StubCalled("D3DXAssembleShaderFromFileA (defines/include not supported)");
        return D3DERR_INVALIDCALL;
    }
    entry = Sm1FindShader(filename);
    if (entry == NULL) {
        // Not in the table (a shader the precompile pass did not produce): fall back to fixed function.
        StubCalled("D3DXAssembleShaderFromFileA (no precompiled bytecode for this shader)");
        return D3DERR_INVALIDCALL;
    }
    return Sm1BufferFromEntry(entry, shader);
}

HRESULT WINAPI D3DXCompileShader(const char *src_data, UINT data_len, const D3DXMACRO *defines,
        ID3DXInclude *include, const char *function_name, const char *profile, DWORD flags,
        ID3DXBuffer **shader, ID3DXBuffer **error_messages, ID3DXConstantTable **constant_table) {
    StubCalled("D3DXCompileShader");
    LogCompileRequest("FromBuffer", "(buffer)", function_name, profile, flags);
    if (shader != NULL) *shader = NULL;
    if (error_messages != NULL) *error_messages = NULL;
    if (constant_table != NULL) *constant_table = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXCompileShaderFromFileA(const char *filename, const D3DXMACRO *defines,
        ID3DXInclude *include, const char *entrypoint, const char *profile, DWORD flags,
        ID3DXBuffer **shader, ID3DXBuffer **error_messages, ID3DXConstantTable **constant_table) {
    StubCalled("D3DXCompileShaderFromFileA");
    LogCompileRequest("FromFile", filename, entrypoint, profile, flags);
    if (shader != NULL) *shader = NULL;
    if (error_messages != NULL) *error_messages = NULL;
    if (constant_table != NULL) *constant_table = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXGetShaderConstantTable(const DWORD *byte_code, ID3DXConstantTable **constant_table) {
    StubCalled("D3DXGetShaderConstantTable");
    if (constant_table != NULL) *constant_table = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXGetShaderInputSemantics(const DWORD *pFunction, D3DXSEMANTIC *pSemantics, UINT *pCount) {
    StubCalled("D3DXGetShaderInputSemantics");
    if (pCount != NULL) *pCount = 0;
    return D3DERR_INVALIDCALL;
}

const char * WINAPI D3DXGetPixelShaderProfile(struct IDirect3DDevice9 *device) {
    StubCalled("D3DXGetPixelShaderProfile");
    return NULL;
}

const char * WINAPI D3DXGetVertexShaderProfile(struct IDirect3DDevice9 *device) {
    StubCalled("D3DXGetVertexShaderProfile");
    return NULL;
}

DWORD WINAPI D3DXGetShaderVersion(const DWORD *byte_code) {
    StubCalled("D3DXGetShaderVersion");
    return 0;
}

HRESULT WINAPI D3DXCreateEffect(struct IDirect3DDevice9 *device, const void *srcdata, UINT srcdatalen,
        const D3DXMACRO *defines, struct ID3DXInclude *include, DWORD flags,
        struct ID3DXEffectPool *pool, struct ID3DXEffect **effect, struct ID3DXBuffer **compilation_errors) {
    StubCalled("D3DXCreateEffect");
    LogD3DX("CreateEffect srcdata=%p len=%u flags=0x%08lx", srcdata, srcdatalen, (unsigned long)flags);
    if (effect != NULL) *effect = NULL;
    if (compilation_errors != NULL) *compilation_errors = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXCreateEffectFromFileA(struct IDirect3DDevice9 *device, const char *srcfile,
        const D3DXMACRO *defines, struct ID3DXInclude *include, DWORD flags,
        struct ID3DXEffectPool *pool, struct ID3DXEffect **effect, struct ID3DXBuffer **compilation_errors) {
    StubCalled("D3DXCreateEffectFromFileA");
    LogD3DX("CreateEffectFromFile file=%s flags=0x%08lx", srcfile ? srcfile : "(null)",
            (unsigned long)flags);
    if (effect != NULL) *effect = NULL;
    if (compilation_errors != NULL) *compilation_errors = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXCreateEffectCompiler(const char *srcdata, UINT srcdatalen, const D3DXMACRO *defines,
        ID3DXInclude *include, DWORD flags, ID3DXEffectCompiler **compiler, ID3DXBuffer **parse_errors) {
    StubCalled("D3DXCreateEffectCompiler");
    LogD3DX("CreateEffectCompiler srcdata=%p len=%u flags=0x%08lx", srcdata, srcdatalen,
            (unsigned long)flags);
    if (compiler != NULL) *compiler = NULL;
    if (parse_errors != NULL) *parse_errors = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXCreateEffectCompilerFromFileA(const char *srcfile, const D3DXMACRO *defines,
        ID3DXInclude *include, DWORD flags, ID3DXEffectCompiler **effectcompiler, ID3DXBuffer **parseerrors) {
    StubCalled("D3DXCreateEffectCompilerFromFileA");
    LogD3DX("CreateEffectCompilerFromFile file=%s flags=0x%08lx", srcfile ? srcfile : "(null)",
            (unsigned long)flags);
    if (effectcompiler != NULL) *effectcompiler = NULL;
    if (parseerrors != NULL) *parseerrors = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXCreateTextureFromFileExA(LPDIRECT3DDEVICE9 pDevice, LPCSTR pSrcFile, UINT Width, UINT Height,
        UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, DWORD Filter, DWORD MipFilter,
        D3DCOLOR ColorKey, D3DXIMAGE_INFO *pSrcInfo, PALETTEENTRY *pPalette, LPDIRECT3DTEXTURE9 *ppTexture) {
    StubCalled("D3DXCreateTextureFromFileExA");
    if (ppTexture != NULL) *ppTexture = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXCreateTextureFromFileInMemory(struct IDirect3DDevice9 *device, const void *srcdata,
        UINT srcdatasize, struct IDirect3DTexture9 **texture) {
    StubCalled("D3DXCreateTextureFromFileInMemory");
    if (texture != NULL) *texture = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXCreateCubeTextureFromFileExA(LPDIRECT3DDEVICE9 pDevice, LPCSTR pSrcFile, UINT Size,
        UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, DWORD Filter, DWORD MipFilter,
        D3DCOLOR ColorKey, D3DXIMAGE_INFO *pSrcInfo, PALETTEENTRY *pPalette, LPDIRECT3DCUBETEXTURE9 *ppTexture) {
    StubCalled("D3DXCreateCubeTextureFromFileExA");
    if (ppTexture != NULL) *ppTexture = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXCreateCubeTextureFromFileInMemory(struct IDirect3DDevice9 *device, const void *srcdata,
        UINT srcdatasize, struct IDirect3DCubeTexture9 **cube) {
    StubCalled("D3DXCreateCubeTextureFromFileInMemory");
    if (cube != NULL) *cube = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXCreateVolumeTextureFromFileExA(LPDIRECT3DDEVICE9 pDevice, LPCSTR pSrcFile, UINT Width,
        UINT Height, UINT Depth, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, DWORD Filter,
        DWORD MipFilter, D3DCOLOR ColorKey, D3DXIMAGE_INFO *pSrcInfo, PALETTEENTRY *pPalette,
        LPDIRECT3DVOLUMETEXTURE9 *ppTexture) {
    StubCalled("D3DXCreateVolumeTextureFromFileExA");
    if (ppTexture != NULL) *ppTexture = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXCreateVolumeTextureFromFileInMemory(struct IDirect3DDevice9 *device, const void *srcdata,
        UINT srcdatasize, struct IDirect3DVolumeTexture9 **volume) {
    StubCalled("D3DXCreateVolumeTextureFromFileInMemory");
    if (volume != NULL) *volume = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXGetImageInfoFromFileInMemory(LPCVOID pSrcData, UINT SrcDataSize, D3DXIMAGE_INFO *pSrcInfo) {
    StubCalled("D3DXGetImageInfoFromFileInMemory");
    return D3DERR_INVALIDCALL;
}

// The BMP loader d3dx_helpers.c's image init calls (linux/d3dx/port/image_bmp.c in the full build). The image
// init is only reachable from the texture/surface/volume loading from files above, all of which fail here, so
// this fails too rather than pulling the loader into the link. The signature is d3dx_helpers.c's own.
HRESULT d3dx_port_initialize_image_from_bmp(const void *src_data, uint32_t src_data_size,
        struct d3dx_image *image, uint32_t flags) {
    (void)src_data;
    (void)src_data_size;
    (void)image;
    (void)flags;
    StubCalled("d3dx_port_initialize_image_from_bmp");
    return D3DERR_INVALIDCALL;
}

// The real one (Wine's util.c) looks the format up in d3dx_helpers.c's table; the only caller on the Android
// side is math.c's spherical-harmonics check, which the game never runs, so the "unknown format" desc is
// returned and any caller that checks fails cleanly.
const struct pixel_format_desc *get_format_info(D3DFORMAT format) {
    (void)format;
    static const struct pixel_format_desc unknown = { D3DX_PIXEL_FORMAT_COUNT };
    return &unknown;
}