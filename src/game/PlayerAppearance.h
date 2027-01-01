// The character models the player can choose to be (docs/features/player_model.md).
//
// The player is not one model: every scene has its own (.kfm manifest + .nif) with its own event codes. A chosen
// appearance keeps the scene's manifest - its event codes and animations - and draws the chosen character's model
// under them instead of the player's. That works because animations bind bones by name and every character in the
// game shares the Biped skeleton (SceneModelAnimation::FindTargets skips a bone a model lacks); the bones a model
// does not have (a face, sleeves, a beard) simply do not animate. Where a character has manifests of its own (the
// duels), those are used as-is.

#ifndef PLAYER_APPEARANCE_H
#define PLAYER_APPEARANCE_H

#include "core/String.h"

enum ePlayerAppearance {
    PA_YourCharacter = 0,  // the character the player created: no override anywhere
    PA_Blackbeard,
    PA_BartRoberts,
    PA_WilliamKidd,
    PA_JeanLafitte,
    PA_StedeBonnet,
    PA_Lolonnais,
    PA_RocBrasiliano,
    PA_JackRackham,
    PA_HenryMorgan,
    PA_UberVillain,  // Montalban
    PA_FrenchGuard,  // cpt_grd_f
    PA_FirstMate,
    // The bartender and the mysterious traveller (the tavern's foreigner, the first of the city's five variants),
    // then the barmaid and the governors' daughters (2026-12-30): a daughter's look is baked into her .nif (one per
    // look x face); her nation rides the texture below. None of them has duel manifests of its own. The two men sit
    // ahead of the women (user, 2027-01-01), which moves the barmaid's and the daughters' characterId values by two
    // -- the wire's NET_PROTO_VERSION moved with it.
    PA_Bartender,
    PA_MysteriousTraveler,
    PA_Barmaid,
    PA_PlainSpanishDaughter,
    PA_PlainFrenchDaughter,
    PA_AttractiveEnglishDaughter,
    PA_AttractiveDutchDaughter,
    PA_BeautifulSpanishDaughter,
    PA_BeautifulEnglishDaughter,
    PA_COUNT
};

struct PlayerAppearanceInfo {
    const char* name;  // what the intro's tables call them
    const char* base;  // the model's name without its extension: the .nif's and the duel manifests' stem
    const char* root;  // the model's animation root node
    // The texture drawn over the model's own, by whole-name replace (SceneModel::LoadKfmFile): NULL keeps the .nif's
    // textures. A daughter's nation is a texture (daug_<look>_<nation><variant>.dds); the barmaid and the candidates
    // keep theirs. Rows that predate this field leave it NULL by aggregate init.
    const char* texture;
    // True for the town characters (the bartender, the mysterious traveller, the barmaid, the governors' daughters):
    // their .nif is a town rig, not the player's -- different bone rest poses, and most a bone shorter up the spine
    // (no "Bip01 Spine3": the traveller's, the barmaid's and the daughters' lack it, the bartender's has it; the
    // proxy supplies it where it is missing, AttachSpine3Proxy) -- so the player scenes' animations, made for the
    // player's rig, contort their faces instead of posing them. Scenes that do not retarget draw one of these at its
    // rest pose and load no animation for it (SceneModel::m_bSkipSceneAnimations); the duels, the town's meetings,
    // the shipwright, the tavern, the ball and the cutscenes play it retargeted over its rest instead
    // (PlayerAppearanceTownRigRetargets).
    // Rows that predate this field leave it false by aggregate init.
    bool townRig;
    // True for the bartender: his .nif is a bust -- the tavern keeps him behind the bar, so its body mesh stops at
    // the thighs (every leg bone is there, but no vertex is weighted to a Calf, a Foot or a Toe). Drawn full-body as
    // a player, the cut shows, so wooden peg legs are attached to his Calf bones at load (SceneModel::AttachPegLegs).
    // Rows that predate this field leave it false by aggregate init.
    bool pegLegs;
};

extern const PlayerAppearanceInfo g_playerAppearanceInfos[PA_COUNT];

// The appearance clamped into range: the pick lives in PlayerData's reserved space, and a save of the old format
// holds whatever the byte was.
int PlayerAppearanceValidate(int appearance);

// The chosen character's own .kfm for a duel stage, if the packs hold one. stage is the player's stage name
// ("deck01" .. "top10_crate"); the candidates' fountain and tavern manifests drop the player's "01". False for
// the created character and for stages a candidate has no manifest for (the champion's crate).
bool PlayerAppearanceDuelManifest(int appearance, const char* stage, String* path);

// True for the player's scene manifests: with an appearance chosen, the scene plays its animations on the chosen
// character's model instead of the player's (SceneModel::LoadKfmFile). The duels' player manifests are among them:
// a candidate without a manifest for a stage falls back to the player's, overridden here.
bool PlayerAppearanceIsSceneManifest(const char* kfmPath);

// True for the player's duel manifests ("pc_duel_*"): a town appearance drawn under one plays the duel's choreography
// on its body with its neck, head and jaw held at their rest pose (SceneModel::m_bHoldHeadAtRest), so the face is not
// contorted by keyframes made for the player's taller spine.
bool PlayerAppearanceIsDuelManifest(const char* kfmPath);

// True for the manifests where a town appearance plays the manifest's animations on its body -- retargeted over its
// rest (SceneModel::m_bRetargetAtRest) with the neck, head and jaw held -- instead of drawing at its rest pose: the
// duels (the choreography), the governor's hall ("pc_govm.kfm", the conversation's gestures; the leader, the captain
// and the wedding scenes reuse that manifest), the tavern ("tav_player_character.kfm") and the ball (the 3/4 and 4/4
// figures). The others (the intro, the shipwreck, the land battle, MainCharTest, the cutscenes) keep the rest-pose
// draw (SceneModel::m_bSkipSceneAnimations).
bool PlayerAppearanceTownRigRetargets(const char* kfmPath);

#endif  // PLAYER_APPEARANCE_H