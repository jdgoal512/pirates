#include "terrain/LandscapeConfig.h"

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <NiD3DShaderFactory.h>
#include <NiIntegersExtraData.h>
#include <NiPoint2.h>

#include "core/IniFile.h"
#include "core/MathUtil.h"
#include "core/Remarks.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "render/Renderer.h"
#include "terrain/FLandscape.h"
#include "terrain/FLandscapeCells.h"
#include "terrain/LandscapeStreaming.h"
#include "terrain/TerrainShader.h"

static const int s_landscapeTerrainMax = 100;
static const unsigned int s_landscapeStreamingInterval = 10;  // calls of UpdateStreaming
static const int s_landscapeStreamingTries = 30;
static const DWORD s_landscapeStreamingRetryMs = 1000;
static const DWORD s_landscapeContextPollMs = 10;
// Half of the heightmap's 0..255: where the sea is unless Landscape.ini says otherwise.
#define LANDSCAPE_MID_HEIGHT 127.5f
// A heightmap sample at least this high is land.
#define LANDSCAPE_LAND_LEVEL 127.0f
static const int s_landscapeMapCellSize = 1000;  // world units per map cell
static const unsigned int s_landscapeCanopyDefaultPool = 20;  // instances made at once when CanopyPoolSize is 0
static const int s_featureRadiusDefault = 500;
static const int s_featureRadiusLarge = 1000;
// PrepareTerrains' flat spots at the cities.
#define CITY_FLAT_SPOT_HEIGHT 5.0f
#define CITY_FLAT_SPOT_RADIUS 500.0f
static const int s_featureRadiusSmall = 250;

// A terrain's texture offsets kept where they are on the ground while its texture scale changes.
static __forceinline void SetTerrainTextureScale(Terrain* terrain, float scale)
{
    terrain->m_textureOffsetX = fmod(terrain->m_textureOffsetX / terrain->m_textureScaleX * scale, 1.0f);
    terrain->m_textureScaleX = scale;
    terrain->m_textureOffsetY = fmod(terrain->m_textureOffsetY / terrain->m_textureScaleY * scale, 1.0f);
    terrain->m_textureScaleY = scale;
}

static __forceinline void RefreshStreamedLandscapes(FLandscapeStreamController* controller)
{
    controller->m_bFullPassPending = true;
    for (unsigned int i = 0; i < controller->m_landscapes.GetSize(); i++) {
        FLandscape* landscape = controller->m_landscapes.GetAt(i);
        if (landscape != NULL) {
            controller->RefreshLandscape(landscape);
        }
    }
}

LandscapeManager::LandscapeManager(float unused10Default, float scalePercent, float unitsX, float unitsY,
                                   float unitsZ, float worldDivisorX, float worldDivisorY)
{
    m_unused10 = unused10Default;
    m_unused10Default = unused10Default;
    m_unused60 = NiPoint3(-1000000.0f, -1000000.0f, 0.0f);
    m_unused18 = -1000000.0f;
    m_unused1C = -1000000.0f;
    m_unitsX = unitsX;
    m_unitsY = unitsY;
    m_unitsZ = unitsZ;
    m_bLoaded = false;
    m_spRoot = 0;
    m_scale = scalePercent * 0.01f;
    m_terrainCount = 0;
    m_terrains = NULL;
    m_worldDivisorX = worldDivisorX;
    m_worldDivisorY = worldDivisorY;
    m_waterLevel = LANDSCAPE_MID_HEIGHT;
    m_bUnused79 = false;
    m_bActive = true;
    m_unitsX = m_scale * m_unitsX;
    m_framesSinceStreaming = s_landscapeStreamingInterval;
    m_bSurfEnabled = true;
    m_bTerrainsDirty = false;
    m_bDrawTrees = true;
    m_unitsY = m_scale * m_unitsY;
    m_unitsZ = m_scale * m_unitsZ;
    m_pStreamController = FLandscapeStreamController::GetStreamController();
    m_lpTextureScaling = 1.0f;
    m_lbTextureScaling = 1.0f;
    m_bHighDetail = true;
    LoadLandscape();
}

LandscapeManager::~LandscapeManager()
{
    LandscapeRenderMode* ownRenderMode = NULL;
    DeleteFeatures();
    DeleteFlatSpots();
    StopLandscapeStreaming();
    if (m_bOwnsRenderModes) {
        ownRenderMode = m_terrains[0].m_pRenderMode;
    }
    for (int i = 0; i < m_terrainCount; i++) {
        m_terrains[i].Shutdown();
    }
    DeleteCausticImages();
    DeleteTerrainShaders();

    unsigned char id;
    String* name;
    NiTMapIterator pos = m_lbTextureNames.GetFirstPos();
    while (pos != NULL) {
        m_lbTextureNames.GetNext(pos, id, name);
        delete name;
    }
    m_lbTextureNames.RemoveAll();
    pos = m_lpTextureNames.GetFirstPos();
    while (pos != NULL) {
        m_lpTextureNames.GetNext(pos, id, name);
        delete name;
    }
    m_lbTextureNames.RemoveAll();

    m_spRoot = 0;
    m_bActive = false;
    if (ownRenderMode != NULL) {
        delete ownRenderMode;
    }
    if (m_terrains != NULL) {
        delete[] m_terrains;
        m_terrains = NULL;
    }
    if (m_configs != NULL) {
        delete[] m_configs;
        m_configs = NULL;
    }
    if (m_pCanopy != NULL) {
        delete m_pCanopy;
        m_pCanopy = NULL;
    }
    if (m_pStreamController != NULL) {
        delete m_pStreamController;
        m_pStreamController = NULL;
    }
}

