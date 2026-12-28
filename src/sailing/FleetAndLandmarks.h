#ifndef SAILING_FLEETANDLANDMARKS_H
#define SAILING_FLEETANDLANDMARKS_H

#include "game/GameTypes.h"

class SceneModel;

// Shared with sailing/SailingRender.cpp, which the unity build can compile in the same file as FleetAndLandmarks.cpp.
// A ship's damage shows as smoke from s_damageSmokeHull; at s_sinkingHull it is sinking and gets no label.
static const int s_damageSmokeHull = 50;
static const int s_sinkingHull = 100;
static const int s_daysPerMonth = 30;

// Ships near a reef or rock at map cell (xLo, yLo) every eighth tick (every sixteenth for ships outside the fleet,
// staggered by ship): a fleet ship within fleetRange (north-south distances count double) is holed and slowed,
// another ship in view within otherRange turns away when steerAway is set and it is heading for it.
void CheckShipsOnReef(int xLo, int yLo, int fleetRange, int otherRange, bool steerAway);
// The landmarks and decorations of one map cell for this frame: the map legend texts, the treasure-quest sites,
// reefs, rocks and temples, and on land the scenery the landing party walks through. size is the cell's model size
// (a third of it on land); hideLabels leaves out the texts.
void DrawMapCellFeatures(const int* xLo, const int* yLo, int* size, bool hideLabels);
// The flagship enters the port of the city: the arrival save, the town menu, then back to sea facing away from it.
void EnterPort(int cityIndex);
// After a ship moves: whether it is in view of the player (SF_InView) and its fade in or out, removing ships that
// have been out of view too long or crowd the view; then its model, wake, smoke and flags for this frame.
void DrawMapShip(int shipIndex);
#ifdef PIRATES_PVP
// Another player's flagship on this side's map (Phase 3 light presence): sailing/SailingRender.cpp draws it after
// the flagship, from the peer's presence in the last STATUS. Nothing when the peer is absent or elsewhere.
void DrawPeerFlagship();
#endif
// A ship the player can sail up to: in view, at sea and afloat.
bool IsShipApproachable(int shipIndex);
// Takes the ship out of the player's fleet with its share of the cargo and its crew.
void RemoveShipAndCargoFromFleet(int shipIndex);
// The time into the sails' trim animation of the hull kind's model (shipType % SHIP_KINDS) for a ship heading with
// the wind from windFromHeading: eased a sixteenth of the way from timeMs towards the point of sail; with the wind from
// ahead the sails flap at random (and for the flagship at sea g_bSailsLuffing is set). Unchanged while paused.
int GetSailTrimTime(int shipIndex, int shipType, int windFromHeading, int heading, int timeMs);
#ifdef PIRATES_MODERN
// The same over a frame of `ticks` of the caller's ~31 ms tick (fractional; 0 while paused): the share of the way the
// original's ticks would have eased it, every frame, so that the sails move smoothly at any frame rate.
int GetSailTrimTimeOverFrame(int shipIndex, int shipType, int windFromHeading, int heading, int timeMs, double ticks);
// The same in exact ms (the sea battle's trim; whole ms held the sails' pose above 1000 frames a second, the whole-ms
// one above rounds the frame's share at random to keep the pace).
double GetSailTrimTimeOverFrame(int shipIndex, int shipType, int windFromHeading, int heading, double timeMs,
                                double ticks);
#endif

#endif
