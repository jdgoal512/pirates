#include "battle/BattleShipMotion.h"

#include <NiAVObject.h>
#include <NiPoint3.h>
#include <stdlib.h>
#include <string.h>

#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "core/Angles.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "game/GameGlobals.h"
#include "game/ShipSpawn.h"
#include "render/HudDraw.h"
#include "render/ModelParts.h"
#include "render/SceneModel.h"
#include "render/SceneModelSetup.h"
#include "render/Sky.h"
#include "render/Widescreen.h"
#include "sailing/SailingLoop.h"
#include "terrain/LandscapeConfig.h"
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif

// The battle keypad's keys lit: the selected shot (round shot on 3, chain on 7, grape on 1), and the sail setting
// (full sails on 8, battle sails on 2: the highlight bits of keys 1 and 7).
static const int s_keypadFullSailsBit = 17;
static const int s_keypadBattleSailsBit = 23;

static const int s_battleButtonRadius = 10;
// Frames the cursor rests on the buttons before the label shows.
static const int s_battleButtonLabelDelay = 15;
static const float s_battleButtonScale = 25.0f;
static const int s_compassTextSize = 50;
static const int s_buttonLabelTextSize = 67;

// The wake is drawn as quads between history samples s_wakeSegment apart, the last one ending at the oldest sample.
static const int s_wakeSegment = 15;
static const int s_wakeSegments = 7;
// The wake's opacity at the ship, and the foam's.
static const int s_wakeAlpha = 160;
static const int s_wakeFoamAlpha = 255;

// A crewman's scream is placed this much lower (in tenths of the height's hundreds).
static const int s_crewmanScreamDepth = 40;

#ifdef PIRATES_MODERN
BattleDebrisCarry g_debrisCarry[DEBRIS_COUNT];
#endif

static __forceinline unsigned int WakeColour(int age, int alpha)
{
    return (WAKE_LENGTH - age) * alpha / WAKE_LENGTH << 24 | 0xffffff;
}

bool IsLandAt(int x, int y)
{
    if ((int)g_pLandscapeManager->GetGroundHeight(true, (float)x, (float)y, true) != 0
        || g_pLandscapeManager->IsSurfaceTypeAt((float)x, (float)y, g_battleLandSurfaces, false)) {
        return true;
    }
    return false;
}

