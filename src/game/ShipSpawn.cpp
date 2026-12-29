#include "game/ShipSpawn.h"
#include "dc/DcVenice.h"

#include <NiCamera.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "core/Angles.h"
#include "core/FileStream.h"
#include "core/String.h"
#include "game/CityEconomy.h"
#include "game/CrewAllocation.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "quest/Missions.h"
#include "render/GameCamera.h"
#include "render/HudDraw.h"
#include "render/Renderer.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/Sky.h"
#include "sailing/ShipNavigation.h"
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif

static __forceinline void AddShipFlags(int shipIndex, eShipFlags flags)
{
    g_ships[shipIndex].flags = g_ships[shipIndex].flags | flags;
}

static __forceinline eWarPeace RelationBetween(int nation, int otherNation)
{
    return g_warPeace[nation * NATION_SLOTS + otherNation];
}

static __forceinline int ClampToFleetNation(int nation)
{
    if (nation < 0) {
        return 0;
    }
    if (nation > NAT_Pirate) {
        return NAT_Pirate;
    }
    return nation;
}

// The ship's stock as an array indexed by eGoodType.
static __forceinline short& ShipCargo(Ship& s, int good)
{
    return (&s.stock.normal.gold)[good];
}

static __forceinline const ShipType& ShipTypeOf(int shipIndex)
{
    return g_shipTypes[g_ships[shipIndex].type];
}

static __forceinline int FindFreeShip()
{
    for (int i = FLEET_SIZE; i < SHIP_COUNT; i++) {
        if (g_ships[i].type == ST_None) {
            return i;
        }
    }
    return -1;
}

void DrawHudTextLeft(const char* text, int x, int y, int colour, FFont* font)
{
    DrawHudText(font, text, x, y, g_hudTextSize, colour, HUD_ALIGN_LEFT, -1, 0);
}

void SetCameraNearFar(NiCamera* camera, float nearPlane, float farPlane)
{
    NiFrustum frustum = camera->GetViewFrustum();
    if (frustum.m_fFar != farPlane || frustum.m_fNear != nearPlane) {
        SetCameraClipPlanes(camera, nearPlane, farPlane);
        UpdateFogShaderConstants();
    }
}

void GetCameraNearFar(NiCamera* camera, float* nearPlane, float* farPlane)
{
    NiFrustum frustum = camera->GetViewFrustum();
    *farPlane = frustum.m_fFar;
    *nearPlane = frustum.m_fNear;
}

SceneModel* DrawHudModelSized(SceneModel* model, int left, int top, int size, int fullSize)
{
    return DrawSceneModelScaled(model, left, top, size * 100.0f / fullSize);
}

SceneModel* DrawHudModelAt(SceneModel* model, int left, int top, int scale)
{
    return DrawSceneModelScaled(model, left, top, (float)scale);
}

static __forceinline const NameRecord& ShipNameEntry(int shipIndex, int nation, int nameIndex)
{
    return g_shipNames[(ShipTypeOf(shipIndex).type + nation * 3) * 64 + nameIndex];
}

static __forceinline void SetTmpShipName(const NameRecord& name)
{
    g_sTmpShipName.text = name.text.m_chars;
    g_sTmpShipName.gender = name.gender;
    g_sTmpShipName.plural = name.plural;
}

// Into g_sTmpShipName. A ship without a name yet gets a random non-empty one from its nation's list for its class.
void GetShipName(int shipIndex)
{
    if (g_ships[shipIndex].type == ST_None) {
        return;
    }
    if (shipIndex < FLEET_SIZE) {
        SetTmpShipName(g_playerShipNames[shipIndex]);
        return;
    }
    GetNewShipName(shipIndex);
}

// Into g_sTmpShipName: the name the ship at shipIndex would get as a new one -- GetShipName's non-fleet path,
// stood apart. The PvP capture (game/GameState.cpp's CapturePvpShip) names the fleet slot it has just filled with
// the peer's ship class this way: GetShipName itself would hand back the slot's stale player name (the fleet
// short-circuit above), and the slot's own nameIndex starts at -1, so the pick is a fresh one.
void GetNewShipName(int shipIndex)
{
    int nation = g_ships[shipIndex].nation;
#ifdef PIRATES_DC
    // Director's Cut: Venetian ships and the Indians' (Mayan and Aztec names) have their own lists.
    const char* dcName = DcShipName(shipIndex, nation, ShipTypeOf(shipIndex).type);
    if (dcName != NULL) {
        g_sTmpShipName.text = dcName;
        g_sTmpShipName.gender = 0;
        g_sTmpShipName.plural = 0;
        return;
    }
#endif
    if (nation > NAT_Pirate) {
        nation = NAT_Spanish;
    }
    if (g_ships[shipIndex].nameIndex != -1) {
        SetTmpShipName(ShipNameEntry(shipIndex, nation, g_ships[shipIndex].nameIndex));
        return;
    }
    short pick;
    do {
        pick = (short)(rand() % 64);
        g_ships[shipIndex].nameIndex = pick;
    } while (ShipNameEntry(shipIndex, nation, pick).text.Length() == 0);
    SetTmpShipName(ShipNameEntry(shipIndex, nation, pick));
}

static __forceinline int LandCountAt(int xPosLo, int yPosLo)
{
    return (signed char)g_landCountMap[xPosLo * MAP_HEIGHT + yPosLo];
}

// The direction from the city towards the most open water around it, where its ships are launched.
int GetShipLaunchDirection(int cityIndex)
{
    if (cityIndex == C_Europe2 || cityIndex == C_Europe1) {
        return DIR_S;
    }
    signed char openness[DIR_COUNT];
    memset(openness, 15, sizeof(openness));
    int xPosLo = g_cityStats[cityIndex].xPosLo;
    int yPosLo = g_cityStats[cityIndex].yPosLo;
    int leastLand = 99;
    for (int dir = 0; dir < DIR_COUNT; dir++) {
        int land = LandCountAt(xPosLo + g_dirToXOffset[dir], yPosLo + g_dirToYOffset[dir]);
        if (land < leastLand) {
            leastLand = land;
        }
    }
    // Every neighbour with more land than the least limits the openness of the directions near it.
    for (int dir = 0; dir < DIR_COUNT; dir++) {
        if (LandCountAt(xPosLo + g_dirToXOffset[dir], yPosLo + g_dirToYOffset[dir]) > leastLand) {
            for (int step = 0, remaining = DIR_COUNT; remaining > 0; step++, remaining--) {
                int distance = remaining > 4 ? step : remaining;
                signed char& o = openness[(step + dir) & 7];
                if (o > distance) {
                    o = (signed char)distance;
                }
            }
        }
    }
    int best = -1;
    int bestDir = -1;
    for (int dir = 0; dir < DIR_COUNT; dir++) {
        if ((dir & 1) != 0 && openness[dir] > 1) {
            openness[dir]--;
        }
        if (openness[dir] > best) {
            best = openness[dir];
            bestDir = dir;
        }
    }
    if (cityIndex == C_StKitts) {
        bestDir = DIR_S;
    }
    if (best == -1) {
        return DIR_S;
    }
    return bestDir;
}

