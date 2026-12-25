#include "dc/DcWorld.h"
#ifdef PIRATES_DC

#include <stdlib.h>
#include <string.h>

#include "game/CityQueries.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/GameTypes.h"
#include "game/ShipSpawn.h"
#include "quest/DeliveryMissions.h"
#include "sailing/ShipNavigation.h"

// ---- Fields the mod keeps in the delivery table's reserved bytes (saved; the 2004 mod uses the same ones) ----
// Entry 0 holds the Silver train (type LE_SilverTrainInCity, ship 0x7FFF so nothing else touches it) and two
// counters; a plague entry keeps its grace months; a planned minor-town raid (type DC_PlannedRaid) its months and port.
enum {
    DC_FirstMinorCity = 47,     // 44 Bermuda (the mod's major), 45/46 the hidden 'Europe' points
    DC_SilverTrainCity0 = 22,   // Nombre de Dios, Panama, Puerto Bello
    DC_Panama = 23,
};
static short& Reserved(DeliveryMission& d, int offset)  // offset as in the record: 6, 8 or 10
{
    return *reinterpret_cast<short*>(d.reserved06 + offset - 6);
}
static short& PlagueGrace(DeliveryMission& d) { return Reserved(d, 6); }
static short& SilverMonths() { return Reserved(g_deliveryMissions[0], 6); }
static short& TopPirateRaidCounter() { return Reserved(g_deliveryMissions[0], 8); }
static short& MinorRaidCounter() { return Reserved(g_deliveryMissions[0], 10); }

// Months each raider has been out, by ship index (not saved: after a load a raid can last at most 8 more months).
static unsigned char s_raidAge[SHIP_COUNT];

static bool IsEuropean(int nation) { return (nation >= NAT_Spanish && nation <= NAT_Dutch) || nation == 7; }
static int Manhattan(int x0, int y0, int x1, int y1) { return abs(x0 - x1) + abs(y0 - y1); }
static bool AtWar(int nation, int other) { return g_warPeace[nation * 8 + other] == WP_War; }
static bool Exists(int city)
{
    return !(g_cityStats[city].flags & CF_Invisible) && g_cityStats[city].xPosLo > 0;
}
static int ShipCellX(const Ship& s) { return s.xPosHi / HI_PER_LO; }
static int ShipCellY(const Ship& s) { return s.yPosHi / HI_PER_LO; }
static void AddWealth(int city, int amount)
{
    int w = g_cityStats[city].wealthLevel + amount;
    g_cityStats[city].wealthLevel = w > 199 ? 199 : (w < 0 ? 0 : w);  // the map label crashes above 199
}
static void SetGarrison(int city, int levels)
{
    g_cityStats[city].garrisonLevel = (char)(levels > CITY_BYTE_GARRISON_MAX ? CITY_BYTE_GARRISON_MAX : (levels < 0 ? 0 : levels));
}

int DcTownCount(int nation)
{
    int n = 0;
    for (int i = 0; i < CITY_COUNT; i++) {
        if (Exists(i) && g_cityStats[i].nation == nation) {
            n++;
        }
    }
    return n;
}

bool DcIsTopPirateHaven(int city)
{
    for (int e = 1; e < TOP_PIRATE_COUNT; e++) {
        const TopPirate& p = g_topPirates[e];
        if (p.goldPlundered != 0 && !(p.flags & 0x6c) && p.baseCity == city) {
            return true;
        }
    }
    return false;
}

bool DcRaidWins(Ship& raider, int city)
{
    int defenders = g_cityStats[city].garrisonLevel * 20 / 2;
    int crewLevels = raider.crewCount / 40;
    if (raider.crewCount > defenders) {
        SetGarrison(city, crewLevels < 1 ? 1 : crewLevels);
        return true;
    }
    SetGarrison(city, g_cityStats[city].garrisonLevel - crewLevels);
    return false;
}

bool DcPlagueWaiting(int deliveryIndex)
{
    DeliveryMission& d = g_deliveryMissions[deliveryIndex];
    return d.type == MT_DeliverMedicineMan && PlagueGrace(d) > 0;
}

