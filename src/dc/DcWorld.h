#pragma once
#ifdef PIRATES_DC
// Sid Meier's Pirates: Director's Cut - the world simulation it adds (ported from the 2004 exe mod's asm; the rules
// and numbers are the same, see the mod's FINDINGS sections 22b, 24b, 28-38). All state that must survive a save
// lives in fields the save already holds (the delivery-mission table's reserved bytes), so the mod's saves and these
// stay interchangeable.

#include "game/GameTypes.h"

// Delivery-table markers the mod writes: a planned minor-town raid's entry type (the original never uses it; the
// monthly resolver and the bartender's rumours must skip it) and the "no ship" of entries that have none yet (the
// planned raid, the Silver train in entry 0) - never a ship index.
enum {
    DC_PlannedRaid = 0x18,
    DC_NoShip = 0x7fff,
};

// The ship a nation invades with (DC_AllOwners): Spain a War Galleon, Venice a Galleass (DC_Galleass; the War
// Galleon's while it is off), the other crowns and the pirates a Frigate, the Jesuits a Fast Galleon, the Indians an
// Ocean Barque - a Frigate once they hold more than 3 major towns.
eShipType DcInvasionShip(int nation);
// Bermuda (DC_Bermuda): whether this world has it in slot 44; the new career's town data (after the city locations
// load), its name (after the names load); the hideout battle's stage (46 with Bermuda, else 44).
bool DcHasBermuda();
void DcSetUpBermuda();
void DcNameBermuda();
int DcHideoutCity();
// The Indian or Jesuit artifact (Shrunken Head / Golden Cross, or its upgrade) was just gained: +2 favour with the
// Indians and with the Jesuits (DC_AllOwners; 2004 'items_favor').
void DcArtifactFavor(int item);
// The nearest minor town owned by the nation and of its own kind (haven 4, village 5, mission 6), or -1.
int DcNearestOwnMinorTown(int xPosLo, int yPosLo, int nation, int unwantedFlags);
// A supply ship (troops, immigrants, governor) for a Pirate, Indian or Jesuit town: from their nearest own minor
// town, on their own ship (Brigantine, War Canoe, Mail Runner). Leaves start/type alone for other owners.
void DcOwnerSupply(int target, int* start, eShipType* type);
// Called by OnNewMonth before the delivery missions resolve.
void DcMonthly();

// How many towns a nation holds (any town on the map, the era's invisible ones excepted).
int DcTownCount(int nation);
// A pirate haven that is home to a living top pirate.
bool DcIsTopPirateHaven(int city);
// A raid on a minor town: the raider's crew against the town's soldiers at half strength (peasants). On a win the
// town keeps crew/40 levels of the raiders as its garrison; on a loss it loses crew/40 levels. Returns the win.
bool DcRaidWins(Ship& raider, int city);
// True while the plague of delivery mission i is in its grace months (it cannot strike yet).
bool DcPlagueWaiting(int deliveryIndex);
// A top pirate is not at home while his ship is out raiding or more than 8 cells from his haven (a ship not yet
// built counts as home). False when DC_FamousPirates is off.
bool DcTopPirateAway(int pirate);
// Sacking a town while the Silver train waits in it: 15,000-30,000 more gold (the train is gone). 0 otherwise.
int DcSilverTrainSack(int city);
// The plague rumour sends the Indian medicine man: a war canoe from the Indian village nearest the town, hunted by
// pirates, linked to the plague (a lost canoe lets it strike). Nothing if it is already on its way.
void DcSendMedicineMan(DeliveryMission& plague);
// The same, from a given village; escorted marks the canoe as the player's escort (SF_FollowingPlayer). Returns the
// mission (or -1).
int DcSendMedicineManFrom(int village, DeliveryMission& plague, bool escorted);
// An unannounced plague (no canoe yet) within 160 map units of the village: its delivery index, or -1.
int DcPlagueNearVillage(int village);
// Ends a raid: the raider (top pirate or not) turns home.
void DcEndRaid(int shipIndex);
// May this raider take this town? The town must not be its nation's last, and the raiders must beat its garrison at
// half strength (DcRaidWins, which also moves the garrison). True when DC_Raids is off.
bool DcCaptureAllowed(Ship& raider, int city);
// A top pirate's siege succeeded: he takes another third of the town's wealth into his plunder, it is logged as a
// pirate attack, and his raid ends.
void DcTopPirateSack(int shipIndex, int city);
#endif