void ZeroTradeGoods(int shipIndex)
{
    g_ships[shipIndex].stock.normal.sugar = 0;
    g_ships[shipIndex].stock.normal.spice = 0;
    g_ships[shipIndex].stock.normal.goods = 0;
    g_ships[shipIndex].stock.normal.luxuries = 0;
}

// Food for the crew, then one trade good bought at the starting city, chosen by the two cities' wealth and the
// starting city's population.
void InitShipGoodsFromCities(int shipIndex)
{
    int food = rand1(g_ships[shipIndex].crewCount / 3);
    int type = g_ships[shipIndex].type;
    if (food < g_shipTypes[type].size / 2) {
        food = g_shipTypes[type].size / 2;
    }
    if (food > g_shipTypes[type].maxCargo) {
        food = g_shipTypes[type].maxCargo;
    }
    int destination = g_ships[shipIndex].destinationCity;
    int start = g_ships[shipIndex].startingCity;
    g_ships[shipIndex].stock.normal.spice = 0;
    g_ships[shipIndex].stock.normal.luxuries = 0;
    g_ships[shipIndex].stock.normal.sugar = 0;
    g_ships[shipIndex].stock.normal.goods = 0;
    g_ships[shipIndex].stock.normal.food = (short)food;
    int space = g_shipTypes[type].maxCargo - g_shipTypes[type].maxCannons - g_ships[shipIndex].stock.normal.food;
    int populous = g_cityStats[start].populationLevel > g_avgMajorCityPopulationLevel / 2;
    int cargo;
    if (g_cityStats[start].wealthLevel < g_cityStats[destination].wealthLevel) {
        cargo = populous + GT_Spice;
    } else {
        cargo = populous + GT_Luxuries;
    }
    if (cargo == -1) {
        g_ships[shipIndex].maneuverability++;
        g_ships[shipIndex].stock.normal.gold += g_ships[shipIndex].stock.normal.gold / 2;
        AddShipFlags(shipIndex, SF_NoCargo);
    } else {
        int divisor = 400;
        if (cargo == GT_Luxuries || cargo == GT_Spice) {
            divisor = 600;
        }
        short amount = (short)((g_cityStats[start].wealthLevel + 100) * space / divisor);
        ShipCargo(g_ships[shipIndex], cargo) = amount;
        space -= amount;
    }
    if (g_cities[start].goodPrices[GT_Food] < g_cities[destination].goodPrices[GT_Food]) {
        g_ships[shipIndex].stock.normal.food += (short)(space / 3);
    }
}

// Clears a free slot and places the ship off cityIndex's harbour, facing it; -1 leaves it nowhere. Returns the slot,
// -1 when there is none. The type is left 0.
int CreateEmptyShip(int cityIndex)
{
    int shipIndex = FindFreeShip();
    if (shipIndex == -1) {
        return -1;
    }
    memset(&g_ships[shipIndex], 0, sizeof(Ship));
    AddShipFlags(shipIndex, SF_SnapToCourse);
    g_ships[shipIndex].speed = 300;
    g_ships[shipIndex].hailFrame = -1;
    g_ships[shipIndex].createdTime = g_elapsedGameTicks;
    if (cityIndex != -1) {
        g_ships[shipIndex].startingCity = (short)cityIndex;
        int dir = g_cities[cityIndex].shipLaunchDirection;
        g_ships[shipIndex].nation = g_cityStats[cityIndex].nation;
        g_ships[shipIndex].heading = g_ships[shipIndex].targetHeading = DirectionToHeading(dir ^ DIR_S);
        g_ships[shipIndex].xPosHi =
            (g_dirToXOffset[dir] * 3000 / 3 + g_cityStats[cityIndex].xPosLo * MED_PER_LO) * HI_PER_MED;
        g_ships[shipIndex].yPosHi =
            (g_dirToYOffset[dir] * 3000 / 3 + g_cityStats[cityIndex].yPosLo * MED_PER_LO) * HI_PER_MED;
        g_ships[shipIndex].waitTicks = 1;
        AddShipFlags(shipIndex, SF_Docked);
    }
    return shipIndex;
}

