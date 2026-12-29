#ifndef MENU_PVPMENU_H
#define MENU_PVPMENU_H

// The PvP join flow (docs/features/multiplayer.md): the guest's way into a session -- discover hosts on the LAN,
// pick one, join. The host's way is the main menu's "Play PvP" host case (menu/MainMenu.cpp), which hosts the
// session and then loads the host's own save. The whole screen is gated on PIRATES_PVP, like the net code it
// drives (net/NetSession.h). (The lobby this file once held -- host/join/create-character in one screen -- is
// scrapped with the roster, Stage 4: the save-rooted flows replaced it.)

// The guest's join flow (save-rooted session): discover hosts, pick one, join. Returns 1 if connected, 0 if
// cancelled. The caller then loads the guest's own save and enters the world.
int RunPvpJoinFlow();

// Hands the session this player's identity -- name, nation and character model -- from the career save that is
// about to be loaded. The save-rooted flows call it after the save load (menu/MainMenu.cpp's host and join cases);
// without it the session keeps its defaults ("Captain", nation 0, model 0) and the peer's name label reads the
// default. Every joiner brings their own career save's identity; the host assigns no character.
void PvpSyncIdentity();

#endif