#ifndef NET_NETPROTO_H
#define NET_NETPROTO_H

// The PvP wire format: what two copies of the game exchange over UDP. Ported from DENYHAX's Pirates! PvP mod
// (github.com/DENYHAX/sidmeierspirates-pvp, MIT) -- the packet layout is its design (src/pvp.c, "wire format").
// This port is ours-to-ours only: the mod's text_sha compatibility hash is replaced by NET_PROTO_VERSION below,
// and the mod's hook machinery, STUN probe, pvp.ini and window-title code are not part of this port at all.
//
// NetSession handles the handshake, STATUS/ping, LEAVE and discovery packets. The STATE and FIRE packets are defined
// here so the format is complete and stable from the start; the battle chunk fills them in (their fields mirror the
// mod's). The duel packets are the duel chunk's: reshaped (2026-12-26) from the mod's lockstep design to a
// host-authoritative one -- the host runs both fighters and streams their state, the guest sends inputs -- with the
// combat slice the duel reads (docs/features/multiplayer.md Phase 2b).
//
// The fields are plain C types, as the rest of src/ is (the sizes the wire promises are pinned by the
// static_asserts at the top of NetSession.cpp, which only the builds that compile the net code see).

#define NET_MAGIC 0x50565031u // "1PVP", as the mod had it
#define NET_PROTO_VERSION 13  // bumped when the wire format changes; a mismatch is refused with REJ_VERSION. 13
                              // (2027-01-01): STATUS carries the sender's plunder (NetPktStatus.plunder), so the
                              // peers can join the top pirates' list -- a display-only merge, they are not world
                              // pirates. The town hints' sightings stay local (no wire): you only know what you saw.
                              // It also carries the sender's flagship velocity (velXHi/velYHi, measured sender-side
                              // from its own per-frame motion), so the peer's view glides the flagship between the
                              // 250 ms updates, and the sender's chosen flag and sail-emblem file names
                              // (flagName/sailName), so the peer's flagship can wear them -- the textures stay on
                              // each install, no asset rides the wire.
                              // 12 (2027-01-01): the appearance pool grows the bartender and the mysterious traveller,
                              // placed ahead of the barmaid and the daughters, and the pool's indices are the wire's
                              // characterId -- those four values move by two. 11
                              // (2026-12-30): the victor's gold is a fixed award, not a share of the ship's worth, so
                              // NetPktStatus.pvpVictorGold widens to an unsigned short (0..PVP_VICTOR_GOLD_MAX), and
                              // the flagship's presence grows its ship state -- upgrades, handling and guns -- so a
                              // captured peer ship carries what the peer's ship had. 10
                              // (2026-12-29): the armed match carries its target slot (NetMatchInfo.target), so in an
                              // N-player session only the attacked peer is pulled in -- before, every peer's poll saw
                              // the arm and all were yanked into the battle (the 3-player phantom). 9 was the PvP
                              // session rules riding STATUS host-only. 8 was Stage 4's roster scrap: JOIN loses its
                              // device token and its created byte, and PKT_ROSTER/PKT_CHOOSE become reserved holes.
                              // 7 was Phase 4's scaling: the mesh, the slots, the membership snapshots.
#define NET_DEFAULT_PORT 27960
#define NET_NAME_LEN 24 // the player's name, the mod's NAME_LEN
#define NET_SKIN_NAME_LEN 48 // a custom flag or sail-emblem file name (version 13): the longest the ship's
                             // emblem prefix leaves room for a user's own naming; a longer name truncates, and a
                             // name this machine has no file for draws the peer's hull as the pirate default
#define NET_PLAYERS_MAX 4 // the session's size (Phase 4's scaling): the host is slot 0, joiners take slots 1..3
                          // (net/NetSession.cpp assigns the lowest free one at the join); a join with no slot free
                          // is refused with REJ_FULL. Match ids carry the minter's slot in their top two bits

// The victor's gold (NetPktStatus.pvpVictorGold): a fixed award, not a share of the peer ship's worth. The wire
// carries it as an unsigned short; the options page's slider and Config.ini clamp to it (menu/PvpMenu.h's rule).
#define PVP_VICTOR_GOLD_MAX 10000

