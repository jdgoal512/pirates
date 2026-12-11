#include "town/TownScene.h"
#include "dc/DcVenice.h"

#include <NiTexture.h>

#include "audio/AudioControl.h"
#include "audio/GameAudio.h"
#include "battle/BattleSetup.h"
#include "core/Angles.h"
#include "core/String.h"
#include "game/CityEconomy.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "render/CameraOrbit.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/InterfaceTexture.h"
#include "render/ModelParts.h"
#include "render/SceneModel.h"
#include "render/SceneModelSetup.h"
#include "render/Widescreen.h"
#include "scene/CrewModels.h"

static const unsigned int LEADER_MODEL_WHITE = 0xffffffff;

// The scene's screen: the one it replaces without the sky and the water, with shadows. Each frame adds the backdrop
// pass for the painted backdrop.
static const int LEADER_SCENE_HIDDEN = SCREEN_DRAW_SKY | SCREEN_DRAW_WATER;
static const int LEADER_SCENE_SHOWN = SCREEN_DRAW_SHADOWS;
static const int LEADER_SCENE_DRAWN = SCREEN_DRAW_BACKDROP;

static const unsigned int LEADER_BACKDROP_COLOUR = 0xffffffff;
static const int LEADER_BACKDROP_FLAGS = HQF_BACKDROP;

// The scene light's direction: the merchant's room, the others'.
static __forceinline NiPoint3 LeaderMerchantLight()
{
    return NiPoint3(-12.0f, 8.0f, -26.0f);
}

static __forceinline NiPoint3 LeaderLight()
{
    return NiPoint3(2.0f, 9.2f, -19.8f);
}

// Where the models stand, in percent of their size: the merchant's room, the others'.
static const int LEADER_MODEL_SIZE = 100;
static const int LEADER_MERCHANT_X = 450;
static const int LEADER_MERCHANT_FLOOR_Y = 92;
static const int LEADER_MERCHANT_Y = 80;
static const int LEADER_X = 410;
static const int LEADER_FLOOR_Y = 162;
static const int LEADER_Y = 150;
// The merchant and the player lean back by 10 degrees (2^32 to a turn).
static const int LEADER_MERCHANT_TILT = (int)0xf8e38e39;

// The camera looks at (430, 20, 85) from 200 away, turned by -45 degrees, down by 30 degrees in the merchant's room
// and 10 in the others; its field of view is 45 degrees.
static const float LEADER_NEAR_PLANE = 25.0f;
static const float LEADER_FAR_PLANE = 666.0f;
static const int LEADER_CAMERA_X = 430;
static const int LEADER_CAMERA_Y = 20;
static const int LEADER_CAMERA_Z = 85;
static const int LEADER_CAMERA_HEADING = (int)0xe0000000;
static const int LEADER_MERCHANT_CAMERA_PITCH = 0x15555555;
static const int LEADER_CAMERA_PITCH = 0x071c71c7;
static const int LEADER_CAMERA_DISTANCE = 200;
static const int LEADER_CAMERA_FOV = 0x20000000;

// The models' nation letters: the settlements' and mayors' by Spanish .. Dutch, the merchants' with the pirates'.
static const int LEADER_LAST_NATION = NAT_Dutch;
static const int LEADER_LAST_NATION_PIRATES = NAT_Pirate;
// Set in the data, never written: a pirate settlement's mayor would be a pirate one (there is none), a pirate haven's
// merchant is.
static bool s_bLeaderScenePirateMayor = false;
static bool s_bLeaderScenePirateMerchant = true;
static const char* s_merchantModelFormat = "merchant_%c.kfm";

int g_leaderSceneAnimation = LEADER_REQUEST_NONE;
int g_leaderScenePlayingAnim;
int g_leaderScenePrevAnim;
int g_leaderSceneQueuedAnim;
bool g_bLeaderSceneIsMerchant;
bool g_bLeaderSceneIsSettlement;
bool g_bLeaderSceneIsMission;
bool g_bLeaderSceneIsVillage;
float g_leaderSceneFlash;

