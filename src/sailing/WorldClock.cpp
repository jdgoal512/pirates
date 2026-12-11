#include "sailing/WorldClock.h"

#include <stdlib.h>

#include "audio/AudioManager.h"
#include "core/TextFormat.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/MonthlyUpdate.h"
#include "game/ShipSpawn.h"
#include "sailing/MapShips.h"
#include "sailing/MoveShip.h"
#include "sailing/SailingLoop.h"

static const int s_fastWorldRate = 500;
// The sight range is 600, 800 or 1000 by the telescope (none, fine, the best); it eases there by this much a step.
static const int s_sightRangeStep = 5;
static const int s_noNearestShip = 0xfffffff;
static const int s_colorsMessageDelay = 40;
// g_nearestTownDistance beyond which the player has left the port he sailed from.
static const int s_departureRange = 100;
// The nearest ship shows its colours inside this (g_nearestShipDistance units).
static const int s_colorsRange = 300;

void PassTime(int ticks)
{
    g_gameFlags |= GF_PassingTime;
    int rounds = ticks / 10;
    g_audioManager.m_queueDisabled = true;  // no sounds are queued while the time passes
    g_worldRate = s_fastWorldRate;
    for (; rounds > 0; rounds--) {
        NextShipModelFrame();
        for (int i = 1; i < SHIP_COUNT; i++) {
            if (g_ships[i].type != ST_None && g_ships[i].missionIndex <= 0) {
                MoveShip(i);
            }
        }
        for (int tick = 0; tick < g_worldRate / 50; tick++) {
            g_elapsedGameTicks++;
            if (g_elapsedGameTicks % TICKS_PER_MONTH == 0) {
                OnNewMonth();
            }
            SpawnCareerShip(-1, CAR_NothingSpecial, -1);
            SpawnCareerShip(-1, CAR_NothingSpecial, -1);
        }
    }
    g_gameFlags &= ~GF_PassingTime;
    g_audioManager.m_queueDisabled = false;
}

void UpdateWorldShips()
{
#ifdef PIRATES_MODERN
    // The sight range's step a tick, for each tick the frame crosses.
    g_nearestShipDistance = s_noNearestShip;
    for (int tick = SailingTicksCrossed(); tick > 0; tick--) {
        int step = (g_player.specialItems[IT_Telescope] + 3) * 600 / 3 - g_shipSightRange;
        if (step < -s_sightRangeStep) {
            step = -s_sightRangeStep;
        } else if (step > s_sightRangeStep) {
            step = s_sightRangeStep;
        }
        g_shipSightRange += step;
    }
#else
    int step = (g_player.specialItems[IT_Telescope] + 3) * 600 / 3 - g_shipSightRange;
    g_nearestShipDistance = s_noNearestShip;
    if (step < -s_sightRangeStep) {
        step = -s_sightRangeStep;
    } else if (step > s_sightRangeStep) {
        step = s_sightRangeStep;
    }
    g_shipSightRange += step;
#endif
    NextShipModelFrame();
    for (int i = 1; i < SHIP_COUNT; i++) {
        if (g_ships[i].type != ST_None && (g_onlyShipToMove == -1 || i == g_onlyShipToMove)) {
            MoveShip(i);
        }
    }
    if (g_nearestTownDistance > s_departureRange) {
        g_departureCity = -1;
    }
    Ship& nearest = g_ships[g_nearestShip];
    if (nearest.type == ST_None) {
        g_nearestShipDistance = s_noNearestShip;
    }
    int distance = g_nearestShipDistance + 1;
    g_baseWorldRate = distance * 2;
    if (g_baseWorldRate > g_nearestTownDistance / 2 && g_flagshipNearestCity < MAJOR_CITIES) {
        g_baseWorldRate = g_nearestTownDistance / 2;
    }
    g_cameraZoomTarget = g_baseWorldRate;
    signed char landDistance = g_distFromLandMap[g_playerXPosLo * MAP_HEIGHT + g_playerYPosLo];
    if (landDistance != 0 && landDistance < 5 && (landDistance + 1) * 100 < g_baseWorldRate) {
        g_baseWorldRate = (landDistance + 1) * 100;
    }
    if (!(g_gameFlags & GF_InLandingParty) && !(nearest.flags & (SF_Docked | SF_ColorsAnnounced))
        && distance < s_colorsRange && g_colorsMessageDelay == 0) {
        nearest.flags |= SF_ColorsAnnounced;
        g_colorsMessageDelay = s_colorsMessageDelay;
        if (nearest.escortEscorting != 0) {
            Ship& other = g_ships[abs(nearest.escortEscorting)];
            other.flags |= SF_ColorsAnnounced;
        }
        g_textFormatter.SetText("She's flying @NATIONALITY colors.", (int)nearest.nation);
    }
}
