#include "scene/MaroonAndPrison.h"

#include <stdlib.h>
#include <windows.h>

#include <NiCamera.h>
#include <NiMain.h>

#include "audio/AudioControl.h"
#include "audio/AudioManager.h"
#include "audio/AudioQueue.h"
#include "audio/AudioSystem.h"
#include "audio/GameAudio.h"
#include "battle/BattleSetup.h"
#include "battle/BattleShipMotion.h"
#include "core/Angles.h"
#include "core/Remarks.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/Challenge.h"
#include "game/CrewAllocation.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/MonthlyUpdate.h"
#include "game/SaveGame.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "quest/Missions.h"
#include "quest/TreasureMaps.h"
#include "quest/VillainQuests.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/ModelParts.h"
#include "render/Renderer.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/SceneModelSetup.h"
#include "render/Sky.h"
#include "render/Water.h"
#include "sailing/LandingParty.h"
#ifdef PIRATES_MODERN
#include "sailing/SailingLoop.h"
#endif
#include "sailing/MapShips.h"
#include "sailing/WorldLocations.h"
#include "scene/CrewModels.h"
#include "scene/TownInterior.h"
#include "sneak/SneakAroundTown.h"
#include "town/Tavern.h"
#include "ui/MessageBox.h"
#ifdef PIRATES_MODERN
#include "ui/PadLegend.h"
#include "ui/PadSkip.h"
#endif
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif

static const int MONTHS_PER_YEAR = 12;
// A ship model is g_shipTypeModels[type % this].
static const int SHIP_MODEL_COUNT = sizeof(g_shipTypeModels) / sizeof(g_shipTypeModels[0]);
// The screen ids of the scenes; the prison keeps the bits above the low ones (SCREEN_ID_LOW_MASK), the island clears
// two bits.
static const int SCREEN_ID_PRISON = SCREEN_WORLD_GLOW | SCREEN_DRAW_SHADOWS;
static const int SCREEN_ID_MAROON_CLEARED = SCREEN_DRAW_TERRAIN | SCREEN_DRAW_CANOPY;
static const int SCREEN_ID_FOUND_RELATIVE =
    SCREEN_DRAW_ALL & ~(SCREEN_DRAW_TERRAIN | SCREEN_DRAW_WATER | SCREEN_DRAW_CANOPY | SCREEN_DRAW_WIDGETS);
static const int SCREEN_ID_TREASURE_DIG = SCREEN_DRAW_ALL & ~SCREEN_DRAW_WIDGETS;

// The scene models' load flags.
static const unsigned int SCENE_MODEL_FLAGS = 1;
static const unsigned int DIG_MODEL_FLAGS = 0;

// The message boxes' width arguments (WordWrapToThreeLines, WordWrap), and where the prison's boxes stand.
static const int MESSAGE_WIDTH = 36;
static const int PRISON_MESSAGE_WIDTH = 32;
static const int PRISON_RELEASE_MESSAGE_WIDTH = 44;
static const int PRISON_MESSAGE_X = 32;
static const int PRISON_MESSAGE_Y = 32;
// The camera range of the island, the prison and the reunion; of the treasure dig.
static const float SCENE_NEAR_PLANE = 0.1f;
static const float SCENE_FAR_PLANE = 100000.0f;
static const float DIG_NEAR_PLANE = 1.0f;
static const float DIG_FAR_PLANE = 50000.0f;
// Before a scene's text is shown in the letterbox, and the island's prompt, in ms.
static const int SCENE_CAPTION_DELAY_MS = 4000;
static const int MAROON_PROMPT_DELAY_MS = 5000;
// 8:00 on the island.
static const int MAROON_TIME_OF_DAY = 800;
// The world's time that passes (PassTime) when the player is marooned or caught, before the months away.
static const int CAPTIVITY_PASSED_TICKS = TICKS_PER_MONTH / 4;
// The months away: marooned, 6 to 11 (divided by the ship signal's level + 1); in prison 3 to 5 before the window,
// then 6 to 11 more.
static const int MAROON_MONTHS_MIN = 6;
static const int MAROON_MONTHS_SPREAD = 6;
static const int PRISON_FIRST_MONTHS_MIN = 3;
static const int PRISON_FIRST_MONTHS_SPREAD = 3;
static const int PRISON_SENTENCE_MONTHS_MIN = 6;
static const int PRISON_SENTENCE_MONTHS_SPREAD = 6;
// The months' boxes close by themselves after so long.
static const unsigned int PRISON_MONTH_BOX_MS = 1000;
// The lost cities whose map pieces a rescued relative can hand over.
static const int LOST_CITY_COUNT = 4;

// The island camera's and the player's animations ("maroon_s1", then "maroon_loop").
static const int MAROON_ANIM_FIRST = 1;
static const int MAROON_ANIM_SECOND = 2;
// Headings and angles, 2^32 to a full turn.
static const int MAROON_SHIP_HEADING = 0xee38e391;
static const int MAROON_SHIP_ANGLE_X = 0x6e38e391;
// The ship rocks 5 degrees either way, a step of 1.25 degrees every 1/80 s.
static const int MAROON_ROCK_STEP = 0xe38e38;
static const int MAROON_ROCK_AMPLITUDE = 0x38e38e3;
// The ship model's animations while it sails off: its sails ("base_fs", held at 1 s) and its two flags.
static const int SHIP_ANIM_SAILS = 0;
static const int SHIP_ANIM_MAIN_FLAG = 9;
static const int SHIP_ANIM_AFT_FLAG = 11;
// The ship sails away from (-2882, 5265) at 50 and 100 units a second until y is 41265, fading out over its last
// 10000 units.
static const float MAROON_SHIP_START_X = -2882.0f;
static const float MAROON_SHIP_START_Y = 5265.0f;
static const float MAROON_SHIP_SPEED_X = 50.0f;
static const float MAROON_SHIP_SPEED_Y = 100.0f;
static const float MAROON_SHIP_END_Y = 41265.0f;
static const float MAROON_SHIP_FADE_Y = 31265.0f;

// The prison camera's opening move ("jailed_fidgets", which the player plays throughout) and the one it holds after
// ("still_camera").
static const int PRISON_ANIM_FIDGETS = 0;
static const int PRISON_CAMERA_STILL = 1;
// The rat ("jail_rat.kfm"): hidden (-1) for 15 to 30 seconds, then it runs in, then idles or fidgets at random until
// it runs out.
static const int PRISON_RAT_HIDDEN = -1;
static const int PRISON_RAT_RUN_IN = 0;
static const int PRISON_RAT_IDLE = 1;
static const int PRISON_RAT_FIDGET = 2;
static const int PRISON_RAT_RUN_OUT = 3;
static const int PRISON_RAT_HIDE_MIN_S = 15;
static const int PRISON_RAT_HIDE_SPREAD_S = 15;
// The bribe is 1000 gold for each point of disfavour with the city's nation, at least 500; on the easiest level the
// guard takes what the player has, in hundreds.
static const int PRISON_BRIBE_PER_DISFAVOR = -1000;
static const int PRISON_BRIBE_MIN = 500;
static const int PRISON_BRIBE_STEP = 100;
static const int PRISON_MIN_CREW = 40;
// The prison's questions: the bribe (" I'll pay." / " I'll stay.") and the window (" Sounds dangerous." / " I'll try
// it.").
enum {
    BRIBE_CHOICE_PAY = 0,
    BRIBE_CHOICE_STAY = 1,
};
enum {
    WINDOW_CHOICE_STAY = 0,
    WINDOW_CHOICE_ESCAPE = 1,
};