// The person and the player; the backdrop's floor and lights are g_sceneBackdrop (the plunder scene's).
static SceneModel* s_pLeaderSceneLeader;
static SceneModel* s_pLeaderScenePlayer;
static NiTexturePtr s_spLeaderSceneBackdrop;
// The animation the leader returns to between the others.
static int s_leaderSceneIdleAnim;

void BeginLeaderScene(int cityIndex, bool bMerchant)
{
    WaitCursor waitCursor;
    PushScreenState((g_screenId & ~LEADER_SCENE_HIDDEN) | LEADER_SCENE_SHOWN);
    g_sceneSavedShadow = g_lightDirection;
    g_bLeaderSceneIsVillage = cityIndex != -1 && g_cityStats[cityIndex].nation == NAT_Indian;
    g_bLeaderSceneIsMission = cityIndex != -1 && g_cityStats[cityIndex].nation == NAT_Jesuit;
    g_bLeaderSceneIsSettlement = cityIndex != -1 && g_cityStats[cityIndex].type == CT_Settlement;
    g_bLeaderSceneIsMerchant = bMerchant;
    int width = 0;
    int height = 0;

    if (g_bLeaderSceneIsVillage) {
        NiPoint3 light = LeaderLight();
        g_lightDirection = light;
        g_sceneBackdrop = new SceneModel("native_floor&lights.nif", SMF_BACKGROUND, g_spSetRoot, 0, 0, 0, 0,
                                         LEADER_MODEL_WHITE, 0, 0, 0, 0);
        s_spLeaderSceneBackdrop = LoadInterfaceTexture("native_back.dds", 0, 0, &width, &height);
    } else if (g_bLeaderSceneIsMission) {
        NiPoint3 light = LeaderLight();
        g_lightDirection = light;
        g_sceneBackdrop = new SceneModel(g_spSetRoot, "mission_floor&lights.nif", 0, 0, 0, 0, LEADER_MODEL_WHITE,
                                         0, 0, 0, 0);
        s_spLeaderSceneBackdrop = LoadInterfaceTexture("mission_back.dds", 0, 0, &width, &height);
    } else if (g_bLeaderSceneIsSettlement && !g_bLeaderSceneIsMerchant) {
        NiPoint3 light = LeaderLight();
        SwapLightDirection(light);
        g_sceneBackdrop = new SceneModel(g_spSetRoot, "settlement_floor&lights.nif", 0, 0, 0, 0,
                                         LEADER_MODEL_WHITE, 0, 0, 0, 0);
        String texture;
        texture.Format("my_%c_settlement.dds", DcNationLetter("sefd", g_cityStats[cityIndex].nation));
        s_spLeaderSceneBackdrop = LoadInterfaceTexture(texture.m_chars, 0, 0, &width, &height);
    } else {
        NiPoint3 light = LeaderMerchantLight();
        g_lightDirection = light;
        g_sceneBackdrop = new SceneModel(g_spSetRoot, "Merchant_floor&lights.nif", 0, 0, 0, 0, LEADER_MODEL_WHITE,
                                         0, 0, 0, 0);
        s_spLeaderSceneBackdrop = LoadInterfaceTexture("Merchant_01.dds", 0, 0, &width, &height);
    }
    g_sceneBackdrop->SetLitNode(g_spActorRoot);

    if (g_bLeaderSceneIsVillage) {
        s_pLeaderSceneLeader = new SceneModel("nat_village_chief.kfm", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0,
                                              LEADER_MODEL_WHITE, 0, 0, 0, 0);
        s_pLeaderScenePlayer = LoadCharacterModel(g_spActorRoot, "nat_village_pc.kfm", 0, 0, 0, 0,
                                                  LEADER_MODEL_WHITE, SMF_BACKGROUND, 0, 0, 0, 0);
    } else if (g_bLeaderSceneIsMission) {
        const char* abbot;
        if (cityIndex != -1 && (g_cityStats[cityIndex].flags & CF_SpecialAbbot) != 0) {
            abbot = "mission_abbott_2.kfm";
        } else {
            abbot = "mission_abbott.kfm";
        }
        s_pLeaderSceneLeader = new SceneModel(g_spActorRoot, abbot, 0, 0, 0, 0, LEADER_MODEL_WHITE, 0, 0, 0, 0);
        s_pLeaderScenePlayer = LoadCharacterModel(g_spActorRoot, "mission_pc.kfm", 0, 0, 0, 0, LEADER_MODEL_WHITE,
                                                  SMF_BACKGROUND, 0, 0, 0, 0);
    } else if (g_bLeaderSceneIsSettlement && !g_bLeaderSceneIsMerchant) {
        int nation = cityIndex == -1 ? NAT_Spanish : g_cityStats[cityIndex].nation;
        if (s_bLeaderScenePirateMayor) {
            if (nation < NAT_Spanish) {
                nation = NAT_Spanish;
            } else if (nation > LEADER_LAST_NATION_PIRATES) {
                nation = LEADER_LAST_NATION_PIRATES;
            }
        } else if (nation < NAT_Spanish) {
            nation = NAT_Spanish;
        } else if (nation > LEADER_LAST_NATION) {
            nation = LEADER_LAST_NATION;
        }
        s_pLeaderSceneLeader = CreateMayorModel(cityIndex, nation);
        s_pLeaderScenePlayer = LoadCharacterModel(g_spActorRoot, "pc_govm.kfm", 0, 0, 0, 0, LEADER_MODEL_WHITE,
                                                  SMF_BACKGROUND, 0, 0, 0, 0);
        char cityNation = g_cityStats[cityIndex].nation;
        DressPlayerModel(s_pLeaderScenePlayer, (eRank)(unsigned char)g_player.promotions[cityNation],
                         (eNation)cityNation, g_player.aging);
    } else {
        const char* cityNation = &g_cityStats[cityIndex].nation;
        int nation = *cityNation;
        if (s_bLeaderScenePirateMerchant) {
            if (nation < NAT_Spanish) {
                nation = NAT_Spanish;
            } else if (nation > LEADER_LAST_NATION_PIRATES) {
                nation = LEADER_LAST_NATION_PIRATES;
            }
        } else if (nation < NAT_Spanish) {
            nation = NAT_Spanish;
        } else if (nation > LEADER_LAST_NATION) {
            nation = LEADER_LAST_NATION;
        }
        String path;
        path.Format(s_merchantModelFormat, DcNationLetter("sefdp", nation));
        SceneModel* merchant = new SceneModel(path.m_chars, SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0,
                                              LEADER_MODEL_WHITE, 0, 0, 0, 0);
        // The pirate merchant of every other haven wears the other coat.
        if (nation == NAT_Pirate && (cityIndex & 1) != 0) {
            ReplaceTexture(merchant->GetRoot(), NULL, "merch_p_512.dds", "merch_p_var1.dds");
        }
        SimplifyForSlowMachine(merchant->GetRoot());
        s_pLeaderSceneLeader = merchant;
        s_pLeaderScenePlayer = LoadCharacterModel(g_spActorRoot, "merchant_pc.kfm", 0, 0, 0, 0, LEADER_MODEL_WHITE,
                                                  SMF_BACKGROUND, 0, 0, 0, 0);
        if (*cityNation == NAT_Pirate) {
            DressPlayerModel(s_pLeaderScenePlayer, R_None, (eNation)g_player.allegiance, g_player.aging);
        } else {
            int promotion = (unsigned char)g_player.promotions[*cityNation];
            eRank rank;
            if (promotion < R_None) {
                rank = R_None;
            } else if (promotion > R_Duke) {
                rank = R_Duke;
            } else {
                rank = (eRank)promotion;
            }
            DressPlayerModel(s_pLeaderScenePlayer, rank, (eNation)*cityNation, g_player.aging);
        }
    }

    g_leaderSceneDialogLine = -1;
    g_leaderScenePlayingAnim = LEADER_ANIM_NONE;
    g_leaderSceneQueuedAnim = LEADER_ANIM_NONE;
    g_leaderScenePrevAnim = LEADER_ANIM_NONE;
    g_leaderSceneIdleOverride = 0;
    PushWorldLightsOff();
}