void DrawBattleButtons()
{
    unsigned int lit = 0;
    if (g_battleShips[0].selectedShotType == SHT_Round) {
        lit = KPH_Num3;
    } else if (g_battleShips[0].selectedShotType == SHT_Chain) {
        lit = KPH_Num7;
    } else if (g_battleShips[0].selectedShotType == SHT_Grape) {
        lit = KPH_Num1;
    }
    if (g_battleShips[0].sailChangeLeft == 0) {
        lit |= 1 << ((g_battleShips[0].flags & BSF_FullSails) ? s_keypadFullSailsBit : s_keypadBattleSailsBit);
    }
    DrawKeypad(lit, 0, KPM_ShipBattle);

    String label;
    g_hoveredBattleButton = -1;
    int hoverFramesBefore = g_battleButtonHoverFrames;
    g_strBuffer[0] = '\0';
    int labelX;
    int labelY;
    for (BattleButton* button = g_battleButtons; button->id != -1; button++) {
        int id = button->id;
        int x = button->x / 4 + g_hudWidth / 2;
        int y = button->y / 4 - g_hudHeight / 4 + g_hudHeight / 2;
        bool hovered = false;
        if (GetRoughDistanceFromComponents(g_cursorX - x + 1, g_cursorY - y + 1) <= s_battleButtonRadius) {
            g_battleButtonHoverFrames++;
            hovered = true;
            g_hoveredBattleButton = id;
            labelX = x;
            labelY = y;
        }
        int windSpeed = g_windSpeed;
        if (id == BB_Compass) {
#ifdef PIRATES_MODERN
            // HUD anchoring: the compass at the bottom left corner of the view; vanilla's is in the 640 x 480 layout.
            HudAnchorScope anchor(HUD_ANCHOR_LEFT | HUD_ANCHOR_BOTTOM);
#endif
            int left = g_hudWidth / 10 + 8;
            int top = g_hudHeight - g_hudHeight / 6;
            DrawSceneModelScaled(&g_battleCompassFrame, left - 79, top - 78, 62.5f);
            int windAngle;
            if (g_gameFlags & GF_CloseView) {
                DrawHudModel(&g_compassRose, left, top, 25.0f, HeadingToDegrees(-g_battleShips[0].heading));
                windAngle = g_windFromHeading - g_battleShips[0].heading - ANGLE_HALF_TURN;
            } else {
                DrawHudModel(&g_compassRose, left, top, 25.0f, HeadingToDegrees(1));
                windAngle = g_windFromHeading + ANGLE_HALF_TURN;
            }
            DrawHudModel(&g_windArrow, left, top, (float)(windSpeed / 2 + 10), HeadingToDegrees(windAngle));
            g_textFormatter.SetText("@NUM knots", windSpeed);
            g_hudTextSize = s_compassTextSize;
            DrawHudText(NULL, g_strBuffer, left, g_hudHeight / 20 + top, g_hudTextSize, -1,
                        HUD_ALIGN_CENTRED, -1, 0);
        } else if (id == BB_Sails) {
            DrawSceneModelScaled(&g_sailButtonModels[g_player.gameFlags & PGF_FullSails][!hovered], x, y,
                                 s_battleButtonScale);
            if (hovered) {
                g_textFormatter.SetText((g_player.gameFlags & PGF_FullSails) ? "Full Sails" : "Battle Sails");
                label = g_strBuffer;
            }
        } else if (id == BB_Status) {
            DrawSceneModelScaled(&g_systemButtonModels[hovered], x, y, s_battleButtonScale);
            if (hovered) {
                g_textFormatter.SetText("Status");
                label = g_strBuffer;
            }
        } else {
            DrawSceneModelScaled(&g_battleButtonModels[id], x, y, s_battleButtonScale);
        }
    }
    if (g_battleButtonHoverFrames > hoverFramesBefore) {
#ifdef PIRATES_MODERN
        // The delay in time, the original's frames of FRAME_MS, at any frame rate (and while paused).
        static double s_hoverStartMs;
        if (hoverFramesBefore == 0) {
            s_hoverStartMs = GetElapsedTimeMs();
        }
        if (GetElapsedTimeMs() - s_hoverStartMs > s_battleButtonLabelDelay * BATTLE_TICK_MS &&
            label.Length() != 0) {
#else
        if (g_battleButtonHoverFrames > s_battleButtonLabelDelay && label.Length() != 0) {
#endif
            g_hudTextSize = s_buttonLabelTextSize;
            DrawHudText(NULL, label.m_chars, labelX, labelY - 16, g_hudTextSize, -1, HUD_ALIGN_CENTRED, -1, 0);
        }
    } else {
        g_battleButtonHoverFrames = 0;
    }
}

bool DrawBowFroth(SceneModel* model, int side, int slot)
{
    NiPoint3 froth;
    froth = GetNodePosition(model, "Dummy_bowfroth");
    if (froth == NiPoint3::ZERO) {
        return false;
    }
    float scale = model->GetRoot()->GetScale();
    const BattleShip& ship = g_battleShips[side * BATTLE_SIDE_SLOTS + slot];
    int z = (int)froth.z;
    int y = (int)froth.y;
    int x = (int)froth.x;
#ifdef PIRATES_DC
    // Director's Cut: the Carrack has the treasure galleon's froth (2004: helpers C8); the Galleass the barque's,
    // her hull being the barque's (DcFrothShipKind).
    int kind = DcFrothShipKind(ship.type);
    DrawModelAt(&g_bowFrothModel, x, y, z, ship.heading - ANGLE_HALF_TURN, 0, 0, -1, g_currentScaledInputLogTimeMs,
                 (int)(scale * g_bowFrothScales[kind] * 100.0f));
    DrawModelAt(&g_sideFrothModels[kind], x, y, z, ship.heading - ANGLE_HALF_TURN, 0, 0, -1,
                 g_currentScaledInputLogTimeMs, (int)(scale * g_sideFrothScales[kind] * 100.0f));
#else
    DrawModelAt(&g_bowFrothModel, x, y, z, ship.heading - ANGLE_HALF_TURN, 0, 0, -1, g_currentScaledInputLogTimeMs,
                 (int)(scale * g_bowFrothScales[ship.type % SHIP_KINDS] * 100.0f));
    DrawModelAt(&g_sideFrothModels[ship.type % SHIP_KINDS], x, y, z, ship.heading - ANGLE_HALF_TURN, 0, 0, -1,
                 g_currentScaledInputLogTimeMs, (int)(scale * g_sideFrothScales[ship.type % SHIP_KINDS] * 100.0f));
#endif
    return true;
}

void DrawShipWake(SceneModel* model, int side, int slot, int frame)
{
    if (model != NULL) {
        DrawBowFroth(model, side, slot);
    }
#ifdef PIRATES_MODERN
    // The history keeps a sample each nominal tick, as the original's does each frame: the frame's whole ticks shift it
    // (the samples between the last and the ship's place filled in along the way), and the newest follows the ship.
    {
        BattleShip& ship = g_battleShips[side * BATTLE_SIDE_SLOTS + slot];
        int heading = ship.heading;
        int offset = g_shipTypes[ship.type].size * 1000 / 25 / 4;
        int x = ship.xPos / 100 / 4 + SafeGetAxisAlignedDistance(heading, offset) + g_battleOriginXPosMed;
        int y = ship.yPos / 100 / 4 + SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, offset) +
                g_battleOriginYPosMed;
        int shift = g_battleWholeTicks < WAKE_LENGTH - 1 ? g_battleWholeTicks : WAKE_LENGTH - 1;
        if (shift > 0) {
            int lastX = ship.wakeX[0];
            int lastY = ship.wakeY[0];
            int lastHeading = ship.wakeHeading[0];
            for (int i = WAKE_LENGTH - 1; i >= shift; i--) {
                ship.wakeX[i] = ship.wakeX[i - shift];
                ship.wakeY[i] = ship.wakeY[i - shift];
                ship.wakeHeading[i] = ship.wakeHeading[i - shift];
            }
            for (int i = 1; i < shift; i++) {
                double along = (double)(shift - i) / shift;
                ship.wakeX[i] = lastX + (int)((x - lastX) * along);
                ship.wakeY[i] = lastY + (int)((y - lastY) * along);
                ship.wakeHeading[i] = lastHeading + (int)((heading - lastHeading) * along);
            }
        }
        ship.wakeX[0] = x;
        ship.wakeY[0] = y;
        ship.wakeHeading[0] = heading;
    }
#else
    if (!(g_gameFlags & GF_Paused)) {
        BattleShip& ship = g_battleShips[side * BATTLE_SIDE_SLOTS + slot];
        for (int i = WAKE_LENGTH - 1; i > 0; i--) {
            ship.wakeX[i] = ship.wakeX[i - 1];
            ship.wakeY[i] = ship.wakeY[i - 1];
            ship.wakeHeading[i] = ship.wakeHeading[i - 1];
        }
        int heading = ship.heading;
        int offset = g_shipTypes[ship.type].size * 1000 / 25 / 4;
        ship.wakeX[0] = ship.xPos / 100 / 4 + SafeGetAxisAlignedDistance(heading, offset) + g_battleOriginXPosMed;
        ship.wakeY[0] =
            ship.yPos / 100 / 4 + SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, offset) + g_battleOriginYPosMed;
        ship.wakeHeading[0] = heading;
    }
