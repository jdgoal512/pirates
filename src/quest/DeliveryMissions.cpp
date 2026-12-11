#include "quest/DeliveryMissions.h"
#include "dc/DcVenice.h"

#include <stdlib.h>

#include "core/Angles.h"
#include "game/CityQueries.h"
#include "game/CrewAllocation.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "quest/Missions.h"
#include "render/Sky.h"
#include "sailing/ShipNavigation.h"
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif

// The colonial nations are the first four; the pirates come after them.
static const int s_deliveryColonialNations = NAT_Pirate;
static const int s_deliveryPirateDraws = 10;
// A map cell counting this much land or more is no place for a ship.
static const int s_deliveryLandCount = 5;
static const int s_deliveryThinkDelayRange = 50;
static const int s_deliveryPirateGoldRange = 1000;
static const int s_deliveryCanoeDelay = 60;
static const int s_deliveryCanoeSpacing = 30;
static const int s_deliveryCanoeCannon = 4;
// An Indian raid is three canoes: the mission's and two more.
static const int s_deliveryExtraCanoes = 2;
static const int s_deliveryRaiderManeuverability = 3;
static const int s_deliveryHunterManeuverability = 3;
static const int s_deliveryHunterGold = 100;
static const int s_deliveryUpgradeKinds = 8;
static const int s_deliveryShipTiers = 9;
// War canoes carry none of the shot, powder or cannon upgrades.
static const int s_deliveryCanoeUpgrades = ~(int)SU_GunUpgrades;

eNation PickNationAtWarWith(int nation)
{
#ifdef PIRATES_DC
    // Director's Cut: bounded (a nation with no war spun forever), the Indians, Jesuits and Venice included.
    if (DcAllNations()) {
        return (eNation)DcPickEnemy(nation, 0);
    }
#endif
#ifdef PIRATES_BUGFIX
    // An owner at war with none of the nations drawn (a mod's, or an edited save's) drew for ever. Checked before
    // drawing, so the draws are the original's whenever there is an enemy.
    bool anyEnemy = false;
    for (int candidate = 0; candidate <= s_deliveryColonialNations; ++candidate) {
        anyEnemy |= g_warPeace[nation * 8 + candidate] == WP_War;
    }
    if (!anyEnemy) {
        return NAT_Pirate;
    }
#endif
    int draws = 0;
    int enemy;
    do {
        ++draws;
        enemy = rand1(draws >= s_deliveryPirateDraws ? s_deliveryColonialNations + 1 : s_deliveryColonialNations);
    } while (g_warPeace[nation * 8 + enemy] != WP_War);
    return (eNation)enemy;
}

void PlaceShipAtSea(int shipIndex, int xPosLo, int yPosLo)
{
    while (g_landCountMap[xPosLo * MAP_HEIGHT + yPosLo] >= s_deliveryLandCount) {
        xPosLo += rand() % 3 - 1;
        yPosLo += rand() % 3 - 1;
    }
    g_ships[shipIndex].yPosHi = yPosLo * HI_PER_LO;
    g_ships[shipIndex].xPosHi = xPosLo * HI_PER_LO;
}

