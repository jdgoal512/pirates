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

**Stubbed:** the boarding → sword-duel transition. The ship battle actively suppresses boarding in PvP (the
`!g_bPvpBattle` gate in ShipBattleCore: colliding ships part, the melee counter never starts). The duel's wire format
exists (BOARD, DUELREQ/START/WPN/FR/END) but the packets fall through unhandled in NetSession, and both sides report
"cannot duel" (`s_duelOn = 0`). The original design was a **lockstep duel**; on 2026-12-26 that was replaced with a
**host-authoritative duel** (the host runs the simulation for both fighters, clients send inputs and render the host's
state stream — no cross-machine determinism required; see the Authority Model section). The duel-capability byte rides
JOIN/WELCOME. This chunk is now scheduled right after Phase 2, ahead of the overworld, to complete the battle vertical
slice (Phase 2b below).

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

### Phase 2b: Complete the battle slice — boarding → sword duel (moved ahead of the overworld)

**Goal**: A ship battle can end in boarding, and boarding forces a sword duel — the full battle experience — before
anyone opens the overworld. The original plan parked this in Phase 4; it moved ahead (user, 2026-12-26) so the battle
vertical slice is complete and testable while all the battle work is still together.

**Tasks**:
1. **Scope the duel's data dependencies** — done (2026-12-26). The duel reads combat character data the session
   neither syncs nor saves: `g_player.specialItems` (pistols, armour, fencing shirt, swords), the fencing skill
   (`g_playerSkill == PS_Fencing`), rank (`promotions`, tavern stage only) and the duel level — beyond the
   appearance/name/nation that ride JOIN/WELCOME. `NetDuelArgs.player[16]` is an unfilled placeholder from the
   foundation port. Decision: **Option A, a narrow live slice** — the guest sends its live `g_player` combat data
   (~6–8 bytes) at duel time, the host reads its own; crew comes from battle state, nation from the handshake. No
   roster/save changes now; persisting the slice with the character folds into the deferred per-player `g_player`
   refactor. (Option B — persist the slice now — was rejected as out of scope for 2b.)
2. **Re-enable boarding in PvP battles** — remove the `!g_bPvpBattle` suppression in ShipBattleCore.
3. **Boarding forces a duel** — per the locked decision, the melee resolves into a sword duel instead of the automatic
   capture.
4. **Host-authoritative duel sync** (decided 2026-12-26, replacing the lockstep design):
   - The host runs the entire duel — both fighters — at the game's fixed 32 Hz tick, decoupled from render FPS; its
     own fighter from local input, the guest's from received input events. Guests run no simulation: they render the
     host's state (animations played from `animTime`, as the duel's anim system already works).
   - Guest → host: input events (tick + move + queued move, ~10 bytes, a few per second). Host → guest: per-tick
     fighter state (~1.5–3 KB/s; send every 2nd tick redundantly if the 31 ms hiccup of a lost packet matters).
   - No determinism requirement, no divergence hash for correctness, no restart-on-desync. A lost input is simply
     missed; a lost state packet is a brief visual stutter. `DUELREQ`/`DUELSTART`/`DUELWPN`/`DUELEND` survive;
     `NetPktDuelFr`'s lockstep records become the two packets above.
   - Optional polish: the guest plays its own move's animation locally on keypress and lets host state correct
     position/outcome — hides the input hop without any sim prediction.
   - Host runs both fighters, so host stutter stalls the duel — accepted (the host is already the world authority);
     the guest's ~35–65 ms input hop fits inside the duel's ~700 ms answer windows.