// Draws the backdrop, the floor and, unless bBackdropOnly, the leader and the player timeMs into their animations;
// places the camera.
#ifdef PIRATES_MODERN
static void DrawLeaderSceneFrame(bool bBackdropOnly, double timeMs)
#else
static void DrawLeaderSceneFrame(bool bBackdropOnly, int timeMs)
#endif
{
    DrawHudQuad(s_spLeaderSceneBackdrop, 0, 0, DESIGN_WIDTH, DESIGN_HEIGHT, 0, 0, g_hudWidth,
             g_hudHeight, LEADER_BACKDROP_COLOUR, LEADER_BACKDROP_FLAGS);
#ifdef PIRATES_MODERN
    // Widescreen: the 4:3 backdrop centred with black bars; vanilla's fills a 4:3 screen.
    PillarboxFrame();
#endif
    g_screenId |= LEADER_SCENE_DRAWN;
    if (g_bLeaderSceneIsMerchant && !g_bLeaderSceneIsVillage && !g_bLeaderSceneIsMission) {
        DrawModelAt(g_sceneBackdrop, LEADER_MERCHANT_X, LEADER_MERCHANT_FLOOR_Y, 0, 0, 0, 0, LEADER_ANIM_NONE, 0,
                     LEADER_MODEL_SIZE);
        if (!bBackdropOnly) {
            int animation = g_leaderScenePlayingAnim;
            if (animation == LEADER_ANIM_MERCHANT_IDLE) {
                animation = g_leaderSceneIdleOverride;
            }
            DrawModelAt(s_pLeaderSceneLeader, LEADER_MERCHANT_X, LEADER_MERCHANT_Y, 0, LEADER_MERCHANT_TILT, 0, 0,
                         animation, timeMs, LEADER_MODEL_SIZE);
            DrawModelAt(s_pLeaderScenePlayer, LEADER_MERCHANT_X, LEADER_MERCHANT_Y, 0, LEADER_MERCHANT_TILT, 0, 0,
                         g_leaderScenePlayingAnim, timeMs, LEADER_MODEL_SIZE);
        }
        SetCameraNearFar(g_spCamera, LEADER_NEAR_PLANE, LEADER_FAR_PLANE);
        OrbitCamera(LEADER_CAMERA_X, LEADER_CAMERA_Y, LEADER_CAMERA_Z, LEADER_CAMERA_HEADING,
                    LEADER_MERCHANT_CAMERA_PITCH, LEADER_CAMERA_DISTANCE, 0, LEADER_CAMERA_FOV);
        return;
    }
    NiMatrix3 rotation = MakeEulerRotation(0.0f, 0.0f, 0.0f);
    g_sceneBackdrop->Draw(LEADER_X, LEADER_FLOOR_Y, 0, rotation, LEADER_MODEL_SIZE, LEADER_ANIM_NONE, 0);
    if (!bBackdropOnly) {
        int animation = g_leaderScenePlayingAnim;
        if (animation == LEADER_ANIM_MERCHANT_IDLE) {
            animation = g_leaderSceneIdleOverride;
        }
        DrawModelAt(s_pLeaderSceneLeader, LEADER_X, LEADER_Y, 0, 0, 0, 0, animation, timeMs, LEADER_MODEL_SIZE);
        DrawModelAt(s_pLeaderScenePlayer, LEADER_X, LEADER_Y, 0, 0, 0, 0, g_leaderScenePlayingAnim, timeMs,
                     LEADER_MODEL_SIZE);
    }
    SetCameraNearFar(g_spCamera, LEADER_NEAR_PLANE, LEADER_FAR_PLANE);
    OrbitCamera(LEADER_CAMERA_X, LEADER_CAMERA_Y, LEADER_CAMERA_Z, LEADER_CAMERA_HEADING, LEADER_CAMERA_PITCH,
                LEADER_CAMERA_DISTANCE, 0, LEADER_CAMERA_FOV);
}

