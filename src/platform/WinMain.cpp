#include "platform/WinMain.h"

#include <float.h>
#if defined(PIRATES_MACOS)
#include <shlobj.h>
#endif
#include <NiShaderFactory.h>
#include <stdlib.h>
#include <string.h>

#include "audio/AudioManager.h"
#include "audio/AudioSystem.h"
#include "cheats/CheatCommands.h"
#include "core/FileStream.h"
#include "core/IniFile.h"
#include "core/Remarks.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "dance/Dance.h"
#include "duel/Duel.h"
#include "game/Challenge.h"
#include "game/CityEconomy.h"
#include "input/Input.h"
#include "menu/MainMenu.h"
#include "platform/Benchmark.h"
#include "platform/CrashHandler.h"
#include "platform/Gamepad.h"
#include "platform/HeadlessScript.h"
#include "platform/MovieAndGamepad.h"
#include "platform/SteamPresence.h"
#include "quest/TreasureMaps.h"
#include "render/AdvancedLighting.h"
#include "render/FShadowManager.h"
#include "render/FTrail.h"
#include "render/FrameRender.h"
#include "render/FramePacing.h"
#include "render/GameCamera.h"
#include "render/HudDraw.h"
#include "render/InterfaceTexture.h"
#include "render/Renderer.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/ShaderChoice.h"
#include "render/TimedEffects.h"
#include "render/Wake.h"
#include "render/Widescreen.h"
#include "sailing/SailingRender.h"
#include "sailing/SeaLife.h"
#include "terrain/FLandscapeCells.h"
#include "ui/FFont.h"
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
#include "platform/SdlHost.h"
#endif
#ifdef PIRATES_PVP
#include "menu/PvpMenu.h"
#include "net/NetSession.h"
#endif

PiratesApp g_app;
char g_windowTitle[] = "Sid Meier's ~ Pirates!";
String g_audio3DDriverName;
String g_versionText;
String g_commandLineSaveFile;
int g_interfaceCameraDistance = 640;
FILETIME g_exeFileTime;
char g_buildVersion[BUILD_VERSION_CAPACITY];
int g_watchdogLateMsTotal;
DWORD g_recentWatchdogWarnings[WATCHDOG_WARNING_CAPACITY];
int g_heapCheck;
char g_bDisableShadersActive;
bool g_bPausedBeforeDeactivate;
FFont* g_pWorldTextFont;

NiCameraPtr g_spCamera;
NiCameraPtr g_spMainCamera;
NiCameraPtr g_spInterfaceCamera;
NiNodePtr g_spSceneRoot;
NiNodePtr g_spSetRoot;
NiNodePtr g_spBattleModelParent;
NiNodePtr g_spWaterRoot;
NiNodePtr g_spModelRoot;
NiNodePtr g_spCutsceneRoot;
NiNodePtr g_spActorRoot;
NiNodePtr g_spWorldTextRoot;
NiNodePtr g_spInterfaceRoot;
NiNodePtr g_spBackdropRoot;
NiNodePtr g_spLowDetailModelRoot;

static const float s_cameraTurnRadians = 0.785398163f;
static const float s_defaultFieldOfView = 45.0f;
static const float s_minGamma = 0.5f;
static const float s_maxGamma = 1.5f;
static const DWORD s_watchdogExitCode = 0x45;
static char s_fileTimeText[64];
// The command line's /BREAK=n: read and ignored.
static const char BREAK_OPTION[] = "/BREAK=";

// ---- Config.ini

// Config.ini: its one group and its keys.
static const char* const CONFIG_FILE_NAME = "Config.ini";
static const char* const CONFIG_GROUP = "User Settings";
static const char* const CONFIG_WINDOW_WIDTH = "WindowWidth";
static const char* const CONFIG_WINDOW_HEIGHT = "WindowHeight";
#if defined(PIRATES_MACOS)
// The windowed size (Config.ini's WindowWidth / WindowHeight), in pixels. g_windowWidth / g_windowHeight are the back
// buffer's: in a borderless window (and a scripted run's) it is derived from the drawable at start (InitEngine's
// size), and that is never saved; the user's windowed size is kept here meanwhile.
static int s_windowedWidth;
static int s_windowedHeight;
static bool s_bBackBufferDerived;
#endif
static const char* const CONFIG_AUDIO_SYSTEM = "AudioSystem";
static const char* const CONFIG_FULL_SCREEN = "FullScreen";
static const char* const CONFIG_GAMESPY = "GameSpy";
static const char* const CONFIG_WATCHDOG = "WatchDog";
static const char* const CONFIG_HEAP_CHECK = "HeapCheck";
static const char* const CONFIG_DEBUG_KEYS = "DebugKeys";
static const char* const CONFIG_GAMMA = "Gamma";
static const char* const CONFIG_ALLOW_SCREEN_SHOTS = "AllowScreenShots";
static const char* const CONFIG_DEBUG_SHADERS = "DebugShaders";
static const char* const CONFIG_CREATE_FNT = "CreateFNT";
static const char* const CONFIG_TIME_IN_MENU = "TimeInMenu";
static const char* const CONFIG_ATTRACT_AUDIO_LEVEL = "AttractAudioLevel";
static const char* const CONFIG_TERRAIN_SHADER = "TerrainShader";
static const char* const CONFIG_KEYPAD_STATUS = "KeypadStatus";
static const char* const CONFIG_AUDIO_3D_DRIVER = "3DAudioDriver";
static const char* const CONFIG_MASTER_VOLUME = "MasterVolume";
static const char* const CONFIG_MUSIC_VOLUME = "MusicVolume";
static const char* const CONFIG_SFX_VOLUME = "SFXVolume";
static const char* const CONFIG_DANCE_VOLUME = "DanceVolume";
static const char* const CONFIG_WATER_DETAIL = "WaterDetail";
static const char* const CONFIG_WORLD_DETAIL = "WorldDetail";
static const char* const CONFIG_OBJECT_DETAIL = "ObjectDetail";
static const char* const CONFIG_MY_NAME = "MyName";
static const char* const CONFIG_REMARKS = "Remarks";
static const char* const CONFIG_SHOW_MENU_BOX = "ShowMenuBox";
static const char* const CONFIG_DISPLAY_SHADOWS = "DisplayShadows";
static const char* const CONFIG_TRILINEAR_FILTERING = "TrilinearFiltering";
static const char* const CONFIG_DISABLE_SHADERS = "DisableShaders";
static const char* const CONFIG_ADVANCED_LIGHTING = "AdvancedLighting";
static const char* const CONFIG_CUSTOM_SAIL = "CustomSail";
static const char* const CONFIG_CUSTOM_FLAG = "CustomFlag";
static const char* const CONFIG_IS_SLOW_MACHINE = "IsSlowMachine";
static const char* const CONFIG_SKIP_INTRO = "SkipIntro";
static const char* const CONFIG_SKIP_MOVIE = "SkipMovie";
static const char* const CONFIG_MAX_DOLPHINS = "MaxDolphinz";
static const char* const CONFIG_DOLPHIN_FREQ = "DolphinzFreq";
static const char* const CONFIG_DOLPHINS_START_AT = "DolphinzStartAt";
static const char* const CONFIG_MAX_GULLS = "MaxGullz";
static const char* const CONFIG_GULL_FREQ = "GullzFreq";
static const char* const CONFIG_GULLS_END_AT = "GullzEndAt";
static const char* const CONFIG_CANUCK = "Canuck";

#ifdef PIRATES_MODERN
// The gameplay fixes (game/GameGlobals.h): LoadConfigFile turns them all on, then Config.ini's [Fixes] group can
// turn one off.
bool g_fixEnabled[FIX_COUNT];

static const char* const s_fixGroup = "Fixes";
#ifdef PIRATES_DC
bool g_dcEnabled[DC_COUNT];
static const char* const s_dcGroup = "DirectorsCut";
// Each Director's Cut feature's [DirectorsCut] key, by eDcFeature.
static const char* const s_dcKeys[DC_COUNT] = {
    "ShipRoutes",
    "FamousPirates",
    "WorldEvents",
    "Raids",
    "TavernNews",
    "VillageBombard",
    "AllOwners",
    "Venice",
    "BoardingPlatform",
    "Waterfalls",
    "LandBattles",
    "Bermuda",
    "Carrack",
    "Galleass",
    "VillainPools",
};
#endif
// Each gameplay fix's [Fixes] key and its line on the options page's Gameplay Fixes list, by eGameplayFix.
struct FixOption {
    eGameplayFix fix;
    const char* key;
    const char* label;  // at most 30 characters
};
static constexpr FixOption s_fixOptions[] = {
    {FIX_LandBattleSighting, "LandBattleSighting", "Land battle: sighting range"},
    {FIX_LandBattleRockStep, "LandBattleRockStep", "Land battle: steps into rocks"},
    {FIX_DefenderPathCost, "DefenderPathCost", "Land battle: defender paths"},
    {FIX_MerchantEscort, "MerchantEscort", "Sea battle: merchant escorts"},
    {FIX_FleeingTraderHeading, "FleeingTraderHeading", "Fleeing traders steer away"},
    {FIX_ShipUpgradeRoll, "ShipUpgradeRoll", "Random ship upgrades"},
    {FIX_CrewOverflow, "CrewOverflow", "Crew overflow between ships"},
    {FIX_FleetSpeedCapacity, "FleetSpeedCapacity", "Fleet speed warning"},
    {FIX_ClosestVillainQuest, "ClosestVillainQuest", "Closest villain quest"},
    {FIX_SurfDistance, "SurfDistance", "Surf sound distance"},
    {FIX_LandingPartyBackUp, "LandingPartyBackUp", "Landing party steps back"},
    {FIX_TreasureTemples, "TreasureTemples", "Inland treasure temples"},
    {FIX_ArtifactVillages, "ArtifactVillages", "Indian artifacts"},
    {FIX_SineTableEnd, "SineTableEnd", "Movement near due N, E, S, W"},
    {FIX_PopulationOverflow, "PopulationOverflow", "Town population past 51,000"},
    {FIX_GarrisonOverflow, "GarrisonOverflow", "Garrison overflow"},
    {FIX_DivideLootMorale, "DivideLootMorale", "Morale when offered a division"},
    {FIX_RutterDetail, "RutterDetail", "Dutch rutter: some settlements"},
    {FIX_AllegiancePledge, "AllegiancePledge", "Pledge allegiance at a tie"},
    {FIX_DanceHeardBeat, "DanceHeardBeat", "Dance: judged on heard beat"},
    {FIX_DanceLateFlourish, "DanceLateFlourish", "Dance: next step before beat"},
    {FIX_DanceSymmetricFlourish, "DanceSymmetricFlourish", "Dance: even flourish window"},
    {FIX_AppointedTownAttack, "AppointedTownAttack", "Attack towns you handed over"},
    {FIX_NationUniforms, "NationUniforms", "Land battle: nation uniforms"},
    {FIX_SeaLife, "SeaLife", "Gulls and dolphins at sea"},
    {FIX_BarbadosLanding, "BarbadosLanding", "Landing on Barbados"},
    {FIX_SmallIslandLanding, "SmallIslandLanding", "Landing on small islands"},
};
static_assert(sizeof(s_fixOptions) / sizeof(s_fixOptions[0]) == FIX_COUNT, "an entry for every gameplay fix");
static constexpr bool AreFixOptionsInOrder() {
    for (int i = 0; i < FIX_COUNT; i++) {
        if (s_fixOptions[i].fix != i) {
            return false;
        }
    }
    return true;
}
static_assert(AreFixOptionsInOrder(), "s_fixOptions is in eGameplayFix's order");

const char* GetFixLabel(eGameplayFix fix) {
    return s_fixOptions[fix].label;
}

static void LoadFixOptions(IniFile* ini, const String& path);
static void WriteFixOptions(IniFile* ini);
#ifdef PIRATES_DC
static void LoadDcOptions(IniFile* ini, const String& path);
static void WriteDcOptions(IniFile* ini);
#endif
// The Challenge Pack's mods, rebuilt (game/Challenge.h): the [Challenge] group.
static const char* const s_challengeGroup = "Challenge";
static const char* const CONFIG_AGING_RATE = "AgingRate";
static const char* const CONFIG_TENACIOUS_TOP_PIRATES = "TenaciousTopPirates";
static const char* const CONFIG_CREW_HAPPINESS = "CrewHappiness";
static const char* const CONFIG_INDIAN_RELATIONS = "IndianRelations";
static const char* const CONFIG_JESUIT_RELATIONS = "JesuitRelations";
static const char* const CONFIG_PIRATE_HAVEN_RELATIONS = "PirateHavenRelations";
static const char* const CONFIG_DISGUISES_ON_FOOT = "DisguisesOnFoot";
static const char* const CONFIG_SHOT_SPEED = "ShotSpeed";
static const char* const CONFIG_PROMOTION_DIFFICULTY = "PromotionDifficulty";
static const char* const CONFIG_RESET_FAVOR_ON_PROMOTION = "ResetFavorOnPromotion";
static const char* const CONFIG_NO_GOVERNOR_DISCOUNT = "NoGovernorDiscount";
static const char* const CONFIG_ATTACK_MAKES_WANTED = "AttackMakesWanted";
static const char* const CONFIG_ATTACK_COSTS_RANK = "AttackCostsRank";
static const char* const CONFIG_ENDLESS_WARS = "EndlessWars";
static const char* const CONFIG_ENEMY_MERCHANTS_REFUSE = "EnemyMerchantsRefuse";
// Whether new careers are Iron-man (game/Challenge.h's g_bIronManNewCareers).
static const char* const CONFIG_IRON_MAN = "IronMan";
static void LoadChallengeOptions(IniFile* ini, const String& path);
static void WriteChallengeOptions(IniFile* ini);

