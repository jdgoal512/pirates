// The Linux build's window, events, keys, mouse cursor and monitors, on SDL3 (platform/SdlHost.h).
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)

#include "platform/SdlHost.h"
#include "platform/SdlKeys.h"

#include <SDL3/SDL.h>
#if defined(PIRATES_LINUX)
#include <SDL3/SDL_vulkan.h>
#endif

#include <stdio.h>
#include <string.h>

#if defined(PIRATES_MACOS)
extern "C" void PiratesMacFreeCmdW(void);
#endif

#include <deque>
#include <mutex>

static SDL_Window* s_window;
static SDL_Window* s_hiddenWindow;  // "destroyed", waiting for SdlShutdown
static bool s_bBordered;
static bool s_bFullscreenDesktop;  // the window covers its monitor: SDL's desktop full screen
#if defined(PIRATES_MACOS)
static bool s_bFullscreenExclusive;  // macOS: the window has taken a display mode (SdlSetExclusiveFullscreen)
#endif
static bool s_bQuitPosted;
static int s_quitCode;
static DWORD s_messageTime;

// Messages made of SDL's events, and the program's own (SdlPostMessage, from any thread).
// Never destroyed: the global PiratesApp's destructor (Quit) runs after this file's statics at exit, and a destroyed
// std::mutex is invalid on macOS (glibc tolerates locking one).
static std::mutex& s_queueLock = *new std::mutex;
static std::deque<MSG> s_queue;

static SHORT (*s_keyHook)(int virtualKey);

bool g_bSteamKeyboard = true;
#if defined(PIRATES_MACOS)
float g_renderScale = 1.0f;
#endif
// SdlBeginTextEntry calls not yet ended.
static int s_textEntryDepth;

static void Post(UINT message, WPARAM wParam, LPARAM lParam) {
    MSG msg = {};
    msg.hwnd = (HWND)s_window;
    msg.message = message;
    msg.wParam = wParam;
    msg.lParam = lParam;
    msg.time = GetTickCount();
    std::lock_guard<std::mutex> lock(s_queueLock);
    s_queue.push_back(msg);
}

// ---- Keys

// The modifiers that count as Control: Command as well on a Mac.
#if defined(PIRATES_MACOS)
static const SDL_Keymod CTRL_MODS = SDL_KMOD_CTRL | SDL_KMOD_GUI;
#else
static const SDL_Keymod CTRL_MODS = SDL_KMOD_CTRL;
#endif

static bool ScancodeDown(SDL_Scancode scancode) {
    int count = 0;
    const bool* state = SDL_GetKeyboardState(&count);
    return state != NULL && (int)scancode < count && state[scancode];
}

static bool VirtualKeyDown(int vk) {
    switch (vk) {
    case VK_LBUTTON:
        return (SDL_GetMouseState(NULL, NULL) & SDL_BUTTON_LMASK) != 0;
    case VK_RBUTTON:
        return (SDL_GetMouseState(NULL, NULL) & SDL_BUTTON_RMASK) != 0;
    case VK_MBUTTON:
        return (SDL_GetMouseState(NULL, NULL) & SDL_BUTTON_MMASK) != 0;
    case VK_LSHIFT:
        return ScancodeDown(SDL_SCANCODE_LSHIFT);
    case VK_RSHIFT:
        return ScancodeDown(SDL_SCANCODE_RSHIFT);
#if defined(PIRATES_MACOS)
    case VK_LCONTROL:
        return ScancodeDown(SDL_SCANCODE_LCTRL) || ScancodeDown(SDL_SCANCODE_LGUI);
    case VK_RCONTROL:
        return ScancodeDown(SDL_SCANCODE_RCTRL) || ScancodeDown(SDL_SCANCODE_RGUI);
#else
    case VK_LCONTROL:
        return ScancodeDown(SDL_SCANCODE_LCTRL);
    case VK_RCONTROL:
        return ScancodeDown(SDL_SCANCODE_RCTRL);
#endif
    case VK_LMENU:
        return ScancodeDown(SDL_SCANCODE_LALT);
    case VK_RMENU:
        return ScancodeDown(SDL_SCANCODE_RALT);
    default:
        break;
    }
    int count = 0;
    const bool* state = SDL_GetKeyboardState(&count);
    return state != NULL && TableKeyDown(vk, state, count);
}

void SdlSetKeyHook(SHORT (*hook)(int virtualKey)) {
    s_keyHook = hook;
}

SHORT SdlKeyState(int virtualKey) {
    if (s_keyHook != NULL) {
        SHORT held = s_keyHook(virtualKey);
        if (held != 0) {
            return held;
        }
    }
    // Keys count only while the game's window has the keyboard, as its own checks expect of a focused game.
    if (s_window == NULL || (SDL_GetWindowFlags(s_window) & SDL_WINDOW_INPUT_FOCUS) == 0) {
        return 0;
    }
    // Num Lock is never "held": it is always off here, as the game keeps it (see s_keys in SdlKeys.h).
    if (virtualKey == VK_NUMLOCK) {
        return 0;
    }
    return VirtualKeyDown(virtualKey) ? (SHORT)0x8000 : 0;
}

SHORT SdlKeyToggle(int virtualKey) {
    if (virtualKey == VK_NUMLOCK) {
        return 0;  // always off, as the game keeps it (SetNumLock); the pad is the arrow block (see s_keys in SdlKeys.h)
    }
    if (virtualKey == VK_CAPITAL) {
        return (SDL_GetModState() & SDL_KMOD_CAPS) != 0 ? 1 : 0;
    }
    return SdlKeyState(virtualKey);
}

