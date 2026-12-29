#ifndef MENU_OPTIONSMENU_H
#define MENU_OPTIONSMENU_H

#include "core/String.h"
#include "game/GameTypes.h"

class FxCheckBox;
class FxDragWidget;
class FxWidget;
template <class T> class NiPointer;
template <class T> class NiTArray;

// The options page (the pause menu's Options tab, and the main menu's options): three lists of rows, the main one,
// the video settings and the audio settings. A row is its label and, for a setting, a slider or a check box.
enum eOptionRow {
    OPT_Gamma = 0,
    OPT_WaterDetail = 1,
    OPT_ObjectDetail = 2,
    OPT_WorldDetail = 3,
    OPT_Resolution = 4,
#ifdef PIRATES_MODERN
    // The rows are numbered in order (the lists are ranges of them), so the modern build's own rows shift the rest.
    OPT_WindowMode,           // the display mode for the next start (platform/Application.h's eWindowMode)
    OPT_Monitor,              // the monitor for the next start (platform/Application.h's g_monitorSetting); shown
                              // only with more than one
    OPT_ClipCursor,          // Config.ini's ClipCursor, a check box; applied at once, greyed in a window
#endif
    OPT_Shadows,
    OPT_AdvancedLighting,
#ifdef PIRATES_MODERN
    OPT_TextureFiltering,     // render/Renderer.h's eTextureFiltering, a list; in place of the Trilinear check box
    OPT_Antialiasing,         // render/Renderer.h's g_antialiasing and g_bSupersampling, a list; the samples at once
    OPT_VSync,                // render/FramePacing.h's g_bVsync, a check box; applied at once (a device reset)
    OPT_FrameRateLimit,       // render/FramePacing.h's g_frameRateLimit, a list; applied at once
    OPT_FieldOfView,          // render/GameCamera.h's g_fieldOfView, a slider in degrees; applied at once
#else
    OPT_TrilinearFiltering,
#endif
    OPT_DisableShaders,
    OPT_ExitVideoSettings,
    OPT_MasterVolume,
    OPT_MusicVolume,
    OPT_SoundVolume,
    OPT_DanceMusicVolume,
    OPT_3DSoundDriver,
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    OPT_HeadphoneAudio,       // audio/AudioDriver.h's g_headphoneAudio, a choice; the next start. Shown only where
                              // the audio has a 3D back end (MilesHeadphoneAudioAvailable)
#endif
    OPT_ExitAudioSettings,
#ifdef PIRATES_MODERN
    // The Challenge settings (game/Challenge.h), on two pages: headings (IsOptionHeading), check boxes and choices
    // that a click steps through. Each changes at once and is written to Config.ini when the page closes.
    OPT_ChallengeCareer,      // heading
    OPT_IronMan,              // taken by the next career that starts
    OPT_Aging,
    OPT_ChallengeCrew,        // heading
    OPT_CrewHappiness,
    OPT_ChallengeBattle,      // heading
    OPT_TenaciousTopPirates,
    OPT_ShotSpeed,            // taken by the next battle
    OPT_ChallengePromotions,  // heading
    OPT_PromotionDifficulty,
    OPT_ResetFavorOnPromotion,
    OPT_NoGovernorDiscount,
    OPT_RelationsSettings,    // opens the second page
    OPT_ExitChallengeSettings,
    OPT_ChallengeRelations,   // heading
    OPT_IndianRelations,
    OPT_JesuitRelations,
    OPT_PirateHavenRelations,
    OPT_DisguisesOnFoot,
    OPT_AttackMakesWanted,
    OPT_AttackCostsRank,
    OPT_EndlessWars,
    OPT_EnemyMerchantsRefuse,
    OPT_ExitRelationsSettings,
    // The Controller Settings page: the pads' rows show only with the pads read (Config.ini's Gamepad), the timing
    // rows always. Each changes at once and is written to Config.ini when the page closes.
    OPT_DeadZone,             // platform/Gamepad.h's GetGamepadDeadZone, a slider of GAMEPAD_DEAD_ZONE_MAX / 0.05 steps
    OPT_DeadZoneShape,        // g_gamepadDeadZoneShape, a choice
    OPT_Vibration,            // g_bGamepadVibration and g_gamepadRumbleStrength, a choice: Off, 25 .. 100%
    OPT_NintendoLayout,       // g_gamepadNintendoLayout, a choice
    OPT_DuelChordTime,        // g_duelChordMs, a choice
    OPT_DanceTiming,          // dance/Dance.h's g_danceLeniency, a choice
    OPT_DuelTiming,           // duel/Duel.h's g_duelLeniency, a choice
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    OPT_SteamKeyboard,        // platform/SdlHost.h's g_bSteamKeyboard, a check box
#endif
    OPT_ExitControllerSettings,
#endif
#ifdef PIRATES_PVP
    // The Multiplayer settings page: the session rules (menu/PvpMenu.h). The host governs the session -- its values
    // ride STATUS to the guests, and a guest's rows are read-only here ("set by host"). Each change applies at once
    // (and rides the session); written to Config.ini when the page closes.
    OPT_PvpHeading,           // heading
    OPT_PvpEnabled,           // PvP battles on or off: the switch turns the overworld attack's peer candidacy off
    OPT_PvpShipLoss,          // a lost PvP battle takes the loser's ship: the winner captures it, and the loser with
                              // no other ship is marooned or imprisoned
    OPT_PvpVictorGold,        // the victor's share (0..100%) of the peer ship's worth, as gold: a slider
    OPT_ExitPvpSettings,
#endif
    OPT_VideoSettings,
    OPT_AudioSettings,
    OPT_SailsAndFlags,
#ifdef PIRATES_MODERN
    OPT_ControlScheme,        // the key map, the number pad's or WASD (input/Input.h's eControlScheme)
    OPT_ControllerLayout,     // opens the controls page (ui/ControlsPage.h); with the pads read (Config.ini's Gamepad)
    OPT_ControllerSettings,   // opens the Controller Settings page (the pads' dead zone, rumble and reading, the
                              // dance's and the duel's timing)
    OPT_ShipHails,            // how long a ship's hail lines are shown (sailing/SailingRender.h's g_shipHailPercent)
    OPT_GameplayFixes,        // opens the list of the gameplay fixes (game/GameGlobals.h's eGameplayFix) to toggle
    OPT_Challenge,            // opens the Challenge settings' first page
#ifdef PIRATES_PVP
    OPT_Multiplayer,          // opens the Multiplayer settings page (the session rules, menu/PvpMenu.h)
#endif
#endif
    OPT_AbandonGame,          // shown in a game only
    OPT_QuitGame,             // shown in a game only
    OPT_Return,               // to the game, or to the main menu
    OPT_XboxLive,             // the console's rows, from here to OPT_DrawSafeArea: labelled, never shown
    OPT_ShowFPS,
    OPT_ShowTextureInfo,
    OPT_DumpMemoryStats,
    OPT_Wireframe,
    OPT_DrawSafeArea,
    OPT_COUNT,
};

