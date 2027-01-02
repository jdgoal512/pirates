# Multiplayer: From Battle-Only to 4-Player Overworld

## Current State

The multiplayer is no longer a dormant foundation on a side branch: **Phase 1 (battle PvP), Phase 2b (boarding →
sword duel) and Phase 3 (light overworld presence) are implemented and verified on the test machine; the overworld
attack (Phase 4's first step) is built; and the session is rooted in save files (2026-12-27, `948682fb`): host and
guest each load a career save, the host's difficulty governs the session, and the overworld attack is the only way
into a PvP battle.**
The lobby's Start-Battle UI is gone, and the roster model (PvpRoster.ini, device tokens, ROSTER/CHOOSE, NetRoster) is
scrapped (2026-12-28, Stage 4, `be08c476`). It is ported from DENYHAX's Pirates! PvP mod (MIT license) and extended:

- **NetProto.h (wire version 13)**: the JOIN/WELCOME/REJECT handshake (carrying the character's appearance, nation
  and duel capability; WELCOME also carries the host's difficulty, the joiner's slot and the membership
  snapshot), STATUS with the ping echo, the armed match (with the slot it is aimed at), the flagship's presence --
  its sender-measured velocity (velXHi/velYHi) and its chosen flag and sail emblem names (flagName/sailName) --
  its plunder, and the session's PvP rules (host-
  only fields; the guest adopts them), the membership snapshot (PEERS), LEAVE, LAN discovery, the battle's armed-match
  + STATE/FIRE/ABORT packets, the boarding verdict (BOARD), and the duel packets (DUELREQ/START/WPN/IN/STATE/END --
  the duel is authority-run: the lower-slot duelist, `6b0a30f5`). The roster's ROSTER/CHOOSE pair is gone (Stage 4).
- **NetSession.h/.cpp**: session management (host/join, handshake, ping, LAN discovery, the host's difficulty in
  WELCOME), N-player slots with the membership hub and the mesh data path (wire version 7: the host assigns slots
  1..3, PKT_PEERS snapshots on every change, STATUS and battles go peer-to-peer), the battle chunk's plumbing (armed
  matches on either side, STATE/FIRE/ABORT, owner-authoritative damage), the duel chunk's plumbing (the handshake,
  the combat slices, the authority-run state stream -- `Net_IsDuelAuthority`, the lower-slot duelist), overworld
  presence (Net_SetPresence), session PvP rules (`Net_CmdSetPvpRules`; the host pushes, the guest adopts), the armed
  match's target gate (`net_armed_peer` acts only on an arm aimed at this side), and the overworld view's dead
  reckoning of peer flagships between STATUS updates.
- **NetSock.h/.cpp**: UDP layer (Winsock on Windows, POSIX elsewhere).
- **MainMenu.cpp / PvpMenu.cpp**: the save-rooted entry — "Host Local Multiplayer" (session up, then load a save or
  make one, straight into the world) and "Join Local Multiplayer" (discovery, pick the host, load your own save, into
  your own world at the host's difficulty). The old lobby (RunPvpMenu) is no longer called from the main menu.
- **SailingLoop.cpp / ShipBattleCore.cpp**: the overworld attack — the peer's flagship joins the attack prompt, and
  either side's sailing loop pulls its player into the match the peer armed.
- Gated on `PIRATES_PVP` (like Director's Cut gates on `PIRATES_DC`).

**Verified working (two instances on the test machine):** host/join over LAN with characters and nations exchanged; a
seeded ship battle with owner-authoritative damage (20 Hz STATE, the victim resolves FIRE, the shooter's sim is
effects-only); the full battle experience — ship battle → boarding → a host-authoritative sword duel with both
fighters as their characters (runs 22-25); Phase 3's light presence — the peer's flagship on each side's own map
(verified by eye). The roster's token/first-time-joiner paths were verified too (runs 6-7), but that model is now
scrapped in favour of save-rooted sessions.

**Runtime-tested (2026-12-28, PC vs. tablet):** the save-rooted flows ran end to end on .16 and the SM-P613 — each
side's own save roots its world, the peer's flagship draws on each side's map, and the overworld attack (the only
battle path) started the battle. What the retest left open: the duel's loser freezes through the winner's epilogue
(root-caused, Next Steps below), and two list items remain unconfirmed — a simultaneous attack and
peer-gone-while-sailing.

**Field-tested again (2026-12-28, after the fix batch):** the name label over the peer's flagship (sailing and
moored), the moored peer in port, the duel's drive-off endings (the guest's fighter ends with the host's scene) and
ships sinking under hull damage all verified working. One caveat the test found: every name read "Captain" — the
save-rooted flows never handed the session the loaded character's identity (the only identity-sync caller was the
dead lobby), fixed `7a693f2e`. Still unconfirmed: an attack in each direction, a simultaneous attack, and
peer-gone-while-sailing.

