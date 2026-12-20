// Follows DXVK's fixed-function state (d3d9_device.cpp UpdateFixedFunctionVS/PS, zlib licence; see LICENSES.md).
#include "ff_state.h"

#include <cfloat>
#include <cmath>

namespace d3d9gles {

namespace {

// DXVK packs the argument modifiers one bit to the right of Direct3D's: the selector in bits 0-2.
uint32_t PackArg(DWORD arg) {
    uint32_t packed = arg & 7u;
    if (arg & D3DTA_COMPLEMENT) packed |= 8u;
    if (arg & D3DTA_ALPHAREPLICATE) packed |= 16u;
    return packed;
}

// Which of arg0..2 an operation reads (bit 0 arg0, 1 arg1, 2 arg2).
unsigned ArgMask(DWORD op) {
    switch (op) {
        case D3DTOP_DISABLE:
        case D3DTOP_BUMPENVMAP:
        case D3DTOP_BUMPENVMAPLUMINANCE: return 0;
        case D3DTOP_SELECTARG1:
        case D3DTOP_PREMODULATE: return 2;
        case D3DTOP_SELECTARG2: return 4;
        case D3DTOP_MULTIPLYADD:
        case D3DTOP_LERP: return 7;
        default: return 6;
    }
}

float AsFloat(DWORD bits) {
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

void Color(DWORD argb, ffvec4* out) {
    out->v[0] = ((argb >> 16) & 0xff) / 255.0f;
    out->v[1] = ((argb >> 8) & 0xff) / 255.0f;
    out->v[2] = (argb & 0xff) / 255.0f;
    out->v[3] = ((argb >> 24) & 0xff) / 255.0f;
}

void CopyMatrix(const D3DMATRIX& matrix, ffmat4* out) {
    memcpy(out->m, &matrix, sizeof(out->m));
}

}  // namespace

D3DMATRIX MultiplyMatrices(const D3DMATRIX& a, const D3DMATRIX& b) {
    D3DMATRIX result;
    const float* x = &a._11;
    const float* y = &b._11;
    float* r = &result._11;
    for (int row = 0; row < 4; row++) {
        for (int column = 0; column < 4; column++) {
            r[row * 4 + column] = x[row * 4] * y[column] + x[row * 4 + 1] * y[4 + column] +
                                  x[row * 4 + 2] * y[8 + column] + x[row * 4 + 3] * y[12 + column];
        }
    }
    return result;
}

bool InvertMatrix(const D3DMATRIX& in, D3DMATRIX* out) {
    const float* m = &in._11;
    float inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    float* r = &out->_11;
    if (det == 0.0f || !std::isfinite(det)) {
        memset(out, 0, sizeof(*out));
        out->_11 = out->_22 = out->_33 = out->_44 = 1.0f;
        return false;
    }
    float scale = 1.0f / det;
    for (int i = 0; i < 16; i++) {
        r[i] = inv[i] * scale;
    }
    return true;
}

uint64_t HashKey(const FFKey& key, bool vertexSide) {
    uint64_t hash = 1469598103934665603ull ^ (vertexSide ? 1 : 2);
    unsigned count = vertexSide ? FF_VS_WORDS : FF_PS_WORDS;
    const uint32_t* words = vertexSide ? key.vs : key.ps;
    for (unsigned i = 0; i < count; i++) {
        hash ^= words[i];
        hash *= 1099511628211ull;
    }
    return hash;
}

void BuildFFKey(const DeviceState& state, const VertexFlags& vertex, unsigned textureBound, FFKey* key,
                FFBuild* build, bool vertexHalf, bool pixelHalf) {
    memset(key, 0, sizeof(*key));
    memset(build, 0, sizeof(*build));
    const DWORD* rs = state.renderStates;

    // ---- the stages that run (the chain ends at the first disabled one)
    unsigned active = 0;
    for (unsigned i = 0; i < kFFStages; i++) {
        const DWORD* data = state.stageStates[i];
        DWORD colorOp = data[D3DTSS_COLOROP];
        if (colorOp == D3DTOP_DISABLE) {
            break;
        }
        // A stage whose colour combiner reads TEXTURE with no texture bound ends the chain (and so do the later ones).
        if (!(textureBound & (1u << i))) {
            unsigned mask = ArgMask(colorOp);
            DWORD a0 = ((mask & 1) ? data[D3DTSS_COLORARG0] : D3DTA_CURRENT) & D3DTA_SELECTMASK;
            DWORD a1 = ((mask & 2) ? data[D3DTSS_COLORARG1] : D3DTA_CURRENT) & D3DTA_SELECTMASK;
            DWORD a2 = ((mask & 4) ? data[D3DTSS_COLORARG2] : D3DTA_CURRENT) & D3DTA_SELECTMASK;
            if (a0 == D3DTA_TEXTURE || a1 == D3DTA_TEXTURE || a2 == D3DTA_TEXTURE) {
                break;
            }
        }
        active++;
    }
    build->activeStages = active;

    const bool posT = vertex.positionT;
    const bool fogEnable = rs[D3DRS_FOGENABLE] != 0;
    const bool lighting = rs[D3DRS_LIGHTING] != 0 && !posT;

    // ---- vertex side (left zero when a translated vertex shader takes its place)
    if (vertexHalf) {
        uint32_t flags = 0;
        flags |= posT ? 1u : 0u;
        flags |= vertex.hasColor0 ? 2u : 0u;
        flags |= vertex.hasColor1 ? 4u : 0u;
        if (fogEnable) {
            flags |= 8u;
            flags |= (uint32_t)(rs[D3DRS_FOGVERTEXMODE] & 3) << 4;
            flags |= rs[D3DRS_RANGEFOGENABLE] ? 64u : 0u;
            flags |= vertex.hasFog ? 128u : 0u;
        }
        if (lighting) {
            // DXVK: with COLORVERTEX off every source is the material; a vertex colour the vertex lacks is the material too.
            auto source = [&](DWORD chosen) -> uint32_t {
                if (!rs[D3DRS_COLORVERTEX]) return 0;
                if (chosen == D3DMCS_COLOR1 && vertex.hasColor0) return 1;
                if (chosen == D3DMCS_COLOR2 && vertex.hasColor1) return 2;
                return 0;
            };
            flags |= 256u;
            flags |= rs[D3DRS_NORMALIZENORMALS] ? 512u : 0u;
            flags |= rs[D3DRS_LOCALVIEWER] ? 1024u : 0u;
            flags |= rs[D3DRS_SPECULARENABLE] ? 2048u : 0u;
            flags |= source(rs[D3DRS_DIFFUSEMATERIALSOURCE]) << 12;
            flags |= source(rs[D3DRS_AMBIENTMATERIALSOURCE]) << 14;
            flags |= source(rs[D3DRS_SPECULARMATERIALSOURCE]) << 16;
            flags |= source(rs[D3DRS_EMISSIVEMATERIALSOURCE]) << 18;
        }
        if (!posT) {
            // Vertex blending (DXVK UpdateFixedFunctionVS): weights need a vertex that has them; D3DVBF_0WEIGHTS only works
            // indexed.
            DWORD blend = rs[D3DRS_VERTEXBLEND];
            bool indexed = vertex.hasBlendIndices && rs[D3DRS_INDEXEDVERTEXBLENDENABLE] != 0;
            if (blend == D3DVBF_TWEENING) {
                build->tweenUnimplemented = true;
            } else if (blend >= D3DVBF_1WEIGHTS && blend <= D3DVBF_3WEIGHTS && vertex.hasBlendWeight) {
                flags |= 1u << 24;
                flags |= (uint32_t)(blend & 3) << 25;
                flags |= indexed ? (1u << 27) : 0u;
            } else if (blend == D3DVBF_0WEIGHTS && indexed) {
                flags |= 1u << 24;
                flags |= 1u << 27;
            }
        }
        key->vs[0] = flags;
        for (unsigned i = 0; i < active; i++) {
            DWORD index = state.stageStates[i][D3DTSS_TEXCOORDINDEX];
            DWORD transform = state.stageStates[i][D3DTSS_TEXTURETRANSFORMFLAGS];
            uint32_t tci = (index >> 16) & 7;
            key->vs[1 + i] = (index & 7) | (tci << 3) | ((transform & 7) << 6) | ((transform & D3DTTFF_PROJECTED) ? 512u : 0u);
        }
        key->vs[9] = vertex.texcoordDeclMask;
    }

    // ---- pixel side (left zero when a translated pixel shader takes its place)
    if (!pixelHalf) {
        return;
    }
    uint32_t psFlags = 0;
    psFlags |= rs[D3DRS_SPECULARENABLE] ? 1u : 0u;
    if (fogEnable) {
        psFlags |= 2u;
        psFlags |= (uint32_t)(rs[D3DRS_FOGTABLEMODE] & 3) << 2;
        // Z fog when the projection is not a perspective one (DXVK UpdateFog; pre-transformed vertices fog by w).
        if (!posT) {
            const D3DMATRIX& p = state.transforms[TransformSlot(D3DTS_PROJECTION)];
            bool useZ;
            if (p._33 == 0.0f || p._33 == p._34) {
                useZ = true;
            } else {
                float wNear = p._44 - p._43 / p._33 * p._34;
                float wFar = (p._44 - p._43) / (p._33 - p._34) * p._34 + p._44;
                useZ = wNear == 1.0f && wFar == 1.0f;
            }
            psFlags |= useZ ? 16u : 0u;
        }
    }
    if (rs[D3DRS_ALPHATESTENABLE]) {
        psFlags |= 2048u;
        psFlags |= (uint32_t)((rs[D3DRS_ALPHAFUNC] - 1) & 7) << 8;
    }
    for (unsigned i = 0; i < active; i++) {
        const DWORD* data = state.stageStates[i];
        DWORD colorOp = data[D3DTSS_COLOROP];
        DWORD alphaOp = data[D3DTSS_ALPHAOP];
        DWORD resultArg = data[D3DTSS_RESULTARG];
        bool resultIsTemp = resultArg == D3DTA_TEMP;
        unsigned colorMask = ArgMask(colorOp);
        unsigned alphaMask = ArgMask(alphaOp);
        DWORD c0 = (colorMask & 1) ? data[D3DTSS_COLORARG0] : 0;
        DWORD c1 = (colorMask & 2) ? data[D3DTSS_COLORARG1] : 0;
        DWORD c2 = (colorMask & 4) ? data[D3DTSS_COLORARG2] : 0;
        DWORD a0 = (alphaMask & 1) ? data[D3DTSS_ALPHAARG0] : 0;
        DWORD a1 = (alphaMask & 2) ? data[D3DTSS_ALPHAARG1] : 0;
        DWORD a2 = (alphaMask & 4) ? data[D3DTSS_ALPHAARG2] : 0;
        // The first stage's alpha comes from the diffuse when it has no operation and the colour goes to TEMP.
        if (i == 0 && resultIsTemp && alphaOp == D3DTOP_DISABLE) {
            alphaOp = D3DTOP_SELECTARG1;
            a0 = 0;
            a1 = D3DTA_DIFFUSE;
            a2 = 0;
        }
        // The last stage always writes to current.
        if (i + 1 == active) {
            resultIsTemp = false;
        }
        if (colorOp == D3DTOP_BUMPENVMAP || colorOp == D3DTOP_BUMPENVMAPLUMINANCE) {
            build->bumpUnimplemented = true;  // bump mapping through the fixed function (not implemented; caps do not offer it)
        }
        key->ps[1 + i] = (colorOp & 31u) | ((alphaOp & 31u) << 8) | (resultIsTemp ? 0x8000u : 0u);
        key->ps[9 + i] = PackArg(c0) | (PackArg(c1) << 5) | (PackArg(c2) << 10) | (PackArg(a0) << 16) |
                         (PackArg(a1) << 21) | (PackArg(a2) << 26);
        if (state.stageStates[i][D3DTSS_TEXTURETRANSFORMFLAGS] & D3DTTFF_PROJECTED) {
            psFlags |= 1u << (16 + i);
        }
        build->textureStageMask |= 1u << i;
    }
    for (unsigned i = active; i < kFFStages; i++) {
        key->ps[1 + i] = D3DTOP_DISABLE;  // colour op DISABLE ends the chain in the shader
    }
    key->ps[0] = psFlags;
}

void BuildFFConstants(const DeviceState& state, const VertexFlags& vertex, FFConstants* c) {
    memset(c, 0, sizeof(*c));
    const DWORD* rs = state.renderStates;
    const D3DMATRIX& view = state.transforms[TransformSlot(D3DTS_VIEW)];
    const D3DMATRIX& projection = state.transforms[TransformSlot(D3DTS_PROJECTION)];
    const D3DMATRIX& world = state.transforms[TransformSlot(D3DTS_WORLDMATRIX(0))];
    D3DMATRIX worldView = MultiplyMatrices(world, view);
    D3DMATRIX worldViewProj = MultiplyMatrices(worldView, projection);
    CopyMatrix(worldView, &c->worldView);
    CopyMatrix(projection, &c->projection);
    CopyMatrix(worldViewProj, &c->worldViewProj);
    for (unsigned i = 0; i < kFFStages; i++) {
        CopyMatrix(state.transforms[TransformSlot((D3DTRANSFORMSTATETYPE)(D3DTS_TEXTURE0 + i))], &c->texMatrix[i]);
    }

    // Pre-transformed vertices: window coordinates to clip space for the viewport (DXVK's FFViewport). The half
    // pixel is applied in the vertex shader (halfPixel).
    const D3DVIEWPORT9& vp = state.viewport;
    bool zTest = rs[D3DRS_ZENABLE] != 0;
    float width = vp.Width ? (float)vp.Width : 1.0f;
    float height = vp.Height ? (float)vp.Height : 1.0f;
    c->halfPixel = {{1.0f / width, -1.0f / height, 0.0f, 0.0f}};
    c->viewportInverseExtent = {{2.0f / width, -2.0f / height, zTest ? 1.0f : 0.0f, 1.0f}};
    c->viewportInverseOffset = {{-(float)vp.X * (2.0f / width) - 1.0f, (float)vp.Y * (2.0f / height) + 1.0f, 0.0f, 0.0f}};

    Color(rs[D3DRS_TEXTUREFACTOR], &c->textureFactor);
    Color(rs[D3DRS_FOGCOLOR], &c->fogColor);
    float start = AsFloat(rs[D3DRS_FOGSTART]);
    float end = AsFloat(rs[D3DRS_FOGEND]);
    c->fogParams.v[0] = end != start ? 1.0f / (end - start) : FLT_MAX;
    c->fogParams.v[1] = end;
    c->fogParams.v[2] = AsFloat(rs[D3DRS_FOGDENSITY]);
    c->fogParams.v[3] = (float)(rs[D3DRS_ALPHAREF] & 0xff);
    for (unsigned i = 0; i < kFFStages; i++) {
        c->lodBias[i / 4].v[i % 4] = AsFloat(state.samplerStates[i][D3DSAMP_MIPMAPLODBIAS]);
        Color(state.stageStates[i][D3DTSS_CONSTANT], &c->stageConstant[i]);
    }

    // Lighting: the lights in view space (DXVK's D3D9Light), the material, the ambient colour.
    if (rs[D3DRS_LIGHTING] != 0 && !vertex.positionT) {
        D3DMATRIX inverse;
        InvertMatrix(worldView, &inverse);
        CopyMatrix(inverse, &c->normalMatrix);
        const D3DMATERIAL9& m = state.material;
        c->materialDiffuse = {{m.Diffuse.r, m.Diffuse.g, m.Diffuse.b, m.Diffuse.a}};
        c->materialAmbient = {{m.Ambient.r, m.Ambient.g, m.Ambient.b, m.Ambient.a}};
        c->materialSpecular = {{m.Specular.r, m.Specular.g, m.Specular.b, m.Specular.a}};
        c->materialEmissive = {{m.Emissive.r, m.Emissive.g, m.Emissive.b, m.Power}};
        Color(rs[D3DRS_AMBIENT], &c->globalAmbient);
        unsigned slot = 0;
        for (DWORD index : state.enabledLights) {
            auto lightAt = state.lights.find(index);
            if (lightAt == state.lights.end()) {
                continue;
            }
            const LightEntry& entry = lightAt->second;
            if (!entry.enabled || entry.light.Type < D3DLIGHT_POINT || entry.light.Type > D3DLIGHT_DIRECTIONAL) {
                continue;
            }
            const D3DLIGHT9& l = entry.light;
            FFLight& out = c->lights[slot];
            out.diffuse = {{l.Diffuse.r, l.Diffuse.g, l.Diffuse.b, l.Diffuse.a}};
            out.specular = {{l.Specular.r, l.Specular.g, l.Specular.b, l.Specular.a}};
            out.ambient = {{l.Ambient.r, l.Ambient.g, l.Ambient.b, l.Ambient.a}};
            // Row vector times the view matrix.
            auto transform = [&](float x, float y, float z, float w, float* o) {
                o[0] = x * view._11 + y * view._21 + z * view._31 + w * view._41;
                o[1] = x * view._12 + y * view._22 + z * view._32 + w * view._42;
                o[2] = x * view._13 + y * view._23 + z * view._33 + w * view._43;
                o[3] = x * view._14 + y * view._24 + z * view._34 + w * view._44;
            };
            transform(l.Position.x, l.Position.y, l.Position.z, 1.0f, out.position.v);
            transform(l.Direction.x, l.Direction.y, l.Direction.z, 0.0f, out.direction.v);
            float length = sqrtf(out.direction.v[0] * out.direction.v[0] + out.direction.v[1] * out.direction.v[1] +
                                 out.direction.v[2] * out.direction.v[2]);
            if (length > 0.0f) {
                for (int i = 0; i < 3; i++) out.direction.v[i] /= length;
            }
            out.params0 = {{(float)l.Type, l.Range, l.Falloff, cosf(l.Theta / 2.0f)}};
            out.params1 = {{l.Attenuation0, l.Attenuation1, l.Attenuation2, cosf(l.Phi / 2.0f)}};
            if (++slot == FF_LIGHTS) break;
        }
    }
    // Vertex blending: world matrix i times the view.
    // (only read by the shader when the key has vertex blending, which needs this state; the rest stays zero)
    if (!vertex.positionT && rs[D3DRS_VERTEXBLEND] != D3DVBF_DISABLE) {
        for (unsigned i = 0; i < FF_BLEND_MATRICES; i++) {
            CopyMatrix(MultiplyMatrices(state.transforms[TransformSlot(D3DTS_WORLDMATRIX(i))], view), &c->blendWorldView[i]);
        }
    }
}

}  // namespace d3d9gles