// The PvP session rules (menu/PvpMenu.h's globals), the [PvP] group: Enabled (the overworld attack's peer
// candidacy), ShipLoss (a lost battle takes the loser's ship) and VictorGold (the victor's fixed gold award,
// 0..10000). A file that lacks the group gets it written back with the defaults, as [Challenge]'s does.
#ifdef PIRATES_PVP
static const char* const s_pvpGroup = "PvP";
static const char* const CONFIG_PVP_ENABLED = "Enabled";
static const char* const CONFIG_PVP_SHIP_LOSS = "ShipLoss";
static const char* const CONFIG_PVP_VICTOR_GOLD = "VictorGold";
static void LoadPvpOptions(IniFile* ini, const String& path);
static void WritePvpOptions(IniFile* ini);
#endif

// The keys the original does not have, other than the gameplay fixes', are in their own group.
static const char* const s_modernGroup = "Modern";
// The display keys (platform/Application.h's eWindowMode and g_bClipCursor). WindowMode takes over from FullScreen,
// which is still written to agree with it (1 for both full-screen modes), for the original's sake.
static const char* const CONFIG_WINDOW_MODE = "WindowMode";
static const char* const CONFIG_CLIP_CURSOR = "ClipCursor";

static void LoadModernOptions(IniFile* ini, const String& path);
static void WriteModernOptions(IniFile* ini);

// The cheat console (cheats/Console.h): the [Cheats] group's Enabled, cheats/CheatCommands.h's g_bCheatsEnabled.
static const char* const s_cheatGroup = "Cheats";
static const char* const CONFIG_CHEATS_ENABLED = "Enabled";
static void LoadCheatOptions(IniFile* ini, const String& path);
static void WriteCheatOptions(IniFile* ini);

// The key map, in [Modern]: input/Input.h's eControlScheme (0 the number pad, the original's; 1 WASD).
static const char* const CONFIG_CONTROL_SCHEME = "ControlScheme";
// The monitor, in [Modern]: platform/Application.h's g_monitor (0 the primary, N the N-th of GetMonitorList).
static const char* const CONFIG_MONITOR = "Monitor";
// The HUD on a wide screen, in [Modern]: render/Widescreen.h's g_bHudAnchor (1 at the screen's edges, 0 in the
// centred 4:3 box).
static const char* const CONFIG_HUD_ANCHOR = "HudAnchor";
// Cross-fades where the original cuts between town scenes, in [Modern]: render/TimedEffects.h's g_bSceneFades (1 on,
// 0 the original's cuts).
static const char* const CONFIG_SCENE_FADES = "SceneFades";
// Texture filtering, in [Modern]: render/Renderer.h's eTextureFiltering (0 bilinear, 1 trilinear, 2 / 4 / 8 / 16
// anisotropic). It takes over from TrilinearFiltering, which is still written to agree with it (0 for bilinear only).
// A file without it gets anisotropic 16x, whatever TrilinearFiltering says.
static const char* const CONFIG_TEXTURE_FILTERING = "TextureFiltering";
// Antialiasing, in [Modern]: render/Renderer.h's g_antialiasing (0 off, 2 / 4 / 8 samples a pixel) and g_bSupersampling.
// A file without them gets 4, multisampled.
static const char* const CONFIG_ANTIALIASING = "Antialiasing";
static const char* const CONFIG_SUPERSAMPLING = "Supersampling";
// Frame pacing, in [Modern] (render/FramePacing.h): VSync 1 waits for the display's refresh (in a window too), and
// FrameRateLimit is the most frames a second (0 none). A file without them gets vertical sync and no limit.
static const char* const CONFIG_VSYNC = "VSync";
static const char* const CONFIG_FRAME_RATE_LIMIT = "FrameRateLimit";
// The gameplay cameras' field of view, in [Modern]: render/GameCamera.h's g_fieldOfView, degrees (41 the original's,
// 35 to 70). A file without it gets the original's.
static const char* const CONFIG_FIELD_OF_VIEW = "FieldOfView";
// How long each line of a ship's hail at sea is shown, in [Modern]: sailing/SailingRender.h's g_shipHailPercent
// (100 the original's time, up to 400).
static const char* const CONFIG_SHIP_HAIL_TIME = "ShipHailTime";
// The gamepads, in [Modern]: platform/Gamepad.h's g_bGamepadEnabled (1 read through SDL3, 0 the original's: none) and
// g_bGamepadVibration.
static const char* const CONFIG_GAMEPAD = "Gamepad";
static const char* const CONFIG_VIBRATION = "Vibration";
// The thumbs' dead zone and the duel's chord time, in [Modern]: platform/Gamepad.h's GetGamepadDeadZone (a fraction of
// the travel) and g_duelChordMs.
static const char* const CONFIG_GAMEPAD_DEAD_ZONE = "GamepadDeadZone";
static const char* const CONFIG_DUEL_CHORD_TIME = "DuelChordTime";
// The dead zone's shape, the rumble's strength and the Nintendo pads' reading, in [Modern]: platform/Gamepad.h's
// g_gamepadDeadZoneShape, g_gamepadRumbleStrength (percent) and g_gamepadNintendoLayout.
static const char* const CONFIG_GAMEPAD_DEAD_ZONE_SHAPE = "GamepadDeadZoneShape";
static const char* const CONFIG_VIBRATION_STRENGTH = "VibrationStrength";
static const char* const CONFIG_GAMEPAD_NINTENDO_LAYOUT = "GamepadNintendoLayout";
// A GamepadDeadZone within this of the axial default is that default (the file holds six decimals).
static const float s_deadZoneMatch = 0.0005f;
// The dance's and the duel's timing leniency, in [Modern]: dance/Dance.h's g_danceLeniency and duel/Duel.h's
// g_duelLeniency (0 the original's).
static const char* const CONFIG_DANCE_LENIENCY = "DanceLeniency";
static const char* const CONFIG_DUEL_LENIENCY = "DuelLeniency";
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
// The on-screen keyboard at a name field, in [Modern]: platform/SdlHost.h's g_bSteamKeyboard.
static const char* const CONFIG_STEAM_KEYBOARD = "SteamKeyboard";
// How the 3D sounds are rendered, in [Modern]: audio/AudioDriver.h's g_headphoneAudio (0 the stereo pan, 1 the best 3D
// back end there is (Apple's on macOS, else our HRTF), 2 our own HRTF; docs/features/headphone_audio.md). Taken when the audio driver opens.
static const char* const CONFIG_HEADPHONE_AUDIO = "HeadphoneAudio";
#endif
#if defined(PIRATES_MACOS)
// The back buffer's share of the window's drawable (the Retina backing resolution) in borderless mode, in [Modern]:
// platform/SdlHost.h's g_renderScale. 1 is the full backing resolution, less is rendered smaller and stretched.
static const char* const CONFIG_RENDER_SCALE = "RenderScale";
#endif
// Steam told the game is Sid Meier's Pirates!, in [Modern]: platform/SteamPresence.h's g_bSteamPresence.
static const char* const CONFIG_STEAM_PRESENCE = "SteamPresence";
// The dance's audio offset, in [Modern]: dance/Dance.h's g_danceAudioOffsetMs (ms the sound takes past Miles's own
// latency, for FIX_DanceHeardBeat).
static const char* const CONFIG_DANCE_AUDIO_OFFSET = "DanceAudioOffset";

// The release is unpacked into the game's folder, beside the original's exe. Our Config.ini lives there too (the
// original keeps its own in My Games, so the two never collide); an unwritable game folder falls back to
// Config64.ini in My Games. Saves, KeyMap.ini and champ.ion stay in My Games, shared with the original.
static const char* const CONFIG_REGISTER_SAVE_FILES = "RegisterSaveFiles";
static const char* const CONFIG_CREATE_SHORTCUTS = "CreateShortcuts";
static const char* const CONFIG_FALLBACK_FILE_NAME = "Config64.ini";
static String s_configPath;
static bool s_bConfigInGameFolder;
static bool s_bConfigCreated;  // no config of ours existed: written in full once the engine is up
static int s_registerSaveFiles;
static int s_createShortcuts;

// The sizes a back buffer can have: the smallest the game lays out, the largest DXVK's swapchain takes.
static const int MIN_WINDOW_WIDTH = 640;
static const int MIN_WINDOW_HEIGHT = 480;
static const int MAX_BACK_BUFFER_SIZE = 16384;

// The desktop's size on the monitor the game runs on (Config.ini's Monitor): its registered mode, whatever the display
// is at now. *width and *height stay as they are when it cannot be read or is smaller than 640 x 480.
static void GetDesktopSize(int* width, int* height) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    int desktopWidth;
    int desktopHeight;
    int desktopRate;
    if (SdlGetDesktopMode(GetGameMonitor(), &desktopWidth, &desktopHeight, &desktopRate) &&
        desktopWidth >= MIN_WINDOW_WIDTH && desktopHeight >= MIN_WINDOW_HEIGHT) {
        *width = desktopWidth;
        *height = desktopHeight;
    }
#else
    MONITORINFOEXA monitor;
    monitor.cbSize = sizeof(monitor);
    if (!GetMonitorInfoA(GetGameMonitor(), &monitor)) {
        monitor.szDevice[0] = '\0';
    }
    DEVMODEA desktop;
    memset(&desktop, 0, sizeof(desktop));
    desktop.dmSize = sizeof(desktop);
    if (EnumDisplaySettingsA(monitor.szDevice[0] != '\0' ? monitor.szDevice : NULL, ENUM_REGISTRY_SETTINGS,
                             &desktop) &&
        desktop.dmPelsWidth >= (DWORD)MIN_WINDOW_WIDTH && desktop.dmPelsHeight >= (DWORD)MIN_WINDOW_HEIGHT) {
        *width = (int)desktop.dmPelsWidth;
        *height = (int)desktop.dmPelsHeight;
    }
#endif
}

