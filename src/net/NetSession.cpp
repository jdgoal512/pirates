// The PvP session on the game thread. Ported from DENYHAX's Pirates! PvP mod (github.com/DENYHAX/sidmeierspirates-
// pvp, MIT): the Session struct, the handshake, the STATUS/ping exchange, the join retries, the peer-lost timeout
// and the LAN discovery are its design; the mod's CRITICAL_SECTION, command queue, STUN probe, pvp.ini writes,
// window-title updates and the battle/duel packet handling are not (see NetSession.h).
//
// The mod's net_thread ran every 5 ms on its own thread; Net_SessionTick is that loop's body, called from the
// game's frame loop instead. The timings are the mod's: JOIN every 500 ms with a 10 s timeout, STATUS every
// 250 ms, peer-lost after 6 s, discovery broadcasts every 1 s with a 3.5 s expiry.
//
// Phase 4's scaling (2026-12-28, wire version 7) took the session from the mod's 1:1 to N-player: the host is
// slot 0 and assigns joiners the lowest free slot (1..NET_PLAYERS_MAX-1), the host is the hub of membership (it
// sends the PKT_PEERS snapshots on every change, and the WELCOME embeds the joiner's first one) but the data path
// is a mesh -- every machine talks to every other player directly, STATUS and battles included. The roster's
// join-time identity assignment is scrapped with it: every joiner brings their own career save's identity and the
// host assigns no character (version 8 removed the ROSTER/CHOOSE packets and JOIN's token; the packet values stay
// as reserved holes).

#include "net/NetSession.h"

#ifdef PIRATES_PVP

#include "net/NetSock.h"

// Windows headers -- winsock's s_net macro would clobber this file's s_net.
void OutputDebugStringF(const char* format, ...);

#ifdef s_net
#undef s_net
#endif
#ifdef s_host
#undef s_host
#endif
#ifdef s_impno
#undef s_impno
#endif
#ifdef s_lh
#undef s_lh
#endif

#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>

// The sizes the wire format promises (NetProto.h): if a field ever changes shape, this fails here and not on the
// wire. The asserts live here, not in the header, because the header is included by builds that never compile the
// net code and cl 13.10 has no static_assert.
static_assert(sizeof(NetPktHdr) == 16, "NetPktHdr");
static_assert(sizeof(NetPktJoin) == 43, "NetPktJoin");
static_assert(sizeof(NetPktWelcome) == 219, "NetPktWelcome");
static_assert(sizeof(NetPktReject) == 20, "NetPktReject");
static_assert(sizeof(NetPktStatus) == 219, "NetPktStatus");
static_assert(sizeof(NetPktPeerInfo) == 57, "NetPktPeerInfo");
static_assert(sizeof(NetPktPeers) == 191, "NetPktPeers");
static_assert(sizeof(NetPktState) == 92, "NetPktState");
static_assert(sizeof(NetPktFire) == 84, "NetPktFire");
static_assert(sizeof(NetPktAnnounce) == 48, "NetPktAnnounce");
static_assert(sizeof(NetShipState) == 60, "NetShipState");
static_assert(sizeof(NetMatchInfo) == 17, "NetMatchInfo");
static_assert(sizeof(NetDuelSlice) == 8, "NetDuelSlice");
static_assert(sizeof(NetDuelArgs) == 48, "NetDuelArgs");
static_assert(sizeof(NetPktDuelReq) == 28, "NetPktDuelReq");
static_assert(sizeof(NetPktDuelStart) == 68, "NetPktDuelStart");
static_assert(sizeof(NetPktDuelWpn) == 24, "NetPktDuelWpn");
static_assert(sizeof(NetDuelFighterState) == 26, "NetDuelFighterState");
static_assert(sizeof(NetPktDuelIn) == 28, "NetPktDuelIn");
static_assert(sizeof(NetPktDuelState) == 76, "NetPktDuelState");
static_assert(sizeof(NetPktDuelEnd) == 36, "NetPktDuelEnd");

// Dead reckoning (the overworld's jerky peer ships): a peer's flagship position rides STATUS every 250 ms, so the
// view glides it between updates with the velocity the sender measures of its own flagship (NetPktStatus's
// velXHi/velYHi, hi-res units per second, from Net_SetPresence's per-frame samples -- true through turns, storms,
// sail damage, zoom and world-rate changes, and so from the first STATUS). Two bounds keep that honest.
// NET_DEADRECKON_MAX_VEL is the fastest a ship sails -- a couple of map cells a second at the fast world rate in
// the quickest hull -- so a received velocity beyond it is clamped, and a position jump much beyond it in one
// interval is a reposition (a rescue, a teleport), not motion, and the velocity drops rather than coast the peer
// off in the jump's direction. NET_DEADRECKON_MAX_ELAPSED_MS caps how far ahead the view extrapolates: a little
// over one STATUS interval, so a late or lost STATUS holds the ship near its true spot until the 6 s timeout
// frees the peer, instead of sailing it off across the map.
static const int NET_DEADRECKON_MAX_VEL = 10000000;        // hi-res units per second
static const int NET_DEADRECKON_MAX_ELAPSED_MS = 400;     // ms
// The drawn heading eases toward the received one over about one STATUS interval (field round 4), so a turning
// peer's hull turns smoothly instead of stepping a whole interval's turn at each update.
static const unsigned int NET_HEADING_EASE_MS = 250; // ms
// The presence feed's staleness bound (field round 4): the sailing loop feeds Net_SetPresence every frame, so a
// gap past this on the sender means the feed has stalled -- a pause menu blocks the loop while the net tick keeps
// sending STATUS -- and the STATUS reports the flagship's velocity as 0 rather than carrying a frozen estimate the
// peers would glide on and snap back at every update.
static const unsigned int NET_VEL_STALE_MS = 500; // ms

// The sword duel's capability byte, exchanged in JOIN/WELCOME/STATUS. The duel chunk sets this from the duel
// setting; until then this side says it cannot duel.
static int s_duelOn = 0;

// One other player in the session, by slot (0 the host, 1..3 a joiner). On the host's machine slot 0 is this side
// and never present; on a guest's it is the host. The joiner's JOIN and the membership snapshots fill an entry in,
// its STATUS keeps it fresh, and the 6 s timeout frees it.
struct NetPeerEntry {
    int present;
    NetAddr addr;
    char addrText[48];
    char name[NET_NAME_LEN];
    unsigned char characterId; // their chosen character model (0 = default)
    int flag;                  // their nationality, the wire's 0..4
    int duelOn;                // their sword-duel capability (JOIN/WELCOME/STATUS); 1 until known
    int where, inBattle;
    unsigned int battleMatch; // the match they are in, 0 = none
    int joinNoticePending;    // their join/welcome notice held for the first STATUS out of the menus, so the toast
                              // carries the name their save synced rather than the session's "Captain" default
    // Their overworld presence (Phase 3), from their STATUS while where says OVERWORLD or ASHORE.
    int xPosHi, yPosHi, shipType, heading;
    // The heading the view draws eases toward `heading` (field round 4): snapping it at each STATUS stepped a
    // turning peer's hull. These two anchor the current ease; from == to when it snaps (first presence, reposition).
    int headingFrom;
    unsigned int headingFromMs;
    int shipUpgrades, shipManeuverability, shipCannons; // their flagship's ship state (version 11), for a capture
    int plunder; // their plunder stat (version 13), for their row on the top pirates' list
    // Their chosen flag and sail emblem (version 13): bare file names from their STATUS, empty when they wear the
    // default. The textures stay on each install; the flagship's draw resolves them (sailing/FleetAndLandmarks.cpp).
    char flagName[NET_SKIN_NAME_LEN];
    char sailName[NET_SKIN_NAME_LEN];
    // Dead reckoning (the overworld's jerky peer ships): their flagship's velocity in hi-res units per second,
    // measured sender-side and adopted from their STATUS (capped, and dropped on a position jump -- a reposition,
    // not motion). The view extrapolates their position with it between updates, so the peer's ship moves smoothly
    // instead of teleporting a quarter-second of sailing at each 250 ms STATUS; the next STATUS snaps it back to
    // the true spot (the drift over one interval is small, and a turn self-corrects).
    int velXHi, velYHi;
    unsigned int lastPresenceMs; // when the current position arrived (the velocity's clock)
    NetMatchInfo armed; // their armed match, from their STATUS; the defending side's poll acts on a new id
    unsigned int lastRecv;                      // when their last packet arrived (the 6 s timeout's clock)
    unsigned int lastSentMs, lastSentAt;        // their last STATUS and when it arrived (the ping echo)
    int pingMs;                                 // the round trip to them, smoothed; -1 until measured
};

struct NetSessionState {
    int mode, isHost, port;
    int mySlot; // this side's slot in the session: 0 the host's, 1..3 a joiner's (from the WELCOME)
    char myName[NET_NAME_LEN];
    char status[200];
    unsigned char myCharacterId; // the player's chosen character model (0 = default)
    // The peer table (Phase 4's scaling): one entry per slot, 0..3. The host's machine keeps its guests in slots
    // 1..3 (slot 0 is this side); a guest keeps the host in slot 0 and its fellow guests in their slots. The
    // membership snapshots (the WELCOME's, then PKT_PEERS on every change) are the table's source; this side's own
    // slot is never marked present.
    NetPeerEntry peers[NET_PLAYERS_MAX];
    int nPeers; // present entries besides this side
    NetSocket sock; // the session's socket; NET_INVALID_SOCKET when closed
    // The battle's receive side: one battle per machine, match-gated, so one set of buffers. The peer's latest
    // STATE (the puppet's target), a ring of the peer's FIRE packets (the incoming broadsides, oldest first), and
    // the match the peer called off. The battle loop polls all three every frame; the ring's overflow drops the
    // oldest. Which peer they come from is the battle's counterpart: battlePeerSlot.
    NetShipState peerState;
    unsigned int peerStateAt;    // when the latest STATE arrived (0 = none yet)
    unsigned int lastStateSent;  // our last STATE, for the 20 Hz throttle (0 = none yet)
    NetFireRx peerFire[NET_FIRE_RX];
    int peerFireHead;  // the ring's next write slot
    int peerFireCount; // unread entries, up to NET_FIRE_RX
    unsigned int peerAbortMatch; // the match the peer called off (0 = none); Net_GetPeerAbort clears it
    int battlePeerSlot; // the slot the battle's packets go to, -1 = none; Net_CmdSetInBattle works it out (the
                        // peer whose armed or battle match is this one, else the id's minter, else the first peer)
                        // and a peer's STATUS saying it is in this match corrects it as it arrives
    // The duel chunk's handshake (Phase 2b): the guest's combat slice (host side, from its DUELREQ) and the duel
    // start (guest side, from DUELSTART). The duel is host-authoritative -- the host runs both fighters and streams
    // their state, the guest sends inputs and renders -- which for the mesh means a battle between the host and a
    // guest; a guest-against-guest battle runs its ship combat but no duel until the authority generalises (its
    // DUELIN would have no host to land on).
    NetDuelSlice peerDuelSlice; // the guest's combat slice (host side)
    int peerDuelSliceValid;     // 1 once the guest's DUELREQ has arrived
    NetDuelArgs duelStart;      // the duel's setup (guest side, from DUELSTART)
    unsigned int duelStartId;   // the match id of the duel start received (guest side), 0 = none
    // The duel sync (Phase 2b task 3): the two channels of the host-authoritative duel. The host runs the fight;
    // the guest's latest input comes in as DUELIN (host side) and the host's latest state of both fighters goes
    // out as DUELSTATE (guest side), each polled once a tick. DUELEND carries the outcome. The *Valid flags gate
    // the polls; the input is consumed on the read so each one is applied once.
    int duelInTick, duelInMove, duelInQueued; // the guest's latest DUELIN (host side)
    int duelInValid;
    NetDuelFighterState duelStateF[2]; // the host's latest DUELSTATE (guest side): 0 the host, 1 the guest
    unsigned int duelStateTick;        // the tick that state was for
    int duelStateValid;
    int duelEndValid;                                  // 1 once a DUELEND has arrived (guest side)
    int duelEndWonLost, duelEndPlayerCrew, duelEndEnemyCrew, duelEndFrames; // its outcome (guest side)
    int peerDuelWeapon; // the guest's weapon pick (host side, from DUELWPN), -1 = none yet
    // This side:
    unsigned int joinStarted, lastJoinSent, lastStatusSent;
    int myWhere;
    // This side's overworld presence (Phase 3), set by the sailing code via Net_SetPresence and carried by STATUS
    // while myWhere == NET_WHERE_OVERWORLD. The session never reads g_ships; the caller passes the flagship's state.
    int myXPosHi, myYPosHi, myShipType, myHeading;
    int myShipUpgrades, myShipManeuverability, myShipCannons; // the flagship's ship state (version 11)
    int myPlunder; // this side's plunder stat (version 13), fed by the sailing loop, carried by STATUS
    // This side's chosen flag and sail emblem (version 13), fed by the sailing loop beside the presence and
    // carried by STATUS: bare file names as the sails-and-flags page picked them (g_customFlagName/g_customSailName).
    char myFlagName[NET_SKIN_NAME_LEN];
    char mySailName[NET_SKIN_NAME_LEN];
    // The flagship's velocity, measured sender-side from Net_SetPresence's per-frame samples (version 13): the
    // position delta over each sample interval, EMA-smoothed, carried by STATUS so the peers' views glide this
    // side's flagship between updates. Only while myWhere == NET_WHERE_OVERWORLD; leaving it zeroes the estimate
    // (Net_SetWhere), so a moored or battling flagship does not coast the peers' views off.
    int myVelXHi, myVelYHi;
    unsigned int myVelSampleMs; // when the last velocity sample was taken (0 = no baseline yet)
    int myVelSampleX, myVelSampleY; // the position the last sample measured from
    int mirror;
    // This side's PvP session rules (version 9): the host's values, set by Net_CmdSetPvpRules and sent host-only
    // in STATUS; the guest's, adopted from the host's STATUS (its game layer reads them from the view -- they are
    // never written back into the guest's globals, so its Config.ini defaults stand).
    int pvpEnabled, pvpShipLoss, pvpVictorGold;
    unsigned int seq; // the header's packet counter (net_fill_hdr)
    int hostDifficulty; // the host's g_difficulty (0..4), sent in WELCOME; the guest applies it after its save load
    unsigned int inBattleMatch; // the match this side is in (the battle chunk sets it), 0 = none
    int myFlag;
    NetMatchInfo armed; // this side's armed match (the side that armed runs it at once); id 0 = none
    // The peer slot the armer picked to fight (the overworld attack's chosen flagship), -1 for none. Local only --
    // it never rides the wire (the target's STATUS says it is in the match, which corrects the counterpart like any
    // other); Net_CmdArmMatch validates and records it, Net_CmdSetInBattle runs the battle's packets to it when the
    // match is this side's own. It sits outside NetMatchInfo (a wire struct), so the memsets that clear armed carry
    // it along by hand at each site.
    int armedTargetSlot;
    unsigned int lastFoughtMatch; // the match this side fought: Net_GetArmedId filters it out of the peers' armed
                                  // ids, so a poll after the battle does not re-enter the spent match while the
                                  // peer's disarm is still in flight.
    unsigned int matchCounter; // this side's counter for armed matches; the id carries this side's slot in the
                               // top two bits (Phase 4's scaling), so no two machines' ids collide
    char lanIps[160];
    unsigned int lanAddrs[8]; // this machine's LAN addresses, in network order
    int nLan;
    // LAN discovery (the guest side)
    int discOn;
    NetSocket discSock;
    unsigned int discNext;
    NetFoundGame found[NET_MAX_FOUND];
    unsigned int foundSeen[NET_MAX_FOUND];
    int nFound;
};

