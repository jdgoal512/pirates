// SendInput.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0500
#endif
#include "render/HudDraw.h"

#include <NiAlphaProperty.h>
#include <NiCamera.h>
#include <NiPick.h>
#include <NiShader.h>
#include <NiShaderFactory.h>
#include <NiSourceTexture.h>
#include <NiTexturingProperty.h>
#include <NiVertexColorProperty.h>
#include <NiWireframeProperty.h>
#include <NiZBufferProperty.h>
#include <math.h>
#include <string.h>
#include <windows.h>

#include "core/Angles.h"
#include "core/AssetIndex.h"
#include "core/FileStream.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "game/GameState.h"
#include "game/SaveGame.h"
#include "platform/WinMain.h"
#include "render/InterfaceTexture.h"
#include "render/ModelParts.h"
#include "render/Renderer.h"
#include "render/SceneGraph.h"
#include "render/SceneModel.h"
#include "render/SceneModelSetup.h"
#include "render/ShaderChoice.h"
#include "render/Sky.h"
#include "render/Widescreen.h"
#include "ui/PadGlyphs.h"

// ---- World and screen

bool PickWorldPoint(NiAVObject* root, const NiPoint3& origin, const NiPoint3& dir, NiPoint3& hit) {
    NiPick pick;
    pick.SetTarget(root);
    NiPick::Record* record = NULL;
    if (pick.PickObjects(origin, dir) && (record = pick.GetResults().GetAt(0)) != NULL) {
        hit = record->GetIntersection();
    }
    return record != NULL;
}

bool WorldToScreen(int x, int y, int z, int* screenX, int* screenY) {
    NiPoint3 point((float)x, (float)y, (float)z);
    float fx;
    float fy;
    bool inFront = g_spCamera->WorldPtToScreenPt(point, fx, fy);
#ifdef PIRATES_MODERN
    // Widescreen: the point of the centred 4:3 HUD over that screen point; vanilla stretches the HUD over the screen.
    ScreenFractionToHud(fx, 1.0f - fy, screenX, screenY);
#else
    *screenX = (int)(g_interfaceWidth * fx);
    *screenY = (int)(g_interfaceHeight * (1.0f - fy));
#endif
    return inFront;
}

bool WorldToScreenAround(int z, int* screenX, int* screenY, int x, int y, int distance) {
    return WorldToScreen(x, y, z, screenX, screenY)
        || WorldToScreen(x + distance, y + distance, z, screenX, screenY)
        || WorldToScreen(x + distance, y - distance, z, screenX, screenY)
        || WorldToScreen(x - distance, y + distance, z, screenX, screenY)
        || WorldToScreen(x - distance, y - distance, z, screenX, screenY);
}

bool ScreenToWorld(int screenX, int screenY, int* x, int* y, int* z) {
    NiPoint3 origin;
    NiPoint3 dir;
#ifdef PIRATES_MODERN
    // Widescreen: the screen pixel under the centred 4:3 HUD's point (which can be beside the HUD, over the world);
    // vanilla stretches the HUD over the screen.
    int pixelX;
    int pixelY;
    HudToPixel(screenX, screenY, &pixelX, &pixelY);
    bool hasRay = g_spCamera->WindowPointToRay(pixelX, pixelY, origin, dir);
#else
    bool hasRay = g_spCamera->WindowPointToRay(g_windowWidth * screenX / g_interfaceWidth,
                                               g_windowHeight * screenY / g_interfaceHeight, origin, dir);
#endif
    if (hasRay) {
        NiPoint3 hit;
        if (z == NULL || !PickWorldPoint(g_spSetRoot, origin, dir, hit)) {
            if (dir.z == 0.0f) {
                dir.z = 0.005f;
            }
            float distance = (float)fabs(origin.z / dir.z);
            hit = origin + dir * distance;
        }
        *x = (int)hit.x;
        *y = (int)hit.y;
        if (z != NULL) {
            *z = (int)hit.z;
        }
    }
    return hasRay;
}

void ToggleWireframe() {
    if (g_spSceneRoot == NULL) {
        return;
    }
    NiAVObjectPtr spRoot = NiIsKindOf(NiAVObject, g_spSceneRoot) ? (NiAVObject*)g_spSceneRoot : NULL;
    if (spRoot == NULL) {
        return;
    }
    NiWireframeProperty* wireframe = (NiWireframeProperty*)spRoot->GetProperty(NiProperty::WIREFRAME);
    if (wireframe == NULL) {
        wireframe = new NiWireframeProperty;
        spRoot->AttachProperty(wireframe);
        wireframe->SetWireframe(true);
    } else {
        wireframe->SetWireframe(!wireframe->GetWireframe());
    }
    spRoot->UpdateProperties();
    spRoot->UpdateEffects();
}

