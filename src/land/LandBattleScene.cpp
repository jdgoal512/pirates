#include "land/LandBattleScene.h"
#include "dc/DcWorld.h"

#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <NiMain.h>

#include "audio/GameAudio.h"
#include "audio/AudioScripts.h"
#include "core/Angles.h"
#include "game/GameGlobals.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "land/LandBattleGrid.h"
#include "land/LandBattleLoop.h"
#include "land/LandBattleSetup.h"
#include "platform/MovieAndGamepad.h"
#include "render/HudDraw.h"
#include "render/ModelParts.h"
#include "render/Renderer.h"
#include "render/SceneLighting.h"
#include "render/Sky.h"
#include "render/Water.h"
#include "terrain/LandscapeConfig.h"
#include "terrain/Terrain.h"
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
#include "platform/SdlHost.h"
#endif

static const int s_landVolleyMs = 5000;
static const float s_landStickThreshold = 0.35f;
static const int s_landArrowSize = 45;
static const int s_landMaxPlacementFailures = 1000;
static const int s_landNoonTime = 1200;
static const int s_landMenPerGarrisonLevel = 20;
// Targeting: melee units count an enemy in forest, or one steadier than they are (melee and panic steps), as this
// much further; an enemy only last seen counts as further, and is forgotten nearer than the forget range.
static const int s_landSteadierPenalty = 3 * LAND_CELL_SIZE;
static const int s_landRetreatColumn = 4;          // a defender with nothing to fight walks back to here

