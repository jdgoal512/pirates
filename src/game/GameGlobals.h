// The game's data globals, seeded from the IDA database (tools/types/mkheader.py, tools/plan/headers.py).
// Shared by every unit and owned by the lead: a worker that needs a field renamed, retyped or added
// says so in its report.
#pragma once
#include <windows.h>
#include <mmsystem.h>

#include "game/GameTypes.h"

class FFont;
class NiAmbientLight;
class NiDirectionalLight;
class FileStream;
class FpkArchive;
class GameApp;
class Mutex;
class Sound2D;
class Sound3D;
class PiratesTextFormatter;
class StringTable;
class Thread;
class TlsSlot;
struct AssetIndex;
struct Crc32Table;
template <class T> class NiTArray;
template <class TVAL> class NiTStringMap;
template <class T> class NiPointer;
class NiCamera;
struct GamepadRumbleRamp;
class NiColor;
class LandscapeManager;
class NiLight;
class NiNode;
class NiPoint3;
class NiTexture;
class PauseMenu;
class SceneModel;
class SoundGroup;
struct OldPlayerData;
class SkyDome;
class SpyGlass;
class AdvancedLighting;
class FShadowManager;

// g_emptyStringBlock, the shared empty string, is declared and defined in core/String (its inline code needs it).