// ---- Text

NiColorA ArgbToColor(unsigned int argb) {
    NiColorA colour;
    colour.b = (argb & 0xff) * (1.0f / 255);
    colour.g = (argb >> 8 & 0xff) * (1.0f / 255);
    colour.r = (argb >> 16 & 0xff) * (1.0f / 255);
    colour.a = (argb >> 24) * (1.0f / 255);
    return colour;
}

FFontText* FindCachedText(String& key, const char* text, FFont* font, int x, int y, int align, int angle) {
    for (int count = 0;; count++) {
        if (count == 0) {
            key = text;
        } else {
            key.Format("%s,%08x,%d,%d,%d", text, font, x, y, count);
        }
        TextCacheEntry* entry;
        if (!g_textCache.GetAt(key.m_chars, entry) || entry == NULL) {
            return NULL;
        }
        if (!entry->used && entry->font == font && entry->align == align && entry->angle == angle) {
            entry->used = true;
            return entry->text;
        }
    }
}

void DrawWorldText(const char* text, unsigned int colour, int x, int y, int z, int angleZ, int angleX, int angleY,
                   int size, int align, FFont* font) {
    NiColorA color = ArgbToColor(colour);
    NiPoint3 position((float)x, (float)y, (float)z);
    if (font == NULL) {
        font = g_pDefaultFont;
    }
    size = size * 80 / 100;
    g_pWorldTextFont = font;
    String key;
    FFontText* drawn = FindCachedText(key, text, font, x, y, align, 0);
    if (drawn != NULL) {
        drawn->SetColor(color);
        drawn->m_spRoot->SetTranslate(position);
    } else {
        drawn = CreateFontText(g_pWorldTextFont, position, text, align, color);
        TextCacheEntry* entry = new TextCacheEntry;
        entry->text = drawn;
        entry->font = g_pWorldTextFont;
        entry->used = true;
        entry->align = align;
        entry->angle = 0;
        NiAVObject* root = drawn->m_spRoot;
        if (root->GetProperty(NiProperty::ZBUFFER) == NULL) {
            root->AttachProperty(new NiZBufferProperty);
            root->UpdateProperties();
        }
        g_textCache.SetAt(key.m_chars, entry);
    }
    NiAVObject* root = drawn->m_spRoot;
    // The text's quads face -y with z up, as the interface's do.
    static NiMatrix3 s_upright(NiPoint3::UNIT_X, -NiPoint3::UNIT_Z, NiPoint3::UNIT_Y);
    NiMatrix3 rotationZ;
    rotationZ.MakeZRotation(HeadingToRadians(angleZ));
    NiMatrix3 rotationX;
    rotationX.MakeXRotation(HeadingToRadians(angleX));
    NiMatrix3 rotationY;
    rotationY.MakeYRotation(HeadingToRadians(angleY));
    root->SetScale((float)fabs((double)(size * 0.01f)));
    root->SetRotate(rotationZ * rotationX * rotationY * s_upright);
    NiZBufferProperty* zbuffer = (NiZBufferProperty*)root->GetProperty(NiProperty::ZBUFFER);
    if (zbuffer != NULL) {
        zbuffer->SetZBufferTest(true);
        zbuffer->SetZBufferWrite(true);
    }
    g_spWorldTextRoot->AttachChild(root, true);
    g_hudTextSize = 100;
}

