// The D3DX entry points the engine references but Android never reaches, plus the private format lookup
// math.c mentions. The game's shaders are all NSB binary (NSBShaderLib), nothing sets the
// load-direct-to-renderer hint, and there are no .fx effect libraries, so the HLSL/ASM compilation, the
// effect creation and the texture loading from files are dead here. Each stub prints once and fails the
// call, so reaching one is visible in the log rather than a crash. The signatures are Wine's own — the
// same headers the engine was compiled against — so a mismatch is a compile error.
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include "d3dx9_private.h"

static void StubCalled(const char* what) {
    static int said = 0;
    if (!said) {
        said = 1;
        fprintf(stderr, "d3dx: %s is not available on Android (reached at runtime)\n", what);
    }
}

HRESULT WINAPI D3DXAssembleShader(const char *data, UINT data_len, const D3DXMACRO *defines,
        ID3DXInclude *include, DWORD flags, ID3DXBuffer **shader, ID3DXBuffer **error_messages) {
    StubCalled("D3DXAssembleShader");
    if (shader != NULL) *shader = NULL;
    if (error_messages != NULL) *error_messages = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXAssembleShaderFromFileA(const char *filename, const D3DXMACRO *defines,
        ID3DXInclude *include, DWORD flags, ID3DXBuffer **shader, ID3DXBuffer **error_messages) {
    StubCalled("D3DXAssembleShaderFromFileA");
    if (shader != NULL) *shader = NULL;
    if (error_messages != NULL) *error_messages = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXCompileShader(const char *src_data, UINT data_len, const D3DXMACRO *defines,
        ID3DXInclude *include, const char *function_name, const char *profile, DWORD flags,
        ID3DXBuffer **shader, ID3DXBuffer **error_messages, ID3DXConstantTable **constant_table) {
    StubCalled("D3DXCompileShader");
    if (shader != NULL) *shader = NULL;
    if (error_messages != NULL) *error_messages = NULL;
    if (constant_table != NULL) *constant_table = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXCompileShaderFromFileA(const char *filename, const D3DXMACRO *defines,
        ID3DXInclude *include, const char *entrypoint, const char *profile, DWORD flags,
        ID3DXBuffer **shader, ID3DXBuffer **error_messages, ID3DXConstantTable **constant_table) {
    StubCalled("D3DXCompileShaderFromFileA");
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
    if (effect != NULL) *effect = NULL;
    if (compilation_errors != NULL) *compilation_errors = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXCreateEffectFromFileA(struct IDirect3DDevice9 *device, const char *srcfile,
        const D3DXMACRO *defines, struct ID3DXInclude *include, DWORD flags,
        struct ID3DXEffectPool *pool, struct ID3DXEffect **effect, struct ID3DXBuffer **compilation_errors) {
    StubCalled("D3DXCreateEffectFromFileA");
    if (effect != NULL) *effect = NULL;
    if (compilation_errors != NULL) *compilation_errors = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXCreateEffectCompiler(const char *srcdata, UINT srcdatalen, const D3DXMACRO *defines,
        ID3DXInclude *include, DWORD flags, ID3DXEffectCompiler **compiler, ID3DXBuffer **parse_errors) {
    StubCalled("D3DXCreateEffectCompiler");
    if (compiler != NULL) *compiler = NULL;
    if (parse_errors != NULL) *parse_errors = NULL;
    return D3DERR_INVALIDCALL;
}

HRESULT WINAPI D3DXCreateEffectCompilerFromFileA(const char *srcfile, const D3DXMACRO *defines,
        ID3DXInclude *include, DWORD flags, ID3DXEffectCompiler **effectcompiler, ID3DXBuffer **parseerrors) {
    StubCalled("D3DXCreateEffectCompilerFromFileA");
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