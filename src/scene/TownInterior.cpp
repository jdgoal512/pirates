#include "scene/TownInterior.h"
#include "dc/DcVenice.h"

#include <stdlib.h>
#include <string.h>

#include <NiPoint3.h>

#include "battle/BattleSetup.h"
#include "core/Angles.h"
#include "core/AssetIndex.h"
#ifdef PIRATES_MODERN
#include "core/FrameTime.h"
#endif
#include "core/MathUtil.h"
#include "core/String.h"
#include "duel/DuelSetup.h"
#include "game/CityEconomy.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "quest/TreasureMaps.h"
#include "render/CameraOrbit.h"
#include "render/FShadowManager.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/ModelParts.h"
#include "render/Renderer.h"
#include "render/SceneLighting.h"
#include "render/SceneModelSetup.h"
#include "render/Sky.h"
#include "render/TimedEffects.h"
#include "render/Widescreen.h"
#include "scene/CrewModels.h"
#include "ui/MessageBox.h"

// The models' load flags.
static const unsigned int TOWN_SCENE_MODEL_FLAGS = 0;

// The scene's screen id; it clears one bit of the one it replaces.
static const int SCREEN_ID_TOWN_SCENE = SCREEN_WORLD_GLOW | SCREEN_DRAW_SHADOWS;
static const int SCREEN_ID_TOWN_SCENE_CLEARED = SCREEN_DRAW_WATER;

// The duel swords (duel/DuelSetup's g_swordModels) for the nations start at this index.
static const int NATION_SWORD_MODEL_FIRST = 5;

// The tavern's camera range and fog with the advanced lighting, by the city's nation.
static const float TAVERN_NEAR_PLANE = 0.01f;
static const float TAVERN_PLAIN_FAR_PLANE = 100000.0f;
static const int TAVERN_NATION_COUNT = 5;
static float s_tavernFarPlanes[TAVERN_NATION_COUNT] = { 2300.0f, 2000.0f, 1800.0f, 2100.0f, 1700.0f };
static int s_tavernFogDepths[TAVERN_NATION_COUNT] = { 15, 20, 18, 17, 17 };
static NiColor s_tavernFogColors[TAVERN_NATION_COUNT] = {
    NiColor(120 / 255.0f, 0.0f, 0.0f), NiColor(100 / 255.0f, 0.0f, 0.0f), NiColor(100 / 255.0f, 0.0f, 0.0f),
    NiColor(100 / 255.0f, 0.0f, 0.0f), NiColor(100 / 255.0f, 0.0f, 0.0f),
};
static const float TAVERN_SHADOW_ALPHA = 0.4f;
#ifdef PIRATES_DC
#define TAVERN_TABLE_NATION(city) DcSceneTableNation(g_cityStats[city].nation)
#else
#define TAVERN_TABLE_NATION(city) g_cityStats[city].nation
#endif

// The daughter's face (0 thin, 1 wide), by her nation (Spanish .. Dutch), looks and variant - 1.
static const int DAUGHTER_NATION_COUNT = 4;
static unsigned char s_daughterFaces[DAUGHTER_NATION_COUNT][3][2] = {
    { { 0, 1 }, { 0, 0 }, { 0, 0 } },
    { { 1, 0 }, { 0, 0 }, { 1, 1 } },
    { { 1, 0 }, { 1, 1 }, { 1, 1 } },
    { { 1, 0 }, { 0, 1 }, { 0, 0 } },
};

TownSceneCharacter g_townSceneCharacters[TSC_COUNT] = {
    { "", { 0, 0, 0, 0, 0, 0 }, 0, 0 },
    { "Camera", { 0, 0, 0, 0, 0, 0 }, 0, 3 },
    { "Player", { 0, 0, 0, 0, 1, 0 }, 0, 3 },
    { "Barmaid", { 1, 7, 4, 5, 3, 2 }, 0, 1 },
    { "Crewman", { 0, 0, 1, 2, 4, 400 }, 0, 1 },
    { "Captain", { 0, 0, 6, 7, 1, 5 }, 0, 1 },
    { "Foreigner", { 104, 105, 1, 2, 4, 113 }, 0, 1 },
    { "Bartender", { 131, 135, 1, 2, 4, 140 }, 0, 1 },
    { "Governor", { 0, 108, 400, 402, 401, 403 }, 0, 2 },
    { "Butler", { 0, 7, 1, 3, 4, 2 }, 0, 2 },
    { "Daughter", { 1, 7, 4, 5, 10, 2 }, 0, 2 },
    { "Crewman2", { 0, 0, 1, 2, 4, 400 }, 0, 1 },
    { "Crewman3", { 0, 0, 1, 2, 4, 400 }, 0, 1 },
    { "Box", { 0, 0, 1, 2, 4, 400 }, 0, 1 },
    { "Props", { 0, 0, 1, 2, 4, 400 }, 0, 2 },
    { "Annoying", { 104, 105, 1, 2, 4, 113 }, 0, 1 },
    { "TavExtA", { 1, 1, 1, 1, 1, 1 }, 0, 1 },
    { "TavExtB", { 1, 1, 1, 1, 1, 1 }, 0, 1 },
    { "TavExtC", { 1, 1, 1, 1, 1, 1 }, 0, 1 },
    { "TavExtC", { 1, 1, 1, 1, 1, 1 }, 0, 1 },
    { "Cutlass", { 104, 105, 1, 2, 4, 113 }, 0, 1 },
};
TownSceneCue g_townSceneCues[TSC_COUNT];
SceneModel* g_townSceneModels[TSC_COUNT];
int g_townSceneRomance;
char g_townSceneAssetDir[128];
int g_unusedStudyState;
float g_tavernFarPlane;
SceneModelPtr g_spTownSceneLetterbox;
Reflection g_studyFloorReflection;
TownSceneCue g_townSceneCueTargets[TSC_COUNT];
int g_bTownSceneCuesWalk;
int g_townSceneActiveAnimation = TOWN_ANIM_NONE;
int g_bTownSceneAnimating;
int g_townSceneAnimationStartMs;
int g_townSceneAnimation;
char g_townSceneDialogText[128];
int g_townSceneTextPending;
#ifdef PIRATES_MODERN
double g_sceneTimeMs;
#else
unsigned int g_sceneTimeMs;
#endif
NiPoint3 g_sceneSavedShadow;

// What BeginTownScene changed, for EndTownScene.
static int s_townSceneSavedFogDepth;
static float s_townSceneSavedNearPlane;
static float s_townSceneSavedFarPlane;
static NiColor s_townSceneSavedFogColor;
static NiColor s_townSceneSavedBackground;

// The drawing's state: g_tavernHighlightMask at the last frame; the camera's rates of change (x, y, distance,
// heading); by slot, where the character stood when its walk began.
static int s_townScenePrevHighlightMask;
static int s_townCameraRates[4];
static int s_townSceneAnchorX[TSC_COUNT];
static int s_townSceneAnchorY[TSC_COUNT];

void SetUpStudyFloorReflection()
{
    unsigned int vertexShaderVersion;
    unsigned int pixelShaderVersion;
    GetSupportedShaderVersions(&vertexShaderVersion, &pixelShaderVersion);
    if (pixelShaderVersion > STUDY_REFLECTION_MIN_PIXEL_SHADER) {
        NiAVObject* reflectingFloor = g_townSceneModel1->GetRoot()->GetObjectByName("f_st_floor_shader");
        NiNode* plainFloor = NiStaticCast(NiNode, g_townSceneModel1->GetRoot()->GetObjectByName("f_st_floor"));
        plainFloor->GetAt(0)->SetAppCulled(true);
        reflectingFloor->SetAppCulled(false);
        g_townSceneModel1->GetRoot()->UpdateEffects();
        g_townSceneModel1->GetRoot()->UpdateProperties();
        g_studyFloorReflection.Init(reflectingFloor, g_spCamera);
    }
}