UINT SdlMapVirtualKey(UINT code, UINT type) {
    switch (type) {
    case MAPVK_VK_TO_VSC:
        for (size_t i = 0; i < sizeof(s_keys) / sizeof(s_keys[0]); ++i) {
            if (s_keys[i].vk == code) {
                return s_keys[i].scan;
            }
        }
        return 0;
    case MAPVK_VSC_TO_VK:
        for (size_t i = 0; i < sizeof(s_keys) / sizeof(s_keys[0]); ++i) {
            if (s_keys[i].scan == code && !s_keys[i].extended) {
                return s_keys[i].vk;
            }
        }
        return 0;
    case MAPVK_VK_TO_CHAR:
        if ((code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9') || code == VK_SPACE) {
            return code;
        }
        if (code >= VK_NUMPAD0 && code <= VK_NUMPAD9) {
            return '0' + (code - VK_NUMPAD0);
        }
        switch (code) {
        case VK_OEM_MINUS: return '-';
        case VK_OEM_PLUS: return '=';
        case VK_OEM_COMMA: return ',';
        case VK_OEM_PERIOD: return '.';
        case VK_OEM_1: return ';';
        case VK_OEM_2: return '/';
        case VK_OEM_3: return '`';
        case VK_OEM_4: return '[';
        case VK_OEM_5: return '\\';
        case VK_OEM_6: return ']';
        case VK_OEM_7: return '\'';
        case VK_MULTIPLY: return '*';
        case VK_ADD: return '+';
        case VK_SUBTRACT: return '-';
        case VK_DECIMAL: return '.';
        case VK_DIVIDE: return '/';
        default: return 0;
        }
    default:
        return 0;
    }
}

// The key (low byte) and shift state (high byte: 1 = Shift) that types a character, on a US layout.
SHORT SdlVkKeyScan(char character) {
    unsigned char c = (unsigned char)character;
    if (c >= 'a' && c <= 'z') {
        return (SHORT)(c - 'a' + 'A');
    }
    if (c >= 'A' && c <= 'Z') {
        return (SHORT)(0x100 | c);
    }
    if ((c >= '0' && c <= '9') || c == ' ') {
        return (SHORT)c;
    }
    static const struct {
        char character;
        SHORT key;
    } s_symbols[] = {
        {'-', VK_OEM_MINUS}, {'=', VK_OEM_PLUS}, {',', VK_OEM_COMMA}, {'.', VK_OEM_PERIOD}, {';', VK_OEM_1},
        {'/', VK_OEM_2}, {'`', VK_OEM_3}, {'[', VK_OEM_4}, {'\\', VK_OEM_5}, {']', VK_OEM_6}, {'\'', VK_OEM_7},
        {'_', 0x100 | VK_OEM_MINUS}, {'+', 0x100 | VK_OEM_PLUS}, {'<', 0x100 | VK_OEM_COMMA},
        {'>', 0x100 | VK_OEM_PERIOD}, {':', 0x100 | VK_OEM_1}, {'?', 0x100 | VK_OEM_2}, {'~', 0x100 | VK_OEM_3},
        {'{', 0x100 | VK_OEM_4}, {'|', 0x100 | VK_OEM_5}, {'}', 0x100 | VK_OEM_6}, {'"', 0x100 | VK_OEM_7},
        {'!', 0x100 | '1'}, {'@', 0x100 | '2'}, {'#', 0x100 | '3'}, {'$', 0x100 | '4'}, {'%', 0x100 | '5'},
        {'^', 0x100 | '6'}, {'&', 0x100 | '7'}, {'*', 0x100 | '8'}, {'(', 0x100 | '9'}, {')', 0x100 | '0'},
        {'\r', VK_RETURN}, {'\t', VK_TAB}, {'\b', VK_BACK}, {27, VK_ESCAPE},
    };
    for (size_t i = 0; i < sizeof(s_symbols) / sizeof(s_symbols[0]); ++i) {
        if (s_symbols[i].character == character) {
            return s_symbols[i].key;
        }
    }
    return -1;
}

// ---- Events

static WPARAM MouseKeyFlags() {
    SDL_MouseButtonFlags buttons = SDL_GetMouseState(NULL, NULL);
    SDL_Keymod modifiers = SDL_GetModState();
    WPARAM flags = 0;
    if ((buttons & SDL_BUTTON_LMASK) != 0) {
        flags |= MK_LBUTTON;
    }
    if ((buttons & SDL_BUTTON_RMASK) != 0) {
        flags |= MK_RBUTTON;
    }
    if ((buttons & SDL_BUTTON_MMASK) != 0) {
        flags |= MK_MBUTTON;
    }
    if ((buttons & SDL_BUTTON_X1MASK) != 0) {
        flags |= MK_XBUTTON1;
    }
    if ((buttons & SDL_BUTTON_X2MASK) != 0) {
        flags |= MK_XBUTTON2;
    }
    if ((modifiers & SDL_KMOD_SHIFT) != 0) {
        flags |= MK_SHIFT;
    }
    if ((modifiers & CTRL_MODS) != 0) {
        flags |= MK_CONTROL;
    }
    return flags;
}

// Window coordinates (points) -> client pixels, which is what the game's back buffer is measured in.
static LPARAM MousePoint(float x, float y) {
    int width = 0, height = 0, pixelWidth = 0, pixelHeight = 0;
    SDL_GetWindowSize(s_window, &width, &height);
    SDL_GetWindowSizeInPixels(s_window, &pixelWidth, &pixelHeight);
    if (width > 0 && height > 0) {
        x = x * (float)pixelWidth / (float)width;
        y = y * (float)pixelHeight / (float)height;
    }
    return MAKELPARAM((WORD)(short)x, (WORD)(short)y);
}

static void PostSize() {
    int width = 0, height = 0;
    SDL_GetWindowSizeInPixels(s_window, &width, &height);
    SDL_WindowFlags flags = SDL_GetWindowFlags(s_window);
    WPARAM kind = (flags & SDL_WINDOW_MINIMIZED) != 0 ? SIZE_MINIMIZED
                  : (flags & SDL_WINDOW_MAXIMIZED) != 0 ? SIZE_MAXIMIZED : SIZE_RESTORED;
    Post(WM_SIZE, kind, MAKELPARAM(width, height));
}

// The printable character a key press types (0: none) while SDL's text input is off (SdlHost.h, "Typed text"): the
// key's in the keyboard's layout with the modifiers held, as far as one key gives one Latin-1 character. The number
// pad's digits never: Num Lock is off.
static WPARAM TypedCharacter(const SDL_KeyboardEvent* key) {
    if ((key->mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI)) != 0) {
        return 0;
    }
    switch (key->scancode) {
    case SDL_SCANCODE_KP_DIVIDE: return '/';
    case SDL_SCANCODE_KP_MULTIPLY: return '*';
    case SDL_SCANCODE_KP_MINUS: return '-';
    case SDL_SCANCODE_KP_PLUS: return '+';
    case SDL_SCANCODE_KP_ENTER: return 0;
    default:
        break;
    }
    if (key->scancode >= SDL_SCANCODE_KP_1 && key->scancode <= SDL_SCANCODE_KP_PERIOD) {
        return 0;  // Num Lock is off: the pad types nothing (SDL's text input still gives digits to text fields)
    }
    SDL_Keycode code = SDL_GetKeyFromScancode(key->scancode, key->mod, false);
    if (code >= 32 && code < 256 && code != SDLK_DELETE) {
        return (WPARAM)code;
    }
    return 0;
}

