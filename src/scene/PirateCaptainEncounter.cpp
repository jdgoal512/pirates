#include "scene/PirateCaptainEncounter.h"
#include "dc/DcVenice.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/AudioControl.h"
#include "audio/GameAudio.h"
#include "battle/BattleSetup.h"
#include "core/Angles.h"
#ifdef PIRATES_MODERN
#include "core/FrameTime.h"
#endif
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#ifdef PIRATES_PVP
#include "net/NetSession.h"
#endif
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/InterfaceTexture.h"
#include "render/ModelParts.h"
#include "render/SceneLighting.h"
#include "render/SceneModelSetup.h"
#include "render/Sky.h"
#include "render/Widescreen.h"
#ifdef PIRATES_MODERN
#include "ui/PadLegend.h"
#include "ui/RegionFocus.h"
#endif

// The top-ten list's columns after the name.
enum {
    TOP_TEN_GOLD = 0,
    TOP_TEN_SHIPS = 1,
    TOP_TEN_TOWNS = 2,
    TOP_TEN_PROMOTIONS = 3,
    TOP_TEN_TREASURES = 4,
    TOP_TEN_ITEMS = 5,
    TOP_TEN_COLUMN_COUNT = 6,
};

// The captain's scene keeps the bits of the screen id above SCREEN_ID_LOW_MASK and sets its own.
static const int SCREEN_ID_PIRATE_CAPTAIN = SCREEN_WORLD_GLOW | SCREEN_DRAW_SHADOWS;

static const unsigned int HUD_WHITE = 0xffffffff;
static const unsigned int HUD_PALE_YELLOW = 0xffffcc00;

// The player's animation while he sits with the captain ("pc_govm.kfm"'s "idle_ec1001").
static const int PLAYER_ANIM_IDLE = 1001;
// The scene's camera range.
static const float PIRATE_CAPTAIN_NEAR_PLANE = 1.0f;
static const float PIRATE_CAPTAIN_FAR_PLANE = 1000000.0f;
// While idle the captain starts a fidget with a chance of 2 in this many, each frame.
static const int PIRATE_CAPTAIN_ANIM_ODDS = 1000;
static const int PIRATE_CAPTAIN_ANIM_THRESHOLD = 998;
#ifdef PIRATES_MODERN
// The scene is drawn by ShowMessageBox's loop, which had no frame time of its own (RenderFrame, then Sleep(10)): the
// fidget's chance a frame is taken over the frame's share of a 60 Hz frame, as the shipwright's scroll is.
static const double PIRATE_CAPTAIN_FRAME_MS = 1000.0 / 60.0;
#endif

// GetPauseMenuInput's keys that close the list: a click on a tab, Escape, Space.
static const int TOP_TEN_KEY_TAB = 1;
static const int TOP_TEN_KEY_ESCAPE = 27;
static const int TOP_TEN_KEY_SPACE = ' ';

int g_pirateCaptainNextAnimation = PIRATE_CAPTAIN_ANIM_NONE;
// By the top pirate's index - 1; the last is the first mate's.
static const char* s_pirateCaptainModels[PIRATE_CAPTAIN_FIRST_MATE + 1] = {
    "pirate_haven_henry_morgan.kfm",
    "pirate_haven_blackbeard.kfm",
    "pirate_haven_william_kidd.kfm",
    "pirate_haven_jean_lafitte.kfm",
    "pirate_haven_stede_bonnet.kfm",
    "pirate_haven_lolonnais.kfm",
    "pirate_haven_roc_brasiliano.kfm",
    "pirate_haven_bart_roberts.kfm",
    "pirate_haven_jack_rackham.kfm",
    "pirate_haven_first_mate.kfm",
};
#ifdef PIRATES_MODERN
static double s_pirateCaptainSceneMs;  // the room's, the candles' and the player's animation time, exact
double g_pirateCaptainAnimationMs;
#else
static int s_pirateCaptainSceneMs;  // the room's, the candles' and the player's animation time
int g_pirateCaptainAnimationMs;
#endif
int g_pirateCaptainAnimation;
SceneModelPtr g_spPirateCaptain;
static SceneModelPtr s_spPirateCaptainPlayer;
static SceneModelPtr s_spPirateCaptainRoom;
static NiTexturePtr s_spPirateCaptainBackdrop;
static SceneModelPtr s_spPirateCaptainCandle;