static NetSessionState s_net;

// A town hint's sighting (docs/features/multiplayer.md Phase 4 task 4's decided shape): where and when this side
// last saw a peer's flagship on its own overworld. Keyed by the peer's slot; the most recent keeps until a new one
// (no expiry), and a session starts them empty (net_session_reset). The name is the peer's as it was when seen --
// they may have left or renamed since, and the barmaid's rumor still names them. No wire: you only know what you
// saw.
struct NetSighting {
    int valid;
    char name[NET_NAME_LEN];
    int city;           // the town nearest the spot
    unsigned int ticks; // g_elapsedGameTicks when seen
};
static NetSighting s_sightings[NET_PLAYERS_MAX];

static void net_peer_reset(int slot);
static int net_peer_draw_heading(const NetPeerEntry* e, unsigned int now);

// The sockets start out invalid (a zeroed handle is a valid socket number on POSIX), and the name has a default;
// every entry point calls this, so the order the game calls things in does not matter.
static void net_ensure_init()
{
    static bool inited;
    if (inited)
        return;
    inited = true;
    s_net.sock = NET_INVALID_SOCKET;
    s_net.discSock = NET_INVALID_SOCKET;
    s_net.mode = NET_MODE_IDLE;
    s_net.isHost = 0;
    s_net.mySlot = 0;
    s_net.battlePeerSlot = -1;
    s_net.armedTargetSlot = -1;
    s_net.myCharacterId = 0; // default character until the player chooses
    s_net.peerDuelWeapon = -1; // the guest's weapon pick, until its DUELWPN says otherwise
    s_net.pvpEnabled = 1;    // the session's rules default to on (menu/PvpMenu.h); the host's Config.ini values
                             // ride in with its first Net_CmdSetPvpRules, and a guest adopts them from STATUS
    for (int slot = 0; slot < NET_PLAYERS_MAX; slot++)
        net_peer_reset(slot);
    s_net.nPeers = 0;
    strcpy(s_net.myName, "Captain");
}

// The mod also logged each event; the game's log hookup comes with the menu chunk.
static void net_event(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s_net.status, sizeof s_net.status, fmt, ap);
    va_end(ap);
}

static void net_fill_hdr(NetPktHdr* h, int type)
{
    h->magic = NET_MAGIC;
    h->proto = NET_PROTO_VERSION;
    h->type = (unsigned char)type;
    h->pad = 0;
    h->seq = ++s_net.seq;
    h->sender_ms = Net_NowMs();
}

static void net_send_to(const NetAddr& to, const void* buf, int len)
{
    Net_SockSend(s_net.sock, to, buf, len);
}

// Frees a slot: the entry goes blank (its address stays -- a guest's host entry is the join target it re-joins,
// and a re-joining player overwrites the rest). The caller recomputes nPeers and does the bookkeeping around it.
static void net_peer_reset(int slot)
{
    NetPeerEntry* e = &s_net.peers[slot];
    e->present = 0;
    e->name[0] = 0;
    e->characterId = 0;
    e->flag = 0;
    e->duelOn = 1; // assume they can duel until a handshake says otherwise
    e->where = e->inBattle = 0;
    e->battleMatch = 0;
    e->joinNoticePending = 0;
    e->xPosHi = e->yPosHi = e->shipType = e->heading = 0;
    e->headingFrom = 0;
    e->headingFromMs = 0;
    e->shipUpgrades = e->shipManeuverability = e->shipCannons = 0;
    e->plunder = 0;
    e->flagName[0] = 0;
    e->sailName[0] = 0;
    e->velXHi = e->velYHi = 0;
    e->lastPresenceMs = 0;
    memset(&e->armed, 0, sizeof e->armed);
    e->lastRecv = 0;
    e->lastSentMs = 0;
    e->lastSentAt = 0;
    e->pingMs = -1;
}

static void net_reset_peers()
{
    for (int slot = 0; slot < NET_PLAYERS_MAX; slot++)
        net_peer_reset(slot);
    s_net.nPeers = 0;
}

static int net_count_peers()
{
    int n = 0;
    for (int slot = 0; slot < NET_PLAYERS_MAX; slot++)
        if (s_net.peers[slot].present && slot != s_net.mySlot)
            n++;
    return n;
}

// The lowest-slot peer besides this side, or -1: the two-player reading of the session, for the view's flat peer*
// fields and the fallbacks that want "any peer".
static int net_first_peer()
{
    for (int slot = 0; slot < NET_PLAYERS_MAX; slot++)
        if (s_net.peers[slot].present && slot != s_net.mySlot)
            return slot;
    return -1;
}

static int net_find_peer_by_addr(const NetAddr& from)
{
    for (int slot = 0; slot < NET_PLAYERS_MAX; slot++) {
        NetPeerEntry* e = &s_net.peers[slot];
        if (!e->present || slot == s_net.mySlot)
            continue;
        if (e->addr.ip == from.ip && e->addr.port == from.port)
            return slot;
    }
    return -1;
}

// The battle's counterpart's address, NULL when there is none (no battle, or its counterpart is gone): the
// STATE/FIRE/ABORT and duel packets go there rather than to "the peer", as the mesh has several.
static const NetAddr* net_battle_addr()
{
    if (s_net.battlePeerSlot < 0 || s_net.battlePeerSlot >= NET_PLAYERS_MAX)
        return NULL;
    NetPeerEntry* e = &s_net.peers[s_net.battlePeerSlot];
    if (!e->present)
        return NULL;
    return &e->addr;
}

// Is any peer's armed match this id? (The DUELREQ's gate: a guest-armed attack's DUELREQ goes out as soon as the
// guest is in the battle, which can be before this side's poll has acted on the armed STATUS -- though the armed
// STATUS precedes it on the wire, Net_CmdArmMatch sends it at once.)
static bool net_peer_armed(unsigned int match)
{
    for (int slot = 0; slot < NET_PLAYERS_MAX; slot++) {
        NetPeerEntry* e = &s_net.peers[slot];
        if (e->present && slot != s_net.mySlot && e->armed.id == match)
            return true;
    }
    return false;
}

// The membership snapshot in: the joiners listed become entries (a new one gets a grace until its first STATUS, so
// the timeout cannot kill a just-announced peer), the joiners not listed are free again. This side's own slot is
// left alone (it knows its own) and the host's entry is not in the snapshots (a guest's host entry is the
// WELCOME itself).
// `notify`: fire the membership notices on the present<->absent transitions. The host's PKT_PEERS snapshot passes
// true (a change to announce); the joiner's WELCOME-embedded first roster passes false -- those peers were already
// here when this side joined, so there is no "join" to announce.
static void net_apply_snapshot(const NetPktPeerInfo* p, int count, bool notify)
{
    bool listed[NET_PLAYERS_MAX];
    memset(listed, 0, sizeof listed);
    for (int i = 0; i < count && i < NET_PLAYERS_MAX - 1; i++) {
        int slot = p[i].slot;
        if (slot < 1 || slot >= NET_PLAYERS_MAX || slot == s_net.mySlot)
            continue;
        listed[slot] = true;
        NetPeerEntry* e = &s_net.peers[slot];
        if (!e->present) {
            e->present = 1;
            e->lastRecv = Net_NowMs();
            e->pingMs = -1;
            e->lastSentMs = 0;
            e->lastSentAt = 0;
            if (notify)
                net_event("%s joined your game.", p[i].name);
        }
        snprintf(e->name, sizeof e->name, "%s", p[i].name);
        // The address: the snapshot's text, resolved to the endpoint (a dotted quad on the LAN).
        char ip[32];
        int port = NET_DEFAULT_PORT;
        snprintf(ip, sizeof ip, "%s", p[i].addr);
        char* colon = strrchr(ip, ':');
        if (colon) {
            *colon = 0;
            port = atoi(colon + 1);
        }
        NetAddr addr;
        if (Net_AddrResolve(ip, port, &addr))
            e->addr = addr;
        snprintf(e->addrText, sizeof e->addrText, "%s", p[i].addr);
    }
    for (int slot = 1; slot < NET_PLAYERS_MAX; slot++)
        if (!listed[slot] && s_net.peers[slot].present && slot != s_net.mySlot) {
            if (notify) {
                char nm[NET_NAME_LEN];
                snprintf(nm, sizeof nm, "%s", s_net.peers[slot].name);
                net_event("%s left your game.", nm[0] ? nm : "The other player");
            }
            net_peer_reset(slot);
        }
    s_net.nPeers = net_count_peers();
}

// The host's membership snapshot out, to every connected player three times (the UDP loss insurance the LEAVE
// had): on every change -- a join, a leave, a timeout. The guests apply it as their table; the host's own table
// it does not touch (the host is the snapshot's author).
static void net_send_peers()
{
    if (!s_net.isHost)
        return;
    NetPktPeers p;
    memset(&p, 0, sizeof p);
    net_fill_hdr(&p.h, PKT_PEERS);
    for (int slot = 1; slot < NET_PLAYERS_MAX; slot++) {
        NetPeerEntry* e = &s_net.peers[slot];
        if (!e->present)
            continue;
        int n = p.count;
        snprintf(p.p[n].name, sizeof p.p[n].name, "%s", e->name);
        p.p[n].slot = (unsigned char)slot;
        snprintf(p.p[n].addr, sizeof p.p[n].addr, "%s", e->addrText);
        p.count = n + 1;
    }
    for (int i = 0; i < 3; i++) {
        for (int slot = 0; slot < NET_PLAYERS_MAX; slot++) {
            NetPeerEntry* e = &s_net.peers[slot];
            if (e->present && slot != s_net.mySlot)
                net_send_to(e->addr, &p, sizeof p);
        }
    }
}