void DrawHudText(FFont* font, const char* text, int x, int y, int size, unsigned int colour, int align, int wrapWidth,
                 int angle) {
    char wrapped[1012];
    wrapped[0] = '\0';
    if (strlen(text) == 0) {
        g_hudTextSize = 100;
        return;
    }
#ifdef PIRATES_MODERN
    // HUD anchoring: moved with its group (HudAnchorScope); vanilla has no anchoring.
    float left = (float)(x + g_hudDrawShiftX) + g_hudDrawSubX - g_interfaceWidth / 2;
    bool wrap = (align & HUD_ALIGN_WRAP) == HUD_ALIGN_WRAP;
    float top = (float)(y + g_hudDrawShiftY) + g_hudDrawSubY - g_interfaceHeight / 2;
#else
    float left = (float)x - g_interfaceWidth / 2;
    bool wrap = (align & HUD_ALIGN_WRAP) == HUD_ALIGN_WRAP;
    float top = (float)y - g_interfaceHeight / 2;
#endif
    align &= ~HUD_ALIGN_WRAP;
    float depth = NextHudModelDepth();
    NiColorA color = ArgbToColor(colour);
    NiPoint3 position(left, -depth, -top);
#ifdef PIRATES_MODERN
    // Widescreen: the interface's width in pixels, not the screen's (vanilla's; the same at 4:3). The sizes cancel in
    // the text's scale either way; this keeps the wrap and the truncations as at 4:3.
    int interfacePixelWidth = GetInterfacePixelWidth();
    size = interfacePixelWidth * size / 1024;
#else
    size = g_windowWidth * size / 1024;
#endif
    if (font == NULL) {
        font = g_pDefaultFont;
    }
    g_pCurrentFont = font;
    if (wrap) {
#ifdef PIRATES_MODERN
        WrapText(font, (float)(interfacePixelWidth * wrapWidth / 1024 * 100 / size), text, wrapped);
#else
        WrapText(font, (float)(g_windowWidth * wrapWidth / 1024 * 100 / size), text, wrapped);
#endif
    }
    const char* shown = wrap ? wrapped : text;
    String key;
    FFontText* drawn = FindCachedText(key, shown, g_pCurrentFont, x, y, align, angle);
    if (drawn != NULL) {
        drawn->SetColor(color);
        drawn->m_spRoot->SetTranslate(position);
        if (angle != 0) {
            drawn->m_spRoot->SetRotate((float)(angle * 0.017453292519943295), 0.0f, 1.0f, 0.0f);
        }
    } else {
        drawn = CreateFontText(g_pCurrentFont, position, shown, align, color);
        TextCacheEntry* entry = new TextCacheEntry;
        entry->text = drawn;
        entry->font = g_pCurrentFont;
        entry->used = true;
        entry->align = align;
        entry->angle = (short)angle;
        NiAVObject* root = drawn->m_spRoot;
        if (root->GetProperty(NiProperty::ZBUFFER) == NULL) {
            root->AttachProperty(new NiZBufferProperty);
            root->UpdateProperties();
        }
        g_textCache.SetAt(key.m_chars, entry);
    }
    NiAVObject* root = drawn->m_spRoot;
#ifdef PIRATES_MODERN
    root->SetScale((float)fabs((double)(size * 0.01f * g_interfaceWidth / interfacePixelWidth)));
#else
    root->SetScale((float)fabs((double)(size * 0.01f * g_interfaceWidth / g_windowWidth)));
#endif
    if (angle != 0) {
        root->SetRotate((float)(angle * 0.017453292519943295), 0.0f, 1.0f, 0.0f);
    }
    NiZBufferProperty* zbuffer = (NiZBufferProperty*)root->GetProperty(NiProperty::ZBUFFER);
    if (zbuffer != NULL) {
        zbuffer->SetZBufferTest(false);
        zbuffer->SetZBufferWrite(false);
    }
    static_cast<NiNode*>(g_spInterfaceRoot->GetAt(0))->AttachChild(root, true);
#ifdef PIRATES_MODERN
    // The pad buttons' glyphs in the text (ui/PadGlyphs.h), over it; a turned text has none.
    if (angle == 0) {
        DrawFontTextPadGlyphs(drawn, color);
    }
#endif
    g_hudTextSize = 100;
}

void DrawPausedText(unsigned int colour) {
    g_textFormatter.SetText("Paused");
    DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, g_hudHeight / 2 - 12, g_hudTextSize, colour,
                HUD_ALIGN_CENTRED, -1, 0);
}

// ---- Quads

void DrawHudImage(const char* name, int u, int v, int srcWidth, int srcHeight, int x, int y, int width, int height,
                  unsigned int colour, int flags) {
    NiTexture* texture = LoadInterfaceTexture(name, u, v, &srcWidth, &srcHeight);
    DrawHudQuad(texture, u, v, srcWidth, srcHeight, x, y, width, height, colour, flags);
}

