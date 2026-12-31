#include "menu/PvpMenu.h"

#ifdef PIRATES_PVP

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "audio/AudioControl.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "game/GameGlobals.h"
#include "game/GameTypes.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#include "net/NetSession.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/HudPanel.h"
#include "render/InterfaceTexture.h"
#include "render/Widescreen.h"
#include "ui/MessageBox.h"
#ifdef PIRATES_MODERN
#include "ui/NamePicker.h"
#endif

enum {
    PVP_MENU_TEXT_SIZE = 100,  // the main menu's text size (menu/MainMenu.cpp's MENU_TEXT_SIZE)
    PVP_MENU_Y = 70,           // the box's top, as the main menu's (| 1 draws the dialog frame around it)
    PVP_ADDR_MAX = 63,         // the address field's longest entry
    PVP_KEY_POLL_MS = 20,      // the address entry's key poll ...
    PVP_KEY_WAIT_MS = 250,     // ... and the wait a frame lasts (the cursor's blink)
    PVP_CURSOR_BLINK_MS = 250,
    PVP_SPIN_MS = 250,         // the guest's join spin: the box times out this often to re-read the session
};

static const char* const s_pvpCursor = "_";
static const unsigned int s_pvpWhite = 0xffffffff;
static const unsigned int s_pvpPromptColour = 0xffffff80;

// The session's copy of who this player is: the career save's -- the name the player chose, the flag from the
// allegiance (the wire's flags are the four seafaring nations', 0..4; everyone else sails under the pirate flag),
// and the character model the save carries (menu/NewGame.cpp syncs the model as the signup sheet cycles it; this
// catches a loaded career's too). The save-rooted flows call it after the save load (menu/MainMenu.cpp): every
// joiner brings their own career save's identity, and the host assigns no character (the roster is scrapped).
void PvpSyncIdentity()
{
    Net_CmdSetName(g_playerName.text.m_chars);
    int allegiance = g_player.allegiance;
    Net_CmdSetFlag(allegiance >= NAT_Spanish && allegiance <= NAT_Pirate ? allegiance : NAT_Pirate);
    Net_CmdSetCharacterId((unsigned char)g_player.appearance);
}

// The PvP session rules' defaults (menu/PvpMenu.h): PvP on, ship loss off by default (a lost battle spares the
// loser's ship until the host turns it on), the victor's fixed gold award 500. Config.ini's [PvP] group carries
// them (platform/WinMain.cpp's LoadPvpOptions).
bool g_bPvpEnabled = true;
bool g_bPvpShipLoss = false;
int g_pvpVictorGoldAmount = 500;

void Pvp_GetRules(bool* enabled, bool* shipLoss, int* victorGoldAmount)
{
    NetView v;
    Net_GetView(&v);
    if (v.mode != NET_MODE_CONNECTED) {
        // No session: this machine's own defaults.
        if (enabled != NULL) {
            *enabled = g_bPvpEnabled;
        }
        if (shipLoss != NULL) {
            *shipLoss = g_bPvpShipLoss;
        }
        if (victorGoldAmount != NULL) {
            *victorGoldAmount = g_pvpVictorGoldAmount;
        }
        return;
    }
    // Connected: the session's values -- the host's own (Net_CmdSetPvpRules, echoed in STATUS) or a guest's,
    // adopted from the host's. The guest does not adopt into its globals; its Config.ini stays its own.
    if (enabled != NULL) {
        *enabled = v.pvpEnabled != 0;
    }
    if (shipLoss != NULL) {
        *shipLoss = v.pvpShipLoss != 0;
    }
    if (victorGoldAmount != NULL) {
        *victorGoldAmount = v.pvpVictorGold;
    }
}

void Pvp_PushRules()
{
    Net_CmdSetPvpRules(g_bPvpEnabled ? 1 : 0, g_bPvpShipLoss ? 1 : 0, g_pvpVictorGoldAmount);
}

bool Pvp_RowsReadOnly()
{
    NetView v;
    Net_GetView(&v);
    return v.mode == NET_MODE_CONNECTED && !v.isHost;
}

bool Pvp_InSession()
{
    NetView v;
    Net_GetView(&v);
    return v.mode != NET_MODE_IDLE;
}