static void net_send_status()
{
    NetPktStatus p;
    memset(&p, 0, sizeof p);
    net_fill_hdr(&p.h, PKT_STATUS);
    snprintf(p.name, sizeof p.name, "%s", s_net.myName);
    p.where = (unsigned char)s_net.myWhere;
    p.inBattle = (unsigned char)(s_net.inBattleMatch != 0);
    p.isHost = (unsigned char)s_net.isHost;
    p.flag = (unsigned char)s_net.myFlag;
    p.slot = (unsigned char)s_net.mySlot;
    p.characterId = s_net.myCharacterId;
    p.duel = (unsigned char)s_duelOn;
    p.battleMatch = s_net.inBattleMatch;
    // armed goes both ways: either side can arm a match at the overworld attack, and the receive side already
    // acts on a peer's armed id regardless of direction. The mirror flag and the PvP rules stay host-only (the
    // guest tracks them).
    p.armed = s_net.armed;
    if (s_net.isHost) {
        p.mirror = s_net.mirror;
        p.pvpEnabled = (unsigned char)(s_net.pvpEnabled != 0);
        p.pvpShipLoss = (unsigned char)(s_net.pvpShipLoss != 0);
        p.pvpVictorGold = (unsigned short)(s_net.pvpVictorGold < 0 ? 0
                                                                : s_net.pvpVictorGold > PVP_VICTOR_GOLD_MAX
                                                                    ? PVP_VICTOR_GOLD_MAX : s_net.pvpVictorGold);
    }
    // boardMatch/boardHostWins stay 0: the boarding chunk fills them.
    // The overworld presence (Phase 3): the sender's flagship, so the peer's map can draw it. Only the receiver acts
    // on it while the where says NET_WHERE_OVERWORLD; otherwise it rides along unused.
    p.xPosHi = s_net.myXPosHi;
    p.yPosHi = s_net.myYPosHi;
    p.shipType = s_net.myShipType;
    p.heading = (unsigned int)s_net.myHeading;
    p.shipUpgrades = (unsigned char)s_net.myShipUpgrades;
    p.shipManeuverability = (unsigned char)s_net.myShipManeuverability;
    p.shipCannons = (unsigned char)s_net.myShipCannons;
    p.plunder = (unsigned int)(s_net.myPlunder > 0 ? s_net.myPlunder : 0);
    // The flagship's velocity (version 13): measured sender-side in Net_SetPresence from its own per-frame motion,
    // so the peers' views glide it between the 250 ms updates. Only meaningful while sailing the overworld -- the
    // estimate zeroes on leaving it (Net_SetWhere) and the receiver ignores it otherwise.
    if (s_net.myWhere == NET_WHERE_OVERWORLD) {
        // The presence feed's clock (field round 4): the sailing loop feeds Net_SetPresence every frame, so a gap
        // past NET_VEL_STALE_MS means the feed has stalled -- a pause menu blocks the sailing loop while the net
        // tick keeps sending STATUS, and the frozen estimate would glide the peers' view of this flagship forward
        // and snap it back at every update. Report it standing still instead, and drop the sample baseline so the
        // next feed re-baselines from where the ship actually is.
        unsigned int nowMs = Net_NowMs();
        if (s_net.myVelSampleMs != 0 && nowMs - s_net.myVelSampleMs > NET_VEL_STALE_MS) {
            s_net.myVelXHi = s_net.myVelYHi = 0;
            s_net.myVelSampleMs = 0;
        }
        p.velXHi = s_net.myVelXHi;
        p.velYHi = s_net.myVelYHi;
    }
    // The chosen flag and sail emblem (version 13): bare file names as the sails-and-flags page picked them; the
    // textures stay on each install, so a name the receiver has no file for draws this hull as the pirate default.
    snprintf(p.flagName, sizeof p.flagName, "%s", s_net.myFlagName);
    snprintf(p.sailName, sizeof p.sailName, "%s", s_net.mySailName);
    // To every peer, each with its own echo -- the ping is per-peer in the mesh.
    for (int slot = 0; slot < NET_PLAYERS_MAX; slot++) {
        NetPeerEntry* e = &s_net.peers[slot];
        if (!e->present || slot == s_net.mySlot)
            continue;
        p.echoMs = e->lastSentMs;
        p.echoHold = e->lastSentMs ? Net_NowMs() - e->lastSentAt : 0;
        net_send_to(e->addr, &p, sizeof p);
    }
}

// The battle's receive side goes when its counterpart does: the last STATE, the unread broadsides, the call-off,
// and the duel sync with them (any input, state or outcome in flight is from the duel that just ended).
static void net_free_battle_receive()
{
    s_net.peerStateAt = 0;
    s_net.peerFireHead = 0;
    s_net.peerFireCount = 0;
    s_net.peerAbortMatch = 0;
    s_net.lastStateSent = 0;
    s_net.peerDuelSliceValid = 0;
    s_net.duelStartId = 0;
    s_net.duelInValid = 0;
    s_net.duelStateValid = 0;
    s_net.duelEndValid = 0;
    s_net.peerDuelWeapon = -1;
}

// The session's state goes: the table, this side's armed match and the fought-match filter, and the battle's
// receive side. inBattleMatch is the battle chunk's own -- it notices the peer gone through Net_GetView and ends
// the battle itself.
static void net_session_reset()
{
    net_reset_peers();
    // The town hints go with the session: a new one starts them empty, so a past session's sightings never leak
    // into the next's taverns.
    for (int slot = 0; slot < NET_PLAYERS_MAX; slot++)
        s_sightings[slot].valid = 0;
    s_net.mySlot = 0;
    s_net.battlePeerSlot = -1;
    memset(&s_net.armed, 0, sizeof s_net.armed);
    s_net.armedTargetSlot = -1;
    s_net.lastFoughtMatch = 0;
    net_free_battle_receive();
}

static void net_close_socket()
{
    Net_SockClose(s_net.sock);
}

// The machine's own LAN addresses, for the subnet broadcasts (Net_CollectLanIps: gethostname, resolved, minus
// loopback and link-local, minus duplicates).
static void net_collect_lan_ips()
{
    s_net.nLan = Net_CollectLanIps(s_net.lanIps, (int)sizeof s_net.lanIps, s_net.lanAddrs, 8);
}

// A loopback address (127.x; s_addr is in network order, so the first octet is the first byte in memory). A join
// from one is a join from this machine.
static bool net_is_loopback(unsigned int ipNetworkOrder)
{
    return ((const unsigned char*)&ipNetworkOrder)[0] == 127;
}

// The snapshot address of a joiner whose table address is loopback: loopback is loopback to every other player,
// so the snapshots they apply must carry an address they can reach -- this machine's LAN addresses (net_host
// collected them), one on the same /24 as a connected peer if there is one (the peers the joiner must reach
// directly), else the machine's first; the port is the joiner's session socket's, the one its packets come from.
static NetAddr net_snapshot_addr(const NetAddr& from)
{
    int pick = -1;
    for (int s = 1; s < NET_PLAYERS_MAX && pick < 0; s++) {
        NetPeerEntry* o = &s_net.peers[s];
        if (!o->present)
            continue;
        const unsigned char* p = (const unsigned char*)&o->addr.ip;
        for (int i = 0; i < s_net.nLan; i++) {
            const unsigned char* l = (const unsigned char*)&s_net.lanAddrs[i];
            if (l[0] == p[0] && l[1] == p[1] && l[2] == p[2]) {
                pick = i;
                break;
            }
        }
    }
    if (pick < 0 && s_net.nLan > 0)
        pick = 0;
    NetAddr out = from;
    if (pick >= 0)
        out.ip = s_net.lanAddrs[pick];
    return out;
}

// Finishes a join: the slot is the joiner's (assigned here, the lowest free one -- the caller's), its identity is
// what its JOIN brought (the host assigns no character: the save-rooted session's every joiner brings their own
// career save), and the WELCOME carries the slot, this side's identity, the duel capability, the difficulty and
// the membership snapshot the joiner starts with. Then the snapshot goes to everyone else, whose table grows by
// the new player.
static void net_accept_join(int slot, const NetPktJoin* j, const NetAddr& from)
{
    NetPeerEntry* e = &s_net.peers[slot];
    e->present = 1;
    e->addr = from;
    Net_AddrText(from, e->addrText, (int)sizeof e->addrText);
    snprintf(e->name, sizeof e->name, "%s", j->name);
    e->characterId = j->characterId;
    e->flag = j->flag <= 4 ? j->flag : 4;
    e->duelOn = j->duel;
    e->lastRecv = Net_NowMs();
    e->pingMs = -1;
    // A join from loopback is a join from this machine: the table keeps the loopback endpoint (the host talks to
    // such a joiner on loopback, and so does it talk back -- strict matches both ways), while the snapshot text
    // gets an address the other players can reach (net_snapshot_addr). A join also changes who is in, so every
    // loopback joiner's snapshot address is recomputed with the new player in view -- a joiner that arrived
    // before a peer on its subnet may now have a better match.
    if (net_is_loopback(from.ip)) {
        NetAddr pub = net_snapshot_addr(from);
        Net_AddrText(pub, e->addrText, (int)sizeof e->addrText);
    }
    for (int s = 1; s < NET_PLAYERS_MAX; s++)
        if (s_net.peers[s].present && s != slot && net_is_loopback(s_net.peers[s].addr.ip)) {
            NetAddr pub = net_snapshot_addr(s_net.peers[s].addr);
            Net_AddrText(pub, s_net.peers[s].addrText, (int)sizeof s_net.peers[s].addrText);
        }
    s_net.nPeers = net_count_peers();
    NetPktWelcome w;
    memset(&w, 0, sizeof w);
    net_fill_hdr(&w.h, PKT_WELCOME);
    snprintf(w.name, sizeof w.name, "%s", s_net.myName);
    w.duel = (unsigned char)s_duelOn;
    w.characterId = s_net.myCharacterId;
    w.difficulty = (unsigned char)s_net.hostDifficulty;
    w.slot = (unsigned char)slot;
    // The snapshot the joiner starts with: every other joiner, the host's entry being the WELCOME itself.
    for (int s = 1; s < NET_PLAYERS_MAX; s++) {
        NetPeerEntry* o = &s_net.peers[s];
        if (!o->present || s == slot)
            continue;
        int n = w.count;
        snprintf(w.p[n].name, sizeof w.p[n].name, "%s", o->name);
        w.p[n].slot = (unsigned char)s;
        snprintf(w.p[n].addr, sizeof w.p[n].addr, "%s", o->addrText);
        w.count = n + 1;
    }
    net_send_to(from, &w, sizeof w);
    s_net.mode = NET_MODE_CONNECTED;
    // The notice waits for the joiner's first STATUS out of the menus (field round 4): they join from the main menu
    // before their save loads, so this JOIN's name can still be the session's "Captain" default. The STATUS handler
    // fires it once their where leaves the menu states -- by then PvpSyncIdentity has run and the name is real.
    e->joinNoticePending = 1;
    net_send_peers();
}

