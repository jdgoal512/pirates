// The PvP session on the game thread. Ported from DENYHAX's Pirates! PvP mod (github.com/DENYHAX/sidmeierspirates-
// pvp, MIT): the Session struct, the handshake, the STATUS/ping exchange, the join retries, the peer-lost timeout
// and the LAN discovery are its design; the mod's CRITICAL_SECTION, command queue, STUN probe, pvp.ini writes,
// window-title updates and the battle/duel packet handling are not (see NetSession.h).
//
// The mod's net_thread ran every 5 ms on its own thread; Net_SessionTick is that loop's body, called from the
// game's frame loop instead. The timings are the mod's: JOIN every 500 ms with a 10 s timeout, STATUS every
// 250 ms, peer-lost after 6 s, discovery broadcasts every 1 s with a 3.5 s expiry.

#include "net/NetSession.h"

#ifdef PIRATES_PVP

#include "net/NetRoster.h"
#include "net/NetSock.h"

// Windows headers -- winsock's s_net macro would clobber this file's s_net.
void OutputDebugStringF(const char* format, ...);

// WinSock defines s_net (WinSock2.h's BSD-compat macros: s_net = S_un.S_un_b.s_b1, plus s_host/s_impno/s_lh), and
// it reaches this translation unit before this file compiles: the unity build merges NetRoster.cpp ahead of this
// file, and its ini chain pulls <windows.h> in first. Undef the clobbering names here. (The old winsock.h defines
// the same set; winsock2.h alone is enough to bring them.)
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
static_assert(sizeof(NetPktJoin) == 61, "NetPktJoin");
static_assert(sizeof(NetPktWelcome) == 69, "NetPktWelcome");
static_assert(sizeof(NetRosterEntry) == 27, "NetRosterEntry");
static_assert(sizeof(NetPktRoster) == 240, "NetPktRoster");
static_assert(sizeof(NetPktChoose) == 20, "NetPktChoose");
static_assert(sizeof(NetPktReject) == 20, "NetPktReject");
static_assert(sizeof(NetPktStatus) == 100, "NetPktStatus");
static_assert(sizeof(NetPktState) == 92, "NetPktState");
static_assert(sizeof(NetPktFire) == 84, "NetPktFire");
static_assert(sizeof(NetPktAnnounce) == 48, "NetPktAnnounce");
static_assert(sizeof(NetShipState) == 60, "NetShipState");
static_assert(sizeof(NetMatchInfo) == 16, "NetMatchInfo");
static_assert(sizeof(NetDuelSlice) == 8, "NetDuelSlice");
static_assert(sizeof(NetDuelArgs) == 48, "NetDuelArgs");
static_assert(sizeof(NetPktDuelReq) == 28, "NetPktDuelReq");
static_assert(sizeof(NetPktDuelStart) == 68, "NetPktDuelStart");
static_assert(sizeof(NetPktDuelWpn) == 24, "NetPktDuelWpn");
static_assert(sizeof(NetDuelFighterState) == 26, "NetDuelFighterState");
static_assert(sizeof(NetPktDuelIn) == 28, "NetPktDuelIn");
static_assert(sizeof(NetPktDuelState) == 76, "NetPktDuelState");
static_assert(sizeof(NetPktDuelEnd) == 36, "NetPktDuelEnd");

// The sword duel's capability byte, exchanged in JOIN/WELCOME. The duel chunk sets this from the duel setting;
// until then this side says it cannot duel.
static int s_duelOn = 0;