NiTriStrips* DrawHudQuad(NiTexture* texture, int u, int v, int srcWidth, int srcHeight, int x, int y, int width,
                      int height, unsigned int colour, int flags) {
#ifdef PIRATES_MODERN
    // HUD anchoring: moved with its group (HudAnchorScope); vanilla has no anchoring.
    float left = (float)(x + g_hudDrawShiftX) + g_hudDrawSubX - g_interfaceWidth / 2;
    float top = (float)(y + g_hudDrawShiftY) + g_hudDrawSubY - g_interfaceHeight / 2;
#else
    float left = (float)x - g_interfaceWidth / 2;
    float top = (float)y - g_interfaceHeight / 2;
#endif
    float depth = NextHudModelDepth();
    NiColorA color = ArgbToColor(colour);
    NiPoint3* vertices = new NiPoint3[4];
    NiColorA* colors = new NiColorA[4];
    NiPoint2* texCoords = new NiPoint2[4];
    vertices[0] = NiPoint3(left, -depth, -top - height);
    vertices[1] = NiPoint3(width + left, -depth, -top - height);
    vertices[2] = NiPoint3(left, -depth, -top);
    vertices[3] = NiPoint3(width + left, -depth, -top);

    // Without a texture the coordinates are those of the power-of-two texture the source rectangle fits.
    float textureWidth;
    float textureHeight;
    if (texture != NULL) {
        textureWidth = (float)texture->GetWidth();
        textureHeight = (float)texture->GetHeight();
    } else {
        int powerWidth = 1;
        while (powerWidth < srcWidth) {
            powerWidth *= 2;
        }
        textureWidth = (float)powerWidth;
        int powerHeight = 1;
        while (powerHeight < srcHeight) {
            powerHeight *= 2;
        }
        textureHeight = (float)powerHeight;
    }
    float invWidth = 1.0f / textureWidth;
    float u0 = u * invWidth;
    float invHeight = 1.0f / textureHeight;
    float v0 = v * invHeight;
    float u1 = srcWidth * invWidth + u0;
    float v1 = invHeight * srcHeight + v0;
    texCoords[0] = NiPoint2(u0, v1);
    texCoords[1] = NiPoint2(u1, v1);
    texCoords[2] = NiPoint2(u0, v0);
    texCoords[3] = NiPoint2(u1, v0);

    colors[0] = color;
    colors[1] = color;
    colors[2] = color;
    colors[3] = color;
    if (flags & HQF_HALF_ALPHA_BOTTOM_LEFT) {
        colors[0].a *= 0.5f;
    }
    if (flags & HQF_HALF_ALPHA_BOTTOM_RIGHT) {
        colors[1].a *= 0.5f;
    }
    if (flags & HQF_HALF_ALPHA_TOP_LEFT) {
        colors[2].a *= 0.5f;
    }
    if (flags & HQF_HALF_ALPHA_TOP_RIGHT) {
        colors[3].a *= 0.5f;
    }
    if (flags & HQF_NO_ALPHA_BOTTOM_LEFT) {
        colors[0].a = 0.0f;
    }
    if (flags & HQF_NO_ALPHA_BOTTOM_RIGHT) {
        colors[1].a = 0.0f;
    }
    if (flags & HQF_NO_ALPHA_TOP_LEFT) {
        colors[2].a = 0.0f;
    }
    if (flags & HQF_NO_ALPHA_TOP_RIGHT) {
        colors[3].a = 0.0f;
    }

    unsigned short* stripLengths = new unsigned short(4);
    unsigned short* stripIndices = new unsigned short[4];
    stripIndices[0] = 0;
    stripIndices[1] = 1;
    stripIndices[2] = 2;
    stripIndices[3] = 3;
    NiTriStrips* quad = new NiTriStrips(4, vertices, NULL, colors, texCoords, 1, NiGeometryData::NBT_METHOD_NONE, 2, 1,
                                        stripLengths, stripIndices);
    if (texture != NULL) {
        NiTexturingProperty* texturing = new NiTexturingProperty;
        texturing->SetBaseTexture(texture);
        NiTexturingProperty::Map* base = texturing->GetBaseMap();
        if (base == NULL) {
            base = new NiTexturingProperty::Map;
            texturing->SetBaseMap(base);
        }
        base->SetFilterMode(NiTexturingProperty::FILTER_BILERP);
        quad->AttachProperty(texturing);
    }
    NiVertexColorProperty* vertexColor = new NiVertexColorProperty;
    vertexColor->SetLightingMode(NiVertexColorProperty::LIGHTING_E);
    vertexColor->SetSourceMode(NiVertexColorProperty::SOURCE_EMISSIVE);
    quad->AttachProperty(vertexColor);
    NiAlphaProperty* alpha = new NiAlphaProperty;
    alpha->SetTestRef(0);
    alpha->SetAlphaBlending(true);
    alpha->SetSrcBlendMode(NiAlphaProperty::ALPHA_SRCALPHA);
    alpha->SetDestBlendMode(NiAlphaProperty::ALPHA_INVSRCALPHA);
    alpha->SetAlphaTesting(true);
    alpha->SetTestMode(NiAlphaProperty::TEST_NOTEQUAL);
    alpha->SetNoSorter(false);
    quad->AttachProperty(alpha);
    if (flags & HQF_NO_DEPTH_TEST) {
        // 2D UI drawn over a 3D model that writes depth (the shipwright's frame and selection bar over the turning
        // ship preview): with the test on, the quad — pushed back — would lose the depth test to the nearer model and
        // be covered by it. Drawn over instead, as DrawHudText does.
        NiZBufferProperty* zbuffer = new NiZBufferProperty;
        zbuffer->SetZBufferTest(false);
        zbuffer->SetZBufferWrite(false);
        quad->AttachProperty(zbuffer);
    }
    if (flags & HQF_BACKDROP) {
        g_spBackdropRoot->AttachChild(quad, true);
    } else {
        static_cast<NiNode*>(g_spInterfaceRoot->GetAt(0))->AttachChild(quad, true);
    }
    return quad;
}