static void net_handle_packet(const unsigned char* buf, int len, const NetAddr& from)
{
    if (len < (int)sizeof(NetPktHdr))
        return;
    const NetPktHdr* h = (const NetPktHdr*)buf;
    if (h->magic != NET_MAGIC)
        return;
    if (h->proto != NET_PROTO_VERSION) {
        // The mod checked a text_sha hash of the game's text here, for interoperating across its builds; ours is
        // ours-to-ours, so the protocol byte is the whole check.
        if (s_net.isHost && h->type == PKT_JOIN) {
            NetPktReject r;
            net_fill_hdr(&r.h, PKT_REJECT);
            r.reason = REJ_VERSION;
            net_send_to(from, &r, sizeof r);
        }
        return;
    }

    if (s_net.isHost && h->type == PKT_DISCOVER) {
        NetPktAnnounce a;
        memset(&a, 0, sizeof a);
        net_fill_hdr(&a.h, PKT_ANNOUNCE);
        snprintf(a.name, sizeof a.name, "%s", s_net.myName);
        a.players = 1 + net_count_peers();
        a.port = s_net.port;
        net_send_to(from, &a, sizeof a);
        return;
    }

    // The join: the host's, from any address. A known peer's address re-joining (its JOIN outliving a timeout on
    // one side or the other) is a join again: its old entry is already free, so this mints it a slot afresh.
    if (s_net.isHost && h->type == PKT_JOIN && len >= (int)sizeof(NetPktJoin)) {
        const NetPktJoin* j = (const NetPktJoin*)buf;
        int slot = -1;
        for (int s = 1; s < NET_PLAYERS_MAX; s++)
            if (!s_net.peers[s].present) {
                slot = s;
                break;
            }
        if (slot < 0) {
            NetPktReject r;
            net_fill_hdr(&r.h, PKT_REJECT);
            r.reason = REJ_FULL;
            net_send_to(from, &r, sizeof r);
            return;
        }
        net_accept_join(slot, j, from);
        return;
    }

    // From here on the session's own packets: from a peer in the table, or -- on a guest -- from the host it is
    // joining (its WELCOME and REJECT, before or after the table knows it).
    int slot = net_find_peer_by_addr(from);
    bool fromHost = !s_net.isHost && slot < 0 && from.ip == s_net.peers[0].addr.ip
                    && from.port == s_net.peers[0].addr.port;
    if (slot < 0 && !fromHost) {
        return; // an address the session does not know
    }
    NetPeerEntry* src = slot >= 0 ? &s_net.peers[slot] : &s_net.peers[0];
    src->lastRecv = Net_NowMs();
    int fromSlot = slot >= 0 ? slot : 0;

    switch (h->type) {
    case PKT_WELCOME:
        // The host's answer to the JOIN: the slot, the host's identity, the duel capability and the difficulty,
        // and the membership snapshot the joiner starts with. The joiner's own identity is what it brought --
        // the host assigns no character (the roster's assignment is scrapped with version 7).
        if (!s_net.isHost && fromHost && len >= (int)sizeof(NetPktWelcome)) {
            const NetPktWelcome* w = (const NetPktWelcome*)buf;
            s_net.mySlot = w->slot >= 1 && w->slot < NET_PLAYERS_MAX ? w->slot : 1;
            NetPeerEntry* e = &s_net.peers[0];
            e->present = 1;
            e->addr = from;
            Net_AddrText(from, e->addrText, (int)sizeof e->addrText);
            snprintf(e->name, sizeof e->name, "%s", w->name);
            e->characterId = w->characterId;
            e->duelOn = w->duel;
            e->lastRecv = Net_NowMs();
            e->pingMs = -1;
            s_net.hostDifficulty = w->difficulty; // the guest applies it after its save load
            s_net.mode = NET_MODE_CONNECTED;
            s_net.nPeers = net_count_peers();
            net_apply_snapshot(w->p, w->count, false); // the roster this side joins into: already here, not a "join"
            // The notice waits for the host's first STATUS out of the menus (field round 4): the host may still be
            // loading its save when the WELCOME goes out, and its name then is the "Captain" default. The STATUS
            // handler fires it once the host's where leaves the menu states -- by then the name is real.
            e->joinNoticePending = 1;
        }
        break;
    case PKT_REJECT:
        if (!s_net.isHost && fromHost && len >= (int)sizeof(NetPktReject)) {
            int reason = ((const NetPktReject*)buf)->reason;
            net_event(reason == REJ_FULL ? "That game is full." : "That game runs a different version.");
            net_close_socket();
            s_net.mode = NET_MODE_IDLE;
            net_session_reset();
        }
        break;
    case PKT_LEAVE:
        if (fromSlot == 0 && !s_net.isHost) {
            // The host left: the session is over for this side.
            char nm[NET_NAME_LEN];
            snprintf(nm, sizeof nm, "%s", s_net.peers[0].name);
            net_event("%s closed the game.", nm[0] ? nm : "The host");
            net_close_socket();
            s_net.mode = NET_MODE_IDLE;
            net_session_reset();
        } else if (fromSlot > 0) {
            char nm[NET_NAME_LEN];
            bool wasPresent = s_net.peers[fromSlot].present;
            snprintf(nm, sizeof nm, "%s", s_net.peers[fromSlot].name);
            net_peer_reset(fromSlot);
            s_net.nPeers = net_count_peers();
            if (fromSlot == s_net.battlePeerSlot) {
                net_free_battle_receive();
                s_net.battlePeerSlot = -1;
            }
            // The notice goes to every machine, not just the host: a guest losing a fellow guest hears it too.
            // Gated on the slot having been present, so a snapshot that already freed this peer (the host's next
            // snapshot corrects anyone who missed this packet) does not announce the leave twice.
            if (wasPresent)
                net_event("%s left your game.", nm[0] ? nm : "The other player");
            if (s_net.isHost) {
                net_send_peers();
                if (s_net.nPeers == 0) {
                    s_net.mode = NET_MODE_HOSTING;
                    memset(&s_net.armed, 0, sizeof s_net.armed);
                    s_net.armedTargetSlot = -1;
                    s_net.lastFoughtMatch = 0;
                }
            }
        }
        break;
    case PKT_STATUS:
        if (len >= (int)sizeof(NetPktStatus) && s_net.mode == NET_MODE_CONNECTED) {
            const NetPktStatus* p = (const NetPktStatus*)buf;
            NetPeerEntry* e = &s_net.peers[fromSlot];
            unsigned int now = Net_NowMs();
            bool hadPresence = e->lastPresenceMs != 0; // their first STATUS this session snaps the heading, not eases it
            int reposition = 0;                        // a position jump: not motion, and not a turn either
            // Dead reckoning (version 13): the peer's velocity is measured sender-side from its own per-frame
            // motion and rides STATUS, so the view glides their flagship between the 250 ms updates instead of
            // snapping a quarter-second of sailing at each one -- turns, storms, sail damage, zoom and world-rate
            // changes are all in it, and it is true from the first STATUS. Adopted as it comes, clamped to the
            // fastest a ship sails; and a position jump longer than any ship sails in one interval is a reposition
            // (a rescue, a teleport), not motion, so the velocity drops and the flagship holds its true spot for
            // the one interval rather than coasting off in the jump's direction. A peer not sailing the overworld
            // carries no velocity (its side zeroes it), so its hull holds still.
            if (p->where == NET_WHERE_OVERWORLD) {
                int vx = p->velXHi;
                int vy = p->velYHi;
                if (vx > NET_DEADRECKON_MAX_VEL)
                    vx = NET_DEADRECKON_MAX_VEL;
                else if (vx < -NET_DEADRECKON_MAX_VEL)
                    vx = -NET_DEADRECKON_MAX_VEL;
                if (vy > NET_DEADRECKON_MAX_VEL)
                    vy = NET_DEADRECKON_MAX_VEL;
                else if (vy < -NET_DEADRECKON_MAX_VEL)
                    vy = -NET_DEADRECKON_MAX_VEL;
                if (e->where == NET_WHERE_OVERWORLD && e->lastPresenceMs != 0) {
                    int dt = (int)(now - e->lastPresenceMs);
                    if (dt >= 50) {
                        int dx = p->xPosHi - e->xPosHi;
                        int dy = p->yPosHi - e->yPosHi;
                        int maxStep = (int)((long long)NET_DEADRECKON_MAX_VEL * dt / 1000);
                        if (dx > maxStep || dx < -maxStep || dy > maxStep || dy < -maxStep) {
                            vx = vy = 0;
                            reposition = 1; // a rescue's jump is not a turn: the heading's ease snaps with it
                        }
                    }
                }
                e->velXHi = vx;
                e->velYHi = vy;
            } else {
                e->velXHi = e->velYHi = 0;
            }
            e->lastPresenceMs = now;
            snprintf(e->name, sizeof e->name, "%s", p->name);
            snprintf(e->flagName, sizeof e->flagName, "%s", p->flagName);
            snprintf(e->sailName, sizeof e->sailName, "%s", p->sailName);
            e->characterId = p->characterId;
            e->flag = p->flag <= 4 ? p->flag : 4;
            e->duelOn = p->duel ? 1 : 0;
            e->where = p->where;
            e->inBattle = p->inBattle;
            e->battleMatch = p->battleMatch;
            e->xPosHi = p->xPosHi;
            e->yPosHi = p->yPosHi;
            e->shipType = p->shipType;
            // The heading's ease (field round 4): it runs from the heading drawn this instant toward the received
            // one over NET_HEADING_EASE_MS along the shortest arc (net_peer_draw_heading); snapping it here stepped
            // a turning peer's hull a whole interval's turn. The ease snaps on their first STATUS and on a
            // reposition's jump, where gliding would show a hull swinging across the map.
            if (!hadPresence || reposition)
                e->headingFrom = (int)p->heading;
            else
                e->headingFrom = net_peer_draw_heading(e, now); // the hull's true heading now, from the old target
            e->heading = (int)p->heading;
            e->headingFromMs = now;
            e->shipUpgrades = p->shipUpgrades;
            // The handling clamp, as the flag's above: 0-4 is all the Ship's maneuverability means.
            e->shipManeuverability = p->shipManeuverability > 4 ? 4 : p->shipManeuverability;
            e->shipCannons = p->shipCannons;
            e->plunder = (int)p->plunder;
            e->lastSentMs = h->sender_ms;
            e->lastSentAt = now;
            if (p->echoMs) {
                // The peer echoed the sender_ms of the last STATUS we sent it, and how long ago it heard it; what
                // is left over is the round trip. Smoothed as the mod smoothed it, per peer now.
                int rtt = (int)(now - p->echoMs - p->echoHold);
                if (rtt >= 0 && rtt < 10000)
                    e->pingMs = e->pingMs < 0 ? rtt : (e->pingMs * 3 + rtt) / 4;
            }
            if (!s_net.isHost && fromSlot == 0) {
                s_net.mirror = p->mirror; // the guest tracks the host's mirror
                // ... and the host's PvP rules (version 9): the guest's game layer reads them from the view; they
                // are not written into the guest's globals (its Config.ini defaults stand).
                s_net.pvpEnabled = p->pvpEnabled != 0;
                s_net.pvpShipLoss = p->pvpShipLoss != 0;
                s_net.pvpVictorGold = p->pvpVictorGold > PVP_VICTOR_GOLD_MAX ? PVP_VICTOR_GOLD_MAX
                                                                             : p->pvpVictorGold;
            }
            e->armed = p->armed;
            // The held join notice (field round 4): fires on the peer's first STATUS whose where has left the menu
            // states. By then PvpSyncIdentity has run (it precedes the sailing loop that sets the where), so the
            // name in the toast is the player's real one rather than the session's "Captain" default.
            if (e->joinNoticePending && e->where != NET_WHERE_MENU && e->where != NET_WHERE_PVP_MENU) {
                e->joinNoticePending = 0;
                if (s_net.isHost)
                    net_event("%s joined your game.", e->name);
                else
                    net_event("You joined %s's game.", e->name);
            }
            // The battle counterpart's self-heal: a peer saying it is in this side's match is the counterpart.
            if (s_net.inBattleMatch != 0 && p->battleMatch == s_net.inBattleMatch)
                s_net.battlePeerSlot = fromSlot;
        }
        break;
    case PKT_STATE:
        // The counterpart's ship state for our puppet, 20 Hz. Only the match we are in: another match's states
        // are the peer's from before, or a different battle.
        if (len >= (int)sizeof(NetPktState) && s_net.inBattleMatch != 0) {
            const NetPktState* p = (const NetPktState*)buf;
            if (p->match == s_net.inBattleMatch) {
                s_net.peerState = p->s;
                s_net.peerStateAt = Net_NowMs();
            }
        }
        break;
    case PKT_FIRE:
        // A broadside the counterpart started: into the ring, oldest kept. The battle reads them out and resolves
        // the hits against its own ship -- damage is owner-authoritative.
        if (len >= (int)sizeof(NetPktFire) && s_net.inBattleMatch != 0) {
            const NetPktFire* p = (const NetPktFire*)buf;
            if (p->match == s_net.inBattleMatch) {
                NetFireRx* rx = &s_net.peerFire[s_net.peerFireHead];
                rx->match = p->match;
                rx->fireSeq = p->fire_seq;
                rx->ship = p->s;
                s_net.peerFireHead = (s_net.peerFireHead + 1) % NET_FIRE_RX;
                if (s_net.peerFireCount < NET_FIRE_RX)
                    s_net.peerFireCount++;
            }
        }
        break;
    case PKT_ABORT:
        if (len >= (int)sizeof(NetPktAbort) && s_net.inBattleMatch != 0) {
            const NetPktAbort* p = (const NetPktAbort*)buf;
            if (p->match == s_net.inBattleMatch)
                s_net.peerAbortMatch = p->match;
        }
        break;
    case PKT_DUELREQ:
        // The non-authority's combat slice, sent once it is in the battle (the duel chunk), so the authority has it
        // ready for the duel the boarding forces. This side's match, or a peer's armed match: a guest-armed attack's
        // DUELREQ goes out as soon as the guest is in the battle, which can be before this side's poll has armed
        // the match -- the armed STATUS precedes it on the wire (Net_CmdArmMatch sends it at once). A repeat for
        // the same match just refreshes the slice. No role gate here: the slice can land before this side's battle
        // counterpart is worked out (Net_IsDuelAuthority reads that), and only the authority polls the slice --
        // one stored on the wrong side is inert. The packet reaches the counterpart alone (unicast to the battle's
        // address), which once its battle is set is the authority.
        if (len >= (int)sizeof(NetPktDuelReq) && s_net.mode == NET_MODE_CONNECTED) {
            const NetPktDuelReq* p = (const NetPktDuelReq*)buf;
            if (p->match == s_net.inBattleMatch || net_peer_armed(p->match)) {
                s_net.peerDuelSlice = p->slice;
                s_net.peerDuelSliceValid = 1;
            }
        }
        break;
    case PKT_DUELSTART:
        // The duel authority's setup, sent when the boarding forces the duel (the duel chunk). The non-authority
        // acts on a new match id -- it remembers the id it last acted on, so this only needs to carry the current
        // one. (Mid-battle, so the authority predicate's counterpart is set.)
        if (len >= (int)sizeof(NetPktDuelStart)) {
            const NetPktDuelStart* p = (const NetPktDuelStart*)buf;
            if (!Net_IsDuelAuthority() && s_net.mode == NET_MODE_CONNECTED) {
                // This battle's match: a past battle's late DUELSTART must not pull the guest into a stale duel.
                if (p->match != 0 && p->match == s_net.inBattleMatch) {
                    s_net.duelStart = p->a;
                    s_net.duelStartId = p->match;
                }
            }
        }
        break;
    case PKT_DUELIN:
        // The non-authority's fighter input for the authoritative duel (the duel sync): the move the non-authority's
        // fighter asked for this tick and the one it has queued. The authority polls the latest once a tick and runs
        // it as fighter 1's; only this side's match, and the latest wins (a missed tick is carried by the next).
        if (len >= (int)sizeof(NetPktDuelIn) && Net_IsDuelAuthority() && s_net.inBattleMatch != 0) {
            const NetPktDuelIn* p = (const NetPktDuelIn*)buf;
            if (p->match == s_net.inBattleMatch) {
                s_net.duelInTick = p->tick;
                s_net.duelInMove = p->move;
                s_net.duelInQueued = p->queuedMove;
                s_net.duelInValid = 1;
            }
        }
        break;
    case PKT_DUELSTATE:
        // The duel authority's state of both fighters for one tick, for the non-authority to render with no
        // simulation (the duel sync). The non-authority polls the latest once a tick; a dropped packet holds the
        // last state one tick longer.
        if (len >= (int)sizeof(NetPktDuelState) && !Net_IsDuelAuthority() && s_net.mode == NET_MODE_CONNECTED) {
            const NetPktDuelState* p = (const NetPktDuelState*)buf;
            // The duel this side acts on: a past battle's late state must not render into this one's duel.
            if (p->match != 0 && p->match == s_net.duelStartId) {
                s_net.duelStateF[0] = p->f[0];
                s_net.duelStateF[1] = p->f[1];
                s_net.duelStateTick = p->tick;
                s_net.duelStateValid = 1;
            }
        }
        break;
    case PKT_DUELWPN:
        // The weapon the non-authority picked before the steel (the duel sync): the authority runs fighter 1 with
        // it.
        if (len >= (int)sizeof(NetPktDuelWpn)) {
            const NetPktDuelWpn* p = (const NetPktDuelWpn*)buf;
            if (Net_IsDuelAuthority() && s_net.inBattleMatch != 0 && p->match == s_net.inBattleMatch) {
                s_net.peerDuelWeapon = p->weapon;
            }
        }
        break;
    case PKT_DUELEND:
        // The duel's outcome (the duel sync): the non-authority's duel ends on it and maps it to the battle as its
        // own.
        if (len >= (int)sizeof(NetPktDuelEnd)) {
            const NetPktDuelEnd* p = (const NetPktDuelEnd*)buf;
            if (!Net_IsDuelAuthority() && s_net.mode == NET_MODE_CONNECTED) {
                // The duel this side acts on: a past battle's late DUELEND is what ended the guest's duel early on
                // the next one's first tick (the poll does not consume, so the flag would still be set).
                if (p->match != 0 && p->match == s_net.duelStartId) {
                    s_net.duelEndValid = 1;
                    s_net.duelEndWonLost = p->wonLost;
                    s_net.duelEndPlayerCrew = p->playerCrew;
                    s_net.duelEndEnemyCrew = p->enemyCrew;
                    s_net.duelEndFrames = p->frames;
                }
            }
        }
        break;
    case PKT_PEERS:
        // The host's membership snapshot on a change (Phase 4's scaling): the guest's table is the snapshot. Not
        // before the WELCOME has given this guest its slot -- a JOINING guest's mySlot is 0 and the snapshots
        // would have nothing to skip their own slot with.
        if (!s_net.isHost && s_net.mySlot != 0 && len >= (int)sizeof(NetPktPeers)) {
            const NetPktPeers* p = (const NetPktPeers*)buf;
            net_apply_snapshot(p->p, p->count, true); // a membership change: announce the joins/leaves it shows
        }
        break;
    default:
        // PKT_BOARD: the wire format is in NetProto.h; the boarding chunk handles it. PKT_ROSTER and PKT_CHOOSE
        // are reserved holes (version 8 removed them with the roster): nothing sends them, and a stray one lands
        // here and is dropped.
        break;
    }
}

