#include "battle/BattleSetup.h"
#include "dc/DcVillains.h"

#include <NiD3DShaderFactory.h>
#include <NiNode.h>
#include <stdlib.h>
#include <string.h>

#include "audio/SceneSounds.h"
#include "battle/BattleShipMotion.h"
#include "battle/ShipBattleCore.h"
#include "core/Angles.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/SceneModel.h"
#include "render/Sky.h"
#include "render/TimedEffects.h"
#include "render/Water.h"

// The battle's sea texture scale, and the normal one.
static const float s_battleWaterTexScale = 2.5f;
static const float s_seaWaterTexScale = 1.0f;
// The screen id the battle's scene pushes.
static const int s_battleScreenId = SCREEN_DRAW_ALL & ~SCREEN_DRAW_SHADOWS;
// The enemy flagship is placed in the direction it was met, at a range (hundreds of battle units) from the distance
// on the map within these, moved in by s_placementStep until it and the water s_landClearance beyond are clear.
static const int s_meetRangeMin = 4000;
static const int s_meetRangeMax = 5500;
static const int s_landClearance = 2000;
static const int s_placementStep = 100;
// An escort met with its flagship is placed this far astern of it (battle units).
static const int s_escortAstern = 200000;
// A ship of the area joins as an escort from within this distance (hi units), and with no more damage than this.
static const int s_joinDistance = 3000000;
static const int s_joinDamageLimit = 50;
// It is placed in its direction within these ranges, moved in by s_joinPlacementStep until clear of land.
static const int s_joinRangeMax = 10000;
static const int s_joinPlacementStep = 500;