enum eNetPacketType {
    PKT_JOIN = 1,    // guest -> host, every 500 ms until welcomed or refused
    PKT_WELCOME,     // host -> guest: the handshake is done
    PKT_REJECT,      // host -> guest: full, or a different protocol version
    PKT_STATUS,      // both ways, every 250 ms while connected: name, where, the ping echo, the armed match, the
                     // flagship's presence, the plunder stat, the flagship's velocity, the chosen flag and emblem
    PKT_LEAVE,       // either way, three times: the session is over
    PKT_STATE,       // 20 Hz ship state during a battle (the battle chunk)
    PKT_FIRE,        // a cannonball was fired, for the battle's effects (the battle chunk)
    PKT_DISCOVER,    // guest -> broadcast: is anybody hosting?
    PKT_ANNOUNCE,    // host -> the guest that asked: the game's name, players, port
    PKT_BOARD,       // the boarding verdict of a melee (the boarding chunk)
    PKT_DUELREQ,     // guest -> host: it asks to duel at the boarding, carrying its combat slice (the duel chunk)
    PKT_DUELSTART,   // host -> guest: the duel's whole setup -- both combat slices, the seed, the stage
    PKT_DUELWPN,     // the weapon each fighter picks before the steel
    PKT_DUELFR,      // reserved: the lockstep frame packet this was. The duel is host-authoritative now; PKT_DUELIN
                     // and PKT_DUELSTATE (below) replaced it, and this value is never sent
    PKT_DUELEND,     // host -> guest: the duel's outcome
    PKT_ABORT,       // the battle was called off (too far apart; the battle chunk)
    PKT_ROSTER,      // reserved hole: this was the host's saved-character roster (the list chunk). The roster is
                     // scrapped (Stage 4, 2026-12-29) -- every joiner brings their own career save and the host
                     // assigns no character. The value stays so the packet ids below do not renumber; never sent.
    PKT_CHOOSE,      // reserved hole, as above: the roster slot the joiner picked. Never sent.
    PKT_DUELIN,      // guest -> host: one tick's input -- the move and the queued move (the duel chunk)
    PKT_DUELSTATE,   // host -> guest: both fighters' state for one tick, for the guest to render (the duel chunk)
    PKT_PEERS,       // host -> every connected player: the membership snapshot (Phase 4's scaling) -- who is in,
                     // their slot, name and address -- sent on every change (join, leave, timeout) twice, so each
                     // machine's peer table is the snapshot and the data path is a mesh: the host is the hub of
                     // membership (it assigns the slots and sends the snapshots) but players talk to each other
                     // directly, battles and all
};

enum eNetReject {
    REJ_FULL = 1,    // no slot is free (the game holds NET_PLAYERS_MAX players)
    REJ_VERSION = 2, // a different protocol version
};

// Where in the game a player is; PKT_STATUS carries it so the other side's screen can show it.
enum eNetWhere {
    NET_WHERE_MENU = 0,
    NET_WHERE_PVP_MENU = 1,
    NET_WHERE_BATTLE = 2,
    NET_WHERE_OVERWORLD = 3, // sailing the overworld (Phase 3): the flagship's position rides STATUS while this is
                             // the where, so the peer's map can draw it sailing (NetPktStatus's presence fields)
    NET_WHERE_ASHORE = 4,    // in a port town (the moored-peer follow-up, docs/features/multiplayer.md item 3): the
                             // peer's flagship renders moored outside the port at its last fed position and is
                             // non-attackable -- the attack prompt and the attack range check both ask for
                             // NET_WHERE_OVERWORLD, so an ashore peer cannot be attacked into a battle its machine
                             // (in town, its poll not running) would fight as a ghost puppet. EnterPort sets it;
                             // the sailing loop feeds NET_WHERE_OVERWORLD again the frame it runs after the town.
};

#pragma pack(push, 1)

// Every packet starts with this. seq counts the sender's packets; sender_ms is Net_NowMs at the send, and the
// receiver echoes it back in PKT_STATUS to measure the round trip.
struct NetPktHdr {
    unsigned int magic;    // NET_MAGIC
    unsigned char proto;   // NET_PROTO_VERSION
    unsigned char type;    // eNetPacketType
    unsigned short pad;
    unsigned int seq;
    unsigned int sender_ms;
};

// A ship's state during a battle (the battle chunk): the mod's ShipState, read from the battle's ship record.
struct NetShipState {
    int x, y;
    unsigned int heading;
    int speed, turn, rudder, tgthead;
    int guns, crew, hull, sail, loaded, shot, flags;
    int type;
};

