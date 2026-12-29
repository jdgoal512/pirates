#ifndef GAME_SHIPSPAWN_H
#define GAME_SHIPSPAWN_H

#include <stdlib.h>

#include "core/String.h"
#include "game/GameGlobals.h"
#include "game/GameTypes.h"
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
#include "platform/SdlHost.h"
#endif
#ifdef PIRATES_MODERN
#include "platform/CrashHandler.h"
#endif

class NiCamera;
class SceneModel;

enum {
    CAREER_SHIP_SLOTS = 120,         // career ships take a slot from FLEET_SIZE up to FLEET_SIZE + CAREER_SHIP_SLOTS
    PIRATE_HUNTER_FIRST_SHIP = 108,  // pirate hunters take one of four fixed slots from here
    PIRATE_HUNTER_SLOTS = 4,
};

// The eight compass directions, clockwise; a heading is direction << 29.
enum eDirection {
    DIR_N = 0,
    DIR_NE = 1,
    DIR_E = 2,
    DIR_SE = 3,
    DIR_S = 4,
    DIR_SW = 5,
    DIR_W = 6,
    DIR_NW = 7,
    DIR_COUNT = 8,
};

// Shows the wait cursor for as long as it lives. Modern build: while it is shown the main thread is busy loading or
// making the world and may draw no frame for a while; the hang watchdog is told (platform/CrashHandler.h), so it waits
// longer before calling it a hang.
class WaitCursor {
public:
    WaitCursor() {
        HCURSOR wait = g_hWaitCursor;
        if (wait == NULL) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
            wait = SdlLoadCursor(IDC_WAIT);
#else
            wait = LoadCursorA(NULL, IDC_WAIT);
#endif
        }
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        m_previous = SdlGetCursor();
#else
        m_previous = GetCursor();
#endif
        m_wait = wait;
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        SdlSetCursor(wait);
#else
        SetCursor(wait);
#endif
#ifdef PIRATES_MODERN
        m_busy = true;
        NoteBusyForHangWatchdog(1);
#endif
    }
    ~WaitCursor() {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        SdlSetCursor(m_previous);
#else
        SetCursor(m_previous);
#endif
#ifdef PIRATES_MODERN
        SetBusy(false);
#endif
    }
    // The cursor back before the wait is over (the destructor sets it again).
    void Restore() {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        SdlSetCursor(m_previous);
#else
        SetCursor(m_previous);
#endif
#ifdef PIRATES_MODERN
        SetBusy(false);
#endif
    }
    // The wait cursor again after Restore.
    void Show() {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        SdlSetCursor(m_wait);
#else
        SetCursor(m_wait);
#endif
#ifdef PIRATES_MODERN
        SetBusy(true);
#endif
    }

private:
#ifdef PIRATES_MODERN
    void SetBusy(bool busy) {
        if (busy != m_busy) {
            m_busy = busy;
            NoteBusyForHangWatchdog(busy ? 1 : -1);
        }
    }
#endif
    HCURSOR m_previous;
    HCURSOR m_wait;
#ifdef PIRATES_MODERN
    bool m_busy;
#endif
};

void DrawHudTextLeft(const char* text, int x, int y, int colour, FFont* font);

// The larger component plus half the smaller.
inline int GetRoughDistanceFromComponents(int xDist, int yDist)
{
    if (yDist < 0) {
        yDist = -yDist;
    }
    if (xDist < 0) {
        xDist = -xDist;
    }
    if (yDist > xDist) {
        return (xDist + yDist * 2) / 2;
    }
    return (yDist + xDist * 2) / 2;
}

void SetCameraNearFar(NiCamera* camera, float nearPlane, float farPlane);
// The camera's near and far planes (camera in EAX in the original).
void GetCameraNearFar(NiCamera* camera, float* nearPlane, float* farPlane);
SceneModel* DrawHudModelSized(SceneModel* model, int left, int top, int size, int fullSize);
SceneModel* DrawHudModelAt(SceneModel* model, int left, int top, int scale);

inline int rand1(int max)
{
    if (max > 0) {
        return rand() % max;
    }
    return 0;
}

inline int Sign(int value)
{
    if (value > 0) {
        return 1;
    }
    return value < 0 ? -1 : 0;
}

void GetShipName(int shipIndex);
void GetNewShipName(int shipIndex);
int GetShipLaunchDirection(int cityIndex);
void ZeroTradeGoods(int shipIndex);
void InitShipGoodsFromCities(int shipIndex);
int CreateEmptyShip(int cityIndex);
int SpawnCareerShip(int startCity, eCareer career, int destinationCity);
void EndShipGroupMission(int shipIndex, int missionStatus);
int SpawnTradeShip(int homeCity);
int SpawnShip(int cityIndex, eShipType shipType);
int CreateVillainShip(int startingCity, int shipType);
int CreateTreasureFleetShip(int shipType, int xPosLo, int yPosLo);
void SpawnTreasureFleet();
void SelectNewTreasureShipCity();

#endif
