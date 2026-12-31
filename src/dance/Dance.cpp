#include "dance/Dance.h"
#include "dc/DcVenice.h"

#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include <NiMain.h>

#include "audio/AudioManager.h"
#include "audio/AudioQueue.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "audio/SceneSounds.h"
#include "battle/BattleSetup.h"
#include "cheats/CheatCommands.h"
#include "core/Angles.h"
#include "core/AssetIndex.h"
#ifdef PIRATES_MODERN
#include "core/FrameTime.h"
#include "core/Remarks.h"
#endif
#include "core/TextFormat.h"
#include "dance/DanceSupport.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#ifdef PIRATES_MODERN
#include "platform/MovieAndGamepad.h"
#endif
#include "menu/PauseMenu.h"
#include "render/CameraOrbit.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/ModelParts.h"
#include "render/Reflection.h"
#include "render/Renderer.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/SceneModelSetup.h"
#include "render/Sky.h"
#include "render/TimedEffects.h"
#include "sailing/SailingLoop.h"
#include "scene/CrewModels.h"
#include "scene/TownInterior.h"
#include "ui/MessageBox.h"
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
#include "platform/SdlHost.h"
#endif

// The couples on the floor: the player and the daughter, then eight more. Even dancers are the gentlemen, each lady
// is the dancer after her partner. Only every other couple is drawn: the player's and the four after the models.
enum {
    DANCER_COUNT = 18,
    DANCE_MODEL_COUPLES = 4,
};

enum eDancerRole {
    DR_None = 0,
    DR_Gentleman = 1,
    DR_Lady = 2,
};

// The steps, as the gentleman dances them (the lady dances the mirror of left / right and forward / back); also the
// dancers' animations, + STEP_ANIM_MISSED for one danced wrongly and + STEP_ANIM_FLOURISH for one with a flourish.
enum eDanceStep {
    STEP_NONE = 0,
    STEP_LEFT = 1,
    STEP_RIGHT = 2,
    STEP_TURN_LEFT = 3,
    STEP_TURN_RIGHT = 4,
    STEP_FORWARD = 5,
    STEP_BACK = 6,
};
enum {
    STEP_ANIM_MISSED = 20,
    STEP_ANIM_FLOURISH = 40,
    // The daughter's cue of the next step, blended in over the two beats before it; the plain daughter's cue is
    // held at the end of its own animation instead.
    STEP_ANIM_CUE = 10,
    STEP_ANIM_PLAIN_CUE = 90,
    // The daughter leaning into the beat, a hint on the easier levels.
    DAUGHTER_ANIM_BEAT_HINT = 22,
    // Her reactions: delight after a run of flourishes, displeasure at a missed step.
    DAUGHTER_ANIM_DELIGHTED = 20,
    DAUGHTER_ANIM_DISPLEASED = 21,
    // The governor and the butler, watching: idle, and their reaction to a missed step.
    SPECTATOR_ANIM_IDLE = 1001,
    SPECTATOR_ANIM_DISAPPROVE = 1080,
};

enum eDancerFlags {
    DF_JUDGED = 1,           // the step has been judged
    DF_MISSED = 2,
    DF_MISSED_PATTERN = 4,   // a step of the pattern was missed
    DF_FLOURISH = 8,
    DF_FLOURISH_SHOWN = 0x10,
};

// The state of the dance (one int of flags).
enum {
    DANCE_MUSIC_STARTED = 1,     // the music has reached its first cue
    DANCE_STEPS_STARTED = 2,
    DANCE_OVER = 4,
    DANCE_MUSIC_PLAYING = 8,     // the beats are being counted
    DANCE_FIRST_FRAME = 0x10,    // the first frame has been drawn
    DANCE_PAST_LAST_CUE = 0x20,  // the beats go on from the last cue's length
    DANCE_LAST_BAR = 0x40,
    DANCE_KEYPAD_BLINK = 0x4000,
};

// A dancer on the floor (0x30 bytes). x, y is where the dancer is; endX, endY where the step under way ends.
struct Dancer {
    int role;  // eDancerRole
    int endX;
    int endY;
    int x;
    int y;
    int facing;     // 0..7, g_dirToXOffset's directions
    int endFacing;  // facing at the end of the step under way
    int step;       // eDanceStep
#ifdef PIRATES_MODERN
    double timeMs;  // into the step's animation, exact (the music's whole ms held the pose above 1000 frames a second)
#else
    int timeMs;     // into the step's animation
#endif
    int pressed;    // the step the player's key asked for (the player only)
    int nextStep;   // the step the daughter cues
    unsigned int flags;  // eDancerFlags
};

enum {
    DANCE_PATTERN_COUNT = 10,
    DANCE_PATTERN_STEPS = 8,
};
// The step patterns, a bar a step; harder ones further on.
static signed char s_dancePatterns[DANCE_PATTERN_COUNT][DANCE_PATTERN_STEPS] = {
    {0, 2, 0, 1, 0, 2, 0, 1},
    {0, 1, 0, 2, 0, 1, 0, 2},
    {0, 3, 0, 3, 0, 3, 0, 3},
    {0, 4, 0, 4, 0, 4, 0, 4},
    {0, 5, 4, 4, 0, 5, 4, 4},
    {2, 4, 2, 4, 2, 4, 2, 4},
    {1, 3, 1, 3, 1, 3, 1, 3},
    {5, 6, 4, 4, 6, 5, 3, 3},
    {4, 6, 4, 6, 4, 6, 4, 6},
    {3, 6, 3, 5, 3, 6, 3, 5},
};
static int s_danceBeatsPerBar = 3;
// A flourish (the right key early or late in the step) waiting for the next beat.
static int s_bDanceFlourishPending;
static Dancer s_dancers[DANCER_COUNT];
// The keypad's highlight hints are shown; set while the player is struggling on the easier levels.
static int s_bDanceHints;
// The ballroom's dance_hide_01 is culled (while the camera looks along the floor from its side).
static bool s_bDanceHideCulled;

static const int SCREEN_ID_DANCE =
    SCREEN_WORLD_GLOW | (SCREEN_DRAW_ALL & ~(SCREEN_DRAW_SKY | SCREEN_DRAW_WATER | SCREEN_DRAW_CANOPY));
// How far the dancers move: the side steps, the turns, and (stepLength) forward and back.
static const int SIDE_STEP_LENGTH = 581;
static const int TURN_STEP_LENGTH = 300;
static const int COUPLE_CIRCLE_RADIUS = 968;
// The camera: its distance (zoom) starts far and closes in as the score rises.
static const int DANCE_ZOOM_START = 6000;
static const int CAMERA_PITCH = 0x0e38e38e;          // 20 degrees, at the starting zoom
static const int CAMERA_PITCH_PER_ZOOM = 23860;      // a 500th of a degree
static const int CAMERA_SWING_PER_ZOOM = 39768;      // a 300th of a degree
static const int CAMERA_FOV = 0x2aaaaaaa;            // 60 degrees
static const int CAMERA_TURN_ACCELERATION = 0x3cae75;  // a third of a degree
static const int CAMERA_TURN_MAX_RATE = ANGLE_DEGREES(5);
static const int CAMERA_HEIGHT = 600;
#ifdef PIRATES_MODERN
static const double MUSIC_STEP_BACK_MS = 100.0;  // a music position this little behind the last frame's is not followed
#endif
// DrawHudModel's rotation in degrees: one heading unit.
static const float DEGREES_PER_HEADING_UNIT = 360.0f / 4294967296.0f;
static const int HEART_Y = 44;
// The governor and the butler stand at the side of the floor.
static const int SPECTATOR_X = -1750;
static const int SPECTATOR_Y = 1750;

#ifdef PIRATES_MODERN
int g_danceAudioOffsetMs;
int g_danceLeniency = DANCE_LENIENCY_OFF;

// Remarks (/R1:Dance): each step key with its time in the step's animation, and each step as it is judged.
static const char* s_danceRemarksGroup = "Dance";
static const char* s_danceRemarksGroupId = RegisterRemarkGroup(s_danceRemarksGroup);

static bool OutputDanceRemarksF(int level, const char* format, ...) {
    if (!g_bOutputRemarks || (level != RL_Always && g_remarkLevels == 0)) {
        return false;
    }
    va_list args;
    va_start(args, format);
    return OutputRemarksVF(s_danceRemarksGroup, level, format, args);
}

// The dance's logic on the frame's time (render/FramePacing.h). The camera, the zoom and the keypad's blink were
// stepped once a frame, at most a frame each 10 ms (the loop's wait): their nominal tick, so they move as the original
// did at its cap, and so as our build did before.
static const double DANCE_NOMINAL_TICK_MS = 10.0;
// The daughter's reaction (her head_happy / head_sad, 1.3 s as authored) was advanced 25 ms a frame: in real time at
// 40 frames a second, 2.5 times too fast at the loop's cap. Now in real time at any rate. It is also the window in
// which a delighted daughter forgives a missed step (difficulty 1 and up): 1.3 s, from 0.52 s at 100 frames a second
// and 0.87 s at 60.
static const double REACTION_MS_PER_FRAME_MS = 1.0;
#endif

int Dance(int beauty, BOOL bNotTrainer, int cityIndex)
{
    HCURSOR waitCursor = g_hWaitCursor;
    if (waitCursor == NULL) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        waitCursor = SdlLoadCursor(IDC_WAIT);
#else
        waitCursor = LoadCursorA(NULL, IDC_WAIT);
#endif
    }
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    HCURSOR prevCursor = SdlGetCursor();
    SdlSetCursor(waitCursor);
#else
    HCURSOR prevCursor = GetCursor();
    SetCursor(waitCursor);
