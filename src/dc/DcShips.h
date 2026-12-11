#pragma once
// Director's Cut: the Carrack, ship type 27 (DC_Carrack). Port of the 2004 exe patch's 'carrack' section
// (patch_venice_tables.py): the original's type % 9 / type / 9 sites call helpers that give the Carrack hull kind 9
// (its own actor, carrack.kfm, and its own speed row) or 8 (the treasure galleon's battle overlay, froth, icons and
// per-kind tables, which it shares), and tier 1.

#include "game/GameGlobals.h"

#ifdef PIRATES_DC
// The hull kind for the ship's own model and speed row: the Carrack's is DC_CARRACK_KIND (the treasure galleon's
// while DC_Carrack is off, so that a Carrack from a save still draws), any other type's type % SHIP_KINDS.
int DcShipKind(int type);
// The hull kind for the per-kind tables the Carrack shares with the treasure galleon (battle overlay, froth,
// explosion size, icons, kind switches): the Carrack's is 8.
int DcSharedShipKind(int type);
// The tier (type / SHIP_KINDS): the Carrack's is 1.
int DcShipTier(int type);
// A hull kind passed on as is: DC_CARRACK_KIND stays (2004: helper K9), any other value is taken % SHIP_KINDS.
int DcKeepShipKind(int kind);
// The hull kinds with a model in g_shipTypeModels: DC_SHIP_KIND_SLOTS with the Carrack, else SHIP_KINDS.
int DcShipKindCount();
// The ship type the shipwright's header names: the type % DC_SHIP_TYPE_SLOTS with the Carrack (2004: % 28), else
// % SHIP_TYPE_COUNT.
int DcShipTypeCount();
#endif