// The reunion's camera animations, 1 to 6.
static const int FOUND_ANIM_FIRST = 1;
static const int FOUND_ANIM_END = 7;
// The digging animations, 201 and 202; the background's texture set follows them.
static const int DIG_ANIM_FIRST = 201;
static const int DIG_ANIM_END = 203;
static const int DIG_ANIM_TEXTURE_SET_BASE = 200;
static const int DIG_CREW_COUNT = 5;

// The scenes' animation times and clock stamps: exact ms in the modern build (whole ms held the poses above 1000
// frames a second).
#ifdef PIRATES_MODERN
typedef double SceneMs;
#else
typedef int SceneMs;
#endif

static bool s_bPrisonSceneUp;
static SceneMs s_prisonSceneMs;      // the cell's, the player's and the camera's animation time
static SceneMs s_prisonLastFrameMs;  // 0 before the first frame of DrawPrisonScene
static int s_prisonRatIdleUntilMs;   // when the hidden rat comes out
static SceneMs s_prisonRatMs;
static int s_prisonRatAnimation = PRISON_RAT_HIDDEN;
static NiColor s_prisonSavedBackground;
static SceneModelPtr s_spPrisonPlayer;
static SceneModelPtr s_spPrisonCamera;
static SceneModelPtr s_spPrisonRoom;
static SceneModelPtr s_spPrisonLetterbox;
static SceneModelPtr s_spPrisonRat;

// The player's model and the relative's, by eLostRelative.
struct LostRelativeModels {
    const char* player;
    const char* relative;
};
static const LostRelativeModels s_lostRelativeModels[LR_COUNT] = {
    { "pc_lost_rel_sis.kfm", "lost_sis.kfm" },
    { "lost_PC_men.kfm", "lost_grandfather.kfm" },
    { "pc_lost_rel_aunt.kfm", "lost_aunt.kfm" },
    { "lost_PC_men.kfm", "lost_uncle.kfm" },
};
// By g_player.aging.
static const char* s_agingCodes[3] = { "yng", "mid", "old" };

// The mission of that kind (1..63), -1 when there is none.
static int FindMission(int basicType, int detailedType)
{
    for (int i = 1; i < MISSION_COUNT; i++) {
        if (g_missions[i].basicType == basicType && g_missions[i].detailedType == detailedType) {
            return i;
        }
    }
    return -1;
}

void MaroonOnDesertIsland(int shipIndex)
{
    if (g_bQuitting) {
        return;
    }
    WaitCursor waitCursor;
    if (g_player.specialItems[IT_ShipSignal]) {
        g_textFormatter.SetText("You are marooned on a deserted island. ");
        if (g_player.specialItems[IT_ShipSignal] == 1) {
            g_textFormatter.AppendText(
                "With the help of your handy @PROP1, you quickly signal a passing vessel and are rescued!\n",
                IT_ShipSignal);
        }
        if (g_player.specialItems[IT_ShipSignal] == 2) {
            g_textFormatter.AppendText(
                "With the help of your handy @PROP2, you quickly signal a passing vessel and are rescued!\n",
                IT_ShipSignal);
        }
        WordWrapToThreeLines(MESSAGE_WIDTH);
    }
    SceneModelPtr spIsland = new SceneModel("marrooned.nif", SCENE_MODEL_FLAGS, g_spBattleModelParent, 0, 0, 0, 0,
                                            MODEL_WHITE, 0, 0, 0, 0);
    SceneModelPtr spPlayer = LoadCharacterModel(g_spCutsceneRoot, "maroon_pc.kfm", 0, 0, 0, 0, MODEL_WHITE, 1, 0, 0, 0,
                                                0);
    SceneModelPtr spCamera = new SceneModel("maroon_cam.kfm", SCENE_MODEL_FLAGS, g_spCutsceneRoot, 0, 0, 0, 0,
                                            MODEL_WHITE, 0, 0, 0, 0);
    SceneModelPtr spLetterbox = CreateLetterbox();
    spIsland->SetUpdateCulled(true);
    spPlayer->SetUpdateCulled(true);
#ifdef PIRATES_MODERN
    double lastMs = g_currentScaledInputLogTimeMs;
#else
    int lastMs = (int)(g_currentScaledInputLogTimeSecs * 1000.0f);
#endif
    SceneMs sceneMs = 0;
    int savedTimeOfDay = g_timeOfDay;
    SetTimeOfDay(MAROON_TIME_OF_DAY);
    PushScreenState(g_screenId & ~SCREEN_ID_MAROON_CLEARED);
    PushSceneCamera(spCamera, "Camera All");
    int firstAnimationMs = (int)(spCamera->GetAnimationDuration(MAROON_ANIM_FIRST) * 1000.0f);
    SetCameraNearFar(g_spCamera, SCENE_NEAR_PLANE, SCENE_FAR_PLANE);
    NiCameraPtr spWaterCamera = g_pWater->SetCamera(g_spCamera);
    int captionMs = 0;
    String caption;
    if (g_strBuffer[0] != '\0') {
        captionMs = SCENE_CAPTION_DELAY_MS - (int)(g_currentScaledInputLogTimeSecs * -1000.0f);
        caption = g_strBuffer;
    }
    spIsland->GetRoot()->Update(0.0f, true);
    NiPoint3 shadowPoint;
    shadowPoint = GetNodePosition(spIsland, "shadow_01");
    spIsland->m_shadowPoint = shadowPoint;
    spPlayer->m_shadowPoint = shadowPoint;
    int promptMs = MAROON_PROMPT_DELAY_MS - (int)(g_currentScaledInputLogTimeSecs * -1000.0f);

    SceneModelPtr spShip;
    int savedHeading;
    float shipX;
    float shipY;
    if (shipIndex != -1) {
        Ship& marooner = g_ships[shipIndex];
#ifdef PIRATES_DC
        // Director's Cut: the Carrack's own model, the treasure galleon's hull shader (2004: helpers C9, C8).
        spShip = g_shipTypeModels[DcShipKind(marooner.type)].Clone(0);
        spShip->SetSailDamage(marooner.sailDamage);
        spShip->SetHullShader(DcSharedShipKind(marooner.type) != 0);
#else
        spShip = g_shipTypeModels[marooner.type % SHIP_MODEL_COUNT].Clone(0);
        spShip->SetSailDamage(marooner.sailDamage);
        spShip->SetHullShader(marooner.type % SHIP_MODEL_COUNT != 0);
#endif
        spShip->SetHullDamage(marooner.hullDamage);
        spShip->SetShipNation(g_nationCodes[marooner.nation], FliesCaptainsFlag(shipIndex), shipIndex < FLEET_SIZE);
        if (marooner.upgrades & SU_CopperPlating) {
            spShip->SetCopperPlating(1);
        }
        // A top pirate's index is his villain number.
        String captain;
        if (marooner.flags & SF_HasTopPirate) {
            switch (marooner.stock.topPirate.topPirateOwner) {
            case V_HenryMorgan:
                captain = "henrymorgan";
                break;
            case V_Blackbeard:
                captain = "blackbeard";
                break;
            case V_CaptainKidd:
                captain = "williamkidd";
                break;
            case V_JeanLafitte:
                captain = "jeanlafitte";
                break;
            case V_StedeBonnet:
                captain = "stedebonnet";
                break;
            case V_LOlonnais:
                captain = "l'ollonnais";
                break;
            case V_RocBrasiliano:
                captain = "rocbrasiliano";
                break;
            case V_BartRoberts:
                captain = "bartroberts";
                break;
            case V_JackRackham:
                captain = "jackrackham";
                break;
            }
        }
        if (marooner.flags & SF_HasVillain) {
            captain = "ubervillain";
        }
        if (captain.Length() != 0) {
            spShip->SetFlagTexture(captain.m_chars, -1);
        }
        savedHeading = marooner.heading;
        shipX = MAROON_SHIP_START_X;
        shipY = MAROON_SHIP_START_Y;
    }

#ifdef PIRATES_MODERN
    PadLegendScope legend("<A> Continue");
#endif
    int key;
    do {
        QueuePlayMusicIfIdle(S2D_Generic_Marooned, false, 1.0f, false, -1, -1, -1, NULL, -1);
#ifdef PIRATES_MODERN
        double elapsedMs = g_currentScaledInputLogTimeMs - lastMs;
#else
        int elapsedMs = -lastMs - (int)(g_currentScaledInputLogTimeSecs * -1000.0f);
#endif
        lastMs += elapsedMs;
        sceneMs += elapsedMs;
        spIsland->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, -1, 0);
        int playerAnimation;
        if (sceneMs < firstAnimationMs) {
            PoseSceneCamera(spCamera, MAROON_ANIM_FIRST, sceneMs);
            playerAnimation = MAROON_ANIM_FIRST;
        } else {
            PoseSceneCamera(spCamera, MAROON_ANIM_SECOND, sceneMs - firstAnimationMs);
            playerAnimation = MAROON_ANIM_SECOND;
        }
        spPlayer->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, playerAnimation, sceneMs);
        if (shipIndex != -1 && spShip != NULL && shipY < MAROON_SHIP_END_Y) {
            shipY += g_elapsedScaledInputLogTimeSecs * MAROON_SHIP_SPEED_Y;
            g_ships[shipIndex].heading = MAROON_SHIP_HEADING;
            shipX -= g_elapsedScaledInputLogTimeSecs * MAROON_SHIP_SPEED_X;
#ifdef PIRATES_MODERN
            // The phase with the fraction of its 80ths of a second (whole ones held it still above 80 frames a second).
            int rock = SafeGetAxisAlignedDistance(
                (int)(unsigned int)(long long)(g_currentScaledInputLogTimeSecs * 80.0 * MAROON_ROCK_STEP),
                MAROON_ROCK_AMPLITUDE);
#else
            int rock = SafeGetAxisAlignedDistance((int)(g_currentScaledInputLogTimeSecs * 80.0f) * MAROON_ROCK_STEP,
                                                  MAROON_ROCK_AMPLITUDE);
#endif
            int angleZ = SafeGetAxisAlignedDistance(ANGLE_QUARTER_TURN, rock);
            int angleY = SafeGetAxisAlignedDistance(0, rock * 4 / g_shipTypes[g_ships[shipIndex].type].size);
            SceneModel* placed = DrawModelAt(spShip, (int)shipX, (int)shipY, 0, MAROON_SHIP_ANGLE_X, angleY, angleZ,
                                              -1, g_currentScaledInputLogTimeMs,
#ifdef PIRATES_DC
                                              DcShipTier(g_ships[shipIndex].type) * 7 + 75);  // Carrack tier 1
#else
                                              g_ships[shipIndex].type / SHIP_MODEL_COUNT * 7 + 75);