// The window's size is still changing (a drag, or the compositor's steps): until it has been steady this long.
static const Uint64 SIZE_SETTLE_MS = 200;
static bool s_bSizeSettling;
static Uint64 s_sizeSettleAt;

// Turns one SDL event into the game's messages (none, one or two), at the end of the queue.
static void Translate(const SDL_Event* event) {
    switch (event->type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        Post(WM_CLOSE, 0, 0);
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        Post(WM_ACTIVATEAPP, TRUE, 0);
        Post(WM_ACTIVATE, WA_ACTIVE, 0);
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        Post(WM_ACTIVATE, WA_INACTIVE, 0);
        Post(WM_ACTIVATEAPP, FALSE, 0);
        break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        // A drag of the border sends a size per frame; Windows' size-move messages bracket it, so the game
        // applies the size once, when it has settled (PumpEvents).
        if ((SDL_GetWindowFlags(s_window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_FULLSCREEN)) == 0) {
            if (!s_bSizeSettling) {
                s_bSizeSettling = true;
                Post(WM_ENTERSIZEMOVE, 0, 0);
            }
            s_sizeSettleAt = SDL_GetTicks() + SIZE_SETTLE_MS;
        }
        PostSize();
        break;
    case SDL_EVENT_WINDOW_MINIMIZED:
    case SDL_EVENT_WINDOW_MAXIMIZED:
    case SDL_EVENT_WINDOW_RESTORED:
        PostSize();
        break;
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        Post(WM_DISPLAYCHANGE, 32, 0);
        break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
        const KeyName* key = KeyOfScancode(event->key.scancode);
        if (key == NULL) {
            break;
        }
        bool down = event->type == SDL_EVENT_KEY_DOWN;
        bool alt = (event->key.mod & SDL_KMOD_ALT) != 0 || key->vk == VK_MENU;
        LPARAM lParam = 1 | ((LPARAM)key->scan << 16) | (key->extended ? 1 << 24 : 0) | (alt ? 1 << 29 : 0);
        if (down) {
            lParam |= event->key.repeat ? 1 << 30 : 0;
        } else {
            lParam |= (1 << 30) | (1u << 31);
        }
        bool system = alt && (event->key.mod & CTRL_MODS) == 0;
        // F10 alone is a system key on Windows too; the game expects it as one.
        if (key->vk == VK_F10) {
            system = true;
        }
        Post(down ? (system ? WM_SYSKEYDOWN : WM_KEYDOWN) : (system ? WM_SYSKEYUP : WM_KEYUP),
             KeyPostedVk(key, SDL_TextInputActive(s_window)), lParam);
        if (down && !system) {
            // The characters that Windows' TranslateMessage makes of keys that type no text.
            bool control = (event->key.mod & CTRL_MODS) != 0;
            WPARAM character = 0;
            switch (key->vk) {
            case VK_RETURN: character = '\r'; break;
            case VK_BACK: character = '\b'; break;
            case VK_ESCAPE: character = 27; break;
            case VK_TAB: character = '\t'; break;
            default:
                if (control && key->vk >= 'A' && key->vk <= 'Z') {
                    character = key->vk - 'A' + 1;
                }
                break;
            }
            if (character == 0 && !control && !SDL_TextInputActive(s_window)) {
                character = TypedCharacter(&event->key);
            }
            if (character != 0) {
                Post(WM_CHAR, character, lParam);
            }
        }
        break;
    }
    case SDL_EVENT_TEXT_INPUT:
        // UTF-8 -> the game's 8-bit characters (Windows-1252: Latin-1 is the part that matters).
        for (const unsigned char* c = (const unsigned char*)event->text.text; *c != 0;) {
            unsigned code = *c++;
            if (code >= 0xc0 && code < 0xe0 && (*c & 0xc0) == 0x80) {
                code = ((code & 0x1f) << 6) | (*c++ & 0x3f);
            } else if (code >= 0xe0) {
                while ((*c & 0xc0) == 0x80) {
                    ++c;
                }
                code = '?';
            }
            if (code >= 32 && code < 256) {
                Post(WM_CHAR, code, 1);
            }
        }
        break;
    case SDL_EVENT_MOUSE_MOTION:
        Post(WM_MOUSEMOVE, MouseKeyFlags(), MousePoint(event->motion.x, event->motion.y));
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        bool down = event->type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        bool twice = down && event->button.clicks % 2 == 0;
        LPARAM point = MousePoint(event->button.x, event->button.y);
        WPARAM flags = MouseKeyFlags();
        switch (event->button.button) {
        case SDL_BUTTON_LEFT:
            Post(down ? (twice ? WM_LBUTTONDBLCLK : WM_LBUTTONDOWN) : WM_LBUTTONUP, flags, point);
            break;
        case SDL_BUTTON_RIGHT:
            Post(down ? (twice ? WM_RBUTTONDBLCLK : WM_RBUTTONDOWN) : WM_RBUTTONUP, flags, point);
            break;
        case SDL_BUTTON_MIDDLE:
            Post(down ? WM_MBUTTONDOWN : WM_MBUTTONUP, flags, point);
            break;
        case SDL_BUTTON_X1:
        case SDL_BUTTON_X2:
            // Windows' key-state word has the pressed X button set on the down, clear on the up.
            flags &= ~(WPARAM)(MK_XBUTTON1 | MK_XBUTTON2);
            if (down) {
                flags |= event->button.button == SDL_BUTTON_X1 ? MK_XBUTTON1 : MK_XBUTTON2;
            }
            Post(down ? WM_XBUTTONDOWN : WM_XBUTTONUP,
                 MAKEWPARAM(flags, event->button.button == SDL_BUTTON_X1 ? XBUTTON1 : XBUTTON2), point);
            break;
        default:
            break;
        }
        break;
    }
    case SDL_EVENT_MOUSE_WHEEL: {
        // Whole notches only: touchpads and hi-res wheels send fractions (SDL accumulates them in integer_y), and the
        // game takes every message as one step.
        int delta = (int)event->wheel.integer_y * WHEEL_DELTA;
        if (delta != 0) {
            // Windows gives the wheel's point in screen coordinates (the other mouse messages' are the client's).
            LPARAM client = MousePoint(event->wheel.mouse_x, event->wheel.mouse_y);
            POINT point = {(short)LOWORD(client), (short)HIWORD(client)};
            SdlClientToScreen(&point);
            Post(WM_MOUSEWHEEL, MAKEWPARAM(MouseKeyFlags(), (WORD)(short)delta),
                 MAKELPARAM((WORD)(short)point.x, (WORD)(short)point.y));
        }
        break;
    }
    default:
        break;
    }
}

