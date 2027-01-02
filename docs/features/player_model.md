# The player's character model: choosing who you are

Status: implemented behind `PIRATES_DC`, 2026-12-25. Shortlist and direction from the user (2026-12-25): the ten
named duel villains, the French guard (`cpt_grd_f`, a nationality suffix as the other guards' carry, `Duel.cpp`) and
the first mate, with animations borrowed everywhere. The bartender and the mysterious traveller joined the pool ahead
of the barmaid and six governors' daughters (2027-01-01; the barmaid and the daughters 2026-12-30 - the first of the
romancable characters; the romance options around them are a later phase). The spike
that validated the mechanism (Blackbeard as the duel fighter, commits `d1bbe962` + revert `581af39e`) checked out on
the tablet: proportions fine, no T-poses.

## What the original does

The player is not one model. Every scene draws the player from its own model file, with its own `.kfm` manifest and
its own event codes: `intro_player_character.kfm` (4 codes) for the intro tavern, `tav_player_character.kfm` (46)
and `pc_govm.kfm` (52) for the tavern and the governor's hall, `pc_duel_*` (69, identical across armour and
location) for the duels, `land_battle_pc.kfm` (12), `MainCharTest.kfm` (21) for the landing party, and a dozen
smaller scene models (shipwright, sneak, maroon, jail, hidden treasure, lost city, plunder, ...). 29
`LoadCharacterModel` sites across 17 files. `DressPlayerModel` then hangs the rank outfit, hats and feathers on the
pc's nodes (`PC_rank:0`, `PC_hair`, ...) and swaps the head skin by aging.

Three mechanics make a swap tractable, all verified in the packs and the engine:

1. **`.kfm` manifests are old-version ASCII** (`;Gamebryo KFM File Version 1.0`): `MODEL#<nif>#<root>#` plus
   `ANIMATION#EVENTCODE <n>#<name>#<file>.kf#INDEX 0#` per animation. The engine reads that format natively
   (`NiKFMTool::ReadOldVersionAscii`).
2. **Animations are external `.kf` files that bind bones by name.** `SceneModelAnimation::FindTargets`
   (`render/SceneModel.cpp`) resolves each controller's target by name; a bone the model lacks is logged and stored
   NULL, and `SetTime`/`Blend` skip NULLs. Every character in the game shares the same 43-bone Biped skeleton
   (`Bip01 Pelvis` ... `Head`, arms/hands/fingers L/R) - verified in `blackbeard_Default.kf`,
   `tav_player_character_*.kf`, `intro_player_character_*.kf`, `mainchartest_stand_walk.kf`: identical core, with
   model-specific extras (a beard, `f_*` face and sleeve bones) that simply do not animate on a model without them.
   The duel code already assumes this: it reaches into `"Bip01 Pelvis"` directly (`duel/Duel.cpp`).
3. **The duel family shares one event-code namespace.** The ten villains, `cpt_grd_f`, `cpt_grd_s`, the military
   and merchant captains and the first mate all carry the same 156-code manifest set; the pc duel manifests carry 69
   of them. That is why villain duels work today with zero special-casing, and why the few codes the per-location
   manifests lack (`pc_win_cheer`, `pc_lose_escape`, ...) are already tolerated on the opponent side.

## What this feature does

A chosen appearance keeps the scene's manifest - its event codes and its animations - and draws the chosen
character's model under them instead of the player's. Where a character has manifests of its own (the duels), those
are used as-is; everywhere else the scene's animations are borrowed onto its body.

