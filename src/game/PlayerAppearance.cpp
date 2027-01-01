#include "game/PlayerAppearance.h"

#include <string.h>

#include "core/AssetIndex.h"

// The candidates (user, 2026-12-25): the ten named duel villains, the French guard and the first mate. Every one
// of them carries the duel family's full 156-code manifest set, and its own .nif and per-stage manifests (all but
// the champion's crate) are in the packs. The barmaid and the governors' daughters (2026-12-30) have no duel
// manifests: a duel with one of them drawn falls back to the player's manifests, which this appearance overrides.
// The pool can grow by adding rows here and in the scene list below.
const PlayerAppearanceInfo g_playerAppearanceInfos[PA_COUNT] = {
    {"yerself", "", "Bip01"},
    {"Blackbeard", "blackbeard", "Bip01"},
    {"Bart Roberts", "bart_roberts", "Bip01"},
    {"Captain Kidd", "william_kidd", "Bip01"},
    {"Jean Lafitte", "jean_lafitte", "Bip01"},
    {"Stede Bonnet", "stede_bonnet", "Bip01"},
    {"Lolonnais", "lolonnais", "Bip01"},
    {"Roc Brasiliano", "roc_brasiliano", "Bip01"},
    {"Jack Rackham", "jack_rackham", "Bip01"},
    {"Henry Morgan", "henry_morgan", "Bip01"},
    {"Montalban", "uber_villain", "Bip01"},
    {"the French guard", "cpt_grd_f", "Bip01"},
    {"the first mate", "firstmate", "Bip01"},
    {"the barmaid", "barmaid", "Bip01", NULL, true},
    {"a plain Spanish daughter", "daug_pln_thin_face", "Bip01", "daug_plain_s1.dds", true},
    {"a plain French daughter", "daug_pln_wide_face", "Bip01", "daug_plain_f1.dds", true},
    {"an attractive English daughter", "daug_attr_thin_face", "Bip01", "daug_attr_e1.dds", true},
    {"an attractive Dutch daughter", "daug_attr_wide_face", "Bip01", "daug_attr_d2.dds", true},
    {"a beautiful Spanish daughter", "daug_beau_thin_face", "Bip01", "daug_beau_s1.dds", true},
    {"a beautiful English daughter", "daug_beau_wide_face", "Bip01", "daug_beau_e2.dds", true},
};

int PlayerAppearanceValidate(int appearance) {
    if (appearance < 0 || appearance >= PA_COUNT) {
        return PA_YourCharacter;
    }
    return appearance;
}

bool PlayerAppearanceDuelManifest(int appearance, const char* stage, String* path) {
    if (appearance <= PA_YourCharacter || appearance >= PA_COUNT) {
        return false;
    }
    const char* suffix = stage;
    if (_stricmp(stage, "fountain01") == 0) {
        suffix = "fountain";
    } else if (_stricmp(stage, "tavern01") == 0) {
        suffix = "tavern";
    }
    path->Format("%s_%s.kfm", g_playerAppearanceInfos[appearance].base, suffix);
    return AssetExists(path->m_chars);
}

