#include "sailing/FleetAndLandmarks.h"

#include <NiCamera.h>
#include <NiFogProperty.h>
#include <NiFrustum.h>
#include <NiMatrix3.h>
#include <NiPoint3.h>
#include <NiTexturingProperty.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/AudioControl.h"
#include "audio/AudioManager.h"
#include "audio/AudioQueue.h"
#include "audio/AudioScripts.h"
#include "audio/AudioSystem.h"
#include "audio/GameAudio.h"
#include "battle/BattleCannon.h"
#include "battle/BattleShipMotion.h"
#include "cheats/CheatCommands.h"
#include "core/Angles.h"
#ifdef PIRATES_MODERN
#include "core/FrameTime.h"
#endif
#include "core/Remarks.h"
#include "core/TextFormat.h"
#include "game/Challenge.h"
#include "game/CityQueries.h"
#include "game/CrewAllocation.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/SaveGame.h"
#include "game/ShipSpawn.h"
#include "quest/VillainQuests.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/SceneModelSetup.h"
#include "render/Sky.h"
#include "render/Water.h"
#include "sailing/GameModels.h"
#include "sailing/MapShips.h"
#include "sailing/MapShots.h"
#include "sailing/MoveShip.h"
#include "sailing/SailingLoop.h"
#include "sailing/WorldLocations.h"
#include "terrain/LandscapeConfig.h"
#include "town/TownMenu.h"
#ifdef PIRATES_MODERN
#include "platform/MovieAndGamepad.h"
#endif
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif
#ifdef PIRATES_PVP
#include "core/AssetIndex.h"
#include "net/NetSession.h"
#include "render/ModelParts.h"
#include "render/Renderer.h"
#endif

// Headings are binary angles: a full turn is 2^32, 0 is north, clockwise.
// World text angles are in degrees; this makes them binary angles.

static const unsigned short s_noCellHeight = 0xffff;
static const int s_mapLegendCount = sizeof(g_mapLegends) / sizeof(g_mapLegends[0]);
// A map legend fades out between these distances from the flagship.
static const int s_legendFadeStart = 9000;
static const int s_legendFadeEnd = 10000;
static const int s_textBoxFlags = 12;
// The landmarks' names: translucent black.
static const unsigned int s_landmarkLabelColour = 0xc0000000;
static const unsigned int s_templeLabelColour = 0xffffffff;

// A reef is put on about one in 17 cells three cells off the coast; more of them on the harder levels.
static const int s_reefSpacing = 17;
static const int s_reefDensity = 6;
static const int s_reefCoastDistance = 3;  // g_distFromLandMap
// CheckShipsOnReef's ranges (world units), for the fleet and for other ships: a reef's, and a named landmark's rocks.
static const int s_reefFleetRange = 1000;
static const int s_reefOtherRange = 2000;
static const int s_landmarkFleetRange = 500;
static const int s_landmarkOtherRange = 1000;
// On land the landing party walks through scenery on cells this far inland (g_landCountMap), the geysers further in,
// and none within s_sceneryTreasureClearance cells of the buried treasure.
static const int s_sceneryMinLandCount = 5;
static const int s_geyserMinLandCount = 9;
static const int s_sceneryTreasureClearance = 8;
// The landing party digs when it is this near Montalban's hideout (world units); g_digProgress counts to
// s_digDone at the treasure, and a quest site holds it just short of that.
static const int s_hideoutDigRange = 500;
static const int s_digDone = 500;

static const int s_shipRemovalDays = 200;
// More ships than this in view and a newly sighted trader is removed instead.
static const int s_maxShipsInView = 5;
// A ship in view stays in view out to this beyond g_shipSightRange; a ship out of view comes into view this far
// inside it.
static const int s_inViewSightMargin = 50;
static const int s_newSightMargin = 20;
static const int s_fadeSteps = 100;
static const int s_bobPerTick = ANGLE_DEGREES(6);
static const int s_bobAmplitude = ANGLE_DEGREES(7);
static const int s_sinkingListPerHull = 750;
static const int s_capturedSailSpread = 33;
static const int s_fadedForWake = 50;
// Ships of these kinds stay on the map however long they have been out of view.
static const int s_lastingShipFlags = (int)SF_FollowingPlayer | SF_TippedOff | SF_HasTopPirate
                                      | SF_TreasureFleet | SF_Persistent;

static const int s_portWorldRate = 150;
static const int s_portSpeed = 1000;
// Leaving port, the flagship backs out until it is off the land and this far from the harbour (med units / 20).
static const int s_harbourClearance = 60;
// The world map camera's clipping planes.
static const float s_sailingNearPlane = 1000.0f;
static const float s_sailingFarPlane = 100000.0f;

static __forceinline int LandmarkCell(int xLo, int yLo)
{
    return xLo * MAP_HEIGHT + yLo;
}