struct NetSessionState {
    int mode, isHost, port;
    char myName[NET_NAME_LEN];
    char status[200];
    unsigned char myCharacterId; // the player's chosen character model (0 = default)
    int myHasCharacter;          // 1 = the player made or chose their character this session (JOIN carries it)
    int myCharacterAssigned;     // 1 = the host's roster assigned this player a character (guest side, WELCOME)
    int peerSlot;                // the host's roster slot its peer is, or -1 (in-use bookkeeping)
    // The roster's list/selection (the list chunk): the guest's pick screen, and the host's wait for its pick.
    int selecting;               // 1 = the host offered its roster; the guest is picking a character (guest side)
    int chooseSlot;              // the guest's pick: a roster slot (0..), -1 make new, -2 none yet (guest side)
    unsigned int lastChooseSent, chooseStarted; // the CHOOSE retransmit's throttle and its timeout's start
    int peerAwaitingChoose;      // 1 = the host sent a ROSTER and waits for the peer's CHOOSE (host side)
    unsigned int chooseLastSeen; // when the host last heard from the awaiting peer (its silence deadline)
    char pendingName[NET_NAME_LEN];      // the awaiting joiner's JOIN identity, for "make a new character"
    unsigned char pendingCharId, pendingFlag;
    char pendingToken[NET_TOKEN_LEN];
    int rosterCount, rosterFree;                   // the roster copy the guest's pick screen shows
    NetRosterEntry roster[NET_ROSTER_MAX];
    NetSocket sock; // the session's socket; NET_INVALID_SOCKET when closed
    NetAddr peer;   // the peer's address while joining or connected
    char peerAddrText[64];
    int peerPresent;
    char peerName[NET_NAME_LEN];
    unsigned char peerCharacterId; // the peer's chosen character model (0 = default)
    int peerWhere, peerInBattle;
    // The peer's overworld presence (Phase 3), from its STATUS while peerWhere == NET_WHERE_OVERWORLD: the flagship
    // the peer's map draws sailing. Cleared with the peer (net_reset_peer).
    int peerXPosHi, peerYPosHi, peerShipType, peerHeading;
    int peerDuelOn; // the peer's sword-duel capability (exchanged in JOIN/WELCOME); 1 until known
    unsigned int peerBattleMatch;
    unsigned int lastRecv, joinStarted, lastJoinSent, lastStatusSent;
    unsigned int peerSentMs, peerSentAt; // the peer's last STATUS, and when it arrived (the ping echo)
    int pingMs;
    unsigned int seq;
    int myWhere;
    // This side's overworld presence (Phase 3), set by the sailing code via Net_SetPresence and carried by STATUS
    // while myWhere == NET_WHERE_OVERWORLD. The session never reads g_ships; the caller passes the flagship's state.
    int myXPosHi, myYPosHi, myShipType, myHeading;
    int mirror;
    int hostDifficulty; // the host's g_difficulty (0..4), sent in WELCOME; the guest applies it after its save load
    unsigned int inBattleMatch; // the match this side is in (the battle chunk sets it), 0 = none
    int myFlag, peerFlag;
    NetMatchInfo armed;     // this side's armed match (the side that armed runs it at once); id 0 = none
    NetMatchInfo peerArmed; // the peer's armed match, from its STATUS; the defending side's poll acts on a new id
    unsigned int lastFoughtMatch; // the match this side fought: Net_GetArmedId filters it out of the peer's armed id
                                  // (the peer's disarm may not have arrived yet, and a spent match must not re-enter).
    unsigned int matchCounter; // this side's ids for armed matches, in this side's half of the id space (the host's
                               // keep the top bit clear, the guest's set it); the wire's 0 means none
    // The battle chunk's receive side: the peer's latest STATE (the puppet's target), a ring of the peer's FIRE
    // packets (the incoming broadsides, oldest first), and the match the peer called off. The battle loop polls
    // all three every frame; the ring's overflow drops the oldest.
    NetShipState peerState;
    unsigned int peerStateAt;    // when the latest STATE arrived (0 = none yet)
    unsigned int lastStateSent;  // our last STATE, for the 20 Hz throttle (0 = none yet)
    NetFireRx peerFire[NET_FIRE_RX];
    int peerFireHead;  // the ring's next write slot
    int peerFireCount; // unread entries, up to NET_FIRE_RX
    unsigned int peerAbortMatch; // the match the peer called off (0 = none); Net_GetPeerAbort clears it
    // The duel chunk's handshake (Phase 2b): the guest's combat slice (host side, from its DUELREQ) and the duel
    // start (guest side, from DUELSTART). The duel is host-authoritative; the input/state streaming (PKT_DUELIN /
    // PKT_DUELSTATE) lands with the duel sync.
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
    s_net.pingMs = -1;
    s_net.peerDuelOn = 1; // assume the peer can duel until the handshake says otherwise
    s_net.myCharacterId = 0; // default character until the player chooses
    s_net.peerCharacterId = 0; // assume default until the handshake says otherwise
    s_net.myHasCharacter = 0;
    s_net.myCharacterAssigned = 0;
    s_net.peerSlot = -1;
    s_net.selecting = 0;
    s_net.chooseSlot = -2;
    s_net.peerAwaitingChoose = 0;
    s_net.peerDuelWeapon = -1; // the guest's weapon pick, until its DUELWPN says otherwise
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

static void net_reset_peer()
{
    s_net.peerPresent = 0;
    s_net.peerName[0] = 0;
    s_net.peerWhere = s_net.peerInBattle = 0;
    s_net.peerDuelOn = 1;
    s_net.peerBattleMatch = 0;
    s_net.peerXPosHi = s_net.peerYPosHi = s_net.peerShipType = s_net.peerHeading = 0;
    s_net.pingMs = -1;
    s_net.peerSentMs = 0;
    // The peer is gone or being replaced: any armed match is stale for both sides' purposes, and the battle's
    // receive side (the puppet's last state, the incoming broadsides, the call-off) goes with it. The battle
    // chunk owns inBattleMatch: it notices the peer gone through Net_GetView and ends the battle itself.
    memset(&s_net.armed, 0, sizeof s_net.armed);
    memset(&s_net.peerArmed, 0, sizeof s_net.peerArmed);
    // A new peer's match ids start over, so the fought-match filter -- which keeps a poll from re-entering a spent
    // match -- must not carry over to it either.
    s_net.lastFoughtMatch = 0;
    s_net.peerStateAt = 0;
    s_net.peerFireHead = 0;
    s_net.peerFireCount = 0;
    s_net.peerAbortMatch = 0;
    // The duel handshake goes with the peer: the guest's slice and any duel start it sent are stale.
    s_net.peerDuelSliceValid = 0;
    s_net.duelStartId = 0;
    // ... and so does the duel sync: any input, state or outcome in flight is from the duel that just ended.
    s_net.duelInValid = 0;
    s_net.duelStateValid = 0;
    s_net.duelEndValid = 0;
    s_net.peerDuelWeapon = -1;
    // The host's roster: the peer's slot is free again. (A host that leaves entirely need not clear it -- the next
    // Net_RosterLoad loads every slot free, and in-use is runtime only, never written.)
    if (s_net.isHost && s_net.peerSlot >= 0) {
        Net_RosterSetInUse(s_net.peerSlot, 0);
    }
    s_net.peerSlot = -1;
    // The roster's list/selection ends with the peer: the guest stops picking, the host stops waiting.
    s_net.selecting = 0;
    s_net.chooseSlot = -2;
    s_net.peerAwaitingChoose = 0;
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
    p.battleMatch = s_net.inBattleMatch;
    p.echoMs = s_net.peerSentMs;
    p.echoHold = s_net.peerSentMs ? Net_NowMs() - s_net.peerSentAt : 0;
    // armed goes both ways: either side can arm a match at the overworld attack, and the receive side already
    // acts on a peer's armed id regardless of direction. The mirror flag stays host-only (the guest tracks it).
    p.armed = s_net.armed;
    if (s_net.isHost) {
        p.mirror = s_net.mirror;
    }
    // boardMatch/boardHostWins stay 0: the boarding chunk fills them.
    // The overworld presence (Phase 3): the sender's flagship, so the peer's map can draw it. The receiver acts on
    // it while the where says NET_WHERE_OVERWORLD (drawn sailing) or NET_WHERE_ASHORE (drawn moored outside the
    // port, at the last fed position); otherwise it rides along unused.
    p.xPosHi = s_net.myXPosHi;
    p.yPosHi = s_net.myYPosHi;
    p.shipType = s_net.myShipType;
    p.heading = (unsigned int)s_net.myHeading;
    net_send_to(s_net.peer, &p, sizeof p);
}

static void net_peer_connected(const char* name)
{
    bool wasPresent = s_net.peerPresent != 0;
    s_net.mode = NET_MODE_CONNECTED;
    s_net.peerPresent = 1;
    snprintf(s_net.peerName, sizeof s_net.peerName, "%s", name);
    Net_AddrText(s_net.peer, s_net.peerAddrText, (int)sizeof s_net.peerAddrText);
    s_net.lastRecv = Net_NowMs();
    if (!wasPresent) {
        if (s_net.isHost)
            net_event("%s joined your game.", s_net.peerName);
        else
            net_event("You joined %s's game.", s_net.peerName);
    }
}

// Finishes a join the host has assigned an identity to (either path: the roster loaded/made one at JOIN, or the
// joiner's pick resolved it): the host's view of the peer is the assigned identity -- the same one the WELCOME
// carries -- so a returning or taken-over player is displayed as the character they play, not what their machine
// proposed in JOIN (STATUS carries no character id, so JOIN is the only place this could be set). Then the WELCOME
// and the peer is connected. The slot's in-use bookkeeping is the caller's (it knows the slot).
static void net_welcome(const NetAddr& to, const char* assignedName, int assignedCharacterId, int assignedFlag)
{
    s_net.peerCharacterId = (unsigned char)assignedCharacterId;
    s_net.peerFlag = (unsigned char)(assignedFlag < 0 ? 0 : (assignedFlag > 4 ? 4 : assignedFlag));
    NetPktWelcome w;
    memset(&w, 0, sizeof w);
    net_fill_hdr(&w.h, PKT_WELCOME);
    snprintf(w.name, sizeof w.name, "%s", s_net.myName);
    w.duel = (unsigned char)s_duelOn;
    w.characterId = s_net.myCharacterId;
    w.difficulty = (unsigned char)s_net.hostDifficulty;
    snprintf(w.assignedName, sizeof w.assignedName, "%s", assignedName);
    w.assignedCharacterId = (unsigned char)assignedCharacterId;
    w.assignedFlag = (unsigned char)(assignedFlag < 0 ? 0 : (assignedFlag > 4 ? 4 : assignedFlag));
    net_send_to(to, &w, sizeof w);
    net_peer_connected(assignedName);
}

static void net_handle_packet(const unsigned char* buf, int len, const NetAddr& from)
{
    if (len < (int)sizeof(NetPktHdr))
        return;
    const NetPktHdr* h = (const NetPktHdr*)buf;
    if (h->magic != NET_MAGIC)
        return;
    // "From the peer this side is dealing with": connected, or joining, or the host waiting for a joiner's roster
    // pick (the list chunk) -- that joiner is the peer even though the session is still hosting, so its re-sent
    // JOINs keep the wait alive instead of resetting it, and its CHOOSE is heard.
    bool fromPeer = (s_net.mode == NET_MODE_CONNECTED || s_net.mode == NET_MODE_JOINING ||
                     (s_net.isHost && s_net.peerAwaitingChoose)) &&
                    from.ip == s_net.peer.ip && from.port == s_net.peer.port;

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
        a.players = s_net.peerPresent ? 2 : 1;
        a.port = s_net.port;
        net_send_to(from, &a, sizeof a);
        return;
    }

