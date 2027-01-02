#include "sailing/SailingLoop.h"

#include <stdlib.h>
#include <string.h>

#include "audio/AudioControl.h"
#include "audio/AudioManager.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "core/Angles.h"
#include "core/FileStream.h"
#include "core/FrameTime.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/Challenge.h"
#include "game/CityQueries.h"
#include "game/CrewAllocation.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/MonthlyUpdate.h"
#include "game/SaveGame.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#include "platform/WinMain.h"
#include "quest/MapFeatures.h"
#include "quest/Missions.h"
#include "quest/TreasureMaps.h"
#include "quest/VillainQuests.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/Sky.h"
#include "render/Wake.h"
#include "render/Water.h"
#include "render/Widescreen.h"
#include "sailing/Dolphins.h"
#include "sailing/FleetAndLandmarks.h"
#include "sailing/LandingParty.h"
#include "sailing/MapCells.h"
#include "sailing/MapShips.h"
#include "sailing/MapShots.h"
#include "sailing/MoveShip.h"
#include "sailing/OverworldHud.h"
#include "sailing/SailingRender.h"
#include "sailing/SeaLife.h"
#include "sailing/ShipNavigation.h"
#include "sailing/WorldClock.h"
#include "scene/MaroonAndPrison.h"
#include "terrain/LandscapeConfig.h"
#include "town/TownGossip.h"
#include "ui/CareerScreen.h"
#include "ui/MessageBox.h"
#include "ui/PadGlyphs.h"
#ifdef PIRATES_PVP
#include "battle/ShipBattleCore.h"
#include "menu/PvpMenu.h"
#include "net/NetSession.h"
#endif

// g_nearestTownDistance is in these units of the rough distance (med units).
static const int s_sailingLandDistanceUnit = 20;
static const int s_sailingStreamingFrames = 10;
static const int s_sailingSettleFrames = 2;
// In the sailing screen's id while the landing party is ashore.
static const int s_sailingScreenLandingParty = SCREEN_DRAW_SHADOWS;

// The sailing master's card: offered this far (rough distance to the nearest city; 5 leagues each) out, again this
// many ticks later; once shown, not again for long.
static const int s_farOutDistance = 12;
static const int s_leaguesPerDistance = 5;
static const int s_courseOfferTicks = 250;
static const int s_courseOfferShownTicks = 99999;
static const int s_courseOfferNations = 5;  // Spanish .. pirate

void OfferCourseToNearestPorts()
{
    int tick = g_sailingFrameCount;
    g_lastSailingEventFrame = g_sailingFrameCount + s_courseOfferTicks;
    if (g_difficulty != DIF_Apprentice) {
        return;
    }
    int nearest = GetClosestCityEx(g_playerXPosLo, g_playerYPosLo, -1, ANY_DISTANCE, -1,
                                   CF_Invisible | CF_Inland);
    if (GetRoughDistanceToCity(nearest, 0) < s_farOutDistance || (g_gameFlags & GF_InLandingParty)) {
        return;
    }
    g_lastSailingEventFrame = tick + s_courseOfferShownTicks;
    g_textFormatter.SetText("We're far out to sea captain, shall I set a course for...\n");
    WordWrap(40, 0);
    int cities[s_courseOfferNations];
    int count = 0;
    for (int nation = 0; nation < s_courseOfferNations; nation++) {
        int city = GetClosestCity(g_playerXPosLo, g_playerYPosLo, 1 << nation, ANY_DISTANCE,
                                  CF_Invisible | CF_NoHarbour | CF_Inland);
        if (city != -1) {
            cities[count++] = city;
            g_textFormatter.AppendText(" @CITYNAME (@NATIONALITY, @NUM leagues away.)\n", g_cityNames[city],
                                 (int)g_cityStats[city].nation, GetRoughDistanceToCity(city, 0) * s_leaguesPerDistance);
        }
    }
    g_textFormatter.AppendText(" Quiet, I'm the captain!\n");
    int choice = ShowMessageBox(g_hudWidth / 4, g_hudHeight / 6 + 1, "snap", 0, MESSAGE_BOX_NO_TIMEOUT, NULL,
                                NULL, -1, false, false);
    if (choice >= 0 && choice < count) {
        g_ships[0].targetHeading = GetHeadingFromVector(g_cityStats[cities[choice]].xPosLo - g_playerXPosLo,
                                                        g_cityStats[cities[choice]].yPosLo - g_playerYPosLo);
    }
}

void PrepareSailing(signed char mode, bool screenPushed)
{
    WaitCursor waitCursor;
    int yMed = g_ships[0].yPosHi / HI_PER_MED;
    int yLo = yMed / MED_PER_LO;
    int xMed = g_ships[0].xPosHi / HI_PER_MED;
    int xLo = xMed / MED_PER_LO;
    g_shoreCooldown = 0;
    g_sailingSettleFrames = s_sailingSettleFrames;
    g_flagshipNearestCity = GetClosestCity(xLo, yLo, -1, ANY_DISTANCE,
                                     CF_Invisible | CF_NoHarbour | CF_Inland);
    int dy = yMed - g_cityStats[g_flagshipNearestCity].yPosLo * MED_PER_LO;
    int dx = xMed - g_cityStats[g_flagshipNearestCity].xPosLo * MED_PER_LO;
    g_nearestTownDistance = GetRoughDistanceFromComponents(dx, dy) / s_sailingLandDistanceUnit;
    g_playerXPosLo = xLo;
    g_playerYPosLo = yLo;
    g_pLandscapeManager->PrepareTerrains((g_gameFlags & GF_InLandingParty) != 0);
    if ((g_gameFlags & GF_InLandingParty) && mode >= 0) {
        int screenId;
        if (screenPushed) {
            PopScreenState();
            screenId = g_screenId;
        }
        StartLandingParty(false);
        if (screenPushed) {
            PushScreenState(screenId);
        }
    }
    if (!(g_gameFlags & GF_InLandingParty) && mode < 0) {
        EndLandingParty(false);
    }
    ResetStormPositions();
    g_pLandscapeManager->m_framesSinceStreaming = s_sailingStreamingFrames;
    g_pLandscapeManager->m_bForceStreaming = true;
    g_lastSailingEventFrame = g_sailingFrameCount;
    ReleaseShipModels();
    DestroyShipWakes();
    memset(g_mapShots, 0, sizeof(g_mapShots));
    g_mostRecentTopPirateDefeated = -1;
    RefreshMapQuestFeatures();
    for (int i = 0; i < CITY_COUNT; ++i) {
        char garrison = g_cityStats[i].garrisonLevel;
        if (garrison < 0) {
            garrison = 0;
        }
        g_cityStats[i].garrisonLevel = garrison;
    }
    for (int i = 0; i < SHIP_COUNT; ++i) {
        Ship* pShip = &g_ships[i];
        if (pShip->type != ST_None && (pShip->career == CAR_Privateer || pShip->career == CAR_Raider)) {
            pShip->startingCity = (short)GetCityNearShip(i);
        }
    }
    if (g_bEnableSound) {
        g_audioManager.Shutdown();
        g_audioManager.Init();
        StartSailingSounds();
        g_bSeaMusicPending = 0;
    }
}

void ReturnToSailingScreen(bool keepSounds)
{
    if (g_gameFlags & GF_InLandingParty) {
        PushScreenState(g_screenId | s_sailingScreenLandingParty);
    } else {
        PushScreenState(g_screenId & ~s_sailingScreenLandingParty);
    }
    if (!keepSounds) {
        StartSailingSounds();
    }
    LoadKeypadModels(KPL_Sailing);
}


// The career's start, by row nation (Spanish .. Dutch) + era * 4, era (year - 1600) / 20: the flagship's type, the
// crew, the cannons, the gold.
enum {
    START_ERA_FIRST_YEAR = 1600,
    START_ERA_YEARS = 20,
    START_NATIONS = 4,
    START_ROWS = 5 * START_NATIONS,
};
static const int s_startCityTries = 100;
static const int s_startCityMinPopulation = 5;
static const int s_startCityMinWealth = 50;
static const int s_startApprenticeGold = 500;
// A city whose garrison is at least this has a fort, and a bombardment aims at it.
static const int s_fortGarrisonLevel = 5;
// The flagship starts this far (med units) out of the start city's harbour.
static const int s_startHarbourDistance = 2000;
static const int s_startMorale = 2;
static const int s_startManeuverability = 4;
static const int s_startCameraZoom = 600;
// The world's first ticks before the first frame: ships spawned and moved.
static const int s_warmUpTicksApprentice = 10;
static const int s_warmUpTicks = 100;
static const int s_startFramesToSkip = 5;
static const int s_startDistDivisor = 4;

// A frame of the sailing screen lasts at least FRAME_MS; the loop sleeps in steps of this until it has.
static const int s_sailingIdleSleepMs = 2;
// The camera's zoom steps ('+' / '-').
static const int s_sailingZoomIn = -13;
static const int s_sailingZoomOut = 10;
// Firing on a town (Space): within this rough distance of the nearest city, again after s_bombardFrames.
static const int s_bombardRange = 5;
static const int s_bombardFrames = 15;
static const int s_bombardShotHeight = 50;
static const int s_bombardAnger = 5;
static const int s_bombardWealthDivisor = 40;
static const int s_bombardFavorChance = 3;
// The attack prompt: the nearest ship in view within this rough distance (med units), the others in view up to one
// map cell farther than the nearest; ships of the player's fleet are never offered.
static const int s_attackPromptRange = 150;
static const int s_attackPromptSpread = 1000000;
static const int s_attackPromptMaxShips = 32;
#ifdef PIRATES_PVP
// A peer's flagship as an attack candidate (the overworld attack): it is not a Ship -- it rides in STATUS -- so it
// joins the "which ship shall we attack" list under a sentinel index, which the choice handler recognises. With the
// mesh (Phase 4's scaling) every in-range peer gets its own sentinel, the peer's slot riding in it: the sentinel is
// s_pvpPeerCandidate - the slot (-2 - slot, slots 0..3), so no Ship index (0..) collides with one.
static const int s_pvpPeerCandidate = -2;
#endif
static const int s_changeFlagshipPromptFrames = 4;
// The view toggle ('v'): the fog of the close view, and the camera's near plane of each view.
static const int s_closeViewFogPercent = 40;
static const float s_closeViewNear = 250.0f;
static const float s_mapViewNear = 1000.0f;
static const float s_sailingViewFar = 25000.0f;
// The hull damage at which the flagship is lost.
static const int s_flagshipLostHull = 100;
static const int s_desertIslandWrapWidth = 36;
static const int s_desertIslandTimeOfDay = 1200;
// The sailing master's "far out to sea" card comes every (difficulty + 1) * this many sailing ticks without a port.
static const int s_sailingMasterTicks = 500;
// The click actions of g_hudClickAction.
static const int s_hudClickAttack = 1;
static const int s_hudClickFlagship = 4;

