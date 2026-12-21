#include "platform/HeadlessScript.h"
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
#include "platform/SdlHost.h"
#endif

#ifdef PIRATES_MODERN
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_joystick.h>

#include "cheats/CheatCommands.h"
#include "menu/MainMenu.h"
#include "platform/Application.h"
#include "render/Renderer.h"

#include <NiD3DRenderState.h>

namespace {

const int CMD_TEXT_CAPACITY = 160;
const int CMD_QUEUE_CAPACITY = 32;

struct HeadlessAction {
    DWORD timeMs;
    char verb[8];
    char arg[MAX_PATH];  // a `shot`'s path rides here: the old 32 bytes silently truncated an absolute one
    int x;
    int y;
    float fx;  // `stick`'s x and y, `trigger`'s value
    float fy;
    char text[CMD_TEXT_CAPACITY];  // a `cmd` action's line
};

static_assert(HEADLESS_PAD_BUTTONS == SDL_GAMEPAD_BUTTON_TOUCHPAD + 1,
              "the script's pad has SDL's standard buttons");
static_assert(HEADLESS_PAD_AXES == SDL_GAMEPAD_AXIS_COUNT, "the script's pad has SDL's axes");

HWND s_headlessWindow;
HeadlessAction* s_headlessActions;
int s_headlessActionCount;
volatile LONG s_headlessHeld[256];
// A `shot` action's file, taken by the next HeadlessCaptureFrame.
CRITICAL_SECTION s_shotLock;
char s_shotPath[MAX_PATH];
bool s_bShotLockReady;
// `cmd` lines waiting for the game's thread (RunHeadlessCommands), under s_shotLock.
char s_commandQueue[CMD_QUEUE_CAPACITY][CMD_TEXT_CAPACITY];
int s_commandsQueued;
// The script's gamepad (GetHeadlessPad): its buttons, its axes (the triggers at rest), and pulled out.
volatile LONG s_padButtons;
volatile LONG s_padTapped;  // the buttons pressed since the last GetHeadlessPad
volatile LONG s_padAxes[HEADLESS_PAD_AXES] = {0, 0, 0, 0, SDL_JOYSTICK_AXIS_MIN, SDL_JOYSTICK_AXIS_MIN};
volatile LONG s_bPadUnplugged;
// The pad family it reports (`pad xbox`, `pad playstation`, `pad nintendo`, `pad deck`, `pad steamvirtual`), as its
// USB ids: HEADLESS_PAD_FAMILY_*.
volatile LONG s_padFamily;

// A `pad` action's button name: its SDL_GamepadButton, -1 for none.
int HeadlessPadButton(const char* name) {
    static const struct {
        const char* name;
        int button;
    } s_names[] = {
        {"a", SDL_GAMEPAD_BUTTON_SOUTH}, {"b", SDL_GAMEPAD_BUTTON_EAST}, {"x", SDL_GAMEPAD_BUTTON_WEST},
        {"y", SDL_GAMEPAD_BUTTON_NORTH}, {"black", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
        {"white", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER}, {"start", SDL_GAMEPAD_BUTTON_START},
        {"back", SDL_GAMEPAD_BUTTON_BACK}, {"lthumb", SDL_GAMEPAD_BUTTON_LEFT_STICK},
        {"rthumb", SDL_GAMEPAD_BUTTON_RIGHT_STICK}, {"up", SDL_GAMEPAD_BUTTON_DPAD_UP},
        {"down", SDL_GAMEPAD_BUTTON_DPAD_DOWN}, {"left", SDL_GAMEPAD_BUTTON_DPAD_LEFT},
        {"right", SDL_GAMEPAD_BUTTON_DPAD_RIGHT}, {"misc1", SDL_GAMEPAD_BUTTON_MISC1},
        {"rpaddle1", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1}, {"lpaddle1", SDL_GAMEPAD_BUTTON_LEFT_PADDLE1},
        {"rpaddle2", SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2}, {"lpaddle2", SDL_GAMEPAD_BUTTON_LEFT_PADDLE2},
        {"touchpad", SDL_GAMEPAD_BUTTON_TOUCHPAD},
    };
    for (const auto& entry : s_names) {
        if (_stricmp(entry.name, name) == 0) {
            return entry.button;
        }
    }
    return -1;
}

// -1..1 as an SDL stick axis; a trigger's 0..1 as SDL's full-range trigger axis.
LONG HeadlessStickAxis(float value) {
    value = value < -1.0f ? -1.0f : value > 1.0f ? 1.0f : value;
    return (LONG)(value * 32767.0f);
}

LONG HeadlessTriggerAxis(float value) {
    value = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
    return (LONG)(SDL_JOYSTICK_AXIS_MIN + value * 65535.0f);
}

int HeadlessVirtualKey(const char* name) {
    static const struct {
        const char* name;
        int key;
    } s_names[] = {
        {"enter", VK_RETURN}, {"return", VK_RETURN}, {"escape", VK_ESCAPE}, {"space", VK_SPACE}, {"up", VK_UP}, {"down", VK_DOWN},
        {"left", VK_LEFT}, {"right", VK_RIGHT}, {"tab", VK_TAB}, {"shift", VK_SHIFT}, {"control", VK_CONTROL},
        {"pageup", VK_PRIOR}, {"pagedown", VK_NEXT}, {"home", VK_HOME}, {"end", VK_END},
        {"clear", VK_CLEAR}, {"console", VK_OEM_3}, {"printscreen", VK_SNAPSHOT},
    };
    for (const auto& entry : s_names) {
        if (_stricmp(entry.name, name) == 0) {
            return entry.key;
        }
    }
    if ((name[0] == 'f' || name[0] == 'F') && name[1] >= '1' && name[1] <= '9') {
        char* end;
        long number = strtol(name + 1, &end, 10);
        if (*end == '\0' && number >= 1 && number <= 12) {
            return VK_F1 + (int)number - 1;
        }
        return 0;
    }
    if (_strnicmp(name, "numpad", 6) == 0 && name[6] >= '0' && name[6] <= '9') {
        // The key the pad posts with Num Lock off, as the game keeps it (SetNumLock; platform/SdlKeys.h), so scripts
        // drive what real keys drive. VK_NUMPADn is read by no game code.
        static const int padKeys[10] = {VK_INSERT, VK_END, VK_DOWN, VK_NEXT, VK_LEFT, VK_CLEAR, VK_RIGHT, VK_HOME, VK_UP, VK_PRIOR};
        return padKeys[name[6] - '0'];
    }
    if (name[0] != '\0' && name[1] == '\0') {
        char c = name[0];
        if (c >= 'a' && c <= 'z') {
            c = c - 'a' + 'A';
        }
        return (unsigned char)c;
    }
    return 0;
}

void HeadlessLog(const char* format, ...) {
    char text[256];
    va_list args;
    va_start(args, format);
    _vsnprintf(text, sizeof(text) - 2, format, args);
    va_end(args);
    text[sizeof(text) - 2] = '\0';
    strcat(text, "\n");
    OutputDebugStringA(text);
}

// A script error: said on stderr and in the debug log, the script stopped, the game closed, the exit code non-zero.
volatile LONG s_bHeadlessFailed;
void HeadlessFail(const char* what, const char* name) {
    HeadlessLog("headless: %s %s", what, name);
    fprintf(stderr, "headless: script error: %s %s\n", what, name);
    fflush(stderr);
    InterlockedExchange(&s_bHeadlessFailed, 1);
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    SdlPostMessage(WM_CLOSE, 0, 0);
#else
    PostMessageA(s_headlessWindow, WM_CLOSE, 0, 0);
#endif
}

void HeadlessKey(int key, bool down) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    UINT scan = SdlMapVirtualKey(key, MAPVK_VK_TO_VSC);
#else
    UINT scan = MapVirtualKeyA(key, MAPVK_VK_TO_VSC);
#endif
    LPARAM lParam = 1 | (scan << 16) | (down ? 0 : (3u << 30));
    InterlockedExchange(&s_headlessHeld[key & 0xff], down ? 1 : 0);
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    SdlPostMessage(down ? WM_KEYDOWN : WM_KEYUP, key, lParam);
#else
    PostMessageA(s_headlessWindow, down ? WM_KEYDOWN : WM_KEYUP, key, lParam);
#endif
}

// The script's clock: the machine's, or in a /seed= run the simulated one (SdlHost.h), which the script's thread
// sleeps on in lockstep with the game's frames.
static DWORD ScriptNow() {
#if defined(PIRATES_MACOS)
    if (SimClockEnabled()) {
        return SimClockScriptNow();
    }
#endif
    return GetTickCount();
}

static void ScriptSleep(DWORD milliseconds) {
#if defined(PIRATES_MACOS)
    if (SimClockEnabled()) {
        SimClockScriptSleep(milliseconds);
        return;
    }
#endif
    Sleep(milliseconds);
}

DWORD HeadlessScriptRun() {
    DWORD start = ScriptNow();
    LONG seen[HEADLESS_SIGNAL_COUNT] = {};
    for (int i = 0; i < s_headlessActionCount; i++) {
        const HeadlessAction& action = s_headlessActions[i];
        DWORD now = ScriptNow() - start;
        if (action.timeMs > now) {
            ScriptSleep(action.timeMs - now);
        }
        HeadlessLog("headless: %u ms: %s %s %d %d", action.timeMs, action.verb, action.arg, action.x, action.y);
        if (strcmp(action.verb, "wait") == 0) {
            // Until the signal has been raised once more than at the previous wait on it (or the timeout); the
            // script's clock then restarts at this action's time.
            int index = atoi(action.arg) & (HEADLESS_SIGNAL_COUNT - 1);
            DWORD timeout = action.x > 0 ? (DWORD)action.x : 120000;
            DWORD began = ScriptNow();
            while (g_headlessSignals[index] <= seen[index] && ScriptNow() - began < timeout) {
                ScriptSleep(20);
            }
            if (g_headlessSignals[index] > seen[index]) {
                seen[index]++;
                HeadlessLog("headless: signal %d (%ld) after %u ms", index, seen[index], ScriptNow() - began);
            } else {
                HeadlessLog("headless: wait %d timed out after %u ms", index, timeout);
            }
            start = ScriptNow() - action.timeMs;
            continue;
        }
        if (strcmp(action.verb, "key") == 0 || strcmp(action.verb, "hold") == 0) {
            int key = HeadlessVirtualKey(action.arg);
            if (key == 0) {
                HeadlessFail("unknown key", action.arg);
                return 1;
            }
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
            // The SDL host calls the window procedure with no TranslateMessage, so the character Windows makes of a
            // key that types no text (as SdlHost does for a real key) comes from here, in one step with the key
            // down: the menus take their Enter, Escape and Space as characters.
            WPARAM character = key == VK_RETURN ? '\r' : key == VK_ESCAPE ? 27 : key == VK_TAB ? '\t'
                : key == VK_SPACE ? ' ' : 0;
            if (character != 0 && strcmp(action.verb, "key") == 0) {
                UINT scan = SdlMapVirtualKey(key, MAPVK_VK_TO_VSC);
                InterlockedExchange(&s_headlessHeld[key & 0xff], 1);
                SdlPostMessagePair(WM_KEYDOWN, key, 1 | (scan << 16), WM_CHAR, character, 1);
            } else
#endif
            HeadlessKey(key, true);
            if (key >= '0' && key <= 'Z' && strcmp(action.verb, "key") == 0) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
                SdlPostMessage(WM_CHAR, action.arg[0], 1);
#else
                PostMessageA(s_headlessWindow, WM_CHAR, action.arg[0], 1);
#endif
            }
            ScriptSleep(strcmp(action.verb, "hold") == 0 ? action.x : 50);
            HeadlessKey(key, false);
        } else if (strcmp(action.verb, "repeat") == 0) {
            // A key held since before this action: the keyboard's auto-repeat, WM_KEYDOWN with the previous-state
            // bit (30) set, every 33 ms for the time, then WM_KEYUP.
            int key = HeadlessVirtualKey(action.arg);
            if (key == 0) {
                HeadlessFail("unknown key", action.arg);
                return 1;
            }
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
            UINT scan = SdlMapVirtualKey(key, MAPVK_VK_TO_VSC);
#else
            UINT scan = MapVirtualKeyA(key, MAPVK_VK_TO_VSC);
#endif
            InterlockedExchange(&s_headlessHeld[key & 0xff], 1);
            for (DWORD began = ScriptNow(); ScriptNow() - began < (DWORD)action.x;) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
                SdlPostMessage(WM_KEYDOWN, key, 1 | (scan << 16) | (1u << 30));
#else
                PostMessageA(s_headlessWindow, WM_KEYDOWN, key, 1 | (scan << 16) | (1u << 30));
#endif
                ScriptSleep(33);
            }
            HeadlessKey(key, false);
        } else if (strcmp(action.verb, "char") == 0) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
            SdlPostMessage(WM_CHAR, (unsigned char)action.arg[0], 1);
#else
            PostMessageA(s_headlessWindow, WM_CHAR, (unsigned char)action.arg[0], 1);
#endif
        } else if (strcmp(action.verb, "click") == 0) {
            LPARAM point = MAKELPARAM(action.x, action.y);
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
            SdlPostMessage(WM_MOUSEMOVE, 0, point);
#else
            PostMessageA(s_headlessWindow, WM_MOUSEMOVE, 0, point);
#endif
            ScriptSleep(50);
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
            SdlPostMessage(WM_LBUTTONDOWN, MK_LBUTTON, point);
#else
            PostMessageA(s_headlessWindow, WM_LBUTTONDOWN, MK_LBUTTON, point);
#endif
            ScriptSleep(50);
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
            SdlPostMessage(WM_LBUTTONUP, 0, point);
#else
            PostMessageA(s_headlessWindow, WM_LBUTTONUP, 0, point);
#endif
        } else if (strcmp(action.verb, "move") == 0) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
            SdlPostMessage(WM_MOUSEMOVE, 0, MAKELPARAM(action.x, action.y));
