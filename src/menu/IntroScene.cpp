#include "menu/IntroScene.h"

#include <stdlib.h>
#include <string.h>

#include <NiCamera.h>

#include "audio/AudioControl.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "audio/TownSounds.h"
#include "battle/BattleSetup.h"
#include "core/Angles.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/PlayerAppearance.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "menu/MainMenu.h"
#include "menu/NewGame.h"
#include "menu/PauseMenu.h"
#include "platform/MovieAndGamepad.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/InterfaceTexture.h"
#include "render/ModelParts.h"
#include "render/SceneLighting.h"
#include "render/Sky.h"
#include "render/TimedEffects.h"
#include "render/Widescreen.h"
#include "ui/MessageBox.h"
#ifdef PIRATES_MODERN
#include "ui/PadGlyphs.h"
#include "ui/PadLegend.h"
#include "ui/PadSkip.h"
#include "ui/RegionFocus.h"
#include "platform/Gamepad.h"
#endif

static const int s_introScreenClear = SCREEN_DRAW_SKY | SCREEN_DRAW_WATER;
static const int s_introScreenSet = SCREEN_DRAW_TERRAIN | SCREEN_DRAW_WIDGETS;
static const unsigned int s_introWhite = 0xffffffff;
static const unsigned int s_introBlack = 0xff000000;
static const int s_introBarHeight = 40;
static const int s_introFlameFadeMs = 100;
static const int s_introCandleState = 1;
static const int s_introLanternState = 2;
// The background is drawn under everything else, from a 1024 x 768 picture.
static const int s_introBackgroundFlags = 0x200;
static const int s_introBackgroundWidth = DESIGN_WIDTH;
static const int s_introBackgroundHeight = DESIGN_HEIGHT;

// The captions: size in percent, the bottom line's position, the line lengths.
static const int s_introCaptionSize = 80;
static const int s_introCaptionBottom = 408;
static const int s_introCaptionLineLength = 64;
static const int s_introSignAboardLineLength = 30;
static const int s_introScreenMargin = 8;
// A caption under an animation comes after this long, except in the first shot.
static const int s_introCaptionDelayMs = 1200;

// The candle effects at the captains' tables: their states and the fade between them.
static const int s_introCandleFadeMs = 250;
static const int s_introCandleDimming = 4;
static const int s_introCandleDim = 1;
static const int s_introCandleBrightening = 2;
static const int s_introCandleBright = 3;
static const float s_introCaptainLightDim = 1.0f;
static const float s_introCaptainLightBright = 2.0f;

// The animations of the shots; a captain's shot is the one of the nation whose captain was picked.
static const int s_introAnimArrival = 0;
static const int s_introAnimBartender = 1000;
static const int s_introAnimSignOn = 1001;
static const int s_introAnimSignOnWait = 1002;
static const int s_introAnimTables = 2000;
static const int s_introAnimDutchCaptain = 3100;
static const int s_introAnimEnglishCaptain = 3200;
static const int s_introAnimFrenchCaptain = 3300;
static const int s_introAnimSpanishCaptain = 3400;
// The music of the shots.
// After the sign-up the bartender's words stay this long unless a key is pressed.
static const int s_introSignOnWaitSecs = 8;


// A starting city: a large, prosperous colonial city of the nation, tried this many times before the size and the
// wealth stop mattering.
static const int s_introCityMinPopulation = 5;
static const int s_introCityMinWealth = 50;
static const int s_introCityTries = 100;
#ifdef PIRATES_BUGFIX
static const int s_introCityHiddenTries = 10000;
#endif

static const int INTRO_TABLE_COUNT = 4;
#ifdef PIRATES_DC
// The appearance arrows' click regions (docs/features/player_model.md), drawn under the caption. The gamepad's
// d-pad stays with the tables (IntroTableRegion).
static const int INTRO_APPEARANCE_LEFT = INTRO_TABLE_COUNT;
static const int INTRO_APPEARANCE_RIGHT = INTRO_TABLE_COUNT + 1;

// The gamepad's d-pad goes to the tables only: the appearance arrows are not among them.
static bool IntroTableRegion(int id) {
    return id < INTRO_TABLE_COUNT;
}
#endif