// Makes the terrains on first use; every call starts the stream controller.
void LandscapeManager::LoadLandscape()
{
    m_pStreamController = FLandscapeStreamController::GetStreamController();
    if (!m_bLoaded) {
        m_spRoot = new NiNode;
        IniFile ini;
        if (ini.Load("assets\\data\\Landscape.ini")) {
            LoadLandscapeGlobals(&ini);
            m_terrainCount = CountTerrainGroups(&ini);
            m_terrains = new Terrain[m_terrainCount];
            m_configs = new TerrainConfig[m_terrainCount];

            unsigned int vertexShaderVersion;
            unsigned int pixelShaderVersion;
            GetSupportedShaderVersions(&vertexShaderVersion, &pixelShaderVersion);
            int renderModeId;
            if (pixelShaderVersion != 0 && vertexShaderVersion != 0 && g_bUseTerrainShader) {
                m_bTerrainShader = true;
                m_spRoot->SetAppCulled(true);
                renderModeId = LRM_Shader;
            } else {
                renderModeId = LRM_FixedFunction;
                m_bTerrainShader = false;
            }
            LandscapeRenderMode* renderMode;
            switch (renderModeId) {
            case LRM_FixedFunction:
                if (m_bFadingEnabled) {
                    renderMode = new FadingFixedFunctionRenderMode;
                    m_bOwnsRenderModes = true;
                } else {
                    renderMode = GetFixedFunctionRenderMode();
                }
                break;
            case LRM_Shader:
                if (m_bFadingEnabled) {
                    renderMode = new FadingShaderRenderMode;
                    CreateTerrainShaders();
                    m_bOwnsRenderModes = true;
                } else {
                    renderMode = GetShaderRenderMode();
                }
                break;
            }

            LoadTerrainTextures(&ini, FALSE);
            LoadLBTextureNames(&ini);
            LoadLPTextureNames(&ini);
            for (int i = 0; i < m_terrainCount; i++) {
                LoadTerrainConfig(&ini, i);
                TerrainConfig& config = m_configs[i];
                config.scaleX *= m_unitsX;
                config.scaleY *= m_unitsY;
                config.scaleZ = m_unitsZ * config.scaleZ;
                config.xPos *= m_unitsX;
                config.yPos *= m_unitsY;
                config.zPos = m_unitsZ * config.zPos;
                config.zPos = (LANDSCAPE_MID_HEIGHT - m_waterLevel) * m_unitsZ - config.scaleZ * LANDSCAPE_MID_HEIGHT;

                Terrain& terrain = m_terrains[i];
                terrain.m_pRenderMode = renderMode;
                terrain.m_fadeEnd = (unsigned char)config.fadeEnd;
                terrain.m_fadeStart = (unsigned char)config.fadeStart;
                unsigned int cellsX;
                unsigned int cellsY;
                terrain.InitLandscape(config.heightMap, config.terrainMap, config.normalMap, config.blendMap,
                                      config.scaleX, config.scaleY, config.scaleZ, config.cellHeight,
                                      config.cellWidth, &cellsX, &cellsY, renderModeId, 1, false, false);
                LoadTerrainModels(&ini, i);
                terrain.SetTextureOffsetX(config.textureOffX);
                terrain.SetTextureOffsetY(config.textureOffY);
                float textureScale = config.textureScale;
                terrain.m_textureOffsetX =
                    fmod(terrain.m_textureOffsetX / terrain.m_textureScaleX * textureScale, 1.0f);
                terrain.m_textureScaleX = textureScale;
                terrain.m_textureOffsetY =
                    fmod(terrain.m_textureOffsetY / terrain.m_textureScaleY * textureScale, 1.0f);
                terrain.m_textureScaleY = textureScale;
                terrain.m_bUnscaledTexCoords = false;
                terrain.UpdateShaderConstants();
                terrain.m_spNode->SetTranslate(NiPoint3(config.xPos, config.yPos, config.zPos));
                m_spRoot->AttachChild(terrain.m_spNode, true);
                m_pStreamController->AddLandscape(&terrain);
                terrain.SaveTextures();
            }
            for (int i = 0; i < m_terrainCount; i++) {
                if (m_shadowMaps != 0) {
                    const char* shadowMap = m_configs[i].shadowMap;
                    if (strlen(shadowMap) != 0) {
                        m_terrains[i].SetShadowMap(shadowMap, m_shadowResolution);
                    }
                }
            }
        }
        m_bLoaded = true;
        m_spRoot->Update(0.0f, true);
    }
    m_pStreamController->Start(NULL);
}