- **The pick** (`game/PlayerAppearance.{h,cpp}`): `enum ePlayerAppearance`, the candidate table (name, model base,
  animation root, and - since 2026-12-30 - a texture drawn over the model's own), and the duel-manifest resolution
  (the candidates' fountain and tavern manifests drop the pc's "01"; the champion's crate has none of theirs). The
  barmaid keeps her nif's textures; a daughter's look is baked into her nif (one per look x face) and her nation is
  the texture (`daug_<look>_<nation><variant>.dds`), matched to `s_daughterFaces` so each draws as the game draws her.
- **The save** (`game/GameTypes.h`): one byte carved from `PlayerData.reserved62` (the size assert and the save
  format are unchanged). `SaveGame.cpp` validates it at load - a save of the old format holds whatever the reserved
  byte was, and out-of-range heals to 0, the created character. `InitializeGameData` carries the pick across the
  new career's `memset`.
- **The pick's place** (`menu/NewGame.cpp`): the character-creation sheet carries the pick, top left above the
  portrait - the game's arrow buttons (`button_leftArrow.kfm` / `button_rightArrow.kfm`, the quest pages' and the
  options' sails and flags use the same) with the character's name between them. Clicks, the keyboard's Left/Right
  and the pad's Left/Right all cycle it, while the name is typed and while the options are chosen (the pad's name
  grid takes its arrows first). The arrows are not cursor list items: the sheet's cursor stays on the checkboxes.
  The intro's tables keep only their own business; once the sheet closes, the tavern's player model reloads on the
  chosen one (`menu/IntroScene.cpp`), the scene's manifest keeping the intro's animations.
- **The preview** (`menu/NewGame.cpp`): the sheet's portrait slot is a live 3D preview of the character the picker is
  on, in place of the fixed portrait. The chosen model is loaded under the intro manifest (the same override as the
  game's, so a chosen appearance shows there too) with `SMF_LOAD_ANIMATIONS` - every animation loads with the model,
  synchronously, so the pose needs no deferred path. It is parented onto a root of its own and never attached to the
  game's scene (`UpdateSceneModels` leaves it alone); its own camera and lights render it offscreen to a texture each
  frame (the water reflections' sequence), and `DrawHudQuad` blits that into the slot, alpha-composited over the
  sheet's art. The pose held is the player's neutral stand (event 1000, the pack's `interactive_intro_s1` - a
  walk-then-stand). The camera frames once, on the first frame, so a walking character would drift out of the slot;
  the preview holds the animation's still frame instead - 3s in, past the walk and before the head turns - for a
  static stand, arms at the sides, head in line with the hips, facing east. The camera stands east of it, so the face
  is in view, raised above the character's middle and tipped down to look back at it - a portrait taken at or above
  eye level - and the model is yawed about 35 degrees for a three-quarter view. The sign-on wait (event 1002) is
  static too but holds the turn's end pose, head twisted over the shoulder. The camera's side and rise, the model's
  yaw, the held frame and the light's turn and tilt are tunable constants at the top of the block, for the eye.
  Cycling the pick reloads the preview; where it is not there (no texture, a failed load) the fixed portrait stands
  in.
- **The override** (`render/SceneModelSetup.cpp` `LoadKfmFile`): for the player's scene manifests (the list in
  `PlayerAppearance.cpp`), the manifest's model path and root are replaced with the chosen character's before the
  nif loads. The root goes with it: `LoadAnimations` resolves the root by name and loads nothing without it. Where
  the manifest names its skeleton differently from the character's - the governor's hall's `RankPC_Bip02` against the
  character's `Bip01` - the manifest's own root is kept (`SceneModel::m_spNativeModelRoot`), handed to its animations
  (`SceneModelAnimation::m_spSkeletonRoot`), and `FindTargets` retries a bone the character's model lacks under the
  character's root name (a prefix swap, then one ignoring case for the odd spelling: the hall's `Forearm`, the
  character's `ForeArm`); it fires only where a bind would otherwise fail, so a scene that binds is unchanged
  (2026-12-29). A chosen character's texture (the table's `texture`, NULL for most) is drawn over the loaded model's
  own with `ReplaceTexture` - inline after the nif loads, or in `OnBackgroundLoaded` for the background-loaded player
  manifests (the leader and shipwright scenes), where the root is not up at override time (2026-12-30).
- **The town-rig exception** (2026-12-30; the bartender and the traveller 2027-01-01): the bartender's
   (`bart_p`), the traveller's (`myster_stran_1`), the barmaid's and the six daughters' .nif are town rigs, not the
   player's - different bone rest poses, and most a bone shorter up the spine (no `Bip01 Spine3`: the traveller's,
   the barmaid's and the daughters' lack it - the proxy supplies it where it is missing - the bartender's has it) -
   so the player scenes'
   animations, made for the player's rig, contort their faces instead of posing them (the signup preview showed it:
   the barmaid's tongue out, the daughters' faces twisted). They are drawn at their rest pose under the player scene
   manifests instead: `PlayerAppearanceInfo::townRig` sets `SceneModel::m_bSkipSceneAnimations`, which skips
   `LoadAnimations` (the foreground and the background paths) and makes `GetAnimation` return NULL, so nothing poses
   them. The candidates and the created character are unaffected - their rigs are the player's.
- **The bartender's legs** (2027-01-01): `bart_p.nif` is a bust - the tavern keeps him behind the bar, so its
   body mesh stops at the thighs (every leg bone is there, but no vertex is weighted to a Calf, a Foot or a Toe;
   the other bartender rigs, `bartender.nif` and `intro_bartender.nif`, are the same bust). Drawn full-body as a
   player the cut shows, so `PlayerAppearanceInfo::pegLegs` sets `SceneModel::m_bPegLegs` and `AttachPegLegs`
   rebuilds the lower half at load - both paths, inline and `OnBackgroundLoaded` - riding the leg's animation like
   any bone child. The upper legs are Henry Morgan's thighs grafted onto each Thigh bone (`MakeMorganThigh`, from
   the cache `BuildMorganThighGraft` lifts out of `henry_morgan.nif` on the main thread): rigid shapes in Morgan's
   bone-local space wearing his texture and UVs - the two rigs' leg bones are near-identical in orientation and
   scale, so it needs no skinning. Below the knee a dark-grey ball joint sits on the Calf bone's origin
   (`MakePegBall`; on the pivot, so a bending knee cannot open it) and a tapered wooden dowel runs to the ankle
   (`MakePegTube`, top capped, its top ring inside the ball on that same pivot). His body material's black ambient
   is lifted to its diffuse (`BrightenZeroAmbientMaterials`) so the bust does not draw black under the day light.