// The room (g_spActorRoot and g_spSetRoot) is moved under the reflection's scene while the reflection is
// drawn, with the reflecting floor hidden, and back under the world's scene root after.
void DrawStudyFloorReflection()
{
    unsigned int vertexShaderVersion;
    unsigned int pixelShaderVersion;
    GetSupportedShaderVersions(&vertexShaderVersion, &pixelShaderVersion);
    if (pixelShaderVersion > STUDY_REFLECTION_MIN_PIXEL_SHADER) {
        g_spSceneRoot->UpdateEffects();
        g_studyFloorReflection.m_spScene->AttachChild(g_spActorRoot, true);
#ifdef PIRATES_MODERN
        // The moves between roots only need the transforms: Update(0.0f, true) also set the controllers to time 0,
        // and the set and the people are put back at their times only on a frame whose time differs from the last
        // (SceneModel::Draw). At the original's 30 ms frames every one did; uncapped, two frames often share a
        // millisecond, and those showed the study (its window light on the curtains) at time 0: a bright-dark flicker.
        g_studyFloorReflection.m_spScene->Update(0.0f, false);
#else
        g_studyFloorReflection.m_spScene->Update(0.0f, true);
#endif
        g_studyFloorReflection.m_spScene->AttachChild(g_spSetRoot, true);
#ifdef PIRATES_MODERN
        g_studyFloorReflection.m_spScene->Update(0.0f, false);
#else
        g_studyFloorReflection.m_spScene->Update(0.0f, true);
#endif
        NiAVObject* reflectingFloor = g_townSceneModel1->GetRoot()->GetObjectByName("f_st_floor_shader");
        reflectingFloor->SetAppCulled(true);
        g_studyFloorReflection.Render(g_townSceneModel1->GetRoot());
        reflectingFloor->SetAppCulled(false);
        g_studyFloorReflection.m_spScene->DetachChild(g_spActorRoot);
#ifdef PIRATES_MODERN
        g_studyFloorReflection.m_spScene->Update(0.0f, false);
#else
        g_studyFloorReflection.m_spScene->Update(0.0f, true);
#endif
        g_studyFloorReflection.m_spScene->DetachChild(g_spSetRoot);
#ifdef PIRATES_MODERN
        g_studyFloorReflection.m_spScene->Update(0.0f, false);
#else
        g_studyFloorReflection.m_spScene->Update(0.0f, true);
#endif
        g_spSceneRoot->AttachChild(g_spActorRoot, true);
        g_spSceneRoot->AttachChild(g_spSetRoot, true);
        g_spSceneRoot->UpdateEffects();
    }
}

SceneModel* CreateDaughterModel(int cityIndex, int variant, int beauty, int pose)
{
    const char* textureLooks[3] = { "plain", "attr", "beau" };
    const char* modelLooks[3] = { "pln", "attr", "beau" };
    const char* lostLooks[3] = { "plain", "attractive", "beautiful" };
    // By pose and face.
    const char* faces[3][2] = {
        { "thin_face_gov", "wide_face_gov" },
        { "thin_face_4-4", "wide_face_4-4" },
        { "thin_face", "wide_face" },
    };
    int nation = g_cityStats[cityIndex].nation;
    if (nation < NAT_Spanish) {
        nation = NAT_Spanish;
    } else if (nation > NAT_Dutch) {
        nation = NAT_Dutch;
    }
    String texture;
#ifdef PIRATES_DC
    // Venetian daughters have their own bodies (daug_<look>_v<n>, Pak9).
    char letter = g_cityStats[cityIndex].nation == NAT_Venice && IsDcEnabled(DC_Venice) ? 'v' : "sefd"[nation];
    texture.Format("daug_%s_%c%1d.dds", textureLooks[beauty], letter, variant);
#else
    texture.Format("daug_%s_%c%1d.dds", textureLooks[beauty], "sefd"[nation], variant);
#endif
    int face = s_daughterFaces[nation][beauty][variant - 1];
    String path;
    if (pose == DAUGHTER_POSE_LOST) {
        path.Format("lost_daughter_%s_%1d.kfm", lostLooks[beauty], face + 1);
    } else {
        path.Format("daug_%s_%s.kfm", modelLooks[beauty], faces[pose][face]);
    }
    SceneModel* model = new SceneModel(path.m_chars, TOWN_SCENE_MODEL_FLAGS, g_spActorRoot, 0, 0, 0, 0,
                                       MODEL_WHITE, 0, 0, 0, 0);
    ReplaceTexture(model->GetRoot(), NULL, "*", texture.m_chars);
    return model;
}

