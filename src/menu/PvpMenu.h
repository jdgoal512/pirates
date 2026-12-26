#ifndef MENU_PVPMENU_H
#define MENU_PVPMENU_H

// The PvP lobby (docs/features/multiplayer.md, Phase 1): host a game, join one the LAN discovery found or one by
// address, and watch the peer's state. Reached from the main menu's "Play PvP" (menu/MainMenu.cpp); the whole screen
// is gated on PIRATES_PVP, like the net code it drives (net/NetSession.h).

void RunPvpMenu();

#endif