void OrderLandUnit(int side, int index, int direction)
{
    ClearLandMoveSquares();
    if (g_landActiveSide == LAND_SIDE_PARTY && g_landSelectedUnit != LAND_NO_UNIT
        && g_landUnits[0][g_landSelectedUnit].destX > 0) {
        return;
    }
    LandUnit& unit = g_landUnits[side][index];
    if (side == LAND_SIDE_PARTY) {
        g_cameraAimX = unit.figureX[0];
        g_cameraAimY = unit.figureY[0];
    } else if (unit.flags & (LUF_Visible | LUF_Charging)) {
        if (!(unit.flags & (LUF_Firing | LUF_Charging)) || unit.target == LAND_NO_UNIT) {
            g_cameraAimX = (unit.figureX[0] + g_landCameraX) / 2;
            g_cameraAimY = (unit.figureY[0] + g_landCameraY) / 2;
        } else {
            const LandUnit& target = g_landUnits[1 - side][unit.target];
            g_cameraAimX = (target.figureX[0] + unit.figureX[0]) / 2;
            g_cameraAimY = (target.figureY[0] + unit.figureY[0]) / 2;
        }
    }
    unit.flags &= ~LUF_Holding;

    if (direction == LAND_ORDER_FIRE) {
#ifdef PIRATES_MODERN
        // The pad: the party's volley.
        if (side == LAND_SIDE_PARTY) {
            PulseGamepadRumble(0.4f, 200);
        }
#endif
        unit.flags |= LUF_Firing;
        for (int f = 0; f < LAND_FIGURES_PER_UNIT; f++) {
#ifdef PIRATES_MODERN
            // In ms (UpdateLandBattleSide): the original's ticks.
            unit.figureReload[f] = (short)(rand1(g_landUnitTypes[unit.type].reload * 10) * LAND_TICK_MS);
#else
            unit.figureReload[f] = rand1(g_landUnitTypes[unit.type].reload * 10);
#endif
            unit.flags &= ~(LUF_FigureFired << f);
        }
        g_landSelectedUnit = LAND_NO_UNIT;
#ifdef PIRATES_MODERN
        g_landCombatResolveTime = (int)GetElapsedTimeMs() + s_landVolleyMs;  // whole ms: a deadline on the wall clock
#else
        g_landCombatResolveTime = GetElapsedTimeMs() + s_landVolleyMs;
#endif
        unit.flags |= LUF_Done;
        unit.movesLeft = 0;
        return;
    }
#ifdef PIRATES_MODERN
    // Ctrl, or the pad's RT held (land/LandBattleSetup.h): the unit turns where it stands.
    if (side == LAND_SIDE_PARTY && IsLandCtrlHeld()) {
#else
    if (side == LAND_SIDE_PARTY && GetAsyncKeyState(VK_CONTROL)) {
#endif
        unit.facing = direction;
        unit.figureHeading[0] = DirectionToHeading(direction);
        unit.heading = DirectionToHeading(direction);
        g_landSelectedUnit = LAND_NO_UNIT;
        return;
    }

    int x = unit.gridX + g_dirToXOffset[direction];
    int y = unit.gridY + g_dirToYOffset[direction];
    if (FindLandUnitAt(x, y, LAND_ANY_SIDE) == LAND_NO_UNIT && x >= 0 && x < LAND_GRID_SIZE && y >= 0
        && y < LAND_GRID_SIZE) {
        int cellX = x * LAND_CELL_SIZE + g_landOriginX;
        int cellY = y * LAND_CELL_SIZE + g_landOriginY;
        unit.destX = unit.x = cellX;
        unit.destY = unit.y = cellY;
        if (GetLandTerrainAtCell(x, y) == LT_Blocked) {
#ifdef PIRATES_MODERN
            // Gameplay fix: the original leaves x / y in the rock cell while the unit stays in its own, so its next
            // melee takes the high ground from the rocks; the fix puts them back in the unit's cell.
            if (IsFixEnabled(FIX_LandBattleRockStep)) {
                unit.x = unit.gridX * LAND_CELL_SIZE + g_landOriginX;
                unit.y = unit.gridY * LAND_CELL_SIZE + g_landOriginY;
            }
#endif
            if (side == LAND_SIDE_PARTY) {
                QueuePlaySound2D(S2D_LandBattle_UnitPositionSelected, -1, -1, -1, NULL, -1.0f, -1);
            }
            unit.destX = 0;
            if (side == LAND_SIDE_PARTY) {
                return;
            }
            unit.movesLeft = 0;
            unit.stepCounter = LAND_STEPS_DONE;
            unit.flags |= LUF_Done;
            return;
        }
        unit.gridX = x;
        unit.gridY = y;
        unit.facing = direction;
        if (side == LAND_SIDE_PARTY) {
            g_cameraAimX = cellX;
            g_cameraAimY = cellY;
        }
        // Forest ends the move, except for the natives.
        if (GetLandTerrain(cellX, cellY) != LT_Forest || unit.type == LUT_NativeArchers
            || unit.type == LUT_NativeScouts) {
            unit.stepCounter--;
            unit.movesLeft--;
            if (unit.movesLeft <= 0) {
                unit.flags |= LUF_Done;
            }
        } else {
            unit.movesLeft = 0;
            unit.stepCounter = LAND_STEPS_DONE;
            unit.flags |= LUF_Done;
        }
    } else {
        int enemyIndex = FindLandUnitAt(x, y, 1 - side);
        if (enemyIndex != LAND_NO_UNIT && !(g_landUnits[1 - side][enemyIndex].flags & (LUF_Charging | LUF_Engaged))) {
            LandUnit& enemy = g_landUnits[1 - side][enemyIndex];
            unit.destX = enemy.x;
            unit.destY = enemy.y;
            unit.facing = direction;
            unit.flags |= LUF_Charging | LUF_Engaged;
            if (!(enemy.flags & LUF_Visible)) {
                enemy.flags |= LUF_Ambushed;
            }
            enemy.flags |= LUF_Charging | LUF_StayVisible | LUF_Visible;
            unit.target = enemyIndex;
            for (int f = 0; f < LAND_FIGURES_PER_UNIT; f++) {
#ifdef PIRATES_MODERN
                unit.figureReload[f] = (short)(rand() % 20 * LAND_TICK_MS);
                enemy.figureReload[f] = (short)(rand() % 20 * LAND_TICK_MS);
#else
                unit.figureReload[f] = rand() % 20;
                enemy.figureReload[f] = rand() % 20;
#endif
            }
            unit.stepCounter--;
            g_landCombatResolveTime = 0;
            unit.movesLeft -= 2 - (GetLandTerrain(enemy.x, enemy.y) != LT_Forest);
            if (side == LAND_SIDE_PARTY) {
                g_cameraAimX = unit.destX;
                g_cameraAimY = unit.destY;
            }
        } else if (side == LAND_SIDE_PARTY) {
            QueuePlaySound2D(S2D_LandBattle_UnitPositionSelected, -1, -1, -1, NULL, -1.0f, -1);
        } else {
            unit.movesLeft = 0;
            unit.stepCounter = LAND_STEPS_DONE;
            unit.flags |= LUF_Done;
        }
    }

    if (unit.destX > 0) {
        if (!(unit.flags & LUF_StayVisible)) {
            unit.flags &= ~LUF_Visible;
        }
        unit.flags &= ~LUF_StayVisible;
    }
    unit.flags &= ~LUF_UnderFire;
#ifdef PIRATES_MODERN
    // Gameplay fix: the original compares the column with the town's row (8), so the party is seen from column 4 on;
    // the fix sees it from four columns before the town (11).
    if (side == LAND_SIDE_PARTY
        && unit.gridX >= (IsFixEnabled(FIX_LandBattleSighting) ? g_landTownX : g_landTownY) - 4) {
#else
    if (side == LAND_SIDE_PARTY && unit.gridX >= g_landTownY - 4) {
#endif
        unit.flags |= LUF_Visible | LUF_StayVisible;
    }
    if (g_landActiveSide == LAND_SIDE_DEFENDERS
        || (g_landActiveSide == LAND_SIDE_PARTY && g_landSelectedUnit != LAND_NO_UNIT && unit.movesLeft <= 0)) {
        g_landSelectedUnit = LAND_NO_UNIT;
    }
    ClearLandMoveSquares();
}

void RunLandUnitAI(int side, int index)
{
    LandUnit& unit = g_landUnits[side][index];
    if (unit.movesLeft <= 0 || unit.panic >= LAND_ROUTED) {
        unit.flags |= LUF_Done;
        unit.movesLeft = 0;
        g_landSelectedUnit = LAND_NO_UNIT;
        return;
    }

    // The target: the nearest enemy in sight (melee units shun the ones in forest and the ones steadier than they
    // are), else the nearest one last seen.
    unsigned int seen = 0;
    unit.targetDistance = LAND_FAR;
    unit.target = LAND_NO_UNIT;
    for (int i = 0; i < LAND_UNITS_PER_SIDE; i++) {
        LandUnit& enemy = g_landUnits[1 - side][i];
        if (enemy.type == LUT_None || enemy.liveFigures == 0 || enemy.panic >= LAND_ROUTED) {
            continue;
        }
        int enemyX = enemy.figureX[0];
        int enemyY = enemy.figureY[0];
        if (HasLineOfSight(unit.figureX[0], unit.figureY[0], enemyX, enemyY, side, index)
            || (enemy.flags & LUF_Firing)) {
            enemy.flags |= LUF_Visible | LUF_StayVisible;
            enemy.lastSeenX = enemyX;
            enemy.lastSeenY = enemyY;
            seen |= 1 << i;
        }
        if (enemy.flags & LUF_Visible) {
            char range = g_landUnitTypes[unit.type].range;
            if (range == 0 || (seen & (1 << i))) {
                int distance = GetRoughDistanceFromComponents(enemyX - unit.figureX[0], enemyY - unit.figureY[0]);
                if (enemy.flags & LUF_ReachedGate) {
                    distance /= 2;
                }
                char melee = g_landUnitTypes[unit.type].melee;
                if (melee >= s_landStrongMelee && GetLandTerrain(enemy.lastSeenX, enemy.lastSeenY) == LT_Forest
                    && distance > LAND_CELL_SIZE) {
                    distance += s_landForestPenalty;
                }
                if (range == 0
                    && enemy.panic / LAND_PANIC_STEP + melee
                           < g_landUnitTypes[enemy.type].melee + unit.panic / LAND_PANIC_STEP) {
                    distance += s_landSteadierPenalty;
                }
                if (distance < unit.targetDistance) {
                    unit.target = i;
                    unit.targetDistance = distance;
                }
                continue;
            }
        }
        if (enemy.lastSeenX != 0) {
            int distance = GetRoughDistanceFromComponents(enemy.lastSeenX - unit.figureX[0],
                                                          enemy.lastSeenY - unit.figureY[0])
                           + s_landLastSeenPenalty;
            if (distance < unit.targetDistance) {
                unit.target = i;
                unit.targetDistance = distance;
            }
            if (distance < s_landLastSeenForget) {
                enemy.lastSeenX = 0;
            }
        }
    }
    // Computed and not used (as in UpdateLandBattleSide).
    int nearestFriend = 0xffffff;
    for (int i = 0; i < LAND_UNITS_PER_SIDE; i++) {
        const LandUnit& other = g_landUnits[side][i];
        if (other.type != LUT_None && other.liveFigures != 0 && other.panic < LAND_ROUTED && i != index) {
            int distance = GetRoughDistanceFromComponents(other.figureX[0] - unit.figureX[0],
                                                          other.figureY[0] - unit.figureY[0]);
            if (distance < nearestFriend) {
                nearestFriend = distance;
            }
        }
    }

    if (unit.target == LAND_NO_UNIT) {
        if (unit.gridX > s_landRetreatColumn) {
            OrderLandUnit(side, index, DIR_W);
        }
        unit.stepCounter = LAND_STEPS_DONE;
        unit.movesLeft = 0;
        return;
    }

    // Heading and distance to where the target was last seen (it is the target's position when it is in sight).
    const LandUnit& enemy = g_landUnits[1 - side][unit.target];
    int dx = enemy.lastSeenX - unit.figureX[0];
    int dy = enemy.lastSeenY - unit.figureY[0];
    int heading = GetHeadingFromVector(dx, dy);
    unit.targetDistance = GetRoughDistanceFromComponents(dx, dy);
    char range = g_landUnitTypes[unit.type].range;
    const LandUnitType& enemyType = g_landUnitTypes[enemy.type];
    unit.destX = 0;
    if (unit.targetDistance < range * LAND_CELL_SIZE + LAND_CELL_SIZE / 2 && (seen & (1 << unit.target))
        && (enemyType.range <= range || g_landUnitTypes[unit.type].melee <= enemyType.melee
            || unit.panic > enemy.panic + 20)) {
        // In range and seen: stand and fire, unless outranged by a weaker, steadier enemy.
        unit.destX = 0;
    } else {
        if (range == 0 || range < enemyType.range) {
            unit.destX = enemy.figureX[0];
            unit.destY = enemy.figureY[0];
            unit.aiGoalX = enemy.gridX;
            unit.aiGoalY = enemy.gridY;
        }
        if (range != 0
            && ((enemy.flags & LUF_ReachedGate) || !(seen & (1 << unit.target))
                || (range > enemyType.range && unit.panic < 20))) {
            unit.destX = enemy.figureX[0];
            unit.destY = enemy.figureY[0];
            unit.aiGoalX = enemy.gridX;
            unit.aiGoalY = enemy.gridY;
        }
        // Cavalry does not ride into forest at shooters that can reach it.
        if (unit.type == LUT_Cavalry && g_landTerrain[enemy.gridX][enemy.gridY] == LT_Forest
            && enemy.type != LUT_Gunmen && unit.targetDistance < (enemyType.range + 2) * LAND_CELL_SIZE) {
            unit.destX = 0;
            unit.aiGoalX = 0;
        }
    }

    if (unit.destX == 0) {
        if (abs(heading - unit.figureHeading[0]) > ANGLE_DEGREES(30)) {
            unit.figureHeading[0] = heading;
        }
        OrderLandUnit(side, index, LAND_ORDER_FIRE);
        return;
    }
    int direction = GetLandPathDirection(unit.gridX, unit.gridY, unit.aiGoalX, unit.aiGoalY);
    unit.destX = 0;
    if (side != LAND_SIDE_PARTY && direction == LAND_NO_DIRECTION) {
        unit.stepCounter = LAND_STEPS_DONE;
        unit.movesLeft = 0;
    }
    OrderLandUnit(side, index, direction);
}

void ClearLandMoveSquares()
{
    for (int x = 0; x < LAND_GRID_SIZE; x++) {
        for (int y = 0; y < LAND_GRID_SIZE; y++) {
            g_pLandGround->SetCell(LGL_Move, x, y, false, 1.0f);
            g_pLandGround->SetCell(LGL_Attack, x, y, false, 1.0f);
        }
    }
}

void SelectNextLandUnit(bool force)
{
    if ((g_gameFlags & GF_Paused) || g_landBattleOutcome != 0) {
        return;
    }
    if (!force && g_landActiveSide == LAND_SIDE_PARTY && g_landSelectedUnit != LAND_NO_UNIT
        && g_landUnits[0][g_landSelectedUnit].movesLeft > 0) {
        return;
    }
    g_landMessageTimer = LAND_NO_MESSAGE;
    g_landSelectedUnit = g_landNextUnit;
    g_landFireTargetIndex = LAND_NO_UNIT;
    ClearLandMoveSquares();
    int side = g_landActiveSide;
    LandUnit& unit = g_landUnits[side][g_landSelectedUnit];
    if ((unit.panic < LAND_ROUTED && !(unit.flags & (LUF_Firing | LUF_Engaged))) || unit.movesLeft <= 0) {
        if (unit.movesLeft > 0) {
            if (side != LAND_SIDE_PARTY) {
                RunLandUnitAI(side, g_landSelectedUnit);
            }
            return;
        }
        unit.flags |= LUF_Done;
    }
    for (int i = 0; i < LAND_UNITS_PER_SIDE; i++) {
        int next = (g_landNextUnit + i) % LAND_UNITS_PER_SIDE;
        const LandUnit& candidate = g_landUnits[side][next];
        if (!(candidate.flags & LUF_Done) && candidate.movesLeft > 0 && candidate.figures > 0
            && candidate.panic < LAND_ROUTED) {
            g_landSelectedUnit = next;
            if (side != LAND_SIDE_PARTY) {
                RunLandUnitAI(side, next);
                return;
            }
            if (next != LAND_NO_UNIT) {
                g_cameraAimX = g_landUnits[side][next].figureX[0];
                g_cameraAimY = g_landUnits[side][next].figureY[0];
            }
            return;
        }
    }
    StartLandTurn(1 - side);
}

void DrawLandGamepadArrow()
{
    float stickX = g_gamepads.pads[g_activeGamepadPort].channels[GPAD_LEFT_X].value;
    float stickY = g_gamepads.pads[g_activeGamepadPort].channels[GPAD_LEFT_Y].value;
    unsigned int heading = 0;
    int offsetX = 0;
    int offsetY = 0;
    int direction = 0;
    // The arrow lies half a cell out from the unit, pointing a quarter turn short of the direction's heading.
    if (stickX > s_landStickThreshold) {
        offsetY = -LAND_CELL_SIZE / 2;
        if (stickY > s_landStickThreshold) {
            heading = ANGLE_EIGHTH_TURN;
            offsetX = LAND_CELL_SIZE / 2;
            direction = DIR_SE;
        } else if (stickY < -s_landStickThreshold) {
            heading = ANGLE_QUARTER_TURN + ANGLE_EIGHTH_TURN;
            offsetX = -LAND_CELL_SIZE / 2;
            direction = DIR_SW;
        } else {
            heading = ANGLE_QUARTER_TURN;
            direction = DIR_S;
        }
    } else if (stickX < -s_landStickThreshold) {
        offsetY = LAND_CELL_SIZE / 2;
        if (stickY > s_landStickThreshold) {
            heading = ANGLE_THREE_QUARTER_TURN + ANGLE_EIGHTH_TURN;
            offsetX = LAND_CELL_SIZE / 2;
            direction = DIR_NE;
        } else if (stickY < -s_landStickThreshold) {
            heading = ANGLE_HALF_TURN + ANGLE_EIGHTH_TURN;
            offsetX = -LAND_CELL_SIZE / 2;
            direction = DIR_NW;
        } else {
            heading = ANGLE_THREE_QUARTER_TURN;
            direction = DIR_N;
        }
    } else if (stickY > s_landStickThreshold) {
        heading = 0;
        offsetX = LAND_CELL_SIZE / 2;
        direction = DIR_E;
    } else if (stickY < -s_landStickThreshold) {
        heading = ANGLE_HALF_TURN;
        offsetX = -LAND_CELL_SIZE / 2;
        direction = DIR_W;
    }
    if (fabs(stickX) + fabs(stickY) >= s_landStickThreshold) {
        const LandUnit& unit = g_landUnits[g_landPlayerSide][g_landSelectedUnit];
        if (FindLandUnitAt(unit.gridX + g_dirToXOffset[direction], unit.gridY + g_dirToYOffset[direction],
                           LAND_ANY_SIDE) == LAND_NO_UNIT) {
            const LandUnit& selected = g_landUnits[g_landActiveSide][g_landSelectedUnit];
            g_landProjectedModel->DrawProjected(selected.figureX[0] + offsetX, selected.figureY[0] + offsetY,
                                                heading + ANGLE_QUARTER_TURN, s_landArrowSize, "XLandBattleArrow.dds",
                                                false);
        }
    }
}

void GenerateLandTerrain()
{
    int x = -1;
    int y = -1;
    int kind = 0;
    memset(g_landTerrain, 0, sizeof(g_landTerrain));
    // Random walks that alternate between forest and rocks; the cells around the gate stay forest.
    for (int steps = 170; steps != 0; steps--) {
        if (x < 0 || y < 0 || x >= LAND_GRID_SIZE || y >= LAND_GRID_SIZE || rand() % 5 == 0) {
            x = rand() % LAND_GRID_SIZE;
            y = rand() % LAND_GRID_SIZE;
            kind ^= 1;
        } else {
            g_landTerrain[x][y] = (kind % 2 == 0) + LT_Forest;
            if (GetRoughDistanceFromComponents(x - LAND_GATE_GRID_X, y - LAND_GATE_GRID_Y) < 3) {
                g_landTerrain[x][y] = LT_Forest;
            }
            if (rand() % 2 != 0) {
                x += rand() % 2 != 0 ? 1 : -1;
            } else {
                y += rand() % 2 != 0 ? 1 : -1;
            }
        }
    }
    // The town at the right edge (wider at the native village), the wall beside the gate, and the sea.
    for (int gx = 0; gx < LAND_GRID_SIZE; gx++) {
        for (int gy = 0; gy < LAND_GRID_SIZE; gy++) {
            if (((gy >= 6 && gy <= 10) || (g_landNativeVillage && gy >= 4 && gy <= 10)) && gx >= 14) {
                g_landTerrain[gx][gy] = LT_BlockedBare;
            } else if (gx == LAND_GATE_GRID_X) {
                if (gy == 7 || gy == 8) {
                    g_landTerrain[LAND_GATE_GRID_X][gy] = LT_BlockedBare;
                } else if (gy == LAND_GATE_GRID_Y) {
                    g_landTerrain[LAND_GATE_GRID_X][LAND_GATE_GRID_Y] = LT_Open;
                }
            }
            if ((int)g_pLandscapeManager->GetGroundHeight(
                    true, (float)((g_landGridOriginX + gx - LAND_GRID_SIZE / 2) * LAND_CELL_SIZE),
                    (float)((g_landGridOriginY + gy - LAND_GRID_SIZE / 2) * LAND_CELL_SIZE), true)
                <= 0) {
                g_landTerrain[gx][gy] = LT_BlockedBare;
            }
        }
    }
}

#ifdef PIRATES_DC
// Director's Cut (DC_LandBattles): the defenders wear their town owner's colours - s e f d, the Pirates and Indians
// s, the Jesuits j, Venice v (Pak9 has the j and v sets; the original loaded the Spanish set for every town).
static char s_landArmyLetter = 's';
static String s_landArmyModel;
static const char* LandArmyModel(const char* vanilla, const char* stem)
{
    if (s_landArmyLetter == 's') {
        return vanilla;
    }
    // With DC_LandBattles off the nation-uniforms fix still colours the English, French and Dutch sets (the fix
    // never knew the Jesuit and Venetian ones, which live in Pak9).
    if (!IsDcEnabled(DC_LandBattles)
        && (s_landArmyLetter == 'j' || s_landArmyLetter == 'v' || !IsFixEnabled(FIX_NationUniforms))) {
        return vanilla;
    }
    s_landArmyModel.Format("%s_%c.kfm", stem, s_landArmyLetter);
    return s_landArmyModel.m_chars;
}
#define LAND_ARMY_MODEL(vanilla, stem) LandArmyModel(vanilla, stem)

// The restored artillery and the Indian allies, once both sides are placed.
static void DcFinishLandArmies()
{
    if (!IsDcEnabled(DC_LandBattles) || g_landNativeVillage) {
        return;
    }
    // Artillery (type 4: stats, model and combat were there, no defender was ever made one): with four defender
    // units one infantry unit by the gate becomes a battery, with eight two.
    int units = 0;
    for (int i = 0; i < LAND_UNITS_PER_SIDE; i++) {
        if (g_landUnits[LAND_SIDE_DEFENDERS][i].figures != 0) {
            units++;
        }
    }
    int batteries = units >= 8 ? 2 : units >= 4 ? 1 : 0;
    for (int i = 1; i < LAND_UNITS_PER_SIDE && batteries != 0; i++) {
        LandUnit& unit = g_landUnits[LAND_SIDE_DEFENDERS][i];
        if (unit.figures != 0 && unit.type == LUT_Soldiers) {
            unit.type = LUT_Artillery;
            unit.movesLeft = 1;
            batteries--;
        }
    }
    // Indian allies (the Piratepedia's axemen and bowmen 'may fight for you'): favour 1+ with the Indians brings one
    // unit half the time, 5+ one unit and half the time a second; six to eight figures beside the player's officers.
    int favor = g_player.favorWithNations[NAT_Indian];
    int allies = favor >= 5 ? 1 + rand() % 2 : favor >= 1 ? rand() % 2 : 0;
    const LandUnit& leader = g_landUnits[LAND_SIDE_PARTY][0];
    for (int ally = 0; ally < allies; ally++) {
        for (int ring = 1; ring <= 3; ring++) {
            bool placed = false;
            for (int d = 0; d < DIR_COUNT && !placed; d++) {
                int x = leader.gridX + g_dirToXOffset[d] * ring;
                int y = leader.gridY + g_dirToYOffset[d] * ring;
                if (x < 0 || y < 0 || x >= LAND_GRID_SIZE || y >= LAND_GRID_SIZE || g_landTerrain[x][y] == LT_Blocked
                    || FindLandUnitAt(x, y, LAND_ANY_SIDE)) {
                    continue;
                }
                AddLandUnit(LAND_SIDE_PARTY, rand() % 2 ? LUT_NativeArchers : LUT_NativeScouts, rand() % 3 + 6, x, y,
                            DIR_E);
                placed = true;
            }
            if (placed) {
                break;
            }
        }
    }
}
#else
#define LAND_ARMY_MODEL(vanilla, stem) vanilla
#endif

void SetUpLandBattle(int city)
{
    WaitCursor waitCursor;
    OpenLandBattleScene();
    g_landSavedGameFlags = g_gameFlags;
    g_spTimeOfDay = LoadNif("landbattle_light.nif");
    g_landShowGrid = g_difficulty == 0;
#ifdef PIRATES_DC
    g_landNativeVillage = city == DcHideoutCity();  // Montalban's hideout (46 with Bermuda)
#else
    g_landNativeVillage = city == LAND_NATIVE_VILLAGE;
#endif
    g_landReachedGate = false;
#ifdef PIRATES_DC
    {
        int owner = g_cityStats[city].nation;
        s_landArmyLetter = owner >= NAT_Spanish && owner <= NAT_Dutch ? "sefd"[owner]
                           : owner == NAT_Jesuit ? 'j' : owner == NAT_Venice ? 'v' : 's';
    }
#endif
    g_timeOfDay = s_landNoonTime;
    SetTimeOfDay(s_landNoonTime);
    g_landWaterWasShown = g_pWater->m_bShown;
    g_landOriginX = (g_landGridOriginX - LAND_GRID_SIZE / 2) * LAND_CELL_SIZE;
    g_landOriginY = (g_landGridOriginY - LAND_GRID_SIZE / 2) * LAND_CELL_SIZE;
    g_bUpdateEffects = 1;
    g_pWater->Show();

    LandscapeManager* landscape = g_pLandscapeManager;
    landscape->m_unused10 = landscape->m_unused10Default;
    g_landGateX = (g_landTownX + g_landGridOriginX - 10) * LAND_CELL_SIZE;
    g_landGateY = (g_landTownY + g_landGridOriginY - 7) * LAND_CELL_SIZE;
    landscape->m_framesSinceStreaming = 10;
    landscape->m_bForceStreaming = true;
    if (g_gameFlags & GF_InLandingParty) {
        landscape->RestoreNavTextures();
    }
    int townX = (g_landTownX + 1) * LAND_CELL_SIZE + g_landOriginX;
    int townY = g_landTownY * LAND_CELL_SIZE + 334 + g_landOriginY;
    float townZ = (float)(int)g_pLandscapeManager->GetGroundHeight(true, (float)townX, (float)townY, true);
    g_pLandscapeManager->AddFeature(false, (float)townX, (float)townY, townZ, 2000.0f);
    if (g_landNativeVillage) {
        g_pLandscapeManager->AddFeature(false, (float)(g_landTownX * LAND_CELL_SIZE + g_landOriginX),
                                           ((float)g_landTownY - 2.75f) * 1000.0f + (float)g_landOriginY - 666.0f,
                                           townZ, 1000.0f);
    }
    g_pLandscapeManager->UseLBTextures();
    g_pLandscapeManager->UpdateStreaming(g_landGridOriginX * LAND_CELL_SIZE, g_landGridOriginY * LAND_CELL_SIZE);
    landscape = g_pLandscapeManager;
    for (int i = 0; i < landscape->m_terrainCount; i++) {
        landscape->m_terrains[i].SetCanopyHidden(true);
    }
    SetCameraNearFar(g_spCamera, 500.0f, 50000.0f);

    g_landUnitModels[LUT_Swordsmen][0] =
        new SceneModel("land_battle_crew_1.kfm", 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landUnitModels[LUT_Swordsmen][1] =
        new SceneModel("land_battle_crew_2.kfm", 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landUnitModels[LUT_Swordsmen][2] =
        new SceneModel("land_battle_crew_3.kfm", 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landUnitModels[LUT_Gunmen][0] =
        new SceneModel("land_battle_crew_4.kfm", 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landUnitModels[LUT_Gunmen][1] =
        new SceneModel("land_battle_crew_6.kfm", 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landUnitModels[LUT_Gunmen][2] =
        new SceneModel("land_battle_crew_7.kfm", 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    // The defenders' models: the Spanish set, whatever the town's nation. (With the Director's Cut compiled in,
    // LAND_ARMY_MODEL below picks the town owner's set instead; see LandArmyModel.)
#ifndef PIRATES_DC
    const char* soldierModel = "musk_s.kfm";
    const char* cavalryModel = "cav_s.kfm";
    const char* officerModel = "land_battle_cpt_grd_s.kfm";
#ifdef PIRATES_MODERN
    // Gameplay fix FIX_NationUniforms: the town's nation's set. The assets hold a complete one for England, France and
    // the Netherlands that the original never loads; the native village and a town of any other owner keep the Spanish
    // set. Nobody is placed with the artillery model, so it stays art_s.
    if (IsFixEnabled(FIX_NationUniforms) && !g_landNativeVillage) {
        switch (g_cityStats[city].nation) {
        case NAT_English:
            soldierModel = "musk_e.kfm";
            cavalryModel = "cav_e.kfm";
            officerModel = "land_battle_cpt_grd_e.kfm";
            break;
        case NAT_French:
            soldierModel = "musk_f.kfm";
            cavalryModel = "cav_f.kfm";
            officerModel = "land_battle_cpt_grd_f.kfm";
            break;
        case NAT_Dutch:
            soldierModel = "musk_d.kfm";
            cavalryModel = "cav_d.kfm";
            officerModel = "land_battle_cpt_grd_d.kfm";
            break;
        default:
            break;
        }
    }
#endif
#endif
    g_landUnitModels[LUT_Soldiers][0] =
        new SceneModel(LAND_ARMY_MODEL("musk_s.kfm", "musk"), 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landUnitModels[LUT_Cavalry][0] =
        new SceneModel(LAND_ARMY_MODEL("cav_s.kfm", "cav"), 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landUnitModels[LUT_Artillery][0] =
        new SceneModel(LAND_ARMY_MODEL("art_s.kfm", "art"), 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landUnitModels[LUT_NativeArchers][0] =
        new SceneModel("indian_archer.kfm", 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landUnitModels[LUT_NativeScouts][0] =
        new SceneModel("indian_scout.kfm", 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landUnitModels[LUT_Officers][0] =
        new SceneModel(LAND_ARMY_MODEL("land_battle_cpt_grd_s.kfm", "land_battle_cpt_grd"), 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    // The captain: one model and four copies, each in its own clothes.
    g_landUnitModels[LUT_Captain][0] =
        LoadCharacterModel(g_spActorRoot, "land_battle_pc.kfm", 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0, 0);
    g_landUnitModels[LUT_Captain][1] = g_landUnitModels[LUT_Captain][0]->Clone(0);
    g_landUnitModels[LUT_Captain][2] = g_landUnitModels[LUT_Captain][1]->Clone(0);
    g_landUnitModels[LUT_Captain][3] = g_landUnitModels[LUT_Captain][2]->Clone(0);
    g_landUnitModels[LUT_Captain][4] = g_landUnitModels[LUT_Captain][3]->Clone(0);
    ReplaceTexture(g_landUnitModels[LUT_Captain][1]->GetRoot(), 0, "player_character_low.dds",
                 "player_character_var01.dds");
    ReplaceTexture(g_landUnitModels[LUT_Captain][2]->GetRoot(), 0, "player_character_low.dds",
                 "player_character_var02.dds");
    ReplaceTexture(g_landUnitModels[LUT_Captain][3]->GetRoot(), 0, "player_character_low.dds",
                 "player_character_var03.dds");
    ReplaceTexture(g_landUnitModels[LUT_Captain][4]->GetRoot(), 0, "player_character_low.dds",
                 "player_character_var04.dds");
    for (int i = 0; i < LAND_UNITS_PER_SIDE; i++) {
        for (int f = 0; f < LAND_FIGURES_PER_UNIT; f++) {
            g_landFigureModels[0][i][f] = NULL;
            g_landFigureModels[1][i][f] = NULL;
        }
    }
    for (int v = 0; v < LAND_TREE_VARIANTS; v++) {
        char path[256];
        for (int i = 0; i < LAND_TREE_FADE_STEPS; i++) {
            sprintf(path, "lb_tree_%02d.nif", v + 1);
            if (i == 0) {
                g_landTreeModels[v][0] =
                    new SceneModel(path, 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
            } else {
                g_landTreeModels[v][i] = g_landTreeModels[v][0]->Clone(0);
            }
        }
        for (int i = 0; i < LAND_TREE_FADE_STEPS; i++) {
            g_landTreeModels[v][i]->SetOpacity(i * 4, 0);
        }
    }
    g_landRockModels[0] =
        new SceneModel("lb_blockingrock_01.nif", 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landRockModels[1] =
        new SceneModel("lb_blockingrock_02.nif", 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    if (!g_landNativeVillage) {
        switch (g_cityStats[city].nation) {
        case NAT_English:
            g_landTownModel =
                new SceneModel("landbat_town_en.nif", 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
            break;
        case NAT_French:
            g_landTownModel =
                new SceneModel("landbat_town_fr.nif", 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
            break;
        case NAT_Dutch:
            g_landTownModel =
                new SceneModel("landbat_town_du.nif", 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
            break;
        default:
            g_landTownModel =
                new SceneModel("landbat_town_sp.nif", 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
            break;
        }
    } else {
        g_landTownModel =
            new SceneModel("landbat_town_uv.nif", 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    }
    g_landPirateFlagModel =
        new SceneModel("landbattle_flag_pirate.nif", 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landSpanishFlagModel =
        new SceneModel("landbattle_flag_span.nif", 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landTownFlagModel = new SceneModel("townflag.nif", 0, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landTownFlagModel->m_flags |= SMF_COPY_GEOMETRY;
    // The ground textures are drawn over everything: no depth test or write.
    SceneModel* projected =
        new SceneModel("Projected.nif", 0, g_spCutsceneRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landProjectedModel = projected;
    if (projected->m_pLoading == NULL || GetCurrentThreadId() != g_mainThreadId) {
        NiZBufferProperty* zbuffer =
            static_cast<NiZBufferProperty*>(projected->m_pRoot->GetProperty(NiProperty::ZBUFFER));
        if (zbuffer == NULL) {
            zbuffer = new NiZBufferProperty;
            projected->m_pRoot->AttachProperty(zbuffer);
            projected->m_pRoot->UpdateProperties();
        }
        zbuffer->SetZBufferTest(false);
        zbuffer->SetZBufferWrite(false);
    }

    GenerateLandTerrain();
    CheckLandPathsToGate(true);
    memset(g_landSceneryX, 0, sizeof(g_landSceneryX));
    memset(g_landSceneryZ, 0, sizeof(g_landSceneryZ));
    // A tree on each forest cell and rocks on each blocked one, off the cell's middle by alternating corners.
    int count = 0;
    for (int x = 0; x < LAND_GRID_SIZE; x++) {
        for (int y = 0; y < LAND_GRID_SIZE; y++) {
            char cell = g_landTerrain[x][y];
            if (cell > LT_Open) {
                if (cell <= LT_Blocked) {
                    g_landSceneryX[count] =
                        (x + g_landGridOriginX - LAND_GRID_SIZE / 2) * LAND_CELL_SIZE + ((y & 1) ? 71 : -71);
                    g_landSceneryY[count] =
                        (y + g_landGridOriginY - LAND_GRID_SIZE / 2) * LAND_CELL_SIZE + ((x & 1) ? 71 : -71);
                    g_landSceneryKind[count] = cell;
                    g_landSceneryVariant[count] = rand() % LAND_TREE_VARIANTS;
                    g_pLandGround->SetCellOffset(g_landTerrain[x][y] != LT_Forest, x, y, (y & 1) ? 35 : -35,
                                                 (x & 1) ? 35 : -35);
                    int tileV = rand() % 2;
                    int tileU = rand() % 2;
                    g_pLandGround->SetCellTile(LGL_TreeShadows, x, y, tileU, tileV);
                    count++;
                } else if (cell == LT_BlockedBare) {
                    g_landTerrain[x][y] = LT_Blocked;
                }
            }
        }
    }
    for (int x = 0; x < LAND_GRID_SIZE; x++) {
        for (int y = 0; y < LAND_GRID_SIZE; y++) {
            g_landCellHeight[x][y] = (short)g_pLandscapeManager->GetGroundHeight(
                true, (float)((x + g_landGridOriginX) * LAND_CELL_SIZE - 8500),
                (float)((y + g_landGridOriginY) * LAND_CELL_SIZE - 8500), false);
        }
    }
    g_pLandGround->m_textureTiles[LGL_TreeShadows].u = 2;
    g_pLandGround->m_textureTiles[LGL_TreeShadows].v = 2;
    g_pLandGround->m_textureTiles[LGL_Rocks].u = 2;
    g_pLandGround->m_textureTiles[LGL_Rocks].v = 2;
    g_pLandGround->m_originX = (float)(g_landGridOriginX * LAND_CELL_SIZE - 8500);
    g_pLandGround->m_originY = (float)(g_landGridOriginY * LAND_CELL_SIZE - 8500);
    SetUpLandGround();

    memset(g_landUnits, 0, sizeof(g_landUnits));
    int menPerFigure = (g_player.crew + g_cityStats[city].garrisonLevel * s_landMenPerGarrisonLevel) / 80;
    if (menPerFigure < 3) {
        menPerFigure = 3;
    } else if (menPerFigure > 20) {
        menPerFigure = 20;
    }
    g_landMenPerFigure = menPerFigure;
    g_gameFlags &= ~GF_Paused;
    PlaceLandTroops(menPerFigure);

    // The defenders: the garrison, twenty men a level, in units of six to twelve figures from column 10 (or the
    // first one to the left that is not blocked), in rows alternately below and above a random one.
    int crew = g_player.crew;
    int baseY = rand() % 5 + 8;
    int defenders = g_cityStats[city].garrisonLevel * s_landMenPerGarrisonLevel;
    int placed = 0;
    int failures = 0;
    int extraFigures = crew / 50 + 2;
    do {
        int figures = rand1(extraFigures) + 4;
        if (figures < 6) {
            figures = 6;
        } else if (figures > LAND_FIGURES_PER_UNIT) {
            figures = LAND_FIGURES_PER_UNIT;
        }
        int x = 10;
        int n = placed + failures;
        int y = ((n + 1) / 2 / ((n & 1) ? -1 : 1) + baseY) % LAND_GRID_SIZE;
#ifdef PIRATES_BUGFIX
        // The original reads the cell before it checks the column, one column left of the grid.
        while (x >= 0 && g_landTerrain[x][y] == LT_Blocked && FindLandUnitAt(x, y, LAND_ANY_SIDE)) {
#else
        while (g_landTerrain[x][y] == LT_Blocked && FindLandUnitAt(x, y, LAND_ANY_SIDE) && x >= 0) {
#endif
            x--;
        }
        if (x > 8) {
            int type;
            if (!g_landNativeVillage) {
                type = placed >= 3 && rand() % 3 == 0 && g_difficulty != 0 ? LUT_Cavalry : LUT_Soldiers;
            } else {
                type = placed >= 3 && rand() % 2 == 0 ? LUT_NativeArchers : LUT_NativeScouts;
            }
            AddLandUnit(LAND_SIDE_DEFENDERS, type, figures, x, y, DIR_W);
            defenders -= figures * menPerFigure;
#ifdef PIRATES_BUGFIX
            // Past the sixteenth unit AddLandUnit adds nothing and the original reads past the side.
            if (!g_landNativeVillage && placed < LAND_UNITS_PER_SIDE && g_landUnits[1][placed].type == LUT_Soldiers
                && placed % (5 - g_difficulty) == 0) {
#else
            if (!g_landNativeVillage && g_landUnits[1][placed].type == LUT_Soldiers
                && placed % (5 - g_difficulty) == 0) {
#endif
                g_landUnits[1][placed].type = LUT_Officers;
            }
            placed++;
        } else {
            failures++;
        }
    } while (defenders / menPerFigure >= 5 && failures < s_landMaxPlacementFailures);
    if (g_difficulty != 0) {
        g_landUnits[1][0].type = g_landNativeVillage ? LUT_NativeScouts : LUT_Officers;
    }
    if (placed > 3) {
        if (rand() % 3 != 0) {
            g_landUnits[1][(placed - 1) % LAND_UNITS_PER_SIDE].type =
                rand() % 2 != 0 ? LUT_NativeScouts : LUT_NativeArchers;
        }
        if (rand() % 3 != 0) {
            g_landUnits[1][(placed - 2) % LAND_UNITS_PER_SIDE].type =
                rand() % 2 != 0 ? LUT_NativeScouts : LUT_NativeArchers;
        }
    }
#ifdef PIRATES_DC
    DcFinishLandArmies();
#endif
}

void EndLandBattle()
{
    if (!g_landWaterWasShown) {
        g_landWaterWasShown = false;
        g_pWater->Hide();
    }
    CloseLandBattleScene();
    g_gameFlags = g_landSavedGameFlags;
    g_spTimeOfDay = LoadNif("TimeOfDay.nif");
    SetTimeOfDay(g_timeOfDay);
    g_bUpdateEffects = 1;
    g_pLandscapeManager->UseNavTextures();
    LandscapeManager* landscape = g_pLandscapeManager;
    landscape->m_framesSinceStreaming = 10;
    landscape->m_bForceStreaming = true;
    if (g_gameFlags & GF_InLandingParty) {
        landscape->UseLPTextures();
    }
    g_pLandscapeManager->UpdateStreaming(g_landingParty.xPosHi[0], g_landingParty.yPosHi[0]);
    bool inLandingParty = (g_gameFlags & GF_InLandingParty) != 0;
    landscape = g_pLandscapeManager;
    for (int i = 0; i < landscape->m_terrainCount; i++) {
        landscape->m_terrains[i].SetCanopyHidden(inLandingParty);
    }
    g_framesToSkip = 10;
}
