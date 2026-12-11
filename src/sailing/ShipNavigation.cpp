#include "sailing/ShipNavigation.h"

#include <stdlib.h>
#include <string.h>

#include "core/Angles.h"
#include "game/CityQueries.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "render/Sky.h"

static const int s_pathLength = 8;
static const int s_pathQueueMask = sizeof(g_pathQueueX) / sizeof(g_pathQueueX[0]) - 1;
// No ship chooses to sail due east; the search does not step west (towards a cell a ship would leave eastwards).
static const int s_unsailedDirection = DIR_E;
static const int s_unsearchedDirection = DIR_W;
// How far (rough cell distance) the search may stray beyond the straight line: more for ships on a mission.
static const int s_searchSlack = 20;
static const int s_missionSearchSlack = 30;
static const int s_capturedSearchSlack = 40;
static const int s_searchCostLimit = 1000;
// A neighbour that is the destination wins over any cost.
static const int s_destinationCost = -99;
static const int s_noRoll = 9999;

// The cities a ship can make for: any port the map shows.
static const int s_homeCityExcluded = CF_Unreachable;
static const int s_homeNations = 4;  // Spanish .. Dutch

int GetCityNearShip(int shipIndex)
{
    int city = g_ships[shipIndex].startingCity;
    if (city != -1) {
        return city;
    }
    int nation = g_ships[shipIndex].nation;
    bool found = false;
    for (int i = 0; !found && i < s_homeNations; i++) {
        int nearest = GetClosestCity(g_ships[shipIndex].xPosHi / HI_PER_MED / MED_PER_LO,
                                     g_ships[shipIndex].yPosHi / HI_PER_MED / MED_PER_LO,
                                     1 << (i + nation) % s_homeNations, ANY_DISTANCE, s_homeCityExcluded);
        if (nearest != -1) {
            city = nearest;
            found = true;
        }
    }
    if (!found) {
        int x = g_ships[shipIndex].xPosHi / HI_PER_MED / MED_PER_LO;
        int y = g_ships[shipIndex].yPosHi / HI_PER_MED / MED_PER_LO;
        city = GetClosestCity(x, y, NM_Pirate, ANY_DISTANCE, s_homeCityExcluded);
        if (city == -1) {
            city = GetClosestCity(x, y, -1, ANY_DISTANCE, s_homeCityExcluded);
            if (city == -1) {
                city = 0;
            }
        }
    }
    return city;
}

void SendShipToNearestPort(int shipIndex)
{
    g_ships[shipIndex].flags = g_ships[shipIndex].flags | SF_ReturningHome;
    g_ships[shipIndex].startingCity = (short)GetCityNearShip(shipIndex);
}

// The neighbour of (x, y) to sail to along the search's costs: the cheapest, a turn away from direction costing one
// more; ties go to the lower of a roll each; -1 when no neighbour was reached.
static __forceinline int ChooseDownhillDirection(int x, int y, int destX, int destY, int direction)
{
    int lowest = g_pathCost[x * MAP_HEIGHT + y];
    int choice = -1;
    int lowestRoll = s_noRoll;
    for (int d = 0; d < DIR_COUNT; d++) {
        if (d == s_unsailedDirection) {
            continue;
        }
        int nx = g_dirToXOffset[d] + x;
        int ny = g_dirToYOffset[d] + y;
        if (nx < 0 || nx >= MAP_WIDTH || ny < 0 || ny >= MAP_HEIGHT) {
            continue;
        }
        int cost = g_pathCost[nx * MAP_HEIGHT + ny];
        if (cost == 0) {
            continue;
        }
        if (d != direction) {
            cost++;
        }
        if (cost > lowest) {
            if (nx != destX || ny != destY) {
                continue;
            }
            lowest = s_destinationCost;
        } else if (cost < lowest) {
            lowest = cost;
        } else {
            int roll = rand() % 100;
            if (roll > lowestRoll) {
                continue;
            }
            lowestRoll = roll;
        }
        choice = d;
    }
    return choice;
}

void RecordShipPath(int shipIndex, int x, int y, int destX, int destY, int direction)
{
    Ship& s = g_ships[shipIndex];
    s.pathX[0] = (short)destX;
    s.pathY[0] = (short)destY;
    for (int i = 1; i < s_pathLength; i++) {
        int choice = ChooseDownhillDirection(x, y, destX, destY, direction);
        if (choice == -1) {
            for (; i < s_pathLength; i++) {
                s.pathDirection[i] = -1;
                s.pathY[i] = 0;
                s.pathX[i] = 0;
            }
            return;
        }
        x += g_dirToXOffset[choice];
        y += g_dirToYOffset[choice];
        s.pathDirection[i] = (short)choice;
        s.pathX[i] = (short)x;
        s.pathY[i] = (short)y;
        direction = choice;
    }
}

#ifdef PIRATES_DC
// Director's Cut: while set (non-zero), the route search's band is at least this wide (see DcRescueRoute).
int g_dcSearchSlack = 0;
#endif