- **The duel choreography** (2026-12-31): in a duel a town rig carries the keyframes' motion onto its body rather
   than swapping the rig. Each retargeted bone carries K = rigRest * srcRest^-1 (`SceneModel::SetupRetarget`), the
   source-local recovered as kInv * local - the rig's own rest folds out and the choreography lands; the neck, head
   and jaw hold at their rest (`m_bHoldHeadAtRest`), or keyframes made for the player's taller spine contort the
   face. Two things the retarget alone cannot carry, both field-visible: the lunge - "Bip01 Spine3", the bone the
   rig lacks, that the thrust leans the torso into - comes back as a boneless proxy under Spine2, at identity, so
   the channel lands as a delta over the rig's rest and the upper chain inherits it (`AttachSpine3Proxy`); and the
   rig has no `sword_dummy`, so the sword gets no channel - its placement is read off pc.nif and a proxy of that
   name hangs at the hand, driven by the raw keys (`DuelSetup.cpp`). The retarget still leaves the hand's world
   orientation the rig's rest-aligned version of the source's, which angled the blade at the floor at contact
   (field test 10): each frame the hand's world orientation is set to the source rig's hand's
   (`SceneModel::ApplyHandFix`), the wrist absorbing the difference (~50-65 degrees at contact).
- **The duels** (`duel/Duel.cpp` `LoadDuelStage`): a chosen appearance fights as that character - the character's
  own manifest for the stage where the packs hold one, else the pc's duel manifest, overridden at load. The armour
  stops applying: one look per character. The career and retirement replays read `g_strBuffer` after
  `LoadDuelStage`, so they fight as the character too.
- **The dressing guard** (`DressPlayerModel`): a model without `PC_rank:0` keeps its own look - the rank outfits
  and hats are the created character's. `DressPlayerInRags` is name-based and needs no guard (the spike proved it).

## What is not done, and why

- **Scene coverage.** The override list (`PlayerAppearance.cpp`) now covers the intro, the tavern, the governor's
  hall, the shipwright, the land battle, the landing party, the governor's-hall ball, the town's leader scenes and
  the cutscenes (the marooning, the jail, the hidden treasure, the sneak, the plunder's player figure, the lost city
  and the lost relatives), besides the duels. A scene not on the list draws its own model; the mechanism does not
  change, only the list, as each is verified on the tablet.
- **Proportions.** Borrowed animations are authored for the pc's bone lengths; a candidate with different
  proportions can sink or float its feet, per (candidate, scene). The duel stages checked out; the borrowed scenes
  are confirmed (2027-01-02).
- **The pad.** On the sheet, Left/Right cycle the appearance (the d-pad stays with the cursor list); at the intro's
  tables the d-pad stays with the captains (`IntroTableRegion`). The sheet's pad legend does not name the arrows
  yet; whether it should was the user's call, closed 2027-01-02.
- **The romancables.** The barmaid and six governors' daughters are in the pool now (2026-12-30), drawn by the
  mechanism above with their nation textures. What remains is the romance around them - choosing a daughter's look as
  a skin per beauty level, and the "Governor's daughter" relationship on the creation sheet - the next phase; the
  `pc_lost_daughter_*` and `pc_lost_rel_*` manifests already exist, so the story hooks are what is missing, not the
  drawing.
- **The look of the row and the preview.** The name between the arrows shrinks to fit (the signup font, smaller for
  the longest names); whether the row reads well above the portrait, and what the name should say ("yerself"
  included), is resolved (2027-01-02). The preview's framing, light, pose and the character's facing are likewise
  settled: the constants at the top of the block in `menu/NewGame.cpp` (`s_signupPreviewFov`,
  `s_signupPreviewFit`, `s_signupPreviewCameraSide`, `s_signupPreviewCameraRise`, `s_signupPreviewModelYaw`,
  `s_signupPreviewAnimation`, `s_signupPreviewHoldMs`, `s_signupPreviewLightTurn`, `s_signupPreviewLightTilt`)
  are where they are tuned.
- **The governor's T-pose - root-caused and remapped (2026-12-29); verified on the tablet (2027-01-02).** The chosen character
  stood frozen in its bind pose in the governor's hall (the duels and the tavern check out). The packs prove the
  cause: `pc_govm.nif` carries a renamed skeleton - all 44 of its bones are `RankPC_Bip02 ...`, root `RankPC_Bip02` -
  and its 52 `pc_govm_*.kf` animations name only `RankPC_*` bones, none `Bip01`. The override was never the problem:
  the character's model loads and the overridden root resolves; the bind is what failed - `FindTargets` looked for
  `RankPC_Bip02` bones the character's model does not have, every target came back NULL, and the character stood in
  its bind pose. The tavern never showed it because `tav_player_character.nif` is standard `Bip01`. The remap (above)
  fixes the binds where they fail and nowhere else. The governor's hall is the only overridden scene with a
  differently-named skeleton; the land battle's manifest root is `master_dummy`, but its bones are `Bip01`-named and
  bind as before - worth a tablet check while you are there.
- **The victory scene's missing model.** Not yet identified; it appears only with a chosen appearance.