#endif
    StartDanceSounds();
    s_bDanceHideCulled = false;
    LoadKeypadModels(KPL_Dance);
    PushScreenState(SCREEN_ID_DANCE);
    NiColor savedBackground = g_backgroundColor;
    SetBackgroundColor(g_tavernBackgroundColor);
    PushWorldLightsOff();
    g_bUpdateEffects = 1;
#ifdef PIRATES_MODERN
    double spectatorMs = 0.0;  // exact: whole ms held the pose above 1000 frames a second
#else
    int spectatorMs = 0;
#endif
    int firstBeatLength = 0;
    int nearBeat = 0;
    int presses = 0;
    SetCameraNearFar(g_spCamera, 500.0f, 50000.0f);
    int stepLength = 800;
    if (!bNotTrainer) {
        do {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
            SdlSetCursor(prevCursor);
#else
            SetCursor(prevCursor);
#endif
            g_textFormatter.SetText(
                "Dancing with the\nGovernor's daughter!\nChoose difficulty...\n Argh.\n Arghhh!\n Arghhhhh!!\n");
            beauty = g_difficulty = ShowMessageBox(g_hudWidth / 2 + 28, g_hudHeight / 3,
                                                          "daughter.pcx", 0, -1, NULL, NULL, -1, 0, 0);
            if (beauty == -1) {
                PopWorldLights();
                StopDanceSounds();
                PopScreenState();
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
                SdlSetCursor(prevCursor);
#else
                SetCursor(prevCursor);
#endif
                return -1;
            }
            g_textFormatter.SetText("Dancing with the\nGovernor's daughter!\nChoose ballroom...\n Spanish. (4 beats)\n "
                              "English.\n French.\n Dutch.\n");
            cityIndex = ShowMessageBox(g_hudWidth / 2 + 28, g_hudHeight / 3, "daughter.pcx", 0, -1,
                                              NULL, NULL, -1, 0, 0);
        } while (cityIndex == -1);
        s_danceBeatsPerBar = 4 - (cityIndex != NAT_Spanish);
        g_cityStats[cityIndex].nation = (char)cityIndex;
    } else {
        int odds = g_difficulty + 3;
        s_danceBeatsPerBar = (rand1(odds) >= 3) + 3;
    }
    if (g_difficulty == -1) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        SdlSetCursor(prevCursor);
#else
        SetCursor(prevCursor);
#endif
        return -1;
    }
    if (s_danceBeatsPerBar == 4) {
        stepLength = 600;
    }
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    SdlSetCursor(waitCursor);
#else
    SetCursor(waitCursor);
#endif

    SceneModel* ballroom;
    SceneModel* ballroomLights;