SceneModel* CreateLetterbox() {
#ifdef PIRATES_MODERN
    // Widescreen: the bars span the whole screen and reach its top and bottom edges; vanilla's are 640 + 2 HUD units
    // wide and an eighth of the HUD's height, the whole screen only at 4:3.
    int screenX;
    int screenY;
    int screenWidth;
    int screenHeight;
    GetHudScreenRect(&screenX, &screenY, &screenWidth, &screenHeight);
    return new SceneModel((const char*)NULL, SMF_NONE, g_spInterfaceRoot, 0, 0, screenWidth + 2,
                          g_hudHeight / 8 + 1 - screenY, 0xff000000, 0, 0, 0, 0);
#else
    return new SceneModel((const char*)NULL, SMF_NONE, g_spInterfaceRoot, 0, 0, g_hudWidth + 2, g_hudHeight / 8 + 1,
                          0xff000000, 0, 0, 0, 0);
#endif
}

void DrawLetterbox(SceneModel* bars) {
    if (bars == NULL) {
        return;
    }
#ifdef PIRATES_MODERN
    // Widescreen: CreateLetterbox's bars from the screen's left (and top) edge; vanilla's start at HUD (-1, -1).
    int screenX;
    int screenY;
    int screenWidth;
    int screenHeight;
    GetHudScreenRect(&screenX, &screenY, &screenWidth, &screenHeight);
    DrawHudModel(bars, (int)(screenX + bars->m_width * 0.5f - 1.0f), (int)(screenY + bars->m_height * 0.5f - 1.0f),
                 100.0f, 0.0f);
    DrawHudModel(bars, (int)(screenX + bars->m_width * 0.5f - 1.0f),
                 (int)((g_hudHeight - g_hudHeight / 8) + bars->m_height * 0.5f), 100.0f, 0.0f);
#else
    DrawHudModel(bars, (int)(bars->m_width * 0.5f - 1.0f), (int)(bars->m_height * 0.5f - 1.0f), 100.0f, 0.0f);
    DrawHudModel(bars, (int)(bars->m_width * 0.5f - 1.0f),
              (int)((g_hudHeight - g_hudHeight / 8) + bars->m_height * 0.5f), 100.0f, 0.0f);
#endif
}

void DrawLetterboxCaption(const char* text) {
    int height = (int)GetHudTextHeight(NULL, text);
    int y = (g_hudHeight - g_hudHeight / 32 - height) & ~1;
    // The same shadow five times over, to darken it.
#ifdef PIRATES_MODERN
    // Widescreen: the shadow spans the whole screen; vanilla's spans the 640 HUD units (one more each side).
    int screenX;
    int screenY;
    int screenWidth;
    int screenHeight;
    GetHudScreenRect(&screenX, &screenY, &screenWidth, &screenHeight);
    for (int i = 0; i < 5; i++) {
        DrawHudQuad(NULL, 0, 0, 0, 0, screenX - 1, y - 16, screenWidth + 2, height + 18, 0xff000000,
                 HQF_NO_ALPHA_TOP_LEFT | HQF_NO_ALPHA_TOP_RIGHT);
    }
#else
    for (int i = 0; i < 5; i++) {
        DrawHudQuad(NULL, 0, 0, 0, 0, -1, y - 16, g_hudWidth + 2, height + 18, 0xff000000,
                 HQF_NO_ALPHA_TOP_LEFT | HQF_NO_ALPHA_TOP_RIGHT);
    }
#endif
    DrawHudText(NULL, text, g_hudWidth / 2, y, g_hudTextSize, 0xffffffff, HUD_ALIGN_CENTRED, -1, 0);
}

