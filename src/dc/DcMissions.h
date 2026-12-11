#pragma once
#ifdef PIRATES_DC
// Director's Cut: the cut 'Bombard Indian village' mission (MT_NationAttacksIndians) restored both ways.

// Lists (and appends one choice line each, with line's @CITYNAME) up to max nearby targets of cityIndex: Indian
// villages for a settlement's mayor, or crown/Venetian settlements for a chief. Returns the count.
int DcListBombardTargets(int cityIndex, int* cities, int max, bool settlements, const char* line);
// The mayor (crown or Venetian settlement) may offer the mission: one time in two, never for other owners.
bool DcMayorMayOfferBombard(int cityIndex);
// The chief may offer the reverse when the Indians hold a major port (not inland): one time in two.
bool DcChiefMayOfferRaid(int cityIndex);
// Launches the mission and its interceptors; returns the mission (for the town's escortOrAttackMission) or -1.
// A settlement's frigate bombards the village; the nearest Indian major port within 160 units sends an Ocean Barque
// (a Frigate when the Indians hold more than 3 major towns), else the village a War Canoe or the nearest pirate town
// a Sloop. The Indians' war party sails from their major port nearest the settlement; its owner sends the hunters.
int DcLaunchBombard(int fromCity, int target, bool indianWarParty);
#endif