void BeginPirateCaptainScene(int cityIndex, int captain)
{
    WaitCursor waitCursor;
    s_pirateCaptainSceneMs = 0;
    g_pirateCaptainAnimationMs = 0;
    g_pirateCaptainNextAnimation = PIRATE_CAPTAIN_ANIM_NONE;
    g_pirateCaptainAnimation = PIRATE_CAPTAIN_ANIM_IDLE;
    s_spPirateCaptainRoom = new SceneModel("pirate_capt_enc.nif", 0, g_spCutsceneRoot, 0, 0, 0, 0, HUD_WHITE, 0, 0, 0,
                                           0);
    int width = 0;
    int height = 0;
    s_spPirateCaptainBackdrop = LoadInterfaceTexture("pce_back.dds", 0, 0, &width, &height);
    s_spPirateCaptainCandle = new SceneModel("fx_candle_flame.kfm", 0, g_spActorRoot, 0, 0, 0, 0, HUD_WHITE, 0, 0,
                                             0, 0);
    s_spPirateCaptainCandle->m_duration = -1.0f;
    AttachEffectToDummies(s_spPirateCaptainRoom, "fx_candle", s_spPirateCaptainCandle, 100, -1);
    SetDummyEffectsState(s_spPirateCaptainRoom, "fx_candle", s_spPirateCaptainCandle, 3);
    if (captain < 0) {
        captain = PIRATE_CAPTAIN_FIRST_MATE;
    }
    const char* captainModel = s_pirateCaptainModels[captain];
#ifdef PIRATES_DC
    // Director's Cut: a large Pirate town (Bermuda, a captured town) is led by the unused pirate captain actor
    // (Pak9's pirate_haven_captain.kfm) instead of the first mate.
    if (captain == PIRATE_CAPTAIN_FIRST_MATE && DcIsLargeOwnerTown(cityIndex)
        && g_cityStats[cityIndex].nation == NAT_Pirate) {
        captainModel = "pirate_haven_captain.kfm";
    }
#endif
    g_spPirateCaptain = new SceneModel(captainModel, 0, g_spCutsceneRoot, 0, 0, 0, 0, HUD_WHITE, 0, 0, 0, 0);
    s_spPirateCaptainPlayer = LoadCharacterModel(g_spCutsceneRoot, "pc_govm.kfm", 0, 0, 0, 0, HUD_WHITE, 0, 0, 0, 0, 0);

    // Dressed for the nation that holds the haven, in his rank with it; for a pirate or native haven as he started.
    eNation nation;
    eRank rank;
    if (cityIndex == -1 || g_cityStats[cityIndex].nation >= NAT_Pirate) {
        nation = (eNation)g_player.allegiance;
        rank = R_None;
    } else {
        nation = (eNation)g_cityStats[cityIndex].nation;
        int promotion = (unsigned char)g_player.promotions[nation];
        if (promotion < R_None) {
            rank = R_None;
        } else if (promotion > R_Duke) {
            rank = R_Duke;
        } else {
            rank = (eRank)promotion;
        }
    }
    DressPlayerModel(s_spPirateCaptainPlayer, rank, nation, g_player.aging);

    NiPoint3 shadowPoint;
    shadowPoint = GetNodePosition(s_spPirateCaptainRoom, "shadow_01");
    s_spPirateCaptainRoom->m_shadowPoint = shadowPoint;
    s_spPirateCaptainPlayer->m_shadowPoint = shadowPoint;
    g_spPirateCaptain->m_shadowPoint = shadowPoint;
    PushSceneCamera(s_spPirateCaptainRoom, "cam_myster");
    SetCameraNearFar(g_spCamera, PIRATE_CAPTAIN_NEAR_PLANE, PIRATE_CAPTAIN_FAR_PLANE);
    s_spPirateCaptainRoom->SetLitNode(g_spCutsceneRoot);
    PushWorldLightsOff();
    PushScreenState((g_screenId & ~SCREEN_ID_LOW_MASK) | SCREEN_ID_PIRATE_CAPTAIN);
    g_bUpdateEffects = 1;
}