// Picks the config file, once, while the current directory is the exe's folder. A new one is seeded from the
// original's My Games\<folder>\Config.ini when that exists.
static void ResolveConfigPath() {
#if defined(PIRATES_MACOS)
    // Never in the game's folder (a bundle's is read-only, and the player's install is not ours to write to): beside the
    // Documents folder, ~/Library/Application Support/pirates64/Config.ini, where the folder picker (winshim/main.cpp)
    // has already written GameFolder. A file without our settings yet counts as new.
    String documents;
    SHGetSpecialFolderPathA(NULL, documents.GetBuffer(MAX_PATH), CSIDL_PERSONAL, TRUE);
    documents.ReleaseBuffer();
    documents.TrimEnd('\\');
    int separator = documents.ReverseFind('\\');
    s_configPath = (separator >= 0 ? documents.Mid(0, separator) : documents) + "\\" + CONFIG_FILE_NAME;
    s_bConfigInGameFolder = false;
    IniFile existing;
    s_bConfigCreated = !existing.Load(s_configPath.m_chars) || !existing.SetGroup(CONFIG_GROUP);
    return;
#endif
    String original = GetUserGameDirectory() + CONFIG_FILE_NAME;
    String local;
    GetCurrentDirectoryA(MAX_PATH, local.GetBuffer(MAX_PATH));
    local.ReleaseBuffer();
    local.TrimEnd('\\');
    local += "\\";
    local += CONFIG_FILE_NAME;
    s_bConfigInGameFolder = true;
    s_configPath = local;
    HANDLE probe = CreateFileA(local.m_chars, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (probe != INVALID_HANDLE_VALUE) {
        CloseHandle(probe);
        return;
    }
    if (GetLastError() == ERROR_FILE_NOT_FOUND) {
        probe = CreateFileA(local.m_chars, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, NULL);
        if (probe != INVALID_HANDLE_VALUE) {
            CloseHandle(probe);
            s_bConfigCreated = true;
            CopyFileA(original.m_chars, local.m_chars, TRUE);
            return;
        }
    }
    s_bConfigInGameFolder = false;
    s_configPath = GetUserGameDirectory() + CONFIG_FALLBACK_FILE_NAME;
    if (!DoesPathExist(s_configPath.m_chars)) {
        s_bConfigCreated = true;
        CopyFileA(original.m_chars, s_configPath.m_chars, TRUE);
    }
}
#endif

void LoadConfigFile(const char* fileName) {
    IniFile ini;
    String path;
#ifdef PIRATES_MODERN
    (void)fileName;
    path = s_configPath;
#else
    path = GetUserGameDirectory();
    path += fileName;
#endif
#ifdef PIRATES_MODERN
    for (int i = 0; i < FIX_COUNT; i++) {
        g_fixEnabled[i] = true;
    }
#endif
#ifdef PIRATES_DC
    for (int i = 0; i < DC_COUNT; i++) {
        g_dcEnabled[i] = true;
    }
#endif
    if (ini.Load(path.m_chars)) {
        int value;
        ini.SetGroup(CONFIG_GROUP);
        ini.GetInt(CONFIG_WINDOW_WIDTH, &g_windowWidth);
        ini.GetInt(CONFIG_WINDOW_HEIGHT, &g_windowHeight);
        if (ini.GetInt(CONFIG_AUDIO_SYSTEM, &value)) {
            g_bEnableSound = value != 0;
        }
        if (ini.GetInt(CONFIG_FULL_SCREEN, &value)) {
            g_bFullscreen = value != 0;
        } else {
            g_bFullscreen = true;
        }
        if (ini.GetInt(CONFIG_GAMESPY, &value)) {
            g_bUseGameSpy = value != 0;
        }
        ini.GetInt(CONFIG_WATCHDOG, &g_watchdogPriority);
        ini.GetInt(CONFIG_HEAP_CHECK, &g_heapCheck);
        if (ini.GetInt(CONFIG_DEBUG_KEYS, &value)) {
            g_bEnableDebugKeys = value != 0;
        }
        ini.GetFloat(CONFIG_GAMMA, &g_gamma);
        if (g_gamma < s_minGamma) {
            g_gamma = s_minGamma;
        } else if (g_gamma > s_maxGamma) {
            g_gamma = s_maxGamma;
        }
        if (ini.GetInt(CONFIG_ALLOW_SCREEN_SHOTS, &value)) {
            g_bAllowScreenshots = value != 0;
        }
        if (ini.GetInt(CONFIG_DEBUG_SHADERS, &value)) {
            g_bDebugShaders = value != 0;
        }
        if (ini.GetInt(CONFIG_CREATE_FNT, &value)) {
            g_bCreateFNT = value != 0;
        }
        // In minutes.
        float timeInMenu = -1.0f;
        ini.GetFloat(CONFIG_TIME_IN_MENU, &timeInMenu);
        if (timeInMenu != -1.0f) {
            g_msInMenu = (int)(timeInMenu * 1000.0f * 60.0f);
        }
        // In percent.
        ini.GetFloat(CONFIG_ATTRACT_AUDIO_LEVEL, &g_attractAudioLevel);
        g_attractAudioLevel = g_attractAudioLevel * 0.01f;
        if (ini.GetInt(CONFIG_TERRAIN_SHADER, &value)) {
            g_bUseTerrainShader = value != 0;
        }
        if (ini.GetInt(CONFIG_KEYPAD_STATUS, &value)) {
            g_bKeypadExpanded = value != 0;
        } else {
            g_bKeypadExpanded = true;
        }
        ini.GetString(CONFIG_AUDIO_3D_DRIVER, &g_audio3DDriverName);
        SetAudio3DDriver(g_audio3DDriverName);
        ini.GetFloat(CONFIG_MASTER_VOLUME, &g_masterVolume);
        ini.GetFloat(CONFIG_MUSIC_VOLUME, &g_musicVolume);
        ini.GetFloat(CONFIG_SFX_VOLUME, &g_sfxVolume);
        ini.GetFloat(CONFIG_DANCE_VOLUME, &g_danceVolume);
        ini.GetInt(CONFIG_WATER_DETAIL, &g_waterDetail);
        ini.GetInt(CONFIG_WORLD_DETAIL, &g_worldDetail);
        ini.GetInt(CONFIG_OBJECT_DETAIL, &g_objectDetail);
        String name;
        if (ini.GetString(CONFIG_MY_NAME, &name)) {
            g_playerName.text = name.m_chars;
        }
        String remarks;
        if (ini.GetString(CONFIG_REMARKS, &remarks)) {
            ParseRemarkOptions(remarks.m_chars);
        }
        if (ini.GetInt(CONFIG_SHOW_MENU_BOX, &value)) {
            g_bShowMenuBox = value != 0;
        } else {
            g_bShowMenuBox = true;
        }
        if (ini.GetInt(CONFIG_DISPLAY_SHADOWS, &value)) {
            g_bEnableShadows = value != 0;
        } else {
            g_bEnableShadows = true;
        }
        if (ini.GetInt(CONFIG_TRILINEAR_FILTERING, &value)) {
            g_bTrilinearFiltering = value != 0;
        } else {
            g_bTrilinearFiltering = true;
        }
        SetTrilinearFiltering(g_bTrilinearFiltering != 0);
        if (ini.GetInt(CONFIG_DISABLE_SHADERS, &value)) {
            g_bDisableShaders = value != 0;
        } else {
            g_bDisableShadersActive = !AreShadersSupported();
        }
        if (ini.GetInt(CONFIG_ADVANCED_LIGHTING, &value)) {
            g_bEnableAdvLighting = value != 0;
        } else {
            g_bEnableAdvLighting = false;
        }
        ini.GetString(CONFIG_CUSTOM_SAIL, &g_customSailName);
        ini.GetString(CONFIG_CUSTOM_FLAG, &g_customFlagName);
        if (ini.GetInt(CONFIG_IS_SLOW_MACHINE, &value)) {
#ifdef PIRATES_MODERN
            // BenchmarkSystem sets the flag only when the device has no pixel shader 1.1 (it gives no timing verdict
            // here), and DXVK and Metal always have it; so a saved 1 is an older build's timing verdict. It is dropped
            // and the next save writes 0. The water and object detail it lowered stay as saved (Options).
            g_bIsSlowMachine = false;
#else
            g_bIsSlowMachine = value != 0;
#endif
        }
        if (ini.GetInt(CONFIG_SKIP_INTRO, &value)) {
            g_bSkipIntro = value != 0;
        }
        if (ini.GetInt(CONFIG_SKIP_MOVIE, &value)) {
            g_bSkipMovie = value != 0;
        }
#ifdef PIRATES_DC
        // Director's Cut: the ambient flocks default to rare instead of never (Config.ini still overrides): dolphins
        // 1 in 1500 sailing ticks, at most 2; parrots near the coast 1 in 2500, at most 3 (FINDINGS 18).
        g_maxDolphins = 2;
        g_dolphinFreq = 1500;
        g_dolphinsStartAt = 4;
        g_maxGulls = 3;
        g_gullFreq = 2500;
        g_gullsEndAt = 1;
#endif
        ini.GetInt(CONFIG_MAX_DOLPHINS, &g_maxDolphins);
        ini.GetInt(CONFIG_DOLPHIN_FREQ, &g_dolphinFreq);
        ini.GetInt(CONFIG_DOLPHINS_START_AT, &g_dolphinsStartAt);
        ini.GetInt(CONFIG_MAX_GULLS, &g_maxGulls);
        ini.GetInt(CONFIG_GULL_FREQ, &g_gullFreq);
        ini.GetInt(CONFIG_GULLS_END_AT, &g_gullsEndAt);
        if (ini.GetInt(CONFIG_CANUCK, &value)) {
            g_bCanadian = value != 0;
        }
#ifdef PIRATES_MODERN
        LoadModernOptions(&ini, path);
        LoadCheatOptions(&ini, path);
        LoadFixOptions(&ini, path);
        LoadChallengeOptions(&ini, path);
#ifdef PIRATES_PVP
        LoadPvpOptions(&ini, path);
#endif
#endif
#ifdef PIRATES_DC
        LoadDcOptions(&ini, path);
        if (IsDcEnabled(DC_Venice)) {
            g_nationCodes[NAT_Venice] = "ven";  // flags, pennants, liveries and crews of Pak9 (vanilla: "set")
        }
#endif
    }
    if (g_windowWidth == 0) {
        g_bRecreateConfigFile = true;
        g_windowWidth = DEFAULT_WINDOW_WIDTH;
        g_windowHeight = DEFAULT_WINDOW_HEIGHT;
#ifdef PIRATES_MODERN
        // Widescreen: the first run takes the desktop's size (the registered mode of the monitor the game runs on,
        // Config.ini's Monitor, whatever the display is at now); vanilla takes 800 x 600.
        GetDesktopSize(&g_windowWidth, &g_windowHeight);
#endif
    }
#ifdef PIRATES_MODERN
    // A size no back buffer can have (a hand edit, or a file written wrong: pirates64 #2 saw 930981460 x -2013197312):
    // the desktop's, as a first run, instead of failing to make the device. Vanilla passes it on.
    else if (g_windowWidth < MIN_WINDOW_WIDTH || g_windowHeight < MIN_WINDOW_HEIGHT ||
             g_windowWidth > MAX_BACK_BUFFER_SIZE || g_windowHeight > MAX_BACK_BUFFER_SIZE) {
        OutputMainRemarksF(RL_Warning, "Config: WindowWidth / WindowHeight %d x %d is not a usable size; using the "
                           "desktop's", g_windowWidth, g_windowHeight);
        g_windowWidth = DEFAULT_WINDOW_WIDTH;
        g_windowHeight = DEFAULT_WINDOW_HEIGHT;
        GetDesktopSize(&g_windowWidth, &g_windowHeight);
    }
#endif
#if defined(PIRATES_MACOS)
    // A windowed size larger than the monitor's work area (in pixels) cannot be a window the player chose: older
    // builds saved the borderless back buffer's size (the whole drawable times RenderScale) here. Back to the default.
    RECT work;
    if (SdlGetMonitorRects(GetGameMonitor(), NULL, &work)) {
        float density = SdlGetMonitorPixelDensity(GetGameMonitor());
        if ((float)g_windowWidth > (float)(work.right - work.left) * density ||
            (float)g_windowHeight > (float)(work.bottom - work.top) * density) {
            g_windowWidth = DEFAULT_WINDOW_WIDTH;
            g_windowHeight = DEFAULT_WINDOW_HEIGHT;
        }
    }
    s_windowedWidth = g_windowWidth;
    s_windowedHeight = g_windowHeight;
    if (g_windowMode == WMODE_Exclusive) {
        // Exclusive starts at the desktop's size in pixels, as borderless does: the saved size is the windowed one.
        int widths[1], heights[1];
        if (SdlGetMonitorModeSizes(GetGameMonitor(), widths, heights, 1) > 0) {
            g_windowWidth = widths[0];
            g_windowHeight = heights[0];
        }
    }
#endif
    g_frustumWindowWidth = g_windowWidth;
}

// Replaces the key's value, or adds the key.
__declspec(noinline) void WriteConfigString(IniFile* ini, const char* key, String value) {
    String existing;
    if (ini->GetString(key, &existing)) {
        ini->SetString(key, value.m_chars);
    } else {
        ini->PutString(key, value.m_chars);
    }
}

static inline void WriteConfigInt(IniFile* ini, const char* key, int value) {
    int existing;
    if (ini->GetInt(key, &existing)) {
        ini->SetInt(key, &value);
    } else {
        ini->PutInt(key, &value);
    }
}

static inline void WriteConfigBool(IniFile* ini, const char* key, bool value) {
    int intValue;
    if (ini->GetInt(key, &intValue)) {
        intValue = value;
        ini->SetInt(key, &intValue);
    } else {
        intValue = value;
        ini->PutInt(key, &intValue);
    }
}

static inline void WriteConfigFloat(IniFile* ini, const char* key, float value) {
    float existing;
    if (ini->GetFloat(key, &existing)) {
        ini->SetFloat(key, &value);
    } else {
        ini->PutFloat(key, &value);
    }
}

// Writes the settings the game changes (the options screens, the benchmark) into the file, keeping its other keys.
void WriteConfigFile(const char* fileName) {
    IniFile ini;
    String path;
#ifdef PIRATES_MODERN
    (void)fileName;
    path = s_configPath;
#else
    path = GetUserGameDirectory();
    path += fileName;
#endif
    if (ini.Load(path.m_chars)) {
#ifdef PIRATES_BUGFIX
        // A file without the group (hand-edited, or the macOS folder picker's, which wrote only [Modern] GameFolder)
        // gets it; SetGroup alone leaves no group and drops every setting below.
        ini.AddGroup(CONFIG_GROUP);
#else
        ini.SetGroup(CONFIG_GROUP);
#endif
    } else {
        ini.AddGroup(CONFIG_GROUP);
    }
    WriteConfigString(&ini, CONFIG_MY_NAME, g_playerName.text);
    WriteConfigFloat(&ini, CONFIG_GAMMA, g_gamma);
    WriteConfigBool(&ini, CONFIG_KEYPAD_STATUS, g_bKeypadExpanded != 0);
    WriteConfigBool(&ini, CONFIG_DISPLAY_SHADOWS, g_bEnableShadows != 0);
    WriteConfigBool(&ini, CONFIG_TRILINEAR_FILTERING, g_bTrilinearFiltering != 0);
    WriteConfigBool(&ini, CONFIG_DISABLE_SHADERS, g_bDisableShaders != 0);
    WriteConfigBool(&ini, CONFIG_ADVANCED_LIGHTING, g_bEnableAdvLighting != 0);
#if defined(PIRATES_MACOS)
    if (g_windowMode == WMODE_Windowed && !s_bBackBufferDerived) {
        s_windowedWidth = g_windowWidth;
        s_windowedHeight = g_windowHeight;
    }
    WriteConfigInt(&ini, CONFIG_WINDOW_WIDTH, s_windowedWidth);
    WriteConfigInt(&ini, CONFIG_WINDOW_HEIGHT, s_windowedHeight);
#else
    WriteConfigInt(&ini, CONFIG_WINDOW_WIDTH, g_windowWidth);
    WriteConfigInt(&ini, CONFIG_WINDOW_HEIGHT, g_windowHeight);
#endif
    WriteConfigInt(&ini, CONFIG_WATER_DETAIL, g_waterDetail);
    WriteConfigInt(&ini, CONFIG_WORLD_DETAIL, g_worldDetail);
    WriteConfigInt(&ini, CONFIG_OBJECT_DETAIL, g_objectDetail);
    WriteConfigString(&ini, CONFIG_AUDIO_3D_DRIVER, g_audioManager.m_3dDriverName);
    WriteConfigFloat(&ini, CONFIG_MASTER_VOLUME, g_masterVolume);
    WriteConfigFloat(&ini, CONFIG_MUSIC_VOLUME, g_musicVolume);
    WriteConfigFloat(&ini, CONFIG_SFX_VOLUME, g_sfxVolume);
    WriteConfigFloat(&ini, CONFIG_DANCE_VOLUME, g_danceVolume);
    WriteConfigString(&ini, CONFIG_CUSTOM_SAIL, g_customSailName);
    WriteConfigString(&ini, CONFIG_CUSTOM_FLAG, g_customFlagName);
    WriteConfigBool(&ini, CONFIG_IS_SLOW_MACHINE, g_bIsSlowMachine != 0);
#ifdef PIRATES_MODERN
    WriteModernOptions(&ini);
    WriteCheatOptions(&ini);
    WriteFixOptions(&ini);
    WriteChallengeOptions(&ini);
#ifdef PIRATES_PVP
    WritePvpOptions(&ini);
#endif
#endif
#ifdef PIRATES_DC
    WriteDcOptions(&ini);
#endif
    ini.Save(path.m_chars, false);
}

#ifdef PIRATES_MODERN
// Reads each gameplay fix's key. A file that lacks one gets the whole group written back with the current settings,
// so that every key shows in the file with its default the first time the game runs.
static void LoadFixOptions(IniFile* ini, const String& path) {
    bool missing = false;
    ini->AddGroup(s_fixGroup);
    for (int i = 0; i < FIX_COUNT; i++) {
        int value;
        if (ini->GetInt(s_fixOptions[i].key, &value)) {
            g_fixEnabled[i] = value != 0;
        } else {
            missing = true;
        }
    }
    if (missing) {
        WriteFixOptions(ini);
        ini->Save(path.m_chars, false);
    }
}

#ifdef PIRATES_DC
// Reads the [DirectorsCut] group as LoadFixOptions reads [Fixes]: a missing key writes the group back with defaults.
static void LoadDcOptions(IniFile* ini, const String& path) {
    bool missing = false;
    ini->AddGroup(s_dcGroup);
    for (int i = 0; i < DC_COUNT; i++) {
        int value;
        if (ini->GetInt(s_dcKeys[i], &value)) {
            g_dcEnabled[i] = value != 0;
        } else {
            missing = true;
        }
    }
    if (missing) {
        WriteDcOptions(ini);
        ini->Save(path.m_chars, false);
    }
}

static void WriteDcOptions(IniFile* ini) {
    ini->AddGroup(s_dcGroup);
    for (int i = 0; i < DC_COUNT; i++) {
        WriteConfigBool(ini, s_dcKeys[i], g_dcEnabled[i]);
    }
}
#endif

static void WriteFixOptions(IniFile* ini) {
    ini->AddGroup(s_fixGroup);
    for (int i = 0; i < FIX_COUNT; i++) {
        WriteConfigBool(ini, s_fixOptions[i].key, g_fixEnabled[i]);
    }
}

// Reads the [Challenge] group, as LoadFixOptions reads [Fixes]. AgingRate is a percent of the original's rate, 0 to
// 100.
static void LoadChallengeOptions(IniFile* ini, const String& path) {
    bool missing = false;
    int value;
    ini->AddGroup(s_challengeGroup);
    if (ini->GetInt(CONFIG_AGING_RATE, &value)) {
        g_agingPercent = value < AGING_PERCENT_NONE ? AGING_PERCENT_NONE
                         : value > AGING_PERCENT_DEFAULT ? AGING_PERCENT_DEFAULT : value;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_TENACIOUS_TOP_PIRATES, &value)) {
        g_bTenaciousTopPirates = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_CREW_HAPPINESS, &value)) {
        g_bReformedCrewHappiness = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_INDIAN_RELATIONS, &value)) {
        g_bIndianRelations = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_JESUIT_RELATIONS, &value)) {
        g_bJesuitRelations = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_PIRATE_HAVEN_RELATIONS, &value)) {
        g_bPirateHavenRelations = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_DISGUISES_ON_FOOT, &value)) {
        g_bDisguisesOnFoot = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_SHOT_SPEED, &value)) {
        // One of the steps: a value between them goes to the step below.
        g_shotSpeedMultiplier = value >= SHOT_SPEED_FASTEST ? SHOT_SPEED_FASTEST
                                : value >= SHOT_SPEED_FASTER ? SHOT_SPEED_FASTER
                                : value >= SHOT_SPEED_FAST   ? SHOT_SPEED_FAST
                                                             : SHOT_SPEED_ORIGINAL;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_IRON_MAN, &value)) {
        g_bIronManNewCareers = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_PROMOTION_DIFFICULTY, &value)) {
        // One of the steps, as ShotSpeed.
        g_promotionDifficulty = value >= PROMOTION_DIFFICULTY_HARDEST ? PROMOTION_DIFFICULTY_HARDEST
                                : value >= PROMOTION_DIFFICULTY_HARDER ? PROMOTION_DIFFICULTY_HARDER
                                : value >= PROMOTION_DIFFICULTY_HARD   ? PROMOTION_DIFFICULTY_HARD
                                                                       : PROMOTION_DIFFICULTY_ORIGINAL;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_RESET_FAVOR_ON_PROMOTION, &value)) {
        g_bResetFavorOnPromotion = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_NO_GOVERNOR_DISCOUNT, &value)) {
        g_bNoGovernorDiscount = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_ATTACK_MAKES_WANTED, &value)) {
        g_bAttackMakesWanted = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_ATTACK_COSTS_RANK, &value)) {
        g_attackRankCost = value <= ATTACK_RANK_OFF     ? ATTACK_RANK_OFF
                           : value >= ATTACK_RANK_EVERY ? ATTACK_RANK_EVERY
                                                        : value;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_ENDLESS_WARS, &value)) {
        g_bEndlessWars = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_ENEMY_MERCHANTS_REFUSE, &value)) {
        g_bEnemyMerchantsRefuse = value != 0;
    } else {
        missing = true;
    }
    if (missing) {
        WriteChallengeOptions(ini);
        ini->Save(path.m_chars, false);
    }
}