#endif
            placed->SetAnimationTime(SHIP_ANIM_SAILS, 1000);
#ifdef PIRATES_MODERN
            // The flags at exact times: whole ms stepped them above 1000 frames a second.
            placed->SetAnimationTime(SHIP_ANIM_MAIN_FLAG, g_currentScaledInputLogTimeMs / 2);
            placed->SetAnimationTime(SHIP_ANIM_AFT_FLAG, g_currentScaledInputLogTimeMs / 3);
#else
            placed->SetAnimationTime(SHIP_ANIM_MAIN_FLAG, (unsigned int)g_currentScaledInputLogTimeMs / 2);
            placed->SetAnimationTime(SHIP_ANIM_AFT_FLAG, (unsigned int)g_currentScaledInputLogTimeMs / 3);
#endif
            placed->SetZRotation(ANGLE_QUARTER_TURN);
            if (shipY >= MAROON_SHIP_FADE_Y) {
                int opacity = (int)((MAROON_SHIP_END_Y - shipY) * 0.0001f * 100.0f);
                if (opacity < 0) {
                    opacity = 0;
                } else if (opacity > 100) {
                    opacity = 100;
                }
                placed->SetOpacity(opacity, 1);
            }
            DrawMapBowFroth(placed, shipIndex);
        }
        DrawLetterbox(spLetterbox);
        if (captionMs != 0 && captionMs <= (int)(g_currentScaledInputLogTimeSecs * 1000.0f)) {
            g_hudTextSize = 100;
            DrawLetterboxCaption(caption.m_chars);
        }
        if (promptMs <= (int)(g_currentScaledInputLogTimeSecs * 1000.0f)) {
            DrawContinueButton(g_hudHeight - 78, 0, g_hudWidth - 48, -1);
        }
        RenderFrame(false, 0.0f, NULL);
        // The modern build paces frames at the present (render/FramePacing.h).
#ifndef PIRATES_MODERN
        Sleep(5);
#endif
        key = GetRawInput(NULL);
#ifdef PIRATES_MODERN
    } while (key != VK_ESCAPE && key != VK_SPACE && key != VK_RETURN && g_clickButton == 0 && !g_bQuitting
             && !IsPadSkipKey(key));
#else
    } while (key != VK_ESCAPE && key != VK_SPACE && key != VK_RETURN && g_clickButton == 0 && !g_bQuitting);
#endif

    if (shipIndex != -1) {
        g_ships[shipIndex].heading = savedHeading;
    }
    AddLogEvent(LE_PlayerMaroonedOrImprisoned, -1, 0, 0);
    PassTime(CAPTIVITY_PASSED_TICKS);
    g_gameFlags |= GF_PassingTime;
    for (int month = 0;
         month < (rand() % MAROON_MONTHS_SPREAD + MAROON_MONTHS_MIN) / (g_player.specialItems[IT_ShipSignal] + 1);
         month++) {
        g_elapsedGameTicks += TICKS_PER_MONTH;
        OnNewMonth();
        g_textFormatter.SetText("@MONTH @NUM\n", g_elapsedGameTicks / TICKS_PER_MONTH % MONTHS_PER_YEAR,
                          g_elapsedYears + g_eraStartYear);
    }
    g_gameFlags &= ~GF_PassingTime;
    QueuePlaySound2D(S2D_Generic_ShipBell, -1, -1, -1, NULL, -1.0f, -1);
    // The player starts over where he was marooned.
    int playerX = g_ships[0].xPosHi;
    int playerY = g_ships[0].yPosHi;
    ResetPlayer(false, RST_LoseEverything);
    g_pWater->SetCamera(spWaterCamera);
    PopCamera();
    PopScreenState();
    SetTimeOfDay(savedTimeOfDay);
    g_ships[0].yPosHi = playerY;
    g_ships[0].xPosHi = playerX;
    QueueStopMusic(S2D_Generic_Marooned, 1.0f);
}