// ---- Plague, Silver train, gold (the mod's world_events section) ----
static void NewPlague()
{
    if (rand() % 24 != 0) {
        return;
    }
    DeliveryMission* slot = NULL;
    for (int i = 1; i < DELIVERY_MISSION_COUNT; i++) {
        if (g_deliveryMissions[i].type == MT_DeliverMedicineMan) {
            return;  // one at a time
        }
        if (g_deliveryMissions[i].type <= 0 && slot == NULL) {
            slot = &g_deliveryMissions[i];
        }
    }
    if (slot == NULL) {
        return;
    }
    for (int tries = 20; tries != 0; tries--) {
        int city = rand() % MAJOR_CITIES;
        const CityStats& c = g_cityStats[city];
        if (IsEuropean(c.nation) && !(c.flags & (CF_Invisible | CF_NoHarbour)) && c.populationLevel >= 4) {
            slot->type = MT_DeliverMedicineMan;
            slot->targetCity = (short)city;
            slot->ship = -1;
            PlagueGrace(*slot) = (short)(4 + rand() % 3);
            AddLogEvent(DC_LE_FeverReported, city, 0, 0);
            return;
        }
    }
}

static void SilverTrain()
{
    DeliveryMission& d = g_deliveryMissions[0];
    if (d.type != LE_SilverTrainInCity) {
        d.type = LE_SilverTrainInCity;
        d.targetCity = -1;
        d.ship = DC_NoShip;
        SilverMonths() = 0;
    }
    if (d.targetCity >= 0) {
        if (g_cityStats[d.targetCity].nation != NAT_Spanish || --SilverMonths() <= 0) {
            d.targetCity = -1;
        }
        return;
    }
    if (rand() % 5 != 0) {
        return;
    }
    static const int towns[3] = {DC_SilverTrainCity0, DC_Panama, 27};
    int city = towns[rand() % 3];
    if (g_cityStats[city].nation != NAT_Spanish || (g_cityStats[city].flags & CF_Invisible)) {
        return;
    }
    d.targetCity = (short)city;
    SilverMonths() = (short)(2 + rand() % 3);
    AddLogEvent(LE_SilverTrainInCity, city, 0, 0);
    if (g_cityStats[city].flags & CF_NoHarbour) {
        AddWealth(city, 25);  // the mule trains bring the silver overland (Panama)
    }
}

static void GoldDiscovered()
{
    if (rand() % 36 != 0) {
        return;
    }
    static const int towns[5] = {2, 42, 43, 11, 35};  // Campeche, Vera Cruz, Villa Hermosa, Gran Granada, Santa Marta
    int city = towns[rand() % 5];
    if (g_cityStats[city].nation == NAT_Pirate || (g_cityStats[city].flags & CF_Invisible)) {
        return;
    }
    AddWealth(city, 50);
    AddCityPopulation(g_cityStats[city], 3);
    AddLogEvent(LE_GoldDiscoveredInCity, city, 0, 0);
}

static void PlagueTick()
{
    for (int i = 1; i < DELIVERY_MISSION_COUNT; i++) {
        if (g_deliveryMissions[i].type == MT_DeliverMedicineMan && PlagueGrace(g_deliveryMissions[i]) > 0) {
            PlagueGrace(g_deliveryMissions[i])--;
        }
    }
}

// ---- Minor towns take the kind of their owner (a capture changes only the owner) ----
static void FixMinorTownTypes()
{
    for (int i = DC_FirstMinorCity; i < CITY_COUNT; i++) {
        CityStats& c = g_cityStats[i];
        if ((c.flags & (CF_Invisible | CF_NoHarbour)) || c.type < CT_PirateHaven || c.type > CT_Settlement) {
            continue;
        }
        int want = (c.nation >= NAT_Pirate && c.nation <= NAT_Jesuit) ? c.nation : CT_Settlement;
        c.type = (eCityType)want;
    }
}