unsigned char LandscapeManager::ProbeLand(int x, int y, int samples)
{
    float landscapeX = (float)x / m_worldDivisorX;
    unsigned char mask = 0;
    float landscapeY = (float)y / m_worldDivisorY;
    for (int i = 0; i < m_terrainCount; i++) {
        Terrain& terrain = m_terrains[i];
        TerrainConfig& config = m_configs[i];
        float top = config.yPos;
        float left = config.xPos;
        float right = ((float)terrain.m_width - 1.0f) * terrain.m_scaleX + left;
        float bottom = top - ((float)terrain.m_height - 1.0f) * terrain.m_scaleY;
        int bit = 0;
        if (1.0f / m_scale * m_unitsX + landscapeX >= landscapeX) {
            float sampleX = landscapeX;
            do {
                float sampleY = landscapeY;
                if (1.0f / m_scale * m_unitsY + landscapeY >= landscapeY) {
                    do {
                        if (sampleY >= bottom && sampleY <= top && sampleX >= left && sampleX <= right) {
                            while (!terrain.m_bLoaded) {
                                if (!g_pBackgroundLoader->IsContextLoaded(&terrain)) {
                                    g_pBackgroundLoader->StartLoadingContext(&terrain);
                                } else if (g_pBackgroundLoader->IsContextFinished(&terrain)) {
                                    terrain.OnContextLoaded();
                                }
                                Sleep(s_landscapeContextPollMs);
                            }
                            int column;
                            int row;
                            if (terrain.m_bLoaded && terrain.WorldToCell(sampleX, sampleY, &column, &row) &&
                                terrain.m_heights[terrain.m_width * row + column] >= LANDSCAPE_LAND_LEVEL) {
                                mask |= 1 << bit;
                            }
                        }
                        bit++;
                        sampleY += m_unitsY / m_scale / (float)samples;
                    } while (sampleY <= landscapeY + m_unitsY / m_scale);
                }
                sampleX += 1.0f / m_scale * m_unitsX / (float)samples;
            } while (sampleX <= landscapeX + 1.0f / m_scale * m_unitsX);
        }

        float centreX = m_unitsX * 0.5f + landscapeX;
        float centreY = m_unitsY * 0.5f + landscapeY;
        if (centreY >= bottom && centreY <= top && centreX >= left && centreX <= right) {
            while (!terrain.m_bLoaded) {
                if (!g_pBackgroundLoader->IsContextLoaded(&terrain)) {
                    g_pBackgroundLoader->StartLoadingContext(&terrain);
                } else if (g_pBackgroundLoader->IsContextFinished(&terrain)) {
                    terrain.OnContextLoaded();
                }
                Sleep(s_landscapeContextPollMs);
            }
            float height = terrain.GetHeight(NiPoint3(centreX, centreY, 0.0f), NULL) - m_waterLevel * m_unitsZ;
            int cell = x / (int)(1.0f / m_scale * m_unitsX) * MAP_HEIGHT +
                       y / (int)(1.0f / m_scale * m_unitsY);
            if (height > g_heightMap[cell]) {
                g_heightMap[cell] = (short)height;
            }
        }
    }
    return mask;
}

float LandscapeManager::GetGroundHeight(bool atLeastSeaLevel, float x, float y, bool waitForLoad)
{
    float landscapeX = x / m_worldDivisorX;
    float highest = 0.0f;
    float landscapeY = y / m_worldDivisorY;
    if (!atLeastSeaLevel) {
        highest = -FLT_MAX;
    }
    for (int i = 0; i < m_terrainCount; i++) {
        Terrain& terrain = m_terrains[i];
        TerrainConfig& config = m_configs[i];
        float top = config.yPos;
        float left = config.xPos;
        float bottom = top - ((float)terrain.m_height - 1.0f) * terrain.m_scaleY;
        if (bottom <= landscapeY && landscapeY <= top && landscapeX >= left &&
            ((float)terrain.m_width - 1.0f) * terrain.m_scaleX + left >= landscapeX) {
            while (!terrain.m_bLoaded && waitForLoad) {
                m_pStreamController->SetControlMode(0);
                NiPoint3 position(landscapeX, landscapeY, 0.0f);
                m_pStreamController->Update(&position);
                Sleep(s_landscapeContextPollMs);
            }
            if (terrain.m_bLoaded) {
                NiPoint3 normal;
                float height = terrain.GetHeight(NiPoint3(landscapeX, landscapeY, 0.0f), &normal) -
                               config.scaleZ * m_waterLevel;
                if (height > highest) {
                    highest = height;
                    m_groundNormal = normal;
                }
            }
        }
    }
    return highest;
}