**Deployed and field-tested (2026-12-28, wire v7 + the identity fix, both machines):** the name labels read the
saves' names, and sea battles and duels ran as before on v7. The N-player paths stay unverified past two machines —
no third machine to join yet (item 6's test half).

**Stage 4 scraps the roster (2026-12-28, `be08c476`, wire v8):** the roster model is gone from the wire and the code
— ROSTER/CHOOSE, NetRoster, PvpRoster.ini, the device token, JOIN's `token`/`created` fields (JOIN 43 bytes now) and
WELCOME's `assigned*` fields, and the dead lobby's pick screen; PvpMenu is scraped to the join-flow entry. Everyone
brings their own career save, as the save-rooted session always intended.

**The session's rules and the battle's consequences (2026-12-29, `2a8df172`, wire v9):** the options page grows a
Multiplayer subpage — the PvP switch, the ship-loss switch, the victor's gold share — persisted to Config.ini's
`[PvP]` group. The host governs: its three values ride STATUS (host-only fields, the mirror's precedent; v9,
NetPktStatus 103 → 106 bytes), the guest's page reads read-only ("set by host"). NetSession touches no game globals
(the rules live as session fields; the game reads them through `Pvp_GetRules` — session values while connected,
Config.ini defaults offline). The overworld attack's aftermath now has consequences per the rules: the victor captures
the peer's flagship's class into a free fleet slot (`CapturePvpShip`) and takes its gold share of the ship's worth;
the loser's flagship is destroyed — removed from the fleet with more than one ship, else marooned (winner a pirate) or
imprisoned (winner no pirate). The PvP switch gates attack initiation only. Not yet field-tested.

**The 3-player playtest fixes (2026-12-29, `750217ec`, wire v10):** three field-report fixes in one pass, pending the
3-player retest. The armed match now carries the slot it is aimed at (`NetMatchInfo.target`, 255 = none), and
`net_armed_peer` acts only on an arm aimed at this side — before, in an N-player session every peer's poll saw the arm
and all were yanked into the battle (the 3-player phantom); the duel-against-host report is expected to fall to the
same gate. The overworld view dead-reckons each peer's flagship: a velocity estimated from the last two overworld
STATUS rides the position forward between the 250 ms updates (`Net_GetView`), so the ship glides instead of stepping a
quarter-second of sailing at a time; the estimator drops the velocity on a reposition-scale jump (a rescue, a teleport
— the peer holds its true spot for the interval), a moored or battle-bound peer gets no extrapolation, and the
projection is capped just past one STATUS interval, so a late or lost STATUS holds the ship near its true spot until
the 6 s timeout. The session's last notable event (`NetView.status` — a peer joined or left, the connection lost, no
answer from the host) now rides the overworld notice when it changes, so a peer whose machine slept and was timed out
is no longer silent. The net layer estimates and projects positions alone — no speed field on the wire, no game
headers. Wire v10 (`NetMatchInfo` 16 → 17 bytes, `NetPktStatus` 106 → 107); every machine must move together (a
mismatch is refused with REJ_VERSION).

**The victor's gold becomes a fixed award, decoupled from ship loss (2026-12-30, wire v11):** the options page's
Victor's Gold row is a fixed gold amount now, not a share of the peer ship's worth: the slider runs 100 steps of 100
gold each (0..10000, `PVP_VICTOR_GOLD_MAX`), and Config.ini's `VictorGold` carries the amount (default 500). The
award pays on a win whether or not the ship-loss rule is on — before, it paid only with the rule on, computed from
the peer ship's worth; the ship-loss rule still governs the capture and the loser's penalty. Its wire field widens
from a byte to an `unsigned short`.

**A PvP capture takes the peer's ship and its state, behind the keep-or-not screen (2026-12-30, wire v11):** a win
that captures the peer's ship (the ship-loss rule on) now opens the same loot screen a single-player capture opens —
`ShowCapturedLootScreen` in TM_Loot: the peer's ship as the prize, keep or sink, its guns as the loot row and no
cargo, the peer ship carrying none; the gold paid above stands either way, and sinking the prize there removes the
ship. The captured ship carries the peer's flagship's ship state — its upgrades, its handling and its guns — which
the presence rides on STATUS (fed by `Net_SetPresence`, read from the peer's presence when the attack arms), where
before the capture filled a free fleet slot with a placeholder handling and the winner's own guns. `NetPktStatus`
grows the three presence bytes on top of the gold widening above (107 → 111 bytes), so every machine must move
together (a mismatch is refused with REJ_VERSION).

**The game layer is built (2026-12-28, `c629ff0b`):** Phase 4's N-player half — every peer's flagship draws on each
side's map (with its name label), the attack prompt lists every peer in range and arms the picked peer's slot (the
session records it locally; no wire change, the wire stays v7, so it deploys onto the v7 machines without
coordination). The battle's identity (the enemy's nation, the duel's opponent) and its gone-away check read the
battle's counterpart (`Net_GetBattlePeerSlot`); the placement is slot-based (the lower slot takes the player spot);
and a battle the counterpart has left -- a contested defender, or a both-attack pair that split -- calls itself off
instead of hanging over a puppet that will never move. With two machines the behavior is the two-player behavior it
always was; the N paths become observable with a third machine. World convergence deferred (the user's call,
2026-12-28).

**The two retest items are fixed (2026-12-28, `b87fd587`):** the enemy ship is the peer's real ship (item 7 --
the setup overwrites `enemy.type` from the counterpart's STATUS `shipType`; the field report's "the opponent's ship
always loaded as a sloop" was the mirror doing its job, and the guns the peer really carries ride STATE either
way), and the peer's shots no longer pass the single-player difficulty gate (at Adventurer with no captured flag
they used to deal nothing). No wire change; both ride the next deploy.

