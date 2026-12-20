#ifndef PLATFORM_SDLHOST_H
#define PLATFORM_SDLHOST_H

#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)

#include <windows.h>

// The Linux build's window, events, keys, mouse cursor and monitors, on SDL3: what the Windows build asks user32
// for. The game keeps its own vocabulary for input, which is Windows': an event is a message number with two
// parameters (WM_KEYDOWN, a virtual key, the repeat and scan code bits ...), a key is a VK_ code, and KeyMap.ini is
// written in those. These functions turn SDL's events and states into that, and nothing else of Windows is behind
// them. The window's HWND is its SDL_Window*, which is also what DXVK takes for one.

// ---- The window
// A frame is the window's client area in screen coordinates: the frame around it is the window manager's.
// A borderless window whose frame is exactly a monitor is that monitor's desktop full screen.
#if defined(PIRATES_LINUX) && !defined(PIRATES_ANDROID)
// Vulkan (DXVK's) has a loader, an instance and a graphics device (SDL's video must be initialised).
bool SdlVulkanUsable();
#endif
HWND SdlCreateWindow(const char* title, const RECT* frame, bool bordered, bool resizable, bool hidden);
// Takes the window off the screen; it is destroyed by SdlShutdown, after Direct3D (DXVK) has let go of it.
void SdlDestroyWindow();
void SdlShutdown();
void SdlSetWindowBorder(bool bordered, bool resizable);
void SdlPlaceWindow(int x, int y, int width, int height, bool move, bool resize);
void SdlSetMinimumSize(int width, int height);
// SW_HIDE, SW_MINIMIZE, SW_MAXIMIZE, SW_RESTORE; anything else shows the window.
BOOL SdlShowWindow(int command);
BOOL SdlIsMinimized();
BOOL SdlIsMaximized();
BOOL SdlIsForeground();
void SdlRaiseWindow();
BOOL SdlGetClientRect(RECT* rect);  // in pixels, as the back buffer is
BOOL SdlGetWindowRect(RECT* rect);
#if defined(PIRATES_MACOS)
// The simulated clock of a /headlesstest /seed=N run (linux/winshim/kernel.cpp): every time call of the game answers from
// a counter that moves one fixed step (1/60 s) per frame, which the headless harness's capture hook gives it
// (SimClockFrame), so a run gives the same pictures every time. The script's thread sleeps on it in lockstep with the
// frames. SimClockStart is from the winshim's main (/seed=). macOS only: the Linux build has no simulated clock.
void SimClockStart(unsigned seed);
bool SimClockEnabled();
void SimClockFrame();
void SimClockScriptBegin();
void SimClockScriptEnd();
unsigned SimClockScriptNow();
void SimClockScriptSleep(unsigned milliseconds);
// The window's drawable in pixels as it will be (a desktop full screen asked for counts), and Config.ini's [Modern]
// RenderScale: the share of that the back buffer is (WinMain.cpp); d3d9metal's Present stretches it to the drawable.
bool SdlGetBackingSize(int* width, int* height);
// Pixels per point of a monitor's desktop mode (2 on a Retina one; 1 if unknown): the game's sizes are pixels, a
// monitor's rectangles are points.
float SdlGetMonitorPixelDensity(HMONITOR monitor);
extern float g_renderScale;
#endif

BOOL SdlClientToScreen(POINT* point);
BOOL SdlScreenToClient(POINT* point);
// Keeps the mouse inside the window, or lets it go.
void SdlConfineMouse(bool confine);
int SdlMessageBox(const char* text, const char* caption, UINT type);

// ---- Events
// The next event as the game's message, without waiting. A quit asked for with SdlPostQuit comes as WM_QUIT once
// nothing else is left.
bool SdlPollMessage(MSG* msg);
// Returns when there is something for SdlPollMessage.
BOOL SdlWaitMessage();
// A message from the program itself; from any thread (the scripted runs' input: HeadlessScript.cpp).
BOOL SdlPostMessage(UINT message, WPARAM wParam, LPARAM lParam);
// Two messages that no reader can fall between (a script's key and the character TranslateMessage would make of it).
BOOL SdlPostMessagePair(UINT message, WPARAM wParam, LPARAM lParam, UINT message2, WPARAM wParam2, LPARAM lParam2);
void SdlPostQuit(int exitCode);
// When the message SdlPollMessage last gave was made, in GetTickCount's milliseconds.
LONG SdlMessageTime();

