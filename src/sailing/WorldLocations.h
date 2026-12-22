#ifndef SAILING_WORLDLOCATIONS_H
#define SAILING_WORLDLOCATIONS_H

#include "game/GameTypes.h"
#include "sailing/WorldClock.h"

class SceneModel;

// g_landmarkModels: by map feature (eMapFeature) where the feature has a model, and these (named after their files).
enum eLandmarkModel {
    LANDMARK_MODEL_INDIAN_VILLAGE = 1,     // native_town.nif
    LANDMARK_MODEL_MISSION = 2,            // mission.nif
    LANDMARK_MODEL_PIRATE_HAVEN = 3,       // pirate_hideout_iconic.nif
    // The treasure-quest sites, by eMapQuestType: LANDMARK_MODEL_QUEST_SITES + the quest.
    LANDMARK_MODEL_QUEST_SITES = 4,
    LANDMARK_MODEL_TREASURE = 4,           // treasure_locale.kfm
    LANDMARK_MODEL_HOSTAGE = 5,            // hostage_locale.nif
    LANDMARK_MODEL_MONOLITH = 6,           // monolith.nif
    LANDMARK_MODEL_LAND_BATTLE_TOWN = 7,   // landbat_town_uv.nif
    LANDMARK_MODEL_DOLPHIN_SPLASH = 12,    // fx_dolphin_splash.nif
    LANDMARK_MODEL_SKULL_ROCK = 16,        // lm_skull_rock.nif
    LANDMARK_MODEL_PROJECTED = 17,         // projected.nif
    LANDMARK_MODEL_REEF_STRAIGHT = 21,     // reef_anim_STRAIGHT.nif
    LANDMARK_MODEL_HANGING_SKELETON = 28,  // lm_skel_hng.nif, drawn with the dead trees
    LANDMARK_MODEL_REEF_CURVE = 29,        // reef_anim_CURVE1.nif
    LANDMARK_MODEL_SHIPWRECK = 30,         // ship_wreck_1.nif, drawn on some reefs
};

// The places of the world map: their models, and the new game's world (the map data, the cities' positions and the
// minor places generated around them).

// The places' models: the landmarks (g_landmarkModels), the towns of each nation (g_cityModels), the fort corner, the
// town flag and the nations' flag models (g_flagModels). Loaded in the background with the effect models.
void LoadLocationModels();
// The new game's world. Resets the map data (read from piratemap*.dta, or made from the landscape and written out
// when those are missing), the cities, the map quests, the old event log and the game flags. Unless loaded is set:
// places the fixed cities and those of the era, generates the minor places (havens, villages, missions,
// settlements) around them, marks a random settlement and mission, and scatters the map's features. Then the flag
// models' clones and the ship models' crew, gunport and cannon nodes (all hidden).
void InitializeWorld(bool loaded);
#ifdef PIRATES_BUGFIX
// Puts the named landmarks back in a world that has none and no temples (a world whose feature pass never ran):
// ChooseMapQuestSite can never site a buried-treasure map in one and retries forever. The generation pass's
// landmark test, on the world's own maps; the temples are not restored (they level the ground where they stand,
// and the original's worlds had none). Does nothing when the world has a landmark or a temple already.
void RepairMissingLandmarks();
#endif

// Flags one random settlement (CF_SpecialStranger) / Jesuit mission (CF_SpecialAbbot) of the shuffled cities: one of
// a random European nation if there is one, else any, else the first city with a port.
void MarkRandomSettlement();
void MarkRandomMission();
// The name at index in the list (g_locationNames, 20 a list; the list is a city type), or the next one not taken yet,
// marked taken (g_locationNamesUsed); with all twenty taken, the one at index.
NameRecord* TakeLocationName(int list, int index);

// The nations' flag models (Flag_Sp.nif .. Flag_Pi.nif, by nation up to NAT_Pirate), and a clone of each under the
// interface root.
extern SceneModel* g_flagModels[NAT_Pirate + 1];
extern SceneModel* g_flagModelClones[NAT_Pirate + 1];

#endif