static void WriteChallengeOptions(IniFile* ini) {
    ini->AddGroup(s_challengeGroup);
    WriteConfigInt(ini, CONFIG_AGING_RATE, g_agingPercent);
    WriteConfigBool(ini, CONFIG_TENACIOUS_TOP_PIRATES, g_bTenaciousTopPirates);
    WriteConfigBool(ini, CONFIG_CREW_HAPPINESS, g_bReformedCrewHappiness);
    WriteConfigBool(ini, CONFIG_INDIAN_RELATIONS, g_bIndianRelations);
    WriteConfigBool(ini, CONFIG_JESUIT_RELATIONS, g_bJesuitRelations);
    WriteConfigBool(ini, CONFIG_PIRATE_HAVEN_RELATIONS, g_bPirateHavenRelations);
    WriteConfigBool(ini, CONFIG_DISGUISES_ON_FOOT, g_bDisguisesOnFoot);
    WriteConfigInt(ini, CONFIG_SHOT_SPEED, g_shotSpeedMultiplier);
    WriteConfigBool(ini, CONFIG_IRON_MAN, g_bIronManNewCareers);
    WriteConfigInt(ini, CONFIG_PROMOTION_DIFFICULTY, g_promotionDifficulty);
    WriteConfigBool(ini, CONFIG_RESET_FAVOR_ON_PROMOTION, g_bResetFavorOnPromotion);
    WriteConfigBool(ini, CONFIG_NO_GOVERNOR_DISCOUNT, g_bNoGovernorDiscount);
    WriteConfigBool(ini, CONFIG_ATTACK_MAKES_WANTED, g_bAttackMakesWanted);
    WriteConfigInt(ini, CONFIG_ATTACK_COSTS_RANK, g_attackRankCost);
    WriteConfigBool(ini, CONFIG_ENDLESS_WARS, g_bEndlessWars);
    WriteConfigBool(ini, CONFIG_ENEMY_MERCHANTS_REFUSE, g_bEnemyMerchantsRefuse);
}

#ifdef PIRATES_PVP
// Reads the [PvP] group: the session rules' defaults (menu/PvpMenu.h's globals). A file that lacks a key gets the
// group written back with the current settings, as LoadChallengeOptions does. The guest never adopts the host's
// rules into these (menu/PvpMenu.cpp's Pvp_GetRules), so the group stays this machine's own.
static void LoadPvpOptions(IniFile* ini, const String& path) {
    bool missing = false;
    int value;
    ini->AddGroup(s_pvpGroup);
    if (ini->GetInt(CONFIG_PVP_ENABLED, &value)) {
        g_bPvpEnabled = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_PVP_SHIP_LOSS, &value)) {
        g_bPvpShipLoss = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_PVP_VICTOR_GOLD, &value)) {
        g_pvpVictorGoldAmount = value < 0 ? 0 : value > PVP_VICTOR_GOLD_MAX ? PVP_VICTOR_GOLD_MAX : value;
    } else {
        missing = true;
    }
    if (missing) {
        WritePvpOptions(ini);
        ini->Save(path.m_chars, false);
    }
}

static void WritePvpOptions(IniFile* ini) {
    ini->AddGroup(s_pvpGroup);
    WriteConfigBool(ini, CONFIG_PVP_ENABLED, g_bPvpEnabled);
    WriteConfigBool(ini, CONFIG_PVP_SHIP_LOSS, g_bPvpShipLoss);
    WriteConfigInt(ini, CONFIG_PVP_VICTOR_GOLD, g_pvpVictorGoldAmount);
}
#endif

