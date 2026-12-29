#include "menu/MainMenu.h"

#include <NiCamera.h>
#include <NiColor.h>
#include <NiDX9Renderer.h>

#include "audio/AudioControl.h"
#include "audio/AudioManager.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "battle/ShipBattleCore.h"
#include "core/AssetIndex.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "dance/Dance.h"
#include "duel/DuelSetup.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/GameTypes.h"
#include "input/Input.h"
#include "land/LandBattleLoop.h"
#include "menu/IntroScene.h"
#include "menu/LoadSaveMenu.h"
#include "menu/OptionsMenu.h"
#include "menu/PauseMenu.h"
#include "pedia/Pedia.h"
#include "platform/HeadlessScript.h"
#include "platform/MovieAndGamepad.h"
#include "platform/WinMain.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/Renderer.h"
#include "sailing/GameModels.h"
#include "sailing/SailingLoop.h"
#include "sailing/WorldLocations.h"
#include "sneak/SneakDemo.h"
#include "terrain/LandscapeConfig.h"
#include "ui/HallOfFame.h"
#include "ui/MessageBox.h"
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
#include "platform/SdlHost.h"
#endif
#ifdef PIRATES_PVP
#include "menu/PvpMenu.h"
#include "net/NetSession.h"
#endif

enum {
    MAIN_MENU_CHOICE_COUNT = 18,  // choices past the table are ignored
    MENU_TEXT_SIZE = 100,
    MENU_TITLE_Y = 12,
    MENU_Y = 70,
    INACTIVE_POLL_MS = 20,
    // The developer screens' set-ups.
    DANCE_TEST_BEAUTY = 2,
    LAND_TEST_CITY = 26,
    LAND_TEST_GARRISON = 10,
    LAND_TEST_CREW = 200,
};

// The action of each choice of the menu box; a load named on the command line is choice 1.
static signed char s_mainMenuActions[MAIN_MENU_CHOICE_COUNT] = {
    MMA_NewCareer, MMA_LoadGame,
#ifdef PIRATES_PVP
    MMA_PvpHost, MMA_PvpJoin,
#endif
    MMA_Options, MMA_FiraxisWebsite, MMA_HallOfChampions, MMA_Credits, MMA_Quit,
};
static const float s_titleScreenSeconds = 5.0f;
static const int s_careerScreenId = SCREEN_DRAW_ALL;

void ReplayIntroMovie()
{
    g_spRenderer->SetBackgroundColor(NiColor(0.0f, 0.0f, 0.0f));
    g_spCamera->Clear(NiRenderer::CLEAR_BACKBUFFER | NiRenderer::CLEAR_STENCIL | NiRenderer::CLEAR_ZBUFFER);
    g_spCamera->SwapBuffers();
    PlayBikMovie("Pirates!.bik", 1.0f);
    WaitWhileInactive();
    g_spRenderer->SetBackgroundColor(NiColor(94 / 255.0f, 164 / 255.0f, 226 / 255.0f));
}

void SetNavCursor()
{
    String path;
    path = "navCursor.cur";
    AssetEntry* entry = FindAsset(path.m_chars, NULL);
    // Only a file in a folder can be loaded by name; one in an archive is left to the name alone.
    if (entry != NULL && (entry->container == NULL ||
                          entry->container->m_chars[entry->container->Length() - 1] == '\\')) {
        path = (entry->container != NULL ? entry->container : &g_emptyString)->m_chars + entry->name;
    }
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    // The game's own arrow is a Windows .cur file: the system's arrow is used.
    SdlSetCursor(SdlLoadCursor(IDC_ARROW));
#else
    HCURSOR cursor = LoadCursorFromFileA(path.m_chars);
    SetCursor(cursor);
    SetClassLongPtrA(g_app.m_hWnd, GCLP_HCURSOR, (LONG_PTR)cursor);
#endif
}

