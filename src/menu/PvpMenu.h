#ifndef MENU_PVPMENU_H
#define MENU_PVPMENU_H

// The PvP lobby (docs/features/multiplayer.md, Phase 1): host a game, join one the LAN discovery found or one by
// address, and watch the peer's state. Reached from the main menu's "Play PvP" (menu/MainMenu.cpp); the whole screen
// is gated on PIRATES_PVP, like the net code it drives (net/NetSession.h).

// What RunPvpMenu returns (Phase 3's entry path): the player left for the main menu as usual, or set sail -- the main
// menu then drops the player's character into the overworld (PlayCareer), entered here at the main-menu level so the
// career's own exit lands back on the main menu. The session stays connected across the sail.
enum ePvpMenuExit {
    PVP_EXIT_MENU = 0,
    PVP_EXIT_SAIL,
};

int RunPvpMenu();

// The guest's join flow (save-rooted session): discover hosts, pick one, join. Returns 1 if connected, 0 if
// cancelled. The caller then loads the guest's own save and enters the world.
int RunPvpJoinFlow();

// Hands the session this player's identity -- name, nation and character model -- from the career save that is
// about to be loaded. The save-rooted flows call it after the save load (menu/MainMenu.cpp's host and join cases);
// without it the session keeps its defaults ("Captain", nation 0, model 0) and the peer's name label reads the
// default. The lobby calls it too, for a character it created.
void PvpSyncIdentity();

#endif