int CreateBattleShipsAndDoBattle(int shipIndex)
{
    WaitCursor wait;
    if (g_gameFlags & GF_CloseView) {
        SetCameraNearFar(g_spCamera, 250.0f, 25000.0f);
    } else {
        SetCameraNearFar(g_spCamera, 1000.0f, 100000.0f);
    }

    // The battle is fought in the player's frame: the player at the origin heading as at sea, the world's map
    // position as the scene's offset.
    int playerHeading = g_ships[0].heading;
    int metShip = shipIndex;
#ifdef PIRATES_DC
    DcFocusVillainShip(shipIndex);  // the evil foreigner fought: crew label, duel
#endif
    g_battleOriginXPosMed = g_ships[0].xPosHi / 1000;
    g_battleEnemyShip = shipIndex;
    g_battleOriginYPosMed = g_ships[0].yPosHi / 1000;
    g_ships[0].heading = 0;
    int dx = g_ships[shipIndex].xPosHi - g_ships[0].xPosHi;
    int dy = g_ships[shipIndex].yPosHi - g_ships[0].yPosHi;
    g_unusedBattleCamera = 50;
    int bearing = GetHeadingFromVector(dx, dy);
    int distance = GetRoughDistanceFromComponents(dx, dy);
    memset(g_battleShips, 0, sizeof(g_battleShips));
    memset(g_cannonBalls, 0, sizeof(g_cannonBalls));

    BattleShip& player = g_battleShips[0];
    player.type = g_ships[0].type;
    player.flags = player.flags | BSF_InBattle;
    player.heading = playerHeading;
    g_battleWindFromHeading = ANGLE_QUARTER_TURN;
    player.speed = 300;
    player.turnRate = 0;
    int cannons = g_player.stock[GT_Cannons];
    if (cannons < 0) {
        cannons = 0;
    }
    if (cannons > g_shipTypes[player.type].maxCannons) {
        cannons = g_shipTypes[player.type].maxCannons;
    }
    player.cannonsLoaded = cannons;
    player.cannons = cannons;
    int maxCrew = g_shipTypes[player.type].maxCrew;
    if (g_ships[0].upgrades & SU_TripleHammocks) {
        maxCrew = maxCrew * 3 / 2;
    }
    int crew = g_ships[0].crewCount;
    if (crew < 0) {
        crew = 0;
    }
    if (crew > maxCrew) {
        crew = maxCrew;
    }
    player.hullDamage = g_ships[0].hullDamage;
    g_ships[0].crewCount = (short)crew;
    player.crewCount = g_ships[0].crewCount;
    player.maneuverability = g_ships[0].maneuverability;
    player.sailDamage = g_ships[0].sailDamage;
    player.upgrades = (eShipUpgrades)g_ships[0].upgrades;
    if (g_player.gameFlags & PGF_FullSails) {
        player.flags = player.flags | BSF_FullSails;
    }
    player.xPos = 0;
    player.yPos = 0;
    g_cameraAimX = 0;
    g_cameraTargetX = 0;
    g_cameraAimY = 0;
    g_cameraTargetY = 0;

    // The enemy flagship: the ship met, or the ship it escorts.
    int escorting = g_ships[shipIndex].escortEscorting;
    if (escorting < 0 && g_ships[-escorting].type != ST_None && g_ships[-escorting].hullDamage < WRECK_DAMAGE) {
        shipIndex = -escorting;
    }
    int flagshipIndex = shipIndex;
    BattleShip& enemy = g_battleShips[BATTLE_SIDE_SLOTS];
    enemy.maneuverability = g_ships[flagshipIndex].maneuverability;
    enemy.type = g_ships[flagshipIndex].type;
    enemy.crewCount = g_ships[flagshipIndex].crewCount;
    enemy.cannons = g_ships[flagshipIndex].cannon;

    // It starts in the direction it was met, at a range from the distance on the map, moved in until neither its
    // place nor the water 2000 beyond is land (and not within 2000; past the player, the first clear range found).
    int range = distance / 20;
    if (range < s_meetRangeMin) {
        range = s_meetRangeMin;
    } else if (range > s_meetRangeMax) {
        range = s_meetRangeMax;
    }
    int across = bearing + ANGLE_QUARTER_TURN;
    int firstClear = -1;
    for (;;) {
        enemy.xPos = SafeGetAxisAlignedDistance(bearing, range);
        enemy.yPos = SafeGetAxisAlignedDistance(across, range);
        int beyondY = SafeGetAxisAlignedDistance(across, range + s_landClearance) / 4 + g_battleOriginYPosMed;
        int beyondX = SafeGetAxisAlignedDistance(bearing, range + s_landClearance) / 4 + g_battleOriginXPosMed;
        bool landBeyond = IsLandAt(beyondX, beyondY);
        bool landAt = IsLandAt(enemy.xPos / 4 + g_battleOriginXPosMed, enemy.yPos / 4 + g_battleOriginYPosMed);
        if (landAt + landBeyond == 0 && firstClear == -1) {
            firstClear = range;
        }
        range -= s_placementStep;
        if (landAt + landBeyond == 0 && abs(range) >= s_landClearance) {
            break;
        }
    }
    int enemyX;
    int enemyY;
    if (range < -s_meetRangeMax) {
        enemyX = SafeGetAxisAlignedDistance(bearing, firstClear);
        enemyY = SafeGetAxisAlignedDistance(across, firstClear);
    } else {
        enemyY = enemy.yPos;
        enemyX = enemy.xPos;
    }
    enemy.yPos = enemyY * 100;
    enemy.heading = g_ships[flagshipIndex].heading - g_ships[0].heading;
    enemy.hullDamage = g_ships[flagshipIndex].hullDamage;
    enemy.flags = enemy.flags | BSF_InBattle;
    enemy.sailDamage = g_ships[flagshipIndex].sailDamage;
    enemy.nation = (eNation)g_ships[flagshipIndex].nation;
    enemy.upgrades = (eShipUpgrades)g_ships[flagshipIndex].upgrades;
    enemy.speed = 200;
    enemy.turnRate = 0;
    enemy.shipIndex = flagshipIndex;
    g_ships[flagshipIndex].crewCount = (short)enemy.crewCount;
    enemy.xPos = enemyX * 100;
    g_bPersistentFoe = 0;
    if (g_ships[flagshipIndex].flags & SF_Persistent) {
        g_bPersistentFoe = 1;
    }

    // The escort: the flagship's own, placed astern of it (or nearer the player if that is land); else the nearest
    // healthy, handy ship of the area that would take the flagship's side, placed where it is.
    int escortIndex = -1;
    escorting = g_ships[flagshipIndex].escortEscorting;
    BattleShip& escort = g_battleShips[BATTLE_SIDE_SLOTS + 1];
    if (escorting != 0 && g_ships[abs(escorting)].type != ST_None &&
        g_ships[abs(escorting)].hullDamage < WRECK_DAMAGE) {
        int own = abs(escorting);
        escort = enemy;
        escort.cannons = g_ships[own].cannon;
        escort.type = g_ships[own].type;
        int heading = g_ships[own].heading - g_ships[0].heading;
        escort.maneuverability = g_ships[own].maneuverability;
        escortIndex = own;
        escort.shipIndex = own;
        escort.heading = heading;
        escort.crewCount = g_ships[own].crewCount;
        escort.upgrades = (eShipUpgrades)g_ships[own].upgrades;
        g_ships[own].crewCount = (short)escort.crewCount;
        g_ships[own].upgrades = (short)escort.upgrades;
        int asternX = escort.xPos - SafeGetAxisAlignedDistance(heading, s_escortAstern);
        int asternY = escort.yPos - SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, s_escortAstern);
        if (IsLandAt(SceneX(asternX), SceneY(asternY))) {
            escort.xPos = (player.xPos + escort.xPos * 2) / 3;
            escort.yPos = (player.yPos + escort.yPos * 2) / 3;
        } else {
            int flagshipHeading = enemy.heading;
            enemy.xPos -= SafeGetAxisAlignedDistance(flagshipHeading, s_escortAstern);
            enemy.yPos -= SafeGetAxisAlignedDistance(flagshipHeading + ANGLE_QUARTER_TURN, s_escortAstern);
        }
    } else {
        int found = -1;
        int nearest = s_joinDistance;
        for (int i = FLEET_SIZE; i < SHIP_COUNT; i++) {
            const Ship& s = g_ships[i];
            if (i == flagshipIndex || s.type == ST_None || (s.flags & SF_HasTopPirate)) {
                continue;
            }
            if (s.maneuverability < (s.nation < NAT_Pirate ? 3 : 1) ||
                s.maneuverability < g_ships[flagshipIndex].maneuverability || s.hullDamage > s_joinDamageLimit ||
                s.sailDamage > s_joinDamageLimit) {
                continue;
            }
            if (s.nation != g_ships[metShip].nation && g_player.favorWithNations[s.nation] > g_difficulty - 5 &&
                (s.opponent != metShip || s.nation != NAT_Pirate)) {
                continue;
            }
            if ((s.flags & SF_FollowingPlayer) || s.missionIndex > 0) {
                continue;
            }
            int away = GetRoughDistanceFromComponents(s.xPosHi - g_ships[metShip].xPosHi,
                                                      s.yPosHi - g_ships[metShip].yPosHi);
            if (away < nearest) {
                found = i;
                nearest = away;
            }
        }
        if (found != -1 && g_difficulty != DIF_Apprentice) {
            escortIndex = found;
            int seaHeading = g_ships[0].heading;
            escort = enemy;
            escort.type = g_ships[found].type;
            escort.nation = (eNation)g_ships[found].nation;
            escort.heading = g_ships[found].heading - seaHeading;
            escort.cannons = g_ships[found].cannon;
            escort.crewCount = g_ships[found].crewCount;
            escort.upgrades = (eShipUpgrades)g_ships[found].upgrades;
            escort.maneuverability = g_ships[found].maneuverability;
            escort.shipIndex = found;
            int ex = g_ships[found].xPosHi - g_ships[0].xPosHi;
            int ey = g_ships[found].yPosHi - g_ships[0].yPosHi;
            int escortBearing = GetHeadingFromVector(ex, ey) - seaHeading;
            int escortRange = GetRoughDistanceFromComponents(ex, ey) / 20;
            if (escortRange < s_meetRangeMin) {
                escortRange = s_meetRangeMin;
            } else if (escortRange > s_joinRangeMax) {
                escortRange = s_joinRangeMax;
            }
            do {
                escort.xPos = SafeGetAxisAlignedDistance(escortBearing, escortRange);
                escort.yPos = SafeGetAxisAlignedDistance(escortBearing + ANGLE_QUARTER_TURN, escortRange);
                escortRange -= s_joinPlacementStep;
            } while (IsLandAt(escort.xPos / 4 + g_battleOriginXPosMed, escort.yPos / 4 + g_battleOriginYPosMed));
            escort.xPos *= 100;
            escort.yPos *= 100;
        }
    }

    g_ships[0].heading = playerHeading;
    g_shipBattleOutcome = SBO_Undecided;
    wait.Restore();
    DoShipBattleCore(1);
    if (g_bQuitting) {
        return -1;
    }

    // What the battle did to the ships.
    g_ships[0].hullDamage = (short)player.hullDamage;
    int crewLost = g_ships[0].crewCount - player.crewCount;
    g_ships[0].sailDamage = (short)player.sailDamage;
    g_ships[0].crewCount = (short)player.crewCount;
    g_player.crew -= crewLost / (((g_player.specialists & SP_Surgeon) != 0) + 1);
    int cannonsBefore = g_ships[0].cannon;
    g_ships[0].cannon = (short)player.cannons;
    g_player.stock[GT_Cannons] += player.cannons - cannonsBefore;
    g_ships[flagshipIndex].hullDamage = (short)enemy.hullDamage;
    g_ships[flagshipIndex].crewCount = (short)enemy.crewCount;
    g_ships[flagshipIndex].cannon = (short)enemy.cannons;
    g_ships[flagshipIndex].sailDamage = (short)enemy.sailDamage;
    int last = flagshipIndex;
    if (escortIndex != -1) {
        g_ships[escortIndex].cannon = (short)escort.cannons;
        g_ships[escortIndex].hullDamage = (short)escort.hullDamage;
        g_ships[escortIndex].sailDamage = (short)escort.sailDamage;
        g_ships[escortIndex].crewCount = (short)escort.crewCount;
        last = escortIndex;
    }
    if ((g_shipBattleOutcome == SBO_PlayerShipSunk || g_shipBattleOutcome == SBO_PlayerWentAshore) &&
        g_ships[last].career == CAR_PirateHunter) {
        // A pirate hunter that has sunk the player stops hunting.
        g_ships[last].career = CAR_NothingSpecial;
    }
    ClearTimedEffects(&g_timedEffects);
    int outcome = g_shipBattleOutcome;
    g_bUpdateEffects = 1;
    return outcome;
}

