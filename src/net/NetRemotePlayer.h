#ifndef NET_NETREMOTEPLAYER_H
#define NET_NETREMOTEPLAYER_H

// Remote player tracking for the overworld: what we know about the other players' positions, ships and characters.
// The PvP session (NetSession) tracks one peer; this tracks multiple remote players for the full multiplayer vision.
// For Phase 1 (battle-only + character sync), this is a foundation for the overworld presence work.

#include "net/NetSession.h"

#define NET_REMOTE_PLAYER_COUNT 4  // the full multiplayer vision: up to 4 players

struct NetRemotePlayer {
    bool present;              // this slot is occupied
    char name[NET_NAME_LEN];   // the player's name
    unsigned char characterId; // their chosen character model (0 = default)
    int where;                 // eNetWhere: menu, pvp_menu, battle, or overworld (future)
    
    // Ship state (for overworld presence, Phase 1+)
    int shipType;              // g_ships[0].type equivalent
    int xPosHi, yPosHi;        // ship position (hi-res)
    int heading;               // ship heading (binary angle)
    int speed;                 // ship speed
    int hullDamage, sailDamage;
    int crewCount;
    int cannon;
    
    // Stats (for top pirates list, Phase 1+)
    int goldPlundered;
    int reputation;
    
    // Last update time (for staleness checks)
    unsigned int lastUpdateMs;
};

// The remote players' state (host and guest both track this)
extern NetRemotePlayer g_netRemotePlayers[NET_REMOTE_PLAYER_COUNT];

// Update a remote player from a NetView (called when STATUS arrives)
void Net_UpdateRemotePlayerFromView(int slot, const NetView* view);

// Clear a remote player slot (when they leave)
void Net_ClearRemotePlayer(int slot);

// Find a free slot for a remote player, or -1 if all slots are full
int Net_FindFreeRemotePlayerSlot();

// Get the local player's character ID (for sending in JOIN/WELCOME)
unsigned char Net_GetLocalCharacterId();

#endif // NET_NETREMOTEPLAYER_H