void DrawPirateCaptainScene()
{
#ifdef PIRATES_MODERN
    double elapsedMs = g_elapsedScaledInputLogTimeMs;  // exact (platform/MovieAndGamepad.cpp's UpdateInputLogTime)
#else
    int elapsedMs = (int)(g_elapsedScaledInputLogTimeSecs * 1000.0f);
#endif
    g_pirateCaptainAnimationMs += elapsedMs;
    s_pirateCaptainSceneMs += elapsedMs;
    DrawHudQuad(s_spPirateCaptainBackdrop, 0, 0, DESIGN_WIDTH, DESIGN_HEIGHT, 0, 0, g_hudWidth, g_hudHeight,
             HUD_WHITE, HQF_BACKDROP);
#ifdef PIRATES_MODERN
    // Widescreen: the 4:3 backdrop centred with black bars; vanilla's fills a 4:3 screen.
    PillarboxFrame();
#endif
    g_screenId |= SCREEN_DRAW_BACKDROP;
    s_spPirateCaptainRoom->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, -1, s_pirateCaptainSceneMs);

    if (g_pirateCaptainAnimationMs >= (int)(g_spPirateCaptain->GetAnimationDuration(g_pirateCaptainAnimation) * 1000.0f)) {
        if (g_pirateCaptainNextAnimation != PIRATE_CAPTAIN_ANIM_NONE) {
            g_pirateCaptainAnimationMs = 0;
            g_pirateCaptainAnimation = g_pirateCaptainNextAnimation;
            g_pirateCaptainNextAnimation = PIRATE_CAPTAIN_ANIM_NONE;
        } else if (g_pirateCaptainAnimation != PIRATE_CAPTAIN_ANIM_IDLE) {
            g_pirateCaptainAnimation = PIRATE_CAPTAIN_ANIM_IDLE;
            g_pirateCaptainAnimationMs = 0;
#ifdef PIRATES_MODERN
        } else if (ChanceOverFrame((double)(PIRATE_CAPTAIN_ANIM_ODDS - PIRATE_CAPTAIN_ANIM_THRESHOLD)
                                       / PIRATE_CAPTAIN_ANIM_ODDS,
                                   FrameTicks(PIRATE_CAPTAIN_FRAME_MS))) {
#else
        } else if (rand() % PIRATE_CAPTAIN_ANIM_ODDS >= PIRATE_CAPTAIN_ANIM_THRESHOLD) {
#endif
            g_pirateCaptainAnimationMs = 0;
            if (g_spPirateCaptain->GetAnimation(PIRATE_CAPTAIN_ANIM_FIDGET1) == NULL) {
                g_pirateCaptainAnimation = PIRATE_CAPTAIN_ANIM_FIDGET2;
            } else {
                g_pirateCaptainAnimation = rand() % 2 + PIRATE_CAPTAIN_ANIM_FIDGET1;
            }
            int music = g_pirateCaptainAnimation == PIRATE_CAPTAIN_ANIM_FIDGET1 ? S2D_Carib_HavenMustache
                                                                                 : S2D_Carib_HavenKnife;
            if (g_bMusicPlaying) {
                ReleaseSound2D(&g_musicSound);
                g_bMusicPlaying = 0;
            }
            PrepareMusic(music, -1, -1, -1);
            StartPreparedMusic();
        }
    }
    g_spPirateCaptain->Draw(0, 0, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, g_pirateCaptainAnimation,
                            g_pirateCaptainAnimationMs);
    s_spPirateCaptainPlayer->Draw(20, -20, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), 100, PLAYER_ANIM_IDLE,
                                  s_pirateCaptainSceneMs);
}

void EndPirateCaptainScene()
{
    PopScreenState();
    PopWorldLights();
    g_bUpdateEffects = 1;
    RemoveEffectFromDummies(s_spPirateCaptainRoom, "fx_candle", s_spPirateCaptainCandle);
    s_spPirateCaptainRoom->ClearLitNode(g_spCutsceneRoot);
    PopCamera();
    g_spPirateCaptain = NULL;
    s_spPirateCaptainPlayer = NULL;
    s_spPirateCaptainRoom = NULL;
    s_spPirateCaptainBackdrop = NULL;
    s_spPirateCaptainCandle = NULL;
}

void SortTopPirates()
{
    // Pirate indices, the most gold first: an insertion sort.
    int order[TOP_PIRATE_COUNT];
    for (int i = 0; i < TOP_PIRATE_COUNT; i++) {
        order[i] = -1;
    }
    order[0] = 0;
    for (int pirate = 1; pirate < TOP_PIRATE_COUNT; pirate++) {
        int at;
        for (at = 0; at < pirate; at++) {
            if (g_topPirates[pirate].goldPlundered > g_topPirates[order[at]].goldPlundered) {
                memmove(&order[at + 1], &order[at], (TOP_PIRATE_COUNT - 1 - at) * sizeof(order[0]));
                order[at] = pirate;
                goto inserted;
            }
        }
        order[pirate] = pirate;
    inserted:;
    }
    for (int rank = 0; rank < TOP_PIRATE_COUNT; rank++) {
        g_topPirates[order[rank]].ordinal = (short)(rank + 1);
    }
}