bool LandscapeManager::IsSurfaceTypeAt(float x, float y, const char* types, bool matchUntyped)
{
    float landscapeX = x / m_worldDivisorX;
    float landscapeY = y / m_worldDivisorY;
    for (int i = 0; i < m_terrainCount; i++) {
        Terrain& terrain = m_terrains[i];
        TerrainConfig& config = m_configs[i];
        float top = config.yPos;
        float bottom = top - ((float)terrain.m_height - 1.0f) * terrain.m_scaleY;
        if (bottom <= landscapeY && landscapeY <= top && landscapeX >= config.xPos &&
            ((float)terrain.m_width - 1.0f) * terrain.m_scaleX + config.xPos >= landscapeX) {
            if (!terrain.m_bLoaded) {
                return false;
            }
            return terrain.IsSurfaceType(x, y, types, matchUntyped);
        }
    }
    return false;
}

float LandscapeManager::GetCanopyDensityAt(float x, float y)
{
    float landscapeX = x / m_worldDivisorX;
    float landscapeY = y / m_worldDivisorY;
    for (int i = 0; i < m_terrainCount; i++) {
        Terrain& terrain = m_terrains[i];
        TerrainConfig& config = m_configs[i];
        float top = config.yPos;
        float bottom = top - ((float)terrain.m_height - 1.0f) * terrain.m_scaleY;
        if (bottom <= landscapeY && landscapeY <= top && landscapeX >= config.xPos &&
            ((float)terrain.m_width - 1.0f) * terrain.m_scaleX + config.xPos >= landscapeX) {
            if (!terrain.m_bLoaded) {
                return 0.0f;
            }
            return terrain.GetCanopyDensity(landscapeX, landscapeY);
        }
    }
    return 0.0f;
}

void LandscapeManager::UpdateStreaming(int x, int y)
{
    NiPoint3 position((float)x / m_worldDivisorX, (float)y / m_worldDivisorY, 0.0f);
    if (!m_bActive || (m_framesSinceStreaming < s_landscapeStreamingInterval && !m_bForceStreaming)) {
        m_framesSinceStreaming++;
        return;
    }
    if (m_bForceStreaming) {
        m_pStreamController->m_bFullPassPending = true;
        m_bForceStreaming = false;
    }
    m_framesSinceStreaming = 0;
    m_pStreamController->SetControlMode(0);
    if (m_pStreamController->GetControlMode() == 0) {
        for (int tries = 0; tries < s_landscapeStreamingTries; tries++) {
            if (m_pStreamController->Update(&position)) {
                break;
            }
            Sleep(s_landscapeStreamingRetryMs);
        }
    }
    if (m_bTerrainsDirty) {
        for (int i = 0; i < m_terrainCount; i++) {
            m_terrains[i].UpdateCanopyHeights();
        }
        m_bTerrainsDirty = false;
    }
}

// The number of consecutive [Terrain0], [Terrain1], ... groups.
int LandscapeManager::CountTerrainGroups(IniFile* ini)
{
    char group[16];
    int count;
    for (count = 0; count < s_landscapeTerrainMax; count++) {
        sprintf(group, "Terrain%d", count);
        if (!ini->SetGroup(group)) {
            break;
        }
    }
    return count;
}

void LandscapeManager::LoadTerrainConfig(IniFile* ini, int index)
{
    TerrainConfig& config = m_configs[index];
    char group[16];
    sprintf(group, "Terrain%d", index);
    config.shadowMap[0] = '\0';
    if (ini->SetGroup(group)) {
        ini->GetText("Heightmap", config.heightMap);
        ini->GetText("Terrainmap", config.terrainMap);
        ini->GetText("Normalmap", config.normalMap);
        ini->GetText("Blendmap", config.blendMap);
        ini->GetText("Shadowmap", config.shadowMap);
        ini->GetInt("CellWidth", &config.cellWidth);
        ini->GetInt("CellHeight", &config.cellHeight);
        ini->GetFloat("XYScale", &config.scaleX);
        ini->GetFloat("ZScale", &config.scaleZ);
        ini->GetFloat("XPos", &config.xPos);
        ini->GetFloat("YPos", &config.yPos);
        ini->GetFloat("ZPos", &config.zPos);
        ini->GetInt("FadeStart", &config.fadeStart);
        ini->GetInt("FadeEnd", &config.fadeEnd);
        ini->GetFloat("TextureOffX", &config.textureOffX);
        ini->GetFloat("TextureOffY", &config.textureOffY);
        ini->GetFloat("TextureScale", &config.textureScale);
        ini->GetFloat("LBTextureScale", &config.lbTextureScale);
        ini->GetFloat("LPTextureScale", &config.lpTextureScale);
        config.lpTextureScale = m_lpTextureScaling * config.lpTextureScale;
        config.lbTextureScale = m_lbTextureScaling * config.lbTextureScale;
        config.textureScale = m_navTextureScaling * config.textureScale;
        config.scaleY = config.scaleX;
        config.iniScaleX = config.scaleX;
        config.iniScaleY = config.scaleX;
        config.iniScaleZ = config.scaleZ;
        config.iniZPos = config.zPos;
    }
}

