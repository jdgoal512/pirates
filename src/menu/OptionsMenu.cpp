#include "menu/OptionsMenu.h"

#include <string.h>

#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
#include <miles_ext.h>
#endif
#include <NiDX9Renderer.h>
#include <NiDX9SystemDesc.h>
#include <NiSourceTexture.h>
#include <NiTArray.h>
#include <NiTexturingProperty.h>

#include "audio/AudioControl.h"
#include "audio/AudioManager.h"
#include "audio/AudioScripts.h"
#include "audio/AudioSystem.h"
#include "audio/GameAudio.h"
#include "core/Angles.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/Challenge.h"
#include "game/GameGlobals.h"
#include "game/SaveGame.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#ifdef PIRATES_PVP
#include "menu/PvpMenu.h"
#include "net/NetSession.h"
#endif
#include "platform/WinMain.h"
#ifdef PIRATES_MODERN
#include "dance/Dance.h"
#include "duel/Duel.h"
#include "platform/Gamepad.h"
#endif
#include "render/FrameRender.h"
#include "render/FramePacing.h"
#include "render/GameCamera.h"
#include "render/HudDraw.h"
#include "render/HudPanel.h"
#include "render/InterfaceTexture.h"
#include "render/ModelParts.h"
#include "render/Renderer.h"
#include "render/SceneModel.h"
#include "render/Sky.h"
#include "render/Water.h"
#include "render/Widescreen.h"
#include "sailing/SailingRender.h"
#include "terrain/LandscapeConfig.h"
#include "ui/FxWidgets.h"
#include "ui/MessageBox.h"
#include "ui/PadGlyphs.h"
#ifdef PIRATES_MODERN
#include "ui/ControlsPage.h"
#include "ui/PadLegend.h"
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
#include "platform/SdlHost.h"
#endif
#endif

// The rows are 26 units apart from a fifth of the screen down; the highlight bar is 24 high and 32 wider than the
// widest label.
static const int s_optionRowSpacing = 26;
static const int s_optionRowHeight = 24;
static const int s_optionRowMargin = 32;
// The slider's bar is drawn 174 units left of the middle of the label column's right side.
static const int s_optionControlOffset = 174;
static const int s_videoListShift = 32;
#ifdef PIRATES_MODERN
// How far the version is lifted in the pause menu while the pad's legend is drawn where it was.
static const int s_versionLegendLift = 16;
// The room a list has (GetOptionListLayout): in the pause menu it ends above the pad's legend over the tab bar
// (ui/PadLegend.cpp's, its text from y 404), elsewhere above the legend at the bottom of the screen (from y 450); a
// list that would not fit starts at s_listTopRaised instead of a fifth of the way down, its rows closer.
static const int s_listBottomOverLegend = 398;
static const int s_listBottomOverBarLegend = 446;
static const int s_listTopRaised = 80;
#endif
// A provider name longer than this is cut to s_providerNameCut characters and "...".
static const unsigned int s_providerNameMax = 43;
static const int s_providerNameCut = 40;


// The custom sails and flags found in the game's and the user's custom folders (InitOptionsPage).
static NiTArray<String> s_customSails;
static NiTArray<String> s_customFlags;
static int s_customFlagCount;
static int s_customSailCount;
static bool s_has3DSound;               // a usable 3D sound provider
static bool s_hasCustomEmblems;         // a custom sail or flag
// The resolution slider's modes (BuildModeList), the one in use and the one the slider is on.
static DisplayMode* s_displayModes;
static int s_displayModeCount = -1;
static int s_appliedDisplayMode = -1;  // stays -1 when the window's size is none of the modes
static int s_chosenDisplayMode = -1;
static int s_gammaStep;              // the gamma slider's step last applied
#ifdef PIRATES_PVP
static int s_pvpGoldStep;            // the victor's-gold slider's step last applied (menu/PvpMenu.h's rules)
#endif

#ifdef PIRATES_MODERN
// The display modes as the page names them, by eWindowMode.
static const char* const s_windowModeNames[WMODE_COUNT] = {
    "Window",
    "Full Screen",
    "Borderless Full Screen",
};
static int s_monitorCount;  // the monitors when the page was opened (platform/Application.h's GetMonitorList)

// The Controller Settings page. The dead zone's slider moves in steps of s_deadZoneStepSize; s_deadZoneStep is the
// step last applied, so a Config.ini value between steps stays until the slider is moved. The rumble's choices are
// Off and s_vibrationStepPercent apart up to the full strength; the duel's chord times are s_duelChordChoices.
static const float s_deadZoneStepSize = 0.05f;
static int s_deadZoneStep;
static const int s_vibrationStepPercent = 25;
static const int s_duelChordChoices[] = {0, 35, DUEL_CHORD_MS_DEFAULT, 120, 200};
static const int s_duelChordChoiceCount = (int)(sizeof(s_duelChordChoices) / sizeof(s_duelChordChoices[0]));
static const char* const s_timingLeniencyNames[] = {"Original", "Relaxed", "Very Relaxed"};

// The Challenge pages' check boxes: the row, its widget's name and its setting.
struct ChallengeCheckRow {
    int row;
    const char* widget;
    bool* setting;
};
static const ChallengeCheckRow s_challengeCheckRows[] = {
    {OPT_IronMan, "IronManCheckbox", &g_bIronManNewCareers},
    {OPT_CrewHappiness, "CrewHappinessCheckbox", &g_bReformedCrewHappiness},
    {OPT_TenaciousTopPirates, "TopPiratesCheckbox", &g_bTenaciousTopPirates},
    {OPT_ResetFavorOnPromotion, "ResetFavorCheckbox", &g_bResetFavorOnPromotion},
    {OPT_NoGovernorDiscount, "GovernorDiscountCheckbox", &g_bNoGovernorDiscount},
    {OPT_IndianRelations, "IndianRelationsCheckbox", &g_bIndianRelations},
    {OPT_JesuitRelations, "JesuitRelationsCheckbox", &g_bJesuitRelations},
    {OPT_PirateHavenRelations, "PirateHavenCheckbox", &g_bPirateHavenRelations},
    {OPT_DisguisesOnFoot, "DisguisesOnFootCheckbox", &g_bDisguisesOnFoot},
    {OPT_AttackMakesWanted, "AttackWantedCheckbox", &g_bAttackMakesWanted},
    {OPT_EndlessWars, "EndlessWarsCheckbox", &g_bEndlessWars},
    {OPT_EnemyMerchantsRefuse, "EnemyMerchantsCheckbox", &g_bEnemyMerchantsRefuse},
};

static const ChallengeCheckRow* FindChallengeCheckRow(int row)
{
    for (int i = 0; i < (int)(sizeof(s_challengeCheckRows) / sizeof(s_challengeCheckRows[0])); i++) {
        if (s_challengeCheckRows[i].row == row) {
            return &s_challengeCheckRows[i];
        }
    }
    return NULL;
}

// A heading of the Challenge pages: its label only, never chosen.
static bool IsOptionHeading(int row)
{
#ifdef PIRATES_PVP
    if (row == OPT_PvpHeading) {
        return true;
    }
#endif
    return row == OPT_ChallengeCareer || row == OPT_ChallengeCrew || row == OPT_ChallengeBattle ||
           row == OPT_ChallengePromotions || row == OPT_ChallengeRelations;
}
#endif

bool IsKnown3DSoundProvider(String name)
{
    for (int i = 0; i < KNOWN_3D_SOUND_PROVIDER_COUNT; i++) {
        if (_stricmp(name.m_chars, g_known3DSoundProviders[i]) == 0) {
            return true;
        }
    }
    return false;
}

// Abandon and Quit are shown in a game only; the console's rows never.
static __forceinline bool IsOptionRowShown(int row)
{
    switch (row) {
#ifdef PIRATES_PVP
    case OPT_Multiplayer:
        // The session rules' page: shown only while a session exists (hosting or connected). The row and the page
        // it opens govern nothing with no session; the host operates them and a guest reads (Pvp_RowsReadOnly).
        return Pvp_InSession();
#endif
#ifdef PIRATES_MODERN
    case OPT_AbandonGame:
        // Iron-man: no leaving a career without its save.
        return g_pPauseMenu->m_open && !g_bIronManCareer;
#else
    case OPT_AbandonGame:
#endif
    case OPT_QuitGame:
        return g_pPauseMenu->m_open;
    case OPT_XboxLive:
    case OPT_ShowFPS:
    case OPT_ShowTextureInfo:
    case OPT_DumpMemoryStats:
    case OPT_Wireframe:
    case OPT_DrawSafeArea:
        return false;
#ifdef PIRATES_MODERN
    case OPT_Monitor:
        return s_monitorCount > 1;
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    case OPT_HeadphoneAudio:
        return MilesHeadphoneAudioAvailable();
#endif
    case OPT_ControllerLayout:
    case OPT_DeadZone:
    case OPT_DeadZoneShape:
    case OPT_Vibration:
    case OPT_NintendoLayout:
    case OPT_DuelChordTime:
        // Off in Config.ini (Gamepad = 0), the pads are not read: no rows for them (D16). The Controller Settings
        // page keeps its timing rows, which are the keyboard's too.
        return g_bGamepadEnabled;
#endif
    }
    return true;
}

// A row's widget, attached under the pause menu's widget root.
static __forceinline void ShowOptionWidget(FxWidget* widget)
{
    FxWidgetManager* manager = g_pPauseMenu->m_widgets;
    manager->AddWidget(widget);
    manager->m_root->AttachChild(widget, true);
    widget->UpdateProperties();
    widget->Update(0.0f, true);
}

FxDragWidget* AddOptionSlider(const char* name, const char* model, int row, float x, float y, float length,
                              int steps)
{
    float left = x * 1.6f;
    float top = y * 1.6f;
    NiRect<float> range;
    range.m_left = left;
    range.m_right = length * 1.6f * 1.6f * 0.98f + left;
    range.m_top = top;
    range.m_bottom = top;
    FxDragWidget* slider = new FxDragWidget(name, model, left, top, -10.0f, 1.0f, NULL);
    slider->SetDragRange(range);
    slider->m_stepCountX = steps;
    slider->m_stepCountY = 1;
    if (steps == 0) {
        slider->m_stepCountX = 1;
    }
    slider->m_id = row;
    switch (row) {
    case OPT_Gamma:
        slider->SetStepX((int)((g_gamma - 0.5f) * slider->m_stepCountX));
        break;
    case OPT_WaterDetail:
        slider->SetStepX(g_waterDetail);
        break;
    case OPT_ObjectDetail:
        slider->SetStepX(g_objectDetail);
        break;
    case OPT_WorldDetail:
        slider->SetStepX(g_pLandscapeManager->m_worldDetail);
        break;
    case OPT_MasterVolume:
    case OPT_MusicVolume:
    case OPT_SoundVolume:
    case OPT_DanceMusicVolume:
        if (g_bEnableSound) {
            VolumeChannel* channel = GetAudioSystem().GetChannel(VC_Master + row - OPT_MasterVolume);
            slider->SetStepX((int)(slider->m_stepCountX * channel->m_volume));
        }
        break;
#ifdef PIRATES_MODERN
    case OPT_DeadZone:
        s_deadZoneStep = (int)(GetGamepadDeadZone() / s_deadZoneStepSize + 0.5f);
        slider->SetStepX(s_deadZoneStep);
        break;
    case OPT_FieldOfView:
        slider->SetStepX(g_fieldOfView - FIELD_OF_VIEW_MIN);
        break;
#endif
    }
    ShowOptionWidget(slider);
    return slider;
}

FxCheckBox* AddOptionCheckBox(const char* name, const char* model, int row, bool checked, float x, float y)
{
    FxCheckBox* box = new FxCheckBox(name, model, x * 1.6f, y * 1.6f, -10.0f, 1.0f, NULL);
    box->m_sequence[0] = 0;
    box->m_sequence[1] = 1;
    box->m_id = row;
    box->SetChecked(checked);
    ShowOptionWidget(box);
    return box;
}

#ifdef PIRATES_MODERN
// Whether mode a goes before mode b in the resolution list: narrower first, then lower.
static bool IsDisplayModeBefore(const DisplayMode& a, const DisplayMode& b)
{
    return a.width < b.width || (a.width == b.width && a.height < b.height);
}