// The player's scene manifests. The scene keeps its own event codes and animations; with an appearance chosen, the
// chosen character's model is drawn under them instead of the player's (SceneModel::LoadKfmFile). The player's
// scenes join this list as they are verified on the tablet; a scene not listed draws its own model.
static const char* s_playerSceneManifests[] = {
    "intro_player_character.kfm",
    "tav_player_character.kfm",
    "pc_govm.kfm",
    "shipw_pc.kfm",
    "land_battle_pc.kfm",
    "MainCharTest.kfm",
    // The governor's hall's ball: the player dances the 3/4 and 4/4 figures. Both manifests name the base
    // Player_Character.nif under Bip01, so the chosen character's model binds by name and needs no remap;
    // DressPlayerModel's rank outfits do not apply (the model has no PC_rank node), one look per character.
    "Player_Character.kfm",
    "Player_Character_4-4.kfm",
    // The town's leader scenes: the player meets the village chief, the abbot or the merchant (the mayor's is
    // pc_govm, above). The leader is a manifest of its own; these are the player's.
    "nat_village_pc.kfm",
    "mission_pc.kfm",
    "merchant_pc.kfm",
    // The cutscenes elsewhere in the game: marooned, jailed, digging the hidden treasure, sneaking the town (in
    // rags on the way out of the jail), the plunder's player figure (the specialist, the surrender, the dividing
    // of the prize), the lost city, and the lost relatives. Each keeps its event codes; the chosen character's
    // model binds to them by name, the pc_Bip01-rooted ones under the remap (SceneModel::LoadKfmFile).
    "maroon_pc.kfm",
    "jailed_pc.kfm",
    "pc_hid_treas.kfm",
    "pc_sneak_base.kfm",
    "pc_sneak_rags.kfm",
    "rec_spec_pc.kfm",
    "pc_surrender.kfm",
    "div_plndr_pc.kfm",
    "pc_lost_city.kfm",
    "pc_lost_rel_sis.kfm",
    "lost_PC_men.kfm",
    "pc_lost_rel_aunt.kfm",
    // The duels: a candidate with a manifest of its own for the stage is used as-is; the rest fall back to the
    // player's, overridden here (the armour stops applying: one look per character).
    "pc_duel_deck01.kfm",
    "pc_duel_deck02.kfm",
    "pc_duel_deck03.kfm",
    "pc_duel_fountain01.kfm",
    "pc_duel_tavern01.kfm",
    "pc_duel_ramparts.kfm",
    "pc_duel_ramparts_uber_villain.kfm",
    "pc_duel_top10_crate.kfm",
};

bool PlayerAppearanceIsSceneManifest(const char* kfmPath) {
    for (unsigned int i = 0; i < sizeof(s_playerSceneManifests) / sizeof(s_playerSceneManifests[0]); ++i) {
        if (_stricmp(kfmPath, s_playerSceneManifests[i]) == 0) {
            return true;
        }
    }
    return false;
}

bool PlayerAppearanceIsDuelManifest(const char* kfmPath) {
    if (kfmPath == NULL) {
        return false;
    }
    // The player's duel manifests are named "pc_duel_*"; a town appearance drawn under one (it has no duel manifest of
    // its own) plays the duel's choreography on its body with its neck, head and jaw held at rest.
    return _strnicmp(kfmPath, "pc_duel_", 8) == 0;
}

bool PlayerAppearanceTownRigRetargets(const char* kfmPath) {
    if (kfmPath == NULL) {
        return false;
    }
    // The duels (the choreography), the governor's hall (the conversation's gestures; the leader, the captain and the
    // wedding scenes reuse "pc_govm.kfm"), the tavern and the ball (the 3/4 and 4/4 figures), and the town's other
    // leader meetings (the village chief, the abbot, the merchant): a town appearance plays these retargeted over its
    // rest, head held. The tavern, the ball and the chief's and the merchant's manifests name standard Bip01
    // skeletons, so their bone lookup is the duel's; the hall's and the monastery's are the remapped one (the scene
    // root's RankPC_Bip02, PC_Bip01 against the rig's Bip01).
    return PlayerAppearanceIsDuelManifest(kfmPath) || _stricmp(kfmPath, "pc_govm.kfm") == 0
        || _stricmp(kfmPath, "tav_player_character.kfm") == 0
        || _stricmp(kfmPath, "Player_Character.kfm") == 0
        || _stricmp(kfmPath, "Player_Character_4-4.kfm") == 0
        || _stricmp(kfmPath, "nat_village_pc.kfm") == 0
        || _stricmp(kfmPath, "mission_pc.kfm") == 0
        || _stricmp(kfmPath, "merchant_pc.kfm") == 0;
}