// The scene PlayIntroTavernShot set up, which DrawIntroTavernScene draws.
static IntroTavernScene* s_pIntroScene;

void AttachCaptainCandleLights(IntroTavernScene* scene)
{
    for (int i = 0; i < 4; ++i) {
        String name;
        name.Format("omni_light_myster_candle%02d", i + 1);
        NiLight* light = static_cast<NiLight*>(scene->tavern->GetRoot()->GetObjectByName(name.m_chars));
        scene->captainLights[i] = light;
        if (light != NULL) {
            light->DetachAffectedNode(g_spActorRoot);
            light->AttachAffectedNode(scene->captains[i]->GetRoot());
        }
    }
    g_bUpdateEffects = 1;
}

void LoadIntroTavernScene(IntroTavernScene* scene)
{
    WaitCursor waitCursor;
    StartIntroTavernSounds();
    PushScreenState((g_screenId & ~s_introScreenClear) | s_introScreenSet);
    scene->camera = new SceneModel("intro_camera.kfm", 0, g_spActorRoot, 0, 0, 0, 0, s_introWhite, 0, 0, 0, 0);
    scene->bartender =
        new SceneModel("intro_bartender.kfm", 0, g_spActorRoot, 0, 0, 0, 0, s_introWhite, 0, 0, 0, 0);
    scene->tavern = new SceneModel("intro_tav.nif", 0, g_spSetRoot, 0, 0, 0, 0, s_introWhite, 0, 0, 0, 0);
    scene->captains[0] =
        new SceneModel("intro_merch_cpt_f.kfm", 0, g_spActorRoot, 0, 0, 0, 0, s_introWhite, 0, 0, 0, 0);
    scene->captains[1] =
        new SceneModel("intro_merch_cpt_s.kfm", 0, g_spActorRoot, 0, 0, 0, 0, s_introWhite, 0, 0, 0, 0);
    scene->captains[2] =
        new SceneModel("inter_merch_cpt_d.kfm", 0, g_spActorRoot, 0, 0, 0, 0, s_introWhite, 0, 0, 0, 0);
    scene->captains[3] =
        new SceneModel("intro_merch_cpt_e.kfm", 0, g_spActorRoot, 0, 0, 0, 0, s_introWhite, 0, 0, 0, 0);
    for (int i = 0; i < 4; ++i) {
        SimplifyForSlowMachine(scene->captains[i]->GetRoot());
    }
    scene->paper = new SceneModel("intro_paper.kfm", 0, g_spSetRoot, 0, 0, 0, 0, s_introWhite, 0, 0, 0, 0);
    scene->paper->SetUpdateCulled(true);
    scene->player = LoadCharacterModel(g_spActorRoot, "intro_player_character.kfm", 0, 0, 0, 0, s_introWhite, 0, 0, 0,
                                 0, 0);
    scene->candleFlame =
        new SceneModel("fx_candle_flame.kfm", 0, g_spActorRoot, 0, 0, 0, 0, s_introWhite, 0, 0, 0, 0);
    scene->candleFlame->m_duration = -1.0f;
    scene->lanternFlame =
        new SceneModel("fx_tav_e_lantern.kfm", 0, g_spActorRoot, 0, 0, 0, 0, s_introWhite, 0, 0, 0, 0);
    scene->lanternFlame->m_duration = -1.0f;
    if (scene->camera == NULL) {
        PopCamera();
    } else {
        PushModelCamera(scene->camera, "Camera all");
    }
    SetCameraNearFar(g_spCamera, 0.01f, 100000.0f);
    scene->tavern->SetLitNode(g_spActorRoot);
    scene->tavern->SetLitNode(g_spSetRoot);
#ifdef PIRATES_MODERN
    // Widescreen: the bars span the whole screen and reach its top and bottom edges (DrawIntroBars); vanilla's are
    // 640 + 2 HUD units wide.
    int screenX;
    int screenY;
    int screenWidth;
    int screenHeight;
    GetHudScreenRect(&screenX, &screenY, &screenWidth, &screenHeight);
    scene->bar = new SceneModel(NULL, 0, g_spInterfaceRoot, 0, 0, screenWidth + 2, s_introBarHeight - screenY,
                                s_introBlack, 0, 0, 0, 0);
#else
    scene->bar = new SceneModel(NULL, 0, g_spInterfaceRoot, 0, 0, g_hudWidth + 2, s_introBarHeight, s_introBlack,
                                0, 0, 0, 0);
#endif
    AttachEffectToDummies(scene->tavern, "fx_candle", scene->candleFlame, s_introFlameFadeMs, -1);
    SetDummyEffectsState(scene->tavern, "fx_candle", scene->candleFlame, s_introCandleState);
    AttachEffectToDummies(scene->tavern, "fx_lantern", scene->lanternFlame, s_introFlameFadeMs, -1);
    SetDummyEffectsState(scene->tavern, "fx_lantern", scene->lanternFlame, s_introLanternState);
    scene->tavern->GetRoot()->Update(0.0f, true);
    NiPoint3 shadowPoint;
    shadowPoint = GetNodePosition(scene->tavern, "shadow_01");
    scene->bartender->m_shadowPoint = shadowPoint;
    scene->tavern->m_shadowPoint = shadowPoint;
    scene->captains[0]->m_shadowPoint = shadowPoint;
    scene->captains[1]->m_shadowPoint = shadowPoint;
    scene->captains[2]->m_shadowPoint = shadowPoint;
    scene->captains[3]->m_shadowPoint = shadowPoint;
    scene->paper->m_shadowPoint = shadowPoint;
    scene->player->m_shadowPoint = shadowPoint;
    AttachCaptainCandleLights(scene);
    PushWorldLightsOff();
    g_bUpdateEffects = 1;
}