// ---- Models

void SetNoSorter(NiGeometry* geometry, const bool& noSorter) {
    NiAlphaProperty* alpha = (NiAlphaProperty*)geometry->GetProperty(NiProperty::ALPHA);
    if (alpha != NULL) {
        alpha->SetNoSorter(noSorter);
    } else if (noSorter) {
        alpha = new NiAlphaProperty;
        alpha->SetNoSorter(noSorter);
        geometry->AttachProperty(alpha);
    }
}

void SetNoSorterAll(NiAVObject* object, bool noSorter) {
    if (object == NULL) {
        return;
    }
    if (NiIsKindOf(NiGeometry, object)) {
        SetNoSorter((NiGeometry*)object, noSorter);
    }
    if (NiIsKindOf(NiNode, object)) {
        NiNode* node = (NiNode*)object;
        for (unsigned int i = 0; i < node->GetArrayCount(); i++) {
            SetNoSorterAll(node->GetAt(i), noSorter);
        }
    }
}

SceneModel* LoadCharacterModel(NiNodePtr parent, const char* path, int x, int y, int width, int height,
                               unsigned int colour, unsigned int flags, int u0, int v0, int u1, int v1) {
    SceneModel* model = new SceneModel(parent, path, x, y, width, height, colour, u0, v0, u1, v1, flags);
    if (model->m_flags & SMF_BACKGROUND) {
        model->m_flags |= SMF_NO_SORTER;
    } else if (model->m_pRoot != NULL) {
        SetNoSorterAll(model->m_pRoot, true);
    }
    if (model->GetRoot()->GetObjectByName("PC_rank:0") == NULL) {
        DressPlayerInRags(model, g_player.aging);
    }
    SimplifyForSlowMachine(model->GetRoot());
    return model;
}

void RefreshPlayerSkin(SceneModel* model) {
    if (g_spPlayerColorTexture != NULL) {
        NiTexturingProperty* texturing = FindBaseTextureProperty(model->GetRoot(), "ship_playercolor_*");
        if (texturing != NULL) {
            NiTexture* current = texturing->GetBaseTexture();
            if (current != g_spPlayerColorTexture) {
                NiDynamicCast(NiSourceTexture, current);
#ifdef PIRATES_BUGFIX
                // The colour part was given the flag's texture.
                texturing->SetBaseTexture(g_spPlayerColorTexture);
#else
                texturing->SetBaseTexture(g_spPlayerFlagTexture);
#endif
            }
        }
    }
    if (g_spPlayerFlagTexture != NULL) {
        NiTexturingProperty* texturing = FindBaseTextureProperty(model->GetRoot(), "flag*");
        if (texturing != NULL) {
            NiTexture* current = texturing->GetBaseTexture();
            if (current != g_spPlayerFlagTexture) {
                NiDynamicCast(NiSourceTexture, current);
                texturing->SetBaseTexture(g_spPlayerFlagTexture);
            }
        }
    }
    if (g_spPlayerSailLargeTexture != NULL) {
        NiTexturingProperty* texturing = FindDecalTextureProperty(model->GetRoot(), "ship_sail_emblem_lrg*");
        if (texturing != NULL) {
            NiTexturingProperty::Map* decal = texturing->GetDecalMap(0);
            NiTexture* current = decal->GetTexture();
            if (current != g_spPlayerSailLargeTexture && NiDynamicCast(NiSourceTexture, current) != NULL) {
                decal->SetTexture(g_spPlayerSailLargeTexture);
            }
        }
    }
    if (g_spPlayerSailSmallTexture != NULL) {
        NiTexturingProperty* texturing = FindDecalTextureProperty(model->GetRoot(), "ship_sail_emblem_sml*");
        if (texturing != NULL) {
            NiTexturingProperty::Map* decal = texturing->GetDecalMap(0);
            NiTexture* current = decal->GetTexture();
            if (current != g_spPlayerSailSmallTexture && NiDynamicCast(NiSourceTexture, current) != NULL) {
                decal->SetTexture(g_spPlayerSailSmallTexture);
            }
        }
    }
}