// A started battle (the battle chunk): the mod's MatchInfo.
struct NetMatchInfo {
    unsigned int id;        // 0 = none
    unsigned int seed;
    int difficulty;         // 0..4: the game's eDifficulty (the mod's simulator had three of its own, 0..2)
    int mirror;             // 1 = both players get the same ship
    unsigned char target;   // the slot this match is aimed at (0..3); 255 = none. The armer records it so that, in an
                            // N-player session, only the attacked peer's poll acts on the arm -- without it every
                            // peer's poll saw the arm and all were pulled into the battle (the 3-player phantom).
};

struct NetPktJoin {
    NetPktHdr h;
    char name[NET_NAME_LEN];
    unsigned char duel; // 1 = the joiner can run the sword duel; 0 until the duel chunk lands (the byte stays,
                        // so the format does not change when it does)
    unsigned char characterId; // the player's chosen character model (0 = default, from the signup sheet)
    unsigned char flag;  // the joiner's nationality, 0..4 (the slot is complete at join, not only from STATUS)
    // The roster's join-time assignment is scrapped (version 8): JOIN once carried the joiner's device token and a
    // created byte -- the host's roster keyed saved characters by the token and let a joiner with none take over a
    // saved slot. Every joiner now brings their own career save's identity (JOIN's name, model and nation), and the
    // host assigns no character, so both bytes are gone with the roster.
};

// One member of the session in the membership snapshot (Phase 4's scaling): the slot, the name and the address --
// enough for a machine to form its peer table and reach every other player directly. The address is "ip:port"
// text (IPv4 -- the socket layer is IPv4-only), the session's own addrText convention.
struct NetPktPeerInfo {
    char name[NET_NAME_LEN];
    unsigned char slot; // 1..3, a joiner (the snapshots never list the host: a guest's host entry is the WELCOME
                        // itself -- its name above, its address the packet came from)
    char addr[32];      // "ip:port"
};

struct NetPktWelcome {
    NetPktHdr h;
    char name[NET_NAME_LEN];
    unsigned char duel; // 1 = the host can run the sword duel (as above)
    unsigned char characterId; // the host's chosen character model (0 = default)
    unsigned char difficulty; // the host's g_difficulty (0..4); the guest applies it after its save load, so the
                              // session runs at the host's difficulty (world + battles)
    unsigned char slot; // the slot the host assigned the joiner (1..3), the mesh's identity (Phase 4's scaling).
                        // The joiner's own identity is what it brought: the save-rooted session's every joiner
                        // brings their own career save, and the host assigns no character (the roster's join-time
                        // assignment is scrapped with version 7 -- the assigned* fields went with it)
    // The membership snapshot the joiner starts with: every other joiner in the session. Embedded so the joiner's
    // table is complete the moment it is connected, whatever order the UDP takes; the host's PKT_PEERS snapshots
    // on later changes are the same shape, the host's entry aside.
    int count; // the entries that follow, at most NET_PLAYERS_MAX - 1
    NetPktPeerInfo p[NET_PLAYERS_MAX - 1];
};

// The host's membership snapshot on a change (a join, a leave, a timeout): the same shape the WELCOME embeds,
// sent to every connected player three times -- the UDP loss insurance the LEAVE had. The receiver's table is the
// snapshot: the joiners listed in, the joiners not listed free again; its own slot and the host's entry (the
// WELCOME's) are left alone.
struct NetPktPeers {
    NetPktHdr h;
    int count; // the entries that follow, at most NET_PLAYERS_MAX - 1
    NetPktPeerInfo p[NET_PLAYERS_MAX - 1];
};

struct NetPktReject {
    NetPktHdr h;
    int reason; // eNetReject
};

