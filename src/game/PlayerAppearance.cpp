#include "game/PlayerAppearance.h"

#include <string.h>

#include "core/AssetIndex.h"

// The candidates (user, 2026-12-25): the ten named duel villains, the female guard and the first mate. Every one
// of them carries the duel family's full 156-code manifest set, and its own .nif and per-stage manifests (all but
// the champion's crate) are in the packs. The pool can grow by adding rows here and in the scene list below.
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
    {"the female guard", "cpt_grd_f", "Bip01"},
    {"the first mate", "firstmate", "Bip01"},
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
// chosen character's model is drawn under them instead of the player's (SceneModel::LoadKfmFile). The rest of the
// player's scenes (the sneak, the marooning, the jail, the hidden treasure, the lost city, the plunder, the
// landing party's extras, ...) join this list the same way as they are verified on the tablet.
static const char* s_playerSceneManifests[] = {
    "intro_player_character.kfm",
    "tav_player_character.kfm",
    "pc_govm.kfm",
    "shipw_pc.kfm",
    "land_battle_pc.kfm",
    "MainCharTest.kfm",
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