extern char g_emptyText[1];
extern char aExclamation[3];
extern int g_daysPerMonth[12];
extern char aDoubleNewline[3];
extern char aRightParenNewLine[3];
extern char aSpaceNewline[3];
extern char aEllipsis[4];
extern int g_treasureShipCity;
extern int g_treasureShipCityIndex;
extern int g_treasureShipCities[13];
extern enum eDuelingSkill g_enemySpecialMove;
#ifdef PIRATES_DC
extern ShipType g_shipTypes[DC_SHIP_TYPE_SLOTS];  // Director's Cut: [ST_Carrack] the Carrack, [ST_Galleass] the Galleass
#else
extern ShipType g_shipTypes[SHIP_TYPE_COUNT];
#endif
extern CityStats g_defaultCityStats[CITY_COUNT];
extern int g_dirToXOffset[8];
extern int g_dir16ToXOffset[16];
extern int g_dirToYOffset[8];
extern int g_dir16ToYOffset[16];
extern int g_hintFlags;
extern int g_eraStartYear;
extern int g_windFromHeading;
extern char g_bShowMenuBox;
extern int g_mostRecentTopPirateDefeated;
extern int g_mostRecentTopPirateDefeatedOrdinal;
extern int g_defaultWindFromHeading;
extern int g_mapViewScale;
extern int g_shotRanges[8];
extern int g_battleEnemyShip;
extern enum eShipBattleOutcome g_shipBattleOutcome;
extern int g_shotSpeeds[3];
extern int g_bEscapingPrison;
extern double g_inputLogTimeScale;
extern int g_interfaceWidth;
extern int g_interfaceHeight;
// The volumes, 0..1 (Config.ini; the audio system's channels take them as they are).
extern float g_masterVolume;
extern float g_musicVolume;
extern float g_sfxVolume;
extern float g_danceVolume;
extern int g_waterDetail;
extern int g_worldDetail;
extern int g_objectDetail;
extern bool g_bFullscreen;
extern int g_msInMenu;
extern float g_attractAudioLevel;
extern char g_bEnableSound;
extern float g_gamma;
extern char g_bUseTerrainShader;
extern char g_bEnableShadows;
extern char g_bTrilinearFiltering;
extern char g_bKeypadExpanded;
extern FileStream g_stream;  // the save game file
extern NameRecord g_playerName;
extern NameRecord g_sTmpShipName;
extern char g_bInitializeQpCounter;
extern char* g_ageSkins[3];
extern const char* g_headAgeNames[3];   // by g_player.aging, for "Player_head_%s[_rags].dds" (DressPlayerInRags)
extern const char* g_rankOutfitNames[10];  // by eRank, for "PC_%s_%c.dds" and "%s_Gloss.dds" (DressPlayerModel)
extern void* g_pD3D;
extern void* g_pfDirect3DCreate9;
extern int g_talkedToInTavern;
extern int g_curSpecialItemOffered;
extern int g_curUpgradeOffered;
extern int g_curRecruitableMen;
extern int g_curCityPrices[GOOD_TYPE_COUNT];
extern int g_curCityPrevStock[GOOD_TYPE_COUNT];
extern int g_curCityStock[GOOD_TYPE_COUNT];
extern int g_bLoadingSave;
extern int g_lastCityVisited;
extern int g_duelLocation;
extern int g_duelOpponentSounds;  // the opponent's sound context, SC_DuelCapt1 + this; -1 none
// The duel's music (script 0x73, 0x80 after the pirate's or the ramparts' introduction), started once the
// introduction's music has ended: the duel's setup sets g_bDuelMusicPending and g_bDuelPirateMusic at its start;
// the audio thread fills g_duelMusic when the music plays, which clears the pending flag.
extern bool g_bDuelPirateMusic;
extern bool g_bDuelMusicPending;
extern int g_duelMusicVariant;    // the music's variant argument (PrepareMusic's and PlayMusicIfIdle's variant)
extern Sound2D* g_duelMusic;
extern signed char g_featureMap[MAP_CELL_COUNT];  // the map's features (eMapFeature); MFE_Uncharted is -1, read as signed (char is unsigned on arm)
extern short g_heightMap[MAP_CELL_COUNT];  // by map cell; read with MOVSX (signed)
extern Ship g_ships[SHIP_COUNT];
extern int g_cityLastShipTicks[CITY_COUNT];
extern int g_windSpeed;
extern int g_zoomLevel;
extern int g_logEventCount;
extern int g_hudTextSize;
extern int g_cameraOrbitDistance;
extern int g_elapsedYears;
extern int g_elapsedGameTicks;
extern int g_difficulty;
extern unsigned int g_gameFlags;
extern enum eWarPeace g_warPeace[NATION_SLOTS * NATION_SLOTS];
extern int g_hudHeight;
extern int g_hudWidth;
extern MapQuest g_mapQuests[MQ_MontalbansHideout + 1];
extern LandingParty g_landingParty;
extern DeliveryMission g_deliveryMissions[DELIVERY_MISSION_COUNT];
extern Mission g_missions[MISSION_COUNT];
extern CityLocation g_cityLocations[CITY_COUNT];
extern City g_cities[CITY_COUNT];
extern int g_avgMajorCityPopulationLevel;
extern VillainQuest g_villainQuests[VILLAIN_QUEST_COUNT];
extern TopPirate g_topPirates[TOP_PIRATE_COUNT];
extern LandmarkRecord g_oldEventLog[OLD_EVENT_LOG_SIZE];
extern LogEntry g_eventLog[EVENT_LOG_CAPACITY];
extern PlayerData g_player;
extern char g_strBuffer[4096];
extern char g_savedStrBuffer[4096];
extern bool g_bShow2D3DStreamStats;
extern bool g_bShowBuildVersion;
extern bool g_bShowFPS;
extern bool g_bShowTextureStats;
extern bool g_bShowMemoryStats;
extern NiTStringMap<int>* g_gameKeyToBoundKey;
extern NiTStringMap<int>* g_boundKeyToGameKey;
extern int g_lastVKeyPressed;
extern int g_lastCharTyped;
extern int g_marriageCityIndex;
extern int g_playersInitialCity;
extern int g_landExpedition_yPosLo;
extern int g_landExpedition_xPosLo;
extern int g_capturedCargo[GOOD_TYPE_COUNT];
extern int g_sailingCameraHeading;
extern int g_shipsInView;
extern int g_playerYPosLo;
extern int g_playerXPosLo;
extern int g_sailingFrameMs;
extern int g_sailDirectionCalls;
extern int g_routeSearches;
extern int g_stormYMed[3];
extern int g_stormXMed[3];
extern int g_smoothedFlagshipHeading;
extern int g_flagshipNearestCity;
extern int g_nearestShip;
extern int g_nearestEnemyRange;
extern int g_battleOriginYPosMed;
extern int g_battleOriginXPosMed;
extern CannonBall g_cannonBalls[CANNON_BALL_COUNT];
extern BattleShip g_battleShips[BATTLE_SHIP_COUNT];
extern char g_bOutOfPrison;
extern int g_flagshipStormDistance;
// Where the flagship is in the storm (MoveShip): in its core, the fleet's sails take damage.
enum eStormLevel {
    STORM_Clear = 0,
    STORM_Near = 1,
    STORM_Inside = 2,
    STORM_Core = 3,
};
extern int g_flagshipStormLevel;
#ifdef PIRATES_MODERN
// The scaled clock and the frame's share of it in milliseconds, exact (the double clock times 1000): whole
// milliseconds made frames under 1 ms advance nothing and frames sharing a millisecond look alike.
extern double g_elapsedScaledInputLogTimeMs;
extern double g_currentScaledInputLogTimeMs;
#else
extern int g_elapsedScaledInputLogTimeMs;
extern int g_currentScaledInputLogTimeMs;
#endif
extern double g_elapsedScaledInputLogTimeSecs;
extern double g_elapsedInputLogTimeSecs;
extern double g_previousInputLogTimeSecs;
extern double g_currentScaledInputLogTimeSecs;
extern enum eInputLoggingMode g_inputLoggingMode;
extern void* g_pFile;
extern double g_elapsedSeconds;
extern GamepadInputs g_gamepads;
extern unsigned int g_watchdogWarningIndex;
extern int g_nWatchdogChecks;
extern int g_watchdogPriority;
extern char g_bUpdate;
extern LARGE_INTEGER g_rendererStartCounter;
extern LARGE_INTEGER g_rendererCounterFrequency;
extern char g_bSkipIntro;
extern enum ePlayerSkill g_playerSkill;
extern int g_windOffset;
extern int g_windOffsetChangeRate;
extern int g_mostRecentTopPirateDefeatedCountdown;
extern char g_transientMessageLife;
extern int g_nFoodTenthTonsExtra;
extern int g_bRealShipBattle;
extern int g_sneakHints;
extern int g_sneakVariant;
extern int g_maxDolphins;
extern int g_dolphinFreq;
extern int g_dolphinsStartAt;
extern int g_maxGulls;
extern int g_gullFreq;
extern int g_gullsEndAt;
extern int g_inputLogTimeStampIndex;
extern char g_bSkipMovie;
extern char g_bCanadian;
extern int g_windowWidth;
extern int g_windowHeight;
extern int g_frustumWindowWidth;
extern char g_bSafeMode;
extern char g_bQuitting;
extern char g_bAudioDuringQuit;  // set with g_bQuitting where the game quits; audio keeps running
extern char g_bRecreateConfigFile;
extern char g_bIsSlowMachine;
extern char g_bCreateFNT;
extern char g_bAllowScreenshots;
extern char g_bPrintScreenPressed;
extern char g_bDebugShaders;
extern char g_bUseGameSpy;
extern char g_bEnableDebugKeys;
extern char g_bEnableAdvLighting;
extern char g_bDisableShaders;
extern NameRecord g_topPirateNames[TOP_PIRATE_COUNT];
extern const char* g_topPiratePortraitNames[TOP_PIRATE_COUNT];  // "Portrait_morgan.dds" ...; [0] is ""
extern const char* g_nationCodes[NATION_SLOTS];  // "spa" "eng" "fre" "dut" "pir" "ind" "mis" "set"
// The shader constant f4Depths: the world's, and the one for a screen of HUD models drawn over it.
extern float g_f4DepthsDefault[4];
extern float g_f4DepthsOverlay[4];
extern float g_f4DepthsSea[4];      // set back when a sea battle's scene ends (EndBattleScene)
extern float g_f4DepthsBattle[4];   // a sea battle's (BeginBattleScene)
// A quest map's four corners as the "smallMap_%s.dds" pieces name them: "UL", "UR", "LR", "LL".
extern const char* g_mapPieceCorners[4];
// The sky dome's height over the sea (550); scenes that move the dome put it back here.
extern float g_skyDomeHeight;
extern NameRecord g_evilNames[3];
extern NameRecord g_criminalNames[5];
extern NameRecord g_shipNames[960];
extern NameRecord g_playerShipNames[FLEET_SIZE];
extern NameRecord g_cityNames[CITY_COUNT];
extern PiratesTextFormatter g_textFormatter;  // the text formatter
extern int g_mouseDown;
extern LARGE_INTEGER g_qpCounter;
extern LARGE_INTEGER g_qpFrequency;
// Milliseconds since the first call (input/Input.h's; here so that every file sees the body: the game inlines it
// almost everywhere).
#ifdef PIRATES_MODERN
// Exact (fractional) milliseconds: whole ones measured the waits and the frames of under a millisecond as 0.
inline double GetElapsedTimeMs()
#else
inline unsigned int GetElapsedTimeMs()
#endif
{
#ifdef PIRATES_MODERN
    // On the performance counter: timeGetTime's resolution is the system timer's (up to 15.6 ms) unless something
    // raises it, and the frame waits and frame times are measured with this.
    struct Start {
        LARGE_INTEGER frequency;
        LARGE_INTEGER counter;
        Start() {
            QueryPerformanceFrequency(&frequency);
            QueryPerformanceCounter(&counter);
        }
    };
    static const Start s_start;
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (double)(now.QuadPart - s_start.counter.QuadPart) * 1000.0 / (double)s_start.frequency.QuadPart;
#else
    static DWORD s_startTime = timeGetTime();
    return timeGetTime() - s_startTime;
#endif
}
extern int g_lastWatchdogTime;
extern int g_bWatchdogInitialized;

