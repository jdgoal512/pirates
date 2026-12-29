#include "sailing/MapCells.h"
#include "dc/DcVenice.h"

#include <NiMatrix3.h>
#include <stdlib.h>
#include <string.h>

#include "audio/TownSounds.h"
#include "core/Angles.h"
#include "core/FrameTime.h"
#include "core/MathUtil.h"
#include "core/TextFormat.h"
#include "game/CityEconomy.h"
#include "game/CityQueries.h"
#include "game/CrewAllocation.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "render/HudDraw.h"
#include "render/SceneModel.h"
#include "render/Sky.h"
#include "render/Widescreen.h"
#include "sailing/FleetAndLandmarks.h"
#include "sailing/LandingParty.h"
#include "sailing/MapShots.h"
#include "sailing/SailingLoop.h"
#include "sailing/WorldLocations.h"
#include "terrain/LandscapeConfig.h"
#include "town/TownGossip.h"

#ifdef PIRATES_MODERN
// An animation's time that the original advanced by perTick each sailing tick (perTick * g_sailingFrameCount), on the
// sailing ticks with this frame's fraction, wrapped as the original's int.
static __forceinline int TickAnimationMs(int perTick)
{
    return (int)(long long)(perTick * SailingTickClock());
}
#endif

// Headings are binary angles: a full turn is 2^32, 0 is north, clockwise.
// The town model faces 195 degrees round from its pier; a settlement 171 degrees short of its launch direction.
static const int s_cellsTownTurn = (int)0x8aaaaaaa;
static const int s_cellsSettlementTurn = 0x7999999a;
// World text and model angles are in degrees; this makes them binary angles.
#define CELLS_HEADING_PER_DEGREE (4294967296.0 / 360.0)

static const int s_cellsTextBoxFlags = 12;
// The landing party, once in a town, is walked out of it this far at a time (hi units).
static const int s_cellsLandingStep = 62500;
// GetClosestCityMed's result when no city is in range; DrawMapCells' landing city when the party reached none.
static const int s_cellsNoCity = -1;

// The square of cells drawn is this many view scales across (a smaller one in a sea battle), shifted
// s_cellsAheadShift cells along y (none with GF_CloseView or the landing party out).
static const int s_cellsSailingSpan = 16;
static const int s_cellsBattleSpan = 10;
static const int s_cellsAheadShift = 8;

// g_townSizeStep: how a town's models are scaled, by its kind.
static const int s_townSizeSmall = -2;
static const int s_townSizeLarge = 2;
static const int s_townSizeSettlement = -3;
// A town's wealth (wealthLevel) shows in four steps, each this wide.
static const int s_wealthPerStep = 50;
static const int s_wealthSteps = 4;
// The town's buildings stand on a grid of s_townGrid x s_townGrid places around it; the fort has up to
// s_maxFortCorners corners, one per ten garrison.
enum { TOWN_GRID = 5 };
static const int s_maxFortCorners = 4;
static const int s_settlementPopulation = 5;
// townHeights: a place's ground height not looked up yet; looked up again every 128 frames, staggered by city.
static const short s_noTownHeight = -1;

// A town's name and kind: over it from s_townLabelRange cells away, or s_townLabelRangeOnScreen while on the
// screen; a city's name at the screen's edge from s_offscreenLabelRange. Fading in between s_labelFadeStart and
// s_labelFadeEnd (med units / 20); translucent where the land about it is less than s_labelSolidLandCount cells.
static const int s_townLabelRange = 3;
static const int s_townLabelRangeOnScreen = 10;
static const int s_offscreenLabelRange = 25;
static const int s_labelFadeStart = 500;
static const int s_labelFadeEnd = 450;
static const int s_labelSolidLandCount = 4;
// The town names' colours by nation (the shadow's colour for the others).
static const unsigned int s_spanishLabelColour = 0xffffe132;
static const unsigned int s_englishLabelColour = 0xffc21a1a;
static const unsigned int s_frenchLabelColour = 0xff13a1ff;
static const unsigned int s_dutchLabelColour = 0xffff7618;
static const unsigned int s_pirateLabelColour = 0xff404040;
static const unsigned int s_indianLabelColour = 0xff80ff80;
static const unsigned int s_jesuitLabelColour = 0xffffffff;
static const unsigned int s_labelShadowColour = 0xff000000;
static const unsigned int s_thinLabelShadowColour = 0xc0000000;
static const unsigned int s_offscreenLabelColour = 0x80000000;