// Spawns a ship of the given career near the player, with an escort when the cities are angry. Cities of -1 are
// chosen at random; the start must be a port within reach of the player that has not launched a ship too recently.
// Returns the ship, -1 when nothing was spawned.
int SpawnCareerShip(int startCity, eCareer career, int destinationCity)
{
    int playerXPosLo = (g_ships[0].xPosHi / HI_PER_MED + MED_PER_LO / 2) / MED_PER_LO;
    int playerYPosLo = (g_ships[0].yPosHi / HI_PER_MED + MED_PER_LO / 2) / MED_PER_LO;
    int shipIndex;
    if (career == CAR_PirateHunter) {
        shipIndex = rand() % PIRATE_HUNTER_SLOTS + PIRATE_HUNTER_FIRST_SHIP;
        if (g_ships[shipIndex].type != ST_None) {
            return -1;
        }
        destinationCity = startCity;
    } else {
        int attempts = 0;
        do {
            shipIndex = rand() % CAREER_SHIP_SLOTS + FLEET_SIZE;
            if (g_ships[shipIndex].type == ST_None) {
                break;
            }
            attempts++;
        } while (attempts < (career != CAR_NothingSpecial ? 4 : 1));
        if (g_ships[shipIndex].type != ST_None) {
            return -1;
        }
        if (startCity == -1) {
            startCity = rand() % MAJOR_CITIES;
            const CityStats& start = g_cityStats[startCity];
            int flags = start.flags;
            if ((flags & (CF_Invisible | CF_NoHarbour)) != 0) {
                return -1;
            }
            if (startCity == g_playersInitialCity && g_elapsedGameTicks < (TICKS_PER_MONTH / 3)) {
                return -1;
            }
            int distance = GetRoughDistanceFromComponents(start.yPosLo - playerYPosLo, start.xPosLo - playerXPosLo);
            if (distance > 115 || (flags & CF_HasPort) == 0 || distance <= 2) {
                return -1;
            }
            if (g_cityLastShipTicks[startCity] != 0
                && g_elapsedGameTicks - g_cityLastShipTicks[startCity]
                       < 300000 / (GetCityProsperity(startCity) + 100) + g_cities[startCity].angerAtPlayer) {
                return -1;
            }
        }
        if (destinationCity == -1) {
            destinationCity = rand() % MAJOR_CITIES;
            if (rand() % 2 != 0) {
                destinationCity = rand() % CITY_COUNT;
            }
            const CityStats& destination = g_cityStats[destinationCity];
            if ((destination.flags & (CF_Invisible | CF_NoHarbour)) != 0) {
                return -1;
            }
            int distance = GetRoughDistanceFromComponents(destination.yPosLo - playerYPosLo,
                                                          destination.xPosLo - playerXPosLo);
            if (distance > 115 || (destination.flags & CF_HasPort) == 0 || startCity == destinationCity) {
                return -1;
            }
            char destinationNation = destination.nation;
            if (destinationNation > NAT_Dutch) {
                return -1;
            }
            const CityStats& start = g_cityStats[startCity];
            int voyage = GetRoughDistanceFromComponents(destination.yPosLo - start.yPosLo,
                                                        destination.xPosLo - start.xPosLo);
            if (voyage <= 5) {
                return -1;
            }
            int longestVoyage = ((start.nation == destinationNation) + 1) * MAP_WIDTH / 6;
            if (destinationCity > MAJOR_CITY_COUNT) {
                longestVoyage /= 4;
            }
            if (voyage > longestVoyage) {
                return -1;
            }
        }
    }

    memset(&g_ships[shipIndex], 0, sizeof(Ship));
    g_cityLastShipTicks[startCity] = g_elapsedGameTicks;
    g_ships[shipIndex].career = (short)career;
    g_ships[shipIndex].nameIndex = -1;
    g_ships[shipIndex].nation = g_cityStats[startCity].nation;
    switch (g_cityStats[startCity].nation) {
    case NAT_Spanish:
        if (destinationCity < MAJOR_CITIES) {
            if (rand() % 300 < g_cityStats[startCity].wealthLevel && g_cityStats[destinationCity].nation == NAT_Spanish
                && g_cityStats[destinationCity].wealthLevel > 150) {
                g_ships[shipIndex].type = ST_RoyalGalleon;
            } else {
                g_ships[shipIndex].type = ST_TradeGalleon;
            }
        } else {
            g_ships[shipIndex].type = ST_Barque;
        }
        break;
    case NAT_English:
        if (destinationCity < MAJOR_CITIES) {
            g_ships[shipIndex].type =
                g_cityStats[startCity].wealthLevel > rand() % 200 ? ST_LargeMerchantman : ST_Merchantman;
        } else {
            g_ships[shipIndex].type = ST_Sloop;
        }
        break;
    case NAT_French:
        if (destinationCity < MAJOR_CITIES) {
            g_ships[shipIndex].type = g_cityStats[startCity].wealthLevel > rand() % 200 ? ST_Merchantman : ST_Barque;
        } else {
            g_ships[shipIndex].type = ST_CoastalBarque;
        }
        break;
    case NAT_Dutch:
        if (destinationCity < MAJOR_CITIES) {
            g_ships[shipIndex].type =
                g_cityStats[startCity].wealthLevel > rand() % 200 ? ST_WestIndiaman : ST_LargeFluyt;
        } else {
            g_ships[shipIndex].type = ST_Fluyt;
        }
        break;
#ifdef PIRATES_DC
    // Director's Cut: the large towns of the other owners launch their own ships (the original had no case:
    // type 0). The Indians keep the War Canoe.
    case NAT_Pirate:
        if (IsDcEnabled(DC_AllOwners)) {
            g_ships[shipIndex].type = ST_Brigantine;
        }
        break;
    case NAT_Jesuit:
        if (IsDcEnabled(DC_AllOwners)) {
            g_ships[shipIndex].type = ST_MailRunner;
        }
        break;
    case NAT_Venice:
        if (IsDcEnabled(DC_Venice)) {
            g_ships[shipIndex].type = DcVenetianShipType();
        }
        break;
#endif
    }

    int xPosHi = g_cityLocations[startCity].xPosMed * HI_PER_MED;
    int yPosHi = g_cityLocations[startCity].yPosMed * HI_PER_MED;
    g_ships[shipIndex].yPosHi = yPosHi;
    g_ships[shipIndex].xPosHi = xPosHi;
    g_ships[shipIndex].startingCity = (short)startCity;
    g_ships[shipIndex].destinationCity = (short)destinationCity;
    g_ships[shipIndex].heading = g_cities[startCity].shipLaunchDirection;
    if (g_ships[shipIndex].heading == -1) {
        return -1;
    }
    AddShipFlags(shipIndex, SF_InView);
    g_ships[shipIndex].heading = g_ships[shipIndex].targetHeading = DirectionToHeading(g_ships[shipIndex].heading);
    g_ships[shipIndex].speed = 300;
    g_ships[shipIndex].xPosHi = SafeGetAxisAlignedDistance(g_ships[shipIndex].heading, 333333) + xPosHi;
    g_ships[shipIndex].yPosHi =
        SafeGetAxisAlignedDistance(g_ships[shipIndex].heading + DirectionToHeading(DIR_E), 333333) + yPosHi;
    g_ships[shipIndex].createdTime = g_elapsedGameTicks;
    g_ships[shipIndex].hailFrame = -1;

    // An angry city sends better armed and crewed ships.
    int divisor = (g_cities[startCity].angerAtPlayer < 100) + 2;
    g_ships[shipIndex].maneuverability = 1;
    int extraCannons = rand1(ShipTypeOf(shipIndex).maxCannons / divisor);
    g_ships[shipIndex].cannon = (short)((ShipTypeOf(shipIndex).maxCannons / divisor + extraCannons + 1) & 0xfe);
    g_ships[shipIndex].crewCount = (short)(ShipTypeOf(shipIndex).maxCrew / divisor);
    g_ships[shipIndex].crewCount += (short)rand1(g_ships[shipIndex].crewCount);
    g_ships[shipIndex].stock.normal.gold =
        (short)((GetCityProsperity(startCity) + 50) * (ShipTypeOf(shipIndex).handling + 2) / 4);
    if (g_ships[shipIndex].nation == NAT_Spanish) {
        g_ships[shipIndex].stock.normal.gold += (short)rand1(g_ships[shipIndex].stock.normal.gold);
    }
    InitShipGoodsFromCities(shipIndex);

    if (g_ships[shipIndex].career == CAR_PirateHunter) {
        if (rand() % 3 == 0) {
            g_ships[shipIndex].type = g_ships[shipIndex].nation != NAT_Spanish ? ST_LargeFrigate : ST_WarGalleon;
        } else {
            g_ships[shipIndex].type = rand() % 2 != 0 ? ST_Brig : ST_SloopOfWar;
        }
        const ShipType& hunter = g_shipTypes[g_ships[shipIndex].type];
        g_ships[shipIndex].cannon = (short)hunter.maxCannons;
        g_ships[shipIndex].crewCount = (short)hunter.maxCrew;
        g_ships[shipIndex].stock.normal.sugar = 0;
        g_ships[shipIndex].stock.normal.goods = 0;
        g_ships[shipIndex].stock.normal.food = (short)((hunter.maxCargo - g_ships[shipIndex].cannon) / 2);
        g_ships[shipIndex].maneuverability = 4;
        GetShipName(shipIndex);
        return shipIndex;
    }

    if (g_ships[shipIndex].career == CAR_Privateer) {
        int brigantine = rand() % 2 != 0;
        g_ships[shipIndex].maneuverability = 3;
        g_ships[shipIndex].type = (short)(brigantine + ST_Sloop);
        g_ships[shipIndex].crewCount =
            (short)(ShipTypeOf(shipIndex).maxCrew - rand1(ShipTypeOf(shipIndex).maxCrew / 4));
        int extra = rand1(ShipTypeOf(shipIndex).maxCannons / 2);
        g_ships[shipIndex].cannon = (short)((extra + ShipTypeOf(shipIndex).maxCannons / 2 + 1) & 0xfe);
        InitShipGoodsFromCities(shipIndex);
        g_ships[shipIndex].stock.normal.food =
            (short)((ShipTypeOf(shipIndex).maxCargo - g_ships[shipIndex].stock.normal.goods
                     - g_ships[shipIndex].stock.normal.sugar - ShipTypeOf(shipIndex).maxCannons)
                    / 2);
        // Lies in wait at sea near the destination.
        const CityStats& haunt = g_cityStats[destinationCity];
        int x;
        int y;
        do {
            x = rand() % 11 - 5 + haunt.xPosLo;
            y = rand() % 11 - 5 + haunt.yPosLo;
        } while (g_landCountMap[x * MAP_HEIGHT + y] != 0);
        g_ships[shipIndex].xPosHi = x * HI_PER_LO;
        g_ships[shipIndex].yPosHi = y * HI_PER_LO;
        g_ships[shipIndex].heading = DirectionToHeading(DIR_E);
        GetShipName(shipIndex);
        if (g_ships[shipIndex].startingCity == -1) {
            g_ships[shipIndex].startingCity = (short)startCity;
        }
        g_ships[shipIndex].startingCity = (short)GetCityNearShip(shipIndex);
        return shipIndex;
    }

    int startNation = g_cityStats[startCity].nation;
    int destinationNation = g_cityStats[destinationCity].nation;
    if (RelationBetween(startNation, destinationNation) == WP_War) {
        g_ships[shipIndex].type = rand() % 2 != 0 ? ST_Sloop : ST_Pinnace;
        if (destinationCity < MAJOR_CITIES) {
            if (rand() % 2 == 0) {
                g_ships[shipIndex].type = ST_Sloop;
            } else {
                g_ships[shipIndex].type = rand() % 2 != 0 ? ST_Brigantine : ST_Pinnace;
            }
        }
        g_ships[shipIndex].maneuverability = 2;
        g_ships[shipIndex].career = CAR_Smuggler;
        g_ships[shipIndex].crewCount =
            (short)(ShipTypeOf(shipIndex).maxCrew - rand1(ShipTypeOf(shipIndex).maxCrew / 2));
        int extra = rand1(ShipTypeOf(shipIndex).maxCannons / 2);
        g_ships[shipIndex].upgrades |= SU_CopperPlating | SU_CottonSails | SU_ChainShot | SU_GrapeShot | SU_FinePowder;
        g_ships[shipIndex].cannon = (short)((extra + ShipTypeOf(shipIndex).maxCannons / 3 + 1) & 0xfe);
        g_ships[shipIndex].upgrades &= rand() % 65536;
        InitShipGoodsFromCities(shipIndex);
        if (rand() % 3 == 0 && career != CAR_Smuggler && g_elapsedGameTicks > (TICKS_PER_MONTH / 2)) {
            g_ships[shipIndex].career = CAR_Raider;
            if (g_ships[shipIndex].startingCity == -1) {
                g_ships[shipIndex].startingCity = (short)startCity;
            }
            g_ships[shipIndex].startingCity = (short)GetCityNearShip(shipIndex);
            g_ships[shipIndex].type = g_ships[shipIndex].nation != NAT_Spanish ? ST_Frigate : ST_WarGalleon;
            if (destinationCity > MAJOR_CITY_COUNT || rand() % 2 != 0) {
                g_ships[shipIndex].type = g_ships[shipIndex].nation != NAT_Spanish ? ST_Brig : ST_FastGalleon;
            }
            if (rand() % 2 == 0) {
                g_ships[shipIndex].type = ST_SloopOfWar;
            }
            if (rand() % 2 == 0) {
                g_ships[shipIndex].career = CAR_Privateer;
                int fleet = ClampToFleetNation(g_cityStats[startCity].nation);
                g_ships[shipIndex].type = g_nationWarshipTypes[fleet][rand() % 3];
            }
            g_ships[shipIndex].maneuverability = 3;
            g_ships[shipIndex].crewCount =
                (short)(ShipTypeOf(shipIndex).maxCrew - rand1(ShipTypeOf(shipIndex).maxCrew / 4));
            int fewer = rand1(ShipTypeOf(shipIndex).maxCannons / 3);
            g_ships[shipIndex].stock.normal.sugar = 0;
            g_ships[shipIndex].stock.normal.goods = 0;
            g_ships[shipIndex].cannon = (short)((ShipTypeOf(shipIndex).maxCannons - fewer + 1) & 0xfe);
            g_ships[shipIndex].stock.normal.food = (short)(ShipTypeOf(shipIndex).maxCargo - g_ships[shipIndex].cannon);
        } else {
            g_ships[shipIndex].stock.normal.gold *= 2;
            ZeroTradeGoods(shipIndex);
            short contraband = (short)(ShipTypeOf(shipIndex).maxCargo - g_ships[shipIndex].stock.normal.food
                                       - g_ships[shipIndex].cannon);
            if (g_cityStats[startCity].populationLevel
                > g_cityStats[destinationCity].populationLevel) {
                g_ships[shipIndex].stock.normal.luxuries = contraband;
            } else {
                g_ships[shipIndex].stock.normal.spice = contraband;
            }
            if (destinationCity > MAJOR_CITY_COUNT && rand() % 2 != 0) {
                g_ships[shipIndex].nation = g_cityStats[destinationCity].nation;
                g_ships[shipIndex].destinationCity = (short)startCity;
                g_ships[shipIndex].startingCity = (short)destinationCity;
            }
        }
    }

    if (g_ships[shipIndex].career == CAR_NothingSpecial) {
        int originalType = g_ships[shipIndex].type;
        int treasureShips = 0;
        int payrollShips = 0;
        for (int i = FLEET_SIZE; i < SHIP_COUNT; i++) {
            const Ship& other = g_ships[i];
            if (other.type != ST_None && other.missionIndex > 0) {
                int weight = 1;
                if (other.startingCity == g_ships[shipIndex].startingCity) {
                    weight = 2;
                }
                int basicType = g_missions[other.missionIndex].basicType;
                if (basicType == BMT_DeliverTreasure) {
                    treasureShips += weight;
                }
                if (basicType == BMT_DeliverMilitaryPayroll) {
                    payrollShips += weight;
                }
            }
        }
        if (startNation == destinationNation || RelationBetween(startNation, destinationNation) == WP_PeaceTreaty) {
            switch (rand() % 5) {
            case 0: {
                int value = g_cityStats[destinationCity].wealthLevel * g_cityStats[startCity].wealthLevel;
                if (value > (treasureShips + 2) * 7500) {
                    if (startNation == NAT_Spanish) {
                        g_ships[shipIndex].type = ST_TreasureGalleon;
                    } else {
                        g_ships[shipIndex].type = (short)((startNation != NAT_Dutch) + ST_WestIndiaman);
                    }
                    g_ships[shipIndex].stock.normal.gold = (short)(value / 10);
                    divisor = 2;
                    ZeroTradeGoods(shipIndex);
                    g_ships[shipIndex].stock.normal.spice = (short)rand1(ShipTypeOf(shipIndex).maxCargo / 2);
                    g_ships[shipIndex].stock.normal.luxuries = (short)rand1(ShipTypeOf(shipIndex).maxCargo / 2);
                    AddMission(shipIndex, BMT_DeliverTreasure, startCity, MT_DeliverTreasure);
                    AddShipFlags(shipIndex, SF_MissionUnseen);
                    g_ships[shipIndex].maneuverability = 2;
                }
                break;
            }
            case 1: {
                const CityStats& from = g_cityStats[g_ships[shipIndex].startingCity];
                const CityStats& to = g_cityStats[g_ships[shipIndex].destinationCity];
                if (from.wealthLevel > to.wealthLevel && to.garrisonLevel > from.garrisonLevel && payrollShips < 3) {
                    if (startNation == NAT_Spanish) {
                        g_ships[shipIndex].type = rand() % 2 != 0 ? ST_OceanBarque : ST_FastGalleon;
                    } else if (startNation == NAT_Dutch) {
                        g_ships[shipIndex].type = rand() % 3 != 0 ? ST_Brig : ST_Frigate;
                    } else {
                        g_ships[shipIndex].type = rand() % 2 != 0 ? ST_BrigOfWar : ST_Frigate;
#ifdef PIRATES_DC
                        g_ships[shipIndex].type = DcMissionWarship(startNation, (eShipType)g_ships[shipIndex].type);
#endif
                    }
                    ZeroTradeGoods(shipIndex);
                    g_ships[shipIndex].stock.normal.food = (short)(ShipTypeOf(shipIndex).maxCargo / 2);
                    g_ships[shipIndex].stock.normal.gold =
                        (short)(g_cityStats[destinationCity].garrisonLevel * g_cityStats[startCity].wealthLevel);
                    divisor = 2;
                    AddMission(shipIndex, BMT_DeliverMilitaryPayroll, startCity, MT_DeliverMilitaryPayroll);
                    AddShipFlags(shipIndex, SF_MissionUnseen);
                    g_ships[shipIndex].maneuverability = 3;
                }
                break;
            }
            case 2:
                if (g_cityStats[g_ships[shipIndex].startingCity].populationLevel
                    <= rand1(g_cityStats[g_ships[shipIndex].destinationCity].populationLevel)) {
                    g_ships[shipIndex].type = ST_CoastalBarque;
                    ZeroTradeGoods(shipIndex);
                    g_ships[shipIndex].stock.normal.food =
                        (short)(ShipTypeOf(shipIndex).maxCargo - ShipTypeOf(shipIndex).maxCannons);
                    AddMission(shipIndex, BMT_DeliverGrain, startCity, MT_DeliverGrain);
                    AddShipFlags(shipIndex, SF_MissionUnseen);
                }
                break;
            case 3:
                if (startNation == destinationNation
                    && ((g_cityStats[destinationCity].flags & CF_SentPirateHunter) != 0
                        || g_cities[destinationCity].playerFavor < -1)) {
                    int fleet = ClampToFleetNation(startNation);
                    g_ships[shipIndex].type = g_nationWarshipTypes[fleet][rand() % 4 + 1];
#ifdef PIRATES_DC
                    g_ships[shipIndex].type = DcMissionWarship(startNation, (eShipType)g_ships[shipIndex].type);
#endif
                    ZeroTradeGoods(shipIndex);
                    const ShipType& warship = g_shipTypes[g_ships[shipIndex].type];
                    g_ships[shipIndex].stock.normal.food = (short)(warship.maxCargo / 2);
                    g_ships[shipIndex].cannon = (short)warship.maxCannons;
                    g_ships[shipIndex].crewCount = (short)(warship.maxCrew / 2);
                    g_ships[shipIndex].upgrades = (short)(rand() % 256);
                    g_ships[shipIndex].stock.normal.gold = (short)(g_cityStats[startCity].wealthLevel * 5);
                    divisor = 2;
                    AddMission(shipIndex, BMT_DeliverWarship, startCity, MT_DeliverWarship);
                    AddShipFlags(shipIndex, SF_MissionUnseen);
                    originalType = g_ships[shipIndex].type;
                    g_ships[shipIndex].maneuverability = 3;
                }
                break;
            }
        }
        if (g_ships[shipIndex].type != originalType) {
            int extra = rand1(ShipTypeOf(shipIndex).maxCannons / divisor);
            g_ships[shipIndex].cannon = (short)((ShipTypeOf(shipIndex).maxCannons / divisor + extra + 1) & 0xfe);
            g_ships[shipIndex].crewCount = (short)(ShipTypeOf(shipIndex).maxCrew / divisor);
            g_ships[shipIndex].crewCount += (short)rand1(g_ships[shipIndex].crewCount);
            g_ships[shipIndex].upgrades |= 1 << rand() % 8;
            g_ships[shipIndex].upgrades |= 1 << rand() % 8;
        }
    }

    int escortIndex = CreateEmptyShip(-1);
    if (escortIndex != -1) {
        if ((rand() % 300 <= g_cities[g_ships[shipIndex].startingCity].angerAtPlayer
             || rand() % 300 <= g_cities[g_ships[shipIndex].destinationCity].angerAtPlayer)
#ifdef PIRATES_DC
            // A Carrack is escorted like a treasure galleon (2004: helper C8).
            && (DcSharedShipKind(g_ships[shipIndex].type) == ST_TradeGalleon
                || DcSharedShipKind(g_ships[shipIndex].type) == ST_Merchantman
#else
            && (g_ships[shipIndex].type % SHIP_KINDS == ST_TradeGalleon
                || g_ships[shipIndex].type % SHIP_KINDS == ST_Merchantman
#endif
                || (g_ships[shipIndex].nation == g_cityStats[g_ships[shipIndex].startingCity].nation
                    && g_cities[g_ships[shipIndex].startingCity].angerAtPlayer >= 100
                    && g_ships[shipIndex].career == CAR_NothingSpecial))) {
            g_ships[escortIndex] = g_ships[shipIndex];
            g_ships[shipIndex].escortEscorting = (short)escortIndex;
            g_ships[escortIndex].missionIndex = 0;
            g_ships[escortIndex].type = g_ships[escortIndex].nation != NAT_Spanish ? ST_Frigate : ST_WarGalleon;
            if (rand() % 3 != 0) {
                g_ships[escortIndex].type = g_ships[escortIndex].nation != NAT_Spanish ? ST_BrigOfWar : ST_FastGalleon;
            }
            if (rand() % 2 == 0 || g_cities[startCity].angerAtPlayer < 100 || ShipTypeOf(shipIndex).size < 8) {
                g_ships[escortIndex].type = ST_SloopOfWar;
            }
            if (g_ships[escortIndex].type == ST_Frigate && rand() % 4 == 0) {
                g_ships[escortIndex].type = ST_LargeFrigate;
            }
            g_ships[escortIndex].maneuverability = 3;
            g_ships[escortIndex].crewCount =
                (short)(ShipTypeOf(escortIndex).maxCrew - rand1(ShipTypeOf(escortIndex).maxCrew / 4));
            int fewer = rand1(ShipTypeOf(escortIndex).maxCannons / 3);
            g_ships[escortIndex].cannon = (short)((ShipTypeOf(escortIndex).maxCannons - fewer + 1) & 0xfe);
            GetShipName(escortIndex);
            g_ships[escortIndex].stock.normal.gold = (short)(g_ships[escortIndex - 1].stock.normal.gold / 2);
            g_ships[escortIndex].stock.normal.sugar = 0;
            g_ships[escortIndex].stock.normal.goods = 0;
            g_ships[escortIndex].stock.normal.food =
                (short)(ShipTypeOf(escortIndex).maxCargo - g_ships[escortIndex].cannon);
            g_ships[escortIndex].escortEscorting = (short)-shipIndex;
            AddShipFlags(escortIndex, SF_Escorting);
            g_ships[escortIndex].career = CAR_Escort;
            g_ships[shipIndex].xPosHi += SafeGetAxisAlignedDistance(g_ships[shipIndex].heading, -500000);
            g_ships[shipIndex].yPosHi +=
                SafeGetAxisAlignedDistance(g_ships[shipIndex].heading + DirectionToHeading(DIR_E), -500000);
            g_ships[shipIndex].stock.normal.gold *= 2;
            GetShipName(shipIndex);
            return shipIndex;
        }
        g_ships[escortIndex].type = ST_None;
    }
    GetShipName(shipIndex);
    return shipIndex;
}

// Removes the ship, settles its mission, and on arrival or cancellation does the same for its escort chain.
void EndShipGroupMission(int shipIndex, int missionStatus)
{
    if (g_ships[shipIndex].type == ST_None) {
        return;
    }
    if ((g_ships[shipIndex].flags & SF_HasTopPirate) != 0) {
        g_topPirates[g_ships[shipIndex].stock.topPirate.topPirateOwner].shipIndex = 0;
    }
    City& home = g_cities[g_ships[shipIndex].startingCity];
    g_ships[shipIndex].type = ST_None;
    if (home.pirateHunterShip == shipIndex) {
        home.pirateHunterShip = -1;
    }
    if (g_ships[shipIndex].missionIndex > 0) {
        HandleMissionOutcome(g_ships[shipIndex].missionIndex, (eMissionStatus)missionStatus);
    }
    for (int i = 0; i < DELIVERY_MISSION_COUNT; i++) {
        DeliveryMission& delivery = g_deliveryMissions[i];
        if (delivery.type != ST_None && delivery.ship == shipIndex) {
            delivery.type = ST_None;
        }
    }
    if (missionStatus == MS_ShipArrived || missionStatus == MS_Canceled) {
        if (g_ships[shipIndex].escortEscorting > 0) {
            EndShipGroupMission(g_ships[shipIndex].escortEscorting, missionStatus);
        }
        if ((g_ships[shipIndex].flags & SF_Escorting) != 0) {
            for (int i = FLEET_SIZE; i < SHIP_COUNT; i++) {
                if (g_ships[i].escortEscorting == shipIndex) {
                    EndShipGroupMission(i, missionStatus);
                }
            }
        }
    }
}

// A trader from homeCity on the most profitable route to another port: the price difference of a good, less the
// traders already carrying it there, over the distance. Returns the ship, -1 when no route pays.
int SpawnTradeShip(int homeCity)
{
    short tradersBound[CITY_COUNT][GOOD_TYPE_COUNT];
    memset(tradersBound, 0, sizeof(tradersBound));
    for (int i = FLEET_SIZE; i < 200; i++) {
        Ship& other = g_ships[i];
        if (other.type != ST_None && (other.flags & SF_Docked) == 0) {
            short* bound = tradersBound[other.destinationCity];
            for (int good = GT_Luxuries; good <= GT_Sugar; good++) {
                if (ShipCargo(other, good) != 0) {
                    bound[good]++;
                }
            }
        }
    }
    int homeNation = g_cityStats[homeCity].nation;
    int bestProfit = 0;
    int shipIndex = CreateEmptyShip(homeCity);
#ifdef PIRATES_BUGFIX
    // No free slot: the rest would write to g_ships[-1].
    if (shipIndex < 0) {
        return shipIndex;
    }
#endif
    g_ships[shipIndex].startingCity = (short)homeCity;
    for (int city = 0; city < MAJOR_CITIES; city++) {
        const CityStats& stats = g_cityStats[city];
        if ((stats.flags & CF_HasPort) == 0 || city == homeCity || (stats.flags & CF_Invisible) != 0) {
            continue;
        }
        for (int good = GT_Sugar; good >= GT_Luxuries; good--) {
            int distance = GetRoughDistanceFromComponents(stats.yPosLo - g_cityStats[homeCity].yPosLo,
                                                          stats.xPosLo - g_cityStats[homeCity].xPosLo);
            int profit =
                (g_cities[city].goodPrices[good] - g_cities[homeCity].goodPrices[good] - tradersBound[city][good]) * 100
                / (distance + 100);
            eWarPeace relation = RelationBetween(stats.nation, homeNation);
            if (relation == WP_War) {
                if (good == GT_Sugar || good == GT_Goods) {
                    continue;
                }
                profit /= 2;
            }
            if (good == GT_Sugar || good == GT_Goods) {
                profit *= 2;
            }
            if (profit > bestProfit) {
                int atWar = relation == WP_War;
                g_ships[shipIndex].type = (short)g_traderShipTypes[(good - GT_Luxuries) * 8 + homeNation * 2 + atWar];
                g_ships[shipIndex].destinationCity = (short)city;
                InitShipGoodsFromCities(shipIndex);
                bestProfit = profit;
            }
        }
    }
    if (bestProfit == 0) {
        return -1;
    }
    g_ships[shipIndex].nameIndex = -1;
    GetShipName(shipIndex);
    if (g_ships[shipIndex].type == ST_None) {
        return -1;
    }
    return shipIndex;
}

// Beside the city's harbour in the given direction, moved sideways by the slot number so that ships launched
// together do not overlap.
static __forceinline void PlaceAtHarbour(int shipIndex, int cityIndex, int direction)
{
    int side = (direction + 2) & 7;
    int offset = shipIndex % 9 - 4;
    g_ships[shipIndex].xPosHi = (g_dirToXOffset[side] * offset * MED_PER_LO / 16
                                 + g_dirToXOffset[direction] * MED_PER_LO / 2 + g_cityStats[cityIndex].xPosLo * MED_PER_LO)
                                * HI_PER_MED;
    g_ships[shipIndex].yPosHi = (g_dirToYOffset[side] * offset * MED_PER_LO / 16
                                 + g_dirToYOffset[direction] * MED_PER_LO / 2 + g_cityStats[cityIndex].yPosLo * MED_PER_LO)
                                * HI_PER_MED;
}

// A ship of the given type launched from cityIndex, bound back to it. Returns the ship, -1 when there is no slot.
int SpawnShip(int cityIndex, eShipType shipType)
{
    int shipIndex = FindFreeShip();
    if (shipIndex == -1) {
        return -1;
    }
    memset(&g_ships[shipIndex], 0, sizeof(Ship));
    AddShipFlags(shipIndex, SF_Warship);
    int think = rand() % 50;
    g_ships[shipIndex].destinationCity = (short)cityIndex;
    g_ships[shipIndex].startingCity = (short)cityIndex;
    g_ships[shipIndex].nation = g_cityStats[cityIndex].nation;
    g_ships[shipIndex].type = (short)shipType;
    g_ships[shipIndex].maneuverability = 3;
    g_ships[shipIndex].waitTicks = (short)(think + 1);
    g_ships[shipIndex].createdTime = g_elapsedGameTicks;
    g_ships[shipIndex].crewCount =
        (short)(ShipTypeOf(shipIndex).maxCrew - rand1(ShipTypeOf(shipIndex).maxCrew / 4));
    int fewer = rand1(ShipTypeOf(shipIndex).maxCannons / 3);
    g_ships[shipIndex].cannon = (short)((ShipTypeOf(shipIndex).maxCannons - fewer + 1) & 0xfe);
    g_ships[shipIndex].stock.normal.food = (short)(ShipTypeOf(shipIndex).maxCargo - g_ships[shipIndex].cannon);
    int prosperity = GetCityProsperity(g_ships[shipIndex].startingCity);
    g_ships[shipIndex].upgrades |= SU_CopperPlating | SU_CottonSails | SU_IronScantlings | SU_FinePowder;
    g_ships[shipIndex].stock.normal.gold = (short)(prosperity * 10);
    g_ships[shipIndex].nameIndex = -1;
    g_ships[shipIndex].upgrades = (short)(rand() % 65536 & g_ships[shipIndex].upgrades | SU_ChainShot | SU_GrapeShot);
    int dir = g_cities[cityIndex].shipLaunchDirection;
    g_ships[shipIndex].heading = g_ships[shipIndex].targetHeading = DirectionToHeading(dir);
    PlaceAtHarbour(shipIndex, cityIndex, dir);
    GetShipName(shipIndex);
    return shipIndex;
}

// A villain's ship, launched from startingCity and facing it. Returns the ship, -1 when there is no slot.
int CreateVillainShip(int startingCity, int shipType)
{
    int shipIndex = FindFreeShip();
    if (shipIndex == -1) {
        return -1;
    }
    memset(&g_ships[shipIndex], 0, sizeof(Ship));
    AddShipFlags(shipIndex, SF_Docked);
    int think = rand() % 100;
    g_ships[shipIndex].destinationCity = (short)startingCity;
    g_ships[shipIndex].startingCity = (short)startingCity;
    g_ships[shipIndex].waitTicks = (short)(think + 1);
    g_ships[shipIndex].startingCity = (short)GetCityNearShip(shipIndex);
    g_ships[shipIndex].createdTime = g_elapsedGameTicks;
    g_ships[shipIndex].nation = g_cityStats[startingCity].nation;
    g_ships[shipIndex].type = (short)shipType;
    g_ships[shipIndex].career = CAR_Privateer;
    g_ships[shipIndex].maneuverability = 4;
    g_ships[shipIndex].crewCount =
        (short)(ShipTypeOf(shipIndex).maxCrew - rand1(ShipTypeOf(shipIndex).maxCrew / 4));
    int fewer = rand1(ShipTypeOf(shipIndex).maxCannons / 4);
    int dir = g_cities[startingCity].shipLaunchDirection;
    g_ships[shipIndex].heading = g_ships[shipIndex].targetHeading = DirectionToHeading(dir ^ DIR_S);
    g_ships[shipIndex].cannon = (short)((ShipTypeOf(shipIndex).maxCannons - fewer + 1) & 0xfe);
    g_ships[shipIndex].stock.normal.food = (short)(ShipTypeOf(shipIndex).maxCargo - g_ships[shipIndex].cannon);
    g_ships[shipIndex].upgrades = SU_AllUpgrades;
    g_ships[shipIndex].nameIndex = -1;
    PlaceAtHarbour(shipIndex, startingCity, dir);
    GetShipName(shipIndex);
    return shipIndex;
}

// A ship of the Spanish treasure fleet at (xPosLo, yPosLo), heading west, bound for g_treasureShipCity; anything but
// the galleon is an escort. Returns the ship, -1 when there is no slot.
int CreateTreasureFleetShip(int shipType, int xPosLo, int yPosLo)
{
    int shipIndex = FindFreeShip();
    if (shipIndex == -1) {
        return -1;
    }
    memset(&g_ships[shipIndex], 0, sizeof(Ship));
    AddShipFlags(shipIndex, SF_TreasureFleet | SF_Persistent);
    int think = rand() % 1000;
    g_ships[shipIndex].destinationCity = (short)g_treasureShipCity;
    g_ships[shipIndex].startingCity = (short)g_treasureShipCity;
    g_ships[shipIndex].nation = NAT_Spanish;
    g_ships[shipIndex].type = (short)shipType;
    g_ships[shipIndex].maneuverability = 3;
    g_ships[shipIndex].waitTicks = (short)(think + 1);
    g_ships[shipIndex].createdTime = g_elapsedGameTicks - (2 * TICKS_PER_MONTH);
    if (shipType != ST_TreasureGalleon) {
        g_ships[shipIndex].maneuverability = 3;
        g_ships[shipIndex].career = CAR_Escort;
        AddShipFlags(shipIndex, SF_Warship);
    }
    g_ships[shipIndex].crewCount =
        (short)(ShipTypeOf(shipIndex).maxCrew / 2 + rand1(ShipTypeOf(shipIndex).maxCrew / 2));
    int extra = rand1(ShipTypeOf(shipIndex).maxCannons / 2);
    g_ships[shipIndex].cannon = (short)((ShipTypeOf(shipIndex).maxCannons / 2 + extra + 1) & 0xfe);
    g_ships[shipIndex].stock.normal.food = (short)((ShipTypeOf(shipIndex).maxCargo - g_ships[shipIndex].cannon) / 2);
    g_ships[shipIndex].stock.normal.gold = (short)(rand() % 600 + 400);
    short goods = (short)rand1(ShipTypeOf(shipIndex).maxCargo - g_ships[shipIndex].stock.normal.food
                               - g_ships[shipIndex].cannon + 1);
    g_ships[shipIndex].upgrades |= SU_CopperPlating | SU_CottonSails | SU_ChainShot | SU_BronzeCannon;
    g_ships[shipIndex].heading = g_ships[shipIndex].targetHeading = DirectionToHeading(DIR_W);
    g_ships[shipIndex].xPosHi = xPosLo * HI_PER_LO;
    g_ships[shipIndex].stock.normal.luxuries = goods;
    g_ships[shipIndex].stock.normal.goods =
        (short)(ShipTypeOf(shipIndex).maxCargo - g_ships[shipIndex].stock.normal.food - g_ships[shipIndex].cannon
                - goods);
    g_ships[shipIndex].yPosHi = yPosLo * HI_PER_LO;
    think = rand() % 500;
    g_ships[shipIndex].nameIndex = -1;
    g_ships[shipIndex].waitTicks = (short)(think + 1);
    GetShipName(shipIndex);
    return shipIndex;
}

// Three or four treasure galleons from Europe, setting out one after another.
void SpawnTreasureFleet()
{
    g_treasureShipCity = -1;
    SelectNewTreasureShipCity();
    for (int i = 0; i < rand() % 2 + 3; i++) {
        int yJitter = rand() % 3;
        int xJitter = rand() % 3;
        const CityStats& europe = g_cityStats[C_Europe2];
        int shipIndex =
            CreateTreasureFleetShip(ST_TreasureGalleon, europe.xPosLo - xJitter + 1, europe.yPosLo - yJitter + 1);
#ifdef PIRATES_BUGFIX
        // No free slot: the write would go to g_ships[-1].
        if (shipIndex < 0) {
            continue;
        }
#endif
        g_ships[shipIndex].waitTicks = (short)(i * 50 + 1);
    }
}

// The fleet's next port along g_treasureShipCities, skipping ports that are not Spanish or not visible; C_Europe1
// ends the voyage, after which the city is -1.
void SelectNewTreasureShipCity()
{
    if (g_treasureShipCity == -1) {
        g_treasureShipCityIndex = rand() % 2;
    } else {
        if (g_treasureShipCity == C_Europe1) {
            g_treasureShipCity = -1;
            return;
        }
        g_treasureShipCityIndex += 1 + rand() % 2;
    }
    g_treasureShipCity = g_treasureShipCities[g_treasureShipCityIndex];
    while (g_treasureShipCity != -1 && g_treasureShipCity != C_Europe1
           && ((g_cityStats[g_treasureShipCity].flags & CF_Invisible) != 0
               || g_cityStats[g_treasureShipCity].nation != NAT_Spanish)) {
        g_treasureShipCity = g_treasureShipCities[++g_treasureShipCityIndex];
    }
}
