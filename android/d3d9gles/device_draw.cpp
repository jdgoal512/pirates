// The drawing half of IDirect3DDevice9: Clear, the draw calls, copies. A draw reads the device state into one
// gl::DrawCall (the fixed-function key and constants, the textures and samplers, the blend, depth and stencil state)
// and hands it to the Metal side. Programmable shaders (ps_1_1, vs_1_1 / vs_2_0) are translated to Metal (sm1_translate.cpp); one that fails to translate is counted and skipped.
#include <fcntl.h>
#include <unistd.h>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <algorithm>

#include "device.h"
#include "ff_state.h"

namespace d3d9gles {

namespace {

template <class T>
void Drop(T*& slot) {
    if (slot != nullptr) {
        slot->Release();
        slot = nullptr;
    }
}

Surface* AsSurface(IDirect3DSurface9* surface) {
    return static_cast<Surface*>(surface);
}

Texture* AsTexture(IDirect3DBaseTexture9* base) {
    return static_cast<Texture*>(static_cast<IDirect3DTexture9*>(base));
}

bool Tracing() {
    return TraceDraws();
}

// PIRATES_D3D9GLES_SKIP_PS=<hash>: draws with the translated pixel shader of that hash (the trace logs it, 16 hex digits)
// are dropped, to find which draw a picture's layer comes from.
uint64_t SkippedPixelShader() {
    static const uint64_t hash = [] {
        const char* value = getenv("PIRATES_D3D9GLES_SKIP_PS");
        return value != nullptr && *value != 0 ? (uint64_t)strtoull(value, nullptr, 16) : (uint64_t)0;
    }();
    return hash;
}

UINT VertexCountOf(D3DPRIMITIVETYPE type, UINT primitives) {
    switch (type) {
        case D3DPT_POINTLIST: return primitives;
        case D3DPT_LINELIST: return primitives * 2;
        case D3DPT_LINESTRIP: return primitives + 1;
        case D3DPT_TRIANGLELIST: return primitives * 3;
        case D3DPT_TRIANGLESTRIP:
        case D3DPT_TRIANGLEFAN: return primitives + 2;
        default: return 0;
    }
}

// PIRATES_D3D9GLES_FEATURES: which fixed-function features the draws use.
void CensusDraw(const DeviceState& state, const VertexFlags& flags, const FFBuild& build) {
    const DWORD* rs = state.renderStates;
    auto note = [&](const char* format, unsigned a = 0, unsigned b = 0, unsigned c = 0, unsigned d = 0)
        __attribute__((format(printf, 2, 0))) {
        Used(format, a, b, c, d);
    };
    note(flags.positionT ? "vertices pre-transformed" : "vertices transformed");
    if (!flags.positionT && rs[D3DRS_LIGHTING]) {
        unsigned count = 0;
        for (const auto& lightAt : state.lights) {
            if (lightAt.second.enabled) {
                count++;
                note("light type %u", lightAt.second.light.Type);
            }
        }
        note("lighting on, %u lights enabled", count);
        note("lighting: colorvertex %u", rs[D3DRS_COLORVERTEX] != 0);
        note("lighting: material source diffuse %u ambient %u specular %u emissive %u", rs[D3DRS_DIFFUSEMATERIALSOURCE],
             rs[D3DRS_AMBIENTMATERIALSOURCE], rs[D3DRS_SPECULARMATERIALSOURCE], rs[D3DRS_EMISSIVEMATERIALSOURCE]);
        note("lighting: specular enable %u", rs[D3DRS_SPECULARENABLE] != 0);
        note("lighting: local viewer %u", rs[D3DRS_LOCALVIEWER] != 0);
        note("lighting: normalize normals %u", rs[D3DRS_NORMALIZENORMALS] != 0);
        note("lighting: vertex has normal %u", flags.hasNormal);
        note("lighting: vertex has colour0 %u", flags.hasColor0);
        note("lighting: material power %u", (unsigned)state.material.Power);
    }
    note("vertex blend render state %u", rs[D3DRS_VERTEXBLEND]);
    if (rs[D3DRS_VERTEXBLEND] != 0) {
        note("vertex blend: indexed %u", rs[D3DRS_INDEXEDVERTEXBLENDENABLE] != 0);
        note("vertex blend: vertex has weights %u indices %u", flags.hasBlendWeight, flags.hasBlendIndices);
    }
    if (rs[D3DRS_DEPTHBIAS] != 0 || rs[D3DRS_SLOPESCALEDEPTHBIAS] != 0) {
        note("depth bias set");
    }
    if (rs[D3DRS_POINTSPRITEENABLE]) note("point sprites");
    if (rs[D3DRS_POINTSCALEENABLE]) note("point scale");
    if (rs[D3DRS_CLIPPLANEENABLE]) note("clip planes %u", rs[D3DRS_CLIPPLANEENABLE]);
    if (rs[D3DRS_FOGENABLE]) {
        note("fog: vertex mode %u table mode %u", rs[D3DRS_FOGVERTEXMODE], rs[D3DRS_FOGTABLEMODE]);
        note("fog: range %u vertex fog attr %u", rs[D3DRS_RANGEFOGENABLE] != 0, flags.hasFog);
    }
    for (unsigned i = 0; i < build.activeStages; i++) {
        const DWORD* ts = state.stageStates[i];
        note("stage op: colour %u", ts[D3DTSS_COLOROP]);
        note("stage op: alpha %u", ts[D3DTSS_ALPHAOP]);
        unsigned colorArgs[3] = {ts[D3DTSS_COLORARG0], ts[D3DTSS_COLORARG1], ts[D3DTSS_COLORARG2]};
        for (unsigned a : colorArgs) {
            if (a & (D3DTA_COMPLEMENT | D3DTA_ALPHAREPLICATE)) note("stage arg modifier %u", a >> 4);
        }
        if (ts[D3DTSS_RESULTARG] == D3DTA_TEMP) note("stage result TEMP");
        if (((ts[D3DTSS_TEXCOORDINDEX] >> 16) & 7) != 0) note("texgen %u", (ts[D3DTSS_TEXCOORDINDEX] >> 16) & 7);
        if (ts[D3DTSS_TEXTURETRANSFORMFLAGS] != 0) note("texture transform flags %u", ts[D3DTSS_TEXTURETRANSFORMFLAGS]);
        if (ts[D3DTSS_COLOROP] == D3DTOP_DISABLE) break;
    }
    note("stages active %u", build.activeStages);
}

float AsFloat(DWORD bits) {
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

// The per-draw block of a translated pixel shader (Sm1PsExtra): bump matrices, fog, alpha test, projected stages.
void FillPixelExtra(const DeviceState& state, bool programmableVertex, bool positionT, Sm1PsExtra* ex) {
    memset(ex, 0, sizeof(*ex));
    const DWORD* rs = state.renderStates;
    for (unsigned i = 0; i < 8; i++) {
        const DWORD* ts = state.stageStates[i];
        ex->bumpMat[i][0] = AsFloat(ts[D3DTSS_BUMPENVMAT00]);
        ex->bumpMat[i][1] = AsFloat(ts[D3DTSS_BUMPENVMAT01]);
        ex->bumpMat[i][2] = AsFloat(ts[D3DTSS_BUMPENVMAT10]);
        ex->bumpMat[i][3] = AsFloat(ts[D3DTSS_BUMPENVMAT11]);
        ex->bumpLum[i][0] = AsFloat(ts[D3DTSS_BUMPENVLSCALE]);
        ex->bumpLum[i][1] = AsFloat(ts[D3DTSS_BUMPENVLOFFSET]);
        if (ts[D3DTSS_TEXTURETRANSFORMFLAGS] & D3DTTFF_PROJECTED) {
            ex->misc[2] |= 1u << i;
        }
    }
    if (rs[D3DRS_FOGENABLE]) {
        ex->fogColor[0] = ((rs[D3DRS_FOGCOLOR] >> 16) & 0xff) / 255.0f;
        ex->fogColor[1] = ((rs[D3DRS_FOGCOLOR] >> 8) & 0xff) / 255.0f;
        ex->fogColor[2] = (rs[D3DRS_FOGCOLOR] & 0xff) / 255.0f;
        ex->fogParams[0] = AsFloat(rs[D3DRS_FOGSTART]);
        ex->fogParams[1] = AsFloat(rs[D3DRS_FOGEND]);
        ex->fogParams[2] = AsFloat(rs[D3DRS_FOGDENSITY]);
        // D3DFOG_NONE / EXP / EXP2 / LINEAR table mode; with none, the vertex shader's fog output is the factor.
        static const float modes[4] = {1.0f, 2.0f, 3.0f, 4.0f};
        ex->fogParams[3] = modes[rs[D3DRS_FOGTABLEMODE] & 3];
        // Table fog by z (the depth buffer's value) or by w (the view distance): w for a vertex shader and for
        // pre-transformed vertices, z for the fixed-function pipeline with an orthographic-like projection (the same
        // rule as the fixed-function pixel fog in ff_state.cpp and DXVK's UpdateFog).
        bool useZ = false;
        if (!programmableVertex && !positionT) {
            const D3DMATRIX& p = state.transforms[TransformSlot(D3DTS_PROJECTION)];
            if (p._33 == 0.0f || p._33 == p._34) {
                useZ = true;
            } else {
                float wNear = p._44 - p._43 / p._33 * p._34;
                float wFar = (p._44 - p._43) / (p._33 - p._34) * p._34 + p._44;
                useZ = wNear == 1.0f && wFar == 1.0f;
            }
        }
        ex->misc[3] = useZ ? 1u : 0u;
    }
    if (rs[D3DRS_ALPHATESTENABLE]) {
        ex->misc[0] = rs[D3DRS_ALPHAFUNC];
        ex->misc[1] = rs[D3DRS_ALPHAREF] & 0xff;
    }
}

}  // namespace

gl::Texture* D3D9Device::GpuOf(IDirect3DSurface9* surface) {
    return surface != nullptr ? AsSurface(surface)->Gpu() : nullptr;
}

// Fills `c` from the device state for the draw; false if there is nothing to draw (or it is not supported yet).
bool D3D9Device::BuildDraw(gl::DrawCall* c, D3DPRIMITIVETYPE type, UINT primitives, const UINT* streamStride) {
    memset(c, 0, sizeof(*c));
    c->color = GpuOf(m_renderTarget);
    c->depth = GpuOf(m_depthTarget);
    if (c->color == nullptr) {
        return false;
    }
    c->primitive = (uint8_t)type;
    c->vertexCount = VertexCountOf(type, primitives);

    // Vertex format.
    VertexFlags flags;
    if (m_state.declaration != nullptr) {
        VertexDeclaration* declaration = static_cast<VertexDeclaration*>(m_state.declaration);
        c->layout = declaration->Layout();
        flags = declaration->Flags();
    } else if (m_state.fvf == 0 || !LayoutFromFVF(m_state.fvf, &c->layout, &flags)) {
        Unimplemented("draw with no vertex format");
        return false;
    }
    UINT strides[gl::kMaxStreams] = {};
    for (unsigned s = 0; s < gl::kMaxStreams; s++) {
        strides[s] = streamStride != nullptr && s == 0 ? *streamStride : m_state.streams[s].stride;
    }
    if (streamStride == nullptr && m_state.declaration == nullptr) {
        strides[0] = strides[0] != 0 ? strides[0] : FVFStride(m_state.fvf);
    }
    FinishLayout(&c->layout, strides);

    // Translated shaders. A vertex shader set while the vertices are pre-transformed is ignored, as before.
    VertexShader* vertexShader = m_state.vertexShader != nullptr && !flags.positionT
                                     ? static_cast<VertexShader*>(m_state.vertexShader) : nullptr;
    PixelShader* pixelShader = m_state.pixelShader != nullptr ? static_cast<PixelShader*>(m_state.pixelShader) : nullptr;
    if ((vertexShader != nullptr && vertexShader->Gpu() == nullptr) || (pixelShader != nullptr && pixelShader->Gpu() == nullptr)) {
        Unimplemented("draw with a shader that failed to translate or compile");
        return false;
    }
    if (pixelShader != nullptr && SkippedPixelShader() != 0 && pixelShader->Hash() == SkippedPixelShader()) {
        return false;
    }
    if (vertexShader != nullptr) {
        // Attribute n is the shader's input register vn.
        const D3DVERTEXELEMENT9* elements = m_state.declaration != nullptr
            ? static_cast<VertexDeclaration*>(m_state.declaration)->Elements().data() : nullptr;
        gl::VertexLayout fixed = c->layout;
        unsigned missing = LayoutForShader(elements, fixed, vertexShader->Info().inputs, &c->layout);
        if (missing != 0) {
            if (FeatureCensus()) {
                Used("vertex shader input register missing from the vertex format (reads zeros)");
            }
        }
        FinishLayout(&c->layout, strides);
        c->vs = vertexShader->Gpu();
        c->vsId = gl::ShaderId(c->vs);
        c->vsConstants = &m_state.vertexConstants[0][0];
        if (vertexShader->Info().relativeConstants && !vertexShader->Info().defs.empty()) {
            // c[a0 + n] can read a constant the shader def'd: those have to be in the buffer.
            memcpy(m_vsScratch, m_state.vertexConstants, sizeof(m_vsScratch));
            for (const Sm1Def& def : vertexShader->Info().defs) {
                if (def.reg < kVertexConstants) memcpy(m_vsScratch[def.reg], def.value, sizeof(def.value));
            }
            c->vsConstants = &m_vsScratch[0][0];
        }
        const D3DVIEWPORT9& vp = m_state.viewport;
        c->vsExtra.halfPixel[0] = 1.0f / (vp.Width ? (float)vp.Width : 1.0f);
        c->vsExtra.halfPixel[1] = 1.0f / (vp.Height ? (float)vp.Height : 1.0f);
        float size;
        memcpy(&size, &m_state.renderStates[D3DRS_POINTSIZE], sizeof(size));
        float minSize, maxSize;
        memcpy(&minSize, &m_state.renderStates[D3DRS_POINTSIZE_MIN], sizeof(minSize));
        memcpy(&maxSize, &m_state.renderStates[D3DRS_POINTSIZE_MAX], sizeof(maxSize));
        c->vsExtra.pointSize = std::max(minSize, std::min(maxSize > 0.0f ? maxSize : 256.0f, size));
    }

    // Streams (UP draws fill stream 0 themselves).
    if (streamStride == nullptr) {
        for (unsigned s = 0; s < gl::kMaxStreams; s++) {
            if (m_state.streams[s].buffer != nullptr) {
                c->streams[s].buffer = static_cast<VertexBuffer*>(m_state.streams[s].buffer)->Gpu();
                c->streams[s].offset = m_state.streams[s].offset;
            }
        }
    }

    // Textures: the stages the combiners can read, uploaded now.
    unsigned bound = 0;
    for (unsigned i = 0; i < kTextureStages; i++) {
        IDirect3DBaseTexture9* base = m_state.textures[i];
        if (base == nullptr || base->GetType() != D3DRTYPE_TEXTURE) {
            continue;
        }
        c->textures[i] = AsTexture(base)->Gpu();
        if (c->textures[i] != nullptr) {
            bound |= 1u << i;
        }
        const DWORD* ss = m_state.samplerStates[i];
        gl::SamplerDesc& sampler = c->samplers[i];
        sampler.minFilter = (uint8_t)ss[D3DSAMP_MINFILTER];
        sampler.magFilter = (uint8_t)ss[D3DSAMP_MAGFILTER];
        sampler.mipFilter = (uint8_t)ss[D3DSAMP_MIPFILTER];
        sampler.addressU = (uint8_t)ss[D3DSAMP_ADDRESSU];
        sampler.addressV = (uint8_t)ss[D3DSAMP_ADDRESSV];
        sampler.maxAnisotropy = (uint8_t)std::min<DWORD>(ss[D3DSAMP_MAXANISOTROPY], 16);
        sampler.maxMipLevel = (uint8_t)std::min<DWORD>(ss[D3DSAMP_MAXMIPLEVEL], 15);
        sampler.borderColor = ss[D3DSAMP_BORDERCOLOR];
    }

    FFBuild build;
    // A translated stage reads neither the fixed-function key nor its constants: only what a fixed-function stage uses is built.
    BuildFFKey(m_state, flags, bound, &c->key, &build, vertexShader == nullptr, pixelShader == nullptr);
    // The pixel stage's variant selector: the chain's length, whether or not a translated pixel shader replaces it.
    c->ffStages = (uint8_t)build.activeStages;
    if (vertexShader == nullptr || pixelShader == nullptr) {
        BuildFFConstants(m_state, flags, &c->constants);
    }
    // Stages that do not run need no texture bound (a translated pixel shader samples whichever stages it likes).
    if (pixelShader == nullptr) {
        for (unsigned i = build.activeStages; i < kTextureStages; i++) {
            c->textures[i] = nullptr;
        }
    } else {
        c->ps = pixelShader->Gpu();
        c->psId = gl::ShaderId(c->ps);
        c->psConstants = &m_state.pixelConstants[0][0];
        FillPixelExtra(m_state, vertexShader != nullptr, flags.positionT, &c->psExtra);
        c->psSpec = Sm1PixelSpec(c->psExtra, gl::ShaderCoordMask(c->ps));
        if (Trace()) {
            const DWORD* trs = m_state.renderStates;
            TraceEvent("draw with ps %016llx", (unsigned long long)pixelShader->Hash());
            TraceEvent("ps draw fog: FOGENABLE %u FOGTABLEMODE %u FOGVERTEXMODE %u (ps %016llx)", trs[D3DRS_FOGENABLE] != 0,
                       trs[D3DRS_FOGTABLEMODE], trs[D3DRS_FOGVERTEXMODE], (unsigned long long)pixelShader->Hash());
        }
    }
    if (build.bumpUnimplemented && pixelShader == nullptr) {
        Unimplemented("fixed-function BUMPENVMAP combiner (not implemented: the caps do not report it)");
    }
    if (build.tweenUnimplemented && vertexShader == nullptr) {
        Unimplemented("vertex tweening");
    }

    // Render state.
    const DWORD* rs = m_state.renderStates;
    gl::BlendState& blend = c->blend;
    blend.enable = rs[D3DRS_ALPHABLENDENABLE] != 0;
    blend.srcColor = (uint8_t)rs[D3DRS_SRCBLEND];
    blend.dstColor = (uint8_t)rs[D3DRS_DESTBLEND];
    blend.opColor = (uint8_t)rs[D3DRS_BLENDOP];
    if (rs[D3DRS_SEPARATEALPHABLENDENABLE]) {
        blend.srcAlpha = (uint8_t)rs[D3DRS_SRCBLENDALPHA];
        blend.dstAlpha = (uint8_t)rs[D3DRS_DESTBLENDALPHA];
        blend.opAlpha = (uint8_t)rs[D3DRS_BLENDOPALPHA];
    } else {
        blend.srcAlpha = blend.srcColor;
        blend.dstAlpha = blend.dstColor;
        blend.opAlpha = blend.opColor;
    }
    blend.writeMask = (uint8_t)(rs[D3DRS_COLORWRITEENABLE] & 0xf);
    blend.factor = rs[D3DRS_BLENDFACTOR];

    gl::DepthStencilState& ds = c->depthStencil;
    ds.depthEnable = rs[D3DRS_ZENABLE] != 0;
    ds.depthWrite = rs[D3DRS_ZWRITEENABLE] != 0;
    ds.depthFunc = (uint8_t)rs[D3DRS_ZFUNC];
    ds.stencilEnable = rs[D3DRS_STENCILENABLE] != 0;
    ds.stencilFunc = (uint8_t)rs[D3DRS_STENCILFUNC];
    ds.stencilFail = (uint8_t)rs[D3DRS_STENCILFAIL];
    ds.stencilZFail = (uint8_t)rs[D3DRS_STENCILZFAIL];
    ds.stencilPass = (uint8_t)rs[D3DRS_STENCILPASS];
    ds.stencilMask = (uint8_t)rs[D3DRS_STENCILMASK];
    ds.stencilWriteMask = (uint8_t)rs[D3DRS_STENCILWRITEMASK];
    ds.twoSided = rs[D3DRS_TWOSIDEDSTENCILMODE] != 0;
    ds.ccwFunc = (uint8_t)rs[D3DRS_CCW_STENCILFUNC];
    ds.ccwFail = (uint8_t)rs[D3DRS_CCW_STENCILFAIL];
    ds.ccwZFail = (uint8_t)rs[D3DRS_CCW_STENCILZFAIL];
    ds.ccwPass = (uint8_t)rs[D3DRS_CCW_STENCILPASS];
    c->stencilRef = (uint8_t)rs[D3DRS_STENCILREF];
    c->cull = (uint8_t)rs[D3DRS_CULLMODE];
    c->wireframe = rs[D3DRS_FILLMODE] == D3DFILL_WIREFRAME;
    c->scissorEnable = rs[D3DRS_SCISSORTESTENABLE] != 0;
    c->scissor[0] = m_state.scissor.left;
    c->scissor[1] = m_state.scissor.top;
    c->scissor[2] = m_state.scissor.right;
    c->scissor[3] = m_state.scissor.bottom;
    const D3DVIEWPORT9& vp = m_state.viewport;
    c->viewport[0] = (float)vp.X;
    c->viewport[1] = (float)vp.Y;
    c->viewport[2] = (float)vp.Width;
    c->viewport[3] = (float)vp.Height;
    c->viewport[4] = vp.MinZ;
    c->viewport[5] = vp.MaxZ;
    memcpy(&c->depthBias, &rs[D3DRS_DEPTHBIAS], sizeof(float));
    memcpy(&c->slopeScaleDepthBias, &rs[D3DRS_SLOPESCALEDEPTHBIAS], sizeof(float));
    if (FeatureCensus()) {
        CensusDraw(m_state, flags, build);
    }
    if (Tracing()) {
        // The throttle: the first kTraceWindow draws are logged as they come (a scene's startup structure), after
        // that only draws whose signature -- everything but the frame number -- has not been seen, so a still scene
        // stays quiet instead of flooding logcat. The frame number is the GL side's presented count, so these lines
        // interleave with the "present N" heartbeats.
        constexpr uint64_t kTraceWindow = 1200;
        constexpr size_t kTraceSignatures = 4096;
        static uint64_t window = 0;
        static std::set<std::string> seen;
        static bool capped = false;
        char detail[640];
        snprintf(detail, sizeof(detail),
                 "draw prim %d count %u fvf %08x decl %d posT %d stages %u ztest %d blend %d src %d dst %d cull %d"
                 " vs %d/%u ps %d/%u rt %p %ux%u vp %.0f,%.0f %.0fx%.0f",
                 (int)type, c->vertexCount, (unsigned)m_state.fvf, m_state.declaration != nullptr, flags.positionT,
                 build.activeStages, (int)ds.depthEnable, (int)blend.enable, blend.srcColor, blend.dstColor, c->cull,
                 c->vs != nullptr, c->vsId, c->ps != nullptr, c->psId, (const void*)m_renderTarget,
                 m_renderTarget != nullptr ? AsSurface(m_renderTarget)->Desc().Width : 0,
                 m_renderTarget != nullptr ? AsSurface(m_renderTarget)->Desc().Height : 0, c->viewport[0],
                 c->viewport[1], c->viewport[2], c->viewport[3]);
        for (unsigned i = 0; i < kTextureStages; i++) {
            if (c->textures[i] == nullptr) {
                continue;
            }
            D3DSURFACE_DESC level;
            size_t used = strlen(detail);
            if (AsTexture(m_state.textures[i])->GetLevelDesc(0, &level) == D3D_OK) {
                snprintf(detail + used, sizeof(detail) - used, " tex%d %p %ux%u fmt%x", i, (const void*)c->textures[i],
                         level.Width, level.Height, (unsigned)level.Format);
            } else {
                snprintf(detail + used, sizeof(detail) - used, " tex%d %p ?", i, (const void*)c->textures[i]);
            }
        }
        std::string signature(detail);
        if (window < kTraceWindow || (seen.count(signature) == 0 && seen.size() < kTraceSignatures)) {
            if (window >= kTraceWindow) {
                seen.insert(signature);
            } else {
                window++;
            }
            char line[600];
            snprintf(line, sizeof(line), "f%llu %s", (unsigned long long)gl::FramesPresented(m_gles), detail);
            Log("%s", line);
        } else if (!capped && seen.size() >= kTraceSignatures) {
            capped = true;
            Log("trace: %zu draw signatures seen, no more logged", kTraceSignatures);
        }
    }
    return c->vertexCount != 0;
}

HRESULT D3D9Device::DrawPrimitive(D3DPRIMITIVETYPE type, UINT startVertex, UINT primitives) {
    gl::DrawCall draw;
    if (BuildDraw(&draw, type, primitives, nullptr)) {
        draw.vertexStart = startVertex;
        gl::Draw(m_gles, draw);
        m_drawCalls++;
    }
    return D3D_OK;
}

HRESULT D3D9Device::DrawIndexedPrimitive(D3DPRIMITIVETYPE type, INT baseVertex, UINT, UINT, UINT startIndex,
                                         UINT primitives) {
    if (m_state.indices == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    gl::DrawCall draw;
    if (BuildDraw(&draw, type, primitives, nullptr)) {
        IndexBuffer* indices = static_cast<IndexBuffer*>(m_state.indices);
        draw.indexed = true;
        draw.indexBuffer = indices->Gpu();
        draw.index32 = indices->Is32();
        draw.indexStart = startIndex;
        draw.baseVertex = baseVertex;
        gl::Draw(m_gles, draw);
        m_drawCalls++;
    }
    return D3D_OK;
}

HRESULT D3D9Device::DrawPrimitiveUP(D3DPRIMITIVETYPE type, UINT primitives, const void* data, UINT stride) {
    gl::DrawCall draw;
    if (data != nullptr && BuildDraw(&draw, type, primitives, &stride)) {
        draw.streams[0].data = data;
        draw.streams[0].dataSize = draw.vertexCount * stride;
        gl::Draw(m_gles, draw);
        m_drawCalls++;
    }
    Drop(m_state.streams[0].buffer);
    return D3D_OK;
}

HRESULT D3D9Device::DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE type, UINT minVertex, UINT vertexCount, UINT primitives,
                                           const void* indexData, D3DFORMAT indexFormat, const void* data, UINT stride) {
    gl::DrawCall draw;
    if (data != nullptr && indexData != nullptr && BuildDraw(&draw, type, primitives, &stride)) {
        draw.indexed = true;
        draw.index32 = indexFormat == D3DFMT_INDEX32;
        draw.indexData = indexData;
        draw.indexDataSize = draw.vertexCount * (draw.index32 ? 4 : 2);
        draw.streams[0].data = data;
        draw.streams[0].dataSize = (minVertex + vertexCount) * stride;
        gl::Draw(m_gles, draw);
        m_drawCalls++;
    }
    Drop(m_state.streams[0].buffer);
    Drop(m_state.indices);
    return D3D_OK;
}

HRESULT D3D9Device::Clear(DWORD rectCount, const D3DRECT* rects, DWORD flags, D3DCOLOR color, float z, DWORD stencil) {
    if (m_renderTarget == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    const D3DSURFACE_DESC& target = AsSurface(m_renderTarget)->Desc();
    // Clear is limited to the viewport, and to the scissor rectangle when that test is on.
    int32_t bounds[4] = {(int32_t)m_state.viewport.X, (int32_t)m_state.viewport.Y,
                         (int32_t)(m_state.viewport.X + m_state.viewport.Width),
                         (int32_t)(m_state.viewport.Y + m_state.viewport.Height)};
    if (m_state.renderStates[D3DRS_SCISSORTESTENABLE]) {
        bounds[0] = std::max(bounds[0], (int32_t)m_state.scissor.left);
        bounds[1] = std::max(bounds[1], (int32_t)m_state.scissor.top);
        bounds[2] = std::min(bounds[2], (int32_t)m_state.scissor.right);
        bounds[3] = std::min(bounds[3], (int32_t)m_state.scissor.bottom);
    }
    bounds[0] = std::max(bounds[0], 0);
    bounds[1] = std::max(bounds[1], 0);
    bounds[2] = std::min(bounds[2], (int32_t)target.Width);
    bounds[3] = std::min(bounds[3], (int32_t)target.Height);
    std::vector<int32_t> list;
    static_assert(sizeof(D3DRECT) == 4 * sizeof(int32_t), "D3DRECT is x1, y1, x2, y2");
    if (rects == nullptr || rectCount == 0) {
        list.assign(bounds, bounds + 4);
    } else {
        for (DWORD i = 0; i < rectCount; i++) {
            int32_t r[4] = {std::max(bounds[0], (int32_t)rects[i].x1), std::max(bounds[1], (int32_t)rects[i].y1),
                            std::min(bounds[2], (int32_t)rects[i].x2), std::min(bounds[3], (int32_t)rects[i].y2)};
            if (r[2] > r[0] && r[3] > r[1]) {
                list.insert(list.end(), r, r + 4);
            }
        }
        if (list.empty()) {
            return D3D_OK;
        }
    }
    // One rectangle covering the target is a plain clear.
    // A depth surface larger than the target (Direct3D allows it) is cleared only where the target is: that is a quad.
    bool depthLarger = false;
    if (m_depthTarget != nullptr && (flags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL))) {
        const D3DSURFACE_DESC& depthDesc = AsSurface(m_depthTarget)->Desc();
        depthLarger = depthDesc.Width > target.Width || depthDesc.Height > target.Height;
    }
    bool full = !depthLarger && list.size() == 4 && list[0] <= 0 && list[1] <= 0 && list[2] >= (int32_t)target.Width &&
                list[3] >= (int32_t)target.Height;
    unsigned mtlFlags = ((flags & D3DCLEAR_TARGET) ? gl::kClearTarget : 0) | ((flags & D3DCLEAR_ZBUFFER) ? gl::kClearZ : 0) |
                        ((flags & D3DCLEAR_STENCIL) ? gl::kClearStencil : 0);
    if (m_renderTarget == m_backBuffer && (flags & D3DCLEAR_TARGET) && color != m_lastClearColor &&
        m_clearColorsLogged++ < 8) {
        Log("Clear target colour %08x (%u rects)", (unsigned)color, rects != nullptr ? (unsigned)rectCount : 0u);
    }
    if (m_renderTarget == m_backBuffer && (flags & D3DCLEAR_TARGET)) {
        // One-shot: the first clears of the back buffer with the rects and state they are bounded by -- a clear that
        // does not cover the whole target (a stale viewport or scissor) is told apart from the draws themselves.
        static unsigned clearLogs = 0;
        if (clearLogs < 6) {
            clearLogs++;
            Log("clear backbuffer %u: bounds %d,%d-%d,%d target %ux%u vp %u,%u %ux%u scissor %s %d,%d-%d,%d rects %u",
                clearLogs, bounds[0], bounds[1], bounds[2], bounds[3], target.Width, target.Height,
                (unsigned)m_state.viewport.X, (unsigned)m_state.viewport.Y, (unsigned)m_state.viewport.Width,
                (unsigned)m_state.viewport.Height, m_state.renderStates[D3DRS_SCISSORTESTENABLE] ? "on" : "off",
                (int)m_state.scissor.left, (int)m_state.scissor.top, (int)m_state.scissor.right,
                (int)m_state.scissor.bottom, rects != nullptr ? (unsigned)rectCount : 0u);
        }
    }
    // The Z-clear probe (PIRATES_ZCLEARDBG, the /zcleardbg cmdline line): at the shipwright the dock's wood draws
    // over the interface panel (2026-12-23) -- near world depth surviving into the interface pass means the
    // interface camera's Z clear after EndPaint never lands. Every Clear says what it is, which depth target it
    // would clear (none, the auto one, or something else left behind by a render-target switch) and what bounds
    // it; the first few in full, then one every so often so a long menu session stays readable. Inert otherwise.
    static const bool zClearProbe = getenv("PIRATES_ZCLEARDBG") != nullptr;
    if (zClearProbe) {
        static unsigned remaining = 20;
        static unsigned calls = 0;
        calls++;
        if (remaining > 0 || calls % 128 == 0) {
            if (remaining > 0) {
                remaining--;
            }
            char depth[48];
            if (m_depthTarget == nullptr) {
                snprintf(depth, sizeof(depth), "none");
            } else if (m_depthTarget == (IDirect3DSurface9*)m_depthStencil) {
                snprintf(depth, sizeof(depth), "auto");
            } else {
                const D3DSURFACE_DESC& dd = AsSurface(m_depthTarget)->Desc();
                snprintf(depth, sizeof(depth), "other %ux%u fmt %u", (unsigned)dd.Width, (unsigned)dd.Height,
                         (unsigned)dd.Format);
            }
            Log("zclear #%u: flags %04x z %.2f stencil %u | rt %s %ux%u | depth %s | vp %u,%u %ux%u | scissor %s "
                "%ld,%ld-%ld,%ld | bounds %d,%d-%d,%d | Z %u func %u write %u",
                calls, (unsigned)flags, z, (unsigned)stencil, m_renderTarget == m_backBuffer ? "back" : "rt",
                (unsigned)target.Width, (unsigned)target.Height, depth, (unsigned)m_state.viewport.X,
                (unsigned)m_state.viewport.Y, (unsigned)m_state.viewport.Width, (unsigned)m_state.viewport.Height,
                m_state.renderStates[D3DRS_SCISSORTESTENABLE] ? "on" : "off", (long)m_state.scissor.left,
                (long)m_state.scissor.top, (long)m_state.scissor.right, (long)m_state.scissor.bottom, bounds[0],
                bounds[1], bounds[2], bounds[3], (unsigned)m_state.renderStates[D3DRS_ZENABLE],
                (unsigned)m_state.renderStates[D3DRS_ZFUNC], (unsigned)m_state.renderStates[D3DRS_ZWRITEENABLE]);
        }
    }

    m_lastClearColor = color;
    gl::Clear(m_gles, GpuOf(m_renderTarget), GpuOf(m_depthTarget), mtlFlags, color, z, stencil,
               full ? nullptr : list.data(), full ? 0 : (unsigned)(list.size() / 4));
    return D3D_OK;
}

HRESULT D3D9Device::UpdateSurface(IDirect3DSurface9* source, const RECT* sourceRect, IDirect3DSurface9* destination,
                                  const POINT* destinationPoint) {
    if (source == nullptr || destination == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    Surface* from = AsSurface(source);
    Surface* to = AsSurface(destination);
    const D3DSURFACE_DESC& fd = from->Desc();
    if (fd.Format != to->Desc().Format) {
        return D3DERR_INVALIDCALL;
    }
    const FormatInfo* format = FindFormat(fd.Format);
    UINT pitch = 0;
    const uint8_t* bits = from->ShadowBits(&pitch);
    if (format == nullptr || bits == nullptr) {
        Unimplemented("UpdateSurface (source has no CPU copy)");
        return D3DERR_INVALIDCALL;
    }
    RECT rect = sourceRect != nullptr ? *sourceRect : RECT{0, 0, (LONG)fd.Width, (LONG)fd.Height};
    POINT at = destinationPoint != nullptr ? *destinationPoint : POINT{0, 0};
    RECT target = {at.x, at.y, at.x + (rect.right - rect.left), at.y + (rect.bottom - rect.top)};
    UINT block = format->blockSize;
    const uint8_t* rows = bits + (size_t)(rect.top / block) * pitch + (size_t)(rect.left / block) * format->blockBytes;
    to->UpdateRect(target, rows, pitch);
    return D3D_OK;
}

HRESULT D3D9Device::UpdateTexture(IDirect3DBaseTexture9* source, IDirect3DBaseTexture9* destination) {
    if (source == nullptr || destination == nullptr || source->GetType() != D3DRTYPE_TEXTURE ||
        destination->GetType() != D3DRTYPE_TEXTURE) {
        return D3DERR_INVALIDCALL;
    }
    Texture* from = AsTexture(source);
    Texture* to = AsTexture(destination);
    for (DWORD level = 0; level < to->GetLevelCount(); level++) {
        D3DSURFACE_DESC target;
        to->GetLevelDesc(level, &target);
        for (DWORD sourceLevel = 0; sourceLevel < from->GetLevelCount(); sourceLevel++) {
            D3DSURFACE_DESC candidate;
            from->GetLevelDesc(sourceLevel, &candidate);
            UINT pitch = 0;
            const uint8_t* bits = from->ShadowBits(sourceLevel, &pitch);
            if (candidate.Width == target.Width && candidate.Height == target.Height &&
                candidate.Format == target.Format && bits != nullptr) {
                RECT whole = {0, 0, (LONG)target.Width, (LONG)target.Height};
                to->UpdateLevelRect(level, whole, bits, pitch);
                break;
            }
        }
    }
    return D3D_OK;
}

HRESULT D3D9Device::GetRenderTargetData(IDirect3DSurface9* renderTarget, IDirect3DSurface9* destination) {
    if (renderTarget == nullptr || destination == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    Surface* from = AsSurface(renderTarget);
    D3DSURFACE_DESC to;
    D3DLOCKED_RECT locked;
    const D3DSURFACE_DESC& fd = from->Desc();
    if (FAILED(destination->GetDesc(&to)) || to.Width != fd.Width || to.Height != fd.Height || to.Format != fd.Format) {
        return D3DERR_INVALIDCALL;
    }
    gl::Texture* gpu = from->Gpu();
    if (gpu == nullptr || FAILED(destination->LockRect(&locked, nullptr, 0))) {
        return D3DERR_INVALIDCALL;
    }
    bool ok = gl::TextureReadback(m_gles, gpu, from->Level(), locked.pBits, (unsigned)locked.Pitch);
    destination->UnlockRect();
    return ok ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT D3D9Device::StretchRect(IDirect3DSurface9* source, const RECT* sourceRect, IDirect3DSurface9* destination,
                                const RECT* destinationRect, D3DTEXTUREFILTERTYPE filter) {
    if (source == nullptr || destination == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    gl::Texture* from = GpuOf(source);
    gl::Texture* to = GpuOf(destination);
    if (from == nullptr || to == nullptr) {
        return D3DERR_INVALIDCALL;
    }
    if (Tracing()) {
        const D3DSURFACE_DESC& fd = AsSurface(source)->Desc();
        const D3DSURFACE_DESC& td = AsSurface(destination)->Desc();
        Log("stretchrect src %p %ux%u fmt%x dst %p %ux%u fmt%x srcrect %d,%d-%d,%d dstrect %d,%d-%d,%d filter %d",
            (const void*)source, fd.Width, fd.Height, (unsigned)fd.Format, (const void*)destination, td.Width,
            td.Height, (unsigned)td.Format, sourceRect ? sourceRect->left : 0, sourceRect ? sourceRect->top : 0,
            sourceRect ? sourceRect->right : (int)fd.Width, sourceRect ? sourceRect->bottom : (int)fd.Height,
            destinationRect ? destinationRect->left : 0, destinationRect ? destinationRect->top : 0,
            destinationRect ? destinationRect->right : (int)td.Width,
            destinationRect ? destinationRect->bottom : (int)td.Height, (int)filter);
    }
    // Debugging: PIRATES_D3D9GLES_DUMP_STRETCH=<dir> writes each StretchRect source that has a CPU copy (the movie's
    // frame) as <dir>/s<n>.raw (width, height, pitch as 3 ints, then the rows) and logs the call.
    static const char* dumpDir = getenv("PIRATES_D3D9GLES_DUMP_STRETCH");
    if (dumpDir != nullptr) {
        static unsigned count = 0;
        UINT pitch = 0;
        Surface* surface = AsSurface(source);
        const uint8_t* bits = surface->ShadowBits(&pitch);
        const D3DSURFACE_DESC& sd = surface->Desc();
        Log("stretch %u: %ux%u fmt %d filter %d src %s dst %s", count, sd.Width, sd.Height, (int)sd.Format, (int)filter,
            sourceRect ? "rect" : "all", destinationRect ? "rect" : "all");
        if (bits != nullptr) {
            std::string path = std::string(dumpDir) + "/s" + std::to_string(100000 + count) + ".raw";
            int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd >= 0) {
                uint32_t head[3] = {sd.Width, sd.Height, pitch};
                (void)!write(fd, head, sizeof(head));
                (void)!write(fd, bits, (size_t)pitch * sd.Height);
                close(fd);
            }
        }
        count++;
    }
    int32_t s[4], t[4];
    if (sourceRect != nullptr) {
        s[0] = sourceRect->left; s[1] = sourceRect->top; s[2] = sourceRect->right; s[3] = sourceRect->bottom;
    }
    if (destinationRect != nullptr) {
        t[0] = destinationRect->left; t[1] = destinationRect->top; t[2] = destinationRect->right; t[3] = destinationRect->bottom;
    }
    bool ok = gl::StretchRect(m_gles, from, sourceRect != nullptr ? s : nullptr, to,
                               destinationRect != nullptr ? t : nullptr, filter == D3DTEXF_LINEAR);
    return ok ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT D3D9Device::ColorFill(IDirect3DSurface9* surface, const RECT* rect, D3DCOLOR color) {
    gl::Texture* gpu = surface != nullptr ? GpuOf(surface) : nullptr;
    if (gpu == nullptr) {
        Unimplemented("ColorFill (not a GPU surface)");
        return D3D_OK;
    }
    int32_t r[4];
    if (rect != nullptr) {
        r[0] = rect->left; r[1] = rect->top; r[2] = rect->right; r[3] = rect->bottom;
    }
    gl::Clear(m_gles, gpu, nullptr, gl::kClearTarget, color, 0.0f, 0, rect != nullptr ? r : nullptr, rect != nullptr ? 1 : 0);
    return D3D_OK;
}

}  // namespace d3d9gles