// Ends the session. notify sends every peer a LEAVE (three times each, as the mod had it for its one peer). The
// join timeout and the shutdown use it without.
static void net_do_leave(int notify)
{
    if (notify && s_net.mode == NET_MODE_CONNECTED) {
        NetPktHdr lv;
        net_fill_hdr(&lv, PKT_LEAVE);
        for (int slot = 0; slot < NET_PLAYERS_MAX; slot++) {
            NetPeerEntry* e = &s_net.peers[slot];
            if (!e->present || slot == s_net.mySlot)
                continue;
            for (int i = 0; i < 3; i++)
                net_send_to(e->addr, &lv, sizeof lv);
        }
    }
    net_close_socket();
    s_net.mode = NET_MODE_IDLE;
    s_net.isHost = 0;
    net_session_reset();
}

static void net_host(int port)
{
    net_do_leave(1);
    s_net.sock = Net_SockOpen(port, false);
    if (s_net.sock == NET_INVALID_SOCKET) {
        net_event("Could not open UDP port %d. Is another copy of the game already hosting?", port);
        return;
    }
    s_net.mode = NET_MODE_HOSTING;
    s_net.isHost = 1;
    s_net.mySlot = 0;
    s_net.port = port;
    net_collect_lan_ips();
    net_event("You are hosting on UDP port %d.", s_net.port);
}

static void net_join(const char* addr)
{
    net_do_leave(1);
    char host[128];
    int port = NET_DEFAULT_PORT;
    snprintf(host, sizeof host, "%s", addr);
    for (char* c = host; *c; c++)
        if (*c == ' ')
            memmove(c, c + 1, strlen(c));
    char* colon = strrchr(host, ':');
    if (colon) {
        *colon = 0;
        port = atoi(colon + 1);
        if (port <= 0 || port > 65535)
            port = NET_DEFAULT_PORT;
    }
    NetAddr peer;
    if (!Net_AddrResolve(host, port, &peer)) {
        net_event("Unknown address: %s", addr);
        return;
    }
    s_net.sock = Net_SockOpen(0, false);
    if (s_net.sock == NET_INVALID_SOCKET) {
        net_event("Could not open a UDP socket.");
        return;
    }
    // The host is slot 0 on this side's table from the start: its address is the join target, the WELCOME and the
    // REJECT come from it, and the re-joins go back to it.
    s_net.peers[0].addr = peer;
    Net_AddrText(peer, s_net.peers[0].addrText, (int)sizeof s_net.peers[0].addrText);
    s_net.peers[0].present = 0;
    s_net.mySlot = 0;
    s_net.mode = NET_MODE_JOINING;
    s_net.isHost = 0;
    s_net.joinStarted = Net_NowMs();
    s_net.lastJoinSent = 0; // so the first JOIN goes out on this frame's tick
    net_event("Connecting to %s ...", s_net.peers[0].addrText);
}

// The guest side of LAN discovery: a broadcast socket of its own, a DISCOVER every second on the broadcast
// address, on loopback and on every /24 subnet, and the ANNOUNCEs that come back, kept 3.5 s and up to eight.
static void net_discovery_tick(unsigned int t)
{
    if (s_net.discOn && s_net.discSock == NET_INVALID_SOCKET) {
        s_net.discSock = Net_SockOpen(0, true);
        s_net.discNext = 0;
        s_net.nFound = 0;
        net_collect_lan_ips();
    }
    if (!s_net.discOn) {
        Net_SockClose(s_net.discSock);
        s_net.nFound = 0;
        return;
    }
    if (s_net.discSock == NET_INVALID_SOCKET)
        return;
    if (t >= s_net.discNext) {
        NetPktDiscover d;
        net_fill_hdr(&d.h, PKT_DISCOVER);
        Net_SockSend(s_net.discSock, Net_AddrBroadcast(NET_DEFAULT_PORT), &d, sizeof d);
        Net_SockSend(s_net.discSock, Net_AddrLoopback(NET_DEFAULT_PORT), &d, sizeof d);
        for (int i = 0; i < s_net.nLan; i++)
            Net_SockSend(s_net.discSock, Net_AddrSubnetBroadcast(s_net.lanAddrs[i], NET_DEFAULT_PORT), &d, sizeof d);
        s_net.discNext = t + 1000;
    }
    unsigned char buf[300];
    for (;;) {
        NetAddr from;
        int n = Net_SockRecv(s_net.discSock, &from, buf, sizeof buf);
        if (n <= 0)
            break;
        if (n < (int)sizeof(NetPktAnnounce))
            continue;
        const NetPktAnnounce* a = (const NetPktAnnounce*)buf;
        if (a->h.magic != NET_MAGIC || a->h.proto != NET_PROTO_VERSION || a->h.type != PKT_ANNOUNCE)
            continue;
        char addr[64];
        // The source address of the answer: the host replies from its listening socket, so this is the address
        // and port to join (the announce's own port field says the same).
        Net_AddrText(from, addr, (int)sizeof addr);
        int i;
        for (i = 0; i < s_net.nFound; i++)
            if (!strcmp(s_net.found[i].addr, addr))
                break;
        if (i == s_net.nFound) {
            // The same game answers on loopback and on the LAN address: show it once, by name and port.
            int dup = 0;
            for (int k = 0; k < s_net.nFound; k++)
                if (!strncmp(s_net.found[k].name, a->name, NET_NAME_LEN) &&
                    !strcmp(strrchr(s_net.found[k].addr, ':'), strrchr(addr, ':')))
                    dup = 1;
            if (dup || s_net.nFound == NET_MAX_FOUND)
                continue;
            s_net.nFound++;
        }
        snprintf(s_net.found[i].name, sizeof s_net.found[i].name, "%s", a->name);
        snprintf(s_net.found[i].addr, sizeof s_net.found[i].addr, "%s", addr);
        s_net.found[i].players = a->players;
        s_net.foundSeen[i] = t;
    }
    for (int i = 0; i < s_net.nFound;) {
        if (t - s_net.foundSeen[i] > 3500) {
            memmove(&s_net.found[i], &s_net.found[i + 1], sizeof s_net.found[0] * (s_net.nFound - i - 1));
            memmove(&s_net.foundSeen[i], &s_net.foundSeen[i + 1], sizeof s_net.foundSeen[0] * (s_net.nFound - i - 1));
            s_net.nFound--;
        } else {
            i++;
        }
    }
}

void Net_SessionInit()
{
    net_ensure_init();
    Net_SockStartup();
}