struct NetPktStatus {
    NetPktHdr h;
    char name[NET_NAME_LEN];
    unsigned char where;    // eNetWhere
    unsigned char inBattle; // 1 while the game is in a ship battle
    unsigned char isHost;
    unsigned char flag; // the sender's nationality, 0..4 (the mod called this field pad)
    unsigned char slot;       // the sender's slot (0 the host, 1..3 a joiner) -- the mesh's identity (Phase 4's
                              // scaling); the receiver matches the sender's address against its table's slot
    unsigned char characterId; // the sender's chosen character model (0 = default): STATUS carries it, so every
                               // machine knows every peer's model (JOIN carries it too, for the host's first copy)
    unsigned char duel;       // 1 = the sender can run the sword duel (as JOIN's)
    unsigned int battleMatch; // the match id of the battle in progress, 0 = none
    unsigned int echoMs;      // the sender_ms of the last STATUS from the other side, 0 = none yet
    unsigned int echoHold;    // how long ago that STATUS was received, ms
    NetMatchInfo armed;       // this side's armed match (id 0 = none); either side can arm -- the side that arms
                              // runs it at once, and the peer's poll acts on a new id
    int mirror;               // the sender's mirror setting; the guest adopts the host's, so a match either side
                              // arms carries the host's mirror
    unsigned int boardMatch;  // a boarding happened in this match, 0 = no (the boarding chunk)
    int boardHostWins;        // ... and the melee's verdict, host side (the boarding chunk)
    // Overworld presence (Phase 3): the sender's flagship, so the peer's map can draw it sailing. Meaningful while
    // where == NET_WHERE_OVERWORLD (drawn sailing) or NET_WHERE_ASHORE (drawn moored outside the port, at the last
    // fed position); otherwise the receiver ignores it. The position and heading are the Ship's own fields (hi-res
    // x/y, binary angle); the type is its ship type.
    int xPosHi, yPosHi;   // the flagship's position (hi-res, the Ship's xPosHi/yPosHi)
    int shipType;         // the flagship's ship type (the Ship's type, an index into g_shipTypes)
    unsigned int heading; // the flagship's heading (binary angle, the Ship's heading)
    // The flagship's ship state (version 11): its upgrades, handling and guns, so a peer that captures it takes a
    // ship carrying what it had (game/GameState.cpp's CapturePvpShip). The Ship's own fields; meaningless outside
    // the presence above, as the rest of it is.
    unsigned char shipUpgrades;        // the flagship's eShipUpgrades bits (SU_*)
    unsigned char shipManeuverability; // the flagship's handling (the Ship's maneuverability, 0-4)
    unsigned char shipCannons;         // the flagship's gun count (the Ship's cannon)
    // The PvP session rules (version 9): the host governs the session, so its three values ride STATUS host-only
    // (as the mirror flag does) and the guest adopts them. pvpEnabled: 1 the overworld attack's peer candidacy is
    // open (the switch turns PvP off). pvpShipLoss: 1 a lost PvP battle takes the loser's ship -- the winner
    // captures it, and the loser with no other ship is marooned or imprisoned. pvpVictorGold: the victor's fixed
    // gold award (0..PVP_VICTOR_GOLD_MAX), paid on a win whether or not the ship-loss rule is on.
    unsigned char pvpEnabled;
    unsigned char pvpShipLoss;
    unsigned short pvpVictorGold;
    // The sender's plunder (version 13): g_topPirates[0].goldPlundered on their machine, so the peers can join the
    // top pirates' list (scene/PirateCaptainEncounter.cpp's display-only merge -- they are not world pirates, and
    // their rows fill the gold column alone). It rides with the presence; the receiver ranks and shows it, and
    // nothing else reads it.
    unsigned int plunder;
    // The flagship's velocity (version 13): measured sender-side from its own per-frame motion (hi-res units per
    // second), so the peer's view glides the flagship between the 250 ms updates instead of snapping a quarter-
    // second of sailing at each one -- the position is truth, the next STATUS snaps it back. Sender-side, so turns,
    // storms, sail damage, zoom and world-rate changes are all in it; the receiver adopts it, sanity-capped.
    int velXHi, velYHi;
    // The sender's chosen flag and sail-emblem file names (version 13), bare names as the sails-and-flags page
    // picks them (custom\flag_*.dds, ship_sail_emblem_lrg*.dds; empty = the player's default). The names ride the
    // wire, the textures stay on each install -- a name this machine has no file for draws the peer's hull as the
    // pirate default (net/NetSession.cpp's Net_SetSkin carries them, sailing/FleetAndLandmarks.cpp's
    // DrawPeerFlagship wears them).
    char flagName[NET_SKIN_NAME_LEN];
    char sailName[NET_SKIN_NAME_LEN];
};

struct NetPktBoard {
    NetPktHdr h;
    unsigned int match;
    int hostWins;
};

struct NetPktState {
    NetPktHdr h;
    unsigned int match;
    NetShipState s;
    int wind_speed;
    unsigned int wind_a, wind_b; // the two wind directions the battle reads
};

struct NetPktFire {
    NetPktHdr h;
    unsigned int match;
    unsigned int fire_seq;
    NetShipState s; // the firing ship's state at the shot
};

