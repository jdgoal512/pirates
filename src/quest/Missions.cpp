#include "quest/Missions.h"
#include "dc/DcWorld.h"
#include "dc/DcVillains.h"

#include <stdlib.h>
#include <string.h>

#include "audio/AudioControl.h"
#include "audio/GameAudio.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "duel/Duel.h"
#include "duel/DuelSetup.h"
#include "game/CityEconomy.h"
#include "game/CityQueries.h"
#include "game/CrewAllocation.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "quest/DeliveryMissions.h"
#include "quest/TreasureMaps.h"
#include "quest/VillainQuests.h"
#include "sailing/SailingLoop.h"
#include "scene/MaroonAndPrison.h"

// A villain sails from a Spanish port; after this many draws of other nations' cities any port will do.
static const int s_missionHomePortTries = 1000;
static const int s_missionRelativeCount = 4;
static const int s_missionCriminalLetters = 26;
// Farther than any two places on the map (its width in hi units).
static const int s_missionFarDistance = MAP_WIDTH * HI_PER_LO;

// The villains' ships.
static const int s_mendozaGold = 2000;
static const int s_mendozaLuxuries = 30;
static const int s_raymondoGold = 3000;
static const int s_raymondoLuxuries = 40;
static const int s_montalbanGold = 5000;
static const int s_montalbanLuxuries = 50;
static const int s_montalbanUpgrades = SU_AllUpgrades;
static const int s_montalbanManeuverability = 5;

// What the news does to a city.
static const int s_missionWealthMax = 200;
static const int s_missionImmigrantPopulation = 10;
static const int s_missionMedicinePopulation = 4;
static const int s_missionTroopsGarrison = 10;
static const int s_missionPayrollGarrison = 5;
static const int s_missionGovernorShopGold = 1000;
static const int s_missionSeedlingSugar = 50;
// rand1 of the city's garrison at or below this: the raid succeeds.
static const int s_missionRaidSucceeds = 5;
static const int s_missionPirateRaidAnger = 50;
static const int s_missionInvasionAnger = 25;
static const int s_missionIndianRaidAnger = 20;
static const int s_missionSettlementWealth = 100;
static const int s_missionSettlementPopulationMin = 2;
static const int s_missionSettlementPopulationRange = 8;
static const int s_missionSettlementTreasureRange = 20;
// The news pops up when the player is this near the destination.
static const int s_missionNewsDistance = 28;

// The duel with a captured villain.
static const int s_missionDuelPlayerLevel = 4;
static const int s_missionDuelTextWidth = 48;
static const int s_missionMessageWidth = 32;

