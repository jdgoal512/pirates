// Remote player tracking for the overworld: what we know about the other players' positions, ships and characters.
// For Phase 1 (battle-only + character sync), this is a foundation for the overworld presence work.

#include "net/NetRemotePlayer.h"

#include <string.h>

NetRemotePlayer g_netRemotePlayers[NET_REMOTE_PLAYER_COUNT];

void Net_UpdateRemotePlayerFromView(int slot, const NetView* view)
{
    if (slot < 0 || slot >= NET_REMOTE_PLAYER_COUNT) {
        return;
    }
    
    NetRemotePlayer* p = &g_netRemotePlayers[slot];
    p->present = view->peerPresent;
    if (!p->present) {
        return;
    }
    
    strcpy(p->name, view->peerName);
    p->characterId = view->peerCharacterId;
    p->where = view->peerWhere;
    
    // TODO: Sync ship state, stats, etc. from the game's ship data
    // For now, these are placeholder fields for Phase 2+
    p->shipType = 0;
    p->xPosHi = 0;
    p->yPosHi = 0;
    p->heading = 0;
    p->speed = 0;
    p->hullDamage = 0;
    p->sailDamage = 0;
    p->crewCount = 0;
    p->cannon = 0;
    p->goldPlundered = 0;
    p->reputation = 0;
    p->lastUpdateMs = 0; // TODO: use Net_NowMs() when available
}

void Net_ClearRemotePlayer(int slot)
{
    if (slot < 0 || slot >= NET_REMOTE_PLAYER_COUNT) {
        return;
    }
    memset(&g_netRemotePlayers[slot], 0, sizeof(g_netRemotePlayers[slot]));
}

int Net_FindFreeRemotePlayerSlot()
{
    for (int i = 0; i < NET_REMOTE_PLAYER_COUNT; i++) {
        if (!g_netRemotePlayers[i].present) {
            return i;
        }
    }
    return -1; // all slots full
}

unsigned char Net_GetLocalCharacterId()
{
    NetView view;
    Net_GetView(&view);
    return view.myCharacterId;
}