int ChooseSailingDirection(int heading, int shipIndex, int destX, int destY, int x, int y)
{
    int preferred = ((heading >> 28) + 1) >> 1 & 7;
    // The cost of a search step by its direction (the ship sails the opposite way).
    signed char stepCost[DIR_COUNT] = {1, 3, 2, 3, 1, 2, 0, 2};
    int direct = GetDirectionFromVector(destX - x, destY - y);
    g_sailDirectionCalls++;
    if (shipIndex != -1) {
        Ship& s = g_ships[shipIndex];
        signed char landDistance = g_distFromLandMap[x * MAP_HEIGHT + y];
        if (landDistance > 1) {
            if (destX == s.pathX[0] && destY == s.pathY[0] && s.pathX[1] != 0) {
                int next = GetDirectionFromVector(s.pathX[1] - x, s.pathY[1] - y);
                for (int i = 1; i < s_pathLength - 1; i++) {
                    s.pathX[i] = s.pathX[i + 1];
                    s.pathY[i] = s.pathY[i + 1];
                    s.pathDirection[i] = s.pathDirection[i + 1];
                }
                s.pathX[s_pathLength - 1] = 0;
                if (next != s_unsailedDirection) {
                    return next;
                }
            }
        }
        if (landDistance > 1 && !(s.flags & SF_DirectCourseBlocked)
            && abs(DirectionToHeading(direct) - s.heading) < ANGLE_QUARTER_TURN) {
            int cell = (g_dirToXOffset[direct] + x) * MAP_HEIGHT + g_dirToYOffset[direct] + y;
            if (g_landCountMap[cell] == 0 && !(g_mapFlags[cell] & MF_Reef)) {
                return direct;
            }
            s.flags = s.flags | SF_DirectCourseBlocked;
        }
        if (landDistance > 2 && !(s.flags & SF_Persistent)) {
            s.flags = s.flags & ~SF_DirectCourseBlocked;
        }
    }

    int px = g_dirToXOffset[preferred] + x;
    int py = g_dirToYOffset[preferred] + y;
#ifdef PIRATES_BUGFIX
    // x against the map's width: the original tests y twice, so a ship on the east edge reads past the maps.
    bool preferredOnMap = px >= 0 && px < MAP_WIDTH && py >= 0 && py < MAP_HEIGHT;
#else
    bool preferredOnMap = px >= 0 && py < MAP_WIDTH && py >= 0 && py < MAP_HEIGHT;
#endif
    if ((direct == preferred && preferredOnMap && g_landCountMap[px * MAP_HEIGHT + py] <= 0
         && !(g_mapFlags[px * MAP_HEIGHT + py] & MF_Reef) && preferred != s_unsailedDirection)
        || (destX == x && destY == y)) {
        return preferred;
    }

    // A breadth-first search outwards from the destination, within a band around the straight line to the ship.
    memset(g_pathCost, 0, sizeof(g_pathCost));
    int head = 0;
    int tail = 1;
    g_pathCost[destX * MAP_HEIGHT + destY] = 1;
    g_routeSearches++;
    int slack = s_searchSlack;
    g_pathQueueX[0] = (short)destX;
    g_pathQueueY[0] = (short)destY;
    int reachedCost = s_searchCostLimit;
    if (shipIndex != -1) {
        if (g_ships[shipIndex].missionIndex > 0) {
            slack = s_missionSearchSlack;
        }
        if (g_ships[shipIndex].flags & SF_Persistent) {
            slack = s_capturedSearchSlack;
        }
    }
#ifdef PIRATES_DC
    if (g_dcSearchSlack > slack) {
        slack = g_dcSearchSlack;
    }
#endif
    int band = GetRoughDistanceFromComponents(x - destX, y - destY) + slack;
    do {
        int cx = g_pathQueueX[head];
        int cy = g_pathQueueY[head];
        int cost = g_pathCost[cx * MAP_HEIGHT + cy];
        head = (head + 1) & s_pathQueueMask;
        if (cost > reachedCost) {
            continue;
        }
        for (int d = 0; d < DIR_COUNT; d++) {
            int nx = g_dirToXOffset[d] + cx;
            int ny = g_dirToYOffset[d] + cy;
            if (d == s_unsearchedDirection) {
                continue;
            }
            if (nx != x || ny != y) {
                if (nx < 0 || nx >= MAP_WIDTH || ny < 0 || ny >= MAP_HEIGHT) {
                    continue;
                }
                if (g_landCountMap[nx * MAP_HEIGHT + ny] > 0 || (g_mapFlags[nx * MAP_HEIGHT + ny] & MF_Reef)) {
                    continue;
                }
            }
            int distance = GetRoughDistanceFromComponents(nx - x, ny - y);
            if (distance > band) {
                continue;
            }
            if (distance < band - slack) {
                band = distance + slack;
            }
            int cell = nx * MAP_HEIGHT + ny;
            int step = stepCost[d];
            int known = g_pathCost[cell];
            if (g_distFromLandMap[cell] < 2) {
                step++;
            }
            int newCost = step + cost;
            if ((known == 0 || newCost < known) && newCost <= reachedCost) {
                g_pathCost[cell] = (unsigned short)newCost;
                g_pathQueueX[tail] = (short)nx;
                g_pathQueueY[tail] = (short)ny;
                tail = (tail + 1) & s_pathQueueMask;
                if (nx == x && ny == y) {
                    reachedCost = newCost;
                }
            }
        }
    } while (head != tail && g_bStopRouteSearch == 0);

    int choice = ChooseDownhillDirection(x, y, destX, destY, direct);
    if (choice == -1 && (destX != x || destY != y)) {
        return -1;
    }
    if (shipIndex != -1) {
        RecordShipPath(shipIndex, g_dirToXOffset[choice] + x, g_dirToYOffset[choice] + y, destX, destY, direct);
    }
    return choice;
}
