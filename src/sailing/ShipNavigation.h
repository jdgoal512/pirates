#ifndef SAILING_SHIPNAVIGATION_H
#define SAILING_SHIPNAVIGATION_H

#include "game/GameTypes.h"

// The compass direction (eDirection) a ship at map cell (x, y) sails in towards (destX, destY), -1 when the sea has
// no way there. heading (a binary angle) is the direction it would rather keep. Ships keep off land and reefs, never
// sail due east, and follow the route planned last time (Ship.pathX / pathY) while the destination is the same;
// shipIndex -1 asks for a ship that is not on the map.
int ChooseSailingDirection(int heading, int shipIndex, int destX, int destY, int x, int y);
#ifdef PIRATES_DC
extern int g_dcSearchSlack;
#endif
// Plans the ship's route from (x, y) on with the costs ChooseSailingDirection's search left in g_pathCost: up to
// seven cells, each step downhill; direction is the one the ship sails into (x, y) in.
void RecordShipPath(int shipIndex, int x, int y, int destX, int destY, int direction);
// The ship's home city: its startingCity, else the nearest city of its nation's, then the next nations' (Spanish ..
// Dutch, from its own round), else the nearest pirate haven, else the nearest of any (0 when there is none).
int GetCityNearShip(int shipIndex);
// The ship turns for home (SF_ReturningHome), its startingCity set to GetCityNearShip.
void SendShipToNearestPort(int shipIndex);

#endif