// The sword duel at boarding (the duel chunk), host-authoritative (decided 2026-12-26, docs/features/multiplayer.md
// Phase 2b): the host runs the game's duel for both fighters at its fixed 32 Hz tick and streams their state; the
// guest sends only its inputs and renders what the host sends. Seen from the host: host = fighter 0 (left), guest =
// fighter 1. No cross-machine determinism is required, so there is no divergence hash and no restart-on-desync.

// The combat slice: what the duel reads from g_player beyond the appearance/name/nation the handshake carries (the
// data-dependency scoping, Phase 2b task 1). Option A -- the guest sends its live slice at the duel request, the
// host reads its own; persisting it with the character is the per-player g_player refactor's, not this chunk's.
struct NetDuelSlice {
    unsigned char pistols;      // specialItems[IT_Pistols]: the intro, the boarding reach, the speed
    unsigned char armour;       // specialItems[IT_Armor]
    unsigned char fencingShirt; // specialItems[IT_FencingShirt]
    unsigned char swords;       // specialItems[IT_Swords]
    unsigned char fencingSkill; // the fencing skill (PS_Fencing), 0/1
    unsigned char rank;         // promotions[nation], the tavern stage's level bump
    unsigned char level;        // the duel level
    unsigned char appearance;   // ePlayerAppearance, the character model (the handshake carries it too)
};

struct NetDuelArgs {
    unsigned int seed;
    int stage;             // eDuelStage; a boarding duel is a ship deck
    int hostCrew, hostLvl, guestCrew, guestLvl;
    int hostNat, guestNat; // the two nations; the host sets both (each side's own also rides the handshake)
    NetDuelSlice host;     // the host's combat slice, read from its own g_player
    NetDuelSlice guest;    // the guest's combat slice, which its PKT_DUELREQ carried
};

struct NetPktDuelReq {
    NetPktHdr h;
    unsigned int match;
    NetDuelSlice slice; // the guest's combat slice, so the host can run the duel with it (Option A: live at the duel)
};

struct NetPktDuelStart {
    NetPktHdr h;
    unsigned int match;
    NetDuelArgs a;
};

struct NetPktDuelWpn {
    NetPktHdr h;
    unsigned int match;
    int weapon;
};

// One fighter's state for one tick -- enough for the guest to draw it without simulating (the duel chunk).
struct NetDuelFighterState {
    short move;         // eDuelingSkill / DUEL_MOVE_*, -1 for none
    short anim;         // eDuelAnim
    int animTime;
    int deckPos;
    int x, y;           // world position, for the render
    unsigned int flags; // eDuelFighterFlags
    short crew;
};

// The guest's input for one tick (guest -> host). The duel is host-authoritative: the guest sends only what its own
// fighter did; the host applies it to the simulation it runs.
struct NetPktDuelIn {
    NetPktHdr h;
    unsigned int match;
    int tick;
    short move;
    short queuedMove; // the move asked for while another runs, -1 for none
};

// The host's per-tick state of both fighters (host -> guest); the guest renders these and runs no simulation.
struct NetPktDuelState {
    NetPktHdr h;
    unsigned int match;
    int tick;
    NetDuelFighterState f[2]; // fighter 0 the host, fighter 1 the guest
};

// The duel's outcome (host -> guest), sent when the host's duel decides. The host-authoritative duel has one
// result, not the mod's three rounds: wonLost is eDuelOutcome from the host's fighter 0 view (DO_Won = the host
// won), and the two crews are what each side has left, so the guest maps the fight onto its battle the same way
// its own duel would (flipping the view: the guest's fighter is the host's fighter 1).
struct NetPktDuelEnd {
    NetPktHdr h;
    unsigned int match;
    int wonLost;    // eDuelOutcome, the host's fighter 0 view (DO_Won = the host won)
    int playerCrew; // fighter 0 (the host)'s crew left
    int enemyCrew;  // fighter 1 (the guest)'s crew left
    int frames;     // the duel's tick count, for the log
};

struct NetPktAbort {
    NetPktHdr h;
    unsigned int match;
};

struct NetPktDiscover {
    NetPktHdr h;
};

struct NetPktAnnounce {
    NetPktHdr h;
    char name[NET_NAME_LEN];
    int players; // 1..NET_PLAYERS_MAX, the session's size (Phase 4's scaling)
    int port;    // the port to join
};

#pragma pack(pop)

#endif