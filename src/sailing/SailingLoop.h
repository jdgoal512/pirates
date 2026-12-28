#ifndef SAILING_SAILINGLOOP_H
#define SAILING_SAILINGLOOP_H

#include "audio/AudioControl.h"
#include "core/String.h"
#include "game/GameState.h"
#include "game/GameTypes.h"

// g_hudHoverId: nothing, the keypad's keys from KEYPAD_HOVER_KEY, the quest icons and the villain icons from QUEST and
// VILLAIN up (sailing/OverworldHud draws them, the loop acts on a click). 8 to 15 are HUD buttons that nothing in the
// image sets any more: the loop still opens a pause-menu page for FLEET, PEDIA and PLAYER, and OverworldHud plays
// the highlight sound for those and the UNUSED ones.
const int HUD_HOVER_NONE = -1;
const int HUD_HOVER_FLEET = 8;
const int HUD_HOVER_UNUSED10 = 10;
const int HUD_HOVER_PEDIA = 11;
const int HUD_HOVER_UNUSED12 = 12;
const int HUD_HOVER_PLAYER = 13;
const int HUD_HOVER_UNUSED15 = 15;
const int HUD_HOVER_QUEST = 100;
const int HUD_HOVER_VILLAIN = 200;
const int HUD_HOVER_END = 300;

// Gets the world ready for sailing from the flagship's position: the nearest city, the landscape, the storms, the
// ship wakes, the ships' home cities, the sea sounds. With the
// landing party ashore and mode >= 0, or at sea and mode < 0, it also calls StartLandingParty / EndLandingParty;
// screenPushed: the caller has pushed a screen state, which StartLandingParty runs without.
void PrepareSailing(signed char mode, bool screenPushed);
// Around a screen that replaces the sailing screen (a duel, a battle, the prison): Leave pops the sailing screen's
// state and stops the sea sounds, Return pushes it again (marked for the landing party when it is ashore), restarts
// them and resets the HUD. keepSounds leaves the sounds alone.
// Leave is inline at most of its callers in the original (sailing/SailingLoop.cpp's claim is the out-of-line copy).
__forceinline void LeaveSailingScreen(bool keepSounds)
{
    g_gameFlags &= ~GF_Spyglass;
    if (!keepSounds) {
        StopSailingSounds();
    }
    PopScreenState();
}
void ReturnToSailingScreen(bool keepSounds);
// A career from its start: picks the start city and the starting ship, crew and gold, runs the world's first ticks,
// loads the saved game named on the command line if there is one, then runs the sailing screen frame by frame until
// the game quits. quickStart: any city of a nation other than Spain, at Journeyman (the main menu passes it for the
// quick start and before loading a saved game); otherwise a big enough city of the nation of g_playersInitialCity.
void PlayCareer(int quickStart);
// The sailing master's card, at Apprentice when the nearest city is 12 or more (60 leagues) away: "shall I set a
// course for..." the nearest city of each nation; the course chosen becomes the flagship's target heading. It comes
// again 250 sailing ticks later, or not before 99999 once it was shown.
void OfferCourseToNearestPorts();
#ifdef PIRATES_PVP
// Whether the peer's flagship is connected, present, overworld and within the attack prompt's range
// (sailing/SailingLoop.cpp): the attack key's blink and the prompt's gate share it, so the on-screen attack key
// lights exactly when pressing it would find the peer.
bool pvp_peer_in_attack_range();
#endif