void BeginTownScene(int place, int cityIndex)
{
    WaitCursor waitCursor;
    g_townSceneRomance = g_cities[cityIndex].romanceProgress;
    g_sceneSavedShadow = g_lightDirection;
    s_townSceneSavedBackground = g_backgroundColor;
    SetBackgroundColor(g_tavernBackgroundColor);
    g_townSceneModelChoice = place;
    PushScreenState((g_screenId & ~SCREEN_ID_TOWN_SCENE_CLEARED) | SCREEN_ID_TOWN_SCENE);

    if (place == TOWN_SCENE_TAVERN) {
        // The tavern's shadows fall straight down: (0, 0, -1) as three floats.
        g_lightDirection = NiPoint3(0.0f, 0.0f, -1.0f);
        g_pShadowManager->SetShadowColor(NiColorA(0.0f, 0.0f, 0.0f, TAVERN_SHADOW_ALPHA));
#ifdef PIRATES_DC
        switch (DcTavernNation(g_cityStats[cityIndex].nation)) {
#else
        switch (g_cityStats[cityIndex].nation) {
#endif
            case NAT_Spanish:
                g_townSceneModel0 = new SceneModel(g_spSetRoot, "tav_s_iface.nif", 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                                   0, 0, TOWN_SCENE_MODEL_FLAGS);
                break;
            case NAT_English:
                g_townSceneModel0 = new SceneModel(g_spSetRoot, "tav_e_iface.nif", 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                                   0, 0, TOWN_SCENE_MODEL_FLAGS);
                break;
            case NAT_French:
                g_townSceneModel0 = new SceneModel(g_spSetRoot, "tav_f_iface.nif", 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                                   0, 0, TOWN_SCENE_MODEL_FLAGS);
                break;
            case NAT_Pirate:
                g_townSceneModel0 = new SceneModel(g_spSetRoot, "tav_p_iface.nif", 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                                   0, 0, TOWN_SCENE_MODEL_FLAGS);
                break;
            default:
                g_townSceneModel0 = new SceneModel(g_spSetRoot, "tav_d_iface.nif", 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                                   0, 0, TOWN_SCENE_MODEL_FLAGS);
                break;
        }
        g_townSceneModel0->SetLitNode(g_spActorRoot);
        g_fxLanternTemplate = new SceneModel(g_spActorRoot, "fx_tav_e_lantern.kfm", 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                             0, 0, TOWN_SCENE_MODEL_FLAGS);
        g_fxCandleTemplate = new SceneModel(g_spActorRoot, "fx_candle_flame.kfm", 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                                            0, TOWN_SCENE_MODEL_FLAGS);
        g_fxFireplaceTemplate = new SceneModel(g_spActorRoot, "fx_fireplace_flames.kfm", 0, 0, 0, 0, MODEL_WHITE,
                                               0, 0, 0, 0, TOWN_SCENE_MODEL_FLAGS);
        g_fxLanternTemplate->m_duration = -1.0f;
        g_fxCandleTemplate->m_duration = -1.0f;
        g_fxFireplaceTemplate->m_duration = -1.0f;
        AttachEffectToDummies(g_townSceneModel0, "fx_lantern", g_fxLanternTemplate, 100, -1);
        AttachEffectToDummies(g_townSceneModel0, "fx_candle", g_fxCandleTemplate, 100, -1);
        AttachEffectToDummies(g_townSceneModel0, "fx_fireplace", g_fxFireplaceTemplate, 100, -1);
        SetDummyEffectsState(g_townSceneModel0, "fx_lantern", g_fxLanternTemplate, 0);
        SetDummyEffectsState(g_townSceneModel0, "fx_candle", g_fxCandleTemplate, 1);
        SetDummyEffectsState(g_townSceneModel0, "fx_fireplace", g_fxFireplaceTemplate, 1);
        g_tavernFarPlane = s_tavernFarPlanes[TAVERN_TABLE_NATION(cityIndex)];
        NiPoint3 shadowPoint;
        shadowPoint = GetNodePosition(g_townSceneModel0, "shadow_01");
        g_townSceneModel0->m_shadowPoint = shadowPoint;
    } else if (place == TOWN_SCENE_MANSION) {
        strcpy(g_townSceneAssetDir, "assets/scenes/mansion_scenes/");
#ifdef PIRATES_DC
        switch (DcVeniceAsSpain(g_cityStats[cityIndex].nation)) {
#else
        switch (g_cityStats[cityIndex].nation) {
#endif
            case NAT_Spanish:
                g_townSceneModel1 = new SceneModel(g_spSetRoot, "s_gov_study.nif", 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                                   0, 0, TOWN_SCENE_MODEL_FLAGS);
                break;
            case NAT_English:
                g_townSceneModel1 = new SceneModel(g_spSetRoot, "e_gov_study.nif", 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                                   0, 0, TOWN_SCENE_MODEL_FLAGS);
                break;
            case NAT_Dutch:
                g_townSceneModel1 = new SceneModel(g_spSetRoot, "d_gov_study.nif", 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                                   0, 0, TOWN_SCENE_MODEL_FLAGS);
                break;
            default:
                g_townSceneModel1 = new SceneModel(g_spSetRoot, "f_gov_study.nif", 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                                   0, 0, TOWN_SCENE_MODEL_FLAGS);
                break;
        }
        g_unusedStudyState = 0;
        SetUpStudyFloorReflection();
    }
    if (place == TOWN_SCENE_TAVERN || place == TOWN_SCENE_MANSION) {
        PushWorldLightsOff();
        g_bUpdateEffects = 1;
    }

    for (int i = TSC_CAMERA; i < TSC_COUNT; i++) {
        g_townSceneModels[i] = NULL;
        if ((g_townSceneCharacters[i].places & (1 << g_townSceneModelChoice)) == 0) {
            continue;
        }
        switch (i) {
            case TSC_CAMERA:
                if (g_townSceneModelChoice == TOWN_SCENE_TAVERN) {
                    g_townSceneModels[i] = new SceneModel(g_spSetRoot, "tav_camera.kfm", 0, 0, 0, 0, MODEL_WHITE,
                                                          0, 0, 0, 0, TOWN_SCENE_MODEL_FLAGS);
                }
                if (g_townSceneModelChoice == TOWN_SCENE_MANSION) {
                    // The study's camera by the height of the governor's model (the French and Dutch ones are
                    // short).
                    const char* camera;
                    if (cityIndex == -1) {
                        camera = "Camera All.kfm";
                    } else {
                        char nation = g_cityStats[cityIndex].nation;
#ifdef PIRATES_DC
                        nation = (char)DcVeniceAsSpain(nation);
#endif
                        if (nation == NAT_French || nation == NAT_Dutch) {
                            camera = "Camera_Short_Gov.kfm";
                        } else if (nation == NAT_English || nation == NAT_Spanish) {
                            camera = "Camera_Tall_Gov.kfm";
                        } else {
                            camera = "Camera All.kfm";
                        }
                    }
                    g_townSceneModels[i] = new SceneModel(g_spSetRoot, camera, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                                                          0, TOWN_SCENE_MODEL_FLAGS);
                }
                PushSceneCamera(g_townSceneModels[i], "Camera All");
                if (g_townSceneModelChoice == TOWN_SCENE_TAVERN) {
                    GetCameraNearFar(g_spCamera, &s_townSceneSavedNearPlane, &s_townSceneSavedFarPlane);
                    s_townSceneSavedFogDepth = GetFogDepthPercent();
                    s_townSceneSavedFogColor = GetFogColor();
                    if (g_bEnableAdvLighting) {
                        SetCameraNearFar(g_spCamera, TAVERN_NEAR_PLANE,
                                         s_tavernFarPlanes[TAVERN_TABLE_NATION(cityIndex)]);
                        SetFogDepthPercent(s_tavernFogDepths[TAVERN_TABLE_NATION(cityIndex)]);
                        SetFogColor(s_tavernFogColors[TAVERN_TABLE_NATION(cityIndex)]);
                    } else {
                        SetCameraNearFar(g_spCamera, TAVERN_NEAR_PLANE, TAVERN_PLAIN_FAR_PLANE);
                    }
                }
                break;
            case TSC_PLAYER: {
                const char* path = place == TOWN_SCENE_TAVERN ? "tav_player_character.kfm" : "pc_govm.kfm";
                g_townSceneModels[i] = LoadCharacterModel(g_spActorRoot, path, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0,
                                                          0);
                char nation = g_cityStats[cityIndex].nation;
#ifdef PIRATES_DC
                int dcRank, dcNation;
                if (DcVenetianDress(cityIndex, &dcRank, &dcNation)) {
                    DressPlayerModel(g_townSceneModels[i], (eRank)dcRank, (eNation)dcNation, g_player.aging);
                } else
#endif
                if (nation < NAT_Pirate) {
                    int promotion = (unsigned char)g_player.promotions[nation];
                    eRank rank;
                    if (promotion < R_None) {
                        rank = R_None;
                    } else if (promotion > R_Duke) {
                        rank = R_Duke;
                    } else {
                        rank = (eRank)promotion;
                    }
                    DressPlayerModel(g_townSceneModels[i], rank, (eNation)nation, g_player.aging);
                } else {
                    DressPlayerModel(g_townSceneModels[i], R_None, (eNation)g_player.allegiance, g_player.aging);
                }
                break;
            }
            case TSC_BARMAID:
                g_townSceneModels[i] = CreateCrewModel(-1, CREW_MODEL_BARMAID, cityIndex);
                break;
            case TSC_CREWMAN:
                g_townSceneModels[i] = CreateCrewmanModel(CREWMAN_TAVERN, 1, cityIndex, NULL, NULL, NULL, -1,
                                                          g_spActorRoot);
                break;
            case TSC_CAPTAIN:
                // The captain's looks are the city's; the generator is reseeded from the clock after.
                srand(cityIndex);
                g_townSceneModels[i] = CreateCrewmanModel(CREWMAN_TAVERN, 0, cityIndex, NULL, NULL, NULL, -1,
                                                          g_spActorRoot);
#ifdef PIRATES_MODERN
                srand((unsigned int)GetElapsedTimeMs());  // a seed: whole ms
#else
                srand(GetElapsedTimeMs());
#endif
                break;
            case TSC_FOREIGNER:
                g_townSceneModels[i] = CreateCrewModel(-1, CREW_MODEL_FOREIGNER, cityIndex);
                break;
            case TSC_BARTENDER:
                g_townSceneModels[i] = CreateBartenderModel(cityIndex,
                                                            GetCrewModelNation(CREW_MODEL_BARTENDER, cityIndex));
                break;
            case TSC_GOVERNOR:
                g_townSceneModels[i] = CreateCrewModel(-1, CREW_MODEL_GOVERNOR, cityIndex);
                break;
            case TSC_BUTLER:
                g_townSceneModels[i] = CreateButlerModel(GetCrewModelNation(CREW_MODEL_BUTLER, cityIndex));
                break;
            case TSC_DAUGHTER:
                g_townSceneModels[i] = CreateDaughterModel(cityIndex, (cityIndex & 1) + 1,
                                                           g_cities[cityIndex].daughterBeauty & 3,
                                                           DAUGHTER_POSE_GOVERNOR);
                break;
            case TSC_CREWMAN2:
                g_townSceneModels[i] = CreateCrewmanModel(CREWMAN_TAVERN, 2, cityIndex, NULL, NULL, NULL, -1,
                                                          g_spActorRoot);
                break;
            case TSC_CREWMAN3:
                srand(cityIndex);
                g_townSceneModels[i] = CreateCrewmanModel(CREWMAN_TAVERN, 3, cityIndex, NULL, NULL, NULL, -1,
                                                          g_spActorRoot);
#ifdef PIRATES_MODERN
                srand((unsigned int)GetElapsedTimeMs());  // a seed: whole ms
#else
                srand(GetElapsedTimeMs());
#endif
                break;
            case TSC_BOX:
                g_townSceneModels[i] = new SceneModel(g_spActorRoot, "box_coin.kfm", 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                                      0, 0, TOWN_SCENE_MODEL_FLAGS);
                break;
            case TSC_PROPS:
                g_townSceneModels[i] = CreateGovernorPropsModel(cityIndex);
                break;
            case TSC_ANNOYING_CAPTAIN: {
                SceneModel* model = CreateCrewModel(-1, CREW_MODEL_ANNOYING_CAPTAIN, cityIndex);
                g_duelSwordModel = g_cityStats[cityIndex].nation + NATION_SWORD_MODEL_FIRST;
#ifdef PIRATES_DC
                if (g_duelSwordModel >= DUEL_SWORD_MODEL_COUNT) {
                    g_duelSwordModel = NATION_SWORD_MODEL_FIRST;  // Jesuits and Venice: the Spanish sword
                }
#endif
                g_townSceneModels[i] = model;
                AttachDuelSword(model);
                break;
            }
            case TSC_EXTRA_A:
                g_townSceneModels[i] = new SceneModel(g_spActorRoot, "inter_char_left_1.kfm", 0, 0, 0, 0,
                                                      MODEL_WHITE, 0, 0, 0, 0, TOWN_SCENE_MODEL_FLAGS);
                break;
            case TSC_EXTRA_B:
                g_townSceneModels[i] = new SceneModel(g_spActorRoot, "inter_char_left_2.kfm", 0, 0, 0, 0,
                                                      MODEL_WHITE, 0, 0, 0, 0, TOWN_SCENE_MODEL_FLAGS);
                break;
            case TSC_EXTRA_C:
                g_townSceneModels[i] = new SceneModel(g_spActorRoot, "inter_char_left_3.kfm", 0, 0, 0, 0,
                                                      MODEL_WHITE, 0, 0, 0, 0, TOWN_SCENE_MODEL_FLAGS);
                break;
            case TSC_EXTRA_D:
                g_townSceneModels[i] = new SceneModel(g_spActorRoot, "inter_char_left_4.kfm", 0, 0, 0, 0,
                                                      MODEL_WHITE, 0, 0, 0, 0, TOWN_SCENE_MODEL_FLAGS);
                break;
            case TSC_CUTLASS: {
                SceneModel* model = new SceneModel(g_spActorRoot, "tav_cutlass.kfm", 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                                   0, 0, TOWN_SCENE_MODEL_FLAGS);
                g_duelSwordModel = g_cityStats[cityIndex].nation + NATION_SWORD_MODEL_FIRST;
#ifdef PIRATES_DC
                if (g_duelSwordModel >= DUEL_SWORD_MODEL_COUNT) {
                    g_duelSwordModel = NATION_SWORD_MODEL_FIRST;  // Jesuits and Venice: the Spanish sword
                }
#endif
                g_townSceneModels[i] = model;
                AttachDuelSword(model);
                break;
            }
        }
        if (g_townSceneModelChoice == TOWN_SCENE_TAVERN) {
            LightTavernCharacter(g_townSceneModel0, i, g_townSceneModels[i]);
        }
    }
    memset(g_townSceneCues, 0, sizeof(g_townSceneCues));
}

void RedressTownScenePlayer(int cityIndex, int nation)
{
    SceneModel*& player = g_townSceneModels[TSC_PLAYER];
    if (player != NULL) {
        delete player;
        player = NULL;
    }
    const char* path = g_townSceneModelChoice == TOWN_SCENE_TAVERN ? "tav_player_character.kfm" : "pc_govm.kfm";
    player = LoadCharacterModel(g_spActorRoot, path, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0, 0);
    char cityNation = g_cityStats[cityIndex].nation;
#ifdef PIRATES_DC
    int dcRank, dcNation;
    if ((nation == -1 || nation == NAT_Venice) && DcVenetianDress(cityIndex, &dcRank, &dcNation)) {
        DressPlayerModel(player, (eRank)dcRank, (eNation)dcNation, g_player.aging);
        return;
    }
#endif
    if (cityNation < NAT_Pirate) {
        if (nation == -1) {
            nation = cityNation;
        }
        int promotion = (unsigned char)g_player.promotions[nation];
        eRank rank;
        if (promotion < R_None) {
            rank = R_None;
        } else if (promotion > R_Duke) {
            rank = R_Duke;
        } else {
            rank = (eRank)promotion;
        }
        DressPlayerModel(player, rank, (eNation)nation, g_player.aging);
    } else {
        DressPlayerModel(player, R_None, (eNation)g_player.allegiance, g_player.aging);
    }
}

static void DeleteTownSceneModel(SceneModel*& model)
{
    if (model != NULL) {
        delete model;
        model = NULL;
    }
}

void EndTownScene()
{
    PopScreenState();
    SetBackgroundColor(s_townSceneSavedBackground);
    g_lightDirection = g_sceneSavedShadow;
    for (int i = TSC_CAMERA; i < TSC_COUNT; i++) {
        if ((g_townSceneCharacters[i].places & (1 << g_townSceneModelChoice)) == 0) {
            continue;
        }
        if (i == TSC_CAMERA) {
            if (g_townSceneModelChoice == TOWN_SCENE_TAVERN) {
                SetCameraNearFar(g_spCamera, s_townSceneSavedNearPlane, s_townSceneSavedFarPlane);
                SetFogDepthPercent(s_townSceneSavedFogDepth);
                SetFogColor(s_townSceneSavedFogColor);
            }
            PopCamera();
        }
        DeleteTownSceneModel(g_townSceneModels[i]);
    }
    if (g_townSceneModelChoice == TOWN_SCENE_TAVERN) {
        g_townSceneModel0->ClearLitNode(g_spActorRoot);
        RemoveEffectFromDummies(g_townSceneModel0, "fx_lantern", g_fxLanternTemplate);
        RemoveEffectFromDummies(g_townSceneModel0, "fx_candle", g_fxCandleTemplate);
        RemoveEffectFromDummies(g_townSceneModel0, "fx_fireplace", g_fxFireplaceTemplate);
        RemoveTimedEffectsPlaying(g_fxLanternTemplate);
        RemoveTimedEffectsPlaying(g_fxCandleTemplate);
        RemoveTimedEffectsPlaying(g_fxFireplaceTemplate);
        DeleteTownSceneModel(g_fxLanternTemplate);
        DeleteTownSceneModel(g_fxCandleTemplate);
        DeleteTownSceneModel(g_fxFireplaceTemplate);
        DeleteTownSceneModel(g_townSceneModel0);
    } else if (g_townSceneModelChoice == TOWN_SCENE_MANSION) {
        g_townSceneModel1->ClearLitNode(g_spActorRoot);
        DeleteTownSceneModel(g_townSceneModel1);
        unsigned int vertexShader;
        unsigned int pixelShader;
        GetSupportedShaderVersions(&vertexShader, &pixelShader);
        if (pixelShader > STUDY_REFLECTION_MIN_PIXEL_SHADER) {
            g_studyFloorReflection.Release();
        }
    }
    if (g_townSceneModelChoice == TOWN_SCENE_TAVERN || g_townSceneModelChoice == TOWN_SCENE_MANSION) {
        PopWorldLights();
    }
    g_bUpdateEffects = 1;
    g_pendingScreenFlash = 0.0f;
    if (g_spTownSceneLetterbox != NULL) {
        g_spTownSceneLetterbox->Unload();
        g_spTownSceneLetterbox = NULL;
    }
}

// ---- The scene's drawing

// The letterbox: a black band a third of the window and 82 more high along the bottom.
static const unsigned int TOWN_LETTERBOX_COLOUR = 0xff000000;
static const unsigned int TOWN_LETTERBOX_LOAD_FLAGS = 0xc0;
static const int TOWN_LETTERBOX_EXTRA_HEIGHT = 82;
static const unsigned int TOWN_FRAME_MS = 30;
// The study's camera range while the scene walks.
static const float STUDY_NEAR_PLANE = 20.0f;
static const float STUDY_FAR_PLANE = 2000.0f;
// The rooms' place while the scene walks: the tavern stands on its side.
static const int TAVERN_WALK_ROOM_Z = 95;
static const float TAVERN_WALK_ROOM_TURN = 1.5707964f;
static const int STUDY_WALK_ROOM_Z = 165;
// The walking scene's camera looks down at 100 degrees from its distance, with a field of view of 60 degrees; its
// height steps are 10 units. Binary angles (2^32 to a full turn).
static const int TOWN_CAMERA_TILT = 0x471c71c7;
static const int TOWN_CAMERA_PITCH = 0x71c71c7;
static const int TOWN_CAMERA_FOV = 0x2aaaaaaa;
static const int TOWN_CAMERA_MAX_DISTANCE = 32000;
static const int TOWN_CAMERA_TOP_STEP = 6;
static const int TOWN_CAMERA_STEP_HEIGHT = 10;
// A slot has arrived within this many units (the larger offset plus half the smaller one); it walks this far a frame
// along each axis it moves on.
static const int TOWN_CUE_ARRIVED = 3;
static const int TOWN_CUE_STRIDE = 2;
// A resting character starts its idle animation on one frame in this many.
static const int TOWN_IDLE_FIDGET_CHANCE = 30;
#ifdef PIRATES_MODERN
// The walking scene runs on the frame's time (core/FrameTime.h), TOWN_FRAME_MS being the frame it was made for: the
// camera's four values and their rates in full, each slot's walk with the part of a unit a frame leaves over (its
// animation time is exact, TownSceneCue::timeMs). A camera value that differs from the one last written was set from
// outside (a new target's heading wrapped, the scene reset) and is taken up as it is.
static double s_townCameraValues[4];
static double s_townCameraRatesFull[4];
static int s_townCameraWritten[4];
static double s_townCueStrideCarry[TSC_COUNT];

// One of the camera's values one frame further toward its target (StepTurnRate's acceleration 1, up to maxRate a
// tick); it stops at the target rather than pass it in a long frame.
static void StepTownCameraValue(int index, int& value, int target, int maxRate, double ticks)
{
    if (value != s_townCameraWritten[index]) {
        s_townCameraValues[index] = value;
    }
    double& current = s_townCameraValues[index];
    double& rate = s_townCameraRatesFull[index];
    rate = StepTurnRateFrame(current, target, rate, 1.0, maxRate, 0.0, ticks);
    double next = current + rate * ticks;
    if ((rate > 0.0 && next > target) || (rate < 0.0 && next < target)) {
        next = target;
        rate = 0.0;
    }
    current = next;
    value = (int)floor(current + 0.5);
    s_townCameraWritten[index] = value;
}
#endif
// g_tavernHighlightMask's bits: the patrons under the mouse, and the study's props.
static const int TAVERN_HIGHLIGHT_RECRUITS = 0x1;
static const int TAVERN_HIGHLIGHT_FOREIGNER = 0x2;
static const int TAVERN_HIGHLIGHT_BARMAID = 0x4;
static const int TAVERN_HIGHLIGHT_BARTENDER = 0x8;
static const int TAVERN_HIGHLIGHT_PROPS = 0x1000;
// The props' "butler_idle_grapes_out", played while the mouse is over them.
static const int STUDY_PROPS_ANIM_GRAPES_OUT = 1041;
// A walking character turns to one of the eight directions (eDirection), 45 degrees apart.
static const int TOWN_DEGREES_PER_DIRECTION = 45;
// g_townSceneRomance at which the daughter is no longer in her father's study.
static const int ROMANCE_DAUGHTER_GONE = 5;

// Degrees to a binary angle, wrapping past a full turn as the original's conversion does.
static __forceinline int DegreesToBinaryAngle(int degrees)
{
    return (int)(__int64)(degrees * ANGLE_UNITS_PER_DEGREE);
}

// The turn the walking scene draws a character with for its heading in degrees.
static __forceinline NiMatrix3 TownSceneHeading(int heading)
{
    const double binaryAngleToRadians = 2.0 * 3.14159265358979323846 / 4294967296.0;
    return MakeEulerRotation((float)(DegreesToBinaryAngle(heading + 180) * binaryAngleToRadians), 0.0f, 0.0f);
}

static __forceinline int AnimationLengthMs(SceneModel* model, int animation)
{
    return (int)(model->GetAnimationDuration(animation) * 1000.0f);
}

void SetTavernLighting(int lightSet)
{
    if (g_townSceneModelChoice != TOWN_SCENE_TAVERN) {
        return;
    }
    g_townSceneModel0->SetLightSet(lightSet);
    String node;
    node.Format("shadow_%02d", lightSet);
    NiPoint3 shadowPoint;
    shadowPoint = GetNodePosition(g_townSceneModel0, node.m_chars);
    for (int i = 0; i < TSC_COUNT; i++) {
        if (g_townSceneModels[i] != NULL) {
            g_townSceneModels[i]->m_shadowPoint = shadowPoint;
        }
    }
}

void PlayTownSceneAnimation(int animation)
{
    WaitCursor waitCursor;
    AssetStream unusedStream;
    g_townSceneAnimation = animation;
    g_townSceneActiveAnimation = animation;
#ifdef PIRATES_MODERN
    double now = GetElapsedTimeMs();
    g_bTownSceneAnimating = 1;
    g_townSceneAnimationStartMs = (int)now;  // whole ms: a stamp nothing reads
#else
    int now = GetElapsedTimeMs();
    g_bTownSceneAnimating = 1;
    g_townSceneAnimationStartMs = now;
#endif
    for (int i = 0; i < TSC_COUNT; i++) {
        g_townSceneCues[i].animation = g_townSceneActiveAnimation;
        g_townSceneCues[i].startMs = now;
    }
}

int SetTownSceneText(const char* text, int set)
{
    strcpy(g_townSceneDialogText, text);
    g_townSceneTextPending = set;
    return set;
}

// A tavern patron's highlight: TOWN_ANIM_HIGHLIGHT from its start while the mouse is over the patron; when it leaves,
// the same animation run back from where it was. Returns the animation to play.
#ifdef PIRATES_MODERN
static __forceinline int HighlightPatron(TownSceneCue& cue, int animation, int bit, double elapsedMs, int lengthMs,
                                         bool& reversed)
#else
static __forceinline int HighlightPatron(TownSceneCue& cue, int animation, int bit, int elapsedMs, int lengthMs,
                                         bool& reversed)
#endif
{
    if (g_tavernHighlightMask & bit) {
        animation = cue.animation;
        if (animation != TOWN_ANIM_HIGHLIGHT && animation != TOWN_ANIM_HIGHLIGHT_LOOP) {
            animation = TOWN_ANIM_HIGHLIGHT;
            cue.startMs = GetElapsedTimeMs();
        }
        return animation;
    }
    if (cue.animation == TOWN_ANIM_HIGHLIGHT_LOOP) {
        cue.startMs = GetElapsedTimeMs();
    } else if (animation != TOWN_ANIM_HIGHLIGHT && cue.animation != TOWN_ANIM_HIGHLIGHT) {
        return animation;
    }
    reversed = true;
    if ((s_townScenePrevHighlightMask & bit) && cue.animation != TOWN_ANIM_HIGHLIGHT_LOOP) {
        cue.startMs += elapsedMs * 2 - lengthMs;
    }
    return TOWN_ANIM_HIGHLIGHT;
}

unsigned int DrawTownSceneCharacters()
{
    if (g_gameFlags & GF_InTownScene) {
        int band = g_hudHeight / 3;
#ifdef PIRATES_MODERN
        // Widescreen: the band spans the whole screen and reaches its bottom edge; vanilla's is 640 + 2 HUD units
        // wide from the HUD's left edge.
        int screenX;
        int screenY;
        int screenWidth;
        int screenHeight;
        GetHudScreenRect(&screenX, &screenY, &screenWidth, &screenHeight);
        if (g_spTownSceneLetterbox == NULL) {
            g_spTownSceneLetterbox = new SceneModel(g_spInterfaceRoot, NULL, 0, 0, screenWidth + 2,
                                                    band + TOWN_LETTERBOX_EXTRA_HEIGHT - screenY,
                                                    TOWN_LETTERBOX_COLOUR, 0, 0, 0, 0, TOWN_LETTERBOX_LOAD_FLAGS);
        }
        DrawHudModelAt(g_spTownSceneLetterbox, screenX, g_hudHeight - band - (TOWN_LETTERBOX_EXTRA_HEIGHT - 1), 100);
#else
        if (g_spTownSceneLetterbox == NULL) {
            g_spTownSceneLetterbox = new SceneModel(g_spInterfaceRoot, NULL, 0, 0, g_hudWidth + 2,
                                                    band + TOWN_LETTERBOX_EXTRA_HEIGHT, TOWN_LETTERBOX_COLOUR, 0, 0, 0,
                                                    0, TOWN_LETTERBOX_LOAD_FLAGS);
        }
        DrawHudModelAt(g_spTownSceneLetterbox, 0, g_hudHeight - band - (TOWN_LETTERBOX_EXTRA_HEIGHT - 1), 100);
#endif
    }
    if (g_townSceneModelChoice == TOWN_SCENE_TAVERN) {
        g_townSceneModel0->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, -1, g_sceneTimeMs);
    } else if (g_townSceneModelChoice == TOWN_SCENE_MANSION) {
        if (g_townSceneModel1 != NULL) {
            g_townSceneModel1->m_bLightsScene = true;
            g_townSceneModel1->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, -1, g_sceneTimeMs);
        }
        DrawStudyFloorReflection();
    }

    bool startedShown = false;
    for (int i = 0; i < TSC_COUNT; i++) {
        if ((g_townSceneCharacters[i].places & (1 << g_townSceneModelChoice)) == 0) {
            continue;
        }
        if ((i == TSC_ANNOYING_CAPTAIN || i == TSC_CUTLASS)
            && (g_cityStats[g_lastCityVisited].flags & CF_HasAnnoyingCaptainInTavern) == 0) {
            continue;
        }
        if (i == TSC_DAUGHTER && g_townSceneRomance == ROMANCE_DAUGHTER_GONE) {
            continue;
        }
        SceneModel* model = g_townSceneModels[i];
        TownSceneCue& cue = g_townSceneCues[i];
        int animation = cue.animation;
        bool drawPastEnd = true;
        bool advance = true;
        bool reversed = false;
        int lengthMs = AnimationLengthMs(model, animation);
#ifdef PIRATES_MODERN
        double elapsedMs = GetElapsedTimeMs() - cue.startMs;  // exact: the poses
#else
        int elapsedMs = GetElapsedTimeMs() - cue.startMs;
#endif
        int active = g_townSceneActiveAnimation;
        if (g_townSceneModelChoice == TOWN_SCENE_TAVERN
            && ((active >= TOWN_ANIM_AFTER_FIRST && active < TOWN_ANIM_AFTER_END) || active == TOWN_ANIM_IDLE
                || active == TOWN_ANIM_IDLE_PATRON)
            && i != TSC_PLAYER) {
            animation = TOWN_ANIM_IDLE_PATRON;
            if (i == TSC_CAPTAIN || i == TSC_CREWMAN || i == TSC_CREWMAN2 || i == TSC_CREWMAN3) {
                switch (g_tavernRecruitResult) {
                    case TAVERN_RECRUITS_ABSENT:
                        animation = TOWN_ANIM_RECRUITS_LEFT;
                        break;
                    case TAVERN_RECRUITS_WAITING:
                    case TAVERN_RECRUITS_DECLINED:
                        animation = HighlightPatron(cue, TOWN_ANIM_IDLE_PATRON, TAVERN_HIGHLIGHT_RECRUITS, elapsedMs,
                                                    lengthMs, reversed);
                        break;
                    case TAVERN_RECRUITS_JOINED:
                        animation = TOWN_ANIM_RECRUITS_JOINED;
                        if (i != TSC_CAPTAIN) {
                            advance = false;
                            drawPastEnd = false;
                        }
                        break;
                }
            }
            switch (i) {
                case TSC_BARMAID:
                case TSC_ANNOYING_CAPTAIN:
                case TSC_CUTLASS:
                    if (g_cityStats[g_lastCityVisited].flags & CF_HasAnnoyingCaptainInTavern) {
                        animation = TOWN_ANIM_ANNOYING_CAPTAIN;
                        break;
                    }
                    animation = HighlightPatron(cue, animation, TAVERN_HIGHLIGHT_BARMAID, elapsedMs, lengthMs,
                                                reversed);
                    break;
                case TSC_FOREIGNER:
                    animation = HighlightPatron(cue, animation, TAVERN_HIGHLIGHT_FOREIGNER, elapsedMs, lengthMs,
                                                reversed);
                    break;
                case TSC_BARTENDER:
                    animation = HighlightPatron(cue, animation, TAVERN_HIGHLIGHT_BARTENDER, elapsedMs, lengthMs,
                                                reversed);
                    break;
            }
            cue.animation = animation;
        }

        lengthMs = AnimationLengthMs(model, animation);
        elapsedMs = GetElapsedTimeMs() - cue.startMs;
        if (i != TSC_CAMERA && lengthMs != 0) {
            // While a box waits on the scene, a character that has played its animation out holds the last frame and
            // ends the box's wait.
            SceneModelAnimation* playing = model->GetAnimation(animation);
            if ((playing == NULL || playing->m_cycleType != NiTimeController::LOOP || g_sceneEndsBoxWait == 2)
                && elapsedMs >= lengthMs && g_sceneEndsBoxWait != 0) {
                g_messageBoxStartMs = 0;
                elapsedMs = lengthMs - 1;
            }
        }
        bool finished;
        if (lengthMs == 0) {
            finished = true;
        } else if (elapsedMs < lengthMs) {
            finished = false;
        } else {
            SceneModelAnimation* playing = model->GetAnimation(animation);
            finished = playing == NULL || playing->m_cycleType != NiTimeController::LOOP;
        }
        if (finished) {
            if (animation == TOWN_ANIM_RECRUITS_JOINED && i != TSC_CAPTAIN) {
                g_tavernRecruitResult = TAVERN_RECRUITS_ABSENT;
            }
            if (advance) {
                // The conversation's next step, else its first, else the person's first, else rest.
                int next = animation + 1;
                lengthMs = AnimationLengthMs(model, next);
                if (reversed || lengthMs == 0) {
                    next = animation;
                    if (i == TSC_PROPS) {
                        if ((g_tavernHighlightMask & TAVERN_HIGHLIGHT_PROPS) == 0) {
                            continue;
                        }
                        next = STUDY_PROPS_ANIM_GRAPES_OUT;
                        lengthMs = g_townSceneModels[TSC_PROPS]->GetAnimationKeyTimeMs(next, NULL);
                        if (lengthMs != 0) {
                            goto start;
                        }
                    }
                    next -= next % 100;
                    if (i != TSC_CAMERA) {
                        next++;
                    }
                    lengthMs = AnimationLengthMs(model, next);
                    if (lengthMs == 0) {
                        next -= next % 1000;
                        if (i != TSC_CAMERA) {
                            next++;
                        }
                        lengthMs = model->GetAnimationKeyTimeMs(next, NULL);
                        if (lengthMs == 0) {
                            next = i != TSC_CAMERA;
                        }
                    }
                }
            start:
                cue.startMs = GetElapsedTimeMs();
                cue.animation = next;
                animation = next;
                elapsedMs = 0;
            }
        }

        if (i != TSC_CAMERA && animation == g_townSceneAnimation) {
            startedShown = true;
        }
        // The study hides a character with nothing to play (TOWN_ANIM_REST); the player must stay visible -- a town
        // rig retargeting the conversation (m_bRetargetAtRest) can land on rest between cues, as can any player whose
        // next part has no animation. The rest-skip exempts the player slot.
        if (g_townSceneModelChoice == TOWN_SCENE_MANSION && animation == TOWN_ANIM_REST && i != TSC_PLAYER) {
            continue;
        }
        if (i == TSC_CAMERA) {
            if (g_townSceneModelChoice == TOWN_SCENE_TAVERN && animation % 100 == 1) {
                animation--;
            }
            PoseSceneCamera(g_townSceneModels[TSC_CAMERA], animation, elapsedMs);
            if (animation == TOWN_ANIM_IDLE) {
                DrawContinueButton(g_hudHeight - 48, 0, g_hudWidth - 48, -1);
            }
        } else {
            if (reversed) {
#ifdef PIRATES_MODERN
                elapsedMs = (int)(model->GetAnimationDuration(animation) * 1000.0f) - elapsedMs;
#else
                elapsedMs = -elapsedMs - (int)(model->GetAnimationDuration(animation) * -1000.0f);
#endif
                if (elapsedMs < 0) {
                    elapsedMs = 0;
                }
                if (elapsedMs > lengthMs - 1) {
                    elapsedMs = lengthMs - 1;
                }
            }
            if (drawPastEnd || elapsedMs < lengthMs) {
                g_townSceneModels[i]->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, animation, elapsedMs);
            }
        }
    }

    if (g_pendingScreenFlash < 0.0f && !startedShown) {
        g_pendingScreenFlash = 0.0f;
    }
    // The modern build's frames are paced at the present (render/FramePacing.h); the animations run on the clock.