// Takes what SDL has: everything but controllers coming and going, which platform/Gamepad.cpp takes for itself
// from the same queue. (The other controller events are of no use: the game reads the sticks and buttons directly.)
static void PumpEvents() {
    SDL_PumpEvents();
    SDL_Event event;
    while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_FIRST, (Uint32)SDL_EVENT_GAMEPAD_ADDED - 1) > 0 ||
           SDL_PeepEvents(&event, 1, SDL_GETEVENT, (Uint32)SDL_EVENT_GAMEPAD_REMOVED + 1, SDL_EVENT_LAST) > 0) {
        if (s_window != NULL) {
            Translate(&event);
        }
    }
    if (s_bSizeSettling && SDL_GetTicks() >= s_sizeSettleAt) {
        s_bSizeSettling = false;
        Post(WM_EXITSIZEMOVE, 0, 0);
    }
}

bool SdlPollMessage(MSG* msg) {
    PumpEvents();
    std::lock_guard<std::mutex> lock(s_queueLock);
    if (!s_queue.empty()) {
        *msg = s_queue.front();
        s_queue.pop_front();
        s_messageTime = msg->time;
        return true;
    }
    if (s_bQuitPosted) {
        s_bQuitPosted = false;
        memset(msg, 0, sizeof(*msg));
        msg->message = WM_QUIT;
        msg->wParam = (WPARAM)s_quitCode;
        return true;
    }
    return false;
}

BOOL SdlWaitMessage() {
    for (;;) {
        PumpEvents();
        {
            std::lock_guard<std::mutex> lock(s_queueLock);
            if (!s_queue.empty() || s_bQuitPosted) {
                return TRUE;
            }
        }
        // Not SDL_WaitEvent: a posted message (SdlPostMessage) is not an SDL event and must not wait for one.
        SDL_Delay(5);
    }
}

BOOL SdlPostMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    Post(message, wParam, lParam);
    return TRUE;
}

BOOL SdlPostMessagePair(UINT message, WPARAM wParam, LPARAM lParam, UINT message2, WPARAM wParam2, LPARAM lParam2) {
    MSG msg = {};
    msg.hwnd = (HWND)s_window;
    msg.time = GetTickCount();
    std::lock_guard<std::mutex> lock(s_queueLock);
    msg.message = message;
    msg.wParam = wParam;
    msg.lParam = lParam;
    s_queue.push_back(msg);
    msg.message = message2;
    msg.wParam = wParam2;
    msg.lParam = lParam2;
    s_queue.push_back(msg);
    return TRUE;
}

void SdlPostQuit(int exitCode) {
    std::lock_guard<std::mutex> lock(s_queueLock);
    s_bQuitPosted = true;
    s_quitCode = exitCode;
}

LONG SdlMessageTime() {
    return (LONG)s_messageTime;
}

// ---- The window

static SDL_DisplayID DisplayOfPoint(int x, int y) {
    SDL_Point point = {x, y};
    SDL_DisplayID display = SDL_GetDisplayForPoint(&point);
    return display != 0 ? display : SDL_GetPrimaryDisplay();
}

static bool CoversDisplay(int x, int y, int width, int height) {
    SDL_Rect bounds;
    return SDL_GetDisplayBounds(DisplayOfPoint(x + width / 2, y + height / 2), &bounds) && bounds.x == x &&
           bounds.y == y && bounds.w == width && bounds.h == height;
}

#if defined(PIRATES_MACOS)
// Pixels per point of the window's display (2 on a Retina one). The game's sizes are pixels, SDL's are points.
static float PixelDensity() {
    float density = s_window != NULL ? SDL_GetWindowPixelDensity(s_window) : 0.0f;
    return density >= 1.0f ? density : 1.0f;
}
#endif

void SdlPlaceWindow(int x, int y, int width, int height, bool move, bool resize) {
    if (s_window == NULL) {
        return;
    }
    int currentX = 0, currentY = 0, currentWidth = 0, currentHeight = 0;
    SDL_GetWindowPosition(s_window, &currentX, &currentY);
    SDL_GetWindowSize(s_window, &currentWidth, &currentHeight);
    if (!move) {
        x = currentX;
        y = currentY;
    }
    if (!resize) {
        width = currentWidth;
        height = currentHeight;
    }
    if (!s_bBordered && CoversDisplay(x, y, width, height)) {
#if defined(PIRATES_MACOS)
        if (s_bFullscreenExclusive) {
            // Out of an exclusive mode first: the desktop's own mode is borderless.
            SDL_SetWindowFullscreen(s_window, false);
            SDL_SyncWindow(s_window);
            s_bFullscreenExclusive = false;
            s_bFullscreenDesktop = false;
        }
#endif
        if (!s_bFullscreenDesktop) {
            SDL_SetWindowPosition(s_window, x, y);
            SDL_SetWindowFullscreenMode(s_window, NULL);
            SDL_SetWindowFullscreen(s_window, true);
            s_bFullscreenDesktop = true;
        }
        return;
    }
#if defined(PIRATES_MACOS)
    if (s_bFullscreenExclusive) {
        SDL_SetWindowFullscreen(s_window, false);
        SDL_SyncWindow(s_window);
        s_bFullscreenExclusive = false;
    }
#endif
    if (s_bFullscreenDesktop) {
        SDL_SetWindowFullscreen(s_window, false);
        s_bFullscreenDesktop = false;
    }
    if (resize) {
#if defined(PIRATES_MACOS)
        // A size that is not a monitor's (which is in points already) is the client area in pixels.
        width = (int)lroundf((float)width / PixelDensity());
        height = (int)lroundf((float)height / PixelDensity());
#endif
        SDL_SetWindowSize(s_window, width, height);
    }
    if (move) {
        SDL_SetWindowPosition(s_window, x, y);
    }
    SDL_SyncWindow(s_window);
}

