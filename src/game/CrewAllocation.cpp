#include "game/CrewAllocation.h"

#include <stdlib.h>
#include <string.h>

#include "core/Angles.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "render/Sky.h"
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif

// The crew a ship needs: twice its base (the hull's size, a quarter more per class above the smallest), more with
// damage and difficulty.
static __forceinline int CrewRequirementOf(const Ship& s)
{
#ifdef PIRATES_DC
    int base = g_shipTypes[s.type].size + DcShipTier(s.type) * g_shipTypes[s.type].size / 4;  // Carrack tier 1
#else
    int base = g_shipTypes[s.type].size + s.type / SHIP_KINDS * g_shipTypes[s.type].size / 4;
#endif
    return (s.sailDamage + s.hullDamage) * (g_difficulty + 2) * base * 2 / 300 + base * 2;
}

// A ship's room for crew: its type's, half as much again with the upgrade.
static __forceinline int CrewCapacityOf(const Ship& s)
{
    int capacity = g_shipTypes[s.type].maxCrew;
    if (s.upgrades & SU_TripleHammocks) {
        capacity += capacity / 2;
    }
    return capacity;
}

static __forceinline void PostInsufficientCrewNotice()
{
    g_textFormatter.SetText("Insufficient Crew, fleet speed reduced.\n");
    WordWrap(32, 0);
    strcpy(g_noticeText, g_strBuffer);
}

// The fleet's ships stand this far behind the flagship when they are gathered.
static const int s_fleetSpacing = 333333;
static const int s_flagshipManeuverability = 4;
static const char s_crewNoticeLife = 100;

int CalculateCrewRequirement(int shipIndex)
{
    return CrewRequirementOf(g_ships[shipIndex]);
}

int GetCrewSpaceAvailable()
{
    int capacity = 0;
    int crew = 0;
    for (int i = 0; i < FLEET_SIZE; i++) {
        if (g_ships[i].type != ST_None) {
            capacity += g_shipTypes[g_ships[i].type].maxCrew;
            crew += g_ships[i].crewCount;
        }
    }
    int space = capacity - crew;
    if (space < 0) {
        space = 0;
    }
    return space;
}

void UpdateCrewAndCargoAllocation(int gatherFleet, int updateCargo)
{
    int spare = g_player.crew;
    for (int i = 0; i < FLEET_SIZE; i++) {
        Ship& s = g_ships[i];
        if (s.type == ST_None) {
            continue;
        }
        s.maneuverability = (short)(s_flagshipManeuverability - (i != 0));
        if (i != 0 && gatherFleet) {
            s.xPosHi = g_ships[0].xPosHi - SafeGetAxisAlignedDistance(g_ships[0].heading, s_fleetSpacing);
            s.yPosHi = g_ships[0].yPosHi
                       - SafeGetAxisAlignedDistance(g_ships[0].heading + ANGLE_QUARTER_TURN, s_fleetSpacing);
        }
        s.crewCount = (short)CalculateCrewRequirement(i);
        spare -= s.crewCount;
    }
    g_gameFlags &= ~GF_ShortOfCrew;
    if (spare < 0) {
        g_gameFlags |= GF_ShortOfCrew;
        PostInsufficientCrewNotice();
        g_transientMessageLife = s_crewNoticeLife;
        if (g_player.nShips != 1) {
            // The shortfall is taken a man at a time from the ship with the most crew.
            for (int missing = -spare; missing > 0; missing--) {
                short most = 0;
                int from = -1;
                for (int i = 0; i < g_player.nShips; i++) {
                    if (g_ships[i].crewCount >= most) {
                        most = g_ships[i].crewCount;
                        from = i;
                    }
                }
                if (from != -1) {
                    g_ships[from].crewCount--;
                }
            }
            goto capped;
        }
    }
    g_ships[0].crewCount += (short)spare;
capped:
    // A ship over its capacity passes the overflow on to the ships after it.
    int overflow = 0;
    for (int i = 0; i < FLEET_SIZE; i++) {
        Ship& s = g_ships[i];
        if (s.type == ST_None) {
            continue;
        }
        int capacity = CrewCapacityOf(s);
        if (s.crewCount > capacity) {
#ifdef PIRATES_MODERN
            // Gameplay fix: the original replaces the overflow carried from the ships before, and those men are lost;
            // the fix keeps it.
            if (IsFixEnabled(FIX_CrewOverflow)) {
                overflow += s.crewCount - capacity;
            } else {
                overflow = s.crewCount - capacity;
            }
#else
            overflow = s.crewCount - capacity;
#endif
            s.crewCount = (short)capacity;
        } else if (overflow > 0) {
            int moved = overflow;
            if (moved > capacity - s.crewCount) {
                moved = capacity - s.crewCount;
            }
            s.crewCount += (short)moved;
            overflow -= moved;
        }
    }
    if (g_ships[0].crewCount < CrewRequirementOf(g_ships[0])) {
        if (g_player.nShips - 1 > 0) {
            rand();
        }
        PostInsufficientCrewNotice();
        g_gameFlags |= GF_ShortOfCrew;
        g_transientMessageLife = s_crewNoticeLife;
    }
    if (updateCargo && g_player.nShips != 0 && GetAvailableCargoSpace(true) < 0) {
        DumpExtraCargo();
    }
    g_player.crew = 0;
    for (int i = 0; i < FLEET_SIZE; i++) {
        if (g_ships[i].type != ST_None) {
            g_player.crew += g_ships[i].crewCount;
        }
    }
}