void LandscapeManager::LoadTerrainModels(IniFile* ini, int index)
{
    char group[16];
    char path[1024];
    sprintf(group, "Terrain%d", index);
    if (ini->SetGroup(group)) {
        if (ini->GetText("Surfmodel", path)) {
            m_terrains[index].SetSurfModel(path);
        }
        if (ini->GetText("Surflines", path)) {
            m_terrains[index].LoadSurfLines(path);
        }
        if (ini->GetText("Treemodel", path)) {
            m_terrains[index].SetTreeModel(path);
        }
        if (ini->GetText("Causticmodel", path)) {
            m_terrains[index].SetCausticModel(path);
        }
        if (ini->GetText("Canopymap", path)) {
            m_terrains[index].LoadCanopyMap(path);
        }
    }
}

void LandscapeManager::LoadTerrainTextures(IniFile* ini, BOOL reload)
{
    char group[16];
    char color[256];
    char path[256];
    for (int i = 0; i < LANDSCAPE_TEXTURE_COUNT; i++) {
        sprintf(group, "Texture%d", i);
        if (!ini->SetGroup(group)) {
            return;
        }
        ini->GetText("TextureMap", path);
        int id;
        ini->GetInt("TextureID", &id);
        if (reload) {
            g_landscapeTextures[id] = 0;
            LoadLandscapeTexture(path, id);
        } else {
            for (int terrain = 0; terrain < m_terrainCount; terrain++) {
                LoadLandscapeTexture(path, id);
            }
        }
        if (ini->GetText("Color", color) && id == LANDSCAPE_TEXTURE_SAND) {
            ParseColorText(color, &g_sandColor);
            UpdateSandColorConstants();
        }
        if (ini->GetText("Color", color) && id == LANDSCAPE_TEXTURE_WET_SAND) {
            ParseColorText(color, &g_sandWetColor);
            UpdateSandColorConstants();
        }
    }
}

void LandscapeManager::LoadLBTextureNames(IniFile* ini)
{
    String group;
    int id;
    char path[512];
    for (unsigned int i = 0; i < LANDSCAPE_TEXTURE_COUNT; i++) {
        group.Format("%s%d", "LBTexture", i);
        if (!ini->SetGroup(group.m_chars)) {
            break;
        }
        ini->GetInt("TextureID", &id);
        ini->GetText("TextureMap", path);
        m_lbTextureNames.SetAt((unsigned char)id, new String(path));
    }
}

void LandscapeManager::LoadLPTextureNames(IniFile* ini)
{
    String group;
    int id;
    char path[512];
    for (unsigned int i = 0; i < LANDSCAPE_TEXTURE_COUNT; i++) {
        group.Format("%s%d", "LPTexture", i);
        if (!ini->SetGroup(group.m_chars)) {
            break;
        }
        ini->GetInt("TextureID", &id);
        ini->GetText("TextureMap", path);
        m_lpTextureNames.SetAt((unsigned char)id, new String(path));
    }
}