void BeginPrisonScene()
{
    if (s_bPrisonSceneUp) {
        return;
    }
    PushWorldLightsOff();
    g_bUpdateEffects = 1;
    s_prisonSavedBackground = g_backgroundColor;
    SetBackgroundColor(g_tavernBackgroundColor);
    PushScreenState((g_screenId & ~SCREEN_ID_LOW_MASK) | SCREEN_ID_PRISON);
    s_bPrisonSceneUp = true;
    s_spPrisonCamera = new SceneModel("jailed_cam.kfm", SCENE_MODEL_FLAGS, g_spCutsceneRoot, 0, 0, 0, 0, MODEL_WHITE,
                                      0, 0, 0, 0);
    s_spPrisonPlayer = LoadCharacterModel(g_spCutsceneRoot, "jailed_pc.kfm", 0, 0, 0, 0, MODEL_WHITE, 1, 0, 0, 0, 0);
    s_spPrisonRoom = new SceneModel("jail_scene.nif", SCENE_MODEL_FLAGS, g_spBattleModelParent, 0, 0, 0, 0, MODEL_WHITE,
                                    0, 0, 0, 0);
    s_spPrisonRat = new SceneModel("jail_rat.kfm", SCENE_MODEL_FLAGS, g_spCutsceneRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                   0, 0);
    s_spPrisonLetterbox = CreateLetterbox();
    s_prisonRatIdleUntilMs = (rand() % PRISON_RAT_HIDE_SPREAD_S + PRISON_RAT_HIDE_MIN_S) * 1000
                             - (int)(g_currentScaledInputLogTimeSecs * -1000.0f);
    // GetRoot waits for the background load.
    s_spPrisonCamera->GetRoot();
    PushSceneCamera(s_spPrisonCamera, "Camera All");
#ifdef PIRATES_MODERN
    // Widescreen: the cell is built for 4:3 only (wider, its bare outside shows at the bottom left): at 4:3, black
    // beside it. Vanilla has a 4:3 screen.
    SetSceneAspectCap(g_cameraDepth, STANDARD_ASPECT);
#endif
    s_spPrisonRoom->GetRoot();
    s_spPrisonRoom->SetLitNode(g_spCutsceneRoot);
    s_spPrisonRoom->GetRoot()->Update(0.0f, true);
    NiPoint3 shadowPoint;
    shadowPoint = GetNodePosition(s_spPrisonRoom, "shadow_01");
    s_spPrisonRoom->m_shadowPoint = shadowPoint;
    s_spPrisonPlayer->m_shadowPoint = shadowPoint;
    SetCameraNearFar(g_spCamera, SCENE_NEAR_PLANE, SCENE_FAR_PLANE);
    s_spPrisonRat->GetRoot();
    ForgetSound2D(&g_musicSound);
    QueuePlaySound2D(S2D_Generic_JailAmb, -1, -1, -1, &g_musicSound, -1.0f, -1);
}

void EndPrisonScene()
{
    if (!s_bPrisonSceneUp) {
        return;
    }
    s_bPrisonSceneUp = false;
    s_spPrisonRoom->ClearLitNode(g_spCutsceneRoot);
    PopScreenState();
    SetBackgroundColor(s_prisonSavedBackground);
    PopCamera();
    s_prisonSceneMs = 0;
    s_spPrisonPlayer = NULL;
    s_spPrisonCamera = NULL;
    s_spPrisonRoom = NULL;
    s_spPrisonLetterbox = NULL;
    s_spPrisonRat = NULL;
    RestoreWorldLights();
    QueueStopMusic(S2D_Generic_Marooned, 1.0f);
    ReleaseSound2D(&g_musicSound);
}

void PlayPrisonIntro()
{
    SceneMs timeMs = 0;
    int durationMs = (int)(s_spPrisonCamera->GetAnimationDuration(PRISON_ANIM_FIDGETS) * 1000.0f);
#ifdef PIRATES_MODERN
    double startMs = g_currentScaledInputLogTimeMs;
#else
    int startMs = (int)(g_currentScaledInputLogTimeSecs * 1000.0f);
#endif
#ifdef PIRATES_MODERN
    PadLegendScope legend("<A> Skip");
#endif
    if (durationMs > 0) {
        do {
            QueuePlayMusicIfIdle(S2D_Generic_Marooned, false, 1.0f, false, -1, -1, -1, NULL, -1);
            int key = GetRawInput(NULL);
#ifdef PIRATES_MODERN
            if (key == VK_ESCAPE || key == VK_SPACE || key == VK_RETURN || g_clickButton != 0 || g_bQuitting
                || IsPadSkipKey(key)) {
#else
            if (key == VK_ESCAPE || key == VK_SPACE || key == VK_RETURN || g_clickButton != 0 || g_bQuitting) {
#endif
                return;
            }
            s_spPrisonRoom->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, 0, timeMs);
            s_spPrisonPlayer->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, 0, s_prisonSceneMs);
            PoseSceneCamera(s_spPrisonCamera, PRISON_ANIM_FIDGETS, timeMs);
            DrawLetterbox(s_spPrisonLetterbox);
            RenderFrame(false, 0.0f, NULL);
            // The modern build paces frames at the present (render/FramePacing.h).
#ifndef PIRATES_MODERN
            Sleep(5);
#endif
#ifdef PIRATES_MODERN
            double nowMs = g_currentScaledInputLogTimeMs - startMs;
#else
            int nowMs = -startMs - (int)(g_currentScaledInputLogTimeSecs * -1000.0f);
#endif
            s_prisonSceneMs += nowMs - timeMs;
            timeMs = nowMs;
        } while (timeMs < durationMs);
    }
}

void DrawPrisonScene()
{
    QueuePlayMusicIfIdle(S2D_Generic_Marooned, false, 1.0f, false, -1, -1, -1, NULL, -1);
#ifdef PIRATES_MODERN
    double elapsedMs = g_currentScaledInputLogTimeMs - s_prisonLastFrameMs;
#else
    int elapsedMs = -s_prisonLastFrameMs - (int)(g_currentScaledInputLogTimeSecs * -1000.0f);
#endif
    s_prisonRatMs += elapsedMs;
    if (s_prisonLastFrameMs != 0) {
        s_prisonSceneMs += elapsedMs;
    }
#ifdef PIRATES_MODERN
    s_prisonLastFrameMs = g_currentScaledInputLogTimeMs;
#else
    s_prisonLastFrameMs = (int)(g_currentScaledInputLogTimeSecs * 1000.0f);
#endif
    switch (s_prisonRatAnimation) {
    case PRISON_RAT_HIDDEN:
        if (s_prisonLastFrameMs >= s_prisonRatIdleUntilMs) {
            s_prisonRatAnimation = PRISON_RAT_RUN_IN;
            s_prisonRatMs = 0;
        }
        break;
    case PRISON_RAT_RUN_IN:
        if (s_prisonRatMs >= s_spPrisonRat->GetAnimationKeyTimeMs(s_prisonRatAnimation, NULL)) {
            s_prisonRatAnimation = rand() % 2 + PRISON_RAT_IDLE;
            s_prisonRatMs = 0;
        }
        break;
    case PRISON_RAT_IDLE:
    case PRISON_RAT_FIDGET:
        if (s_prisonRatMs >= s_spPrisonRat->GetAnimationKeyTimeMs(s_prisonRatAnimation, NULL)) {
            s_prisonRatAnimation = rand() % 3 + PRISON_RAT_IDLE;
            s_prisonRatMs = 0;
        }
        break;
    case PRISON_RAT_RUN_OUT:
        if (s_prisonRatMs >= s_spPrisonRat->GetAnimationKeyTimeMs(s_prisonRatAnimation, NULL)) {
            s_prisonRatAnimation = PRISON_RAT_HIDDEN;
            s_prisonRatIdleUntilMs = (rand() % PRISON_RAT_HIDE_SPREAD_S + PRISON_RAT_HIDE_MIN_S) * 1000
                                     - (int)(g_currentScaledInputLogTimeSecs * -1000.0f);
        }
        break;
    }
    s_spPrisonRoom->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, 0, s_prisonSceneMs);
    s_spPrisonPlayer->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, 0, s_prisonSceneMs);
    if (s_prisonRatAnimation != PRISON_RAT_HIDDEN) {
        DrawModelAt(s_spPrisonRat, 0, 0, 0, 0, 0, 0, s_prisonRatAnimation, s_prisonRatMs, 100);
    }
    if (g_gameFlags & GF_PassingTime) {
        DrawLetterbox(s_spPrisonLetterbox);
    }
    PoseSceneCamera(s_spPrisonCamera, PRISON_CAMERA_STILL, s_prisonSceneMs);
}