// Widescreen: every distinct size of the adapter's X8R8G8B8 modes of at least 640 x 480, of any shape (the engine
// keeps one mode per size and format, its refresh rates folded in), smallest first, the desktop's size first of all,
// and the size in use added when the adapter does not list it (one typed into Config.ini). Vanilla lists the 4:3
// modes only, in the adapter's order. The table ends with a mode of width -1, as vanilla's.
int BuildModeList(DisplayMode** table)
{
    if (*table != NULL) {
        delete[] *table;
        *table = NULL;
    }
    unsigned int adapterModes = 0;
    const NiDX9AdapterDesc* adapter = NULL;
    NiDX9Renderer* renderer = NiDynamicCast(NiDX9Renderer, g_spRenderer);
    if (renderer != NULL) {
        adapter = renderer->GetAdapterDesc();
        if (adapter != NULL) {
            adapterModes = adapter->GetModeCount();
        }
    }
    // The adapter's modes, the size in use and the end marker.
#if defined(PIRATES_MACOS)
    // macOS: the monitor's sizes in pixels from SDL (SdlGetMonitorModeSizes), the desktop's first, the same on both
    // renderers: the adapter lists SDL's sizes in points, and what each renderer reports for a HiDPI mode differs.
    int macWidths[256];
    int macHeights[256];
    adapterModes = SdlGetMonitorModeSizes(GetGameMonitor(), macWidths, macHeights, 256);
#endif
    DisplayMode* modes = new DisplayMode[adapterModes + 2];
    int count = 0;
    for (unsigned int i = 0; i < adapterModes; i++) {
#if defined(PIRATES_MACOS)
        if (macWidths[i] < 640 || macHeights[i] < 480) {
            continue;
        }
        DisplayMode candidate;
        candidate.adapterMode = 0xffffffff;
        candidate.width = macWidths[i];
        candidate.height = macHeights[i];
#else
        const NiDX9AdapterDesc::ModeDesc* mode = adapter->GetMode(i);
#ifdef PIRATES_ANDROID
        // Android's floor is the fill bisect's low end (d3d9gles' DisplayModes adds 480x360; the present blit
        // stretches any back buffer to the window, and input maps through it).
        const unsigned minW = 480, minH = 360;
#else
        const unsigned minW = 640, minH = 480;
#endif
        if (mode == NULL || mode->m_eD3DFormat != D3DFMT_X8R8G8B8 || mode->m_uiWidth < minW || mode->m_uiHeight < minH) {
            continue;
        }
        DisplayMode candidate;
        candidate.adapterMode = i;
        candidate.width = mode->m_uiWidth;
        candidate.height = mode->m_uiHeight;
#endif
        int at = count;
        while (at > 0 && IsDisplayModeBefore(candidate, modes[at - 1])) {
            at--;
        }
        if (at > 0 && modes[at - 1].width == candidate.width && modes[at - 1].height == candidate.height) {
            continue;
        }
        memmove(&modes[at + 1], &modes[at], (count - at) * sizeof(DisplayMode));
        modes[at] = candidate;
        count++;
    }
    bool listed = false;
    for (int i = 0; i < count; i++) {
        if (modes[i].width == g_windowWidth && modes[i].height == g_windowHeight) {
            listed = true;
            break;
        }
    }
    if (!listed && g_windowWidth > 0 && g_windowHeight > 0) {
        DisplayMode current;
        current.adapterMode = 0xffffffff;
        current.width = g_windowWidth;
        current.height = g_windowHeight;
        int at = count;
        while (at > 0 && IsDisplayModeBefore(current, modes[at - 1])) {
            at--;
        }
        memmove(&modes[at + 1], &modes[at], (count - at) * sizeof(DisplayMode));
        modes[at] = current;
        count++;
    }
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    struct {
        int dmPelsWidth;
        int dmPelsHeight;
        int rate;
    } desktop;
#if defined(PIRATES_MACOS)
    // The desktop's size in pixels (the first the list was made of).
    desktop.rate = 0;
    desktop.dmPelsWidth = adapterModes > 0 ? macWidths[0] : 0;
    desktop.dmPelsHeight = adapterModes > 0 ? macHeights[0] : 0;
    if (adapterModes > 0) {
#else
    if (SdlGetDesktopMode(NULL, &desktop.dmPelsWidth, &desktop.dmPelsHeight, &desktop.rate)) {
#endif
#else
    DEVMODEA desktop;
    memset(&desktop, 0, sizeof(desktop));
    desktop.dmSize = sizeof(desktop);
    if (EnumDisplaySettingsA(NULL, ENUM_REGISTRY_SETTINGS, &desktop)) {
#endif
        for (int i = 0; i < count; i++) {
            if (modes[i].width == (int)desktop.dmPelsWidth && modes[i].height == (int)desktop.dmPelsHeight) {
                DisplayMode first = modes[i];
                memmove(&modes[1], &modes[0], i * sizeof(DisplayMode));
                modes[0] = first;
                break;
            }
        }
    }
    modes[count].adapterMode = 0xffffffff;
    modes[count].width = -1;
    modes[count].height = -1;
    *table = modes;
    return count;
}
#else
int BuildModeList(DisplayMode** table)
{
    int count = 0;
    NiDX9Renderer* renderer = NiDynamicCast(NiDX9Renderer, g_spRenderer);
    if (renderer != NULL) {
        const NiDX9AdapterDesc* adapter = renderer->GetAdapterDesc();
        if (adapter != NULL) {
            for (unsigned int i = 0; i < adapter->GetModeCount(); i++) {
                const NiDX9AdapterDesc::ModeDesc* mode = adapter->GetMode(i);
                if (mode != NULL && mode->m_eD3DFormat == D3DFMT_X8R8G8B8 && mode->m_uiWidth >= 640
                    && mode->m_uiHeight * 100 / mode->m_uiWidth == 75) {
                    if (*table != NULL) {
                        (*table)[count].adapterMode = i;
                        (*table)[count].width = mode->m_uiWidth;
                        (*table)[count].height = mode->m_uiHeight;
                    }
                    count++;
                }
            }
        }
    }
    if (*table == NULL) {
        *table = new DisplayMode[count + 1];
        BuildModeList(table);
        (*table)[count].adapterMode = 0xffffffff;
        (*table)[count].width = -1;
        (*table)[count].height = -1;
    }
    return count;
}
#endif

void SetOptionLabel(int row)
{
    switch (row) {
    case OPT_Gamma:
        g_textFormatter.SetText("Picture Gamma");
        break;
    case OPT_WaterDetail:
        g_textFormatter.SetText("Water Detail");
        break;
    case OPT_ObjectDetail:
        g_textFormatter.SetText("Object Detail");
        break;
    case OPT_WorldDetail:
        g_textFormatter.SetText("World Detail");
        break;
    case OPT_Resolution:
        g_textFormatter.SetText("Change Video Resolution");
        break;
#ifdef PIRATES_MODERN
    case OPT_WindowMode:
        g_textFormatter.SetText("Display Mode");
        break;
    case OPT_Monitor:
        g_textFormatter.SetText("Monitor");
        break;
    case OPT_ClipCursor:
        g_textFormatter.SetText("Confine Mouse to Window");
        break;
#endif
    case OPT_Shadows:
        g_textFormatter.SetText("Enable Shadows");
        break;
    case OPT_AdvancedLighting:
        g_textFormatter.SetText("Enable Advanced Lighting");
        break;
#ifdef PIRATES_MODERN
    case OPT_TextureFiltering:
        g_textFormatter.SetText("Texture Filtering");
        break;
    case OPT_Antialiasing:
        g_textFormatter.SetText("Antialiasing");
        break;
    case OPT_VSync:
        g_textFormatter.SetText("Vertical Sync");
        break;
    case OPT_FrameRateLimit:
        g_textFormatter.SetText("Frame Rate Limit");
        break;
    case OPT_FieldOfView:
        g_textFormatter.SetText("Field of View");
        break;
#else
    case OPT_TrilinearFiltering:
        g_textFormatter.SetText("Enable Trilinear Filtering");
        break;
#endif
    case OPT_DisableShaders:
        g_textFormatter.SetText("Disable Shaders");
        break;
    case OPT_ExitVideoSettings:
        g_textFormatter.SetText("Exit Video Settings");
        break;
    case OPT_MasterVolume:
        g_textFormatter.SetText("Master Volume");
        break;
    case OPT_MusicVolume:
        g_textFormatter.SetText("Music Volume");
        break;
    case OPT_SoundVolume:
        g_textFormatter.SetText("Sound FX Volume");
        break;
    case OPT_DanceMusicVolume:
        g_textFormatter.SetText("Dance Music Volume");
        break;
    case OPT_3DSoundDriver:
        g_textFormatter.SetText("3D Sound Driver");
        break;
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    case OPT_HeadphoneAudio:
        g_textFormatter.SetText("3D Headphone Audio");
        break;
#endif
    case OPT_ExitAudioSettings:
        g_textFormatter.SetText("Exit Audio Settings");
        break;
    case OPT_VideoSettings:
        g_textFormatter.SetText("Video Settings");
        break;
    case OPT_AudioSettings:
        g_textFormatter.SetText("Audio Settings");
        break;
    case OPT_SailsAndFlags:
        g_textFormatter.SetText("Modify Your Ship's Sails And Flags");
        break;
#ifdef PIRATES_MODERN
    case OPT_ControlScheme:
        g_textFormatter.SetText(g_controlScheme == CTRL_SCHEME_Wasd ? "Controls: WASD" : "Controls: Numpad");
        break;
    case OPT_ControllerLayout:
        g_textFormatter.SetText("Controller Layout");
        break;
    case OPT_ControllerSettings:
        g_textFormatter.SetText("Controls and Timing");
        break;
    case OPT_ShipHails:
        g_textFormatter.SetText(g_shipHailPercent <= 100   ? "Ship Hails: Normal"
                                : g_shipHailPercent <= 150 ? "Ship Hails: Slow"
                                : g_shipHailPercent <= 200 ? "Ship Hails: Slower"
                                                           : "Ship Hails: Slowest");
        break;
    case OPT_GameplayFixes:
        g_textFormatter.SetText("Gameplay Fixes...");
        break;
    case OPT_Challenge:
        g_textFormatter.SetText("Challenge Settings");
        break;
#ifdef PIRATES_PVP
    case OPT_Multiplayer:
        g_textFormatter.SetText("Multiplayer Settings");
        break;
    case OPT_PvpHeading:
        g_textFormatter.SetText("Session Rules");
        break;
    case OPT_PvpEnabled:
        g_textFormatter.SetText(Pvp_RowsReadOnly() ? "PvP Battles (set by host)" : "PvP Battles");
        break;
    case OPT_PvpShipLoss:
        g_textFormatter.SetText(Pvp_RowsReadOnly() ? "Ship Loss (set by host)" : "Ship Loss");
        break;
    case OPT_PvpVictorGold:
        g_textFormatter.SetText(Pvp_RowsReadOnly() ? "Victor's Gold (set by host)" : "Victor's Gold");
        break;
    case OPT_ExitPvpSettings:
        g_textFormatter.SetText("Exit Multiplayer Settings");
        break;
#endif
    case OPT_ChallengeCareer:
        g_textFormatter.SetText("Career");
        break;
    case OPT_IronMan:
        g_textFormatter.SetText("Iron-man (New Careers)");
        break;
    case OPT_Aging:
        g_textFormatter.SetText("Aging");
        break;
    case OPT_ChallengeCrew:
        g_textFormatter.SetText("Crew");
        break;
    case OPT_CrewHappiness:
        g_textFormatter.SetText("Crew Wants Paying");
        break;
    case OPT_ChallengeBattle:
        g_textFormatter.SetText("Battle");
        break;
    case OPT_TenaciousTopPirates:
        g_textFormatter.SetText("Top Pirates Never Surrender");
        break;
    case OPT_ShotSpeed:
        g_textFormatter.SetText("Cannonball Speed");
        break;
    case OPT_ChallengePromotions:
        g_textFormatter.SetText("Promotions");
        break;
    case OPT_PromotionDifficulty:
        g_textFormatter.SetText("Favor Needed");
        break;
    case OPT_ResetFavorOnPromotion:
        g_textFormatter.SetText("Promotions Spend Favor");
        break;
    case OPT_NoGovernorDiscount:
        g_textFormatter.SetText("No Governor Discount");
        break;
    case OPT_RelationsSettings:
        g_textFormatter.SetText("Relations Settings");
        break;
    case OPT_ExitChallengeSettings:
        g_textFormatter.SetText("Exit Challenge Settings");
        break;
    case OPT_ChallengeRelations:
        g_textFormatter.SetText("Relations");
        break;
    case OPT_IndianRelations:
        g_textFormatter.SetText("Indian Relations");
        break;
    case OPT_JesuitRelations:
        g_textFormatter.SetText("Jesuit Relations");
        break;
    case OPT_PirateHavenRelations:
        g_textFormatter.SetText("Pirate Haven Relations");
        break;
    case OPT_DisguisesOnFoot:
        g_textFormatter.SetText("Disguises on Foot");
        break;
    case OPT_AttackMakesWanted:
        g_textFormatter.SetText("Attacks Make You Wanted");
        break;
    case OPT_AttackCostsRank:
        g_textFormatter.SetText("Attacks Cost Rank");
        break;
    case OPT_EndlessWars:
        g_textFormatter.SetText("Endless Wars");
        break;
    case OPT_EnemyMerchantsRefuse:
        g_textFormatter.SetText("Enemy Merchants Refuse");
        break;
    case OPT_ExitRelationsSettings:
        g_textFormatter.SetText("Exit Relations Settings");
        break;
    case OPT_DeadZone:
        g_textFormatter.SetText("Stick Dead Zone");
        break;
    case OPT_DeadZoneShape:
        g_textFormatter.SetText("Dead Zone Shape");
        break;
    case OPT_Vibration:
        g_textFormatter.SetText("Vibration");
        break;
    case OPT_NintendoLayout:
        g_textFormatter.SetText("Nintendo Button Layout");
        break;
    case OPT_DuelChordTime:
        g_textFormatter.SetText("Duel Button Chord Time");
        break;
    case OPT_DanceTiming:
        g_textFormatter.SetText("Dance Timing");
        break;
    case OPT_DuelTiming:
        g_textFormatter.SetText("Duel Timing");
        break;
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    case OPT_SteamKeyboard:
        g_textFormatter.SetText("Steam On-screen Keyboard");
        break;
#endif
    case OPT_ExitControllerSettings:
        g_textFormatter.SetText("Exit Controls and Timing");
        break;
#endif
    case OPT_AbandonGame:
        g_textFormatter.SetText("Abandon Game");
        break;
    case OPT_QuitGame:
        g_textFormatter.SetText("Quit Game");
        break;
    case OPT_Return:
        if (g_pPauseMenu->m_open) {
            g_textFormatter.SetText("Return to Game");
        } else {
            g_textFormatter.SetText("Return to Main Menu");
        }
        break;
    case OPT_XboxLive:
        g_textFormatter.SetText("Xbox Live Options");
        break;
    case OPT_ShowFPS:
        g_textFormatter.SetText("Enable FPS");
        break;
    case OPT_ShowTextureInfo:
        g_textFormatter.SetText("Enable Texture Info");
        break;
    case OPT_DumpMemoryStats:
        g_textFormatter.SetText("Dump Memory Stats");
        break;
    case OPT_Wireframe:
        g_textFormatter.SetText("Enable Wireframe");
        break;
    case OPT_DrawSafeArea:
        g_textFormatter.SetText("Draw Safe Area");
        break;
    }
}

bool IsOptionDisabled(int row)
{
    switch (row) {
    case OPT_WaterDetail:
        return g_bDisableShaders || !AreShadersSupported() || g_bDisableShadersActive;
    case OPT_DisableShaders:
        return !AreShadersSupported();
    case OPT_3DSoundDriver:
        return !s_has3DSound;
    case OPT_SailsAndFlags:
        return !s_hasCustomEmblems;
#ifdef PIRATES_MODERN
    case OPT_Gamma:
        // The gamma ramp works on a full-screen device only (render/Renderer's SetGamma). On macOS exclusive full
        // screen is a windowed device (SdlSetExclusiveFullscreen), so it never works.
#if defined(PIRATES_MACOS)
        return true;
#else
        return g_windowMode != WMODE_Exclusive;
#endif
    case OPT_ClipCursor:
        // A window's cursor is never confined (platform/Application's ClipCursorToWindow).
        return g_windowMode == WMODE_Windowed;
    case OPT_ChallengeCareer:
    case OPT_ChallengeCrew:
    case OPT_ChallengeBattle:
    case OPT_ChallengePromotions:
    case OPT_ChallengeRelations:
        // The headings: passed over by the arrow keys and given no click region.
        return true;
#endif
#ifdef PIRATES_PVP
    case OPT_PvpHeading:
        return true;
    case OPT_PvpEnabled:
    case OPT_PvpShipLoss:
    case OPT_PvpVictorGold:
        // A guest's rows: the host governs the session (its values ride STATUS, and the guest never adopts them
        // into its globals), so they are read-only -- "set by host".
        return Pvp_RowsReadOnly();
#endif
    }
    return false;
}

void DrawOptionValue(int row, NiPointer<FxWidget>* widgets, int x, int y)
{
    if (row == OPT_Resolution) {
        // A one-mode list's slider is bumped to two steps (AddOptionSlider), so it can rest on the table's end
        // marker: show the last real mode rather than -1 x -1.
        int step = NiDynamicCast(FxDragWidget, widgets[OPT_Resolution])->GetStepX();
        if (step >= s_displayModeCount) {
            step = s_displayModeCount - 1;
        }
        const DisplayMode& mode = s_displayModes[step];
        String text;
        text.Format("%d x %d", mode.width, mode.height);
        DrawHudText(NULL, text.m_chars, x + 198, y + 4, 85, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
    } else if (row == OPT_3DSoundDriver) {
        if (!s_has3DSound) {
            g_textFormatter.SetText("Not Supported");
            g_hudTextSize = 100;
            DrawHudText(NULL, g_strBuffer, x, y, 100, MENU_DISABLED_COLOUR, HUD_ALIGN_LEFT, -1, 0);
            return;
        }
        String driver(g_audioManager.m_3dDriverName);
        g_textFormatter.SetText("Default");
        if (driver.Length() != 0 && _stricmp(driver.m_chars, "Miles Fast 2D Positional Audio") != 0) {
            strcpy(g_strBuffer, driver.m_chars);
            TruncateTextToWidth(g_hudWidth / 3, NULL);
        }
        driver = g_strBuffer;
        g_hudTextSize = 100;
        DrawHudText(NULL, driver.m_chars, x, y, 100, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
#ifdef PIRATES_MODERN
    } else if (row == OPT_WindowMode) {
        g_textFormatter.SetText(s_windowModeNames[g_windowModeSetting]);
        g_hudTextSize = 100;
        DrawHudText(NULL, g_strBuffer, x, y, 100, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
    } else if (row == OPT_Monitor) {
        // 0, and a monitor that is not there, are the primary, the first of the list.
        int monitor = g_monitorSetting >= 1 && g_monitorSetting <= s_monitorCount ? g_monitorSetting : 1;
        String text;
        text.Format(monitor == 1 ? "%d (Primary)" : "%d", monitor);
        g_hudTextSize = 100;
        DrawHudText(NULL, text.m_chars, x, y, 100, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
    } else if (row == OPT_TextureFiltering) {
        g_textFormatter.SetText(GetTextureFilteringName(g_textureFiltering));
        g_hudTextSize = 100;
        DrawHudText(NULL, g_strBuffer, x, y, 100, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
    } else if (row == OPT_Antialiasing) {
        g_textFormatter.SetText(GetAntialiasingName());
        g_hudTextSize = 100;
        DrawHudText(NULL, g_strBuffer, x, y, 100, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
    } else if (row == OPT_FrameRateLimit) {
        g_textFormatter.SetText(GetFrameRateLimitName(g_frameRateLimit));
        g_hudTextSize = 100;
        DrawHudText(NULL, g_strBuffer, x, y, 100, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    } else if (row == OPT_HeadphoneAudio) {
        g_textFormatter.SetText(GetHeadphoneAudioName(g_headphoneAudio));
        g_hudTextSize = 100;
        DrawHudText(NULL, g_strBuffer, x, y, 100, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
#endif
    } else if (row == OPT_Aging || row == OPT_ShotSpeed || row == OPT_PromotionDifficulty
               || row == OPT_AttackCostsRank) {
        const char* value;
        if (row == OPT_Aging) {
            value = g_agingPercent >= AGING_PERCENT_DEFAULT  ? "Normal"
                    : g_agingPercent >= AGING_PERCENT_SLOWER ? "Slower (3/4)"
                    : g_agingPercent >= AGING_PERCENT_SLOW   ? "Slow (1/2)"
                    : g_agingPercent > AGING_PERCENT_NONE    ? "Slowest (1/4)"
                                                             : "None";
        } else if (row == OPT_ShotSpeed) {
            value = g_shotSpeedMultiplier >= SHOT_SPEED_FASTEST  ? "10 Times"
                    : g_shotSpeedMultiplier >= SHOT_SPEED_FASTER ? "5 Times"
                    : g_shotSpeedMultiplier >= SHOT_SPEED_FAST   ? "3 Times"
                                                                 : "Normal";
        } else if (row == OPT_AttackCostsRank) {
            value = g_attackRankCost >= ATTACK_RANK_EVERY   ? "Every Attack"
                    : g_attackRankCost >= ATTACK_RANK_TOWNS ? "Sacking Towns"
                                                            : "Never";
        } else {
            value = g_promotionDifficulty >= PROMOTION_DIFFICULTY_HARDEST  ? "8 Times"
                    : g_promotionDifficulty >= PROMOTION_DIFFICULTY_HARDER ? "4 Times"
                    : g_promotionDifficulty >= PROMOTION_DIFFICULTY_HARD   ? "Twice"
                                                                           : "Normal";
        }
        g_textFormatter.SetText(value);
        g_hudTextSize = 100;
        DrawHudText(NULL, g_strBuffer, x, y, 100, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
    } else if (row == OPT_DeadZone) {
        // Beside the slider, as the resolution's.
        String text;
        text.Format("%.2f", GetGamepadDeadZone());
        DrawHudText(NULL, text.m_chars, x + 198, y + 4, 85, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
    } else if (row == OPT_FieldOfView) {
        String text;
        text.Format(g_fieldOfView == FIELD_OF_VIEW_ORIGINAL ? "%d (Original)" : "%d", g_fieldOfView);
        DrawHudText(NULL, text.m_chars, x + 198, y + 4, 85, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
#ifdef PIRATES_PVP
    } else if (row == OPT_PvpVictorGold) {
        // The award, beside the slider as the dead zone's.
        int goldAmount = 0;
        Pvp_GetRules(NULL, NULL, &goldAmount);
        String text;
        text.Format("%d", goldAmount);
        DrawHudText(NULL, text.m_chars, x + 198, y + 4, 85, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
#endif
    } else if (row == OPT_DeadZoneShape || row == OPT_Vibration || row == OPT_NintendoLayout
               || row == OPT_DuelChordTime || row == OPT_DanceTiming || row == OPT_DuelTiming) {
        String text;
        if (row == OPT_DeadZoneShape) {
            text = g_gamepadDeadZoneShape == GAMEPAD_DEAD_ZONE_AXIAL ? "Original (Per Axis)" : "Radial";
        } else if (row == OPT_Vibration) {
            if (!g_bGamepadVibration || g_gamepadRumbleStrength <= 0) {
                text = "Off";
            } else {
                text.Format("%d%%", g_gamepadRumbleStrength);
            }
        } else if (row == OPT_NintendoLayout) {
            text = g_gamepadNintendoLayout != 0 ? "By Label" : "By Position";
        } else if (row == OPT_DuelChordTime) {
            if (g_duelChordMs <= 0) {
                text = "Off (Original)";
            } else {
                text.Format("%d ms", g_duelChordMs);
            }
        } else {
            int level = row == OPT_DanceTiming ? g_danceLeniency : g_duelLeniency;
            text = s_timingLeniencyNames[level < 0 ? 0 : level > 2 ? 2 : level];
        }
        g_hudTextSize = 100;
        DrawHudText(NULL, text.m_chars, x, y, 100, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
#endif
    }
}

int MeasureOptionRows(int first, int last, NiPointer<FxWidget>* widgets, bool withControls)
{
    int widest = 0;
    bool hasCheckBox = false;
    bool hasSlider = false;
    for (int row = first; row <= last; row++) {
        if (row < 0 || row >= OPT_COUNT || !IsOptionRowShown(row)) {
            continue;
        }
        SetOptionLabel(row);
        g_hudTextSize = 100;
        int width = (int)MeasureTextScaled(NULL, g_strBuffer);
        if (NiIsKindOf(FxCheckBox, widgets[row])) {
            hasCheckBox = true;
        }
        if (NiIsKindOf(FxDragWidget, widgets[row])) {
            hasSlider = true;
        }
#ifdef PIRATES_MODERN
        // The Challenge pages' values (a check box or a choice's name) are placed as the video page's are (no page of
        // the original has check boxes alone, so their narrower room is untried).
        if (row >= OPT_CHALLENGE_FIRST && row <= OPT_CONTROLLER_LAST) {
            hasSlider = true;
        }
#endif
        if (width > widest) {
            widest = width;
        }
    }
    // The slider's bar and value, or the check box, right of the labels.
    if (hasSlider && withControls) {
        return widest + 222;
    }
    if (hasCheckBox && withControls) {
        return widest + 48;
    }
    return widest;
}

void InitOptionsPage()
{
    s_customSails.RemoveAll();
    s_customFlags.RemoveAll();
    s_customSailCount = EnumerateCustom("ship_sail_emblem_lrg*.dds;ship_sail_emblem_lrg*.tga", &s_customSails);
    s_customFlagCount = EnumerateCustom("flag_*.dds;flag_*.tga", &s_customFlags);
    s_hasCustomEmblems = s_customFlagCount != 0 || s_customSailCount != 0;
    s_has3DSound = false;
    for (unsigned int i = 0; i < g_3DProviderCount; i++) {
        s_has3DSound = Is3DProviderUsable(i);
        if (s_has3DSound) {
            break;
        }
    }
    s_displayModeCount = BuildModeList(&s_displayModes);
#ifdef PIRATES_MODERN
    HMONITOR monitors[MONITOR_LIST_CAPACITY];
    s_monitorCount = GetMonitorList(monitors, MONITOR_LIST_CAPACITY);
#endif
}

#ifdef PIRATES_MODERN
// Where the list [first, last] goes: a list too long for the room above the bottom strip (the pause menu's tab bar
// with the pad's legend over it; the legend at the bottom of the screen elsewhere) starts higher and closes up. The
// Challenge pages ran under the tab bar, and the in-game list under the legend. The same whether the legend is shown
// or not: the rows' widgets are placed once, when the list is shown.
static void GetOptionListLayout(int first, int last, int* top, int* spacing)
{
    *top = g_hudHeight / 5;
    *spacing = s_optionRowSpacing;
    int shownRows = 0;
    for (int row = first; row <= last; row++) {
        shownRows += IsOptionRowShown(row) ? 1 : 0;
    }
    int bottom = g_pPauseMenu->m_open ? s_listBottomOverLegend : s_listBottomOverBarLegend;
    if (shownRows > 1 && *top + (shownRows - 1) * *spacing + s_optionRowHeight > bottom) {
        *top = s_listTopRaised;
        int fit = (bottom - *top - s_optionRowHeight) / (shownRows - 1);
        *spacing = fit < *spacing ? fit : *spacing;
    }
}
#endif

void ShowOptionRows(int first, int last, int centreX, NiPointer<FxWidget>* widgets)
{
    float y = g_hudHeight * 0.2f;
#ifdef PIRATES_MODERN
    int listTop;
    int rowSpacing;
    GetOptionListLayout(first, last, &listTop, &rowSpacing);
    y = (float)listTop;
#endif
    float x = (float)((MeasureOptionRows(first, last, widgets, false) + centreX * 2) / 2 - 63);
    for (int row = 0; row < OPT_COUNT; row++) {
        if (row < first || row > last || !IsOptionRowShown(row)) {
            if (widgets[row] != NULL) {
                g_pPauseMenu->m_widgets->RemoveWidget(widgets[row]);
                widgets[row]->GetParent()->DetachChild(widgets[row]);
            }
            widgets[row] = NULL;
            continue;
        }
        switch (row) {
        case OPT_Gamma: {
            FxDragWidget* gamma = AddOptionSlider("GammaSlider", "ScrollThumb.kfm", OPT_Gamma, x, y, 118.75f, 127);
            widgets[row] = gamma;
            s_gammaStep = gamma->GetStepX();
            break;
        }
        case OPT_WaterDetail:
            widgets[row] = AddOptionSlider("WaterDetail", "ScrollThumb.kfm", OPT_WaterDetail, x, y, 118.75f, 3);
            break;
        case OPT_ObjectDetail:
            widgets[row] = AddOptionSlider("ObjectDetail", "ScrollThumb.kfm", OPT_ObjectDetail, x, y, 118.75f, 2);
            break;
        case OPT_WorldDetail:
            widgets[row] = AddOptionSlider("WorldDetail", "ScrollThumb.kfm", OPT_WorldDetail, x, y, 118.75f, 5);
            break;
        case OPT_Resolution: {
            FxDragWidget* resolution = AddOptionSlider("Resolution", "ScrollThumb.kfm", OPT_Resolution, x, y, 118.75f,
                                                       s_displayModeCount - 1);
            widgets[row] = resolution;
            for (int i = 0; i < s_displayModeCount; i++) {
                if (s_displayModes[i].width == g_windowWidth && s_displayModes[i].height == g_windowHeight) {
                    resolution->SetStepX(i);
                    s_appliedDisplayMode = i;
                    s_chosenDisplayMode = i;
                    break;
                }
            }
            break;
        }
        case OPT_Shadows:
            widgets[row] = AddOptionCheckBox("ShadowCheckbox", "CheckBox24_24.kfm", OPT_Shadows, g_bEnableShadows != 0,
                                             x, y + 4.0f);
            break;
        case OPT_AdvancedLighting:
            widgets[row] = AddOptionCheckBox("AdvancedLightingCheckbox", "CheckBox24_24.kfm", OPT_AdvancedLighting,
                                             g_bEnableAdvLighting != 0, x, y + 4.0f);
            break;
#ifndef PIRATES_MODERN
        case OPT_TrilinearFiltering:
            widgets[row] = AddOptionCheckBox("TrilinearCheckbox", "CheckBox24_24.kfm", OPT_TrilinearFiltering,
                                             g_bTrilinearFiltering != 0, x, y + 4.0f);
            break;
#endif
        case OPT_DisableShaders:
            widgets[row] = AddOptionCheckBox("DisableShadersCheckbox", "CheckBox24_24.kfm", OPT_DisableShaders,
                                             g_bDisableShaders != 0, x, y + 4.0f);
            break;
#ifdef PIRATES_MODERN
        case OPT_ClipCursor:
            widgets[row] = AddOptionCheckBox("ClipCursorCheckbox", "CheckBox24_24.kfm", OPT_ClipCursor, g_bClipCursor,
                                             x, y + 4.0f);
            break;
        case OPT_VSync:
            widgets[row] = AddOptionCheckBox("VSyncCheckbox", "CheckBox24_24.kfm", OPT_VSync, g_bVsync, x, y + 4.0f);
            break;
        case OPT_DeadZone:
            widgets[row] = AddOptionSlider("DeadZoneSlider", "ScrollThumb.kfm", OPT_DeadZone, x, y, 118.75f,
                                           (int)(GAMEPAD_DEAD_ZONE_MAX / s_deadZoneStepSize + 0.5f));
            break;
        case OPT_FieldOfView:
            widgets[row] = AddOptionSlider("FieldOfViewSlider", "ScrollThumb.kfm", OPT_FieldOfView, x, y, 118.75f,
                                           FIELD_OF_VIEW_MAX - FIELD_OF_VIEW_MIN);
            break;
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        case OPT_SteamKeyboard:
            widgets[row] = AddOptionCheckBox("SteamKeyboardCheckbox", "CheckBox24_24.kfm", OPT_SteamKeyboard,
                                             g_bSteamKeyboard, x, y + 4.0f);
            break;
#endif
#endif
#ifdef PIRATES_PVP
        case OPT_PvpEnabled: {
            // The session's values while connected (the host's own, or a guest's adopted from the host), else this
            // machine's defaults -- menu/PvpMenu.h's Pvp_GetRules.
            bool enabled = false;
            Pvp_GetRules(&enabled, NULL, NULL);
            widgets[row] = AddOptionCheckBox("PvpEnabledCheckbox", "CheckBox24_24.kfm", OPT_PvpEnabled, enabled,
                                             x, y + 4.0f);
            break;
        }
        case OPT_PvpShipLoss: {
            bool shipLoss = false;
            Pvp_GetRules(NULL, &shipLoss, NULL);
            widgets[row] = AddOptionCheckBox("PvpShipLossCheckbox", "CheckBox24_24.kfm", OPT_PvpShipLoss, shipLoss,
                                             x, y + 4.0f);
            break;
        }
        case OPT_PvpVictorGold: {
            // 100 steps of 100 gold each: the step is a position, the award the position x 100 (0..10000,
            // PVP_VICTOR_GOLD_MAX).
            FxDragWidget* gold = AddOptionSlider("PvpVictorGoldSlider", "ScrollThumb.kfm", OPT_PvpVictorGold, x, y,
                                                 118.75f, 100);
            widgets[row] = gold;
            int goldAmount = 0;
            Pvp_GetRules(NULL, NULL, &goldAmount);
            gold->SetStepX(goldAmount / 100);
            s_pvpGoldStep = gold->GetStepX();
            break;
        }
#endif
        case OPT_MasterVolume:
            widgets[row] = AddOptionSlider("MasterVolume", "ScrollThumb.kfm", OPT_MasterVolume, x, y, 118.75f, 19);
            break;
        case OPT_MusicVolume:
            widgets[row] = AddOptionSlider("MusicVolume", "ScrollThumb.kfm", OPT_MusicVolume, x, y, 118.75f, 20);
            break;
        case OPT_SoundVolume:
            widgets[row] = AddOptionSlider("SoundVolume", "ScrollThumb.kfm", OPT_SoundVolume, x, y, 118.75f, 20);
            break;
        case OPT_DanceMusicVolume:
            widgets[row] = AddOptionSlider("DanceMusicVolume", "ScrollThumb.kfm", OPT_DanceMusicVolume, x, y, 118.75f,
                                           19);
            break;
        }
#ifdef PIRATES_MODERN
        if (const ChallengeCheckRow* check = FindChallengeCheckRow(row)) {
            widgets[row] = AddOptionCheckBox(check->widget, "CheckBox24_24.kfm", row, *check->setting, x, y + 4.0f);
        }
#endif
        // Check boxes are toggled by their rows, not clicked themselves.
#ifdef PIRATES_BUGFIX
        // The 3D sound driver and sails rows have no widget: disabled, they made a call through NULL.
        if (widgets[row] != NULL && (NiIsKindOf(FxCheckBox, widgets[row]) || IsOptionDisabled(row))) {
#else
        if (NiIsKindOf(FxCheckBox, widgets[row]) || IsOptionDisabled(row)) {
#endif
            widgets[row]->SetEnabled(false);
        }
#ifdef PIRATES_MODERN
        y += (float)rowSpacing;
#else
        y += 26.0f;
#endif
    }
}

// The volume slider's setting into its channel, when it moved.
static __forceinline void ApplyVolumeSlider(FxDragWidget* slider, int channelIndex, float* setting)
{
    VolumeChannel* channel = GetAudioSystem().GetChannel(channelIndex);
    float volume = (float)slider->GetStepX() / slider->m_stepCountX;
    if (volume != channel->m_volume) {
        QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
        channel->m_volume = volume;
        *setting = volume;
    }
}

void ApplyOptionRows(int first, int last, NiPointer<FxWidget>* widgets)
{
    for (int row = first; row <= last; row++) {
        if (widgets[row] == NULL) {
            continue;
        }
        FxCheckBox* checkBox = NiDynamicCast(FxCheckBox, widgets[row]);
        FxDragWidget* slider = NiDynamicCast(FxDragWidget, widgets[row]);
        switch (row) {
        case OPT_Gamma:
            if (s_gammaStep != slider->GetStepX()) {
                s_gammaStep = slider->GetStepX();
                g_gamma = (float)slider->GetStepX() / slider->m_stepCountX + 0.5f;
                SetGamma(g_gamma);
                PlayMenuSound(MNS_MouseOver);
            }
            break;
        case OPT_WaterDetail:
            if (IsOptionDisabled(OPT_WaterDetail)) {
                g_waterDetail = 0;
                slider->SetStepX(0);
                slider->SetEnabled(false);
            } else if (g_waterDetail != slider->GetStepX()) {
                g_waterDetail = slider->GetStepX();
                g_pWater->SetDetail(g_waterDetail);
                slider->SetEnabled(true);
                PlayMenuSound(MNS_MouseOver);
            }
            break;
        case OPT_ObjectDetail:
            if (g_objectDetail != slider->GetStepX()) {
                PlayMenuSound(MNS_MouseOver);
                g_objectDetail = slider->GetStepX();
            }
            break;
        case OPT_WorldDetail:
            if (g_worldDetail != slider->GetStepX()) {
                g_worldDetail = slider->GetStepX();
                g_pLandscapeManager->m_worldDetail = g_worldDetail;
                g_pLandscapeManager->m_bHighDetail = g_worldDetail > 2;
                PlayMenuSound(MNS_MouseOver);
            }
            break;
        case OPT_Resolution:
            // Once the slider is let go: try the mode, and go back to the old one unless it is confirmed in time.
            if (!slider->m_pressed) {
                s_chosenDisplayMode = slider->GetStepX();
                if (s_chosenDisplayMode >= s_displayModeCount) {
                    // Stepped onto the list's end marker: no such mode; back to the one in use, never SetResolution.
                    s_chosenDisplayMode = s_appliedDisplayMode;
                    slider->SetStepX(s_appliedDisplayMode);
                    break;
                }
                if (s_chosenDisplayMode != s_appliedDisplayMode) {
                    PlayMenuSound(MNS_MouseOver);
                    g_textFormatter.SetText("The game will now attempt to switch resolution. You will have 10 seconds to "
                                      "confirm the new setting.");
#ifdef PIRATES_MODERN
                    // With the pad, its button for Escape (B).
                    g_textFormatter.AppendText(ChoosePrompt("\n\nPress Escape to reject the change.\n",
                                                            "\n\nPress <B> to reject the change.\n"));
#else
                    g_textFormatter.AppendText("\n\nPress Escape to reject the change.\n");
#endif
                    WordWrap(48, 0);
                    g_hudTextSize = 100;
                    SetPauseMenuWidgetsHidden(g_pPauseMenu, true);
                    ShowMessageBox(g_hudWidth / 5, g_hudHeight / 4 + 1, "pauseMenuBG.dds", 0,
                                          MESSAGE_BOX_NO_TIMEOUT, NULL, NULL, -1, 0, 0);
                    SetResolution(s_displayModes[s_chosenDisplayMode].width, s_displayModes[s_chosenDisplayMode].height);
                    g_textFormatter.SetText("Do you wish to use these settings?\n Yes\n No\n");
                    int answer = ShowMessageBox(g_hudWidth / 4 + 16, g_hudHeight / 4 + 1,
                                                       "pauseMenuBG.dds", 0, 10000, NULL, NULL, -1, 0, 0);
                    SetPauseMenuWidgetsHidden(g_pPauseMenu, false);
                    if (answer <= -1 || answer == 1) {
                        slider->SetStepX(s_appliedDisplayMode);
                        SetResolution(s_displayModes[s_appliedDisplayMode].width,
                                      s_displayModes[s_appliedDisplayMode].height);
                        s_chosenDisplayMode = s_appliedDisplayMode;
                    } else {
                        s_appliedDisplayMode = slider->GetStepX();
                    }
                }
            }
            break;
        case OPT_Shadows:
            checkBox->SetChecked(g_bEnableShadows != 0);
            break;
        case OPT_AdvancedLighting:
            checkBox->SetChecked(g_bEnableAdvLighting != 0);
            break;
#ifndef PIRATES_MODERN
        case OPT_TrilinearFiltering:
            checkBox->SetChecked(g_bTrilinearFiltering != 0);
            break;
#endif
        case OPT_DisableShaders:
            checkBox->SetChecked(g_bDisableShaders != 0);
            break;
#ifdef PIRATES_MODERN
        case OPT_ClipCursor:
            checkBox->SetChecked(g_bClipCursor);
            break;
        case OPT_VSync:
            checkBox->SetChecked(g_bVsync);
            break;
#ifdef PIRATES_PVP
        case OPT_PvpEnabled: {
            // Follow the session's value (the host's own, or a guest's adopted from the host), so a guest sitting on
            // the page sees the host's change.
            bool enabled = false;
            Pvp_GetRules(&enabled, NULL, NULL);
            checkBox->SetChecked(enabled);
            break;
        }
        case OPT_PvpShipLoss: {
            bool shipLoss = false;
            Pvp_GetRules(NULL, &shipLoss, NULL);
            checkBox->SetChecked(shipLoss);
            break;
        }
        case OPT_PvpVictorGold:
            // The slider moved: its step (a position of 100 gold), at once; the session carries it (the host
            // governs).
            if (s_pvpGoldStep != slider->GetStepX()) {
                s_pvpGoldStep = slider->GetStepX();
                g_pvpVictorGoldAmount = s_pvpGoldStep * 100;
                Pvp_PushRules();
                PlayMenuSound(MNS_MouseOver);
            }
            break;
#endif
        case OPT_DeadZone: {
            // The slider moved: its step, at once. Otherwise follow the setting when the shape's change moved it.
            int settingStep = (int)(GetGamepadDeadZone() / s_deadZoneStepSize + 0.5f);
            if (slider->GetStepX() != s_deadZoneStep) {
                s_deadZoneStep = slider->GetStepX();
                SetGamepadDeadZone(s_deadZoneStep * s_deadZoneStepSize);
                PlayMenuSound(MNS_MouseOver);
            } else if (settingStep != s_deadZoneStep) {
                s_deadZoneStep = settingStep;
                slider->SetStepX(settingStep);
            }
            break;
        }
        case OPT_FieldOfView:
            // At once: the next frame's PlaceCamera sees the changed fov (render/GameCamera.h's GameplayFov).
            if (g_fieldOfView != FIELD_OF_VIEW_MIN + slider->GetStepX()) {
                g_fieldOfView = FIELD_OF_VIEW_MIN + slider->GetStepX();
                PlayMenuSound(MNS_MouseOver);
            }
            break;
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        case OPT_SteamKeyboard:
            checkBox->SetChecked(g_bSteamKeyboard);
            break;
#endif
#endif
        case OPT_MasterVolume:
            if (g_bEnableSound) {
                ApplyVolumeSlider(slider, VC_Master, &g_masterVolume);
            }
            break;
        case OPT_MusicVolume:
            if (g_bEnableSound) {
                ApplyVolumeSlider(slider, VC_Music, &g_musicVolume);
            }
            break;
        case OPT_SoundVolume:
            if (g_bEnableSound) {
                slider->SetStepX(slider->GetStepX());
                ApplyVolumeSlider(slider, VC_Sound, &g_sfxVolume);
            }
            break;
        case OPT_DanceMusicVolume:
            if (g_bEnableSound) {
                ApplyVolumeSlider(slider, VC_Dance, &g_danceVolume);
            }
            break;
        }
#ifdef PIRATES_MODERN
        if (const ChallengeCheckRow* check = FindChallengeCheckRow(row)) {
            checkBox->SetChecked(*check->setting);
        }
#endif
    }
}

#ifdef PIRATES_MODERN
// A choice of the Controller Settings page one step on (step 1: a click, A, right) or back (-1: left), round at the
// ends; false for a row that is not one. A value from Config.ini between the steps goes to the next step that way.
static bool StepControllerChoice(int row, int step)
{
    switch (row) {
    case OPT_DeadZoneShape: {
        // A dead zone at the old shape's default takes the new one's; one the player set stays.
        float deadZone = GetGamepadDeadZone();
        float oldDefault = GetGamepadDeadZoneDefault(g_gamepadDeadZoneShape);
        g_gamepadDeadZoneShape = g_gamepadDeadZoneShape == GAMEPAD_DEAD_ZONE_AXIAL ? GAMEPAD_DEAD_ZONE_RADIAL
                                                                                   : GAMEPAD_DEAD_ZONE_AXIAL;
        if (deadZone > oldDefault - 0.0005f && deadZone < oldDefault + 0.0005f) {
            SetGamepadDeadZone(GetGamepadDeadZoneDefault(g_gamepadDeadZoneShape));
        }
        return true;
    }
    case OPT_Vibration: {
        // Off, then 25, 50, 75 and 100 percent. Off is Vibration = 0, which keeps the strength last chosen.
        int strength = g_bGamepadVibration ? g_gamepadRumbleStrength : 0;
        if (step > 0) {
            strength = strength >= GAMEPAD_RUMBLE_STRENGTH_MAX
                           ? 0
                           : (strength / s_vibrationStepPercent + 1) * s_vibrationStepPercent;
        } else {
            strength = strength <= 0 ? GAMEPAD_RUMBLE_STRENGTH_MAX
                                     : (strength - 1) / s_vibrationStepPercent * s_vibrationStepPercent;
        }
        g_bGamepadVibration = strength > 0;
        if (strength > 0) {
            g_gamepadRumbleStrength = strength;
        }
        return true;
    }
    case OPT_NintendoLayout:
        g_gamepadNintendoLayout = g_gamepadNintendoLayout != 0 ? 0 : 1;
        return true;
    case OPT_DuelChordTime: {
        int choice = step > 0 ? 0 : s_duelChordChoiceCount - 1;
        for (int i = 0; i < s_duelChordChoiceCount; i++) {
            int candidate = step > 0 ? s_duelChordChoices[i] : s_duelChordChoices[s_duelChordChoiceCount - 1 - i];
            if (step > 0 ? candidate > g_duelChordMs : candidate < g_duelChordMs) {
                choice = step > 0 ? i : s_duelChordChoiceCount - 1 - i;
                break;
            }
        }
        g_duelChordMs = s_duelChordChoices[choice];
        return true;
    }
    case OPT_DanceTiming:
        g_danceLeniency = (g_danceLeniency + step + DANCE_LENIENCY_MAX + 1) % (DANCE_LENIENCY_MAX + 1);
        return true;
    case OPT_DuelTiming:
        g_duelLeniency = (g_duelLeniency + step + DUEL_LENIENCY_MAX + 1) % (DUEL_LENIENCY_MAX + 1);
        return true;
    }
    return false;
}

// The pad's legend (ui/PadLegend.h) of the list from first, with the cursor on a row. The main list in the pause menu
// has the pause menu's own Options legend (menu/PauseMenu.cpp's GetPauseMenuPageLegend): B resumes (the tabs' LB / RB
// are drawn by the pause menu at the ends of its tab bar).
static const char* GetOptionsPageLegend(int first, int cursor, NiPointer<FxWidget>* widgets)
{
    if (first == OPT_MAIN_FIRST) {
        return g_pPauseMenu->m_open ? "<A> Select   <B> Resume" : "<A> Select   <B> Back";
    }
    if (first == OPT_CHALLENGE_FIRST || first == OPT_RELATIONS_FIRST) {
        return "<A> Select   <LT> <RT> Challenge pages   <B> Back";
    }
    if (cursor >= 0 && widgets[cursor] != NULL && NiIsKindOf(FxDragWidget, widgets[cursor])) {
        return "<DPADLEFT> <DPADRIGHT> Adjust   <B> Back";
    }
    if (first == OPT_CONTROLLER_FIRST && cursor >= OPT_DeadZoneShape && cursor <= OPT_DuelTiming) {
        return "<DPADLEFT> <DPADRIGHT> Change   <B> Back";
    }
    return "<A> Select   <B> Back";
}
#endif

void RunOptionsPage(bool filesEnabled)
{
    int cursor = -1;
    int lastCursorX = -1;
    int lastCursorY = -1;
    NiPointer<FxWidget> widgets[OPT_COUNT];
    int first = OPT_MAIN_FIRST;
    int last = OPT_MAIN_LAST;
    int centreX = g_hudWidth / 2;
    InitOptionsPage();
    ShowOptionRows(first, last, centreX, widgets);
    int width = MeasureOptionRows(first, last, widgets, true);
#ifdef PIRATES_MODERN
    PadLegendScope legend(NULL);
    // The pad comes back from a list to the row that opened it: the main list's row, then the row given here when a
    // list is shown (-1: its first row).
    int mainListRow = -1;
    int returnRow = -1;
#endif
    if (!g_pPauseMenu->m_open) {
        g_pInterface = new FInterface;
        g_pInterface->m_widgets = g_pPauseMenu->m_widgets;
        for (int i = 0; i < 3; i++) {
            LoadMenuFont(i);
        }
    }
    while (!g_bQuitting) {
        g_clickRegionCount = 0;
        if (!g_pPauseMenu->m_open) {
            int textureHeight = DESIGN_HEIGHT;
            int textureWidth = DESIGN_WIDTH;
            NiTexture* backdrop = LoadInterfaceTexture("pauseMenuBG.dds", 0, 0, &textureWidth, &textureHeight);
            DrawHudQuad(backdrop, 0, 0, textureWidth, textureHeight, 0, 0, g_hudWidth, g_hudHeight, 0xffffffff,
                     0);
#ifdef PIRATES_MODERN
            // Widescreen: the 4:3 backdrop centred with black bars; vanilla's fills a 4:3 screen.
            PillarboxFrame();
#endif
            g_textFormatter.SetText("@PAUSEMENU", PMP_Options);
            g_hudTextSize = 100;
            DrawHudText(g_fonts[MENU_FONT_TITLE], g_strBuffer, g_hudWidth / 2, 12, 100, 0xffffffff, HUD_ALIGN_CENTRED, -1, 0);
        } else {
            DrawPauseMenuBackdrop(g_pPauseMenu, false);
        }

#ifdef PIRATES_MODERN
        // The pad has no pointer: while it is the device in use the cursor starts on the list's first row it can take.
        if (cursor == -1 && IsLastInputGamepad()) {
            for (int row = first; row <= last; row++) {
                if (IsOptionRowShown(row) && !IsOptionDisabled(row) && !IsOptionHeading(row)) {
                    cursor = row;
                    break;
                }
            }
        }
#endif
        int y = 0;
        int listTop = g_hudHeight / 5;
        int rowSpacing = s_optionRowSpacing;
#ifdef PIRATES_MODERN
        GetOptionListLayout(first, last, &listTop, &rowSpacing);
#endif
        for (int row = first; row <= last; row++) {
            if (!IsOptionRowShown(row)) {
                continue;
            }
            unsigned int colour = 0xffffffff;
            SetOptionLabel(row);
#ifdef PIRATES_MODERN
            // A Challenge page's heading: gold, from where the rows' bullets are, and nothing else.
            if (IsOptionHeading(row)) {
                DrawHudText(NULL, g_strBuffer, (centreX * 2 - width) / 2 + 4, listTop + y, 100,
                            MENU_GOLD_COLOUR, HUD_ALIGN_LEFT, -1, 0);
                y += rowSpacing;
                continue;
            }
#endif
            if (row == cursor) {
                colour = MENU_GOLD_COLOUR;
                DrawHudQuad(NULL, 0, 0, 0, 0, (centreX * 2 - width) / 2, listTop + y,
                         width + s_optionRowMargin, s_optionRowHeight, MENU_BAR_COLOUR, MENU_BAR_FLAGS);
            }
            bool disabled = IsOptionDisabled(row);
            int left = (centreX * 2 - width) / 2;
            DrawSceneModelScaled(&g_menuBulletDownModel, left + 12, listTop + y + 12, 12.0f);
            DrawHudText(NULL, g_strBuffer, left + 24, listTop + y, 100, disabled ? MENU_DISABLED_COLOUR : colour,
                        HUD_ALIGN_LEFT, -1, 0);
            if (!disabled) {
                AddClickRegion(row, left, listTop + y, width + left + s_optionRowMargin,
                               listTop + y + s_optionRowHeight);
            }
            if (NiIsKindOf(FxDragWidget, widgets[row])) {
                int barHeight = 16;
                int barWidth = 256;
                NiTexture* bar = LoadInterfaceTexture("SliderBar.dds", 0, 0, &barWidth, &barHeight);
                DrawHudQuad(bar, 0, 0, barWidth, barHeight, (width + centreX * 2) / 2 - s_optionControlOffset,
                         listTop + y + 9, 190, 8, 0xffffffff, 0);
            }
            DrawOptionValue(row, widgets, (width + centreX * 2) / 2 - s_optionControlOffset,
                            listTop + y);
            ApplyOptionRows(first, last, widgets);
            y += rowSpacing;
        }

        // A slider being dragged keeps the cursor on its row; the others snap to their nearest step.
        for (int row = first; row <= last; row++) {
            if (cursor != -1 && NiIsKindOf(FxDragWidget, widgets[row])) {
                FxDragWidget* slider = NiDynamicCast(FxDragWidget, widgets[row]);
                if (slider->m_pressed) {
                    lastCursorX = g_cursorX;
                    lastCursorY = g_cursorY;
                    cursor = row;
                    goto hovered;
                }
                slider->SetStepX(slider->GetStepX());
            }
        }
#ifdef PIRATES_MODERN
        // While the pad is the device in use the mouse's resting place does not take the cursor from it; a real
        // mouse move makes the mouse the device in use again (platform/Gamepad.h).
        if (UsePadPrompts()) {
            lastCursorX = g_cursorX;
            lastCursorY = g_cursorY;
        }
#endif
        if (lastCursorX != g_cursorX || lastCursorY != g_cursorY) {
            lastCursorX = g_cursorX;
            lastCursorY = g_cursorY;
            int hit = HitTestClickRegions(g_cursorX, g_cursorY);
            if (hit != -1 && hit != cursor) {
                QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            }
            cursor = hit;
        }
    hovered:
#ifdef PIRATES_MODERN
        legend.Set(GetOptionsPageLegend(first, cursor, widgets));
#endif
        if (first == OPT_MAIN_FIRST) {
            String version;
            version.Format(g_app.m_version.major < 1 ? "Beta Version %s\n" : "Version %s\n",
                           g_versionText.m_chars);
            g_hudTextSize = 50;
#ifdef PIRATES_MODERN
            // In the pause menu the pad's legend is drawn where the version is, bottom right over the tabs (the tab
            // bar's LB glyph is at its left end): while it is shown the version goes a line up.
            if (g_pPauseMenu->m_open && IsPadLegendShown()) {
                DrawHudText(NULL, version.m_chars, g_hudWidth - g_hudWidth / 32,
                            g_hudHeight - g_hudHeight / 6 - s_versionLegendLift, 50, 0xffffff80, HUD_ALIGN_RIGHT, -1, 0);
            } else {
                DrawHudText(NULL, version.m_chars, g_hudWidth - g_hudWidth / 32,
                            g_hudHeight - g_hudHeight / 6, 50, 0xffffff80, HUD_ALIGN_RIGHT, -1, 0);
            }
#else
            DrawHudText(NULL, version.m_chars, g_hudWidth - g_hudWidth / 32,
                        g_hudHeight - g_hudHeight / 6, 50, 0xffffff80, HUD_ALIGN_RIGHT, -1, 0);
#endif
        }

        int key;
        if (!g_pPauseMenu->m_open) {
            RenderFrame(false, 0.0f, NULL);
            key = GetInput("Menu");
        } else {
            key = GetPauseMenuInput(g_pPauseMenu, false);
        }
        if (key == MI_Enter) {
            key = cursor + INPUT_KEY_REGION;
        }
        if (key == MI_Escape) {
            QueuePlaySound2D(S2D_Generic_IFBack, -1, -1, -1, NULL, -1.0f, -1);
        }
        switch (key) {
        case MI_PageChanged:
            goto close;
        case MI_Escape:
        case INPUT_KEY_REGION + OPT_ExitVideoSettings:
        case INPUT_KEY_REGION + OPT_ExitAudioSettings:
#ifdef PIRATES_MODERN
        case INPUT_KEY_REGION + OPT_ExitChallengeSettings:
        case INPUT_KEY_REGION + OPT_ExitRelationsSettings:
        case INPUT_KEY_REGION + OPT_ExitControllerSettings:
#endif
#ifdef PIRATES_PVP
        case INPUT_KEY_REGION + OPT_ExitPvpSettings:
#endif
        case INPUT_KEY_REGION + OPT_Return:
            PlayMenuSound(MNS_Back);
            if (first == OPT_MAIN_FIRST || key == INPUT_KEY_REGION + OPT_Return) {
                goto close;
            }
#ifdef PIRATES_MODERN
            // The Relations page goes back to the Challenge page it was opened from.
            if (first == OPT_RELATIONS_FIRST) {
                returnRow = OPT_RelationsSettings;
                goto challengeList;
            }
            returnRow = mainListRow;
#endif
            centreX = g_hudWidth / 2;
            first = OPT_MAIN_FIRST;
            last = OPT_MAIN_LAST;
            ShowOptionRows(first, last, centreX, widgets);
            goto newList;
#ifdef PIRATES_MODERN
        case INPUT_KEY_GAMEPAD + GPAD_LEFT_TRIGGER:
        case INPUT_KEY_GAMEPAD + GPAD_RIGHT_TRIGGER:
            // The Challenge settings' two pages, by the pad's triggers (LB / RB are the pause menu's tabs).
            if (first == OPT_CHALLENGE_FIRST) {
                QueuePlaySound2D(S2D_Generic_IFSelect, -1, -1, -1, NULL, -1.0f, -1);
                goto relationsList;
            }
            if (first == OPT_RELATIONS_FIRST) {
                QueuePlaySound2D(S2D_Generic_IFSelect, -1, -1, -1, NULL, -1.0f, -1);
                goto challengeList;
            }
            break;
#endif
        case INPUT_KEY_REGION + OPT_VideoSettings:
            QueuePlaySound2D(S2D_Generic_IFSelect, -1, -1, -1, NULL, -1.0f, -1);
#ifdef PIRATES_MODERN
            mainListRow = OPT_VideoSettings;
#endif
            centreX = g_hudWidth / 2 - s_videoListShift;
            first = OPT_VIDEO_FIRST;
            last = OPT_VIDEO_LAST;
            ShowOptionRows(first, last, centreX, widgets);
            goto newList;
#ifdef PIRATES_MODERN
        case INPUT_KEY_REGION + OPT_Challenge:
            QueuePlaySound2D(S2D_Generic_IFSelect, -1, -1, -1, NULL, -1.0f, -1);
            mainListRow = OPT_Challenge;
        challengeList:
            centreX = g_hudWidth / 2 - s_videoListShift;
            first = OPT_CHALLENGE_FIRST;
            last = OPT_CHALLENGE_LAST;
            ShowOptionRows(first, last, centreX, widgets);
            goto newList;
        case INPUT_KEY_REGION + OPT_RelationsSettings:
            QueuePlaySound2D(S2D_Generic_IFSelect, -1, -1, -1, NULL, -1.0f, -1);
        relationsList:
            centreX = g_hudWidth / 2 - s_videoListShift;
            first = OPT_RELATIONS_FIRST;
            last = OPT_RELATIONS_LAST;
            ShowOptionRows(first, last, centreX, widgets);
            goto newList;
        case INPUT_KEY_REGION + OPT_ControllerSettings:
            QueuePlaySound2D(S2D_Generic_IFSelect, -1, -1, -1, NULL, -1.0f, -1);
            mainListRow = OPT_ControllerSettings;
            centreX = g_hudWidth / 2 - s_videoListShift;
            first = OPT_CONTROLLER_FIRST;
            last = OPT_CONTROLLER_LAST;
            ShowOptionRows(first, last, centreX, widgets);
            goto newList;
#endif
#ifdef PIRATES_PVP
        case INPUT_KEY_REGION + OPT_Multiplayer:
            QueuePlaySound2D(S2D_Generic_IFSelect, -1, -1, -1, NULL, -1.0f, -1);
            mainListRow = OPT_Multiplayer;
            centreX = g_hudWidth / 2 - s_videoListShift;
            first = OPT_PVP_FIRST;
            last = OPT_PVP_LAST;
            ShowOptionRows(first, last, centreX, widgets);
            goto newList;
#endif
        case INPUT_KEY_REGION + OPT_AudioSettings:
            QueuePlaySound2D(S2D_Generic_IFSelect, -1, -1, -1, NULL, -1.0f, -1);
#ifdef PIRATES_MODERN
            mainListRow = OPT_AudioSettings;
#endif
            centreX = g_hudWidth / 2;
            first = OPT_AUDIO_FIRST;
            last = OPT_AUDIO_LAST;
            ShowOptionRows(first, last, centreX, widgets);
        newList:
            width = MeasureOptionRows(first, last, widgets, true);
            cursor = -1;
#ifdef PIRATES_MODERN
            if (IsLastInputGamepad() && returnRow != -1 && IsOptionRowShown(returnRow) && !IsOptionDisabled(returnRow)) {
                cursor = returnRow;
            }
            returnRow = -1;
#endif
            break;
        case INPUT_KEY_VIRTUAL + VK_LEFT:
            if (cursor != -1 && widgets[cursor] != NULL && !widgets[cursor]->m_disabled
                && NiIsKindOf(FxDragWidget, widgets[cursor])) {
                NiDynamicCast(FxDragWidget, widgets[cursor])->StepBackX();
            }
#ifdef PIRATES_MODERN
            // The Controller Settings page's choices step both ways.
            else if (first == OPT_CONTROLLER_FIRST && cursor != -1 && StepControllerChoice(cursor, -1)) {
                QueuePlaySound2D(S2D_Generic_IFCheckBoxClick, -1, -1, -1, NULL, -1.0f, -1);
            }
#endif
            break;
        case INPUT_KEY_VIRTUAL + VK_RIGHT:
            if (cursor != -1 && widgets[cursor] != NULL && !widgets[cursor]->m_disabled
                && NiIsKindOf(FxDragWidget, widgets[cursor])) {
                NiDynamicCast(FxDragWidget, widgets[cursor])->StepForwardX();
            }
#ifdef PIRATES_MODERN
            else if (first == OPT_CONTROLLER_FIRST && cursor != -1 && StepControllerChoice(cursor, 1)) {
                QueuePlaySound2D(S2D_Generic_IFCheckBoxClick, -1, -1, -1, NULL, -1.0f, -1);
            }
#endif
            break;
        case INPUT_KEY_VIRTUAL + VK_UP:
            for (;;) {
                cursor = cursor != -1 ? cursor - 1 : last;
                if (cursor < first) {
                    cursor = last;
                }
                PlayUiSound(UIS_MouseOver);
                if (IsOptionRowShown(cursor) && !IsOptionDisabled(cursor)) {
                    break;
                }
            }
            break;
        case INPUT_KEY_VIRTUAL + VK_DOWN:
            for (;;) {
                cursor = cursor != -1 ? cursor + 1 : first;
                if (cursor > last) {
                    cursor = first;
                }
                QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
                if (IsOptionRowShown(cursor) && !IsOptionDisabled(cursor)) {
                    break;
                }
            }
            break;
        case INPUT_KEY_REGION + OPT_Shadows:
            g_bEnableShadows = !g_bEnableShadows;
            QueuePlaySound2D(S2D_Generic_IFCheckBoxClick, -1, -1, -1, NULL, -1.0f, -1);
            break;
        case INPUT_KEY_REGION + OPT_AdvancedLighting:
            g_bEnableAdvLighting = !g_bEnableAdvLighting;
            QueuePlaySound2D(S2D_Generic_IFCheckBoxClick, -1, -1, -1, NULL, -1.0f, -1);
            break;
#ifdef PIRATES_MODERN
        case INPUT_KEY_REGION + OPT_TextureFiltering: {
            // The choices the device can draw (no anisotropic level above its maximum), one per line; the one taken
            // applies at once and is written to Config.ini when the page closes.
            PlayMenuSound(MNS_Select2);
            g_textFormatter.SetText("Select the Texture Filtering\n");
            unsigned int maxAnisotropy = GetDeviceMaxAnisotropy();
            eTextureFiltering offered[TEXTURE_FILTERING_CHOICES];
            int offeredCount = 0;
            for (int i = 0; i < TEXTURE_FILTERING_CHOICES; i++) {
                eTextureFiltering choice = g_textureFilteringChoices[i];
                if (choice >= TEXFILTER_Anisotropic2 && (unsigned int)choice > maxAnisotropy) {
                    continue;
                }
                offered[offeredCount++] = choice;
                strcat(g_strBuffer, " ");
                strcat(g_strBuffer, GetTextureFilteringName(choice));
                strcat(g_strBuffer, "\n");
            }
            SetPauseMenuWidgetsHidden(g_pPauseMenu, true);
            g_hudTextSize = 100;
            g_clickRegionCount = 0;
            int choice = ShowMessageBox(g_hudWidth / 4, g_hudHeight / 4 + 1, "pauseMenuBG.dds", 0,
                                        MESSAGE_BOX_NO_TIMEOUT, NULL, NULL, -1, 0, 0);
            SetPauseMenuWidgetsHidden(g_pPauseMenu, false);
            if (choice >= 0 && choice < offeredCount) {
                SetTextureFiltering(offered[choice]);
            }
            break;
        }
#else
        case INPUT_KEY_REGION + OPT_TrilinearFiltering:
            g_bTrilinearFiltering = !g_bTrilinearFiltering;
            QueuePlaySound2D(S2D_Generic_IFCheckBoxClick, -1, -1, -1, NULL, -1.0f, -1);
            break;
#endif
        case INPUT_KEY_REGION + OPT_DisableShaders:
            PlayMenuSound(MNS_CheckBoxClick);
            g_textFormatter.SetText("You must restart the game for this\nsetting to take full effect.\n");
            WordWrap(48, 0);
            SetPauseMenuWidgetsHidden(g_pPauseMenu, true);
            g_clickRegionCount = 0;
            ShowMessageBox(g_hudWidth / 4 + 16, g_hudHeight / 4 + 1, "pauseMenuBG.dds", 0, MESSAGE_BOX_NO_TIMEOUT,
                                  NULL, NULL, -1, 0, 0);
            g_bDisableShaders = !g_bDisableShaders;
            SetPauseMenuWidgetsHidden(g_pPauseMenu, false);
            break;
        case INPUT_KEY_REGION + OPT_3DSoundDriver: {
            PlayMenuSound(MNS_Select2);
            g_textFormatter.SetText("Select the 3D Sound Driver\n Default\n");
            // The providers by the line they are offered on; line 0 ("Default") is Miles's fast 2D one.
            int choices[MAX_3D_PROVIDERS];
            memset(choices, 0xff, sizeof(choices));
            String name;
            int* next = &choices[1];
            for (unsigned int i = 0; i < g_3DProviderCount; i++) {
                if (!Is3DProviderUsable(i)) {
                    continue;
                }
                name = g_3DProviderNames[i];
                if (!IsKnown3DSoundProvider(name)) {
                    continue;
                }
                if (_stricmp(name.m_chars, "Miles Fast 2D Positional Audio") == 0) {
                    choices[0] = i;
                    continue;
                }
                *next++ = i;
                strcat(g_strBuffer, " ");
                if (strlen(Get3DProviderName(i)) > s_providerNameMax) {
                    strncat(g_strBuffer, Get3DProviderName(i), s_providerNameCut);
                    strcat(g_strBuffer, "...");
                } else {
                    name.Unlock();
                    strcat(g_strBuffer, name.m_chars);
                }
                strcat(g_strBuffer, "\n");
            }
            SetPauseMenuWidgetsHidden(g_pPauseMenu, true);
            g_hudTextSize = 100;
            g_clickRegionCount = 0;
            int choice = ShowMessageBox(g_hudWidth / 4, g_hudHeight / 8 + 1, "pauseMenuBG.dds", 0,
                                               MESSAGE_BOX_NO_TIMEOUT, NULL, NULL, -1, 0, 0);
            SetPauseMenuWidgetsHidden(g_pPauseMenu, false);
            if (choice >= 0) {
                SetAudio3DDriver(Get3DProviderName(choices[choice]));
                g_textFormatter.SetText("You must restart the game for this\nsetting to take full effect.\n");
                WordWrap(48, 0);
                SetPauseMenuWidgetsHidden(g_pPauseMenu, true);
                PlayMenuSound(MNS_Select2);
                ShowMessageBox(g_hudWidth / 4 + 16, g_hudHeight / 4 + 1, "pauseMenuBG.dds", 0,
                                      MESSAGE_BOX_NO_TIMEOUT, NULL, NULL, -1, 0, 0);
                SetPauseMenuWidgetsHidden(g_pPauseMenu, false);
            }
            break;
        }
#ifdef PIRATES_MODERN
        case INPUT_KEY_REGION + OPT_WindowMode: {
            // Offered by eWindowMode, so the line chosen is the mode. It is written to Config.ini when the page
            // closes and takes effect at the next start, like the shader and sound driver settings.
            PlayMenuSound(MNS_Select2);
            g_textFormatter.SetText("Select the Display Mode\n");
            for (int mode = 0; mode < WMODE_COUNT; mode++) {
                strcat(g_strBuffer, " ");
                strcat(g_strBuffer, s_windowModeNames[mode]);
                strcat(g_strBuffer, "\n");
            }
            SetPauseMenuWidgetsHidden(g_pPauseMenu, true);
            g_hudTextSize = 100;
            g_clickRegionCount = 0;
            int choice = ShowMessageBox(g_hudWidth / 4, g_hudHeight / 4 + 1, "pauseMenuBG.dds", 0,
                                        MESSAGE_BOX_NO_TIMEOUT, NULL, NULL, -1, 0, 0);
            SetPauseMenuWidgetsHidden(g_pPauseMenu, false);
            if (choice >= 0 && choice < WMODE_COUNT && choice != g_windowModeSetting) {
                g_windowModeSetting = (eWindowMode)choice;
                g_textFormatter.SetText("You must restart the game for this\nsetting to take full effect.\n");
                WordWrap(48, 0);
                SetPauseMenuWidgetsHidden(g_pPauseMenu, true);
                PlayMenuSound(MNS_Select2);
                ShowMessageBox(g_hudWidth / 4 + 16, g_hudHeight / 4 + 1, "pauseMenuBG.dds", 0, MESSAGE_BOX_NO_TIMEOUT,
                               NULL, NULL, -1, 0, 0);
                SetPauseMenuWidgetsHidden(g_pPauseMenu, false);
            }
            break;
        }
        case INPUT_KEY_REGION + OPT_Monitor: {
            // Line n is monitor n + 1 of GetMonitorList's order; as the display mode, for the next start.
            PlayMenuSound(MNS_Select2);
            g_textFormatter.SetText("Select the Monitor\n");
            for (int monitor = 1; monitor <= s_monitorCount; monitor++) {
                char line[32];
                sprintf(line, monitor == 1 ? " %d (Primary)\n" : " %d\n", monitor);
                strcat(g_strBuffer, line);
            }
            SetPauseMenuWidgetsHidden(g_pPauseMenu, true);
            g_hudTextSize = 100;
            g_clickRegionCount = 0;
            int choice = ShowMessageBox(g_hudWidth / 4, g_hudHeight / 4 + 1, "pauseMenuBG.dds", 0,
                                        MESSAGE_BOX_NO_TIMEOUT, NULL, NULL, -1, 0, 0);
            SetPauseMenuWidgetsHidden(g_pPauseMenu, false);
            int current = g_monitorSetting >= 1 && g_monitorSetting <= s_monitorCount ? g_monitorSetting : 1;
            if (choice >= 0 && choice < s_monitorCount && choice + 1 != current) {
                g_monitorSetting = choice + 1;
                g_textFormatter.SetText("You must restart the game for this\nsetting to take full effect.\n");
                WordWrap(48, 0);
                SetPauseMenuWidgetsHidden(g_pPauseMenu, true);
                PlayMenuSound(MNS_Select2);
                ShowMessageBox(g_hudWidth / 4 + 16, g_hudHeight / 4 + 1, "pauseMenuBG.dds", 0, MESSAGE_BOX_NO_TIMEOUT,
                               NULL, NULL, -1, 0, 0);
                SetPauseMenuWidgetsHidden(g_pPauseMenu, false);
            }
            break;
        }
#endif
        case INPUT_KEY_REGION + OPT_SailsAndFlags:
            PlayMenuSound(MNS_Select2);
            if (RunSailsAndFlagsPage(!g_pPauseMenu->m_open, s_customSailCount, &s_customSails, s_customFlagCount,
                                     &s_customFlags)) {
                goto close;
            }
            break;
#ifdef PIRATES_MODERN
        case INPUT_KEY_REGION + OPT_ControlScheme:
            // Takes effect at once; written to Config.ini when the page closes.
            g_controlScheme = g_controlScheme == CTRL_SCHEME_Wasd ? CTRL_SCHEME_Numpad : CTRL_SCHEME_Wasd;
            ReloadKeyMaps();
            QueuePlaySound2D(S2D_Generic_IFCheckBoxClick, -1, -1, -1, NULL, -1.0f, -1);
            break;
        case INPUT_KEY_REGION + OPT_ControllerLayout:
            QueuePlaySound2D(S2D_Generic_IFSelect, -1, -1, -1, NULL, -1.0f, -1);
            RunControlsPage();
            break;
        case INPUT_KEY_REGION + OPT_DeadZoneShape:
        case INPUT_KEY_REGION + OPT_Vibration:
        case INPUT_KEY_REGION + OPT_NintendoLayout:
        case INPUT_KEY_REGION + OPT_DuelChordTime:
        case INPUT_KEY_REGION + OPT_DanceTiming:
        case INPUT_KEY_REGION + OPT_DuelTiming:
            // At once (a dance under way keeps its timing to its end); written to Config.ini when the page closes.
            StepControllerChoice(key - INPUT_KEY_REGION, 1);
            QueuePlaySound2D(S2D_Generic_IFCheckBoxClick, -1, -1, -1, NULL, -1.0f, -1);
            break;
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        case INPUT_KEY_REGION + OPT_SteamKeyboard:
            // Taken at the next name entry.
            g_bSteamKeyboard = !g_bSteamKeyboard;
            QueuePlaySound2D(S2D_Generic_IFCheckBoxClick, -1, -1, -1, NULL, -1.0f, -1);
            break;
#endif
        case INPUT_KEY_REGION + OPT_ShipHails:
            // Normal (the original's time), then one and a half, two and three times it; at once, written to
            // Config.ini when the page closes. A value from Config.ini between the steps goes to the next step.
            g_shipHailPercent = g_shipHailPercent < 150 ? 150 : g_shipHailPercent < 200 ? 200
                                : g_shipHailPercent < 300 ? 300 : SHIP_HAIL_PERCENT_DEFAULT;
            QueuePlaySound2D(S2D_Generic_IFCheckBoxClick, -1, -1, -1, NULL, -1.0f, -1);
            break;
        case INPUT_KEY_REGION + OPT_ClipCursor:
            // Takes effect at once (the window has the focus while the page is up); written when the page closes.
            g_bClipCursor = !g_bClipCursor;
            ClipCursorToWindow(g_app.m_hWnd, true);
            QueuePlaySound2D(S2D_Generic_IFCheckBoxClick, -1, -1, -1, NULL, -1.0f, -1);
            break;
        case INPUT_KEY_REGION + OPT_Antialiasing: {
            // The choices the device has, one per line; the samples apply at once (a device reset), supersampling from
            // the next start. Written to Config.ini when the page closes.
            PlayMenuSound(MNS_Select2);
            g_textFormatter.SetText("Select the Antialiasing\n");
            const AntialiasingChoice* offered[ANTIALIASING_CHOICES];
            int offeredCount = 0;
            for (int i = 0; i < ANTIALIASING_CHOICES; i++) {
                if (!IsAntialiasingSupported(g_antialiasingChoices[i].samples)) {
                    continue;
                }
                offered[offeredCount++] = &g_antialiasingChoices[i];
                strcat(g_strBuffer, " ");
                strcat(g_strBuffer, g_antialiasingChoices[i].name);
                strcat(g_strBuffer, "\n");
            }
            SetPauseMenuWidgetsHidden(g_pPauseMenu, true);
            g_hudTextSize = 100;
            g_clickRegionCount = 0;
            int choice = ShowMessageBox(g_hudWidth / 4, g_hudHeight / 8 + 1, "pauseMenuBG.dds", 0,
                                        MESSAGE_BOX_NO_TIMEOUT, NULL, NULL, -1, 0, 0);
            if (choice >= 0 && choice < offeredCount && SetAntialiasing(*offered[choice])) {
                g_textFormatter.SetText("You must restart the game for this\nsetting to take full effect.\n");
                WordWrap(48, 0);
                g_clickRegionCount = 0;
                ShowMessageBox(g_hudWidth / 4 + 16, g_hudHeight / 4 + 1, "pauseMenuBG.dds", 0, MESSAGE_BOX_NO_TIMEOUT,
                               NULL, NULL, -1, 0, 0);
            }
            SetPauseMenuWidgetsHidden(g_pPauseMenu, false);
            break;
        }
        case INPUT_KEY_REGION + OPT_VSync:
            // A device reset, at once; written to Config.ini when the page closes.
            SetVsync(!g_bVsync);
            QueuePlaySound2D(S2D_Generic_IFCheckBoxClick, -1, -1, -1, NULL, -1.0f, -1);
            break;
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        case INPUT_KEY_REGION + OPT_HeadphoneAudio:
            // The next mode (Off and On; on the Mac Off, Apple Spatial and HRTF); the back end is chosen when the audio
            // driver opens, so the next start. Written to Config.ini when the page closes.
            PlayMenuSound(MNS_CheckBoxClick);
            g_textFormatter.SetText("You must restart the game for this\nsetting to take full effect.\n");
            WordWrap(48, 0);
            SetPauseMenuWidgetsHidden(g_pPauseMenu, true);
            g_clickRegionCount = 0;
            ShowMessageBox(g_hudWidth / 4 + 16, g_hudHeight / 4 + 1, "pauseMenuBG.dds", 0, MESSAGE_BOX_NO_TIMEOUT,
                           NULL, NULL, -1, 0, 0);
            g_headphoneAudio = NextHeadphoneAudio(g_headphoneAudio);
            SetPauseMenuWidgetsHidden(g_pPauseMenu, false);
            break;
#endif
        case INPUT_KEY_REGION + OPT_FrameRateLimit: {
            // One limit per line; the one taken applies at once and is written to Config.ini when the page closes.
            PlayMenuSound(MNS_Select2);
            g_textFormatter.SetText("Select the Frame Rate Limit\n");
            for (int i = 0; i < FRAME_RATE_LIMIT_CHOICES; i++) {
                strcat(g_strBuffer, " ");
                strcat(g_strBuffer, GetFrameRateLimitName(g_frameRateLimitChoices[i]));
                strcat(g_strBuffer, "\n");
            }
            SetPauseMenuWidgetsHidden(g_pPauseMenu, true);
            g_hudTextSize = 100;
            g_clickRegionCount = 0;
            int choice = ShowMessageBox(g_hudWidth / 4, g_hudHeight / 8 + 1, "pauseMenuBG.dds", 0,
                                        MESSAGE_BOX_NO_TIMEOUT, NULL, NULL, -1, 0, 0);
            SetPauseMenuWidgetsHidden(g_pPauseMenu, false);
            if (choice >= 0 && choice < FRAME_RATE_LIMIT_CHOICES) {
                g_frameRateLimit = g_frameRateLimitChoices[choice];
            }
            break;
        }
        case INPUT_KEY_REGION + OPT_IronMan:
        case INPUT_KEY_REGION + OPT_CrewHappiness:
        case INPUT_KEY_REGION + OPT_TenaciousTopPirates:
        case INPUT_KEY_REGION + OPT_ResetFavorOnPromotion:
        case INPUT_KEY_REGION + OPT_NoGovernorDiscount:
        case INPUT_KEY_REGION + OPT_IndianRelations:
        case INPUT_KEY_REGION + OPT_JesuitRelations:
        case INPUT_KEY_REGION + OPT_PirateHavenRelations:
        case INPUT_KEY_REGION + OPT_DisguisesOnFoot:
        case INPUT_KEY_REGION + OPT_AttackMakesWanted:
        case INPUT_KEY_REGION + OPT_EndlessWars:
        case INPUT_KEY_REGION + OPT_EnemyMerchantsRefuse: {
            // A Challenge check box: at once (Iron-man: the next career that starts; the running one keeps its own).
            bool* setting = FindChallengeCheckRow(key - INPUT_KEY_REGION)->setting;
            *setting = !*setting;
            QueuePlaySound2D(S2D_Generic_IFCheckBoxClick, -1, -1, -1, NULL, -1.0f, -1);
            break;
        }
#ifdef PIRATES_PVP
        case INPUT_KEY_REGION + OPT_PvpEnabled:
            // The switch turns PvP off: the overworld attack's peer candidacy (sailing/SailingLoop.cpp). At once,
            // and the session carries it (the host governs; a guest's row is read-only).
            g_bPvpEnabled = !g_bPvpEnabled;
            Pvp_PushRules();
            QueuePlaySound2D(S2D_Generic_IFCheckBoxClick, -1, -1, -1, NULL, -1.0f, -1);
            break;
        case INPUT_KEY_REGION + OPT_PvpShipLoss:
            g_bPvpShipLoss = !g_bPvpShipLoss;
            Pvp_PushRules();
            QueuePlaySound2D(S2D_Generic_IFCheckBoxClick, -1, -1, -1, NULL, -1.0f, -1);
            break;
#endif
        case INPUT_KEY_REGION + OPT_Aging:
            // Normal, three quarters, half, a quarter, none, and round again; a Config.ini value between the steps
            // goes to the next step down.
            g_agingPercent = g_agingPercent > AGING_PERCENT_SLOWER    ? AGING_PERCENT_SLOWER
                             : g_agingPercent > AGING_PERCENT_SLOW    ? AGING_PERCENT_SLOW
                             : g_agingPercent > AGING_PERCENT_SLOWEST ? AGING_PERCENT_SLOWEST
                             : g_agingPercent > AGING_PERCENT_NONE    ? AGING_PERCENT_NONE
                                                                      : AGING_PERCENT_DEFAULT;
            QueuePlaySound2D(S2D_Generic_IFCheckBoxClick, -1, -1, -1, NULL, -1.0f, -1);
            break;
        case INPUT_KEY_REGION + OPT_ShotSpeed:
            // Normal, 3, 5 and 10 times, and round again; taken by the next battle.
            g_shotSpeedMultiplier = g_shotSpeedMultiplier < SHOT_SPEED_FAST      ? SHOT_SPEED_FAST
                                    : g_shotSpeedMultiplier < SHOT_SPEED_FASTER  ? SHOT_SPEED_FASTER
                                    : g_shotSpeedMultiplier < SHOT_SPEED_FASTEST ? SHOT_SPEED_FASTEST
                                                                                 : SHOT_SPEED_ORIGINAL;
            QueuePlaySound2D(S2D_Generic_IFCheckBoxClick, -1, -1, -1, NULL, -1.0f, -1);
            break;
        case INPUT_KEY_REGION + OPT_AttackCostsRank:
            // Never, sacking towns, every attack, and round again.
            g_attackRankCost = g_attackRankCost >= ATTACK_RANK_EVERY ? ATTACK_RANK_OFF : g_attackRankCost + 1;
            QueuePlaySound2D(S2D_Generic_IFCheckBoxClick, -1, -1, -1, NULL, -1.0f, -1);
            break;
        case INPUT_KEY_REGION + OPT_PromotionDifficulty:
            // Normal, 2, 4 and 8 times, and round again.
            g_promotionDifficulty = g_promotionDifficulty < PROMOTION_DIFFICULTY_HARD      ? PROMOTION_DIFFICULTY_HARD
                                    : g_promotionDifficulty < PROMOTION_DIFFICULTY_HARDER  ? PROMOTION_DIFFICULTY_HARDER
                                    : g_promotionDifficulty < PROMOTION_DIFFICULTY_HARDEST ? PROMOTION_DIFFICULTY_HARDEST
                                                                                           : PROMOTION_DIFFICULTY_ORIGINAL;
            QueuePlaySound2D(S2D_Generic_IFCheckBoxClick, -1, -1, -1, NULL, -1.0f, -1);
            break;
        case INPUT_KEY_REGION + OPT_GameplayFixes: {
            // A message box of one line per fix, "<label>: On / Off", and Done. A line chosen toggles its fix (they
            // are tested at run time, so at once) and the box comes back on the same line; Done or Escape leaves.
            // Written to Config.ini when the page closes.
            PlayMenuSound(MNS_Select2);
            int choice = 0;
            SetPauseMenuWidgetsHidden(g_pPauseMenu, true);
            for (;;) {
                g_textFormatter.SetText("Gameplay Fixes (Off: as the original)\n");
                for (int fix = 0; fix < FIX_COUNT; fix++) {
                    strcat(g_strBuffer, " ");
                    strcat(g_strBuffer, GetFixLabel((eGameplayFix)fix));
                    strcat(g_strBuffer, g_fixEnabled[fix] ? ": On\n" : ": Off\n");
                }
                strcat(g_strBuffer, " Done\n");
                g_hudTextSize = 100;
                g_clickRegionCount = 0;
                choice = ShowMessageBox(g_hudWidth / 4, g_hudHeight / 8 + 1, "pauseMenuBG.dds", 0,
                                        MESSAGE_BOX_NO_TIMEOUT, NULL, NULL, choice, 0, 0);
                if (choice < 0 || choice >= FIX_COUNT) {
                    break;
                }
                g_fixEnabled[choice] = !g_fixEnabled[choice];
                QueuePlaySound2D(S2D_Generic_IFCheckBoxClick, -1, -1, -1, NULL, -1.0f, -1);
            }
            SetPauseMenuWidgetsHidden(g_pPauseMenu, false);
            break;
        }
#endif
        case INPUT_KEY_REGION + OPT_AbandonGame: {
            PlayMenuSound(MNS_Select2);
            SetPauseMenuWidgetsHidden(g_pPauseMenu, true);
            g_textFormatter.SetText("Divide plunder in town and then retire to see the conclusion of your story, otherwise "
                              "you will lose all unsaved progress in the current game. Are you sure you want to "
                              "quit?\n Yes \n No\n");
            WordWrap(40, 0);
            g_clickRegionCount = 0;
            int answer = ShowMessageBox(g_hudWidth / 3, g_hudHeight / 4 + 1, "pauseMenuBG.dds", 0,
                                               MESSAGE_BOX_NO_TIMEOUT, NULL, NULL, -1, 0, 0);
            SetPauseMenuWidgetsHidden(g_pPauseMenu, false);
            if (answer == 0) {
                g_bQuitting = 1;
                g_bAudioDuringQuit = 1;
            }
            break;
        }
        case INPUT_KEY_REGION + OPT_QuitGame: {
            PlayMenuSound(MNS_Select2);
            g_textFormatter.SetText("Are you sure you want to quit?\n Yes \n No\n");
            SetPauseMenuWidgetsHidden(g_pPauseMenu, true);
            g_clickRegionCount = 0;
            int answer = ShowMessageBox(g_hudWidth / 4 + 16, g_hudHeight / 4 + 1, "pauseMenuBG.dds", 0,
                                               MESSAGE_BOX_NO_TIMEOUT, NULL, NULL, -1, 0, 0);
            SetPauseMenuWidgetsHidden(g_pPauseMenu, false);
            if (answer == 0) {
#ifdef PIRATES_MODERN
                // Iron-man: the career's one save instead of "quit". Elsewhere its last save stands, as the
                // original's copy of "arrival" would; there is no battle save to copy.
                if (g_bIronManCareer) {
                    if (filesEnabled) {
                        SaveIronManCareer(true);
                    }
                } else if (filesEnabled) {
#else
                if (filesEnabled) {
#endif
                    g_textFormatter.SetText("quit");
                    SaveGame(g_strBuffer, NULL, true);
                } else {
                    String quitSave;
                    quitSave = g_textFormatter.SetText("quit");
                    switch (g_lastAutoSave) {
                    case AUTOSAVE_Arrival:
                        CopySavedGame(g_textFormatter.SetText("arrival"), quitSave.m_chars, false);
                        break;
                    case AUTOSAVE_Battle:
                        CopySavedGame(g_textFormatter.SetText("battle"), quitSave.m_chars, false);
                        break;
                    }
                }
                g_lastAutoSave = AUTOSAVE_Quit;
                g_bQuitting = 1;
                goto close;
            }
            break;
        }
        case INPUT_KEY_REGION + OPT_ShowFPS:
            g_bShowFPS = !g_bShowFPS;
            break;
        case INPUT_KEY_REGION + OPT_ShowTextureInfo:
            g_bShowTextureStats = !g_bShowTextureStats;
            break;
        case INPUT_KEY_REGION + OPT_Wireframe:
            ToggleWireframe();
            break;
        }
    }

close:
    ShowOptionRows(-1, -1, 0, widgets);
    if (s_displayModes != NULL) {
#ifdef PIRATES_BUGFIX
        // BuildModeList makes the table with new[].
        delete[] s_displayModes;
#else
        delete s_displayModes;
#endif
        s_displayModes = NULL;
    }
    if (!g_pPauseMenu->m_open) {
        if (g_pInterface != NULL) {
            delete g_pInterface;
            g_pInterface = NULL;
        }
        FreeMenuFonts();
    }
    g_clickRegionCount = 0;
    FlushInput();
    WriteConfigFile("Config.ini");
}

// The picker's controls: the pause menu's button ids and their click regions (640 x 480 units).
enum eSailsAndFlagsControl {
    SFC_PreviousSail = 0,
    SFC_NextSail = 1,
    SFC_PreviousFlag = 2,
    SFC_NextFlag = 3,
    SFC_Cancel = 4,
    SFC_Accept = 5,
    SFC_COUNT = 6,
};
static const int s_sailsAndFlagsFirstButton = PAUSE_MENU_PAGE_BUTTONS;
// The picker's two rows: the sails, then the flags.
static const int s_pickerRowHeight = 75;
// Held down on an arrow, the left button repeats it after s_pickerRepeatDelayMs, then every s_pickerRepeatMs.
static const int s_pickerRepeatDelayMs = 500;
static const int s_pickerRepeatMs = 50;
// The ship is tilted 30 degrees towards the viewer.
static const float s_pickerShipTilt = -0.5235988f;

// Plays the button's "clicked" sequence, then its normal one.
static __forceinline void PlayPickerButton(FxButton* button)
{
    button->m_animation->Play(FXB_Clicked, 1.0f, 1, 0, 1.0f);
    button->m_animation->Queue(FXB_Normal, 1.0f, 0, 0.0f, 1.0f);
}

// The entry offset (-1, 0, 1) from index, wrapping, for the three thumbnails.
static __forceinline int GetPickerEntry(int index, int offset, int count)
{
    int entry = index + offset;
    return (entry < 0 ? entry + count : entry) % count;
}

bool RunSailsAndFlagsPage(bool standalone, int sailCount, NiTArray<String>* sails, int flagCount,
                          NiTArray<String>* flags)
{
    int thumbnailLayers[3] = {0x50, 0, 0xa0};
    bool done = false;
    bool quit = false;
    int lastCursorX = 0;
    int lastCursorY = 0;
    int hit = -1;
    int repeatMs = 0;
#ifdef PIRATES_MODERN
    // Whole ms: the stamps' differences add up to the clock's time (the repeat's countdown loses none).
    int lastMs = (int)GetElapsedTimeMs();
#else
    int lastMs = GetElapsedTimeMs();
#endif
    GetElapsedTimeMs();
    FlushInput();
    g_clickRegionCount = 0;
    int row = 0;
    NiPointer<FxButton> buttons[SFC_COUNT];
    buttons[SFC_PreviousSail] = AddPauseMenuButton(g_pPauseMenu, s_sailsAndFlagsFirstButton + SFC_PreviousSail,
                                                   "SailLeft", "button_leftArrow.kfm", 110, 130, -10);
    ShowPauseMenuButton(g_pPauseMenu, s_sailsAndFlagsFirstButton + SFC_PreviousSail);
    AddClickRegion(SFC_PreviousSail, 98, 118, 118, 138);
    buttons[SFC_NextSail] = AddPauseMenuButton(g_pPauseMenu, s_sailsAndFlagsFirstButton + SFC_NextSail, "SailRight",
                                               "button_rightArrow.kfm", 540, 130, -10);
    ShowPauseMenuButton(g_pPauseMenu, s_sailsAndFlagsFirstButton + SFC_NextSail);
    AddClickRegion(SFC_NextSail, 532, 118, 552, 138);
    buttons[SFC_PreviousFlag] = AddPauseMenuButton(g_pPauseMenu, s_sailsAndFlagsFirstButton + SFC_PreviousFlag,
                                                   "FlagLeft", "button_leftArrow.kfm", 110, 210, -10);
    ShowPauseMenuButton(g_pPauseMenu, s_sailsAndFlagsFirstButton + SFC_PreviousFlag);
    AddClickRegion(SFC_PreviousFlag, 98, 199, 118, 219);
    buttons[SFC_NextFlag] = AddPauseMenuButton(g_pPauseMenu, s_sailsAndFlagsFirstButton + SFC_NextFlag, "FlagRight",
                                               "button_rightArrow.kfm", 540, 210, -10);
    ShowPauseMenuButton(g_pPauseMenu, s_sailsAndFlagsFirstButton + SFC_NextFlag);
    AddClickRegion(SFC_NextFlag, 532, 199, 552, 219);
    buttons[SFC_Cancel] = AddPauseMenuButton(g_pPauseMenu, s_sailsAndFlagsFirstButton + SFC_Cancel, "SailCancel",
                                             "button_abandon.kfm", 213, 360, -10);
    ShowPauseMenuButton(g_pPauseMenu, s_sailsAndFlagsFirstButton + SFC_Cancel);
    AddClickRegion(SFC_Cancel, 201, 351, 221, 371);
    buttons[SFC_Accept] = AddPauseMenuButton(g_pPauseMenu, s_sailsAndFlagsFirstButton + SFC_Accept, "SailAccept",
                                             "button_continueExit.kfm", 407, 360, -10);
    ShowPauseMenuButton(g_pPauseMenu, s_sailsAndFlagsFirstButton + SFC_Accept);
    AddClickRegion(SFC_Accept, 386, 339, 428, 381);

    NiTexturePtr spBackdrop;
    if (standalone) {
        if (g_pPauseMenu->m_spBackdrop != NULL) {
            NiTexturePtr spMenuBackdrop = g_pPauseMenu->m_spBackdrop;
            spBackdrop = spMenuBackdrop;
        } else {
            int textureHeight = 1024;
            int textureWidth = 1024;
            spBackdrop = LoadInterfaceTexture("pauseMenuBG.dds", 0, 0, &textureWidth, &textureHeight);
        }
    }
    NiTexturePtr spSavedSail = g_spPlayerSailLargeTexture;
    NiTexturePtr spSavedFlag = g_spPlayerFlagTexture;
    SceneModelPtr spShip = g_shipTypeModels[ST_Sloop].Clone(true);
    spShip->m_pParent = g_spInterfaceRoot;
    spShip->m_pLowDetail->m_pParent = g_spInterfaceRoot;

    int sail = 0;
    if (g_customSailName.Length() != 0) {
        for (int i = 0; i < sailCount; i++) {
            if (strcmp(g_customSailName.m_chars, sails->GetAt(i).m_chars) == 0) {
                sail = i;
                break;
            }
        }
    }
    int flag = 0;
    if (g_customFlagName.Length() != 0) {
        for (int i = 0; i < flagCount; i++) {
            if (strcmp(g_customFlagName.m_chars, flags->GetAt(i).m_chars) == 0) {
                flag = i;
                break;
            }
        }
    }
    int shownSail = -1;
    int shownFlag = -1;
    NiTexturePtr spSailThumbnails[3];
    NiTexturePtr spFlagThumbnails[3];
#ifdef PIRATES_MODERN
    // The d-pad picks the row (the framed one) and steps through it; A takes the sail and flag shown, B leaves them.
    PadLegendScope legend("<DPAD> Choose   <A> Accept   <B> Cancel");
#endif

    do {
        if (g_bQuitting) {
            done = true;
            quit = true;
        }
#ifdef PIRATES_MODERN
        int now = (int)GetElapsedTimeMs();
#else
        int now = GetElapsedTimeMs();
#endif
        int frameMs = now - lastMs;
        lastMs = now;
        if (standalone) {
            DrawHudQuad(spBackdrop, 0, 0, DESIGN_WIDTH, DESIGN_HEIGHT, 0, 0, g_hudWidth, g_hudHeight, 0xffffffff, HQF_BACKDROP);
#ifdef PIRATES_MODERN
            // Widescreen: the 4:3 backdrop centred with black bars; vanilla's fills a 4:3 screen.
            PillarboxFrame();
#endif
            g_screenId |= SCREEN_DRAW_BACKDROP;
        } else {
            DrawPauseMenuBackdrop(g_pPauseMenu, true);
        }
        g_textFormatter.SetText("Change Sails and Flags");
        g_hudTextSize = 100;
        DrawHudText(g_fonts[MENU_FONT_TITLE], g_strBuffer, g_hudWidth / 2, 32, 100, 0xffffffff, HUD_ALIGN_CENTRED, -1, 0);

        if (row == 0) {
            DrawDialogFrame(420, 74, g_hudWidth / 2 - 210, g_hudHeight / 5 - 5);
        }
        if (sailCount == 0) {
            g_textFormatter.SetText("You have no custom sails that can be used.");
            g_hudTextSize = 80;
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, g_hudHeight / 5 + 30, 80, 0xffffffff,
                        HUD_ALIGN_CENTRED, -1, 0);
        } else {
            if (sail != shownSail) {
                for (int i = -1; i <= 1; i++) {
                    spSailThumbnails[i + 1] = LoadTexture(sails->GetAt(GetPickerEntry(sail, i, sailCount)).m_chars,
                                                          NULL);
                }
                shownSail = sail;
                g_spPlayerSailLargeTexture = spSailThumbnails[1 % sailCount];
                NiTexturingProperty* emblem = FindDecalTextureProperty(spShip->GetRoot(), "ship_sail_emblem_lrg*");
                NiTexturingProperty::Map* decal = emblem->GetDecalMap(0);
                NiSourceTexture* texture = NiDynamicCast(NiSourceTexture, decal->GetTexture());
                if (texture != NULL) {
                    decal->SetTexture(g_spPlayerSailLargeTexture);
                }
                spShip->GetRoot()->UpdateProperties();
            }
            for (int i = 0; i < 3; i++) {
                if (spSailThumbnails[i] != NULL) {
                    DrawHudQuad(spSailThumbnails[i], 0, 0, 512, 512, g_hudWidth / 2 - 166 + i * 140,
                             g_hudHeight / 5 + 2, 64, 64, 0xffffffff, thumbnailLayers[i]);
                }
            }
        }
        if (row == 1) {
            DrawDialogFrame(420, 74, g_hudWidth / 2 - 210, g_hudHeight / 5 + 75);
        }
        if (flagCount == 0) {
            g_textFormatter.SetText("You have no custom flags that can be used.");
            g_hudTextSize = 80;
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, g_hudHeight / 5 + 110, 80, 0xffffffff,
                        HUD_ALIGN_CENTRED, -1, 0);
        } else {
            if (flag != shownFlag) {
                for (int i = -1; i <= 1; i++) {
                    spFlagThumbnails[i + 1] = LoadTexture(flags->GetAt(GetPickerEntry(flag, i, flagCount)).m_chars,
                                                          NULL);
                }
                shownFlag = flag;
                g_spPlayerFlagTexture = spFlagThumbnails[1 % flagCount];
                NiTexturingProperty* flagProperty = FindBaseTextureProperty(spShip->GetRoot(), "flag_*");
                NiSourceTexture* texture = NiDynamicCast(NiSourceTexture, flagProperty->GetBaseTexture());
                if (texture != NULL) {
                    flagProperty->SetBaseTexture(g_spPlayerFlagTexture);
                }
                spShip->GetRoot()->UpdateProperties();
            }
            for (int i = 0; i < 3; i++) {
                if (spFlagThumbnails[i] != NULL) {
                    DrawHudQuad(spFlagThumbnails[i], 0, 0, 256, 256, g_hudWidth / 2 - 166 + i * 140,
                             g_hudHeight / 5 + 82, 64, 64, 0xffffffff, thumbnailLayers[i]);
                }
            }
        }

        // The ship with the chosen sail and flag, turned to show both.
        int shipTop = g_hudHeight * 6 / 7;
        int shipLeft = g_hudWidth / 2 - 16;
        int shipY = (int)(spShip->m_height * 15.0f * 0.005f + shipTop);
        int shipX = (int)(spShip->m_width * 15.0f * 0.005f + shipLeft);
        SceneModel* drawn = DrawHudModel(spShip, shipX, shipY, 15.0f, 0.0f);
#ifdef PIRATES_MODERN
        drawn->SetAnimationTime(9, g_currentScaledInputLogTimeMs / 2);  // exact: whole ms stepped the flag
#else
        drawn->SetAnimationTime(9, (unsigned int)g_currentScaledInputLogTimeMs / 2);
#endif
        drawn->SetZRotation(-0x20000000);
        drawn->GetRoot()->SetRotate(MakeEulerRotation(s_pickerShipTilt, 0.0f, 0.0f));

#ifdef PIRATES_MODERN
        // While the pad is the device in use the mouse's resting place picks no row and names no button.
        if (UsePadPrompts()) {
            lastCursorX = g_cursorX;
            lastCursorY = g_cursorY;
            hit = -1;
        }
#endif
        if (lastCursorX != g_cursorX || lastCursorY != g_cursorY) {
            lastCursorX = g_cursorX;
            lastCursorY = g_cursorY;
            hit = HitTestClickRegions(g_cursorX, g_cursorY);
            int top = g_hudHeight / 5;
            if (g_cursorY >= top && g_cursorY < top + s_pickerRowHeight) {
                if (row != 0) {
                    QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
                    row = 0;
                }
            } else if (g_cursorY >= top + s_pickerRowHeight && g_cursorY < top + s_pickerRowHeight * 2 && row != 1) {
                QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
                row = 1;
            }
        }
        switch (hit) {
        case SFC_PreviousSail:
            g_textFormatter.SetText("Select Previous Sail");
            g_hudTextSize = 67;
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 8 + 16, g_hudHeight / 5 + 54, 67, MENU_GOLD_COLOUR,
                        HUD_ALIGN_CENTRED, -1, 0);
            break;
        case SFC_NextSail:
            g_textFormatter.SetText("Select Next Sail");
            g_hudTextSize = 67;
            DrawHudText(NULL, g_strBuffer, g_hudWidth - g_hudWidth / 8 - 4, g_hudHeight / 5 + 54, 67,
                        MENU_GOLD_COLOUR, HUD_ALIGN_CENTRED, -1, 0);
            break;
        case SFC_PreviousFlag:
            g_textFormatter.SetText("Select Previous Flag");
            g_hudTextSize = 67;
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 8 + 16, g_hudHeight / 5 + 134, 67, MENU_GOLD_COLOUR,
                        HUD_ALIGN_CENTRED, -1, 0);
            break;
        case SFC_NextFlag:
            g_textFormatter.SetText("Select Next Flag");
            g_hudTextSize = 67;
            DrawHudText(NULL, g_strBuffer, g_hudWidth - g_hudWidth / 8 - 4, g_hudHeight / 5 + 134, 67,
                        MENU_GOLD_COLOUR, HUD_ALIGN_CENTRED, -1, 0);
            break;
        case SFC_Cancel:
            g_textFormatter.SetText("Cancel Selection And Return To System Options");
            WordWrap(20, 0);
            g_hudTextSize = 67;
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 3 - 16, g_hudHeight - g_hudHeight / 4, 67,
                        MENU_GOLD_COLOUR, HUD_ALIGN_RIGHT, -1, 0);
            break;
        case SFC_Accept:
            g_textFormatter.SetText("Accept This Sail And Return To System Options");
            WordWrap(20, 0);
            g_hudTextSize = 67;
            DrawHudText(NULL, g_strBuffer, g_hudWidth - g_hudWidth / 3 + 12,
                        g_hudHeight - g_hudHeight / 4, 67, MENU_GOLD_COLOUR, HUD_ALIGN_LEFT, -1, 0);
            break;
        }

        int key;
        if (standalone) {
            RenderFrame(false, 0.0f, NULL);
            key = GetInput("Menu");
        } else {
            key = GetPauseMenuInput(g_pPauseMenu, false);
        }
        if ((g_mouseButtons & 1) == 0 || hit > SFC_NextFlag) {
            repeatMs = s_pickerRepeatDelayMs;
        } else if (repeatMs < 1) {
            key = hit + INPUT_KEY_REGION;
#ifdef PIRATES_MODERN
            // The time past the repeat kept for the next (no less than 0: a long frame does not bring a burst). The
            // original started each wait afresh at the frame that fired, so the repeat came every 50 ms rounded up to
            // whole frames: every 67 ms at 30 fps, 55 at 144.
            repeatMs += s_pickerRepeatMs;
            if (repeatMs < 0) {
                repeatMs = 0;
            }
#else
            repeatMs = s_pickerRepeatMs;
#endif
        } else {
            repeatMs -= frameMs;
        }
        if (key == INPUT_KEY_VIRTUAL + VK_LEFT) {
            if (row == 0) {
                key = INPUT_KEY_REGION + SFC_PreviousSail;
            } else if (row == 1) {
                key = INPUT_KEY_REGION + SFC_PreviousFlag;
            }
        } else if (key == INPUT_KEY_VIRTUAL + VK_RIGHT) {
            if (row == 0) {
                key = INPUT_KEY_REGION + SFC_NextSail;
            } else if (row == 1) {
                key = INPUT_KEY_REGION + SFC_NextFlag;
            }
        }
        switch (key) {
        case MI_PageChanged:
            quit = true;
            // fall through
        case MI_Escape:
        case INPUT_KEY_REGION + SFC_Cancel:
            PlayMenuSound(MNS_Back);
            PlayPickerButton(buttons[SFC_Cancel]);
            g_spPlayerSailLargeTexture = spSavedSail;
            g_spPlayerFlagTexture = spSavedFlag;
            goto close;
        case MI_Enter:
        case INPUT_KEY_REGION + SFC_Accept:
            PlayMenuSound(MNS_ButtonClick);
            PlayPickerButton(buttons[SFC_Accept]);
            g_customSailName = (unsigned int)sail < sails->GetSize() ? sails->GetAt(sail) : String("");
            g_customFlagName = (unsigned int)flag < flags->GetSize() ? flags->GetAt(flag) : String("");
#ifdef PIRATES_PVP
            // The session's copy (version 13): the sailing loop feeds the picks every frame while sailing, but a
            // change made here in port would otherwise ride the old name until the player sails again -- the
            // peers' maps draw the moored flagship the whole time (sailing/FleetAndLandmarks.cpp).
            Net_SetSkin(g_customFlagName.m_chars, g_customSailName.m_chars);
#endif
            goto close;
        case INPUT_KEY_REGION + SFC_PreviousSail:
            PlayMenuSound(MNS_ButtonClick);
            PlayPickerButton(buttons[SFC_PreviousSail]);
            if (sailCount != 0) {
                sail = (sail - 1 + sailCount) % sailCount;
            }
            break;
        case INPUT_KEY_REGION + SFC_NextSail:
            PlayMenuSound(MNS_ButtonClick);
            PlayPickerButton(buttons[SFC_NextSail]);
            if (sailCount != 0) {
                sail = (sail + 1) % sailCount;
            }
            break;
        case INPUT_KEY_REGION + SFC_PreviousFlag:
            PlayMenuSound(MNS_ButtonClick);
            PlayPickerButton(buttons[SFC_PreviousFlag]);
            if (flagCount != 0) {
                flag = (flag - 1 + flagCount) % flagCount;
            }
            break;
        case INPUT_KEY_REGION + SFC_NextFlag:
            PlayMenuSound(MNS_ButtonClick);
            PlayPickerButton(buttons[SFC_NextFlag]);
            if (flagCount != 0) {
                flag = (flag + 1) % flagCount;
            }
            break;
        case INPUT_KEY_VIRTUAL + VK_UP:
        case INPUT_KEY_VIRTUAL + VK_DOWN:
            PlayMenuSound(MNS_MouseOver);
            row = (row + 1) % 2;
            break;
        }
    } while (!done);

close:
    for (int i = 0; i < SFC_COUNT; i++) {
        RemovePauseMenuButton(g_pPauseMenu, s_sailsAndFlagsFirstButton + i);
    }
    return quit;
}