#ifdef PIRATES_PVP
// A fought PvP match's consequences (the options page's Multiplayer rows, menu/PvpMenu.h), from this side's
// outcome: the victor takes its fixed gold award -- paid on a win whether or not the ship-loss rule is on -- and
// with the rule on captures the peer's ship (the peer's type, nation and ship state, taken before the battle; the
// match clears its counterpart on the way out) behind the keep-or-not loot screen, as a single-player capture's;
// the loser's flagship is destroyed -- removed from the fleet with more than one ship, or the loser marooned (the
// winner a pirate) or imprisoned (the winner no pirate) with the last. Any other outcome (a draw, an undecided
// end) applies nothing. The session's switch (pvpEnabled) gates only arming attacks, so it is not read here: a
// match fought under the rules fights them out.
static void PvpApplyBattleConsequences(int outcome, int peerShipType, int peerNation, int peerUpgrades,
                                       int peerManeuverability, int peerCannons)
{
    bool shipLoss = false;
    int victorGold = 0;
    Pvp_GetRules(NULL, &shipLoss, &victorGold);
    bool won = outcome == SBO_SunkShip || outcome == SBO_PlayerCapturedShip || outcome == SBO_EnemySurrendered;
    bool lost = outcome == SBO_PlayerShipSunk || outcome == SBO_MaroonedOrImprisoned;
    if (won) {
        // The victor's fixed gold award (menu/PvpMenu.h's rule), paid on a win whether or not the ship-loss rule
        // is on.
        g_player.stock[GT_Gold] += victorGold;
        if (!shipLoss) {
            return;
        }
        int captured = CapturePvpShip(peerShipType, peerNation, peerUpgrades, peerManeuverability, peerCannons);
        // The cheer, queued as game/CityQueries.cpp's capture path queues it -- before the screen, so it sounds
        // over the keep-or-not when there is one. A fleet full: CapturePvpShip's boing, and the gold still paid.
        QueuePlaySound2D(S2D_Sailing_Cheer, -1, -1, -1, NULL, -1.0f, -1);
        if (captured >= 0) {
            // The crew and cargo fall where a single-player capture's do (game/CityQueries.cpp's capture path).
            UpdateCrewAndCargoAllocation(0, 1);
            // The keep-or-not screen, as a single-player capture's (battle/BattleCannon.cpp's after a won battle):
            // the peer's ship as the prize -- its upgrades and handling ride it, and the screen lists them -- with
            // its guns as the loot row and no cargo, the peer ship carrying none. The gold stands either way: it
            // was paid above, and the screen carries no gold of its own. Sinking the prize (the screen's other
            // choice) removes the ship; the mode is TM_Loot, the single-player captures' 1.
            int stock[GOOD_TYPE_COUNT] = {0};
            int prices[GOOD_TYPE_COUNT] = {0};
            stock[GT_Cannons] = peerCannons;
            ShowCapturedLootScreen(1, stock, prices, g_hudHeight / 8, -1, captured, true);
        }
    } else if (lost) {
        if (!shipLoss) {
            return;
        }
        if (g_player.nShips > 1) {
            // The flagship is destroyed, as the loop's own flagship-lost block does it.
            RemoveShipFromFleet(0);
            UpdateCrewAndCargoAllocation(0, 1);
            if (GetAvailableCargoSpace(true) < 0) {
                DumpExtraCargo();
            }
        } else if (peerNation >= NAT_Pirate) {
            // Marooned, as the loop's flagship-lost block does it: the island, the months, the election.
            g_textFormatter.SetText("Your ship is captured and you are put ashore on a deserted island. Many months "
                                    "pass before you are rescued by a passing pirate ship. ");
            g_textFormatter.AppendText("The men elect you as captain.\n");
            WordWrapToThreeLines(s_desertIslandWrapWidth);
            StartLandSounds(true);
            MaroonOnDesertIsland(-1);
            g_gameFlags |= GF_LostShipBattle;
            StartSeaSounds(true);
            SetTimeOfDay(s_desertIslandTimeOfDay);
            g_worldTimeOfDay = s_desertIslandTimeOfDay;
        } else {
            // Imprisoned, as game/CityQueries.cpp's SBO_MaroonedOrImprisoned does it: the closest port of the
            // winner's nation's, or any port's. The flagship stays -- the prison's release flow needs a ship, and
            // the single-player path never touches it either.
            int prison = GetClosestCity(g_playerXPosLo, g_playerYPosLo, 1 << peerNation, ANY_DISTANCE,
                                        CF_Unreachable);
            if (prison == -1) {
                prison = GetClosestCity(g_playerXPosLo, g_playerYPosLo, ALL_NATIONS, ANY_DISTANCE, CF_Unreachable);
            }
            g_textFormatter.SetText("Your ship is captured and you are locked away in the @CITYNAME prison.\n",
                                    g_cityNames[prison]);
            WordWrap(32, 0);
            LeaveSailingScreen(false);
            SpendTimeInPrison(prison);
            ReturnToSailingScreen(false);
        }
    }
}

// A peer's flagship is an attack candidate (the overworld attack): connected, in the overworld, and within the
// attack prompt's range -- the same rough-distance units as g_nearestShipDistance. A peer is not a Ship -- it rides
// in STATUS -- so the check stands apart from the nearest-ship search. With the mesh (Phase 4's scaling) it is any
// peer in peers[]: the blink (sailing/OverworldHud.cpp) shares the check, so the key lights exactly when pressing
// it would find a peer, and the prompt lists every peer in range.
bool pvp_peer_in_attack_range()
{
    NetView v;
    Net_GetView(&v);
    if (v.mode != NET_MODE_CONNECTED)
        return false;
    if (!v.pvpEnabled) {
        // The session's switch (the options page's Multiplayer rows): PvP off, no peer is a candidate. The prompt
        // gate and the blink both read this, so the key lights only while a peer could be picked.
        return false;
    }
    for (int i = 0; i < v.nPeers; i++) {
        const NetPeerView* p = &v.peers[i];
        if (p->where != NET_WHERE_OVERWORLD) {
            continue;
        }
        int dx = g_ships[0].xPosHi - p->xPosHi;
        int dy = g_ships[0].yPosHi - p->yPosHi;
        int rough = GetRoughDistanceFromComponents(dx, dy) * 2 / 1000 / 10 / g_mapViewScale;
        if (rough < s_attackPromptRange)
            return true;
    }
    return false;
}
#endif

static __forceinline int ShowSailingMessage()
{
    return ShowMessageBox(g_hudWidth / 4, g_hudHeight / 5 + 1, "snapall", 0, MESSAGE_BOX_NO_TIMEOUT, NULL,
                                 NULL, -1, false, false);
}

// The ships other than the flagship, without moving them; ashore, not the fleet's.
static __forceinline void DrawOtherMapShips()
{
    for (int i = 1; i < SHIP_COUNT; i++) {
        if (g_ships[i].type != ST_None && (!(g_gameFlags & GF_InLandingParty) || i >= g_player.nShips)) {
            DrawMapShip(i);
        }
    }
}

static __forceinline NiPoint3 FlagshipSoundPosition()
{
    return NiPoint3(g_ships[0].xPosHi * 0.001f, g_ships[0].yPosHi * 0.001f, 0.0f);
}

#ifdef PIRATES_MODERN
// A loaded Iron-man save made in a fight or in prison (game/Challenge.h): the fight is replayed through the game's own
// code (its decided scenes as they went, the one a close cut short lost), the prison resumed; then the career is
// saved without it. A town's fight replays the arrival at the town. Closed again meanwhile, the save stands.
static void ResolveIronManFight()
{
    IronManFight fight = g_ironManFight;
    g_bIronManResolving = true;
    BeginIronManReplay();
    switch (fight.kind) {
    case IMF_SeaBattle:
        DoShipBattle(fight.target);
        break;
    case IMF_TownAttack:
    case IMF_TownSneak:
        if (g_gameFlags & GF_InLandingParty) {
            EnterPortOverLand(fight.target);
        } else {
            EnterPortFromSea(fight.target);
        }
        break;
    case IMF_Hideout:
        ReplayIronManHideoutFight();
        break;
    case IMF_Prison:
        ResumeIronManPrison(fight.target, fight.stage);
        break;
    }
    g_bIronManResolving = false;
    if (!g_bQuitting) {
        memset(&g_ironManFight, 0, sizeof(g_ironManFight));
        SaveIronManCareer(false);
    }
}

// The sailing screen's frame (SailingLoop.h): its length in ticks, the whole ticks it crosses, and the fraction carried
// to the next frame.
static bool s_bInSailingFrame;
static double s_sailingFrameTicks;
static int s_sailingTicksCrossed;
static double s_sailingTickFraction;

static void BeginSailingFrame()
{
    // FrameTicks is 0 while GF_Paused (render/FrameRender.cpp passes it to UpdateInputLogTime).
    double ticks = FrameTicks(SAILING_TICK_MS);
    s_sailingFrameTicks = ticks;
    s_sailingTickFraction += ticks;
    s_sailingTicksCrossed = (int)s_sailingTickFraction;
    s_sailingTickFraction -= s_sailingTicksCrossed;
    s_bInSailingFrame = true;
}

static void EndSailingFrame()
{
    if (s_bInSailingFrame) {
        g_sailingFrameCount += s_sailingTicksCrossed;
        s_bInSailingFrame = false;
    }
}

static __forceinline bool UseSailingFrame()
{
    return s_bInSailingFrame && !(g_gameFlags & GF_PassingTime);
}

double SailingFrameTicks()
{
    return UseSailingFrame() ? s_sailingFrameTicks : 1.0;
}

int SailingTicksCrossed()
{
    return UseSailingFrame() ? s_sailingTicksCrossed : 1;
}

bool SailingTickDue(int period, int phase)
{
    int crossed = SailingTicksCrossed();
    for (int tick = 0; tick < crossed && tick < period; tick++) {
        if ((g_sailingFrameCount + tick + phase) % period == 0) {
            return true;
        }
    }
    return false;
}

double SailingTickClock()
{
    return g_sailingFrameCount + (s_bInSailingFrame ? s_sailingTicksCrossed : 0) + s_sailingTickFraction;
}

double SailingGameTickClock()
{
    if (!UseSailingFrame() || (g_gameFlags & GF_Paused)) {
        return g_elapsedGameTicks;
    }
    return g_elapsedGameTicks + s_sailingTickFraction * (int)(g_worldRate / 100);
}
#endif