static __forceinline int ShowPrisonMessage()
{
    return ShowMessageBox(PRISON_MESSAGE_X, PRISON_MESSAGE_Y, "", 0, MESSAGE_BOX_NO_TIMEOUT, DrawPrisonScene, NULL, -1,
                          0, 0);
}

static __forceinline void PassPrisonMonth()
{
    g_elapsedGameTicks += TICKS_PER_MONTH;
    OnNewMonth();
    QueuePlaySound2D(S2D_Generic_ShipBell, -1, -1, -1, NULL, -1.0f, -1);
    g_textFormatter.SetText("@MONTH @NUM\n", g_elapsedGameTicks / TICKS_PER_MONTH % MONTHS_PER_YEAR,
                      g_elapsedYears + g_eraStartYear);
    ShowMessageBox(g_hudWidth / 16, g_hudHeight / 16, "", 0, PRISON_MONTH_BOX_MS, DrawPrisonScene, NULL, -1, 0, 0);
}

// The player's head in rags, for his age.
static __forceinline void DressPrisonerInRags()
{
    String head;
    head.Format("Player_head_%s_rags.dds", s_agingCodes[g_player.aging]);
    ReplaceTexture(s_spPrisonPlayer->GetRoot(), NULL, "player_head_yng.dds", head.m_chars);
}

#ifdef PIRATES_MODERN
// SpendTimeInPrison from the bribe on, from the stage given (ePrisonStage). An Iron-man career is saved as each of
// the prison's choices (the bribe, the window) and stretches (the escapes, the months) comes up (game/Challenge.h),
// so that loading it resumes the prison there (ResumeIronManPrison); otherwise as the original's.
static void ServePrison(int cityIndex, int stage)
{
    int nation;
    int bribe;
    int deserting;
    switch (stage) {
    case PRISON_STAGE_LOCKPICK_SNEAK:
        goto lockpickSneak;
    case PRISON_STAGE_MONTHS:
        goto months;
    case PRISON_STAGE_WINDOW:
        goto window;
    case PRISON_STAGE_WINDOW_SNEAK:
        goto windowSneak;
    case PRISON_STAGE_SENTENCE:
        goto sentence;
    }
    SaveIronManPrison(cityIndex, PRISON_STAGE_BRIBE);
    nation = g_cityStats[cityIndex].nation;
    bribe = g_player.favorWithNations[nation] * PRISON_BRIBE_PER_DISFAVOR;
    if (bribe < PRISON_BRIBE_MIN) {
        bribe = PRISON_BRIBE_MIN;
    }
    if (g_difficulty == DIF_Apprentice && bribe > g_player.stock[GT_Gold]
        && g_player.stock[GT_Gold] >= PRISON_BRIBE_STEP) {
        bribe = g_player.stock[GT_Gold] / PRISON_BRIBE_STEP * PRISON_BRIBE_STEP;
    }
    if (g_player.stock[GT_Gold] >= bribe) {
        g_textFormatter.SetText("A greedy guard offers to let you escape in exchange for a bribe of @NUM gold pieces.\n"
                                " I'll pay.\n I'll stay.\n",
                                bribe);
        WordWrap(PRISON_MESSAGE_WIDTH, 0);
        if (ShowPrisonMessage() == BRIBE_CHOICE_PAY) {
            EndPrisonScene();
            g_player.stock[GT_Gold] -= bribe;
            EndIronManPrison();
            return;
        }
    }
    if (rand() % 2 < g_player.specialItems[IT_Lockpicks]) {
        if (g_player.specialItems[IT_Lockpicks] == 1) {
            g_textFormatter.SetText(
                "As soon as the guard falls asleep you pick the lock of your cell with your handy @PROP1. ",
                IT_Lockpicks);
        }
        if (g_player.specialItems[IT_Lockpicks] == 2) {
            g_textFormatter.SetText(
                "As soon as the guard falls asleep you pick the lock of your cell with your handy @PROP2. ",
                IT_Lockpicks);
        }
        g_textFormatter.AppendText("Quietly avoiding the town guards, you attempt to sneak out of town!\n");
        WordWrap(PRISON_MESSAGE_WIDTH, 0);
        ShowPrisonMessage();
        EndPrisonScene();
        SaveIronManPrison(cityIndex, PRISON_STAGE_LOCKPICK_SNEAK);
    lockpickSneak:
        if (SneakAroundTown(cityIndex, (eNation)g_cityStats[cityIndex].nation, 0, 1)) {
            g_bOutOfPrison = 1;
            EndIronManPrison();
            return;
        }
        BeginPrisonScene();
        ShowPrisonMessage();
    }

months:
    SaveIronManPrison(cityIndex, PRISON_STAGE_MONTHS);
    g_gameFlags |= GF_PassingTime;
    for (int month = 0; month < rand() % PRISON_FIRST_MONTHS_SPREAD + PRISON_FIRST_MONTHS_MIN; month++) {
        PassPrisonMonth();
    }
    g_gameFlags &= ~GF_PassingTime;
    // The crew's desertion comes before the window's text here (the original's after it), so that the save at the
    // window holds it.
    deserting = g_player.crew / 2;
    g_player.crew -= deserting > 0 ? rand() % deserting : 0;
    SaveIronManPrison(cityIndex, PRISON_STAGE_WINDOW);
window:
    g_textFormatter.SetText("The months pass slowly in @CITYNAME prison. ", g_cityNames[cityIndex]);
    g_textFormatter.AppendText("Late one night you manage to pry loose the bars of your prison window. ");
    g_textFormatter.AppendText(
        "By avoiding the town guards, you may be able to sneak out of town!\n Sounds dangerous.\n I'll try it.\n");
    WordWrap(PRISON_MESSAGE_WIDTH, 0);
    if (ShowPrisonMessage() == WINDOW_CHOICE_ESCAPE) {
        EndPrisonScene();
        SaveIronManPrison(cityIndex, PRISON_STAGE_WINDOW_SNEAK);
    windowSneak:
        if (SneakAroundTown(cityIndex, (eNation)g_cityStats[cityIndex].nation, 0, 1)) {
            g_bOutOfPrison = 1;
            goto out;
        }
        BeginPrisonScene();
        DressPrisonerInRags();
        ShowPrisonMessage();
    } else {
        DressPrisonerInRags();
    }
    SaveIronManPrison(cityIndex, PRISON_STAGE_SENTENCE);

sentence:
    g_gameFlags |= GF_PassingTime;
    for (int month = 0; month < rand() % PRISON_SENTENCE_MONTHS_SPREAD + PRISON_SENTENCE_MONTHS_MIN; month++) {
        PassPrisonMonth();
    }
    g_gameFlags &= ~GF_PassingTime;
    g_textFormatter.SetText(
        "The months pass even more slowly in @CITYNAME prison, but finally your sentence is completed. ",
        g_cityNames[cityIndex]);
    g_textFormatter.AppendText("Many of your old crew are still in town and you head off for further adventures!\n");
    WordWrap(PRISON_RELEASE_MESSAGE_WIDTH, 0);
    ShowPrisonMessage();
    deserting = g_player.crew / 2;
    g_player.crew -= deserting > 0 ? rand() % deserting : 0;
out:
    if (g_player.crew < PRISON_MIN_CREW) {
        g_player.crew = PRISON_MIN_CREW;
    }
    UpdateCrewAndCargoAllocation(0, 1);
    EndPrisonScene();
    g_framesToSkip = 1;
    EndIronManPrison();
}