int SpawnDeliveryMission(int startTown, int targetTown, eShipType shipType, eNation hunterNation,
                         eMissionType missionType)
{
    int shipIndex = CreateEmptyShip(startTown);
    if (shipIndex == -1) {
        return -1;
    }
    short missionIndex = (short)AddMission(shipIndex, BMT_Delivery, startTown, missionType);
    Ship& carrier = g_ships[shipIndex];
    carrier.missionIndex = missionIndex;
    carrier.destinationCity = (short)targetTown;
    carrier.nation = g_cityStats[startTown].nation;
    carrier.type = (short)shipType;
    carrier.waitTicks = (short)(rand() % s_deliveryThinkDelayRange + 1);
    carrier.maneuverability = g_shipTypes[carrier.type].type != SR_Merchant ? 3 : 2;
    carrier.crewCount =
        (short)(g_shipTypes[carrier.type].maxCrew / 3 + rand1(g_shipTypes[carrier.type].maxCrew / 2));
    int moreCannon = rand1(g_shipTypes[carrier.type].maxCannons / 3);
    const struct ShipType& carrierType = g_shipTypes[carrier.type];
    carrier.cannon = (short)((carrierType.maxCannons / 3 + moreCannon + 1) & 0xfe);
    carrier.stock.normal.food = (short)((carrierType.maxCargo - carrier.cannon) / 2);
    carrier.stock.normal.gold = (short)(carrierType.size * g_cityStats[startTown].wealthLevel / 5 * 5);
    if (g_cityStats[startTown].nation == NAT_Pirate) {
        carrier.stock.normal.gold += (short)(rand() % s_deliveryPirateGoldRange);
    }
    carrier.nameIndex = -1;
    GetShipName(shipIndex);
    for (int i = 0; i < carrier.maneuverability; ++i) {
#ifdef PIRATES_MODERN
        // Gameplay fix: the original adds the bit, so a bit drawn twice carries into the next upgrade (or past the
        // eight); the fix ORs it in.
        short upgrade = (short)(1 << rand() % s_deliveryUpgradeKinds);
        if (IsFixEnabled(FIX_ShipUpgradeRoll)) {
            carrier.upgrades |= upgrade;
        } else {
            carrier.upgrades += upgrade;
        }
#else
        carrier.upgrades += (short)(1 << rand() % s_deliveryUpgradeKinds);
#endif
    }
    const CityStats& start = g_cityStats[startTown];
    const CityStats& target = g_cityStats[targetTown];
    int direction = GetDirectionFromVector(target.xPosLo - start.xPosLo, target.yPosLo - start.yPosLo);

    if (missionType == MT_IndiansAttackTown) {
        carrier.upgrades &= s_deliveryCanoeUpgrades;
        carrier.waitTicks += s_deliveryCanoeDelay;
        carrier.crewCount = (short)g_shipTypes[carrier.type].maxCrew;
        carrier.cannon = s_deliveryCanoeCannon;
        // Two more canoes like the first, setting out one after another.
        for (int i = 0; i < s_deliveryExtraCanoes; ++i) {
            int canoeIndex = CreateEmptyShip(startTown);
            if (canoeIndex != -1) {
                Ship& canoe = g_ships[canoeIndex];
                canoe = carrier;
                canoe.waitTicks += (short)(-s_deliveryCanoeSpacing - i * s_deliveryCanoeSpacing);
                canoe.flags = (eShipFlags)(canoe.flags | SF_MissionUnseen);
                canoe.missionIndex = 0;
            }
        }
    } else if (missionType == MT_PiratesAttackTown) {
        carrier.crewCount = (short)g_shipTypes[carrier.type].maxCrew;
        carrier.maneuverability = s_deliveryRaiderManeuverability;
    } else if (missionType == MT_NationAttacksTown) {
        carrier.crewCount = (short)g_shipTypes[carrier.type].maxCrew;
        carrier.maneuverability = s_deliveryRaiderManeuverability;
    } else if (missionType == MT_DeliverTroops) {
        carrier.crewCount = (short)g_shipTypes[carrier.type].maxCrew;
    }

    if (hunterNation != NAT_None && missionType != MT_DeliverPeaceProposal) {
        int nationMask = 1 << hunterNation;
        for (int i = 0; i <= g_difficulty / 2; ++i) {
            int xPosLo = g_cityStats[targetTown].xPosLo;
            int yPosLo = g_cityStats[targetTown].yPosLo;
            int hunterDestination = GetClosestCityEx(xPosLo, yPosLo, nationMask, ANY_DISTANCE, -1,
                                                     CF_Invisible | CF_Inland);
            if (hunterDestination == -1) {
                continue;
            }
            int hunterIndex = CreateEmptyShip(-1);
            if (hunterIndex == -1) {
                continue;
            }
            Ship& hunter = g_ships[hunterIndex];
            hunter.startingCity = (short)GetClosestCity(xPosLo, yPosLo, nationMask, ANY_DISTANCE,
                                                        CF_Invisible | CF_NoHarbour | CF_Inland);
            hunter.targetShip = (short)shipIndex;
            hunter.createdTime = g_elapsedGameTicks;
            hunter.destinationCity = (short)hunterDestination;
            hunter.nation = (short)hunterNation;
            hunter.career = CAR_Privateer;
            // The hunter is of the delivery ship's tier.
#ifdef PIRATES_DC
            switch (DcSharedShipKind(shipType)) {  // a Carrack is hunted as a treasure galleon (2004: helper C8)
#else
            switch (shipType % s_deliveryShipTiers) {
#endif
                case ST_WarCanoe:
                    hunter.type = ST_SloopOfWar;
                    break;
                case ST_Brigantine:
                case ST_TradeGalleon:
                    hunter.type = hunterNation != NAT_Spanish ? ST_Frigate : ST_FastGalleon;
                    break;
                case ST_Frigate:
                case ST_FastGalleon:
                    hunter.type = hunterNation != NAT_Spanish ? ST_ShipOfTheLine : ST_WarGalleon;
                    break;
                default:
                    hunter.type = ST_Brig;
                    break;
            }
            hunter.maneuverability = s_deliveryHunterManeuverability;
            hunter.crewCount =
                (short)(g_shipTypes[hunter.type].maxCrew / 3 + rand1(g_shipTypes[hunter.type].maxCrew / 2));
            int moreHunterCannon = rand1(g_shipTypes[hunter.type].maxCannons / 2);
            const struct ShipType& hunterType = g_shipTypes[hunter.type];
            hunter.cannon = (short)((hunterType.maxCannons / 3 + moreHunterCannon + 1) & 0xfe);
            hunter.stock.normal.food = (short)((hunterType.maxCargo - hunter.cannon) / 2);
            hunter.stock.normal.gold =
                (short)(rand1(g_cityStats[hunter.startingCity].wealthLevel * 10) + s_deliveryHunterGold);
            for (int j = 0; j < hunter.maneuverability; ++j) {
#ifdef PIRATES_MODERN
                // Gameplay fix, as the carrier's: or, not add.
                short upgrade = (short)(1 << rand() % s_deliveryUpgradeKinds);
                if (IsFixEnabled(FIX_ShipUpgradeRoll)) {
                    hunter.upgrades |= upgrade;
                } else {
                    hunter.upgrades += upgrade;
                }
#else
                hunter.upgrades += (short)(1 << rand() % s_deliveryUpgradeKinds);
#endif
            }
            PlaceShipAtSea(hunterIndex, xPosLo, yPosLo);
            // Facing back along the delivery ship's course.
            int heading = (direction ^ DIR_S) << 29;
            hunter.targetHeading = heading;
            hunter.heading = heading;
            hunter.startingCity = (short)GetCityNearShip(hunterIndex);
            hunter.nameIndex = -1;
            GetShipName(hunterIndex);
        }
    }
    return missionIndex;
}