// ---- Typed text
// Printable characters come as WM_CHAR two ways. Outside a text entry they are made of the key presses themselves
// (the key's character in the keyboard's layout, with Shift and Caps Lock): the game's keys are characters (KeyMap.ini
// binds 'a', not VK_A), and SDL's text input stays off, so no input method or on-screen keyboard is up while the game
// is played. Between SdlBeginTextEntry and SdlEndTextEntry (a name being typed) SDL's text input is on and the
// characters are its text events: input methods and dead keys work, and where SDL has an on-screen keyboard to ask
// for, it asks (on X11, Steam's: Steam sets SDL_HINT_ENABLE_STEAM_SCREEN_KEYBOARD for a game started from Big Picture
// or the Deck's Gaming Mode, and SDL then opens Steam's keyboard at SDL_StartTextInput and closes it at
// SDL_StopTextInput).
// area: the field typed into, in client pixels (NULL: unknown), so an on-screen keyboard can keep clear of it.
void SdlBeginTextEntry(const RECT* area);
void SdlEndTextEntry();
// SDL's text input is on (SDL_TextInputActive).
bool SdlTextEntryActive();
// Config.ini's [Modern] SteamKeyboard: false keeps SDL from asking for an on-screen keyboard at a text entry
// (SDL_HINT_ENABLE_SCREEN_KEYBOARD "0", which SDL reads at each SDL_StartTextInput); true leaves it to SDL and Steam.
extern bool g_bSteamKeyboard;

// ---- Keys
// Bit 15: the key (or mouse button) is down now, while the window has the keyboard.
SHORT SdlKeyState(int virtualKey);
// SdlKeyState, plus bit 0 for a lock key that is on. Num Lock is always on: the number pad is the game's main
// control, and its keys are the digits here whatever the keyboard's light says.
SHORT SdlKeyToggle(int virtualKey);
// Keys a scripted run holds down, asked before the keyboard.
void SdlSetKeyHook(SHORT (*hook)(int virtualKey));
// MapVirtualKey's MAPVK_VK_TO_VSC, MAPVK_VSC_TO_VK and MAPVK_VK_TO_CHAR, for a US keyboard.
UINT SdlMapVirtualKey(UINT code, UINT type);
// The key (low byte) and Shift (0x100) that type a character.
SHORT SdlVkKeyScan(char character);

// ---- The mouse cursor
// IDC_ARROW or IDC_WAIT: the system's.
HCURSOR SdlLoadCursor(LPCSTR id);
// NULL hides the cursor. Returns the previous one.
HCURSOR SdlSetCursor(HCURSOR cursor);
HCURSOR SdlGetCursor();
// Counted, as Windows counts it: shown while the count is 0 or more.
int SdlShowCursor(BOOL show);

// ---- Monitors
// An HMONITOR is an SDL display id.
int SdlGetMonitors(HMONITOR* monitors, int capacity);  // the primary first, then left to right, top to bottom
HMONITOR SdlMonitorOfWindow();
// Either rectangle may be NULL. False for a monitor that is gone.
bool SdlGetMonitorRects(HMONITOR monitor, RECT* whole, RECT* work);
// The desktop's own mode on a monitor (NULL: the primary).
bool SdlGetDesktopMode(HMONITOR monitor, int* width, int* height, int* refreshRate);
#if defined(PIRATES_MACOS)
// The sizes in pixels a monitor can show (NULL: the primary): the desktop's first, then every density 1 mode's, no
// repeats (the density 2 modes are the same sizes at half the points). Returns the count.
int SdlGetMonitorModeSizes(HMONITOR monitor, int* widths, int* heights, int capacity);
// Exclusive full screen: the window takes the display mode of that pixel size on the monitor (NULL: the window's).
// apply false (a scripted run) only logs the choice.
bool SdlSetExclusiveFullscreen(HMONITOR monitor, int width, int height, bool apply);
#endif

#endif  // PIRATES_LINUX or PIRATES_MACOS

#endif