void ResumeIronManPrison(int cityIndex, int stage)
{
    // Iron-man: a window close in the prison is the original's.
    IronManScene prisonScene;
    LeaveSailingScreen(false);
    if (stage == PRISON_STAGE_LOCKPICK_SNEAK || stage == PRISON_STAGE_WINDOW_SNEAK) {
        // The escape a close cut short: caught.
        SetIronManForcedLoss();
    } else {
        BeginPrisonScene();
        if (stage == PRISON_STAGE_SENTENCE) {
            DressPrisonerInRags();
        }
    }
    ServePrison(cityIndex, stage);
    ReturnToSailingScreen(false);
}
#endif

void SpendTimeInPrison(int cityIndex)
{
    if (g_bQuitting) {
        return;
    }
#ifdef PIRATES_MODERN
    // Iron-man: a window close in the prison is the original's; the prison's saves (ServePrison) are where loading
    // resumes it.
    IronManScene prisonScene;
#endif
    {
        WaitCursor waitCursor;
        BeginPrisonScene();
        PlayPrisonIntro();
    }
    if (g_strBuffer[0] != '\0') {
        ShowPrisonMessage();
    }
    AddLogEvent(LE_PlayerMaroonedOrImprisoned, cityIndex, 0, 0);
    PassTime(CAPTIVITY_PASSED_TICKS);
    ReturnToMapAtCity(cityIndex);
    if (g_gameFlags & GF_InLandingParty) {
        PopScreenState();
    }
#ifdef PIRATES_MODERN
    // Iron-man: the prison saves at each of its choices (ServePrison); any other career's is the original's, below.
    if (g_bIronManCareer) {
        ServePrison(cityIndex, PRISON_STAGE_BRIBE);
        return;
    }
#endif
    int nation = g_cityStats[cityIndex].nation;
    int bribe = g_player.favorWithNations[nation] * PRISON_BRIBE_PER_DISFAVOR;
    if (bribe < PRISON_BRIBE_MIN) {
        bribe = PRISON_BRIBE_MIN;
    }
    if (g_difficulty == DIF_Apprentice && bribe > g_player.stock[GT_Gold]
        && g_player.stock[GT_Gold] >= PRISON_BRIBE_STEP) {
        bribe = g_player.stock[GT_Gold] / PRISON_BRIBE_STEP * PRISON_BRIBE_STEP;
    }
    if (g_player.stock[GT_Gold] >= bribe) {
        g_textFormatter.SetText("A greedy guard offers to let you escape in exchange for a bribe of @NUM gold pieces.\n"
                          " I'll pay.\n I'll stay.\n",
                          bribe);
        WordWrap(PRISON_MESSAGE_WIDTH, 0);
        if (ShowPrisonMessage() == BRIBE_CHOICE_PAY) {
            EndPrisonScene();
            g_player.stock[GT_Gold] -= bribe;
            return;
        }
    }
    if (rand() % 2 < g_player.specialItems[IT_Lockpicks]) {
        if (g_player.specialItems[IT_Lockpicks] == 1) {
            g_textFormatter.SetText(
                "As soon as the guard falls asleep you pick the lock of your cell with your handy @PROP1. ",
                IT_Lockpicks);
        }
        if (g_player.specialItems[IT_Lockpicks] == 2) {
            g_textFormatter.SetText(
                "As soon as the guard falls asleep you pick the lock of your cell with your handy @PROP2. ",
                IT_Lockpicks);
        }
        g_textFormatter.AppendText("Quietly avoiding the town guards, you attempt to sneak out of town!\n");
        WordWrap(PRISON_MESSAGE_WIDTH, 0);
        ShowPrisonMessage();
        EndPrisonScene();
        if (SneakAroundTown(cityIndex, (eNation)g_cityStats[cityIndex].nation, 0, 1)) {
            g_bOutOfPrison = 1;
            return;
        }
        BeginPrisonScene();
        ShowPrisonMessage();
    }

    g_gameFlags |= GF_PassingTime;
    for (int month = 0; month < rand() % PRISON_FIRST_MONTHS_SPREAD + PRISON_FIRST_MONTHS_MIN; month++) {
        PassPrisonMonth();
    }
    g_gameFlags &= ~GF_PassingTime;
    g_textFormatter.SetText("The months pass slowly in @CITYNAME prison. ", g_cityNames[cityIndex]);
    g_textFormatter.AppendText("Late one night you manage to pry loose the bars of your prison window. ");
    g_textFormatter.AppendText(
        "By avoiding the town guards, you may be able to sneak out of town!\n Sounds dangerous.\n I'll try it.\n");
    WordWrap(PRISON_MESSAGE_WIDTH, 0);
    int deserting = g_player.crew / 2;
    g_player.crew -= deserting > 0 ? rand() % deserting : 0;
    if (ShowPrisonMessage() == WINDOW_CHOICE_ESCAPE) {
        EndPrisonScene();
        if (SneakAroundTown(cityIndex, (eNation)g_cityStats[cityIndex].nation, 0, 1)) {
            g_bOutOfPrison = 1;
            goto out;
        }
        BeginPrisonScene();
        DressPrisonerInRags();
        ShowPrisonMessage();
    } else {
        DressPrisonerInRags();
    }

    g_gameFlags |= GF_PassingTime;
    for (int month = 0; month < rand() % PRISON_SENTENCE_MONTHS_SPREAD + PRISON_SENTENCE_MONTHS_MIN; month++) {
        PassPrisonMonth();
    }
    g_gameFlags &= ~GF_PassingTime;
    g_textFormatter.SetText(
        "The months pass even more slowly in @CITYNAME prison, but finally your sentence is completed. ",
        g_cityNames[cityIndex]);
    g_textFormatter.AppendText("Many of your old crew are still in town and you head off for further adventures!\n");
    WordWrap(PRISON_RELEASE_MESSAGE_WIDTH, 0);
    ShowPrisonMessage();
    deserting = g_player.crew / 2;
    g_player.crew -= deserting > 0 ? rand() % deserting : 0;
out:
    if (g_player.crew < PRISON_MIN_CREW) {
        g_player.crew = PRISON_MIN_CREW;
    }
    UpdateCrewAndCargoAllocation(0, 1);
    EndPrisonScene();
    g_framesToSkip = 1;
}

