#ifndef GAME_GAMESTATE_H
#define GAME_GAMESTATE_H

#include "game/GameGlobals.h"
#include "game/GameTypes.h"
#include "render/FrameRender.h"

enum {
    SOLDIERS_PER_GARRISON_LEVEL = 20,
};

// The low bits of a screen id; scenes that set their own id keep the bits above them.
const int SCREEN_ID_LOW_MASK = SCREEN_DRAW_SKY | SCREEN_DRAW_TERRAIN | SCREEN_DRAW_WATER | SCREEN_DRAW_CANOPY;

// A screen pushes the screen id it replaces and pops it back when it closes. Inline in the original.
inline void PushScreenState(int screenId) {
    g_screenStack[g_screenDepth] = g_screenId;
    g_screenDepth++;
    g_screenId = screenId;
}

inline void PopScreenState() {
    g_screenDepth--;
    g_screenId = g_screenStack[g_screenDepth];
}

#ifdef PIRATES_DC
// Director's Cut: the Pirates, Indians, Jesuits and Venice gain favour when their enemy is beaten and lose it for
// attacks on their allies, but not below -5 (a 5,000 gold bounty at most).
void DcFavorForOwners(int victim, int amount, bool hostile);
#endif

// The player attacked the nation (the last log entry records it): the nation and those at peace with it are
// offended (not at Apprentice), those at war with it pleased.
inline void ApplyAttackDiplomacy(int nation) {
    LogEntry& entry = g_eventLog[g_logEventCount - 1];
    if (g_difficulty != DIF_Apprentice) {
        g_player.favorWithNations[nation]--;
        if (g_player.favorWithNations[nation] > 0) {
            g_player.favorWithNations[nation]--;
        }
        entry.offended |= 1 << nation;
    }
    for (int other = 0; other < NAT_Pirate; other++) {
        eWarPeace relation = g_warPeace[other * 8 + nation];
        if (relation == WP_War) {
            g_player.favorWithNations[other]++;
            entry.pleased |= 1 << other;
        }
        if (relation == WP_PeaceTreaty && g_difficulty != DIF_Apprentice) {
            g_player.favorWithNations[other]--;
            entry.offended |= 1 << other;
        }
    }
#ifdef PIRATES_DC
    DcFavorForOwners(nation, 1, true);
#endif
}

void InitializeGameData();
int GetDayOfMonth(int ticks);
int GetCrewHappiness();
int GetAgeLevel();
int GetAvailableCargoSpace(bool bIncludeLastShip);
int GetCrewCapacity(bool bIncludeLastShip);
bool CaptureShip(int shipIndex);
// Adds a captured PvP ship -- the peer's flagship's class, with its upgrades, handling and guns -- to the fleet;
// returns its fleet slot, or -1 when the fleet is full.
int CapturePvpShip(int shipType, int shipNation, int upgrades, int maneuverability, int cannons);
void RemoveShipFromFleet(int shipIndex);
void MakeFlagship(int shipIndex);
void AdjustFavorAfterAttack(int favorPoints, int bAngerNations, eNation attackedNation);
void AddCityFavorAndUpdateLog(int cityIndex, int favorPoints);
void DrawGoldPile(int shownGold, int totalGold, int x, int y);
// The trade screen over captured cargo (TradeScreen's mode, city and prize ship); unused is not read.
void ShowCapturedLootScreen(int mode, int* capturedStock, int* itemPrices, int unused, int cityIndex, int shipIndex,
                            bool prizeOffered);
void DumpExtraCargo();
int ApproachTown(int cityIndex);

#endif