#endif

    int phase = frame % s_wakeSegment;
    int shipIndex = side * BATTLE_SIDE_SLOTS + slot;
    int prevX = g_battleShips[shipIndex].wakeX[0];
    int prevY = g_battleShips[shipIndex].wakeY[0];
    int prevHeading = g_battleShips[shipIndex].wakeHeading[0];
    int texV = 0;
    for (int segment = 0; segment < s_wakeSegments; segment++) {
        int age = segment * s_wakeSegment + phase;
        int prevAge = age - s_wakeSegment;
        int z = segment + 2;
        if (segment == s_wakeSegments - 1) {
            texV = phase * 1000 / s_wakeSegment;
            age = WAKE_LENGTH - 1;
        }
        int heading = g_battleShips[shipIndex].wakeHeading[age];
        int x = g_battleShips[shipIndex].wakeX[age];
        int y = g_battleShips[shipIndex].wakeY[age];

        int prevHalfWidth = (g_shipTypes[g_battleShips[shipIndex].type].size + prevAge) * 1000 / 12 / 15 / 4;
        int halfWidth = (g_shipTypes[g_battleShips[shipIndex].type].size + age) * 1000 / 12 / 15 / 4;
        if (segment == 0) {
            prevHalfWidth = halfWidth / 2;
            prevAge = 0;
        }
        int prevLeft = prevHeading - ANGLE_QUARTER_TURN;
        int x0 = SafeGetAxisAlignedDistance(prevLeft, prevHalfWidth) + prevX;
        int y0 = SafeGetAxisAlignedDistance(prevLeft + ANGLE_QUARTER_TURN, prevHalfWidth) + prevY;
        int prevRight = prevHeading + ANGLE_QUARTER_TURN;
        int x1 = SafeGetAxisAlignedDistance(prevRight, prevHalfWidth) + prevX;
        int y1 = SafeGetAxisAlignedDistance(prevRight + ANGLE_QUARTER_TURN, prevHalfWidth) + prevY;
        int right = heading + ANGLE_QUARTER_TURN;
        int x2 = SafeGetAxisAlignedDistance(right, halfWidth) + x;
        int y2 = SafeGetAxisAlignedDistance(right + ANGLE_QUARTER_TURN, halfWidth) + y;
        int left = heading - ANGLE_QUARTER_TURN;
        int x3 = SafeGetAxisAlignedDistance(left, halfWidth) + x;
        int y3 = SafeGetAxisAlignedDistance(left + ANGLE_QUARTER_TURN, halfWidth) + y;
        unsigned int colour = WakeColour(age, s_wakeAlpha);
        unsigned int prevColour = WakeColour(prevAge, s_wakeAlpha);
        g_wakeMaterial->DrawQuad(x3, y3, z, x0, y0, z, x1, y1, z, x2, y2, z, 0, texV, 0, 1000, 1000, 1000, 1000, texV,
                     colour, prevColour, prevColour, colour);
        colour = WakeColour(age, s_wakeFoamAlpha);
        prevColour = WakeColour(prevAge, s_wakeFoamAlpha);
        g_wakeFoamMaterial->DrawQuad(x3, y3, z, x0, y0, z, x1, y1, z, x2, y2, z, 0, texV, 0, 1000, 1000, 1000, 1000,
                     texV, colour, prevColour, prevColour, colour);

        int prevFoamWidth = (prevAge / 2 + g_shipTypes[g_battleShips[shipIndex].type].size + 8) * 1000 / 20 / 15 / 4;
        int foamWidth = (age / 2 + g_shipTypes[g_battleShips[shipIndex].type].size + 8) * 1000 / 20 / 15 / 4;
        if (segment == 0) {
            prevFoamWidth = foamWidth;
            prevAge = 0;
        }
        x0 = SafeGetAxisAlignedDistance(prevLeft, prevFoamWidth) + prevX;
        y0 = SafeGetAxisAlignedDistance(prevLeft + ANGLE_QUARTER_TURN, prevFoamWidth) + prevY;
        x1 = SafeGetAxisAlignedDistance(prevRight, prevFoamWidth) + prevX;
        y1 = SafeGetAxisAlignedDistance(prevRight + ANGLE_QUARTER_TURN, prevFoamWidth) + prevY;
        x2 = SafeGetAxisAlignedDistance(right, foamWidth) + x;
        y2 = SafeGetAxisAlignedDistance(right + ANGLE_QUARTER_TURN, foamWidth) + y;
        x3 = SafeGetAxisAlignedDistance(left, foamWidth) + x;
        y3 = SafeGetAxisAlignedDistance(left + ANGLE_QUARTER_TURN, foamWidth) + y;
        prevColour = WakeColour(prevAge, s_wakeFoamAlpha);
        g_wakeFoamMaterial->DrawQuad(x3, y3, z, x0, y0, z, x1, y1, z, x2, y2, z, 0, texV, 0, 1000, 1000, 1000, 1000,
                     texV, colour, prevColour, prevColour, colour);

        prevX = x;
        prevY = y;
        prevHeading = heading;
    }
}