// A cell's terrain height is looked up when it has none yet, then again every 32 ticks, staggered by column.
static __forceinline void RefreshLandmarkCellHeight(int xLo, int yLo)
{
#ifdef PIRATES_MODERN
    if (g_heightMap[LandmarkCell(xLo, yLo)] == s_noCellHeight || SailingTickDue(32, xLo)) {
#else
    if (g_heightMap[LandmarkCell(xLo, yLo)] == s_noCellHeight || ((xLo + g_sailingFrameCount) & 31) == 0) {
#endif
        g_heightMap[LandmarkCell(xLo, yLo)] =
            (unsigned short)(int)g_pLandscapeManager->GetGroundHeight(true, (float)(xLo * MED_PER_LO),
                                                                      (float)(yLo * MED_PER_LO),
                                                                         true);
    }
}

static __forceinline int LandmarkCellHeight(int xLo, int yLo)
{
    return (short)g_heightMap[LandmarkCell(xLo, yLo)];
}

static __forceinline int ClampPercent(int value)
{
    if (value < 0) {
        return 0;
    } else if (value > 100) {
        return 100;
    }
    return value;
}

// The sails' trim: the wind's angle off the bow picks a point of the trim animation; within about 34 degrees of
// dead ahead (0x6800 .. 0x9800 of 0x10000, the bow at 0x8000) the sails flap at random instead.
static const unsigned int s_trimLuffFrom = 0x6800;
static const unsigned int s_trimLuffTo = 0x9800;

int GetSailTrimTime(int shipIndex, int shipType, int windFromHeading, int heading, int timeMs)
{
    if (g_gameFlags & GF_Paused) {
        return timeMs;
    }
#ifdef PIRATES_DC
    // shipType is a hull kind: the Carrack's (9) is kept (2004: helper K9).
    SceneModelAnimation* trim = g_shipTypeModels[DcKeepShipKind(shipType)].GetAnimation(SHA_SailTrim);
#else
    SceneModelAnimation* trim = g_shipTypeModels[shipType % SHIP_KINDS].GetAnimation(SHA_SailTrim);
#endif
    int lengthMs = (int)((trim != NULL ? trim->m_duration : 0.0f) * 1000.0f);
    if (lengthMs == 0) {
        return timeMs;
    }
    int angle = (unsigned int)(windFromHeading - heading - ANGLE_HALF_TURN) >> 16;
    int offset = (((unsigned short)angle * lengthMs >> 16) - timeMs + lengthMs) % lengthMs;
    if (offset > lengthMs / 2) {
        offset -= lengthMs;
    }
    int time = offset / 16 + timeMs;
    if (abs(angle) > (int)s_trimLuffFrom && angle < (int)s_trimLuffTo) {
        time = (rand() % 3000 - timeMs + 6000) / 8 + timeMs;
        if (shipIndex == 0) {
            g_bSailsLuffing = true;
        }
    } else if (shipIndex == 0) {
        g_bSailsLuffing = false;
    }
    if (g_gameFlags & GF_InLandingParty) {
        g_bSailsLuffing = false;
    }
    return (time + lengthMs) % lengthMs;
}

#ifdef PIRATES_MODERN
// An amount of whole ms over a frame, rounded down or up at random by its fraction, so that the frames of a second
// move it as far as the original's ticks did (a trim time is whole ms; cut off, a short frame's share was 0).
static int RoundTrimShare(double amount)
{
    double whole = floor(amount);
    return (int)whole + (rand() * (1.0 / (RAND_MAX + 1.0)) < amount - whole ? 1 : 0);
}

int GetSailTrimTimeOverFrame(int shipIndex, int shipType, int windFromHeading, int heading, int timeMs, double ticks)
{
    if ((g_gameFlags & GF_Paused) || ticks <= 0.0) {
        return timeMs;
    }
#ifdef PIRATES_DC
    // shipType is a hull kind: the Carrack's (9) is kept (2004: helper K9).
    SceneModelAnimation* trim = g_shipTypeModels[DcKeepShipKind(shipType)].GetAnimation(SHA_SailTrim);
#else
    SceneModelAnimation* trim = g_shipTypeModels[shipType % SHIP_KINDS].GetAnimation(SHA_SailTrim);
#endif
    int lengthMs = (int)((trim != NULL ? trim->m_duration : 0.0f) * 1000.0f);
    if (lengthMs == 0) {
        return timeMs;
    }
    int angle = (unsigned int)(windFromHeading - heading - ANGLE_HALF_TURN) >> 16;
    int offset = (((unsigned short)angle * lengthMs >> 16) - timeMs + lengthMs) % lengthMs;
    if (offset > lengthMs / 2) {
        offset -= lengthMs;
    }
    int time = RoundTrimShare(offset * EaseOverFrame(1.0 / 16, ticks)) + timeMs;
    if (abs(angle) > (int)s_trimLuffFrom && angle < (int)s_trimLuffTo) {
        time = RoundTrimShare((rand() % 3000 - timeMs + 6000) * EaseOverFrame(1.0 / 8, ticks)) + timeMs;
        if (shipIndex == 0) {
            g_bSailsLuffing = true;
        }
    } else if (shipIndex == 0) {
        g_bSailsLuffing = false;
    }
    if (g_gameFlags & GF_InLandingParty) {
        g_bSailsLuffing = false;
    }
    return ((time % lengthMs) + lengthMs) % lengthMs;
}

double GetSailTrimTimeOverFrame(int shipIndex, int shipType, int windFromHeading, int heading, double timeMs,
                                double ticks)
{
    if ((g_gameFlags & GF_Paused) || ticks <= 0.0) {
        return timeMs;
    }
#ifdef PIRATES_DC
    // shipType is a hull kind: the Carrack's (9) is kept (2004: helper K9).
    SceneModelAnimation* trim = g_shipTypeModels[DcKeepShipKind(shipType)].GetAnimation(SHA_SailTrim);
#else
    SceneModelAnimation* trim = g_shipTypeModels[shipType % SHIP_KINDS].GetAnimation(SHA_SailTrim);
#endif
    int lengthMs = (int)((trim != NULL ? trim->m_duration : 0.0f) * 1000.0f);
    if (lengthMs == 0) {
        return timeMs;
    }
    int angle = (unsigned int)(windFromHeading - heading - ANGLE_HALF_TURN) >> 16;
    double offset = fmod(((unsigned short)angle * lengthMs >> 16) - timeMs + lengthMs, lengthMs);
    if (offset > lengthMs / 2) {
        offset -= lengthMs;
    }
    double time = offset * EaseOverFrame(1.0 / 16, ticks) + timeMs;
    if (abs(angle) > (int)s_trimLuffFrom && angle < (int)s_trimLuffTo) {
        time = (rand() % 3000 - timeMs + 6000) * EaseOverFrame(1.0 / 8, ticks) + timeMs;
        if (shipIndex == 0) {
            g_bSailsLuffing = true;
        }
    } else if (shipIndex == 0) {
        g_bSailsLuffing = false;
    }
    if (g_gameFlags & GF_InLandingParty) {
        g_bSailsLuffing = false;
    }
    return fmod(fmod(time, lengthMs) + lengthMs, lengthMs);
}
#endif

void CheckShipsOnReef(int xLo, int yLo, int fleetRange, int otherRange, bool steerAway)
{
    for (int i = 0; i < SHIP_COUNT; i++) {
        Ship& s = g_ships[i];
#ifdef PIRATES_MODERN
        // Each ship on its every 8th (the fleet's) or 16th tick, as the original's, at any frame rate.
        if ((i >= FLEET_SIZE && !(s.flags & SF_InView)) || !SailingTickDue(i >= FLEET_SIZE ? 16 : 8, i)) {
#else
        if ((i >= FLEET_SIZE && !(s.flags & SF_InView))
            || ((g_sailingFrameCount + i) & (i >= FLEET_SIZE ? 15 : 7)) != 0) {
#endif
            continue;
        }
        int range = i < FLEET_SIZE ? fleetRange : otherRange;
        int reefX = xLo * MED_PER_LO;
        int reefY = yLo * MED_PER_LO;
        int shipY = s.yPosHi / HI_PER_MED;
        int shipX = s.xPosHi / HI_PER_MED;
        if (GetRoughDistanceFromComponents(shipX - reefX, (shipY - reefY) * (i < FLEET_SIZE ? 4 : 2)) >= range) {
            continue;
        }
        if (i < FLEET_SIZE) {
            int limit = (i != 0 ? 10 : 0) + 100 - s.hullDamage;
            int damage = limit > 0 ? rand() % limit : 0;
            NiPoint3 position(s.xPosHi * 0.001f, s.yPosHi * 0.001f, 0.0f);
#ifdef PIRATES_MODERN
            // Cheat (cheats/CheatCommands.h): the reef does not hole the player's ships.
            if (!g_bCheatInvulnerable) {
                s.hullDamage += (short)(damage / (10 - g_shipTypes[s.type].size));
            }
#else
            s.hullDamage += (short)(damage / (10 - g_shipTypes[s.type].size));
#endif
            QueuePlayOrResume3D(&g_reefSound, S3D_Sailing_ReefHit, position, -1, -1, -1, -1, -1.0f, -1);
#ifdef PIRATES_MODERN
            // The pad: the keel on the reef.
            PulseGamepadRumble(i == 0 ? 0.7f : 0.35f, 300);
#endif
            if (i == 0) {
                g_ships[0].speed -= g_ships[0].speed / 4;
            }
            int xMed = s.xPosHi / HI_PER_MED;
            int yMed = s.yPosHi / HI_PER_MED;
            FireMapShot(0, xMed, yMed, xMed, yMed, MAP_SHOT_ANY_HEADING, MSF_Hit, MAP_SHOT_NO_CITY, false);
        } else if (steerAway) {
            int heading = s.heading;
            int turn = GetHeadingFromVector(reefX - shipX, reefY - shipY) - heading;
            if (abs(turn) < ANGLE_DEGREES(60)) {
                s.targetHeading = turn > 0 ? heading - ANGLE_EIGHTH_TURN : heading + ANGLE_EIGHTH_TURN;
            }
        }
    }
}

#ifdef PIRATES_DC
SceneModel* g_dcWaterfallModel;  // loaded with the land objects (WorldLocations.cpp)
static const int s_fullLandCountCell = 9;  // a cell with land all round: deep inland
#endif

void DrawMapCellFeatures(const int* xLo, const int* yLo, int* size, bool hideLabels)
{
    if (!hideLabels) {
        for (unsigned int i = 0; i < s_mapLegendCount; i++) {
            const MapLegend& legend = g_mapLegends[i];
            if (*xLo != legend.xPosLo || *yLo != legend.yPosLo) {
                continue;
            }
            g_textFormatter.SetText("@MAPLEGEND", i);
            int distance = GetRoughDistanceFromComponents(g_ships[0].xPosHi / HI_PER_MED - *xLo * MED_PER_LO,
                                                          g_ships[0].yPosHi / HI_PER_MED - *yLo * MED_PER_LO);
            if (distance <= s_legendFadeEnd) {
                float fade = (distance - s_legendFadeStart) * 0.001f;
                if (fade < 0.0f) {
                    fade = 0.0f;
                }
                g_pDefaultFont->m_spacing = 2.5f;
                unsigned int colour = (int)(64.0f - fade * 64.0f) << 24 | 0xffffff;
                DrawWorldText(g_strBuffer, colour, *xLo * MED_PER_LO, *yLo * MED_PER_LO - 666, -10,
                              ANGLE_DEGREES(legend.angle), 0, 0, legend.size, s_textBoxFlags, NULL);
                g_pDefaultFont->m_spacing = 1.0f;
            }
        }
    }

    if (g_featureMap[LandmarkCell(*xLo, *yLo)] == MFE_TreasureX && (g_gameFlags & GF_InLandingParty)) {
        RefreshLandmarkCellHeight(*xLo, *yLo);
        for (int quest = 0; quest < MQ_MontalbansHideout + 1; quest++) {
            const MapQuest& site = g_mapQuests[quest];
            if (site.xPosLo != *xLo || site.yPosLo != *yLo) {
                continue;
            }
            int x = *xLo;
            int y = *yLo;
            if (quest == MQ_MontalbansHideout) {
                DrawModelAt(&g_landmarkModels[LANDMARK_MODEL_QUEST_SITES + quest], x * MED_PER_LO - 250, y * MED_PER_LO,
                            LandmarkCellHeight(x, y),
                            0, 0, 0, -1, 0, *size);
            } else {
                SceneModel* model = DrawModelAt(&g_landmarkModels[LANDMARK_MODEL_QUEST_SITES + quest], x * MED_PER_LO,
                                                y * MED_PER_LO,
                                                LandmarkCellHeight(x, y), 0, 0, 0, -1, 0, *size);
                if (quest == MQ_BuriedTreasure) {
                    bool dug = *xLo == g_landExpedition_xPosLo && *yLo == g_landExpedition_yPosLo
                               && g_mapQuests[MQ_BuriedTreasure].flags >= 0;
                    model->SetAnimationTime(dug, g_currentScaledInputLogTimeMs);
                }
            }
            if (((*xLo == g_landExpedition_xPosLo && *yLo == g_landExpedition_yPosLo && g_bLandingPartyOnSite != 0)
                 || (quest == MQ_MontalbansHideout
                     && GetRoundedDistance(g_landingParty.xPosHi[0] / HI_PER_MED
                                               - g_mapQuests[MQ_MontalbansHideout].xPosLo * MED_PER_LO,
                                           g_landingParty.yPosHi[0] / HI_PER_MED
                                               - g_mapQuests[MQ_MontalbansHideout].yPosLo * MED_PER_LO)
                            < s_hideoutDigRange))
                && site.flags >= 0) {
                g_gameFlags |= GF_Digging;
                if (quest != MQ_BuriedTreasure && g_digProgress < s_digDone) {
                    g_digProgress = s_digDone - 1;
                }
            } else if ((*xLo != g_landExpedition_xPosLo || *yLo != g_landExpedition_yPosLo)
                       && g_digProgress > 0) {
#ifdef PIRATES_MODERN
                g_digProgress = g_digProgress > SailingTicksCrossed() ? g_digProgress - SailingTicksCrossed() : 0;
#else
                g_digProgress--;
#endif
            }
        }
    }

    int x = *xLo;
    int y = *yLo;
    int nameSeed = (y * 47 + x * 33) % 1000;
    NiPoint3 top((float)(x * MED_PER_LO), (float)(y * MED_PER_LO), (float)(LandmarkCellHeight(x, y) + 250));
    float screenX;
    float screenY;
    g_spCamera->WorldPtToScreenPt(top, screenX, screenY);
    unsigned int gameFlags = g_gameFlags;
    x = *xLo;
    y = *yLo;
    screenY = 1.0f - screenY;
    int cell = LandmarkCell(x, y);
    // On land the landing party walks through scenery placed by the cell's position, away from the treasure.
    int feature = g_featureMap[cell];
    if (feature == MFE_None && g_landCountMap[cell] > s_sceneryMinLandCount && (gameFlags & GF_InLandingParty)
        && g_difficulty != DIF_Apprentice) {
        if (g_mapQuests[MQ_BuriedTreasure].xPosLo > 0
            && GetRoughDistanceFromComponents(x - g_mapQuests[MQ_BuriedTreasure].xPosLo,
                                              y - g_mapQuests[MQ_BuriedTreasure].yPosLo)
                   <= s_sceneryTreasureClearance) {
            goto features;
        }
        if ((y * 3 + x * 2) % 5 == 0) {
            feature = (y * 5 + x * 7) % 9 + MFE_IncaTemple;
            if (g_landCountMap[cell] < s_geyserMinLandCount && feature == MFE_Geyser) {
                feature = (x & 1) ? MFE_DeadTrees : MFE_PalmTrees;
            }
        }
    }
features:
    g_mapFlags[cell] &= ~MF_Reef;

    x = *xLo;
    y = *yLo;
    if (g_distFromLandMap[LandmarkCell(x, y)] == s_reefCoastDistance
        && (y * 3 + (x + g_cities[0].daughterBeauty * 2) * 2) % s_reefSpacing == 0
        && (y + x * 2 + x) % s_reefDensity <= g_difficulty + 1) {
        // A reef, on some cells a wreck on it, and the ships it catches.
        int side = (x & 1) ? 0 : DIR_S;
        DrawModelAt(&g_landmarkModels[(x & 2) ? LANDMARK_MODEL_REEF_CURVE : LANDMARK_MODEL_REEF_STRAIGHT],
                    x * MED_PER_LO,
                    y * MED_PER_LO,
                    -32 * ((gameFlags & GF_HalfScale) ? 1 : 2), DirectionToHeading(-2 - side), 0, 0, -1,
                    g_currentScaledInputLogTimeMs, *size / (g_bDrawingBattleMap ? 3 : 2));
        PlayLandmarkSound(g_ships, *xLo, *yLo);
        if (g_dirToXOffset[side] == 0) {
            y = *yLo;
            x = *xLo;
            if ((y + x) & 1) {
                DrawModelAt(&g_landmarkModels[LANDMARK_MODEL_SHIPWRECK], x * MED_PER_LO - 200, y * MED_PER_LO, -30,
                            DirectionToHeading(x), ANGLE_DEGREES(30) / ((y & 1) ? 2 : -2), 0, -1, 0,
                            (y % 3 + 2) * *size / (g_bDrawingBattleMap ? 5 : 3));
            } else {
                int wreckSize = (y % 3 + 2) * *size / (g_bDrawingBattleMap ? 5 : 3);
                DrawModelAt(&g_landmarkModels[LANDMARK_MODEL_SHIPWRECK], x * MED_PER_LO - 200, y * MED_PER_LO, -40,
                            DirectionToHeading(x), 0,
#ifdef PIRATES_MODERN
                            SafeGetAxisAlignedDistance((int)(long long)(SailingTickClock() * ANGLE_DEGREES(2)),
                                                       ANGLE_DEGREES(30)), -1, 0,
#else
                            SafeGetAxisAlignedDistance(g_sailingFrameCount * ANGLE_DEGREES(2),
                                                       ANGLE_DEGREES(30)), -1, 0,
#endif
                            wreckSize);
            }
        }
        g_mapFlags[LandmarkCell(*xLo, *yLo)] |= MF_Reef;
        gameFlags = g_gameFlags;
        if (!(g_gameFlags & GF_Paused)) {
            if (!g_bDrawingBattleMap) {
                CheckShipsOnReef(*xLo, *yLo, s_reefFleetRange, s_reefOtherRange, true);
            } else {
                CheckBattleShipsOnReef(*xLo, *yLo);
            }
            gameFlags = g_gameFlags;
        }
    }
    if (feature > 0 && (gameFlags & GF_InLandingParty)) {
        *size /= 3;
        gameFlags = g_gameFlags;
    }

    x = *xLo;
    bool isTreasureLandmark = false;
    if (x == g_mapQuests[MQ_BuriedTreasure].landmarkXPosLo[0]
        && *yLo == g_mapQuests[MQ_BuriedTreasure].landmarkYPosLo[0] && g_difficulty <= DIF_Journeyman) {
        isTreasureLandmark = true;
    }
#ifdef PIRATES_DC
    // Director's Cut: the cut waterfall (waterfall.nif and its map icon shipped unused) on deep-inland cells the
    // scenery rule above never takes (2004 'waterfall').
    if (feature == MFE_None && IsDcEnabled(DC_Waterfalls) && (gameFlags & GF_InLandingParty) && g_dcWaterfallModel != NULL
        && g_landCountMap[cell] == s_fullLandCountCell && (*yLo * 3 + x * 2) % 5 == 2 && (x * 7 + *yLo * 11) % 13 == 0) {
        DrawModelAt(g_dcWaterfallModel, x * MED_PER_LO, *yLo * MED_PER_LO, LandmarkCellHeight(x, *yLo),
                    (x + *yLo) * ANGLE_DEGREES(45), 0, 0, -1, g_currentScaledInputLogTimeMs, *size * 3);
    }
#endif
    switch (feature) {
        case MFE_NamedLandmark: {
            y = *yLo;
            int lowest = 99;
            for (int direction = 0; direction < DIR_COUNT; direction++) {
                int count = g_landCountMap[(x + g_dirToXOffset[direction]) * MAP_HEIGHT + y
                                           - g_dirToYOffset[direction]];
                if (count < lowest) {
                    lowest = count;
                }
            }
            NiMatrix3 upright = MakeEulerRotation(0.0f, 0.0f, 0.0f);
            g_landmarkModels[MFE_NamedLandmark].Draw(x * MED_PER_LO, y * MED_PER_LO, 10, upright, *size * 3 / 2, -1, 0);
            if (!(g_gameFlags & GF_Paused)) {
                if (!g_bDrawingBattleMap) {
                    CheckShipsOnReef(*xLo, *yLo, s_landmarkFleetRange, s_landmarkOtherRange, false);
                } else {
                    CheckBattleShipsOnReef(*xLo, *yLo);
                }
            }
            if (hideLabels) {
                break;
            }
            if (GetRoughDistanceFromComponents(*xLo - g_playerXPosLo, *yLo - g_playerYPosLo) >= g_mapViewScale * 2) {
                break;
            }
            g_textFormatter.SetText("@NUM", nameSeed);
            g_textFormatter.SetText("@TREASURE @ROCK", nameSeed % 20, nameSeed / 20 % 7);
            if (isTreasureLandmark && (g_sailingFrameCount & 0x20)) {
                g_textFormatter.SetText("Buried Treasure Landmark!");
            }
            if (g_gameFlags & GF_InLandingParty) {
                DrawWorldText(g_strBuffer, s_landmarkLabelColour, *xLo * MED_PER_LO, *yLo * MED_PER_LO, 125, 0,
                              ANGLE_DEGREES(-90),
                              (g_gameFlags & GF_CloseView) ? g_sailingCameraHeading : 0,
                              200, s_textBoxFlags, NULL);
            } else if (g_gameFlags & GF_CloseView) {
                DrawWorldText(g_strBuffer, s_landmarkLabelColour, *xLo * MED_PER_LO, *yLo * MED_PER_LO, 250, 0,
                              ANGLE_DEGREES(-90), g_worldTextHeading, 700, s_textBoxFlags, NULL);
            } else {
                DrawWorldText(g_strBuffer, s_landmarkLabelColour, *xLo * MED_PER_LO, *yLo * MED_PER_LO - 500, 125, 0,
                              ANGLE_DEGREES(-70), g_worldTextHeading, 700, s_textBoxFlags, NULL);
            }
            break;
        }
        case MFE_TreasureTemple:
            RefreshLandmarkCellHeight(x, *yLo);
            DrawModelAt(&g_landmarkModels[MFE_TreasureTemple], *xLo * MED_PER_LO, *yLo * MED_PER_LO,
                        LandmarkCellHeight(*xLo,
                                                                                                            *yLo), 0, 0,
                        0, -1, g_currentScaledInputLogTimeMs, *size / 2 + 60);
            if (!hideLabels) {
                g_textFormatter.SetText("@NUM", nameSeed);
                g_textFormatter.SetText("@TREASURE @TEMPLE", nameSeed % 20, nameSeed / 20 % 7);
                x = *xLo;
                y = *yLo;
                DrawWorldText(g_strBuffer, s_templeLabelColour, x * MED_PER_LO, y * MED_PER_LO - 500,
                              LandmarkCellHeight(x, y) + 500, 0,
                              ANGLE_DEGREES((g_gameFlags & GF_CloseView) ? -90 : -70),
                              g_worldTextHeading, 700, s_textBoxFlags, NULL);
            }
            break;
        case MFE_IncaTemple:
        case MFE_DesertedCabin1:
        case MFE_DesertedCabin2:
        case MFE_ArchRock:
        case MFE_StoneHead: {
            if (!(gameFlags & GF_InLandingParty)) {
                break;
            }
            RefreshLandmarkCellHeight(x, *yLo);
            x = *xLo;
            y = *yLo;
            int model = g_featureMap[LandmarkCell(x, y)];
            int scale = 6;
            if (g_featureMap[LandmarkCell(x, y)] == MFE_ArchRock) {
                scale = 1;
            }
            if (g_featureMap[LandmarkCell(x, y)] == MFE_DesertedCabin2) {
                scale = 8;
                model = MFE_DesertedCabin1;
            }
            DrawModelAt(&g_landmarkModels[model], x * MED_PER_LO, y * MED_PER_LO, LandmarkCellHeight(x, y),
                        x * -ANGLE_DEGREES(30), 0,
                        0, -1, 0, *size * scale / 2);
            break;
        }
        case MFE_Geyser:
            if (!(gameFlags & GF_InLandingParty)) {
                break;
            }
            DrawModelAt(&g_landmarkModels[MFE_Geyser], x * MED_PER_LO, *yLo * MED_PER_LO, LandmarkCellHeight(x, *yLo),
                        0, 0, 0, 0,
#ifdef PIRATES_MODERN
                        (int)(SailingTickClock() * 30), *size * 4);
#else
                        g_sailingFrameCount * 30, *size * 4);
#endif
            break;
        case MFE_DeadTrees: {
            if (!(gameFlags & GF_InLandingParty)) {
                break;
            }
            RefreshLandmarkCellHeight(x, *yLo);
            y = *yLo;
            int frame = 0;
            if (y % 3 != 0) {
                frame = y % 3 > 1 ? 66 : 33;
            }
            x = *xLo;
            DrawModelAt(&g_landmarkModels[MFE_DeadTrees], x * MED_PER_LO, y * MED_PER_LO, LandmarkCellHeight(x, y), 0,
                        0, 0, -1,
                        frame,
                        *size * 4);
            x = *xLo;
            y = *yLo;
#ifdef PIRATES_MODERN
            // Exact: whole ms stepped the sway above 1000 frames a second.
            DrawModelAt(&g_landmarkModels[LANDMARK_MODEL_HANGING_SKELETON], x * MED_PER_LO, y * MED_PER_LO,
                        LandmarkCellHeight(x, y), 0, 0, 0, -1, g_currentScaledInputLogTimeMs / 2, *size * 4);
#else
            DrawModelAt(&g_landmarkModels[LANDMARK_MODEL_HANGING_SKELETON], x * MED_PER_LO, y * MED_PER_LO,
                        LandmarkCellHeight(x, y), 0, 0, 0, -1, (unsigned int)g_currentScaledInputLogTimeMs / 2,
                        *size * 4);
#endif
            break;
        }
        case MFE_PalmTrees:
            if (!(gameFlags & GF_InLandingParty)) {
                break;
            }
            RefreshLandmarkCellHeight(x, *yLo);
            x = *xLo;
            y = *yLo;
            DrawModelAt(&g_landmarkModels[MFE_PalmTrees], x * MED_PER_LO, y * MED_PER_LO, LandmarkCellHeight(x, y), 0,
                        0, 0, -1, 0,
                        *size * 4);
            y = *yLo;
            if (y % 3 == 0) {
                break;
            }
            x = *xLo;
            DrawModelAt(&g_landmarkModels[MFE_PalmTrees], x * MED_PER_LO + 166, y * MED_PER_LO,
                        LandmarkCellHeight(x, y),
                        ANGLE_QUARTER_TURN, 0, 0, -1, 0, *size * 4);
            y = *yLo;
            if (y % 3 <= 1) {
                break;
            }
            x = *xLo;
            DrawModelAt(&g_landmarkModels[MFE_PalmTrees], x * MED_PER_LO - 166, y * MED_PER_LO + 166,
                        LandmarkCellHeight(x, y),
                        ANGLE_THREE_QUARTER_TURN, 0, 0, -1, 0, *size * 4);
            break;
        case MFE_TotemPole:
            if (!(gameFlags & GF_InLandingParty)) {
                break;
            }
            RefreshLandmarkCellHeight(x, *yLo);
            x = *xLo;
            y = *yLo;
            DrawModelAt(&g_landmarkModels[g_featureMap[LandmarkCell(x, y)]], x * MED_PER_LO, y * MED_PER_LO,
                        LandmarkCellHeight(x, y), 0, 0, 0, -1, 0, *size * 5);
            break;
    }
    if (g_featureMap[LandmarkCell(*xLo, *yLo)] == MFE_Uncharted) {
        g_featureMap[LandmarkCell(*xLo, *yLo)] = MFE_None;
    }
}

void EnterPort(int cityIndex)
{
    int zoomLevel = g_zoomLevel;
    g_lastCityVisited = cityIndex;
    g_playerXPosLo = g_cityStats[cityIndex].xPosLo;
    g_playerYPosLo = g_cityStats[cityIndex].yPosLo;
    g_textFormatter.SetText("arrival");
#ifdef PIRATES_MODERN
    // Iron-man: the career's one save is written here instead.
    if (g_bIronManCareer) {
        g_textFormatter.SetText(g_ironManSaveName);
    }
#endif
    SaveGame(g_strBuffer, NULL, false);
#ifdef PIRATES_MODERN
    // Iron-man: a window close in the town is the original's.
    IronManScene townScene;
#endif
    g_lastAutoSave = AUTOSAVE_Arrival;
    g_lastSailingEventFrame = g_sailingFrameCount;
    ResetStormPositions();
    if (!(g_gameFlags & GF_InLandingParty)) {
        for (int i = 0; i < FLEET_SIZE; i++) {
            g_ships[i].heading += ANGLE_HALF_TURN;
        }
#ifdef PIRATES_MODERN
        g_bIronManHeadingsTurned = true;
#endif
    }
    g_gameFlags &= ~GF_Spyglass;
    g_screenDepth--;
    g_screenId = g_screenStack[g_screenDepth];
    static_cast<NiFogProperty*>(g_spSceneRoot->GetProperty(NiProperty::FOG))->SetDepth(0.6f);
    UpdateFogShaderConstants();
#ifdef PIRATES_PVP
    // Ashore (docs/features/multiplayer.md item 3): mark the session so the peer's map renders our flagship moored
    // outside the port and takes it out of the attack prompt's reach -- a peer in town cannot be attacked into a
    // battle its machine would fight as a ghost puppet (its poll runs in the sailing loop, which the town replaces).
    // The sailing loop feeds NET_WHERE_OVERWORLD again the frame it runs after the town, so leaving the port
    // restores the flagship's sail and its attackability.
    Net_SetWhere(NET_WHERE_ASHORE);
#endif
    bool visited = VisitTown(cityIndex);
#ifdef PIRATES_MODERN
    g_bIronManHeadingsTurned = false;
#endif
    if (!visited) {
        g_framesToSkip++;
    }
    g_cityStats[cityIndex].flags = g_cityStats[cityIndex].flags & ~CF_SpecialStranger;
    float fogDepth = (100 - ((g_gameFlags & GF_InLandingParty) ? 0 : 40)) * 0.01f;
    static_cast<NiFogProperty*>(g_spSceneRoot->GetProperty(NiProperty::FOG))->SetDepth(fogDepth);
    UpdateFogShaderConstants();
    g_screenStack[g_screenDepth] = g_screenId;
    g_screenDepth++;
    if (g_gameFlags & GF_InLandingParty) {
        g_screenId |= SCREEN_DRAW_SHADOWS;
    } else {
        g_screenId &= ~SCREEN_DRAW_SHADOWS;
    }
    LoadKeypadModels(KPL_Sailing);
    if (GetAvailableCargoSpace(true) < 0) {
        DumpExtraCargo();
    }
    const ShipType& flagshipType = g_shipTypes[g_ships[0].type];
    int crew = g_player.crew;
    if (crew < 0) {
        crew = 0;
    }
    if (crew > flagshipType.maxCrew) {
        crew = flagshipType.maxCrew;
    }
    g_ships[0].crewCount = (short)crew;
    int cannons = g_player.stock[GT_Cannons];
    if (cannons < 0) {
        cannons = 0;
    }
    if (cannons > flagshipType.maxCannons) {
        cannons = flagshipType.maxCannons;
    }
    g_ships[0].cannon = (short)cannons;
    if (!(g_gameFlags & GF_InLandingParty)) {
        // Back out to sea: a cell's length at a time until the flagship is off the land and clear of the harbour.
        const CityLocation& harbour = g_cityLocations[cityIndex];
        int distance;
        int height;
        do {
            int heading = g_ships[0].heading;
            g_ships[0].xPosHi += SafeGetAxisAlignedDistance(heading, 1000);
            g_ships[0].yPosHi += SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, 1000);
            int xMed = g_ships[0].xPosHi / HI_PER_MED;
            int yMed = g_ships[0].yPosHi / HI_PER_MED;
            distance = GetRoughDistanceFromComponents(xMed - harbour.xPosMed, yMed - harbour.yPosMed);
            height = (int)g_pLandscapeManager->GetGroundHeight(true, (float)xMed, (float)yMed, true);
        } while (height != 0 || distance / 20 < s_harbourClearance);
        g_ships[0].targetHeading = 0;
        g_ships[0].turnRate = 0;
        g_ships[0].speed /= 2;
        if (g_ships[0].speed < s_portSpeed) {
            g_ships[0].speed = s_portSpeed;
        }
    }
    if (g_worldRate < s_portWorldRate) {
        g_worldRate = s_portWorldRate;
    }
    g_windOffsetChangeRate = 0;
    g_windOffset = 0;
    UpdateCrewAndCargoAllocation(1, 1);
    memset(g_mapShots, 0, sizeof(g_mapShots));
    g_gameFlags &= ~GF_Paused;
    g_player.gameFlags = g_player.gameFlags | PGF_FullSails;
    if (FindActivePirateHunter() == -1 && visited && g_bLeavePortMusicArmed) {
        if (!GetAudioSystem().IsInitialised()) {
            OutputSoundRemarksF(RL_Info, "The audio manager has not been properly initialized yet");
        } else if (!g_audioManager.m_queueDisabled) {
            AudioCommand command;
            command.args[1] = 0;
            command.args[5] = 0;
            command.objects[0] = NULL;
            command.type = AC_PlayMusic;
            command.args[0] = S2D_Sailing_LeavePort_Music;
            command.args[2] = -1;
            command.args[3] = -1;
            command.args[4] = -1;
            command.args[6] = -1;
            command.values[0] = 1.0f;
            g_audioManager.m_queue.Post(command);
        }
    }
    NiFrustum frustum = g_spCamera->GetViewFrustum();
    g_bLeavePortMusicArmed = 1;
    if (frustum.m_fFar != s_sailingFarPlane || frustum.m_fNear != s_sailingNearPlane) {
        NiFrustum sailing = g_spCamera->GetViewFrustum();
        sailing.m_fNear = s_sailingNearPlane;
        sailing.m_fFar = s_sailingFarPlane;
        g_spCamera->SetViewFrustum(sailing);
        UpdateFogShaderConstants();
    }
    g_zoomLevel = zoomLevel;
}