#ifdef PIRATES_DC
    switch (DcVeniceAsSpain(g_cityStats[cityIndex].nation)) {
#else
    switch (g_cityStats[cityIndex].nation) {
#endif
        case NAT_English:
            ballroom = new SceneModel(g_spSetRoot, "e_gov_ballroom.NIF", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            ballroomLights = new SceneModel(g_spSetRoot, "e_gov_ballroom_lights.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            break;
        case NAT_Spanish:
            ballroom = new SceneModel(g_spSetRoot, "s_gov_ballroom.NIF", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            ballroomLights = new SceneModel(g_spSetRoot, "s_gov_ballroom_lights.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            break;
        case NAT_Dutch:
            ballroom = new SceneModel(g_spSetRoot, "d_gov_ballroom.NIF", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            ballroomLights = new SceneModel(g_spSetRoot, "d_gov_ballroom_lights.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            break;
        default:
            ballroom = new SceneModel(g_spSetRoot, "f_gov_ballroom.NIF", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            ballroomLights = new SceneModel(g_spSetRoot, "f_gov_ballroom_lights.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            break;
    }
    SceneModel* candleFlame =
        new SceneModel("fx_candle_flame_dance.nif", 0, g_spCutsceneRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    SceneModel* fireplaceFlames =
        new SceneModel("fx_fireplace_flames_dance.nif", 0, g_spCutsceneRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    SceneModel* fireplaceLight =
        new SceneModel("fx_fireplace_light.nif", 0, g_spCutsceneRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    candleFlame->m_duration = -1.0f;
    fireplaceFlames->m_duration = -1.0f;
    fireplaceLight->m_duration = -1.0f;
    ballroom->SetUpdateCulled(true);
    fireplaceFlames->SetLitNode(g_spSceneRoot);
    fireplaceLight->SetLitNode(g_spSceneRoot);
    ballroomLights->SetLitNode(g_spSceneRoot);
    ballroom->SetLitNode(g_spSceneRoot);
    ballroom->SetLitNode(g_spInterfaceRoot);

    // The floor mirrors the room where the hardware has the shaders for it.
    Reflection floorReflection;
    unsigned int vertexShader;
    unsigned int pixelShader;
    GetSupportedShaderVersions(&vertexShader, &pixelShader);
    if (pixelShader > 10) {
        NiAVObject* floorShader = ballroom->GetRoot()->GetObjectByName("f_br_floor_shader");
        NiNode* floor = static_cast<NiNode*>(ballroom->GetRoot()->GetObjectByName("f_br_floor"));
        floor->GetAt(0)->SetAppCulled(true);
        NiAVObject* surface = static_cast<NiNode*>(floorShader)->GetAt(0);
        surface->SetAppCulled(false);
        floorReflection.Init(surface, g_spCamera);
    }

    SceneModel* player = LoadCharacterModel(g_spActorRoot,
                                      s_danceBeatsPerBar == 3 ? "Player_Character.kfm" : "Player_Character_4-4.kfm", 0,
                                      0, 0, 0, 0xffffffff, 0, 0, 0, 0, 0);
    SceneModel* daughter =
        CreateDaughterModel(cityIndex, (cityIndex & 1) + 1,
                            bNotTrainer ? g_cities[cityIndex].daughterBeauty & 3 : beauty,
                            (s_danceBeatsPerBar == 3) + 1);
    LoadAnimations(player, 0);
    LoadAnimations(daughter, 0);
    eNation nation = (eNation)g_cityStats[cityIndex].nation;
    DressPlayerModel(player, (eRank)(unsigned char)g_player.promotions[nation], nation, g_player.aging);
#ifdef PIRATES_DC
    // The chosen character's model bakes its duel weapons into the hands -- the cutlass and the pistol, and
    // Montalban's sword named for him instead -- and the dance animations never key them, so they swing along
    // with the figure. The ball is no fight: hide them. The player's own model has no such nodes, so without a
    // chosen look this finds nothing.
    static const char* s_danceWeaponNodes[] = {
        "Cutlass_01", "Cutlass_01_shadow", "pistol", "pistol01", "pistol_shadow01",
        "ubersword", "uber_villain_sword", "uber_villain_sword_shad",
    };
    for (unsigned int i = 0; i < sizeof(s_danceWeaponNodes) / sizeof(s_danceWeaponNodes[0]); ++i) {
        player->HideNode(s_danceWeaponNodes[i], true);
    }
#endif
    SceneModel* heartNormal =
        new SceneModel("HeartNormal.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    SceneModel* heartBright =
        new SceneModel("HeartBright.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    SceneModel* smallHeart =
        new SceneModel("smallheart.nif", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    SceneModel* danceSteps =
        new SceneModel("Dance_Steps.kfm", 0, g_spCutsceneRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    // Where the room's light falls for the camera animations.
    NiPoint3 lightPoint(58.579f, -80.785f, 163.352f);
    player->m_shadowPoint = lightPoint;
    daughter->m_shadowPoint = lightPoint;
    AttachEffectToDummies(ballroom, "candle", candleFlame, 100, -1);
    AttachEffectToDummies(ballroom, "fireplace", fireplaceFlames, 100, -1);
    AttachEffectToDummies(ballroom, "fireplace", fireplaceLight, 100, -1);
    SceneModel* gentlemen[DANCE_MODEL_COUPLES];
    SceneModel* ladies[DANCE_MODEL_COUPLES];
    gentlemen[0] = new SceneModel(g_spActorRoot, s_danceBeatsPerBar == 3 ? "dance_m.kfm" : "dance_m_4-4.kfm", 0, 0,
                                  0, 0, -1, 0, 0, 0, 0);
    ladies[0] = new SceneModel(g_spActorRoot, s_danceBeatsPerBar == 3 ? "dancer_f.kfm" : "dancer_f_4-4.kfm", 0, 0,
                               0, 0, -1, 0, 0, 0, 0);
    LoadAnimations(gentlemen[0], 0);
    LoadAnimations(ladies[0], 0);
    SceneModel* governor = CreateGovernorModel(cityIndex, GetCrewModelNation(CREW_MODEL_GOVERNOR, cityIndex), 0);
    SceneModel* butler = CreateButlerModel(GetCrewModelNation(CREW_MODEL_BUTLER, cityIndex));

    if (PlayDanceCamera(DANCE_CAMERA_INTRO, player, daughter, ballroom, &floorReflection)) {
        QueuePlaySound2D(S2D_Dance_ConductBaton, -1, -1, -1, NULL, -1.0f, -1);
        PlayDanceCamera(DANCE_CAMERA_DAUGHTER + beauty, player, daughter, ballroom, &floorReflection);
    }
    SetCameraNearFar(g_spCamera, 600.0f, 50000.0f);

    // The music: the faster variants for the harder levels.
    int track = s_danceBeatsPerBar != 3 ? S2D_Dance44Normal : S2D_Dance34Normal;
    int variant;
    if (s_danceBeatsPerBar == 3) {
        switch (rand() % 3 - 1 + g_difficulty) {
            case 0:
                variant = 3;
                break;
            case 1:
                variant = 4;
                break;
            case 2:
                variant = 0;
                break;
            case 3:
                variant = 2;
                break;
            case 4:
                variant = 6;
                break;
            case 5:
                variant = 1;
                break;
            default:
                variant = 5;
                break;
        }
    } else {
        switch (rand() % 3 - 1 + g_difficulty / 2) {
            case 0:
                variant = 3;
                break;
            case 1:
                variant = 2;
                break;
            case 2:
                variant = 0;
                break;
            case 3:
                variant = 4;
                break;
            default:
                variant = 1;
                break;
        }
    }
    g_audioManager.LoadDanceCues(track, variant);
#ifdef PIRATES_BUGFIX
    // Without sound (Config.ini's AudioSystem = 0, or no device) no music is loaded and so no cue: the original then
    // divided by the length of a beat between two missing cues (both -1) on the dance's first frame. Here the beats
    // come at a steady tempo from the game's clock instead, about the shipped tracks' (their median beat).
    bool bSilentDance = g_audioManager.GetCueTimeMs(1) == -1;
    if (bSilentDance) {
        g_audioManager.m_cues.MakeSteady(s_danceBeatsPerBar == 4 ? 210 : 180,
                                         s_danceBeatsPerBar == 4 ? 430 : 500);
    }
#endif
    int beatMs = g_audioManager.GetCueTimeMs(0);
    int nextBeatMs = g_audioManager.GetCueTimeMs(1);
    g_audioManager.StartMusicTrack(true, track, 100, &g_danceMusicSound, variant);

    butler->GetRoot();
    gentlemen[1] = gentlemen[0]->Clone(0);
    gentlemen[2] = gentlemen[0]->Clone(0);
    gentlemen[3] = gentlemen[0]->Clone(0);
    ladies[1] = ladies[0]->Clone(0);
    ladies[2] = ladies[0]->Clone(0);
    ladies[3] = ladies[0]->Clone(0);
    NiPoint3 floorShadowPoint(0.0f, 0.0f, 1500.0f);
    player->m_shadowPoint = floorShadowPoint;
    daughter->m_shadowPoint = floorShadowPoint;
    gentlemen[0]->m_shadowPoint = floorShadowPoint;
    gentlemen[1]->m_shadowPoint = floorShadowPoint;
    gentlemen[2]->m_shadowPoint = floorShadowPoint;
    gentlemen[3]->m_shadowPoint = floorShadowPoint;
    ladies[0]->m_shadowPoint = floorShadowPoint;
    ladies[1]->m_shadowPoint = floorShadowPoint;
    ladies[2]->m_shadowPoint = floorShadowPoint;
    ladies[3]->m_shadowPoint = floorShadowPoint;
    for (int couple = 0; couple < DANCE_MODEL_COUPLES; couple++) {
        switch (rand() % 4) {
            case 0:
                ReplaceTexture(gentlemen[couple]->GetRoot(), 0, "dance_m1.dds", "dance_m4.dds");
                ReplaceTexture(ladies[couple]->GetRoot(), 0, "dancer1_F.dds", "dancer3_F.dds");
                break;
            case 1:
                ReplaceTexture(gentlemen[couple]->GetRoot(), 0, "dance_m1.dds", "dance_m2.dds");
                break;
            case 2:
                ReplaceTexture(ladies[couple]->GetRoot(), 0, "dancer1_F.dds", "dancer2_F.dds");
                break;
            case 3:
                ReplaceTexture(gentlemen[couple]->GetRoot(), 0, "dance_m1.dds", "dance_m3.dds");
                ReplaceTexture(ladies[couple]->GetRoot(), 0, "dancer1_F.dds", "dancer4_F.dds");
                break;
        }
    }
    RemoveTimedEffectsOfModel(&g_timedEffects, candleFlame, 0);
    RemoveTimedEffectsOfModel(&g_timedEffects, fireplaceFlames, 0);
    RemoveTimedEffectsOfModel(&g_timedEffects, fireplaceLight, 0);
    AttachEffectToDummies(ballroom, "candle", candleFlame, 1000, -1);
    AttachEffectToDummies(ballroom, "fireplace", fireplaceFlames, 1000, -1);
    AttachEffectToDummies(ballroom, "fireplace", fireplaceLight, 1000, -1);

    int heartPulseCounter = 0;
    int hearts = 0;  // the run of flourishes, shown as hearts
    int streak = 0;
    int streakGoal = beauty;
    s_bDanceFlourishPending = 0;
    AssetStream unusedStream;
    int frameStartMs;
    if (s_danceBeatsPerBar == 4) {
        rand();
    } else {
        frameStartMs = rand() % 6;
    }
    int startMs = (int)(g_currentScaledInputLogTimeSecs * 1000.0f);
    memset(s_dancers, 0, sizeof(s_dancers));
    unsigned int danceState = 0;
    int cueX = 0;
    int cueY = 0;
    for (int i = 0; i < DANCER_COUNT; i++) {
        Dancer& dancer = s_dancers[i];
        if (i >= 2) {
            int heading = (i / 2) << 29;
            dancer.endX += SafeGetAxisAlignedDistance(heading - ANGLE_EIGHTH_TURN, COUPLE_CIRCLE_RADIUS);
            dancer.endY += SafeGetAxisAlignedDistance(heading + ANGLE_EIGHTH_TURN, COUPLE_CIRCLE_RADIUS);
        }
        dancer.facing = 0;
        dancer.endY += (i & 1) ? 300 : -300;
        dancer.x = dancer.endX;
        dancer.y = dancer.endY;
        dancer.role = i % 2 + 1;
        dancer.flags = 0;
    }
    // The time the last frame took, which the beats are counted ahead by once the cues have run out.
    int lagMs = 43 - g_difficulty * 3;
    int patternLimit = g_difficulty + beauty + 1;
    s_bDanceHints = 0;
    int cameraX = 0;
    int cameraXRate = 0;
    int cameraY = 0;
    int cameraYRate = 0;
    int cameraHeading = 0;
    int cameraHeadingRate = 0;
    int zoom = DANCE_ZOOM_START;
#ifdef PIRATES_MODERN
    double lastMusicMs = 0.0;  // the last frame's
    // The camera's place, rates and zoom kept whole between frames, so that short frames lose nothing to truncation;
    // the ints above are what is drawn from them. The keypad's blink keeps its fraction too.
    double cameraXExact = 0.0;
    double cameraXRateExact = 0.0;
    double cameraYExact = 0.0;
    double cameraYRateExact = 0.0;
    double cameraHeadingCarry = 0.0;
    double cameraHeadingRateExact = 0.0;
    double zoomExact = DANCE_ZOOM_START;
    double blinkTicks = 0.0;
#endif
    int pattern = rand1(patternLimit);
    int patternStep = 1;
    int cueBeat = -3;
    int score = 5;
    int bestScore = 0;
    int reaction = -1;
#ifdef PIRATES_MODERN
    double reactionMs = 0.0;  // exact: whole ms held the pose above 1000 frames a second
#else
    int reactionMs = 0;
#endif
    int beat = 0;
    int beatLength;
#ifdef PIRATES_MODERN
    // Gameplay fix (FIX_DanceHeardBeat): the original judges by the position Miles has mixed, which is ahead of what
    // is heard by the mixing latency (about 95 ms in 6.6) and the output's own; the steps and their windows sat that
    // early against the music.
    int heardOffsetMs = IsFixEnabled(FIX_DanceHeardBeat) ? GetDigitalOutputLatencyMs() + g_danceAudioOffsetMs : 0;
    // Taken once: a change on the pause menu's options page waits for the next dance.
    int leniency = g_danceLeniency < DANCE_LENIENCY_OFF   ? DANCE_LENIENCY_OFF
                   : g_danceLeniency > DANCE_LENIENCY_MAX ? DANCE_LENIENCY_MAX
                                                          : g_danceLeniency;
    int bar = 0;  // for the remarks
    OutputDanceRemarksF(RL_Info, "start: %d beats a bar, difficulty %d, leniency %d, heard offset %d ms",
                        s_danceBeatsPerBar, g_difficulty, leniency, heardOffsetMs);
#endif
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    SdlSetCursor(prevCursor);
#else
    SetCursor(prevCursor);
#endif

    do {
#ifndef PIRATES_MODERN
        frameStartMs = GetElapsedTimeMs();  // only the 10 ms wait reads it
#endif
        int frameTimeMs = (int)(g_currentScaledInputLogTimeSecs * 1000.0f);
#ifdef PIRATES_MODERN
        // The last frame's length (0 while paused), in the nominal ticks and in ms.
        double frameTicks = FrameTicks(DANCE_NOMINAL_TICK_MS);
        double frameMs = g_elapsedScaledInputLogTimeSecs * 1000.0;
#endif
        if (cameraHeading < -ANGLE_EIGHTH_TURN || cameraHeading > ANGLE_EIGHTH_TURN) {
            if (s_bDanceHideCulled) {
                NiAVObject* hide = ballroom->GetRoot()->GetObjectByName("dance_hide_01");
                if (hide != NULL) {
                    hide->SetAppCulled(false);
                }
            }
            s_bDanceHideCulled = false;
        } else {
            if (s_bDanceHideCulled != true) {
                NiAVObject* hide = ballroom->GetRoot()->GetObjectByName("dance_hide_01");
                if (hide != NULL) {
                    hide->SetAppCulled(true);
                }
            }
            s_bDanceHideCulled = true;
        }
        ballroom->Draw(-700, 1000, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 1000, -1, 0);
        GetSupportedShaderVersions(&vertexShader, &pixelShader);
        if (pixelShader > 10) {
            floorReflection.m_spScene->AttachChild(g_spActorRoot, true);
#ifdef PIRATES_MODERN
            // The transforms only, not the controllers (as scene/TownInterior.cpp's study): set to
            // time 0, the dancers showed it on frames sharing a millisecond with the last (none at 10 ms).
            floorReflection.m_spScene->Update(0.0f, false);
#else
            floorReflection.m_spScene->Update(0.0f, true);
#endif
            floorReflection.m_spScene->AttachChild(g_spSetRoot, true);
#ifdef PIRATES_MODERN
            floorReflection.m_spScene->Update(0.0f, false);
#else
            floorReflection.m_spScene->Update(0.0f, true);
#endif
            NiAVObject* floorShader = g_spSetRoot->GetObjectByName("f_br_floor_shader");
            floorShader->SetAppCulled(true);
            floorReflection.Render(ballroom->GetRoot());
            floorShader->SetAppCulled(false);
            floorReflection.m_spScene->DetachChild(g_spActorRoot);
#ifdef PIRATES_MODERN
            floorReflection.m_spScene->Update(0.0f, false);
#else
            floorReflection.m_spScene->Update(0.0f, true);
#endif
            floorReflection.m_spScene->DetachChild(g_spSetRoot);
#ifdef PIRATES_MODERN
            floorReflection.m_spScene->Update(0.0f, false);
#else
            floorReflection.m_spScene->Update(0.0f, true);
#endif
            g_spSceneRoot->AttachChild(g_spActorRoot, true);
            g_spSceneRoot->AttachChild(g_spSetRoot, true);
            g_spSceneRoot->UpdateEffects();
        }

        // The beats: the music's cues while they last, then on at the last beat's length.
#ifdef PIRATES_MODERN
        // Between the audio thread's reads the music's position runs on with the clock (they came about 31 ms apart);
        // and with FIX_DanceHeardBeat it is where the music is heard, not how far Miles has mixed it.
        // Exact, as the dancers' times that follow it (whole ms held their poses above 1000 frames a second).
        double musicMs = GetReportedPositionNowMs() - g_musicStartMs - heardOffsetMs;
#else
        int musicMs = g_audioSystem.m_startPosition - g_musicStartMs;
#endif
#ifdef PIRATES_BUGFIX
        // Without sound the steady beats run on the game's clock from the dance's start.
        if (bSilentDance) {
#ifdef PIRATES_MODERN
            musicMs = g_currentScaledInputLogTimeMs - startMs;
#else
            musicMs = (int)(g_currentScaledInputLogTimeSecs * 1000.0f) - startMs;
#endif
        }
#endif
        if (danceState & DANCE_PAST_LAST_CUE) {
#ifdef PIRATES_MODERN
            musicMs = lagMs + g_currentScaledInputLogTimeMs - startMs;
#else
            musicMs = lagMs - (int)(g_currentScaledInputLogTimeSecs * -1000.0f) - startMs;
#endif
#ifdef PIRATES_MODERN
#ifdef PIRATES_BUGFIX
            if (!bSilentDance)
#endif
            musicMs -= heardOffsetMs;
#endif
        }
#ifdef PIRATES_MODERN
        // The position run on between reads can be a few ms ahead of the next one read. Stepping back over a beat just
        // started showed every dancer at the start of the step for a frame, so it waits there instead.
        if (musicMs < lastMusicMs && lastMusicMs - musicMs < MUSIC_STEP_BACK_MS) {
            musicMs = lastMusicMs;
        }
        lastMusicMs = musicMs;
#endif
        if (musicMs >= g_audioManager.GetCueTimeMs(0)) {
            danceState |= DANCE_MUSIC_STARTED;
        }
        int newBar = 0;
        if ((danceState & DANCE_MUSIC_PLAYING) && musicMs >= nextBeatMs) {
            if (!(danceState & DANCE_PAST_LAST_CUE)) {
                beat++;
                beatMs = g_audioManager.GetCueTimeMs(beat);
                nextBeatMs = g_audioManager.GetCueTimeMs(beat + 1);
                if (nextBeatMs != -1) {
                    beatLength = nextBeatMs - beatMs;
                    if (firstBeatLength == 0) {
                        firstBeatLength = beatLength;
                    }
                } else {
                    if (beatLength > firstBeatLength * 3 / 2) {
                        beatLength = firstBeatLength * 3 / 2;
                    }
                    danceState |= DANCE_PAST_LAST_CUE;
                    nextBeatMs = beatLength + beatMs;
                }
            } else {
                // Past the music's end the beats slow down, a bar more and the dance is over.
                beatLength += beatLength / 4;
                beatMs = nextBeatMs;
                nextBeatMs += beatLength;
                if (beat % s_danceBeatsPerBar == 0) {
                    if (danceState & DANCE_LAST_BAR) {
                        danceState |= DANCE_OVER;
                    } else {
                        danceState |= DANCE_LAST_BAR;
                    }
                }
                danceState |= DANCE_LAST_BAR;
                beat++;
            }
            if (beat % s_danceBeatsPerBar == 0) {
                // A new bar: every dancer finishes the step and the player's next one begins.
                newBar = 1;
                for (int i = 0; i < DANCER_COUNT; i++) {
                    Dancer& dancer = s_dancers[i];
                    if (dancer.role == DR_None) {
                        continue;
                    }
                    int direction;
                    switch (dancer.step) {
                        case STEP_LEFT:
                            direction = (i & 1) ? dancer.facing + 2 : dancer.facing - 2;
                            dancer.x += g_dirToXOffset[direction & 7] * SIDE_STEP_LENGTH;
                            dancer.y += g_dirToYOffset[direction & 7] * SIDE_STEP_LENGTH;
                            break;
                        case STEP_RIGHT:
                            direction = (i & 1) ? dancer.facing - 2 : dancer.facing + 2;
                            dancer.x += g_dirToXOffset[direction & 7] * SIDE_STEP_LENGTH;
                            dancer.y += g_dirToYOffset[direction & 7] * SIDE_STEP_LENGTH;
                            break;
                        case STEP_TURN_LEFT:
                            direction = (i & 1) ? dancer.facing + 3 : dancer.facing - 1;
                            dancer.x += g_dirToXOffset[direction & 7] * TURN_STEP_LENGTH;
                            dancer.y += g_dirToYOffset[direction & 7] * TURN_STEP_LENGTH;
                            dancer.facing = (dancer.facing + 2) & 7;
                            break;
                        case STEP_TURN_RIGHT:
                            direction = (i & 1) ? dancer.facing - 3 : dancer.facing + 1;
                            dancer.x += g_dirToXOffset[direction & 7] * TURN_STEP_LENGTH;
                            dancer.y += g_dirToYOffset[direction & 7] * TURN_STEP_LENGTH;
                            dancer.facing = (dancer.facing - 2) & 7;
                            break;
                        case STEP_FORWARD:
                            direction = (i & 1) ? dancer.facing - 4 : dancer.facing;
                            dancer.x += g_dirToXOffset[direction & 7] * stepLength;
                            dancer.y += g_dirToYOffset[direction & 7] * stepLength;
                            break;
                        case STEP_BACK:
                            direction = (i & 1) ? dancer.facing : dancer.facing - 4;
                            dancer.x += g_dirToXOffset[direction & 7] * stepLength;
                            dancer.y += g_dirToYOffset[direction & 7] * stepLength;
                            break;
                    }
                    dancer.endFacing = dancer.facing;
                }
                if (danceState != 0) {
                    s_dancers[0].step = s_dancePatterns[pattern][patternStep];
                    danceState |= DANCE_STEPS_STARTED;
                    patternStep++;
                    cueBeat = 0;
                    if (patternStep >= DANCE_PATTERN_STEPS) {
                        // The next pattern: another one, the harder ones more likely as the dance goes on.
                        if (patternLimit < g_difficulty + beauty + 6) {
                            patternLimit++;
                        }
                        int previous = pattern;
                        do {
                            int choices = patternLimit;
                            if (choices < 0) {
                                choices = 0;
                            } else if (choices > DANCE_PATTERN_COUNT) {
                                choices = DANCE_PATTERN_COUNT;
                            }
                            pattern = rand1(choices);
                        } while (pattern == previous || pattern < patternLimit / 3);
                        s_dancers[0].flags &= ~DF_MISSED_PATTERN;
                        patternStep = 0;
                    }
                    if (danceState & DANCE_PAST_LAST_CUE) {
                        patternStep = 0;
                        pattern = 0;
                    }
                    s_dancers[0].flags &= ~(DF_JUDGED | DF_MISSED | DF_FLOURISH);
                    s_dancers[1].flags &= ~(DF_JUDGED | DF_MISSED | DF_FLOURISH);
                    s_dancers[0].endX = s_dancers[0].x;
                    s_dancers[0].endY = s_dancers[0].y;
                    if (s_dancers[0].step == STEP_TURN_LEFT) {
                        s_dancers[0].endFacing = (s_dancers[0].facing + 2) & 7;
                    } else if (s_dancers[0].step == STEP_TURN_RIGHT) {
                        s_dancers[0].endFacing = (s_dancers[0].facing - 2) & 7;
                    }
                    switch (s_dancers[0].step) {
                        case STEP_TURN_LEFT:
                            s_dancers[0].endX =
                                g_dirToXOffset[(s_dancers[0].facing - 1) & 7] * TURN_STEP_LENGTH + s_dancers[0].x;
                            s_dancers[0].endY =
                                g_dirToYOffset[(s_dancers[0].facing - 1) & 7] * TURN_STEP_LENGTH + s_dancers[0].y;
                            break;
                        case STEP_TURN_RIGHT:
                            s_dancers[0].endX =
                                g_dirToXOffset[(s_dancers[0].facing + 1) & 7] * TURN_STEP_LENGTH + s_dancers[0].x;
                            s_dancers[0].endY =
                                g_dirToYOffset[(s_dancers[0].facing + 1) & 7] * TURN_STEP_LENGTH + s_dancers[0].y;
                            break;
                        case STEP_FORWARD:
                            s_dancers[0].endX = g_dirToXOffset[s_dancers[0].facing & 7] * stepLength + s_dancers[0].x;
                            s_dancers[0].endY = g_dirToYOffset[s_dancers[0].facing & 7] * stepLength + s_dancers[0].y;
                            break;
                        case STEP_BACK:
                            s_dancers[0].endX =
                                g_dirToXOffset[(s_dancers[0].facing - 4) & 7] * stepLength + s_dancers[0].x;
                            s_dancers[0].endY =
                                g_dirToYOffset[(s_dancers[0].facing - 4) & 7] * stepLength + s_dancers[0].y;
                            break;
                    }
                    for (int i = 0; i < DANCER_COUNT; i++) {
                        s_dancers[i].step = s_dancers[0].step;
                        if (i & 1) {
                            switch (s_dancers[0].step) {
                                case STEP_LEFT:
                                    s_dancers[i].step = STEP_RIGHT;
                                    break;
                                case STEP_RIGHT:
                                    s_dancers[i].step = STEP_LEFT;
                                    break;
                                case STEP_FORWARD:
                                    s_dancers[i].step = STEP_BACK;
                                    break;
                                case STEP_BACK:
                                    s_dancers[i].step = STEP_FORWARD;
                                    break;
                            }
                        }
                    }
                }
            }
            // Once per beat, on the frame it starts: the flourish is taken up on the bar's second beat, and on its
            // third the daughter shows it (a heart) and the player's key is cleared for the next step.
            if (beat % s_danceBeatsPerBar == 1) {
                if (s_bDanceFlourishPending) {
                    s_dancers[0].flags |= DF_FLOURISH;
                    s_dancers[1].flags |= DF_FLOURISH;
                }
                s_bDanceFlourishPending = 0;
            }
            if (beat % s_danceBeatsPerBar == 2) {
                if (s_dancers[1].flags & DF_FLOURISH) {
                    s_dancers[1].flags |= DF_FLOURISH_SHOWN;
                    if (s_dancers[1].step != STEP_NONE) {
                        hearts++;
                        streak++;
                        if (reaction == -1 && streak > streakGoal) {
                            reaction = DAUGHTER_ANIM_DELIGHTED;
                            reactionMs = 0;
                            switch (rand() % 3) {
                                case 0:
                                    QueuePlaySound2D(S2D_Dance_FemalePos1, -1, -1, -1, NULL, -1.0f, beauty);
                                    break;
                                case 1:
                                    QueuePlaySound2D(S2D_Dance_FemalePos1 + 1, -1, -1, -1, NULL, -1.0f, beauty);
                                    break;
                                case 2:
                                    QueuePlaySound2D(S2D_Dance_FemalePos1 + 2, -1, -1, -1, NULL, -1.0f, beauty);
                                    break;
                            }
                            streakGoal++;
                            streak = 0;
                        }
                    }
                } else {
                    s_dancers[1].flags &= ~DF_FLOURISH_SHOWN;
                    if (s_dancers[1].step != STEP_NONE) {
                        hearts = 0;
                    }
                }
                s_dancers[0].pressed = STEP_NONE;
            }
        }

        int stepMs;
        for (int i = 0; i < DANCER_COUNT; i++) {
            Dancer& dancer = s_dancers[i];
            if (dancer.role == DR_None) {
                continue;
            }
            stepMs = player->GetAnimationKeyTimeMs(dancer.step, NULL);
            unsigned int judging = danceState & DANCE_MUSIC_PLAYING;
            if (judging && musicMs >= beatMs) {
                int beatPartMs = stepMs / s_danceBeatsPerBar;
                dancer.timeMs = (musicMs - beatMs) * stepMs / s_danceBeatsPerBar / (nextBeatMs - beatMs) +
                                beat % s_danceBeatsPerBar * beatPartMs;
                if (dancer.timeMs >= stepMs) {
                    dancer.timeMs = stepMs - 1;
                }
                if (dancer.timeMs < 0) {
                    dancer.timeMs = 0;
                }
                if (newBar && dancer.timeMs > beatPartMs) {
                    dancer.timeMs = beatPartMs;
                }
                if (i == 0) {
                    nearBeat = 0;
                    if (s_dancers[0].timeMs < 150 || s_dancers[0].timeMs > stepMs - 150) {
                        nearBeat = 1;
                    }
                }
            } else {
                dancer.timeMs = 0;
            }
            if (i == 0) {
                // The player's step is judged a beat into it.
#ifdef PIRATES_MODERN
                // Leniency (dance/Dance.h): a quarter of a beat later a level. Still ahead of the bar's third beat,
                // where the key is cleared for the next step.
                int judgeMs = stepMs / s_danceBeatsPerBar;
                if (leniency != DANCE_LENIENCY_OFF) {
                    judgeMs = judgeMs * (4 + leniency) / 4;
                }
                if (!(dancer.flags & DF_JUDGED) && dancer.timeMs >= judgeMs) {
#else
                if (!(dancer.flags & DF_JUDGED) && dancer.timeMs >= stepMs / s_danceBeatsPerBar) {
#endif
#ifdef PIRATES_MODERN
                    // Cheat (cheats/CheatCommands.h): the step is made for the player.
                    if (g_bCheatDanceAuto) {
                        dancer.pressed = dancer.step;
                    }
                    if (danceState & DANCE_STEPS_STARTED) {
                        bar++;
                        OutputDanceRemarksF(
                            RL_Info, "judge: bar %d at %d of %d ms (judged from %d), step %d, key %d: %s, score %d",
                            bar, (int)dancer.timeMs, stepMs, judgeMs, dancer.step, dancer.pressed,
                            dancer.step == STEP_NONE          ? "rest"
                            : dancer.pressed != dancer.step   ? "MISSED"
                            : (dancer.flags & DF_FLOURISH)    ? "FLOURISH"
                                                              : "STEP",
                            score);
                    }
#endif
                    if (dancer.pressed == dancer.step || dancer.step == STEP_NONE) {
                        score += (pattern + hearts + 3) / ((dancer.flags & DF_FLOURISH) ? 1 : 2);
                        if (score > bestScore) {
                            bestScore = score;
                        }
                    } else if (patternStep < g_player.specialItems[IT_DancingShoes] * 2 ||
                               (reaction == DAUGHTER_ANIM_DELIGHTED && g_difficulty != 0)) {
                        dancer.pressed = dancer.step;
                    } else {
                        PlayDaughterMissSound(score, beauty);
#ifdef PIRATES_MODERN
                        // The pad: a stumble.
                        PulseGamepadRumble(0.5f, 200);
#endif
                        dancer.flags |= DF_MISSED | DF_MISSED_PATTERN;
                        int share = 4 - g_difficulty;
                        if (share < 2) {
                            share = 2;
                        } else if (share > 4) {
                            share = 4;
                        }
                        reaction = DAUGHTER_ANIM_DISPLEASED;
                        reactionMs = 0;
                        score -= score / share;
                    }
                    dancer.flags |= DF_JUDGED;
                }
                // The daughter cues the next step on the beat before the bar.
                if (dancer.timeMs >= stepMs * cueBeat / s_danceBeatsPerBar + 100) {
                    if (cueBeat == 1) {
                        dancer.nextStep = s_dancePatterns[pattern][patternStep];
                        cueX = s_dancers[0].x;
                        cueY = s_dancers[0].y;
                        presses = 0;
                        int direction;
                        switch (dancer.step) {
                            case STEP_LEFT:
                                direction = dancer.facing - 2;
                                cueX += g_dirToXOffset[direction & 7] * SIDE_STEP_LENGTH;
                                cueY += g_dirToYOffset[direction & 7] * SIDE_STEP_LENGTH;
                                break;
                            case STEP_RIGHT:
                                direction = dancer.facing + 2;
                                cueX += g_dirToXOffset[direction & 7] * SIDE_STEP_LENGTH;
                                cueY += g_dirToYOffset[direction & 7] * SIDE_STEP_LENGTH;
                                break;
                            case STEP_TURN_LEFT:
                                direction = dancer.facing - 1;
                                cueX += g_dirToXOffset[direction & 7] * TURN_STEP_LENGTH;
                                cueY += g_dirToYOffset[direction & 7] * TURN_STEP_LENGTH;
                                break;
                            case STEP_TURN_RIGHT:
                                direction = dancer.facing + 1;
                                cueX += g_dirToXOffset[direction & 7] * TURN_STEP_LENGTH;
                                cueY += g_dirToYOffset[direction & 7] * TURN_STEP_LENGTH;
                                break;
                            case STEP_FORWARD:
                                direction = dancer.facing;
                                cueX += g_dirToXOffset[direction & 7] * stepLength;
                                cueY += g_dirToYOffset[direction & 7] * stepLength;
                                break;
                            case STEP_BACK:
                                direction = dancer.facing - 4;
                                cueX += g_dirToXOffset[direction & 7] * stepLength;
                                cueY += g_dirToYOffset[direction & 7] * stepLength;
                                break;
                        }
                        s_dancers[1].nextStep = dancer.nextStep;
                        switch (dancer.nextStep) {
                            case STEP_LEFT:
                                s_dancers[1].nextStep = STEP_RIGHT;
                                break;
                            case STEP_RIGHT:
                                s_dancers[1].nextStep = STEP_LEFT;
                                break;
                            case STEP_FORWARD:
                                s_dancers[1].nextStep = STEP_BACK;
                                break;
                            case STEP_BACK:
                                s_dancers[1].nextStep = STEP_FORWARD;
                                break;
                        }
                    }
                    cueBeat++;
                }
            }
            if ((i / 2 & 1) != 0) {
                continue;
            }
            SceneModel* placed;
            if (i & 1) {
                placed = DrawModelAt(i < 2 ? daughter : ladies[i / 4 - 1], dancer.x, dancer.y, 0, dancer.facing << 29,
                                      0, 0, -1, 0, 1000);
            } else {
                placed = DrawModelAt(i < 2 ? player : gentlemen[i / 4 - 1], dancer.x, dancer.y, 0,
                                      (dancer.facing - 4) << 29, 0, 0, -1, 0, 1000);
            }
            if (dancer.step == STEP_NONE) {
                placed->SetAnimationTime(STEP_NONE, dancer.timeMs);
            } else if (dancer.flags & DF_FLOURISH) {
                placed->SetAnimationTime(dancer.step + STEP_ANIM_FLOURISH, dancer.timeMs);
            } else {
                placed->SetAnimationTime(dancer.step + ((dancer.flags & DF_MISSED) ? STEP_ANIM_MISSED : 0),
                                         dancer.timeMs);
            }
            if (i != 1) {
                continue;
            }
            // The daughter: her cue of the next step over the two beats before it.
            if (s_dancers[1].nextStep != STEP_NONE && danceState != 0) {
#ifdef PIRATES_MODERN
                double phaseMs = fmod(stepMs / s_danceBeatsPerBar + s_dancers[1].timeMs, stepMs);
#else
                int phaseMs = (stepMs / s_danceBeatsPerBar + s_dancers[1].timeMs) % stepMs;
#endif
                int cueMs = stepMs * 2 / s_danceBeatsPerBar;
                if (phaseMs < cueMs) {
#ifdef PIRATES_MODERN
                    int weight =
                        SafeGetAxisAlignedDistance((int)(unsigned int)(long long)(0x80000000 / cueMs * phaseMs), 100);
#else
                    int weight = SafeGetAxisAlignedDistance(0x80000000 / cueMs * phaseMs, 100);
#endif
                    if (beauty == DB_Plain) {
                        int cueLength = placed->GetAnimationKeyTimeMs(s_dancers[1].nextStep + STEP_ANIM_PLAIN_CUE,
                                                                       NULL) - 1;
                        if (weight < 50) {
                            placed->BlendAnimation(s_dancers[1].nextStep + STEP_ANIM_PLAIN_CUE, cueLength, weight * 2);
                        } else {
                            placed->SetAnimationTime(s_dancers[1].nextStep + STEP_ANIM_PLAIN_CUE, cueLength);
                            placed->BlendAnimation(s_dancers[1].nextStep + STEP_ANIM_CUE, 0, weight * 2 - 100);
                        }
                    } else {
                        int next = s_dancers[1].nextStep;
                        if (next != STEP_FORWARD && next != STEP_BACK && next != STEP_TURN_RIGHT &&
                            next != STEP_TURN_LEFT && s_danceBeatsPerBar != 4) {
                            int softness = g_difficulty + 1;
                            if (softness < 2) {
                                softness = 2;
                            } else if (softness > 4) {
                                softness = 4;
                            }
                            placed
                                ->SetAnimationTime(s_dancers[1].step +
                                                       ((s_dancers[1].flags & DF_FLOURISH) ? STEP_ANIM_FLOURISH : 0),
                                                   s_dancers[1].timeMs)
                                ->BlendAnimation(next + STEP_ANIM_CUE, 0, weight * 2 / softness);
                        } else {
                            placed
                                ->SetAnimationTime(s_dancers[1].step +
                                                       ((s_dancers[1].flags & DF_FLOURISH) ? STEP_ANIM_FLOURISH : 0),
                                                   s_dancers[1].timeMs)
                                ->BlendAnimation(next + STEP_ANIM_CUE, 0, weight);
                        }
                    }
                }
            }
            if (judging && reaction == -1) {
                // On the easier levels she leans into each beat.
                if (!(danceState & DANCE_PAST_LAST_CUE) && beat != 0 && s_dancers[1].nextStep != STEP_NONE) {
#ifdef PIRATES_MODERN
                    double offBeatMs = s_dancers[1].timeMs;
                    if (offBeatMs >= stepMs / 2) {
                        offBeatMs -= stepMs;
                    }
                    offBeatMs = fabs(offBeatMs);
#else
                    int offBeatMs = s_dancers[1].timeMs;
                    if (offBeatMs >= stepMs / 2) {
                        offBeatMs -= stepMs;
                    }
                    offBeatMs = abs(offBeatMs);
#endif
                    if (offBeatMs < 300) {
                        int hint = 3 - g_difficulty;
                        if (hint < 0) {
                            hint = 0;
                        } else if (hint > 3) {
                            hint = 3;
                        }
#ifdef PIRATES_MODERN
                        placed->BlendAnimation(DAUGHTER_ANIM_BEAT_HINT, 0, (int)((300 - offBeatMs) * hint * 33 / 300));
#else
                        placed->BlendAnimation(DAUGHTER_ANIM_BEAT_HINT, 0, (300 - offBeatMs) * hint * 33 / 300);
#endif
                    }
                }
            } else if (reaction != -1) {
                // Her reaction, blended in and out over its length.
                int span = 1 - (int)(placed->GetAnimationDuration(reaction) * -1000.0f);
                int half = span / 2;
#ifdef PIRATES_MODERN
                int weight = (int)((half - fabs(reactionMs - half)) * 400 / span);
#else
                int weight = (half - abs(reactionMs - half)) * 400 / span;
#endif
                if (weight < 0) {
                    weight = 0;
                } else if (weight > 100) {
                    weight = 100;
                }
                placed->BlendAnimation(reaction, reactionMs, weight);
                if (!(g_gameFlags & GF_Paused)) {
#ifdef PIRATES_MODERN
                    reactionMs += frameMs * REACTION_MS_PER_FRAME_MS;
#else
                    reactionMs += 25;
#endif
                }
                if (reactionMs >= placed->GetAnimationKeyTimeMs(reaction, NULL)) {
                    reaction = -1;
                }
            }
        }

        // The governor and the butler watch, and disapprove of a missed step (the animation forward and back).
        if (reaction == DAUGHTER_ANIM_DISPLEASED && spectatorMs == 0) {
            spectatorMs = 1;
        }
        if (spectatorMs != 0) {
            int length = governor->GetAnimationKeyTimeMs(SPECTATOR_ANIM_DISAPPROVE, NULL);
            DrawModelAt(governor, SPECTATOR_X, SPECTATOR_Y, 0, -ANGLE_EIGHTH_TURN, 0, 0, SPECTATOR_ANIM_DISAPPROVE,
                         spectatorMs < length ? spectatorMs : length * 2 - spectatorMs, 1000);
            DrawModelAt(butler, SPECTATOR_X, SPECTATOR_Y, 0, -ANGLE_EIGHTH_TURN, 0, 0, SPECTATOR_ANIM_DISAPPROVE,
                         spectatorMs, 1000);
#ifdef PIRATES_MODERN
            // Each frame's exact time (the int dropped up to 4 % of the time at 240 frames a second).
            spectatorMs += frameMs;
#else
            spectatorMs += (int)(g_elapsedScaledInputLogTimeSecs * 1000.0f);
#endif
            if (spectatorMs >= length * 2) {
                spectatorMs = 0;
            }
        } else {
            DrawModelAt(governor, SPECTATOR_X, SPECTATOR_Y, 0, -ANGLE_EIGHTH_TURN, 0, 0, SPECTATOR_ANIM_IDLE,
                         g_currentScaledInputLogTimeMs, 1000);
            DrawModelAt(butler, SPECTATOR_X, SPECTATOR_Y, 0, -ANGLE_EIGHTH_TURN, 0, 0, SPECTATOR_ANIM_IDLE,
                         g_currentScaledInputLogTimeMs, 1000);
        }

        // The camera follows the couple and the cued step, and turns with the player.
        if (!(g_gameFlags & GF_Paused)) {
            int maxRate = 60000 / zoom;
            int acceleration = 8000 / zoom;
#ifdef PIRATES_MODERN
            cameraXRateExact = StepTurnRateFrame(cameraXExact,
                                                 (s_dancers[0].endX + cueX * 2 + s_dancers[1].endX) / 4,
                                                 cameraXRateExact, acceleration, maxRate, 0, frameTicks);
            cameraXExact += cameraXRateExact * frameTicks;
            cameraX = (int)cameraXExact;
            cameraYRateExact = StepTurnRateFrame(cameraYExact,
                                                 (s_dancers[0].endY + cueY * 2 + s_dancers[1].endY) / 4,
                                                 cameraYRateExact, acceleration, maxRate, 0, frameTicks);
            cameraYExact += cameraYRateExact * frameTicks;
            cameraY = (int)cameraYExact;
            int targetHeading = s_dancers[0].endFacing << 29;
            // The turn left as the original's int difference wraps it (the shorter way round), then whole heading
            // units with the fraction carried.
            int headingLeft = (int)((unsigned int)targetHeading - (unsigned int)cameraHeading);
            cameraHeadingRateExact = StepTurnRateFrame(0.0, headingLeft, cameraHeadingRateExact,
                                                       CAMERA_TURN_ACCELERATION, CAMERA_TURN_MAX_RATE, 0,
                                                       frameTicks);
            double headingMove = cameraHeadingRateExact * frameTicks + cameraHeadingCarry;
            int wholeMove = (int)headingMove;
            cameraHeadingCarry = headingMove - wholeMove;
            cameraHeading = (int)((unsigned int)cameraHeading + (unsigned int)wholeMove);
            if (!(danceState & DANCE_MUSIC_STARTED)) {
                cameraHeading = targetHeading;
                cameraHeadingCarry = 0.0;
            }
#else
            cameraXRate = StepTurnRate(cameraX, (s_dancers[0].endX + cueX * 2 + s_dancers[1].endX) / 4, cameraXRate,
                                       acceleration, maxRate, 0);
            cameraX += cameraXRate;
            cameraYRate = StepTurnRate(cameraY, (s_dancers[0].endY + cueY * 2 + s_dancers[1].endY) / 4, cameraYRate,
                                       acceleration, maxRate, 0);
            cameraY += cameraYRate;
            int targetHeading = s_dancers[0].endFacing << 29;
            cameraHeadingRate = StepTurnRate(cameraHeading, targetHeading, cameraHeadingRate,
                                             CAMERA_TURN_ACCELERATION, CAMERA_TURN_MAX_RATE, 0);
            cameraHeading += cameraHeadingRate;
            if (!(danceState & DANCE_MUSIC_STARTED)) {
                cameraHeading = targetHeading;
            }
#endif
        }
        OrbitCamera(cameraX, cameraY, CAMERA_HEIGHT, cameraHeading + (zoom - 7000) * CAMERA_SWING_PER_ZOOM,
                    CAMERA_PITCH + (DANCE_ZOOM_START - zoom) * CAMERA_PITCH_PER_ZOOM, zoom / 2, 0, CAMERA_FOV);
        DrawModelAt(ballroomLights, s_dancers[0].endX, s_dancers[0].endY, 0, cameraHeading, 0, 0, -1, 0, 1200);
        if (!(g_gameFlags & GF_Paused)) {
            int closeness = (g_difficulty + 2) * score;
            int farthest = (1200 - closeness) * 5;
            if (farthest < 2150) {
                farthest = 2150;
            } else if (farthest > 4000) {
                farthest = 4000;
            }
            int nearest = (1198 - closeness) * 5;
            if (nearest < 2150) {
                nearest = 2150;
            } else if (nearest > 4000) {
                nearest = 4000;
            }
#ifdef PIRATES_MODERN
            // 5 in a nominal tick, 10 out (500 and 1000 a second).
            if (zoomExact > farthest) {
                zoomExact -= 5.0 * frameTicks;
            }
            if (zoomExact < nearest) {
                zoomExact += 10.0 * frameTicks;
            }
            zoom = (int)zoomExact;
#else
            if (zoom > farthest) {
                zoom -= 5;
            }
            if (zoom < nearest) {
                zoom += 10;
            }
#endif
        }

        // The keypad, with the cued step highlighted on the easy levels, on a first dance and while struggling.
        if (score < 5 && g_difficulty < 2) {
            s_bDanceHints = 1;
            if (g_difficulty == 0) {
                g_gameFlags |= GF_Practice;
            }
        }
        if (score > 500 / (g_difficulty + 1)) {
            s_bDanceHints = 0;
        }
        unsigned int highlight = 0;
        unsigned int showHints = 0;
        if (g_difficulty <= (int)(g_playerSkill == PS_Romance) || s_bDanceHints ||
            !(g_player.gameFlags & PGF_PlayerHasDancedBefore)) {
            char keypadSteps[9] = {-1, STEP_FORWARD, -1, STEP_LEFT, -1, STEP_RIGHT, STEP_TURN_RIGHT, STEP_BACK,
                                   STEP_TURN_LEFT};
#ifdef PIRATES_MODERN
            // The blink turned over every frame: now every frame at most and once a nominal tick at most, so up to the
            // loop's old cap it flickers as before and faster frames do not flicker it faster.
            blinkTicks += frameTicks;
            int blinkTurns = 0;
            if (blinkTicks >= 1.0) {
                blinkTurns = 1;
                blinkTicks -= 1.0;
                if (blinkTicks >= 1.0) {
                    blinkTicks = 0.0;
                }
            }
#endif
            for (int key = 0; key < 9; key++) {
                if (s_dancers[0].nextStep != STEP_NONE && s_dancers[0].nextStep == keypadSteps[key]) {
                    highlight |= 1 << (key + 16);
                }
                if (cueBeat != 2 && s_dancers[0].nextStep == keypadSteps[key]) {
#ifdef PIRATES_MODERN
                    if (blinkTurns & 1) {
                        danceState ^= DANCE_KEYPAD_BLINK;
                    }
#else
                    danceState ^= DANCE_KEYPAD_BLINK;
#endif
                    if (nearBeat && (danceState & DANCE_KEYPAD_BLINK)) {
                        highlight &= ~(1 << (key + 16));
                    }
                }
            }
            showHints = 1;
        }
        g_clickRegionCount = 0;
        DrawKeypad(highlight, showHints, 4);
        int clampedScore = score;
        if (clampedScore < 10) {
            clampedScore = 10;
        } else if (clampedScore > 1000) {
            clampedScore = 1000;
        }
        heartPulseCounter++;
        if (heartPulseCounter > 4000 / clampedScore) {
            heartPulseCounter = 0;
        }
        if (musicMs > beatMs) {
            int angle = 0;
            for (int i = 0; i < hearts; i++) {
                DrawHudModel(heartNormal, SafeGetAxisAlignedDistance(angle, 40) + i / 8 * 8 + g_hudWidth / 2,
                          HEART_Y - SafeGetAxisAlignedDistance(angle + ANGLE_QUARTER_TURN, 32), 10.0f,
                          DEGREES_PER_HEADING_UNIT);
                angle += ANGLE_EIGHTH_TURN;
            }
            // The big heart beats with the music, harder as the score rises.
            int pulse = score / 3;
            if (pulse < 0) {
                pulse = 0;
            } else if (pulse > 80) {
                pulse = 80;
            }
            int beatSpan = nextBeatMs - beatMs;
            if (beatSpan < 10) {
                beatSpan = 10;
            } else if (beatSpan > 10000) {
                beatSpan = 10000;
            }
#ifdef PIRATES_MODERN
            int size = SafeGetAxisAlignedDistance(
                           (int)(unsigned int)(long long)(0x80000000 / beatSpan * (musicMs - beatMs)), pulse) +
                       score / 10 + 40;
#else
            int size = SafeGetAxisAlignedDistance(0x80000000 / beatSpan * (musicMs - beatMs), pulse) + score / 10 + 40;
#endif
            if (size < 10) {
                size = 10;
            }
            int scale = size / 2;
            DrawHudModel(heartNormal, g_hudWidth / 2, HEART_Y, (float)scale, DEGREES_PER_HEADING_UNIT);
        }
        lagMs = -frameTimeMs - (int)(g_currentScaledInputLogTimeSecs * -1000.0f);

        int key;
        do {
            key = GetInput("Dance");
            if (key >= INPUT_KEY_REGION + 0xc8 && key <= INPUT_KEY_REGION + 0xd4) {
                // The on-screen keypad's keys are the number pad's.
                switch (key) {
                    case INPUT_KEY_REGION + 0xc8:
                        key = INPUT_KEY_VIRTUAL + VK_HOME;
                        break;
                    case INPUT_KEY_REGION + 0xc9:
                        key = INPUT_KEY_VIRTUAL + VK_UP;
                        break;
                    case INPUT_KEY_REGION + 0xca:
                        key = INPUT_KEY_VIRTUAL + VK_PRIOR;
                        break;
                    case INPUT_KEY_REGION + 0xcb:
                        key = INPUT_KEY_VIRTUAL + VK_LEFT;
                        break;
                    case INPUT_KEY_REGION + 0xcc:
                        key = INPUT_KEY_VIRTUAL + VK_CLEAR;
                        break;
                    case INPUT_KEY_REGION + 0xcd:
                        key = INPUT_KEY_VIRTUAL + VK_RIGHT;
                        break;
                    case INPUT_KEY_REGION + 0xce:
                        key = INPUT_KEY_VIRTUAL + VK_END;
                        break;
                    case INPUT_KEY_REGION + 0xcf:
                        key = INPUT_KEY_VIRTUAL + VK_DOWN;
                        break;
                    case INPUT_KEY_REGION + 0xd0:
                        key = INPUT_KEY_VIRTUAL + VK_NEXT;
                        break;
                }
                g_clickButton = 0;
            }
            switch (key) {
                case 0:
                    break;
                case VK_ESCAPE:
                    g_gameFlags ^= GF_Paused;
                    g_audioManager.Pause(true, false);
                    fireplaceFlames->ClearLitNode(g_spSceneRoot);
                    fireplaceLight->ClearLitNode(g_spSceneRoot);
                    ballroomLights->ClearLitNode(g_spSceneRoot);
                    ballroom->ClearLitNode(g_spSceneRoot);
                    ballroom->ClearLitNode(g_spInterfaceRoot);
                    PushWorldLightsOn();
                    g_bUpdateEffects = 1;
                    g_pPauseMenu->Run(PMP_Options, false, false, true);
                    PopWorldLights();
                    fireplaceFlames->SetLitNode(g_spSceneRoot);
                    fireplaceLight->SetLitNode(g_spSceneRoot);
                    ballroomLights->SetLitNode(g_spSceneRoot);
                    ballroom->SetLitNode(g_spSceneRoot);
                    ballroom->SetLitNode(g_spInterfaceRoot);
                    g_audioManager.Resume(true);
                    g_gameFlags ^= GF_Paused;
                    break;
                case 'P':
                case INPUT_KEY_VIRTUAL + VK_PAUSE:
                    g_gameFlags ^= GF_Paused;
                    if (g_gameFlags & GF_Paused) {
                        g_audioManager.Pause(true, false);
                    } else {
                        g_audioManager.Resume(true);
                    }
                    break;
                case 'h':
                    g_bKeypadExpanded = !g_bKeypadExpanded;
                    break;
                case INPUT_KEY_REGION + 0xd2:
                    g_bKeypadExpanded = 0;
                    break;
                case INPUT_KEY_REGION + 0xd3:
                    g_bKeypadExpanded = 1;
                    break;
                case INPUT_KEY_VIRTUAL + VK_HOME:
                case INPUT_KEY_VIRTUAL + VK_NEXT:
                    s_dancers[0].pressed = STEP_TURN_LEFT;
                    break;
                case INPUT_KEY_VIRTUAL + VK_PRIOR:
                case INPUT_KEY_VIRTUAL + VK_END:
                    s_dancers[0].pressed = STEP_TURN_RIGHT;
                    break;
                case INPUT_KEY_VIRTUAL + VK_LEFT:
                    s_dancers[0].pressed = STEP_LEFT;
                    break;
                case INPUT_KEY_VIRTUAL + VK_UP:
                    s_dancers[0].pressed = STEP_FORWARD;
                    break;
                case INPUT_KEY_VIRTUAL + VK_RIGHT:
                    s_dancers[0].pressed = STEP_RIGHT;
                    break;
                case INPUT_KEY_VIRTUAL + VK_DOWN:
                    s_dancers[0].pressed = STEP_BACK;
                    break;
                default:
                    key = -1;
                    break;
            }
            if (g_gameFlags & GF_Paused) {
                s_dancers[0].pressed = STEP_NONE;
                break;
            }
            if (key > 0) {
                // The right key early or late in the step is a flourish.
#ifdef PIRATES_MODERN
                // Gameplay fix (FIX_DanceLateFlourish): just before the downbeat the original still wants the step
                // that is ending, so the coming step pressed a little early never flourished (only a repeated one
                // did); the fix wants the coming step there, the one the daughter has cued.
                // Gameplay fix (FIX_DanceSymmetricFlourish): the window before the downbeat is as wide as the one after
                // it; the original's was 100 animation ms narrower (11 to 15 ms of music at Swashbuckler, less than one
                // of the original music clock's steps).
                int earlyWindow = (10 - g_difficulty) * 20;
                int lateWindow = (IsFixEnabled(FIX_DanceSymmetricFlourish) ? 10 - g_difficulty : 5 - g_difficulty) * 20;
                // Leniency (dance/Dance.h): both windows half as wide again a level, a beat at most: the window after
                // the downbeat ends before the step is judged, the one before it starts after the key was cleared.
                if (leniency != DANCE_LENIENCY_OFF) {
                    int beatPartMs = stepMs / s_danceBeatsPerBar;
                    earlyWindow = earlyWindow * (2 + leniency) / 2;
                    if (earlyWindow > beatPartMs) {
                        earlyWindow = beatPartMs;
                    }
                    lateWindow = lateWindow * (2 + leniency) / 2;
                    if (lateWindow > beatPartMs) {
                        lateWindow = beatPartMs;
                    }
                }
                bool late = s_dancers[0].timeMs > stepMs - lateWindow;
                int flourishStep =
                    late && IsFixEnabled(FIX_DanceLateFlourish) ? s_dancers[0].nextStep : s_dancers[0].step;
                // Cheat (cheats/CheatCommands.h): every right key is on the beat.
                if ((g_bCheatDancePerfect || s_dancers[0].timeMs < earlyWindow || late) &&
                    presses < 2 && s_dancers[0].pressed == flourishStep) {
                    s_bDanceFlourishPending = 1;
                }
                OutputDanceRemarksF(
                    RL_Info, "key: step %d at %d of %d ms (music %d ms, beat %d), wanted %d, flourish windows < %d and "
                             "> %d: %s",
                    s_dancers[0].pressed, (int)s_dancers[0].timeMs, stepMs, (int)musicMs, beat, flourishStep,
                    earlyWindow, stepMs - lateWindow, s_bDanceFlourishPending ? "flourish" : "no flourish");
#else
                if ((s_dancers[0].timeMs < (10 - g_difficulty) * 20 ||
                     s_dancers[0].timeMs > stepMs - (5 - g_difficulty) * 20) &&
                    presses < 2 && s_dancers[0].pressed == s_dancers[0].step) {
                    s_bDanceFlourishPending = 1;
                }
#endif
                presses++;
            }
        } while (key != 0);
        if (g_gameFlags & GF_DebugMode) {
#ifdef PIRATES_MODERN
            g_textFormatter.SetText("@NUM @NUM", beat, (int)s_dancers[0].timeMs);  // @NUM reads an int
#else
            g_textFormatter.SetText("@NUM @NUM", beat, s_dancers[0].timeMs);
#endif
            DrawHudText(NULL, g_strBuffer, 4, 4, g_hudTextSize, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
        }
        // A frame each 10 ms at most; the modern build paces frames with vertical sync and the frame-rate limit
        // (render/FramePacing.h).
#ifndef PIRATES_MODERN
        while ((int)GetElapsedTimeMs() - frameStartMs < 10) {
        }
#endif
        if (g_gameFlags & GF_Paused) {
            DrawPausedText(0xff000000);
        }
        RenderFrame(false, 0.0f, NULL);
        if (!(danceState & DANCE_FIRST_FRAME)) {
            danceState |= DANCE_FIRST_FRAME;
        } else if (!(danceState & DANCE_MUSIC_PLAYING)) {
            // After the first frame the music starts; the beats count from when it is heard (3 s at most).
            Sleep(100);
            g_audioManager.QueueResumeSound(&g_danceMusicSound, true);
            while (g_audioManager.m_queue.Pending() != 0) {
                Sleep(1);
            }
            double timeout = timeGetTime() + 3000.0;
#ifdef PIRATES_BUGFIX
            // No music is coming without sound: the steady beats start at once.
            if (bSilentDance) {
                timeout = 0.0;
            }
#endif
            do {
                startMs = (int)(g_currentScaledInputLogTimeSecs * 1000.0f);
            } while (timeGetTime() <= timeout && g_audioSystem.m_startPosition <= g_musicStartMs);
            danceState |= DANCE_MUSIC_PLAYING;
        }
    } while (!g_bQuitting && !(danceState & DANCE_OVER));

    g_clickRegionCount = 0;
    RemoveTimedEffectsOfModel(&g_timedEffects, candleFlame, 0);
    RemoveTimedEffectsOfModel(&g_timedEffects, fireplaceFlames, 0);
    RemoveTimedEffectsOfModel(&g_timedEffects, fireplaceLight, 0);
    AttachEffectToDummies(ballroom, "candle", candleFlame, 100, -1);
    AttachEffectToDummies(ballroom, "fireplace", fireplaceFlames, 100, -1);
    AttachEffectToDummies(ballroom, "fireplace", fireplaceLight, 100, -1);
    lightPoint = NiPoint3(58.579f, -80.785f, 163.352f);
    player->m_shadowPoint = lightPoint;
    ladies[0]->m_shadowPoint = lightPoint;
    ladies[1]->m_shadowPoint = lightPoint;
    ladies[2]->m_shadowPoint = lightPoint;
    ladies[3]->m_shadowPoint = lightPoint;
    gentlemen[0]->m_shadowPoint = lightPoint;
    gentlemen[1]->m_shadowPoint = lightPoint;
    gentlemen[2]->m_shadowPoint = lightPoint;
    gentlemen[3]->m_shadowPoint = lightPoint;
    daughter->m_shadowPoint = lightPoint;
    if (s_bDanceHideCulled) {
        NiAVObject* hide = ballroom->GetRoot()->GetObjectByName("dance_hide_01");
        if (hide != NULL) {
            hide->SetAppCulled(false);
        }
    }
    s_bDanceHideCulled = false;
    if (!g_bQuitting) {
        int outro;
        if (score <= 50) {
            outro = DANCE_CAMERA_OUTRO_FAILED;
        } else if (score < 250) {
            outro = DANCE_CAMERA_OUTRO;
        } else {
            outro = DANCE_CAMERA_OUTRO_BEST;
        }
        PlayDanceCamera(outro, player, daughter, ballroom, &floorReflection);
    }
    PopWorldLights();
    SetBackgroundColor(savedBackground);
    RemoveEffectFromDummies(ballroom, "candle", candleFlame);
    RemoveEffectFromDummies(ballroom, "fireplace", fireplaceFlames);
    RemoveEffectFromDummies(ballroom, "fireplace", fireplaceLight);
    RemoveTimedEffectsOfModel(&g_timedEffects, candleFlame, 0);
    RemoveTimedEffectsOfModel(&g_timedEffects, fireplaceFlames, 0);
    RemoveTimedEffectsOfModel(&g_timedEffects, fireplaceLight, 0);
    fireplaceFlames->ClearLitNode(g_spSceneRoot);
    fireplaceLight->ClearLitNode(g_spSceneRoot);
    ballroomLights->ClearLitNode(g_spSceneRoot);
    ballroom->ClearLitNode(g_spSceneRoot);
    ballroom->ClearLitNode(g_spInterfaceRoot);
    delete heartNormal;
    delete heartBright;
    delete smallHeart;
    delete ballroom;
    delete ballroomLights;
    delete candleFlame;
    delete fireplaceFlames;
    delete fireplaceLight;
    delete player;
    delete daughter;
    delete gentlemen[0];
    delete gentlemen[1];
    delete gentlemen[2];
    delete gentlemen[3];
    delete ladies[0];
    delete ladies[1];
    delete ladies[2];
    delete ladies[3];
    delete danceSteps;
#ifdef PIRATES_BUGFIX
    // The governor and the butler are made for the dance like every other model, and leaked.
    delete governor;
    delete butler;
#endif
    g_player.gameFlags = (ePlayerGameFlags)(g_player.gameFlags | PGF_PlayerHasDancedBefore);
    StopDanceSounds();
    PopScreenState();
    // GF_Practice: the player struggled on the easiest level; such a dance never counts as failed.
    if (!(g_gameFlags & GF_Practice) && score < DANCE_PASS_SCORE) {
        g_gameFlags |= GF_FailedDance;
    }
    g_gameFlags &= ~GF_Practice;
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    SdlSetCursor(prevCursor);
#else
    SetCursor(prevCursor);
#endif
    return score;
}