// ---- A living top pirate whose ship is gone gets a new one at his haven ----
static void RebuildTopPirateShips()
{
    for (int e = 1; e < TOP_PIRATE_COUNT; e++) {
        TopPirate& p = g_topPirates[e];
        if (p.goldPlundered == 0 || (p.flags & 0x6c)) {
            continue;  // defeated: the player's victories set the plunder to 0
        }
        int si = p.shipIndex;
        if (si > 0 && g_ships[si].type != ST_None && g_ships[si].stock.topPirate.topPirateOwner == e) {
            continue;
        }
        p.shipIndex = 0;  // (his villain quest, TPF_HasVillainQuest, stays: clearing it made the tavern start another)
        int ship = CreateVillainShip(p.baseCity, p.shipType);
        if (ship == -1) {
            continue;
        }
        Ship& s = g_ships[ship];
        p.shipIndex = (short)ship;
        s.nameIndex = (short)e;
        s.stock.topPirate.topPirateOwner = (short)e;
        s.stock.normal.gold = (short)(p.goldPlundered / 10 + 50);
        s.flags = (eShipFlags)(s.flags | SF_HasTopPirate | SF_Persistent);
    }
}

// ---- Inland towns (no harbour, so no ship ever reaches them): rare overland events ----
static void InlandEvents()
{
    for (int i = 0; i < MAJOR_CITIES; i++) {
        CityStats& c = g_cityStats[i];
        if (!(c.flags & CF_NoHarbour) || (c.flags & CF_Invisible) || rand() % 24 != 0) {
            continue;
        }
        int log = -1;
        switch (rand() % 6) {
        case 0:
            SetGarrison(i, c.garrisonLevel + 5);
            log = DC_LE_TroopColumn;
            break;
        case 1:
            AddCityPopulation(c, 5);
            log = DC_LE_SettlersOverland;
            break;
        case 2:
            AddWealth(i, (200 - c.wealthLevel) >> 2);
            log = DC_LE_GovernorOverland;
            break;
        case 3:
            c.wealthLevel -= c.wealthLevel / 5;
            c.populationLevel -= c.populationLevel / 10;
            log = DC_LE_Bandits;
            break;
        case 4:
            if (i == DC_Panama) {
                break;  // the Silver train is Panama's caravan
            }
            AddWealth(i, 25);
            log = DC_LE_TradeCaravan;
            break;
        default:
            SetGarrison(i, c.garrisonLevel - c.garrisonLevel / 4);
            log = LE_IndiansAttackedCity;
            break;
        }
        if (log != -1) {
            AddLogEvent((char)log, i, 0, 0);
        }
    }
}

// ---- Raids: their end, arrival and the two kinds (top pirates on major towns, nations on minor towns) ----
void DcEndRaid(int shipIndex)
{
    Ship& s = g_ships[shipIndex];
    s.career = CAR_Privateer;
    s.flags = (eShipFlags)(s.flags & ~(SF_TippedOff | SF_EnteringPort | SF_Docked));
    if (s.flags & SF_HasTopPirate) {
        short haven = g_topPirates[s.stock.topPirate.topPirateOwner].baseCity;
        s.startingCity = haven;
        s.destinationCity = haven;
    } else {
        s.destinationCity = s.startingCity;
    }
}

// The raider reached its target (or the target changed sides): resolve and end the raid. False if still sailing.
static bool RaidArrives(int shipIndex)
{
    Ship& s = g_ships[shipIndex];
    int city = s.destinationCity;
    if (city < 0 || city >= CITY_COUNT) {
        return false;
    }
    CityStats& c = g_cityStats[city];
    if (Manhattan(ShipCellX(s), ShipCellY(s), c.xPosLo, c.yPosLo) > 4) {
        return false;
    }
    if (AtWar(s.nation, c.nation)) {
        if (s.flags & SF_HasTopPirate) {
            int third = c.wealthLevel / 3;
            c.wealthLevel -= third;
            g_topPirates[s.stock.topPirate.topPirateOwner].goldPlundered += third * 50;
            SetGarrison(city, c.garrisonLevel - c.garrisonLevel / 4);
            AddLogEvent(LE_PiratesAttackedCity, city, 0, 0);
        } else if (city >= DC_FirstMinorCity && c.type >= CT_PirateHaven && c.type <= CT_Settlement
                   && !DcIsTopPirateHaven(city) && DcTownCount(c.nation) > 1 && DcRaidWins(s, city)) {
            c.nation = (char)s.nation;
            c.type = (s.nation >= NAT_Pirate && s.nation <= NAT_Jesuit) ? (eCityType)s.nation : CT_Settlement;
            c.flags = (eCityFlags)((c.flags & ~0x80000) | CF_ChangedHands);
            g_cities[city].romanceProgress = 0;
            AddLogEvent(LE_NationCapturedSettlement, s.nation, city, 0);
        }
    }
    DcEndRaid(shipIndex);
    return true;
}