#ifdef PIRATES_MODERN
// The fraction of each ship's fade step DrawMapShip carries to the next frame.
static double s_fadeCarry[SHIP_COUNT];
// The broadside smoke's animation ms each ship shows until the next sailing tick.
static int s_broadsideSmokeMs[SHIP_COUNT];
#endif

void DrawMapShip(int shipIndex)
{
    Ship& s = g_ships[shipIndex];
    int windAngle = g_defaultWindFromHeading - s.heading;
    int windOffBow = abs(windAngle);
    if (windOffBow > ANGLE_QUARTER_TURN) {
        windAngle = (ANGLE_HALF_TURN - windOffBow) * Sign(windAngle);
    }
    int windHeel = windAngle / 120 * g_windSpeed;
    int xMed = s.xPosHi / HI_PER_MED;
    int yMed = s.yPosHi / HI_PER_MED;
    int playerDistance = GetRoughDistanceFromComponents(s.xPosHi - g_ships[0].xPosHi, s.yPosHi - g_ships[0].yPosHi)
                         * 2 / HI_PER_MED / 10 / g_mapViewScale;
    if ((g_elapsedGameTicks - s.createdTime) * s_daysPerMonth / TICKS_PER_MONTH > s_shipRemovalDays
        && s.waitTicks <= 0 && !(s.flags & (s_lastingShipFlags | SF_InView))) {
        EndShipGroupMission(shipIndex, MS_ShipArrived);
        return;
    }
    if (g_gameFlags & GF_PassingTime) {
        return;
    }

    // In view, with a margin either way so that a ship at the edge does not flicker.
    eShipFlags flags;
    if (playerDistance < g_shipSightRange * 3 / 2 || (g_gameFlags & GF_InLandingParty)) {
        flags = s.flags & ~SF_BeyondSightRange;
    } else {
        flags = s.flags | SF_BeyondSightRange;
    }
    int sightRange = ((flags & SF_InView) ? s_inViewSightMargin : -s_newSightMargin) + g_shipSightRange;
    s.flags = flags;
    bool inSight;
    if (playerDistance < sightRange || shipIndex < FLEET_SIZE) {
        inSight = true;
    } else {
        inSight = false;
        if (s.fade >= s_fadeSteps) {
            s.flags = flags & ~SF_InView;
            return;
        }
    }
#ifdef PIRATES_DC
    // Director's Cut: the Carrack is drawn at tier 1 (2004: grade helper).
    int modelSize = (DcShipTier(s.type) + 6) * g_mapViewScale * 4 / 2 / (((g_gameFlags & GF_HalfScale) != 0) + 1);
#else
    int modelSize = (s.type / SHIP_KINDS + 6) * g_mapViewScale * 4 / 2 / (((g_gameFlags & GF_HalfScale) != 0) + 1);
#endif
    if (shipIndex >= FLEET_SIZE && inSight && !(flags & SF_InView)) {
        s.fade = -s_fadeSteps;
        if (s.waitTicks <= 0 && g_shipsInView > s_maxShipsInView && !(flags & s_lastingShipFlags)
            && (s.career == CAR_NothingSpecial || s.career == CAR_Smuggler) && s.missionIndex <= 0) {
            EndShipGroupMission(shipIndex, MS_ShipArrived);
            return;
        }
    }
    int fade = s.fade;
    if (fade != 0 || !inSight) {
        if (fade < 0 && !inSight) {
            s.fade = (short)-fade;
        }
        if (s.fade > 0 && inSight && !(flags & (SF_Docked | SF_EnteringPort))) {
            s.fade = -s.fade;
        }
#ifdef PIRATES_MODERN
        // A tenth of the frame's ms, its fraction carried by ship: at frames under 10 ms the original's never moved.
        s_fadeCarry[shipIndex] += SailingFrameTicks() * SAILING_TICK_MS / 10;
        int step = (int)s_fadeCarry[shipIndex];
        s_fadeCarry[shipIndex] -= step;
#else
        int step = g_sailingFrameMs / 10;
#endif
        if (s.fade < 0) {
            fade = step + s.fade;
            if (fade < -s_fadeSteps) {
                fade = -s_fadeSteps;
            } else if (fade > 0) {
                fade = 0;
            }
        } else {
            fade = step + s.fade;
            if (fade < 0) {
                fade = 0;
            } else if (fade > s_fadeSteps) {
                fade = s_fadeSteps;
            }
        }
        s.fade = (short)fade;
    }
    if (!(flags & (SF_Rumoured | SF_InView))) {
        s.speed /= 4;
    }
    s.flags = flags | SF_InView;

    int screenX;
    int screenY;
    if (!WorldToScreenAround(20, &screenX, &screenY, xMed, yMed, 500)) {
        return;
    }
    s.screenX = (short)screenX;
    s.screenY = (short)screenY;
    // The ship rocks on the swell, and a sinking one lists.
#ifdef PIRATES_MODERN
    int bob = SafeGetAxisAlignedDistance(
        (int)(long long)(SailingTickClock() * s_bobPerTick) + shipIndex * ANGLE_QUARTER_TURN, s_bobAmplitude);
#else
    int bob = SafeGetAxisAlignedDistance(g_sailingFrameCount * s_bobPerTick + shipIndex * ANGLE_QUARTER_TURN,
                                         s_bobAmplitude);
#endif
    int pitch = SafeGetAxisAlignedDistance(s.heading + ANGLE_QUARTER_TURN, bob);
    int type = s.type;
    int roll = SafeGetAxisAlignedDistance(s.heading, bob * 4 / g_shipTypes[type].size);
    if (s.flags & SF_Docked) {
        pitch = 0;
        roll = 0;
    }
    if (s.hullDamage > s_sinkingHull) {
        pitch += ((type & 1) ? ANGLE_THREE_QUARTER_TURN : ANGLE_QUARTER_TURN) / s_sinkingListPerHull
                 * (s.hullDamage - s_sinkingHull);
    }
    int seaLevel = (int)g_pWater->m_height;
#ifdef PIRATES_MODERN
    // The trim eased over the frame's share of a tick, every frame (once a crossed tick it moved in 32 Hz steps).
#ifdef PIRATES_DC
    s.sailTrimTimeMs = (short)GetSailTrimTimeOverFrame(shipIndex, DcShipKind(type), g_windFromHeading, s.heading,
                                                       s.sailTrimTimeMs, SailingFrameTicks());
#else
    s.sailTrimTimeMs = (short)GetSailTrimTimeOverFrame(shipIndex, type % SHIP_KINDS, g_windFromHeading, s.heading,
                                                       s.sailTrimTimeMs, SailingFrameTicks());
#endif
#else
#ifdef PIRATES_DC
    s.sailTrimTimeMs = (short)GetSailTrimTime(shipIndex, DcShipKind(type), g_windFromHeading, s.heading,
                                              s.sailTrimTimeMs);
#else
    s.sailTrimTimeMs = (short)GetSailTrimTime(shipIndex, type % SHIP_KINDS, g_windFromHeading, s.heading,
                                              s.sailTrimTimeMs);
#endif
#endif
    SceneModel* model = GetShipModel(s.type, shipIndex, true);
#ifdef PIRATES_MODERN
    // To the fraction of a Med unit, as the camera follows the flagship (sailing/SailingRender.cpp): a ship moves
    // less than a unit a frame at high frame rates, so in whole units it stepped on some frames and stood on others.
    DrawModelAtF(model, (float)(s.xPosHi / (double)HI_PER_MED), (float)(s.yPosHi / (double)HI_PER_MED),
                 (float)(seaLevel - s.hullDamage * g_shipTypes[s.type].size / 100), s.heading - ANGLE_HALF_TURN, roll,
                 pitch - s.turnRate * 8 - windHeel, -1, g_currentScaledInputLogTimeMs, modelSize);
#else
    DrawModelAt(model, xMed, yMed, seaLevel - s.hullDamage * g_shipTypes[s.type].size / 100,
                s.heading - ANGLE_HALF_TURN, roll, pitch - s.turnRate * 8 - windHeel, -1,
                g_currentScaledInputLogTimeMs, modelSize);
#endif
    model->SetPennant((s.maneuverability > 3 && shipIndex >= FLEET_SIZE) ? (s.maneuverability == 4 ? 80 : 100) : 0);
    model->SetShipNation(g_nationCodes[shipIndex < FLEET_SIZE ? NAT_Pirate : s.nation],
                 FliesCaptainsFlag(shipIndex),
                 shipIndex < FLEET_SIZE);
    model->SetOpacity(s_fadeSteps - abs(s.fade), 0);
    if (shipIndex < FLEET_SIZE) {
        RefreshPlayerSkin(model);
    }
    if (g_shipTypes[s.type].fullModel < 0) {
#ifdef PIRATES_DC
        model->SetHullShader(DcSharedShipKind(s.type) != 0);
#else
        model->SetHullShader(s.type % SHIP_KINDS != 0);
#endif
        model->SetSailDamage(ClampPercent(s.sailDamage));
        model->SetHullDamage(ClampPercent(s.hullDamage));
        model->SetCottonSails((unsigned char)((unsigned char)s.upgrades >> 1 & 1));
        model->SetCopperPlating((unsigned char)s.upgrades & SU_CopperPlating);
        model->SetSailSpread(((s.flags & SF_Plundered) || s.hullDamage >= s_sinkingHull) ? s_capturedSailSpread
                                                                                                 : 100);
        model->SetAnimationTime(SHA_SailTrim, s.sailTrimTimeMs);
#ifdef PIRATES_MODERN
        // The flags at exact times: whole ms stepped them above 1000 frames a second.
        model->SetAnimationTime(SHA_MainFlag, g_currentScaledInputLogTimeMs / 2);
        model->SetAnimationTime(SHA_AftFlag, g_currentScaledInputLogTimeMs / 3);
#else
        model->SetAnimationTime(SHA_MainFlag, (unsigned int)g_currentScaledInputLogTimeMs / 2);
        model->SetAnimationTime(SHA_AftFlag, (unsigned int)g_currentScaledInputLogTimeMs / 3);
#endif
        model->SetZRotation(g_windFromHeading - s.heading - ANGLE_HALF_TURN);
        // The captain's figure on the deck of a top pirate's or a villain's ship.
        int shipFlags = s.flags;
        g_strBuffer[0] = '\0';
        if (shipFlags & SF_HasTopPirate) {
            switch (s.stock.topPirate.topPirateOwner) {
                case V_HenryMorgan:
                    strcpy(g_strBuffer, "henrymorgan");
                    break;
                case V_Blackbeard:
                    strcpy(g_strBuffer, "blackbeard");
                    break;
                case V_CaptainKidd:
                    strcpy(g_strBuffer, "williamkidd");
                    break;
                case V_JeanLafitte:
                    strcpy(g_strBuffer, "jeanlafitte");
                    break;
                case V_StedeBonnet:
                    strcpy(g_strBuffer, "stedebonnet");
                    break;
                case V_LOlonnais:
                    strcpy(g_strBuffer, "l'ollonnais");
                    break;
                case V_RocBrasiliano:
                    strcpy(g_strBuffer, "rocbrasiliano");
                    break;
                case V_BartRoberts:
                    strcpy(g_strBuffer, "bartroberts");
                    break;
                case V_JackRackham:
                    strcpy(g_strBuffer, "jackrackham");
                    break;
            }
        }
        if (shipFlags & SF_HasVillain) {
            strcpy(g_strBuffer, "ubervillain");
        }
        if (g_strBuffer[0] != '\0') {
            model->SetFlagTexture(g_strBuffer, -1);
        }
    }
    if (s.hullDamage >= s_damageSmokeHull) {
        int shipSize = g_shipTypes[s.type].size;
#ifdef PIRATES_MODERN
        double timeMs = g_currentScaledInputLogTimeMs;  // exact: the smoke's animation
#else
        int timeMs = (int)(g_currentScaledInputLogTimeSecs * 1000.0f);
#endif
        modelSize = shipSize * 8 + 20;
#ifdef PIRATES_MODERN
        // Where the ship is drawn, to the fraction of a unit (in whole units it stepped behind the ship).
        DrawModelAtF(&g_burningSmokeModels[BURNING_SMOKE_MEDIUM], (float)(s.xPosHi / (double)HI_PER_MED),
                     (float)(s.yPosHi / (double)HI_PER_MED), (float)((shipSize * 10 - 10) / 50),
                     s.heading - ANGLE_HALF_TURN, ANGLE_DEGREES(20), 0, -1, timeMs, modelSize);
#else
        DrawModelAt(&g_burningSmokeModels[BURNING_SMOKE_MEDIUM], xMed, yMed, (shipSize * 10 - 10) / 50,
                    s.heading - ANGLE_HALF_TURN,
                    ANGLE_DEGREES(20), 0, -1, timeMs, modelSize);
#endif
    }
    if (s.broadsideTimer > 0) {
#ifdef PIRATES_MODERN
        // A random frame of the smoke once a sailing tick, as the original's once a frame (a new one every drawn
        // frame flickered faster the higher the frame rate); drawn where the ship is, to the fraction of a unit.
        if (SailingTicksCrossed() != 0) {
            s_broadsideSmokeMs[shipIndex] = rand() % 1000;
        }
        DrawModelAtF(&g_smokeExplosionModel, (float)(s.xPosHi / (double)HI_PER_MED),
                     (float)(s.yPosHi / (double)HI_PER_MED), 10.0f, s.heading - ANGLE_HALF_TURN, 0, 100, -1,
                     s_broadsideSmokeMs[shipIndex], g_shipTypes[s.type].size * 100);
#else
        DrawModelAt(&g_smokeExplosionModel, xMed, yMed, 10, s.heading - ANGLE_HALF_TURN, 0, 100, -1,
                    rand() % 1000, g_shipTypes[s.type].size * 100);
#endif
    }
    if (s.fade <= s_fadedForWake) {
#ifdef PIRATES_MODERN
        UpdateShipWake(model, true, shipIndex, SailingGameTickClock());
#else
        UpdateShipWake(model, true, shipIndex, g_elapsedGameTicks);
#endif
    }
}