// The live city table, seeded from g_defaultCityStats.
extern CityStats g_cityStats[CITY_COUNT];

// ---- Core (added by the consolidation pass from the core units' local declarations)

// Remarks (core/Remarks.h).
extern void (*g_remarkWriter)(const char* text, int level);  // ; OutputRemarkToDebugger by default
extern const char* g_mainRemarkGroup;
extern unsigned int g_remarkGroupCount;
extern const char* g_remarkGroups[32];
extern const char* g_iniParserRemarkGroup;
extern const char* g_soundRemarkGroup;
// Two bits per registered group: the highest level of remark that group still prints.
extern unsigned __int64 g_remarkLevels;
extern int g_bOutputRemarks;

// Audio (audio/AudioSystem.h).
extern char g_soundFilePath[MAX_PATH];  // FindSoundFile's result, AudioSystem::LoadContext's file names
// The seed of the sound code's random choices (RandomBelow): variants, volumes, delays, sound scapes.
extern unsigned int g_audioRandomSeed;

// Threads (core/Thread.h).
extern TlsSlot g_threadSlot;  // each game thread's Thread object (NULL on threads the game did not start)
extern Thread* g_firstThread;  // the first Thread created; the creating thread is not a game thread

// Files and assets (core/FileStream.h, core/AssetIndex.h, core/StringTable.h).
extern String g_emptyString;         // the folder name of an asset entry without one
extern Mutex g_assetMutex;           // held while the asset indexes or an asset stream's archive are used
extern String g_numberText;
extern Mutex g_fileMutex;            // held while a string table or a file copy job reads or writes
extern Crc32Table g_assetNameCrc;    // the table asset names are hashed with
extern NiTArray<AssetIndex*>* g_pAssetIndexes;  // the mounted indexes, searched last mounted first
extern AssetIndex* g_pBaseAssetIndex;
extern LONG g_openAssetStreams;
// When set, asset entries are named by their path under the virtual root instead of by their file name, and a path
// with a folder in it is looked up in the asset indexes before the disk.
extern bool g_assetsByPath;
extern NiTArray<StringTable*>* g_openStringTables;
extern StringTable* g_pStringTable;                 // the current string table
extern int g_tempFileCount;

// The application (platform/Application.h, platform/Gamepad.h).
extern GameApp* g_pApp;
extern HCURSOR g_hWaitCursor;
extern int g_playerGamepadPorts[2];     // each player's pad, port + 1, or 0
extern char g_bGamepadReconnectActive;

// ---- Game (added by the consolidation pass from the game units' local declarations; names and types agree with
// the "For game/GameGlobals.h" blocks the wave-3 lanes left in their headers)

// The map: by map cell, x * MAP_HEIGHT + y (game/GameState.h).
extern signed char g_distFromLandMap[MAP_CELL_COUNT];
extern unsigned char g_mapFlags[MAP_CELL_COUNT];
extern signed char g_landCountMap[MAP_CELL_COUNT];
extern signed char g_landDirsMap[MAP_CELL_COUNT];      // a bit per land sample (ProbeLand); read as signed

// Screens (PushScreenState / PopScreenState, game/GameState.h).
extern int g_screenId;
extern int g_screenDepth;
extern int g_screenStack[100];
// Set by LoadInterfaceTexture's SNAP / SNAPWITHMENUS (render/InterfaceTexture); nothing reads it.
extern bool g_bSnapshotTaken;

// 65535 * sine over a quarter turn (core/Angles.h).
const int SIN_TABLE_SIZE = 256;
extern int g_sinTable[SIN_TABLE_SIZE];

extern int g_sailingFrameCount;                  // a monotonic sailing tick
extern int g_cameraTargetX;         // the point the camera follows (sneak, duel)
extern int g_cameraTargetY;
extern int g_cameraAimX;            // where the land battle camera moves to (duel/Duel.h calls it
extern int g_cameraAimY;            // g_cameraTargetX / Y, which is another pair here)
extern DWORD g_mainThreadId;        // a SceneModel still loading is not waited on from this thread
extern SceneModel g_menuBulletModel;  // "bullet_up.nif", the marker before a menu line
extern SceneModel g_menuBulletDownModel;  // "bullet_down.nif", the marker before a menu page's row
extern int g_bBattleActive;
extern int g_cameraDistance;    // (the sea battle sets it to 128 and does not read it)
#ifdef PIRATES_DC
extern signed char g_pointsOfSail[DC_SHIP_KIND_SLOTS][16];  // speed / 100 by hull kind and wind angle; [9] the Carrack, [10] the Galleass
#else
extern signed char g_pointsOfSail[9][16];  // speed / 100 by hull kind and wind angle
#endif
extern int g_unusedSavedValue;
extern short g_clickRegionCount;
extern int g_inputLogTimerCounter;
extern OldPlayerData g_oldPlayer;
extern char g_noticeText[256];

// Ships and cities.
extern int g_traderShipTypes[32];               // [good - GT_Luxuries][nation][at war], 8 per good
extern char g_cityRanks[2][2][2];
extern signed char g_nationWarshipTypes[6][5];
extern int g_avgMajorCitySophistication;
extern int g_avgMajorCityGarrisonLevel;
extern int g_avgMajorCityWealthLevel;
extern int g_capturedCargoPrices[GOOD_TYPE_COUNT];
extern SceneModel* g_landingPartyModels[4];    // the landing party's models, by memberKind (1..3)

// Names (game/NameTables).
extern NameRecord g_locationNames[7 * 20];            // 20 per nation, Spanish .. Jesuit
extern int g_locationNamesUsed[7];
extern NameRecord g_nationalPirateNames[16][4];       // [index][Spanish .. Dutch]
extern String g_pendingMessage;
extern String g_dialogFrameTexture;               // the message box frame ("TBB.dds")

