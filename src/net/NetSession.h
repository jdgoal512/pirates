#ifndef NET_NETSESSION_H
#define NET_NETSESSION_H

// The PvP session: one game, one peer, on the game thread. Ported from DENYHAX's Pirates! PvP mod
// (github.com/DENYHAX/sidmeierspirates-pvp, MIT) -- the state machine, the handshake, the ping echo and the LAN
// discovery are its design (src/pvp.c's Session and net_thread). The mod ran all of it on its own thread behind a
// CRITICAL_SECTION, with the menu's commands queued between the threads; we own the game loop, so there is one
// thread, no lock, and the Net_Cmd* calls act at once.
//
// Not ported: the STUN public-IP probe (LAN-first), pvp.ini persistence, the window-title updates, and the battle
// and duel packets' handling -- the wire format for those is in NetProto.h, and the chunks that use them come
// later. What this does: hosting, joining, the JOIN/WELCOME/REJECT handshake, STATUS with the ping echo, LEAVE,
// and LAN discovery.

#include "net/NetProto.h"

#define NET_MAX_FOUND 8 // how many games the discovery list holds

enum eNetMode {
    NET_MODE_IDLE = 0,
    NET_MODE_HOSTING,   // waiting for a joiner (or, after a lost peer, waiting again)
    NET_MODE_JOINING,   // sending JOIN until the host answers
    NET_MODE_CONNECTED, // the handshake is done; STATUS flows every 250 ms
};

// What a game's menu reads: the session's state, copied out by Net_GetView.
struct NetFoundGame {
    char name[NET_NAME_LEN];
    char addr[64]; // ip:port
    int players;
};

struct NetView {
    int mode; // eNetMode
    int isHost;
    int port;
    char status[200]; // the last notable event, plain ASCII ("You are hosting on UDP port 27960.")
    char myName[NET_NAME_LEN];
    unsigned char myCharacterId; // this player's chosen character model (0 = default)
    int peerPresent;
    char peerName[NET_NAME_LEN];
    unsigned char peerCharacterId; // the peer's chosen character model (0 = default)
    char peerAddr[64]; // ip:port
    int peerWhere;      // eNetWhere
    int peerInBattle;
    unsigned int peerBattleMatch; // the match the peer is in, 0 = none
    int pingMs;               // the round trip to the peer, smoothed; -1 until measured
    int mirror;               // the host's mirror setting, echoed in STATUS
    NetMatchInfo armed;       // the match the host started that this side has not played yet (id 0 = none)
    int myFlag, peerFlag;     // nationality: 0 Spanish, 1 English, 2 French, 3 Dutch, 4 Pirate
    char lanIps[160];         // this machine's LAN addresses, comma separated
    int nFound;
    NetFoundGame found[NET_MAX_FOUND]; // the games LAN discovery has found
};

// Starts Winsock (a no-op elsewhere) so the first host/join does not pay for it. The game calls this at init.
void Net_SessionInit();
// Leaves any session, closes the sockets and cleans Winsock up. The game calls this at exit.
void Net_SessionShutdown();
// Every frame, from the game thread only: drains the socket, runs the discovery, retries the join, sends STATUS
// and drops a peer that has gone quiet.
void Net_SessionTick();

// Starts hosting on the port (27960 as the mod's default), leaving any session first.
void Net_CmdHost(int port);
// Joins "host" or "host:port" (the port defaults to NET_DEFAULT_PORT), leaving any session first.
void Net_CmdJoin(const char* addr);
// Ends the session, telling the peer (unless it is already gone).
void Net_CmdLeave();
void Net_CmdSetName(const char* name);
void Net_CmdSetFlag(int flag);  // nationality, 0..4
void Net_CmdSetMirror(int mirror);
// Turns LAN discovery on or off (the guest side's list of games to join).
void Net_CmdSetDiscovery(bool on);
// Sets this player's chosen character model (0 = default, from the signup sheet).
void Net_CmdSetCharacterId(unsigned char characterId);
// Where in the game this side is; carried by STATUS so the peer's screen can show it.
void Net_SetWhere(int where); // eNetWhere

// Copies the session out for the menu.
void Net_GetView(NetView* v);

#endif