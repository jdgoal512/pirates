# Multiplayer: From Battle-Only to 4-Player Overworld

## Current State (PvP branch)

The `pvp` branch is no longer a dormant foundation: **Phase 1 (battle PvP) and Phase 2's character-creation chunks are
implemented and verified on the test machine.** It is ported from DENYHAX's Pirates! PvP mod (MIT license) and
extended:

- **NetProto.h (wire version 3)**: the JOIN/WELCOME/REJECT handshake (carrying the character's appearance, nation,
  device token and duel capability), STATUS with the ping echo, LEAVE, LAN discovery, the battle's armed-match +
  STATE/FIRE/ABORT packets, and the roster's ROSTER/CHOOSE pair. The boarding (BOARD) and sword-duel
  (DUELREQ/START/WPN/FR/END) packets are defined but **not handled** — see below.
- **NetSession.h/.cpp**: session management (host/join, handshake, ping, LAN discovery), the battle chunk's plumbing
  (armed matches, STATE/FIRE/ABORT, owner-authoritative damage), and the roster (device-token lookup, ROSTER/CHOOSE,
  join-time selection).
- **NetSock.h/.cpp**: UDP layer (Winsock on Windows, POSIX elsewhere).
- **PvpMenu.cpp**: the lobby and join/battle menus — host arms and starts, guest joins, creates a character in the
  lobby, and a first-time joiner picks from the host's roster.