    if (s_net.isHost && h->type == PKT_JOIN && len >= (int)sizeof(NetPktJoin)) {
        const NetPktJoin* j = (const NetPktJoin*)buf;
        if (s_net.peerPresent && !fromPeer) {
            NetPktReject r;
            net_fill_hdr(&r.h, PKT_REJECT);
            r.reason = REJ_FULL;
            net_send_to(from, &r, sizeof r);
            return;
        }
        if (!fromPeer) {
            net_reset_peer();
            s_net.peer = from;
        }
        s_net.peerDuelOn = j->duel;
        // The roster: the joiner's device token keys a saved character. A token that matches a slot is loaded as
        // itself (the host's save is the authority) unless the joiner made its character this session, when the
        // joiner's identity takes the slot; a token with no slot and a character made this session is made from what
        // the joiner brought. A token with no slot and no character made this session is offered the roster instead
        // (the list chunk): the joiner picks a saved character to take over, or makes a new one, and the CHOOSE
        // resolves it. The assigned identity rides the WELCOME so the guest plays what the host says it is.
        if (Net_RosterFind(j->token) < 0 && !j->created) {
            // Offer the roster and wait for the pick. The joiner's JOIN identity is kept for "make a new character";
            // its JOINs re-sent every 500 ms while it picks re-offer the roster and keep the wait alive.
            snprintf(s_net.pendingName, sizeof s_net.pendingName, "%s", j->name);
            s_net.pendingCharId = j->characterId;
            s_net.pendingFlag = j->flag;
            snprintf(s_net.pendingToken, sizeof s_net.pendingToken, "%s", j->token);
            NetPktRoster r;
            memset(&r, 0, sizeof r);
            net_fill_hdr(&r.h, PKT_ROSTER);
            r.count = Net_RosterCount();
            r.free = NET_ROSTER_MAX - r.count;
            for (int i = 0; i < r.count; i++) {
                NetRosterSlot rs;
                Net_RosterGet(i, &rs);
                snprintf(r.e[i].name, sizeof r.e[i].name, "%s", rs.name);
                r.e[i].characterId = rs.characterId;
                r.e[i].flag = rs.flag;
                r.e[i].inUse = (unsigned char)rs.inUse;
            }
            net_send_to(from, &r, sizeof r);
            s_net.peerAwaitingChoose = 1;
            s_net.chooseLastSeen = Net_NowMs();
            net_event("Waiting for the player to choose a character ...");
            return;
        }
        int slot = Net_RosterAssign(j->token, j->name, j->characterId, j->flag, j->created);
        const char* assignedName = j->name;
        int assignedCharacterId = j->characterId;
        int assignedFlag = j->flag;
        if (slot >= 0) {
            s_net.peerSlot = slot;
            Net_RosterSetInUse(slot, 1);
            NetRosterSlot rs;
            Net_RosterGet(slot, &rs);
            assignedName = rs.name;
            assignedCharacterId = rs.characterId;
            assignedFlag = rs.flag;
        } else {
            s_net.peerSlot = -1; // the roster is full: the guest plays what it brought, unsaved
        }
        net_welcome(from, assignedName, assignedCharacterId, assignedFlag);
        return;
    }
    if (s_net.isHost && h->type == PKT_CHOOSE && len >= (int)sizeof(NetPktChoose)) {
        // The joiner's roster pick, answering the ROSTER this host offered (the list chunk). A stray or repeated
        // CHOOSE -- the guest re-sends it every 500 ms until the WELCOME -- is ignored once the wait is over.
        if (!fromPeer || !s_net.peerAwaitingChoose)
            return;
        int slot = ((const NetPktChoose*)buf)->slot;
        const char* assignedName = s_net.pendingName;
        int assignedCharacterId = s_net.pendingCharId;
        int assignedFlag = s_net.pendingFlag;
        int chosenSlot = -1;
        if (slot >= 0 && slot < Net_RosterCount()) {
            NetRosterSlot rs;
            Net_RosterGet(slot, &rs);
            if (!rs.inUse) {
                // Take over the saved character: the host's save is the authority, and the slot keeps its owner's
                // token -- this joiner plays the character, it does not claim it.
                chosenSlot = slot;
                assignedName = rs.name;
                assignedCharacterId = rs.characterId;
                assignedFlag = rs.flag;
            }
        }
        if (chosenSlot < 0) {
            // Make a new character from the JOIN identity kept when the roster was offered (the pick's -1), or play
            // on unsaved if the roster is full.
            int made = Net_RosterAssign(s_net.pendingToken, s_net.pendingName, s_net.pendingCharId, s_net.pendingFlag,
                                        1);
            if (made >= 0) {
                chosenSlot = made;
                NetRosterSlot rs;
                Net_RosterGet(made, &rs);
                assignedName = rs.name;
                assignedCharacterId = rs.characterId;
                assignedFlag = rs.flag;
            }
        }
        if (chosenSlot >= 0) {
            s_net.peerSlot = chosenSlot;
            Net_RosterSetInUse(chosenSlot, 1);
        } else {
            s_net.peerSlot = -1; // the roster is full: the guest plays what it brought, unsaved
        }
        s_net.peerAwaitingChoose = 0;
        net_welcome(from, assignedName, assignedCharacterId, assignedFlag);
        return;
    }
    if (!fromPeer)
        return;
    s_net.lastRecv = Net_NowMs();