// The lists, [first, last] each.
enum {
    OPT_VIDEO_FIRST = OPT_Gamma,
    OPT_VIDEO_LAST = OPT_ExitVideoSettings,
    OPT_AUDIO_FIRST = OPT_MasterVolume,
    OPT_AUDIO_LAST = OPT_ExitAudioSettings,
    OPT_MAIN_FIRST = OPT_VideoSettings,
    OPT_MAIN_LAST = OPT_DrawSafeArea,
#ifdef PIRATES_MODERN
    OPT_CHALLENGE_FIRST = OPT_ChallengeCareer,
    OPT_CHALLENGE_LAST = OPT_ExitChallengeSettings,
    OPT_RELATIONS_FIRST = OPT_ChallengeRelations,
    OPT_RELATIONS_LAST = OPT_ExitRelationsSettings,
    OPT_CONTROLLER_FIRST = OPT_DeadZone,
    OPT_CONTROLLER_LAST = OPT_ExitControllerSettings,
#endif
#ifdef PIRATES_PVP
    OPT_PVP_FIRST = OPT_PvpHeading,
    OPT_PVP_LAST = OPT_ExitPvpSettings,
#endif
};

// A display mode the resolution slider offers: the adapter's mode index and its size.
struct DisplayMode {
    unsigned int adapterMode;
    int width;
    int height;
};

// The 3D sound providers the options page offers (the others Miles lists are left out): five names, filled in at run
// time (no writer found in the game band).
const int KNOWN_3D_SOUND_PROVIDER_COUNT = 5;
extern const char* g_known3DSoundProviders[KNOWN_3D_SOUND_PROVIDER_COUNT];
// The provider (by its Miles name, case ignored) is one of them.
bool IsKnown3DSoundProvider(String name);

// Runs the options page until it is left. filesEnabled: quitting saves the game as "quit" (otherwise the last
// automatic save is copied to "quit").
void RunOptionsPage(bool filesEnabled);

// widgets: the page's OPT_COUNT widgets, by row (NULL for a row without one).
// The rows' widgets: a slider (steps + 1 positions, set from the row's setting) and a check box, made at (x, y) in
// 640 x 480 units, added to the pause menu's widgets and attached under their root.
FxDragWidget* AddOptionSlider(const char* name, const char* model, int row, float x, float y, float length,
                              int steps);
FxCheckBox* AddOptionCheckBox(const char* name, const char* model, int row, bool checked, float x, float y);
// Lists the renderer's adapter modes the resolution slider offers into *table (made, with a terminating entry of -1s,
// when it is NULL) and returns their number: 32-bit modes at least 640 wide and 4:3 only.
int BuildModeList(DisplayMode** table);
// The row's label, into g_strBuffer.
void SetOptionLabel(int row);
// The row cannot be used (no pixel shaders, no 3D sound, no custom sails or flags).
bool IsOptionDisabled(int row);
// The row's value where it is shown as text (the resolution, the 3D sound driver), at (x, y) in screen units.
void DrawOptionValue(int row, NiPointer<FxWidget>* widgets, int x, int y);
// The width of the widest label of the rows shown in [first, last]; withControls: room for the widest control too.
int MeasureOptionRows(int first, int last, NiPointer<FxWidget>* widgets, bool withControls);
// What the page needs before it is shown: the custom sails and flags, whether there is 3D sound, the display modes.
void InitOptionsPage();
// Makes the widgets of the rows shown in [first, last] around centreX and removes the others' (-1, -1: all).
void ShowOptionRows(int first, int last, int centreX, NiPointer<FxWidget>* widgets);
// Applies what the widgets of [first, last] are set to: the settings that changed, the resolution after asking.
void ApplyOptionRows(int first, int last, NiPointer<FxWidget>* widgets);

// The custom sails and flags picker (the options page's "Modify Your Ship's Sails And Flags"); standalone: run
// without the pause menu. True when the game is to quit.
bool RunSailsAndFlagsPage(bool standalone, int sailCount, NiTArray<String>* sails, int flagCount,
                          NiTArray<String>* flags);

#endif