void SpawnBattleEffect(int x, int y, int z, int angleX, int angleY, int angleZ, int kind)
{
    for (int i = 0; i < BATTLE_EFFECT_COUNT; i++) {
        BattleEffect& effect = g_battleEffects[i];
        if (effect.x == 0) {
            effect.x = x;
            effect.y = y;
            effect.z = z;
            effect.angleX = angleX;
            effect.angleY = angleY;
            effect.angleZ = angleZ;
            effect.age = 1;
            effect.kind = kind;
            return;
        }
    }
}

void BlastOverboard(int type, int x, int y, int height, int slow, int screamSometimes)
{
    int i = rand() % DEBRIS_COUNT;
    BattleDebris& debris = g_debris[i];
    if (debris.x != 0) {
        return;
    }
    if (g_debrisModels[i] != NULL) {
        delete g_debrisModels[i];
        g_debrisModels[i] = NULL;
    }
    switch (type) {
        case DBT_PlayerCrewman:
            g_debrisModels[i] =
                new SceneModel(g_spBattleModelParent, "crewman_in_water_a.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            g_debrisModels[i]->SetHullNation(g_nationCodes[NAT_Pirate]);
            break;
        case DBT_EnemyCrewman:
            g_debrisModels[i] =
                new SceneModel(g_spBattleModelParent, "crewman_in_water_a.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            g_debrisModels[i]->SetHullNation(g_nationCodes[g_battleShips[BATTLE_SIDE_SLOTS].nation]);
            break;
        case DBT_CannonBarrel:
            g_debrisModels[i] =
                new SceneModel(g_spBattleModelParent, "cannon_barrel.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            break;
        case DBT_CannonTruck:
            g_debrisModels[i] =
                new SceneModel(g_spBattleModelParent, "cannon_truck.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            break;
        case DBT_Barrel:
            g_debrisModels[i] = new SceneModel(g_spBattleModelParent, "barrel_01.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            break;
    }
    debris.type = type;
    g_debrisThrownCount++;
    debris.x = x;
    debris.y = y;
    debris.height = height;
    debris.velocity[0] = rand() % 300 - 150;
    debris.velocity[1] = -50 - rand() % 100;
    debris.velocity[2] = rand() % 100 + 250;
    debris.rotation[0] = 0;
    debris.rotation[1] = 0;
    debris.rotation[2] = 0;
    debris.rotation[2] = rand() % 72 * ANGLE_DEGREES(5);
    debris.spin[1] = rand() % 10 * ANGLE_DEGREES(5) / 2;
    debris.spin[0] = rand() % 10 * ANGLE_DEGREES(5) / 2;
    debris.spin[2] = rand() % 10 * ANGLE_DEGREES(5) / 3;
    debris.ticksInWater = 0;
#ifdef PIRATES_MODERN
    memset(&g_debrisCarry[i], 0, sizeof(g_debrisCarry[i]));
#endif
    if (debris.type == DBT_CannonBarrel) {
        debris.velocity[2] /= 2;
        debris.velocity[0] /= 2;
        debris.velocity[1] /= 2;
    }
    if (slow) {
        debris.spin[2] = 0;
        debris.velocity[2] /= 2;
    }
    int screamDepth = 0;
    if (debris.type == DBT_PlayerCrewman || debris.type == DBT_EnemyCrewman) {
        screamDepth = s_crewmanScreamDepth;
    }
    if (type == DBT_PlayerCrewman || debris.type == DBT_EnemyCrewman) {
        if (!screamSometimes || rand() % 2 != 0) {
            NiPoint3 at((float)(debris.x / 100 / 4 + g_battleOriginXPosMed),
                        (float)(debris.y / 100 / 4 + g_battleOriginYPosMed),
                        ((debris.height / 100 + 1) * 10 - screamDepth) * 0.25f);
            QueuePlayOrResume3D(&debris.screamSound, S3D_ShipBattle_Scream, at, -1, -1, -1, -1, -1.0f, -1);
        }
    }
}

int GetPointOfSailSpeed(int shipHeading, int windFromHeading, eShipType shipType)
{
    int angle = shipHeading - windFromHeading;
    if (angle < 0) {
        angle = -angle;
    }
    angle = (angle >> 20) + 128;
    if (angle < 0) {
        angle = 0;
    }
    int fraction = angle & 0xff;
#ifdef PIRATES_DC
    const signed char* speeds = &g_pointsOfSail[DcShipKind(shipType)][angle >> 8];  // Carrack: row 9 (2004: C9)
#else
    const signed char* speeds = &g_pointsOfSail[shipType % SHIP_KINDS][angle >> 8];
#endif
    int speed0 = speeds[0];
    int speed1 = speeds[1];
    if (Sign(speed0) != Sign(speed1)) {
        if (fraction >= 128) {
            return speed1 * 100;
        }
        return speed0 * 100;
    }
    return ((256 - fraction) * speed0 + speed1 * fraction) * 100 / 256;
}
