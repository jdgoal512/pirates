#ifndef NET_NETROSTER_H
#define NET_NETROSTER_H

// The host's saved characters (Phase 2, docs/features/multiplayer.md): in a serverless PvP game the host is the
// save authority for the characters that play on it. Each saved character is a slot keyed by the device token the
// player's machine generated (this header's Net_TokenGet), so a player who comes back is loaded as themselves
// instead of being made anew; a player with no token match is offered the roster over PKT_ROSTER and picks a slot
// or makes a new one (net/NetSession.cpp's JOIN/CHOOSE handlers). The roster lives in PvpRoster.ini beside the
// game's saves -- never in a career save, so joining a game never touches the client's own single-player data.
// Host side only: the guest sends its token in JOIN (net/NetSession.cpp) and never reads the roster.

#include "net/NetProto.h" // NET_ROSTER_MAX, the entry bound the roster and the wire packet share

// One saved character: the device token it belongs to and the identity. inUse is runtime only (its player is
// connected right now) and is never written to the file -- a roster loaded at start has nobody connected.
struct NetRosterSlot {
    char token[NET_TOKEN_LEN];
    char name[NET_NAME_LEN];
    unsigned char characterId; // ePlayerAppearance (game/PlayerAppearance.h)
    unsigned char flag;        // nationality, the wire's 0..4
    int inUse;
};

// This machine's device token, loaded from PvpDevice.ini or made on first run (16 hex digits). Net_SessionInit
// loads it; every side uses it (the guest's JOIN carries it, the host's roster keys by it).
const char* Net_TokenGet();
// The host's roster from PvpRoster.ini; called when hosting starts. A roster that cannot be read starts empty.
// Nobody is connected at start, so every slot loads free.
void Net_RosterLoad();
// The slot with this token, or -1.
int Net_RosterFind(const char* token);
// The slot for a token, for the host's JOIN handler. A slot already there keeps its saved identity unless the
// joiner created its character this session (created), when the joiner's name/characterId/flag replace it; a token
// with no slot is made from them. Writes the roster. Returns the slot's index (0..NET_ROSTER_MAX-1), or -1 when the
// roster is full.
int Net_RosterAssign(const char* token, const char* name, int characterId, int flag, int created);
// Marks a slot in use or free (the peer joining or leaving); runtime only, not written.
void Net_RosterSetInUse(int slot, int on);
// How many slots the roster holds, and one slot's data (for the view and the roster list chunk).
int Net_RosterCount();
void Net_RosterGet(int slot, NetRosterSlot* out);

#endif