// Battle, messages and the pending-hunter cue (game/CityQueries).
// The last automatic save made (eAutoSave): "arrival" on reaching a city, "battle" before a sea battle; quitting
// from the options page sets "quit".
enum eAutoSave {
    AUTOSAVE_None = -1,
    AUTOSAVE_Arrival = 0,
    AUTOSAVE_Battle = 1,
    AUTOSAVE_Quit = 2,
};
extern enum eAutoSave g_lastAutoSave;
extern int g_worldTimeOfDay;        // (not duel's g_timeOfDay)
extern int g_timeOfDay;                 // hhmm
// 19 September in an English language (PiratesTextFormatter::SelectDefaultLanguage): the texts are spoken like
// a pirate, and the fencing instructor fights with the last sword model.
extern bool g_bTalkLikeAPirateDay;
// When set, the scene lighting is set again for g_worldTimeOfDay before the next canopy cell is drawn.
extern bool g_bCanopyLightingPending;
extern int g_sailingFrameMarker;
extern int g_shoreCooldown;
extern int g_crewRescued;               // crewmen picked out of the water in the last sea battle
extern char g_bHunterBattle;
extern Sound2D* g_hunterGoneCue;
extern Sound2D* g_windSound;            // the sailing wind's sound (CalculateWindSpeed)
extern char g_bHunterGoneCuePending;
extern char g_bLeavePortMusicArmed;
extern int g_pendingMessageDelay;       // frames until the sailing screen shows g_pendingMessage
extern bool g_bWidescreen;              // 16:9; the cameras choose their aspect by it
extern int g_framesToSkip;              // set to 1 after a screen closes
// A screen flash for the next frame: RenderFrame takes a value above 0 as the flash's duration and zeroes it.
extern float g_pendingScreenFlash;

// Scenes, the camera, the HUD. Declared by the wave-3 lanes' headers, under the names used there, and not repeated
// here until the lead merges them: g_shipWakes and g_spSceneRoot in render/Wake.h, g_pScreenShot in
// render/ScreenShot.h, g_pWater in render/Water.h, g_pedia in pedia/Pedia.h.
extern LandscapeManager* g_pLandscapeManager;  // the landscape (terrain/LandscapeConfig.h)
extern NiPoint3 g_lightDirection;                // the scene light's direction, SceneModel's default shadow light
                                                 // direction; SetTimeOfDay sets it, the land scenes swap their own in
extern String g_customSailName;
extern String g_customFlagName;
// Where the player went sneaking in town (sneak/SneakAroundTown).
enum eSneakDestination {
    SD_LeftTown = -1,
    SD_GovernorsMansion = 0,
    SD_Tavern = 1,
};
extern char g_sneakDestination;
extern int g_townMusicVariant;
extern Sound2D* g_menuSelectSound;
extern Sound2D* g_menuRefusedSound;
extern Sound2D* g_menuHighlightSound;
extern int g_townSceneModelChoice;
extern SceneModel* g_townSceneModel1;
extern SceneModel* g_townSceneModel0;
extern int g_tavernMenuCursorY;
extern int g_tavernMenuCursorX;
extern int g_tavernHighlightMask;
extern int g_tavernRecruitResult;                // 1 the men joined, 2 they were turned down; -1, 0 reset
extern int g_leaderSceneAnimation;               // the leader's next animation; UpdateLeaderScene resets it to -2
extern char g_townSceneDialogText[];
extern int g_townSceneTextPending;
extern int g_townSceneAnimation;                 // the animation PlayTownSceneAnimation last started
// The scenes' clock in ms: the town scene's at its last frame, the plunder scene's at its start (both measure their
// animations from it), town/TownScene's leader scenes'.
#ifdef PIRATES_MODERN
extern double g_sceneTimeMs;
#else
extern unsigned int g_sceneTimeMs;
#endif
// g_lightDirection as the town and plunder scenes found it, for their ends.
extern NiPoint3 g_sceneSavedShadow;
// The room of the plunder scene (scene/PlunderScene) and of town/TownScene's leader scenes.
extern SceneModel* g_sceneBackdrop;
extern int g_leaderSceneIdleOverride;                // town/TownScene's; the plunder scene resets it to 0
extern int g_leaderSceneDialogLine;                 // town/TownScene's; the plunder scene resets it to -1
#ifdef PIRATES_MODERN
extern double g_sceneAnimationTimeMs;  // as below, in exact ms (whole ms held the leader scenes' poses)
#else
extern int g_sceneAnimationTimeMs;                      // counted by the plunder scene's frames, set by town/TownScene
#endif
// When the message box being shown started (ShowMessageBox measures its timeout from it).
extern unsigned int g_messageBoxStartMs;
extern char g_bWeddingMusicPlaying;              // set when the wedding's music starts; the town menu then
                                                 // leaves it playing and clears the flag after the leader's visit
