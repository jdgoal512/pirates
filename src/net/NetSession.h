#ifndef NET_NETSESSION_H
#define NET_NETSESSION_H

// The PvP session: one game, up to NET_PLAYERS_MAX players, on the game thread. Ported from DENYHAX's Pirates! PvP
// mod (github.com/DENYHAX/sidmeierspirates-pvp, MIT) -- the state machine, the handshake, the ping echo and the LAN
// discovery are its design (src/pvp.c's Session and net_thread). The mod ran all of it on its own thread behind a
// CRITICAL_SECTION, with the menu's commands queued between the threads; we own the game loop, so there is one
// thread, no lock, and the Net_Cmd* calls act at once.
//
// The mod was 1:1; Phase 4's scaling (2026-12-28, wire version 7) makes the session N-player: the host is slot 0
// and assigns joiners slots 1..3, the host is the hub of membership (it sends the PKT_PEERS snapshots on every
// change) but the data path is a mesh -- every machine talks to every other player directly, STATUS and battles
// included. The host's roster's join-time identity assignment is scrapped with it: every joiner brings their own
// career save's identity, and the host assigns no character.
//
// Not ported: the STUN public-IP probe (LAN-first), pvp.ini persistence, the window-title updates, and the
// boarding packets' handling -- the wire format for those is in NetProto.h, and the chunks that use them come
// later. What this does: hosting, joining, the JOIN/WELCOME/REJECT handshake, STATUS with the ping echo, the
// membership snapshots, LEAVE, LAN discovery, and the battle chunk's plumbing below -- the armed match and the
// STATE/FIRE/ABORT packets.

#include "net/NetProto.h"

#define NET_MAX_FOUND 8  // how many games the discovery list holds
#define NET_FIRE_RX 16   // how many of the peer's FIRE packets the session holds unread

// One of the peer's FIRE packets, as Net_ReadPeerFires copies it out: a broadside was started, from this ship in
// this state. The battle spawns the incoming fire from it and resolves the hits against its own ship -- damage is
// owner-authoritative: each ship's hull and crew are decided on the PC that owns it, and the peer's STATE carries
// the result back. The shooter's own cannonball simulation is effects only; it never writes the puppet's damage.
struct NetFireRx {
    unsigned int match;
    unsigned int fireSeq;
    NetShipState ship; // the firing ship's state at the shot
};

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

// One other player in the session (Phase 4's scaling): what this side knows of them, from their STATUS (their
// slot, name, model, nation, duel capability and overworld presence) and the membership snapshot (their address).
// The view's peers[] carries one of these per connected player besides this side, and the N-player game layer reads
// it: the overworld's flagship draw and name labels, the attack prompt and the battle's identity read peers[] (and
// the battle's counterpart slot). The flat peer* fields below are the first of them -- the two-player reading the
// lobby keeps.
struct NetPeerView {
    int slot; // 0 the host, 1..3 a joiner -- the mesh's identity, and the top bits of the slot's match ids
    char name[NET_NAME_LEN];
    unsigned char characterId; // their chosen character model (0 = default)
    int flag;                  // nationality, the wire's 0..4
    int duelOn;                // 1 = they can run the sword duel
    char addr[48];             // ip:port
    int where;                 // eNetWhere
    int inBattle;
    unsigned int battleMatch; // the match they are in, 0 = none
    // Their overworld presence, valid while where == NET_WHERE_OVERWORLD (sailing), NET_WHERE_ASHORE (moored
    // outside the port, at the last fed position) or NET_WHERE_BATTLE (in a battle, drawn frozen at the last fed
    // position) -- the same fields the flat peer* presence carries for one peer.
    int xPosHi, yPosHi;
    int shipType;
    int shipUpgrades;        // their flagship's eShipUpgrades bits (SU_*), for a capture to carry (version 11)
    int shipManeuverability; // their flagship's handling (0-4)
    int shipCannons;         // their flagship's gun count
    int plunder;             // their plunder stat (version 13), for their row on the top pirates' list
    // Their chosen flag and sail emblem (version 13): bare file names as their sails-and-flags page picks them
    // (custom\flag_*.dds, ship_sail_emblem_lrg*.dds), empty when they wear the default. The name rides the wire,
    // the texture stays on this install -- the flagship's draw resolves it (sailing/FleetAndLandmarks.cpp), and a
    // name this machine has no file for draws their hull as the pirate default.
    char flagName[NET_SKIN_NAME_LEN];
    char sailName[NET_SKIN_NAME_LEN];
    int heading;            // binary angle
    int pingMs;             // the round trip to them, smoothed; -1 until measured
    NetMatchInfo armed;     // their armed match (id 0 = none); the defending side's poll acts on a new id
};