void SdlSetWindowBorder(bool bordered, bool resizable) {
    s_bBordered = bordered;
    if (s_window != NULL) {
        SDL_SetWindowBordered(s_window, bordered);
        SDL_SetWindowResizable(s_window, resizable);
    }
}

void SdlSetMinimumSize(int width, int height) {
    if (s_window != NULL) {
#if defined(PIRATES_MACOS)
        // The game's sizes are pixels, SDL's points.
        width = (int)lroundf((float)width / PixelDensity());
        height = (int)lroundf((float)height / PixelDensity());
#endif
        SDL_SetWindowMinimumSize(s_window, width, height);
    }
}

#if defined(PIRATES_LINUX) && !defined(PIRATES_ANDROID)
// Whether Vulkan has a loader, makes an instance and shows a physical device: DXVK throws out of Direct3DCreate9 when it
// has none (and the game has no exception handling), so this asks first. Only what the loader's entry points need is
// declared here (the Vulkan headers are not a build dependency).
bool SdlVulkanUsable() {
    typedef int (*CreateInstanceFn)(const void* info, const void* allocator, void** instance);
    typedef int (*EnumerateFn)(void* instance, unsigned int* count, void* devices);
    typedef void (*DestroyInstanceFn)(void* instance, const void* allocator);
    typedef void* (*GetProcFn)(void* instance, const char* name);
    struct InstanceInfo {  // VkInstanceCreateInfo
        int sType;
        const void* pNext;
        unsigned int flags;
        const void* applicationInfo;
        unsigned int layerCount;
        const char* const* layers;
        unsigned int extensionCount;
        const char* const* extensions;
    };
    if (!SDL_Vulkan_LoadLibrary(NULL)) {
        fprintf(stderr, "pirates64: Vulkan: %s\n", SDL_GetError());
        return false;
    }
    bool usable = false;
    GetProcFn getProc = (GetProcFn)SDL_Vulkan_GetVkGetInstanceProcAddr();
    CreateInstanceFn create = getProc != NULL ? (CreateInstanceFn)getProc(NULL, "vkCreateInstance") : NULL;
    if (create != NULL) {
        InstanceInfo info = {};
        info.sType = 1;  // VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO
        void* instance = NULL;
        if (create(&info, NULL, &instance) == 0 && instance != NULL) {
            EnumerateFn enumerate = (EnumerateFn)getProc(instance, "vkEnumeratePhysicalDevices");
            DestroyInstanceFn destroy = (DestroyInstanceFn)getProc(instance, "vkDestroyInstance");
            unsigned int count = 0;
            usable = enumerate != NULL && enumerate(instance, &count, NULL) == 0 && count > 0;
            if (destroy != NULL) {
                destroy(instance, NULL);
            }
        }
    }
    SDL_Vulkan_UnloadLibrary();
    if (!usable) {
        fprintf(stderr, "pirates64: Vulkan: no loader, instance or graphics device\n");
    }
    return usable;
}

#endif

HWND SdlCreateWindow(const char* title, const RECT* frame, bool bordered, bool resizable, bool hidden) {
    if (s_window != NULL) {
        return NULL;
    }
#if defined(PIRATES_MACOS)
    // SDL_WINDOW_METAL: Direct3D is d3d9metal, which makes its CAMetalLayer view on this window.
    SDL_WindowFlags flags = SDL_WINDOW_METAL | SDL_WINDOW_HIDDEN;
#elif defined(PIRATES_ANDROID)
    // SDL_WINDOW_OPENGL: Direct3D is d3d9gles, which makes an OpenGL ES 3 context on this window (gl::Create); the
    // window stays opaque (no SDL_WINDOW_TRANSPARENT: the back buffer's alpha never reaches the screen).
    SDL_WindowFlags flags = SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN;
#else
    // SDL_WINDOW_VULKAN: Direct3D is DXVK, which makes its Vulkan surface on this window.
    SDL_WindowFlags flags = SDL_WINDOW_VULKAN | SDL_WINDOW_HIDDEN;
#endif
    // On macOS the game's sizes are pixels and SDL's are points: SdlPlaceWindow converts, and SdlGetClientRect and the
    // mouse are in pixels (the drawable, which the swap chain takes the size of).
    flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (resizable) {
        flags |= SDL_WINDOW_RESIZABLE;
    }
    if (!bordered) {
        flags |= SDL_WINDOW_BORDERLESS;
    }
#if defined(PIRATES_MACOS)
    // SDL's Cocoa menu exists by now (SDL_Init video); Cmd+W is the game's Ctrl+W, not Close (macos/CocoaMenu.mm).
    PiratesMacFreeCmdW();
#endif
    s_window = SDL_CreateWindow(title != NULL ? title : "", frame->right - frame->left, frame->bottom - frame->top,
                                flags);
    if (s_window == NULL) {
        fprintf(stderr, "pirates64: SDL_CreateWindow: %s\n", SDL_GetError());
        return NULL;
    }
    s_bBordered = bordered;
    s_bFullscreenDesktop = false;
    // SDL's text input starts with a text entry (SdlBeginTextEntry), not here: started here it would stay on for the
    // whole game, and where SDL asks for an on-screen keyboard (Steam's) that would come up with the window.
    s_textEntryDepth = 0;
    SdlPlaceWindow(frame->left, frame->top, frame->right - frame->left, frame->bottom - frame->top, true, true);
    if (!hidden) {
        SDL_ShowWindow(s_window);
    }
    return (HWND)s_window;
}