void UnloadIntroTavernScene(IntroTavernScene* scene)
{
    PopWorldLights();
    g_bUpdateEffects = 1;
    RemoveEffectFromDummies(scene->tavern, "fx_candle", scene->candleFlame);
    scene->tavern->ClearLitNode(g_spActorRoot);
    PopCamera();
    scene->camera = NULL;
    scene->bartender = NULL;
    scene->tavern = NULL;
    for (int i = 0; i < 4; ++i) {
        scene->captains[i] = NULL;
    }
    scene->paper = NULL;
    scene->player = NULL;
    scene->background = NULL;
    scene->bar = NULL;
    scene->candleFlame = NULL;
    scene->lanternFlame = NULL;
    StopIntroTavernSounds();
    PopScreenState();
}

void DrawIntroTavernScene()
{
    DrawHudQuad(s_pIntroScene->background, 0, 0, s_introBackgroundWidth, s_introBackgroundHeight, 0, 0, g_hudWidth,
             g_hudHeight, s_introWhite, s_introBackgroundFlags);
#ifdef PIRATES_MODERN
    // Widescreen: the 4:3 background centred with black bars; vanilla's fills a 4:3 screen.
    PillarboxFrame();
#endif
    g_screenId |= SCREEN_DRAW_BACKDROP;
    s_pIntroScene->tavern->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, s_pIntroScene->animation,
                                s_pIntroScene->animationMs);
    s_pIntroScene->bartender->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, s_pIntroScene->animation,
                                   s_pIntroScene->animationMs);
    s_pIntroScene->player->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, s_pIntroScene->animation,
                                s_pIntroScene->animationMs);
    s_pIntroScene->paper->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, s_pIntroScene->animation,
                               s_pIntroScene->animationMs);
    for (int i = 0; i < 4; ++i) {
        s_pIntroScene->captains[i]->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, s_pIntroScene->animation,
                                         s_pIntroScene->animationMs);
    }
    SceneModel* camera = s_pIntroScene->camera;
    camera->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, -1, 0);
    camera->SetAnimationTime(s_pIntroScene->animation, s_pIntroScene->animationMs);
    camera->Animate();
    camera->m_bDrawn = false;
    s_pIntroScene->animationMs += g_elapsedScaledInputLogTimeMs;
}