void Net_SessionShutdown()
{
    net_ensure_init();
    net_do_leave(1); // the mod had no clean exit; ours tells the peer before going
    Net_SockClose(s_net.discSock);
    s_net.discOn = 0;
    s_net.mode = NET_MODE_IDLE;
    Net_SockShutdown();
}

void Net_SessionTick()
{
    net_ensure_init();
    unsigned int t = Net_NowMs();
    if (s_net.sock != NET_INVALID_SOCKET) {
        unsigned char buf[600];
        for (;;) {
            NetAddr from;
            int n = Net_SockRecv(s_net.sock, &from, buf, sizeof buf);
            if (n <= 0)
                break; // 0: nothing waiting; -1: the socket died
            net_handle_packet(buf, n, from);
            if (s_net.sock == NET_INVALID_SOCKET)
                break; // the packet closed it (a reject or a leave)
        }
    }
    net_discovery_tick(t);
    // The guest's JOIN, re-sent every 500 ms until the host answers with the WELCOME.
    if (s_net.mode == NET_MODE_JOINING && t - s_net.lastJoinSent > 500) {
        NetPktJoin j;
        memset(&j, 0, sizeof j);
        net_fill_hdr(&j.h, PKT_JOIN);
        snprintf(j.name, sizeof j.name, "%s", s_net.myName);
        j.duel = (unsigned char)s_duelOn;
        j.characterId = s_net.myCharacterId;
        j.flag = (unsigned char)s_net.myFlag;
        net_send_to(s_net.peers[0].addr, &j, sizeof j);
        s_net.lastJoinSent = t;
        if (t - s_net.joinStarted > 10000) {
            net_event("No answer from %s.", s_net.peers[0].addrText);
            net_do_leave(0);
        }
    }
    // The per-peer timeout: a peer that has gone quiet is free, and the host's next snapshot corrects everyone
    // else. The guest's host is the exception -- its loss restarts the joins, as the mod had it.
    for (int slot = 0; slot < NET_PLAYERS_MAX; slot++) {
        NetPeerEntry* e = &s_net.peers[slot];
        if (!e->present || slot == s_net.mySlot)
            continue;
        if ((int)(t - e->lastRecv) <= 6000)
            continue;
        char nm[NET_NAME_LEN];
        snprintf(nm, sizeof nm, "%s", e->name);
        if (!s_net.isHost && slot == 0) {
            net_event("Lost the connection to %s.", nm[0] ? nm : "The host");
            // The join target survives the reset: the re-joins go back to the same address, and the reset blanks
            // the whole table (the host's entry included).
            NetAddr hostAddr = s_net.peers[0].addr;
            char hostText[48];
            snprintf(hostText, sizeof hostText, "%s", s_net.peers[0].addrText);
            net_session_reset(); // the table, the armed match and the battle's receive side go with the host
            s_net.peers[0].addr = hostAddr;
            snprintf(s_net.peers[0].addrText, sizeof s_net.peers[0].addrText, "%s", hostText);
            s_net.mode = NET_MODE_JOINING;
            s_net.joinStarted = t;
            s_net.lastJoinSent = 0; // and the joins start again
        } else {
            net_peer_reset(slot);
            s_net.nPeers = net_count_peers();
            if (slot == s_net.battlePeerSlot) {
                net_free_battle_receive();
                s_net.battlePeerSlot = -1;
            }
            // The notice goes to every machine, not just the host. The loop above only reaches a slot still
            // present, so this is the transition; the host's snapshot to the others and the mode reset below
            // stay host-side.
            net_event("%s left your game.", nm[0] ? nm : "The other player");
            if (s_net.isHost) {
                net_send_peers();
                if (s_net.nPeers == 0) {
                    s_net.mode = NET_MODE_HOSTING;
                    memset(&s_net.armed, 0, sizeof s_net.armed);
                    s_net.armedTargetSlot = -1;
                    s_net.lastFoughtMatch = 0;
                }
            }
        }
    }
    if (s_net.mode == NET_MODE_CONNECTED && t - s_net.lastStatusSent > 250) {
        net_send_status();
        s_net.lastStatusSent = t;
    }
}

void Net_CmdHost(int port)
{
    net_ensure_init();
    net_host(port);
}

void Net_CmdJoin(const char* addr)
{
    net_ensure_init();
    net_join(addr);
}

void Net_CmdLeave()
{
    net_ensure_init();
    if (s_net.mode != NET_MODE_IDLE)
        net_event(s_net.isHost ? "You closed your game." : "You left the game.");
    net_do_leave(1);
}

void Net_CmdSetName(const char* name)
{
    net_ensure_init();
    if (!name || !name[0])
        return;
    snprintf(s_net.myName, sizeof s_net.myName, "%s", name);
}

void Net_CmdSetFlag(int flag)
{
    net_ensure_init();
    s_net.myFlag = flag < 0 ? 0 : (flag > 4 ? 4 : flag);
}

void Net_CmdSetMirror(int mirror)
{
    net_ensure_init();
    s_net.mirror = mirror;
}

void Net_CmdSetDifficulty(int difficulty)
{
    net_ensure_init();
    s_net.hostDifficulty = difficulty < 0 ? 0 : (difficulty > 4 ? 4 : difficulty);
}

void Net_CmdSetPvpRules(int enabled, int shipLoss, int goldAmount)
{
    net_ensure_init();
    // The options page's rows, clamped; the host's values ride STATUS to the guest (net_send_status), and a
    // guest's call is overwritten by the host's next STATUS (its adoption in the PKT_STATUS handler).
    s_net.pvpEnabled = enabled != 0;
    s_net.pvpShipLoss = shipLoss != 0;
    s_net.pvpVictorGold = goldAmount < 0 ? 0 : goldAmount > PVP_VICTOR_GOLD_MAX ? PVP_VICTOR_GOLD_MAX
                                                                                : goldAmount;
}

void Net_CmdSetDiscovery(bool on)
{
    net_ensure_init();
    s_net.discOn = on ? 1 : 0;
}

void Net_SetWhere(int where)
{
    net_ensure_init();
    s_net.myWhere = where;
    // Leaving the overworld stops the flagship's velocity estimate (version 13): a moored, battling or menu-bound
    // flagship carries none, so the peers' views hold it at its true spot instead of coasting it on the motion of
    // its last heading. The sample baseline goes with it, so the next overworld frame re-baselines.
    if (where != NET_WHERE_OVERWORLD) {
        s_net.myVelXHi = s_net.myVelYHi = 0;
        s_net.myVelSampleMs = 0;
    }
}

int Net_GetWhere()
{
    net_ensure_init();
    return s_net.myWhere;
}

void Net_SetPresence(int xPosHi, int yPosHi, int shipType, int heading, int shipUpgrades, int shipManeuverability,
                     int shipCannons)
{
    net_ensure_init();
    // The flagship's velocity (version 13), measured here from this feed's own samples: the position delta over
    // each interval of at least 50 ms -- the sailing loop feeds every frame, so an interval is a few frames'
    // worth -- clamped to the fastest a ship sails and EMA-smoothed (three quarters of the last carried), so the
    // STATUS carrying it out is steady through the feed's frame-to-frame jitter. The peers' views glide the
    // flagship with it between the 250 ms updates. Only while the overworld says so: a moored or battling
    // flagship carries no velocity, and leaving the overworld zeroes the estimate (Net_SetWhere).
    if (s_net.myWhere == NET_WHERE_OVERWORLD) {
        unsigned int now = Net_NowMs();
        if (s_net.myVelSampleMs == 0) {
            s_net.myVelSampleMs = now;
            s_net.myVelSampleX = xPosHi;
            s_net.myVelSampleY = yPosHi;
        } else {
            int dt = (int)(now - s_net.myVelSampleMs);
            if (dt >= 50) {
                int vx = (int)((long long)(xPosHi - s_net.myVelSampleX) * 1000 / dt);
                int vy = (int)((long long)(yPosHi - s_net.myVelSampleY) * 1000 / dt);
                if (vx > NET_DEADRECKON_MAX_VEL)
                    vx = NET_DEADRECKON_MAX_VEL;
                else if (vx < -NET_DEADRECKON_MAX_VEL)
                    vx = -NET_DEADRECKON_MAX_VEL;
                if (vy > NET_DEADRECKON_MAX_VEL)
                    vy = NET_DEADRECKON_MAX_VEL;
                else if (vy < -NET_DEADRECKON_MAX_VEL)
                    vy = -NET_DEADRECKON_MAX_VEL;
                s_net.myVelXHi = (vx + s_net.myVelXHi * 3) / 4;
                s_net.myVelYHi = (vy + s_net.myVelYHi * 3) / 4;
                s_net.myVelSampleMs = now;
                s_net.myVelSampleX = xPosHi;
                s_net.myVelSampleY = yPosHi;
            }
        }
    }
    s_net.myXPosHi = xPosHi;
    s_net.myYPosHi = yPosHi;
    s_net.myShipType = shipType;
    s_net.myHeading = heading;
    s_net.myShipUpgrades = shipUpgrades;
    s_net.myShipManeuverability = shipManeuverability;
    s_net.myShipCannons = shipCannons;
}

void Net_SetPlunder(int goldPlundered)
{
    net_ensure_init();
    s_net.myPlunder = goldPlundered;
}

void Net_SetSkin(const char* flagName, const char* sailName)
{
    net_ensure_init();
    // The sailing loop feeds the player's current picks every frame (as the presence is), so a change on the
    // sails-and-flags page mid-session rides the next STATUS out; a NULL name means the default (empty on the wire).
    snprintf(s_net.myFlagName, sizeof s_net.myFlagName, "%s", flagName != NULL ? flagName : "");
    snprintf(s_net.mySailName, sizeof s_net.mySailName, "%s", sailName != NULL ? sailName : "");
}

// The town hints (docs/features/multiplayer.md Phase 4 task 4's decided shape): record that this side has seen the
// peer's flagship, where and when. The sailing code calls this where the peer's flagship draws (sailing/
// FleetAndLandmarks.cpp's DrawPeerFlagship), with the town nearest the spot -- a spot no town answers to leaves the
// peer's last sighting standing, as a hint that keeps until a new one. The barmaid's rumor line reads the latest
// (Net_GetLatestSighting, town/Tavern.cpp).
void Net_NoteSighting(int slot, const char* name, int city, unsigned int ticks)
{
    net_ensure_init();
    if (slot < 0 || slot >= NET_PLAYERS_MAX || city < 0 || !name || !name[0])
        return;
    NetSighting* s = &s_sightings[slot];
    s->valid = 1;
    snprintf(s->name, sizeof s->name, "%s", name);
    s->city = city;
    s->ticks = ticks;
}

// The most recent sighting across the peers: 1 with the record copied out (name NUL-terminated), 0 when this side
// has seen no peer's flagship yet.
int Net_GetLatestSighting(char* name, int nameLen, int* city, unsigned int* ticks)
{
    net_ensure_init();
    int best = -1;
    for (int slot = 0; slot < NET_PLAYERS_MAX; slot++) {
        if (s_sightings[slot].valid && (best < 0 || s_sightings[slot].ticks > s_sightings[best].ticks))
            best = slot;
    }
    if (best < 0)
        return 0;
    snprintf(name, nameLen, "%s", s_sightings[best].name);
    *city = s_sightings[best].city;
    *ticks = s_sightings[best].ticks;
    return 1;
}

void Net_CmdSetCharacterId(unsigned char characterId)
{
    net_ensure_init();
    s_net.myCharacterId = characterId;
}

// The state send's throttle, ms: the mod's battle STATE went at 20 Hz, and so does ours.
enum {
    NET_STATE_INTERVAL_MS = 50,
};