// A Spanish port at random among the major cities (any port after s_missionHomePortTries draws).
#ifdef PIRATES_DC
// Director's Cut: a port of the villain's own nation (DC_VillainPools).
static __forceinline int PickVillainHomePort(int nation = NAT_Spanish)
#else
static __forceinline int PickVillainHomePort()
#endif
{
    int tries = 0;
    for (;;) {
        int city = rand() % MAJOR_CITIES;
#ifdef PIRATES_DC
        if (g_cityStats[city].nation != nation && ++tries < s_missionHomePortTries) {
#else
        if (g_cityStats[city].nation != NAT_Spanish && ++tries < s_missionHomePortTries) {
#endif
            continue;
        }
        if ((g_cityStats[city].flags & CF_HasPort) && !(g_cityStats[city].flags & CF_Invisible)) {
            return city;
        }
    }
}

// The delivery mission's ship sets out from start (Europe when -1) for its target city, under the target's flag.
static __forceinline void LaunchDeliveryShip(DeliveryMission& delivery, int target, int start, eShipType shipType,
                                             eMissionType missionType)
{
    if (start == -1) {
        start = C_Europe2;
    }
    int missionIndex = SpawnDeliveryMission(start, target, shipType, NAT_None, missionType);
    g_missions[missionIndex].city = target;
    delivery.ship = (short)g_missions[missionIndex].ship;
    g_ships[delivery.ship].nation = g_cityStats[target].nation;
}

void RemoveExcessLuxuriesFoodAndCannon(int shipIndex)
{
    if (shipIndex == -1) {
        return;
    }
    Ship& cargoShip = g_ships[shipIndex];
    int maxCargo = g_shipTypes[cargoShip.type].maxCargo;
    while (cargoShip.stock.normal.food + cargoShip.stock.normal.luxuries + cargoShip.cannon > maxCargo) {
        if (cargoShip.stock.normal.luxuries != 0) {
            cargoShip.stock.normal.luxuries--;
        } else if (cargoShip.stock.normal.food != 0) {
            cargoShip.stock.normal.food--;
        } else if (cargoShip.cannon != 0) {
            cargoShip.cannon--;
        } else {
            return;
        }
    }
}

int CreateMendozaQuest(int cityIndex)
{
    int shipIndex;
    int missionIndex = GetClosestCityMission(-1, BMT_VillainRoaming, MT_DefeatMendoza);
#ifdef PIRATES_DC
    if (IsDcEnabled(DC_VillainPools)) {
        missionIndex = DcFindKidnapperMission(cityIndex);  // the one holding this town's daughter, not the first
    }
#endif
    if (missionIndex != -1 && g_missions[missionIndex].city == cityIndex) {
        shipIndex = g_missions[missionIndex].ship;
    } else {
#ifdef PIRATES_DC
        DcPickKidnapper();  // his identity: one not already sailing
        shipIndex = CreateVillainShip(PickVillainHomePort(DcVillainHomeNation(V_Mendoza, NAT_Spanish)),
                                      DcVillainShipType(V_Mendoza, ST_FastGalleon));
        missionIndex = AddMission(shipIndex, BMT_VillainRoaming, cityIndex, MT_DefeatMendoza);
        DcVillainSpawned(V_Mendoza, missionIndex);
#else
        shipIndex = CreateVillainShip(PickVillainHomePort(), ST_FastGalleon);
        missionIndex = AddMission(shipIndex, BMT_VillainRoaming, cityIndex, MT_DefeatMendoza);
#endif
        int questIndex = AddVillainQuest(VQ_HuntMendoza, shipIndex, missionIndex, V_Mendoza);
        g_missions[missionIndex].villainQuestIndex = questIndex;
        g_villainQuests[questIndex].baseCity = -1;
        g_villainQuests[questIndex].specialMove = (short)GetRandomDuelingSkill(false);
        g_ships[shipIndex].flags = (eShipFlags)(g_ships[shipIndex].flags | SF_HasVillain | SF_Persistent);
        g_ships[shipIndex].career = CAR_NothingSpecial;
        g_ships[shipIndex].missionIndex = (short)missionIndex;
        g_ships[shipIndex].stock.normal.gold = s_mendozaGold;
        g_ships[shipIndex].stock.normal.luxuries = s_mendozaLuxuries;
        RemoveExcessLuxuriesFoodAndCannon(shipIndex);
    }
#ifdef PIRATES_DC
    DcFocusVillainMission(missionIndex);  // the dialog's kidnapper
#endif
    g_textFormatter.SetText("'Oh @RANK @PCNAME, I am so glad you are here. ",
                      (unsigned char)g_player.promotions[g_cityStats[cityIndex].nation], g_playerName);
#ifdef PIRATES_DC
    if (!DcAppendVillainIntro(V_Mendoza))
#endif
    g_textFormatter.AppendText("My daughter has been kidnapped by the evil spaniard: Colonel Mendoza. ");
    const Ship& villainShip = g_ships[shipIndex];
    if (!(villainShip.flags & SF_Docked)) {
        GetShipName(shipIndex);
#ifdef PIRATES_DC
        if (!DcAppendVillainTravel(V_Mendoza, villainShip.destinationCity))
#endif
        g_textFormatter.AppendText("He is said to be traveling to @CITYNAME on the fast galleon '@SHIPNAME'.'\n",
                             g_cityNames[villainShip.destinationCity], g_sTmpShipName);
    } else {
        g_textFormatter.AppendText("He is said to be hiding in the city of @CITYNAME.'\n",
                             g_cityNames[villainShip.destinationCity]);
    }
    g_textFormatter.AppendText(" That's a real shame.\n I'll get right on it.\n");
    AddLogEvent(LE_VillainSeenInCity, villainShip.destinationCity, V_Mendoza, 0);
    UpdateVillainQuestInfo(g_missions[missionIndex].villainQuestIndex);
    return shipIndex;
}

int CreateRaymondoQuest()
{
#ifdef PIRATES_DC
    DcRefreshVillains();  // the living evil foreigner, else the next one
#endif
    if (g_player.nRelativesFound >= s_missionRelativeCount) {
        return -1;
    }
    int shipIndex;
    int missionIndex = GetClosestCityMission(-1, BMT_VillainRoaming, MT_DefeatRaymondo);
    if (missionIndex != -1) {
        shipIndex = g_missions[missionIndex].ship;
    } else {
#ifdef PIRATES_DC
        shipIndex = CreateVillainShip(PickVillainHomePort(DcVillainHomeNation(V_Raymondo, NAT_Spanish)),
                                      DcVillainShipType(V_Raymondo, ST_WarGalleon));
        missionIndex = AddMission(shipIndex, BMT_VillainRoaming, -1, MT_DefeatRaymondo);
        DcVillainSpawned(V_Raymondo, missionIndex);
#else
        shipIndex = CreateVillainShip(PickVillainHomePort(), ST_WarGalleon);
        missionIndex = AddMission(shipIndex, BMT_VillainRoaming, -1, MT_DefeatRaymondo);
#endif
        int questIndex = AddVillainQuest(VQ_HuntRaymondo, shipIndex, missionIndex, V_Raymondo);
        g_missions[missionIndex].villainQuestIndex = questIndex;
        g_villainQuests[questIndex].baseCity = -1;
        g_villainQuests[questIndex].specialMove = (short)GetRandomDuelingSkill(false);
        g_ships[shipIndex].flags = (eShipFlags)(g_ships[shipIndex].flags | SF_HasVillain | SF_Persistent);
        g_ships[shipIndex].career = CAR_NothingSpecial;
        g_ships[shipIndex].missionIndex = (short)missionIndex;
        g_ships[shipIndex].stock.normal.gold = s_raymondoGold;
        g_ships[shipIndex].stock.normal.luxuries = s_raymondoLuxuries;
        RemoveExcessLuxuriesFoodAndCannon(shipIndex);
    }
    g_textFormatter.SetText("I believe you have @ARELATIVE who has been missing for many years. ",
                      g_player.nRelativesFound);
#ifdef PIRATES_DC
    if (!DcAppendVillainIntro(V_Raymondo))
#endif
    g_textFormatter.AppendText("The Evil Spaniard: Baron Raymondo, has information which will be of great value to "
                         "you. ");
    const Ship& villainShip = g_ships[shipIndex];
    if (!(villainShip.flags & SF_Docked)) {
        GetShipName(shipIndex);
#ifdef PIRATES_DC
        if (!DcAppendVillainTravel(V_Raymondo, villainShip.destinationCity))
#endif
        g_textFormatter.AppendText("At the moment he is traveling to @CITYNAME on the fast galleon '@SHIPNAME'.\n",
                             g_cityNames[villainShip.destinationCity], g_sTmpShipName);
    } else {
        g_textFormatter.AppendText("At the moment he is hiding in the city of @CITYNAME.\n",
                             g_cityNames[villainShip.destinationCity]);
    }
    g_textFormatter.AppendText(" I'll note that in my log.\n");
    AddLogEvent(LE_VillainSeenInCity, villainShip.destinationCity, V_Raymondo, 0);
    UpdateVillainQuestInfo(g_missions[missionIndex].villainQuestIndex);
    return shipIndex;
}

int GiveMontalbanMission(int bGivenByFamilyMember)
{
    const MapQuest& hideout = g_mapQuests[MQ_MontalbansHideout];
    if ((g_gameFlags & GF_DefeatedMontalban) ||
        (hideout.xPosLo != 0 &&
         !(hideout.flags & (MQF_MissingNWCorner | MQF_MissingNECorner | MQF_MissingSECorner | MQF_MissingSWCorner)))) {
        return -1;
    }
    int shipIndex;
    int missionIndex = GetClosestCityMission(-1, BMT_VillainRoaming, MT_DefeatMontalban);
    if (missionIndex != -1) {
        shipIndex = g_missions[missionIndex].ship;
    } else {
        shipIndex = CreateVillainShip(PickVillainHomePort(), ST_FlagGalleon);
        missionIndex = AddMission(shipIndex, BMT_VillainRoaming, -1, MT_DefeatMontalban);
        int questIndex = AddVillainQuest(VQ_HuntMontalban, shipIndex, missionIndex, V_Montalban);
        g_missions[missionIndex].villainQuestIndex = questIndex;
        g_villainQuests[questIndex].baseCity = -1;
        g_villainQuests[questIndex].specialMove = (short)GetRandomDuelingSkill(true);
        g_ships[shipIndex].flags = (eShipFlags)(g_ships[shipIndex].flags | SF_HasVillain | SF_Persistent);
        g_ships[shipIndex].crewCount = (short)g_shipTypes[g_ships[shipIndex].type].maxCrew;
        g_ships[shipIndex].cannon = (short)g_shipTypes[g_ships[shipIndex].type].maxCannons;
        g_ships[shipIndex].upgrades = s_montalbanUpgrades;
        g_ships[shipIndex].maneuverability = s_montalbanManeuverability;
        g_ships[shipIndex].career = CAR_NothingSpecial;
        g_ships[shipIndex].missionIndex = (short)missionIndex;
        g_ships[shipIndex].stock.normal.gold = s_montalbanGold;
        g_ships[shipIndex].stock.normal.luxuries = s_montalbanLuxuries;
        RemoveExcessLuxuriesFoodAndCannon(shipIndex);
    }
    GetShipName(shipIndex);
    if (bGivenByFamilyMember) {
        g_textFormatter.SetText("The Evil Villain: Marquis Montalban, who wronged our family, sails the waters of the "
                          "Spanish Main in his mighty galleon: '@SHIPNAME'. ",
                          g_sTmpShipName);
    } else {
        g_textFormatter.SetText("The Evil Villain: Marquis Montalban, who wronged your family, sails the waters of the "
                          "Spanish Main in his mighty galleon: '@SHIPNAME'. ",
                          g_sTmpShipName);
    }
    const Ship& villainShip = g_ships[shipIndex];
    if (!(villainShip.flags & SF_Docked)) {
        g_textFormatter.AppendText("At last report he was traveling to @CITYNAME.\n",
                             g_cityNames[villainShip.destinationCity]);
    } else {
        g_textFormatter.AppendText("At last report he was lurking in the city of @CITYNAME.\n",
                             g_cityNames[villainShip.destinationCity]);
    }
    AddLogEvent(LE_VillainSeenInCity, villainShip.destinationCity, V_Montalban, 0);
    UpdateVillainQuestInfo(g_missions[missionIndex].villainQuestIndex);
    return shipIndex;
}

int DescribeNearbyDeliveryMission(int cityIndex, int maxDistance, int missionTypeFilter)
{
    int nearest = 0;
    for (int i = 1; i < DELIVERY_MISSION_COUNT; ++i) {
        const DeliveryMission& candidate = g_deliveryMissions[i];
#ifdef PIRATES_DC
        // Director's Cut: a planned raid is not a delivery (no ship, no rumour text); describing it marked ship
        // DC_NoShip as rumoured, far outside g_ships (GitHub issue #1).
        if (candidate.type == DC_PlannedRaid) {
            continue;
        }
#endif
        if (candidate.type > 0 && (missionTypeFilter == -1 || candidate.type == missionTypeFilter)) {
            const CityStats& here = g_cityStats[cityIndex];
            const CityStats& there = g_cityStats[candidate.targetCity];
            int distance = GetRoughDistanceFromComponents(here.yPosLo - there.yPosLo, here.xPosLo - there.xPosLo);
            if (distance < maxDistance) {
                nearest = i;
                maxDistance = distance;
            }
        }
    }
    if (nearest == 0) {
        return 0;
    }
    DeliveryMission& delivery = g_deliveryMissions[nearest];
    int target = delivery.targetCity;
    const CityStats& targetStats = g_cityStats[target];
    switch (delivery.type) {
        case MT_DeliverMedicineMan:
#ifdef PIRATES_DC
            DcSendMedicineMan(delivery);  // Director's Cut: hearing of the illness sends the medicine man
#endif
            g_textFormatter.AppendText("'I've heard that some people in the @NATIONALITY city of @CITYNAME have come down "
                                 "with a mysterious illness. I understand the indians are quite familiar with these "
                                 "local diseases.'\n",
                                 targetStats.nation, g_cityNames[target]);
            break;
        case MT_DeliverSeedlings:
            g_textFormatter.AppendText("'I've heard that the sugar crop in the @NATIONALITY city of @CITYNAME is "
                                 "especially healthy.'\n",
                                 targetStats.nation, g_cityNames[target]);
            break;
        case MT_DeliverImmigrants:
            if (delivery.ship == -1) {
                int nation = targetStats.nation;
                int start = GetClosestCityEx(targetStats.xPosLo, targetStats.yPosLo, 1 << nation,
                                             ANY_DISTANCE, CT_Settlement, CF_Invisible | CF_Inland);
                eShipType shipType = nation != NAT_Spanish ? ST_Merchantman : ST_TradeGalleon;
#ifdef PIRATES_DC
                // Director's Cut (2004 'missions' tavern sites): a Pirate, Indian or Jesuit town's own source and ship.
                DcOwnerSupply(target, &start, &shipType);
#endif
                LaunchDeliveryShip(delivery, target, start, shipType, MT_DeliverImmigrants);
            }
            GetShipName(delivery.ship);
            g_textFormatter.AppendText("'I've heard that a large group of immigrants from @NATION is traveling to "
                                 "@CITYNAME aboard the ship '@SHIPNAME'.'\n",
                                 targetStats.nation, g_cityNames[target], g_sTmpShipName);
            break;
        case MT_DeliverAmnestyProposal:
            if (delivery.ship == -1) {
                int start = GetClosestCityEx(targetStats.xPosLo, targetStats.yPosLo, ALL_NATIONS,
                                             ANY_DISTANCE, CT_JesuitMission,
                                             CF_Invisible | CF_Inland);
                LaunchDeliveryShip(delivery, target, start, ST_Pinnace, MT_DeliverAmnestyProposal);
            }
            GetShipName(delivery.ship);
            g_textFormatter.AppendText("'I've heard that a Jesuit Priest is traveling to @CITYNAME aboard the ship "
                                 "'@SHIPNAME' to persuade the governor to declare amnesty for pirates.'\n",
                                 g_cityNames[target], g_sTmpShipName);
            break;
        case MT_DeliverTroops:
            if (delivery.ship == -1) {
                int nation = targetStats.nation;
                int start = GetClosestCityEx(targetStats.xPosLo, targetStats.yPosLo, 1 << nation,
                                             ANY_DISTANCE, CT_Settlement, CF_Invisible | CF_Inland);
                eShipType shipType = nation != NAT_Spanish ? ST_Frigate : ST_FastGalleon;
#ifdef PIRATES_DC
                // Director's Cut (2004 'missions' tavern sites): a Pirate, Indian or Jesuit town's own source and ship.
                DcOwnerSupply(target, &start, &shipType);
#endif
                LaunchDeliveryShip(delivery, target, start, shipType, MT_DeliverTroops);
            }
            GetShipName(delivery.ship);
            g_textFormatter.AppendText("'I've heard that a fresh battalion of soldiers from @NATION is headed for "
                                 "@CITYNAME aboard the ship '@SHIPNAME'.'\n",
                                 targetStats.nation, g_cityNames[target], g_sTmpShipName);
            break;
        case MT_DeliverNewGovernor:
            if (delivery.ship == -1) {
                int start = GetClosestCityEx(targetStats.xPosLo, targetStats.yPosLo, 1 << targetStats.nation,
                                             ANY_DISTANCE, CT_Settlement, CF_Invisible | CF_Inland);
                eShipType shipType = ST_Sloop;
#ifdef PIRATES_DC
                // Director's Cut (2004 'missions' tavern sites): a Pirate, Indian or Jesuit town's own source and ship.
                DcOwnerSupply(target, &start, &shipType);
#endif
                LaunchDeliveryShip(delivery, target, start, shipType, MT_DeliverNewGovernor);
            }
            g_textFormatter.AppendText("'I've heard they're expecting a new governor in @NATIONALITY city of @CITYNAME. "
                                 "He's the mayor of one of the local settlements I believe.'\n",
                                 targetStats.nation, g_cityNames[target]);
            break;
        case MT_NationAttacksTown:
            g_textFormatter.AppendText("'I've heard the @NATIONALITY plan to capture the city of @CITYNAME.'\n",
                                 delivery.ship, g_cityNames[target]);
            break;
        case MT_PiratesAttackTown:
            g_textFormatter.AppendText("'I've heard the @NATIONALITY city of @CITYNAME is bracing for a pirate attack.'\n",
                                 targetStats.nation, g_cityNames[target]);
            break;
        case MT_IndiansAttackTown:
            g_textFormatter.AppendText("'I've heard the @NATIONALITY city of @CITYNAME is fearing an indian attack.'\n",
                                 targetStats.nation, g_cityNames[target]);
            break;
    }
    short shipIndex = delivery.ship;
#ifdef PIRATES_DC
    if (shipIndex == DC_NoShip) {
        shipIndex = -1;  // the mod's "no ship" marker, never an index
    }
#endif
    if (shipIndex > 0) {
        g_ships[shipIndex].flags = (eShipFlags)(g_ships[shipIndex].flags | SF_Rumoured);
    }
    return nearest;
}

void AppendShipMissionDescription(int missionIndex)
{
    switch (g_missions[missionIndex].detailedType) {
        case MT_DeliverUltimatum:
            g_textFormatter.AppendText("Delivering ultimatum");
            return;
        case MT_DeliverPeaceProposal:
            g_textFormatter.AppendText("Delivering peace treaty");
            return;
        case MT_DeliverImmigrants:
            g_textFormatter.AppendText("Transporting immigrants");
            return;
        case MT_DeliverAmnestyProposal:
            g_textFormatter.AppendText("Proposing amnesty");
            return;
        case MT_DeliverTroops:
            g_textFormatter.AppendText("Transporting troops");
            return;
        case MT_DeliverTreasure:
            g_textFormatter.AppendText("Treasure ship");
            return;
        case MT_DeliverMilitaryPayroll:
            g_textFormatter.AppendText("Military payroll");
            return;
        case MT_DeliverGrain:
            g_textFormatter.AppendText("Grain transport");
            return;
        case MT_DeliverWarship:
            g_textFormatter.AppendText("New Warship");
            return;
        case MT_DeliverMedicineMan:
            g_textFormatter.AppendText("Delivering vital medicines");
            return;
        case MT_DeliverNewGovernor:
            g_textFormatter.AppendText("Transporting new governor");
            return;
        case MT_NationAttacksTown:
            g_textFormatter.AppendText("Invasion force");
            return;
        case MT_PiratesAttackTown:
            g_textFormatter.AppendText("Pirate raiders");
            return;
        case MT_IndiansAttackTown:
            g_textFormatter.AppendText("Indian war canoe");
            return;
        case MT_DeliverHolyRelic:
            g_textFormatter.AppendText("Transporting holy relic");
            return;
        case MT_DeliverSeedlings:
            g_textFormatter.AppendText("Transporting sugar plants");
            return;
        case MT_NationAttacksIndians:
#ifdef PIRATES_DC
            if (IsDcEnabled(DC_VillageBombard) && g_missions[missionIndex].ship > 0
                && g_ships[g_missions[missionIndex].ship].nation == NAT_Indian) {
                g_textFormatter.AppendText("Indian war party");
                return;
            }
#endif
            g_textFormatter.AppendText("Bombard Indian village");
            return;
        case MT_DefeatRaymondo:
        case MT_DefeatMendoza:
        case MT_DefeatMontalban: {
            int questIndex = g_missions[missionIndex].villainQuestIndex;
            if (questIndex <= 0) {
#ifdef PIRATES_DC
                g_textFormatter.AppendText(IsDcEnabled(DC_VillainPools) ? "Evil Foreigner!" : "Evil Spaniard!");
#else
                g_textFormatter.AppendText("Evil Spaniard!");
#endif
                return;
            }
            int villain = g_villainQuests[questIndex].villain;
            if (villain >= V_Mendoza) {
#ifdef PIRATES_DC
                g_textFormatter.AppendText("@EVILNAME", DcEvilName(villain, missionIndex));  // this mission's own
#else
                g_textFormatter.AppendText("@EVILNAME", g_evilNames[villain - V_Mendoza]);
#endif
            } else if (villain >= V_Chatterly) {
                g_textFormatter.AppendText("Mr. @CHAR. @NPCNAME", (char)(missionIndex % s_missionCriminalLetters + 'A'),
                                     g_criminalNames[villain - V_Chatterly]);
            } else {
                g_textFormatter.AppendText("@TOP10", g_topPirateNames[villain]);
            }
            return;
        }
        default:
            g_textFormatter.AppendText("quest");
            return;
    }
}

int AddMission(int shipIndex, eBasicMissionType basicType, int startTown, eMissionType detailedType)
{
    for (int i = 1; i < MISSION_COUNT; ++i) {
        if (g_missions[i].basicType == BMT_Invalid) {
            Mission& added = g_missions[i];
            memset(&added, 0, sizeof(added));
            added.basicType = basicType;
            added.city = startTown;
            added.startTime = g_elapsedGameTicks;
            added.ship = shipIndex;
            added.detailedType = detailedType;
            if (shipIndex > 0) {
                g_ships[shipIndex].missionIndex = (short)i;
            }
            return i;
        }
    }
    return -1;
}

int GetClosestCityMission(int cityIndex, eBasicMissionType basicType, eMissionType missionTypeFilter)
{
    int closest = -1;
    int closestDistance = s_missionFarDistance;
    for (int i = 1; i < MISSION_COUNT; ++i) {
        const Mission& candidate = g_missions[i];
        if (candidate.basicType != basicType ||
            (missionTypeFilter != MT_Any && candidate.detailedType != missionTypeFilter)) {
            continue;
        }
        if (cityIndex == -1) {
            return i;
        }
        const CityStats& here = g_cityStats[cityIndex];
        int distance;
        if (candidate.ship == -1) {
            const CityStats& there = g_cityStats[candidate.city];
            distance = GetRoughDistanceFromComponents(here.yPosLo - there.yPosLo, here.xPosLo - there.xPosLo) *
                       HI_PER_LO;
        } else {
            const Ship& missionShip = g_ships[candidate.ship];
            distance = GetRoughDistanceFromComponents(here.yPosLo * HI_PER_LO - missionShip.yPosHi,
                                                      here.xPosLo * HI_PER_LO - missionShip.xPosHi);
        }
        if (distance < closestDistance) {
            closestDistance = distance;
            closest = i;
        }
    }
    return closest;
}

void HandleMissionOutcome(int missionIndex, eMissionStatus missionStatus)
{
    if (missionIndex < 1) {
        return;
    }
    Mission& outcomeMission = g_missions[missionIndex];
    int city = outcomeMission.city;
    if (city == -1) {
        city = 0;
    }
    int shipIndex = outcomeMission.ship;
    if (shipIndex != -1) {
        Ship& missionShip = g_ships[shipIndex];
        int destination = missionShip.destinationCity;
        CityStats& destinationStats = g_cityStats[destination];
        int destinationNation = destinationStats.nation;
        if (!(missionShip.flags & SF_MissionUnseen) && missionStatus != MS_Canceled) {
            g_strBuffer[0] = '\0';
            switch (outcomeMission.detailedType) {
                case MT_DeliverUltimatum: {
                    int shipNation = missionShip.nation;
                    if (shipNation != destinationNation) {
                        if (missionStatus == MS_ShipArrived) {
                            int entry = AddLogEvent(LE_WarDeclared, destinationNation << 4 | shipNation, 1, 0);
                            g_eventLog[entry].pleased |= 1 << shipNation;
                            g_warPeace[destinationNation * 8 + shipNation] = WP_War;
                            g_warPeace[shipNation * 8 + destinationNation] = WP_War;
                            g_textFormatter.SetText("Delivery of the @NATIONALITY king's ultimatum has triggered war "
                                              "between @NATION and @NATION.\n",
                                              shipNation, destinationNation, shipNation);
                            g_player.favorWithNations[shipNation]++;
                        } else {
                            g_textFormatter.SetText("The @NATIONALITY king's ultimatum sinks beneath the waves, @NATION "
                                              "and @NATION remain at peace.\n",
                                              shipNation, destinationNation, shipNation);
                            g_player.favorWithNations[shipNation]--;
                        }
                    }
                    break;
                }
                case MT_DeliverPeaceProposal: {
                    int shipNation = missionShip.nation;
                    if (shipNation != destinationNation) {
                        if (missionStatus == MS_ShipArrived) {
                            int entry = AddLogEvent(LE_PeaceTreatySigned, destinationNation << 4 | shipNation, 1, 0);
                            g_eventLog[entry].pleased |= (1 << destinationNation) | (1 << shipNation);
                            g_warPeace[destinationNation * 8 + shipNation] = WP_Neutral;
                            g_warPeace[shipNation * 8 + destinationNation] = WP_Neutral;
                            g_textFormatter.SetText("The @NATIONALITY king's peace proposal has been accepted, @NATION and "
                                              "@NATION are at peace.\n",
                                              shipNation, destinationNation, shipNation);
                            g_player.favorWithNations[shipNation]++;
                            g_player.favorWithNations[destinationNation]++;
                        } else {
                            g_textFormatter.SetText("The @NATIONALITY king's peace proposal has been lost at sea, along "
                                              "with any chance of peace between @NATION and @NATION.\n",
                                              shipNation, destinationNation, shipNation);
                            g_player.favorWithNations[shipNation]--;
                        }
                    }
                    break;
                }
                case MT_DeliverHolyRelic:
                    if (missionStatus == MS_ShipArrived) {
                        g_textFormatter.SetText("The holy relic from the @CITYNAME mission has arrived safely in "
                                          "@CITYNAME. Your good deed will not go unrewarded.\n",
                                          g_cityNames[city], g_cityNames[missionShip.destinationCity]);
                        CityStats& arrived = g_cityStats[missionShip.destinationCity];
                        arrived.flags = (eCityFlags)(arrived.flags | CF_FriendlyToPlayer);
                        CityStats& start = g_cityStats[missionShip.startingCity];
                        start.flags = (eCityFlags)(start.flags | CF_FriendlyToPlayer);
                    } else {
                        g_textFormatter.SetText("The holy relic from the @CITYNAME mission was lost at sea. Your "
                                          "negligence will not go unpunished.\n",
                                          g_cityNames[city]);
                        CityStats& start = g_cityStats[missionShip.startingCity];
                        start.flags = (eCityFlags)((start.flags & ~CF_FriendlyToPlayer) |
                                                   CF_Cooldown);
                    }
                    break;
                case MT_DeliverSeedlings:
                    if (missionStatus == MS_ShipArrived) {
                        g_textFormatter.SetText("The hardy seedlings from @CITYNAME have arrived safely in @CITYNAME. "
                                          "Agriculture flourishes.\n",
                                          g_cityNames[city], g_cityNames[missionShip.destinationCity]);
                        AddLogEvent(LE_HealthySugarCrop, destination, 0, 0);
                        AddCityFavorAndUpdateLog(destination, 1);
                        int arrived = missionShip.destinationCity;
                        g_cities[arrived].shopGoods[GT_Sugar] += s_missionSeedlingSugar;
                        g_cityStats[arrived].wealthLevel += (s_missionWealthMax - g_cityStats[arrived].wealthLevel) / 2;
                    } else {
                        g_textFormatter.SetText("The valuable seedlings have been lost. The people of @CITYNAME are very "
                                          "disappointed.\n",
                                          g_cityNames[city]);
                        CityStats& start = g_cityStats[missionShip.startingCity];
                        start.flags = (eCityFlags)((start.flags & ~CF_FriendlyToPlayer) |
                                                   CF_Cooldown);
                    }
                    break;
                case MT_DeliverImmigrants:
                    if (missionStatus == MS_ShipArrived) {
                        g_textFormatter.SetText("The ship bearing @NATIONALITY immigrants has arrived in @CITYNAME.\n",
                                          destinationNation, g_cityNames[destination]);
                        AddCityPopulation(destinationStats, s_missionImmigrantPopulation);
                        AddLogEvent(LE_ImmigrantsFlockingToCity, destination, 0, 0);
                        AddCityFavorAndUpdateLog(destination, 1);
                    } else {
                        g_textFormatter.SetText("The ship bearing @NATIONALITY immigrants bound for @CITYNAME has "
                                          "mysteriously disappeared.\n",
                                          destinationNation, g_cityNames[destination]);
                        destinationStats.populationLevel -= destinationStats.populationLevel / 5;
                        CityStats& start = g_cityStats[missionShip.startingCity];
                        start.flags = (eCityFlags)(start.flags | CF_Cooldown);
                    }
                    break;
                case MT_DeliverAmnestyProposal:
                    if (missionStatus == MS_ShipArrived) {
                        g_textFormatter.SetText("The priest proposing @NATIONALITY pirate amnesty has arrived in "
                                          "@CITYNAME.\n",
                                          destinationNation, g_cityNames[destination]);
                        unsigned char rank = (unsigned char)g_player.promotions[destinationNation];
                        int amnestyFavor = 0;
                        if (rank != 0) {
                            amnestyFavor = (rank + 1) * (rank + 1) / 2 + g_player.promotions[destinationNation];
                        }
                        if (g_player.favorWithNations[destinationNation] < amnestyFavor) {
                            g_player.favorWithNations[destinationNation] = (short)amnestyFavor;
                        }
                        AddLogEvent(LE_NationOfferingPirateAmnesty, destinationNation, 0, 0);
                        g_cities[destination].angerAtPlayer = 0;
                        g_cities[destination].playerFavor = 1;
                    } else {
                        g_textFormatter.SetText("The priest proposing @NATIONALITY pirate amnesty has mysteriously "
                                          "disappeared.\n",
                                          destinationNation, g_cityNames[destination]);
                        g_player.favorWithNations[destinationNation]--;
                    }
                    break;
                case MT_DeliverTroops:
                    if (missionStatus == MS_ShipArrived) {
                        g_textFormatter.SetText("The ship bearing @NATIONALITY troops has arrived in @CITYNAME.\n",
                                          destinationNation, g_cityNames[destination]);
                        AddCityGarrison(destinationStats, s_missionTroopsGarrison);
                        AddLogEvent(LE_ReinforcementsArrive, destination, 0, 0);
                    } else {
                        g_textFormatter.SetText("The ship bearing @NATIONALITY troops bound for @CITYNAME has mysteriously "
                                          "disappeared.\n",
                                          destinationNation, g_cityNames[destination]);
                    }
                    break;
                case MT_DeliverMilitaryPayroll:
                    if (missionStatus == MS_ShipArrived) {
                        g_textFormatter.SetText("The ship bearing the military payroll has arrived in @CITYNAME.\n",
                                          g_cityNames[destination]);
                        AddCityGarrison(destinationStats, s_missionPayrollGarrison);
                    } else {
                        g_textFormatter.SetText("The ship bearing the military payroll bound for @CITYNAME has "
                                          "mysteriously disappeared.\n",
                                          g_cityNames[destination]);
                        destinationStats.garrisonLevel -= destinationStats.garrisonLevel / 4;
                    }
                    break;
                case MT_DeliverMedicineMan:
                    if (missionStatus == MS_ShipArrived) {
                        g_textFormatter.SetText("The indian medicine man works his magic with the mysterious illness in "
                                          "@CITYNAME. The dreaded plague has been averted.\n",
                                          g_cityNames[destination]);
                        AddCityPopulation(destinationStats, s_missionMedicinePopulation);
#ifdef PIRATES_DC
                        // Director's Cut: the player escorted the chief's medicine man.
                        if (IsDcEnabled(DC_WorldEvents) && (missionShip.flags & SF_FollowingPlayer)) {
                            g_player.favorWithNations[NAT_Indian] += 2;
                            g_player.favorWithNations[destinationStats.nation] += 2;
                        }
#endif
                    } else {
                        g_textFormatter.SetText("The indian medicine man has been lost and soon the plague runs unchecked "
                                          "in @CITYNAME. Many citizens succumb to this dreaded disease.\n",
                                          g_cityNames[destination]);
                        AddLogEvent(LE_MalariaStruckCity, destination, 0, 0);
                        destinationStats.populationLevel -= destinationStats.populationLevel / 3;
                    }
                    break;
                case MT_DeliverNewGovernor:
                    if (missionStatus == MS_ShipArrived) {
                        g_textFormatter.SetText("The new governor has arrived in @CITYNAME. The economy flourishes.\n",
                                          g_cityNames[destination]);
                        destinationStats.wealthLevel += (s_missionWealthMax - destinationStats.wealthLevel) / 2;
                        g_cities[destination].baseShopGold += s_missionGovernorShopGold;
                        AddLogEvent(LE_NewGovernorOutcome, destination, 0, 0);
                        AddCityFavorAndUpdateLog(destination, 1);
                        g_cities[destination].playerFavor++;
                    } else {
                        g_textFormatter.SetText("The new governor fails to arrive in @CITYNAME. Corruption runs rampant.\n",
                                          g_cityNames[destination]);
                        destinationStats.wealthLevel /= 2;
                        if (missionStatus == MS_ShipDestroyed || missionStatus == MS_ShipCaptured) {
                            AddLogEvent(LE_NewGovernorOutcome, destination, -1, 0);
                            ApplyAttackDiplomacy(destinationNation);
                            g_cities[destination].playerFavor--;
                        }
                    }
                    break;
                case MT_DefeatRaymondo:
                case MT_DefeatMendoza:
                case MT_DefeatMontalban: {
                    if (missionStatus != MS_ShipCaptured) {
                        break;
                    }
                    DuelOptions options;
                    int enemyCrew = -1;
                    // The villain's name, which the duel shows from g_strBuffer.
                    char villainName[128];
                    int questIndex = outcomeMission.villainQuestIndex;
                    if (questIndex > 0) {
                        int villain = g_villainQuests[questIndex].villain;
                        if (villain >= V_Mendoza) {
                            g_textFormatter.SetText("@EVILNAME", g_evilNames[villain - V_Mendoza]);
                            strcpy(villainName, g_strBuffer);
                            g_textFormatter.SetText(
                                "The evil @EVILNAME emerges from hiding below decks. ",
                                g_evilNames[g_villainQuests[outcomeMission.villainQuestIndex].villain - V_Mendoza]);
                        } else if (villain >= V_Chatterly) {
                            g_textFormatter.SetText(
                                "Mr. @CHAR @NPCNAME",
                                (char)(g_villainQuests[questIndex].missionIndex % s_missionCriminalLetters + 'A'),
                                g_criminalNames[villain - V_Chatterly]);
                            strcpy(villainName, g_strBuffer);
                            g_textFormatter.SetText(
                                "The evil Mr. @NPCNAME emerges from hiding below decks. ",
                                g_criminalNames[g_villainQuests[outcomeMission.villainQuestIndex].villain -
                                                V_Chatterly]);
                        } else {
                            g_textFormatter.SetText("@TOP10", g_topPirateNames[villain]);
                            strcpy(villainName, g_strBuffer);
                            g_textFormatter.SetText(
                                "The evil @TOP10 emerges from hiding below decks. ",
                                g_topPirateNames[g_villainQuests[outcomeMission.villainQuestIndex].villain]);
                        }
                        const VillainQuest& quest = g_villainQuests[outcomeMission.villainQuestIndex];
                        if (quest.targetShip > 0) {
                            enemyCrew = g_ships[quest.targetShip].crewCount;
                        }
                        g_enemySpecialMove = (eDuelingSkill)quest.specialMove;
                    } else {
                        g_textFormatter.SetText("Spaniard!");
                        strcpy(villainName, g_strBuffer);
                        g_textFormatter.SetText("The evil Spaniard! emerges from hiding below decks. ");
                    }
                    g_textFormatter.AppendText("'You have found me at last Mr. @PCNAME, but you will regret crossing "
                                         "swords with me! En Garde!'\n",
                                         g_playerName);
                    WordWrapToThreeLines(s_missionDuelTextWidth);
                    options.text0 = g_strBuffer;
                    g_textFormatter.SetText("'Captain, toss this pathetic creature overboard. ");
                    g_textFormatter.AppendText("Perhaps he will think twice before challenging a master swordsman such as "
                                         "myself!'\n");
                    if (g_player.nShips >= 2) {
                        g_textFormatter.AppendText("\nLuckily, a nearby @SHIPTYPE from your fleet is able to haul you from "
                                             "the water. ",
                                             g_ships[1].type);
                        g_textFormatter.AppendText("Chastened but undaunted you continue your adventures.\n");
                    }
                    WordWrapToThreeLines(s_missionDuelTextWidth);
                    options.text2 = g_strBuffer;
                    switch (outcomeMission.detailedType) {
                        case MT_DefeatRaymondo:
                            g_textFormatter.SetText("'You are a master swordsman, sir. I will reveal to you the truth that "
                                              "you seek. ");
                            g_textFormatter.AppendText("Your @RELATIVE is held captive in a remote location. ",
                                                 g_player.nRelativesFound);
                            g_textFormatter.AppendText("This map should help you in your quest to restore your family.'\n");
                            WordWrapToThreeLines(s_missionDuelTextWidth);
                            options.text1 = g_strBuffer;
                            options.villain = MT_DefeatRaymondo;
                            break;
                        case MT_DefeatMendoza:
                            g_textFormatter.SetText("'You are a master swordsman, sir. ");
                            g_textFormatter.AppendText("The governor's daughter is held hostage in the forecastle.'");
                            WordWrapToThreeLines(s_missionDuelTextWidth);
                            options.text1 = g_strBuffer;
                            options.villain = MT_DefeatMendoza;
                            break;
                        case MT_DefeatMontalban:
                            g_textFormatter.SetText("The evil Marquis falls over the railing and disappears. ");
                            g_textFormatter.AppendText("Among the papers in his cabin is a fragment of a map showing the "
                                                 "location of his secret hideout, deep in indian territory.\n");
                            WordWrapToThreeLines(s_missionDuelTextWidth);
                            options.text1 = g_strBuffer;
                            options.villain = MT_DefeatMontalban;
                            options.bVictoryScene = true;
                            break;
                    }
                    strcpy(g_strBuffer, villainName);
                    LeaveSailingScreen(false);
                    DuelOutcome outcome;
                    DuelOutcome result = *Duel(DST_ShipDeck1, &outcome, enemyCrew == -1 ? -1 : g_ships[0].crewCount,
                                               s_missionDuelPlayerLevel, enemyCrew, DUEL_VILLAIN_LEVEL, NAT_Spanish,
                                               (eVillain)g_villainQuests[outcomeMission.villainQuestIndex].villain,
                                               shipIndex, 0, &options);
                    if (enemyCrew != -1) {
                        int crewBefore = g_ships[0].crewCount;
                        g_ships[0].crewCount = (short)result.playerCrew;
                        int lost = crewBefore - result.playerCrew;
                        g_player.crew -= lost / (((g_player.specialists & SP_Surgeon) != 0) + 1);
                    }
                    if (result.wonLost != DO_Won) {
                        g_player.morale--;
                        if (g_player.nShips <= 1) {
                            g_textFormatter.SetText("You manage to swim to a deserted island. Many months pass before you "
                                              "are rescued by a passing ship.\n");
                            g_textFormatter.AppendText("The men elect you as captain.\n");
                            WordWrapToThreeLines(s_missionMessageWidth);
                            ReturnToSailingScreen(false);
                            StartLandSounds(true);
                            MaroonOnDesertIsland(-1);
                            g_gameFlags |= GF_LostShipBattle;
                            StartSeaSounds(true);
                            return;
                        }
                        RemoveShipFromFleet(0);
                        g_player.morale--;
                        UpdateCrewAndCargoAllocation(0, 1);
                        g_gameFlags |= GF_LostShipBattle;
                        ReturnToSailingScreen(false);
                        return;
                    }
                    if (outcomeMission.detailedType == MT_DefeatRaymondo) {
                        ReturnToSailingScreen(false);
                        GiveMapPiece(MQ_LostRelative, destinationStats.xPosLo, destinationStats.yPosLo, MAP_PIECE_GIVE,
                                     true);
                    }
                    if (outcomeMission.detailedType == MT_DefeatMendoza) {
                        int daughterCity = outcomeMission.city;
                        g_textFormatter.SetText("The governor's daughter is held hostage in the forecastle. ");
#ifdef PIRATES_BUGFIX
                        // The daughter's words follow the line above, as in the tavern; SetText dropped it.
                        g_textFormatter.AppendText("'Oh dear @RANK @PCNAME, I dreamt every night that you would come to "
                                             "rescue me! ",
                                             (unsigned char)g_player.promotions[g_cityStats[daughterCity].nation],
                                             g_playerName);
#else
                        g_textFormatter.SetText("'Oh dear @RANK @PCNAME, I dreamt every night that you would come to "
                                          "rescue me! ",
                                          (unsigned char)g_player.promotions[g_cityStats[daughterCity].nation],
                                          g_playerName);
#endif
                        g_textFormatter.AppendText("Let us return to my father in @CITYNAME and speak of our future "
                                             "together.'\n",
                                             g_cityNames[daughterCity]);
                        WordWrapToThreeLines(s_missionMessageWidth);
                        PlayFoundPersonAnimationAndUpdateState(LR_Daughter, daughterCity, false);
                        g_cities[outcomeMission.city].romanceProgress++;
                        ReturnToSailingScreen(false);
                    }
                    if (outcomeMission.detailedType == MT_DefeatMontalban) {
                        ReturnToSailingScreen(false);
                        GiveMapPiece(MQ_MontalbansHideout, destinationStats.xPosLo, destinationStats.yPosLo,
                                     MAP_PIECE_GIVE, true);
                    }
#ifdef PIRATES_DC
                    // arg2: which evil foreigner (the log names him)
                    AddLogEvent(LE_PlayerCapturedVillain, outcomeMission.detailedType, DcVillainLogId(missionIndex), 0);
#else
                    AddLogEvent(LE_PlayerCapturedVillain, outcomeMission.detailedType, 0, 0);
#endif
                    g_strBuffer[0] = '\0';
                    break;
                }
                case MT_NationAttacksIndians:
                    if (missionStatus == MS_ShipDestroyed || missionStatus == MS_ShipCaptured) {
#ifdef PIRATES_DC
                        if (IsDcEnabled(DC_VillageBombard) && missionShip.nation == NAT_Indian) {
                            g_textFormatter.SetText("The settlers of @CITYNAME have been saved from attack. Your good deed "
                                              "will not go unrewarded.\n",
                                              g_cityNames[city]);
                        } else
#endif
                        g_textFormatter.SetText("The Indians of @CITYNAME have been saved from attack. Your good deed will "
                                          "not go unrewarded.\n",
                                          g_cityNames[city]);
                        g_cityStats[city].flags =
                            (eCityFlags)(g_cityStats[city].flags | CF_FriendlyToPlayer);
                    }
#ifdef PIRATES_DC
                    // Director's Cut: the mission runs both ways (Indians drive settlers out), Venice may settle too,
                    // and a nation keeps its last town.
                    if (IsDcEnabled(DC_VillageBombard) && missionStatus == MS_ShipArrived) {
                        if (DcTownCount(g_cityStats[city].nation) <= 1) {
                            break;
                        }
                        if (missionShip.nation == NAT_Indian) {
                            g_textFormatter.SetText("The Indians have burned the settlement of @CITYNAME and returned the "
                                              "land to their people.\n",
                                              g_cityNames[city]);
                            g_cityStats[city].type = CT_IndianVillage;
                            g_cityStats[city].nation = NAT_Indian;
                            break;
                        }
                    }
                    if (missionStatus == MS_ShipArrived
                        && (missionShip.nation <= NAT_Dutch || (IsDcEnabled(DC_VillageBombard) && missionShip.nation == 7))) {
#else
                    if (missionStatus == MS_ShipArrived && missionShip.nation <= NAT_Dutch) {
#endif
                        g_textFormatter.SetText("The @NATIONALITY have destroyed the village of @CITYNAME and founded a "
                                          "settlement in its place.",
                                          missionShip.nation, g_cityNames[city]);
                        CityStats& village = g_cityStats[city];
                        village.type = CT_Settlement;
                        village.nation = (char)missionShip.nation;
                        village.wealthLevel = s_missionSettlementWealth;
                        village.populationLevel =
                            (char)(rand() % s_missionSettlementPopulationRange + s_missionSettlementPopulationMin);
                        village.treasure = rand() % s_missionSettlementTreasureRange;
                    }
                    break;
                case MT_NationAttacksTown:
                    if (missionStatus == MS_ShipArrived) {
                        if (destinationStats.garrisonLevel * 2 < g_cityStats[missionShip.startingCity].garrisonLevel &&
                            g_cities[destination].romanceProgress < RP_Kidnapped
#ifdef PIRATES_DC
                            && (!IsDcEnabled(DC_Raids) || DcTownCount(destinationStats.nation) > 1)
#endif
                            ) {
                            g_textFormatter.SetText("@NATIONALITY fleet captures the city of @CITYNAME!\n",
                                              missionShip.nation, g_cityNames[destination]);
                            destinationStats.nation = (char)missionShip.nation;
                            if (destination < MAJOR_CITIES) {
#ifdef PIRATES_DC
                                // Director's Cut: Venice keeps a crown town's type (the original made it a
                                // settlement); a captured haven, village or mission becomes a Spanish-style town.
                                if (destinationStats.nation == NAT_Venice && IsDcEnabled(DC_Venice)) {
                                    if (destinationStats.type > CT_DutchCity) {
                                        destinationStats.type = CT_SpanishCity;
                                    }
                                } else
#endif
                                destinationStats.type = (eCityType)destinationStats.nation;
                            }
                            if (g_cities[destination].playerFavor < 0) {
                                g_cities[destination].playerFavor = 0;
                            }
                            AddLogEvent(LE_NationCapturedCity, missionShip.nation, destination, 0);
                            destinationStats.flags = (eCityFlags)((destinationStats.flags & ~CF_PlayerInstalledGovernor) |
                                                                  CF_ChangedHands);
                            g_cities[destination].romanceProgress = RP_None;
                        } else {
                            g_textFormatter.SetText("@NATIONALITY attack on @CITYNAME defeated!\n", missionShip.nation,
                                              g_cityNames[destination]);
                        }
                        g_cities[destination].angerAtPlayer += s_missionInvasionAnger;
                    }
                    break;
                case MT_PiratesAttackTown:
                    if (missionStatus == MS_ShipArrived) {
                        if (rand1(destinationStats.garrisonLevel) <= s_missionRaidSucceeds) {
                            g_textFormatter.SetText("Pirates attack the city of @CITYNAME! Mountains of gold and jewels "
                                              "plundered.\n",
                                              g_cityNames[destination]);
                            destinationStats.wealthLevel -= destinationStats.wealthLevel / 2;
                        } else {
                            g_textFormatter.SetText("Pirate attack on the city of @CITYNAME defeated by local militia.\n",
                                              g_cityNames[destination]);
                            destinationStats.garrisonLevel -= destinationStats.garrisonLevel / 2;
                        }
                        g_cities[destination].angerAtPlayer += s_missionPirateRaidAnger;
                        AddLogEvent(LE_PiratesAttackedCity, destination, 0, 0);
                    } else if (missionStatus == MS_ShipDestroyed || missionStatus == MS_ShipCaptured) {
                        AddCityFavorAndUpdateLog(destination, 1);
                    }
                    break;
                case MT_IndiansAttackTown:
                    if (missionStatus == MS_ShipArrived) {
                        if (rand1(destinationStats.garrisonLevel) <= s_missionRaidSucceeds) {
                            g_textFormatter.SetText("Indians attack the city of @CITYNAME! Colonists flee for their lives.\n",
                                              g_cityNames[destination]);
                            destinationStats.populationLevel -= destinationStats.populationLevel >> 1;
                        } else {
                            g_textFormatter.SetText("Indian raid on the city of @CITYNAME defeated by local militia.\n",
                                              g_cityNames[destination]);
                            destinationStats.garrisonLevel -= destinationStats.garrisonLevel / 2;
                        }
                        g_cities[destination].angerAtPlayer += s_missionIndianRaidAnger;
                        AddLogEvent(LE_IndiansAttackedCity, destination, 0, 0);
                    } else if (missionStatus == MS_ShipDestroyed || missionStatus == MS_ShipCaptured) {
                        AddCityFavorAndUpdateLog(destination, 1);
                        CityStats& start = g_cityStats[missionShip.startingCity];
                        start.flags = (eCityFlags)(start.flags & ~CF_FriendlyToPlayer);
                    }
                    break;
            }
            if (destination != -1) {
                SetGoodPrices(destination);
            }
            if (g_strBuffer[0] != '\0' &&
                GetRoughDistanceFromComponents(destinationStats.yPosLo - g_playerYPosLo,
                                               destinationStats.xPosLo - g_playerXPosLo) < s_missionNewsDistance) {
                QueuePlaySound2D(S2D_Generic_PriceUp, -1, -1, -1, NULL, -1.0f, -1);
                ShowTransientPopupMessage();
            }
        }
    }
    if (city != -1) {
        if (g_cities[city].escortOrAttackMission == missionIndex) {
            g_cities[city].escortOrAttackMission = 0;
        }
        if (g_cities[city].unusedMission == missionIndex) {
            g_cities[city].unusedMission = 0;
        }
    }
    for (int i = 0; i < MAJOR_CITIES; ++i) {
        if (g_cities[i].criminalMission == missionIndex) {
            g_cities[i].criminalMission = -1;
        }
        if (g_cities[i].escortOrAttackMission == missionIndex) {
            g_cities[i].escortOrAttackMission = -1;
        }
    }
    if (outcomeMission.ship != -1) {
        if (g_ships[outcomeMission.ship].missionIndex == missionIndex) {
            g_ships[outcomeMission.ship].missionIndex = 0;
        }
        if (missionStatus == MS_Canceled) {
            EndShipGroupMission(outcomeMission.ship, MS_Canceled);
        }
    }
    if (outcomeMission.villainQuestIndex > 0) {
        g_villainQuests[outcomeMission.villainQuestIndex].type = VQ_None;
    }
    outcomeMission.basicType = BMT_Invalid;
}