#else
            PostMessageA(s_headlessWindow, WM_MOUSEMOVE, 0, MAKELPARAM(action.x, action.y));
#endif
        } else if (strcmp(action.verb, "wheel") == 0) {
            // WM_MOUSEWHEEL carries the screen point; one notch per message, negative: towards the user (down).
            POINT point = {action.x, action.y};
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
            SdlClientToScreen(&point);
#else
            ClientToScreen(s_headlessWindow, &point);
#endif
            int notches = atoi(action.arg);
            for (int notch = 0; notch < abs(notches); notch++) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
                SdlPostMessage(WM_MOUSEWHEEL,
#else
                PostMessageA(s_headlessWindow, WM_MOUSEWHEEL,
#endif
                             MAKEWPARAM(0, (WORD)(short)(notches < 0 ? -WHEEL_DELTA : WHEEL_DELTA)),
                             MAKELPARAM(point.x, point.y));
                ScriptSleep(50);
            }
        } else if (strcmp(action.verb, "paddown") == 0 || strcmp(action.verb, "padup") == 0) {
            int button = HeadlessPadButton(action.arg);
            if (button < 0) {
                HeadlessFail("unknown pad button", action.arg);
                return 1;
            } else if (strcmp(action.verb, "paddown") == 0) {
                InterlockedOr(&s_padButtons, 1 << button);
                InterlockedOr(&s_padTapped, 1 << button);
            } else {
                InterlockedAnd(&s_padButtons, ~(1 << button));
            }
        } else if (strcmp(action.verb, "pad") == 0) {
            if (_stricmp(action.arg, "unplug") == 0 || _stricmp(action.arg, "plug") == 0) {
                InterlockedExchange(&s_bPadUnplugged, _stricmp(action.arg, "unplug") == 0 ? 1 : 0);
                continue;
            }
            if (_stricmp(action.arg, "xbox") == 0) {
                InterlockedExchange(&s_padFamily, HEADLESS_PAD_FAMILY_Xbox);
                continue;
            }
            if (_stricmp(action.arg, "playstation") == 0) {
                InterlockedExchange(&s_padFamily, HEADLESS_PAD_FAMILY_PlayStation);
                continue;
            }
            if (_stricmp(action.arg, "nintendo") == 0) {
                InterlockedExchange(&s_padFamily, HEADLESS_PAD_FAMILY_Nintendo);
                continue;
            }
            if (_stricmp(action.arg, "deck") == 0) {
                InterlockedExchange(&s_padFamily, HEADLESS_PAD_FAMILY_SteamDeck);
                continue;
            }
            if (_stricmp(action.arg, "steamvirtual") == 0) {
                InterlockedExchange(&s_padFamily, HEADLESS_PAD_FAMILY_SteamVirtual);
                continue;
            }
            int button = HeadlessPadButton(action.arg);
            if (button < 0) {
                HeadlessFail("unknown pad button", action.arg);
                return 1;
            }
            InterlockedOr(&s_padButtons, 1 << button);
            InterlockedOr(&s_padTapped, 1 << button);
            ScriptSleep(action.x > 0 ? (DWORD)action.x : 100);
            InterlockedAnd(&s_padButtons, ~(1 << button));
        } else if (strcmp(action.verb, "stick") == 0) {
            // y up, as the game's thumbs; SDL's is down.
            bool left = _stricmp(action.arg, "left") == 0;
            int axisX = left ? SDL_GAMEPAD_AXIS_LEFTX : SDL_GAMEPAD_AXIS_RIGHTX;
            int axisY = left ? SDL_GAMEPAD_AXIS_LEFTY : SDL_GAMEPAD_AXIS_RIGHTY;
            InterlockedExchange(&s_padAxes[axisX], HeadlessStickAxis(action.fx));
            InterlockedExchange(&s_padAxes[axisY], HeadlessStickAxis(-action.fy));
            // A time of 0 leaves the stick there (for a chord with the actions that follow) until it is set again.
            if (action.x > 0) {
                ScriptSleep((DWORD)action.x);
                InterlockedExchange(&s_padAxes[axisX], 0);
                InterlockedExchange(&s_padAxes[axisY], 0);
            }
        } else if (strcmp(action.verb, "trigger") == 0) {
            int axis =
                _stricmp(action.arg, "left") == 0 ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
            InterlockedExchange(&s_padAxes[axis], HeadlessTriggerAxis(action.fx));
            if (action.x > 0) {
                ScriptSleep((DWORD)action.x);
                InterlockedExchange(&s_padAxes[axis], SDL_JOYSTICK_AXIS_MIN);
            }
        } else if (strcmp(action.verb, "quit") == 0) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
            SdlPostMessage(WM_CLOSE, 0, 0);
