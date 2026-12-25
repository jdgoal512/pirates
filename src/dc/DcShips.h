#pragma once
// Director's Cut: the Carrack, ship type 27 (DC_Carrack), and the Galleass, ship type 28 (DC_Galleass). The Carrack
// is a port of the 2004 exe patch's 'carrack' section (patch_venice_tables.py): the original's type % 9 / type / 9
// sites call helpers that give the Carrack hull kind 9 (its own actor, carrack.kfm, and its own speed row) or 8
// (the treasure galleon's battle overlay, froth, icons and per-kind tables, which it shares), and tier 1. The
// Galleass, Venice's warship, follows the same shape with hull kind 10 (the barque's actor as its model, hull and
// battle deck paired), tier 2, and the War Galleon's collision box.

#include "game/GameGlobals.h"

#ifdef PIRATES_DC
// The hull kind for the ship's own model and speed row: the Carrack's is DC_CARRACK_KIND and the Galleass's
// DC_GALLEASS_KIND (the treasure galleon's while their feature is off, so that a ship from a save still draws), any
// other type's type % SHIP_KINDS.
int DcShipKind(int type);
// The hull kind for the per-kind tables the Carrack and the Galleass share with the treasure galleon (battle
// overlay, explosion size, icons, kind switches): theirs is 8. The Galleass's battle deck model is the barque's,
// paired with her hull, not this kind's (ShipBattleCore.cpp).
int DcSharedShipKind(int type);
// The hull kind for the froth tables (the bow and side froth's scales, depths and models, on the map and in
// battle, and the sinking froth's scale): the Galleass's is the barque's - her hull is the barque's actor, and
// the side froth model follows the hull - the Carrack's is the treasure galleon's (2004: helper C8), and any
// other type's type % SHIP_KINDS.
int DcFrothShipKind(int type);
// The tier (type / SHIP_KINDS): the Carrack's is 1, the Galleass's 2 (not the 28 / 9 = 3 the division would give).
int DcShipTier(int type);
// A hull kind passed on as is: DC_CARRACK_KIND and DC_GALLEASS_KIND stay (2004: helper K9), any other value is
// taken % SHIP_KINDS.
int DcKeepShipKind(int kind);
// The hull kinds with a model in g_shipTypeModels: up to the highest kind whose feature is on; the model loops skip
// a slot whose kind's feature is off.
int DcShipKindCount();
// The ship type the shipwright's header names: the type % DC_SHIP_TYPE_SLOTS with the Carrack or the Galleass
// (2004: % 28), else % SHIP_TYPE_COUNT.
int DcShipTypeCount();
// The Galleass's oars: the speed they add in light air - full in a calm, fading to nothing as the wind freshens to a
// ceiling - so the oars never carry her upwind in a fresh breeze. The hull's damage fades it too, to nothing at the
// wreck point; the sails' damage does not touch it. `wind` is the wind speed where the oars are read (the map's
// CalculateWindSpeed, or the battle's g_windSpeed) and `hullDamage` the hull's damage there.
int DcGalleassRowSpeed(int wind, int hullDamage);
// The crew the Galleass needs to man her oars: twice the minimum crew she sails with undamaged. Below it she is all
// sail; the oars' light-air speed is hers only with the fuller complement.
int DcGalleassOarCrew();
#endif