// Reads the [Modern] group: the keys the original does not have. Without WindowMode, a file from the original keeps
// its choice: FullScreen = 0 stays windowed, and full screen becomes borderless. A file that lacks a display key gets
// the group written back, as LoadFixOptions does.
static void LoadModernOptions(IniFile* ini, const String& path) {
    bool missing = false;
    int value;
    ini->AddGroup(s_modernGroup);
    ini->GetInt(CONFIG_REGISTER_SAVE_FILES, &s_registerSaveFiles);
    ini->GetInt(CONFIG_CREATE_SHORTCUTS, &s_createShortcuts);
    if (ini->GetInt(CONFIG_WINDOW_MODE, &value) && value >= WMODE_Windowed && value < WMODE_COUNT) {
        g_windowMode = (eWindowMode)value;
    } else {
        g_windowMode = g_bFullscreen ? WMODE_Borderless : WMODE_Windowed;
        missing = true;
    }
    g_windowModeSetting = g_windowMode;
    g_bFullscreen = g_windowMode != WMODE_Windowed;
    if (ini->GetInt(CONFIG_CLIP_CURSOR, &value)) {
        g_bClipCursor = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_CONTROL_SCHEME, &value)) {
        if (value >= 0 && value < CTRL_SCHEME_COUNT) {
            g_controlScheme = value;
        }
    } else {
        missing = true;
    }
    // A monitor that is not there (unplugged) is the primary for this run (GetGameMonitor); the setting is kept.
    if (ini->GetInt(CONFIG_MONITOR, &value)) {
        g_monitor = value > 0 ? value : 0;
    } else {
        missing = true;
    }
    g_monitorSetting = g_monitor;
    if (ini->GetInt(CONFIG_HUD_ANCHOR, &value)) {
        g_bHudAnchor = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_SCENE_FADES, &value)) {
        g_bSceneFades = value != 0;
    } else {
        missing = true;
    }
    // Applied once the renderer is made (InitEngine).
    if (ini->GetInt(CONFIG_TEXTURE_FILTERING, &value)) {
        g_textureFiltering = ToTextureFiltering(value);
    } else {
        g_textureFiltering = TEXFILTER_Anisotropic16;
        missing = true;
    }
    g_bTrilinearFiltering = g_textureFiltering != TEXFILTER_Bilinear;
    // Applied when the renderer is made (render/Renderer's CreateRenderer), as are the next two.
    if (ini->GetInt(CONFIG_ANTIALIASING, &value)) {
        g_antialiasing = ToAntialiasing(value);
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_SUPERSAMPLING, &value)) {
        g_bSupersampling = value != 0;
    } else {
        missing = true;
    }
    ApplySupersampling();
    if (ini->GetInt(CONFIG_VSYNC, &value)) {
        g_bVsync = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_FRAME_RATE_LIMIT, &value)) {
        g_frameRateLimit = ToFrameRateLimit(value);
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_FIELD_OF_VIEW, &value)) {
        g_fieldOfView = ToFieldOfView(value);
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_SHIP_HAIL_TIME, &value)) {
        g_shipHailPercent = value < SHIP_HAIL_PERCENT_DEFAULT ? SHIP_HAIL_PERCENT_DEFAULT
                            : value > SHIP_HAIL_PERCENT_MAX ? SHIP_HAIL_PERCENT_MAX : value;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_GAMEPAD, &value)) {
        g_bGamepadEnabled = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_VIBRATION, &value)) {
        g_bGamepadVibration = value != 0;
    } else {
        missing = true;
    }
    // The shape first: the dead zone's default follows it. A file from before the shape existed always holds the
    // axial default (it was written whether set or not), which is not a choice of the player's: it gets the new
    // shape's default. Such a file with another value keeps it.
    bool hasDeadZoneShape = ini->GetInt(CONFIG_GAMEPAD_DEAD_ZONE_SHAPE, &value);
    if (hasDeadZoneShape) {
        g_gamepadDeadZoneShape = value == GAMEPAD_DEAD_ZONE_AXIAL ? GAMEPAD_DEAD_ZONE_AXIAL : GAMEPAD_DEAD_ZONE_RADIAL;
    } else {
        missing = true;
    }
    float deadZone;
    if (!ini->GetFloat(CONFIG_GAMEPAD_DEAD_ZONE, &deadZone)) {
        SetGamepadDeadZone(GetGamepadDeadZoneDefault(g_gamepadDeadZoneShape));
        missing = true;
    } else if (!hasDeadZoneShape && deadZone > GAMEPAD_DEAD_ZONE_AXIAL_DEFAULT - s_deadZoneMatch
               && deadZone < GAMEPAD_DEAD_ZONE_AXIAL_DEFAULT + s_deadZoneMatch) {
        SetGamepadDeadZone(GetGamepadDeadZoneDefault(g_gamepadDeadZoneShape));
    } else {
        SetGamepadDeadZone(deadZone);
    }
    if (ini->GetInt(CONFIG_VIBRATION_STRENGTH, &value)) {
        g_gamepadRumbleStrength = value < 0 ? 0 : value > GAMEPAD_RUMBLE_STRENGTH_MAX ? GAMEPAD_RUMBLE_STRENGTH_MAX
                                                                                       : value;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_GAMEPAD_NINTENDO_LAYOUT, &value)) {
        g_gamepadNintendoLayout = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_DUEL_CHORD_TIME, &value)) {
        g_duelChordMs = value < 0 ? 0 : value > DUEL_CHORD_MS_MAX ? DUEL_CHORD_MS_MAX : value;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_STEAM_PRESENCE, &value)) {
        g_bSteamPresence = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_DANCE_AUDIO_OFFSET, &value)) {
        g_danceAudioOffsetMs = value < DANCE_AUDIO_OFFSET_MIN   ? DANCE_AUDIO_OFFSET_MIN
                               : value > DANCE_AUDIO_OFFSET_MAX ? DANCE_AUDIO_OFFSET_MAX
                                                                : value;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_DANCE_LENIENCY, &value)) {
        g_danceLeniency = value < DANCE_LENIENCY_OFF ? DANCE_LENIENCY_OFF
                          : value > DANCE_LENIENCY_MAX ? DANCE_LENIENCY_MAX : value;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_DUEL_LENIENCY, &value)) {
        g_duelLeniency = value < DUEL_LENIENCY_OFF ? DUEL_LENIENCY_OFF
                         : value > DUEL_LENIENCY_MAX ? DUEL_LENIENCY_MAX : value;
    } else {
        missing = true;
    }
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    if (ini->GetInt(CONFIG_STEAM_KEYBOARD, &value)) {
        g_bSteamKeyboard = value != 0;
    } else {
        missing = true;
    }
    if (ini->GetInt(CONFIG_HEADPHONE_AUDIO, &value)) {
        if (value >= 0 && value < HEADPHONE_AUDIO_COUNT) {
            g_headphoneAudio = value;
        }
    } else {
        missing = true;
    }
#endif
#if defined(PIRATES_MACOS)
    float scale;
    if (ini->GetFloat(CONFIG_RENDER_SCALE, &scale)) {
        g_renderScale = scale < 0.25f ? 0.25f : scale > 1.0f ? 1.0f : scale;
    } else {
        missing = true;
    }
#endif
    if (missing) {
        WriteModernOptions(ini);
        ini->Save(path.m_chars, false);
    }
}

// FullScreen, in the user settings where the original reads it, then the [Modern] group.
static void WriteModernOptions(IniFile* ini) {
    ini->SetGroup(CONFIG_GROUP);
    WriteConfigBool(ini, CONFIG_FULL_SCREEN, g_windowModeSetting != WMODE_Windowed);
    WriteConfigBool(ini, CONFIG_TRILINEAR_FILTERING, g_bTrilinearFiltering != 0);
    ini->AddGroup(s_modernGroup);
    WriteConfigInt(ini, CONFIG_WINDOW_MODE, g_windowModeSetting);
    WriteConfigBool(ini, CONFIG_CLIP_CURSOR, g_bClipCursor);
    WriteConfigInt(ini, CONFIG_REGISTER_SAVE_FILES, s_registerSaveFiles);
    WriteConfigInt(ini, CONFIG_CREATE_SHORTCUTS, s_createShortcuts);
    WriteConfigInt(ini, CONFIG_CONTROL_SCHEME, g_controlScheme);
    WriteConfigInt(ini, CONFIG_MONITOR, g_monitorSetting);
    WriteConfigBool(ini, CONFIG_HUD_ANCHOR, g_bHudAnchor);
    WriteConfigBool(ini, CONFIG_SCENE_FADES, g_bSceneFades);
    WriteConfigInt(ini, CONFIG_TEXTURE_FILTERING, g_textureFiltering);
    WriteConfigInt(ini, CONFIG_ANTIALIASING, g_antialiasing);
    WriteConfigBool(ini, CONFIG_SUPERSAMPLING, g_bSupersampling);
    WriteConfigBool(ini, CONFIG_VSYNC, g_bVsync);
    WriteConfigInt(ini, CONFIG_FRAME_RATE_LIMIT, g_frameRateLimit);
    WriteConfigInt(ini, CONFIG_FIELD_OF_VIEW, g_fieldOfView);
    WriteConfigInt(ini, CONFIG_SHIP_HAIL_TIME, g_shipHailPercent);
    WriteConfigBool(ini, CONFIG_GAMEPAD, g_bGamepadEnabled);
    WriteConfigBool(ini, CONFIG_VIBRATION, g_bGamepadVibration);
    WriteConfigInt(ini, CONFIG_VIBRATION_STRENGTH, g_gamepadRumbleStrength);
    WriteConfigInt(ini, CONFIG_GAMEPAD_DEAD_ZONE_SHAPE, g_gamepadDeadZoneShape);
    WriteConfigFloat(ini, CONFIG_GAMEPAD_DEAD_ZONE, GetGamepadDeadZone());
    WriteConfigInt(ini, CONFIG_GAMEPAD_NINTENDO_LAYOUT, g_gamepadNintendoLayout);
    WriteConfigInt(ini, CONFIG_DUEL_CHORD_TIME, g_duelChordMs);
    WriteConfigBool(ini, CONFIG_STEAM_PRESENCE, g_bSteamPresence);
    WriteConfigInt(ini, CONFIG_DANCE_AUDIO_OFFSET, g_danceAudioOffsetMs);
    WriteConfigInt(ini, CONFIG_DANCE_LENIENCY, g_danceLeniency);
    WriteConfigInt(ini, CONFIG_DUEL_LENIENCY, g_duelLeniency);
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    WriteConfigBool(ini, CONFIG_STEAM_KEYBOARD, g_bSteamKeyboard);
    WriteConfigInt(ini, CONFIG_HEADPHONE_AUDIO, g_headphoneAudio);
#endif
#if defined(PIRATES_MACOS)
    WriteConfigFloat(ini, CONFIG_RENDER_SCALE, g_renderScale);
#endif
}

// Reads the [Cheats] group; a file without it gets it written back, as LoadFixOptions does.
static void LoadCheatOptions(IniFile* ini, const String& path) {
    int value;
    ini->AddGroup(s_cheatGroup);
    if (ini->GetInt(CONFIG_CHEATS_ENABLED, &value)) {
        g_bCheatsEnabled = value != 0;
    } else {
        WriteCheatOptions(ini);
        ini->Save(path.m_chars, false);
    }
}

static void WriteCheatOptions(IniFile* ini) {
    ini->AddGroup(s_cheatGroup);
    WriteConfigBool(ini, CONFIG_CHEATS_ENABLED, g_bCheatsEnabled);
}
#endif

// ---- Start-up and shut-down

// Measures how late the thread's 10 ms sleeps wake: a debugging aid, started when Config.ini sets "WatchDog" (the
// thread's priority).
DWORD WINAPI WatchdogThreadFunc(LPVOID context) {
    while (!g_bQuitting) {
        if ((g_bWatchdogInitialized & 1) == 0) {
            g_bWatchdogInitialized |= 1;
            g_lastWatchdogTime = timeGetTime();
        }
        DWORD now = timeGetTime();
        DWORD elapsed = now - g_lastWatchdogTime;
        if (elapsed > WATCHDOG_LATE_MS) {
            g_watchdogLateMsTotal += elapsed - WATCHDOG_PERIOD_MS;
            OutputMainRemarksF(RL_Detail, "thread: %d", elapsed);
            if (g_watchdogWarningIndex < WATCHDOG_WARNING_CAPACITY) {
                g_recentWatchdogWarnings[g_watchdogWarningIndex] = elapsed;
                g_watchdogWarningIndex++;
            }
        }
        g_nWatchdogChecks++;
        g_lastWatchdogTime = now;
        Sleep(WATCHDOG_PERIOD_MS);
    }
    return s_watchdogExitCode;
}

// The animated wait cursor, from a loose file (LoadCursorFromFile cannot read the archives); Windows 95 / 98 get a
// simpler one.
void LoadWaitCursor() {
    OSVERSIONINFOA version;
    memset(&version, 0, sizeof(version));
    String path;
    version.dwOSVersionInfoSize = sizeof(version);
    GetVersionExA(&version);
    const char* name;
    if (version.dwPlatformId == VER_PLATFORM_WIN32_WINDOWS && version.dwMajorVersion <= 4) {
        name = "wait_lowend.ani";
    } else {
        name = "Wait.ani";
    }
    path = name;
    AssetEntry* entry = FindAsset(path.m_chars, NULL);
    if (entry != NULL) {
        String* folder = entry->container;
        if (folder == NULL || folder->m_chars[folder->Length() - 1] == '\\') {
            if (folder == NULL) {
                folder = &g_emptyString;
            }
            path = folder->m_chars + entry->name;
        }
    }
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    // The animated wait cursor is a Windows .ani file: the system's own wait cursor is used (InitEngine).
    g_hWaitCursor = NULL;
#else
    g_hWaitCursor = LoadCursorFromFileA(path.m_chars);
#endif
}

bool InitEngine(HWND hWnd, int width, int height, bool fullscreen, bool lockableBackBuffer) {
    g_bDisableShadersActive = g_bDisableShaders;
    if (g_watchdogPriority != 0) {
        HANDLE thread = CreateThread(NULL, 0, WatchdogThreadFunc, NULL, 0, NULL);
        SetThreadPriority(thread, g_watchdogPriority);
        CloseHandle(thread);
    }
    int error = CreateRenderer(NULL, fullscreen, hWnd, width, height, lockableBackBuffer);
    ShutdownAssetIndexes();
    g_pBaseAssetIndex = new AssetIndex("Assets", NULL, NULL, NULL, NULL);
    LoadWaitCursor();
    HCURSOR waitCursor = g_hWaitCursor;
    if (waitCursor == NULL) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        waitCursor = SdlLoadCursor(IDC_WAIT);
#else
        waitCursor = LoadCursorA(NULL, IDC_WAIT);
#endif
    }
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    HCURSOR previousCursor = SdlGetCursor();
    SdlSetCursor(waitCursor);
#else
    HCURSOR previousCursor = GetCursor();
    SetCursor(waitCursor);
#endif
    bool textLoaded;
#ifdef PIRATES_DC
    // Director's Cut: Txtv.INI (Pak9) is Text.INI with the Venetian names, the Carrack, the Galleass and the
    // Boarding Platform.
    textLoaded = ((IsDcEnabled(DC_Venice) || IsDcEnabled(DC_BoardingPlatform) || IsDcEnabled(DC_Carrack) ||
                   IsDcEnabled(DC_Galleass))
                  && g_textFormatter.LoadTokens("Txtv.INI"))
                 || g_textFormatter.LoadTokens("Text.INI");
#else
    textLoaded = g_textFormatter.LoadTokens("Text.INI");