#else
            PostMessageA(s_headlessWindow, WM_CLOSE, 0, 0);
#endif
        } else if (strcmp(action.verb, "shot") == 0) {
            EnterCriticalSection(&s_shotLock);
            strncpy(s_shotPath, action.arg, sizeof(s_shotPath) - 1);
            s_shotPath[sizeof(s_shotPath) - 1] = '\0';
            LeaveCriticalSection(&s_shotLock);
        } else if (strcmp(action.verb, "cmd") == 0) {
            EnterCriticalSection(&s_shotLock);
            if (s_commandsQueued < CMD_QUEUE_CAPACITY) {
                strcpy(s_commandQueue[s_commandsQueued++], action.text);
            } else {
                HeadlessLog("headless: cmd queue full");
            }
            LeaveCriticalSection(&s_shotLock);
        } else {
            HeadlessFail("unknown verb", action.verb);
            return 1;
        }
    }
    HeadlessLog("headless: script done");
    return 0;
}

DWORD WINAPI HeadlessScriptThread(void*) {
    DWORD result = HeadlessScriptRun();
#if defined(PIRATES_MACOS)
    if (SimClockEnabled()) {
        SimClockScriptEnd();
    }
#endif
    return result;
}

// The game polls held keys (steering, Shift, Ctrl) with GetAsyncKeyState, which posted messages do not reach, and
// SendInput would reach the user's own keyboard state. So for a scripted run the exe's own import of
// GetAsyncKeyState is pointed here: the script's held keys, or what Windows says.
typedef SHORT(WINAPI* GetAsyncKeyStateFn)(int key);
GetAsyncKeyStateFn s_systemGetAsyncKeyState;

