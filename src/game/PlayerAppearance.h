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
    PA_FemaleGuard,  // cpt_grd_f
    PA_FirstMate,
    PA_COUNT
};

struct PlayerAppearanceInfo {
    const char* name;  // what the intro's tables call them
    const char* base;  // the model's name without its extension: the .nif's and the duel manifests' stem
    const char* root;  // the model's animation root node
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

#endif  // PLAYER_APPEARANCE_H