static int s_townCount[8];
static int s_townCountMax;

static int NearestEnemyMinorTown(int port, int nation)
{
    int best = -1;
    int bestDistance = 161;
    const CityStats& p = g_cityStats[port];
    for (int i = DC_FirstMinorCity; i < CITY_COUNT; i++) {
        const CityStats& c = g_cityStats[i];
        if ((c.flags & (CF_Invisible | CF_NoHarbour)) || c.xPosLo <= 0 || c.type < CT_PirateHaven
            || c.type > CT_Settlement || c.nation == nation || c.nation > 7 || !AtWar(nation, c.nation)
            || DcIsTopPirateHaven(i) || DcTownCount(c.nation) <= 1) {
            continue;
        }
        int d = Manhattan(c.xPosLo, c.yPosLo, p.xPosLo, p.yPosLo);
        if (d < bestDistance) {
            bestDistance = d;
            best = i;
        }
    }
    return best;
}

static void LaunchMinorRaid(int port, int target)
{
    int nation = g_cityStats[port].nation;
    eShipType type = (eShipType)6;  // frigate
    if (nation == NAT_Pirate) {
        type = (eShipType)11;
    } else if (nation == NAT_Indian) {
        type = (eShipType)0;  // war canoe
    } else if (nation == NAT_Jesuit) {
        type = (eShipType)7;  // fast galleon
    }
    int ship = SpawnShip(port, type);
    if (ship == -1) {
        return;
    }
    Ship& s = g_ships[ship];
    s.destinationCity = (short)target;
    s.flags = (eShipFlags)(s.flags | SF_TippedOff);
    s.career = CAR_Raider;
    s.maneuverability = 2;
    s.startingCity = (short)GetCityNearShip(ship);
    s_raidAge[ship] = 0;
}

// Once a year a raid on a minor town is planned (bigger nations more often, the nearest enemy town first), told in
// the log, and launched two or three months later if it still makes sense.
static void MinorTownRaids()
{
    for (int i = 1; i < DELIVERY_MISSION_COUNT; i++) {
        DeliveryMission& d = g_deliveryMissions[i];
        if (d.type != DC_PlannedRaid || --Reserved(d, 6) > 0) {
            continue;
        }
        d.type = -1;
        int port = Reserved(d, 8);
        int target = d.targetCity;
        int nation = g_cityStats[port].nation;
        const CityStats& c = g_cityStats[target];
        if (nation < 0 || nation > 7 || c.nation == nation || c.nation > 7 || !AtWar(nation, c.nation)
            || DcIsTopPirateHaven(target) || DcTownCount(c.nation) <= 1) {
            continue;
        }
        LaunchMinorRaid(port, target);
    }
    short months = MinorRaidCounter();
    if (months < 0) {
        months = 0;
    }
    MinorRaidCounter() = ++months;
    if (months < 12) {
        return;
    }
    MinorRaidCounter() = 0;
    DeliveryMission* slot = NULL;
    for (int i = 1; i < DELIVERY_MISSION_COUNT; i++) {
        if (g_deliveryMissions[i].type == DC_PlannedRaid) {
            return;  // one pending at a time
        }
        if (g_deliveryMissions[i].type <= 0 && slot == NULL) {
            slot = &g_deliveryMissions[i];
        }
    }
    if (slot == NULL) {
        return;
    }
    memset(s_townCount, 0, sizeof(s_townCount));
    s_townCountMax = 0;
    for (int i = 0; i < CITY_COUNT; i++) {
        const CityStats& c = g_cityStats[i];
        if ((c.flags & (CF_Invisible | CF_NoHarbour)) || c.xPosLo <= 0 || c.nation < 0 || c.nation > 7) {
            continue;
        }
        if (++s_townCount[c.nation] > s_townCountMax) {
            s_townCountMax = s_townCount[c.nation];
        }
    }
    for (int tries = 60; tries != 0; tries--) {
        int port = rand() % CITY_COUNT;
        const CityStats& p = g_cityStats[port];
        if ((p.flags & (CF_Invisible | CF_NoHarbour)) || p.xPosLo <= 0 || p.nation < 0 || p.nation > 7) {
            continue;
        }
        if (rand() % s_townCountMax >= s_townCount[p.nation]) {
            continue;  // with the port pick itself: the chance grows with the square of the nation's size
        }
        int target = NearestEnemyMinorTown(port, p.nation);
        if (target == -1) {
            continue;
        }
        slot->type = DC_PlannedRaid;
        slot->targetCity = (short)target;
        slot->ship = DC_NoShip;
        Reserved(*slot, 6) = (short)(2 + rand() % 2);
        Reserved(*slot, 8) = (short)port;
        AddLogEvent(DC_LE_RaidersGather, target, p.nation, 0);
        return;
    }
}