SHORT WINAPI HeadlessGetAsyncKeyState(int key) {
    if (s_headlessHeld[key & 0xff] != 0) {
        return (SHORT)0x8000;
    }
    return s_systemGetAsyncKeyState(key);
}

#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
// There is no import to redirect: platform/SdlHost's key state asks the script first.
SHORT HeadlessHeldKey(int key) {
    return s_headlessHeld[key & 0xff] != 0 ? (SHORT)0x8000 : 0;
}

void HookPolledKeys() {
    SdlSetKeyHook(HeadlessHeldKey);
    HeadlessLog("headless: GetAsyncKeyState redirected");
}
#else
void HookPolledKeys() {
    BYTE* image = (BYTE*)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(image + ((IMAGE_DOS_HEADER*)image)->e_lfanew);
    const IMAGE_DATA_DIRECTORY& directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    void* target = (void*)GetProcAddress(GetModuleHandleA("user32.dll"), "GetAsyncKeyState");
    s_systemGetAsyncKeyState = (GetAsyncKeyStateFn)target;
    for (IMAGE_IMPORT_DESCRIPTOR* import = (IMAGE_IMPORT_DESCRIPTOR*)(image + directory.VirtualAddress);
         import->Name != 0; import++) {
        for (IMAGE_THUNK_DATA* thunk = (IMAGE_THUNK_DATA*)(image + import->FirstThunk); thunk->u1.Function != 0;
             thunk++) {
            if ((void*)thunk->u1.Function == target) {
                DWORD protection;
                VirtualProtect(&thunk->u1.Function, sizeof(thunk->u1.Function), PAGE_READWRITE, &protection);
                thunk->u1.Function = (ULONG_PTR)HeadlessGetAsyncKeyState;
                VirtualProtect(&thunk->u1.Function, sizeof(thunk->u1.Function), protection, &protection);
                HeadlessLog("headless: GetAsyncKeyState redirected");
            }
        }
    }
}
#endif

}  // namespace