#endif
    if (textLoaded) {
        g_textFormatter.m_output = g_strBuffer;
        g_textFormatter.m_outputSize = sizeof(g_strBuffer);
        g_textFormatter.m_tokenPrefix = '@';
        g_textFormatter.SelectDefaultLanguage(true);
    }
    if (error != 0) {
        DWORD directXVersion;
        GetDirectXVersion(&directXVersion);
        if (directXVersion < DIRECTX_VERSION_9_0C) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
            SdlMessageBox(
                        g_textFormatter.SetText("Pirates! requires DirectX 9.0c.  Please Install and try again."), NULL,
                        MB_OK);
#else
            MessageBoxA(g_app.m_hWnd,
                        g_textFormatter.SetText("Pirates! requires DirectX 9.0c.  Please Install and try again."), NULL,
                        MB_OK);
#endif
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
            SdlSetCursor(previousCursor);
#else
            SetCursor(previousCursor);
#endif
            return false;
        }
        {
            String caption;
            String text;
            g_textFormatter.SetText("Initialization Error");
            caption = g_strBuffer;
#ifdef PIRATES_MODERN
            // Direct3D 9 is DXVK (d3d9x64.dll beside the exe), which needs Vulkan; there is no fallback to Windows' own.
            // The size comes first: DXVK also fails on a size the display cannot take, with Vulkan working.
            // Formatted here, not by g_textFormatter: the config's path is the player's and may hold its '@' tokens.
            text.Format("Unable to initialize DirectX at %d x %d.\n\nIf that size is wrong for your screen, change "
                        "WindowWidth and WindowHeight in\n%s\n(or delete that file to start from your desktop's "
                        "size) and try again.\n\nOtherwise: this version draws through DXVK (d3d9x64.dll), which "
                        "needs a graphics card and driver with Vulkan 1.4 support. Update the graphics driver and "
                        "try again.",
                        width, height, s_configPath.m_chars);
#else
            g_textFormatter.SetText(
                "Unable to initialize DirectX.\n\nView the readme file for possible solutions to this error.");
            text = g_strBuffer;
#endif
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
            SdlMessageBox(text.m_chars, caption.m_chars, MB_OK);
#else
            MessageBoxA(hWnd, text.m_chars, caption.m_chars, MB_OK);
#endif
            ShutdownAssetIndexes();
            DestroyRenderer();
        }
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        SdlSetCursor(previousCursor);
#else
        SetCursor(previousCursor);
#endif
        return false;
    }
    SetGamma(g_gamma);
#ifdef PIRATES_MODERN
    // The renderer's creation filled the filter table over what LoadConfigFile set (the original's Trilinear Filtering
    // switch never took effect for that reason).
    SetTextureFiltering(g_textureFiltering);
#endif
    g_screenStack[g_screenDepth] = g_screenId;
    g_screenDepth++;
    if (g_bEnableSound && !g_audioManager.Init()) {
        g_bEnableSound = false;
    }
    if (DoesPathExist("custom")) {
        MountAssetIndex("custom", NULL);
    }
    if (DoesPathExist((GetUserGameDirectory() + "custom").m_chars)) {
        MountAssetIndex((GetUserGameDirectory() + "custom").m_chars, NULL);
    }
    OutputMainRemarksF(RL_Info, "FPU is %s precision", (_control87(0, 0) & _MCW_PC) == _PC_24 ? "SINGLE" : "DOUBLE");
    LoadShaderLibrary("assets/shaders/lib", "assets/shaders/fx/", "NiD3DXEffectShaderLib.nl9");
    LoadShaderLibrary("assets/shaders/lib", "assets/shaders/fx/", "NSBShaderLib.nl9");
    NiShaderFactory::SetShaderProgramFileDirectory("assets/shaders/fx/DX9");
    g_spRenderer->SetBackgroundColor(NiColor(94 / 255.0f, 164 / 255.0f, 226 / 255.0f));
    g_pScreenFlash = new ScreenFlash;

    g_spSceneRoot = new NiNode;
    g_spSetRoot = new NiNode;
    g_spBattleModelParent = new NiNode;
    g_spWaterRoot = new NiNode;
    g_spModelRoot = new NiNode;
    g_spCutsceneRoot = new NiNode;
    g_spActorRoot = new NiNode;
    g_spWorldTextRoot = new NiNode;
    g_spInterfaceRoot = new NiNode;
    g_spBackdropRoot = new NiNode;
    g_spLowDetailModelRoot = new NiNode;
    g_spSceneRoot->AttachChild(g_spSetRoot, true);
    g_spSceneRoot->AttachChild(g_spBattleModelParent, true);
    g_spSceneRoot->AttachChild(g_spModelRoot, true);
    g_spSceneRoot->AttachChild(g_spCutsceneRoot, true);
    g_spSceneRoot->AttachChild(g_spWaterRoot, true);
    g_spSceneRoot->AttachChild(g_spActorRoot, true);
    g_spSceneRoot->AttachChild(g_spWorldTextRoot, true);
    g_spSceneRoot->AttachChild(g_spBackdropRoot, true);
    g_spInterfaceRoot->AttachChild(new NiNode, true);

    g_spCamera = new GameCamera(s_defaultFieldOfView);
    g_spCamera->SetScene(g_spSceneRoot);
    g_spCamera->SetRenderer(g_spRenderer);
    g_spCamera->SetTranslate(NiPoint3(10000.0f, 10000.0f, 3000.0f));
    NiMatrix3 turn;
    turn.MakeYRotation(s_cameraTurnRadians);
    g_spCamera->SetRotate(g_spCamera->GetRotate() * turn);
    turn.MakeZRotation(s_cameraTurnRadians);
    g_spCamera->SetRotate(g_spCamera->GetRotate() * turn);
    g_spMainCamera = g_spCamera;
#ifdef PIRATES_MODERN
    // Widescreen: the world camera at the screen's aspect; vanilla's constructor leaves it at 4:3.
    SetCameraFov(g_spCamera, s_defaultFieldOfView, GetScreenAspect());
#endif

    NiFogPropertyPtr spFog = new NiFogProperty;
    spFog->SetFogColor(NiColor(93 / 255.0f, 163 / 255.0f, 225 / 255.0f));
    spFog->SetFog(true);
    spFog->SetFogFunction(NiFogProperty::FOG_Z_LINEAR);
    spFog->SetDepth(0.99f);
    g_spSceneRoot->AttachProperty(spFog);
    CreateSceneLights();

    // The interface is a plane g_interfaceCameraDistance in front of its camera, as wide as the field of view; how
    // much of its height shows follows the window's shape.
#ifdef PIRATES_MODERN
    // Widescreen: on a wider screen the plane is fitted to the height and centred (pillarboxed); vanilla fits it to
    // the width, which cuts off the HUD's top and bottom rows. The same at 4:3 and narrower.
    float halfWidth;
    float halfHeight;
    GetInterfaceFrustum(&halfWidth, &halfHeight);
#else
    float halfWidth = ((float)g_windowWidth / (float)g_frustumWindowWidth) * 0.5f;
    float halfHeight = ((float)g_windowHeight / (float)g_frustumWindowWidth) * 0.5f;
#endif
    g_spInterfaceCamera = new GameCamera(s_defaultFieldOfView);
    g_spInterfaceCamera->SetScene(g_spInterfaceRoot);
    g_spInterfaceCamera->SetRenderer(g_spRenderer);
    g_spInterfaceCamera->SetRotate(NiMatrix3(NiPoint3::UNIT_Y, NiPoint3::UNIT_Z, NiPoint3::UNIT_X));
    float distance = (float)g_interfaceCameraDistance;
    g_spInterfaceCamera->SetViewFrustum(
        NiFrustum(-halfWidth, halfWidth, halfHeight, -halfHeight, distance * 0.9f, distance * 1.5f, false));
    g_spInterfaceCamera->SetTranslate(NiPoint3(0.0f, (float)-g_interfaceCameraDistance, 0.0f));
    g_spInterfaceCamera->Update(0.0f, true);

    g_pShadowManager = new FShadowManager(g_spCamera, NiColorA(0.05f, 0.0f, 0.05f, 0.5f));
    g_pTrailList = new TrailList;
    if (g_bCreateFNT) {
        CreateFontFiles();
    }
    FFont* defaultFont = new FFont;
    g_pDefaultFont = defaultFont;
    defaultFont->Load("NewFontWithButtons_150.fnt");
    defaultFont->CreateGeometryGroup();
    g_pCurrentFont = g_pDefaultFont;
    g_pWorldTextFont = g_pDefaultFont;
    g_spSceneRoot->Update(0.0f, true);
    g_spSceneRoot->UpdateEffects();
    g_spSceneRoot->UpdateProperties();
    AnimateCamera(g_spCamera, 0.0f);

    g_shaderChoices = new ShaderChoice*[SHADER_CHOICE_COUNT];
    g_shaderChoices[SHADER_CHOICE_SAIL] = new SailShaderChoice;
    g_shaderChoices[SHADER_CHOICE_OCEAN_WATER] = new OceanWaterShaderChoice;
    g_shaderChoices[SHADER_CHOICE_SHIP_HULL] = new ShipHullShaderChoice;
    g_shaderChoices[SHADER_CHOICE_ENVIRONMENT_MAP] = new EnvironmentMapShaderChoice;
    LoadWakeSettings("Wake.ini");
    spFog = NULL;
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    SdlSetCursor(previousCursor);
#else
    SetCursor(previousCursor);
#endif
    return true;
}

void ShutdownEngine() {
#ifdef PIRATES_PVP
    Net_SessionShutdown();  // tell the peer the session is over before the engine goes
#endif
    g_pBackgroundStream->BackgroundLoadFinish();
    if (g_pScreenFlash != NULL) {
        delete g_pScreenFlash;
        g_pScreenFlash = NULL;
    }
    // The first pass marks every text unused, the second deletes them all.
    PurgeTextCache();
    PurgeTextCache();
    ReleaseSceneModels();
#ifdef PIRATES_MODERN
    // The frame held for a scene fade's capture, before the engine goes: its statics outlive the engine.
    ReleaseLastFrame();
#endif
    g_spSetRoot = NULL;
    g_spBattleModelParent = NULL;
    g_spModelRoot = NULL;
    g_spWaterRoot = NULL;
    g_spCutsceneRoot = NULL;
    g_spActorRoot = NULL;
    g_spWorldTextRoot = NULL;
    g_spInterfaceRoot = NULL;
    g_spSceneRoot = NULL;
    g_spBackdropRoot = NULL;
    g_spMainCamera = NULL;
    g_spCamera = NULL;
    g_spInterfaceCamera = NULL;
    g_spLowDetailModelRoot = NULL;
    FFont* defaultFont = g_pDefaultFont;
    if (defaultFont != NULL) {
        delete defaultFont;
    }
    if (g_pShadowManager != NULL) {
        delete g_pShadowManager;
    }
    if (g_pTrailList != NULL) {
        delete g_pTrailList;
        g_pTrailList = NULL;
    }
    if (g_pAdvancedLighting != NULL) {
        delete g_pAdvancedLighting;
        g_pAdvancedLighting = NULL;
    }
    ShutdownWakes();
    for (int i = 0; i < SHADER_CHOICE_COUNT; i++) {
        delete g_shaderChoices[i];
    }
    if (g_shaderChoices != NULL) {
        delete[] g_shaderChoices;
        g_shaderChoices = NULL;
    }
    if (g_bEnableSound) {
        g_audioManager.Shutdown();
    }
    g_textFormatter.Reset();
    ShutdownAssetIndexes();
#ifdef PIRATES_MODERN
    CloseGamepads();
    StopSteamPresence();
#endif
    DestroyRenderer();
}

#ifdef PIRATES_MODERN
static bool s_bFittingWindow;  // FitWindowToResolution is sizing the window: its WM_SIZE is not the player's
static bool s_bInSizeMove;     // the player is dragging the window's border or caption