void PlayFoundPersonAnimationAndUpdateState(int relative, int daughterCity, bool bOfferLostCityMap)
{
    bool man = relative == LR_Grandfather || relative == LR_Uncle;
    QueueStopAllMusic(1.0f);
    // Generic_LostRelativeFM for the sister and the aunt, the next row (Generic_LostRelativeM) for the men.
    PrepareMusic(man + S2D_Generic_LostRelativeFM, -1, -1, -1);
    WaitCursor waitCursor;
    SceneModelPtr spLetterbox = CreateLetterbox();
    PushWorldLightsOff();
    g_bUpdateEffects = 1;
    SceneModelPtr spRoom = new SceneModel("lost_rel_room.nif", SCENE_MODEL_FLAGS, g_spBattleModelParent, 0, 0, 0, 0,
                                          MODEL_WHITE, 0, 0, 0, 0);
    SceneModelPtr spDoor = new SceneModel("lost_rel_door.kfm", SCENE_MODEL_FLAGS, g_spBattleModelParent, 0, 0, 0, 0,
                                          MODEL_WHITE, 0, 0, 0, 0);
    SceneModelPtr spPlayer;
    SceneModelPtr spRelative;
    SceneModelPtr spCamera;
    if (man) {
        spCamera = new SceneModel("lost_rel_cam_men.kfm", SCENE_MODEL_FLAGS, g_spCutsceneRoot, 0, 0, 0, 0, MODEL_WHITE,
                                  0, 0, 0, 0);
    } else {
        spCamera = new SceneModel("lost_rel_cam_sis.kfm", SCENE_MODEL_FLAGS, g_spCutsceneRoot, 0, 0, 0, 0, MODEL_WHITE,
                                  0, 0, 0, 0);
    }
    if (relative < LR_COUNT) {
        spPlayer = LoadCharacterModel(g_spCutsceneRoot, s_lostRelativeModels[relative].player, 0, 0, 0, 0, MODEL_WHITE,
                                      1, 0, 0, 0, 0);
        spRelative = new SceneModel(s_lostRelativeModels[relative].relative, SCENE_MODEL_FLAGS, g_spCutsceneRoot, 0, 0,
                                    0, 0, MODEL_WHITE, 0, 0, 0, 0);
    } else {
        const char* looks[3] = { "plain", "attractive", "beautiful" };
        String path;
        path.Format("pc_lost_daughter_%s_%d.kfm", looks[g_cities[daughterCity].daughterBeauty & 3],
                    (daughterCity & 1) + 1);
        spPlayer = LoadCharacterModel(g_spCutsceneRoot, path.m_chars, 0, 0, 0, 0, MODEL_WHITE, 1, 0, 0, 0, 0);
        spRelative = CreateDaughterModel(daughterCity, (daughterCity & 1) + 1,
                                         g_cities[daughterCity].daughterBeauty & 3, DAUGHTER_POSE_LOST);
    }
    spRoom->SetUpdateCulled(true);
    spDoor->SetUpdateCulled(true);
    spPlayer->SetUpdateCulled(true);
    spRelative->SetUpdateCulled(true);
    int captionMs = 0;
    if (g_strBuffer[0] != '\0') {
        captionMs = SCENE_CAPTION_DELAY_MS - (int)(g_currentScaledInputLogTimeSecs * -1000.0f);
    }
    PushScreenState(SCREEN_ID_FOUND_RELATIVE);
    PushSceneCamera(spCamera, "Camera All");
    SetCameraNearFar(g_spCamera, SCENE_NEAR_PLANE, SCENE_FAR_PLANE);
    spRoom->GetRoot();
    spRoom->SetLitNode(g_spCutsceneRoot);
    spRoom->SetLitNode(g_spActorRoot);
    spRoom->SetLitNode(g_spBattleModelParent);
    spRelative->GetRoot();
    spRoom->GetRoot()->Update(0.0f, true);
    NiPoint3 shadowPoint;
    shadowPoint = GetNodePosition(spRoom, "shadow_01");
    spRoom->m_shadowPoint = shadowPoint;
    spDoor->m_shadowPoint = shadowPoint;
    spRelative->m_shadowPoint = shadowPoint;
    spPlayer->m_shadowPoint = shadowPoint;
#ifdef PIRATES_MODERN
    PadLegendScope legend("<A> Skip");
#endif
    StartPreparedMusic();
    for (int animation = FOUND_ANIM_FIRST; animation < FOUND_ANIM_END; animation++) {
#ifdef PIRATES_MODERN
        // Exact ms into the animations: whole ones held the pose above 1000 frames a second.
        double timeMs = 0.0;
#else
        int timeMs = 0;
#endif
        int durationMs = (int)(spCamera->GetAnimationDuration(animation) * 1000.0f);
#ifdef PIRATES_MODERN
        double startMs = g_currentScaledInputLogTimeMs;
#else
        int startMs = (int)(g_currentScaledInputLogTimeSecs * 1000.0f);
#endif
        if (durationMs > 0) {
            do {
                int key = GetRawInput(NULL);
#ifdef PIRATES_MODERN
                if (key == VK_ESCAPE || key == VK_SPACE || key == VK_RETURN || g_clickButton != 0 || g_bQuitting
                    || IsPadSkipKey(key)) {
#else
                if (key == VK_ESCAPE || key == VK_SPACE || key == VK_RETURN || g_clickButton != 0 || g_bQuitting) {
#endif
                    if (g_bMusicPlaying) {
                        ReleaseSound2D(&g_musicSound);
                        g_bMusicPlaying = false;
                    }
                    animation = FOUND_ANIM_END;
                    break;
                }
                spRoom->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, 0, timeMs);
                spPlayer->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, animation, timeMs);
                spDoor->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, animation, timeMs);
                spRelative->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, animation, timeMs);
                PoseSceneCamera(spCamera, animation, timeMs);
                DrawLetterbox(spLetterbox);
                if (captionMs != 0 && captionMs <= (int)(g_currentScaledInputLogTimeSecs * 1000.0f)) {
                    DrawLetterboxCaption(g_strBuffer);
                }
                RenderFrame(false, 0.0f, NULL);
                // The modern build paces frames at the present (render/FramePacing.h).
#ifndef PIRATES_MODERN
                Sleep(5);
#endif
#ifdef PIRATES_MODERN
                timeMs = g_currentScaledInputLogTimeMs - startMs;
#else
                timeMs = -startMs - (int)(g_currentScaledInputLogTimeSecs * -1000.0f);
#endif
            } while (timeMs < durationMs);
        }
    }

    if (bOfferLostCityMap) {
        g_textFormatter.AppendText((g_player.nRelativesFound & 1) ? "'I have an amazing story to tell you.' he says. "
                                                           : "'I have an amazing story to tell you.' she says. ");
        bool giveMapPiece = false;
        if (FindMission(BMT_VillainRoaming, MT_DefeatMontalban) > 0 || (g_gameFlags & GF_DefeatedMontalban)) {
            if (g_player.nLostCitiesFound < LOST_CITY_COUNT) {
                g_textFormatter.AppendText("'While held captive I managed to obtain this piece of a map to the legendary lost "
                                     "city of the @LOSTCITY! ",
                                     g_player.nLostCitiesFound);
                g_textFormatter.AppendText("I will trust this map to you for safekeeping.'\n");
                WordWrapToThreeLines(MESSAGE_WIDTH);
                giveMapPiece = true;
            } else {
                g_textFormatter.AppendText("'Well, maybe some other time.'\n");
            }
        } else {
            GiveMontalbanMission(1);
            WordWrapToThreeLines(MESSAGE_WIDTH);
        }
        int raymondo = FindMission(BMT_VillainRoaming, MT_DefeatRaymondo);
        if (raymondo > 0) {
            HandleMissionOutcome(raymondo, MS_Canceled);
        }
        ShowMessageBox(g_hudWidth / 16, g_hudHeight / 8, "SNAP", 0, MESSAGE_BOX_NO_TIMEOUT, NULL, NULL, -1, 0, 0);
        AddLogEvent(LE_PlayerRescuedRelative, g_player.nRelativesFound, 0, 0);
        g_player.nRelativesFound++;
        if (giveMapPiece) {
            GiveMapPiece(MQ_LostCity, g_mapQuests[MQ_LostRelative].xPosLo, g_mapQuests[MQ_LostRelative].yPosLo, 1, 0);
        }
    }
    spRoom->ClearLitNode(g_spActorRoot);
    spRoom->ClearLitNode(g_spCutsceneRoot);
    spRoom->ClearLitNode(g_spBattleModelParent);
    PopWorldLights();
    g_bUpdateEffects = 1;
    PopCamera();
    PopScreenState();
}