extern SoundGroup* g_townAmbience;               // the town's ambient sound group (town/TownScene.h)
extern Sound2D* g_merchantSpeech;                // a sound handle the town menu stops after a colony's merchant
extern Sound2D* g_tavernRecruitsSpeech;                 // a sound handle, stopped after each dialog box
extern Sound2D* g_sceneSpeech;                 // as g_tavernRecruitsSpeech
extern Sound2D* g_daughterSpeech;                 // as g_tavernRecruitsSpeech (StopTownDialogSounds)
extern Sound2D* g_governorSpeech;                 // reset (ForgetSound2D) when a leader is visited
extern int g_sceneEndsBoxWait;                   // 1 (2 after a whisper) while a box waits on the scene
extern int g_leaderScenePlayingAnim;                 // the leader scene's animation playing (UpdateLeaderScene)
extern int g_leaderScenePrevAnim;             // the one before it, unless that was the idle one
extern int g_leaderSceneQueuedAnim;           // the animation the scene switches to next, -1 for none
// What BeginLeaderScene shows (town/TownScene.h): the merchant's scene, a settlement's mayor, a Jesuit mission's
// abbot, an Indian village's chief.
extern bool g_bLeaderSceneIsMerchant;
extern bool g_bLeaderSceneIsSettlement;
extern bool g_bLeaderSceneIsMission;
extern bool g_bLeaderSceneIsVillage;
extern Sound2D* g_tradeCoinSound;               // the sound handle of the trade screen's coins (sound 0x42)
extern float g_leaderSceneFlash;               // set to 1.0 before a village's or mission's trade
extern NiDirectionalLight* g_pSceneLight;    // the "Scene" light of the time of day (SetTimeOfDay)
extern NiAmbientLight* g_pAmbientLight;        // the ambient light of the time of day (SetTimeOfDay)
// Per ship: DrawScene counts it up each frame, draws the ship's wake while it is 0 and deletes the wake past 5.
extern unsigned short g_shipWakeAges[SHIP_COUNT];
extern FFont* g_pDefaultFont;                 // the default font
// The font the text functions last measured or drew in.
extern FFont* g_pCurrentFont;
extern SpyGlass* g_pSpyGlass;                   // render/Sky.h
extern SkyDome* g_pSkyDome;                      // render/Sky.h
extern FShadowManager* g_pShadowManager;         // render/FShadowManager.h
extern AdvancedLighting* g_pAdvancedLighting;    // render/AdvancedLighting.h
// Set whenever lights or lit geometry change; the next frame's render updates the world root's effects and clears it.
extern char g_bUpdateEffects;
extern SceneModel* g_fxLanternTemplate;
extern SceneModel* g_fxCandleTemplate;
extern SceneModel* g_fxFireplaceTemplate;
extern int g_hudModelCount;                      // HUD models drawn this frame (DrawHudModel's depths)
// The size of a sinking ship's explosion effect, in percent, by hull (eShipType % SHIP_KINDS).
extern int g_shipExplosionSizes[SHIP_KINDS];
extern PauseMenu* g_pPauseMenu;
extern FFont* g_fonts[3];                        // the menu fonts (capt_kidd_30pt.fnt, ...), LoadMenuFont
extern FFont* g_pFontList;                       // every font, linked through m_pNext (FFont's constructor)
// Directories (each ending in a separator) FFont::Load looks in for a .fnt named without one. Filled outside the
// game's code; nothing in it writes them.
extern const char** g_assetSearchDirs;
extern unsigned int g_assetSearchDirCount;
extern int g_infoColumnX[3];                     // the pause menu pages' column lefts (60, 238, 420)
extern int g_infoRowY[3];                        // and row tops (60, 90, 147)
extern SceneModel g_mapCoinIcons[4];             // mapCoinIcon01..04.nif, a city's wealth on the map
extern SceneModel g_mapCannonIcons[4];           // mapCannonIcon01..04.nif, its garrison
extern SceneModel g_mapHeartIcons[4];            // mapHeartIcon01..04.nif, the romance there
extern SceneModel g_mapRouteVillainIcon;
extern SceneModel g_nationFlagIcons[NATION_SLOTS];          // flag_spanish.dds, ..., by nation; [7] eventFlag_Fame.dds
#ifdef PIRATES_DC
// Director's Cut: with Venice on, [7] is Venice's flag (flag_venetian.dds) and the log's fame marker moves here.
extern SceneModel g_dcFameIcon;  // eventFlag_Fame.dds
#endif
extern SceneModel g_goodIcons[GOOD_TYPE_COUNT];  // goldIcon.dds, foodIcon.dds, ..., by eGoodType
// The mouse buttons of a click (g_clickButton).
enum eClickButton {
    CB_None = 0,
    CB_Left = 1,
    CB_Right = 2,
    CB_Middle = 4,
};
extern int g_clickButton;
extern int g_cursorX;
extern int g_cursorY;
// The player's ship textures (RefreshPlayerSkin puts them on his ship models).
extern NiPointer<NiTexture> g_spPlayerColorTexture;
extern NiPointer<NiTexture> g_spPlayerFlagTexture;
extern NiPointer<NiTexture> g_spPlayerSailLargeTexture;
extern NiPointer<NiTexture> g_spPlayerSailSmallTexture;
extern NiPointer<NiTexture> g_spUnusedPlayerTexture;    // only released (ReleasePlayerSkin); nothing sets it
extern AssetIndex* g_pUnusedPlayerAssetIndex;       // only unmounted (ReleasePlayerSkin); nothing sets it
// The on-screen keypad's keys (render/HudDraw's LoadKeypadModels): each key's dimmed, normal and highlighted
// picture, from "keypad_<name>_dimmed.dds" ... with the names of the layout.
extern SceneModel g_keypadModels[9][3];
extern const char* g_keypadKeyNames[][9];        // by layout
extern NiPointer<NiNode> g_spTimeOfDay;

// ---- Sailing (the sailing lane's units: sailing/MoveShip, FleetAndLandmarks, SailingLoop, ShipNavigation,
// OverworldHud, LandingParty)

// The world clock and the flagship.
extern int g_baseWorldRate;            // the world rate the flagship eases towards
extern int g_nearestTownDistance;
#ifdef PIRATES_MODERN
// Game ticks per 100 sailing ticks (sailing/SailingLoop.h's SAILING_TICK_MS); eased in fractions, so a double.
extern double g_worldRate;
#else
extern int g_worldRate;                // game ticks per 100 calls of MoveShip(0)
#endif
extern int g_joystickEnabled;
extern int g_fleetStragglerFlags;      // 1, 2: a fleet ship is far behind, farther
extern int g_bLandingPartyOnSite;
extern int g_nearestShipDistance;      // of the ship in g_nearestShip
// Frames until the sailing screen asks which ship to attack, as if the player pressed the key; 0 for none.
extern int g_attackPromptDelay;
extern int g_worldTextHeading;
extern int g_lastSailingEventFrame;

// The overworld's frame (sailing/SailingRender).
extern int g_cameraZoomTarget;         // the zoom the camera eases to (sailing/WorldLocations sets it)
extern int g_cameraZoomAcceleration;
extern int g_cameraZoomRate;           // StepTurnRate's rate for g_cameraZoom
extern int g_cameraZoom;               // at least 100
extern int g_cameraTurnRate;           // StepTurnRate's rate for g_sailingCameraHeading (the close camera's heading)
extern int g_unusedSailingReset;        // set to 16 each frame, with g_sailingFrameMarker
extern char g_bHoldTimeOfDay;       // while set, the sailing light does not ease to noon
extern char g_bReseedStorm;            // the storm is put 8 cells east of the flagship in the next frame
extern float g_stormRadius;            // half the storm model's world radius times its scale
extern int g_prevTownMusicVariant;      // g_townMusicVariant of the last frame
extern int g_lastHailTick;             // g_sailingFrameCount of the last hail from a ship (SailingRender)
// The world step (sailing/WorldClock).
extern int g_onlyShipToMove;        // -1, else UpdateWorldShips moves only this ship
extern int g_departureCity;     // set to -1 while g_nearestTownDistance is above 100
extern int g_colorsMessageDelay;    // "She's flying @NATIONALITY colors." waits for it to be 0; set to 40
// The world (sailing/WorldLocations): set to 36, 43, 10 on first use while the places are generated; not read there.
extern int g_unusedGeneratorLimit0;       // -1 until then
extern int g_unusedGeneratorLimit1;
extern int g_unusedGeneratorLimit2;
// Surface type lists for LandscapeManager::IsSurfaceTypeAt, 0-terminated.
extern const char g_noLandingSurfaceTypes[];  // where the landing party cannot go ashore
extern const char g_noSailSurfaceTypes[];     // where the flagship cannot sail