// A window's client area becomes the resolution (the options page's choice), keeping the window where it is; a
// maximised window is restored first.
static void FitWindowToResolution(int width, int height) {
    HWND hWnd = g_app.m_hWnd;
    RECT client;
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    SdlGetClientRect(&client);
#else
    GetClientRect(hWnd, &client);
#endif
    if (client.right == width && client.bottom == height) {
        return;
    }
    s_bFittingWindow = true;
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    if (SdlIsMaximized()) {
        SdlShowWindow(SW_RESTORE);
#else
    if (IsZoomed(hWnd)) {
        ShowWindow(hWnd, SW_RESTORE);
#endif
    }
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    SdlPlaceWindow(0, 0, width, height, false, true);
#else
    SIZE frame;
    GetFrameForClient(hWnd, g_app.m_windowStyle, g_app.m_windowExStyle, width, height, &frame);
    SetWindowPos(hWnd, NULL, 0, 0, frame.cx, frame.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
#endif
    s_bFittingWindow = false;
}

// The player resized the window (a drag of its border has ended, or it was maximised, restored or snapped): the back
// buffer, the cameras and the interface take the client area's size, as an options-page resolution change does, and
// it is saved as the resolution. During a drag the old back buffer is stretched to the window. The game does not run
// during a drag: Windows' modal sizing loop holds the thread.
static void OnWindowResized(HWND hWnd) {
    if (g_windowMode != WMODE_Windowed || s_bFittingWindow || s_bInSizeMove || g_spRenderer == NULL ||
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        // A scripted run's window is hidden, and on Android its client rect is the screen's whatever size the config
        // asked for: taking it as the resolution clobbers the config on every headless run (measured: a 640x480
        // config came out 2000x1092, the window's size mid-resize).
        g_bHeadlessTest ||
        SdlIsMinimized()) {
#else
        IsIconic(hWnd)) {
#endif
        return;
    }
    RECT client;
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    SdlGetClientRect(&client);
#else
    GetClientRect(hWnd, &client);
#endif
    if (client.right <= 0 || client.bottom <= 0 ||
        (client.right == g_windowWidth && client.bottom == g_windowHeight)) {
        return;
    }
    SetResolution(client.right, client.bottom);
    WriteConfigFile(CONFIG_FILE_NAME);
}
#endif

void SetResolution(int width, int height) {
    if (g_windowWidth != width || g_windowHeight != height) {
        g_windowWidth = width;
        g_windowHeight = height;
        g_frustumWindowWidth = width;
        g_hudWidth = g_interfaceWidth;
        g_hudHeight = g_interfaceHeight;
        if (g_spInterfaceCamera != NULL) {
#ifdef PIRATES_MODERN
            // Widescreen: as InitEngine, the plane fitted to the height on a wider screen; vanilla fits the width.
            float halfWidth;
            float halfHeight;
            GetInterfaceFrustum(&halfWidth, &halfHeight);
#else
            float halfWidth = ((float)g_windowWidth / (float)g_frustumWindowWidth) * 0.5f;
            float halfHeight = ((float)g_windowHeight / (float)g_frustumWindowWidth) * 0.5f;
#endif
            float distance = (float)g_interfaceCameraDistance;
            g_spInterfaceCamera->SetViewFrustum(
                NiFrustum(-halfWidth, halfWidth, halfHeight, -halfHeight, distance * 0.9f, distance * 1.5f, false));
            g_spInterfaceCamera->SetTranslate(NiPoint3(0.0f, (float)-g_interfaceCameraDistance, 0.0f));
            g_spInterfaceCamera->Update(0.0f, true);
        }
#ifdef PIRATES_MODERN
        // Widescreen: the world camera, the main camera and every camera on the camera stack take the new aspect,
        // keeping their 4:3 frustum. Vanilla leaves them at 4:3 whatever the new shape.
        if (g_spCamera != NULL) {
            SetCameraFov(g_spCamera, GetCameraFov(g_spCamera), GetScreenAspect());
        }
        if (g_spMainCamera != NULL) {
            SetCameraFov(g_spMainCamera, GetCameraFov(g_spMainCamera), GetScreenAspect());
        }
        for (int i = 0; i < g_cameraDepth; i++) {
            if (g_cameraStack[i] != NULL) {
                SetCameraFov(g_cameraStack[i], GetCameraFov(g_cameraStack[i]), GetScreenAspect());
            }
        }
#endif
#ifdef PIRATES_MODERN
        // A borderless window keeps covering its monitor: only the back buffer changes size. A window keeps its place
        // and takes the size at its DPI (FitWindowToResolution); the original moves it to (w / 8, h / 8) of the
        // primary monitor. An exclusive one goes to the corner of its monitor.
        if (g_windowMode == WMODE_Windowed) {
            FitWindowToResolution(width, height);
        } else if (g_windowMode == WMODE_Exclusive) {
#if defined(PIRATES_MACOS)
            // The window takes the display mode of the back buffer's pixel size on its monitor.
            SdlSetExclusiveFullscreen(SdlMonitorOfWindow(), width, height, !g_bHeadlessTest);
#elif defined(PIRATES_LINUX)
            RECT monitor;
            if (!SdlGetMonitorRects(SdlMonitorOfWindow(), &monitor, NULL)) {
                SetRect(&monitor, 0, 0, width, height);
            }
            SdlPlaceWindow(monitor.left, monitor.top, width, height, true, true);
#else
            SIZE frame;
            GetFrameForClient(g_app.m_hWnd, g_app.m_windowStyle, g_app.m_windowExStyle, width, height, &frame);
            MONITORINFO monitor;
            monitor.cbSize = sizeof(monitor);
            if (!GetMonitorInfoA(MonitorFromWindow(g_app.m_hWnd, MONITOR_DEFAULTTOPRIMARY), &monitor)) {
                SetRect(&monitor.rcMonitor, 0, 0, width, height);
            }
            MoveWindow(g_app.m_hWnd, monitor.rcMonitor.left, monitor.rcMonitor.top, frame.cx, frame.cy, TRUE);
#endif
        }
#else
        RECT window;
        window.left = 0;
        window.top = 0;
        window.right = width;
        window.bottom = height;
        AdjustWindowRectEx(&window, g_app.m_windowStyle, FALSE, g_app.m_windowExStyle);
        MoveWindow(g_app.m_hWnd, g_windowWidth / 8, g_windowHeight / 8, window.right - window.left,
                   window.bottom - window.top, TRUE);
#endif
        g_spRenderer->Recreate(g_windowWidth, g_windowHeight);
    }
}

void PurgeTextCache() {
    NiTMapIterator pos = g_textCache.GetFirstPos();
    while (pos != NULL) {
        const char* key;
        TextCacheEntry* entry;
        g_textCache.GetNext(pos, key, entry);
        if (entry->used) {
            entry->used = false;
        } else {
            g_textCache.RemoveAt(key);
            delete entry->text;
            delete entry;
        }
    }
}

char* FormatFileTime(const FILETIME* time, char* buffer) {
    FILETIME localTime;
    SYSTEMTIME systemTime;
    FileTimeToLocalFileTime(time, &localTime);
    FileTimeToSystemTime(&localTime, &systemTime);
    s_fileTimeText[0] = '\0';
    if (buffer == NULL) {
        buffer = s_fileTimeText;
    }
    GetDateFormatA(LOCALE_NEUTRAL, 0, &systemTime, "ddd',' MMM dd yyyy  --  ", strchr(buffer, '\0'), 32);
    GetTimeFormatA(LOCALE_NEUTRAL, 0, &systemTime, "hh':'mm':'ss tt", strchr(buffer, '\0'), 32);
    return buffer;
}

// ---- The application

bool PiratesApp::Idle() {
    RunMainMenu();
    return false;
}

#ifdef PIRATES_MODERN
// A mouse message's position in back-buffer pixels, which is what the game takes window pixels to be. The two differ
// when the client area is not the back buffer's size: a borderless window covers the monitor at any resolution
// (Present stretches the frame to it), and a windowed one can be maximised. The wheel's position is on the screen,
// the other messages' in the client area.
static LPARAM ScaleMouseToBackBuffer(HWND hWnd, UINT msg, LPARAM lParam) {
    if (msg < WM_MOUSEFIRST || msg > WM_MOUSELAST) {
        return lParam;
    }
    RECT client;
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    SdlGetClientRect(&client);
#else
    GetClientRect(hWnd, &client);
#endif
    if (client.right <= 0 || client.bottom <= 0 ||
        (client.right == g_windowWidth && client.bottom == g_windowHeight)) {
        return lParam;
    }
    POINT point = {(short)LOWORD(lParam), (short)HIWORD(lParam)};
    bool onScreen = msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL;
    if (onScreen) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        SdlScreenToClient(&point);
#else
        ScreenToClient(hWnd, &point);
#endif
    }
    point.x = MulDiv(point.x, g_windowWidth, client.right);
    point.y = MulDiv(point.y, g_windowHeight, client.bottom);
    if (onScreen) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        SdlClientToScreen(&point);
#else
        ClientToScreen(hWnd, &point);
#endif
    }
    return MAKELPARAM(point.x, point.y);
}
#endif

bool PiratesApp::HandleMessage(LRESULT* result, HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
#ifdef PIRATES_MODERN
    lParam = ScaleMouseToBackBuffer(hWnd, msg, lParam);
    switch (msg) {
    case WM_ENTERSIZEMOVE:
        s_bInSizeMove = true;
        break;
    case WM_EXITSIZEMOVE:
        s_bInSizeMove = false;
        OnWindowResized(hWnd);
        break;
    case WM_SIZE:
        if (wParam == SIZE_MAXIMIZED || wParam == SIZE_RESTORED) {
            OnWindowResized(hWnd);
        }
        break;
    }
#endif
    if (FilterInputMessage(msg, wParam, lParam)) {
        *result = 0;
        return true;
    }
#ifdef PIRATES_MODERN
    // An Iron-man career closed where the options page's Quit saves it: the close is that Quit. The window stays
    // until the game has unwound and saved (game/Challenge.h); everywhere else the close is the original's.
    if (msg == WM_CLOSE && RequestIronManClose()) {
        *result = 0;
        return true;
    }
#endif
    if (msg == WM_CLOSE) {
        g_bQuitting = true;
    }
    return false;
}

void PiratesApp::OnActivate() {
    if (!g_bPausedBeforeDeactivate) {
        g_gameFlags &= ~GF_Paused;
    }
    g_audioManager.Resume(true);
#ifdef PIRATES_MODERN
    // The black frame covers the device's restore after an exclusive-mode switch; a windowed device is never lost
    // on a switch, and the frame would only blink. macOS exclusive mode is a windowed device too.
#if defined(PIRATES_MACOS)
    const bool exclusiveDevice = false;
#else
    const bool exclusiveDevice = g_windowMode == WMODE_Exclusive;
#endif
    if (g_spSceneRoot != NULL && exclusiveDevice) {
#else
    if (g_spSceneRoot != NULL) {
#endif
        int savedCount = g_hudModelCount;
        g_hudModelCount = BLANK_SCREEN_HUD_LAYER;
#ifdef PIRATES_MODERN
        // Widescreen: the black quad covers the whole screen; vanilla's covers the 640 x 480 HUD.
        int screenX;
        int screenY;
        int screenWidth;
        int screenHeight;
        GetHudScreenRect(&screenX, &screenY, &screenWidth, &screenHeight);
        DrawHudQuad(NULL, 0, 0, 0, 0, screenX, screenY, screenWidth, screenHeight, 0xff000000, 0);
#else
        DrawHudQuad(NULL, 0, 0, 0, 0, 0, 0, g_hudWidth, g_hudHeight, 0xff000000, 0);
#endif
        g_hudModelCount = savedCount;
    }
}

void PiratesApp::OnDeactivate() {
    g_audioManager.Pause(true, false);
    g_bPausedBeforeDeactivate = (g_gameFlags & GF_Paused) != 0;
    g_gameFlags |= GF_Paused;
}

void PiratesApp::OnSessionLogoff() {
    g_audioManager.Pause(true, false);
}

void PiratesApp::OnSessionLogon() {
    g_audioManager.Resume(true);
}

// ---- The program

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nShowCmd) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    bool numLockOn = (SdlKeyToggle(VK_NUMLOCK) & 1) != 0 && SdlKeyState(VK_NUMLOCK) == 0;
#else
    bool numLockOn = (GetKeyState(VK_NUMLOCK) & 1) != 0 && GetAsyncKeyState(VK_NUMLOCK) == 0;
#endif
    HANDLE exe = CreateFileA(__argv[0], GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    GetFileTime(exe, NULL, NULL, &g_exeFileTime);
    FormatFileTime(&g_exeFileTime, g_buildVersion);
    CloseHandle(exe);
    char* exeDir = __argv[0];
    char* lastSeparator = strrchr(exeDir, '\\');
    if (lastSeparator != NULL) {
        *lastSeparator = '\0';
        SetCurrentDirectoryA(exeDir);
    }
#ifdef PIRATES_MODERN
    // The release is unpacked into the game's folder; everything below reads the install's Assets\ from here.
    if (GetFileAttributesA("Assets\\Pak0.FPK") == INVALID_FILE_ATTRIBUTES) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        SdlMessageBox(
                    "Assets\\Pak0.FPK was not found beside this program.\n\nUnpack this release into the folder of "
                    "an installed Sid Meier's Pirates! (the one that holds Pirates!.exe and Assets) and run it from "
                    "there.",
                    "Sid Meier's Pirates!", MB_OK | MB_ICONERROR);
#else
        MessageBoxA(NULL,
                    "Assets\\Pak0.FPK was not found beside this program.\n\nUnpack this release into the folder of "
                    "an installed Sid Meier's Pirates! (the one that holds Pirates!.exe and Assets) and run it from "
                    "there.",
                    "Sid Meier's Pirates!", MB_OK | MB_ICONERROR);
#endif
        return 1;
    }
    ResolveConfigPath();
#endif
#if defined(PIRATES_LINUX) && !defined(PIRATES_ANDROID)
    // DXVK throws out of Direct3DCreate9 when Vulkan is missing (first the shader check in LoadConfigFile) and nothing
    // here catches it: ask before the first call, and say so. (Android draws through d3d9gles on OpenGL ES: no Vulkan.)
    if (!SdlVulkanUsable()) {
        SdlMessageBox("Unable to initialize DirectX.\n\nThis version draws through DXVK (d3d9x64.dll), which needs a "
                      "graphics card and driver with Vulkan 1.4 support, and no Vulkan loader or graphics device was "
                      "found. Install or update the graphics driver (and its Vulkan loader, libvulkan) and try again.",
                      "Initialization Error", MB_OK | MB_ICONERROR);
        return 1;
    }
#endif
    LoadConfigFile(CONFIG_FILE_NAME);