volatile LONG g_headlessSignals[HEADLESS_SIGNAL_COUNT];

int HeadlessExitCode() {
    return s_bHeadlessFailed != 0 ? 3 : 0;
}

void StartHeadlessScript(HWND window, const char* commandLine) {
    // Test runs only (render oracle): PIRATES_D3DX_RESYNC=0 leaves the engine's state cache as D3DX's state blocks
    // leave it, as the original does (engine_changes.md 14), to compare the original's accidental states.
    const char* resync = getenv("PIRATES_D3DX_RESYNC");
    if (resync != NULL && resync[0] == '0') {
        NiD3DRenderState::ms_bResyncAfterD3DX = false;
        HeadlessLog("headless: D3DX state resync off");
    }
    const char* option = strstr(commandLine, "/script=");
    if (option == NULL) {
        return;
    }
    char path[MAX_PATH];
    const char* name = option + strlen("/script=");
    size_t length = strcspn(name, " ");
    if (length >= sizeof(path)) {
        return;
    }
    memcpy(path, name, length);
    path[length] = '\0';
    FILE* file = fopen(path, "r");
    if (file == NULL) {
        HeadlessFail("cannot open script", path);  // exit code 3, not a silent run without input
        return;
    }
    int capacity = 64;
    s_headlessActions = (HeadlessAction*)malloc(capacity * sizeof(HeadlessAction));
    DWORD previous = 0;
    char line[640];  // a `shot`'s MAX_PATH arg plus the time, verb and numbers; fgets would split a longer line
    int lineNumber = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        lineNumber++;
        char* comment = strchr(line, '#');
        if (comment != NULL) {
            *comment = '\0';
        }
        char timeText[16];
        HeadlessAction action = {};
        int fields = sscanf(line, "%15s %7s %255s %d %d", timeText, action.verb, action.arg, &action.x, &action.y);
        if (fields < 2) {
            continue;
        }
        if (strcmp(action.verb, "click") == 0 || strcmp(action.verb, "move") == 0) {
            sscanf(line, "%15s %7s %d %d", timeText, action.verb, &action.x, &action.y);
        } else if (strcmp(action.verb, "stick") == 0) {
            sscanf(line, "%15s %7s %255s %f %f %d", timeText, action.verb, action.arg, &action.fx, &action.fy,
                   &action.x);
        } else if (strcmp(action.verb, "trigger") == 0) {
            sscanf(line, "%15s %7s %255s %f %d", timeText, action.verb, action.arg, &action.fx, &action.x);
        } else if (strcmp(action.verb, "cmd") == 0) {
            // The rest of the line, as typed into the console.
            const char* rest = strstr(line, "cmd") + strlen("cmd");
            rest += strspn(rest, " \t");
            strncpy(action.text, rest, sizeof(action.text) - 1);
            action.text[strcspn(action.text, "\r\n")] = '\0';
        }
        DWORD time = (DWORD)strtoul(timeText + (timeText[0] == '+'), NULL, 10);
        action.timeMs = timeText[0] == '+' ? previous + time : time;
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        // Actions run in file order, so a time before the previous one's would only wait (a linger, or a burst
        // collapsed): a script error instead (equal times are fine).
        if (action.timeMs < previous) {
            char what[96];
            snprintf(what, sizeof(what), "line %d: time %lu ms is before the previous action's %lu ms", lineNumber,
                     (unsigned long)action.timeMs, (unsigned long)previous);
            fclose(file);
            HeadlessFail("timestamp out of order,", what);
            return;
        }
#endif
        previous = action.timeMs;
        if (s_headlessActionCount == capacity) {
            capacity *= 2;
            s_headlessActions = (HeadlessAction*)realloc(s_headlessActions, capacity * sizeof(HeadlessAction));
        }
        s_headlessActions[s_headlessActionCount++] = action;
    }
    fclose(file);
    s_headlessWindow = window;
    InitializeCriticalSection(&s_shotLock);
    s_bShotLockReady = true;
    HookPolledKeys();
    HeadlessLog("headless: %d actions from %s", s_headlessActionCount, path);