void BeginBattleScene()
{
    SetWaterTexScale(s_battleWaterTexScale);
    g_pWater->SetShipBattle(true);
    StartShipBattleSounds();
    g_blowoutModels[0] = new SceneModel("fx_cannon_hit_blowout01.nif", 1, g_spActorRoot, 0, 0, 0, 0, 0xffffffff, 0, 0,
                                        0, 0);
    g_blowoutModels[1] = new SceneModel("fx_cannon_hit_blowout02.nif", 1, g_spActorRoot, 0, 0, 0, 0, 0xffffffff, 0, 0,
                                        0, 0);
    g_blowoutModels[2] = new SceneModel("fx_cannon_hit_blowout03.nif", 1, g_spActorRoot, 0, 0, 0, 0, 0xffffffff, 0, 0,
                                        0, 0);
    LoadKeypadModels(KPL_ShipBattle);
    PushScreenState(s_battleScreenId);
    NiD3DShaderFactory::UpdateGlobalShaderConstant("f4Depths", sizeof(g_f4DepthsBattle), g_f4DepthsBattle);
}

void EndBattleScene()
{
    SetWaterTexScale(s_seaWaterTexScale);
    g_pWater->SetShipBattle(false);
    StopShipBattleSounds();
    g_blowoutModels[0] = NULL;
    g_blowoutModels[1] = NULL;
    g_blowoutModels[2] = NULL;
    NiD3DShaderFactory::UpdateGlobalShaderConstant("f4Depths", sizeof(g_f4DepthsSea), g_f4DepthsSea);
    if (g_bKeepBattleModels) {
        return;
    }
    for (int i = 0; i < DEBRIS_COUNT; i++) {
        if (g_debrisModels[i] != NULL) {
            delete g_debrisModels[i];
            g_debrisModels[i] = NULL;
        }
        g_debris[i].x = 0;
    }
    for (int side = 0; side < BATTLE_SIDES; side++) {
        for (int slot = 0; slot < BATTLE_MODEL_SLOTS; slot++) {
            // The sinking froth plays at a node of the hull: its effects go with it.
            if (g_battleHullModels[side][slot] != NULL) {
                NiAVObject* froth = g_battleHullModels[side][slot]->GetRoot()->GetObjectByName(
                    "dummy_fx_ship_sinking_froth");
                if (froth != NULL && !g_timedEffects.effects.IsEmpty()) {
                    NiTListIterator pos = g_timedEffects.effects.GetHeadPos();
                    while (pos != NULL) {
                        TimedEffect* effect = g_timedEffects.effects.GetNext(pos);
                        if (effect->attachedTo == froth) {
                            RemoveTimedEffect(&g_timedEffects, effect);
                            g_bUpdateEffects = 1;
                        }
                    }
                }
            }
            g_battleHullModels[side][slot] = NULL;
            g_battleDeckModels[side][slot] = NULL;
        }
    }
    g_gameFlags &= ~(GF_CloseView | GF_CloseUpCamera);
    g_bKeepBattleModels = 1;
    for (int side = 0; side < BATTLE_SIDES; side++) {
        for (int slot = 0; slot < BATTLE_MODEL_SLOTS; slot++) {
            g_battleSmokeModels[side][slot][0] = NULL;
            g_battleSmokeModels[side][slot][1] = NULL;
            g_battleSmokeModels[side][slot][2] = NULL;
            for (int ball = 0; ball < CANNONBALLS_PER_SHIP; ball++) {
                g_cannonBallModels[side][slot][ball] = NULL;
            }
        }
    }
    g_sinkingSmokeModel = NULL;
    PopScreenState();
}