// The left edge of a column of the top-ten list and the top of a row, in screen units.
static int TopTenColumnX(int column)
{
    return g_hudWidth * column / 10 + g_hudWidth / 3;
}

static int TopTenRowY(int row)
{
#ifdef PIRATES_MODERN
    // The pad's legend over the tabs (ui/PadLegend.h) takes the tenth row's place: the rows close up above it.
    if (IsPadLegendShown()) {
        return g_hudHeight * row / 16 + g_hudHeight / 5;
    }
#endif
    return g_hudHeight * row / 15 + g_hudHeight / 5;
}

static void DrawTopTenNumber(int column, int row, int value)
{
    g_textFormatter.SetText("@NUM", value);
    DrawHudText(NULL, g_strBuffer, TopTenColumnX(column) + 40, TopTenRowY(row) + 16, 68, HUD_WHITE, HUD_ALIGN_RIGHT,
                -1, 0);
}

void ShowTopTenPirates()
{
    bool quit = false;
    SceneModelPtr icons[TOP_TEN_COLUMN_COUNT];
    icons[TOP_TEN_GOLD] = new SceneModel("top10_goldAccumulated.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, HUD_WHITE, 0, 0, 0, 0);
    icons[TOP_TEN_SHIPS] = new SceneModel("top10_shipsCaptured.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, HUD_WHITE, 0, 0, 0, 0);
    icons[TOP_TEN_TOWNS] = new SceneModel("top10_townsPlundered.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, HUD_WHITE, 0, 0, 0, 0);
    icons[TOP_TEN_PROMOTIONS] = new SceneModel("top10_Promotions.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, HUD_WHITE, 0, 0, 0, 0);
    icons[TOP_TEN_TREASURES] = new SceneModel("top10_TreasuresFound.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, HUD_WHITE, 0, 0, 0, 0);
    icons[TOP_TEN_ITEMS] = new SceneModel("top10_uniqueItems.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, HUD_WHITE, 0, 0, 0, 0);
#ifdef PIRATES_MODERN
    DismissKeys dismiss;
    // The columns' names by the arrows and the pad, as the mouse shows them; Enter (A) still leaves.
    RegionFocus focus;
#endif
    for (;;) {
        if (g_bQuitting) {
            quit = true;
        }
        g_clickRegionCount = 0;
        DrawPauseMenuBackdrop(g_pPauseMenu, false);
        for (int column = 0; column < TOP_TEN_COLUMN_COUNT; column++) {
            DrawHudModel(icons[column], TopTenColumnX(column) + 32, g_hudHeight / 5 - 20, 60.0f, 0.0f);
            int left = TopTenColumnX(column) + 8;
            int top = g_hudHeight / 5 - 36;
            AddClickRegion(column, left, top, left + 48, top + g_hudHeight * 3 / 4);
        }
#ifdef PIRATES_MODERN
        int hovered = focus.Hover();
#else
        int hovered = HitTestClickRegions(g_cursorX, g_cursorY);
#endif
        if (hovered != -1) {
            switch (hovered) {
            case TOP_TEN_GOLD:
                g_textFormatter.SetText("Gold Plundered");
                break;
            case TOP_TEN_SHIPS:
                g_textFormatter.SetText("Ships Captured");
                break;
            case TOP_TEN_TOWNS:
                g_textFormatter.SetText("Towns Ransacked");
                break;
            case TOP_TEN_PROMOTIONS:
                g_textFormatter.SetText("Promotions Earned");
                break;
            case TOP_TEN_TREASURES:
                g_textFormatter.SetText("Treasures Found");
                break;
            case TOP_TEN_ITEMS:
                g_textFormatter.SetText("Unique Items");
                break;
            }
            if (hovered >= 0 && hovered <= TOP_TEN_COLUMN_COUNT) {
                DrawHudText(NULL, g_strBuffer, TopTenColumnX(hovered) + 32, g_hudHeight / 5 + 1, 55,
                            HUD_PALE_YELLOW, HUD_ALIGN_CENTRED, -1, 0);
            }
        }

        // Each row takes the richest pirate not listed yet: his gold is struck out for the rest of the frame, and
        // the ordinals found on the way are kept.
#ifdef PIRATES_PVP
        // The session's peers join the ranking by their plunder (STATUS's field, version 13) -- display only: they
        // are not world pirates, so they have no haven, ship or quest, their struck-out gold lives in this array
        // rather than in g_topPirates, and no ordinal is written for them. The list shows the ten richest of them
        // all; a peer whose plunder does not make the ten is not listed, as a poor rival would not be.
        NetView netView;
        Net_GetView(&netView);
        int peerGold[NET_PLAYERS_MAX - 1];
        for (int pi = 0; pi < netView.nPeers; pi++) {
            peerGold[pi] = netView.peers[pi].plunder;
        }
#endif
        TopPirate saved[TOP_PIRATE_COUNT];
        memcpy(saved, g_topPirates, sizeof(saved));
        for (int row = 0; row < TOP_PIRATE_COUNT; row++) {
            int best = -1;
            int bestGold = -1;
            for (int pirate = 0; pirate < TOP_PIRATE_COUNT; pirate++) {
                if (g_topPirates[pirate].goldPlundered > bestGold) {
                    best = pirate;
                    bestGold = g_topPirates[pirate].goldPlundered;
                }
            }
#ifdef PIRATES_PVP
            // The richest peer not listed yet, when one beats the richest world pirate -- ties go to the world, as
            // the world's own pick does.
            int bestPeer = -1;
            for (int pi = 0; pi < netView.nPeers; pi++) {
                if (peerGold[pi] > bestGold) {
                    bestPeer = pi;
                }
            }
            if (bestPeer != -1) {
                // A peer's row: the player's portrait stands for them (no portrait of their own exists), the rank
                // and the name go in as they are -- a wire string, not a token's argument -- and the gold column
                // alone fills (a peer has no ships, towns, promotions, treasures or items on this side's world to
                // count).
                const NetPeerView* peer = &netView.peers[bestPeer];
                DrawSceneModelScaled(&g_questIcons[QI_FirstTopPirate], g_hudWidth / 20 - 16, TopTenRowY(row) + 8,
                                     50.0f);
                snprintf(g_strBuffer, sizeof g_strBuffer, "%d. %s", row + 1, peer->name);
                TruncateTextToWidth(g_hudWidth / 3 - 16, NULL);
                DrawHudText(NULL, g_strBuffer, g_hudWidth / 20 + 16, TopTenRowY(row) + 16, 68, HUD_WHITE,
                            HUD_ALIGN_LEFT, -1, 0);
                DrawTopTenNumber(TOP_TEN_GOLD, row, peer->plunder);
                peerGold[bestPeer] = -1;
                continue;
            }
#endif
            if (best == -1) {
                continue;
            }
            DrawSceneModelScaled(&g_questIcons[QI_FirstTopPirate + best], g_hudWidth / 20 - 16, TopTenRowY(row) + 8,
                                 50.0f);
            if (best == 0) {
                g_textFormatter.SetText("@NUM. @PCNAME", row + 1, g_playerName);
            } else {
                g_textFormatter.SetText("@NUM. @TOP10", row + 1, g_topPirateNames[best]);
            }
            TruncateTextToWidth(g_hudWidth / 3 - 16, NULL);
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 20 + 16, TopTenRowY(row) + 16, 68, HUD_WHITE, HUD_ALIGN_LEFT,
                        -1, 0);
            DrawTopTenNumber(TOP_TEN_GOLD, row, g_topPirates[best].goldPlundered);
            DrawTopTenNumber(TOP_TEN_SHIPS, row, g_topPirates[best].shipsCaptured);
            DrawTopTenNumber(TOP_TEN_TOWNS, row, g_topPirates[best].citiesRansacked);
            DrawTopTenNumber(TOP_TEN_PROMOTIONS, row, g_topPirates[best].promotionsEarned);
            DrawTopTenNumber(TOP_TEN_TREASURES, row, g_topPirates[best].treasuresFound);
            DrawTopTenNumber(TOP_TEN_ITEMS, row, g_topPirates[best].uniqueItems);
            g_topPirates[best].goldPlundered = -1;
            saved[best].ordinal = (short)(row + 1);
        }
        memcpy(g_topPirates, saved, sizeof(saved));

        int key = GetPauseMenuInput(g_pPauseMenu, false);
#ifdef PIRATES_MODERN
        if (key != MI_Enter) {
            key = focus.Filter(key);
        }
        // Enter (the message boxes' keys) leaves too; the original takes Escape, Space and the tabs.
        if (dismiss.Accepts(key)) {
            key = TOP_TEN_KEY_ESCAPE;
        }
#endif
        if (key == TOP_TEN_KEY_TAB || key == TOP_TEN_KEY_ESCAPE || key == TOP_TEN_KEY_SPACE || quit) {
            break;
        }
    }
}