void ReleasePlayerSkin() {
    if (g_pUnusedPlayerAssetIndex != NULL) {
        UnmountAssetIndex(g_pUnusedPlayerAssetIndex);
        g_pUnusedPlayerAssetIndex = NULL;
    }
    g_spPlayerColorTexture = NULL;
    g_spPlayerFlagTexture = NULL;
    g_spPlayerSailLargeTexture = NULL;
    g_spPlayerSailSmallTexture = NULL;
    g_spUnusedPlayerTexture = NULL;
}

void LoadKeypadModels(int layout) {
    for (int key = 0; key < 9; key++) {
        String path;
        path.Format("keypad_%s_dimmed.dds", g_keypadKeyNames[layout][key]);
        g_keypadModels[key][0].Unload();
        g_keypadModels[key][0].Load(path.m_chars, SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
        path.Format("keypad_%s_normal.dds", g_keypadKeyNames[layout][key]);
        g_keypadModels[key][1].Unload();
        g_keypadModels[key][1].Load(path.m_chars, SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
        path.Format("keypad_%s_highlight.dds", g_keypadKeyNames[layout][key]);
        g_keypadModels[key][2].Unload();
        g_keypadModels[key][2].Load(path.m_chars, SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    }
}

void UnloadKeypadModels() {
    for (int key = 0; key < 9; key++) {
        g_keypadModels[key][0].Unload();
        g_keypadModels[key][1].Unload();
        g_keypadModels[key][2].Unload();
    }
}

void ApplyEnvironmentMapShader(NiAVObject* object) {
    if (object == NULL) {
        return;
    }
    if (NiIsKindOf(NiNode, object)) {
        NiNode* node = (NiNode*)object;
        for (unsigned int i = 0; i < node->GetArrayCount(); i++) {
            NiAVObject* child = node->GetAt(i);
            if (child != NULL) {
                ApplyEnvironmentMapShader(child);
            }
        }
    } else if (NiIsKindOf(NiGeometry, object)) {
        NiGeometry* geometry = (NiGeometry*)object;
        NiShader* shader = geometry->GetShader();
        if (shader != NULL && _stricmp(shader->GetName(), "EnvironmentMapNSF") == 0) {
            g_shaderChoices[SHADER_CHOICE_ENVIRONMENT_MAP]->Attach(geometry, 0xffffffff);
        }
    }
}

void StripEnvironmentMaps(NiAVObject* object) {
    if (object == NULL) {
        return;
    }
    if (NiIsKindOf(NiNode, object)) {
        NiNode* node = (NiNode*)object;
        for (unsigned int i = 0; i < node->GetArrayCount(); i++) {
            NiAVObject* child = node->GetAt(i);
            if (child != NULL) {
                StripEnvironmentMaps(child);
            }
        }
    } else if (NiIsKindOf(NiGeometry, object)) {
        NiGeometry* geometry = (NiGeometry*)object;
        NiShader* shader = geometry->GetShader();
        if (shader == NULL) {
            return;
        }
        if (_stricmp(shader->GetName(), "EnvironmentMapNSF") != 0
            && _stricmp(shader->GetName(), "EnvMapMultiPassNSF") != 0) {
            return;
        }
        NiShaderFactory::DetachShader(geometry);
        NiTexturingProperty* texturing = (NiTexturingProperty*)geometry->GetProperty(NiProperty::TEXTURING);
        if (texturing->GetShaderMap(2) != NULL) {
            texturing->SetBaseMap(new NiTexturingProperty::Map(texturing->GetShaderMap(2)->GetTexture(),
                                                               texturing->GetShaderMap(2)->GetTextureIndex(),
                                                               texturing->GetShaderMap(2)->GetClampMode(),
                                                               texturing->GetShaderMap(2)->GetFilterMode(), NULL));
            texturing->SetShaderMap(2, NULL);
        }
    }
}

void SimplifyForSlowMachine(NiAVObject* root) {
    if (!g_bIsSlowMachine) {
        return;
    }
    StripEnvironmentMaps(root);
    if (root != NULL && NiIsKindOf(NiNode, root)) {
        NiNode* node = NiDynamicCast(NiNode, root);
        for (int i = node->GetArrayCount() - 1; i >= 0; i--) {
            NiAVObject* child = node->GetAt(i);
            if (child != NULL) {
                RemoveTextureMap(child, TM_GLOSS);
            }
        }
    }
    NiTexturingProperty* texturing = (NiTexturingProperty*)root->GetProperty(NiProperty::TEXTURING);
    if (texturing != NULL) {
        texturing->SetGlossMap(NULL);
    }
}

// ---- Other

bool IsRichPrize(int shipIndex) {
    if (shipIndex == -1) {
        return false;
    }
    return g_ships[shipIndex].stock.normal.gold / 500 >= 2;
}

int EnumerateCustom(String filter, NiTArray<String>* list) {
    String directory;
    String pattern;
    int added = 0;
    for (int pass = 0; pass < 2; pass++) {
        int start = 0;
        if (pass == 0) {
            directory = GetUserGameDirectory() + "custom";
        } else {
            directory = "custom";
        }
        directory += "\\";
        int next;
        do {
            next = filter.Find(';', start);
            int count;
            if (next < 0) {
                count = filter.Length() - start;
            } else {
                count = next - start;
                next++;
            }
            pattern = directory + filter.Mid(start, count);
            WIN32_FIND_DATAA found;
            HANDLE search = FindFirstFileA(pattern.m_chars, &found);
            if (search != INVALID_HANDLE_VALUE) {
                do {
                    String name;
                    name = found.cFileName;
                    if (FindString(*list, name, 0) == -1) {
                        list->Add(name);
                        added++;
                    }
                } while (FindNextFileA(search, &found));
                FindClose(search);
            }
            start = next;
        } while (next >= 0);
    }
    return added;
}

int FindString(const NiTArray<String>& list, const String& name, unsigned int start) {
    for (unsigned int i = start; i < list.GetAllocatedSize(); i++) {
        if (strcmp(list.GetAt(i).m_chars, name.m_chars) == 0) {
            return i;
        }
    }
    return -1;
}

// The number of values of the text token (0 when it has none).
static int GetTextTokenValueCount(const char* name) {
    int variable = g_textFormatter.FindVariable(name);
    if (variable < 0) {
        return 0;
    }
    NiTArray<String>* values = g_textFormatter.m_variables.GetAt(variable)->values;
    return values != NULL ? values->GetSize() : 0;
}

bool AnySaveGameExists() {
    for (int slot = 0; slot < GetTextTokenValueCount("SAVEGAME_SLOT"); slot++) {
        g_textFormatter.SetText("@SAVEGAME_SLOT", slot);
        if (LoadSavedGame(NULL, g_strBuffer, 1, true, NULL)) {
            return true;
        }
    }
    return false;
}

void SetNumLock(bool on) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    // The number pad's keys are always the Num-Lock-off ones here (platform/SdlKeys.h): there is no Num Lock to set.
    (void)on;
#else
#ifdef PIRATES_MODERN
    if (g_bHeadlessTest) {
        return;
    }
#endif
    OSVERSIONINFOA version;
    memset(&version, 0, sizeof(version));
    version.dwOSVersionInfoSize = sizeof(version);
    GetVersionExA(&version);
    if (version.dwPlatformId == VER_PLATFORM_WIN32_WINDOWS) {
        BYTE keys[256];
        GetKeyboardState(keys);
        if (on) {
            keys[VK_NUMLOCK] |= 1;
        } else {
#ifdef PIRATES_BUGFIX
            // Bit 0 is the toggle: clear it.
            keys[VK_NUMLOCK] &= ~1;
#else
            keys[VK_NUMLOCK] &= 1;
#endif
        }
        SetKeyboardState(keys);
    } else {
        INPUT inputs[2];
#ifdef PIRATES_BUGFIX
        // time and dwExtraInfo were left uninitialised; a nonzero time is taken as the event's timestamp.
        memset(inputs, 0, sizeof(inputs));
#endif
        inputs[0].type = INPUT_KEYBOARD;
        inputs[0].ki.wVk = VK_NUMLOCK;
        inputs[0].ki.wScan = 0;
        inputs[0].ki.dwFlags = 0;
        inputs[1].type = INPUT_KEYBOARD;
        inputs[1].ki.wVk = VK_NUMLOCK;
        inputs[1].ki.wScan = 0;
        inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(!on + 1, inputs, sizeof(INPUT));
    }
#endif
}
