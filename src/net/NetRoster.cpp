// The host's saved characters and this machine's device token (Phase 2, docs/features/multiplayer.md). Kept out of
// NetSession.cpp on purpose: the ini code below pulls in game/GameTypes.h and its <windows.h>, and the unity build
// places this file ahead of the session's in the net translation unit -- so the include order here is load-bearing
// (see the winsock2.h note below), not just this file's own business.
//
// Two small ini files beside the game's saves (GetUserGameDirectory), never a career save:
//   PvpDevice.ini -- [Device] Token, this machine's 16-hex-digit identity, made on first run.
//   PvpRoster.ini -- [Roster] the host's saved characters: Count, then Token0/Name0/Character0/Flag0, ...
// The roster is the host's to write; a guest never reads it (it sends its token in JOIN and is answered with the
// identity the host assigned).

#include "net/NetRoster.h"

#ifdef PIRATES_PVP

// The one safe order on Windows (NetSock.cpp's note): <winsock2.h> before <windows.h>. The core/ headers reach
// <windows.h> through game/GameTypes.h, and this file is first in the net unity TU (NetRoster.cpp, NetSession.cpp,
// NetSock.cpp) -- windows.h loaded here without winsock2.h first would pull in the old winsock.h, which then
// collides with the winsock2.h NetSock.cpp includes further down the same translation unit. (WinSock's BSD-compat
// s_net and friends are undef'ed in NetSession.cpp, which is where this file's s_net variable lives.)
#if defined(_WIN32)
#include <winsock2.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "core/FileStream.h"
#include "core/IniFile.h"
#include "core/String.h"

// ---- the device token

static char s_token[NET_TOKEN_LEN];
static bool s_tokenReady;

// 16 hex digits from a local xorshift, seeded from the clock and the tick count: enough spread that two machines
// making their first token at the same moment all but never collide. It deliberately does not touch rand() -- the
// token is made lazily, possibly mid-game, and the game's own random state must not move under it. A LAN bearer
// token, not a credential: anyone holding the file plays the character (the user's own caveat when this was
// designed).
static void net_token_make()
{
    unsigned int seed = (unsigned int)time(NULL) * 2654435761u + GetTickCount() + 1u;
    if (seed == 0) {
        seed = 1; // xorshift32 is stuck at zero
    }
    for (int i = 0; i < (NET_TOKEN_LEN - 1) / 2; i++) {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        snprintf(&s_token[i * 2], 3, "%02x", seed & 0xff);
    }
    s_token[NET_TOKEN_LEN - 1] = '\0';
}

const char* Net_TokenGet()
{
    if (!s_tokenReady) {
        s_tokenReady = true;
        s_token[0] = '\0';
        String path = GetUserGameDirectory();
        path += "PvpDevice.ini";
        IniFile ini;
        if (ini.Load(path.m_chars) && ini.SetGroup("Device")) {
            String token;
            if (ini.GetString("Token", &token) && token.Length() == NET_TOKEN_LEN - 1) {
                strcpy(s_token, token.m_chars);
            }
        }
        if (s_token[0] == '\0') {
            net_token_make();
            ini.AddGroup("Device");
            ini.PutString("Token", s_token);
            ini.Save(path.m_chars, false);
        }
    }
    return s_token;
}

// ---- the host's roster

static NetRosterSlot s_roster[NET_ROSTER_MAX];
static int s_nRoster;

static String net_roster_path()
{
    String path = GetUserGameDirectory();
    path += "PvpRoster.ini";
    return path;
}

static void net_roster_save()
{
    IniFile ini;
    ini.AddGroup("Roster");
    int count = s_nRoster;
    ini.PutInt("Count", &count);
    for (int i = 0; i < count; i++) {
        char key[32];
        snprintf(key, sizeof key, "Token%d", i);
        ini.PutString(key, s_roster[i].token);
        snprintf(key, sizeof key, "Name%d", i);
        ini.PutString(key, s_roster[i].name);
        snprintf(key, sizeof key, "Character%d", i);
        int characterId = (int)s_roster[i].characterId;
        ini.PutInt(key, &characterId);
        snprintf(key, sizeof key, "Flag%d", i);
        int flag = (int)s_roster[i].flag;
        ini.PutInt(key, &flag);
    }
    ini.Save(net_roster_path().m_chars, false);
}

