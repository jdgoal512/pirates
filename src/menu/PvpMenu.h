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

// The PvP session rules (the options page's Multiplayer rows; net/NetSession.h carries them). This machine's
// defaults, from Config.ini's [PvP] group (platform/WinMain.cpp): g_bPvpEnabled gates the overworld attack's peer
// candidacy (the switch turns PvP off); g_bPvpShipLoss whether a lost PvP battle takes the loser's ship -- the
// winner captures it, and the loser with no other ship is marooned or imprisoned; g_pvpVictorGoldAmount is the
// victor's fixed gold award (0..PVP_VICTOR_GOLD_MAX), paid on a win whether or not the ship-loss rule is on.
extern bool g_bPvpEnabled;
extern bool g_bPvpShipLoss;
extern int g_pvpVictorGoldAmount;

// The session's rules as they apply to this machine, into the three arguments (any may be NULL): the session's
// values while connected -- the host's own (pushed with Net_CmdSetPvpRules, echoed in STATUS) or a guest's,
// adopted from the host's -- and this machine's Config.ini defaults with no session. The guest never adopts into
// its globals, so its Config.ini stays its own.
void Pvp_GetRules(bool* enabled, bool* shipLoss, int* victorGoldAmount);

// Pushes this machine's rule defaults to the session (net/NetSession.h's Net_CmdSetPvpRules): the options page
// calls it on every row change, and the host flow calls it when hosting starts. Harmless with no session (the
// values stay in the session and ride the first STATUS).
void Pvp_PushRules();
// True when this machine is a guest of a connected session: the host governs, so the options page's PvP rows are
// read-only ("set by host").
bool Pvp_RowsReadOnly();

// True when this machine is in a multiplayer session at all -- hosting or connected (any mode but idle): the
// options page shows its Multiplayer row only then, the session rules governing nothing with no session.
bool Pvp_InSession();

#endif