// Every raider ages a month; one that arrived is resolved, one out for 8 months gives up. Every 10th month without a
// top-pirate raid, a top pirate sets out for the richest crown town at war with the pirates, far enough away to be
// intercepted.
static void Raids(bool topPirates)
{
    int activeTopPirateRaids = 0;
    for (int i = FLEET_SIZE; i < SHIP_COUNT; i++) {
        Ship& s = g_ships[i];
        if (s.type == ST_None || !(s.flags & SF_TippedOff) || s.career != CAR_Raider) {
            continue;
        }
        s_raidAge[i]++;
        if (RaidArrives(i)) {
            continue;
        }
        if (s_raidAge[i] >= 8) {
            DcEndRaid(i);
        } else if (s.flags & SF_HasTopPirate) {
            activeTopPirateRaids++;
        }
    }
    if (!topPirates || activeTopPirateRaids != 0) {
        return;
    }
    short months = TopPirateRaidCounter();
    if (months < 0) {
        months = 0;
    }
    TopPirateRaidCounter() = ++months;
    if (months < 10) {
        return;
    }
    TopPirateRaidCounter() = 0;
    int pick = rand();
    for (int tries = 248; tries != 0; tries--, pick++) {
        int i = pick & 0xff;
        Ship& s = g_ships[i];
        if (i < FLEET_SIZE || s.type == ST_None || !(s.flags & SF_HasTopPirate) || s.career == CAR_Raider) {
            continue;
        }
        int x = ShipCellX(s);
        int y = ShipCellY(s);
        int target = -1;
        int richest = 0;
        for (int t = 0; t < MAJOR_CITIES; t++) {
            const CityStats& c = g_cityStats[t];
            if ((c.flags & (CF_Invisible | CF_NoHarbour)) || !IsEuropean(c.nation) || !AtWar(NAT_Pirate, c.nation)
                || Manhattan(c.xPosLo, c.yPosLo, x, y) < 120 || c.wealthLevel <= richest) {
                continue;
            }
            richest = c.wealthLevel;
            target = t;
        }
        if (target == -1) {
            return;
        }
        s.destinationCity = (short)target;
        s.career = CAR_Raider;
        s.flags = (eShipFlags)((s.flags | SF_TippedOff) & ~(SF_ReturningHome | SF_EnteringPort | SF_Docked));
        s_raidAge[i] = 0;
        AddLogEvent(DC_LE_TopPirateRaids, s.stock.topPirate.topPirateOwner, target, 0);
        return;
    }
}

eShipType DcInvasionShip(int nation)
{
    switch (nation) {
    case NAT_Spanish:
        return ST_WarGalleon;
    case 7:
        // Venice invades with her own warship (DC_Galleass); the 2004 patch gave her the War Galleon's.
        return IsDcEnabled(DC_Galleass) ? ST_Galleass : ST_WarGalleon;
    case NAT_Jesuit:
        return ST_FastGalleon;
    case NAT_Indian: {
        int majors = 0;
        for (int i = 0; i < MAJOR_CITIES; i++) {
            if (!(g_cityStats[i].flags & CF_Invisible) && g_cityStats[i].nation == NAT_Indian) {
                majors++;
            }
        }
        return majors > 3 ? ST_Frigate : ST_OceanBarque;
    }
    default:
        return ST_Frigate;
    }
}

int DcSilverTrainSack(int city)
{
    DeliveryMission& d = g_deliveryMissions[0];
    if (!IsDcEnabled(DC_WorldEvents) || d.type != LE_SilverTrainInCity || d.targetCity != city) {
        return 0;
    }
    d.targetCity = -1;
    int bonus = 15000 + rand() % 15001;
    return bonus - bonus % 100;
}