void LandscapeManager::LoadLandscapeGlobals(IniFile* ini)
{
    NiNodePtr spCanopyModel;
    int value;
    char text[256];
    if (ini->SetGroup("Global")) {
        ini->GetFloat("WaterLevel", &m_waterLevel);
        ini->GetInt("ShadowMaps", &m_shadowMaps);
        ini->GetInt("ShadowResolution", &m_shadowResolution);
        ini->GetInt("StraddleHeight", &m_straddleHeight);
        ini->GetInt("SurfEnabled", &value);
        m_bSurfEnabled = value != 0;
        ini->GetInt("FadingEnabled", &value);
        // NumCausticImages goes into FadingEnabled's value: with caustics (the shipped Landscape.ini has 32 and
        // FadingEnabled 0) fading is always on. Kept, not fixed: the shader path without fading never registers the
        // vertex packers or loads the TTerrain shaders (LoadLandscape calls CreateTerrainShaders only with fading),
        // so "fixing" this draws no ground at all (NOTES 2026-11-13, render lane).
        if (ini->GetText("CausticImages", text) && ini->GetInt("NumCausticImages", &value) &&
            value > 0) {
            LoadCausticImages(text, value);
        }
        m_bFadingEnabled = value != 0;
        ini->GetFloat("NAVTextureScaling", &m_navTextureScaling);
        ini->GetFloat("LBTextureScaling", &m_lbTextureScaling);
        ini->GetFloat("LPTextureScaling", &m_lpTextureScaling);
    }
    if (ini->SetGroup("Canopy")) {
        float dimX;
        float dimY;
        float scale;
        ini->GetInt("CanopyPoolSize", &value);
        ini->GetText("CanopyModel", text);
        ini->GetFloat("CanopyDimX", &dimX);
        ini->GetFloat("CanopyDimY", &dimY);
        ini->GetFloat("CanopyScale", &scale);
        spCanopyModel = LoadNif(text);
        if (spCanopyModel == NULL) {
            OutputMainRemarksF(RL_Info, "Error loading canopy model: %s", text);
        } else {
            m_pCanopy = new CanopyPool(spCanopyModel->GetAt(0), value);
            m_pCanopy->FillPool(value != 0 ? value / 2 : s_landscapeCanopyDefaultPool);
            InitCanopy(m_pCanopy, dimX, dimY, scale);
        }
    }
    if (ini->SetGroup("TerrainPaging")) {
        for (unsigned int i = 0; i < TP_COUNT; i++) {
            for (unsigned int j = 0; j < TPP_COUNT; j++) {
                switch (i) {
                case TP_Recalc:
                    strcpy(text, "Recalc_");
                    break;
                case TP_UnstreamMap:
                    strcpy(text, "UnstreamMap_");
                    break;
                case TP_StreamMap:
                    strcpy(text, "StreamMap_");
                    break;
                case TP_UnstreamCell:
                    strcpy(text, "UnstreamCell_");
                    break;
                case TP_CreateCell:
                    strcpy(text, "CreateCell_");
                    break;
                case TP_StreamCell:
                    strcpy(text, "StreamCell_");
                    break;
                }
                switch (j) {
                case TPP_Radius:
                    strcat(text, "RADIUS");
                    break;
                }
                float param;
                if (ini->GetFloat(text, &param)) {
                    FLandscapeStreamController* controller = m_pStreamController;
                    g_landscapeMutex.Lock();
                    controller->m_pagingParams[i][j] = param;
                    ReleaseMutex(g_landscapeMutex.m_handle);
                }
            }
        }
    }
}

void LandscapeManager::DeleteFlatSpots()
{
    NiTListIterator pos = m_flatSpots.GetHeadPos();
    while (pos != NULL) {
        delete m_flatSpots.GetNext(pos);
    }
    m_flatSpots.RemoveAll();
}

void LandscapeManager::DeleteFeatures()
{
    NiTListIterator pos = m_features.GetHeadPos();
    while (pos != NULL) {
        delete m_features.GetNext(pos);
    }
    m_features.RemoveAll();
}

float LandscapeManager::GetSurfDistance(float x, float y, float range)
{
    float limit = range * range + 1.0f;
    float landscapeX = x / m_worldDivisorX;
    float landscapeY = y / m_worldDivisorY;
    float nearest = limit;
    for (int i = 0; i < m_terrainCount; i++) {
        NiAVObject* surf = m_terrains[i].GetSurfModel();
        if (surf == NULL) {
            continue;
        }
        const NiBound& bound = surf->GetWorldBound();
        float dx = landscapeX - bound.GetCenter().x;
        float dy = landscapeY - bound.GetCenter().y;
        float dz = -bound.GetCenter().z;
        if (dz * dz + dx * dx + dy * dy < bound.GetRadius() * bound.GetRadius() + limit) {
            NiTArray<float>* lines = m_terrains[i].GetSurfLines();
            if (lines != NULL && lines->GetSize() != 0) {
                const NiPoint3& origin = surf->GetWorldTranslate();
                unsigned int count = lines->GetSize();
                const float* line = lines->GetBase();
                for (unsigned int k = 0; k < count; k += 4, line += 4) {
                    float distance = DistanceToSegment2D(NiPoint2(landscapeX, landscapeY),
                                                         NiPoint2(line[0] + origin.x, line[1] + origin.y),
                                                         NiPoint2(line[2] + origin.x, line[3] + origin.y));
                    if (distance * distance < nearest) {
                        nearest = distance * distance;
                    }
                }
            }
        }
    }
    return sqrtf(nearest);
}

int LandscapeManager::FindTerrainAt(int first, float x, float y)
{
    float landscapeX = x / m_worldDivisorX;
    float landscapeY = y / m_worldDivisorY;
    for (int i = first; i < m_terrainCount; i++) {
        Terrain& terrain = m_terrains[i];
        TerrainConfig& config = m_configs[i];
        float top = config.yPos;
        float bottom = top - ((float)terrain.m_height - 1.0f) * terrain.m_scaleY;
        if (bottom <= landscapeY && landscapeY <= top && landscapeX >= config.xPos &&
            ((float)terrain.m_width - 1.0f) * terrain.m_scaleX + config.xPos >= landscapeX) {
            return i;
        }
    }
    return -1;
}

