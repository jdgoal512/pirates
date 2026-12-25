#include "sailing/MoveShip.h"
#include "dc/DcWorld.h"
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif

#include <mmsystem.h>
#include <stdlib.h>

#include "audio/AudioControl.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "battle/BattleShipMotion.h"
#include "cheats/CheatCommands.h"
#include "core/Angles.h"
#include "core/FrameTime.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/CityQueries.h"
#include "game/CrewAllocation.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/MonthlyUpdate.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#ifdef PIRATES_MODERN
#include "platform/MovieAndGamepad.h"
#endif
#include "quest/Missions.h"
#include "render/HudDraw.h"
#include "render/Sky.h"
#include "sailing/FleetAndLandmarks.h"
#include "sailing/LandingParty.h"
#include "sailing/MapShots.h"
#include "sailing/SailingLoop.h"
#include "sailing/ShipNavigation.h"
#include "terrain/LandscapeConfig.h"
#include "town/TownGossip.h"
#include "ui/MessageBox.h"

// The turn per rudder step.
#ifdef PIRATES_MODERN
static const double s_stormRumbleGapMs = 1500.0;  // between the pad's rumbles in a storm's core
#endif
static const int s_rudderStepTurn = ANGLE_DEGREES(10);
// How far a becalmed ship drifts round per tick, and how far the flagship turns off a coast it cannot land on.
static const int s_windDriftTurn = 0xe38e38;
static const int s_coastTurn = 0x16c16c0;

// Positions: "Hi" units are millionths of a map cell, "Med" thousandths, "Lo" whole cells.
static const int s_shipSpacing = 333333;  // a third of a cell: an escort's station behind its ship, a respawn offset
static const int s_directionReverse = 4;  // a compass direction xor this is the opposite one
static const int s_farAway = 0xfffffff;   // the starting value of a nearest-distance search

static const int s_minFrameMs = 33;
static const int s_maxFrameMs = 100;
static const int s_wreckedHull = 100;     // hull damage at which a ship stops and sinks
static const int s_sunkHull = 1000;
static const int s_damagedDamage = 50;    // hull or sail damage from which a warship breaks off and makes for port
static const int s_struckDamage = 75;     // past this, the loser of a fight between computer ships is wrecked
static const int s_minLandingCrew = 10;
static const int s_snapToTextLines = 44;

// World rates: the flagship's clamp, and the rates the landing party, the spyglass and the close view hold.
static const int s_minWorldRate = 200;
static const int s_maxWorldRate = 599;
static const int s_landingPartyWorldRate = 100;
static const int s_closeViewWorldRate = 200;
static const int s_spyglassWorldRate = 50;

// g_fleetStragglerFlags: a ship of the fleet has fallen behind (the flagship slows to half speed), or far behind
// (to a quarter, and the ship calls out). The distances are follow distances (hi units over the view scale).
static const int s_stragglerBehind = 1;
static const int s_stragglerLost = 2;
static const int s_stragglerBehindDistance = 800000;
static const int s_stragglerLostDistance = 1000000;

// Med-unit ranges from a computer ship.
static const int s_attackOfferRange = 333;       // the player is offered to attack (g_attackPromptDelay)
static const int s_attackOfferResetRange = 2000; // the offer is made again once the player has been this far
static const int s_colorsResetRange = 500;       // playerDistance units: the ship shows its colours again
static const int s_fightRange = 128;             // fightDistance units: a map fight goes on while this close
static const int s_fightWaitTicks = 150;         // both ships stand still this long after a broadside
static const int s_mergeDistance = 500000;       // hi: two traders this close sailing the same way become one
static const int s_chaseLeadRange = 5000000;     // hi: a chaser inside this aims ahead of its prey
static const int s_bowCrossRange = 2000;         // a warship turns off a ship crossing its bow this close
static const int s_attackRange = 3000;           // a warship goes for a ship of an enemy nation this close
static const int s_privateerPortRange = 3000;    // a privateer this close to a port puts in
static const int s_raiderBombardRange = 2000;    // a raider bombards an enemy city this close
// Shore cooldowns (ticks): after declining to land, while entering a port, after leaving one.
static const int s_declinedLandingCooldown = 40;
static const int s_enteringPortCooldown = 20;
static const int s_leftPortCooldown = 80;

// The flagship sails into the city's port.
static __forceinline void EnterPortFromSeaInline(int cityIndex)
{
    g_shoreCooldown = s_enteringPortCooldown;
    EnterPort(cityIndex);
    g_shoreCooldown = s_leftPortCooldown;
}

#ifdef PIRATES_MODERN
void EnterPortFromSea(int cityIndex)
{
    EnterPortFromSeaInline(cityIndex);
}

// Gameplay fix (FIX_SmallIslandLanding): a shore within two map cells of a town enters its port, which is the whole
// coast of these islands, so no party could land there to march on the town. They ask instead.
static bool IsSmallIslandTown(int cityIndex)
{
    return cityIndex == C_Cartagen || cityIndex == C_SantaCatalina || cityIndex == C_StEustatius;
}

enum eIslandChoice {
    ISLAND_EnterPort = 0,
    ISLAND_Land = 1,
    ISLAND_SailAway = 2,
};

// The first land from the flagship towards the town, in med units, for when there is none right ahead (the port is
// entered from open water too).
static const int s_islandSearchStep = 20;
static bool FindIslandLanding(int cityIndex)
{
    const CityLocation& town = g_cityLocations[cityIndex];
    int x = g_ships[0].xPosHi / HI_PER_MED;
    int y = g_ships[0].yPosHi / HI_PER_MED;
    int heading = GetHeadingFromVector(town.xPosMed - x, town.yPosMed - y);
    int distance = GetRoughDistanceFromComponents(town.xPosMed - x, town.yPosMed - y);
    for (int ahead = 0; ahead <= distance; ahead += s_islandSearchStep) {
        g_landingParty.xPosHi[0] = (x + SafeGetAxisAlignedDistance(heading, ahead)) * HI_PER_MED;
        g_landingParty.yPosHi[0] = (y + SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, ahead)) * HI_PER_MED;
        if (IsLandingPartyOnLand()) {
            g_landingParty.heading[0] = heading;
            return true;
        }
    }
    return false;
}

static void ArriveAtSmallIsland(int cityIndex)
{
    bool landAhead = PlaceLandingParty();
    if (!landAhead && !FindIslandLanding(cityIndex)) {
        EnterPortFromSeaInline(cityIndex);
        return;
    }
    int landingX = g_landingParty.xPosHi[0];
    int landingY = g_landingParty.yPosHi[0];
    int landingHeading = g_landingParty.heading[0];
    g_textFormatter.SetText("You have reached @CITYNAME. Do you...\n Sail into port.\n Form a landing party.\n Sail away.\n",
                            g_cityNames[cityIndex]);
    WordWrap(s_snapToTextLines, 0);
    int answer = ShowMessageBox(g_hudWidth / 4, g_hudHeight / 8 + 1, "snap",
                                g_player.crew < s_minLandingCrew ? 1 << ISLAND_Land : 0, -1, NULL, NULL, -1, 0, 0);
    if (g_bQuitting) {
        return;
    }
    if (answer == ISLAND_EnterPort) {
        EnterPortFromSeaInline(cityIndex);
    } else if (answer == ISLAND_Land) {
        StartLandingParty(true);
        if (!landAhead) {
            g_landingParty.xPosHi[0] = landingX;
            g_landingParty.yPosHi[0] = landingY;
            g_landingParty.heading[0] = landingHeading;
        }
        g_ships[0].turnRate = 0;
        // Back aboard, the flagship gets clear before the island asks again.
        g_shoreCooldown = s_leftPortCooldown;
    } else {
        for (int i = 0; i < SHIP_COUNT; i++) {
            if (i < FLEET_SIZE || (g_ships[i].flags & SF_FollowingPlayer)) {
                g_ships[i].heading += ANGLE_HALF_TURN;
            }
        }
        g_shoreCooldown = s_declinedLandingCooldown;
    }
}
#endif

static __forceinline void SetShipFlags(Ship& s, eShipFlags flags)
{
    s.flags = s.flags | flags;
}

static __forceinline void ClearShipFlags(Ship& s, eShipFlags flags)
{
    s.flags = s.flags & ~flags;
}

static __forceinline int ClampedFrameMs()
{
    if (g_sailingFrameMs < s_minFrameMs) {
        return s_minFrameMs;
    }
    if (g_sailingFrameMs > s_maxFrameMs) {
        return s_maxFrameMs;
    }
    return g_sailingFrameMs;
}

// The rudder (-2 .. 2) that turns a ship from heading towards targetHeading.
static __forceinline short RudderToward(int targetHeading, int heading)
{
    int rudder = (targetHeading - heading) / s_rudderStepTurn;
    if (rudder < -2) {
        rudder = -2;
    } else if (rudder > 2) {
        rudder = 2;
    }
    return (short)rudder;
}

static __forceinline int CellOf(int hi)
{
    return hi / HI_PER_MED / MED_PER_LO;
}

static __forceinline void EndFight(Ship& s)
{
    ClearShipFlags(s, SF_Attacker | SF_Fighting);
    s.opponent = 0;
    s.broadsideTimer = 0;
    s.waitTicks = 0;
}

