#include "formats.h"

namespace d3d9gles {

namespace {

using gl::Conv;
using gl::PixFmt;
using gl::Swizzle;

// The 32-bit colors need no conversion entry, but they are not GL_BGRA either (not a safe GLES 3.0 upload/readback
// path): they store as RGBA8 and the backend swaps each texel's R and B on the CPU on upload and readback, so the
// Direct3D bytes land in the right channels and round-trip. R5G6B5 is the one format GL packs itself (GL_RGB565).
// What GL has no packing for becomes RGBA8 through the conversions below (the luma formats with the channels
// sampling expects: L8 as rrr1, A8L8 and A4L4 as the luma under the alpha).
// The BC formats are compressed when the context has GL_EXT_texture_compression_s3tc (every Adreno and Mali does)
// and decoded to RGBA8 on upload otherwise; the backend says which at create time.
const FormatInfo s_formats[] = {
    // format               bytes block texture RT     depth  GL format             swizzle           conversion
    {D3DFMT_A8R8G8B8, 4, 1, true, true, false, PixFmt::Rgba8, Swizzle::None, Conv::None},
    {D3DFMT_X8R8G8B8, 4, 1, true, true, false, PixFmt::Rgba8, Swizzle::AlphaOne, Conv::BgraAlphaOne},
    {D3DFMT_R5G6B5, 2, 1, true, true, false, PixFmt::Bgr565, Swizzle::None, Conv::None},
    {D3DFMT_X1R5G5B5, 2, 1, true, false, false, PixFmt::Rgba8, Swizzle::None, Conv::X1R5G5B5ToRgba8},
    {D3DFMT_A1R5G5B5, 2, 1, true, false, false, PixFmt::Rgba8, Swizzle::None, Conv::A1R5G5B5ToRgba8},
    {D3DFMT_A4R4G4B4, 2, 1, true, true, false, PixFmt::Rgba8, Swizzle::None, Conv::A4R4G4B4ToRgba8},
    {D3DFMT_A8, 1, 1, true, false, false, PixFmt::A8, Swizzle::None, Conv::None},
    {D3DFMT_L8, 1, 1, true, false, false, PixFmt::Rgba8, Swizzle::None, Conv::L8ToRgba8},
    {D3DFMT_A8L8, 2, 1, true, false, false, PixFmt::Rgba8, Swizzle::None, Conv::A8L8ToRgba8},
    {D3DFMT_A4L4, 1, 1, true, false, false, PixFmt::Rgba8, Swizzle::None, Conv::A4L4ToRgba8},
    {D3DFMT_V8U8, 2, 1, true, false, false, PixFmt::Rg8Snorm, Swizzle::None, Conv::None},
    {D3DFMT_DXT1, 8, 4, true, false, false, PixFmt::Bc1, Swizzle::None, Conv::None},
    {D3DFMT_DXT3, 16, 4, true, false, false, PixFmt::Bc2, Swizzle::None, Conv::None},
    {D3DFMT_DXT5, 16, 4, true, false, false, PixFmt::Bc3, Swizzle::None, Conv::None},
    {D3DFMT_D24S8, 4, 1, false, false, true, PixFmt::Depth24Stencil8, Swizzle::None, Conv::None},
    {D3DFMT_D16, 2, 1, false, false, true, PixFmt::Depth16, Swizzle::None, Conv::None},
};

}  // namespace

const FormatInfo* FindFormat(D3DFORMAT format) {
    for (const FormatInfo& info : s_formats) {
        if (info.format == format) {
            return &info;
        }
    }
    return nullptr;
}

UINT SurfacePitch(const FormatInfo& format, UINT width) {
    UINT blocks = (width + format.blockSize - 1) / format.blockSize;
    return blocks * format.blockBytes;
}

UINT SurfaceBytes(const FormatInfo& format, UINT width, UINT height) {
    UINT rows = (height + format.blockSize - 1) / format.blockSize;
    return SurfacePitch(format, width) * rows;
}

HRESULT CheckFormat(DWORD usage, D3DRESOURCETYPE type, D3DFORMAT format) {
    if (type == D3DRTYPE_VERTEXBUFFER || type == D3DRTYPE_INDEXBUFFER) {
        return format == D3DFMT_VERTEXDATA || type == D3DRTYPE_INDEXBUFFER ? D3D_OK : D3DERR_NOTAVAILABLE;
    }
    if (type != D3DRTYPE_SURFACE && type != D3DRTYPE_TEXTURE) {
        return D3DERR_NOTAVAILABLE;
    }
    const FormatInfo* info = FindFormat(format);
    if (info == nullptr) {
        return D3DERR_NOTAVAILABLE;
    }
    if ((usage & D3DUSAGE_DEPTHSTENCIL) != 0) {
        return info->depthStencil ? D3D_OK : D3DERR_NOTAVAILABLE;
    }
    if ((usage & D3DUSAGE_RENDERTARGET) != 0) {
        return info->renderTarget ? D3D_OK : D3DERR_NOTAVAILABLE;
    }
    if (info->depthStencil && type == D3DRTYPE_TEXTURE) {
        return D3DERR_NOTAVAILABLE;
    }
    return D3D_OK;
}

}  // namespace d3d9gles