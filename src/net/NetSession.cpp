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

#include "net/NetSock.h"

#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>

// The sizes the wire format promises (NetProto.h): if a field ever changes shape, this fails here and not on the
// wire. The asserts live here, not in the header, because the header is included by builds that never compile the
// net code and cl 13.10 has no static_assert.
static_assert(sizeof(NetPktHdr) == 16, "NetPktHdr");
static_assert(sizeof(NetPktJoin) == 42, "NetPktJoin");
static_assert(sizeof(NetPktWelcome) == 42, "NetPktWelcome");
static_assert(sizeof(NetPktReject) == 20, "NetPktReject");
static_assert(sizeof(NetPktStatus) == 84, "NetPktStatus");
static_assert(sizeof(NetPktState) == 92, "NetPktState");
static_assert(sizeof(NetPktFire) == 84, "NetPktFire");
static_assert(sizeof(NetPktAnnounce) == 48, "NetPktAnnounce");
static_assert(sizeof(NetShipState) == 60, "NetShipState");
static_assert(sizeof(NetMatchInfo) == 16, "NetMatchInfo");

// The sword duel's capability byte, exchanged in JOIN/WELCOME. The duel chunk sets this from the duel setting;
// until then this side says it cannot duel.
static int s_duelOn = 0;

struct NetSessionState {
    int mode, isHost, port;
    char myName[NET_NAME_LEN];
    char status[200];
    unsigned char myCharacterId; // the player's chosen character model (0 = default)
    NetSocket sock; // the session's socket; NET_INVALID_SOCKET when closed
    NetAddr peer;   // the peer's address while joining or connected
    char peerAddrText[64];
    int peerPresent;
    char peerName[NET_NAME_LEN];
    unsigned char peerCharacterId; // the peer's chosen character model (0 = default)
    int peerWhere, peerInBattle;
    int peerDuelOn; // the peer's sword-duel capability (exchanged in JOIN/WELCOME); 1 until known
    unsigned int peerBattleMatch;
    unsigned int lastRecv, joinStarted, lastJoinSent, lastStatusSent;
    unsigned int peerSentMs, peerSentAt; // the peer's last STATUS, and when it arrived (the ping echo)
    int pingMs;
    unsigned int seq;
    int myWhere;
    int mirror;
    int myFlag, peerFlag;
    NetMatchInfo armed; // the host's started match, as the guest sees it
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
    s_net.pingMs = -1;
    s_net.peerSentMs = 0;
    if (!s_net.isHost) {
        memset(&s_net.armed, 0, sizeof s_net.armed);
    }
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
    p.inBattle = 0; // the battle chunk sets this from the game state
    p.isHost = (unsigned char)s_net.isHost;
    p.flag = (unsigned char)s_net.myFlag;
    p.battleMatch = 0; // ... and the id of the battle in progress
    p.echoMs = s_net.peerSentMs;
    p.echoHold = s_net.peerSentMs ? Net_NowMs() - s_net.peerSentAt : 0;
    if (s_net.isHost) {
        p.armed = s_net.armed;
        p.mirror = s_net.mirror;
    }
    // boardMatch/boardHostWins stay 0: the boarding chunk fills them.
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

static void net_handle_packet(const unsigned char* buf, int len, const NetAddr& from)
{
    if (len < (int)sizeof(NetPktHdr))
        return;
    const NetPktHdr* h = (const NetPktHdr*)buf;
    if (h->magic != NET_MAGIC)
        return;
    bool fromPeer = (s_net.mode == NET_MODE_CONNECTED || s_net.mode == NET_MODE_JOINING) && from.ip == s_net.peer.ip &&
                    from.port == s_net.peer.port;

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
        char nm[NET_NAME_LEN];
        snprintf(nm, sizeof nm, "%s", j->name);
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
        s_net.peerCharacterId = j->characterId;
        NetPktWelcome w;
        memset(&w, 0, sizeof w);
        net_fill_hdr(&w.h, PKT_WELCOME);
        snprintf(w.name, sizeof w.name, "%s", s_net.myName);
        w.duel = (unsigned char)s_duelOn;
        w.characterId = s_net.myCharacterId;
        net_send_to(from, &w, sizeof w);
        net_peer_connected(nm);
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
            net_peer_connected(nm);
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
        if (len >= (int)sizeof(NetPktStatus) && s_net.mode == NET_MODE_CONNECTED) {
            const NetPktStatus* p = (const NetPktStatus*)buf;
            unsigned int now = Net_NowMs();
            snprintf(s_net.peerName, sizeof s_net.peerName, "%s", p->name);
            s_net.peerWhere = p->where;
            s_net.peerFlag = p->flag <= 4 ? p->flag : 4;
            s_net.peerInBattle = p->inBattle;
            s_net.peerBattleMatch = p->battleMatch;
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
                s_net.armed = p->armed; // the battle chunk acts on a new armed.id
            }
        }
        break;
    default:
        // PKT_STATE / PKT_FIRE / PKT_BOARD / PKT_DUEL* / PKT_ABORT: the wire format is in NetProto.h; the battle
        // and duel chunks handle them.
        break;
    }
}

// Ends the session. notify sends the peer a LEAVE (three times, as the mod had it) when connected; the join
// timeout and the shutdown use it without.
static void net_do_leave(int notify)
{
    if (notify && s_net.mode == NET_MODE_CONNECTED) {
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
    if (s_net.mode == NET_MODE_JOINING && t - s_net.lastJoinSent > 500) {
        NetPktJoin j;
        memset(&j, 0, sizeof j);
        net_fill_hdr(&j.h, PKT_JOIN);
        snprintf(j.name, sizeof j.name, "%s", s_net.myName);
        j.duel = (unsigned char)s_duelOn;
        j.characterId = s_net.myCharacterId;
        net_send_to(s_net.peer, &j, sizeof j);
        s_net.lastJoinSent = t;
        if (t - s_net.joinStarted > 10000) {
            net_event("No answer from %s.", s_net.peerAddrText);
            net_do_leave(0);
        }
    }
    if (s_net.mode == NET_MODE_CONNECTED) {
        if (t - s_net.lastRecv > 6000) {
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

void Net_CmdSetCharacterId(unsigned char characterId)
{
    net_ensure_init();
    s_net.myCharacterId = characterId;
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
    v->peerPresent = s_net.peerPresent;
    snprintf(v->peerName, sizeof v->peerName, "%s", s_net.peerName);
    v->peerCharacterId = s_net.peerCharacterId;
    snprintf(v->peerAddr, sizeof v->peerAddr, "%s", s_net.peerAddrText);
    v->peerWhere = s_net.peerWhere;
    v->peerInBattle = s_net.peerInBattle;
    v->peerBattleMatch = s_net.peerBattleMatch;
    v->pingMs = s_net.pingMs;
    v->mirror = s_net.mirror;
    v->armed = s_net.armed;
    v->myFlag = s_net.myFlag;
    v->peerFlag = s_net.peerFlag;
    snprintf(v->lanIps, sizeof v->lanIps, "%s", s_net.lanIps);
    v->nFound = s_net.nFound;
    for (int i = 0; i < s_net.nFound; i++)
        v->found[i] = s_net.found[i];
}

#endif