static __forceinline void AdvanceWorldTime()
{
    if (g_gameFlags & GF_Paused) {
        return;
    }
#ifdef PIRATES_MODERN
    // g_worldRate / 100 game ticks for each sailing tick the frame crosses; a new month when one of them begins it.
    int ticks = SailingTicksCrossed() * (int)(g_worldRate / 100);
    bool newMonth = false;
    for (int i = 0; i < ticks; i++) {
#else
    for (int i = 0; i < g_worldRate / 100; i++) {
#endif
        g_elapsedGameTicks++;
        SpawnCareerShip(-1, CAR_NothingSpecial, -1);
        SpawnCareerShip(-1, CAR_NothingSpecial, -1);
        SpawnCareerShip(-1, CAR_NothingSpecial, -1);
        SpawnCareerShip(-1, CAR_NothingSpecial, -1);
        if (g_elapsedGameTicks % (TICKS_PER_MONTH / 10) == 0) {
            SpawnDeliveryMissionsNearPlayer();
        }
#ifdef PIRATES_MODERN
        if (g_elapsedGameTicks % TICKS_PER_MONTH == 0) {
            newMonth = true;
        }
#endif
    }
#ifdef PIRATES_MODERN
    if (newMonth) {
#else
    if (g_elapsedGameTicks % TICKS_PER_MONTH < g_worldRate / 100) {
#endif
        if (!(g_gameFlags & GF_PassingTime)) {
            QueuePlaySound2D(S2D_Generic_ShipBell, -1, -1, -1, NULL, -1.0f, -1);
        }
        OnNewMonth();
    }
}

// Indian traders bring their goods to the town.
static __forceinline void BringWarCanoeGoods(int shipIndex, int destCity)
{
    CityStats& stats = g_cityStats[destCity];
    stats.wealthLevel += (200 - stats.wealthLevel) / 8;
    City& town = g_cities[destCity];
    town.shopGoods[GT_Food] += g_ships[shipIndex].stock.normal.food;
    town.shopGoods[GT_Luxuries] += g_ships[shipIndex].stock.normal.luxuries;
    town.shopGoods[GT_Goods] += g_ships[shipIndex].stock.normal.goods;
    town.shopGoods[GT_Spice] += g_ships[shipIndex].stock.normal.spice;
    town.shopGoods[GT_Sugar] += g_ships[shipIndex].stock.normal.sugar;
}

// A tick of a map fight between computer ships (or a raider's on a city, enemy -1): the shots, the broadsides and
// their damage, and its end.
static __forceinline void StepMapFight(Ship& s, int enemy, int fightDistance)
{
    eShipFlags flags = s.flags;
    if ((flags & SF_Fighting) && s.broadsideTimer <= 0 && enemy != 0 && s.hullDamage < s_wreckedHull
        && fightDistance < s_fightRange) {
        if (enemy == -1 || (g_ships[enemy].type != ST_None && g_ships[enemy].hullDamage < s_wreckedHull)) {
            if (enemy != -1 && (flags & SF_InView) && rand() % 30 == 0 && s.cannon != 0) {
                FireMapShot(0, s.xPosHi / HI_PER_MED, s.yPosHi / HI_PER_MED, g_ships[s.opponent].xPosHi / HI_PER_MED,
                             g_ships[s.opponent].yPosHi / HI_PER_MED, -1, 1, -1, true);
            }
            int maneuverability = s.maneuverability;
            int reload = (g_shipTypes[s.type].maxCannons + 100) / (maneuverability + 1);
            s.broadsideTimer--;
            if (s.broadsideTimer < -reload) {
                s.broadsideTimer = s.cannon;
                if (s.opponent != -1) {
                    g_ships[s.opponent].hullDamage += rand1(s.cannon * maneuverability / 2);
                    g_ships[s.opponent].sailDamage += rand1(s.maneuverability * s.cannon / 2);
                    s.waitTicks = s_fightWaitTicks;
                    g_ships[s.opponent].waitTicks = s_fightWaitTicks;
                    Ship& target = g_ships[s.opponent];
                    if ((target.flags & (SF_HasTopPirate | SF_HasVillain)) && target.hullDamage >= s_wreckedHull) {
                        target.hullDamage = 90;
                    }
                    Ship& loser = g_ships[s.opponent];
                    if ((!(loser.flags & SF_HasTopPirate) && loser.hullDamage > s_struckDamage)
                        || loser.sailDamage > s_struckDamage) {
                        loser.hullDamage = s_wreckedHull;
                        EndFight(g_ships[s.opponent]);
                        EndFight(s);
                    }
                }
            }
        } else {
            EndFight(s);
        }
    }
    if ((s.flags & SF_Fighting) && s.waitTicks == 0
        && (s.opponent == 0 || s.hullDamage >= s_wreckedHull || fightDistance >= s_fightRange)) {
        EndFight(s);
    }
    while (s.broadsideTimer > 0) {
        if (rand1(s.broadsideTimer) > s.broadsideTimer / 3) {
            break;
        }
        s.broadsideTimer--;
    }
}

#ifdef PIRATES_MODERN
// The fraction of a unit of each ship's turn rate its ease left over (MoveShip), carried to the next frame.
static double s_turnRateCarry[SHIP_COUNT];
#endif

#ifdef PIRATES_DC
// Director's Cut (DC_ShipRoutes): a ship whose route search found nothing. The search only looks within a band
// around the straight line to the destination, so a route that must first lead away (round Cuba) fails: retry with
// a wide band. A random port can sit in a land-locked inlet, so a ship leaving it never finds a route: if the ship is
// not yet in open water, move it to the nearest open-water cell (two cells from land, no reef) within 8 cells and
// steer on from there. Otherwise *dock asks the caller to put a ship within 12 cells of its destination into port
// (as it does with persistent ships) instead of deleting it. Returns the direction to sail, or -1.
static int DcRescueRoute(int shipIndex, int heading, int destX, int destY, int cellX, int cellY, bool* dock)
{
    g_dcSearchSlack = 90;
    int direction = ChooseSailingDirection(heading, shipIndex, destX, destY, cellX, cellY);
    g_dcSearchSlack = 0;
    if (direction != -1) {
        return direction;
    }
    Ship& s = g_ships[shipIndex];
    bool onMap = cellX >= 0 && cellX < MAP_WIDTH && cellY >= 0 && cellY < MAP_HEIGHT;
    if (onMap && g_distFromLandMap[cellX * MAP_HEIGHT + cellY] < 2) {
        for (int r = 1; r <= 8; r++) {
            for (int dx = -r; dx <= r; dx++) {
                for (int dy = -r; dy <= r; dy++) {
                    int nx = cellX + dx;
                    int ny = cellY + dy;
                    if (nx < 0 || nx >= MAP_WIDTH || ny < 0 || ny >= MAP_HEIGHT) {
                        continue;
                    }
                    int cell = nx * MAP_HEIGHT + ny;
                    if (g_distFromLandMap[cell] >= 2 && g_landCountMap[cell] == 0 && !(g_mapFlags[cell] & MF_Reef)) {
                        s.xPosHi = nx * HI_PER_LO + HI_PER_LO / 2;
                        s.yPosHi = ny * HI_PER_LO + HI_PER_LO / 2;
                        return DIR_N;
                    }
                }
            }
        }
    }
    if (abs(cellX - destX) + abs(cellY - destY) <= 12) {
        *dock = true;
    }
    return -1;
}
#endif

void MoveShip(int shipIndex)
{
    Ship& s = g_ships[shipIndex];

    // The ship this one keeps station on: the ship it escorts, or for the fleet the ship ahead of it.
    int leader = s.escortEscorting;
    if (leader > 0 && (g_ships[leader].flags & (SF_Docked | SF_EnteringPort))) {
        leader = 0;
    } else if (leader != 0 && g_ships[abs(leader)].type == ST_None) {
        s.escortEscorting = 0;
        if (s.career == CAR_Escort) {
            s.career = CAR_NothingSpecial;
        }
    }
    if ((g_gameFlags & GF_PassingTime) && shipIndex < FLEET_SIZE) {
        return;
    }

    int followDistance;
    if (shipIndex == 0) {
        g_bLandingPartyOnSite = 0;
        if (g_gameFlags & GF_InLandingParty) {
            MoveLandingParty();
            if (g_player.crew < s_minLandingCrew) {
                EndLandingParty(true);
            }
            if (g_gameFlags & GF_InLandingParty) {
                g_playerXPosLo = CellOf(g_landingParty.xPosHi[0]);
                g_playerYPosLo = CellOf(g_landingParty.yPosHi[0]);
                AdvanceWorldTime();
                return;
            }
        } else if (!(g_gameFlags & GF_Paused) && g_shoreCooldown != 0) {
#ifdef PIRATES_MODERN
            g_shoreCooldown = g_shoreCooldown > SailingTicksCrossed() ? g_shoreCooldown - SailingTicksCrossed() : 0;
#else
            g_shoreCooldown--;
#endif
        }
        if (!(g_gameFlags & GF_Paused)) {
            int previousRudder = s.rudder;
            s.rudder = (short)(GetInputAxis(INPUT_AXIS_X, "Sail") * 2);
            // The WinMM joystick, read only with g_joystickEnabled, which nothing sets. The modern build drops it:
            // its pads steer through GetInputAxis (the left stick), and an XInput pad is also WinMM's joystick 1.
#ifndef PIRATES_MODERN
            if (g_joystickEnabled != 0) {
                JOYINFOEX joystick = {sizeof(JOYINFOEX), JOY_RETURNALL};
                joyGetPosEx(JOYSTICKID1, &joystick);
                if (joystick.dwRpos < 0x6000) {
                    s.rudder = -1;
                }
                if (joystick.dwRpos < 0x3000) {
                    s.rudder = -2;
                }
                if (joystick.dwRpos > 0xa000) {
                    s.rudder = 1;
                }
                if (joystick.dwRpos > 0xd000) {
                    s.rudder = 2;
                }
                if (joystick.dwXpos < 0x6000) {
                    s.rudder = -1;
                }
                if (joystick.dwXpos < 0x3000) {
                    s.rudder = -2;
                }
                if (joystick.dwXpos > 0xa000) {
                    s.rudder = 1;
                }
                if (joystick.dwXpos > 0xd000) {
                    s.rudder = 2;
                }
            }
#endif
            if (s.rudder != 0) {
                s.targetHeading = 0;
            } else if (s.targetHeading != 0) {
                s.rudder = RudderToward(s.targetHeading, s.heading);
            }
            PlayRudderSound(previousRudder, s.rudder);
        }
        g_playerXPosLo = CellOf(s.xPosHi);
        g_playerYPosLo = CellOf(s.yPosHi);
    } else {
        if (leader > 0) {
            const Ship& escorted = g_ships[leader];
            int heading = escorted.heading;
            int dx = escorted.xPosHi - s.xPosHi - SafeGetAxisAlignedDistance(heading, s_shipSpacing);
            int dy = escorted.yPosHi - s.yPosHi
                     - SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, s_shipSpacing);
            int toStation = GetHeadingFromVector(dx / HI_PER_MED, dy / HI_PER_MED);
            s.heading = toStation;
            s.targetHeading = toStation;
            followDistance = GetRoughDistanceFromComponents(dx, dy) * 2 / g_mapViewScale;
        }
        if (shipIndex < FLEET_SIZE || (s.flags & SF_FollowingPlayer)) {
            leader = shipIndex - 2;
            if (leader < 0) {
                leader = 0;
            } else if (leader > 99) {
                leader = 99;
            }
            int following = s.flags & SF_FollowingPlayer;
            if (following || g_ships[leader].hullDamage >= s_wreckedHull) {
                leader = 0;
            }
            int spacing = g_distFromLandMap[g_playerXPosLo * MAP_HEIGHT + g_playerYPosLo];
            if (spacing < 1) {
                spacing = 1;
            } else if (spacing > 4) {
                spacing = 4;
            }
            spacing = spacing * HI_PER_LO / 10;
            // Port and starboard of the flagship's wake by turns.
            int side = g_ships[0].heading + ((shipIndex & 1) ? ANGLE_HALF_TURN : 0) + ANGLE_THREE_QUARTER_TURN;
            int dx = g_ships[leader].xPosHi - s.xPosHi - SafeGetAxisAlignedDistance(side, spacing);
            int dy = g_ships[leader].yPosHi - s.yPosHi - SafeGetAxisAlignedDistance(side + ANGLE_QUARTER_TURN, spacing);
            s.targetHeading = GetHeadingFromVector(dx / HI_PER_MED, dy / HI_PER_MED);
            int distance = GetRoughDistanceFromComponents(dx, dy) / g_mapViewScale;
            if (following) {
                distance *= 2;
            }
            if (shipIndex > 2) {
                followDistance = distance * 2;
            } else {
                followDistance = distance + distance / 2;
            }
        }
        s.rudder = RudderToward(s.targetHeading, s.heading);
    }
    int oldCellX = CellOf(s.xPosHi);
    int oldCellY = CellOf(s.yPosHi);

    if (shipIndex == 0) {
        if (!(g_gameFlags & GF_PassingTime)) {
            int rate = g_baseWorldRate / (((g_gameFlags & GF_HalfScale) != 0) + 1) + 50;
            if (rate < s_minWorldRate) {
                rate = s_minWorldRate;
            } else if (rate > s_maxWorldRate) {
                rate = s_maxWorldRate;
            }
#ifdef PIRATES_MODERN
            // The world rate is the rate a sailing tick, the original's for a frame of up to 33 ms (ClampedFrameMs's
            // floor), eased toward the rate as the original eased it a frame (a sixteenth of the way and a step of 1)
            // over the frame's ticks. The original capped it for the close view and the shore before each frame's
            // easing, so it held there at the cap and a sixteenth of the way on and 1; that is the cap here, at any
            // frame rate.
            if (g_gameFlags & (GF_InLandingParty | GF_Spyglass)) {
                rate = s_landingPartyWorldRate;
                g_worldRate = s_landingPartyWorldRate;
            }
            if (g_gameFlags & GF_Spyglass) {
                rate = s_spyglassWorldRate;
                g_worldRate = s_spyglassWorldRate;
            }
            double ticks = SailingFrameTicks();
            double change = rate - g_worldRate;
            double step = change * EaseOverFrame(1.0 / 16, ticks) + (change > 0.0 ? ticks : change < 0.0 ? -ticks : 0.0);
            if ((change > 0.0 && step > change) || (change < 0.0 && step < change)) {
                step = change;
            }
            g_worldRate += step;
            if (((g_gameFlags & GF_CloseView) || g_shoreCooldown != 0) && rate > s_closeViewWorldRate) {
                int held = s_closeViewWorldRate + (rate - s_closeViewWorldRate) / 16 + 1;
                if (g_worldRate > held) {
                    g_worldRate = held;
                }
            }
#else
            if (g_gameFlags & (GF_InLandingParty | GF_Spyglass)) {
                rate = s_landingPartyWorldRate;
                g_worldRate = s_landingPartyWorldRate;
            }
            if (((g_gameFlags & GF_CloseView) || g_shoreCooldown != 0) && g_worldRate > s_closeViewWorldRate) {
                g_worldRate = s_closeViewWorldRate;
            }
            if (g_gameFlags & GF_Spyglass) {
                rate = s_spyglassWorldRate;
                g_worldRate = s_spyglassWorldRate;
            }
            int change = ClampedFrameMs() * rate / s_minFrameMs - g_worldRate;
            g_worldRate += change / 16 + Sign(change);
#endif
        } else if (s.flags & SF_TippedOff) {
            return;
        }
    } else if ((g_gameFlags & GF_PassingTime) && (s.flags & SF_TippedOff)) {
        return;
    }

    if (shipIndex == 0) {
#ifdef PIRATES_MODERN
        g_textFormatter.SetText("@NUM", (int)g_worldRate);
#else
        g_textFormatter.SetText("@NUM", g_worldRate);
#endif
        int bestHandling = 0;
        for (int i = 0; i < FLEET_SIZE; i++) {
            if (g_ships[i].type != ST_None && g_shipTypes[g_ships[i].type].handling > bestHandling) {
                bestHandling = g_shipTypes[g_ships[i].type].handling;
            }
        }
    }

    // The fleet sails on the flagship's type and the player's wind.
    int windFrom;
    int sailingType;
    if (shipIndex < FLEET_SIZE) {
        windFrom = g_windFromHeading;
        sailingType = g_ships[0].type;
    } else {
        windFrom = g_defaultWindFromHeading;
        sailingType = s.type;
    }
    int speed = GetPointOfSailSpeed(s.heading, windFrom, (eShipType)sailingType);
    if (shipIndex < FLEET_SIZE) {
        speed += (50 - ((g_player.specialists & SP_Navigator) ? 0 : 3) * shipIndex) * 4;
        if (speed < 400) {
            speed += (4 - g_difficulty / ((g_playerSkill == PS_Navigation) + 1)) * (400 - speed) / 4;
        }
        int wind = CalculateWindSpeed(s.xPosHi, s.yPosHi, 0);
        if (speed >= 0) {
#ifdef PIRATES_DC
            // The original reads the low-tier row's handling (type % 9); the Carrack and the Galleass their own rows
            // (2004: ROW).
            int handling =
                g_shipTypes[g_ships[0].type == ST_Carrack || g_ships[0].type == ST_Galleass
                                ? g_ships[0].type
                                : g_ships[0].type % 9]
                    .handling;
#else
            int handling = g_shipTypes[g_ships[0].type % 9].handling;
#endif
            speed = (wind * speed / 12 * handling + (14 - handling) * speed) / 14;
        }
    } else if (speed < 200) {
        speed = 200;
    }
    if ((s.flags & SF_EnteringPort) && speed < 200) {
        speed = 200;
    }
    if (s.upgrades & SU_CottonSails) {
        speed += speed / 4;
    }

    if (shipIndex == 0) {
        g_flagshipStormLevel = STORM_Clear;
    }
    if (shipIndex == 0 || (shipIndex >= FLEET_SIZE && (s.flags & SF_InView))) {
        int stormDistance = GetRoughDistanceFromComponents(g_stormXMed[0] - s.xPosHi / HI_PER_MED,
                                                           g_stormYMed[0] - s.yPosHi / HI_PER_MED) * 4 / 3;
        int stormRadius = g_mapViewScale * 3000 / 2;
        if (shipIndex == 0) {
            g_flagshipStormDistance = stormDistance;
            if (stormDistance < stormRadius) {
                speed += 400;
                g_flagshipStormLevel = STORM_Inside;
                if (stormDistance < g_mapViewScale * 2000 / (g_player.specialItems[IT_Barometer] * 2 + 3)) {
                    g_flagshipStormLevel = STORM_Core;
                    if (!(g_gameFlags & (GF_Paused | GF_InLandingParty | GF_PassingTime))) {
#ifdef PIRATES_MODERN
                        // A sail of the fleet torn each tick the frame crosses.
                        for (int tick = SailingTicksCrossed(); tick > 0; tick--) {
                            Ship& battered = g_ships[rand() % FLEET_SIZE];
                            // Cheat (cheats/CheatCommands.h): the storm does not tear the player's sails.
                            if (battered.sailDamage < 70 && !g_bCheatInvulnerable) {
                                battered.sailDamage++;
                                // The pad: a gust tearing at a sail, at most one every s_stormRumbleGapMs.
                                static double s_stormRumbleNextMs;
                                if (GetElapsedTimeMs() >= s_stormRumbleNextMs) {
                                    s_stormRumbleNextMs = GetElapsedTimeMs() + s_stormRumbleGapMs;
                                    PulseGamepadRumble(0.35f, 250);
                                }
                            }
                        }
#else
                        Ship& battered = g_ships[rand() % FLEET_SIZE];
                        if (battered.sailDamage < 70) {
                            battered.sailDamage++;
                        }
#endif
                    }
                }
            } else if ((float)stormDistance < (float)stormRadius * 1.25f) {
                g_flagshipStormLevel = STORM_Near;
            }
#ifdef PIRATES_MODERN
        } else if (stormDistance < g_mapViewScale * 2000 / 3) {
            for (int tick = SailingTicksCrossed(); tick > 0; tick--) {
                if (s.sailDamage < 50 && rand() % 3 == 0) {
                    s.sailDamage++;
                }
            }
        }
#else
        } else if (stormDistance < g_mapViewScale * 2000 / 3 && s.sailDamage < 50 && rand() % 3 == 0) {
            s.sailDamage++;
        }
#endif
    }

    int handling = g_shipTypes[s.type].handling;
    if (handling < 1) {
        handling = 1;
    } else if (handling > 6) {
        handling = 6;
    }
    int turn = (s.speed + 200) / handling * (s.rudder * ANGLE_DEGREES(5) / 15 / 100);
    int turnGoal;
    if (s.speed < 0 && s.rudder == 0) {
        turnGoal = g_defaultWindFromHeading - s.heading > 0 ? -s_windDriftTurn : s_windDriftTurn;
    } else {
        if (s.flags & SF_EnteringPort) {
            turn *= 2;
            s.turnRate = turn;
        }
        turnGoal = turn;
        if (shipIndex != 0 && shipIndex < FLEET_SIZE) {
            turnGoal *= 2;
            if (abs(s.targetHeading - s.heading) > ANGLE_EIGHTH_TURN) {
                turnGoal *= 2;
            }
        }
    }
#ifdef PIRATES_MODERN
    // The turn rate eases toward the helm's by the original's share a tick ((goal - rate) / 25 / 16 or / 4, times a
    // frame of 33 ms) over the frame's ticks, and the ship turns by the original's turn a tick (the turn rate / 90
    // times the world rate, capped) over them. The original's turn a frame grew with the frame time and with the
    // world rate, itself eased toward the frame time, so its ships turned as tuned only at its own frame rate.
    // The fraction of a unit each frame's ease leaves over is carried: cut off, a short frame's ease came to nothing
    // once the rate was near its goal (within ~55 at 144 frames a second, against ~12 at 32).
    double ticks = SailingFrameTicks();
    double eased = (turnGoal - s.turnRate) * EaseOverFrame(s_minFrameMs / 25.0 / (s.rudder != 0 ? 16 : 4), ticks)
                   + s_turnRateCarry[shipIndex];
    int easedWhole = (int)eased;
    s_turnRateCarry[shipIndex] = eased - easedWhole;
    int turnRate = s.turnRate + easedWhole;
    s.turnRate = turnRate;
    if (!(g_gameFlags & GF_Paused)) {
        double maxRate = shipIndex != 0 ? 500 : 200;
        double rate = g_worldRate;
        if (rate < 0) {
            rate = 0;
        }
        if (rate > maxRate) {
            rate = maxRate;
        }
        s.heading += (int)(ticks * rate * (turnRate / 3 / 30));
    }
#else
    int frameMs = ClampedFrameMs();
    int turnRate = s.turnRate + (turnGoal - s.turnRate) / 25 / (s.rudder != 0 ? 16 : 4) * frameMs;
    s.turnRate = turnRate;
    if (!(g_gameFlags & GF_Paused)) {
        int maxRate = shipIndex != 0 ? 500 : 200;
        int rate = g_worldRate;
        if (rate < 0) {
            rate = 0;
        }
        if (rate > maxRate) {
            rate = maxRate;
        }
        s.heading += ClampedFrameMs() * rate / s_minFrameMs * (turnRate / 3 / 30);
    }
#endif

    if (speed > 0) {
        if (shipIndex >= FLEET_SIZE && speed < 300) {
            speed = 300;
        }
    } else if (s.rudder == 0) {
        speed *= 2;
    }
    speed += abs(turnRate) * speed * -2 / ANGLE_DEGREES(5);
    if (abs(g_defaultWindFromHeading - s.heading) <= ANGLE_DEGREES(60)) {
        speed = (s.maneuverability + 6) * speed / 10;
    } else {
        int maneuverability = s.maneuverability;
        if (maneuverability < 2) {
            maneuverability = 2;
        } else if (maneuverability > 4) {
            maneuverability = 4;
        }
        speed = (maneuverability + 2) * speed / 6;
    }

    if (shipIndex == 0) {
        if (!(g_player.gameFlags & PGF_FullSails)) {
            speed += speed / -3;
        }
        if (((g_gameFlags & GF_ShortOfCrew) || (g_fleetStragglerFlags & s_stragglerBehind)) && speed > 0) {
            speed /= 2;
        }
        if ((g_fleetStragglerFlags & s_stragglerLost) && speed > 0) {
            speed /= 2;
        }
        if (g_nearestTownDistance < 120 && speed > 0) {
            speed += 200;
        }
#ifdef PIRATES_MODERN
        if (SailingTickDue(8, 0)) {
#else
        if ((g_sailingFrameCount & 7) == 0) {
#endif
            g_fleetStragglerFlags = 0;
        }
        if (g_nearestTownDistance < 100 && g_ships[0].speed < 0) {
            g_ships[0].speed = 0;
            speed = 0;
        }
    } else if (shipIndex < FLEET_SIZE || (s.flags & SF_FollowingPlayer)) {
        eShipFlags flags = s.flags | SF_Escorting;
        s.flags = flags;
        int keepUp = followDistance / 1000 * g_ships[0].speed / 333;
        if (speed > keepUp) {
            speed = keepUp;
        }
        if (flags & SF_FollowingPlayer) {
            s.speed = keepUp;
            speed = keepUp;
        } else {
            if (followDistance > s_stragglerBehindDistance) {
                g_fleetStragglerFlags |= s_stragglerBehind;
            }
            if (followDistance > s_stragglerLostDistance) {
                g_fleetStragglerFlags |= s_stragglerLost;
                g_textFormatter.SetText("Wait for me!");
                DrawWorldText(g_strBuffer, 0xff000000, s.xPosHi / HI_PER_MED, s.yPosHi / HI_PER_MED - 500, 500, 0,
                              (int)(((g_gameFlags & GF_CloseView) ? -90 : -70) * ANGLE_UNITS_PER_DEGREE),
                              g_worldTextHeading, 500, 12, 0);
            }
        }
    } else if (leader > 0) {
        speed = g_ships[leader].speed * followDistance / s_shipSpacing;
        s.speed = speed;
    }

    int currentSpeed = s.speed;
    if (currentSpeed > 0 && speed > 0) {
        int fullStrength = (10 - g_difficulty) * 30;
        speed = (-s.sailDamage - s.hullDamage / 2 + fullStrength) * speed / fullStrength;
    }
#ifdef PIRATES_DC
    // The Galleass's oars: the light-air speed, which the hull's damage fades toward the wreck point below and the
    // sails' damage does not touch; a wrecked hull below still stops them. The oars are hers only with the fuller
    // complement - twice her minimum crew - and the fleet sails on the flagship's type, so the flagship's crew mans them.
    if (g_ships[0].type == ST_Galleass && shipIndex < FLEET_SIZE && g_ships[0].crewCount >= DcGalleassOarCrew()) {
        speed += DcGalleassRowSpeed(CalculateWindSpeed(s.xPosHi, s.yPosHi, 0), s.hullDamage);
    }
#endif
    if (s.hullDamage >= s_wreckedHull) {
        speed = 0;
    }
#ifdef PIRATES_MODERN
    // Cheat (cheats/CheatCommands.h): the flagship's speed times a factor; the fleet follows the flagship's.
    if (shipIndex == 0) {
        speed = speed * g_cheatFleetSpeedPercent / 100;
    }
#endif
    int paused = g_gameFlags & GF_Paused;
    if (!paused) {
#ifdef PIRATES_MODERN
        // Eased as the original's a tick, once for each tick the frame crosses.
        for (int tick = SailingTicksCrossed(); tick > 0; tick--) {
            int change = speed - s.speed;
            s.speed = ((shipIndex != 0) + 1) * change / g_shipTypes[s.type].handling / 6 + s.speed + Sign(change);
        }
#else
        int change = speed - currentSpeed;
        s.speed = ((shipIndex != 0) + 1) * change / g_shipTypes[s.type].handling / 6 + currentSpeed + Sign(change);
#endif
    }
    if ((g_gameFlags & (GF_InLandingParty | GF_PassingTime)) && shipIndex < FLEET_SIZE) {
        return;
    }
    if (paused) {
        return;
    }

    if (s.waitTicks == 0) {
        int step = s.speed;
        int heading = s.heading;
#ifdef PIRATES_MODERN
        // The original's step a tick (through the world rate a tick) over the frame's ticks.
        double advance = g_worldRate * SailingFrameTicks() * g_mapViewScale * 5 / 4 / 30;
        int x = (int)(SafeGetAxisAlignedDistance(heading, step) * advance) + s.xPosHi;
        int y = (int)(SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, step) * advance) + s.yPosHi;
#else
        int x = SafeGetAxisAlignedDistance(heading, step) * g_worldRate * g_mapViewScale * 5 / 4 / 30 + s.xPosHi;
        int y = SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, step) * g_worldRate * g_mapViewScale * 5 / 4
                    / 30
                + s.yPosHi;
#endif
        bool blocked = false;
        if (shipIndex == 0) {
            int xMed = x / HI_PER_MED;
            int yMed = y / HI_PER_MED;
            if ((int)g_pLandscapeManager->GetGroundHeight(true, (float)xMed, (float)yMed, true) != 0
                || g_pLandscapeManager->IsSurfaceTypeAt((float)xMed, (float)yMed, g_noSailSurfaceTypes, false)
                || (g_shoreCooldown == 0 && g_nearestTownDistance < 50)) {
                blocked = true;
            }
            if (blocked && g_shoreCooldown == 0) {
                // Land ahead: a port to enter, a shore to land on, or a coast to turn away from.
                int city = GetClosestCityMed(s.xPosHi / HI_PER_MED, s.yPosHi / HI_PER_MED, -1, 2000, CF_Invisible);
                if (city == -1) {
                    if (PlaceLandingParty()) {
                        g_textFormatter.SetText("Do you wish to form a landing party and go ashore?\n No, sail away.\n Yes, "
                                          "we'll anchor here.\n");
                        WordWrap(s_snapToTextLines, 0);
                        int answer = ShowMessageBox(g_hudWidth / 4, g_hudHeight / 8 + 1, "snap", 0, -1,
                                                           NULL, NULL, -1, 0, 0);
                        if (answer == 1 && g_player.crew >= s_minLandingCrew) {
                            StartLandingParty(true);
                            g_ships[0].turnRate = 0;
                        } else {
                            if (answer == 1) {
                                g_textFormatter.SetText("You must have at least 10 crew members to form a landing party.\n");
                                WordWrap(s_snapToTextLines, 0);
                                ShowMessageBox(g_hudWidth / 4, g_hudHeight / 8 + 1, "snap", 0, -1, NULL,
                                                      NULL, -1, 0, 0);
                            }
                            for (int i = 0; i < SHIP_COUNT; i++) {
                                if (i < FLEET_SIZE || (g_ships[i].flags & SF_FollowingPlayer)) {
                                    g_ships[i].heading += ANGLE_HALF_TURN;
                                }
                            }
                            g_shoreCooldown = s_declinedLandingCooldown;
                        }
                    } else if (!IsInputActive(INPUT_KEY_VIRTUAL + VK_LEFT, "Sail")
                               && !IsInputActive(INPUT_KEY_VIRTUAL + VK_DOWN, "Sail")) {
#ifdef PIRATES_MODERN
                        g_ships[0].heading +=
                            (int)(((g_ships[0].xPosHi & 0x32) ? -1 : 1) * s_coastTurn * SailingFrameTicks());
#else
                        g_ships[0].heading += ((g_ships[0].xPosHi & 0x32) ? -1 : 1) * s_coastTurn;
#endif
                    }
#ifdef PIRATES_MODERN
                } else if (IsSmallIslandTown(city) && IsFixEnabled(FIX_SmallIslandLanding)) {
                    ArriveAtSmallIsland(city);
#endif
                } else {
                    EnterPortFromSeaInline(city);
                }
            }
        }
        if (!blocked) {
            s.xPosHi = x;
            s.yPosHi = y;
        }
    } else {
        eShipFlags flags = s.flags;
#ifdef PIRATES_MODERN
        // The original's game ticks a tick, once for each tick the frame crosses: the same steps, so a raid ends as
        // the original's did, only when they land on its last tick (the raider's test below).
        s.waitTicks -= (short)(SailingTicksCrossed() * (int)(g_worldRate / 100));
#else
        s.waitTicks -= g_worldRate / 100;
#endif
        if ((flags & SF_InView) && s.waitTicks > 300) {
            s.waitTicks = 300;
        }
        if ((flags & SF_InView) && s.missionIndex > 0
            && g_missions[s.missionIndex].detailedType == MT_DefeatMontalban) {
            s.waitTicks = 0;
        }
        if (s.waitTicks <= 0) {
            s.waitTicks = 0;
            if (flags & SF_Docked) {
                if (flags & SF_HasTopPirate) {
                    // A top pirate sails out of his port only when the player comes near.
                    if (GetRoughDistanceBetweenShips(shipIndex, 0) >= 16 || (g_gameFlags & GF_PassingTime)) {
                        s.waitTicks += rand() % 750;
                        return;
                    }
                    do {
                        s.destinationCity = GetClosestCity(g_playerXPosLo, g_playerYPosLo, (1 << (rand() % 4)) | NM_Spanish,
                                                           ANY_DISTANCE, CF_Invisible | CF_NoHarbour | CF_Inland);
                    } while (s.destinationCity == -1);
                    ClearShipFlags(s, SF_Docked | SF_EnteringPort | SF_ReturningHome);
                    s.nearestCity = 0;
                }
                flags = s.flags;
                if (flags & SF_TreasureFleet) {
                    s.destinationCity = (short)g_treasureShipCity;
                    if (s.destinationCity == -1) {
                        EndShipGroupMission(shipIndex, MS_ShipArrived);
                        return;
                    }
                }
                if (flags & SF_HasVillain) {
                    int tries = 0;
                    int city;
                    eCityFlags cityFlags;
                    do {
                        do {
                            city = rand() % MAJOR_CITIES;
                        } while (g_cityStats[city].nation != NAT_Spanish && ++tries < 1000);
                        cityFlags = g_cityStats[city].flags;
                    } while (!(cityFlags & CF_HasPort) || GetRoughDistanceBetweenCities(city, s.startingCity) > 154
                             || (cityFlags & (CF_Invisible | CF_NoHarbour)) || city == s.destinationCity);
                    flags = (s.flags & ~(SF_Docked | SF_EnteringPort | SF_ReturningHome)) | SF_Rumoured;
                    s.destinationCity = (short)city;
                    s.flags = flags;
                    s.nearestCity = 0;
                }
                int now = g_elapsedGameTicks;
                if (s.destinationCity == s.startingCity) {
                    s.waitTicks = rand() % 500 + 200;
                    if (s.flags & SF_TreasureFleet) {
                        bool fleetHome = true;
                        for (int i = FLEET_SIZE; i < SHIP_COUNT; i++) {
                            if (g_ships[i].type != ST_None
                                && (g_ships[i].flags & (SF_TreasureFleet | SF_Docked)) == SF_TreasureFleet) {
                                fleetHome = false;
                            }
                        }
                        if (fleetHome) {
                            SelectNewTreasureShipCity();
                        }
                    }
                } else {
                    int escort = s.escortEscorting;
                    if (escort > 0 && (g_ships[escort].flags & SF_Docked)) {
                        s.waitTicks = 100;
                    } else {
                        int heading = DirectionToHeading(g_cities[s.startingCity].shipLaunchDirection);
                        ClearShipFlags(s, SF_Docked | SF_EnteringPort);
                        s.createdTime = now;
                        s.targetHeading = heading;
                        s.heading = heading;
                        if (escort < 0) {
                            g_ships[-escort].waitTicks = 10;
                        }
                        s.createdTime = now;
                    }
                }
            }
        }
        if (s.waitTicks != 0 && !(s.flags & SF_Fighting)) {
            DrawMapShip(shipIndex);
            return;
        }
    }
    if (shipIndex == 0) {
        AdvanceWorldTime();
        return;
    }

    DrawMapShip(shipIndex);
    if (s.type == ST_None) {
        return;
    }
    int x = s.xPosHi;
    int y = s.yPosHi;
    int cellX = CellOf(x);
    int cellY = CellOf(y);
    int playerDistance = GetRoughDistanceFromComponents(x - g_ships[0].xPosHi, y - g_ships[0].yPosHi) * 2 / 1000 / 10
                         / g_mapViewScale;
    int enemy = s.opponent;
    int fightDistance = 0;
    if (enemy != 0) {
        fightDistance = GetRoughDistanceFromComponents(x - g_ships[enemy].xPosHi, y - g_ships[enemy].yPosHi) / 1000 / 10
                        / g_mapViewScale;
    }