void PlayTreasureDigScene()
{
    if (g_bQuitting) {
        return;
    }
    QueueStopAllMusic(1.0f);
    PrepareMusic(S2D_Sailing_FindTreasure, -1, -1, -1);
    WaitCursor waitCursor;
    SceneModelPtr spCamera;
    SceneModelPtr spPlayer;
    SceneModelPtr spCrew[DIG_CREW_COUNT];
    SceneModelPtr spChest;
    SceneModelPtr spBackground;
    spCamera = new SceneModel("hid_treas_cam.kfm", DIG_MODEL_FLAGS, g_spCutsceneRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                              0);
    spPlayer = LoadCharacterModel(g_spCutsceneRoot, "pc_hid_treas.kfm", 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0, 0);
    spChest = new SceneModel("hid_treas_chest.kfm", DIG_MODEL_FLAGS, g_spCutsceneRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                             0, 0);
    spCrew[0] = CreateCrewmanModel(CREWMAN_TREASURE_DIG, 0, CREWMAN_NO_SEED, NULL, NULL, NULL, -1, g_spCutsceneRoot);
    spCrew[1] = CreateCrewmanModel(CREWMAN_TREASURE_DIG, 1, CREWMAN_NO_SEED, NULL, NULL, NULL, -1, g_spCutsceneRoot);
    spCrew[2] = CreateCrewmanModel(CREWMAN_TREASURE_DIG, 2, CREWMAN_NO_SEED, NULL, NULL, NULL, -1, g_spCutsceneRoot);
    spCrew[3] = CreateCrewmanModel(CREWMAN_TREASURE_DIG, 3, CREWMAN_NO_SEED, NULL, NULL, NULL, -1, g_spCutsceneRoot);
    spCrew[4] = CreateCrewmanModel(CREWMAN_TREASURE_DIG, 4, CREWMAN_NO_SEED, NULL, NULL, NULL, -1, g_spCutsceneRoot);
    spBackground = new SceneModel("reward_dig_background.nif", DIG_MODEL_FLAGS, g_spBattleModelParent, 0, 0, 0, 0,
                                  MODEL_WHITE, 0, 0, 0, 0);
    PushSceneCamera(spCamera, "Camera All");
    SetCameraNearFar(g_spCamera, DIG_NEAR_PLANE, DIG_FAR_PLANE);
    SceneModelPtr spLetterbox = CreateLetterbox();
    spBackground->SetLitNode(g_spCutsceneRoot);
    PushWorldLightsOff();
    g_bUpdateEffects = 1;
    PushScreenState(SCREEN_ID_TREASURE_DIG);
    int captionMs = 0;
    if (g_strBuffer[0] != '\0') {
        captionMs = SCENE_CAPTION_DELAY_MS - (int)(g_currentScaledInputLogTimeSecs * -1000.0f);
    }
#ifdef PIRATES_MODERN
    PadLegendScope legend("<A> Skip");
#endif
    StartPreparedMusic();
    for (int animation = DIG_ANIM_FIRST; animation < DIG_ANIM_END; animation++) {
#ifdef PIRATES_MODERN
        // Exact ms into the animations: whole ones held the pose above 1000 frames a second.
        double timeMs = 0.0;
#else
        int timeMs = 0;
#endif
        int durationMs = (int)(spCamera->GetAnimationDuration(animation) * 1000.0f);
#ifdef PIRATES_MODERN
        double startMs = g_currentScaledInputLogTimeMs;
#else
        int startMs = (int)(g_currentScaledInputLogTimeSecs * 1000.0f);
#endif
        if (durationMs > 0) {
            do {
                int key = GetRawInput(NULL);
#ifdef PIRATES_MODERN
                if (key == VK_ESCAPE || key == VK_SPACE || key == VK_RETURN || g_clickButton != 0 || g_bQuitting
                    || IsPadSkipKey(key)) {
#else
                if (key == VK_ESCAPE || key == VK_SPACE || key == VK_RETURN || g_clickButton != 0 || g_bQuitting) {
#endif
                    if (g_bMusicPlaying) {
                        ReleaseSound2D(&g_musicSound);
                        g_bMusicPlaying = false;
                    }
                    animation = DIG_ANIM_END;
                    break;
                }
                spBackground->SetLightSet(animation - DIG_ANIM_TEXTURE_SET_BASE);
                spBackground->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, animation, timeMs);
                if (spPlayer->GetAnimation(animation) != NULL) {
                    spPlayer->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, animation, timeMs);
                }
                if (spChest->GetAnimation(animation) != NULL) {
                    spChest->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, animation, timeMs);
                }
                for (int i = 0; i < DIG_CREW_COUNT; i++) {
                    spCrew[i]->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, animation, timeMs);
                }
                PoseSceneCamera(spCamera, animation, timeMs);
                DrawLetterbox(spLetterbox);
                if (captionMs != 0 && captionMs <= (int)(g_currentScaledInputLogTimeSecs * 1000.0f)) {
                    DrawLetterboxCaption(g_strBuffer);
                }
                RenderFrame(false, 0.0f, NULL);
                // The modern build paces frames at the present (render/FramePacing.h).
#ifndef PIRATES_MODERN
                Sleep(5);
#endif
#ifdef PIRATES_MODERN
                timeMs = g_currentScaledInputLogTimeMs - startMs;
#else
                timeMs = -startMs - (int)(g_currentScaledInputLogTimeSecs * -1000.0f);
#endif
            } while (timeMs < durationMs);
        }
    }
    PopScreenState();
    spBackground->ClearLitNode(g_spCutsceneRoot);
    PopWorldLights();
    g_bUpdateEffects = 1;
    PopCamera();
}