void SdlBeginTextEntry(const RECT* area) {
    if (s_window == NULL) {
        return;
    }
    if (area != NULL) {
        // Client pixels -> window coordinates (points).
        int width = 0, height = 0, pixelWidth = 0, pixelHeight = 0;
        SDL_GetWindowSize(s_window, &width, &height);
        SDL_GetWindowSizeInPixels(s_window, &pixelWidth, &pixelHeight);
        SDL_Rect rect = {(int)area->left, (int)area->top, (int)(area->right - area->left),
                         (int)(area->bottom - area->top)};
        if (pixelWidth > 0 && pixelHeight > 0) {
            rect.x = rect.x * width / pixelWidth;
            rect.y = rect.y * height / pixelHeight;
            rect.w = rect.w * width / pixelWidth;
            rect.h = rect.h * height / pixelHeight;
        }
        SDL_SetTextInputArea(s_window, &rect, rect.w);
    }
    if (s_textEntryDepth++ != 0) {
        return;
    }
    // Read by SDL at each SDL_StartTextInput (and SDL_StopTextInput), ahead of Steam's own hint.
    if (g_bSteamKeyboard) {
        SDL_ResetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD);
    } else {
        SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
    }
    SDL_StartTextInput(s_window);
    char text[128];
    snprintf(text, sizeof(text), "text entry: on (text input %d, on-screen keyboard: support %d, shown %d)\n",
             SDL_TextInputActive(s_window), SDL_HasScreenKeyboardSupport(), SDL_ScreenKeyboardShown(s_window));
    OutputDebugStringA(text);
}

void SdlEndTextEntry() {
    if (s_textEntryDepth == 0 || --s_textEntryDepth != 0 || s_window == NULL) {
        return;
    }
    SDL_StopTextInput(s_window);
    char text[128];
    snprintf(text, sizeof(text), "text entry: off (text input %d)\n", SDL_TextInputActive(s_window));
    OutputDebugStringA(text);
}

bool SdlTextEntryActive() {
    return s_window != NULL && SDL_TextInputActive(s_window);
}

void SdlDestroyWindow() {
    if (s_window == NULL) {
        return;
    }
    if (s_textEntryDepth != 0) {
        s_textEntryDepth = 0;
        SDL_StopTextInput(s_window);
    }
    // The game gives up its window before it releases Direct3D, whose swap chain still needs the window's
    // connection to the display then.
    SDL_HideWindow(s_window);
    s_hiddenWindow = s_window;
    s_window = NULL;
    std::lock_guard<std::mutex> lock(s_queueLock);
    s_queue.clear();
}

void SdlShutdown() {
    if (s_hiddenWindow != NULL) {
        SDL_DestroyWindow(s_hiddenWindow);
        s_hiddenWindow = NULL;
    }
}

BOOL SdlShowWindow(int command) {
    if (s_window == NULL) {
        return FALSE;
    }
    switch (command) {
    case SW_HIDE:
        SDL_HideWindow(s_window);
        break;
    case SW_MINIMIZE:
    case SW_SHOWMINIMIZED:
    case SW_SHOWMINNOACTIVE:
        SDL_MinimizeWindow(s_window);
        break;
    case SW_MAXIMIZE:
        SDL_ShowWindow(s_window);
        SDL_MaximizeWindow(s_window);
        break;
    case SW_RESTORE:
        SDL_ShowWindow(s_window);
        SDL_RestoreWindow(s_window);
        break;
    default:
        SDL_ShowWindow(s_window);
        break;
    }
    return TRUE;
}

BOOL SdlIsMinimized() {
    return s_window != NULL && (SDL_GetWindowFlags(s_window) & SDL_WINDOW_MINIMIZED) != 0;
}

BOOL SdlIsMaximized() {
    return s_window != NULL && (SDL_GetWindowFlags(s_window) & SDL_WINDOW_MAXIMIZED) != 0;
}

BOOL SdlIsForeground() {
    return s_window != NULL && (SDL_GetWindowFlags(s_window) & SDL_WINDOW_INPUT_FOCUS) != 0;
}

void SdlRaiseWindow() {
    if (s_window != NULL) {
        SDL_RaiseWindow(s_window);
    }
}

BOOL SdlGetClientRect(RECT* rect) {
    int width = 0, height = 0;
    if (s_window != NULL) {
        SDL_GetWindowSizeInPixels(s_window, &width, &height);
    }
    SetRect(rect, 0, 0, width, height);
    return s_window != NULL;
}

#if defined(PIRATES_MACOS)
bool SdlGetBackingSize(int* width, int* height) {
    if (s_window == NULL) {
        return false;
    }
    SDL_Rect bounds;
    if (s_bFullscreenDesktop && SDL_GetDisplayBounds(SDL_GetDisplayForWindow(s_window), &bounds)) {
        // The desktop full screen the window has asked for (it may not have arrived yet): the display, not the window.
        *width = (int)lroundf((float)bounds.w * PixelDensity());
        *height = (int)lroundf((float)bounds.h * PixelDensity());
        return true;
    }
    return SDL_GetWindowSizeInPixels(s_window, width, height);
}
#endif

BOOL SdlGetWindowRect(RECT* rect) {
    int x = 0, y = 0, width = 0, height = 0;
    if (s_window != NULL) {
        SDL_GetWindowPosition(s_window, &x, &y);
        SDL_GetWindowSizeInPixels(s_window, &width, &height);
    }
    SetRect(rect, x, y, x + width, y + height);
    return s_window != NULL;
}

BOOL SdlClientToScreen(POINT* point) {
    int x = 0, y = 0;
    if (s_window != NULL) {
        SDL_GetWindowPosition(s_window, &x, &y);
    }
    point->x += x;
    point->y += y;
    return TRUE;
}

BOOL SdlScreenToClient(POINT* point) {
    int x = 0, y = 0;
    if (s_window != NULL) {
        SDL_GetWindowPosition(s_window, &x, &y);
    }
    point->x -= x;
    point->y -= y;
    return TRUE;
}