int GetSinkingShipOpacity(int shipType, int sinkTimeMs)
{
    int fade;
    switch (shipType) {
        case ST_WarCanoe:
        case ST_Merchantman:
            fade = (int)(sinkTimeMs / 40 * 1.5f);
            break;
        case ST_Sloop:
        case ST_Fluyt:
            fade = (int)(sinkTimeMs / 40 * 1.4f);
            break;
        case ST_CoastalBarque:
            fade = (int)(sinkTimeMs / 40 * 1.1f);
            break;
        case ST_FastGalleon:
        case ST_TradeGalleon:
            fade = (int)(sinkTimeMs / 40 * 1.3f);
            break;
        default:
            fade = sinkTimeMs / 40;
            break;
    }
    int opacity = 100 - fade;
    return opacity < 0 ? 0 : opacity;
}

void TurnOffWorldLights()
{
    g_pSceneLight->SetSwitch(false);
    g_pAmbientLight->SetSwitch(false);
    g_pSceneLight->DetachAffectedNode(g_spSceneRoot);
    g_pAmbientLight->DetachAffectedNode(g_spSceneRoot);
}

void TurnOnWorldLights()
{
    g_pSceneLight->SetSwitch(true);
    g_pAmbientLight->SetSwitch(true);
    g_pSceneLight->AttachAffectedNode(g_spSceneRoot);
    g_pAmbientLight->AttachAffectedNode(g_spSceneRoot);
}

void RestoreWorldLights()
{
    PopWorldLights();
    g_bUpdateEffects = 1;
}