#ifdef PIRATES_MODERN
    // A map fight's tick, once for each tick the frame crosses.
    for (int tick = SailingTicksCrossed(); tick > 0; tick--) {
        StepMapFight(s, enemy, fightDistance);
    }
#else
    StepMapFight(s, enemy, fightDistance);
#endif
    if (shipIndex < FLEET_SIZE) {
        goto sinking;
    }

    if (playerDistance > s_colorsResetRange) {
        ClearShipFlags(s, SF_ColorsAnnounced);
    }
    if (playerDistance < g_nearestShipDistance && IsShipApproachable(shipIndex)) {
        g_nearestShip = shipIndex;
        g_nearestShipDistance = playerDistance;
    }
    {
        x = s.xPosHi;
        y = s.yPosHi;
        int nearestShip = -1;
        int nearestCity = -1;
        int cityDistance = s_farAway;
        int distance = GetRoughDistanceFromComponents(x - g_ships[0].xPosHi, y - g_ships[0].yPosHi) / HI_PER_MED;
        if (!(s.flags & (SF_AttackOffered | SF_FollowingPlayer)) && distance < s_attackOfferRange
            && g_shoreCooldown <= 0 && g_nearestTownDistance > 200) {
            g_attackPromptDelay = 1;
            SetShipFlags(s, SF_AttackOffered);
        }
        if (distance > s_attackOfferResetRange) {
            ClearShipFlags(s, SF_AttackOffered);
        }

        // What to watch: the nearest ship (or the one being chased) and the nearest city. Rescanned every eighth
        // tick, staggered by ship.
        int shipDistance = s_farAway;
        int watched;
#ifdef PIRATES_MODERN
        if (s.nearestCity != 0 && !SailingTickDue(8, shipIndex)) {
#else
        if (s.nearestCity != 0 && (g_sailingFrameCount + shipIndex) % 8 != 0) {
#endif
            watched = s.watchedShip;
            shipDistance = GetRoughDistanceFromComponents(x - g_ships[watched].xPosHi, y - g_ships[watched].yPosHi);
            nearestCity = s.nearestCity;
            cityDistance =
                GetRoughDistanceFromComponents(x / HI_PER_MED - g_cityStats[nearestCity].xPosLo * MED_PER_LO,
                                               y / HI_PER_MED - g_cityStats[nearestCity].yPosLo * MED_PER_LO);
        } else {
            g_shipsInView = (s.flags & SF_InView) != 0;
            for (int i = (g_gameFlags & GF_PassingTime) ? FLEET_SIZE : 0; i < SHIP_COUNT; i++) {
                const Ship& other = g_ships[i];
                if (other.type == ST_None || i == shipIndex || other.hullDamage >= s_wreckedHull
                    || (other.flags & (SF_Plundered | SF_Docked)) || g_elapsedGameTicks - other.createdTime < 50) {
                    continue;
                }
                if (other.flags & SF_InView) {
                    g_shipsInView++;
                }
                if (i == 0 || i >= FLEET_SIZE) {
                    int d = GetRoughDistanceFromComponents(x - other.xPosHi, y - other.yPosHi);
                    if (d < shipDistance) {
                        shipDistance = d;
                        nearestShip = i;
                    }
                }
            }
            // Two traders sailing close together the same way become one.
            if (s.career == CAR_NothingSpecial && s.missionIndex <= 0 && !(s.flags & SF_InView)
                && shipDistance < s_mergeDistance && g_ships[nearestShip].career != CAR_Escort
                && (s.destinationCity == g_ships[nearestShip].destinationCity
                    || abs(s.heading - g_ships[nearestShip].heading) < ANGLE_DEGREES(15))) {
                EndShipGroupMission(shipIndex, MS_ShipArrived);
                return;
            }
            if (s.targetShip > 0) {
                int chased = s.targetShip;
                if (g_ships[chased].type == ST_None) {
                    s.targetShip = 0;
                } else {
                    eShipFlags chaserFlags = s.flags & ~SF_ReturningHome;
                    s.flags = chaserFlags;
                    const Ship& prey = g_ships[chased];
                    nearestShip = chased;
                    shipDistance = GetRoughDistanceFromComponents(x - prey.xPosHi, y - prey.yPosHi);
                    if (shipDistance < s_chaseLeadRange && !(chaserFlags & SF_Fighting)) {
                        int preyHeading = prey.heading;
                        s.targetHeading = GetHeadingFromVector(
                            SafeGetAxisAlignedDistance(preyHeading, shipDistance) + (prey.xPosHi - x),
                            SafeGetAxisAlignedDistance(preyHeading + ANGLE_QUARTER_TURN, shipDistance)
                                + (prey.yPosHi - y));
                    }
                }
            }
            watched = nearestShip;
            // A top pirate whose treasure the player took goes after the player.
            if ((s.flags & SF_HasTopPirate) && (s.flags & SF_InView) && s.hullDamage < 25 && s.sailDamage < 25
                && (g_topPirates[s.stock.topPirate.topPirateOwner].flags & TPF_PlayerGotTreasure)
                && !(g_gameFlags & GF_PassingTime)) {
                shipDistance = GetRoughDistanceFromComponents(x - g_ships[0].xPosHi, y - g_ships[0].yPosHi);
                watched = 0;
            }
            s.watchedShip = (short)watched;
            for (int city = 0; city < MAJOR_CITIES; city++) {
                if (g_cityStats[city].flags & (CF_Invisible | CF_NoHarbour)) {
                    continue;
                }
                int d = GetRoughDistanceFromComponents(x / HI_PER_MED - g_cityStats[city].xPosLo * MED_PER_LO,
                                                       y / HI_PER_MED - g_cityStats[city].yPosLo * MED_PER_LO);
                if (d < cityDistance) {
                    nearestCity = city;
                    cityDistance = d;
                }
            }
            if (s.destinationCity > MAJOR_CITY_COUNT) {
                int city = s.destinationCity;
                int d = GetRoughDistanceFromComponents(x / HI_PER_MED - g_cityStats[city].xPosLo * MED_PER_LO,
                                                       y / HI_PER_MED - g_cityStats[city].yPosLo * MED_PER_LO);
                if (d < cityDistance) {
                    cityDistance = d;
                    nearestCity = city;
                }
            }
            s.nearestCity = (short)nearestCity;
        }
        shipDistance /= HI_PER_MED;

        // A warship near the coast turns off a ship crossing its bow.
        if (g_distFromLandMap[cellX * MAP_HEIGHT + cellY] > 1 && shipDistance < s_bowCrossRange && (s.flags & SF_InView)
            && !(s.flags & (SF_EnteringPort | SF_HasTopPirate)) && s.career != CAR_PirateHunter && s.targetShip <= 0) {
            const Ship& other = g_ships[watched];
            int otherX = other.xPosHi;
            int dy = other.yPosHi - y;
            int heading = s.heading;
            if (abs(GetHeadingFromVector(otherX - x, dy) - heading) < ANGLE_DEGREES(30)) {
                int otherSpeed = other.speed;
                int otherHeading = other.heading;
                int aheadX = SafeGetAxisAlignedDistance(
                                 otherHeading, ((watched == 0 && g_player.nShips != 1) ? 0 : 2) * otherSpeed * 1000)
                             + otherX;
                int aheadY = SafeGetAxisAlignedDistance(otherHeading + ANGLE_QUARTER_TURN,
                                                        ((watched == 0 && g_player.nShips != 1) ? 0 : 2) * otherSpeed
                                                            * 1000);
                s.targetHeading =
                    heading - Sign(GetHeadingFromVector(aheadX - x, aheadY + dy) - heading) * ANGLE_DEGREES(30);
            }
        }

        if (shipDistance < cityDistance && !(s.flags & SF_ReturningHome)
            && (watched > 0
                || ((s.flags & SF_HasTopPirate)
                    && (g_topPirates[s.stock.topPirate.topPirateOwner].flags & TPF_PlayerGotTreasure)))) {
            eShipFlags attackerFlags = s.flags;
            Ship& other = g_ships[watched];
            if (s.hullDamage < s_damagedDamage && s.sailDamage < s_damagedDamage && other.nation != NAT_Pirate
                && ((g_warPeace[s.nation * 8 + other.nation] == WP_War
                     && ((s.career == CAR_Privateer && s.cannon >= other.cannon) || s.career == CAR_Raider))
                    || s.targetShip == watched)
                && shipDistance < s_attackRange) {
                int lead = shipDistance * 3 / 4 * 1000;
                s.targetHeading = GetHeadingFromVector(
                    SafeGetAxisAlignedDistance(other.heading, lead) + (other.xPosHi - x),
                    SafeGetAxisAlignedDistance(other.heading + ANGLE_QUARTER_TURN, lead) + (other.yPosHi - y));
                if (shipDistance < g_mapViewScale * 1000 / 6) {
                    if (watched != 0) {
                        if ((attackerFlags & (SF_HasTopPirate | SF_Fighting)) == SF_HasTopPirate) {
                            TopPirate& pirate = g_topPirates[s.stock.topPirate.topPirateOwner];
                            pirate.shipsCaptured++;
                            pirate.goldPlundered += other.stock.normal.gold;
                        }
                        int broadside = GetHeadingFromVector(other.xPosHi - x, other.yPosHi - y) + ANGLE_QUARTER_TURN;
                        s.targetHeading = broadside;
                        s.waitTicks = s_fightWaitTicks;
                        s.opponent = (short)watched;
                        s.flags = attackerFlags | SF_Attacker | SF_Fighting;
                        other.waitTicks = s_fightWaitTicks;
                        eShipFlags otherFlags = other.flags;
                        other.targetHeading = broadside;
                        other.opponent = (short)shipIndex;
                        other.flags = (otherFlags & ~SF_FollowingPlayer) | SF_Fighting;
                    }
                } else {
                    EndFight(s);
                }
            }
            // Traders and smugglers run from privateers and raiders of an enemy nation.
            if (shipDistance < g_mapViewScale * 2400 && s.missionIndex <= 0
                && (s.career == CAR_NothingSpecial || s.career == CAR_Smuggler || (s.flags & SF_HasTopPirate))
                && g_warPeace[s.nation * 8 + g_ships[watched].nation] == WP_War
                && (g_ships[watched].career == CAR_Privateer || g_ships[watched].career == CAR_Raider)) {
                s.targetHeading = GetHeadingFromVector(s.xPosHi - g_ships[watched].xPosHi,
                                                       s.yPosHi - g_ships[watched].yPosHi);
            }
        } else {
            int career = s.career;
            if (career == CAR_Privateer
                && (cityDistance < s_privateerPortRange || s.hullDamage >= s_damagedDamage || s.sailDamage > s_damagedDamage)) {
                SendShipToNearestPort(shipIndex);
            }
            // A raider bombards an enemy city it passes, then sails home.
            if (career == CAR_Raider && cityDistance < s_raiderBombardRange
                && g_warPeace[s.nation * 8 + g_cityStats[nearestCity].nation] == WP_War
                && s.hullDamage < s_damagedDamage && s.sailDamage < s_damagedDamage && !(s.flags & SF_ReturningHome)) {
                eShipFlags raiderFlags = s.flags;
                if (s.waitTicks == 0) {
                    int cityXMed = g_cityStats[nearestCity].xPosLo * MED_PER_LO;
                    int cityYMed = g_cityStats[nearestCity].yPosLo * MED_PER_LO;
                    int xMed = x / HI_PER_MED;
                    int yMed = y / HI_PER_MED;
                    s.targetHeading = GetHeadingFromVector(cityXMed - xMed, cityYMed - yMed) + ANGLE_QUARTER_TURN;
                    s.waitTicks = 500;
                    s.flags = raiderFlags | SF_Attacker | SF_Fighting;
                    s.opponent = -1;
                    if ((raiderFlags & SF_InView) && s.cannon != 0) {
                        FireMapShot(10, xMed, yMed, cityXMed, cityYMed, -1, 1, -1, true);
                    }
                } else if (s.waitTicks == 1) {
                    s.flags = raiderFlags & ~(SF_Attacker | SF_Fighting);
                    SendShipToNearestPort(shipIndex);
                    CityStats& raided = g_cityStats[nearestCity];
                    raided.wealthLevel -= raided.wealthLevel / 10;
                    raided.garrisonLevel -= raided.garrisonLevel / 4;
                    g_cities[nearestCity].angerAtPlayer += 50;
                    s.opponent = 0;
                    s.broadsideTimer = 0;
                    s.waitTicks = 0;
                    if (s.missionIndex > 0) {
                        HandleMissionOutcome(s.missionIndex, MS_ShipArrived);
                    }
#ifdef PIRATES_DC
                    if (IsDcEnabled(DC_FamousPirates) && (s.flags & SF_HasTopPirate)) {
                        DcTopPirateSack(shipIndex, nearestCity);
                    }
                    if (raided.type == CT_Settlement && DcCaptureAllowed(s, nearestCity)) {
#else
                    if (raided.type == CT_Settlement) {
#endif
                        raided.nation = (char)s.nation;
                        AddLogEvent(LE_NationCapturedSettlement, s.nation, nearestCity, 0);
                    }
                }
            }
        }
    }

    if ((s.career == CAR_Privateer || s.career == CAR_Raider)
        && (s.hullDamage >= s_damagedDamage || s.sailDamage >= s_damagedDamage)) {
        SendShipToNearestPort(shipIndex);
    }
    if (s.nation == NAT_Pirate && (s.flags & SF_Persistent) && (s.hullDamage != 0 || s.sailDamage != 0)) {
        SendShipToNearestPort(shipIndex);
    }
    {
        cellX = CellOf(s.xPosHi);
        cellY = CellOf(s.yPosHi);
        eShipFlags flags = s.flags;
        if (flags & SF_FollowingPlayer) {
            // A ship following the player gives up when the detour has grown too long.
            int city = s.destinationCity;
            bool keepFollowing = false;
            if (GetRoughDistanceFromComponents(g_cityStats[city].xPosLo - cellX, g_cityStats[city].yPosLo - cellY) > 6) {
                int legLength = GetRoughDistanceBetweenCities(s.destinationCity, s.startingCity);
                if (legLength >= GetRoughDistanceToCity(s.destinationCity, shipIndex)
                                     + (g_elapsedGameTicks - s.createdTime) / 250 - 4
                    && !(g_gameFlags & GF_PassingTime)) {
                    keepFollowing = true;
                }
            }
            if (!keepFollowing) {
                s.flags = flags & ~SF_FollowingPlayer;
            }
        }
        if (cellX < 0 || cellY < 0 || cellX >= MAP_WIDTH || cellY >= MAP_HEIGHT) {
            if (s.flags & SF_HasTopPirate) {
                // A top pirate who sails off the map comes back from the port nearest the player.
                int city;
#ifdef PIRATES_BUGFIX
                // The original rolls until the roll is the nearest port, forever when there is none (-1) or it is
                // not one of the first MAJOR_CITY_COUNT; then take that port, or with none any major city.
                int nearest = GetClosestCity(CellOf(g_ships[0].xPosHi), CellOf(g_ships[0].yPosHi), -1, ANY_DISTANCE,
                                             CF_Invisible | CF_NoHarbour | CF_Inland);
                if (nearest >= MAJOR_CITIES) {
                    city = nearest;
                } else if (nearest < 0) {
                    city = rand() % MAJOR_CITIES;
                } else {
                    do {
                        city = rand() % MAJOR_CITIES;
                    } while (city != nearest);
                }
#else
                do {
                    city = rand() % MAJOR_CITIES;
                } while (GetClosestCity(CellOf(g_ships[0].xPosHi), CellOf(g_ships[0].yPosHi), -1, ANY_DISTANCE,
                                        CF_Invisible | CF_NoHarbour | CF_Inland) != city);
#endif
                int portX = g_cityStats[city].xPosLo * HI_PER_LO;
                int portY = g_cityStats[city].yPosLo * HI_PER_LO;
                int heading = DirectionToHeading(g_cities[city].shipLaunchDirection);
                s.xPosHi = portX;
                s.yPosHi = portY;
                s.targetHeading = heading;
                s.heading = heading;
                s.speed = 300;
                s.xPosHi = SafeGetAxisAlignedDistance(heading, s_shipSpacing) + portX;
                s.yPosHi = SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, s_shipSpacing) + portY;
                return;
            }
            EndShipGroupMission(shipIndex, MS_ShipLost);
            return;
        }
        if ((cellX == oldCellX && cellY == oldCellY && !(s.flags & (SF_EnteringPort | SF_SnapToCourse))) || leader > 0
            || (s.flags & (SF_FollowingPlayer | SF_Fighting))) {
            goto sinking;
        }

        if (s.career == CAR_Raider && g_warPeace[s.nation * 8 + g_cityStats[s.destinationCity].nation] != WP_War) {
            SendShipToNearestPort(shipIndex);
        }
        // Where the ship is going: the cell off its port's harbour (the port itself once it is there), or a ship.
        flags = s.flags;
        int destCity = s.destinationCity;
        int approach = (flags & SF_EnteringPort) ? 0 : 1;
        int destX = g_dirToXOffset[g_cities[destCity].shipLaunchDirection] * approach + g_cityStats[destCity].xPosLo;
        int destY = g_dirToYOffset[g_cities[destCity].shipLaunchDirection] * approach + g_cityStats[destCity].yPosLo;
        int portCity = destCity;
        if (flags & SF_ReturningHome) {
            int home = s.startingCity;
            destX = g_dirToXOffset[g_cities[home].shipLaunchDirection] * approach + g_cityStats[home].xPosLo;
            destY = g_dirToYOffset[g_cities[home].shipLaunchDirection] * approach + g_cityStats[home].yPosLo;
            if (GetRoughDistanceFromComponents(destX - oldCellX, destY - oldCellY) > 3) {
                s.flags = flags & ~SF_EnteringPort;
            }
            portCity = home;
        }
        int career = s.career;
        if (career == CAR_Raider) {
            portCity = s.startingCity;
        }
        if (career == CAR_Privateer && s.hullDamage < s_damagedDamage && s.sailDamage < s_damagedDamage
            && !(s.flags & SF_ReturningHome)) {
            // A privateer hunts the nearest ship of a nation at war with its own.
            int bestDistance = s_farAway;
            int prey = -1;
            for (int i = FLEET_SIZE; i < SHIP_COUNT; i++) {
                const Ship& other = g_ships[i];
                if (other.type == ST_None || (other.flags & (SF_Plundered | SF_Docked))
                    || g_warPeace[s.nation * 8 + other.nation] != WP_War) {
                    continue;
                }
                int d = GetRoughDistanceFromComponents(s.xPosHi - other.xPosHi, s.yPosHi - other.yPosHi);
                if (d < bestDistance) {
                    prey = i;
                    bestDistance = d;
                }
            }
            if (prey == -1) {
#ifdef PIRATES_DC
                // Director's Cut: the original's pirates are always at war with the four crowns; with the pirates in
                // the diplomacy a top pirate can find no prey at all, and must not vanish for it: he sails home.
                if (IsDcEnabled(DC_FamousPirates) && (s.flags & SF_HasTopPirate)) {
                    s.flags = (eShipFlags)(s.flags | SF_ReturningHome);
                    s.destinationCity = s.startingCity;
                    destX = g_cityStats[s.startingCity].xPosLo;
                    destY = g_cityStats[s.startingCity].yPosLo;
                    approach = -1;
                } else
#endif
                s.type = ST_None;
            } else {
                destX = CellOf(g_ships[prey].xPosHi);
                destY = CellOf(g_ships[prey].yPosHi);
                if (destX == cellX && destY == cellY) {
                    s.startingCity = (short)GetCityNearShip(shipIndex);
                    destX = g_cityStats[s.startingCity].xPosLo;
                    destY = g_cityStats[s.startingCity].yPosLo;
                }
                approach = -1;
            }
        }
        if (s.targetShip > 0 && s.hullDamage < s_damagedDamage) {
            const Ship& chased = g_ships[s.targetShip];
            int direction = ((chased.heading >> 28) + 1) >> 1 & 7;
            destX = (chased.xPosHi / HI_PER_MED + 500) / MED_PER_LO + g_dirToXOffset[direction];
            destY = (chased.yPosHi / HI_PER_MED + 500) / MED_PER_LO + g_dirToYOffset[direction];
            approach = -1;
        }

        if (career == CAR_PirateHunter) {
            // A pirate hunter steers for the player for as long as it stays within reach of its home port.
            int home = s.startingCity;
            destX = g_playerXPosLo;
            destY = g_playerYPosLo;
            if (GetRoughDistanceToCity(home, shipIndex) > GetOverallCityAnger(home)
                || (g_gameFlags & GF_PassingTime)
                || g_ships[0].hullDamage > (10 - g_player.favorWithNations[s.nation]) * 5) {
                s.career = CAR_Raider;
                SendShipToNearestPort(shipIndex);
            }
        } else if ((abs(cellX - destX) <= 1 && abs(cellY - destY) <= 1) || (s.flags & SF_EnteringPort)) {
            if (career == CAR_Raider && !(s.flags & SF_ReturningHome) && destCity > MAJOR_CITY_COUNT) {
                // A raider at an enemy settlement takes it, unless the governor's daughter has been kidnapped.
                int nation = s.nation;
                if (g_warPeace[nation * 8 + g_cityStats[destCity].nation] == WP_War
                    && g_cities[destCity].romanceProgress < RP_Kidnapped
#ifdef PIRATES_DC
                    && DcCaptureAllowed(s, destCity)
#endif
                    ) {
                    g_cityStats[destCity].nation = (char)s.nation;
                    AddLogEvent(LE_NationCapturedSettlement, nation, destCity, 0);
                    if ((s.flags & SF_InView) && !(g_gameFlags & GF_PassingTime)) {
                        QueuePlaySound2D(S2D_Sailing_ECannon, -1, -1, -1, NULL, -1.0f, -1);
                    }
                    int captured = s.destinationCity;
                    g_cityStats[captured].flags =
                        (g_cityStats[captured].flags & ~CF_PlayerInstalledGovernor) | CF_ChangedHands;
                    g_cities[captured].romanceProgress = RP_None;
                }
                SendShipToNearestPort(shipIndex);
            } else {
                flags = s.flags;
                if (!(flags & SF_EnteringPort)) {
                    if (approach != -1) {
                        s.flags = flags | SF_EnteringPort;
                        g_cityLastShipTicks[destCity] = g_elapsedGameTicks;
                        if (flags & SF_InView) {
                            s.flags = (flags | SF_EnteringPort) & ~SF_MissionUnseen;
                        }
                    }
                } else {
                    if (s.type == ST_WarCanoe) {
#ifdef PIRATES_MODERN
                        // Each tick the canoe is in the port, as the original's each frame.
                        for (int tick = SailingTicksCrossed(); tick > 0; tick--) {
                            BringWarCanoeGoods(shipIndex, destCity);
                        }
#else
                        BringWarCanoeGoods(shipIndex, destCity);
#endif
                    }
                    if (flags & SF_Persistent) {
                        // In port: stay a while, repaired, facing the harbour mouth.
                        s.flags = flags | SF_Docked;
                        int stay = rand() % 1000 + 500;
                        s.waitTicks = (short)stay;
                        flags = s.flags;
                        short port = (flags & SF_ReturningHome) ? s.startingCity : s.destinationCity;
                        s.destinationCity = port;
                        s.startingCity = port;
                        s.heading = DirectionToHeading(g_cities[port].shipLaunchDirection ^ s_directionReverse);
                        s.flags = flags & ~SF_ReturningHome;
                        s.sailDamage = 0;
                        s.hullDamage = 0;
                        if (flags & SF_HasVillain) {
                            s.waitTicks = (short)(stay + 6000);
                        }
                        if (flags & SF_HasTopPirate) {
                            s.waitTicks += 3000;
                        }
                        if (flags & SF_TreasureFleet) {
                            s.stock.normal.luxuries -= rand1(s.stock.normal.luxuries / 2);
                            s.stock.normal.goods -= rand1(s.stock.normal.goods / 2);
                            s.stock.normal.gold += rand1(g_cityStats[s.destinationCity].wealthLevel * 5);
                            if (s.flags & SF_Rumoured) {
                                s.waitTicks += 1000;
                                ClearShipFlags(s, SF_Rumoured);
                            }
                        }
                    } else {
                        if (s.fade >= 100) {
                            EndShipGroupMission(shipIndex, MS_ShipArrived);
                            return;
                        }
                        if (s.fade == 0
                            && GetRoughDistanceFromComponents(s.xPosHi / HI_PER_MED - g_cityLocations[portCity].xPosMed,
                                                              s.yPosHi / HI_PER_MED - g_cityLocations[portCity].yPosMed)
                                   < 1500) {
#ifdef PIRATES_MODERN
                            // The fade's first step, a tick's (FleetAndLandmarks's DrawMapShip steps it on): a frame's,
                            // as the original's, is 0 at frames under 10 ms and the fade never began.
                            int arrival = (int)(SAILING_TICK_MS / 10);
#else
                            int arrival = g_sailingFrameMs / 10;
#endif
                            if (arrival < 0) {
                                s.fade = 0;
                            } else {
                                if (arrival > 100) {
                                    arrival = 100;
                                }
                                s.fade = (short)arrival;
                            }
                        }
                    }
                }
            }
        }

        int heading = s.heading;
        if ((s.career == CAR_NothingSpecial || s.career == CAR_Smuggler) && s.escortEscorting >= 0
            && (s.flags & SF_InView) && !(s.flags & SF_TreasureFleet) && s.missionIndex == 0
            && g_player.favorWithNations[s.nation] <= -g_shipTypes[s.type].size && s.maneuverability <= 2) {
            // A small trader of a nation that hates the player runs from the flagship, unless that is towards land.
            heading = GetDirectionFromVector(s.xPosHi - g_ships[0].xPosHi, s.yPosHi - g_ships[0].yPosHi);
            int fleeX = cellX + g_dirToXOffset[heading] * 2;
            int fleeY = cellY + g_dirToYOffset[heading] * 2;
            if (g_landCountMap[fleeX * MAP_HEIGHT + fleeY] <= 3) {
                destX = fleeX;
                destY = fleeY;
            }
#ifdef PIRATES_MODERN
            // Gameplay fix: ChooseSailingDirection takes a heading, and the direction (0-7) the original passes always
            // reads as north; the fix passes the direction as a heading.
            if (IsFixEnabled(FIX_FleeingTraderHeading)) {
                heading <<= 29;
            }
#endif
        }
        if (!(s.flags & SF_EnteringPort)) {
            int direction = ChooseSailingDirection(heading, shipIndex, destX, destY, cellX, cellY);
            s.targetHeading = direction;
            if (direction == DIR_E) {
                s.targetHeading = direction;
            }
            bool dcDock = false;
            if (s.targetHeading == -1) {
#ifdef PIRATES_DC
                if (IsDcEnabled(DC_ShipRoutes)) {
                    s.targetHeading = DcRescueRoute(shipIndex, heading, destX, destY, cellX, cellY, &dcDock);
                }
            }
            if (s.targetHeading == -1) {
#endif
                if (!(s.flags & SF_Persistent) && !dcDock) {
                    EndShipGroupMission(shipIndex, MS_ShipArrived);
                    return;
                }
                s.xPosHi = destX * HI_PER_LO;
                s.yPosHi = destY * HI_PER_LO;
                s.targetHeading = rand() % 8;
            }
            s.targetHeading = GetHeadingFromVector(
                (g_dirToXOffset[s.targetHeading] + cellX) * MED_PER_LO - s.xPosHi / HI_PER_MED + 500,
                (g_dirToYOffset[s.targetHeading] + cellY) * MED_PER_LO - s.yPosHi / HI_PER_MED + 500);
            flags = s.flags;
            int offEast = s.targetHeading - ANGLE_QUARTER_TURN;
            if (!(flags & SF_EnteringPort) && abs(offEast) < ANGLE_EIGHTH_TURN) {
                s.targetHeading = offEast > 0 ? ANGLE_QUARTER_TURN + ANGLE_EIGHTH_TURN : ANGLE_EIGHTH_TURN;
            }
            if (!(flags & SF_InView)) {
                s.heading = s.targetHeading;
            }
            if (flags & SF_SnapToCourse) {
                s.heading = s.targetHeading;
                s.flags = flags & ~SF_SnapToCourse;
            }
        } else {
            int port = (s.flags & SF_ReturningHome) ? s.startingCity : s.destinationCity;
            s.targetHeading = GetHeadingFromVector(g_cityLocations[port].xPosMed - s.xPosHi / HI_PER_MED,
                                                   g_cityLocations[port].yPosMed - s.yPosHi / HI_PER_MED);
        }
    }

sinking:
    if (s.hullDamage >= s_wreckedHull) {
#ifdef PIRATES_MODERN
        s.hullDamage += (short)(10 * SailingTicksCrossed());
#else
        s.hullDamage += 10;
#endif
        if (s.hullDamage >= s_sunkHull) {
            if (shipIndex < FLEET_SIZE) {
                RemoveShipAndCargoFromFleet(shipIndex);
                UpdateCrewAndCargoAllocation(0, 1);
            } else {
                EndShipGroupMission(shipIndex, MS_ShipLost);
            }
        }
    }
}

int FindActivePirateHunter()
{
    for (int i = FLEET_SIZE; i < SHIP_COUNT; i++) {
        const Ship& s = g_ships[i];
        if (s.type != ST_None && s.career == CAR_PirateHunter && s.hullDamage < s_wreckedHull) {
            return i;
        }
    }
    return -1;
}