unsigned int Net_CmdArmMatch(int seed, int difficulty, int targetSlot)
{
    net_ensure_init();
    // Either side, with a peer (the mode reads CONNECTED once the guest has joined). The overworld attack is
    // whichever player picks a peer's flagship.
    if (s_net.mode != NET_MODE_CONNECTED || net_count_peers() == 0) {
        return 0;
    }
    // The picked flagship (Phase 4's attack targeting): a present peer's slot other than this side's, else none.
    // It is kept locally (armedTargetSlot, for Net_CmdSetInBattle to run the battle's packets to) and rides the arm
    // on the wire (NetMatchInfo.target, below), so only the picked peer's poll acts on the match -- in an N-player
    // session the others stay out of it. The target's own STATUS corrects the counterpart as it arrives.
    int target = -1;
    if (targetSlot >= 0 && targetSlot < NET_PLAYERS_MAX && targetSlot != s_net.mySlot
        && s_net.peers[targetSlot].present) {
        target = targetSlot;
    }
    do {
        s_net.matchCounter++;
    } while (s_net.matchCounter == 0); // the wire's 0 means no match
    // The minter's slot in the top two bits (Phase 4's scaling): every machine's ids are its own, so no two
    // players' ids collide, and the id says who armed. A both-attack-at-once pair runs two matches the battle's
    // match-id gate keeps apart (each side drops the other's packets, so nothing desyncs on mismatched seeds),
    // each ending by the players' own hand; the poll then converges the pair onto the peer's armed match.
    s_net.armed.id = ((unsigned int)s_net.mySlot << 30) | (s_net.matchCounter & 0x3FFFFFFFu);
    s_net.armed.seed = (unsigned int)seed;
    s_net.armed.difficulty = difficulty < 0 ? 0 : (difficulty > 4 ? 4 : difficulty);
    s_net.armed.mirror = s_net.mirror;
    // The target rides the arm (version 10): only the slot named here is pulled in, so an N-player session stays
    // pairwise. 255 for no target (the armer's own poll skips its slot, so it never matters to the armer).
    s_net.armed.target = (unsigned char)(target >= 0 ? target : 255);
    s_net.armedTargetSlot = target;
    // Out now, not on the 250 ms tick: the peer is waiting to start its side of the match.
    net_send_status();
    s_net.lastStatusSent = Net_NowMs();
    return s_net.armed.id;
}

void Net_CmdDisarmMatch()
{
    net_ensure_init();
    // This side's armed match (the side that armed): the peers' copies clear from the next STATUS. A no-op when
    // this side armed nothing -- the defending side's DoPvpBattle disarms too, having armed no match of its own.
    if (s_net.mode != NET_MODE_CONNECTED) {
        return;
    }
    if (s_net.armed.id == 0) {
        return; // nothing armed: no change, so no STATUS needed
    }
    s_net.armed.id = 0;
    s_net.armed.target = 255;
    s_net.armedTargetSlot = -1;
    net_send_status();
    s_net.lastStatusSent = Net_NowMs();
}

// The lowest-slot peer whose armed match targets this side and which this side has not fought (the re-entry guard:
// the peer's disarm may not have arrived yet, and a spent match must not re-enter), or -1. The target check is what
// keeps an N-player session pairwise: the arm rides STATUS to every peer, but only the slot it names is pulled in --
// without it, in a three-player game the third player's poll saw the arm too and was dragged into a battle it was
// not part of (the field report's phantom, glitching in and out on its screen).
static int net_armed_peer()
{
    if (s_net.mode != NET_MODE_CONNECTED)
        return -1;
    for (int slot = 0; slot < NET_PLAYERS_MAX; slot++) {
        NetPeerEntry* e = &s_net.peers[slot];
        if (!e->present || slot == s_net.mySlot)
            continue;
        if (e->armed.id != 0 && e->armed.id != s_net.lastFoughtMatch
            && e->armed.target == (unsigned char)s_net.mySlot)
            return slot;
    }
    return -1;
}

unsigned int Net_GetArmedId()
{
    net_ensure_init();
    int slot = net_armed_peer();
    return slot < 0 ? 0 : s_net.peers[slot].armed.id;
}

int Net_GetArmedPeerSlot()
{
    net_ensure_init();
    return net_armed_peer();
}

void Net_GetArmedMatch(int* seed, int* difficulty, int* mirror)
{
    net_ensure_init();
    int slot = net_armed_peer();
    if (slot < 0) {
        *seed = 0;
        *difficulty = 0;
        *mirror = 0;
        return;
    }
    *seed = (int)s_net.peers[slot].armed.seed;
    *difficulty = s_net.peers[slot].armed.difficulty;
    *mirror = s_net.peers[slot].armed.mirror;
}

void Net_NoteFoughtMatch(unsigned int matchId)
{
    net_ensure_init();
    // The match this side has fought: Net_GetArmedId filters it out of the peers' armed ids, so a poll after the
    // battle does not re-enter the spent match while the peer's disarm is still in flight.
    s_net.lastFoughtMatch = matchId;
}

void Net_CmdSetInBattle(unsigned int matchId)
{
    net_ensure_init();
    s_net.inBattleMatch = matchId;
    if (matchId == 0) {
        s_net.battlePeerSlot = -1;
        return;
    }
    // Whom the battle is against -- the slot the STATE/FIRE/ABORT and duel packets go to (NetSession.h): the peer
    // whose armed or battle match id is this one (the defender -- the match id is the armer's), else this side's
    // picked target when the match is the one this side armed, else the id's own minter (the top two bits are the
    // minter's slot), else the first peer. A peer's STATUS saying it is in this match corrects it as it arrives
    // (the STATUS handler), which covers the armer's first packets going out before the target's battle STATUS does.
    int slot = -1;
    for (int s = 0; s < NET_PLAYERS_MAX; s++) {
        if (s == s_net.mySlot || !s_net.peers[s].present)
            continue;
        if (s_net.peers[s].armed.id == matchId || s_net.peers[s].battleMatch == matchId) {
            slot = s;
            break;
        }
    }
    // The armer's own match: the peer it picked at the attack prompt (Net_CmdArmMatch's target, validated there --
    // re-checked here in case the peer went between the arm and the battle).
    if (slot < 0 && matchId == s_net.armed.id && s_net.armedTargetSlot >= 0
        && s_net.armedTargetSlot != s_net.mySlot && s_net.peers[s_net.armedTargetSlot].present)
        slot = s_net.armedTargetSlot;
    if (slot < 0 && (matchId >> 30) != (unsigned int)s_net.mySlot && (matchId >> 30) < (unsigned int)NET_PLAYERS_MAX)
        slot = (int)(matchId >> 30);
    if (slot < 0)
        slot = net_first_peer();
    s_net.battlePeerSlot = slot;
    // A new match starts from a clean receive side: the last battle's STATE, unread FIREs and call-off would
    // otherwise read as this one's (the stale-state check fired on the very first frame of a rematch).
    s_net.peerStateAt = 0;
    s_net.peerFireHead = 0;
    s_net.peerFireCount = 0;
    s_net.peerAbortMatch = 0;
    s_net.lastStateSent = 0;
    // The duel sync too: a past battle's DUELEND/DUELSTATE would otherwise read as this one's and end the
    // guest's duel on its first tick (the receive side's match gates and this clear both guard it; the poll
    // does not consume). The guest's slice is not cleared: a guest-armed attack's DUELREQ can be accepted
    // against a peer's armed id before this side's set-in-battle, and the slice only refreshes. peerDuelWeapon
    // goes back to -1 (DUELWPN is match-gated on arrival, so only this battle's pick can set it).
    s_net.duelStartId = 0;
    s_net.duelInValid = 0;
    s_net.duelStateValid = 0;
    s_net.duelEndValid = 0;
    s_net.peerDuelWeapon = -1;
}

int Net_GetBattlePeerSlot()
{
    net_ensure_init();
    return s_net.battlePeerSlot;
}

int Net_IsDuelAuthority()
{
    net_ensure_init();
    // The duel's authority is the lower-slot duelist of the battle (2026-12-28): deterministic and symmetric, so
    // both sides work it out independently -- no handshake, no new wire. A host-vs-guest battle keeps it with the
    // host (slot 0 is always lowest); a guest-against-guest battle hands it to the lower-slot guest. It is a
    // battle-scoped role, not a session one: when the battle ends the authority is a plain peer again, nothing to
    // revert. It reads the battle's counterpart, so it is only meaningful once Net_CmdSetInBattle has run.
    if (s_net.mode != NET_MODE_CONNECTED || s_net.battlePeerSlot < 0)
        return 0;
    return s_net.mySlot < s_net.battlePeerSlot;
}

void Net_SendState(const NetShipState* s, int windSpeed, unsigned int windA, unsigned int windB)
{
    net_ensure_init();
    if (!s || s_net.mode != NET_MODE_CONNECTED || s_net.inBattleMatch == 0)
        return;
    const NetAddr* to = net_battle_addr();
    if (!to)
        return; // no counterpart: the battle is ending or has ended
    unsigned int t = Net_NowMs();
    if (s_net.lastStateSent != 0 && t - s_net.lastStateSent < NET_STATE_INTERVAL_MS)
        return;
    s_net.lastStateSent = t;
    NetPktState p;
    memset(&p, 0, sizeof p);
    net_fill_hdr(&p.h, PKT_STATE);
    p.match = s_net.inBattleMatch;
    p.s = *s;
    p.wind_speed = windSpeed;
    p.wind_a = windA;
    p.wind_b = windB;
    net_send_to(*to, &p, sizeof p);
}

void Net_SendFire(unsigned int fireSeq, const NetShipState* s)
{
    net_ensure_init();
    if (!s || s_net.mode != NET_MODE_CONNECTED || s_net.inBattleMatch == 0)
        return;
    const NetAddr* to = net_battle_addr();
    if (!to)
        return;
    NetPktFire p;
    memset(&p, 0, sizeof p);
    net_fill_hdr(&p.h, PKT_FIRE);
    p.match = s_net.inBattleMatch;
    p.fire_seq = fireSeq;
    p.s = *s;
    net_send_to(*to, &p, sizeof p);
}

void Net_SendAbort()
{
    net_ensure_init();
    if (s_net.mode != NET_MODE_CONNECTED || s_net.inBattleMatch == 0)
        return;
    const NetAddr* to = net_battle_addr();
    if (!to)
        return;
    NetPktAbort p;
    memset(&p, 0, sizeof p);
    net_fill_hdr(&p.h, PKT_ABORT);
    p.match = s_net.inBattleMatch;
    net_send_to(*to, &p, sizeof p);
}

int Net_GetPeerState(NetShipState* out)
{
    net_ensure_init();
    if (s_net.peerStateAt == 0) {
        memset(out, 0, sizeof *out);
        return -1;
    }
    *out = s_net.peerState;
    return (int)(Net_NowMs() - s_net.peerStateAt);
}

int Net_ReadPeerFires(NetFireRx* out, int max)
{
    net_ensure_init();
    if (max <= 0)
        return 0;
    int n = s_net.peerFireCount < max ? s_net.peerFireCount : max;
    // Oldest first: with the ring full the next write slot holds the oldest entry, and the formula lands on it.
    for (int i = 0; i < n; i++) {
        out[i] = s_net.peerFire[(s_net.peerFireHead - s_net.peerFireCount + i + NET_FIRE_RX) % NET_FIRE_RX];
    }
    s_net.peerFireCount -= n;
    return n;
}

unsigned int Net_GetPeerAbort()
{
    net_ensure_init();
    unsigned int match = s_net.peerAbortMatch;
    s_net.peerAbortMatch = 0; // one-shot: the battle polls every frame and acts once
    return match;
}

// --- The duel chunk's handshake (Phase 2b). The session carries the combat slice and the duel setup; the game code
// fills and reads them (it owns g_player and the battle's ships, as it owns the ship state Net_SendState sends). ---

void Net_SendDuelReq(unsigned int match, const NetDuelSlice* slice)
{
    net_ensure_init();
    // The non-authority's, for the battle it is in. The duel authority keeps the slice for the duel the boarding
    // forces. (Called from DoPvpBattle right after Net_CmdSetInBattle, so the counterpart -- and the predicate --
    // are set.)
    if (!slice || Net_IsDuelAuthority() || s_net.mode != NET_MODE_CONNECTED || match == 0)
        return;
    const NetAddr* to = net_battle_addr();
    if (!to)
        return;
    NetPktDuelReq p;
    memset(&p, 0, sizeof p);
    net_fill_hdr(&p.h, PKT_DUELREQ);
    p.match = match;
    p.slice = *slice;
    net_send_to(*to, &p, sizeof p);
}

int Net_GetPeerDuelSlice(NetDuelSlice* out)
{
    net_ensure_init();
    if (!s_net.peerDuelSliceValid)
        return 0;
    if (out)
        *out = s_net.peerDuelSlice;
    return 1;
}

int Net_CmdStartDuel(const NetDuelArgs* args)
{
    net_ensure_init();
    // The duel authority's, mid-battle with its peer: the duel belongs to the battle match, so the match id gates
    // it both ways. The authority is the lower-slot duelist (Net_IsDuelAuthority) -- the host in a host-vs-guest
    // battle, the lower-slot guest in a guest-against-guest one; either way exactly one side sends the setup.
    if (!args || !Net_IsDuelAuthority() || s_net.mode != NET_MODE_CONNECTED || net_count_peers() == 0
        || s_net.inBattleMatch == 0)
        return 0;
    const NetAddr* to = net_battle_addr();
    if (!to)
        return 0;
    NetPktDuelStart p;
    memset(&p, 0, sizeof p);
    net_fill_hdr(&p.h, PKT_DUELSTART);
    p.match = s_net.inBattleMatch;
    p.a = *args;
    net_send_to(*to, &p, sizeof p);
    return 1;
}