void Net_RosterLoad()
{
    s_nRoster = 0;
    IniFile ini;
    if (!ini.Load(net_roster_path().m_chars) || !ini.SetGroup("Roster"))
        return;
    int count = 0;
    if (!ini.GetInt("Count", &count))
        return;
    if (count < 0)
        count = 0;
    if (count > NET_ROSTER_MAX)
        count = NET_ROSTER_MAX;
    for (int i = 0; i < count && s_nRoster < NET_ROSTER_MAX; i++) {
        char key[32];
        String token, name;
        int characterId = 0, flag = 0;
        snprintf(key, sizeof key, "Token%d", i);
        if (!ini.GetString(key, &token) || token.Length() == 0)
            continue; // a slot without a token is not a slot
        snprintf(key, sizeof key, "Name%d", i);
        ini.GetString(key, &name);
        snprintf(key, sizeof key, "Character%d", i);
        ini.GetInt(key, &characterId);
        snprintf(key, sizeof key, "Flag%d", i);
        ini.GetInt(key, &flag);
        NetRosterSlot* slot = &s_roster[s_nRoster++];
        strncpy(slot->token, token.m_chars, NET_TOKEN_LEN - 1);
        slot->token[NET_TOKEN_LEN - 1] = '\0';
        strncpy(slot->name, name.m_chars, NET_NAME_LEN - 1);
        slot->name[NET_NAME_LEN - 1] = '\0';
        slot->characterId = (unsigned char)(characterId & 0xff);
        slot->flag = (unsigned char)(flag < 0 ? 0 : (flag > 4 ? 4 : flag));
        slot->inUse = 0; // nobody is connected at start, whatever the file says
    }
}

int Net_RosterFind(const char* token)
{
    if (!token || token[0] == '\0')
        return -1;
    for (int i = 0; i < s_nRoster; i++)
        if (!strcmp(s_roster[i].token, token))
            return i;
    return -1;
}

int Net_RosterAssign(const char* token, const char* name, int characterId, int flag, int created)
{
    if (!token || token[0] == '\0')
        return -1;
    int i = Net_RosterFind(token);
    if (i >= 0) {
        if (created) {
            // The joiner made or chose this character this session: it wins, and the saved slot takes the new
            // identity. Otherwise the saved slot stays -- the host's save is the authority, and a returning player
            // is loaded as themselves whatever their machine currently proposes.
            strncpy(s_roster[i].name, name ? name : "", NET_NAME_LEN - 1);
            s_roster[i].name[NET_NAME_LEN - 1] = '\0';
            s_roster[i].characterId = (unsigned char)(characterId & 0xff);
            s_roster[i].flag = (unsigned char)(flag < 0 ? 0 : (flag > 4 ? 4 : flag));
        }
    } else {
        if (s_nRoster >= NET_ROSTER_MAX)
            return -1; // the roster is full
        i = s_nRoster++;
        NetRosterSlot* slot = &s_roster[i];
        strncpy(slot->token, token, NET_TOKEN_LEN - 1);
        slot->token[NET_TOKEN_LEN - 1] = '\0';
        strncpy(slot->name, name ? name : "", NET_NAME_LEN - 1);
        slot->name[NET_NAME_LEN - 1] = '\0';
        slot->characterId = (unsigned char)(characterId & 0xff);
        slot->flag = (unsigned char)(flag < 0 ? 0 : (flag > 4 ? 4 : flag));
        slot->inUse = 0;
    }
    net_roster_save();
    return i;
}

void Net_RosterSetInUse(int slot, int on)
{
    if (slot >= 0 && slot < s_nRoster)
        s_roster[slot].inUse = on ? 1 : 0;
}

int Net_RosterCount()
{
    return s_nRoster;
}

void Net_RosterGet(int slot, NetRosterSlot* out)
{
    if (out == NULL)
        return;
    if (slot >= 0 && slot < s_nRoster) {
        *out = s_roster[slot];
    } else {
        memset(out, 0, sizeof *out);
    }
}

#endif