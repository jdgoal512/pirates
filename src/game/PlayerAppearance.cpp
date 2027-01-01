#include "game/PlayerAppearance.h"

#include <string.h>

#include "core/AssetIndex.h"

// The candidates (user, 2026-12-25): the ten named duel villains, the French guard and the first mate. Every one
// of them carries the duel family's full 156-code manifest set, and its own .nif and per-stage manifests (all but
// the champion's crate) are in the packs. The bartender (the pirate haven's rig, bart_p), the mysterious traveller
// (the tavern's foreigner, myster_stran_1 of the five variants the cities draw) and -- 2026-12-30 -- the barmaid
// and the governors' daughters have no duel manifests: a duel with one of them drawn falls back to the player's
// manifests, which this appearance overrides. The two men sit ahead of the women (user, 2027-01-01). The pool can
// grow by adding rows here and in the scene list below.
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
    {"the bartender", "bart_p", "Bip01", NULL, true, true},  // town rig; peg legs (his mesh is a bust: SceneModel::AttachPegLegs)
    {"the mysterious traveler", "myster_stran_1", "Bip01", NULL, true},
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
    // of the prize), the lost city, the lost relatives, and the daughter he rescued (one family, six looks).
    // Each keeps its event codes; the chosen character's model binds to them by name, the pc_Bip01-rooted ones
    // under the remap (SceneModel::LoadKfmFile).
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
    "pc_lost_daughter_plain_1.kfm",
    "pc_lost_daughter_plain_2.kfm",
    "pc_lost_daughter_attractive_1.kfm",
    "pc_lost_daughter_attractive_2.kfm",
    "pc_lost_daughter_beautiful_1.kfm",
    "pc_lost_daughter_beautiful_2.kfm",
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

// The scene manifests a town appearance plays retargeted (PlayerAppearanceTownRigRetargets), grouped by scene; the
// duels are matched by prefix instead (PlayerAppearanceIsDuelManifest). Every manifest here names its own model, so
// the retarget has its source skeleton.
static const char* s_townRigRetargets[] = {
    "pc_govm.kfm",               // the governor's hall; the leader, the captain and the wedding reuse it
    "tav_player_character.kfm",  // the tavern
    "Player_Character.kfm",      // the ball, the 3/4 figure
    "Player_Character_4-4.kfm",  // the ball, the 4/4 figure
    "nat_village_pc.kfm",        // the village chief
    "mission_pc.kfm",            // the abbot
    "merchant_pc.kfm",           // the merchant
    "shipw_pc.kfm",              // the shipwright
    "maroon_pc.kfm",             // marooned
    "jailed_pc.kfm",             // jailed
    "pc_hid_treas.kfm",          // digging the hidden treasure
    "pc_sneak_base.kfm",         // sneaking the town
    "pc_sneak_rags.kfm",         // sneaking it in rags, on the way out of the jail
    "rec_spec_pc.kfm",           // the plunder: the specialist, the surrender, the dividing of the prize
    "pc_surrender.kfm",
    "div_plndr_pc.kfm",
    "pc_lost_city.kfm",          // the lost city
    "pc_lost_rel_sis.kfm",       // the lost relatives
    "lost_PC_men.kfm",
    "pc_lost_rel_aunt.kfm",
    // The found daughter's cutscene: one family, six looks (the beauty and the variant), all naming the shared
    // pc_reward_seq.nif under pc_Bip01 and playing the lost relatives' s1-s6 sequence.
    "pc_lost_daughter_plain_1.kfm",
    "pc_lost_daughter_plain_2.kfm",
    "pc_lost_daughter_attractive_1.kfm",
    "pc_lost_daughter_attractive_2.kfm",
    "pc_lost_daughter_beautiful_1.kfm",
    "pc_lost_daughter_beautiful_2.kfm",
};

// A town appearance plays these scenes retargeted over its rest, head held: the duels (the choreography), the
// governor's hall and the town's other meetings and the shipwright (the conversations), the tavern and the ball (the
// dance figures), and the cutscenes. The keyframes name their bones two ways: the standard Bip01 (most of them, the
// duels' included), which the rig's bones match by name, and a scene root of their own -- the hall's RankPC_Bip02,
// the monastery's PC_Bip01, the reward sequences' and the lost men's pc_Bip01 -- which the animation retries under
// the rig's Bip01 (SceneModel::FindRemappedNode).
bool PlayerAppearanceTownRigRetargets(const char* kfmPath) {
    if (kfmPath == NULL) {
        return false;
    }
    if (PlayerAppearanceIsDuelManifest(kfmPath)) {
        return true;
    }
    for (unsigned int i = 0; i < sizeof(s_townRigRetargets) / sizeof(s_townRigRetargets[0]); ++i) {
        if (_stricmp(kfmPath, s_townRigRetargets[i]) == 0) {
            return true;
        }
    }
    return false;
}