#ifdef PIRATES_PVP
// The peer's sail trim carry (the ships' own rides in the Ship). The peer's trim is not on the wire, so this side
// eases theirs against this side's wind -- the two winds diverge (NOTES), and light presence does not carry the
// peer's.
// The peer's sail trim, per peer -- keyed by the peer's slot (Phase 4's game layer: every peer in the session
// draws, and each keeps its own trim's time).
static int s_peerSailTrimMs[NET_PLAYERS_MAX];
// The peer's chosen flag and sail emblem (version 13): the names ride the wire, the textures stay on this
// install. Resolved once per name -- AssetExists + LoadTexture, as the world init loads the player's own picks
// (game/CityEconomy.cpp) -- and cached per slot; a name this machine has no file for caches NULL, so the miss is
// not re-probed every frame and the hull keeps the pirate default SetShipNation dressed it with. The names
// change when a peer visits the sails-and-flags page mid-session, and the cache follows the wire.
static char s_peerSkinName[NET_PLAYERS_MAX][2][NET_SKIN_NAME_LEN]; // 0 the flag, 1 the sail emblem
static NiPointer<NiTexture> s_peerSkinTexture[NET_PLAYERS_MAX][2];
static int s_peerSkinResolved[NET_PLAYERS_MAX][2]; // 1 once the cached name has been resolved (the texture may be NULL)