#ifndef PIRATES_MODERN
    while (GetElapsedTimeMs() - g_sceneTimeMs < TOWN_FRAME_MS) {
    }
#endif
    g_sceneTimeMs = GetElapsedTimeMs();
    s_townScenePrevHighlightMask = g_tavernHighlightMask;
#ifdef PIRATES_MODERN
    return (unsigned int)g_sceneTimeMs;  // whole ms: no caller reads it
#else
    return g_sceneTimeMs;
#endif
}

unsigned int DrawTownScene()
{
    if (g_townSceneModelChoice == TOWN_SCENE_TAVERN) {
        SetCameraNearFar(g_spCamera, TAVERN_NEAR_PLANE, g_tavernFarPlane);
    } else {
        SetCameraNearFar(g_spCamera, STUDY_NEAR_PLANE, STUDY_FAR_PLANE);
    }
    if (g_bTownSceneAnimating != 0 || g_townSceneActiveAnimation != TOWN_ANIM_NONE) {
        return DrawTownSceneCharacters();
    }
    g_townSceneActiveAnimation = TOWN_ANIM_NONE;
    if (g_townSceneModelChoice == TOWN_SCENE_TAVERN) {
        g_townSceneModel0->Draw(0, 0, TAVERN_WALK_ROOM_Z, MakeEulerRotation(TAVERN_WALK_ROOM_TURN, 0.0f, 0.0f), 100,
                                -1, g_sceneTimeMs);
    } else if (g_townSceneModelChoice == TOWN_SCENE_MANSION) {
        g_townSceneModel1->Draw(0, 0, STUDY_WALK_ROOM_Z, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, -1, g_sceneTimeMs);
    }

    int walked = 0;
    bool busy = false;
#ifdef PIRATES_MODERN
    double ticks = FrameTicks(TOWN_FRAME_MS);
#endif
    for (int slot = 0; slot < TSC_COUNT; slot++) {
        TownSceneCue& cue = g_townSceneCues[slot];
        TownSceneCue& target = g_townSceneCueTargets[slot];
        if (cue.character == 0) {
            continue;
        }
        if (cue.character == TSC_CAMERA) {
            if (target.heading > 180) {
                target.heading -= 360;
            }
            if (cue.heading > 180) {
                cue.heading -= 360;
            }
#ifdef PIRATES_MODERN
            StepTownCameraValue(0, cue.x, target.x, 3, ticks);
            StepTownCameraValue(1, cue.y, target.y, 3, ticks);
            StepTownCameraValue(2, cue.animation, target.animation, 3, ticks);
            StepTownCameraValue(3, cue.heading, target.heading, 5, ticks);
#else
            s_townCameraRates[0] = StepTurnRate(cue.x, target.x, s_townCameraRates[0], 1, 3, 0);
            cue.x += s_townCameraRates[0];
            s_townCameraRates[1] = StepTurnRate(cue.y, target.y, s_townCameraRates[1], 1, 3, 0);
            cue.y += s_townCameraRates[1];
            s_townCameraRates[2] = StepTurnRate(cue.animation, target.animation, s_townCameraRates[2], 1, 3, 0);
            cue.animation += s_townCameraRates[2];
            s_townCameraRates[3] = StepTurnRate(cue.heading, target.heading, s_townCameraRates[3], 1, 5, 0);
            cue.heading += s_townCameraRates[3];
#endif
            continue;
        }
        if (g_bTownSceneCuesWalk) {
            int x = cue.x;
            int dx = target.x - x;
            int dy = target.y - cue.y;
            int adx = abs(dx);
            int ady = abs(dy);
            int distance = adx > ady ? ady + adx * 2 : adx + ady * 2;
            if (distance / 2 > TOWN_CUE_ARRIVED) {
                int direction;
                if (abs(dx) == abs(dy)) {
                    direction = GetDirectionFromVector(dx, dy);
                } else if (abs(dx) > abs(dy)) {
                    direction = dx > 0 ? DIR_E : DIR_W;
                } else {
                    direction = dy > 0 ? DIR_N : DIR_S;
                }
                if (cue.heading != direction * TOWN_DEGREES_PER_DIRECTION) {
                    cue.heading = direction * TOWN_DEGREES_PER_DIRECTION;
                    cue.timeMs = 0;
                    s_townSceneAnchorX[slot] = x;
                    s_townSceneAnchorY[slot] = cue.y;
                }
#ifdef PIRATES_MODERN
                // TOWN_CUE_STRIDE a tick, the fraction of a unit carried to the next frame; a long frame stops on
                // the target's line rather than walk past it.
                double stride = TOWN_CUE_STRIDE * ticks + s_townCueStrideCarry[slot];
                int whole = (int)stride;
                s_townCueStrideCarry[slot] = stride - whole;
                int stepX = g_dirToXOffset[direction] * whole;
                int stepY = g_dirToYOffset[direction] * whole;
                cue.x = abs(stepX) > adx ? target.x : x + stepX;
                cue.y = abs(stepY) > ady ? target.y : cue.y + stepY;
#else
                cue.x = x + g_dirToXOffset[direction] * TOWN_CUE_STRIDE;
                cue.y += g_dirToYOffset[direction] * TOWN_CUE_STRIDE;
#endif
                walked |= 1;
                cue.animation = TOWN_STEP_WALK;
            } else {
                if (target.character != -1) {
                    cue = target;
                }
                target.character = -1;
            }
        }

        SceneModel* drawn;
        if ((g_townSceneCharacters[cue.character].flags & TSCF_WALK_MOVES_MODEL) && cue.animation == TOWN_STEP_WALK) {
            drawn = g_townSceneModels[cue.character]->Draw(s_townSceneAnchorX[slot], s_townSceneAnchorY[slot], 0,
                                                           TownSceneHeading(cue.heading), 100, -1, 0);
        } else {
            drawn = g_townSceneModels[cue.character]->Draw(cue.x, cue.y, 0, TownSceneHeading(cue.heading), 100, -1,
                                                           0);
        }
        int lengthMs = AnimationLengthMs(g_townSceneModels[cue.character],
                                         g_townSceneCharacters[cue.character].animations[cue.animation]);
        if (lengthMs == 0) {
#ifdef PIRATES_BUGFIX
            // The step's animation the model lacks is the one to clear (as the study's closing step does below); the
            // original clears step 0's, losing it for the rest of the game, and measures the missing one again.
            g_townSceneCharacters[cue.character].animations[cue.animation] = 0;
#else
            g_townSceneCharacters[cue.character].animations[0] = 0;
#endif
            lengthMs = AnimationLengthMs(g_townSceneModels[cue.character],
                                         g_townSceneCharacters[cue.character].animations[cue.animation]);
        }
#ifdef PIRATES_MODERN
        // The idle animation starts on one tick in TOWN_IDLE_FIDGET_CHANCE, as often a second at any frame rate; the
        // animation's time runs TOWN_FRAME_MS a tick, and a started one is at least 1 ms in (a time of 0 is resting).
        if ((cue.animation == TOWN_STEP_WALK || cue.timeMs != 0
             || ChanceOverFrame(1.0 / TOWN_IDLE_FIDGET_CHANCE, ticks) || g_townSceneModelChoice == TOWN_SCENE_MANSION)
            && lengthMs != 0) {
            cue.timeMs += TOWN_FRAME_MS * ticks;
            if (cue.timeMs == 0) {
                cue.timeMs = 1;
            }
#else
        if ((cue.animation == TOWN_STEP_WALK || cue.timeMs != 0 || rand() % TOWN_IDLE_FIDGET_CHANCE == 0
             || g_townSceneModelChoice == TOWN_SCENE_MANSION)
            && lengthMs != 0) {
            cue.timeMs += TOWN_FRAME_MS;
#endif
            if (cue.timeMs >= lengthMs) {
                cue.timeMs = 0;
                if (g_townSceneModelChoice == TOWN_SCENE_MANSION) {
                    int& stepAnimation = g_townSceneCharacters[cue.character].animations[cue.animation];
                    if (stepAnimation != 0) {
                        // The study's characters go on to the step's closing animation (the odd one), then rest.
                        if ((stepAnimation & 1) == 0) {
                            stepAnimation++;
                            if (g_townSceneModels[cue.character]->GetAnimationKeyTimeMs(stepAnimation, NULL) == 0) {
                                stepAnimation = 0;
                            }
                        }
                        cue.timeMs = 0;
                    }
                }
                s_townSceneAnchorX[slot] = cue.x;
                s_townSceneAnchorY[slot] = cue.y;
            }
        }
        if (cue.animation != TOWN_STEP_WALK) {
            s_townSceneAnchorX[slot] = cue.x;
            s_townSceneAnchorY[slot] = cue.y;
        }
        drawn->SetAnimationTime(g_townSceneCharacters[cue.character].animations[cue.animation], cue.timeMs);
        if (g_townSceneCharacters[cue.character].animations[cue.animation] != 0) {
            busy = true;
        }
    }
    if (g_pendingScreenFlash < 0.0f && !busy) {
        g_pendingScreenFlash = 0.0f;
    }

    // The camera (slot 0) stands back from the point it looks at by its distance, at its height step.
    TownSceneCue& camera = g_townSceneCues[0];
    int heading = DegreesToBinaryAngle(camera.heading);
#ifdef PIRATES_MODERN
    // The camera's timeMs is its height step, whole (only cleared: its slot never runs the animation time).
    int height = (TOWN_CAMERA_TOP_STEP - (int)camera.timeMs) * TOWN_CAMERA_STEP_HEIGHT;
#else
    int height = (TOWN_CAMERA_TOP_STEP - camera.timeMs) * TOWN_CAMERA_STEP_HEIGHT;
#endif
    int reach = SafeGetAxisAlignedDistance(TOWN_CAMERA_TILT, camera.animation);
    int x = camera.x - SafeGetAxisAlignedDistance(heading, reach);
    int y = camera.y - SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, reach);
    int distance = camera.animation;
    int scale = 1;
    while (abs(distance) > TOWN_CAMERA_MAX_DISTANCE) {
        distance /= 2;
        scale *= 2;
    }
    PlaceCamera(x, y, GetAxisAlignedDistance(TOWN_CAMERA_PITCH, distance) * scale + height, heading,
                 TOWN_CAMERA_PITCH, 0, TOWN_CAMERA_FOV);

    if (walked == 0 && strlen(g_townSceneDialogText) != 0) {
        PlayTownSceneAnimation(TOWN_ANIM_NONE);
        g_townSceneDialogText[0] = 0;
    // The modern build's frames are paced at the present (render/FramePacing.h).
#ifndef PIRATES_MODERN
    } else {
        while (GetElapsedTimeMs() - g_sceneTimeMs < TOWN_FRAME_MS) {
        }
#endif
    }
    g_sceneTimeMs = GetElapsedTimeMs();
#ifdef PIRATES_MODERN
    return (unsigned int)g_sceneTimeMs;  // whole ms: no caller reads it
#else
    return g_sceneTimeMs;
#endif
}
