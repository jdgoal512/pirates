#ifndef MENU_NEWGAME_H
#define MENU_NEWGAME_H

#include <NiTexture.h>

#include "core/String.h"
#include "game/GameTypes.h"

class FFont;
class FxButton;

// The sign-up sheet of a new career: the player's name, then the difficulty ("Experience"), the special skill and
// the start date. Each choice is a click region whose id is its item number; the cursor is an item number too.
enum eSignupItem {
    SI_Difficulty = 0,                    // + eDifficulty
    SI_Skill = SI_Difficulty + 5,         // + ePlayerSkill
    SI_Era = SI_Skill + 5,                // + the era: 1600, 1620, 1640, 1660, 1680
    SI_EraEnd = SI_Era + 5,
    SI_Continue = 16,
#ifdef PIRATES_DC
    SI_AppearanceLeft = 17,               // the appearance arrows' click regions (docs/features/player_model.md)
    SI_AppearanceRight = 18,
#endif
};

const int SIGNUP_CHOICE_COUNT = 5;
// The era an Apprentice always starts in (1660).
const int SIGNUP_APPRENTICE_ERA = 3;
// The first era's start year, and the years from one era to the next.
const int SIGNUP_FIRST_YEAR = 1600;
const int SIGNUP_ERA_YEARS = 20;
// The pause menu button id of the sheet's Continue button.
const int SIGNUP_CONTINUE_BUTTON = 15;
#ifdef PIRATES_DC
// The appearance arrows' pause menu button ids (docs/features/player_model.md).
const int SIGNUP_APPEARANCE_LEFT_BUTTON = 16;
const int SIGNUP_APPEARANCE_RIGHT_BUTTON = 17;
#endif

extern int g_signupCursor;                    // the item under the cursor or the keys, -1 for none
extern bool g_signupChoicesEnabled;           // false: the sheet asks for the name only
extern const char* g_signupBoxOffTexture;
extern const char* g_signupBoxOnTexture;
extern const char* g_signupPortraits[SIGNUP_CHOICE_COUNT][SIGNUP_CHOICE_COUNT];  // [difficulty][skill]
extern FxButton* g_pSignupContinueButton;
extern FFont* g_pSignupFont;                  // "signupfont_48pt.fnt"
extern NiTexturePtr g_spSignUpBackground;     // "signUp_BG.dds"

// The text under the sheet: what the item under the cursor means, or how to finish the name.
void DrawSignupHint(int item, bool enteringName);
// Draws the sheet; while the name is being typed the choices are shown but cannot be picked.
void DrawSignupSheet(bool enteringName);
// The choices after the name: true when the player goes on (Enter or Continue), false to go back to the name
// (Escape).
bool ChooseSignupOptions();

// Shortens the name from its end until it is at most 25 characters and a quarter of the screen wide (at size 100 in
// the default font); true when it was short enough already.
bool TrimNameToFit(String* name);
// Typing the player's name on the sheet (g_playerName); an empty name keeps the old one.
void EnterPlayerName();
// Typing a new name for the player's ship, over the pause menu's backdrop.
void EnterShipName(int shipIndex);
// The sheet's background, Continue button and fonts; the screen state is pushed.
void BeginSignupSheet();
void EndSignupSheet();
// The whole sheet: name, choices, then g_eraStartYear becomes the start year.
void RunSignupSheet();

#endif
