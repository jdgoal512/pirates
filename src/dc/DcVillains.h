#pragma once
// Director's Cut: the evil foreigner pools (DC_VillainPools). Port of the 2004 exe patch's 'evil_pool' and 'mz_pool'
// sections (patch_venice_tables.py): the villain with information about a lost relative (Raymondo's slot) is one of
// a pool of evil foreigners, a different one for each map piece; each kidnapper is one of the Colonel Mendoza
// variants. The identity is kept as pool index + 1 in the villain's mission (Mission::issuingCity, unused by villain
// missions, saved); 0 = spawned without the pools (Raymondo: the 2026-11-23 formula, a kidnapper: Mendoza).
// The game's one set of Raymondo / Mendoza names, models and portraits follows the villain in focus: the living
// Raymondo-slot villain (else the next pick), and the kidnapper of the dialog, battle or tavern under way (else the
// one nearest the player's ship).

#include "core/String.h"
#include "game/GameGlobals.h"

#ifdef PIRATES_DC
struct DcVillain {
    const char* name;
    const char* noun;          // the nationality noun: 'The Evil <noun>: <name>'
    int skin;                  // evil_foreigner_sNN (duel and scene models), evilForeignerNN_128.dds (portrait)
    int nation;
    int shipType;
    const char* shipTypeName;  // as the travel line names it
};

// Re-pick the villains in focus: Raymondo's slot = the living one, else the next pick; the kidnapper = the one
// nearest the player's ship (2004: ev_ref and mz_ref on the monthly tick).
void DcRefreshVillains();
// The villain of this mission (Raymondo's slot or a kidnapper) is the one in focus.
void DcFocusVillainMission(int missionIndex);
// The villain on this ship, if any, is the one in focus.
void DcFocusVillainShip(int shipIndex);
// A new kidnapper's identity, put in focus: at random, one not already sailing.
void DcPickKidnapper();
// The villain in focus for V_Raymondo / V_Mendoza; NULL while the pools are off and for any other villain.
const DcVillain* DcLiveVillain(int villain);
// A new villain's home-port nation and ship type: those of the one in focus, else the vanilla ones.
int DcVillainHomeNation(int villain, int vanillaNation);
int DcVillainShipType(int villain, int vanillaType);
// The new villain's mission keeps the identity in focus; his ship sails under its nation.
void DcVillainSpawned(int villain, int missionIndex);
// The kidnapper holding this town's daughter (every kidnapper is checked; vanilla checked the first); -1 if none.
int DcFindKidnapperMission(int cityIndex);

// The villain in focus's files, over the vanilla ones (nothing for other villains or while off).
void DcVillainDuelModel(int villain, String* name);
void DcVillainSceneModel(int villain, String* fileName);
void DcVillainPortrait(int villain, char* path);
// His lines in the spawn dialogs; false while off (the vanilla line is used).
bool DcAppendVillainIntro(int villain);
bool DcAppendVillainTravel(int villain, int city);

// The name of the villain of this mission, for the labels that name several at once.
const NameRecord& DcEvilName(int villain, int missionIndex);
// The capture log's arg2: the identity of the mission's villain (0 while off or for other villains).
int DcVillainLogId(int missionIndex);
// The captured villain's name for that log entry; NULL for the vanilla text.
const NameRecord* DcCapturedVillainName(int missionType, int logId);
#endif