unsigned int Net_GetDuelStart(NetDuelArgs* out)
{
    net_ensure_init();
    // The non-authority polls the start the authority sent; the authority has its own setup and never acts on this.
    if (Net_IsDuelAuthority() || s_net.mode != NET_MODE_CONNECTED)
        return 0;
    if (out)
        *out = s_net.duelStart;
    return s_net.duelStartId;
}

void Net_SendDuelWpn(int weapon)
{
    net_ensure_init();
    // The non-authority's, for the duel the authority's DUELSTART armed: the match id ties the pick to that duel
    // (the authority's receive gate matches it against its inBattleMatch, which the DUELSTART carried), and the
    // battle's counterpart is the authority.
    if (Net_IsDuelAuthority() || s_net.mode != NET_MODE_CONNECTED || s_net.duelStartId == 0)
        return;
    const NetAddr* to = net_battle_addr();
    if (!to)
        return;
    NetPktDuelWpn p;
    memset(&p, 0, sizeof p);
    net_fill_hdr(&p.h, PKT_DUELWPN);
    p.match = s_net.duelStartId;
    p.weapon = weapon;
    net_send_to(*to, &p, sizeof p);
}

int Net_GetPeerDuelWpn(int* weapon)
{
    net_ensure_init();
    // The authority reads the pick the non-authority sent (Duel's setup waits for it before the steel).
    if (!Net_IsDuelAuthority() || s_net.mode != NET_MODE_CONNECTED || s_net.peerDuelWeapon < 0)
        return 0;
    if (weapon)
        *weapon = s_net.peerDuelWeapon;
    return 1;
}

// The duel sync (Phase 2b task 3): the authoritative duel's channels and its outcome. The non-authority sends its
// fighter's resolved move once a tick (Net_SendDuelIn); the authority polls the latest (Net_GetDuelIn) and runs it
// as fighter 1's. The authority sends its state of both fighters once a tick (Net_SendDuelState); the non-authority
// polls the latest (Net_GetDuelState) and renders it with no simulation of its own. The authority sends the outcome
// once the fight decides (Net_SendDuelEnd); the non-authority polls it (Net_GetDuelEnd) and ends its duel on it.
// As with the rest of the duel plumbing the net layer owns the match id (the non-authority's from its DUELSTART,
// the authority's from its battle), so the duel does not pass one; the *Valid flags gate the polls, and a poll does
// not consume (a lost packet holds the last input or state one tick longer rather than dropping it).
void Net_SendDuelIn(int tick, int move, int queuedMove)
{
    net_ensure_init();
    // The non-authority's, for the duel the authority's DUELSTART armed: the match id it acts on ties the input to
    // that duel, and the battle's counterpart is the authority.
    if (Net_IsDuelAuthority() || s_net.mode != NET_MODE_CONNECTED || s_net.duelStartId == 0)
        return;
    const NetAddr* to = net_battle_addr();
    if (!to)
        return;
    NetPktDuelIn p;
    memset(&p, 0, sizeof p);
    net_fill_hdr(&p.h, PKT_DUELIN);
    p.match = s_net.duelStartId;
    p.tick = tick;
    p.move = (short)move;
    p.queuedMove = (short)queuedMove;
    net_send_to(*to, &p, sizeof p);
}

int Net_GetDuelIn(int* tick, int* move, int* queuedMove)
{
    net_ensure_init();
    // The authority reads the non-authority's fighter input.
    if (!Net_IsDuelAuthority() || s_net.mode != NET_MODE_CONNECTED || !s_net.duelInValid)
        return 0;
    if (tick)
        *tick = s_net.duelInTick;
    if (move)
        *move = s_net.duelInMove;
    if (queuedMove)
        *queuedMove = s_net.duelInQueued;
    return 1;
}

void Net_SendDuelState(int tick, const NetDuelFighterState f[2])
{
    net_ensure_init();
    // The duel authority's, mid-battle with its peer: the duel belongs to the battle match, so the match id gates
    // it.
    if (!Net_IsDuelAuthority() || s_net.mode != NET_MODE_CONNECTED || !f || s_net.inBattleMatch == 0)
        return;
    const NetAddr* to = net_battle_addr();
    if (!to)
        return;
    NetPktDuelState p;
    memset(&p, 0, sizeof p);
    net_fill_hdr(&p.h, PKT_DUELSTATE);
    p.match = s_net.inBattleMatch;
    p.tick = tick;
    p.f[0] = f[0];
    p.f[1] = f[1];
    net_send_to(*to, &p, sizeof p);
}

int Net_GetDuelState(NetDuelFighterState f[2], int* tick)
{
    net_ensure_init();
    // The non-authority renders the authority's state; the authority simulates and never acts on this.
    if (Net_IsDuelAuthority() || s_net.mode != NET_MODE_CONNECTED || !s_net.duelStateValid)
        return 0;
    if (f) {
        f[0] = s_net.duelStateF[0];
        f[1] = s_net.duelStateF[1];
    }
    if (tick)
        *tick = (int)s_net.duelStateTick;
    return 1;
}

void Net_SendDuelEnd(int wonLost, int playerCrew, int enemyCrew, int frames)
{
    net_ensure_init();
    // The authority's: the duel decided on its screen, and the non-authority ends its duel on it.
    if (!Net_IsDuelAuthority() || s_net.mode != NET_MODE_CONNECTED || s_net.inBattleMatch == 0)
        return;
    const NetAddr* to = net_battle_addr();
    if (!to)
        return;
    NetPktDuelEnd p;
    memset(&p, 0, sizeof p);
    net_fill_hdr(&p.h, PKT_DUELEND);
    p.match = s_net.inBattleMatch;
    p.wonLost = wonLost;
    p.playerCrew = playerCrew;
    p.enemyCrew = enemyCrew;
    p.frames = frames;
    net_send_to(*to, &p, sizeof p);
}

int Net_GetDuelEnd(int* wonLost, int* playerCrew, int* enemyCrew)
{
    net_ensure_init();
    // The non-authority ends its duel on the authority's outcome.
    if (Net_IsDuelAuthority() || s_net.mode != NET_MODE_CONNECTED || !s_net.duelEndValid)
        return 0;
    if (wonLost)
        *wonLost = s_net.duelEndWonLost;
    if (playerCrew)
        *playerCrew = s_net.duelEndPlayerCrew;
    if (enemyCrew)
        *enemyCrew = s_net.duelEndEnemyCrew;
    return 1;
}

// The heading the view draws for a peer (field round 4): eased from `headingFrom` toward `heading` over
// NET_HEADING_EASE_MS along the shortest arc -- binary angles wrap, and the int subtraction of the two lands the
// delta within +/-2^31, so the short way round is always the one taken. Time-based, so the ease is frame-rate
// independent; from == to outside an ease (first presence, a reposition's snap), so the hull holds true.
static int net_peer_draw_heading(const NetPeerEntry* e, unsigned int now)
{
    unsigned int from = (unsigned int)e->headingFrom;
    unsigned int to = (unsigned int)e->heading;
    int delta = (int)(to - from);
    if (delta == 0)
        return (int)to;
    unsigned int elapsed = now - e->headingFromMs;
    if (elapsed >= NET_HEADING_EASE_MS)
        return (int)to;
    int step = (int)((long long)delta * (int)(elapsed * 1000 / NET_HEADING_EASE_MS) / 1000);
    return (int)(from + (unsigned int)step);
}

// The peer's flagship position as the view should draw it: the last STATUS position, dead-reckoned forward by the
// estimated velocity for the time since it arrived (only while the peer is actually sailing), so the ship glides
// between the 250 ms STATUS updates instead of stepping a quarter-second of sailing at each. *x and *y get the
// drawn position; a moored or battle-bound peer, or one with no estimated velocity, gets its true position.
static void net_deadreckon_pos(const NetPeerEntry* e, int* x, int* y)
{
    *x = e->xPosHi;
    *y = e->yPosHi;
    if (e->where != NET_WHERE_OVERWORLD || (e->velXHi == 0 && e->velYHi == 0))
        return;
    int elapsed = (int)(Net_NowMs() - e->lastPresenceMs);
    if (elapsed < 0)
        elapsed = 0;
    if (elapsed > NET_DEADRECKON_MAX_ELAPSED_MS)
        elapsed = NET_DEADRECKON_MAX_ELAPSED_MS;
    *x += (int)((long long)e->velXHi * elapsed / 1000);
    *y += (int)((long long)e->velYHi * elapsed / 1000);
}

void Net_GetView(NetView* v)
{
    net_ensure_init();
    memset(v, 0, sizeof *v);
    v->mode = s_net.mode;
    v->isHost = s_net.isHost;
    v->mySlot = s_net.mySlot;
    v->port = s_net.port;
    snprintf(v->status, sizeof v->status, "%s", s_net.status);
    snprintf(v->myName, sizeof v->myName, "%s", s_net.myName);
    v->myCharacterId = s_net.myCharacterId;
    // The flat peer* fields: the first connected peer, the two-player reading of the session, for the game layer
    // that predates the mesh.
    int first = net_first_peer();
    if (first >= 0) {
        NetPeerEntry* e = &s_net.peers[first];
        v->peerPresent = 1;
        snprintf(v->peerName, sizeof v->peerName, "%s", e->name);
        v->peerCharacterId = e->characterId;
        snprintf(v->peerAddr, sizeof v->peerAddr, "%s", e->addrText);
        v->peerWhere = e->where;
        v->peerInBattle = e->inBattle;
        v->peerBattleMatch = e->battleMatch;
        net_deadreckon_pos(e, &v->peerXPosHi, &v->peerYPosHi);
        v->peerShipType = e->shipType;
        v->peerShipUpgrades = e->shipUpgrades;
        v->peerShipManeuverability = e->shipManeuverability;
        v->peerShipCannons = e->shipCannons;
        v->peerHeading = net_peer_draw_heading(e, Net_NowMs());
        v->pingMs = e->pingMs;
        v->peerFlag = e->flag;
    } else {
        v->pingMs = -1;
    }
    v->mirror = s_net.mirror;
    v->pvpEnabled = s_net.pvpEnabled;
    v->pvpShipLoss = s_net.pvpShipLoss;
    v->pvpVictorGold = s_net.pvpVictorGold;
    v->hostDifficulty = s_net.hostDifficulty;
    v->armed = s_net.armed;
    v->myFlag = s_net.myFlag;
    // The N-player reading: every connected player besides this side, lowest slot first.
    v->nPeers = 0;
    for (int slot = 0; slot < NET_PLAYERS_MAX && v->nPeers < NET_PLAYERS_MAX - 1; slot++) {
        NetPeerEntry* e = &s_net.peers[slot];
        if (!e->present || slot == s_net.mySlot)
            continue;
        NetPeerView* pv = &v->peers[v->nPeers++];
        pv->slot = slot;
        snprintf(pv->name, sizeof pv->name, "%s", e->name);
        pv->characterId = e->characterId;
        pv->flag = e->flag;
        pv->duelOn = e->duelOn;
        snprintf(pv->addr, sizeof pv->addr, "%s", e->addrText);
        pv->where = e->where;
        pv->inBattle = e->inBattle;
        pv->battleMatch = e->battleMatch;
        net_deadreckon_pos(e, &pv->xPosHi, &pv->yPosHi);
        pv->shipType = e->shipType;
        pv->shipUpgrades = e->shipUpgrades;
        pv->shipManeuverability = e->shipManeuverability;
        pv->shipCannons = e->shipCannons;
        pv->plunder = e->plunder;
        snprintf(pv->flagName, sizeof pv->flagName, "%s", e->flagName);
        snprintf(pv->sailName, sizeof pv->sailName, "%s", e->sailName);
        pv->heading = net_peer_draw_heading(e, Net_NowMs());
        pv->pingMs = e->pingMs;
        pv->armed = e->armed;
    }
    snprintf(v->lanIps, sizeof v->lanIps, "%s", s_net.lanIps);
    v->nFound = s_net.nFound;
    for (int i = 0; i < s_net.nFound; i++)
        v->found[i] = s_net.found[i];
}

#endif