// A hostile town fires on the flagship within s_fortRange (med units / 20): from the town while its garrison is
// below s_fortGarrison, else from the fort; one in (distance * 4 + 500) / odds frames, the odds held between
// s_fortMinOdds and s_fortMaxOdds. Each shot angers it by s_fortShotAnger up to s_fortShotAngerLimit.
static const int s_fortRange = 166;
static const int s_fortGarrison = 5;
static const int s_fortMinOdds = 5;
static const int s_fortMaxOdds = 50;
static const int s_fortShotHeight = 20;
static const int s_fortShotAnger = 2;
static const int s_fortShotAngerLimit = 100;
// Angrier than this and the town sends a pirate hunter: a warship of the nation's (rows NAT_Spanish .. NAT_Pirate
// of g_nationWarshipTypes) of up to s_hunterMaxStrength, with a maneuverability between the two limits.
static const int s_hunterAnger = 200;
static const int s_hunterMaxStrength = 3;
static const int s_hunterMaxPick = 4;
static const int s_hunterMinSkill = 2;
static const int s_hunterMaxSkill = 4;

// The town's ambience is heard within s_townHearingRange (med units / 20); g_townMusicVariant is the nation's,
// offset for a poor town or a settlement.
static const int s_townHearingRange = 250;

static __forceinline int CellsAhead()
{
    return (g_gameFlags & (GF_CloseView | GF_InLandingParty)) ? 0 : s_cellsAheadShift;
}

static __forceinline int CellsWealthStep(int wealth)
{
    int step = wealth / s_wealthPerStep;
    if (step < 0) {
        step = 0;
    } else if (step > s_wealthSteps - 1) {
        step = s_wealthSteps - 1;
    }
    return step;
}

// The landing party has walked into the town: the port is entered, then the party is put back outside it.
static __forceinline void EnterPortOverLandInline(int landingCity)
{
    EnterPort(landingCity);
    // Back out of the town the way the party came, a sixteenth of a cell at a time.
    g_landingParty.heading[0] -= ANGLE_HALF_TURN;
    int partyX = g_landingParty.xPosHi[0];
    int partyY = g_landingParty.yPosHi[0];
    do {
        partyX += SafeGetAxisAlignedDistance(g_landingParty.heading[0], s_cellsLandingStep);
        partyY += SafeGetAxisAlignedDistance(g_landingParty.heading[0] + ANGLE_QUARTER_TURN, s_cellsLandingStep);
    } while (GetClosestCityMed(partyX / HI_PER_MED, partyY / HI_PER_MED, ALL_NATIONS, 1000, CF_Invisible)
             != s_cellsNoCity);
    g_landingParty.yPosHi[0] = partyY;
    g_landingParty.xPosHi[0] = partyX;
    if (!IsLandingPartyOnLand()) {
        EndLandingParty(true);
    }
}

#ifdef PIRATES_MODERN
void EnterPortOverLand(int cityIndex)
{
    EnterPortOverLandInline(cityIndex);
}
#endif