void SdlConfineMouse(bool confine) {
    if (s_window != NULL) {
        SDL_SetWindowMouseGrab(s_window, confine);
    }
}

int SdlMessageBox(const char* text, const char* caption, UINT type) {
    fprintf(stderr, "pirates64: %s: %s\n", caption != NULL ? caption : "", text != NULL ? text : "");
    SDL_MessageBoxFlags flags = (type & MB_ICONMASK) == MB_ICONERROR ? SDL_MESSAGEBOX_ERROR
                                : (type & MB_ICONMASK) == MB_ICONWARNING ? SDL_MESSAGEBOX_WARNING
                                : SDL_MESSAGEBOX_INFORMATION;
    UINT kind = type & MB_TYPEMASK;
    if (kind == MB_YESNO || kind == MB_OKCANCEL) {
        SDL_MessageBoxButtonData buttons[2] = {
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, kind == MB_YESNO ? IDYES : IDOK, kind == MB_YESNO ? "Yes" : "OK"},
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, kind == MB_YESNO ? IDNO : IDCANCEL,
             kind == MB_YESNO ? "No" : "Cancel"},
        };
        SDL_MessageBoxData data = {};
        data.flags = flags;
        data.window = s_window;
        data.title = caption != NULL ? caption : "";
        data.message = text != NULL ? text : "";
        data.numbuttons = 2;
        data.buttons = buttons;
        int pressed = 0;
        if (SDL_ShowMessageBox(&data, &pressed)) {
            return pressed;
        }
        return kind == MB_YESNO ? IDNO : IDCANCEL;
    }
    SDL_ShowSimpleMessageBox(flags, caption != NULL ? caption : "", text != NULL ? text : "", s_window);
    return IDOK;
}

// ---- The mouse cursor

static SDL_Cursor* s_arrowCursor;
static SDL_Cursor* s_waitCursor;
static HCURSOR s_currentCursor;
static int s_showCount;

HCURSOR SdlLoadCursor(LPCSTR id) {
    if (id == (LPCSTR)IDC_WAIT || id == (LPCSTR)IDC_APPSTARTING) {
        if (s_waitCursor == NULL) {
            s_waitCursor = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_WAIT);
        }
        return (HCURSOR)s_waitCursor;
    }
    if (s_arrowCursor == NULL) {
        s_arrowCursor = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
    }
    return (HCURSOR)s_arrowCursor;
}

HCURSOR SdlSetCursor(HCURSOR cursor) {
    HCURSOR previous = s_currentCursor;
    s_currentCursor = cursor;
    if (cursor != NULL) {
        SDL_SetCursor((SDL_Cursor*)cursor);
        if (s_showCount >= 0) {
            SDL_ShowCursor();
        }
    } else {
        SDL_HideCursor();
    }
    return previous;
}

HCURSOR SdlGetCursor() {
    return s_currentCursor;
}

int SdlShowCursor(BOOL show) {
    s_showCount += show ? 1 : -1;
    if (s_showCount >= 0 && s_currentCursor != NULL) {
        SDL_ShowCursor();
    } else if (s_showCount < 0) {
        SDL_HideCursor();
    }
    return s_showCount;
}

// ---- Monitors

static void RectOf(const SDL_Rect& from, RECT* to) {
    to->left = from.x;
    to->top = from.y;
    to->right = from.x + from.w;
    to->bottom = from.y + from.h;
}

int SdlGetMonitors(HMONITOR* monitors, int capacity) {
    int count = 0;
    SDL_DisplayID* displays = SDL_GetDisplays(&count);
    if (displays == NULL) {
        return 0;
    }
    if (count > capacity) {
        count = capacity;
    }
    // Insertion sort: the primary first, then by the left edge, then by the top edge.
    SDL_DisplayID primary = SDL_GetPrimaryDisplay();
    SDL_Rect bounds[64];
    int sorted = 0;
    for (int i = 0; i < count && sorted < 64; ++i) {
        SDL_Rect rect = {0, 0, 0, 0};
        SDL_GetDisplayBounds(displays[i], &rect);
        int at = sorted;
        while (at > 0) {
            SDL_DisplayID other = (SDL_DisplayID)(uintptr_t)monitors[at - 1];
            bool before = displays[i] == primary
                              ? other != primary
                              : other != primary && (rect.x < bounds[at - 1].x ||
                                                     (rect.x == bounds[at - 1].x && rect.y < bounds[at - 1].y));
            if (!before) {
                break;
            }
            monitors[at] = monitors[at - 1];
            bounds[at] = bounds[at - 1];
            --at;
        }
        monitors[at] = (HMONITOR)(uintptr_t)displays[i];
        bounds[at] = rect;
        ++sorted;
    }
    SDL_free(displays);
    return sorted;
}

HMONITOR SdlMonitorOfWindow() {
    SDL_DisplayID display = s_window != NULL ? SDL_GetDisplayForWindow(s_window) : 0;
    return (HMONITOR)(uintptr_t)(display != 0 ? display : SDL_GetPrimaryDisplay());
}

bool SdlGetMonitorRects(HMONITOR monitor, RECT* whole, RECT* work) {
    SDL_DisplayID display = (SDL_DisplayID)(uintptr_t)monitor;
    SDL_Rect bounds;
    if (!SDL_GetDisplayBounds(display, &bounds)) {
        return false;
    }
    if (whole != NULL) {
        RectOf(bounds, whole);
    }
    if (work != NULL) {
        SDL_Rect usable;
        RectOf(SDL_GetDisplayUsableBounds(display, &usable) ? usable : bounds, work);
    }
    return true;
}

#if defined(PIRATES_MACOS)
float SdlGetMonitorPixelDensity(HMONITOR monitor) {
    const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode((SDL_DisplayID)(uintptr_t)monitor);
    return mode != NULL && mode->pixel_density >= 1.0f ? mode->pixel_density : 1.0f;
}
#endif