**The duel waits for both weapon picks (2026-12-28, `9c54fb75`):** `DUELWPN` -- "the weapon each fighter picks
before the steel" -- rode the wire unused since the wire chunk: the host received the guest's pick, but nothing sent
it and nothing read it, so the guest always fought with the setup's default weapon. Now the guest sends its pick
right after the weapon screen, and the host holds a "waiting for your opponent to choose a weapon..." box (re-shown
if answered early, the flee head start's pattern -- `RenderFrame` pumps the session, so the poll sees the pick while
the box is up) until the pick lands or the peer goes; the host then runs fighter 1 with the weapon the guest drew
(the sim's lunge/parry timing and the HUD name follow it). The fight starts only when both have picked; the guest
waits in the scene until the host streams. No wire change (v7); the Apprentice has no screen on either side (the
guest runs the host's difficulty), so neither sends nor waits. The host-to-guest direction stays out: the guest's
drawing of the host fighter's weapon keeps its defaulted model, and the sword models stay the nations' defaults for
fighter 1 on both machines -- a v8 would carry the host's pick; decided to leave it.

**Disengage and the boarding duel verified (2026-12-28, `ae4f76ed`, tablet vs. guest):** sailing away ends a net
battle for both sides -- a draw, the peer's side on the abort under the flee head start above -- and the boarding
duel fires, the ships locking and the sword duel running, so the guest-vs-guest "ships pass through each other" is
resolved. The retest shipped the authority re-derive and a fresh tablet build together, so which change resolved the
boarding is not isolated; the stale-authority cache class is fixed structurally either way, and the tablet runs a
current build. It also confirms the cross-subnet guest→tablet STATE route: the tablet's counter runs on its own
`touching` against the guest's ship, fed by the guest's STATE. Still unconfirmed: a simultaneous attack,
peer-gone-while-sailing, and an attack in each direction.

**Peer flagships wear their colours and glide on the sender's speed (2027-01-01, wire v13):** STATUS carries the
sender's flagship velocity (`velXHi`/`velYHi`) — measured sender-side from per-frame position samples in
`Net_SetPresence`, EMA-smoothed, not a heading+speed reconstruction: the game's motion scales by the sender-only
world rate and map view scale, so a receiver-side reconstruction would need those fields plus MoveShip's formula and
would still assume straight motion through turns. The sender measures it exact through turns, storms, sail damage,
zoom and world-rate changes, and true from the first STATUS. The receiver adopts it (clamped to the fastest hull's
speed; dropped on a reposition-scale jump) and the dead reckoning glides the peer's flagship with it. The same packet
carries the sender's chosen flag and sail emblem names (`flagName`/`sailName`, `NET_SKIN_NAME_LEN` 48): the names
ride the wire, the textures stay on each install. `DrawPeerFlagship` resolves them per slot (`AssetExists` +
`LoadTexture`, cached per slot and name; a name this machine has no file for caches NULL, so the miss is not
re-probed and the hull keeps the pirate default) and applies them after `SetShipNation` has dressed the hull (the
same every-frame order as the player's own flagship's `RefreshPlayerSkin`). The sails-and-flags page feeds the picks
to the session at accept (menu/OptionsMenu.cpp), so a change made in port reaches the peers whose maps draw the
moored flagship. `NetPktStatus` grows 115 → 219 bytes on top of the plunder batch's widening above (111 → 115), so
every machine must move together (a mismatch is refused with REJ_VERSION).

**The round-4 follow-ups: real names in the join notices, a still paused peer, a heading that eases, and a rumor
that counts days (2027-01-02, no wire change — v13 stays):** field round 4 confirmed the colours and the glide and
raised four session-layer fixes. The join notices ("X joined your game." host-side, "You joined X's game."
guest-side) now wait for the peer's first STATUS whose `where` has left the menu states — a joiner joins from the
main menu before its save loads, so the JOIN/WELCOME name can still be the session's "Captain" default, while by the
first out-of-menu STATUS `PvpSyncIdentity` has run and the toast carries the player's real name
(`joinNoticePending`, held in the peer entry, cleared on `net_peer_reset`). A paused peer's flagship holds still: the
pause menu blocks the sailing loop, so the presence feed stalls, and the sender reports velocity 0 once the feed is
older than `NET_VEL_STALE_MS` (500) rather than gliding the peers on a frozen estimate and snapping it back at each
update. The drawn heading eases toward the received one over `NET_HEADING_EASE_MS` (250) along the shortest arc
(`net_peer_draw_heading`, time-based, snapped on first presence and on a reposition jump) instead of stepping a whole
interval's turn at each STATUS. And the barmaid's sighting rumor says how many *days* ago the peer was seen ("N days
ago", the villain rumours' months-x-30 reading) rather than the in-game date, which players don't track. These are
behavioural, not wire: a round-4 and a round-5 build still interoperate (both v13, the same 219-byte STATUS).

**The open field items close (2027-01-02):** an attack in each direction and peer-gone-while-sailing — the last two
of the save-rooted session's runtime-test list — are confirmed, joining the simultaneous attack confirmed 2026-12-30
(`750217ec`'s target gate; the 3-player retest's attack half). The peer-in-battle overworld draw (frozen where the
fight caught it, `2f600954`) is whole again: the 2026-12-31 report that the busy peer's name drew over the fight's
spot while its hull did not is resolved (user-confirmed). What remains open is the N-player field test (three or more
machines await a third machine) and world convergence (deferred, the user's call 2026-12-28).

The duel's design history, for the record: the original design was a **lockstep duel**; on 2026-12-26 that was
replaced with a **host-authoritative duel** (the host runs the simulation for both fighters, clients send inputs and
render the host's state stream — no cross-machine determinism required; see the Authority Model section). On
2026-12-28 the role generalised from "the session host" to "the duel authority" — the lower-slot duelist
(`Net_IsDuelAuthority`, `6b0a30f5`): host-vs-guest keeps the host (slot 0 is always lowest), guest-against-guest
hands the duel to the lower-slot guest. The duel-capability byte rides JOIN/WELCOME. The chunk was scheduled right after Phase 2, ahead of the overworld, to
complete the battle vertical slice (Phase 2b below).

**Scope**: the session scales to four players (wire version 7: slots, the membership hub, the mesh data path); the
game layer still plays two-player semantics (one flagship per side, one battle per machine) until Phase 4's
game-layer half lands. The mod's hook machinery (signature resolver, Steam shim, IAT/inline hooks) disappears because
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

### Phase 1: Battle PvP + Character Sync (done; its overworld-presence task became Phase 3)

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

3. **Show other players' flagships in overworld** — done as Phase 3 (2026-12-27): position and the flagship ride
   STATUS, and the peer's flagship renders on each side's own map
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

### Phase 3: Light Overworld Presence (built 2026-12-27: light presence only)

**Goal**: Players see each other's flagships in the overworld. The plan here also carried "shared world state"; the
build narrowed Phase 3 to light presence (NOTES 2026-12-27): each side keeps its own world and only the flagship
crosses. World convergence and the player-movement rumors move to Phase 4's full state synchronization.

**Tasks**:
1. **Player visibility in overworld** — done (2026-12-27: net layer `a2d5500d`, sender feed `b8360a3b`, receiver
   render `3840b07d`).
   - Players see each other's flagships: the sender's flagship position (hi-res x/y), ship type and heading ride
     STATUS at its 250 ms rate, and the peer's flagship is drawn on each side's own map, flying the pirate flag (the
     existing flagship behaviour).
   - No independent fleet control yet: only the flagship crosses; the peer's rest of fleet stays home.

2. **Shared world state** — deferred to Phase 4. The worlds do not converge: each side runs its own cities, AI ships
   and events (no capture/quests/port/reputation); the players only see each other's flagship.

3. **Rumors about player movements** — deferred with the shared world (rumors need a shared world to read from).

**Entry path** — superseded by the save-rooted session (2026-12-27). The lobby's "Set Sail" (`d9c17231`) dropped the
character into the overworld from a lobby with no career loaded; the save-rooted flows instead enter through a career
save load ("Host/Join Local Multiplayer" → load save → straight into the world), so Set Sail and the lobby around it
went with the roster scrap (Stage 4, `be08c476`).

**What is left of Phase 3**: the presence path ran under the new flows in the 2026-12-28 retest (the peer's flagship
on each side's map; the battles came from overworld attacks). Still unconfirmed from the list: an attack in each
direction and peer-gone-while-sailing. The render itself is verified by eye.

**Deliverable**: Players are visible to each other in the overworld — each side's own world, with the peer's flagship
sailing on it — but don't control fleets independently.

### Phase 4: Full Multiplayer (if Phases 1-3 work)

**Goal**: Independent fleets, full state synchronization (boarding and duels are Phase 2b's, done ahead of this).

**Tasks**:
1. **Overworld attack** — done (2026-12-27, `a68a9323`), the first step across the light-presence boundary: the
   peer's flagship joins the "which ship shall we attack" prompt; picking it arms a match and pulls both players into
   a ship battle. Machine-unique match ids (the host's keep the top bit clear, the guest's set it) let either side arm
   at once; the defender is auto-pulled in (no prompt). Since the save-rooted session the difficulty question is
   settled without new work: the guest's `g_difficulty` corrects to the host's on WELCOME, so a match armed by either
   side runs at the host's difficulty. The worlds still do not converge: each side runs the battle from the shared
   seed. Built; field-tested 2026-12-28 (the retest's battles came from it).

2. **Independent fleets** — ownership is already real under the save-rooted session: each player's fleet, gold and
   character come from their own career save, and each side simulates its own ships. What is left is the shared-world
   half: seeing the peer's *fleet* (not just the flagship) move on a converged map.
   - Each player controls their own fleet
   - Fleet movement decisions made independently

3. **Full state synchronization** — the save-rooted session fixes the shape of convergence: the guest keeps their own
   character and fleet (read from their own save) and adopts the host's *world* state — cities, AI, era, events. That
   is already the authority model's split (world state shared, player state individual); what convergence adds is the
   guest's world being replaced by the host's on entry. Open: what becomes of the guest's own world progress (it is
   their save's — presumably kept on their side, untouched), and where the guest's flagship appears (positions are
   hi-res map coordinates, so they carry over as-is). The friend-test's issue 3 — a guest attacking a fort or a port —
   resolves here: ports have stationed troops, land battles and loyalty flips, all world state.
   - Every state change syncs: player positions, fleets, battles, towns, missions
   - Authority model: who controls world state? (the host, per above)
   - Difficulty stays world-level and the host's governs: identity travels (the guest's own save's), the guest's
     career difficulty does not — WELCOME carries the host's and the sailing loop applies it.

4. **Player names in the world** — the name showing up above the peer's ship like the great pirates' (a Requested
   Expansion item), and on the sea map. The name is already on the wire: the save-rooted session feeds the career
   save's character name (`Net_CmdSetName` from `g_playerName`, menu/PvpMenu.cpp's PvpSyncIdentity), STATUS carries
   it both ways, and `Net_GetView` hands it over as `peerName` (net/NetSession.cpp). The sailing view's label is
   built (`efe3c587`): `DrawPeerNameLabel` (sailing/SailingRender.cpp) draws the name over the peer's flagship
   whenever the hull draws — the same present/where gate as `DrawPeerFlagship` (sailing, moored or in a battle; the
   moored and in-battle peers get their names too), `WorldToScreen` culling the off-screen, and the ships' own label
   pass supplying the style,
   size and tilt (the persistent-ship range being the great pirates' analogue). This is the peer's identifier in
   the world now (2026-12-28: the overworld flagship rider was dropped from the plan — the label is the original's
   own device for the great pirates, and simpler than anchoring a character model to a moving hull).
   - **The sea map stays the original's — no live peer markers; hints in town instead (decided 2026-12-28; built
     2027-01-01)**: the user's call — it should stay harder to find fellow pirates, so the peer gets no marker on the
     sea chart (the original's map persistently shows your own ship only; the great pirates appear through quest
     event rows and the tracked ship's route overlay). What replaces it: hints in town — the peer's last spotted
     place and time, as tavern rumors. The sketch: the sighting is recorded locally when the peer's flagship is
     seen on this side's overworld (no wire — you only know what you saw), its hi-res position named by the
     nearest town, dated in game time (`g_elapsedGameTicks`, the HUD's `@MONTH @NUM, @NUM`); the most recent
     sighting per peer is the hint. Decided 2026-12-28: the hint keeps until a new sighting (no expiry); a moored
     peer counts as a sighting of its town; the home is the tavern rumor line (the sketch's recommendation — the
     map's event rows stay quest-driven). Built after the n-player portion (item 11): with N peers the hint is
     per-peer by nature, and the scaling is the user's priority (2026-12-28).
     Built (2027-01-01, wire version 13), ahead of that sequencing at the user's say-so: the sighting is recorded
     where the peer's flagship draws (`DrawPeerFlagship`, sailing/FleetAndLandmarks.cpp), the nearest town names
     the spot, and the barmaid's new rumor (`BARMAID_RUMOUR_PEER_SIGHTING`, town/Tavern.cpp) repeats the latest —
     per peer by slot, so N peers scale as the sketch has them. The peers join the top pirates' list in the same
     batch: STATUS carries each side's plunder (version 13), and the list's ten rows merge the peers in by it,
     display-only — no haven, ship or quest for a peer, their rows fill the gold column alone, and a peer whose
     plunder does not make the ten is not listed, as a poor rival would not be.

5. **Boarding and duels networking** — moved ahead to Phase 2b (completed before the overworld opens); nothing left
   here except whatever a 4-player duel needs beyond the 2-player one

6. **4-player support** — the save-rooted session removes the hardest part of scaling: identity assignment. There is
   no roster, no device-token lookup, no "first-time joiner picks a character" state machine — every joiner brings
   their own save, so the host never assigns anyone anything. The wire (`3c45cf17`, 2026-12-28, NET_PROTO_VERSION 7):
   - **The wire is N-player now**: the host is slot 0 and assigns joiners the lowest free slot 1..3
     (`NET_PLAYERS_MAX` 4, `REJ_FULL` when full); the host is the hub of membership — WELCOME embeds the joiner's
     first snapshot and `PKT_PEERS` re-sends it to every player on every change (join, leave, timeout) — but the
     data path is a mesh: STATUS, battles and duels go to each peer directly (`battlePeerSlot`, worked out from the
     armed/battle match id, else the armer's recorded target, else the id's minter, else the first peer, and
     corrected by a peer's STATUS). `NetView`
     keeps the flat `peer*` fields as the first peer (the two-player reading the game layer predating the mesh
     reads) and gains `peers[]`, one `NetPeerView` per connected player; `Net_GetArmedPeerSlot` says who armed.
   - **Match ids carry the minter's slot** in their top two bits (`(slot << 30) | counter`), so no two machines' ids
     collide and the id says who armed.
   - **Battles stay pairwise**: a match is two flagships. With four players that means several 1v1 battles running at
     once, each its own armed match; open: whether free-for-all (one battle, four ships) is ever wanted, or the game
     stays 1v1-at-a-time.
   - **The attack targeting is built (`c629ff0b`, 2026-12-28)**: the prompt lists every peer in range, and the picked
     peer's slot rides the arm (`Net_CmdArmMatch` takes it and records it locally -- no wire field); `Net_CmdSetInBattle`
     runs the battle's packets to it when the match is this side's own, and the target's STATUS corrects the
     counterpart as it arrives. The gone-away check is the counterpart's and calls a battle off when the counterpart's
     STATUS says it is in a different one -- a contested defender runs the lowest-slot attacker's match, and a
     both-attack pair that split no longer hangs.
   - The 4-slot NetRemotePlayer scaffolding is **deleted** (2027-01-01): it was never wired — the presence path
     reads NetView directly (a Phase 3 call) — and nothing referred to it.
   - **Guest-against-guest duels — built (`6b0a30f5`, 2026-12-28)**: the duel's authority is the lower-slot duelist
     (`Net_IsDuelAuthority`: `mySlot < battlePeerSlot`), not the session host. Host-vs-guest keeps the host (slot 0
     is always lowest — nothing changes for the pairing this was built on); guest-against-guest hands the duel to
     the lower-slot guest, which the mesh already routes peer-to-peer (NetPktPeerInfo carries every peer's address).
     All 17 duel gates re-keyed onto the predicate; the role is battle-scoped, so the authority is a plain peer again
     the next battle. Duel.cpp needed no change (its side mapping and deckPos flip are already generic). No wire
     change; untested until a third machine appears.
   - Test with multiple players — the remaining half of this item: two machines verified on v7 (2026-12-28, the
     names/battles/duels run unchanged); three or more await a third machine (the duel authority generalisation is
     built and ready for that test)

**Deliverable**: Full 4-player multiplayer with independent fleets (boarding and duels already done in Phase 2b).

## Technical Notes

### Wire Format Extensions

The current wire format (NetProto.h, version 13) has packets for battle (STATE, FIRE), boarding (BOARD), duels
(DUEL*), the membership snapshot (PEERS) and the session's PvP rules (STATUS's host-only fields). Character
appearance rides JOIN/WELCOME (`characterId`, Phase 1's chunk); WELCOME carries the host's difficulty (version 6) and
the joiner's slot plus the membership snapshot (version 7). The roster's join-time selection (the host offering its
saved characters to a first-time joiner) is scrapped: every joiner brings their own career save, and Stage 4 (version
8) removed ROSTER/CHOOSE, the device token and the `assigned*` fields from the wire. Still to add, when its phase
needs it:

- **Player stats**: May need new packets or extend STATUS

Reshaped along the way:

- **Player position in overworld** (Phase 3, `a2d5500d`, NET_PROTO_VERSION 4 -> 5): the sender's flagship position
  (hi-res x/y), ship type and heading, only meaningful while where == NET_WHERE_OVERWORLD
- **Host difficulty in WELCOME** (save-rooted session, `948682fb`, NET_PROTO_VERSION 5 -> 6): the host's
  `g_difficulty` rides WELCOME; the guest's sailing loop applies it to its own world after the save load
- **N-player mesh** (`3c45cf17`, NET_PROTO_VERSION 6 -> 7): slots (host 0, joiners 1..3, assigned at join), the
  membership hub (WELCOME embeds the joiner's first PKT_PEERS snapshot; the host re-sends it on every change) and
  the mesh data path (STATUS, battles and duels go peer-to-peer, `battlePeerSlot`); slot-tagged match ids
  (`(slot << 30) | counter`); the roster's join-time assignment scrapped (ROSTER/CHOOSE dead on the wire, JOIN's
  token and WELCOME's `assigned*` fields ride unused until Stage 4)
- **Roster scrap** (Stage 4, `be08c476`, NET_PROTO_VERSION 7 -> 8): ROSTER/CHOOSE and NetRoster gone; JOIN's
  `token`/`created` fields and WELCOME's `assigned*` fields removed (JOIN 43 bytes); the device token and
  PvpRoster.ini dead with them. Everyone brings their own career save.
- **Session PvP rules** (`2a8df172`, NET_PROTO_VERSION 8 -> 9): three host-only STATUS fields — the PvP switch, the
  ship-loss switch, the victor's gold share — NetPktStatus 103 → 106 bytes. The host pushes its Config.ini-loaded
  values (`Net_CmdSetPvpRules`, at host time and on every options-page change); the guest adopts them from STATUS.
  The rules govern the overworld attack's consequences (capture + gold for the victor; destruction/maroon/prison for
  the loser) and gate attack initiation when off.
- **The arm carries its target** (`750217ec`, NET_PROTO_VERSION 9 -> 10): `NetMatchInfo` grows a `target` byte — the
  slot the match is aimed at, 255 = none (16 → 17 bytes, NetPktStatus 106 → 107). The armer records it, and
  `net_armed_peer` acts only on an arm aimed at this side, so in an N-player session only the attacked peer is pulled
  into the battle (before, every peer's poll saw the arm and all were yanked in — the 3-player phantom). Dead
  reckoning of the peer flagships and the session-event notice ride along with no further wire change.
- **The victor's gold, fixed; the flagship's ship state** (2026-12-30, NET_PROTO_VERSION 10 -> 11):
  `NetPktStatus.pvpVictorGold` widens from `unsigned char` to `unsigned short` (0..`PVP_VICTOR_GOLD_MAX`, 10000),
  and the presence grows the flagship's ship state — `shipUpgrades`, `shipManeuverability`, `shipCannons`, three
  bytes — so a captured peer ship carries the peer's upgrades, handling and guns (NetPktStatus 107 → 111 bytes). The
  gold award is a fixed amount rather than a share of the peer ship's worth, paid on a win whether or not the
  ship-loss rule is on; the capture opens the keep-or-not loot screen. Every machine must move together.
- **The appearance pool reorders** (2027-01-01, NET_PROTO_VERSION 11 -> 12): the bartender and the mysterious
  traveller join the pool after the men and before the women, so the barmaid's and the daughters' pool indices --
  the wire's `characterId` -- shift by two. No packet shape changes; the bump is the indices, and every machine
  must move together.
- **Plunder, velocity and the flagship's colours** (2027-01-01, NET_PROTO_VERSION 12 -> 13): STATUS grows the
  sender's plunder (`plunder`, `g_topPirates[0].goldPlundered`, so the peers join the top pirates' list -- the town
  hints' sightings stay local, no wire), the flagship's velocity (`velXHi`/`velYHi`, measured sender-side from
  per-frame samples, so the peer's view glides between the 250 ms updates -- NetPktStatus 111 → 115), and the
  chosen flag and sail emblem names (`flagName`/`sailName`, `NET_SKIN_NAME_LEN` 48; the names ride the wire, the
  textures stay on each install -- NetPktStatus 115 → 219). The town hints ride local only: you only know what you
  saw. Every machine must move together.
- **Duel packets** (Phase 2b, wire v4): `NetPktDuelFr`'s lockstep per-frame records became a guest→host input packet
  (tick + move + queued move, PKT_DUELIN) and a host→guest state packet (both fighters'
  move/anim/animTime/deckPos/flags/crew, PKT_DUELSTATE); `DUELREQ`/`DUELSTART`/`DUELWPN`/`DUELEND` survived as they
  were -- `DUELWPN`, the pre-steel weapon pick, rode unused until `9c54fb75` gave it its sender and consumer (the
  guest's pick; the host waits for it before the fight starts)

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
- **Duel sync is authority-run** (2026-12-26, replacing the lockstep design the wire originally carried; generalised
  2026-12-28, `6b0a30f5`: the authority is the lower-slot duelist — `Net_IsDuelAuthority` — not the session host, so
  guest-against-guest duels run on the lower-slot guest's machine): the authority runs the duel for both fighters at
  the fixed 32 Hz tick; the other side sends input events and renders the authority's state stream. Lockstep was
  rejected because it needs bit-exact cross-machine determinism (`/fp:fast`, the x87 and RNG-stream history from the
  single-player duel lane, any uninitialized state) and a determinism bug recurs at every
  restart — the divergence hash only detects, never fixes. Rollback was rejected too: it recovers from late inputs,
  not broken determinism, needs expensive full-duel snapshots, and its latency-hiding buys nothing on a ~1 ms LAN.
  The authority-run duel matches the rest of the design — the authority already resolves world-affecting actions — at
  the cost of the other side's ~35–65 ms input hop (inside the duel's ~700 ms answer windows) and an authority-side
  stutter stalling the duel (accepted; on a ~1 ms LAN the cost is small either way).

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
- **Phase 3**: Test overworld presence — the peer's flagship on each side's own map (there is no shared world state;
  that is Phase 4's)
- **Phase 4**: Test with 4 players, verify full synchronization

## Next Steps

The phased plan above is the original (pre-implementation) outline; the work was reorganized into battle PvP first,
then character creation, the boarding/duel chunk was pulled out of Phase 4 to complete the battle slice before the
overworld opens (Phase 2b), Phase 3 was built as light presence, and the session was re-rooted in save files
(2026-12-27). Phase 2b, Phase 3, the overworld attack and the save-rooted session are committed; the 2026-12-28
field retest (PC vs. tablet) ran the whole slice, and the batch after it fixed the duel's freeze and the attack
key's blink, built the flee's head start and the moored peer in port (each below), and guarded the text formatter's
`@LIST` token. What is actually left, in order:

**Open from the 2026-12-28 field retest (the live ones first):**

- **The duel's loser freezes until the winner's epilogue ends — fixed (`602c2689`)**: the per-tick
  `Net_SendDuelEnd` (Duel.cpp:3600, the `27e78bcc` decouple) only fires on loop ticks, but three decision paths
  play their epilogue inline and then `goto duelOver` (4238), skipping the loop: the opponent driven off the deck
  edge (`PlayDuelVictory` at 2400), the player driven off (`PlayDuelDefeat` at 2416), and the opponent driven all
  the way back at front >= 80 without the surrender option (`PlayDuelVictory` at 3007/3010). While the host is
  inside those scenes it sends nothing; the guest re-applies its last DUELSTATE every tick — fighters frozen —
  until the end-of-duel backstop send (4349) lands: "froze until the winner was finished". The paths that continue
  the loop (crew zero / front at 1760/1766, the surrender-anim variant at 3017, the crew wipe at 3115) already
  release the guest a tick after the decision. Fix, as planned: `crewResult` is set and `Net_SendDuelEnd` sent
  before the inline epilogue on the three `goto duelOver` paths — the decouple's documented trade (the guest ends
  on the next packet, the host plays its scene as its local epilogue) extended to the drive-off endings. Retested
  2026-12-28: verified — the guest's fighter ends with the host's scene, not after it.
- **The on-screen attack key stays dark when only the peer is in range — fixed (`1ed0a09e`)**: the field report's
  "attack button not toggling" (NOTES 2026-12-27). The keypad's numpad-5 blink read only `g_nearestShipDistance`
  (the nearest AI Ship); the peer's flagship rides STATUS and is not a Ship, so with only the peer in range the
  attack key never lit — while pressing it worked (the prompt's gate already asked `pvp_peer_in_attack_range()`).
  The blink now shares the prompt's gate (the function is declared in SailingLoop.h): the key lights exactly when
  pressing it would find the peer. (`g_hudClickAction` — the mouse-click HUD-button path — is dead in the original
  image too, SailingLoop.h's hover ids 8-15 set by nothing; not the report's cause, left as is.)
- **The peer's shots pass the single-player difficulty gate — fixed (`b87fd587`)**: a side != 0 ball used to have to
  pass `rand() % 4 <= g_bPersistentFoe + g_difficulty` (or the captured-ship flag / above-Adventurer difficulty)
  before any damage rolls; at Adventurer with no captured flag the peer's broadsides dealt nothing. An accessibility
  mechanic applied to a human peer's shots; a PvP battle now skips the clause for them (both players are at the
  wheel and armed the match's difficulty). The clause's `rand()` short-circuits away in PvP, shifting that machine's
  stream — owner-authoritative damage owes no mid-battle parity. Single-player unchanged; both variants carry the
  skip. The Apprentice cannon-disable clause (HIT_Cannon's `g_difficulty != DIF_Apprentice || side == 0`) is the
  same class of mechanic and stays as is for now — noted, not part of the decision.
- **The never-sunk enemy — closed, no change**: the dismasted-but-afloat ship sat at hull 76 < `WRECK_DAMAGE`
  (100), carried from the guest's save (the flagship overwrite keeps the carried hull/sail damage, per the user).
  Dismast-only ships stay afloat by the original's design, and hull hits do land (a fresh-start control battle went
  0 → 35); the salvo resolves in full on the victim (its own salvo loop fires the rest of the loaded guns).
  NOTES 2026-12-28. Field-confirmed 2026-12-28: ships sink under accumulated hull damage.
- **The incoming salvo is sized by the shooter's real loaded count — fixed (`6b62d13f`)**: the victim re-simulates
  the peer's broadside and decides the hits (owner-authoritative), but sized the salvo from the puppet's
  locally-simulated `cannonsLoaded` — a reload ramp on the victim's clock — while the FIRE packet already carried
  the shooter's real count (`NetShipState.loaded`), ignored. The two reload sims drift by about a latency's worth of
  ramp, so a mid-reload broadside could come out a shot or two off on the victim's screen than on the shooter's. The
  receive side now stamps `puppet.cannonsLoaded` from the packet before `FireCannon`, so the salvo resolved is the
  one the shooter started. No wire change (the field already rode); single-player untouched (the PIRATES_PVP receive
  path only).

**Next big chunk — runtime-testing what is committed:**

1. **The save-rooted session on .16**: the host's flow (menu item → save load → straight into the world, session up
   before the save finishes), the guest's flow (discovery → pick host → own save → own world), the guest's difficulty
   correcting to the host's after WELCOME, the peer's flagship on each side's map, attacking in both directions, the
   defender's auto-pull, a simultaneous attack (the two mismatched battles and the convergence onto one), and
   peer-gone-while-sailing. The 2026-12-28 retest confirmed the save-rooted flows, the peer's flagship draw, the
   overworld attack and the defender's auto-pull; the simultaneous attack followed 2026-12-30, and an attack in each
   direction and peer-gone-while-sailing are confirmed (2027-01-02). The list is closed.

**Overworld attack follow-ups (from the 2026-12-27 build):**

2. **The flee head start — built (`503a4d4e`)**: hold the pursuer rather than move the fleeing ship. A net battle
   ends by Escape or by sailing away (the disengage below), so the peer's ABORT is effectively flee-only. The
   pursuer's box now reads "Your
   opponent has fled." and is held for a minimum `s_pvpFleeHeadStartMs` (3000, tunable, ShipBattleCore.cpp) —
   re-shown if answered before then — and the battle ends only after the hold, so the fleeing side gets a real head
   start on the overworld map before the pursuer can re-arm and re-engage. Local only (no packets, no desync
   surface); no wire change. Not applied to the "gone away" box (peer crashed or timed out — nobody to give a head
   start to). Applies to every PvP battle ending in a peer ABORT. The disengage (2026-12-28) gives a second way
   out: sailing away past `PvpEscapeRange()` (the original's player-escape threshold — the escape hundreds less the
   time since a shot and the dusk bonus, the wider while balls fly; BattleCannon.cpp) ends the battle a draw (no
   capture, no plunder) for both sides, the peer ending on the abort — which the head start above then holds.
   Either side can break off an unfavorable fight by sailing; the side that stops firing slips away first (its
   range shrinks the longer it goes without a shot). Local only; no wire change.
3. **Peers in town show as a non-attackable ship outside the port — built (`4e4ac1c1`)**: an anchored peer used to
   feed where = OVERWORLD at its port position, so it could be attacked and the attacker fought a puppet that never
   sends state (the peer's machine is in town; the poll that acts on an armed match runs in the sailing loop, which
   the town replaces) — the ghost-puppet edge, bounded but wrong. Built as the decided design: `NET_WHERE_ASHORE`
   (the option recorded earlier returns as the display's input) is set by `EnterPort` before `VisitTown`, and the
   sailing loop feeds `NET_WHERE_OVERWORLD` again the frame it runs after the town, so leaving the port restores the
   flagship's sail and its attackability. `DrawPeerFlagship` draws the ashore peer at its last fed position — moored
   outside the port; the presence fields ride STATUS unconditionally, so the port position is on the wire — and the
   attack prompt and the attack range check both ask for OVERWORLD, so an ashore peer is simply out of reach. The
   lobby's peer line gained "sailing" and "in port". No new port field: the last fed position is the port. Pairs
   with the sea-map names (task 4) still: the moored ship is the natural place for the peer's name to show.
4. **Difficulty is a single world value — decided (2026-12-27), built**: there is no separate per-battle difficulty.
   A match arms at the world's (`g_difficulty`) difficulty of the side that starts it; the overworld attack (now the
   only battle path) arms at the attacker's world difficulty. `DoPvpBattle` saves `g_difficulty` on entry and
   restores it on exit, so a battle runs at the match's difficulty on both sides (required; both simulate from the
   shared seed) but never permanently changes either side's world value. Difficulty stays world-level and is not part
   of the per-player `g_player` refactor: a character is identity (name, appearance, flag), the world is the unit of
   difficulty. Under the save-rooted session the world value is the host's save's — the guest's `g_difficulty`
   corrects to it on WELCOME, so a match armed by either side runs at the host's difficulty.

**Phase 2 tail (small; still open):**

5. ~~Exercise the two untested roster pick paths~~ — **superseded**: the roster model is scrapped (everyone brings
   their own save); Stage 4 removes the pick paths, the device token and ROSTER/CHOOSE instead of testing them.
6. ~~The host's own created identity persisting~~ — **superseded**: identity comes from the host's save now; there is
   no lobby-created identity to persist.
7. ~~The **ship-type / nation pre-battle handshake**~~ — **built (`b87fd587`, 2026-12-28)**: the nation already
   flowed (STATUS's flag → `enemy.nation`), the peer's `shipType` already rides STATUS, and the battle setup now
   overwrites `enemy.type` with the counterpart's real ship type (the bound `DcShipTypeCount` where it applies, the
   sloop mirror for an out-of-range type). No handshake was needed: each side's enemy is the other's flagship, and
   both sides read the type from STATUS — the two setups agree on their own. The guns and the maneuverability stay
   the mirror's until the wire carries them (STATE already carries the peer's guns and turn, and the puppet is
   pulled to them).

**The larger items (later phases):**

8. ~~The **per-player `g_player` refactor**~~ — **superseded** (2026-12-28): the roster model that motivated it is
   scrapped (every joiner brings their own save), so the save-rooted session already delivers per-player character
   data — each machine is one player, one save, and the `g_player` global *is* that player's, loaded from their own
   career save. What multiplayer consumes of a character needs no refactor: the duel's `NetDuelSlice` is a live
   projection of already-saved fields (special items, the fencing pick, rank, appearance) with crew/level/nation from
   the battle and handshake, the enemy ship rides STATUS, and the overworld carries the name label and flagship
   presence — so the slice-persistence this item parked is redundant (derived from saved data; nothing to persist).
   Difficulty stays world-level regardless (item 4): a character is identity, the world is the unit of difficulty. If
   a future feature ever needs indexed character data (spectators, character switching, world convergence resolving
   per-player interactions), build it as a scoped alias refactor (`g_player` as an accessor for the current
   character) — not a big-bang rewrite of the ~730 references across 68 files.
9. **Peer character rendering** — done (2026-12-28). The duel half landed with Phase 2b's faithful skins,
   field-verified: the duel handshake carries each side's appearance and name, fighter 0 fights as this side's
   session character and fighter 1 as the peer's (`g_duelOpponentAppearance`, ShipBattleCore.cpp:3044-3045), and
   both machines draw each fighter from the same .kfm. The overworld half — the flagship rider — was dropped from
   the plan the same day (user's call): the name label above the peer's ship (task 4) is the identifier, as the
   great pirates' labels are in the original, and the original's sailing ships carry no rider to be faithful to.
10. **Top-pirates-list** integration and **rumors** about player movements — the rumor half is task 4's town
    hints (the last-spotted decision, 2026-12-28), not a separate feature.
11. **Phase 4 — full 4-player**: independent fleets, full state sync + world-event authority model, scaling 2→4
    (boarding and duels are done in Phase 2b; the overworld attack is done as Phase 4's first step). The wire half is
    built (`3c45cf17`, wire version 7: slots, the membership hub, the mesh data path, slot-tagged match ids; item 6
    above); the game-layer half is built (`c629ff0b`, 2026-12-28: the N-flagship draw with per-peer name labels, the
    attack targeting that picks the peer, the battle's identity/placement/gone-away off the counterpart slot; no wire
    change -- still v7). The duel authority generalisation (`6b0a30f5`, 2026-12-28: the lower-slot duelist runs the
    duel, so guest-against-guest duels work) is built for the same test; no wire change. What is left is world
    convergence -- deferred by the user's call (2026-12-28) -- and the field test with multiple machines (three or
    more await a third machine). The town hints (task 4's remaining half) were sequenced behind it (2026-12-28)
    but were built ahead of the sequencing at the user's say-so (2027-01-01, wire v13).
12. **The session is rooted in save files — built (2026-12-27, `948682fb`)**: "Host Local Multiplayer" starts the
    session, then loads a save (or makes a new one through the signup sheet) and goes straight into the world; the
    host's character, world and difficulty come from that save, and the host's world difficulty governs the session
    (WELCOME carries it, wire version 6). "Join Local Multiplayer" runs discovery → pick the host → **load one of
    the guest's own career saves** → into their own world; identity travels, difficulty does not — the sailing loop
    corrects the guest's `g_difficulty` to the host's when WELCOME arrives. Every PvP battle now comes from an
    overworld attack; the lobby's Start-Battle UI is gone. This reverses the deliberate "career saves never enter
    PvP" rule (NOTES 2026-12-26). What is left of it: ~~Stage 4 — the roster scrap~~ — **done (2026-12-28,
    `be08c476`, wire v8)**: ROSTER/CHOOSE, the device token, NetRoster, the `assigned*` fields and the dead lobby
    are gone; and world convergence stays Phase 4.
    The per-player `g_player` refactor it was entangled with (item 8) is superseded — the save-rooted session already
    delivers per-player character data; difficulty stays world-level (item 4) either way.

## References

- **DENYHAX's Pirates! PvP mod**: github.com/DENYHAX/sidmeierspirates-pvp (MIT)
- **Where the work lives**: merged from `pvp` into `ultimate` (2026-12-28, `f04f0a45`, on `fork/ultimate`); the
  foundation commits are `106b73af` and `a45b000c`
- **Character model work**: `character-model` branch (signup sheet preview, picker)
- **Net foundation**: `src/net/` (NetProto.h, NetSession.h/.cpp, NetSock.h/.cpp)