int DcSendMedicineManFrom(int village, DeliveryMission& plague, bool escorted)
{
    int mission = SpawnDeliveryMission(village, plague.targetCity, ST_WarCanoe, NAT_Pirate, MT_DeliverMedicineMan);
    if (mission <= 0) {
        return -1;
    }
    g_missions[mission].city = plague.targetCity;
    plague.ship = (short)g_missions[mission].ship;
    if (escorted && plague.ship > 0) {
        g_ships[plague.ship].flags = (eShipFlags)(g_ships[plague.ship].flags | SF_FollowingPlayer);
    }
    return mission;
}

void DcSendMedicineMan(DeliveryMission& plague)
{
    if (!IsDcEnabled(DC_WorldEvents) || plague.ship != -1) {
        return;
    }
    const CityStats& town = g_cityStats[plague.targetCity];
    int village = GetClosestCityEx(town.xPosLo, town.yPosLo, 1 << NAT_Indian, ANY_DISTANCE, ANY_CITY_TYPE,
                                   CF_Invisible | CF_Inland);
    if (village != -1) {
        DcSendMedicineManFrom(village, plague, false);
    }
}

int DcPlagueNearVillage(int village)
{
    if (!IsDcEnabled(DC_WorldEvents)) {
        return -1;
    }
    const CityStats& v = g_cityStats[village];
    for (int i = 1; i < DELIVERY_MISSION_COUNT; i++) {
        const DeliveryMission& d = g_deliveryMissions[i];
        if (d.type == MT_DeliverMedicineMan && d.ship == -1
            && Manhattan(g_cityStats[d.targetCity].xPosLo, g_cityStats[d.targetCity].yPosLo, v.xPosLo, v.yPosLo) < 160) {
            return i;
        }
    }
    return -1;
}

bool DcTopPirateAway(int pirate)
{
    if (!IsDcEnabled(DC_FamousPirates)) {
        return false;
    }
    const TopPirate& p = g_topPirates[pirate];
    int si = p.shipIndex;
    if (si <= 0 || g_ships[si].type == ST_None || g_ships[si].stock.topPirate.topPirateOwner != pirate) {
        return false;
    }
    const Ship& s = g_ships[si];
    if (s.flags & SF_TippedOff) {
        return true;
    }
    const CityStats& haven = g_cityStats[p.baseCity];
    return Manhattan(ShipCellX(s), ShipCellY(s), haven.xPosLo, haven.yPosLo) > 8;
}

bool DcCaptureAllowed(Ship& raider, int city)
{
    if (!IsDcEnabled(DC_Raids)) {
        return true;
    }
    return DcTownCount(g_cityStats[city].nation) > 1 && !DcIsTopPirateHaven(city) && DcRaidWins(raider, city);
}

void DcTopPirateSack(int shipIndex, int city)
{
    Ship& s = g_ships[shipIndex];
    CityStats& c = g_cityStats[city];
    int third = c.wealthLevel / 3;
    c.wealthLevel -= third;
    g_topPirates[s.stock.topPirate.topPirateOwner].goldPlundered += third * 50;
    AddLogEvent(LE_PiratesAttackedCity, city, 0, 0);
    DcEndRaid(shipIndex);
}

// Ships a mission sent from a town to itself (the port's first versions could): docked outside their own port for
// good. They arrive, so the mission resolves as it would have.
static void EndSelfBoundShips()
{
    for (int i = FLEET_SIZE; i < SHIP_COUNT; i++) {
        Ship& s = g_ships[i];
        // Docked only: a damaged raider sent to the nearest port can have start == destination while it sails.
        if (s.type != ST_None && s.missionIndex > 0 && s.startingCity == s.destinationCity && (s.flags & SF_Docked)
            && !(s.flags & (SF_Persistent | SF_HasTopPirate | SF_HasVillain))) {
            EndShipGroupMission(i, MS_ShipArrived);
        }
    }
}