void PlayCareer(int quickStart)
{
    WaitCursor waitCursor;
    g_bSeaMusicPending = 0;
    ReturnToSailingScreen(false);
    FlushInput();
    g_pLandscapeManager->m_framesSinceStreaming = s_sailingStreamingFrames;
    g_pLandscapeManager->m_bForceStreaming = true;
    memset(g_shipModelKinds, -1, sizeof(g_shipModelKinds));
    memset(g_shipModelOwners, -1, sizeof(g_shipModelOwners));
    memset(g_shipModels, 0, sizeof(g_shipModels));
    NextShipModelFrame();
    g_framesToSkip = s_startFramesToSkip;
    g_sailingFrameMs = 0;
    g_mapViewScale = s_startDistDivisor;
    g_bReseedStorm = 0;
    g_lastSailingEventFrame = 0;
    memset(g_mapShots, 0, sizeof(g_mapShots));

    rand();
    int city = -1;
    if (city < 0) {
        do {
            city = rand() % MAJOR_CITIES;
        } while (g_cityStats[city].nation == NAT_Spanish || g_cityStats[city].populationLevel < s_startCityMinPopulation
                 || (g_cityStats[city].flags & (CF_Invisible | CF_NoHarbour)));
    }
    InitializeGameData();
#ifdef PIRATES_MODERN
    // Iron-man is decided as the career starts (game/Challenge.h); a career loaded below takes its save's instead.
    StartIronManCareer();
#endif
    OnNewMonth();
    if (quickStart) {
        g_difficulty = DIF_Journeyman;
    } else {
        int tries = 0;
        do {
            do {
                city = rand() % MAJOR_CITIES;
            } while (g_cityStats[city].nation != g_cityStats[g_playersInitialCity].nation);
        } while (((g_cityStats[city].populationLevel < s_startCityMinPopulation
                   || g_cityStats[city].wealthLevel < s_startCityMinWealth)
                  && ++tries < s_startCityTries)
                 || (g_cityStats[city].flags & (CF_Invisible | CF_NoHarbour)));
    }

    int startStats[START_ROWS][4] = {
        {ST_Pinnace, 20, 8, 500}, {ST_Merchantman, 50, 12, 250}, {ST_Sloop, 40, 8, 100}, {ST_Fluyt, 20, 12, 1000},
        {ST_Pinnace, 20, 8, 500}, {ST_Brigantine, 40, 10, 10}, {ST_Barque, 40, 10, 100}, {ST_Brig, 50, 8, 10},
        {ST_MailRunner, 30, 8, 250}, {ST_Sloop, 40, 8, 100}, {ST_Pinnace, 20, 8, 500},
        {ST_Brigantine, 40, 10, 10},
        {ST_Sloop, 40, 8, 100}, {ST_Sloop, 40, 8, 100}, {ST_Sloop, 40, 8, 100}, {ST_Sloop, 40, 8, 100},
        {ST_FastGalleon, 50, 16, 10}, {ST_SloopOfWar, 50, 8, 10}, {ST_Brigantine, 50, 8, 10},
        {ST_SloopOfWar, 40, 10, 10},
    };
    int nation = g_cityStats[city].nation;
    int* start = startStats[nation + (g_eraStartYear - START_ERA_FIRST_YEAR) / START_ERA_YEARS * START_NATIONS];
    g_ships[0].type = (short)start[0];
    g_player.crew = start[1];
    g_ships[0].crewCount = (short)g_player.crew;
    g_player.stock[GT_Cannons] = start[2];
    g_ships[0].cannon = (short)g_player.stock[GT_Cannons];
    g_player.stock[GT_Gold] = start[3];
    if (g_difficulty == DIF_Apprentice) {
        g_player.stock[GT_Gold] += s_startApprenticeGold;
    }
    g_topPirates[0].goldPlundered = g_player.stock[GT_Gold];
    g_player.allegiance = (short)g_cityStats[city].nation;
    g_cameraZoom = s_startCameraZoom;
    g_playerXPosLo = g_cityStats[city].xPosLo;
    g_playerYPosLo = g_cityStats[city].yPosLo;
    OnNewMonth();
    if (g_cityStats[city].nation != NAT_Spanish) {
        nation = g_cityStats[city].nation;
        if (g_warPeace[nation * 8 + NAT_Spanish] != WP_War) {
            AddLogEvent(LE_WarDeclared, nation, 0, 0);
        }
        g_warPeace[NAT_Spanish * 8 + nation] = WP_War;
        g_warPeace[nation * 8 + NAT_Spanish] = WP_War;
    }
    int direction = g_cities[city].shipLaunchDirection;
    g_player.gameFlags = g_player.gameFlags | PGF_FullSails;
    g_ships[0].xPosHi =
        (g_dirToXOffset[direction] * s_startHarbourDistance + g_cityLocations[city].xPosMed) * HI_PER_MED;
    g_ships[0].yPosHi =
        (g_dirToYOffset[direction] * s_startHarbourDistance + g_cityLocations[city].yPosMed) * HI_PER_MED;
    g_ships[0].heading = DirectionToHeading(direction) + ANGLE_HALF_TURN + 5;
    g_ships[0].crewCount = (short)g_player.crew;
    g_playerXPosLo = g_cityStats[city].xPosLo;
    g_playerYPosLo = g_cityStats[city].yPosLo;
    g_player.morale = s_startMorale;
    g_ships[0].cannon = (short)g_player.stock[GT_Cannons];
    g_ships[0].maneuverability = s_startManeuverability;
    g_smoothedFlagshipHeading = g_ships[0].heading;
    ResetStormPositions();
    g_player.bankedGold = 0;
    while (g_sailingFrameCount < (g_difficulty != DIF_Apprentice ? s_warmUpTicks : s_warmUpTicksApprentice)) {
        SpawnCareerShip(-1, CAR_NothingSpecial, -1);
        SpawnCareerShip(-1, CAR_NothingSpecial, -1);
        UpdateWorldShips();
        g_sailingFrameCount++;
    }
    g_pWater->Show();
    if (g_commandLineSaveFile.Length() != 0) {
        unsigned int flags = g_gameFlags;
        LoadSavedGame(NULL, g_commandLineSaveFile.m_chars, 0, true, NULL);
        g_commandLineSaveFile.Clear();
        PrepareSailing((signed char)flags, false);
#ifdef PIRATES_PVP
        // The save load set g_difficulty (the save's difficulty); tell the session so WELCOME carries it to the
        // guest. The host's flow (MainMenu.cpp MMA_PvpHost) also calls this, but the save might load here (e.g.
        // a command-line save), so setting it here too ensures the session always knows the host's difficulty.
        Net_CmdSetDifficulty(g_difficulty);
        // The load also set the character (g_playerName, g_player): hand it to the session here, after the load.
        // The menu's PvpSyncIdentity (MainMenu.cpp's host and join cases) ran before this deferred load, with the
        // pre-load character, so without this the session would keep that stale identity; STATUS and any guest's
        // WELCOME from here on carry the save's name, nation and model.
        PvpSyncIdentity();
#endif
    }
    waitCursor.Restore();
    g_framesToSkip++;
#ifdef PIRATES_MODERN
    g_bIronManSailing = true;
#endif

    do {
#ifdef PIRATES_MODERN
        // A loaded Iron-man save made as a fight started: the fight is lost first (also after a load in the game).
        if (g_bIronManCareer && g_ironManFight.kind != IMF_None && !g_bIronManResolving) {
            ResolveIronManFight();
        }
#endif
#ifdef PIRATES_MODERN
        BeginSailingFrame();
        int ticksCrossed = s_sailingTicksCrossed;
#else
        int frameStart = (int)GetElapsedTimeMs();
#endif
        g_clickRegionCount = 0;
        OverworldHudDraw();
        if (g_sailingSettleFrames != 0) {
            DrawOtherMapShips();
            g_sailingSettleFrames--;
        } else {
            MoveShip(0);
            if (g_bQuitting) {
#ifdef PIRATES_MODERN
                EndSailingFrame();
#endif
                break;
            }
            UpdateWorldShips();
            if (!g_bDrawingBattleMap) {
                UpdateDolphins();
            }
        }
        if (g_gameFlags & GF_Paused) {
            DrawOtherMapShips();
            g_textFormatter.SetText("Paused");
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, g_hudHeight / 2 - 12, g_hudTextSize,
                        0xff000000, HUD_ALIGN_CENTRED, -1, 0);
        } else {
            UpdateMapShots();
        }
        if (g_gameFlags & GF_DebugMode) {
            g_textFormatter.SetText("time: @NUM ms", g_sailingFrameMs);
            DrawHudText(NULL, g_strBuffer, 4, 4, g_hudTextSize, (unsigned int)-1, HUD_ALIGN_LEFT, -1, 0);
        }
#ifdef PIRATES_PVP
        // Phase 3 overworld presence (docs/features/multiplayer.md): feed the session the flagship's position, ship
        // type and heading as we sail, so STATUS carries them to the peer and the peer's map can draw our flagship
        // sailing -- and, since version 11, its ship state (upgrades, handling, guns), so a peer that captures us
        // takes a ship carrying what we sailed with. Net_SetWhere marks this side as in the overworld. The session
        // sends only while a peer is connected, and the peer acts on it only while its where says
        // NET_WHERE_OVERWORLD, so a solo sail just stores them; Net_SetPresence is a plain store, so feeding it
        // every frame keeps the value fresh with no extra traffic.
        // (Drawing the peer's flagship on this map is the overworld render -- the next Phase 3 piece.)
        Net_SetPresence(g_ships[0].xPosHi, g_ships[0].yPosHi, g_ships[0].type, g_ships[0].heading,
                        g_ships[0].upgrades, g_ships[0].maneuverability, g_ships[0].cannon);
        // The plunder stat (version 13), for the peer's top pirates' list: the same number this side's list shows
        // for itself (g_topPirates[0].goldPlundered), fed every frame as the presence is.
        Net_SetPlunder(g_topPirates[0].goldPlundered);
        // The chosen flag and sail emblem (version 13): the bare file names the sails-and-flags page picked
        // (Config.ini's picks, as g_customFlagName/g_customSailName hold them), fed every frame so a change made
        // mid-session rides the next STATUS out. The names ride the wire, the textures stay on each install -- a
        // peer whose file this machine lacks draws the pirate default (sailing/FleetAndLandmarks.cpp).
        Net_SetSkin(g_customFlagName.m_chars, g_customSailName.m_chars);
        Net_SetWhere(NET_WHERE_OVERWORLD);
        // The guest adopts the host's difficulty: WELCOME carries it, and the guest applies it here so the world and
        // any battles it arms run at the host's difficulty. Checked every frame; idempotent once applied.
        {
            NetView dv;
            Net_GetView(&dv);
            if (!dv.isHost && dv.peerPresent && dv.hostDifficulty > 0 && dv.hostDifficulty != g_difficulty) {
                g_difficulty = dv.hostDifficulty;
            }
            // A net event -- a peer joined or left, the connection was lost, no answer from the host: the session
            // keeps the last notable one in the view's status. Show it as the overworld notice when it changes, so
            // a drop is never silent (the field report: a peer's machine slept, the session timed it out, and the
            // player saw nothing). The status persists until the next event, so one that happened away from the
            // helm (in a port, a battle) shows the next time this side sails.
            static char s_lastNetStatus[sizeof dv.status];
            static int s_netStatusSeen;
            if (!s_netStatusSeen || strcmp(s_lastNetStatus, dv.status) != 0) {
                strcpy(s_lastNetStatus, dv.status);
                s_netStatusSeen = 1;
                if (dv.status[0] != 0) {
                    strncpy(g_noticeText, dv.status, sizeof(g_noticeText) - 1);
                    g_noticeText[sizeof(g_noticeText) - 1] = '\0';
                    g_transientMessageLife = 100;
                }
            }
        }
        // to see whether the peer is in the overworld and whether the two flagships drift apart over the sail.
        if ((g_sailingFrameCount % 60) == 0) {
            NetView tv;
            Net_GetView(&tv);
            int rough = GetRoughDistanceFromComponents(g_ships[0].xPosHi - tv.peerXPosHi,
                                                       g_ships[0].yPosHi - tv.peerYPosHi)
                        * 2 / 1000 / 10 / g_mapViewScale;
        }
        // The overworld attack (Phase 4's first step): the defending side is pulled into the match the peer armed --
        // no prompt, the peer chose this side's flagship. A new id this side has not fought (Net_GetArmedId filters
        // the spent one): run it under the match's own seed and difficulty. DoPvpBattle notes the match and disarms
        // on the way out, so the next poll only acts on a new attack. Held while paused or ashore -- the pull-in is
        // a sea battle, and the match stays armed until this side is back at the helm.
        if (!(g_gameFlags & (GF_Paused | GF_InLandingParty))) {
            unsigned int armedId = Net_GetArmedId();
            if (armedId != 0) {
                int seed = 0, difficulty = 0, mirror = 0;
                Net_GetArmedMatch(&seed, &difficulty, &mirror);
                // The attacker's ship type, nation and ship state, before the battle (DoPvpBattle clears the
                // counterpart on the way out): the peer whose armed id this is.
                int peerShipType = 0, peerNation = NAT_Pirate;
                int peerUpgrades = 0, peerManeuverability = 0, peerCannons = 0;
                NetView av;
                Net_GetView(&av);
                for (int pi = 0; pi < av.nPeers; pi++) {
                    if (av.peers[pi].armed.id == armedId) {
                        peerShipType = av.peers[pi].shipType;
                        peerNation = av.peers[pi].flag;
                        peerUpgrades = av.peers[pi].shipUpgrades;
                        peerManeuverability = av.peers[pi].shipManeuverability;
                        peerCannons = av.peers[pi].shipCannons;
                        break;
                    }
                }
                DoPvpBattle(armedId, seed, difficulty);
                PvpApplyBattleConsequences(g_shipBattleOutcome, peerShipType, peerNation, peerUpgrades,
                                           peerManeuverability, peerCannons);
                if (g_lastSailingEventFrame < g_sailingFrameCount) {
                    g_lastSailingEventFrame = g_sailingFrameCount;
                }
                g_transientMessageLife = 0;
                memset(g_mapShots, 0, sizeof(g_mapShots));
            }
        }
#endif
        UpdateSeaLife(&g_unusedSeaLifeArg);
#ifdef PIRATES_MODERN
        // The camera and the flagship are placed before the frame is drawn, not after: the original drew them as the
        // last frame placed them, a step behind the other ships (moved and drawn above). At its fixed step that was the
        // same offset every frame; on the frame's time it is a frame's time, and the other ships shook against the
        // flagship and the camera as the frames' lengths varied.
        if (g_gameFlags & GF_InLandingParty) {
            SailingRender(g_landingParty.xPosHi[0] / HI_PER_MED, g_landingParty.yPosHi[0] / HI_PER_MED, NULL, true);
        } else {
            SailingRender(g_ships[0].xPosHi / HI_PER_MED, g_ships[0].yPosHi / HI_PER_MED, NULL, true);
        }
        RenderFrame(false, 0.0f, NULL);
#else
        RenderFrame(false, 0.0f, NULL);
        if (g_gameFlags & GF_InLandingParty) {
            SailingRender(g_landingParty.xPosHi[0] / HI_PER_MED, g_landingParty.yPosHi[0] / HI_PER_MED, NULL, true);
        } else {
            SailingRender(g_ships[0].xPosHi / HI_PER_MED, g_ships[0].yPosHi / HI_PER_MED, NULL, true);
        }
#endif
#ifdef PIRATES_MODERN
        // The countdowns are in ticks: by the ticks the frame crosses, done when they reach 0.
        if (g_mostRecentTopPirateDefeated >= 0 && ticksCrossed != 0
            && (g_mostRecentTopPirateDefeatedCountdown -= ticksCrossed) <= 0) {
            g_mostRecentTopPirateDefeatedCountdown = 0;
#else
        if (g_mostRecentTopPirateDefeated >= 0 && --g_mostRecentTopPirateDefeatedCountdown == 0) {
#endif
            ShowDefeatedTopPirateAnimation(g_mostRecentTopPirateDefeated);
            g_mostRecentTopPirateDefeated = -1;
        }
#ifdef PIRATES_MODERN
        if (g_pendingMessageDelay > 0 && (g_pendingMessageDelay -= ticksCrossed) <= 0) {
            g_pendingMessageDelay = 0;
#else
        if (g_pendingMessageDelay > 0 && --g_pendingMessageDelay == 0) {
#endif
            strcpy(g_strBuffer, g_pendingMessage.m_chars);
            ShowSailingMessage();
            g_framesToSkip++;
            g_pendingMessage.Clear();
        }
        if (!(g_hintFlags & HF_GaveFameHint) && g_difficulty == DIF_Apprentice && g_shoreCooldown <= 0
            && g_sailingSettleFrames == 0 && GetFamePoints() > 0) {
            g_pendingScreenFlash = 0.0f;
            g_textFormatter.SetText(
                "Congratulations, you have earned your first fame point! You collect points for...\n"
                "- plundering gold, \n- receiving promotions, \n- defeating notorious pirates, \n"
                "- finding buried treasures, \n- romancing governor's daughters, \n- rescuing your lost relatives, \n"
                "- discovering lost cities, \n- and defeating the evil Marquis de la Montalban!\n");
            WordWrap(40, 0);
            ShowSailingMessage();
            g_framesToSkip++;
            g_hintFlags |= HF_GaveFameHint;
        }
#ifdef PIRATES_MODERN
        // Whole ms for the debug line only: the world moves on SailingFrameTicks.
        g_sailingFrameMs = (int)g_elapsedScaledInputLogTimeMs;
#else
        g_sailingFrameMs = g_elapsedScaledInputLogTimeMs;
#endif
#ifdef PIRATES_MODERN
        // No wait: a frame lasts as long as it takes (render/FramePacing.h's limit) and the world moves by its time.
        EndSailingFrame();
#else
        while ((int)(GetElapsedTimeMs() - frameStart) < FRAME_MS) {
            Sleep(s_sailingIdleSleepMs);
        }
#endif

        int key = GetInput("Sail");
#ifdef PIRATES_MODERN
        // An Iron-man career's window close between frames, where the options page's Quit saves, is that Quit.
        if (SaveIronManCareerOnClose()) {
            break;
        }
#endif
        if (key >= INPUT_KEY_REGION + KEYPAD_REGION_KEY && key <= INPUT_KEY_REGION + KEYPAD_REGION_AREA) {
            switch (key) {
            case INPUT_KEY_REGION + KEYPAD_REGION_KEY + 0:
                key = INPUT_KEY_VIRTUAL + VK_HOME;
                break;
            case INPUT_KEY_REGION + KEYPAD_REGION_KEY + 1:
                key = INPUT_KEY_VIRTUAL + VK_UP;
                break;
            case INPUT_KEY_REGION + KEYPAD_REGION_KEY + 2:
                key = INPUT_KEY_VIRTUAL + VK_PRIOR;
                break;
            case INPUT_KEY_REGION + KEYPAD_REGION_KEY + 3:
                key = INPUT_KEY_VIRTUAL + VK_LEFT;
                break;
            case INPUT_KEY_REGION + KEYPAD_REGION_KEY + 4:
                key = INPUT_KEY_VIRTUAL + VK_CLEAR;
                break;
            case INPUT_KEY_REGION + KEYPAD_REGION_KEY + 5:
                key = INPUT_KEY_VIRTUAL + VK_RIGHT;
                break;
            case INPUT_KEY_REGION + KEYPAD_REGION_KEY + 6:
                key = INPUT_KEY_VIRTUAL + VK_END;
                break;
            case INPUT_KEY_REGION + KEYPAD_REGION_KEY + 7:
                key = INPUT_KEY_VIRTUAL + VK_DOWN;
                break;
            case INPUT_KEY_REGION + KEYPAD_REGION_KEY + 8:
                key = INPUT_KEY_VIRTUAL + VK_NEXT;
                break;
            }
            g_clickButton = CB_None;
            goto noKey;
        }
        if (g_clickButton != CB_Left) {
            goto rightClick;
        }
        if (g_hudHoverId == HUD_HOVER_NONE) {
            if (g_hudClickAction == s_hudClickAttack) {
                key = 'a';
            } else if (g_hudClickAction == s_hudClickFlagship) {
                MakeFlagship(g_hudClickShip);
                UpdateCrewAndCargoAllocation(0, 1);
                goto rightClick;
            }
            if (g_gameFlags & GF_Paused) {
                goto noKey;
            }
            int x;
            int y;
            int z;
            if (ScreenToWorld(g_clickX, g_clickY, &x, &y, &z)) {
                if ((g_gameFlags & GF_InLandingParty) && !(g_gameFlags & GF_Paused)) {
                    g_landingParty.heading[0] = GetHeadingFromVector(x - g_landingParty.xPosHi[0] / HI_PER_MED,
                                                                     y - g_landingParty.yPosHi[0] / HI_PER_MED);
                    g_landingParty.destXPosHi[0] = x * HI_PER_MED;
                    g_landingParty.destYPosHi[0] = y * HI_PER_MED;
                    g_landingPartyDestDistance = -1;
                } else {
                    g_ships[0].targetHeading =
                        GetHeadingFromVector(x - g_ships[0].xPosHi / HI_PER_MED, y - g_ships[0].yPosHi / HI_PER_MED);
                    if (!(g_hintFlags & HF_GaveKeypadHint) && g_difficulty == DIF_Apprentice) {
                        g_textFormatter.SetText("We recommend using the keypad to sail your ship unless you are playing on "
                                          "a laptop computer. ");
                        g_textFormatter.AppendText(
                            "Refer to the keypad layout in the lower right corner of the screen.\n");
                        WordWrap(40, 0);
                        ShowSailingMessage();
                        g_hintFlags |= HF_GaveKeypadHint;
                    }
                }
            }
            goto rightClick;
        }
        switch (g_hudHoverId) {
        case HUD_HOVER_FLEET:
            QueuePlayOrResume2D(&g_menuSelectSound, S2D_Generic_IFButtonClick, -1, -1, -1, -1.0f, -1);
            key = INPUT_KEY_VIRTUAL + VK_F2;
            goto rightClick;
        case HUD_HOVER_PEDIA:
            QueuePlayOrResume2D(&g_menuSelectSound, S2D_Generic_IFButtonClick, -1, -1, -1, -1.0f, -1);
            key = INPUT_KEY_VIRTUAL + VK_F8;
            goto rightClick;
        case HUD_HOVER_PLAYER:
            QueuePlayOrResume2D(&g_menuSelectSound, S2D_Generic_IFButtonClick, -1, -1, -1, -1.0f, -1);
            key = INPUT_KEY_VIRTUAL + VK_F3;
            goto rightClick;
        case KEYPAD_HOVER_KEY + 0:
            key = INPUT_KEY_VIRTUAL + VK_HOME;
            goto keyRead;
        case KEYPAD_HOVER_KEY + 1:
            key = INPUT_KEY_VIRTUAL + VK_UP;
            goto keyRead;
        case KEYPAD_HOVER_KEY + 2:
            key = INPUT_KEY_VIRTUAL + VK_PRIOR;
            goto keyRead;
        case KEYPAD_HOVER_KEY + 3:
            key = INPUT_KEY_VIRTUAL + VK_LEFT;
            goto keyRead;
        case KEYPAD_HOVER_KEY + 4:
            key = INPUT_KEY_VIRTUAL + VK_CLEAR;
            goto keyRead;
        case KEYPAD_HOVER_KEY + 5:
            key = INPUT_KEY_VIRTUAL + VK_RIGHT;
            goto keyRead;
        case KEYPAD_HOVER_KEY + 6:
            key = INPUT_KEY_VIRTUAL + VK_END;
            goto keyRead;
        case KEYPAD_HOVER_KEY + 7:
            key = INPUT_KEY_VIRTUAL + VK_DOWN;
            goto keyRead;
        case KEYPAD_HOVER_KEY + 8:
            key = INPUT_KEY_VIRTUAL + VK_NEXT;
            goto keyRead;
        }
#ifdef PIRATES_MODERN
        // A quest icon opens the Quests tab on its quest (D53), where the others are a flip away; the original showed
        // the map or the villain's summary as a screen of its own.
        if (g_hudHoverId >= HUD_HOVER_QUEST && g_hudHoverId < HUD_HOVER_END) {
            int zoom = g_zoomLevel;
            g_pPauseMenu->m_treasureMap = g_hudHoverId < HUD_HOVER_VILLAIN
                                              ? g_hudHoverId - HUD_HOVER_QUEST
                                              : GetQuestEntryForVillainQuest(g_hudHoverId - HUD_HOVER_VILLAIN);
            g_pPauseMenu->Run(PMP_TreasureMaps, true, true, true);
            g_zoomLevel = zoom;
            g_framesToSkip = 1;
        }
#else
        if (g_hudHoverId >= HUD_HOVER_QUEST && g_hudHoverId < HUD_HOVER_VILLAIN) {
            GiveMapPiece((eMapQuestType)(g_hudHoverId - HUD_HOVER_QUEST), g_playerXPosLo, g_playerYPosLo, 0, false);
            g_framesToSkip = 1;
        }
        if (g_hudHoverId >= HUD_HOVER_VILLAIN && g_hudHoverId < HUD_HOVER_END) {
            ShowVillainQuestSummary(g_hudHoverId - HUD_HOVER_VILLAIN);
            g_framesToSkip = 1;
        }
#endif
    rightClick:
        if (g_clickButton == CB_Right) {
            g_gameFlags ^= GF_Spyglass;
        }
    noKey:
#ifdef PIRATES_MODERN
        if (key == 0 && g_attackPromptDelay > 0 && (g_attackPromptDelay -= ticksCrossed) <= 0) {
            g_attackPromptDelay = 0;
#else
        if (key == 0 && g_attackPromptDelay > 0 && --g_attackPromptDelay == 0) {
#endif
            key = 'a';
        }
    keyRead:
#ifdef PIRATES_MODERN
        if (g_bombardCooldown > 0) {
            g_bombardCooldown = g_bombardCooldown > ticksCrossed ? g_bombardCooldown - ticksCrossed : 0;
        }
#else
        if (g_bombardCooldown != 0) {
            g_bombardCooldown--;
        }
#endif
        const char* saveName;
        unsigned int flagsBeforeLoad;
        switch (key) {
        case '\t':
            if (!(g_gameFlags & GF_Paused) && g_player.nShips > 1 && g_player.nShips <= FLEET_SIZE) {
                MakeFlagship(1);
                UpdateCrewAndCargoAllocation(0, 1);
            }
            break;
        case '\x1b':
            {
                int zoom = g_zoomLevel;
                g_pPauseMenu->Run(PMP_Options, true, true, true);
                g_zoomLevel = zoom;
            }
            break;
#ifdef PIRATES_MODERN
        case INPUT_KEY_GAMEPAD + GPAD_B:
            // The pad's B: the Quests tab on the quest looked at last (D53), or a notice when there is none.
            if (HasAnyQuest()) {
                int zoom = g_zoomLevel;
                g_pPauseMenu->Run(PMP_TreasureMaps, true, true, true);
                g_zoomLevel = zoom;
            } else {
                g_textFormatter.SetText("No current quests.");
                ShowTransientPopupMessage();
            }
            break;
#endif
        case ' ':
            if (g_gameFlags & GF_Paused) {
                break;
            }
            if (g_gameFlags & GF_InLandingParty) {
                g_landingParty.destXPosHi[0] = 0;
            } else if (g_bombardCooldown == 0) {
                g_bombardCooldown = s_bombardFrames;
                int target = GetClosestCity(g_playerXPosLo, g_playerYPosLo, -1, ANY_DISTANCE,
                                            CF_Invisible | CF_NoHarbour | CF_Inland);
                if (GetRoughDistanceToCity(target, 0) <= s_bombardRange && g_player.stock[GT_Cannons] != 0) {
                    int x = g_ships[0].xPosHi / HI_PER_MED;
                    int y = g_ships[0].yPosHi / HI_PER_MED;
                    int spread = (rand() % 11 - 5) * g_shipTypes[g_ships[0].type].size * 10;
                    x += SafeGetAxisAlignedDistance(g_ships[0].heading, spread);
                    y += SafeGetAxisAlignedDistance(g_ships[0].heading + ANGLE_QUARTER_TURN, spread);
                    int targetX;
                    int targetY;
                    if (g_cityStats[target].garrisonLevel >= s_fortGarrisonLevel) {
                        targetX = g_cities[target].fortXPosMed;
                        targetY = g_cities[target].fortYPosMed;
                    } else {
                        targetX = g_cityLocations[target].xPosMed;
                        targetY = g_cityLocations[target].yPosMed;
                    }
                    FireMapShot(s_bombardShotHeight, x, y, (x + targetX * 5) / 6, (y + targetY * 5) / 6, -1, 1,
                                (short)target, true);
                    g_cities[target].angerAtPlayer += s_bombardAnger;
                    g_cityStats[target].wealthLevel -= g_cityStats[target].wealthLevel / s_bombardWealthDivisor;
                    if (rand() % s_bombardFavorChance == 0) {
                        g_cities[target].playerFavor--;
                    }
                }
            }
            break;
        case '+':
        case '=':
#ifdef PIRATES_MODERN
            // Not past where the camera stops (sailing/SailingRender.h's CanStepSeaZoom): the levels beyond showed
            // nothing and had to be zoomed back through.
            if (!CanStepSeaZoom(-1)) {
                break;
            }
#endif
            g_zoomLevel--;
            if (g_zoomLevel < s_sailingZoomIn) {
                g_zoomLevel = s_sailingZoomIn;
            }
            break;
        case '-':
#ifdef PIRATES_MODERN
            if (!CanStepSeaZoom(1)) {
                break;
            }
#endif
            g_zoomLevel++;
            if (g_zoomLevel > s_sailingZoomOut) {
                g_zoomLevel = s_sailingZoomOut;
            }
            break;
        case 'A':
            saveName = "arrival";
            goto loadSave;
        case 'L':
            saveName = "quick";
        loadSave:
#ifdef PIRATES_MODERN
            // Iron-man: no loading in the game.
            if (g_bIronManCareer) {
                break;
            }
#endif
            flagsBeforeLoad = g_gameFlags;
            g_textFormatter.SetText(saveName);
            if (LoadSavedGame(NULL, g_strBuffer, 0, true, NULL)) {
                PrepareSailing((signed char)flagsBeforeLoad, false);
#ifdef PIRATES_PVP
                // A load in the game set a different character: hand it to the session, as the deferred load and
                // the pause-menu load do, so STATUS carries the new save's identity.
                PvpSyncIdentity();
#endif
            }
            break;
        case 'S':
#ifdef PIRATES_MODERN
            // Iron-man: no saving in the game.
            if (g_bIronManCareer) {
                break;
            }
#endif
            g_textFormatter.SetText("quick");
            SaveGame(g_strBuffer, NULL, true);
            break;
        case 'P':
        case INPUT_KEY_VIRTUAL + VK_PAUSE:
        case INPUT_KEY_VIRTUAL + VK_HOME:
            g_gameFlags ^= GF_Paused;
            if (g_gameFlags & GF_Paused) {
                g_audioManager.Pause(true, true);
            } else {
                g_audioManager.Resume(true);
            }
            break;
        case INPUT_KEY_VIRTUAL + VK_CLEAR:
            if (g_gameFlags & GF_InLandingParty) {
                goto returnToShip;
            }
            // fall through: at sea it is the attack key
        case 'a':
            if (g_gameFlags & GF_Paused) {
                break;
            }
            if (g_lastSailingEventFrame < g_sailingFrameCount) {
                g_lastSailingEventFrame = g_sailingFrameCount;
            }
            if ((g_nearestShipDistance < s_attackPromptRange && (g_ships[g_nearestShip].flags & SF_InView)
#ifdef PIRATES_PVP
                 || pvp_peer_in_attack_range()
#endif
                )
                && !(g_gameFlags & GF_InLandingParty)) {
                int candidates[s_attackPromptMaxShips];
                int count = 0;
                // The nearest ship is offered only while one is truly in view and in range -- the gate may have been
                // opened by the peer alone, and g_nearestShip rides the nearest-ship search.
                bool shipPrompt = g_nearestShipDistance < s_attackPromptRange
                                  && (g_ships[g_nearestShip].flags & SF_InView);
#ifdef PIRATES_PVP
                NetView peerView;
                Net_GetView(&peerView);
#endif
                if (shipPrompt) {
                    int nearest = GetRoughDistanceFromComponents(g_ships[0].xPosHi - g_ships[g_nearestShip].xPosHi,
                                                                 g_ships[0].yPosHi - g_ships[g_nearestShip].yPosHi);
                    for (int i = FLEET_SIZE; i < SHIP_COUNT; i++) {
                        if (IsShipApproachable(i)
                            && (GetRoughDistanceFromComponents(g_ships[i].xPosHi - g_ships[0].xPosHi,
                                                               g_ships[i].yPosHi - g_ships[0].yPosHi)
                                    < nearest + s_attackPromptSpread
                                || i == g_nearestShip)) {
#ifdef PIRATES_BUGFIX
                            // The list has room for s_attackPromptMaxShips; the original writes past it.
                            if (count == s_attackPromptMaxShips) {
                                break;
                            }
#endif
                            candidates[count++] = i;
                        }
                    }
                }
#ifdef PIRATES_PVP
                // Each peer's flagship joins the list (the mesh's N-player reading: every peer in the overworld and
                // in range gets its own sentinel, the peer's slot riding in it; it is not a Ship). The per-peer gate
                // is the check pvp_peer_in_attack_range runs -- the one the blink shares -- including the session's
                // switch: PvP off, no peer joins the list.
                for (int pi = 0; peerView.pvpEnabled && pi < peerView.nPeers && count < s_attackPromptMaxShips;
                     pi++) {
                    const NetPeerView* p = &peerView.peers[pi];
                    if (p->where != NET_WHERE_OVERWORLD)
                        continue;
                    int rough = GetRoughDistanceFromComponents(g_ships[0].xPosHi - p->xPosHi,
                                                               g_ships[0].yPosHi - p->yPosHi)
                                * 2 / 1000 / 10 / g_mapViewScale;
                    if (rough < s_attackPromptRange)
                        candidates[count++] = s_pvpPeerCandidate - p->slot;
                }
#endif
                if (count >= 1) {
                    int cannons = g_player.stock[GT_Cannons];
                    if (cannons < 0) {
                        cannons = 0;
                    }
                    if (cannons > g_shipTypes[g_ships[0].type].maxCannons) {
                        cannons = g_shipTypes[g_ships[0].type].maxCannons;
                    }
                    g_ships[0].cannon = (short)cannons;
                    g_textFormatter.SetText("Which ship shall we attack with our flagship\n'@SHIPNAME'? "
                                      "(@SHIPTYPE, @NUM guns/@NUM men)\n",
                                      g_playerShipNames[0], (int)g_ships[0].type, (int)g_ships[0].cannon,
                                      (int)g_ships[0].crewCount);
                    for (int j = 0; j < count; j++) {
                        int i = candidates[j];
#ifdef PIRATES_PVP
                        if (i <= s_pvpPeerCandidate) {
                            // A peer's flagship: not a Ship, so no GetShipName -- its name, nation and ship type ride
                            // STATUS (the sentinel's slot says which peer). It takes the same global the AI path
                            // fills (so the platform-conditional va_arg ABI of @SHIPNAME stays identical), gender 0
                            // and plural 0 as the DC precedent sets, and marks itself.
                            int slot = s_pvpPeerCandidate - i;
                            const NetPeerView* p = NULL;
                            for (int pi = 0; pi < peerView.nPeers; pi++) {
                                if (peerView.peers[pi].slot == slot) {
                                    p = &peerView.peers[pi];
                                    break;
                                }
                            }
                            if (p == NULL)
                                continue; // the peer went between the list and the draw
                            g_sTmpShipName.text = p->name;
                            g_sTmpShipName.gender = 0;
                            g_sTmpShipName.plural = 0;
                            g_textFormatter.AppendText(" @NATIONALITY @SHIPTYPE '@SHIPNAME' (peer)\n",
                                                 (int)p->flag, (int)p->shipType, g_sTmpShipName);
                            continue;
                        }
#endif
                        GetShipName(i);
                        g_textFormatter.AppendText(" @NATIONALITY @SHIPTYPE '@SHIPNAME'", (int)g_ships[i].nation,
                                             (int)g_ships[i].type, g_sTmpShipName);
                        if (g_ships[i].missionIndex > 0) {
                            strcat(g_strBuffer, " (");
                            AppendShipMissionDescription(g_ships[i].missionIndex);
                            strcat(g_strBuffer, ")\n");
                        } else if (g_ships[i].career == CAR_Escort) {
                            g_textFormatter.AppendText(" (Escort)\n");
                        } else {
                            g_textFormatter.AppendText(" (@NUM guns/@NUM men)\n", (int)g_ships[i].cannon,
                                                 (int)g_ships[i].crewCount);
                        }
                        g_ships[i].flags = g_ships[i].flags | SF_AttackOffered;
                    }
                    if (g_player.nShips > 1) {
                        g_textFormatter.AppendText(" Change flagship\n");
                    }
                    g_textFormatter.AppendText(" Don't attack\n");
                    DestroyShipWakes();
                    int choice = ShowMessageBox(g_hudWidth / 6, g_hudHeight / 16 + 1, "snap", 0,
                                                       MESSAGE_BOX_NO_TIMEOUT, NULL, NULL, -1, false, false);
                    if (choice != -1) {
                        if (choice < count) {
#ifdef PIRATES_PVP
                            if (candidates[choice] <= s_pvpPeerCandidate) {
                                // The overworld attack: arm a match with the picked peer -- the seed off the clock
                                // and this side's difficulty (the world's; no per-attack prompt) -- then run the
                                // match under the id it gets back, as the lobby's Start Battle does. The peer's slot
                                // rides the arm (the session runs the battle's packets to it; the peer's own STATUS
                                // corrects the counterpart as it arrives). The peer's loop (its sailing poll) picks
                                // the same id up from STATUS and runs it too; DoPvpBattle notes the match and
                                // disarms on the way out. A 0 id (the peer went between the prompt and the pick)
                                // fights nothing.
                                int slot = s_pvpPeerCandidate - candidates[choice];
                                int seed = (int)GetElapsedTimeMs();
                                unsigned int matchId = Net_CmdArmMatch(seed, g_difficulty, slot);
                                if (matchId != 0) {
                                    // The peer's ship type, nation and ship state, before the battle: DoPvpBattle
                                    // clears the battle's counterpart on the way out, and the match id's top bits
                                    // are the minter's slot, not the target's.
                                    int peerShipType = 0, peerNation = NAT_Pirate;
                                    int peerUpgrades = 0, peerManeuverability = 0, peerCannons = 0;
                                    NetView bv;
                                    Net_GetView(&bv);
                                    for (int pi = 0; pi < bv.nPeers; pi++) {
                                        if (bv.peers[pi].slot == slot) {
                                            peerShipType = bv.peers[pi].shipType;
                                            peerNation = bv.peers[pi].flag;
                                            peerUpgrades = bv.peers[pi].shipUpgrades;
                                            peerManeuverability = bv.peers[pi].shipManeuverability;
                                            peerCannons = bv.peers[pi].shipCannons;
                                            break;
                                        }
                                    }
                                    DoPvpBattle(matchId, seed, g_difficulty);
                                    PvpApplyBattleConsequences(g_shipBattleOutcome, peerShipType, peerNation,
                                                                peerUpgrades, peerManeuverability, peerCannons);
                                    if (g_lastSailingEventFrame < g_sailingFrameCount) {
                                        g_lastSailingEventFrame = g_sailingFrameCount;
                                    }
                                    g_transientMessageLife = 0;
                                    memset(g_mapShots, 0, sizeof(g_mapShots));
                                }
                            } else
#endif
                            if (candidates[choice] != -1) {
                                DoShipBattle(candidates[choice]);
                                if (g_lastSailingEventFrame < g_sailingFrameCount) {
                                    g_lastSailingEventFrame = g_sailingFrameCount;
                                }
                                g_transientMessageLife = 0;
                                memset(g_mapShots, 0, sizeof(g_mapShots));
                            }
                        } else if (choice == count && g_player.nShips > 1) {
                            g_pPauseMenu->Run(PMP_Fleet, true, true, true);
                            g_attackPromptDelay = s_changeFlagshipPromptFrames;
                        }
                    }
                }
            }
            break;
        case 'h':
            g_bKeypadExpanded = !g_bKeypadExpanded;
            break;
        case 'r':
        returnToShip:
            if (!(g_gameFlags & GF_Paused) && g_digProgress == 0 && !(g_gameFlags & GF_Digging)
                && (g_gameFlags & GF_InLandingParty)) {
                EndLandingParty(true);
            }
            break;
        case 's':
            g_gameFlags ^= GF_Spyglass;
            break;
        case 't':
            {
                int zoom = g_zoomLevel;
                g_pPauseMenu->Run(PMP_TreasureMaps, true, true, true);
                g_zoomLevel = zoom;
            }
            break;
        case 'v':
        case INPUT_KEY_VIRTUAL + VK_PRIOR:
            g_framesToSkip = 1;
            if (g_gameFlags & GF_InLandingParty) {
                g_gameFlags ^= GF_Spyglass;
            } else {
                g_gameFlags ^= GF_CloseView;
                g_pWater->SetShipBattle((g_gameFlags & GF_CloseView) != 0);
                g_sailingCameraHeading = g_ships[0].heading;
                g_zoomLevel = 0;
                g_cameraTurnRate = 0;
                SetFogDepthPercent((g_gameFlags & GF_InLandingParty) ? 0 : s_closeViewFogPercent);
                if (g_gameFlags & GF_CloseView) {
                    SetCameraNearFar(g_spCamera, s_closeViewNear, s_sailingViewFar);
                } else {
                    SetCameraNearFar(g_spCamera, s_mapViewNear, s_sailingViewFar);
                }
            }
            break;
        case INPUT_KEY_VIRTUAL + VK_NEXT:
            {
                int zoom = g_zoomLevel;
                g_pPauseMenu->Run(PMP_Map, true, true, true);
                g_zoomLevel = zoom;
            }
            break;
        case INPUT_KEY_VIRTUAL + VK_END:
            {
                int zoom = g_zoomLevel;
                g_pPauseMenu->Run(PMP_Fleet, true, true, true);
                g_zoomLevel = zoom;
            }
            break;
        case INPUT_KEY_VIRTUAL + VK_UP:
            if (!(g_gameFlags & (GF_Paused | GF_InLandingParty)) && !(g_player.gameFlags & PGF_FullSails)) {
                g_player.gameFlags = g_player.gameFlags | PGF_FullSails;
                QueuePlaySound3D(S3D_Sailing_ToFullSail, FlagshipSoundPosition(), -1, -1, -1, -1, NULL, -1.0f, -1);
            }
            break;
        case INPUT_KEY_VIRTUAL + VK_DOWN:
            if (!(g_gameFlags & (GF_Paused | GF_InLandingParty)) && (g_player.gameFlags & PGF_FullSails)) {
                g_player.gameFlags = g_player.gameFlags & ~PGF_FullSails;
                QueuePlaySound3D(S3D_Sailing_FromFullSail, FlagshipSoundPosition(), -1, -1, -1, -1, NULL, -1.0f, -1);
            }
            break;
        case INPUT_KEY_VIRTUAL + VK_F1:
        case INPUT_KEY_VIRTUAL + VK_F2:
        case INPUT_KEY_VIRTUAL + VK_F3:
        case INPUT_KEY_VIRTUAL + VK_F4:
        case INPUT_KEY_VIRTUAL + VK_F5:
        case INPUT_KEY_VIRTUAL + VK_F6:
        case INPUT_KEY_VIRTUAL + VK_F7:
        case INPUT_KEY_VIRTUAL + VK_F8:
        case INPUT_KEY_VIRTUAL + VK_F9:
        case INPUT_KEY_VIRTUAL + VK_F10:
            {
                int zoom = g_zoomLevel;
                g_pPauseMenu->HandleKey(key, true, true, true);
                g_zoomLevel = zoom;
            }
            break;
        case INPUT_KEY_REGION + KEYPAD_REGION_MINIMIZE:
            g_bKeypadExpanded = 0;
            break;
        case INPUT_KEY_REGION + KEYPAD_REGION_MINIMIZED:
            g_bKeypadExpanded = 1;
            break;
        }

#ifdef PIRATES_MODERN
        // g_sailingFrameCount has advanced by the ticks the frame crossed (EndSailingFrame).
        if (g_colorsMessageDelay > 0) {
            g_colorsMessageDelay = g_colorsMessageDelay > ticksCrossed ? g_colorsMessageDelay - ticksCrossed : 0;
        }
#else
        if (g_colorsMessageDelay != 0) {
            g_colorsMessageDelay--;
        }
        if (!(g_gameFlags & GF_Paused)) {
            g_sailingFrameCount++;
        }
#endif
        if (g_sailingFrameCount > (g_difficulty + 1) * s_sailingMasterTicks + g_lastSailingEventFrame) {
            OfferCourseToNearestPorts();
        }
        if (g_ships[0].hullDamage >= s_flagshipLostHull || g_player.nShips == 0) {
            if (g_player.nShips > 1) {
                RemoveShipFromFleet(0);
                UpdateCrewAndCargoAllocation(0, 1);
                if (GetAvailableCargoSpace(true) < 0) {
                    DumpExtraCargo();
                }
            } else {
                g_textFormatter.SetText("With your last ship destroyed, you are washed up on a deserted island. Many months "
                                  "pass before you are rescued by a passing pirate ship. ");
                g_textFormatter.AppendText("The men elect you as captain.\n");
                WordWrapToThreeLines(s_desertIslandWrapWidth);
                StartLandSounds(true);
                MaroonOnDesertIsland(-1);
                g_gameFlags |= GF_LostShipBattle;
                StartSeaSounds(true);
                SetTimeOfDay(s_desertIslandTimeOfDay);
                g_worldTimeOfDay = s_desertIslandTimeOfDay;
            }
        }
    } while (!g_bQuitting);
#ifdef PIRATES_MODERN
    // A close at one of the loop's message boxes, picked up once the frame has unwound.
    g_bIronManSailing = false;
    SaveIronManCareerOnClose();
#endif

    g_pWater->Hide();
    NextShipModelFrame();
    LeaveSailingScreen(false);
}

void SplitKeyHelp(const char* text, String* first, String* second)
{
    int onFirst = 1;
    for (; *text != '\0'; text++) {
        char c = *text;
        if (c == '\n') {
            onFirst = 0;
        } else if (onFirst) {
            first->AppendChar(c);
        } else {
            second->AppendChar(c);
        }
    }
}

// Adds the click region unless the table already has its id.
static __forceinline void AddKeypadRegion(int id, int x0, int y0, int x1, int y1)
{
    for (int i = 0; i < g_clickRegionCount; i++) {
        if (g_clickRegionIds[i] == id) {
            return;
        }
    }
    AddClickRegion(id, x0, y0, x1, y1);
}

#ifdef PIRATES_MODERN
// The WASD scheme's labels on the keypad. The face pictures have the number pad's digit painted in each key's top left
// corner; the label covers it with the key that does that key's job.
static const int KEYPAD_LABEL_NUMPAD = 0;  // the key bound to the number pad key itself
static const int KEYPAD_LABEL_NONE = -1;   // no label: the key has no job in that mode
static const int s_keypadNumpadKeys[KEYPAD_KEY_COUNT] = {
    INPUT_KEY_VIRTUAL + VK_HOME, INPUT_KEY_VIRTUAL + VK_UP,    INPUT_KEY_VIRTUAL + VK_PRIOR,
    INPUT_KEY_VIRTUAL + VK_LEFT, INPUT_KEY_VIRTUAL + VK_CLEAR, INPUT_KEY_VIRTUAL + VK_RIGHT,
    INPUT_KEY_VIRTUAL + VK_END,  INPUT_KEY_VIRTUAL + VK_DOWN,  INPUT_KEY_VIRTUAL + VK_NEXT,
};
// By eKeypadMode, the key map group the mode reads and, per key, the game key whose binding the label shows: where the
// scheme leaves a number pad key unbound, the letter (or F key) the original has for the same job.
static const char* const s_keypadLabelGroups[] = {
    "Sail", "Sail", "Battle", "Duel", "Dance", "Fight", "Fight", "Fight",
};
static const int s_keypadLabelKeys[][KEYPAD_KEY_COUNT] = {
    // KPM_Sailing: pause, close view, attack, the fleet and map pages
    {'P', 0, 'v', 0, 'a', 0, INPUT_KEY_VIRTUAL + VK_F2, 0, INPUT_KEY_VIRTUAL + VK_F6},
    // KPM_OnLand: pause, spyglass, back to the ship, the fleet and map pages
    {'P', 0, 'v', 0, 'r', 0, INPUT_KEY_VIRTUAL + VK_F2, KEYPAD_LABEL_NONE, INPUT_KEY_VIRTUAL + VK_F6},
    // KPM_ShipBattle: chain shot, view, fire, grape shot, round shot
    {'c', 0, 'v', 0, ' ', 0, 'g', 0, 'r'},
    // KPM_Duel: 9 and 3 have no move
    {0, 0, KEYPAD_LABEL_NONE, 0, 0, 0, 0, 0, KEYPAD_LABEL_NONE},
    // KPM_Dance: 5 has no step
    {0, 0, 0, 0, KEYPAD_LABEL_NONE, 0, 0, 0, 0},
    // KPM_LandBattle: 5 fires
    {0, 0, 0, 0, 'f', 0, 0, 0, 0},
    // KPM_LandBattleS (with Shift): 1 and 2 have no job
    {0, 0, 0, 0, 0, 0, KEYPAD_LABEL_NONE, KEYPAD_LABEL_NONE, 0},
    // KPM_LandBattleTurn (with Ctrl): 5 has no turn
    {0, 0, 0, 0, KEYPAD_LABEL_NONE, 0, 0, 0, 0},
};
static_assert(sizeof(s_keypadLabelGroups) / sizeof(s_keypadLabelGroups[0]) == KPM_LandBattleTurn + 1,
              "a key map group for every keypad mode");
static_assert(sizeof(s_keypadLabelKeys) / sizeof(s_keypadLabelKeys[0]) == KPM_LandBattleTurn + 1,
              "labels for every keypad mode");
// The label takes the place and the look of the digit the faces have painted in (user, 2026-11-13: "we can make it
// look aesthetic like the originals"); the faces without them are g_keypadFacesWasd. Measured on the faces (a face
// pixel is 0.625 interface units; a key is 40 units at 640 wide), in tenths of a unit: each key's digit's centre from
// the key's top left, and the digits' height.
static const short s_keypadDigitCentre[KEYPAD_KEY_COUNT][2] = {
    {95, 111}, {107, 114}, {104, 114}, {110, 127}, {91, 127}, {123, 127}, {85, 152}, {135, 146}, {116, 139},
};
static const int s_keypadDigitHeight = 106;
// The labels are pictures made in the digits' look (g_keypadLabelPictures: the digits' bevelled gold and their own
// shadow, which no font of the game's has), each centred on its glyphs, at these multiples of the faces' pixel size.
// The HUD's quads are filtered bilinearly without mipmaps, so the one closest above the screen's size is drawn.
static const int s_keypadLabelPictureScales[KEYPAD_LABEL_PICTURE_SCALES] = {1, 2, 4};
// Without the pictures (files missing, or a key they do not have), the label is text in the HUD font: the size whose
// capitals are the digits' height (measured in a shot over the original faces: they then cover the digit, beginning
// at the y given to DrawHudText); wider than a wide digit and a little ("Space", "F10"; tenths of a unit) smaller,
// down to 60 % of that, not moved, so it covers the icon no more than the digit did; the digits' gold (their opaque
// pixels' mean, (215, 168, 17), a little lighter); and three faint black copies down and right for their shadow (black,
// about half opaque, 1.25 x 1.9 units, blurred by about a unit).
static const int s_keypadLabelSize = 60;
static const int s_keypadLabelMaxWidth = 140;
static const int s_keypadLabelMinSize = 36;
static const unsigned int s_keypadLabelColour = 0xffe0b41c;
static const unsigned int s_keypadLabelShadowColour = 0x38000000;
static const int s_keypadLabelShadow[][2] = {{1, 1}, {1, 2}, {2, 2}};

// The index in g_keypadLabelPictures of a label GetBoundKeyLabel made: A-Z, 0-9, Space, F1-F12; -1 for others.
static int GetKeypadLabelPicture(const char* label)
{
    if (label[0] != '\0' && label[1] == '\0') {
        if (label[0] >= 'A' && label[0] <= 'Z') {
            return label[0] - 'A';
        }
        if (label[0] >= '0' && label[0] <= '9') {
            return 26 + label[0] - '0';
        }
        return -1;
    }
    if (strcmp(label, "Space") == 0) {
        return 36;
    }
    if (label[0] == 'F') {
        int n = atoi(label + 1);
        if (n >= 1 && n <= 12) {
            return 36 + n;
        }
    }
    return -1;
}

void LoadKeypadFacesWasd()
{
    // By eKeypadMode; a release file beside the exe, not in Assets (the original exe, which shares the folder, would
    // index it there), read by its path.
    static const char* const files[] = {
        "pirates64_assets\\keypad_nav_wasd.tga",          "pirates64_assets\\keypad_landparty_wasd.tga",
        "pirates64_assets\\keypad_shipbattles_wasd.tga",  "pirates64_assets\\keypad_duel_wasd.tga",
        "pirates64_assets\\keypad_dance_wasd.tga",        "pirates64_assets\\keypad_landbattle_a_wasd.tga",
        "pirates64_assets\\keypad_landbattle_c_wasd.tga", "pirates64_assets\\keypad_landbattle_b_wasd.tga",
    };
    static_assert(sizeof(files) / sizeof(files[0]) == sizeof(g_keypadFacesWasd) / sizeof(g_keypadFacesWasd[0]),
                  "a file for every face");
    static_assert(sizeof(files) / sizeof(files[0]) == KPM_LandBattleTurn + 1, "a face for every keypad mode");
    for (int i = 0; i < (int)(sizeof(files) / sizeof(files[0])); i++) {
        // A missing TGA is not survivable further down (CreateTgaTexture reads through the NULL image).
        if (DoesPathExist(files[i])) {
            g_keypadFacesWasd[i].Load(files[i], SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
        }
    }
    for (int i = 0; i < KEYPAD_LABEL_PICTURES; i++) {
        char name[8];
        if (i < 26) {
            snprintf(name, sizeof(name), "%c", 'a' + i);
        } else if (i < 36) {
            snprintf(name, sizeof(name), "%c", '0' + i - 26);
        } else if (i == 36) {
            snprintf(name, sizeof(name), "space");
        } else {
            snprintf(name, sizeof(name), "f%d", i - 36);
        }
        for (int s = 0; s < KEYPAD_LABEL_PICTURE_SCALES; s++) {
            char path[64];
            snprintf(path, sizeof(path), "pirates64_assets\\labels\\%s_%dx.tga", name, s_keypadLabelPictureScales[s]);
            if (DoesPathExist(path)) {
                g_keypadLabelPictures[i][s].Load(path, SMF_NONE, g_spInterfaceRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                                                 0);
            }
        }
    }
}

// The least distance of a label's picture from its key's left edge, for a 40-unit key.
static const int s_keypadLabelInset = 3;

// Draws the label's picture centred at (x, y), in the key whose left edge is keyLeft; false when there is none for
// it.
static bool DrawKeypadLabelPicture(const char* label, int x, int y, int key, int keyLeft)
{
    int index = GetKeypadLabelPicture(label);
    if (index < 0) {
        return false;
    }
    // screen pixels per face pixel
    float screen = GetInterfacePixelHeight() * 0.625f / g_interfaceHeight * key / 40;
    int chosen = -1;
    for (int s = 0; s < KEYPAD_LABEL_PICTURE_SCALES; s++) {
        if (g_keypadLabelPictures[index][s].GetRoot() == NULL) {
            continue;
        }
        chosen = s;
        if (s_keypadLabelPictureScales[s] >= screen) {
            break;
        }
    }
    if (chosen < 0) {
        return false;
    }
    float scale = 62.5f * key / 40 / s_keypadLabelPictureScales[chosen];
    // A label wider than the digit it replaces ("F2" on the 1) would hang over the key's edge when centred on the
    // digit: it is kept s_keypadLabelInset inside the key.
    int halfWidth = (int)(g_keypadLabelPictures[index][chosen].m_width * scale * 0.005f + 0.5f);
    int minX = keyLeft + s_keypadLabelInset * key / 40 + halfWidth;
    if (x < minX) {
        x = minX;
    }
    DrawHudModel(&g_keypadLabelPictures[index][chosen], x, y, scale, 0.0f);
    return true;
}

// Draws key i's label in place of its digit; key is the key's size, (x, y) its top left.
static void DrawKeypadKeyLabel(unsigned int mode, int i, int x, int y, int key)
{
    if (mode > KPM_LandBattleTurn) {
        return;
    }
    int gameKey = s_keypadLabelKeys[mode][i];
    if (gameKey == KEYPAD_LABEL_NONE) {
        return;
    }
    if (gameKey == KEYPAD_LABEL_NUMPAD) {
        gameKey = s_keypadNumpadKeys[i];
    }
    char label[16];
    GetBoundKeyLabel(gameKey, s_keypadLabelGroups[mode], label, sizeof(label));
    if (label[0] == '\0') {
        return;
    }
    if (DrawKeypadLabelPicture(label, x + (s_keypadDigitCentre[i][0] * key / 40 + 5) / 10,
                               y + (s_keypadDigitCentre[i][1] * key / 40 + 5) / 10, key, x)) {
        return;
    }
    int size = s_keypadLabelSize * key / 40;
    g_hudTextSize = size;
    int maxWidth = s_keypadLabelMaxWidth * key / 400;
    double width = MeasureTextScaled(NULL, label);
    if (width > maxWidth) {
        size = (int)(size * maxWidth / width);
        if (size < s_keypadLabelMinSize * key / 40) {
            size = s_keypadLabelMinSize * key / 40;
        }
    }
    // centred on the digit's centre, the capitals' middle on the digit's middle
    int centreX = x + s_keypadDigitCentre[i][0] * key / 400;
    int top = y + (s_keypadDigitCentre[i][1] * key / 40 - s_keypadDigitHeight * size / s_keypadLabelSize / 2) / 10;
    for (int j = 0; j < (int)(sizeof(s_keypadLabelShadow) / sizeof(s_keypadLabelShadow[0])); ++j) {
        DrawHudText(NULL, label, centreX + s_keypadLabelShadow[j][0], top + s_keypadLabelShadow[j][1], size,
                    s_keypadLabelShadowColour, HUD_ALIGN_CENTRED, -1, 0);
    }
    DrawHudText(NULL, label, centreX, top, size, s_keypadLabelColour, HUD_ALIGN_CENTRED, -1, 0);
}

// The pad's keypad, while the controller is the device in use (docs/features/gamepad.md D30): the faces without
// digits (g_keypadFacesWasd) and, where each digit was, the pad's button for that key's job in input/Input.cpp's map
// for the mode; of a pair, the second is pressed while the first is held. Jobs the pad has no button for keep their
// picture and text without a glyph (the line above the keypad names the pad's other buttons). The Pause keys show
// d-pad left, the pad's pause (D52); Start opens the pause menu (D36), which the line names.
static const signed char s_keypadNoPadButton = -1;
static const signed char s_keypadPadButtons[][KEYPAD_KEY_COUNT][2] = {
    // KPM_Sailing: pause (d-pad left), full sails, close view (a trigger with A), turn, attack, turn, the fleet (RB), reefed
    // sails, the map (Back)
    {{PADB_DPADLEFT, -1}, {PADB_DPADUP, -1}, {PADB_RT, PADB_A}, {PADB_LS, -1}, {PADB_X, -1}, {PADB_LS, -1}, {PADB_RB, -1},
     {PADB_DPADDOWN, -1}, {PADB_BACK, -1}},
    // KPM_OnLand: pause (d-pad left), walk, spyglass, turn, back to the ship, turn, -, -, the map (Back)
    {{PADB_DPADLEFT, -1}, {PADB_LS, -1}, {PADB_R3, -1}, {PADB_LS, -1}, {PADB_Y, -1}, {PADB_LS, -1}, {-1, -1}, {-1, -1},
     {PADB_BACK, -1}},
    // KPM_ShipBattle: the shots are cycled (B and X), not chosen; the d-pad sets the sails (Y swaps them either way)
    {{-1, -1}, {PADB_DPADUP, -1}, {PADB_RB, -1}, {PADB_LS, -1}, {PADB_A, -1}, {PADB_LS, -1}, {-1, -1},
     {PADB_DPADDOWN, -1}, {-1, -1}},
    // KPM_Duel: A, B and X are the columns, up or down the rows
    {{PADB_DPADUP, PADB_A}, {PADB_DPADUP, PADB_B}, {-1, -1}, {PADB_A, -1}, {PADB_B, -1}, {PADB_X, -1},
     {PADB_DPADDOWN, PADB_A}, {PADB_DPADDOWN, PADB_B}, {-1, -1}},
    // KPM_Dance: 7 and 3 both turn left (RT), 9 and 1 right (LT)
    {{PADB_RT, -1}, {PADB_Y, -1}, {PADB_LT, -1}, {PADB_X, -1}, {-1, -1}, {PADB_B, -1}, {PADB_LT, -1}, {PADB_A, -1},
     {PADB_RT, -1}},
    // KPM_LandBattle: fire; a move is A with the left stick pointing (the hint above the keypad)
    {{-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {PADB_X, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}},
    // KPM_LandBattleS (Shift: LT held): each order's own button (A with the stick pointing at the key gives it too):
    // the next unit, hold, the close view, the grid, centre, the next target, -, -, retreat
    {{PADB_LB, -1}, {PADB_Y, -1}, {PADB_DPADUP, -1}, {PADB_DPADDOWN, -1}, {PADB_R3, -1}, {PADB_RB, -1}, {-1, -1},
     {-1, -1}, {PADB_B, -1}},
    // KPM_LandBattleTurn (Ctrl: RT held): every key is A with the stick pointing its way (the line beside the keypad)
    {{-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}},
};
static_assert(sizeof(s_keypadPadButtons) / sizeof(s_keypadPadButtons[0]) == KPM_LandBattleTurn + 1,
              "pad buttons for every keypad mode");
// A glyph's size and a pair's (tenths of a unit, for a 40-unit key): the button (seven eighths of the picture) as
// high as the digit it stands for; a pair smaller, overlapping by their halos.
static const int s_keypadPadGlyphSize = 120;
static const int s_keypadPadPairGlyphSize = 100;
static const int s_keypadPadPairStep = 85;
// The line beside the keypad, along the bottom of the screen: the pad's buttons in input/Input.cpp's map for the
// mode's scene that have no key there, and Start's pause menu last (D37's order). Text size and its gap to the keypad,
// in units.
static const char* const s_keypadPadHints[] = {
    "<A> Bombard   <Y> Flagship   <B> Quests   <LB> Status   <R3> Spyglass   <LT> <RT> Zoom   <L3> Hide   <START> Menu",
    "<B> Quests   <LB> Status   <RB> Fleet   <LT> <RT> Zoom   <L3> Hide   <START> Menu",
    "<B> <X> Shot   <Y> Sails   <LT> <RT> Zoom   <DPADLEFT> Pause   <L3> Hide   <START> Menu",
    "<START> Menu",
    "<START> Menu",
    "<LS> + <A> Move   <Y> Hold   <LB> Unit   <RB> Target   <RT> Turn   <LT> More   <B> Retreat   <START> Menu",
    "<LT> + <LS> + <A> The key's order   <RS> Scroll   <DPADLEFT> Pause   <L3> Hide   <START> Menu",
    "<RT> + <LS> + <A> Turn the unit that way   <START> Menu",
};
static_assert(sizeof(s_keypadPadHints) / sizeof(s_keypadPadHints[0]) == KPM_LandBattleTurn + 1,
              "a pad hint for every keypad mode");
// At sea and on land while the spyglass is up.
static const char* const s_spyglassPadHints =
    "<RS> Move the spyglass   <R3> Put it away   <LT> <RT> Zoom   <START> Menu";
static const int s_keypadPadHintSize = 50;
static const int s_keypadPadHintGap = 8;
static const unsigned int s_keypadPadHintColour = 0xffffffff;

// Draws key i's pad buttons in place of its digit; key is the key's size, (x, y) its top left.
static void DrawKeypadPadGlyphs(unsigned int mode, int i, int x, int y, int key)
{
    if (mode > KPM_LandBattleTurn) {
        return;
    }
    const signed char* buttons = s_keypadPadButtons[mode][i];
    if (buttons[0] == s_keypadNoPadButton) {
        return;
    }
    bool pair = buttons[1] != s_keypadNoPadButton;
    float size = (pair ? s_keypadPadPairGlyphSize : s_keypadPadGlyphSize) * key / 400.0f;
    float step = pair ? s_keypadPadPairStep * key / 400.0f : 0.0f;
    float width = size + step;
    // centred on the digit, kept s_keypadLabelInset inside the key
    float left = x + s_keypadDigitCentre[i][0] * key / 400.0f - width * 0.5f;
    float minLeft = (float)(x + s_keypadLabelInset * key / 40) - size / 16;
    if (left < minLeft) {
        left = minLeft;
    }
    float top = y + s_keypadDigitCentre[i][1] * key / 400.0f - size * 0.5f;
    const NiColorA white(1.0f, 1.0f, 1.0f, 1.0f);
    for (int b = 0; b < (pair ? 2 : 1); b++) {
        NiTexture* glyph = GetPadGlyphTexture(buttons[b]);
        if (glyph != NULL) {
            DrawHudRect(glyph, left + b * step, top, size, size, 0.0f, 0.0f, 1.0f, 1.0f, white);
        }
    }
}
#endif

unsigned int DrawKeypad(unsigned int highlight, unsigned int expanded, unsigned int mode)
{
#ifdef PIRATES_MODERN
    // HUD anchoring: the keypad (and its minimised tab) at the bottom right corner of the view, with its click
    // regions; vanilla's is at the 640 x 480 layout's corner.
    HudAnchorScope anchor(HUD_ANCHOR_RIGHT | HUD_ANCHOR_BOTTOM);
#endif
    if (!g_bKeypadExpanded && !expanded) {
        int left = g_hudWidth - g_keypadMinimized.m_width * 74 / 100 - 2;
        int top = g_hudHeight - g_keypadMinimized.m_height * 74 / 100 - 3;
        DrawHudModelAt(&g_keypadMinimized, left, top, 74);
        RemoveClickRegion(KEYPAD_REGION_AREA);
        RemoveClickRegion(KEYPAD_REGION_MINIMIZE);
        if (!HasClickRegion(KEYPAD_REGION_MINIMIZED)) {
            AddClickRegionSized(KEYPAD_REGION_MINIMIZED, left, top, g_hudWidth - left, g_hudHeight - top);
        }
        return 0;
    }

    int key = g_hudWidth / 16;
    int faceSize = key * 3;
    int top = g_hudHeight - faceSize - 8;
    int left = g_hudWidth - (key * 3 + 6);
    int half = key / 2;
    for (int i = 0; i < KEYPAD_KEY_COUNT; i++) {
        int y = i / 3 * key + top;
        int x = i % 3 * key + left;
        DrawHudModel(&g_keypadButtons[(highlight & (1 << (i + KEYPAD_HIGHLIGHT_SHIFT))) ? KPB_Highlight : KPB_Up], half + x, half + y, 62.5f,
                  0.0f);
        if (!(highlight & (1 << i))) {
            AddKeypadRegion(KEYPAD_REGION_KEY + i, x, y, key + x, key + y);
        }
    }
    for (unsigned int i = 0; i < KEYPAD_KEY_COUNT; i++) {
        int x = i % 3 * key + left;
        int y = i / 3 * key + top;
#ifdef PIRATES_MODERN
        // The WASD scheme draws the bound keys where the digits were, so its faces have none (the original face when
        // the release's file is missing: the labels then lie over the digits); the pad's keypad its buttons.
        if (i == 0 && (g_controlScheme == CTRL_SCHEME_Wasd || ShowPadPrompts()) && mode <= KPM_LandBattleTurn &&
            g_keypadFacesWasd[mode].GetRoot() != NULL) {
            DrawHudModel(&g_keypadFacesWasd[mode], faceSize / 2 + left + 1, faceSize / 2 + top - 2, 62.5f, 0.0f);
        } else
#endif
        if (i == 0) {
            switch (mode) {
                case KPM_Sailing:
                    DrawHudModel(&g_keypadNav, faceSize / 2 + left + 1, faceSize / 2 + top - 2, 62.5f, 0.0f);
                    break;
                case KPM_OnLand:
                    DrawHudModel(&g_keypadLandParty, faceSize / 2 + left + 1, faceSize / 2 + top - 2, 62.5f, 0.0f);
                    break;
                case KPM_ShipBattle:
                    DrawHudModel(&g_keypadShipBattle, faceSize / 2 + left + 1, faceSize / 2 + top - 2, 62.5f, 0.0f);
                    break;
                case KPM_Duel:
                    DrawHudModel(&g_keypadDuel, faceSize / 2 + left + 1, faceSize / 2 + top - 2, 62.5f, 0.0f);
                    break;
                case KPM_Dance:
                    DrawHudModel(&g_keypadDance, faceSize / 2 + left + 1, faceSize / 2 + top - 2, 62.5f, 0.0f);
                    break;
                case KPM_LandBattle:
                    DrawHudModel(&g_keypadLandBattleA, faceSize / 2 + left + 1, faceSize / 2 + top - 2, 62.5f, 0.0f);
                    break;
                case KPM_LandBattleS:
                    DrawHudModel(&g_keypadLandBattleC, faceSize / 2 + left + 1, faceSize / 2 + top - 2, 62.5f, 0.0f);
                    break;
                case KPM_LandBattleTurn:
                    DrawHudModel(&g_keypadLandBattleB, faceSize / 2 + left + 1, faceSize / 2 + top - 2, 62.5f, 0.0f);
                    break;
            }
        }
        switch (mode) {
            case KPM_Sailing:
                g_textFormatter.SetText("@NAVKEYHELP", i);
                break;
            case KPM_OnLand:
                g_textFormatter.SetText("@ONLANDKEYHELP", i);
                break;
            case KPM_ShipBattle:
                g_textFormatter.SetText("@BATTLEKEYHELP", i);
                break;
            case KPM_Duel:
                g_textFormatter.SetText("@DUELKEYHELP", i);
                break;
            case KPM_Dance:
                g_textFormatter.SetText("@DANCEKEYHELP", i);
                break;
            case KPM_LandBattle:
                g_textFormatter.SetText("@LBATTLEKEYHELP", i);
                break;
            case KPM_LandBattleS:
                g_textFormatter.SetText("@LBATTLESKEYHELP", i);
                break;
            case KPM_LandBattleTurn:
                g_textFormatter.SetText("@LBATTLETURNKEYHELP", i);
                break;
        }
        String first;
        String second;
        SplitKeyHelp(g_strBuffer, &first, &second);
        g_hudTextSize = 50;
        DrawHudText(NULL, first.m_chars, half + x, y + 15, 50, -1, HUD_ALIGN_CENTRED, -1, 0);
        g_hudTextSize = 50;
        DrawHudText(NULL, second.m_chars, half + x, y + 23, 50, -1, HUD_ALIGN_CENTRED, -1, 0);
#ifdef PIRATES_MODERN
        if (ShowPadPrompts()) {
            DrawKeypadPadGlyphs(mode, i, x, y, key);
        } else if (g_controlScheme == CTRL_SCHEME_Wasd) {
            DrawKeypadKeyLabel(mode, i, x, y, key);
        }
#endif
        if (highlight & (1 << i)) {
            DrawHudModel(&g_keypadButtons[KPB_Dimmed], half + x, half + y, 62.5f, 0.0f);
        }
#ifdef PIRATES_MODERN
        // HUD anchoring: the key is drawn moved by the scope's shift; the cursor is compared in the layout's units.
        if (!IsPadSpyglassUp()
            && GetRoughDistanceFromComponents(g_cursorX - g_hudDrawShiftX - half - x,
                                              g_cursorY - g_hudDrawShiftY - half - y) <= 10) {
            g_hudHoverId = i + KEYPAD_HOVER_KEY;
        }
#else
        if (GetRoughDistanceFromComponents(g_cursorX - half - x, g_cursorY - half - y) <= 10) {
            g_hudHoverId = i + KEYPAD_HOVER_KEY;
        }
#endif
    }
#ifdef PIRATES_MODERN
    if (ShowPadPrompts() && mode <= KPM_LandBattleTurn) {
        // Along the bottom of the screen, ending at the keypad's left side, level with its bottom row (where the
        // other screens' legend bar runs); above the keypad it hung in the middle of the view.
        g_hudTextSize = s_keypadPadHintSize;
        int hintHeight = (int)GetHudTextHeight(NULL, NULL);
        g_hudTextSize = s_keypadPadHintSize;
        const char* hints = (g_gameFlags & GF_Spyglass) && mode <= KPM_OnLand ? s_spyglassPadHints : s_keypadPadHints[mode];
        DrawHudText(NULL, hints, left - 16 - s_keypadPadHintGap, top - 16 + key * 3 - hintHeight,
                    s_keypadPadHintSize, s_keypadPadHintColour, HUD_ALIGN_RIGHT, -1, 0);
    }
#endif
    RemoveClickRegion(KEYPAD_REGION_MINIMIZED);
    AddKeypadRegion(KEYPAD_REGION_MINIMIZE, left + key * 2, top - 16, left + key * 2 + key, top - 16 + 14);
    AddKeypadRegion(KEYPAD_REGION_AREA, left - 16, top - 16, left - 16 + key * 4, top - 16 + key * 4);
    return 0;
}