// The peer's texture for a skin name (which: 0 the flag, 1 the sail emblem), resolving the name the first time
// it is seen; NULL when the peer wears the default or this install has no file for it.
static NiTexture* PeerSkinTexture(int slot, int which, const char* name)
{
    if (!s_peerSkinResolved[slot][which] || strcmp(s_peerSkinName[slot][which], name) != 0) {
        snprintf(s_peerSkinName[slot][which], NET_SKIN_NAME_LEN, "%s", name);
        s_peerSkinResolved[slot][which] = 1;
        s_peerSkinTexture[slot][which] = NULL;
        const int exists = name[0] != 0 && AssetExists(name);
        if (exists) {
            s_peerSkinTexture[slot][which] = LoadTexture(name, NULL);
        }
    }
    return s_peerSkinTexture[slot][which];
}

// Puts the peer's chosen flag and sail emblem on its hull, after SetShipNation has dressed it (the pirate flag,
// plain sails): the flag's base texture and the large emblem's decal, with RefreshPlayerSkin's guards
// (render/HudDraw.cpp) -- the set happens only when the slot holds another texture, so a peer wearing the
// default costs only the two finds. The player's own flagship dances the same way every frame (SetShipNation
// then RefreshPlayerSkin, sailing/SailingRender.cpp); a name this install has no file for leaves the hull as
// SetShipNation dressed it.
static void ApplyPeerSkin(SceneModel* model, const NetPeerView* p)
{
    NiTexture* flag = PeerSkinTexture(p->slot, 0, p->flagName);
    if (flag != NULL) {
        NiTexturingProperty* texturing = FindBaseTextureProperty(model->GetRoot(), "flag*");
        if (texturing != NULL) {
            NiTexture* current = texturing->GetBaseTexture();
            if (current != flag) {
                texturing->SetBaseTexture(flag);
            }
        }
    }
    NiTexture* sail = PeerSkinTexture(p->slot, 1, p->sailName);
    if (sail != NULL) {
        NiTexturingProperty* texturing = FindDecalTextureProperty(model->GetRoot(), "ship_sail_emblem_lrg*");
        NiTexturingProperty::Map* decal = texturing != NULL ? texturing->GetDecalMap(0) : NULL;
        if (decal != NULL) {
            NiTexture* current = decal->GetTexture();
            if (current != sail) {
                decal->SetTexture(sail);
            }
        }
    }
}
// Another player's flagship on this side's map, from the peer's presence in the last STATUS (Phase 3 light
// presence, extended to the mesh in Phase 4's game layer): drawn only while the peer sails the same waters. Its
// model slot is keyed by a sentinel owner index -- the peer's slot past SHIP_COUNT -- so it cannot collide with a
// local ship's, and every peer draws its own model (its own sail trim). The peer flies the pirate flag, or the
// flag and sail emblem it has chosen (version 13 -- ApplyPeerSkin below; the textures stay on each install, so a
// name this machine has no file for leaves the pirate flag). An ashore peer (NET_WHERE_ASHORE, in a port town)
// draws the same way at its last fed position -- moored outside the port -- and a peer in a battle
// (NET_WHERE_BATTLE, an AI fight or a PvP match) draws the same way too, frozen where the battle caught it: its
// presence feed rests with the sailing loop and the dead reckoning asks for OVERWORLD, so it holds still until
// the battle ends. Both are out of the attack prompt's
// reach (the prompt and the range check both ask for OVERWORLD).
void DrawPeerFlagship()
{
    NetView v;
    Net_GetView(&v);
    for (int pi = 0; pi < v.nPeers; pi++) {
        const NetPeerView* p = &v.peers[pi];
        if (p->where != NET_WHERE_OVERWORLD && p->where != NET_WHERE_ASHORE && p->where != NET_WHERE_BATTLE) {
            continue;
        }
        // The town hints (docs/features/multiplayer.md Phase 4 task 4's decided shape): this side sees the peer's
        // flagship in its world, so record where it was and when -- locally, no wire (you only know what you saw).
        // The town nearest the spot names it; the barmaid's rumor line reads the latest (town/Tavern.cpp). A peer
        // with no name yet (its first STATUS still in flight) is not recorded, as the name label skips it. The
        // record refreshes while the peer stays in view, so its date is the last time this side saw them; a moored
        // or in-battle peer's last fed position names its spot the same way.
        if (p->name[0] != 0) {
            int town = GetClosestCityMed(p->xPosHi / HI_PER_MED, p->yPosHi / HI_PER_MED, ALL_NATIONS, ANY_DISTANCE,
                                         CF_Invisible);
            Net_NoteSighting(p->slot, p->name, town, (unsigned int)g_elapsedGameTicks);
        }
        const int shipType = p->shipType;
        // Director's Cut: the peer can fly the Carrack or the Galleass (types 27-28, rows of g_shipTypes' DC extent). The
        // bound is the DC ship type count, which falls back to the vanilla one while those features are off in
        // Config.ini -- a peer's DC ship then draws with its fallback hull (DcShipKind), as a save's does, and a non-DC
        // build's bound stays SHIP_TYPE_COUNT.
#ifdef PIRATES_DC
        if (shipType <= ST_None || shipType >= DcShipTypeCount()) {
            continue;
        }
#else
        if (shipType <= ST_None || shipType >= SHIP_TYPE_COUNT) {
            continue;
        }
#endif
        const int shipIndex = SHIP_COUNT + p->slot; // the sentinel owner: no local ship has this index
        SceneModel* model = GetShipModel(shipType, shipIndex, true); // DC-aware: DcShipKind picks the hull's model
        if (model == NULL) {
            continue;
        }
        const int heading = p->heading;
#ifdef PIRATES_DC
        const int kind = DcShipKind(shipType);
        int modelSize = (DcShipTier(shipType) + 6) * g_mapViewScale * 4 / 2 / (((g_gameFlags & GF_HalfScale) != 0) + 1);
#else
        const int kind = shipType % SHIP_KINDS;
        int modelSize = (shipType / SHIP_KINDS + 6) * g_mapViewScale * 4 / 2 / (((g_gameFlags & GF_HalfScale) != 0) + 1);
#endif
        // Rocks on the swell as the flagship does (sailing/SailingRender.cpp).
#ifdef PIRATES_MODERN
        int bob = SafeGetAxisAlignedDistance((int)(long long)(SailingTickClock() * ANGLE_DEGREES(6)), ANGLE_DEGREES(7));
#else
        int bob = SafeGetAxisAlignedDistance(g_sailingFrameCount * ANGLE_DEGREES(6), ANGLE_DEGREES(7));
#endif
        int pitch = SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, bob);
        int roll = SafeGetAxisAlignedDistance(heading, bob * 4 / g_shipTypes[shipType].size);
        int seaLevel = (int)g_pWater->m_height;
#ifdef PIRATES_MODERN
        // To the fraction of a Med unit, as the ships' and the flagship's draws (above and in SailingRender).
        DrawModelAtF(model, (float)(p->xPosHi / (double)HI_PER_MED), (float)(p->yPosHi / (double)HI_PER_MED),
                     (float)seaLevel, heading - ANGLE_HALF_TURN, roll, pitch, -1, g_currentScaledInputLogTimeMs,
                     modelSize);
#else
        DrawModelAt(model, p->xPosHi / HI_PER_MED, p->yPosHi / HI_PER_MED, seaLevel, heading - ANGLE_HALF_TURN, roll,
                    pitch, -1, g_currentScaledInputLogTimeMs, modelSize);
#endif
        model->SetPennant(100);
        model->SetShipNation(g_nationCodes[NAT_Pirate], false, true);
        // The peer's chosen flag and sail emblem (version 13), over the pirate dress above.
        ApplyPeerSkin(model, p);
        if (g_shipTypes[shipType].fullModel < 0) {
#ifdef PIRATES_DC
            model->SetHullShader(DcSharedShipKind(shipType) != 0);
#else
            model->SetHullShader(shipType % SHIP_KINDS != 0);
#endif
#ifdef PIRATES_MODERN
            s_peerSailTrimMs[p->slot] =
                GetSailTrimTimeOverFrame(shipIndex, kind, g_windFromHeading, heading, s_peerSailTrimMs[p->slot],
                                         SailingFrameTicks());
#else
            s_peerSailTrimMs[p->slot] =
                GetSailTrimTime(shipIndex, kind, g_windFromHeading, heading, s_peerSailTrimMs[p->slot]);
#endif
            model->SetAnimationTime(SHA_SailTrim, s_peerSailTrimMs[p->slot]);
            // The flags at exact times, as the ships' (above).
            model->SetAnimationTime(SHA_MainFlag, g_currentScaledInputLogTimeMs / 2);
            model->SetAnimationTime(SHA_AftFlag, g_currentScaledInputLogTimeMs / 3);
            model->SetZRotation(g_windFromHeading - heading - ANGLE_HALF_TURN);
        }
    }
}
#endif