- Gated on `PIRATES_PVP` (like Director's Cut gates on `PIRATES_DC`).

**Verified working (two instances on the test machine):** host/join over LAN with characters and nations exchanged; a
seeded ship battle with owner-authoritative damage (20 Hz STATE, the victim resolves FIRE, the shooter's sim is
effects-only); a returning player auto-loaded from the host's roster by device token; a first-time joiner offered the
host's saved characters, taking one over or making a new one.

**Stubbed:** the boarding → sword-duel transition. The wire format is designed as a **lockstep duel** (both machines
run the game's duel with the same arguments, random numbers, fixed time step and per-frame key events; host = fighter
0, guest = fighter 1) and the duel-capability byte rides JOIN/WELCOME, but both sides currently report "cannot duel"
(`s_duelOn = 0`) and the packets fall through unhandled in NetSession. The boarding and duel chunks that implement
them are Phase 4 work.

**Scope**: Two players. The mod's hook machinery (signature resolver, Steam shim, IAT/inline hooks) disappears because
we own every function. Its net_thread plus CRITICAL_SECTION and command queue become one `Net_SessionTick` on the
game thread — the `Net_Cmd*` calls act at once, no locks.

## Requested Expansion

Full 4-player multiplayer where each player:
- Has their own fleet (ships, crew, cargo)
- Shows up in the overworld (only flagship needs to render for other players)
- Makes their own character (appearance, skills, stats)
- Has their name show up in the sea map like the great pirates
- Appears in the top pirates list
- Generates rumors at port about where they've been
- Can engage in sea battles with boarding

## Feasibility Analysis

### Moderate Difficulty (achievable with work)

1. **Show other players' flagships in overworld**
   - Similar to how AI ships render
   - Only flagship needs syncing (good optimization)
   - Requires: player position sync, ship rendering for remote players

2. **Character appearance sync**
   - Character choice is just data (which model/asset to use)
   - Similar to how ship types determine models (`g_shipTypeModels`)
   - Send during JOIN/WELCOME handshake
   - Render remote players' characters using their appearance data

3. **Top pirates list with players**
   - Track player stats (plunder, reputation)
   - Include in rankings
   - Affects game balance (rivals are now players)

4. **Rumors at port about player movements**
   - Track player location history
   - Generate rumors based on where players have been
   - Requires: player movement tracking, rumor generation changes

### High Difficulty (major refactoring)

5. **Per-player character creation**
   - Player data is currently global (`g_player`)
   - Needs to be per-player: appearance, skills, stats, inventory
   - Affects: save/load, UI, all player-dependent code

6. **Per-player fleet management**
   - Each player has independent fleet (ships, crew, cargo)
   - Fleet movement decisions made independently
   - Requires: fleet state sync, authority model (who owns what?)

### Very High Difficulty (months of work)

7. **Full 4-player state synchronization**
   - Game was never designed for multiplayer
   - Every state change needs syncing: player positions, fleets, battles, towns, missions
   - Authority model: who controls world state (cities, AI, events)?
   - 4 players = 4x complexity

8. **Boarding and duels networking**
   - Current PvP is battle-only (no boarding)
   - Boarding is complex: landing parties, combat, duels
   - Duels would need to be networked too
   - This is a separate massive undertaking

## Phased Approach

### Phase 1: Battle PvP + Character Sync (current focus)

**Goal**: Expand battle-only PvP to include character appearance sync and overworld flagship presence.

**Tasks**:
1. **Character appearance in wire format**
   - Add character ID/appearance flags to JOIN/WELCOME packets
   - Probably a small struct: character ID, appearance flags, nation
   - Send during handshake

2. **Render remote players' characters**
   - When you see another player's flagship, use their character model
   - Similar to how ship types determine models
   - Integrate with the character-model system from the signup sheet

3. **Show other players' flagships in overworld**
   - Player position sync (not in STATUS yet — it has to be added; an earlier revision of this list said it was)
   - Ship rendering for remote players
   - Only flagship (not entire fleet)

4. **Top pirates list integration**
   - Track player stats
   - Include players in rankings
   - Adjust game balance for player rivals

5. **Rumors about player movements**
   - Track player location history
   - Generate rumors at port
   - Requires rumor generation changes

**Deliverable**: Two players can battle, see each other's flagships with correct character models, appear in top pirates list, and generate rumors.

### Phase 2: Character Creation in Multiplayer

**Goal**: Per-player character data and signup sheet integration.

**Tasks**:
1. **Per-player character data**
   - Refactor `g_player` to be per-player
   - Character appearance, skills, stats, inventory
   - Save/load changes

2. **Signup sheet in multiplayer context**
   - Character creation works for each player
   - Character choices sync to other players

3. **Integration with Phase 1**
   - Character appearance from signup sheet renders for remote players

**Deliverable**: Players can create their own characters in multiplayer, and those characters are visible to other players.

### Phase 3: Light Overworld Presence

**Goal**: Players visible in overworld with flagships, shared world state.

**Tasks**:
1. **Player visibility in overworld**
   - Players see each other's flagships
   - No independent fleet control yet

2. **Shared world state**
   - Cities, AI ships, events are shared
   - Players just see each other, don't control the world independently

3. **Rumors about player movements**
   - More detailed tracking
   - Rumors reflect actual player positions

**Deliverable**: Players are visible to each other in the overworld, but don't control fleets independently.

### Phase 4: Full Multiplayer (if Phases 1-3 work)

**Goal**: Independent fleets, full state synchronization, boarding and duels.

**Tasks**:
1. **Independent fleets**
   - Each player controls their own fleet
   - Fleet movement decisions made independently

2. **Full state synchronization**
   - Every state change syncs: player positions, fleets, battles, towns, missions
   - Authority model: who controls world state?

3. **Boarding and duels networking**
   - Boarding: landing parties, combat
   - Duels: networked sword fights
   - This is a massive undertaking

4. **4-player support**
   - Scale from 2 to 4 players
   - Test with multiple players

**Deliverable**: Full 4-player multiplayer with independent fleets, boarding, and duels.

## Technical Notes

### Wire Format Extensions

The current wire format (NetProto.h, version 3) has packets for battle (STATE, FIRE), boarding (BOARD), duels
(DUEL*), and the character roster (ROSTER, CHOOSE). Character appearance rides JOIN/WELCOME (`characterId`, Phase
1's chunk); the roster's join-time selection rides JOIN's device token and the ROSTER/CHOOSE pair (Phase 2's list
chunk): the host offers its saved characters, and a first-time joiner - one whose token matched no slot and that
made no character - takes one over or makes a new one. Still to add, when its phase needs it:

- **Player position in overworld**: *not* in STATUS yet (an earlier revision of this doc claimed it was; it is
  not) — Phase 3's flagship presence needs it
- **Player stats**: May need new packets or extend STATUS

### Authority Model

The split that matters is **world state vs player state**:

- **World state — shared, one truth**: city ownership and capture status, landmark *existence* (the wreck, the lost
  city), AI ships and activity, era/year, world events. There is one of each, not one per player.
- **Player state — individual, owner-authoritative**: character (name, appearance, nation, skills, stats,
  inventory), flagship and fleet, position, gold, rank, reputation with each civ, quest progress, and *knowledge* —
  which landmarks you've discovered, which rumors you've heard.

For Phases 1-3, the authority model is simple:
- **Host owns the world state** (cities, AI, events)
- **Each player owns their own fleet** (but doesn't control it independently yet)
- **Battle authority**: each side owns its own flagship and simulates its own battle (owner-authoritative, as
  Phase 1's STATE sync does it); the host does not run the battle.

Decisions (2026-12-26, user discussion), so Phase 4 doesn't rediscover them:
- **Quests are individual** player state. Quest-specific things (the governor who gives it, the quest item, the
  target) show only to that character, per viewer — which is how single-player already renders. Shared quest status
  would have to reconcile against the host's save on every join ("all quest status pulled back to whoever started
  hosting"); individual status avoids that entirely: joining loads your character with your quests, and the host's
  world doesn't care.
- **Landmarks split the same way**: existence is world state (shared), discovery is per-player knowledge (your map
  shows what you found). Whether digging a treasure map is one-time-global or per-player is open; start
  per-player (it is inventory-adjacent) and globalize only if double-digging ever matters.
- **Reputation with civs is individual** player state: two players on one host can stand opposite with the same
  governor. Rumors are per-player *knowledge* generated from what you observed — no sync problem.
- **City capture is a world event** ("Jamaica: Spanish → Pirate, taken by player X"), and it cannot happen at all
  in Phase 3 (no fleet control). It is Phase 4's.
- **Who resolves a world-affecting action** (capture, quest turn-in, reputation change): the host. The actor sends
  intent; the host's simulation runs it; the result broadcasts to all copies. Purely personal state — your ship's
  movement, your battle damage — stays owner-authoritative. The alternative (actor resolves and broadcasts, every
  copy trusts) lets a client claim "I captured it" and have it obey; that is fine for friends and broken the moment
  anyone is malicious. The host can already cheat by omniscience — inherent to listen-server P2P, accepted — but
  host-resolution at least keeps the world consistent.
- **Divergence**: with world events broadcast by one source (the host) and applied to every copy, the copies do not
  simulate world events independently, so event ordering and RNG cannot drift. What each client simulates locally is
  only its own ship and its own viewer state.

For Phase 4, the authority model becomes complex:
- Who owns the world state? — the host, per above; open: what happens when the host leaves mid-session.
- Who resolves conflicts (two players in the same town)? — the host, per above.
- How is desync handled? — events from one source should not desync; open: a client that joins mid-session and its
  catch-up.

Phase 3 sidesteps all of the above deliberately: light overworld presence is each player seeing the peer's flagship
on *their own* map — the worlds do not have to converge. No capture, no quests, no port interactions, no reputation;
players sail and see each other, and city differences between copies are invisible because nobody acts on the world
yet. All of it becomes live exactly when Phase 4 gives players fleet control and port interactions.

### Performance Considerations

- **Only flagship renders**: Good optimization, reduces bandwidth
- **STATUS every 250 ms**: Already in the foundation, sufficient for overworld presence
- **Battle STATE 20 Hz**: Already defined, sufficient for battle sync
- **4 players = 4x bandwidth**: May need optimization (delta compression, interest management)

### Testing Strategy

- **Phase 1**: Test with 2 players, verify character sync and flagship rendering
- **Phase 2**: Test character creation, verify per-player data
- **Phase 3**: Test overworld presence, verify shared world state
- **Phase 4**: Test with 4 players, verify full synchronization

## Next Steps

The phased plan above is the original (pre-implementation) outline; the work was reorganized into battle PvP first,
then character creation. What is actually left, in order:

**Phase 2 tail (near term):**

1. Exercise the two untested roster pick paths — **New Character** (roster-ini write + rejoin hitting the token) and
   **Back/Cancel** (host returns to HOSTING promptly via LEAVE). The take-over path is verified.
2. The **host's own created identity persisting** — today it is process-scoped (the host never sends a JOIN, so it
   never makes a PvpDevice.ini).
3. The **ship-type / nation pre-battle handshake** — the peer's real ship type and nation; today the enemy mirrors a
   sloop under the peer's flag.

**The larger items (later phases):**

4. The **per-player `g_player` refactor** — true per-player character data (appearance, skills, stats, inventory) and
   save/load. This was the original Phase 2's first task; deferred as "the big one."
5. **Peer character rendering** — draw the remote player's actual model (the duel opponent and the overworld flagship
   rider).
6. **Phase 3 — light overworld presence**: player-position sync (not in STATUS yet), render the peer's flagship on
   your own map, lightly shared world state. The lobby stands in for the overworld until then.
7. **Top-pirates-list** integration and **rumors** about player movements.
8. **Phase 4 — full 4-player**: independent fleets, full state sync + world-event authority model, **boarding and
   duels networking** (the stubbed BOARD/DUEL packets above), scaling 2→4.

## References

- **DENYHAX's Pirates! PvP mod**: github.com/DENYHAX/sidmeierspirates-pvp (MIT)
- **Current PvP branch**: `pvp` branch, commits `106b73af` and `a45b000c`
- **Character model work**: `character-model` branch (signup sheet preview, picker)
- **Net foundation**: `src/net/` (NetProto.h, NetSession.h/.cpp, NetSock.h/.cpp)