void LandscapeManager::UseLBTextures()
{
    unsigned char id;
    String* name;
    NiTMapIterator pos = m_lbTextureNames.GetFirstPos();
    while (pos != NULL) {
        m_lbTextureNames.GetNext(pos, id, name);
        LoadLandscapeTexture(name->m_chars, id);
    }
    for (int i = 0; i < m_terrainCount; i++) {
        Terrain* terrain = &m_terrains[i];
        if (terrain != NULL) {
            SetTerrainTextureScale(terrain, m_configs[i].lbTextureScale);
            terrain->m_bUnscaledTexCoords = false;
            terrain->UpdateShaderConstants();
            terrain->UpdateCellTextures();
            terrain->FlattenFeatures();
        }
    }
    m_framesSinceStreaming = s_landscapeStreamingInterval;
    m_bForceStreaming = true;
    RefreshStreamedLandscapes(m_pStreamController);
    m_bDrawTrees = false;
}

void LandscapeManager::UseNavTextures()
{
    RestoreNavTextures();
    m_bDrawTrees = true;
}

void LandscapeManager::UseLPTextures()
{
    unsigned char id;
    String* name;
    NiTMapIterator pos = m_lpTextureNames.GetFirstPos();
    while (pos != NULL) {
        m_lpTextureNames.GetNext(pos, id, name);
        LoadLandscapeTexture(name->m_chars, id);
    }
    for (int column = 0; column < MAP_WIDTH; column++) {
        for (int row = 0; row < MAP_HEIGHT; row++) {
            int cell = column * MAP_HEIGHT + row;
            signed char feature = g_featureMap[cell];
            if (feature > MFE_NamedLandmark && feature != MFE_TreasureTemple) {
                int radius;
                switch (feature) {
                case MFE_IncaTemple:
                    radius = s_featureRadiusLarge;
                    break;
                case MFE_Geyser:
                case MFE_StoneHead:
                case MFE_TotemPole:
                    radius = s_featureRadiusSmall;
                    break;
                default:
                    radius = s_featureRadiusDefault;
                    break;
                }
                short height = g_heightMap[cell];
                LandscapeFeature* item = new LandscapeFeature();
                item->x = (float)(column * s_landscapeMapCellSize);
                item->y = (float)(row * s_landscapeMapCellSize);
                item->height = (float)height;
                item->radius = (float)radius;
                g_pLandscapeManager->m_features.AddTail(item);
            }
        }
    }
    for (int i = 0; i < m_terrainCount; i++) {
        Terrain* terrain = &m_terrains[i];
        if (terrain != NULL) {
            SetTerrainTextureScale(terrain, m_configs[i].lpTextureScale);
            terrain->m_bUnscaledTexCoords = false;
            terrain->UpdateShaderConstants();
            terrain->UpdateCellTextures();
            terrain->FlattenFeatures();
        }
    }
    RefreshStreamedLandscapes(m_pStreamController);
    m_bForceStreaming = true;
    m_framesSinceStreaming = s_landscapeStreamingInterval;
}

void LandscapeManager::RestoreNavTextures()
{
    for (int i = 0; i < m_terrainCount; i++) {
        Terrain* terrain = &m_terrains[i];
        TerrainConfig& config = m_configs[i];
        if (terrain != NULL) {
            SetTerrainTextureScale(terrain, config.textureScale);
            terrain->m_bUnscaledTexCoords = false;
            terrain->UpdateShaderConstants();
            terrain->SetTextureOffsetX(config.textureOffX);
            terrain->SetTextureOffsetY(config.textureOffY);
            terrain->RestoreTextures();
            terrain->RestoreFeatures();
        }
    }
    DeleteFeatures();
    m_framesSinceStreaming = s_landscapeStreamingInterval;
    m_bForceStreaming = true;
    RefreshStreamedLandscapes(m_pStreamController);
}

void LandscapeManager::DrawShaderTerrains(NiCamera* camera)
{
    if (!m_bTerrainShader) {
        return;
    }
    for (unsigned int i = 0; i < m_spRoot->GetArrayCount(); i++) {
        NiNode* node = NiStaticCast(NiNode, m_spRoot->GetAt(i));
        if (node == NULL || node->GetChildCount() == 0) {
            continue;
        }
        unsigned int size;
        int* values;
        NiStaticCast(NiIntegersExtraData, node->GetExtraData("LM_SHADER"))->GetArray(size, values);
        NiD3DShaderFactory::UpdateGlobalShaderConstant("f4LandscapeParams", 4 * sizeof(float), values);
        NiStaticCast(NiIntegersExtraData, node->GetExtraData("LM_SHADER2"))->GetArray(size, values);
        NiD3DShaderFactory::UpdateGlobalShaderConstant("f4LandscapeValues", 4 * sizeof(float), values);
        node->CullShow(camera);
    }
}

void LandscapeManager::DrawTerrainModels(NiCamera* camera)
{
    for (int i = 0; i < m_terrainCount; i++) {
        m_terrains[i].DrawModels(m_bDrawTrees, camera);
    }
}