// The join sub-screen: the games the LAN discovery has found as options, then the address by hand, then back.
static void PvpBuildJoinText(char* text, int textLen, const NetView& v)
{
    if (v.nFound == 0) {
        snprintf(text, textLen,
                 "Join A Game\n\nNo games found yet ...\nLooking for games on your network.\n\n Enter Address Manually\n Back\n");
        return;
    }
    char games[1024];
    int n = 0;
    for (int i = 0; i < v.nFound; i++) {
        n += snprintf(games + n, sizeof games - (unsigned)n, " %s  (%d player%s)\n", v.found[i].name,
                      v.found[i].players, v.found[i].players == 1 ? "" : "s");
        if (n >= (int)sizeof games - 1) {
            break;
        }
    }
    snprintf(text, textLen, "Join A Game\n\nGames found on your network:\n%s\n Enter Address Manually\n Back\n", games);
}

// The text field, typed like the signup sheet's name (menu/NewGame.cpp's EnterPlayerName and EnterShipName): the
// keyboard, or the on-screen one where there is one (ui/NamePicker.h's TextEntryScope). The name grid stays away:
// it has no cells for the dots and colons an address needs. prompt is the field's label; addrChars takes the dots
// and colons an address is (net/NetSession.h's Net_CmdJoin), a name takes letters, digits and spaces; initial
// prefills the field. Returns 1 with the text in out, 0 when the player cancels.
static int PvpEnterText(const char* prompt, bool addrChars, const char* initial, char* out, int outLen)
{
    FlushInput();
    String text(initial);
    bool cursorShown = true;
    int width = 0;
    int height = 0;
    NiTexturePtr background = LoadInterfaceTexture("pauseMenuBG.dds", 0, 0, &width, &height);
    if (width == DESIGN_WIDTH) {
        height = DESIGN_HEIGHT;
    } else if (width == 512) {
        height = 384;
    }
#ifdef PIRATES_MODERN
    // Typed text: the on-screen keyboard where there is one, and typed keys do not make the pad the device in use.
    TextEntryScope textEntry(g_hudWidth / 4, g_hudHeight / 2 - 24, g_hudWidth / 2, 48);
#endif
#ifdef PIRATES_MODERN
    int startMs = (int)GetElapsedTimeMs();
#else
    int startMs = GetElapsedTimeMs();
#endif
    int key = 0;
    do {
        // The menu's picture behind, and the entry's frame over it (menu/NewGame.cpp's EnterShipName).
        DrawHudQuad(background, 0, 0, width, height, 0, 0, g_hudWidth, g_hudHeight, s_pvpWhite, 0);
#ifdef PIRATES_MODERN
        // Widescreen: the 4:3 backdrop centred with black bars.
        PillarboxFrame();
#endif
        g_hudTextSize = PVP_MENU_TEXT_SIZE;
        g_textFormatter.SetText(prompt);
        int promptWidth = (int)MeasureTextScaled(NULL, g_strBuffer);
        int cursorWidth = (int)MeasureTextScaled(NULL, s_pvpCursor);
        int textHeight = (int)GetHudTextHeight(NULL, NULL);
        int frameWidth = g_hudWidth / 2 + cursorWidth + promptWidth;
        int frameX = g_hudWidth / 2 - frameWidth / 2 - 12;
        int top = g_hudHeight / 2 - textHeight / 2 - 12;
        DrawDialogFrame(frameWidth + 24, textHeight + 24, frameX, top);
        DrawHudText(NULL, g_strBuffer, frameX + 12, top + 12, PVP_MENU_TEXT_SIZE, s_pvpPromptColour, HUD_ALIGN_LEFT,
                    -1, 0);
        // The typed text, shrunk to fit the field as it grows (EnterPlayerName's way).
        String shown(text.m_chars);
        if (cursorShown) {
            shown.Append(s_pvpCursor, 1);
        }
        int size = PVP_MENU_TEXT_SIZE;
        int avail = g_hudWidth / 2;
        while ((int)MeasureTextScaled(NULL, shown.m_chars) > avail && size > 50) {
            g_hudTextSize = size * 9 / 10;
            size = g_hudTextSize;
        }
        g_hudTextSize = size;
        DrawHudText(NULL, shown.m_chars, frameX + 12 + promptWidth, top + 12, size, s_pvpWhite, HUD_ALIGN_LEFT, -1,
                    0);
        cursorShown = ((int)(GetElapsedTimeMs() - startMs) / PVP_CURSOR_BLINK_MS & 1) != 0;
        RenderFrame(false, 0.0f, NULL);
        int waitStartMs = (int)GetElapsedTimeMs();
        while (!g_bQuitting) {
            key = GetInput("Menu");
            if (key != 0) {
                break;
            }
            if ((int)(GetElapsedTimeMs() - waitStartMs) >= PVP_KEY_WAIT_MS) {
                break;
            }
            Sleep(PVP_KEY_POLL_MS);
        }
        if (key > 0 && key < INPUT_KEY_VIRTUAL) {
            if (key == MI_Escape) {
                PlayMenuSound(MNS_ButtonClick);
                return 0;
            } else if (key == MI_Backspace) {
                text = text.Left(text.Length() - 1);
                PlayMenuSound(MNS_ButtonClick);
                cursorShown = true;
            } else if (key == MI_Enter) {
                text.TrimStart();
                text.TrimEnd();
                if (text.Length() != 0) {
                    strcpy(out, text.m_chars);
                    QueuePlaySound2D(S2D_Generic_IFSelect, -1, -1, -1, NULL, -1.0f, -1);
                    return 1;
                }
                PlayMenuSound(MNS_Back);
                key = 0;  // an empty field beeps and stays open, as the signup sheet's does
            } else if ((key >= -128 && isalnum((unsigned char)key)) || (addrChars && (key == '.' || key == ':'))
                       || (!addrChars && key == ' ')) {
                if ((int)text.Length() < outLen - 1) {
                    text.AppendChar((char)key);
                    PlayMenuSound(MNS_ButtonClick);
                    cursorShown = true;
                }
            }
        }
    } while (key != MI_Enter && !g_bQuitting);
    return 0;
}