    switch (h->type) {
    case PKT_WELCOME:
        if (!s_net.isHost && len >= (int)sizeof(NetPktWelcome)) {
            const NetPktWelcome* w = (const NetPktWelcome*)buf;
            char nm[NET_NAME_LEN];
            snprintf(nm, sizeof nm, "%s", w->name);
            s_net.peerDuelOn = w->duel;
            s_net.peerCharacterId = w->characterId;
            s_net.hostDifficulty = w->difficulty; // the host's difficulty; the guest applies it after its save load
            // The host's roster assigned this player a character -- the saved slot's, or the joiner's own on a
            // first join. It is what they play, over what this machine proposed in JOIN; the lobby syncs its copy
            // of the identity from the view.
            snprintf(s_net.myName, sizeof s_net.myName, "%s", w->assignedName);
            s_net.myCharacterId = w->assignedCharacterId;
            s_net.myFlag = w->assignedFlag <= 4 ? w->assignedFlag : 4;
            s_net.myCharacterAssigned = 1;
            // The pick is done -- the host assigned a character (the saved slot's, the taken-over one, or the new
            // one). The selection ends; a peer lost later restarts the join from a clean JOIN, not a stale pick.
            s_net.selecting = 0;
            s_net.chooseSlot = -2;
            net_peer_connected(nm);
        }
        break;
    case PKT_ROSTER:
        // The host offered its roster (this joiner's token matched no slot and it made no character): copy it for
        // the pick screen and start selecting. The guest's JOIN keeps going out while no pick is made (the tick
        // re-sends it), which re-offers and keeps the host's wait alive; joinStarted restarts so the join's own
        // timeout does not fire while the player picks.
        if (!s_net.isHost && len >= (int)sizeof(NetPktRoster)) {
            const NetPktRoster* r = (const NetPktRoster*)buf;
            s_net.rosterCount = r->count < 0 ? 0 : (r->count < NET_ROSTER_MAX ? r->count : NET_ROSTER_MAX);
            s_net.rosterFree = r->free;
            for (int i = 0; i < NET_ROSTER_MAX; i++)
                s_net.roster[i] = r->e[i];
            s_net.selecting = 1;
            s_net.joinStarted = Net_NowMs();
        }
        break;
    case PKT_REJECT:
        if (!s_net.isHost && len >= (int)sizeof(NetPktReject)) {
            int reason = ((const NetPktReject*)buf)->reason;
            net_event(reason == REJ_FULL ? "That game is full." : "That game runs a different version.");
            net_close_socket();
            s_net.mode = NET_MODE_IDLE;
            net_reset_peer();
        }
        break;
    case PKT_LEAVE:
        if (s_net.isHost) {
            net_event("%s left your game.", s_net.peerName[0] ? s_net.peerName : "The other player");
            net_reset_peer();
            s_net.mode = NET_MODE_HOSTING;
        } else {
            net_event("%s closed the game.", s_net.peerName[0] ? s_net.peerName : "The host");
            net_close_socket();
            s_net.mode = NET_MODE_IDLE;
            net_reset_peer();
        }
        break;
    case PKT_STATUS:
        {
            char diagFrom[64];
            Net_AddrText(from, diagFrom, (int)sizeof diagFrom);
        }
        if (len >= (int)sizeof(NetPktStatus) && s_net.mode == NET_MODE_CONNECTED) {
            const NetPktStatus* p = (const NetPktStatus*)buf;
            unsigned int now = Net_NowMs();
            snprintf(s_net.peerName, sizeof s_net.peerName, "%s", p->name);
            s_net.peerWhere = p->where;
            s_net.peerFlag = p->flag <= 4 ? p->flag : 4;
            s_net.peerInBattle = p->inBattle;
            s_net.peerBattleMatch = p->battleMatch;
            s_net.peerXPosHi = p->xPosHi;
            s_net.peerYPosHi = p->yPosHi;
            s_net.peerShipType = p->shipType;
            s_net.peerHeading = (int)p->heading;
            s_net.peerSentMs = h->sender_ms;
            s_net.peerSentAt = now;
            if (p->echoMs) {
                // The peer echoed the sender_ms of the last STATUS we sent, and how long ago it heard it; what is
                // left over is the round trip. Smoothed as the mod smoothed it.
                int rtt = (int)(now - p->echoMs - p->echoHold);
                if (rtt >= 0 && rtt < 10000)
                    s_net.pingMs = s_net.pingMs < 0 ? rtt : (s_net.pingMs * 3 + rtt) / 4;
            }
            if (!s_net.isHost) {
                s_net.mirror = p->mirror;
            }
            // The peer's armed match, either direction: the defending side's poll (the overworld attack, or the
            // guest's lobby spin) acts on a new id. This side's own armed match is left alone -- the host keeps its
            // own while a guest's attack arrives, and the same the other way round.
            s_net.peerArmed = p->armed;
        }
        break;
    case PKT_STATE:
        // The peer's ship state for our puppet, 20 Hz. Only the match we are in: another match's states are the
        // peer's from before, or a different battle.
        if (len >= (int)sizeof(NetPktState) && s_net.inBattleMatch != 0) {
            const NetPktState* p = (const NetPktState*)buf;
            if (p->match == s_net.inBattleMatch) {
                s_net.peerState = p->s;
                s_net.peerStateAt = Net_NowMs();
            }
        }
        break;
    case PKT_FIRE:
        // A broadside the peer started: into the ring, oldest kept. The battle reads them out and resolves the
        // hits against its own ship -- damage is owner-authoritative.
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
        // The guest's combat slice, sent once it is in the battle (the duel chunk), so the host has it ready for the
        // duel the boarding forces. This side's match, or the match the peer armed: a guest-armed attack's DUELREQ
        // goes out as soon as the guest is in the battle, which can be before this side's poll has armed the match --
        // the armed STATUS precedes it on the wire (Net_CmdArmMatch sends it at once), so peerArmed carries it. A
        // repeat for the same match just refreshes the slice.
        if (len >= (int)sizeof(NetPktDuelReq) && s_net.isHost && s_net.mode == NET_MODE_CONNECTED) {
            const NetPktDuelReq* p = (const NetPktDuelReq*)buf;
            if (p->match == s_net.inBattleMatch || p->match == s_net.peerArmed.id) {
                s_net.peerDuelSlice = p->slice;
                s_net.peerDuelSliceValid = 1;
            }
        }
        break;
    case PKT_DUELSTART:
        // The host's duel setup, sent when the boarding forces the duel (the duel chunk). The guest acts on a new
        // match id -- it remembers the id it last acted on, so this only needs to carry the current one.
        if (len >= (int)sizeof(NetPktDuelStart) && !s_net.isHost && s_net.mode == NET_MODE_CONNECTED) {
            const NetPktDuelStart* p = (const NetPktDuelStart*)buf;
            // This battle's match: a past battle's late DUELSTART must not pull the guest into a stale duel.
            if (p->match != 0 && p->match == s_net.inBattleMatch) {
                s_net.duelStart = p->a;
                s_net.duelStartId = p->match;
            }
        }
        break;
    case PKT_DUELIN:
        // The guest's fighter input for the host-authoritative duel (the duel sync): the move the guest's fighter
        // asked for this tick and the one it has queued. The host polls the latest once a tick and runs it as
        // fighter 1's; only this side's match, and the latest wins (a missed tick is carried by the next).
        if (len >= (int)sizeof(NetPktDuelIn) && s_net.isHost && s_net.inBattleMatch != 0) {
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
        // The host's state of both fighters for one tick, for the guest to render with no simulation (the duel
        // sync). The guest polls the latest once a tick; a dropped packet holds the last state one tick longer.
        if (len >= (int)sizeof(NetPktDuelState) && !s_net.isHost && s_net.mode == NET_MODE_CONNECTED) {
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
        // The weapon the guest picked before the steel (the duel sync): the host runs fighter 1 with it.
        if (len >= (int)sizeof(NetPktDuelWpn) && s_net.isHost && s_net.inBattleMatch != 0) {
            const NetPktDuelWpn* p = (const NetPktDuelWpn*)buf;
            if (p->match == s_net.inBattleMatch) {
                s_net.peerDuelWeapon = p->weapon;
            }
        }
        break;
    case PKT_DUELEND:
        // The duel's outcome (the duel sync): the guest's duel ends on it and maps it to the battle as its own.
        if (len >= (int)sizeof(NetPktDuelEnd) && !s_net.isHost && s_net.mode == NET_MODE_CONNECTED) {
            const NetPktDuelEnd* p = (const NetPktDuelEnd*)buf;
            // The duel this side acts on: a past battle's late DUELEND is what ended the guest's duel early on the
            // next one's first tick (the poll does not consume, so the flag would still be set).
            if (p->match != 0 && p->match == s_net.duelStartId) {
                s_net.duelEndValid = 1;
                s_net.duelEndWonLost = p->wonLost;
                s_net.duelEndPlayerCrew = p->playerCrew;
                s_net.duelEndEnemyCrew = p->enemyCrew;
                s_net.duelEndFrames = p->frames;
            }
        }
        break;
    default:
        // PKT_BOARD: the wire format is in NetProto.h; the boarding chunk handles it.
        break;
    }
}

// Ends the session. notify sends the peer a LEAVE (three times, as the mod had it) when connected; the join
// timeout and the shutdown use it without.
static void net_do_leave(int notify)
{
    // A LEAVE goes out when connected -- and when a guest backs out of the roster pick (the list chunk), so the
    // host's wait for the pick ends at once instead of running out its deadline.
    if (notify && (s_net.mode == NET_MODE_CONNECTED || (s_net.mode == NET_MODE_JOINING && s_net.selecting))) {
        NetPktHdr lv;
        net_fill_hdr(&lv, PKT_LEAVE);
        for (int i = 0; i < 3; i++)
            net_send_to(s_net.peer, &lv, sizeof lv);
    }
    net_close_socket();
    s_net.mode = NET_MODE_IDLE;
    s_net.isHost = 0;
    net_reset_peer();
    memset(&s_net.armed, 0, sizeof s_net.armed);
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
    s_net.port = port;
    // The host is the save authority for the characters on it: load its roster (every slot free -- nobody is
    // connected at start) so a returning player is recognised by device token.
    Net_RosterLoad();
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
    s_net.peer = peer;
    s_net.mode = NET_MODE_JOINING;
    s_net.isHost = 0;
    s_net.joinStarted = Net_NowMs();
    s_net.lastJoinSent = 0; // so the first JOIN goes out on this frame's tick
    Net_AddrText(peer, s_net.peerAddrText, sizeof s_net.peerAddrText);
    net_event("Connecting to %s ...", s_net.peerAddrText);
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
    // The guest's JOIN, re-sent every 500 ms until the host answers -- with a WELCOME (the automatic path) or with
    // a ROSTER to pick from (the list chunk). While the roster is being picked from (selecting, no pick made yet)
    // the JOINs keep going: they re-offer the roster and keep the host's wait for the pick alive.
    if (s_net.mode == NET_MODE_JOINING && s_net.chooseSlot == -2 && t - s_net.lastJoinSent > 500) {
        NetPktJoin j;
        memset(&j, 0, sizeof j);
        net_fill_hdr(&j.h, PKT_JOIN);
        snprintf(j.name, sizeof j.name, "%s", s_net.myName);
        j.duel = (unsigned char)s_duelOn;
        j.characterId = s_net.myCharacterId;
        snprintf(j.token, sizeof j.token, "%s", Net_TokenGet());
        j.flag = (unsigned char)s_net.myFlag;
        j.created = (unsigned char)(s_net.myHasCharacter ? 1 : 0);
        net_send_to(s_net.peer, &j, sizeof j);
        s_net.lastJoinSent = t;
        if (t - s_net.joinStarted > 10000) {
            net_event("No answer from %s.", s_net.peerAddrText);
            net_do_leave(0);
        }
    }
    // The guest's pick, re-sent every 500 ms until the host answers it with a WELCOME (the list chunk). The join
    // timeout gave way to this one once a pick was made.
    if (s_net.mode == NET_MODE_JOINING && s_net.chooseSlot != -2 && t - s_net.lastChooseSent > 500) {
        NetPktChoose c;
        memset(&c, 0, sizeof c);
        net_fill_hdr(&c.h, PKT_CHOOSE);
        c.slot = s_net.chooseSlot;
        net_send_to(s_net.peer, &c, sizeof c);
        s_net.lastChooseSent = t;
        if (t - s_net.chooseStarted > 10000) {
            net_event("No answer from %s.", s_net.peerAddrText);
            net_do_leave(0);
        }
    }
    // The host's wait for a pick: the peer went quiet (its JOINs and CHOOSEs stopped) -- give it up and wait for the
    // next joiner. The guest's own pick timeout catches the other direction (the host gone).
    if (s_net.isHost && s_net.peerAwaitingChoose && (int)(t - s_net.chooseLastSeen) > 15000) {
        net_event("The player never chose a character.");
        net_reset_peer();
    }
    if (s_net.mode == NET_MODE_CONNECTED) {
        if ((int)(t - s_net.lastRecv) > 6000) {
            net_event("Lost the connection to %s.", s_net.peerName);
            if (s_net.isHost) {
                net_reset_peer();
                s_net.mode = NET_MODE_HOSTING;
            } else {
                net_reset_peer();
                s_net.mode = NET_MODE_JOINING;
                s_net.joinStarted = t; // and the joins start again
            }
        } else if (t - s_net.lastStatusSent > 250) {
            net_send_status();
            s_net.lastStatusSent = t;
        }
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

void Net_CmdSetDiscovery(bool on)
{
    net_ensure_init();
    s_net.discOn = on ? 1 : 0;
}

void Net_SetWhere(int where)
{
    net_ensure_init();
    s_net.myWhere = where;
}

void Net_SetPresence(int xPosHi, int yPosHi, int shipType, int heading)
{
    net_ensure_init();
    s_net.myXPosHi = xPosHi;
    s_net.myYPosHi = yPosHi;
    s_net.myShipType = shipType;
    s_net.myHeading = heading;
}

void Net_CmdSetCharacterId(unsigned char characterId)
{
    net_ensure_init();
    s_net.myCharacterId = characterId;
}

void Net_CmdSetHasCharacter(bool created)
{
    net_ensure_init();
    s_net.myHasCharacter = created ? 1 : 0;
}

void Net_CmdChoose(int slot)
{
    net_ensure_init();
    s_net.chooseSlot = slot;
    s_net.chooseStarted = Net_NowMs();
    s_net.lastChooseSent = 0; // so the CHOOSE goes out on this frame's tick
}

// The state send's throttle, ms: the mod's battle STATE went at 20 Hz, and so does ours.
enum {
    NET_STATE_INTERVAL_MS = 50,
};

unsigned int Net_CmdArmMatch(int seed, int difficulty)
{
    net_ensure_init();
    // Either side, with its peer (the mode reads CONNECTED once the guest has joined). The lobby's Start Battle is
    // the host's; the overworld attack is whichever player picks the peer's flagship.
    if (s_net.mode != NET_MODE_CONNECTED || !s_net.peerPresent) {
        return 0;
    }
    do {
        s_net.matchCounter++;
    } while (s_net.matchCounter == 0); // the wire's 0 means no match
    // This side's half of the id space (the host's ids keep the top bit clear, the guest's set it), so the two
    // sides' ids never collide: a both-attack-at-once pair runs two matches the battle's match-id gate keeps apart
    // (nothing desyncs on mismatched seeds), each ending by the players' own hand; the poll then converges them.
    s_net.armed.id = s_net.matchCounter | (s_net.isHost ? 0u : 0x80000000u);
    s_net.armed.seed = (unsigned int)seed;
    s_net.armed.difficulty = difficulty < 0 ? 0 : (difficulty > 4 ? 4 : difficulty);
    s_net.armed.mirror = s_net.mirror;
    // Out now, not on the 250 ms tick: the peer is waiting to start its side of the match.
    net_send_status();
    s_net.lastStatusSent = Net_NowMs();
    return s_net.armed.id;
}

void Net_CmdDisarmMatch()
{
    net_ensure_init();
    // This side's armed match (the side that armed): the peer's copy clears from the next STATUS. A no-op when this
    // side armed nothing -- the defending side's DoPvpBattle disarms too, having armed no match of its own.
    if (s_net.mode != NET_MODE_CONNECTED) {
        return;
    }
    if (s_net.armed.id == 0) {
        return; // nothing armed: no change, so no STATUS needed
    }
    s_net.armed.id = 0;
    net_send_status();
    s_net.lastStatusSent = Net_NowMs();
}

unsigned int Net_GetArmedId()
{
    net_ensure_init();
    if (s_net.mode != NET_MODE_CONNECTED)
        return 0;
    // The peer's armed match -- unless it is the one this side just fought: the peer's disarm may not have arrived
    // yet, and the poll must not re-enter a spent match.
    if (s_net.peerArmed.id == s_net.lastFoughtMatch)
        return 0;
    return s_net.peerArmed.id;
}

void Net_GetArmedMatch(int* seed, int* difficulty, int* mirror)
{
    net_ensure_init();
    *seed = (int)s_net.peerArmed.seed;
    *difficulty = s_net.peerArmed.difficulty;
    *mirror = s_net.peerArmed.mirror;
}

void Net_NoteFoughtMatch(unsigned int matchId)
{
    net_ensure_init();
    // The match this side has fought: Net_GetArmedId filters it out of the peer's armed id, so a poll after the
    // battle does not re-enter the spent match while the peer's disarm is still in flight.
    s_net.lastFoughtMatch = matchId;
}

void Net_CmdSetInBattle(unsigned int matchId)
{
    net_ensure_init();
    s_net.inBattleMatch = matchId;
    if (matchId != 0) {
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
        // against peerArmed before this side's set-in-battle, and the slice only refreshes. peerDuelWeapon goes
        // back to -1 (DUELWPN is match-gated on arrival, so only this battle's pick can set it).
        s_net.duelStartId = 0;
        s_net.duelInValid = 0;
        s_net.duelStateValid = 0;
        s_net.duelEndValid = 0;
        s_net.peerDuelWeapon = -1;
    }
}

void Net_SendState(const NetShipState* s, int windSpeed, unsigned int windA, unsigned int windB)
{
    net_ensure_init();
    if (!s || s_net.mode != NET_MODE_CONNECTED || s_net.inBattleMatch == 0)
        return;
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
    net_send_to(s_net.peer, &p, sizeof p);
}

void Net_SendFire(unsigned int fireSeq, const NetShipState* s)
{
    net_ensure_init();
    if (!s || s_net.mode != NET_MODE_CONNECTED || s_net.inBattleMatch == 0)
        return;
    NetPktFire p;
    memset(&p, 0, sizeof p);
    net_fill_hdr(&p.h, PKT_FIRE);
    p.match = s_net.inBattleMatch;
    p.fire_seq = fireSeq;
    p.s = *s;
    net_send_to(s_net.peer, &p, sizeof p);
}

void Net_SendAbort()
{
    net_ensure_init();
    if (s_net.mode != NET_MODE_CONNECTED || s_net.inBattleMatch == 0)
        return;
    NetPktAbort p;
    memset(&p, 0, sizeof p);
    net_fill_hdr(&p.h, PKT_ABORT);
    p.match = s_net.inBattleMatch;
    net_send_to(s_net.peer, &p, sizeof p);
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
    // The guest's, for the battle it is in. The host keeps the slice for the duel the boarding forces.
    if (!slice || s_net.isHost || s_net.mode != NET_MODE_CONNECTED || match == 0)
        return;
    NetPktDuelReq p;
    memset(&p, 0, sizeof p);
    net_fill_hdr(&p.h, PKT_DUELREQ);
    p.match = match;
    p.slice = *slice;
    net_send_to(s_net.peer, &p, sizeof p);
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
    // The host's, mid-battle with its peer: the duel belongs to the battle match, so the match id gates it both ways.
    if (!args || !s_net.isHost || s_net.mode != NET_MODE_CONNECTED || !s_net.peerPresent || s_net.inBattleMatch == 0)
        return 0;
    NetPktDuelStart p;
    memset(&p, 0, sizeof p);
    net_fill_hdr(&p.h, PKT_DUELSTART);
    p.match = s_net.inBattleMatch;
    p.a = *args;
    net_send_to(s_net.peer, &p, sizeof p);
    return 1;
}

unsigned int Net_GetDuelStart(NetDuelArgs* out)
{
    net_ensure_init();
    if (s_net.isHost || s_net.mode != NET_MODE_CONNECTED)
        return 0;
    if (out)
        *out = s_net.duelStart;
    return s_net.duelStartId;
}

// The duel sync (Phase 2b task 3): the host-authoritative duel's channels and its outcome. The guest sends its
// fighter's resolved move once a tick (Net_SendDuelIn); the host polls the latest (Net_GetDuelIn) and runs it as
// fighter 1's. The host sends its state of both fighters once a tick (Net_SendDuelState); the guest polls the
// latest (Net_GetDuelState) and renders it with no simulation of its own. The host sends the outcome once the
// fight decides (Net_SendDuelEnd); the guest polls it (Net_GetDuelEnd) and ends its duel on it. As with the rest
// of the duel plumbing the net layer owns the match id (the guest's from its DUELSTART, the host's from its
// battle), so the duel does not pass one; the *Valid flags gate the polls, and a poll does not consume (a lost
// packet holds the last input or state one tick longer rather than dropping it).
void Net_SendDuelIn(int tick, int move, int queuedMove)
{
    net_ensure_init();
    // The guest's, for the duel the host's DUELSTART armed: the match id it acts on ties the input to that duel.
    if (s_net.isHost || s_net.mode != NET_MODE_CONNECTED || s_net.duelStartId == 0)
        return;
    NetPktDuelIn p;
    memset(&p, 0, sizeof p);
    net_fill_hdr(&p.h, PKT_DUELIN);
    p.match = s_net.duelStartId;
    p.tick = tick;
    p.move = (short)move;
    p.queuedMove = (short)queuedMove;
    net_send_to(s_net.peer, &p, sizeof p);
}

int Net_GetDuelIn(int* tick, int* move, int* queuedMove)
{
    net_ensure_init();
    if (!s_net.isHost || s_net.mode != NET_MODE_CONNECTED || !s_net.duelInValid)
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
    // The host's, mid-battle with its peer: the duel belongs to the battle match, so the match id gates it.
    if (!s_net.isHost || s_net.mode != NET_MODE_CONNECTED || !f || s_net.inBattleMatch == 0)
        return;
    NetPktDuelState p;
    memset(&p, 0, sizeof p);
    net_fill_hdr(&p.h, PKT_DUELSTATE);
    p.match = s_net.inBattleMatch;
    p.tick = tick;
    p.f[0] = f[0];
    p.f[1] = f[1];
    net_send_to(s_net.peer, &p, sizeof p);
}

int Net_GetDuelState(NetDuelFighterState f[2], int* tick)
{
    net_ensure_init();
    if (s_net.isHost || s_net.mode != NET_MODE_CONNECTED || !s_net.duelStateValid)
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
    if (!s_net.isHost || s_net.mode != NET_MODE_CONNECTED || s_net.inBattleMatch == 0)
        return;
    NetPktDuelEnd p;
    memset(&p, 0, sizeof p);
    net_fill_hdr(&p.h, PKT_DUELEND);
    p.match = s_net.inBattleMatch;
    p.wonLost = wonLost;
    p.playerCrew = playerCrew;
    p.enemyCrew = enemyCrew;
    p.frames = frames;
    net_send_to(s_net.peer, &p, sizeof p);
}

int Net_GetDuelEnd(int* wonLost, int* playerCrew, int* enemyCrew)
{
    net_ensure_init();
    if (s_net.isHost || s_net.mode != NET_MODE_CONNECTED || !s_net.duelEndValid)
        return 0;
    if (wonLost)
        *wonLost = s_net.duelEndWonLost;
    if (playerCrew)
        *playerCrew = s_net.duelEndPlayerCrew;
    if (enemyCrew)
        *enemyCrew = s_net.duelEndEnemyCrew;
    return 1;
}

void Net_GetView(NetView* v)
{
    net_ensure_init();
    memset(v, 0, sizeof *v);
    v->mode = s_net.mode;
    v->isHost = s_net.isHost;
    v->port = s_net.port;
    snprintf(v->status, sizeof v->status, "%s", s_net.status);
    snprintf(v->myName, sizeof v->myName, "%s", s_net.myName);
    v->myCharacterId = s_net.myCharacterId;
    v->myCharacterAssigned = s_net.myCharacterAssigned;
    v->selecting = s_net.selecting;
    v->chooseSlot = s_net.chooseSlot;
    v->rosterCount = s_net.rosterCount;
    v->rosterFree = s_net.rosterFree;
    for (int i = 0; i < NET_ROSTER_MAX; i++)
        v->roster[i] = s_net.roster[i];
    v->peerPresent = s_net.peerPresent;
    snprintf(v->peerName, sizeof v->peerName, "%s", s_net.peerName);
    v->peerCharacterId = s_net.peerCharacterId;
    snprintf(v->peerAddr, sizeof v->peerAddr, "%s", s_net.peerAddrText);
    v->peerWhere = s_net.peerWhere;
    v->peerInBattle = s_net.peerInBattle;
    v->peerBattleMatch = s_net.peerBattleMatch;
    v->peerXPosHi = s_net.peerXPosHi;
    v->peerYPosHi = s_net.peerYPosHi;
    v->peerShipType = s_net.peerShipType;
    v->peerHeading = s_net.peerHeading;
    v->pingMs = s_net.pingMs;
    v->mirror = s_net.mirror;
    v->hostDifficulty = s_net.hostDifficulty;
    v->armed = s_net.armed;
    v->myFlag = s_net.myFlag;
    v->peerFlag = s_net.peerFlag;
    snprintf(v->lanIps, sizeof v->lanIps, "%s", s_net.lanIps);
    v->nFound = s_net.nFound;
    for (int i = 0; i < s_net.nFound; i++)
        v->found[i] = s_net.found[i];
}

#endif
