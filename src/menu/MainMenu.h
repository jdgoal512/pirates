#ifndef MENU_MAINMENU_H
#define MENU_MAINMENU_H

// The main menu: what the game runs from the title screen until it ends (PiratesApp::Idle).

// The main menu's options, by the action each runs. The menu shows seven (the first seven choices of
// s_mainMenuActions); the rest are developer screens no choice reaches. With PIRATES_PVP the menu shows eight:
// "Play PvP" joins the list after "Load A Game" (MMA_Pvp, the PvP lobby, menu/PvpMenu.h). With the save-rooted
// session (2026-12-27), the lobby is replaced by two items: MMA_PvpHost (host a session, load a save, enter the
// world) and MMA_PvpJoin (discover hosts, join one, load own save, enter the world at the host's difficulty).
enum eMainMenuAction {
    MMA_NewCareer = 0,
    MMA_DuelTest = 1,
    MMA_SneakDemo = 2,
    MMA_ShipBattleTest = 3,
    MMA_DanceTest = 4,
    MMA_LandBattleTest = 5,
    MMA_QuickStart = 6,      // a career with the defaults, straight to sea
    MMA_LoadGame = 7,
    MMA_Quit = 8,
    MMA_Pedia = 9,
    MMA_None = 10,
    MMA_FiraxisWebsite = 11,
    MMA_HallOfChampions = 12,
    MMA_Options = 13,
    MMA_Credits = 14,
    MMA_Pvp = 15,
    MMA_PvpHost = 16,        // host a local multiplayer session: start the session, load a save, enter the world
    MMA_PvpJoin = 17,        // join a local multiplayer session: discover, pick host, load own save, enter world
};

// "Pirates!.bik" again, on black, then the sky colour back (the menu's timeout, when one is set).
void ReplayIntroMovie();
// Makes navCursor.cur (a loose file from the asset folders when there is one) the cursor, and the window class's.
void SetNavCursor();
// The menu's scene callback: "Main Menu" at the top of the screen.
void DrawMainMenuTitle();
// The front end: loads the game's models, waits on the title screen for up to five seconds or a key, then runs the
// menu until the player quits. A career that ends by setting g_bAudioDuringQuit with g_bQuitting (abandoning the
// game, retiring) comes back to the menu with the quit undone and the landscape and sound reset.
void RunMainMenu();
// Pumps the input (and the window's messages) every 20 ms while the window is inactive or minimised, until it is
// active again or the game quits.
void WaitWhileInactive();

#endif