#if defined(PIRATES_MACOS)
    if (SimClockEnabled()) {
        SimClockScriptBegin();  // armed here, before the thread exists, so the game's first frame is already in lockstep
    }
#endif
    CloseHandle(CreateThread(NULL, 0, HeadlessScriptThread, NULL, 0, NULL));
}

int HeadlessMainMenuAction() {
    static bool s_headlessModeTaken;
    if (s_headlessModeTaken || !g_bHeadlessTest) {
        return -1;
    }
    s_headlessModeTaken = true;
    const char* option = strstr(GetCommandLineA(), "/mode=");
    if (option == NULL) {
        return -1;
    }
    option += strlen("/mode=");
    static const struct {
        const char* name;
        int action;
    } s_modes[] = {
        {"duel", MMA_DuelTest}, {"sneak", MMA_SneakDemo}, {"shipbattle", MMA_ShipBattleTest},
        {"dance", MMA_DanceTest}, {"landbattle", MMA_LandBattleTest}, {"quickstart", MMA_QuickStart},
        {"pedia", MMA_Pedia},
    };
    for (const auto& mode : s_modes) {
        size_t length = strlen(mode.name);
        if (_strnicmp(option, mode.name, length) == 0 && (option[length] == ' ' || option[length] == '\0')) {
            HeadlessLog("headless: main menu -> %s", mode.name);
            return mode.action;
        }
    }
    HeadlessLog("headless: unknown /mode");
    return -1;
}