void DrawMainMenuTitle()
{
    g_textFormatter.SetText("Main Menu");
    g_hudTextSize = MENU_TEXT_SIZE;
    DrawHudText(g_fonts[MENU_FONT_TITLE], g_strBuffer, g_hudWidth / 2, MENU_TITLE_Y, MENU_TEXT_SIZE, 0xffffffff,
                HUD_ALIGN_CENTRED, -1, 0);
}

void RunMainMenu()
{
    LoadGameModels();
    g_difficulty = DIF_Apprentice;
    g_joystickEnabled = 0;
    SetNavCursor();
    float titleEnd = (float)(g_currentScaledInputLogTimeSecs + s_titleScreenSeconds);
    int input = 0;
    while (!g_bQuitting && g_currentScaledInputLogTimeSecs < titleEnd && input == 0) {
        UpdateInputLogTime(false);
        input = GetInput("Menu");
    }
    for (;;) {
        g_pPauseMenu->m_open = false;
        g_pPauseMenu->m_shownPage = PMP_Status;
        g_pPauseMenu->m_page = PMP_Status;
        g_hudTextSize = MENU_TEXT_SIZE;
        if (g_bAudioDuringQuit) {
            // Back from a career that quit to the menu.
            g_bQuitting = false;
            g_framesToSkip = 10;
            if (g_gameFlags & GF_InLandingParty) {
                g_pLandscapeManager->RestoreNavTextures();
            } else {
                LandscapeManager* landscape = g_pLandscapeManager;
                for (int i = 0; i < landscape->m_terrainCount; i++) {
                    landscape->m_terrains[i].SetCanopyHidden(false);
                }
            }
            if (g_bEnableSound) {
                g_audioManager.Shutdown();
                g_audioManager.Init();
            }
        }
        g_bAudioDuringQuit = false;
        if (g_bQuitting) {
            return;
        }
        QueuePlayOrResume2D(&g_menuMusicSound, S2D_Generic_MenuAmb, -1, -1, -1, -1.0f, -1);
        int choice;
        if (g_commandLineSaveFile.Length() == 0) {
            LoadMenuFonts();
#ifdef PIRATES_PVP
            g_textFormatter.SetText("\n Play Sid Meier's Pirates!\n Load A Game\n Host Local Multiplayer\n Join "
                                    "Local Multiplayer\n Change Your System "
                                    "Options\n Visit The Firaxis Website\n Visit The Hall Of Champions\n View "
                                    "Credits\n Quit\n");
#else
            g_textFormatter.SetText("\n Play Sid Meier's Pirates!\n Load A Game\n Change Your System Options\n Visit The "
                              "Firaxis Website\n Visit The Hall Of Champions\n View Credits\n Quit\n");
#endif
            int width = (int)MeasureTextScaled(NULL, g_strBuffer);
            g_bNoCopyrightNotice = false;
            choice = ShowMessageBox(g_hudWidth / 2 - width / 2, MENU_Y, "pauseMenuBG.dds", 0, g_msInMenu,
                                    DrawMainMenuTitle, NULL, -1, false, false);
            g_bNoCopyrightNotice = true;
            FreeMenuFonts();
            if (choice == MBR_TIMED_OUT) {
                ReplayIntroMovie();
                continue;
            }
            if (choice < 0 || choice > MAIN_MENU_CHOICE_COUNT - 1) {
                continue;
            }
        } else {
            choice = 1;
        }
        int action = s_mainMenuActions[choice];
#ifdef PIRATES_MODERN
        // A test run (/headlesstest /mode=...) takes one developer screen instead of the first choice.
        int testAction = HeadlessMainMenuAction();
        if (testAction >= 0) {
            action = testAction;
        }
#endif
        switch (action) {
        case MMA_NewCareer:
            QueueStopSound2D(&g_menuMusicSound, S2D_Generic_MenuAmb, -1.0f);
            QueuePlaySound2D(S2D_Generic_IFContinue, -1, -1, -1, NULL, -1.0f, -1);
            if (StartNewCareer()) {
                PushScreenState(s_careerScreenId);
                InitializeWorld(false);
                if (!g_bQuitting) {
                    PlayCareer(0);
                }
                PopScreenState();
            }
            break;
#ifdef PIRATES_PVP
        case MMA_PvpHost: {
            // Host a local multiplayer session: start the session (broadcasting for discovery), load a save (or make
            // a new one), enter the world. The session runs in the background; guests can join anytime. The host's
            // difficulty comes from the save and is sent to guests via WELCOME.
            Net_CmdHost(NET_DEFAULT_PORT);
            // The host governs the session's rules (menu/PvpMenu.h): its Config.ini-loaded values (or the options
            // page's changes) ride STATUS from here on.
            Pvp_PushRules();
            if (RunLoadGamePage(true) && !g_bQuitting && g_commandLineSaveFile.Length() != 0) {
                QueueStopSound2D(&g_menuMusicSound, S2D_Generic_MenuAmb, -1.0f);
                QueuePlaySound2D(S2D_Generic_IFContinue, -1, -1, -1, NULL, -1.0f, -1);
                // The save load set the character: hand it to the session, so STATUS (and the WELCOME of any guest
                // joining from here on) carries the save's name, nation and model -- not the session's defaults.
                PvpSyncIdentity();
                PushScreenState(s_careerScreenId);
                InitializeWorld(true);
                if (!g_bQuitting) {
                    PlayCareer(1);
                }
                // The save load set g_difficulty; tell the session so WELCOME carries it to guests.
                Net_CmdSetDifficulty(g_difficulty);
                PopScreenState();
            }
            break;
        }
        case MMA_PvpJoin: {
            // Join a local multiplayer session: discover hosts, pick one, join, load own save, enter the world at
            // the host's difficulty. The guest's world is initialized from their own save; WELCOME carries the
            // host's difficulty, and the sailing loop applies it.
            if (RunPvpJoinFlow()) {
                // Joined: load the guest's own save and enter the world.
                if (RunLoadGamePage(true) && !g_bQuitting && g_commandLineSaveFile.Length() != 0) {
                    QueueStopSound2D(&g_menuMusicSound, S2D_Generic_MenuAmb, -1.0f);
                    QueuePlaySound2D(S2D_Generic_IFContinue, -1, -1, -1, NULL, -1.0f, -1);
                    // The save load set the character: hand it to the session. The guest joined before loading (the
                    // join flow runs at the menu), so its JOIN carried the defaults; STATUS corrects the host's copy
                    // with the real name and nation here (the model too, on wire version 7 and up).
                    PvpSyncIdentity();
                    PushScreenState(s_careerScreenId);
                    InitializeWorld(true);
                    if (!g_bQuitting) {
                        PlayCareer(1);
                    }
                    PopScreenState();
                }
            }
            break;
        }
#endif
        case MMA_DuelTest:
            QueueStopSound2D(&g_menuMusicSound, S2D_Generic_MenuAmb, -1.0f);
            DuelTestMenu();
            break;
        case MMA_SneakDemo:
            QueueStopSound2D(&g_menuMusicSound, S2D_Generic_MenuAmb, -1.0f);
            RunSneakDemo();
            break;
        case MMA_ShipBattleTest:
            QueueStopSound2D(&g_menuMusicSound, S2D_Generic_MenuAmb, -1.0f);
            DoShipBattleCore(0);
            break;
        case MMA_DanceTest:
            QueueStopSound2D(&g_menuMusicSound, S2D_Generic_MenuAmb, -1.0f);
            do {
                if (Dance(DANCE_TEST_BEAUTY, FALSE, 0) == -1) {
                    break;
                }
                g_textFormatter.SetText("Another dance?\n Sure.\n No, thanks.\n");
            } while (ShowMessageBox(g_hudWidth / 2 + 28, g_hudHeight / 3, "daughter.pcx", 0,
                                    MESSAGE_BOX_NO_TIMEOUT, NULL, NULL, -1, false, false) == 0);
            break;
        case MMA_LandBattleTest:
            QueueStopSound2D(&g_menuMusicSound, S2D_Generic_MenuAmb, -1.0f);
            if (!g_bQuitting) {
                g_player.crew = LAND_TEST_CREW;
                g_ships[0].crewCount = LAND_TEST_CREW;
                g_gameFlags |= GF_Practice;
                g_difficulty = DIF_Journeyman;
                g_cityStats[LAND_TEST_CITY].garrisonLevel = LAND_TEST_GARRISON;
                RunLandBattle(LAND_TEST_CITY);
                g_gameFlags &= ~GF_Practice;
            }
            break;
        case MMA_QuickStart:
            g_playerSkill = PS_Fencing;
            QueueStopSound2D(&g_menuMusicSound, S2D_Generic_MenuAmb, -1.0f);
            PushScreenState(s_careerScreenId);
            InitializeWorld(false);
            PlayCareer(1);
            PopScreenState();
            break;
        case MMA_LoadGame:
            QueueStopSound2D(&g_menuMusicSound, S2D_Generic_MenuAmb, -1.0f);
            if (g_commandLineSaveFile.Length() == 0) {
                RunLoadGamePage(true);
            }
            if (!g_bQuitting && g_commandLineSaveFile.Length() != 0) {
                PushScreenState(s_careerScreenId);
                InitializeWorld(true);
                if (!g_bQuitting) {
                    PlayCareer(1);
                }
                PopScreenState();
            }
            break;
        case MMA_Quit:
            QueueStopSound2D(&g_menuMusicSound, S2D_Generic_MenuAmb, -1.0f);
            g_textFormatter.SetText("Are you sure you want to quit?\n Yes \n No\n");
            if (ShowMessageBox(g_hudWidth / 4 + 16, g_hudHeight / 4 | 1, "pauseMenuBG.dds", 0,
                               MESSAGE_BOX_NO_TIMEOUT, NULL, NULL, -1, false, false) == 0) {
                return;
            }
            break;
        case MMA_Pedia:
            g_pedia.Run();
            break;
        case MMA_FiraxisWebsite:
            ShellExecuteA(NULL, NULL, g_app.GetWebBrowser(), "http://www.firaxis.com", NULL, SW_SHOWDEFAULT);
#ifdef PIRATES_MODERN
            // A borderless window is not minimised for the browser: the menu stays drawn behind it, and the game
            // loses the focus as on any other switch.
            if (g_windowMode != WMODE_Borderless) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
                SdlShowWindow(SW_MINIMIZE);
#else
                ShowWindow(g_app.m_hWnd, SW_MINIMIZE);
#endif
                while (!g_bQuitting && !g_app.m_bActive) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
                    SdlWaitMessage();
#else
                    WaitMessage();
#endif
                    GetRawInput(NULL);
                }
            }
#else
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
            SdlShowWindow(SW_MINIMIZE);
#else
            ShowWindow(g_app.m_hWnd, SW_MINIMIZE);
#endif
            while (!g_bQuitting && !g_app.m_bActive) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
                SdlWaitMessage();
#else
                WaitMessage();
#endif
                GetRawInput(NULL);
            }
#endif
            break;
        case MMA_HallOfChampions:
            ShowHallOfChampions();
            PlayMenuSound(MNS_Back);
            break;
        case MMA_Options:
            RunOptionsPage(false);
            break;
        case MMA_Credits:
            QueueStopSound2D(&g_menuMusicSound, S2D_Generic_MenuAmb, -1.0f);
            ShowCredits();
            break;
        }
    }
}

void WaitWhileInactive()
{
    while (!g_app.m_bActive && !g_bQuitting) {
        GetInput("Menu");
        Sleep(INACTIVE_POLL_MS);
    }
}