// The keypad's keys, 0 .. 8 row by row from the top left (7 8 9 / 4 5 6 / 1 2 3).
const int KEYPAD_KEY_COUNT = 9;
// DrawKeypad's flags: bit i (0 .. 8) leaves key i dimmed and without a click region; bit KEYPAD_HIGHLIGHT_SHIFT + i
// draws it highlighted (the duel's moves are keypad directions).
const int KEYPAD_HIGHLIGHT_SHIFT = 16;
enum eKeypadHighlight {
    KPH_Num7 = 0x10000,
    KPH_Num8 = 0x20000,
    KPH_Num9 = 0x40000,
    KPH_Num4 = 0x80000,
    KPH_Num5 = 0x100000,
    KPH_Num6 = 0x200000,
    KPH_Num1 = 0x400000,
    KPH_Num2 = 0x800000,
    KPH_Num3 = 0x1000000,
};
// DrawKeypad's mode: which key faces and which help texts ("@NAVKEYHELP", ...).
enum eKeypadMode {
    KPM_Sailing = 0,         // keypad_Nav, @NAVKEYHELP
    KPM_OnLand = 1,          // keypad_landparty, @ONLANDKEYHELP
    KPM_ShipBattle = 2,      // keypad_ShipBattles, @BATTLEKEYHELP
    KPM_Duel = 3,            // keypad_duel, @DUELKEYHELP
    KPM_Dance = 4,           // keypad_dance, @DANCEKEYHELP
    KPM_LandBattle = 5,      // keypad_landBattle_A, @LBATTLEKEYHELP
    KPM_LandBattleS = 6,     // keypad_landBattle_C, @LBATTLESKEYHELP
    KPM_LandBattleTurn = 7,  // keypad_landBattle_B, @LBATTLETURNKEYHELP
};
// g_keypadButtons.
enum eKeypadButton {
    KPB_Dimmed = 0,
    KPB_Highlight = 1,
    KPB_Up = 2,
};
// The keypad's click regions besides its keys (200 + key).
enum {
    KEYPAD_REGION_KEY = 200,
    KEYPAD_REGION_MINIMIZE = 210,  // the corner above the keypad
    KEYPAD_REGION_MINIMIZED = 211,  // the minimised keypad, which opens it
    KEYPAD_REGION_AREA = 212,
};
// g_hudHoverId of a key under the cursor: this + the key.
const int KEYPAD_HOVER_KEY = 50;

// The help text of a key, the text formatter's output, split at its newline into the two lines under the key.
void SplitKeyHelp(const char* text, String* first, String* second);
// The keypad at the bottom right of the screen: minimised (unless g_bKeypadExpanded or expanded is set), or its nine
// keys with their help texts in the mode's faces, the keys' click regions, and g_hudHoverId set to 50 + the key under
// the cursor. The original returns nothing meaningful; this returns 0.
unsigned int DrawKeypad(unsigned int highlight, unsigned int expanded, unsigned int mode);
#ifdef PIRATES_MODERN
// Loads the WASD scheme's key faces (g_keypadFacesWasd) that are there, beside the originals, so that the scheme can
// be switched at any time.
void LoadKeypadFacesWasd();

// The sailing screen's tick: the original's loop waited FRAME_MS (platform/WinMain.h) a frame and ran each tick's
// logic once a frame. The modern build draws frames as fast as the frame-rate limit lets it (render/FramePacing.h) and
// runs the sailing logic on the frame's time in these ticks (core/FrameTime.h), so that a second plays as the
// original's did.
const double SAILING_TICK_MS = 31.0;
// This frame of the sailing screen in sailing ticks (fractional; 0 while paused). Outside the frame's world update
// (PlayCareer's MoveShip .. SailingRender), and for a call while the time passes (GF_PassingTime: PassTime, the town's
// head starts), a frame is one tick, as each call was in the original.
double SailingFrameTicks();
// The whole sailing ticks this frame crosses (g_sailingFrameCount advances by them): what the original did once a
// tick is done this many times; 1 outside the frame, as SailingFrameTicks.
int SailingTicksCrossed();
// Whether one of the ticks this frame crosses is a tick the original's every-period-th-tick test,
// (g_sailingFrameCount + phase) % period == 0, picked.
bool SailingTickDue(int period, int phase);
// The sailing ticks so far with this frame's fraction: g_sailingFrameCount for animation phases, without its steps.
double SailingTickClock();
// The game ticks so far with this frame's fraction of the ticks the next sailing tick will add (g_elapsedGameTicks
// steps by whole sailing ticks): the wakes' clock, without its steps.
double SailingGameTickClock();
#endif

#endif