// Ships in view, the map's landmarks.
extern int g_shipSightRange;             // a ship comes into view nearer than this - 20, leaves it beyond + 50
extern MapLegend g_mapLegends[11];       // "@MAPLEGEND" texts
extern int g_digProgress;      // set to 499 at a treasure-quest site, counts down elsewhere
extern char g_bDrawingBattleMap;          // the reefs act on g_battleShips instead
extern Sound3D* g_reefSound;            // the sound handle of a ship striking a reef
extern SceneModel g_landmarkModels[31];  // by map feature; 4..7 the treasure-quest sites, 30 the shipwreck (ship_wreck_1.nif)
// fx_dolphin_splash.nif (loaded with sailing/ShipWakeFx's models): a sea-life dolphin's leap (sailing/SeaLife).
// sailing/Dolphins draws a second copy of the file, g_landmarkModels[LANDMARK_MODEL_DOLPHIN_SPLASH].
extern SceneModel g_seaLifeSplashModel;

// The towns on the map (DrawMapCells; loaded by sailing/WorldLocations).
extern SceneModel* g_fortCornerModel;  // fort_corner1.nif, one per garrison step of a city's fort
extern SceneModel* g_cityFlagModel;    // flag_no_billboard.nif
// nav_<n>_small.nif, nav_<n>_set.nif, nav_<n>_scat.nif, nav_puerto_<n>.nif by nation (eCityModel); the pirate row is
// never loaded.
#ifdef PIRATES_DC
extern SceneModel* g_cityModels[NATION_SLOTS][CITY_MODEL_COUNT];
#else
extern SceneModel* g_cityModels[NAT_Pirate + 1][CITY_MODEL_COUNT];
#endif
extern int g_cityWealthModelTimes[4];  // the town model's animation time by wealth / 50 (66, 66, 34, 0)
// Added to the town's model sizes and spacing: -2, 2 for a city without CF_SmallTown, -3 for a settlement.
extern int g_townSizeStep;
extern char g_mapCellDebugText[12];       // _itoa's buffer for the map cells' debug text

// ChooseSailingDirection's search: the cost of each map cell to the destination (0: not reached), and the ring
// buffer of cells to expand.
extern unsigned short g_pathCost[MAP_CELL_COUNT];  // by map cell
extern short g_pathQueueX[1024];
extern short g_pathQueueY[1024];
extern int g_bStopRouteSearch;           // the search stops early while set; nothing in the game sets it

// The sailing HUD.
extern int g_hudQuestIconCount;   // the quest icons drawn in the last frame (the "Quests:" panel's width)
extern int g_hudTooltipFrames;    // frames the cursor has been over an icon; the tooltip shows after 15
extern int g_hudHoverId;          // the HUD item under the cursor (DrawKeypad's keys, 100 + quest, 200 + villain quest), -1
extern int g_hudPrevHoverId;      // g_hudHoverId of the last frame
extern SceneModel g_compassFrame;           // compassFrame.tga
extern SceneModel g_compassFrameLocalized;  // compassFrame_Localized.tga, for wider texts
extern SceneModel g_compassRose;            // compass.nif
extern SceneModel g_windArrow;              // arrow.nif
extern SceneModel g_moraleIcons[4];         // mutinous, unhappy, content, happy
extern SceneModel g_questIcons[QUEST_ICON_COUNT];         // by eQuestIcon
// The keypad (DrawKeypad): minimised, its keys (button_dimmed, button_highlight, button_up) and the key faces of each
// screen.
extern SceneModel g_keypadMinimized;        // keypad_minimized.dds
extern SceneModel g_keypadButtons[3];       // by eKeypadButton
extern SceneModel g_keypadNav;              // keypad_Nav.tga
extern SceneModel g_keypadShipBattle;       // keypad_ShipBattles.tga
extern SceneModel g_keypadDuel;             // keypad_duel.tga
extern SceneModel g_keypadDance;            // keypad_dance.tga
extern SceneModel g_keypadLandBattleA;      // keypad_landBattle_A.tga
extern SceneModel g_keypadLandBattleB;      // keypad_landBattle_B.tga
extern SceneModel g_keypadLandParty;        // keypad_landparty.tga
extern SceneModel g_keypadLandBattleC;      // keypad_landBattle_C.tga
#ifdef PIRATES_MODERN
// The WASD control scheme's key faces, by eKeypadMode: the faces above without the number pad's digits (shipped in
// pirates64_assets\, made by tools/assets/clean_keypad.py), where the scheme draws the bound keys instead. Not loaded
// when the file is missing (sailing/SailingLoop.cpp LoadKeypadFacesWasd).
extern SceneModel g_keypadFacesWasd[8];
// Its key labels as pictures in the faces' painted digits' look (pirates64_assets\labels\, made by
// tools/assets/keypad_labels.py): A-Z, 0-9, Space, F1-F12, each at 1, 2 and 4 times the faces' pixel size.
const int KEYPAD_LABEL_PICTURES = 26 + 10 + 1 + 12;
const int KEYPAD_LABEL_PICTURE_SCALES = 3;
extern SceneModel g_keypadLabelPictures[KEYPAD_LABEL_PICTURES][KEYPAD_LABEL_PICTURE_SCALES];
#endif
extern SceneModel g_pirateFlagIcons[TOP_PIRATE_COUNT - 1];     // flag_morgan_Icon.dds ..., by top pirate - 1
extern SceneModel g_mapIcon;                // mapIcon.dds (the career page shows it for a letter of marque)
extern SceneModel g_famePointsFrame;        // famepointsframe.dds (the retirement screen's fame points)

