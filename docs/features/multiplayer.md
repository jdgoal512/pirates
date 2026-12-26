# Multiplayer: From Battle-Only to 4-Player Overworld

## Current State (PvP branch)

The `pvp` branch has a **battle-only** net foundation ported from DENYHAX's Pirates! PvP mod (MIT license):

- **NetProto.h**: Wire format with 16 packet types (JOIN, WELCOME, REJECT, STATUS, LEAVE, STATE, FIRE, BOARD, DUEL*, etc.)
- **NetSession.h/.cpp**: Session management (host/join, handshake, ping, LAN discovery)
- **NetSock.h/.cpp**: UDP layer (Winsock on Windows, POSIX elsewhere)
- Gated on `PIRATES_PVP` (like Director's Cut gates on `PIRATES_DC`)
- **Dormant**: Nothing calls the session yet — the menu chunk comes next

**Scope**: Two players, battle-only. The mod's hook machinery (signature resolver, Steam shim, IAT/inline hooks) disappears because we own every function. Its net_thread plus CRITICAL_SECTION and command queue become one `Net_SessionTick` on the game thread — the `Net_Cmd*` calls act at once, no locks.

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
   - Player position sync (already in STATUS packet)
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

The current wire format (NetProto.h) has packets for battle (STATE, FIRE), boarding (BOARD), and duels (DUEL*). For Phase 1, we need to extend it for:

- **Character appearance**: Add to JOIN/WELCOME or create a new packet
- **Player position in overworld**: Already in STATUS packet (`where` field)
- **Player stats**: May need new packets or extend STATUS

### Authority Model

For Phases 1-3, the authority model is simple:
- **Host owns the world state** (cities, AI, events)
- **Each player owns their own fleet** (but doesn't control it independently yet)
- **Battle authority**: The challenging ship (or host?) runs the battle simulation

For Phase 4, the authority model becomes complex:
- Who owns the world state?
- Who resolves conflicts (two players in the same town)?
- How is desync handled?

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

1. **Create the plan document** (this file) ✓
2. **Extend the wire format** for character appearance
3. **Implement character sync** in JOIN/WELCOME handshake
4. **Render remote players' characters** in overworld
5. **Show other players' flagships** in overworld
6. **Integrate with top pirates list**
7. **Add rumor generation** for player movements

## References

- **DENYHAX's Pirates! PvP mod**: github.com/DENYHAX/sidmeierspirates-pvp (MIT)
- **Current PvP branch**: `pvp` branch, commits `106b73af` and `a45b000c`
- **Character model work**: `character-model` branch (signup sheet preview, picker)
- **Net foundation**: `src/net/` (NetProto.h, NetSession.h/.cpp, NetSock.h/.cpp)