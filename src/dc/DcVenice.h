#pragma once
// Director's Cut: Venice as the eighth owner (DC_Venice) and the large towns of the Pirates, Indians and Jesuits
// (DC_AllOwners). Port of the 2004 exe patches patch_venice.py / patch_venice_tables.py.

#include "game/GameGlobals.h"

class SceneModel;
class NiNode;

// A nation's letter from one of the scene-file tables: "sefd" (towns, daughters, mayors), "sefdp" (staff) or "SEFD"
// (the player's uniform). The original read past the table for owners 4-7; with the Director's Cut Venice has
// 's' (Spanish sets), 'V' (its uniform) or 'v' (its daughters, "sefdv"), the Indians the pirate staff ('p').
inline char DcNationLetter(const char* table, int nation)
{
    int length = 0;
    while (table[length] != 0) {
        length++;
    }
#ifdef PIRATES_DC
    if (nation < 0) {
        nation = 0;
    }
    if (nation >= length && (IsDcEnabled(DC_Venice) || IsDcEnabled(DC_AllOwners))) {
        if (nation == NAT_Venice) {
            return table[0] == 'S' ? 'V' : 's';
        }
        if (nation == NAT_Indian && length == 5) {
            return 'p';
        }
        return table[0] == 'S' ? 'S' : 's';
    }
#endif
    return table[nation];
}

#ifdef PIRATES_DC
// Venice's scenes start from Spain's (2004: VENICE_SCENES = 0).
const int DC_VENICE_SCENES = NAT_Spanish;

// The nation whose per-nation scene numbers (tavern fog, far plane) a town uses: Venice Spain's, the Indians and
// Jesuits the pirates' (the original read past the five entries).
int DcSceneTableNation(int nation);
// The nation whose tavern room a town uses: Venice Spain's, large Indian towns the pirate tavern.
int DcTavernNation(int nation);
// Venice as Spain for the mansion's study and camera, otherwise the nation.
int DcVeniceAsSpain(int nation);
// The player's dress in a town scene: Venice's rank and uniform in a Venetian town. Returns true with rank/nation set.
bool DcVenetianDress(int cityIndex, int* rank, int* nation);
// The type the sailing map draws a town as: a large Indian town (a major town with the village type) like a
// European town.
int DcMapTownType(int cityIndex);
// The flag a town flies on the sailing map: by owner, large Indian towns 'inp' (flag_inp0-3).
const char* DcTownFlagCode(int cityIndex);
// A nation at war with the given one, by bounded random draws: the crowns first, then the Indians, then everyone;
// the Pirates when none is found. firstDraw 0 is the delivery missions' pick, 9 the governors' (2004 enemy4/enemy5).
int DcPickEnemy(int nation, int firstDraw);
// The monthly random war/peace event between two owners (Venice, Indians and Jesuits included). True when handled.
bool DcDiplomacyEvent();
// Whether the diplomacy covers the eight owners (DC_Venice).
inline bool DcAllNations() { return IsDcEnabled(DC_Venice); }
// The governors' name for an enemy among the owners 4-7.
const char* DcEnemyTitle(int nation);
// New-game settlements: a settlement's nation from the random branch (rand % 7: Eng/Fre/Dut, 1 in 7 Venice), and
// the minimum of three Venetian settlements (the first three become Venetian unless enough rolled Venice).
// DcBeginSettlements resets the count and the Venetian names at the placement loop's start.
void DcBeginSettlements();
int DcRandomSettlementNation();
int DcSettlementNation(int nation);
// A Venetian settlement's name: 20 of their own (the original read past the seven name lists).
struct NameRecord* DcTakeVenetianName(int index);
// The ship type a Venetian town launches (the Carrack once ported; the Ocean Barque until then).
eShipType DcVenetianShipType();
// The warship a town fields for a warship delivery, a military payroll or a pirate hunt: with DC_Galleass a
// Venetian town's Galleass stands in for the clamped pirate row's two largest warships (the Frigate and the
// Large Frigate), so the heaviest ships she sends out on a mission are her own. baseType for any other nation.
eShipType DcMissionWarship(int nation, eShipType baseType);
// A Venetian or Indian ship's name from the Director's Cut lists (role: the type's name group 0 merchant, 1 warship,
// 2 pirate); picks and stores the ship's nameIndex. NULL for other nations.
const char* DcShipName(int shipIndex, int nation, int role);
// A large (major) Pirate, Indian or Jesuit town's leader acts like a governor: a Letter of Marque at favour >= 1,
// promotions by the governors' formula. True with the message in the text formatter (the visit then ends with it);
// an Indian promotion to Baron or higher may also bring lost-city markings, handed over by DcGiveLeaderLostCity.
bool DcLeaderGrants(int cityIndex);
void DcGiveLeaderLostCity(int cityIndex);
// A Pirate, Indian or Jesuit leader's diplomatic errand, offered where he has nothing new: an ultimatum (or an offer
// of peace, when at war) to the nearest town of a random nation, carried by the town's own ship (Sloop, War Canoe,
// Mail Runner). The Jesuits send ultimatums only to the Indians, offers of peace to their enemies. Needs no running
// mission and favour >= 0. Returns the ship with the text (and the escort choices) in the formatter, or -1.
int DcLeaderErrand(int cityIndex);
// The player's answer: the first choice escorts the ship.
void DcLeaderErrandAnswer(int ship, int choice);
// A large town of the Pirates, Indians or Jesuits: a major town they own (DC_AllOwners).
bool DcIsLargeOwnerTown(int cityIndex);
// Venice's music family: 15 town, 16 settlement, 17 poor town (the original's nation-based variant would be 7 /
// 14 / 18). Other nations' variants are returned unchanged.
int DcTownMusicVariant(int variant, int nation);
// Loads the Venetian (slot 7) and large Indian town (slot 5) sailing-map models.
void DcLoadTownModels(NiNode* parent);
// The governor model for Venice: the French governor with gov_ven.dds. NULL when not Venice.
SceneModel* DcCreateVenetianGovernor(int cityIndex, const char* texture);
#endif