// The text in g_strBuffer, centred above the bottom of the screen.
static __forceinline void DrawIntroCaption()
{
    g_hudTextSize = s_introCaptionSize;
    DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, s_introCaptionBottom - (int)GetHudTextHeight(NULL, NULL),
                s_introCaptionSize, s_introWhite, HUD_ALIGN_CENTRED, -1, 0);
}

// The black bars at the top and the bottom of the screen.
static __forceinline void DrawIntroBars(IntroTavernScene* scene)
{
#ifdef PIRATES_MODERN
    // Widescreen: from the screen's left and top edges (the bars' size is the screen's, LoadIntroTavernScene); vanilla's
    // start at HUD (-1, -1).
    int screenX;
    int screenY;
    int screenWidth;
    int screenHeight;
    GetHudScreenRect(&screenX, &screenY, &screenWidth, &screenHeight);
    DrawSceneModelScaled(scene->bar, screenX - 1, screenY - 1, 100.0f);
    DrawSceneModelScaled(scene->bar, screenX - 1, g_hudHeight - (s_introBarHeight - 2), 100.0f);
#else
    DrawSceneModelScaled(scene->bar, -1, -1, 100.0f);
    DrawSceneModelScaled(scene->bar, -1, g_hudHeight - (s_introBarHeight - 2), 100.0f);
#endif
}

bool PlayIntroTavernShot(IntroTavernScene* scene, const char* background, int animation, int durationMs)
{
    int width = 0;
    int height = 0;
    scene->background = LoadInterfaceTexture(background, 0, 0, &width, &height);
    if (g_bQuitting) {
        return true;
    }
    scene->animationMs = 0;
    s_pIntroScene = scene;
    scene->animation = animation;
    int length = scene->player->GetAnimationDurationMs(animation);
    int startMs = (int)(g_currentScaledInputLogTimeSecs * 1000.0f);
    if (durationMs != -1) {
        length = durationMs;
    }
    if (g_strBuffer[0] != '\0') {
        WordWrap(s_introCaptionLineLength, 0);
        g_pCurrentFont = g_pDefaultFont;
    }
    int nation = -1;
    int music = -1;
    switch (animation) {
        case s_introAnimArrival:
            music = S2D_Opening_OpenPC;
            break;
        case s_introAnimBartender:
            music = S2D_Opening_OpenBart;
            break;
        case s_introAnimSignOn:
            music = S2D_Opening_OpenPoints;
            break;
        case s_introAnimDutchCaptain:
            nation = NAT_Dutch;
            music = S2D_Opening_OpenChoice;
            break;
        case s_introAnimEnglishCaptain:
            nation = NAT_English;
            music = S2D_Opening_OpenChoice;
            break;
        case s_introAnimFrenchCaptain:
            nation = NAT_French;
            music = S2D_Opening_OpenChoice;
            break;
        case s_introAnimSpanishCaptain:
            nation = NAT_Spanish;
            music = S2D_Opening_OpenChoice;
            break;
    }
    PrepareMusic(music, -1, nation, -1);
    StartPreparedMusic();
    int elapsedMs = 0;
#ifdef PIRATES_MODERN
    PadLegendScope legend("<A> Skip");
#endif
    while (elapsedMs <= length) {
        int key = GetRawInput(NULL);
#ifdef PIRATES_MODERN
        if (IsPadSkipKey(key)) {
            key = MI_Escape;
        }
#endif
        if (key == MI_Escape || key == MI_Space || key == MI_Enter || g_clickButton != 0 ||
            g_bQuitting) {
            if (music != -1 && g_bMusicPlaying) {
                ReleaseSound2D(&g_musicSound);
                g_bMusicPlaying = 0;
            }
            return true;
        }
        DrawIntroTavernScene();
        if (g_strBuffer[0] != '\0' && (elapsedMs >= s_introCaptionDelayMs || animation == s_introAnimArrival)) {
            DrawIntroCaption();
        }
        DrawIntroBars(scene);
        RenderFrame(false, 0.0f, NULL);
        // The modern build paces frames at the present (render/FramePacing.h).
#ifndef PIRATES_MODERN
        Sleep(5);
#endif
        elapsedMs = -startMs - (int)(g_currentScaledInputLogTimeSecs * -1000.0f);
    }
    return false;
}

