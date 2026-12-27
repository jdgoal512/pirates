#include "menu/PvpMenu.h"

#ifdef PIRATES_PVP

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "audio/AudioControl.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "battle/ShipBattleCore.h"
#include "core/Remarks.h"  // DIAG (local, not for commit)
#include "core/String.h"
#include "core/TextFormat.h"
#include "game/GameGlobals.h"
#include "game/GameTypes.h"
#include "game/PlayerAppearance.h"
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
    PVP_NAME_MAX = NET_NAME_LEN - 1, // the name field's longest entry (the session's name keeps its terminator)
    PVP_KEY_POLL_MS = 20,      // the address entry's key poll ...
    PVP_KEY_WAIT_MS = 250,     // ... and the wait a frame lasts (the cursor's blink)
    PVP_CURSOR_BLINK_MS = 250,
    PVP_SPIN_MS = 250,         // the guest's lobby spin: the box times out this often (a STATUS's period) to check
                               // for the host's armed match
};

static const char* const s_pvpCursor = "_";
static const unsigned int s_pvpWhite = 0xffffffff;
static const unsigned int s_pvpPromptColour = 0xffffff80;

// What the lobby is showing: the session's own modes, plus the join sub-screen (the LAN's games to pick from, or the
// address typed by hand), plus the roster pick (the list chunk: the host's saved characters, when the joiner's device
// token matched no slot and it made no character).
enum ePvpScreenState {
    PVP_STATE_LOBBY = 0,
    PVP_STATE_JOIN,
    PVP_STATE_CHOOSE,
};

// The character this player created in the lobby (Phase 2, docs/features/multiplayer.md): the PvP identity, in
// place of the career's. It lives as long as the process -- re-entering the lobby keeps it, quitting the game
// forgets it (nothing saves it yet).
struct PvpIdentity {
    bool created;
    char name[NET_NAME_LEN];
    int appearance; // ePlayerAppearance (game/PlayerAppearance.h)
    int flag;       // nationality, the wire's 0..4
};
static PvpIdentity s_pvpIdentity = {false, "", PA_YourCharacter, NAT_Pirate};

// The session's copy of who this player is: the lobby's created character when there is one, else the name from the
// config, the flag from the allegiance (the wire's flags are the four seafaring nations', 0..4; everyone else sails
// under the pirate flag), and the character the signup sheet chose (menu/NewGame.cpp syncs it as it is cycled; this
// catches a loaded career's too).
static void PvpSyncIdentity()
{
    // JOIN carries this: a created character is what the joiner means to play, so the host's roster takes it;
    // without one the host's saved slot for the device is what they play (net/NetRoster.cpp).
    Net_CmdSetHasCharacter(s_pvpIdentity.created);
    if (s_pvpIdentity.created) {
        Net_CmdSetName(s_pvpIdentity.name);
        Net_CmdSetFlag(s_pvpIdentity.flag);
        Net_CmdSetCharacterId((unsigned char)s_pvpIdentity.appearance);
        return;
    }
    Net_CmdSetName(g_playerName.text.m_chars);
    int allegiance = g_player.allegiance;
    Net_CmdSetFlag(allegiance >= NAT_Spanish && allegiance <= NAT_Pirate ? allegiance : NAT_Pirate);
    Net_CmdSetCharacterId((unsigned char)g_player.appearance);
}

// The character's name as the intro's tables call it ("yerself" for the created character), the pick clamped into
// the pool.
static const char* PvpCharacterName(int characterId)
{
    return g_playerAppearanceInfos[PlayerAppearanceValidate(characterId)].name;
}

static const char* PvpFlagName(int flag)
{
    static const char* s_names[] = {"Spanish", "English", "French", "Dutch", "Pirate"};
    return s_names[flag < 0 ? 0 : (flag > 4 ? 4 : flag)];
}

static const char* PvpWhereText(int where)
{
    switch (where) {
    case NET_WHERE_MENU:
        return "at the main menu";
    case NET_WHERE_PVP_MENU:
        return "in the PvP menu";
    case NET_WHERE_BATTLE:
        return "in a battle";
    default:
        return "somewhere else";
    }
}