// The guest's join flow (save-rooted session, 2026-12-27): discover hosts, let the user pick one, join it. Returns 1
// if the session connected (WELCOME arrived), 0 if the user cancelled or the join failed. The caller then loads the
// guest's own save and enters the world; the sailing loop applies the host's difficulty from WELCOME.
int RunPvpJoinFlow()
{
    Net_SetWhere(NET_WHERE_PVP_MENU);
    Net_CmdSetDiscovery(true);
    LoadMenuFonts();
    char text[2048];
    for (;;) {
        NetView v;
        Net_GetView(&v);
        // Already connected (a peer joined from a previous attempt, or the host accepted): done.
        if (v.mode == NET_MODE_CONNECTED) {
            return 1;
        }
        // Still joining (WELCOME not yet arrived): keep waiting.
        if (v.mode == NET_MODE_JOINING) {
            // Build a "joining..." message and spin.
            snprintf(text, sizeof text, "Joining %s...\n\n<Press any key to cancel>\n", v.peerAddr);
            strncpy(g_strBuffer, text, sizeof(g_strBuffer) - 1);
            g_strBuffer[sizeof(g_strBuffer) - 1] = '\0';
            int width = (int)MeasureTextScaled(NULL, g_strBuffer);
            int choice = ShowMessageBox(g_hudWidth / 2 - width / 2, PVP_MENU_Y | 1, "pauseMenuBG.dds", 0,
                                        PVP_SPIN_MS, NULL, NULL, -1, false, false);
            if (choice != MBR_TIMED_OUT) {
                // User cancelled: leave the session and return.
                Net_CmdLeave();
                return 0;
            }
            continue;
        }
        // Idle: show the host list and let the user pick.
        PvpBuildJoinText(text, sizeof text, v);
        strncpy(g_strBuffer, text, sizeof(g_strBuffer) - 1);
        g_strBuffer[sizeof(g_strBuffer) - 1] = '\0';
        int width = (int)MeasureTextScaled(NULL, g_strBuffer);
        // Spin while no games are found yet (the list fills in by itself); once found, the box stays put so the
        // user's highlight survives to the enter.
        bool spin = v.nFound == 0;
        unsigned int timeoutMs = spin ? PVP_SPIN_MS : (unsigned int)g_msInMenu;
        int choice = ShowMessageBox(g_hudWidth / 2 - width / 2, PVP_MENU_Y | 1, "pauseMenuBG.dds", 0, timeoutMs,
                                    NULL, NULL, -1, false, false);
        if (choice == MBR_TIMED_OUT && spin) {
            continue; // no games yet, keep spinning
        }
        if (choice == -1 || choice == MBR_CANCELLED) {
            // Escape (or the game quitting): back out.
            return 0;
        }
        // The options after the games: "Enter Address Manually" (choice nFound) then "Back" (anything else).
        if (choice >= 0 && choice < v.nFound) {
            Net_CmdJoin(v.found[choice].addr);
            // The session is now joining; the next loop iteration will wait for WELCOME.
        } else if (choice == v.nFound) {
            char addr[PVP_ADDR_MAX + 1];
            if (PvpEnterText("Join address:  ", true, "", addr, sizeof addr)) {
                Net_CmdJoin(addr);
            }
        } else {
            return 0;
        }
    }
}

#endif
