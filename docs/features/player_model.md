# The player's character model: choosing who you are

Status: implemented behind `PIRATES_DC`, 2026-12-25. Shortlist and direction from the user (2026-12-25): the ten
named duel villains, the French guard (`cpt_grd_f`, a nationality suffix as the other guards' carry, `Duel.cpp`) and
the first mate, with animations borrowed everywhere; the romancable characters are a later phase. The spike that
validated the mechanism (Blackbeard as the duel fighter, commits `d1bbe962` + revert `581af39e`) checked out on the
tablet: proportions fine, no T-poses.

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
  animation root), and the duel-manifest resolution (the candidates' fountain and tavern manifests drop the pc's
  "01"; the champion's crate has none of theirs).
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
  (2026-12-29).
- **The duels** (`duel/Duel.cpp` `LoadDuelStage`): a chosen appearance fights as that character - the character's
  own manifest for the stage where the packs hold one, else the pc's duel manifest, overridden at load. The armour
  stops applying: one look per character. The career and retirement replays read `g_strBuffer` after
  `LoadDuelStage`, so they fight as the character too.
- **The dressing guard** (`DressPlayerModel`): a model without `PC_rank:0` keeps its own look - the rank outfits
  and hats are the created character's. `DressPlayerInRags` is name-based and needs no guard (the spike proved it).

## What is not done, and why

- **The rest of the scenes.** The override list covers the intro, the tavern, the governor's hall, the shipwright,
  the land battle, the landing party and the duels. The sneak, the marooning, the jail, the hidden treasure, the
  lost city, the plunder and the rest join the list in `PlayerAppearance.cpp` the same way, as each is verified on
  the tablet - the mechanism does not change, only the list.
- **Proportions.** Borrowed animations are authored for the pc's bone lengths; a candidate with different
  proportions can sink or float its feet, per (candidate, scene). The duel stages checked out; the borrowed scenes
  need the user's eyes.
- **The pad.** On the sheet, Left/Right cycle the appearance (the d-pad stays with the cursor list); at the intro's
  tables the d-pad stays with the captains (`IntroTableRegion`). The sheet's pad legend does not name the arrows
  yet; whether it should is the user's call.
- **The romancables.** The later phase, same mechanism: `pc_lost_daughter_*` and `pc_lost_rel_*` manifests exist;
  what they need is the scene coverage and the story hooks, not new machinery.
- **The look of the row and the preview.** The name between the arrows shrinks to fit (the signup font, smaller for
  the longest names); whether the row reads well above the portrait, and what the name should say ("yerself"
  included), is the user's call after the tablet check. The preview's framing, light, pose and the character's facing
  are likewise the user's eyes: the constants at the top of the block in `menu/NewGame.cpp` (`s_signupPreviewFov`,
  `s_signupPreviewFit`, `s_signupPreviewCameraSide`, `s_signupPreviewCameraRise`, `s_signupPreviewModelYaw`,
  `s_signupPreviewAnimation`, `s_signupPreviewHoldMs`, `s_signupPreviewLightTurn`, `s_signupPreviewLightTilt`)
  are where they are tuned.
- **The governor's T-pose - root-caused and remapped (2026-12-29), pending the tablet's eyes.** The chosen character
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