// The landing party's surroundings.
extern LandScenery g_landScenery[41][41];
extern float g_landSceneryOriginX;         // hi units
extern float g_landSceneryOriginY;
// The scenery's models by kind (LandScenery.kind) and detail (1 nearest .. 19, by distance; 0 is not drawn).
extern SceneModel* g_landSceneryModels[10][21];
// Scenery near a landmark (LandScenery.opacity 0) is not drawn while set (1 in the data).
extern char g_bHideSceneryNearLandmarks;
// MoveLandingParty: the leader's step this frame (hi units; shorter uphill), and what the party did (eLandingPartyMove).
extern int g_landingPartyStep;
extern int g_landingPartyMoveFlags;
// The party has just gone ashore: off land it is stepped back towards the flagship, and it does not count as back
// at the ship. Cleared when the leader walks.
extern char g_bLandingPartyJustLanded;
// The gamepads and the input log (platform/MovieAndGamepad).
extern double g_inputLogTimeStamps[64];
extern unsigned int g_gamepadTimeMs;
extern unsigned int g_gamepadPrevTimeMs;
extern int g_activeGamepadPort;
extern GamepadInputs g_previousGamepads;
extern int g_gameFrameCount;  // drawn frames (UpdateInputLogTime's calls): the FPS readout's, not for timing
extern GamepadRumbleRamp g_rumbleRamps[2];

// The scene: smart pointers made by InitEngine (platform/WinMain) and released by ShutdownEngine.
extern NiPointer<NiCamera> g_spCamera;          // the world camera
extern NiPointer<NiCamera> g_spMainCamera;       // the world camera again
extern NiPointer<NiCamera> g_spInterfaceCamera;           // the interface camera
extern NiPointer<NiNode> g_spSceneRoot;         // the world camera's scene
extern NiPointer<NiNode> g_spSetRoot;
extern NiPointer<NiNode> g_spBattleModelParent;
extern NiPointer<NiNode> g_spWaterRoot;
extern NiPointer<NiNode> g_spModelRoot;
extern NiPointer<NiNode> g_spCutsceneRoot;
extern NiPointer<NiNode> g_spActorRoot;
extern NiPointer<NiNode> g_spWorldTextRoot;
extern NiPointer<NiNode> g_spInterfaceRoot;     // the interface camera's scene
extern NiPointer<NiNode> g_spBackdropRoot;
extern NiPointer<NiNode> g_spLowDetailModelRoot;     // not attached to either root
extern NiColor g_tavernBackgroundColor;          // all zero, among the engine's statics: probably NiColor::BLACK
// The interface's clip rectangle, a RECT (left, top, right, bottom; no clipping while right is 0: FInterfaceAccumulator
// hands it to IDirect3DDevice9::SetScissorRect): FInterfaceAccumulator copies it into
// every object it collects; FxWidget::Draw and the widget manager's constructor clear it.
extern int g_interfaceClipRect[4];

// Music and the dance (dance/Dance).
// How far the music playing is, in ms, is g_audioSystem.m_startPosition (the same address: Sound2D::Update writes it).
extern int g_musicStartMs;      // never written that the code shows; Dance subtracts it from the music's position
extern Sound2D* g_danceMusicSound;  // the dance music's sound handle

// Sailing (sailing/SailingLoop).
// Frames the sailing screen only draws the other ships, without moving the world (PrepareSailing sets 2).
extern int g_sailingSettleFrames;
extern char g_bSeaMusicPending;  // PrepareSailing clears it after restarting the sea sounds
extern int g_bombardCooldown;        // frames until the flagship can fire on a town again (Space)
// What a click on the map with nothing of the HUD under the cursor does besides steering: 1 the attack prompt, 4
// makes g_hudClickShip the flagship. Nothing in the game writes either.
extern int g_hudClickAction;
extern int g_hudClickShip;
// The leader's distance to the destination in the last frame; it stops when the distance grows. -1: none yet (a
// click sets a new destination).
extern int g_landingPartyDestDistance;
extern int g_unusedSeaLifeArg;          // passed to UpdateSeaLife, which does not read it

// Miles's 3D sound providers as the audio system enumerated them (at most MAX_3D_PROVIDERS): whether each opened,
// its handle (HPROVIDER), its name. The accessors return false / NULL past the count.
const int MAX_3D_PROVIDERS = 64;
extern bool g_3DProviderUsable[MAX_3D_PROVIDERS];
extern unsigned int g_3DProviders[MAX_3D_PROVIDERS];
extern char* g_3DProviderNames[MAX_3D_PROVIDERS];
extern unsigned int g_3DProviderCount;
inline bool Is3DProviderUsable(unsigned int i)
{
    return i < g_3DProviderCount ? g_3DProviderUsable[i] : false;
}
inline const char* Get3DProviderName(unsigned int i)
{
    return i < g_3DProviderCount ? g_3DProviderNames[i] : NULL;
}
inline unsigned int Get3DProvider(unsigned int i)
{
    return i < g_3DProviderCount ? g_3DProviders[i] : 0;
}

#ifdef PIRATES_MODERN
// The fixes to the original's bugs that change how the game plays (STYLE.md, "Bugs in the original"). Each is on by
// default and has its own Config.ini key in the [Fixes] group (platform/WinMain.cpp), so a player can turn one off
// and get the original's behaviour back at that one place. Not the original's: the modern build defines them.
enum eGameplayFix {
    FIX_LandBattleSighting,    // the defenders see the party from four columns before the town, not from column 4
    FIX_LandBattleRockStep,    // a step into rocks leaves the unit's position (its melee height) in its own cell
    FIX_DefenderPathCost,      // the defenders' paths cost the battle's forest, not the world map's corner
    FIX_MerchantEscort,        // a merchant flagship tests its own escort's type, not the empty slot 2
    FIX_FleeingTraderHeading,  // a fleeing trader's direction is passed as a heading, not read as north
    FIX_ShipUpgradeRoll,       // random ship upgrades are combined with OR, not added
    FIX_CrewOverflow,          // crew over several ships' capacity carries on to the next ship, not lost
    FIX_FleetSpeedCapacity,    // the fleet-speed test takes each ship's own crew capacity, not the prize's
    FIX_ClosestVillainQuest,   // the closest villain quest measures to the mission city, not to the map corner
    FIX_SurfDistance,          // the distance to the surf line is a distance to the segment
    FIX_LandingPartyBackUp,    // a landing party whose spot is in the water steps back to land instead of failing
    FIX_TreasureTemples,       // the world generator places the inland treasure temples it was written to place
    FIX_ArtifactVillages,      // the Indian artifact's monthly odds go to the Indian villages, not the English cities
    FIX_SineTableEnd,          // the sine table's last step ends at the sine of a quarter turn, not past the table
    FIX_PopulationOverflow,    // a town's population grows past 255 levels instead of wrapping to almost none
    FIX_GarrisonOverflow,      // a garrison stops at 127 levels instead of wrapping negative (and so to none)
    FIX_DivideLootMorale,      // the plunder division sets the crew's morale when agreed to, not when merely offered
    FIX_RutterDetail,          // the Dutch rutter names some hidden settlements (every other), as its Pedia entry says
    FIX_AllegiancePledge,      // a governor offers his crown's allegiance to a player whose ranks and favour tie at the top
    FIX_DanceHeardBeat,        // the dance judges the steps by the music as it is heard, not as far as it is mixed
    FIX_DanceLateFlourish,     // the dance's flourish just before the downbeat takes the coming step, not the one ending
    FIX_DanceSymmetricFlourish,  // the dance's flourish window is as wide before the downbeat as after it
    FIX_AppointedTownAttack,   // a town the player gave a governor can be attacked before the plunder is next divided
    FIX_NationUniforms,        // a land battle's defenders wear the town's nation's uniform, not always the Spanish one
    FIX_SeaLife,               // gulls and dolphins come about the flagship; the map's dolphins are drawn larger
    FIX_BarbadosLanding,       // a landing party can walk as far east as ships sail, which takes in Barbados
    FIX_SmallIslandLanding,    // the islands whose whole coast counts as their port ask whether to land or to enter it
    FIX_COUNT
};
extern bool g_fixEnabled[FIX_COUNT];
inline bool IsFixEnabled(eGameplayFix fix) {
    return g_fixEnabled[fix];
}
#endif