namespace {
class HeadlessCheatOutput : public CheatOutput {
public:
    virtual void Line(const char* text) {
        HeadlessLog("headless: cmd> %s", text);
    }
};
}  // namespace

bool RunHeadlessCommands() {
    if (!s_bShotLockReady) {
        return false;
    }
    bool ran = false;
    for (;;) {
        char line[CMD_TEXT_CAPACITY];
        EnterCriticalSection(&s_shotLock);
        bool any = s_commandsQueued != 0;
        if (any) {
            strcpy(line, s_commandQueue[0]);
            memmove(s_commandQueue[0], s_commandQueue[1], (s_commandsQueued - 1) * sizeof(s_commandQueue[0]));
            s_commandsQueued--;
        }
        LeaveCriticalSection(&s_shotLock);
        if (!any) {
            return ran;
        }
        HeadlessLog("headless: cmd %s", line);
        HeadlessCheatOutput out;
        RunCheatCommand(line, out);
        ran = true;
    }
}

void GetHeadlessPad(HeadlessPadState* state) {
    // In this order (the script sets the button, then notes the tap): a tap seen here has its button set already.
    state->tapped = (unsigned int)InterlockedExchange(&s_padTapped, 0);
    state->buttons = (unsigned int)s_padButtons;
    for (int axis = 0; axis < HEADLESS_PAD_AXES; axis++) {
        state->axes[axis] = (short)s_padAxes[axis];
    }
    state->plugged = s_bPadUnplugged == 0;
    state->family = (int)s_padFamily;
}

bool HeadlessKeyHeld(int virtualKey) {
    return s_headlessHeld[virtualKey & 0xff] != 0;
}