void HighlightIntroCaptain(IntroTavernScene* scene, int captain, int previous)
{
    if (captain < 0 || captain > 3) {
        captain = -1;
    }
    if (previous < 0 || previous > 3) {
        previous = -1;
    }
    if (captain == previous) {
        return;
    }
    if (previous != -1) {
        TimedEffect* candle = FindDummyEffect("fx_candle", previous + 1, scene->candleFlame, scene->tavern);
        if (candle != NULL) {
            QueueTimedEffectState(candle, s_introCandleDimming, s_introCandleFadeMs);
            QueueTimedEffectState(candle, s_introCandleDim, -1);
        }
        NiLight* light = scene->captainLights[previous];
        if (light != NULL) {
            light->SetDimmer(s_introCaptainLightDim);
        }
    }
    if (captain != -1) {
        TimedEffect* candle = FindDummyEffect("fx_candle", captain + 1, scene->candleFlame, scene->tavern);
        if (candle != NULL) {
            QueueTimedEffectState(candle, s_introCandleBrightening, s_introCandleFadeMs);
            QueueTimedEffectState(candle, s_introCandleBright, -1);
        }
        NiLight* light = scene->captainLights[captain];
        if (light != NULL) {
            light->SetDimmer(s_introCaptainLightBright);
        }
    }
}

// The four tables in the interface's 640 x 480 units: x, y, width, height.
struct IntroTable {
    int x;
    int y;
    int width;
    int height;
};