void DrawMapCells(bool* townAudible, bool* townNear, int* townFade, bool inBattle)
{
    g_bDrawingBattleMap = inBattle;
    int span = inBattle ? s_cellsBattleSpan : s_cellsSailingSpan;
    int landingCity = s_cellsNoCity;
    for (int column = 0; column < g_mapViewScale * span / 2; column++) {
        for (int row = 0; row < g_mapViewScale * span / 2 + CellsAhead(); row++) {
            int x = g_playerXPosLo - g_mapViewScale * span / 4 + column;
            int y = g_playerYPosLo - g_mapViewScale * span / 4 + CellsAhead() + row;
            if (x < 0 || y < 0 || x >= MAP_WIDTH || y >= MAP_HEIGHT) {
                continue;
            }
            if (g_gameFlags & GF_DebugMode) {
                int screenX;
                int screenY;
                WorldToScreen(x * MED_PER_LO + MED_PER_LO / 2, y * MED_PER_LO + MED_PER_LO / 2, 0, &screenX, &screenY);
                g_textFormatter.SetText("@NUM/@NUM: ", x, y);
                strcat(g_strBuffer, _itoa(g_landCountMap[x * MAP_HEIGHT + y], g_mapCellDebugText, 10));
                g_hudTextSize = 50;
                DrawHudText(NULL, g_strBuffer, screenX, screenY, 50, -1, HUD_ALIGN_LEFT, -1, 0);
            }
            int size = g_mapViewScale * 30 / 2;
            g_townSizeStep = s_townSizeSmall;
            if (g_gameFlags & GF_HalfScale) {
                size /= 2;
            }
            int cell = x * MAP_HEIGHT + y;
            if (!(g_mapFlags[cell] & MF_HasCity)) {
                DrawMapCellFeatures(&x, &y, &size, inBattle);
                continue;
            }

            int cityIndex = GetCityAtPosition(x, y);
            CityStats& stats = g_cityStats[cityIndex];
            int playerDistance = GetRoughDistanceFromComponents(g_playerXPosLo - stats.xPosLo,
                                                                g_playerYPosLo - stats.yPosLo);
            City& town = g_cities[cityIndex];
            const CityLocation& loc = g_cityLocations[cityIndex];
            int settlementFlagZ = town.townHeights[0];
            int townX = loc.xPosMed;
            int townY = loc.yPosMed;
            int pier = loc.pierHeading;
            if (!(stats.flags & CF_SmallTown)) {
                g_townSizeStep = s_townSizeLarge;
            }
#ifdef PIRATES_DC
            switch (DcMapTownType(cityIndex)) {
#else
            switch (stats.type) {
#endif
                case CT_SpanishCity:
                case CT_EnglishCity:
                case CT_FrenchCity:
                case CT_DutchCity: {
                    int townAngle = pier + s_cellsTownTurn;
                    if (stats.flags & CF_HasPort) {
                        DrawModelAt(g_cityModels[stats.nation][CM_Small], townX, townY, 5, townAngle, 0, 0, -1,
                                    g_cityWealthModelTimes[CellsWealthStep(stats.wealthLevel)],
                                    (g_townSizeStep + 10) * size * 3 / 16);
                    } else {
                        DrawModelAt(g_cityModels[stats.nation][CM_Port], townX, townY, 5, townAngle, 0, 0, -1,
                                    g_cityWealthModelTimes[CellsWealthStep(stats.wealthLevel)],
                                    (g_townSizeStep + 10) * size * 3 / 16);
                    }
                    if (!g_bDrawingBattleMap) {
#ifdef PIRATES_MODERN
                        SceneModel* flag = DrawModelAt(g_cityFlagModel, loc.xPosMed, loc.yPosMed, 0,
                                                       g_windFromHeading - ANGLE_QUARTER_TURN, 0, 0, -1,
                                                       TickAnimationMs(town.angerAtPlayer / 4 + 30),
                                                       (g_townSizeStep + 12) * size / 8);
#else
                        SceneModel* flag = DrawModelAt(g_cityFlagModel, loc.xPosMed, loc.yPosMed, 0,
                                                       g_windFromHeading - ANGLE_QUARTER_TURN, 0, 0, -1,
                                                       (town.angerAtPlayer / 4 + 30) * g_sailingFrameCount,
                                                       (g_townSizeStep + 12) * size / 8);
#endif
#ifdef PIRATES_DC
                        flag->SetFlagTexture(DcTownFlagCode(cityIndex), CellsWealthStep(stats.wealthLevel));
#else
                        flag->SetFlagTexture(g_nationCodes[stats.type], CellsWealthStep(stats.wealthLevel));
#endif
                    }
                    int xMed = x * MED_PER_LO;
                    town.fortXPosMed = xMed;
                    int yMed = y * MED_PER_LO;
                    town.fortYPosMed = yMed;
                    // The population a building needs, by its place in the 5 x 5 grid around the town.
                    int buildingPopulation[TOWN_GRID][TOWN_GRID] = {
                        {26, 18, 8, 16, 20},
                        {20, 4, 2, 10, 14},
                        {22, 8, 12, 14, 40},
                        {50, 28, 24, 35, 45},
                        {100, 40, 22, 30, 100},
                    };
                    if (stats.type == CT_Settlement) {
                        stats.populationLevel = s_settlementPopulation;
                    }
                    int fortSteps = (stats.garrisonLevel + 5) / 10;
                    // Buildings the grid could not place on land, put on the next free place that has none.
                    int unplaced = 0;
                    if (fortSteps < 0) {
                        fortSteps = 0;
                    } else if (fortSteps > s_maxFortCorners) {
                        fortSteps = s_maxFortCorners;
                    }
                    int fortHeading = loc.fortHeading;
#ifdef PIRATES_MODERN
                    // A town past the original's population byte (FIX_PopulationOverflow) keeps a full town's fort
                    // distance; further out, the fort stood in the sea.
                    int fortPopulation = stats.populationLevel > CITY_BYTE_POPULATION_MAX ? CITY_BYTE_POPULATION_MAX
                                                                                          : stats.populationLevel;
                    int fortDistance = (fortPopulation / 10 + 10 + g_townSizeStep) * MED_PER_LO / 12;
#else
                    int fortDistance = (stats.populationLevel / 10 + 10 + g_townSizeStep) * MED_PER_LO / 12;
#endif
                    town.fortXPosMed = SafeGetAxisAlignedDistance(fortHeading, fortDistance) + townX;
                    town.fortYPosMed =
                        SafeGetAxisAlignedDistance(fortHeading + ANGLE_QUARTER_TURN, fortDistance) + townY;
                    for (int i = 0; i < fortSteps; i++) {
                        DrawModelAt(g_fortCornerModel, town.fortXPosMed, town.fortYPosMed, -20,
                                    loc.pierHeading
                                         - X87Ftol((285 - fortSteps * 45 + i * 90) * -CELLS_HEADING_PER_DEGREE),
                                    0, 0, -1, g_cityWealthModelTimes[CellsWealthStep(stats.wealthLevel)],
                                    size * 3 * 4 / (10 - g_townSizeStep));
                    }
                    // Never counted up: no ship is ever moored in the harbour.
                    int moorings = 0;
                    for (int across = -2; across <= 2; across++) {
                        for (int place = -2; place <= 2; place++) {
                            bool moored = false;
                            int ahead = place + 1;
                            if (abs(across) < 2 && ahead < 2) {
                                continue;
                            }
                            int step = g_mapViewScale * MED_PER_LO / ((8 - g_townSizeStep) * 2) * 4 / 5;
                            int bx = SafeGetAxisAlignedDistance(townAngle + ANGLE_QUARTER_TURN, step) * across + townX
                                     + SafeGetAxisAlignedDistance(townAngle, step) * ahead;
                            int by = SafeGetAxisAlignedDistance(townAngle + ANGLE_QUARTER_TURN, step) * ahead
                                     - SafeGetAxisAlignedDistance(townAngle, step) * across + townY;
                            short& height = town.townHeights[(place + 2) * TOWN_GRID + across + 2];
                            int z = height;
#ifdef PIRATES_MODERN
                            if (z == s_noTownHeight || SailingTickDue(128, cityIndex)
#else
                            if (z == s_noTownHeight || ((g_sailingFrameCount + cityIndex) & 0x7f) == 0
#endif
                                || (g_gameFlags & GF_Paused)) {
                                z = (int)g_pLandscapeManager->GetGroundHeight(true, (float)bx, (float)by, false);
                            }
                            height = (short)z;
                            if (stats.populationLevel < buildingPopulation[across + 2][place + 2]) {
                                if (z == 0) {
                                    goto moor;
                                }
                                if (unplaced == 0) {
                                    continue;
                                }
                                unplaced--;
                            } else if (z == 0) {
                                if (across != 0 || place != 0) {
                                    unplaced++;
                                moor:
                                    if (moorings == 0) {
                                        continue;
                                    }
                                    moorings--;
                                    moored = true;
                                }
                            }
                            // Never reached: the place is inside the square skipped above.
                            if (across == 0 && place == 0) {
#ifdef PIRATES_MODERN
                                SceneModel* flag = DrawModelAt(g_cityFlagModel, xMed, yMed, z, 0, 0, 0, -1,
                                                               TickAnimationMs(town.angerAtPlayer / 4 + 30),
                                                               (g_townSizeStep + 12) * size / 8);
#else
                                SceneModel* flag = DrawModelAt(g_cityFlagModel, xMed, yMed, z, 0, 0, 0, -1,
                                                               (town.angerAtPlayer / 4 + 30) * g_sailingFrameCount,
                                                               (g_townSizeStep + 12) * size / 8);
#endif
                                flag->SetFlagTexture(g_nationCodes[stats.nation], CellsWealthStep(stats.wealthLevel));
                            }
                            if (!moored) {
                                int roughDistance = GetRoughDistanceFromComponents(place, across);
                                int heading = X87Ftol(((across * place % 3 + (across + place) * 6) * 15 - 15)
                                                      * CELLS_HEADING_PER_DEGREE);
                                NiMatrix3 rotation = MakeEulerRotation(HeadingToRadians(heading), 0.0f, 0.0f);
                                g_cityModels[stats.nation][CM_Scattered]->Draw(
                                    bx, by, z, rotation, size * 16 / (roughDistance - g_townSizeStep + 10), -1,
                                    stats.wealthLevel > 100 ? 0 : 66);
                            } else {
                                int direction = town.shipLaunchDirection;
                                bx += g_dirToXOffset[direction] * MED_PER_LO / 4;
                                by += g_dirToYOffset[direction] * MED_PER_LO / 4;
                                int heading = DegreesToHeading((direction | 1) * 45);
                                NiMatrix3 rotation = MakeEulerRotation(HeadingToRadians(heading), 0.0f, 0.0f);
                                g_cityModels[NAT_Pirate][CM_Scattered]->Draw(
                                    bx, by, z - 150, rotation, size * 22 / (9 - g_townSizeStep), -1, 0);
                                town.fortXPosMed = bx;
                                town.fortYPosMed = by;
                            }
                        }
                    }
                    break;
                }
                case CT_PirateHaven:
                    DrawModelAt(&g_landmarkModels[LANDMARK_MODEL_PIRATE_HAVEN], loc.xPosMed, loc.yPosMed,
                                (int)g_pLandscapeManager->GetGroundHeight(true, (float)townX, (float)townY, false),
                                DirectionToHeading(town.shipLaunchDirection - 4), 0, 0, -1,
#ifdef PIRATES_MODERN
                                TickAnimationMs(30) % 1000, size * 3 / 2);
#else
                                g_sailingFrameCount * 30 % 1000, size * 3 / 2);
#endif
                    break;
                case CT_IndianVillage:
                    DrawModelAt(&g_landmarkModels[LANDMARK_MODEL_INDIAN_VILLAGE], loc.xPosMed, loc.yPosMed,
                                (int)g_pLandscapeManager->GetGroundHeight(true, (float)townX, (float)townY, false),
                                DirectionToHeading(x + y * 3), 0, 0, -1, 0, size * 2);
                    break;
                case CT_JesuitMission:
                    DrawModelAt(&g_landmarkModels[LANDMARK_MODEL_MISSION], loc.xPosMed, loc.yPosMed,
                                (int)g_pLandscapeManager->GetGroundHeight(true, (float)townX, (float)townY, false),
                                DirectionToHeading(town.shipLaunchDirection - 4), 0, 0, -1, 0, size * 2);
                    break;
                case CT_Settlement: {
                    g_townSizeStep = s_townSizeSettlement;
                    DrawModelAt(g_cityModels[stats.nation][CM_Settlement], townX, townY,
                                (int)g_pLandscapeManager->GetGroundHeight(true, (float)townX, (float)townY, false),
                                (DirectionToHeading(town.shipLaunchDirection)) - s_cellsSettlementTurn, 0, 0, -1, 0,
                                (g_townSizeStep + 10) * size * 3 / 16);
#ifdef PIRATES_MODERN
                    SceneModel* flag = DrawModelAt(g_cityFlagModel, townX, townY, settlementFlagZ, g_windFromHeading,
                                                   0, 0, -1, TickAnimationMs(town.angerAtPlayer / 4 + 30),
                                                   (g_townSizeStep + 12) * size / 14);
#else
                    SceneModel* flag = DrawModelAt(g_cityFlagModel, townX, townY, settlementFlagZ, g_windFromHeading,
                                                   0, 0, -1, (town.angerAtPlayer / 4 + 30) * g_sailingFrameCount,
                                                   (g_townSizeStep + 12) * size / 14);
#endif
                    flag->SetFlagTexture(g_nationCodes[stats.nation], CellsWealthStep(stats.wealthLevel));
                    break;
                }
            }

            int screenX;
            int screenY;
            bool onScreen = WorldToScreenAround(g_heightMap[cell], &screenX, &screenY, loc.xPosMed, loc.yPosMed,
                                         cityIndex < MAJOR_CITIES ? 500 : 250);
            int flagshipDistance = GetRoughDistanceFromComponents(g_ships[0].xPosHi / HI_PER_MED - loc.xPosMed,
                                                                  g_ships[0].yPosHi / HI_PER_MED - loc.yPosMed)
                                   / 20;
            if (flagshipDistance <= g_nearestTownDistance) {
                g_nearestTownDistance = flagshipDistance;
                g_flagshipNearestCity = cityIndex;
            }

            // A city nearby but off the screen: its name at the screen's edge, towards it.
            if (!onScreen && playerDistance <= s_offscreenLabelRange && cityIndex < MAJOR_CITIES
                && !(g_gameFlags & GF_InLandingParty) && !inBattle) {
                int heading = GetHeadingFromVector(x * MED_PER_LO - g_ships[0].xPosHi / HI_PER_MED,
                                                   y * MED_PER_LO - g_ships[0].yPosHi / HI_PER_MED);
                int turn = heading - g_ships[0].heading;
                if (abs(turn) < ANGLE_QUARTER_TURN) {
                    if (g_gameFlags & GF_CloseView) {
                        heading = turn;
                    }
#ifdef PIRATES_MODERN
                    // Widescreen: spread over and kept inside the whole screen (it points at the world), with the
                    // original's margins; vanilla's is the 640 x 480 HUD, the centred 4:3 box on a wide screen.
                    int screenLeft;
                    int screenTop;
                    int screenWidth;
                    int screenHeight;
                    GetHudMarkerRect(&screenLeft, &screenTop, &screenWidth, &screenHeight);
                    int right = screenLeft + screenWidth - 32;
                    int textX = SafeGetAxisAlignedDistance(heading, screenWidth * 3 / 4) + g_hudWidth / 2;
                    if (textX < screenLeft + 32) {
                        textX = screenLeft + 32;
                    }
                    if (textX > right) {
                        textX = right;
                    }
                    int bottom = screenTop + screenHeight - 24;
                    int textY = g_hudHeight / 2
                                - SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, screenHeight * 2 / 3);
                    if (textY < screenTop + 8) {
                        textY = screenTop + 8;
                    }
                    if (textY > bottom) {
                        textY = bottom;
                    }
#else
                    int right = g_hudWidth - 32;
                    int textX = SafeGetAxisAlignedDistance(heading, g_hudWidth * 3 / 4) + g_hudWidth / 2;
                    if (textX < 32) {
                        textX = 32;
                    }
                    if (textX > right) {
                        textX = right;
                    }
                    int bottom = g_hudHeight - 24;
                    int textY = g_hudHeight / 2
                                - SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, g_hudHeight * 2 / 3);
                    if (textY < 8) {
                        textY = 8;
                    }
                    if (textY > bottom) {
                        textY = bottom;
                    }
#endif
                    g_textFormatter.SetText("@CITYNAME", g_cityNames[cityIndex]);
                    g_hudTextSize = 50;
                    DrawHudTextCentred(g_strBuffer, textX, textY, s_offscreenLabelColour, NULL);
                }
            }

            if ((playerDistance <= s_townLabelRange || (playerDistance <= s_townLabelRangeOnScreen && onScreen))
                && !inBattle) {
                if (g_lastSailingEventFrame < g_sailingFrameCount) {
                    g_lastSailingEventFrame = g_sailingFrameCount;
                }
                g_hudTextSize = 1000 / (playerDistance + 10);
                if ((g_gameFlags & GF_DebugMode) && town.angerAtPlayer != 0) {
                    g_textFormatter.SetText("@CITYNAME a@NUM", g_cityNames[cityIndex], (int)town.angerAtPlayer);
                } else {
                    g_textFormatter.SetText("@CITYNAME", g_cityNames[cityIndex]);
                }
                g_hudTextSize = 100;
                flagshipDistance = GetRoughDistanceFromComponents(g_ships[0].xPosHi / HI_PER_MED - loc.xPosMed,
                                                                  g_ships[0].yPosHi / HI_PER_MED - loc.yPosMed)
                                   / 20;
                // The name fades in from 500 to 450 away; a town without much land around it is a little transparent.
                unsigned int shadow;
                if (flagshipDistance > s_labelFadeEnd) {
                    float fade = (s_labelFadeStart - flagshipDistance) * 0.02f;
                    if (g_landCountMap[stats.xPosLo * MAP_HEIGHT + stats.yPosLo + 1] < s_labelSolidLandCount) {
                        shadow = (int)(max(min(fade, 1.0f), 0.0f) * 192.0f) << 24;
                    } else {
                        shadow = (int)(max(min(fade, 1.0f), 0.0f) * 255.0f) << 24;
                    }
                } else {
                    shadow = g_landCountMap[stats.xPosLo * MAP_HEIGHT + stats.yPosLo + 1] < s_labelSolidLandCount
                                 ? s_thinLabelShadowColour
                                 : s_labelShadowColour;
                }
                int textSize = cityIndex < MAJOR_CITIES ? 900 : 700;
                DrawWorldText(g_strBuffer, shadow, loc.xPosMed, loc.yPosMed, 661, 0,
                              ANGLE_DEGREES((g_gameFlags & GF_CloseView) ? -90 : -70),
                              g_worldTextHeading, textSize, s_cellsTextBoxFlags, NULL);
                unsigned int colour = shadow;
                switch (stats.nation) {
                    case NAT_Spanish:
                        colour = s_spanishLabelColour;
                        break;
                    case NAT_English:
                        colour = s_englishLabelColour;
                        break;
                    case NAT_French:
                        colour = s_frenchLabelColour;
                        break;
                    case NAT_Dutch:
                        colour = s_dutchLabelColour;
                        break;
                    case NAT_Pirate:
                        colour = s_pirateLabelColour;
                        break;
                    case NAT_Indian:
                        colour = s_indianLabelColour;
                        break;
                    case NAT_Jesuit:
                        colour = s_jesuitLabelColour;
                        break;
#ifdef PIRATES_DC
                    case NAT_Venice:
                        colour = 0xffdc1e64;  // Director's Cut: Venice's crimson, RGB(220, 30, 100)
                        break;
#endif
                }
                if (g_gameFlags & GF_CloseView) {
                    int direction = ((g_worldTextHeading >> 28) + 1) >> 1 & 7;
                    DrawWorldText(g_strBuffer, colour, loc.xPosMed - g_dirToXOffset[direction],
                                  loc.yPosMed - g_dirToYOffset[direction], 666, 0,
                                  ANGLE_DEGREES(-90), g_worldTextHeading, textSize,
                                  s_cellsTextBoxFlags, NULL);
                } else {
                    DrawWorldText(g_strBuffer, colour, loc.xPosMed, loc.yPosMed - 1, 666, 0,
                                  ANGLE_DEGREES(-70), g_worldTextHeading, textSize,
                                  s_cellsTextBoxFlags, NULL);
                }

                if (cityIndex < MAJOR_CITIES) {
                    g_textFormatter.SetText("@ECONOMY @NATIONALITY @CITYTYPE", stats.wealthLevel / 50,
                                            (int)stats.nation,
                                      GetCityRank(cityIndex));
                } else if ((stats.type == CT_JesuitMission || stats.type == CT_IndianVillage)
                           && !(stats.flags & CF_Cooldown)) {
                    g_textFormatter.SetText("Friendly @NATIONALITY @LOCTYPE", (int)stats.nation, stats.type);
                } else {
                    g_textFormatter.SetText("@NATIONALITY @LOCTYPE", (int)stats.nation, stats.type);
                }
                DrawWorldText(g_strBuffer, s_labelShadowColour, loc.xPosMed, loc.yPosMed, 497, 0,
                              ANGLE_DEGREES((g_gameFlags & GF_CloseView) ? -90 : -70),
                              g_worldTextHeading, 500, s_cellsTextBoxFlags, NULL);
                if (g_gameFlags & GF_CloseView) {
                    int direction = ((g_worldTextHeading >> 28) + 1) >> 1 & 7;
                    DrawWorldText(g_strBuffer, colour, loc.xPosMed - g_dirToXOffset[direction],
                                  loc.yPosMed - g_dirToYOffset[direction], 500, 0,
                                  ANGLE_DEGREES(-90), g_worldTextHeading, 500,
                                  s_cellsTextBoxFlags, NULL);
                } else {
                    DrawWorldText(g_strBuffer, colour, loc.xPosMed, loc.yPosMed - 1, 500, 0,
                                  ANGLE_DEGREES(-70), g_worldTextHeading, 500,
                                  s_cellsTextBoxFlags, NULL);
                }

                if (g_gameFlags & GF_InLandingParty) {
                    int reached = GetClosestCityMed(g_landingParty.xPosHi[0] / HI_PER_MED,
                                                    g_landingParty.yPosHi[0] / HI_PER_MED, ALL_NATIONS, 1000,
                                                    CF_Invisible);
                    if (reached != s_cellsNoCity) {
                        landingCity = reached;
                    }
                }
                stats.flags = stats.flags | (CF_DetailsKnown | CF_LocationKnown);

                // A city that holds the player an enemy fires on the flagship from its fort and may send a pirate
                // hunter after it.
                if (!(g_gameFlags & (GF_Paused | GF_InLandingParty)) && stats.type < CT_PirateHaven) {
                    int favour = town.playerFavor;
                    int reputation = g_player.favorWithNations[stats.nation];
                    if ((favour + reputation < -1
                         || town.angerAtPlayer
                                >= ((unsigned char)g_player.promotions[stats.nation] + favour + 2) * 50)
                        && flagshipDistance < s_fortRange && town.fortXPosMed != -1) {
                        int odds = stats.garrisonLevel / 5 - reputation + 5;
                        if (odds < s_fortMinOdds) {
                            odds = s_fortMinOdds;
                        } else if (odds > s_fortMaxOdds) {
                            odds = s_fortMaxOdds;
                        }
#ifdef PIRATES_MODERN
                        // The original's one in n a tick, over the frame's ticks.
                        int oneIn = (flagshipDistance * 4 + 500) / odds;
                        if (ChanceOverFrame(oneIn > 0 ? 1.0 / oneIn : 1.0, SailingFrameTicks())) {
#else
                        if (rand1((flagshipDistance * 4 + 500) / odds) == 0) {
#endif
                            if (stats.garrisonLevel < s_fortGarrison) {
                                int leadY = SafeGetAxisAlignedDistance(g_ships[0].heading + ANGLE_QUARTER_TURN,
                                                                       g_ships[0].speed * 2);
                                FireMapShot(s_fortShotHeight, loc.xPosMed, loc.yPosMed,
                                             g_ships[0].xPosHi / HI_PER_MED
                                                 + SafeGetAxisAlignedDistance(g_ships[0].heading,
                                                                              rand1(1000 / (g_difficulty + 1)))
                                                 + SafeGetAxisAlignedDistance(g_ships[0].heading,
                                                                              g_ships[0].speed * 2),
                                             g_ships[0].yPosHi / HI_PER_MED
                                                 + (SafeGetAxisAlignedDistance(g_ships[0].heading,
                                                                               rand1(1000 / (g_difficulty + 1)))
                                                    + leadY),
                                             loc.pierHeading & ~1, MSF_None, MAP_SHOT_NO_CITY, true);
                            } else {
                                int leadY = SafeGetAxisAlignedDistance(g_ships[0].heading + ANGLE_QUARTER_TURN,
                                                                       g_ships[0].speed * 2);
                                FireMapShot(s_fortShotHeight, town.fortXPosMed, town.fortYPosMed,
                                             g_ships[0].xPosHi / HI_PER_MED
                                                 + SafeGetAxisAlignedDistance(g_ships[0].heading,
                                                                              rand1(1000 / (g_difficulty + 1)))
                                                 + SafeGetAxisAlignedDistance(g_ships[0].heading,
                                                                              g_ships[0].speed * 2),
                                             g_ships[0].yPosHi / HI_PER_MED
                                                 + (SafeGetAxisAlignedDistance(g_ships[0].heading,
                                                                               rand1(1000 / (g_difficulty + 1)))
                                                    + leadY),
                                             loc.pierHeading & ~1, MSF_None, MAP_SHOT_NO_CITY, true);
                            }
                            g_textFormatter.SetText("They're firing on us!");
                            if (town.angerAtPlayer < s_fortShotAngerLimit) {
                                town.angerAtPlayer += s_fortShotAnger;
                            }
                        }
                    }
                    short anger = town.angerAtPlayer;
                    if (town.pirateHunterShip <= 0 && anger > s_hunterAnger
                        && !(stats.flags & CF_SentPirateHunter)) {
                        int range = GetOverallCityAnger(cityIndex) / 2;
                        if (GetRoughDistanceToCity(cityIndex, 0) <= range && g_difficulty != DIF_Apprentice) {
                            int nation = stats.nation;
                            if (nation < NAT_Spanish) {
                                nation = NAT_Spanish;
                            } else if (nation > NAT_Pirate) {
                                nation = NAT_Pirate;
                            }
                            int strength = (anger + stats.wealthLevel) / 150;
                            int least = g_player.favorWithNations[stats.nation] / -10;
                            if (strength < least) {
                                strength = least;
                            }
                            if (strength > s_hunterMaxStrength) {
                                strength = s_hunterMaxStrength;
                            }
                            int pick = rand1(strength + 1);
                            if (pick < 0) {
                                pick = 0;
                            } else if (pick > s_hunterMaxPick) {
                                pick = s_hunterMaxPick;
                            }
                            eShipType hunterType = (eShipType)g_nationWarshipTypes[nation][pick];
#ifdef PIRATES_DC
                            hunterType = DcMissionWarship(stats.nation, hunterType);
#endif
                            int hunter = SpawnShip(cityIndex, hunterType);
                            int skill = 2 - g_player.favorWithNations[stats.nation] / 5;
                            g_ships[hunter].career = CAR_PirateHunter;
                            if (skill < s_hunterMinSkill) {
                                skill = s_hunterMinSkill;
                            } else if (skill > s_hunterMaxSkill) {
                                skill = s_hunterMaxSkill;
                            }
                            g_ships[hunter].maneuverability = (short)skill;
                            town.pirateHunterShip = (short)hunter;
                            stats.flags = stats.flags | CF_SentPirateHunter;
                            AddLogEvent(LE_PirateHunterFromCity, cityIndex, 0, 0);
                        }
                    }
                }

                // The town's ambience: by the flagship's distance, or the landing party's.
                int distance;
                int fade;
                if (g_gameFlags & GF_InLandingParty) {
                    distance = GetRoughDistanceFromComponents(g_landingParty.xPosHi[0] / HI_PER_MED - loc.xPosMed,
                                                              g_landingParty.yPosHi[0] / HI_PER_MED - loc.yPosMed)
                               / 20;
                    fade = distance + 30;
                    if (fade < 1) {
                        fade = 1;
                    } else if (fade > 500) {
                        fade = 500;
                    }
                } else {
                    distance = flagshipDistance;
                    fade = distance + 10;
                    if (fade < 1) {
                        fade = 1;
                    } else if (fade > 1000) {
                        fade = 1000;
                    }
                }
                int percent = fade * 100 / s_townHearingRange;
                if (distance < s_townHearingRange
                    && GetClosestCityEx(g_playerXPosLo, g_playerYPosLo, ALL_NATIONS, ANY_DISTANCE, ANY_CITY_TYPE, CF_Invisible)
                           == cityIndex) {
                    if (stats.type < CT_PirateHaven) {
                        int nation = stats.nation;
                        if (stats.wealthLevel / s_wealthPerStep < 1) {
                            g_townMusicVariant = nation + TOWN_MUSIC_POOR_COLONY;
                        } else {
                            g_townMusicVariant = nation;
                        }
#ifdef PIRATES_DC
                        g_townMusicVariant = DcTownMusicVariant(g_townMusicVariant, nation);
#endif
                        int favour = town.playerFavor;
                        if (g_player.favorWithNations[nation] + favour >= -1
                            && town.angerAtPlayer < ((unsigned char)g_player.promotions[nation] + favour + 2) * 50) {
                            if (percent > 0) {
                                *townAudible = true;
                            }
                            *townNear = true;
                            *townFade = percent < *townFade ? percent : *townFade;
                        }
                    } else if (stats.type <= CT_Settlement) {
                        if (percent > 0) {
                            *townAudible = true;
                            if (stats.type == CT_Settlement) {
                                g_townMusicVariant = stats.nation + TOWN_MUSIC_SETTLEMENT;
                            } else {
                                g_townMusicVariant = stats.nation;
                            }
#ifdef PIRATES_DC
                            g_townMusicVariant = DcTownMusicVariant(g_townMusicVariant, stats.nation);
#endif
                        }
                        *townNear = true;
                        *townFade = percent < *townFade ? percent : *townFade;
                    }
                }
            }
        }
    }

    if (landingCity != s_cellsNoCity) {
        EnterPortOverLandInline(landingCity);
    }
}