void HeadlessCaptureFrame() {
#if defined(PIRATES_MACOS)
    SimClockFrame();  // a /seed= run's clock moves on by a frame here
#endif
    if (!s_bShotLockReady) {
        return;
    }
    char path[sizeof(s_shotPath)];
    EnterCriticalSection(&s_shotLock);
    strncpy(path, s_shotPath, sizeof(path) - 1);
    path[sizeof(path) - 1] = '\0';
    s_shotPath[0] = '\0';
    LeaveCriticalSection(&s_shotLock);
    if (path[0] == '\0') {
        return;
    }
    LPDIRECT3DDEVICE9 device = GetD3DDevice();
    IDirect3DSurface9* back = NULL;
    IDirect3DSurface9* copy = NULL;
    D3DSURFACE_DESC desc;
    if (FAILED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back))) {
        HeadlessLog("headless: shot %s: no back buffer", path);
        return;
    }
    back->GetDesc(&desc);
    if (desc.MultiSampleType != D3DMULTISAMPLE_NONE) {
        // GetRenderTargetData does not take a multisampled surface: resolved into a plain one first.
        IDirect3DSurface9* resolved = NULL;
        HRESULT made = device->CreateRenderTarget(desc.Width, desc.Height, desc.Format, D3DMULTISAMPLE_NONE, 0, FALSE,
                                                  &resolved, NULL);
        if (SUCCEEDED(made)) {
            made = device->StretchRect(back, NULL, resolved, NULL, D3DTEXF_NONE);
        }
        back->Release();
        back = resolved;
        if (FAILED(made)) {
            HeadlessLog("headless: shot %s: resolve failed %08x", path, (unsigned)made);
            if (back != NULL) {
                back->Release();
            }
            return;
        }
    }
    HRESULT hr = device->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &copy,
                                                     NULL);
    if (SUCCEEDED(hr)) {
        hr = device->GetRenderTargetData(back, copy);
    }
    D3DLOCKED_RECT locked;
    if (SUCCEEDED(hr)) {
        hr = copy->LockRect(&locked, NULL, D3DLOCK_READONLY);
    }
    if (FAILED(hr)) {
        HeadlessLog("headless: shot %s: copy failed %08x (format %d)", path, (unsigned)hr, (int)desc.Format);
    } else {
        FILE* file = fopen(path, "wb");
        if (file != NULL) {
            unsigned int stride = (desc.Width * 3 + 3) & ~3u;
            BITMAPFILEHEADER fileHeader = {};
            BITMAPINFOHEADER info = {};
            fileHeader.bfType = 0x4d42;
            fileHeader.bfOffBits = sizeof(fileHeader) + sizeof(info);
            fileHeader.bfSize = fileHeader.bfOffBits + stride * desc.Height;
            info.biSize = sizeof(info);
            info.biWidth = (LONG)desc.Width;
            info.biHeight = (LONG)desc.Height;
            info.biPlanes = 1;
            info.biBitCount = 24;
            fwrite(&fileHeader, sizeof(fileHeader), 1, file);
            fwrite(&info, sizeof(info), 1, file);
            unsigned char* row = (unsigned char*)calloc(stride, 1);
            for (unsigned int y = desc.Height; y-- > 0;) {
                const unsigned char* source = (const unsigned char*)locked.pBits + y * locked.Pitch;
                for (unsigned int x = 0; x < desc.Width; x++) {
                    unsigned char* pixel = row + x * 3;
                    if (desc.Format == D3DFMT_R5G6B5) {
                        unsigned int v = ((const unsigned short*)source)[x];
                        pixel[0] = (unsigned char)((v & 0x1f) * 255 / 31);
                        pixel[1] = (unsigned char)(((v >> 5) & 0x3f) * 255 / 63);
                        pixel[2] = (unsigned char)((v >> 11) * 255 / 31);
                    } else if (desc.Format == D3DFMT_X1R5G5B5 || desc.Format == D3DFMT_A1R5G5B5) {
                        unsigned int v = ((const unsigned short*)source)[x];
                        pixel[0] = (unsigned char)((v & 0x1f) * 255 / 31);
                        pixel[1] = (unsigned char)(((v >> 5) & 0x1f) * 255 / 31);
                        pixel[2] = (unsigned char)(((v >> 10) & 0x1f) * 255 / 31);
                    } else {
                        memcpy(pixel, source + x * 4, 3);
                    }
                }
                fwrite(row, stride, 1, file);
            }
            free(row);
            fclose(file);
        }
        copy->UnlockRect();
        HeadlessLog("headless: shot %s: %ux%u format %d", path, desc.Width, desc.Height, (int)desc.Format);
    }
    if (copy != NULL) {
        copy->Release();
    }
    back->Release();
}
#endif