// The LAN addresses as the box shows them: as many as fit, cut at a comma, " ..." after.
static void PvpLanLine(const char* lanIps, char* out, int outLen)
{
    if (lanIps[0] == '\0') {
        snprintf(out, outLen, "(none found)");
        return;
    }
    if (strlen(lanIps) <= 56) {
        snprintf(out, outLen, "%s", lanIps);
        return;
    }
    char cut[64];
    snprintf(cut, sizeof cut, "%.*s", 56, lanIps);
    char* comma = strrchr(cut, ',');
    if (comma != NULL) {
        *comma = '\0';
    }
    snprintf(out, outLen, "%s ...", cut);
}

// The lobby's text: the session's own words first (the status carries what last happened, the peer's state while
// connected), then the options. The network's strings go in as %s arguments only -- a peer's name could hold a '%'.
static void PvpBuildLobbyText(char* text, int textLen, const NetView& v)
{
    char lan[80];
    PvpLanLine(v.lanIps, lan, sizeof lan);
    if (v.mode == NET_MODE_CONNECTED) {
        char ping[32];
        if (v.pingMs >= 0) {
            snprintf(ping, sizeof ping, "%d ms", v.pingMs);
        } else {
            snprintf(ping, sizeof ping, "measuring ...");
        }
        if (v.isHost) {
            // The host starts the battle (option 1); the guest waits for it (its spin picks the armed match up).
            snprintf(text, textLen,
                     "PvP Battle\n\n%s\nPlayer: %s\nCharacter: %s\nFlag: %s\nAddress: %s\nPing: %s\nThey are: %s\n\n Leave\n Start Battle\n Set Sail\n Back\n",
                     v.status, v.peerName, PvpCharacterName(v.peerCharacterId), PvpFlagName(v.peerFlag), v.peerAddr,
                     ping, PvpWhereText(v.peerWhere));
        } else {
            snprintf(text, textLen,
                     "PvP Battle\n\n%s\nPlayer: %s\nCharacter: %s\nFlag: %s\nAddress: %s\nPing: %s\nThey are: %s\n\nThe host starts the battle ...\n\n Leave\n Set Sail\n Back\n",
                     v.status, v.peerName, PvpCharacterName(v.peerCharacterId), PvpFlagName(v.peerFlag), v.peerAddr,
                     ping, PvpWhereText(v.peerWhere));
        }
    } else if (v.mode == NET_MODE_HOSTING) {
        snprintf(text, textLen, "PvP Battle\n\n%s\nWaiting for a player to join ...\n\nLAN: %s\n\n Cancel Hosting\n Back\n",
                 v.status, lan);
    } else if (v.mode == NET_MODE_JOINING) {
        snprintf(text, textLen, "PvP Battle\n\n%s\n\n Cancel\n Back\n", v.status);
    } else if (v.status[0] != '\0') {
        snprintf(text, textLen, "PvP Battle\n\n%s\nYou: %s\n\n Host A Game\n Join A Game\n Create Character\n Back\n",
                 v.status, v.myName);
    } else {
        snprintf(text, textLen, "PvP Battle\n\nYou: %s\n\n Host A Game\n Join A Game\n Create Character\n Back\n",
                 v.myName);
    }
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

// The roster pick (the list chunk): the host's saved characters as options, then a new character while a slot is
// free, then back. The host offered this roster because this joiner's device token matched no slot and it made no
// character; the pick decides who it plays. Once the pick is made (chooseSlot), the host's answer is waited through
// and Cancel backs out.
static void PvpBuildChooseText(char* text, int textLen, const NetView& v)
{
    if (v.chooseSlot != -2) {
        snprintf(text, textLen, "PvP Battle\n\n%s\nWaiting for the host ...\n\n Cancel\n", v.status);
        return;
    }
    char lines[1536];
    int n = 0;
    for (int i = 0; i < v.rosterCount; i++) {
        n += snprintf(lines + n, sizeof lines - (unsigned)n, " %s  (%s, %s)\n", v.roster[i].name,
                      PvpCharacterName(v.roster[i].characterId), PvpFlagName(v.roster[i].flag));
        if (n >= (int)sizeof lines - 1) {
            break;
        }
    }
    if (v.rosterFree > 0) {
        n += snprintf(lines + n, sizeof lines - (unsigned)n, " New Character\n");
    }
    snprintf(text, textLen,
             "PvP Battle\n\nThe host has these saved characters:\n%s\n Back\n", lines);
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

// The creation's cycler: the name is set for now, Left and Right pick the character (the signup sheet's pool,
// game/PlayerAppearance.h), Up and Down the nation (the wire's five flags, 0..4). The box is drawn by hand --
// ShowMessageBox cannot see the arrow keys -- over the menu's picture, the lobby's box's way. Returns 0 for back,
// 1 for accept, 2 to retype the name.
static int PvpCycleCharacter(const char* name, int* appearance, int* flag)
{
    FlushInput();
    int width = 0;
    int height = 0;
    NiTexturePtr background = LoadInterfaceTexture("pauseMenuBG.dds", 0, 0, &width, &height);
    if (width == DESIGN_WIDTH) {
        height = DESIGN_HEIGHT;
    } else if (width == 512) {
        height = 384;
    }
    int key = 0;
    do {
        char nameLine[96], charLine[96], natLine[96];
        snprintf(nameLine, sizeof nameLine, "Name: %s", name);
        snprintf(charLine, sizeof charLine, "Character: %s  (Left/Right)", PvpCharacterName(*appearance));
        snprintf(natLine, sizeof natLine, "Nation: %s  (Up/Down)", PvpFlagName(*flag));
        const char* lines[] = {"PvP Battle",
                               "",
                               "Create Character",
                               "",
                               nameLine,
                               charLine,
                               natLine,
                               "",
                               "Enter: accept   Backspace: name   Escape: back"};
        int nLines = (int)(sizeof lines / sizeof lines[0]);
        // The box sizes to the widest line and shrinks until the lines fit the screen (the address field's way).
        int size = PVP_MENU_TEXT_SIZE;
        int widest = 0;
        int totalHeight = 0;
        for (;;) {
            g_hudTextSize = size;
            int textHeight = (int)GetHudTextHeight(NULL, NULL);
            widest = 0;
            for (int i = 0; i < nLines; i++) {
                int w = (int)MeasureTextScaled(NULL, lines[i]);
                if (w > widest) {
                    widest = w;
                }
            }
            totalHeight = nLines * (textHeight + 8) - 8;
            if ((widest <= g_hudWidth - 48 && totalHeight <= g_hudHeight - 24) || size <= 50) {
                break;
            }
            size = size * 9 / 10;
        }
        DrawHudQuad(background, 0, 0, width, height, 0, 0, g_hudWidth, g_hudHeight, s_pvpWhite, 0);
#ifdef PIRATES_MODERN
        // Widescreen: the 4:3 backdrop centred with black bars.
        PillarboxFrame();
#endif
        g_hudTextSize = size;
        int frameWidth = widest + 24;
        int frameHeight = totalHeight + 24;
        int frameX = g_hudWidth / 2 - frameWidth / 2;
        int top = g_hudHeight / 2 - frameHeight / 2;
        DrawDialogFrame(frameWidth, frameHeight, frameX, top);
        int y = top + 12;
        for (int i = 0; i < nLines; i++) {
            DrawHudText(NULL, lines[i], frameX + 12, y, size, s_pvpWhite, HUD_ALIGN_LEFT, -1, 0);
            y += (int)GetHudTextHeight(NULL, NULL) + 8;
        }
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
        if (key >= INPUT_KEY_VIRTUAL) {
            int vk = key - INPUT_KEY_VIRTUAL;
            if (vk == VK_LEFT || vk == VK_RIGHT) {
                int delta = vk == VK_LEFT ? -1 : 1;
                *appearance = ((*appearance + delta) % PA_COUNT + PA_COUNT) % PA_COUNT;
                PlayMenuSound(MNS_ButtonClick);
            } else if (vk == VK_UP || vk == VK_DOWN) {
                int delta = vk == VK_UP ? -1 : 1;
                *flag = (*flag + delta + 5) % 5;
                PlayMenuSound(MNS_ButtonClick);
            }
            key = 0;
        } else if (key > 0 && key < INPUT_KEY_VIRTUAL) {
            if (key == MI_Escape) {
                PlayMenuSound(MNS_ButtonClick);
                return 0;
            } else if (key == MI_Enter) {
                QueuePlaySound2D(S2D_Generic_IFSelect, -1, -1, -1, NULL, -1.0f, -1);
                return 1;
            } else if (key == MI_Backspace) {
                PlayMenuSound(MNS_ButtonClick);
                return 2;
            }
        }
    } while (!g_bQuitting);
    return 0;
}

// Character creation for PvP (Phase 2, docs/features/multiplayer.md): the name first, then the cycler; the accept
// writes the session's identity and syncs it, so the lobby's "You:" line and the peer's box carry it from there.
// The battle's own ship stays the career's -- this is who the session says the player is, and it lives as long as
// the process. Escape backs out without touching what the session already sends.
static void PvpCreateCharacter(const char* currentName)
{
    char name[NET_NAME_LEN];
    bool typed = false;
    int appearance = s_pvpIdentity.created ? s_pvpIdentity.appearance : PlayerAppearanceValidate(g_player.appearance);
    int flag = s_pvpIdentity.created
                   ? s_pvpIdentity.flag
                   : (g_player.allegiance >= NAT_Spanish && g_player.allegiance <= NAT_Pirate ? g_player.allegiance
                                                                                              : NAT_Pirate);
    for (;;) {
        if (!PvpEnterText("PvP name:  ", false, typed ? name : currentName, name, sizeof name)) {
            return;
        }
        typed = true;
        int action = PvpCycleCharacter(name, &appearance, &flag);
        if (action == 2) {
            continue;  // retype the name, prefilled with what was typed
        }
        if (action == 0) {
            return;
        }
        s_pvpIdentity.created = true;
        strncpy(s_pvpIdentity.name, name, NET_NAME_LEN - 1);
        s_pvpIdentity.name[NET_NAME_LEN - 1] = '\0';
        s_pvpIdentity.appearance = appearance;
        s_pvpIdentity.flag = flag;
        PvpSyncIdentity();
        OutputDebugStringF("DIAG: PvpMenu created name=%s character=%d flag=%d\n", name, appearance,
                           flag);  // DIAG (local, not for commit)
        return;
    }
}

int RunPvpMenu()
{
    Net_SetWhere(NET_WHERE_PVP_MENU);
    PvpSyncIdentity();
    // Discovery on: the guest's list fills from the hosts' answers, and a host's own broadcasts do no harm.
    Net_CmdSetDiscovery(true);
    LoadMenuFonts();
    OutputDebugStringF("DIAG: PvpMenu enter\n");  // DIAG (local, not for commit)
    int state = PVP_STATE_LOBBY;
    int exitCode = PVP_EXIT_MENU;
    // The armed match id the guest has last acted on: the host's STATUS carries its armed match, and the guest's
    // copy is overwritten by every STATUS, so the guest acts on an id it has not played yet.
    unsigned int lastArmed = 0;
    char text[2048];
    for (;;) {
        NetView v;
        Net_GetView(&v);
        // The host's roster assigned this player a character (WELCOME carried it -- a returning player is loaded
        // as themselves): make the lobby's copy of the identity match, so "You:" and any later sync carry what the
        // host says the player is. Guarded on a mismatch, so it never clobbers a character made here.
        if (v.myCharacterAssigned &&
            (!s_pvpIdentity.created || strcmp(s_pvpIdentity.name, v.myName) != 0 ||
             s_pvpIdentity.appearance != (int)v.myCharacterId || s_pvpIdentity.flag != v.myFlag)) {
            s_pvpIdentity.created = true;
            strncpy(s_pvpIdentity.name, v.myName, NET_NAME_LEN - 1);
            s_pvpIdentity.name[NET_NAME_LEN - 1] = '\0';
            s_pvpIdentity.appearance = v.myCharacterId;
            s_pvpIdentity.flag = v.myFlag;
            OutputDebugStringF("DIAG: PvpMenu identity assigned name=%s char=%d flag=%d\n", v.myName, v.myCharacterId,
                               v.myFlag);  // DIAG (local, not for commit)
        }
        // The roster pick (the list chunk): while the host has offered its roster and this joiner is still joining,
        // the pick screen takes the lobby's place; once the host answers (WELCOME) or the pick is backed out of, the
        // lobby's screens do.
        if (v.selecting && v.mode == NET_MODE_JOINING) {
            state = PVP_STATE_CHOOSE;
        } else if (state == PVP_STATE_CHOOSE) {
            state = PVP_STATE_LOBBY;
        }
        if (state == PVP_STATE_JOIN) {
            PvpBuildJoinText(text, sizeof text, v);
        } else if (state == PVP_STATE_CHOOSE) {
            PvpBuildChooseText(text, sizeof text, v);
        } else {
            PvpBuildLobbyText(text, sizeof text, v);
        }
        g_hudTextSize = PVP_MENU_TEXT_SIZE;
        // ShowMessageBox reads its text from g_strBuffer; copy the lobby's in as it is. TextFormatter::SetText is
        // not for this: its format is the game's @ tokens, and the text here carries a peer's name and address.
        strncpy(g_strBuffer, text, sizeof(g_strBuffer) - 1);
        g_strBuffer[sizeof(g_strBuffer) - 1] = '\0';
        int width = (int)MeasureTextScaled(NULL, g_strBuffer);
        // The box spins while the session is in a state the player is waiting through: hosting for a join, joining
        // for the welcome, the connected guest watching for the host's armed match (it checks for a new armed id
        // each spin, and the ping reads live), the host's first moments connected until the ping reads, the join
        // screen while the network has found no games yet (so the list fills in by itself), and the roster pick
        // while the host's answer is waited through. Each spin rebuilds the text, so the screen follows the
        // session on its own; the connected host's box then stays put, so its choices keep the player's highlight.
        // The pick's browsing is the exception, the join list's way once the games are found: its box stays put so
        // the highlight the player sets survives to the enter (a spin's rebuild takes it away).
        bool spin = v.mode == NET_MODE_HOSTING
                    || (v.mode == NET_MODE_JOINING && !(state == PVP_STATE_CHOOSE && v.chooseSlot == -2))
                    || (v.mode == NET_MODE_CONNECTED && (!v.isHost || v.pingMs < 0))
                    || (state == PVP_STATE_JOIN && v.mode == NET_MODE_IDLE && v.nFound == 0);
        unsigned int timeoutMs = spin ? PVP_SPIN_MS : (unsigned int)g_msInMenu;
        int choice = ShowMessageBox(g_hudWidth / 2 - width / 2, PVP_MENU_Y | 1, "pauseMenuBG.dds", 0, timeoutMs,
                                    NULL, NULL, -1, false, false);
        OutputDebugStringF("DIAG: PvpMenu pass state=%d mode=%d host=%d ping=%d nFound=%d spin=%d choice=%d\n", state,
                           v.mode, v.isHost, v.pingMs, v.nFound, spin ? 1 : 0, choice);  // DIAG (local)
        if (choice == MBR_TIMED_OUT && spin) {
            if (v.mode == NET_MODE_CONNECTED && !v.isHost) {
                unsigned int id = Net_GetArmedId();
                if (id != 0 && id != lastArmed) {
                    int seed = 0, difficulty = 0, mirror = 0;
                    Net_GetArmedMatch(&seed, &difficulty, &mirror);
                    lastArmed = id;
                    OutputDebugStringF("DIAG: PvpMenu guest armed id=%u seed=%d diff=%d\n", id, seed,
                                       difficulty);  // DIAG (local)
                    int res = DoPvpBattle(id, seed, difficulty);
                    OutputDebugStringF("DIAG: PvpMenu guest DoPvpBattle id=%u returned %d\n", id, res);  // DIAG (local)
                }
            }
            continue;
        }
        if (state == PVP_STATE_JOIN) {
            if (choice >= 0 && choice < v.nFound) {
                Net_CmdJoin(v.found[choice].addr);
            } else if (choice == v.nFound) {
                char addr[PVP_ADDR_MAX + 1];
                if (PvpEnterText("Join address:  ", true, "", addr, sizeof addr)) {
                    Net_CmdJoin(addr);
                }
            }
            state = PVP_STATE_LOBBY;
            continue;
        }
        // The roster pick (the list chunk): a saved character to take over, a new one while a slot is free, or back.
        // The pick itself is the session's -- Net_CmdChoose starts the CHOOSE going out until the host's WELCOME --
        // and backing out leaves, which ends the host's wait at once.
        if (state == PVP_STATE_CHOOSE) {
            if (v.chooseSlot != -2) {
                // The pick is made and the host's answer is on its way: Cancel backs out, the spin's timeouts pass.
                if (choice == 0) {
                    Net_CmdLeave();
                    state = PVP_STATE_LOBBY;
                }
                continue;
            }
            if (choice >= 0 && choice < v.rosterCount) {
                Net_CmdChoose(choice);
            } else if (choice == v.rosterCount && v.rosterFree > 0) {
                Net_CmdChoose(-1);
            } else {
                Net_CmdLeave();
                state = PVP_STATE_LOBBY;
            }
            continue;
        }
        // The lobby's options: idle offers host, join and character creation; hosting, joining and connected offer
        // their one action and back (connected's host also Start Battle). Anything else (back, Escape, the timeout)
        // leaves the screen; the session stays as it was.
        bool back = false;
        if (choice == 0) {
            if (v.mode == NET_MODE_IDLE) {
                Net_CmdHost(NET_DEFAULT_PORT);
            } else {
                Net_CmdLeave();
            }
        } else if (v.mode == NET_MODE_CONNECTED && v.isHost && choice == 1) {
            // The host's start: the armed match at this side's world difficulty -- no per-battle question; the world
            // value is the difficulty (the overworld attack arms the same way) -- and the battle. The guest picks the
            // match up from its spin; DoPvpBattle disarms on the way out, so the next arm is a new id for both sides.
            int difficulty = g_difficulty;
            OutputDebugStringF("DIAG: PvpMenu difficulty=%d\n", difficulty);  // DIAG (local, not for commit)
            int seed = (int)GetElapsedTimeMs();
            unsigned int id = Net_CmdArmMatch(seed, difficulty);
            OutputDebugStringF("DIAG: PvpMenu host armed id=%u seed=%d\n", id, seed);  // DIAG (local)
            if (id != 0) {
                int res = DoPvpBattle(id, seed, difficulty);
                OutputDebugStringF("DIAG: PvpMenu host DoPvpBattle id=%u returned %d\n", id, res);  // DIAG (local)
            }
            continue;
        } else if (v.mode == NET_MODE_CONNECTED && choice == (v.isHost ? 2 : 1)) {
            // Set Sail (Phase 3's entry path): drop this player's character into the overworld. The session stays
            // connected -- the sailing loop feeds the flagship's presence -- and the career's own exit lands on the
            // main menu. The flag needs no change here: the flagship, this side's and the peer's, draws NAT_Pirate.
            g_player.appearance = (char)s_pvpIdentity.appearance;
            exitCode = PVP_EXIT_SAIL;
            break;
        } else if (choice == 1 && v.mode == NET_MODE_IDLE) {
            state = PVP_STATE_JOIN;
        } else if (choice == 2 && v.mode == NET_MODE_IDLE) {
            // Character creation for PvP: a screen of its own; the accept updates the session's identity, and the
            // next pass shows it in "You:".
            PvpCreateCharacter(v.myName);
            continue;
        } else {
            back = true;
        }
        if (back || g_bQuitting) {
            break;
        }
    }
    FreeMenuFonts();
    Net_CmdSetDiscovery(false);
    Net_SetWhere(NET_WHERE_MENU);
    OutputDebugStringF("DIAG: PvpMenu leave\n");  // DIAG (local, not for commit)
    return exitCode;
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
        if (choice == -1 || choice == MBR_ESCAPE) {
            // User cancelled or backed out.
            return 0;
        }
        // User picked a game (choice 0..nFound-1). Join it.
        if (choice >= 0 && choice < v.nFound) {
            Net_CmdJoin(v.found[choice].addr);
            // The session is now joining; the next loop iteration will wait for WELCOME.
        }
    }
}

#endif