void DcMonthly()
{
    if (IsDcEnabled(DC_AllOwners)) {
        EndSelfBoundShips();
    }
    if (IsDcEnabled(DC_WorldEvents)) {
        NewPlague();
        SilverTrain();
        GoldDiscovered();
        PlagueTick();
        InlandEvents();
    }
    if (IsDcEnabled(DC_Raids)) {
        FixMinorTownTypes();
        MinorTownRaids();
    }
    if (IsDcEnabled(DC_FamousPirates)) {
        RebuildTopPirateShips();
    }
    if (IsDcEnabled(DC_FamousPirates) || IsDcEnabled(DC_Raids)) {
        Raids(IsDcEnabled(DC_FamousPirates));
    }
}
#endif

// ---- Bermuda: a major Pirate town in slot 44 (the original's 'Florida Chan.' dummy; 2004 'bermuda') ----

static const int s_bermudaX = 389;
static const int s_bermudaY = 282;

bool DcHasBermuda()
{
    return IsDcEnabled(DC_Bermuda) && g_cityStats[DC_BERMUDA].xPosLo == s_bermudaX
           && g_cityStats[DC_BERMUDA].yPosLo == s_bermudaY && g_cityStats[DC_BERMUDA].eras != 0;
}

int DcMajorCityCount()
{
    return DcHasBermuda() ? DC_MAJOR_CITY_SLOTS : MAJOR_CITY_COUNT;
}

int DcHideoutCity()
{
    return IsDcEnabled(DC_Bermuda) ? C_Europe2 : C_FloridaChannel;
}

void DcSetUpBermuda()
{
    if (!IsDcEnabled(DC_Bermuda)) {
        return;
    }
    CityStats& stats = g_cityStats[DC_BERMUDA];
    stats.xPosLo = s_bermudaX;
    stats.yPosLo = s_bermudaY;
    stats.flags = CF_HasPort;
    stats.nation = NAT_Pirate;
    stats.populationLevel = 30;  // 6,000 people
    stats.garrisonLevel = 20;    // 400 soldiers
    stats.treasure = 20;
    stats.wealthLevel = 120;
    stats.type = CT_PirateHaven;
    stats.eras = 0x11111111;     // every era
    // The sailing map's model and label (saved with the game; the original file has no entry): drawn a little south
    // of the cell, facing south (the open sea); the position rounds to the logical cell (389, 282).
    CityLocation& location = g_cityLocations[DC_BERMUDA];
    location.xPosMed = 389400;
    location.yPosMed = 281600;
    location.pierHeading = 0x70000000;
    location.fortHeading = 0;
}

void DcNameBermuda()
{
    if (DcHasBermuda()) {
        g_cityNames[DC_BERMUDA].text = "Bermuda";
        g_cityNames[DC_BERMUDA].gender = 0;
        g_cityNames[DC_BERMUDA].plural = 0;
    }
}

void DcArtifactFavor(int item)
{
    if (IsDcEnabled(DC_AllOwners) && (item == IT_IndianArtifact || item == IT_JesuitArtifact)) {
        g_player.favorWithNations[NAT_Indian] += 2;
        g_player.favorWithNations[NAT_Jesuit] += 2;
    }
}

bool g_dcBoardingPlatformDuel;

int DcNearestOwnMinorTown(int xPosLo, int yPosLo, int nation, int unwantedFlags)
{
    int best = -1;
    int bestDistance = 0x7fffffff;
    for (int i = MAJOR_CITIES; i < CITY_COUNT; i++) {
        const CityStats& c = g_cityStats[i];
        if (c.nation != nation || c.type != nation || (c.flags & unwantedFlags)) {
            continue;
        }
        int distance = GetRoughDistanceFromComponents(c.xPosLo - xPosLo, c.yPosLo - yPosLo);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = i;
        }
    }
    return best;
}

void DcOwnerSupply(int target, int* start, eShipType* type)
{
    const CityStats& t = g_cityStats[target];
    if (!IsDcEnabled(DC_AllOwners) || t.nation < NAT_Pirate || t.nation > NAT_Jesuit) {
        return;
    }
    int own = DcNearestOwnMinorTown(t.xPosLo, t.yPosLo, t.nation, CF_Invisible | CF_Inland);
    if (own != -1 && own != target) {
        *start = own;
    }
    *type = t.nation == NAT_Pirate ? ST_Brigantine : t.nation == NAT_Indian ? ST_WarCanoe : ST_MailRunner;
}