#ifdef PIRATES_PVP
    Net_SessionInit();  // start Winsock now, so the first host or join does not pay for it
#endif
#ifdef PIRATES_MODERN
    OutputMainRemarksF(RL_Info, "Build %s", GetBuildId());
    OutputMainRemarksF(RL_Info, "Config: %s (%s%s)", s_configPath.m_chars,
#if defined(PIRATES_MACOS)
                       "user folder",
#else
                       s_bConfigInGameFolder ? "game folder" : "game folder not writable, My Games",
#endif
                       s_bConfigCreated ? ", new" : "");
#endif
    g_bSafeMode = strstr(lpCmdLine, "/SAFEMODE") != NULL;
    if (g_bSafeMode) {
        g_windowWidth = DEFAULT_WINDOW_WIDTH;
        g_frustumWindowWidth = DEFAULT_WINDOW_WIDTH;
        g_windowHeight = DEFAULT_WINDOW_HEIGHT;
#if defined(PIRATES_MACOS)
        s_windowedWidth = DEFAULT_WINDOW_WIDTH;
        s_windowedHeight = DEFAULT_WINDOW_HEIGHT;
#endif
        WriteConfigFile(CONFIG_FILE_NAME);
    }
    const char* breakOption = strstr(lpCmdLine, BREAK_OPTION);
    if (breakOption != NULL) {
        atoi(breakOption + sizeof(BREAK_OPTION) - 1);
    }
#ifdef PIRATES_MODERN
    g_bHeadlessTest = strstr(lpCmdLine, "/headlesstest") != NULL;
    if (g_bHeadlessTest) {
        g_windowMode = WMODE_Windowed;
        g_bFullscreen = false;
        g_bClipCursor = false;
    }
#endif
    // The glow passes off. On Android the cotton-sail bloom is off by default: on the d3d9gles backend it leaves a
    // bright hard-edged region over the top-left of the screen and a glow trailing the player ship's sails in sea
    // battles (2026-12-21, SM-P613/Adreno 618), and the pass costs two render-texture create/destroy plus a
    // full-screen additive composite every frame. /noglow forces it off on the other platforms for an A/B; desktop
    // keeps the bloom.
    g_bNoSailGlow = strstr(lpCmdLine, "/noglow") != NULL;
#ifdef PIRATES_ANDROID
    g_bNoSailGlow = true;
#endif
    // The Android d3d9gles backends' per-draw bisects (gl_backend.cpp reads the variables at the first draw; the
    // cmdline file is the device-side switch, adb shell is not available to the tester). /gpudraw measures each
    // draw's GPU time (glFinish-bounded; the frame's wall time under it is meaningless); /cpudraw measures each
    // draw's wall time on the render thread -- the submission's CPU share -- with the frame left meaningful.
#if !defined(_WIN32)
    if (strstr(lpCmdLine, "/gpudraw") != NULL) {
        setenv("PIRATES_D3D9GLES_GPUDRAW", "1", 1);
    }
    if (strstr(lpCmdLine, "/cpudraw") != NULL) {
        setenv("PIRATES_D3D9GLES_CPUDRAW", "1", 1);
    }
    const char* skipSig = strstr(lpCmdLine, "/skipsig=");
    if (skipSig != NULL) {
        setenv("PIRATES_D3D9GLES_SKIPSIG", skipSig + strlen("/skipsig="), 1);
    }
    // The GPU timer's per-frame result read serialises CPU and GPU (the headless fight runs 90 ms/frame with it
    // on, 60 off), so it is off by default now; /gputimer turns it on for measurement runs.
    if (strstr(lpCmdLine, "/gputimer") != NULL) {
        setenv("PIRATES_D3D9GLES_GPUTIMER", "1", 1);
    }
    // The d3d9gles draw trace: every StretchRect's source/destination sizes and rects (the movie's scaling path is
    // what it is for), the first 40 draws' dumps, and a present heartbeat. One-shot diagnostics only.
    if (strstr(lpCmdLine, "/d3dtrace") != NULL) {
        setenv("PIRATES_D3D9GLES_TRACE", "draws", 1);
    }
    // The d3d9gles frame dump (with the draw trace on): Present writes the back buffer and the window's pixels at a
    // few presented frames -- the movies' own presents among them -- so a wrong picture is told apart between "the
    // draws filled the back buffer with this", "the blit changes it" and "the window keeps something else".
    // /d3ddump=<dir>, the directory inside the app's files folder on the device.
    const char* dumpDirFlag = strstr(lpCmdLine, "/d3ddump=");
    if (dumpDirFlag != NULL) {
        setenv("PIRATES_D3D9GLES_DUMP", dumpDirFlag + strlen("/d3ddump="), 1);
    }
    // The d3d9gles lens probe (the spyglass lens renders black with a gray square around it, 2026-12-22): with
    // /lensdbg the backend reads the lens render target and its sample shadow back at the sample and logs their
    // statistics; with /d3ddump set it also writes the probed frame's back buffer for offline analysis.
    if (strstr(lpCmdLine, "/lensdbg") != NULL) {
        setenv("PIRATES_LENSDBG", "1", 1);
    }
    // The d3d9gles Z-clear probe: at the shipwright the dock's wood draws over the interface panel (2026-12-23),
    // which says near world depth survives into the interface pass -- the interface camera's Z clear after
    // EndPaint never lands. With /zcleardbg every Clear logs its flags, depth target and bounds, and the GL side
    // logs what its clear reached; the interface's clear is told apart by its flags (stencil+z, no target).
    if (strstr(lpCmdLine, "/zcleardbg") != NULL) {
        setenv("PIRATES_ZCLEARDBG", "1", 1);
    }
#endif
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    HICON icon = NULL;
#else
    HICON icon = LoadIconA(hInstance, "PiratesIcon");
#endif
#ifdef PIRATES_MODERN
    // A test run beside the user's own game: no single-instance check (it would bring that game's window forward).
    if (g_app.Create(g_bHeadlessTest ? NULL : "Sid Meier's Pirates! 21031", g_windowTitle, hInstance, g_windowWidth,
                     g_windowHeight, g_bFullscreen, icon, icon) == NULL) {
#else
    if (g_app.Create("Sid Meier's Pirates! 21031", g_windowTitle, hInstance, g_windowWidth, g_windowHeight,
                     g_bFullscreen, icon, icon) == NULL) {
#endif
        SetNumLock(numLockOn);
        return -1;
    }
#ifdef PIRATES_MODERN
    if (g_bHeadlessTest) {
        g_app.m_bActive = true;  // the hidden window is never activated
        StartHeadlessScript(g_app.m_hWnd, lpCmdLine);
    }
#endif
    g_versionText = g_app.m_version.text;
    g_bUpdate = strstr(lpCmdLine, "/UPDATE") != NULL;
#if defined(PIRATES_MACOS)
    // (A scripted run's hidden window is windowed, its drawable the Config.ini size: the scale applies there too, so
    // that it can be tested.)
    if (g_windowMode == WMODE_Borderless || g_bHeadlessTest) {
        // The back buffer is the drawable (Retina backing pixels) times RenderScale, whatever Config.ini's size was.
        int backingWidth, backingHeight;
        if (SdlGetBackingSize(&backingWidth, &backingHeight) && backingWidth > 0 && backingHeight > 0) {
            g_windowWidth = (int)lroundf((float)backingWidth * g_renderScale);
            g_windowHeight = (int)lroundf((float)backingHeight * g_renderScale);
            g_frustumWindowWidth = g_windowWidth;
            s_bBackBufferDerived = true;
        }
        OutputMainRemarksF(RL_Info, "Render scale %.2f: drawable %d x %d, back buffer %d x %d", g_renderScale,
                           backingWidth, backingHeight, g_windowWidth, g_windowHeight);
    }
#endif
#ifdef PIRATES_MODERN
    StartSteamPresence();
    // Borderless is a popup window (g_bFullscreen) over a windowed device: only exclusive mode makes a full-screen one.
#if defined(PIRATES_MACOS)
    // macOS: the window, not the device, takes the display (SdlSetExclusiveFullscreen): a windowed device on both
    // renderers, as borderless has.
    if (!InitEngine(g_app.m_hWnd, g_windowWidth, g_windowHeight, false, true)) {
#else
    if (!InitEngine(g_app.m_hWnd, g_windowWidth, g_windowHeight, g_windowMode == WMODE_Exclusive, true)) {
#endif
#else
    if (!InitEngine(g_app.m_hWnd, g_windowWidth, g_windowHeight, g_bFullscreen, true)) {
#endif
        SetNumLock(numLockOn);
        return 100;
    }
    g_hudWidth = g_interfaceWidth;
    g_hudHeight = g_interfaceHeight;
#ifdef PIRATES_MODERN
    // Only on request (RegisterSaveFiles / CreateShortcuts in the config): the association takes .pirates_savegame
    // from the original's exe, and the shortcuts are files added to the player's install. The original registers when
    // its file version's major number is below 1 (no version resource); ours is 1.0.2 (src/res/pirates.rc), so that
    // test would not register either.
    if (s_registerSaveFiles != 0) {
        RegisterSaveFileAssociation(".pirates_savegame");
    }
    if (s_createShortcuts != 0) {
        CreateShortcut("Saves", GetUserGameDirectory().m_chars);
        CreateShortcut("Config", s_configPath.m_chars);
        CreateShortcut("KeyMap", (GetUserGameDirectory() + "KeyMap.ini").m_chars);
    }
#else
    if (g_app.m_version.major < 1) {
        RegisterSaveFileAssociation(".pirates_savegame");
    }
    CreateShortcut("Saves", GetUserGameDirectory().m_chars);
    CreateShortcut("Config", (GetUserGameDirectory() + CONFIG_FILE_NAME).m_chars);
    CreateShortcut("KeyMap", (GetUserGameDirectory() + "KeyMap.ini").m_chars);
#endif
    if (!g_bSkipIntro) {
#if defined(PIRATES_MACOS)
        // Activation arrives asynchronously after the window is raised, and a movie started before it is skipped.
        WaitWhileInactive();
#endif
        PlayBikMovie("Firaxis_Logo.bik", 1.0f);
        PlayBikMovie("Logos.bik", 1.0f);
    }
    WaitWhileInactive();
    if (g_bQuitting) {
        ShutdownEngine();
#ifdef PIRATES_BUGFIX
        // Every other way out puts Num Lock back as it was.
        SetNumLock(numLockOn);
#endif
#ifdef PIRATES_MODERN
        return HeadlessExitCode();  // 0 unless a /headlesstest script hit an error
#else
        return 0;
#endif
    }
    if (g_textFormatter.m_language == LANGUAGE_ENGLISH_US || g_textFormatter.m_language == LANGUAGE_ENGLISH_CANADA) {
        int width = DESIGN_WIDTH;
        int height = DESIGN_HEIGHT;
        NiTexture* titleScreen = LoadInterfaceTexture("titleScreen.dds", 0, 0, &width, &height);
        DrawHudQuad(titleScreen, 0, 0, width, height, 0, 0, g_hudWidth, g_hudHeight, 0xffffffff, 0);
    } else {
        DrawHudImage("titleScreen_Euro.dds", 0, 0, DESIGN_WIDTH, DESIGN_HEIGHT, 0, 0, g_hudWidth,
                     g_hudHeight, 0xffffffff, 0);
    }
#ifdef PIRATES_MODERN
    // Widescreen: the 4:3 title centred with black bars; vanilla's fills a 4:3 screen.
    PillarboxFrame();
#endif
    RenderFrame(false, 0.0f, NULL);
#ifdef PIRATES_MODERN
    // The benchmark (the first start: shaders compiled on a cold cache) and the world scene's loading draw no frame
    // under the title: busy, for the hang watchdog (platform/CrashHandler.h).
    NoteBusyForHangWatchdog(1);
#endif
    if (g_bRecreateConfigFile) {
        BenchmarkSystem();
        WriteConfigFile(CONFIG_FILE_NAME);
    }
#ifdef PIRATES_MODERN
    // A config seeded from the original's gets every key of ours written once, with its default.
    else if (s_bConfigCreated) {
        WriteConfigFile(CONFIG_FILE_NAME);
    }
#endif
    CreateWorldScene();
#ifdef PIRATES_MODERN
    NoteBusyForHangWatchdog(-1);
#endif
    g_commandLineSaveFile = GetCommandLineSaveFile();
    int exitCode = g_app.Run();
#ifdef PIRATES_MODERN
    if (exitCode == 0) {
        exitCode = HeadlessExitCode();
    }
#endif
    DestroyWorldScene();
    ShutdownEngine();
    SetNumLock(numLockOn);
    return exitCode;
}

// ---- Settings applied elsewhere

void ApplyVolumeSettings() {
    g_audioSystem.GetChannel(VC_Master)->m_volume = g_masterVolume;
    g_audioSystem.GetChannel(VC_Music)->m_volume = g_musicVolume;
    g_audioSystem.GetChannel(VC_Sound)->m_volume = g_sfxVolume;
    g_audioSystem.GetChannel(VC_Dance)->m_volume = g_danceVolume;
}

__declspec(noinline) void SetAudio3DDriver(String name) {
    g_audio3DDriverName = name;
    g_audioManager.Set3DAudioDriver(g_audio3DDriverName);
}