#ifdef PIRATES_DC
// Sid Meier's Pirates: Director's Cut (the 2004 exe mod, ported): each feature can be switched off in Config.ini's
// [DirectorsCut] group; all are on by default.
enum eDcFeature {
    DC_ShipRoutes,  // a failed route search retries wider, then moves the ship to open water or docks it near a
                    // land-locked port instead of deleting it
    DC_FamousPirates,  // top pirates: no target -> home, raids end, a lost ship is rebuilt at the haven, absent
                       // pirates are not in their haven
    DC_WorldEvents,    // plague with a warning and grace months, the Silver train, gold strikes, inland towns' events
    DC_Raids,          // yearly warned raids on minor towns (nearest first, bigger nations more often), conquest by
                       // soldiers, the last-town rule
    DC_TavernNews,     // the tavern tells recent world news; the barmaid leads with the most urgent untold event;
                       // the war/peace gossip names the nations
    DC_VillageBombard, // the cut 'Bombard Indian village' mission, offered by settlement mayors, with interceptors;
                       // the Indians' reverse mission against settlements
    DC_AllOwners,      // pirates, Indians, Jesuits (and Venice) invade and are invaded, get their own supply ships
    DC_Venice,         // Venice as the eighth owner: names, flags, scenes, governors, diplomacy, ranks, settlements
    DC_BoardingPlatform,  // the cut ninth shipwright upgrade: easier boarding
    DC_Waterfalls,     // the cut waterfall landmark ashore (waterfall.nif)
    DC_LandBattles,    // land battles: the town owner's own troops, the restored artillery, Indian allies
    DC_Bermuda,        // Bermuda, a major Pirate town in slot 44 (new careers); Montalban's hideout battle moves to 46
    DC_Carrack,        // the Carrack (ship type 27, own hull class 9): Venice's ship
    DC_Galleass,       // the Galleass (ship type 28, own hull class 10): Venice's warship, her invasion fleets'
    DC_VillainPools,   // Raymondo's slot is a different evil foreigner per map piece; each kidnapper a Mendoza variant
    DC_COUNT
};
// The log entries the Director's Cut adds (codes the original's log text switches leave empty).

enum eDcLogEntryType {
    DC_LE_FeverReported = 0x16,      // (city): a plague is coming
    DC_LE_TopPirateRaids = 0x17,     // (top pirate, city)
    DC_LE_RaidersGather = 0x18,      // (city, nation): a raid on a minor town is planned
    DC_LE_Bandits = 0x19,            // (city): inland town
    DC_LE_TradeCaravan = 0x1a,
    DC_LE_GovernorOverland = 0x1b,
    DC_LE_TroopColumn = 0x1c,
    DC_LE_SettlersOverland = 0x1d,
};
extern bool g_dcEnabled[DC_COUNT];
inline bool IsDcEnabled(eDcFeature feature) {
    return g_dcEnabled[feature];
}

// Director's Cut: the Boarding Platform, upgrade 8 (ship upgrade bit 0x100; the original's eight use bits 0-7).
const int DC_UPGRADE_BOARDING_PLATFORM = 8;
const int DC_UPGRADE_SLOTS = 9;
#define SHIP_UPGRADE_BITS DC_UPGRADE_SLOTS
inline int DcUpgradeKinds() { return IsDcEnabled(DC_BoardingPlatform) ? DC_UPGRADE_SLOTS : 8; }
// The boarding duel under way profits from the flagship's platform.
extern bool g_dcBoardingPlatformDuel;
class SceneModel;
extern SceneModel* g_dcWaterfallModel;  // the cut waterfall landmark (DC_Waterfalls)
// The enemy crew a boarding duel starts with: 5% fewer (at least one) when the flagship's platform is in use.
inline int DcBoardingEnemyCrew(int crew)
{
    if (!g_dcBoardingPlatformDuel) {
        return crew;
    }
    int loss = crew / 20;
    return crew - (loss < 1 ? 1 : loss);
}
#endif

// A town's population and garrison grow through these: the original's plain adds, which wrap; with the gameplay
// fixes, the population grows on (to the wider field's end) and the garrison stops at the byte's end.
inline void AddCityPopulation(CityStats& stats, int levels) {
#ifdef PIRATES_MODERN
    int population = stats.populationLevel + levels;
    if (IsFixEnabled(FIX_PopulationOverflow)) {
        stats.populationLevel = (unsigned short)(population > 0xffff ? 0xffff : population);
    } else {
        stats.populationLevel = (unsigned char)population;
    }
#else
    stats.populationLevel += levels;
#endif
}
inline void AddCityGarrison(CityStats& stats, int levels) {
#ifdef PIRATES_MODERN
    int garrison = stats.garrisonLevel + levels;
    if (IsFixEnabled(FIX_GarrisonOverflow) && garrison > CITY_BYTE_GARRISON_MAX) {
        garrison = CITY_BYTE_GARRISON_MAX;
    }
    stats.garrisonLevel = (char)garrison;
#else
    stats.garrisonLevel += levels;
#endif
}

#ifdef PIRATES_MODERN
// The fix's line on the options page's Gameplay Fixes list (platform/WinMain.cpp, beside its key).
const char* GetFixLabel(eGameplayFix fix);
#endif