5. **Duel result → battle outcome** — capture/sink/flee feed the existing battle-end design (no winner screen; the
   flagship loss resolves normally on the loser's own machine).
6. **Faithful skins** — render both fighters as their chosen characters. Fighter 0 already fights as its character
   when `g_player.appearance` is set (`PlayerAppearanceDuelManifest`, Director's Cut); two wirings close the gap:
   set `g_player.appearance` from the assigned identity before the duel (today the assigned identity lands in the
   lobby's `s_pvpIdentity`, not `g_player`), and drive fighter 1's model from the peer's `characterId` instead of
   `GetDuelOpponentModel`'s nation/crew/level pick (falling back to it where a character has no manifest for the
   stage). Both characterIds already sit in each machine's net view, so no new packets are needed for the skins.

**Implementation order**: (1) the combat-slice + appearance handshake, (2) re-enable boarding and transition to a
duel, (3) host-authoritative duel sync, (4) skins — each committed and verified on .16 before the next.

**Deliverable**: Two players can fight a ship battle, board, fight a sword duel under host authority, and see the
battle resolve to its end.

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

**Goal**: Independent fleets, full state synchronization (boarding and duels are Phase 2b's, done ahead of this).

**Tasks**:
1. **Independent fleets**
   - Each player controls their own fleet
   - Fleet movement decisions made independently

2. **Full state synchronization**
   - Every state change syncs: player positions, fleets, battles, towns, missions
   - Authority model: who controls world state?

3. **Boarding and duels networking** — moved ahead to Phase 2b (completed before the overworld opens); nothing left
   here except whatever a 4-player duel needs beyond the 2-player one

4. **4-player support**
   - Scale from 2 to 4 players
   - Test with multiple players

**Deliverable**: Full 4-player multiplayer with independent fleets (boarding and duels already done in Phase 2b).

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
- **Duel packets reshaped** (Phase 2b): `NetPktDuelFr`'s lockstep per-frame records become a guest→host input packet
  (tick + move + queued move) and a host→guest state packet (both fighters' move/anim/animTime/deckPos/flags/crew);
  `DUELREQ`/`DUELSTART`/`DUELWPN`/`DUELEND` survive as they are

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
- **Duel sync is host-authoritative** (2026-12-26, replacing the lockstep design the wire originally carried): the
  host runs the duel for both fighters at the fixed 32 Hz tick; the guest sends input events and renders the host's
  state stream. Lockstep was rejected because it needs bit-exact cross-machine determinism (`/fp:fast`, the x87 and
  RNG-stream history from the single-player duel lane, any uninitialized state) and a determinism bug recurs at every
  restart — the divergence hash only detects, never fixes. Rollback was rejected too: it recovers from late inputs,
  not broken determinism, needs expensive full-duel snapshots, and its latency-hiding buys nothing on a ~1 ms LAN.
  The host-authoritative duel matches the rest of the design — the host already resolves world-affecting actions and
  is the roster/save authority — at the cost of the guest's ~35–65 ms input hop (inside the duel's ~700 ms answer
  windows) and a host-side stutter stalling the duel (accepted; the host is already the authority).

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
then character creation, and the boarding/duel chunk was pulled out of Phase 4 to complete the battle slice before the
overworld opens (Phase 2b). What is actually left, in order:

**Next big chunk — Phase 2b, boarding → sword duel:**

1. **Scope the duel's data dependencies** — what `NetDuelArgs.player[16]` and the crew/level/nation data actually
   need, and whether they are reachable from the current sync; if not, a small character-sync slice goes in front.
2. **Re-enable PvP boarding** (the `!g_bPvpBattle` suppression in ShipBattleCore), force a duel on boarding, and
   implement the **host-authoritative duel sync** (Phase 2b task 4 and the Authority Model decision).
3. Duel result → battle outcome, then verify the full battle experience — ship battle → boarding → duel — on .16.

**Phase 2 tail (small; before or alongside the above):**

4. Exercise the two untested roster pick paths — **New Character** (roster-ini write + rejoin hitting the token) and
   **Back/Cancel** (host returns to HOSTING promptly via LEAVE). The take-over path is verified.
5. The **host's own created identity persisting** — today it is process-scoped (the host never sends a JOIN, so it
   never makes a PvpDevice.ini).
6. The **ship-type / nation pre-battle handshake** — the peer's real ship type and nation; today the enemy mirrors a
   sloop under the peer's flag.

**The larger items (later phases):**

7. The **per-player `g_player` refactor** — true per-player character data (appearance, skills, stats, inventory) and
   save/load. This was the original Phase 2's first task; deferred as "the big one."
8. **Peer character rendering** — draw the remote player's actual model (the duel opponent and the overworld flagship
   rider).
9. **Phase 3 — light overworld presence**: player-position sync (not in STATUS yet), render the peer's flagship on
   your own map, lightly shared world state. The lobby stands in for the overworld until then.
10. **Top-pirates-list** integration and **rumors** about player movements.
11. **Phase 4 — full 4-player**: independent fleets, full state sync + world-event authority model, scaling 2→4
    (boarding and duels are done in Phase 2b).

## References

- **DENYHAX's Pirates! PvP mod**: github.com/DENYHAX/sidmeierspirates-pvp (MIT)
- **Current PvP branch**: `pvp` branch, commits `106b73af` and `a45b000c`
- **Character model work**: `character-model` branch (signup sheet preview, picker)
- **Net foundation**: `src/net/` (NetProto.h, NetSession.h/.cpp, NetSock.h/.cpp)