bool SdlGetDesktopMode(HMONITOR monitor, int* width, int* height, int* refreshRate) {
    SDL_DisplayID display = monitor != NULL ? (SDL_DisplayID)(uintptr_t)monitor : SDL_GetPrimaryDisplay();
    const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(display);
    if (mode == NULL) {
        return false;
    }
    *width = mode->w;
    *height = mode->h;
    *refreshRate = (int)(mode->refresh_rate + 0.5f);
    return true;
}

#if defined(PIRATES_MACOS)
// Sizes are in pixels in the game and, for a display mode, in points in SDL: w * pixel_density.
static int ModePixels(int points, float density) {
    return (int)lroundf((float)points * (density > 0.0f ? density : 1.0f));
}

int SdlGetMonitorModeSizes(HMONITOR monitor, int* widths, int* heights, int capacity) {
    SDL_DisplayID display = monitor != NULL ? (SDL_DisplayID)(uintptr_t)monitor : SDL_GetPrimaryDisplay();
    int count = 0;
    auto add = [&](int width, int height) {
        for (int i = 0; i < count; i++) {
            if (widths[i] == width && heights[i] == height) {
                return;
            }
        }
        if (count < capacity) {
            widths[count] = width;
            heights[count] = height;
            count++;
        }
    };
    const SDL_DisplayMode* desktop = SDL_GetDesktopDisplayMode(display);
    if (desktop != NULL) {
        add(ModePixels(desktop->w, desktop->pixel_density), ModePixels(desktop->h, desktop->pixel_density));
    }
    int modeCount = 0;
    SDL_DisplayMode** modes = SDL_GetFullscreenDisplayModes(display, &modeCount);
    if (modes != NULL) {
        // The sizes of the density 1 modes are real pixels; the others are the same sizes at half (or less) the
        // points, or supersampled ones. Only when there is no density 1 mode are the others all there is.
        bool anyDensityOne = false;
        for (int i = 0; i < modeCount; i++) {
            if (modes[i]->pixel_density <= 1.0f) {
                anyDensityOne = true;
                add(modes[i]->w, modes[i]->h);
            }
        }
        if (!anyDensityOne) {
            for (int i = 0; i < modeCount; i++) {
                add(ModePixels(modes[i]->w, modes[i]->pixel_density), ModePixels(modes[i]->h, modes[i]->pixel_density));
            }
        }
        SDL_free(modes);
    }
    return count;
}

// The mode of a display with this pixel size: the desktop's density first, then the refresh rate nearest the desktop's.
static bool FindModeOfPixelSize(SDL_DisplayID display, int width, int height, SDL_DisplayMode* out) {
    const SDL_DisplayMode* desktop = SDL_GetDesktopDisplayMode(display);
    int modeCount = 0;
    SDL_DisplayMode** modes = SDL_GetFullscreenDisplayModes(display, &modeCount);
    if (modes == NULL) {
        return false;
    }
    const SDL_DisplayMode* best = NULL;
    float bestScore = 0.0f;
    for (int i = 0; i < modeCount; i++) {
        const SDL_DisplayMode* mode = modes[i];
        if (ModePixels(mode->w, mode->pixel_density) != width || ModePixels(mode->h, mode->pixel_density) != height) {
            continue;
        }
        float score = 0.0f;
        if (desktop != NULL) {
            score += (mode->pixel_density == desktop->pixel_density ? 0.0f : 1000.0f);
            score += fabsf(mode->refresh_rate - desktop->refresh_rate);
        }
        if (best == NULL || score < bestScore) {
            best = mode;
            bestScore = score;
        }
    }
    if (best != NULL) {
        *out = *best;
    }
    SDL_free(modes);
    return best != NULL;
}

// Exclusive full screen: the window takes the display mode whose pixel size is the back buffer's (the desktop's mode at
// the desktop's size, which changes nothing). apply is false for a scripted run, which only logs the choice.
bool SdlSetExclusiveFullscreen(HMONITOR monitor, int width, int height, bool apply) {
    SDL_DisplayID display = monitor != NULL ? (SDL_DisplayID)(uintptr_t)monitor
                            : s_window != NULL ? SDL_GetDisplayForWindow(s_window) : 0;
    if (display == 0) {
        display = SDL_GetPrimaryDisplay();
    }
    SDL_DisplayMode mode;
    if (!FindModeOfPixelSize(display, width, height, &mode)) {
        // A size the display has no mode of: the desktop's mode, the back buffer stretched to it.
        const SDL_DisplayMode* desktop = SDL_GetDesktopDisplayMode(display);
        if (desktop == NULL) {
            return false;
        }
        mode = *desktop;
    }
    fprintf(stderr, "pirates64: exclusive %d x %d: display mode %d x %d points, density %.1f, %.0f Hz\n", width,
            height, mode.w, mode.h, mode.pixel_density, mode.refresh_rate);
    if (!apply || s_window == NULL) {
        return true;
    }
    SDL_Rect bounds;
    if (SDL_GetDisplayBounds(display, &bounds)) {
        SDL_SetWindowPosition(s_window, bounds.x, bounds.y);
    }
    // A failed step leaves the window in the borderless desktop full screen (the mode of the desktop's size, which
    // is what an exclusive mode of the desktop's size is anyway); the error is logged once.
    bool modeSet = SDL_SetWindowFullscreenMode(s_window, &mode);
    bool fullscreen = modeSet && SDL_SetWindowFullscreen(s_window, true);
    if (!fullscreen) {
        static bool s_logged;
        if (!s_logged) {
            s_logged = true;
            fprintf(stderr, "pirates64: exclusive full screen failed (%s): %s; using desktop full screen\n",
                    modeSet ? "SDL_SetWindowFullscreen" : "SDL_SetWindowFullscreenMode", SDL_GetError());
        }
        SDL_SetWindowFullscreenMode(s_window, NULL);
        if (!SDL_SetWindowFullscreen(s_window, true)) {
            return false;
        }
        SDL_SyncWindow(s_window);
        s_bFullscreenDesktop = true;
        s_bFullscreenExclusive = false;
        return false;
    }
    SDL_SyncWindow(s_window);
    s_bFullscreenDesktop = false;
    s_bFullscreenExclusive = true;
    return true;
}
#endif

#endif  // PIRATES_LINUX or PIRATES_MACOS