struct NetView {
    int mode; // eNetMode
    int isHost;
    int mySlot; // this side's slot (0 the host's, 1..3 a joiner's, from the WELCOME) -- the battle's placement and
                // the mesh's identity read it (Phase 4's game layer)
    int port;
    char status[200]; // the last notable event, plain ASCII ("You are hosting on UDP port 27960.")
    char myName[NET_NAME_LEN];
    unsigned char myCharacterId; // this player's chosen character model (0 = default)
    // The flat peer* fields are the first connected peer (the lowest slot besides this side's) -- the two-player
    // reading of the session, which the lobby keeps. The N-player reading (the overworld, the attack prompt and the
    // battle) is peers[] below.
    int peerPresent;
    char peerName[NET_NAME_LEN];
    unsigned char peerCharacterId; // the peer's chosen character model (0 = default)
    char peerAddr[64]; // ip:port
    int peerWhere;      // eNetWhere
    int peerInBattle;
    unsigned int peerBattleMatch; // the match the peer is in, 0 = none
    // Overworld presence (Phase 3): the peer's flagship, valid while peerWhere == NET_WHERE_OVERWORLD (drawn
    // sailing), NET_WHERE_ASHORE (drawn moored outside the port, at the last fed position) or NET_WHERE_BATTLE
    // (drawn frozen in a battle, at the last fed position). The peer's sailing code sets it (Net_SetPresence) and
    // STATUS carries it; the overworld draws the peer's flagship on it.
    int peerXPosHi, peerYPosHi; // the peer's flagship position (hi-res)
    int peerShipType;           // the peer's flagship ship type
    int peerShipUpgrades;       // the peer's flagship's eShipUpgrades bits (SU_*), for a capture to carry
    int peerShipManeuverability; // the peer's flagship's handling (0-4)
    int peerShipCannons;        // the peer's flagship's gun count
    int peerHeading;            // the peer's flagship heading (binary angle)
    int pingMs;               // the round trip to the peer, smoothed; -1 until measured
    // The N-player reading (Phase 4's scaling): every connected player besides this side, lowest slot first,
    // nPeers of them. The overworld's N-flagship draw, the attack targeting and the per-peer hints read these.
    int nPeers;
    NetPeerView peers[NET_PLAYERS_MAX - 1];
    int mirror;               // the host's mirror setting, echoed in STATUS
    // The host's PvP session rules, echoed in STATUS host-only (version 9); the guest reads them here (its own
    // Config.ini defaults stand -- it never adopts into its globals). pvpEnabled gates the overworld attack's peer
    // candidacy; pvpShipLoss whether a lost PvP battle takes the loser's ship; pvpVictorGold the victor's fixed
    // gold award (0..PVP_VICTOR_GOLD_MAX), paid on a win whether or not the ship-loss rule is on.
    int pvpEnabled;
    int pvpShipLoss;
    int pvpVictorGold;
    int hostDifficulty;       // the host's g_difficulty (0..4), from WELCOME; the guest applies it after its save
                              // load so the session runs at the host's difficulty (world + battles). 0 = not yet known
    NetMatchInfo armed;       // this side's armed match -- the side that armed runs it at once (id 0 = none)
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
// Sets the host's difficulty (0..4) for WELCOME. The host calls this after its save load; the guest reads it from
// the view and applies it to its own g_difficulty, so the session runs at the host's difficulty.
void Net_CmdSetDifficulty(int difficulty);
// Sets this side's PvP session rules (the options page's Multiplayer rows): the host's values ride STATUS to the
// guest, which reads them from the view. enabled and shipLoss are 0 or 1; goldAmount is 0..PVP_VICTOR_GOLD_MAX.
// The host calls this when it starts hosting and on every change; a guest's call is overwritten by the host's next
// STATUS.
void Net_CmdSetPvpRules(int enabled, int shipLoss, int goldAmount);
// Turns LAN discovery on or off (the guest side's list of games to join).
void Net_CmdSetDiscovery(bool on);
// Sets this player's chosen character model (0 = default, from the signup sheet).
void Net_CmdSetCharacterId(unsigned char characterId);
// Where in the game this side is; carried by STATUS so the peer's screen can show it.
void Net_SetWhere(int where); // eNetWhere
// The current Net_SetWhere value. The battle chunk (battle/ShipBattleCore.cpp's DoShipBattleCore) saves it on the
// way in and restores it on the way out, so a ship battle -- AI or PvP -- does not leave this side marked as
// somewhere it is no longer once it ends.
int Net_GetWhere();
// This side's overworld presence (Phase 3): the sailing code feeds the flagship's position, ship type and heading
// (the Ship's own fields) as it sails; STATUS carries them, and the peer's overworld draws the flagship on them
// while Net_SetWhere says NET_WHERE_OVERWORLD (sailing), NET_WHERE_ASHORE (moored outside the port, at the last
// fed position -- EnterPort sets it) or NET_WHERE_BATTLE (frozen in a battle, at the last fed position). Version 11
// grew the flagship's ship state -- its upgrades, handling and guns
// -- so a peer that captures it takes a ship carrying what it had. The session never reads g_ships itself, as it
// never reads g_player (Net_SendState takes the battle's ship state the same way); the caller passes it. Cheap --
// a store; the send is the 250 ms STATUS, so calling it every frame keeps the value fresh without extra traffic.
void Net_SetPresence(int xPosHi, int yPosHi, int shipType, int heading, int shipUpgrades, int shipManeuverability,
                     int shipCannons);
// This side's plunder stat (version 13): the sailing loop feeds g_topPirates[0].goldPlundered -- the number the top
// pirates' list shows for this side -- and STATUS carries it, so the peer's list can rank them among the great
// pirates (scene/PirateCaptainEncounter.cpp's display-only merge). As with the presence: a plain store, fed every
// frame, sent by the 250 ms STATUS.
void Net_SetPlunder(int goldPlundered);
// The player's chosen flag and sail emblem (version 13): bare file names as the sails-and-flags page picked them
// (game/GameGlobals.cpp's g_customFlagName/g_customSailName, from Config.ini), fed by the sailing loop beside the
// presence and carried by STATUS, so the peers' flagships can wear them. The names ride the wire, the textures
// stay on each install -- a peer whose file this machine lacks draws the pirate default.
void Net_SetSkin(const char* flagName, const char* sailName);
// The town hints (docs/features/multiplayer.md Phase 4 task 4's decided shape): what this side has seen of the
// peers' flagships on its own overworld. Net_NoteSighting records one where the peer's flagship draws (sailing/
// FleetAndLandmarks.cpp), with the town nearest the spot and the game's tick -- locally, no wire (you only know
// what you saw); the most recent per peer keeps until a new one, and the records go with the session. The barmaid's
// rumor line reads the latest (Net_GetLatestSighting, town/Tavern.cpp).
void Net_NoteSighting(int slot, const char* name, int city, unsigned int ticks);
// The most recent sighting across the peers: 1 with the record copied out (name NUL-terminated, *city and *ticks
// filled), 0 when this side has seen no peer's flagship yet.
int Net_GetLatestSighting(char* name, int nameLen, int* city, unsigned int* ticks);

// --- The battle chunk's plumbing (Phase 1: battle PvP; the overworld attack, Phase 4's first step). Two battles, one
// match: one side arms a match with a seed and a difficulty, and both sides run the identical battle setup from it
// (the mod verified the same srand(seed) and difficulty give the same setup on two PCs). The armed match rides in
// STATUS. Either side may arm -- the lobby's Start Battle (the host) and the overworld attack (whichever player picks
// the peer's flagship) -- so the side that arms runs the match at once under the id it gets back, and the peer's loop
// (the lobby's spin, or the sailing loop's poll) picks the same id up from STATUS and runs it too. ---

// Arms a match (either side, peer connected): the id comes from this side's counter with this side's slot in the
// top two bits (Phase 4's scaling), so no two machines' ids collide and the id says who armed. A both-attack-at-
// once pair runs two matches the battle's match-id gate keeps apart -- each side drops the other's packets, so
// nothing desyncs on mismatched seeds -- and each ends by the players' own hand; the poll then converges the pair
// onto the peer's armed match. The seed and difficulty go as given (the difficulty on the game's eDifficulty scale,
// 0..4), and the mirror flag is this side's current setting. targetSlot is the peer this side picked to fight (the
// overworld attack's chosen flagship; -1 for none, the lobby's case) -- it stays local, never on the wire: the
// session records it, and Net_CmdSetInBattle runs the battle's packets to it when this side armed the match (the
// target's own STATUS corrects the answer as it arrives, as it does for every derived counterpart). STATUS goes out
// at once, not on the 250 ms tick -- the peer is waiting to start. Returns the armed match's id, or 0 when it could
// not (no peer): the battle chunk runs the match under the id it gets back.
unsigned int Net_CmdArmMatch(int seed, int difficulty, int targetSlot);
// Clears this side's armed match (the side that armed; a no-op when it armed nothing). The peer's copy clears itself
// when the peer goes.
void Net_CmdDisarmMatch();
// The peer's armed match's id, 0 for none (also 0 when not connected, or when it is the match this side just fought
// -- the re-entry guard). The defending side's loop polls this and acts on a new id. With the mesh (Phase 4's
// scaling) it is the lowest-slot peer that armed one; Net_GetArmedPeerSlot says which.
unsigned int Net_GetArmedId();
// The slot of the peer whose armed match Net_GetArmedId returns, -1 for none (the same re-entry guard). The
// N-player game layer reads this to know who armed -- and whom a battle's counterpart is.
int Net_GetArmedPeerSlot();
// The armed match's fields, as the defending side's battle setup reads them (call after a new Net_GetArmedId).
void Net_GetArmedMatch(int* seed, int* difficulty, int* mirror);
// Notes the match this side has fought (the battle chunk calls it on the way in): Net_GetArmedId then filters it out
// of the peer's armed id, so a poll after the battle does not re-enter the spent match while the peer's disarm is
// still in flight. The filter clears with the peer (a new peer's ids start over).
void Net_NoteFoughtMatch(unsigned int matchId);

// This side is in a battle with the given match id; 0 for none. STATUS carries it (the inBattle flag and the
// battleMatch id), and it gates the STATE/FIRE/ABORT packets both ways: packets for another match are dropped.
// A non-zero id starts the match from a clean receive side (the last match's state, unread fires and call-off
// cleared). The battle chunk calls Net_SetWhere(NET_WHERE_BATTLE) alongside, and back to where it was at the end.
//
// With the mesh the session also works out whom the battle is against -- the peer the STATE/FIRE/ABORT and the
// duel packets go to: the peer whose armed or battle match id is this one, else the armer's recorded target (the
// overworld attack's picked flagship, when this side armed the match), else the id's own minter (the top two bits
// are the minter's slot), else the first peer -- and a peer's STATUS saying it is in this match corrects the answer
// as it arrives. Net_GetBattlePeerSlot reads the result: the battle's identity (the enemy's nation and name) and
// its gone-away check ask whom this battle is against.
void Net_CmdSetInBattle(unsigned int matchId);
// The slot the current battle's packets go to (the counterpart), -1 for none -- what Net_CmdSetInBattle worked out.
// The battle reads it to find the counterpart in the view's peers[] (its nation, its name, its presence).
int Net_GetBattlePeerSlot();

// Sends this ship's state for the peer's puppet, throttled to 20 Hz inside the session (the battle loop may call
// it every frame). Connected and in a battle only; the wind goes with it -- the two battles' wind random walks
// diverge, and the puppet's drift is read against the sender's wind.
void Net_SendState(const NetShipState* s, int windSpeed, unsigned int windA, unsigned int windB);
// Sends "a broadside was started": the fire sequence (the sender's own counter, for the receiver to order by) and
// the firing ship's state at the shot. No throttle -- a broadside is one packet.
void Net_SendFire(unsigned int fireSeq, const NetShipState* s);
// Calls the battle off (the ships too far apart, the peer leaving mid-battle). One packet; the receiver ends its
// battle with the same message.
void Net_SendAbort();

// The peer's latest ship state, for the puppet: fills out and returns its age in ms, or -1 if none has arrived.
// A puppet older than a second or two is stale -- the battle calls it off or snaps to the next state.
int Net_GetPeerState(NetShipState* out);
// Copies out the peer's FIRE packets not yet read, oldest first (at most max; the rest wait for the next call),
// and consumes them. Returns how many were copied. The ring holds NET_FIRE_RX; a burst larger than that drops the
// oldest (the battle polls every frame, so this takes a stalled frame, not a lost broadside).
int Net_ReadPeerFires(NetFireRx* out, int max);
// The match id the peer called off, 0 for none. One-shot: reading it clears it, so the battle's poll acts once.
unsigned int Net_GetPeerAbort();

// --- The duel chunk's plumbing (Phase 2b: boarding → sword duel). The duel has one authority (decided
// 2026-12-26, generalised 2026-12-28): the lower-slot duelist of the battle runs both fighters and streams their
// state; the other side sends inputs and renders. In a host-vs-guest battle that is the host (slot 0, always the
// lowest); a guest-against-guest battle hands it to the lower-slot guest -- Net_IsDuelAuthority works it out on
// both sides, no handshake. The rest of this block keeps the host/guest shorthand for authority/non-authority.
// The combat slice is what the duel reads from g_player beyond the handshake's appearance/name/nation
// (docs/features/multiplayer.md Phase 2b task 1); the game code fills it and passes it in -- the session never
// touches g_player, as it never touches the battle's ships either (Net_SendState takes the ship state the battle
// reads). ---

// The duel's authority: the lower-slot duelist of this battle, 0 if there is no battle counterpart yet (the
// predicate reads Net_CmdSetInBattle's battlePeerSlot). Deterministic and symmetric: both sides compute it
// independently and agree, and it is a battle-scoped role -- when the battle ends the authority is just a peer
// again, nothing to revert.
int Net_IsDuelAuthority();
// The non-authority's combat slice, sent as a DUELREQ once it is in the battle, so the authority has it ready when
// the boarding forces the duel. The authority stores it and reads it back with Net_GetPeerDuelSlice.
void Net_SendDuelReq(unsigned int match, const NetDuelSlice* slice);
// The peer's duel slice the host received (host side); fills out and returns 1 if one has arrived, 0 if not.
int Net_GetPeerDuelSlice(NetDuelSlice* out);
// Starts the duel (host only, peer connected): the host's battle code fills args -- both combat slices (its own from
// g_player, the guest's from Net_GetPeerDuelSlice), the seed, the stage, and the crew/level/nation of each -- and
// this sends it as a DUELSTART, out now rather than on the tick. Returns 1 if sent, 0 if it could not.
int Net_CmdStartDuel(const NetDuelArgs* args);
// The duel start the guest received (guest side): fills out and returns its match id, 0 for none. The guest's battle
// acts on a new id (as it does on a new Net_GetArmedId); it remembers the id it last acted on, so this does not
// clear. A new id means "the boarding forced a duel -- leave the battle and join it."
unsigned int Net_GetDuelStart(NetDuelArgs* out);
// The weapon the guest picked before the steel (guest side): sent once the pick is in, so the host runs the duel
// with the weapon the guest actually drew -- DUELWPN rode the wire unused until the duel's pick block sent it. The
// host waits for it before the fight starts (Duel's pick block holds a "waiting" box until it lands or the peer
// goes); it rides the duel's match id, the guest's DUELSTART's, which the host's inBattleMatch is.
void Net_SendDuelWpn(int weapon);
// The weapon the guest picked the host received (host side): fills out and returns 1 once a DUELWPN has arrived,
// 0 until then. Does not consume -- the host reads it once, at the duel's setup.
int Net_GetPeerDuelWpn(int* weapon);

// --- The duel sync (Phase 2b task 3): the host-authoritative duel's runtime channels. The host runs both fighters
// at the duel's 32 Hz and streams their state; the guest sends only its own fighter's resolved move and renders the
// host's state with no simulation of its own. The net layer owns the match id (the guest's from its DUELSTART, the
// host's from its battle), so neither side passes one. ---

// The guest's fighter input for one tick (guest side): the move its fighter asked for and the one it has queued
// (-1 for none), as resolved by the guest's own input. The host polls the latest with Net_GetDuelIn.
void Net_SendDuelIn(int tick, int move, int queuedMove);
// The guest's latest input the host received (host side): fills the out parameters and returns 1 if any has
// arrived, 0 if not. Does not consume -- a poll between two inputs takes the later, a lost packet is carried by
// the next.
int Net_GetDuelIn(int* tick, int* move, int* queuedMove);
// The host's state of both fighters for one tick (host side): f[0] is the host's fighter, f[1] the guest's. The
// guest polls the latest with Net_GetDuelState.
void Net_SendDuelState(int tick, const NetDuelFighterState f[2]);
// The host's latest state the guest received (guest side): fills f (f[0] the host's fighter, f[1] the guest's) and
// returns 1 if any has arrived, 0 if not. Does not consume -- a dropped packet holds the last state one tick
// longer (the guest renders it again) rather than freezing on a gap.
int Net_GetDuelState(NetDuelFighterState f[2], int* tick);
// The duel's outcome (host side), sent once the fight decides: wonLost is eDuelOutcome from the host's fighter 0
// view (DO_Won = the host won), the two crews are what each side has left. The guest polls it with
// Net_GetDuelEnd and flips the view (its fighter is the host's fighter 1).
void Net_SendDuelEnd(int wonLost, int playerCrew, int enemyCrew, int frames);
// The outcome the guest received (guest side): fills the out parameters and returns 1 once a DUELEND has arrived,
// 0 until then. Does not consume.
int Net_GetDuelEnd(int* wonLost, int* playerCrew, int* enemyCrew);

// Copies the session out for the menu.
void Net_GetView(NetView* v);

#endif