void PlayIntroTavern()
{
#ifdef PIRATES_DC
    // The tables' arrows choose the appearance (docs/features/player_model.md); it starts at the character the
    // player creates. The reset also clears a previous career's pick before the scene's models load.
    g_player.appearance = PA_YourCharacter;
#endif
    IntroTavernScene scene;
    LoadIntroTavernScene(&scene);
    PushWorldLightsOff();
    g_playersInitialCity = -1;
    g_bUpdateEffects = 1;
    scene.tavern->SetLightSet(1);
    g_textFormatter.SetText("Seeking passage to the New\nWorld, you inquire at a public house.");
    if (!PlayIntroTavernShot(&scene, "intro_s.dds", s_introAnimArrival, -1)) {
        g_textFormatter.SetText("If ye be lookin' for passage\nto the Americas, ye can sign up here.");
        PlayIntroTavernShot(&scene, "intro_s1.dds", s_introAnimBartender, -1);
    }
    if (g_bQuitting) {
        UnloadIntroTavernScene(&scene);
        RestoreWorldLights();
        return;
    }
    PopCamera();
    RunSignupSheet();
    if (scene.camera == NULL) {
        PopCamera();
    } else {
        PushModelCamera(scene.camera, "Camera all");
    }
    SetCameraNearFar(g_spCamera, 0.01f, 100000.0f);
    g_spCamera->Update(0.0f, true);
    g_textFormatter.SetText("Ye need to sign on as part of a crew.  The\ncaptains at yonder tables will gladly take ye aboard.");
    if (!PlayIntroTavernShot(&scene, "intro_s1.dds", s_introAnimSignOn, -1)) {
        scene.animation = s_introAnimSignOnWait;
        float endSecs = (float)g_currentScaledInputLogTimeSecs + s_introSignOnWaitSecs;
        g_pCurrentFont = g_pDefaultFont;
#ifdef PIRATES_MODERN
        PadLegendScope legend("<A> Continue");
#endif
        while (g_currentScaledInputLogTimeSecs < endSecs) {
            int key = GetRawInput(NULL);
#ifdef PIRATES_MODERN
            if (IsPadSkipKey(key)) {
                key = MI_Escape;
            }
#endif
            if (key == MI_Escape || key == MI_Space || key == MI_Enter || g_clickButton != 0 ||
                g_bQuitting) {
                break;
            }
            DrawIntroTavernScene();
            DrawIntroCaption();
            DrawIntroBars(&scene);
#ifdef PIRATES_MODERN
            // The pad's legend says it where the button stands (bottom right): the button gives way to it.
            if (!IsPadLegendShown()) {
                DrawContinueButton(g_hudHeight - g_hudHeight / 16, 0, g_hudWidth - g_hudWidth / 16, -1);
            }
#else
            DrawContinueButton(g_hudHeight - g_hudHeight / 16, 0, g_hudWidth - g_hudWidth / 16, -1);
#endif
            RenderFrame(false, 0.0f, NULL);
        }
    }
    scene.tavern->SetLightSet(2);

    IntroTable tables[INTRO_TABLE_COUNT] = {
        {40, 112, 107, 132},
        {193, 77, 81, 91},
        {409, 91, 82, 101},
        {493, 151, 86, 151},
    };
    g_clickRegionCount = 0;
    for (int i = 0; i < INTRO_TABLE_COUNT; ++i) {
        AddClickRegion(i, tables[i].x, tables[i].y, tables[i].x + tables[i].width, tables[i].y + tables[i].height);
    }
#ifdef PIRATES_DC
    // The appearance arrows: the halves of the screen under the caption, left and right of the name (wide tap
    // targets for the tablet).
    AddClickRegion(INTRO_APPEARANCE_LEFT, 0, 408, g_hudWidth / 2 - 8, 468);
    AddClickRegion(INTRO_APPEARANCE_RIGHT, g_hudWidth / 2 + 8, 408, g_hudWidth, 468);
#endif
    // The captains' nations, by table (the order of the captains' models).
    int tableNations[INTRO_TABLE_COUNT] = {NAT_French, NAT_Spanish, NAT_Dutch, NAT_English};
    int width = 0;
    int height = 0;
    scene.background = LoadInterfaceTexture("intro_s2", 0, 0, &width, &height);
    s_pIntroScene = &scene;
    scene.animation = s_introAnimTables;
    scene.animationMs = 0;
    int lastCursorX = -1;
    int lastCursorY = -1;
    scene.background = LoadInterfaceTexture("intro_s2.dds", 0, 0, &width, &height);
    int selected = 0;
#ifdef PIRATES_DC
    int appearance = PA_YourCharacter;
#endif
#ifdef PIRATES_MODERN
    PadLegendScope legend("<DPAD> Choose   <A> Select");
    // The pad has no pointer: while it is the device in use the first table's captain is lit from the start.
    bool padLit = false;
#endif
    while (g_playersInitialCity == -1) {
        if (g_bQuitting) {
            break;
        }
#ifdef PIRATES_MODERN
        if (!padLit && selected != -1 && UsePadPrompts()) {
            HighlightIntroCaptain(&scene, selected, -1);
            padLit = true;
        }
#endif
        DrawIntroTavernScene();
        g_textFormatter.SetText("There be French, Spanish, Dutch and English ships a'\nlookin' for able-bodied lads such as "
                          "yerself.  Take yer pick!");
        WordWrap(s_introCaptionLineLength, 0);
        DrawIntroCaption();
#ifdef PIRATES_DC
        // The appearance line under the caption: the arrows cycle who the player will be, the name says which
        // (docs/features/player_model.md).
        {
            const char* name = g_playerAppearanceInfos[appearance].name;
            int size = s_introCaptionSize;
            g_hudTextSize = size;
            int nameWidth = (int)MeasureTextScaled(NULL, name);
            while (nameWidth > 224) {
                size = size * 9 / 10;
                g_hudTextSize = size;
                nameWidth = (int)MeasureTextScaled(NULL, name);
            }
            DrawHudText(NULL, "<", g_hudWidth / 2 - 168, 420, 56, s_introWhite, HUD_ALIGN_CENTRED, -1, 0);
            DrawHudText(NULL, ">", g_hudWidth / 2 + 168, 420, 56, s_introWhite, HUD_ALIGN_CENTRED, -1, 0);
            DrawHudText(NULL, name, g_hudWidth / 2, 424, size, s_introWhite, HUD_ALIGN_CENTRED, -1, 0);
        }
#endif
        RenderFrame(false, 0.0f, NULL);
        // The modern build paces frames at the present (render/FramePacing.h).
#ifndef PIRATES_MODERN
        Sleep(5);
#endif
        int previous = selected;
#ifdef PIRATES_MODERN
        // While the pad is the device in use the mouse's resting place does not take the choice from it.
        if (UsePadPrompts()) {
            lastCursorX = g_cursorX;
            lastCursorY = g_cursorY;
        }
#endif
        if (lastCursorX != g_cursorX || lastCursorY != g_cursorY) {
            lastCursorX = g_cursorX;
            lastCursorY = g_cursorY;
            int hovered = HitTestClickRegions(lastCursorX, lastCursorY);
#ifdef PIRATES_DC
            // The appearance arrows are not tables.
            if (hovered >= INTRO_TABLE_COUNT) {
                hovered = -1;
            }
#endif
            if (hovered != selected) {
                selected = hovered;
                if (hovered != -1) {
                    QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
                }
            }
        }
        if (selected != -1) {
            g_textFormatter.SetText("Sign aboard with the @NATIONALITY.", tableNations[selected]);
            WordWrap(s_introSignAboardLineLength, 0);
            g_hudTextSize = s_introCaptionSize;
            int textWidth = (int)MeasureTextScaled(NULL, g_strBuffer);
            while (textWidth >= g_hudWidth - 2 * s_introScreenMargin) {
                g_hudTextSize = g_hudTextSize * 9 / 10;
                textWidth = (int)MeasureTextScaled(NULL, g_strBuffer);
            }
            int x = tables[selected].x + tables[selected].width / 2 - textWidth / 2;
            if (x < s_introScreenMargin) {
                x = s_introScreenMargin;
            }
            if (x + textWidth >= g_hudWidth - s_introScreenMargin) {
                x = g_hudWidth - textWidth - s_introScreenMargin;
            }
            DrawHudText(NULL, g_strBuffer, x, tables[selected].y + tables[selected].height, g_hudTextSize,
                        s_introWhite, HUD_ALIGN_LEFT, -1, 0);
        }
        int key = GetInput("Menu");
        if (g_clickButton != 0) {
#ifdef PIRATES_DC
            int hit = HitTestClickRegions(g_clickX, g_clickY);
            if (hit == INTRO_APPEARANCE_LEFT || hit == INTRO_APPEARANCE_RIGHT) {
                // The arrows cycle the appearance, not the tables: the click is consumed, and the key it becomes
                // is the appearance's.
                g_clickButton = 0;
                key = hit == INTRO_APPEARANCE_LEFT ? INPUT_KEY_VIRTUAL + VK_UP : INPUT_KEY_VIRTUAL + VK_DOWN;
            } else {
                key = MI_Enter;
            }
#else
            key = MI_Enter;
#endif
        }
#ifdef PIRATES_MODERN
        // The pad goes where it points (D44): the tables stand two at the back and two in front, so the d-pad and
        // the stick go to the nearest captain that way (the tables are the click regions); the keyboard's Left and
        // Right keep the original's round.
        if (IsLastInputGamepad() && (key == INPUT_KEY_VIRTUAL + VK_LEFT || key == INPUT_KEY_VIRTUAL + VK_RIGHT
                                     || key == INPUT_KEY_VIRTUAL + VK_UP || key == INPUT_KEY_VIRTUAL + VK_DOWN)) {
            int toward = selected != -1
#ifdef PIRATES_DC
                             ? FindRegionToward(selected, key, IntroTableRegion)
#else
                             ? FindRegionToward(selected, key, NULL)
#endif
                             : 0;
            if (toward != -1 && toward != selected) {
                QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
                selected = toward;
            }
            key = 0;
        }
#endif
        if (key == MI_Enter) {
            if (selected != -1) {
                int nation = tableNations[selected];
                int tries = 0;
#ifdef PIRATES_BUGFIX
                int hiddenTries = 0;
#endif
                int city;
                do {
                    do {
                        city = rand() % MAJOR_CITIES;
                    } while (g_cityStats[city].nation != nation);
                } while ((g_cityStats[city].populationLevel < s_introCityMinPopulation ||
                          g_cityStats[city].wealthLevel < s_introCityMinWealth) &&
                             ++tries < s_introCityTries ||
                         (g_cityStats[city].flags & (CF_Invisible | CF_NoHarbour)) != 0
#ifdef PIRATES_BUGFIX
                             // With every major city of the nation hidden the original never ends.
                             && ++hiddenTries < s_introCityHiddenTries
#endif
                         );
                g_playersInitialCity = city;
                QueuePlaySound2D(S2D_Generic_IFSelect, -1, -1, -1, NULL, -1.0f, -1);
            }
        } else if (key == INPUT_KEY_VIRTUAL + VK_LEFT) {
            selected = (selected + INTRO_TABLE_COUNT - 1) % INTRO_TABLE_COUNT;
        } else if (key == INPUT_KEY_VIRTUAL + VK_RIGHT) {
            selected = (selected + 1) % INTRO_TABLE_COUNT;
#ifdef PIRATES_DC
        } else if (key == INPUT_KEY_VIRTUAL + VK_UP || key == INPUT_KEY_VIRTUAL + VK_DOWN) {
            // The appearance arrows' keys (docs/features/player_model.md): up is the character before. The preview
            // reloads on the chosen model: the scene's manifest keeps its animations, the character's model is
            // drawn under them.
            int next = (appearance + (key == INPUT_KEY_VIRTUAL + VK_UP ? PA_COUNT - 1 : 1)) % PA_COUNT;
            if (next != appearance) {
                appearance = next;
                g_player.appearance = (char)appearance;
                QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
                scene.player->Unload();
                scene.player = LoadCharacterModel(g_spActorRoot, "intro_player_character.kfm", 0, 0, 0, 0,
                                                  s_introWhite, 0, 0, 0, 0, 0);
                scene.player->m_shadowPoint = GetNodePosition(scene.tavern, "shadow_01");
            }
#endif
        }
        if (previous != selected) {
            HighlightIntroCaptain(&scene, selected, previous);
#ifdef PIRATES_MODERN
            padLit = true;
#endif
        }
    }
    if (!g_bQuitting) {
        g_textFormatter.SetText("Welcome aboard Mr. @PCNAME.  We sail with the tide.", g_playerName);
        SceneModel* captain = scene.captains[selected];
        switch (tableNations[selected]) {
            case NAT_Spanish:
                PlayIntroTavernShot(&scene, "intro_s3_s.dds", s_introAnimSpanishCaptain,
                                    (int)(captain->GetAnimationDuration(s_introAnimSpanishCaptain) * 1000.0f));
                break;
            case NAT_English:
                PlayIntroTavernShot(&scene, "intro_s3_e.dds", s_introAnimEnglishCaptain,
                                    (int)(captain->GetAnimationDuration(s_introAnimEnglishCaptain) * 1000.0f));
                break;
            case NAT_French:
                PlayIntroTavernShot(&scene, "intro_s3_f.dds", s_introAnimFrenchCaptain,
                                    (int)(captain->GetAnimationDuration(s_introAnimFrenchCaptain) * 1000.0f));
                break;
            case NAT_Dutch:
                PlayIntroTavernShot(&scene, "intro_s3_d.dds", s_introAnimDutchCaptain,
                                    (int)(captain->GetAnimationDuration(s_introAnimDutchCaptain) * 1000.0f));
                break;
        }
    }
    UnloadIntroTavernScene(&scene);
    g_clickRegionCount = 0;
    RestoreWorldLights();
}

bool StartNewCareer()
{
    PlayBikMovie("PiratesOpening1.bik", 1.0f);
    WaitWhileInactive();
    if (g_bQuitting) {
        return false;
    }
    g_gameFlags &= ~GF_Paused;
    memset(g_eventLog, 0, sizeof(g_eventLog));
    g_logEventCount = 0;
    memcpy(g_cityStats, g_defaultCityStats, sizeof(g_cityStats));
    PlayIntroTavern();
    if (g_bQuitting) {
        return false;
    }
    PlayBikMovie("PiratesOpening2.bik", 1.0f);
    WaitWhileInactive();
    return true;
}