void LandscapeManager::AddFeature(bool flatSpot, float x, float y, float height, float radius)
{
    if (!flatSpot) {
        LandscapeFeature* feature = new LandscapeFeature();
        feature->x = x;
        feature->y = y;
        feature->height = height;
        feature->radius = radius;
        m_features.AddTail(feature);
    } else {
        LandscapeFlatSpot* spot = new LandscapeFlatSpot();
        spot->x = x;
        spot->y = y;
        spot->height = height;
        spot->radius = radius;
        m_flatSpots.AddTail(spot);
    }
}

#ifdef PIRATES_BUGFIX
static const float s_landscapeFarAway = -200000.0f;

void LandscapeManager::UnloadTerrains()
{
    // m_bLoaded is written only by this thread (Update takes the maps in and unloads them).
    bool loaded = false;
    for (int i = 0; i < m_terrainCount; i++) {
        if (m_terrains[i].m_bLoaded) {
            loaded = true;
        }
    }
    if (!loaded) {
        return;
    }
    FLandscapeStreamController* controller = m_pStreamController;
    // UnloadLandscapeForDuel's position: no terrain is in range of it, so the streaming thread asks for none until
    // the next UpdateStreaming.
    NiPoint3 farAway(s_landscapeFarAway, s_landscapeFarAway, 0.0f);
    controller->SetControlMode(LSC_MODE_POSITION);
    // As RefreshLandscape: the thread may hold the mutex waiting for Update to take a terrain's maps in.
    while (g_landscapeMutex.Lock(0) != WAIT_OBJECT_0) {
        controller->Update(NULL);
    }
    // With the thread out of its pass: what it left queued is unloaded, taken in or attached, then the position.
    controller->Update(&farAway);
    for (unsigned int i = 0; i < controller->m_landscapes.GetSize(); i++) {
        FLandscape* landscape = controller->m_landscapes.GetAt(i);
        if (landscape != NULL) {
            // The cells and their requests (the mutex is taken again inside), then the maps.
            controller->RefreshLandscape(landscape);
            landscape->UnloadMaps();
        }
    }
    ReleaseMutex(g_landscapeMutex.m_handle);
}
#endif

void LandscapeManager::PrepareTerrains(bool atFlagship)
{
    if (!(g_gameFlags & GF_InLandingParty)) {
        if (atFlagship) {
            RestoreNavTextures();
        }
        for (int i = 0; i < m_terrainCount; i++) {
            m_terrains[i].SetCanopyHidden(false);
        }
    }
#ifdef PIRATES_BUGFIX
    // The original levels the terrains already loaded with the new spots on top of the old ones. At sea the stream
    // position below (the landing party's, unscaled) drops them all anyway; loaded into a landing party, those near
    // the flagship keep the old levelling. Loaded terrains carry exactly the listed spots, so with a list to replace
    // they are read again: each comes back levelled by the new list alone, as in a fresh process.
    if (m_flatSpots.GetSize() != 0) {
        UnloadTerrains();
    }
#endif
    DeleteFlatSpots();
    for (int i = MAJOR_CITIES; i < CITY_COUNT; i++) {
        LandscapeFlatSpot* spot = new LandscapeFlatSpot();
        spot->x = (float)(g_cityStats[i].xPosLo * s_landscapeMapCellSize);
        spot->y = (float)(g_cityStats[i].yPosLo * s_landscapeMapCellSize);
        spot->height = CITY_FLAT_SPOT_HEIGHT;
        spot->radius = CITY_FLAT_SPOT_RADIUS;
        m_flatSpots.AddTail(spot);
    }
    for (int column = 0; column < MAP_WIDTH; column++) {
        for (int row = 0; row < MAP_HEIGHT; row++) {
            int cell = column * MAP_HEIGHT + row;
            signed char feature = g_featureMap[cell];
            // Only the temples: the radii of the other features are never used here.
            if (feature == MFE_TreasureTemple) {
                int radius;
                switch (feature) {
                case MFE_IncaTemple:
                    radius = s_featureRadiusLarge;
                    break;
                case MFE_Geyser:
                case MFE_StoneHead:
                case MFE_TotemPole:
                    radius = s_featureRadiusSmall;
                    break;
                default:
                    radius = s_featureRadiusDefault;
                    break;
                }
                short height = g_heightMap[cell];
                LandscapeFlatSpot* spot = new LandscapeFlatSpot();
                spot->x = (float)(column * s_landscapeMapCellSize);
                spot->y = (float)(row * s_landscapeMapCellSize);
                spot->radius = (float)radius;
                spot->height = (float)height;
                g_pLandscapeManager->m_flatSpots.AddTail(spot);
            }
        }
    }
    for (int i = 0; i < m_terrainCount; i++) {
        m_terrains[i].FlattenSpots();
    }
    m_framesSinceStreaming = s_landscapeStreamingInterval;
    m_bForceStreaming = true;
    if (atFlagship) {
        UpdateStreaming(g_ships[0].xPosHi / 1000, g_ships[0].yPosHi / 1000);
        return;
    }
    UpdateStreaming(g_landingParty.xPosHi[0], g_landingParty.yPosHi[0]);
}
