// Methods the game does not call or that wait for a later milestone: each logs once (counted, listed when the
// device goes) and returns a code the engine survives.
HRESULT STDMETHODCALLTYPE D3D9Device::CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS* pPresentationParameters, IDirect3DSwapChain9** pSwapChain) {
    Unimplemented("CreateAdditionalSwapChain");
    return D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetRasterStatus(UINT iSwapChain, D3DRASTER_STATUS* pRasterStatus) {
    Unimplemented("GetRasterStatus");
    return D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE D3D9Device::CreateVolumeTexture(UINT Width, UINT Height, UINT Depth, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, IDirect3DVolumeTexture9** ppVolumeTexture, HANDLE* pSharedHandle) {
    Unimplemented("CreateVolumeTexture");
    return D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE D3D9Device::CreateCubeTexture(UINT EdgeLength, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, IDirect3DCubeTexture9** ppCubeTexture, HANDLE* pSharedHandle) {
    Unimplemented("CreateCubeTexture");
    return D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetFrontBufferData(UINT iSwapChain, IDirect3DSurface9* pDestSurface) {
    Unimplemented("GetFrontBufferData");
    return D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetClipPlane(DWORD index, const float *plane) {
    Unimplemented("SetClipPlane");
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetClipPlane(DWORD Index, float* pPlane) {
    Unimplemented("GetClipPlane");
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetClipStatus(const D3DCLIPSTATUS9 *clip_status) {
    Unimplemented("SetClipStatus");
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetClipStatus(D3DCLIPSTATUS9* pClipStatus) {
    Unimplemented("GetClipStatus");
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::ValidateDevice(DWORD* pNumPasses) {
    Unimplemented("ValidateDevice");
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetPaletteEntries(UINT palette_idx, const PALETTEENTRY *entries) {
    Unimplemented("SetPaletteEntries");
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetPaletteEntries(UINT PaletteNumber,PALETTEENTRY* pEntries) {
    Unimplemented("GetPaletteEntries");
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetCurrentTexturePalette(UINT PaletteNumber) {
    Unimplemented("SetCurrentTexturePalette");
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetCurrentTexturePalette(UINT *PaletteNumber) {
    Unimplemented("GetCurrentTexturePalette");
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetSoftwareVertexProcessing(BOOL bSoftware) {
    Unimplemented("SetSoftwareVertexProcessing");
    return D3D_OK;
}

BOOL STDMETHODCALLTYPE D3D9Device::GetSoftwareVertexProcessing() {
    Unimplemented("GetSoftwareVertexProcessing");
    return FALSE;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetNPatchMode(float nSegments) {
    Unimplemented("SetNPatchMode");
    return D3D_OK;
}

float STDMETHODCALLTYPE D3D9Device::GetNPatchMode() {
    Unimplemented("GetNPatchMode");
    return 0.0f;
}

HRESULT STDMETHODCALLTYPE D3D9Device::ProcessVertices(UINT SrcStartIndex, UINT DestIndex, UINT VertexCount, IDirect3DVertexBuffer9* pDestBuffer, IDirect3DVertexDeclaration9* pVertexDecl, DWORD Flags) {
    Unimplemented("ProcessVertices");
    return D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetVertexShaderConstantI(UINT reg_idx, const int *data, UINT count) {
    Unimplemented("SetVertexShaderConstantI");
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetVertexShaderConstantI(UINT StartRegister, int* pConstantData, UINT Vector4iCount) {
    Unimplemented("GetVertexShaderConstantI");
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetVertexShaderConstantB(UINT reg_idx, const BOOL *data, UINT count) {
    Unimplemented("SetVertexShaderConstantB");
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetVertexShaderConstantB(UINT StartRegister, BOOL* pConstantData, UINT BoolCount) {
    Unimplemented("GetVertexShaderConstantB");
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetPixelShaderConstantI(UINT reg_idx, const int *data, UINT count) {
    Unimplemented("SetPixelShaderConstantI");
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetPixelShaderConstantI(UINT StartRegister, int* pConstantData, UINT Vector4iCount) {
    Unimplemented("GetPixelShaderConstantI");
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetPixelShaderConstantB(UINT reg_idx, const BOOL *data, UINT count) {
    Unimplemented("SetPixelShaderConstantB");
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetPixelShaderConstantB(UINT StartRegister, BOOL* pConstantData, UINT BoolCount) {
    Unimplemented("GetPixelShaderConstantB");
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::DrawRectPatch(UINT handle, const float *segment_count, const D3DRECTPATCH_INFO *patch_info) {
    Unimplemented("DrawRectPatch");
    return D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE D3D9Device::DrawTriPatch(UINT handle, const float *segment_count, const D3DTRIPATCH_INFO *patch_info) {
    Unimplemented("DrawTriPatch");
    return D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE D3D9Device::DeletePatch(UINT Handle) {
    Unimplemented("DeletePatch");
    return D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE D3D9Device::CreateQuery(D3DQUERYTYPE Type, IDirect3DQuery9** ppQuery) {
    Unimplemented("CreateQuery");
    return D3DERR_NOTAVAILABLE;
}