bool IsShipApproachable(int shipIndex)
{
    const Ship& s = g_ships[shipIndex];
    if (s.type != ST_None && (s.flags & SF_InView) && !(s.flags & (SF_Plundered | SF_Docked))
        && s.hullDamage < s_sinkingHull) {
        return true;
    }
    return false;
}

void RemoveShipAndCargoFromFleet(int shipIndex)
{
    int fleetCargo = 0;
    for (int i = 0; i < FLEET_SIZE; i++) {
        if (g_ships[i].type != ST_None) {
            fleetCargo += g_shipTypes[g_ships[i].type].maxCargo;
        }
    }
    if (fleetCargo != 0) {
        // The ship takes its share of the cargo hold's goods with it, and half its share of the cannons.
        int hold = g_shipTypes[g_ships[shipIndex].type].maxCargo;
        for (int good = GT_Food; good <= GT_Sugar; good++) {
            g_player.stock[good] -= hold * g_player.stock[good] / fleetCargo;
        }
        g_player.stock[GT_Cannons] -= hold * g_player.stock[GT_Cannons] / (fleetCargo * 2);
    }
    g_player.crew -= g_ships[shipIndex].crewCount;
    RemoveShipFromFleet(shipIndex);
    UpdateCrewAndCargoAllocation(0, 1);
}