static __forceinline void PlayLeaderSpeech(int script)
{
    if (g_bMusicPlaying) {
        ReleaseSound2D(&g_musicSound);
        g_bMusicPlaying = 0;
    }
    PrepareMusic(script, -1, -1, -1);
    StartPreparedMusic();
}

void UpdateLeaderScene(int animation)
{
    g_leaderSceneAnimation = LEADER_REQUEST_NONE;
    if (animation == LEADER_REQUEST_NONE) {
        animation = LEADER_REQUEST_IDLE;
    }
    int next = LEADER_ANIM_NONE;
    int idle;
    if (g_bLeaderSceneIsMission || g_bLeaderSceneIsVillage) {
        idle = LEADER_ANIM_TRADER_IDLE;
        s_leaderSceneIdleAnim = LEADER_ANIM_TRADER_IDLE;
        if (animation == LEADER_REQUEST_IDLE) {
            next = LEADER_ANIM_TRADER_IDLE;
        } else if (animation == LEADER_REQUEST_SOLD) {
            next = LEADER_ANIM_TRADER_SOLD;
        } else if (animation == LEADER_REQUEST_BOUGHT) {
            next = LEADER_ANIM_TRADER_BOUGHT;
        } else if (!g_bLeaderSceneIsMerchant) {
            next = animation;
        }
    } else if (g_bLeaderSceneIsSettlement && !g_bLeaderSceneIsMerchant) {
        idle = LEADER_ANIM_MAYOR_IDLE;
        next = animation;
        s_leaderSceneIdleAnim = LEADER_ANIM_MAYOR_IDLE;
    } else {
        idle = LEADER_ANIM_MERCHANT_IDLE;
        s_leaderSceneIdleAnim = LEADER_ANIM_MERCHANT_IDLE;
        if (animation == LEADER_REQUEST_IDLE) {
            next = LEADER_ANIM_MERCHANT_IDLE;
        } else if (animation == LEADER_REQUEST_SOLD) {
            next = LEADER_ANIM_MERCHANT_SOLD;
        } else if (animation == LEADER_REQUEST_BOUGHT) {
            next = LEADER_ANIM_MERCHANT_BOUGHT;
        }
    }

    if (g_leaderScenePlayingAnim == LEADER_ANIM_NONE) {
        g_leaderScenePlayingAnim = idle;
        if (next != LEADER_ANIM_NONE) {
            g_leaderScenePlayingAnim = next;
        }
        g_sceneTimeMs = g_currentScaledInputLogTimeMs;
        g_sceneAnimationTimeMs = 0;
    } else {
        // The merchant does not repeat himself: an animation he has just played or is playing is not queued again
        // (unless he is idle between them).
        if (!g_bLeaderSceneIsMerchant) {
            if (next != idle && next != LEADER_ANIM_NONE) {
                g_leaderSceneQueuedAnim = next;
            }
        } else if (next != idle && next != LEADER_ANIM_NONE) {
            if (next == g_leaderScenePrevAnim) {
                if (g_leaderScenePlayingAnim != idle && next != g_leaderScenePlayingAnim) {
                    g_leaderSceneQueuedAnim = next;
                }
            } else if (next != g_leaderScenePlayingAnim) {
                g_leaderSceneQueuedAnim = next;
            }
        }
        int length = s_pLeaderScenePlayer->GetAnimationDurationMs(g_leaderScenePlayingAnim);
        g_sceneAnimationTimeMs = g_currentScaledInputLogTimeMs - g_sceneTimeMs;
        if (g_sceneAnimationTimeMs > length
            || (!g_bLeaderSceneIsMerchant && g_leaderSceneQueuedAnim != s_leaderSceneIdleAnim
                && g_leaderSceneQueuedAnim != LEADER_ANIM_NONE)) {
            if (g_leaderScenePlayingAnim != s_leaderSceneIdleAnim) {
                g_leaderScenePrevAnim = g_leaderScenePlayingAnim;
            }
            g_leaderScenePlayingAnim = g_leaderSceneQueuedAnim;
            if (g_leaderSceneQueuedAnim == LEADER_ANIM_NONE) {
                g_leaderScenePlayingAnim = s_leaderSceneIdleAnim;
            }
            g_sceneTimeMs = g_currentScaledInputLogTimeMs;
            g_leaderSceneQueuedAnim = LEADER_ANIM_NONE;
            g_sceneAnimationTimeMs = 0;
            if (g_bLeaderSceneIsVillage && g_bLeaderSceneIsMerchant
                && g_leaderScenePlayingAnim == LEADER_ANIM_TRADER_GENERIC) {
                PlayLeaderSpeech(S2D_Carib_Chief_TakeThis);
            } else if (g_bLeaderSceneIsMission && g_bLeaderSceneIsMerchant
                       && g_leaderScenePlayingAnim == LEADER_ANIM_ABBOT_AMNESTY) {
                PlayLeaderSpeech(S2D_Carib_Monk_Amnesty);
            } else if (g_bLeaderSceneIsVillage && g_bLeaderSceneIsMerchant
                       && g_leaderScenePlayingAnim == LEADER_ANIM_TRADER_SOLD) {
                PlayLeaderSpeech(S2D_Carib_Chief_Sells);
            } else if (g_bLeaderSceneIsMission && g_bLeaderSceneIsMerchant
                       && g_leaderScenePlayingAnim == LEADER_ANIM_TRADER_SOLD) {
                PlayLeaderSpeech(S2D_Carib_Monk_Sells);
            } else if (g_bLeaderSceneIsVillage && g_bLeaderSceneIsMerchant
                       && g_leaderScenePlayingAnim == LEADER_ANIM_TRADER_BOUGHT) {
                PlayLeaderSpeech(S2D_Carib_Chief_Buy);
            } else if (g_bLeaderSceneIsMission && g_bLeaderSceneIsMerchant
                       && g_leaderScenePlayingAnim == LEADER_ANIM_TRADER_BOUGHT) {
                PlayLeaderSpeech(S2D_Carib_Monk_Buy);
            }
        }
    }

    if (g_leaderSceneFlash != 0.0f) {
        DrawLeaderSceneFrame(true, g_sceneAnimationTimeMs);
        g_pendingScreenFlash = g_leaderSceneFlash;
        g_leaderSceneFlash = 0.0f;
        RenderFrame(0, 0.0f, NULL);
        DrawLeaderSceneFrame(true, g_sceneAnimationTimeMs);
        return;
    }
    DrawLeaderSceneFrame(false, g_sceneAnimationTimeMs);
}

static void DeleteLeaderSceneModel(SceneModel*& model)
{
    if (model != NULL) {
        delete model;
        model = NULL;
    }
}

void EndLeaderScene()
{
    if (g_bLeaderSceneIsVillage || g_bLeaderSceneIsMission) {
        DrawLeaderSceneFrame(false, g_sceneAnimationTimeMs);
        g_pendingScreenFlash = 1.0f;
        RenderFrame(0, 0.0f, NULL);
    }
    PopScreenState();
    s_spLeaderSceneBackdrop = NULL;
    DeleteLeaderSceneModel(g_sceneBackdrop);
    DeleteLeaderSceneModel(s_pLeaderSceneLeader);
    DeleteLeaderSceneModel(s_pLeaderScenePlayer);
    g_lightDirection = g_sceneSavedShadow;
    PopWorldLights();
    g_bUpdateEffects = 1;
    g_bLeaderSceneIsVillage = false;
    g_bLeaderSceneIsMission = false;
    g_bLeaderSceneIsSettlement = false;
    g_bLeaderSceneIsMerchant = false;
}
