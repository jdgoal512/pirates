#include "dc/DcMissions.h"
#ifdef PIRATES_DC

#include <stdlib.h>

#include "core/TextFormat.h"
#include "game/GameGlobals.h"
#include "game/GameTypes.h"
#include "game/ShipSpawn.h"
#include "quest/DeliveryMissions.h"
#include "quest/Missions.h"

static bool IsCrown(int nation) { return (nation >= NAT_Spanish && nation <= NAT_Dutch) || nation == 7; }

static int HalfWeightedDistance(const CityStats& a, const CityStats& b)
{
    int dx = abs(a.xPosLo - b.xPosLo);
    int dy = abs(a.yPosLo - b.yPosLo);
    return dx > dy ? dx + dy / 2 : dy + dx / 2;
}

int DcListBombardTargets(int cityIndex, int* cities, int max, bool settlements, const char* line)
{
    int count = 0;
    const CityStats& from = g_cityStats[cityIndex];
    for (int i = 47; i < CITY_COUNT && count < max; i++) {
        const CityStats& c = g_cityStats[i];
        if (c.flags & (CF_Invisible | CF_NoHarbour)) {
            continue;
        }
        bool wanted = settlements ? (c.type == CT_Settlement && IsCrown(c.nation))
                                  : (c.type == CT_IndianVillage && c.nation == NAT_Indian);
        if (!wanted || HalfWeightedDistance(c, from) >= 0x9a) {
            continue;
        }
        cities[count++] = i;
        g_textFormatter.AppendText(line, g_cityNames[i]);
    }
    return count;
}

bool DcMayorMayOfferBombard(int cityIndex)
{
    return IsDcEnabled(DC_VillageBombard) && IsCrown(g_cityStats[cityIndex].nation) && (rand() & 1) == 0;
}

// The Indians' major port nearest to target within limit (Manhattan units), and how many major towns they hold.
static int IndianMajorPort(int target, int limit, int* majors)
{
    int best = -1;
    *majors = 0;
    for (int i = 0; i < MAJOR_CITIES; i++) {
        const CityStats& c = g_cityStats[i];
        if ((c.flags & (CF_Invisible | CF_NoHarbour)) || c.nation != NAT_Indian) {
            continue;
        }
        ++*majors;
        int d = abs(c.xPosLo - g_cityStats[target].xPosLo) + abs(c.yPosLo - g_cityStats[target].yPosLo);
        if (d < limit) {
            limit = d;
            best = i;
        }
    }
    return best;
}

bool DcChiefMayOfferRaid(int cityIndex)
{
    (void)cityIndex;
    int majors;
    return IsDcEnabled(DC_VillageBombard) && IndianMajorPort(cityIndex, 0x7fffffff, &majors) != -1 && majors > 0
           && (rand() & 1) == 0;
}

static int NearestPirateTown(int target)
{
    int best = -1;
    int bestDistance = 0x7fffffff;
    for (int i = 0; i < CITY_COUNT; i++) {
        const CityStats& c = g_cityStats[i];
        if ((c.flags & (CF_Invisible | CF_NoHarbour)) || c.xPosLo <= 0 || c.nation != NAT_Pirate) {
            continue;
        }
        int d = abs(c.xPosLo - g_cityStats[target].xPosLo) + abs(c.yPosLo - g_cityStats[target].yPosLo);
        if (d < bestDistance) {
            bestDistance = d;
            best = i;
        }
    }
    return best;
}

int DcLaunchBombard(int fromCity, int target, bool indianWarParty)
{
    int majors;
    if (indianWarParty) {
        int port = IndianMajorPort(target, 0x7fffffff, &majors);
        if (port == -1) {
            return -1;
        }
        return SpawnDeliveryMission(port, target, majors > 3 ? ST_Frigate : ST_OceanBarque,
                                    (eNation)g_cityStats[target].nation, MT_NationAttacksIndians);
    }
    int mission = SpawnDeliveryMission(fromCity, target, ST_Frigate, NAT_None, MT_NationAttacksIndians);
    if (mission == -1) {
        return -1;
    }
    int missionShip = g_missions[mission].ship;
    int port = IndianMajorPort(target, 161, &majors);
    eShipType type = majors > 3 ? ST_Frigate : ST_OceanBarque;
    if (port == -1) {
        port = target;
        type = ST_WarCanoe;
        if (rand() & 1) {
            int pirates = NearestPirateTown(target);
            if (pirates != -1) {
                port = pirates;
                type = ST_Sloop;  // the pirate 'privateer'
            }
        }
    }
    int hunter = SpawnShip(port, type);
    if (hunter != -1) {
        Ship& s = g_ships[hunter];
        s.career = CAR_Privateer;
        s.targetShip = (short)missionShip;
        s.createdTime = g_elapsedGameTicks;
        s.startingCity = (short)port;
        s.destinationCity = (short)target;
    }
    return mission;
}
#endif
