#include "sailing/WorldLocations.h"
#include "dc/DcWorld.h"
#include "dc/DcVenice.h"

#include <fcntl.h>
#include <io.h>
#include <stdlib.h>
#include <string.h>

#include "battle/BattleShipMotion.h"
#include "core/Angles.h"
#include "core/AssetIndex.h"
#include "core/FileStream.h"
#include "game/CityQueries.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/NameTables.h"
#include "game/ShipSpawn.h"
#include "render/FEntity.h"
#include "render/SceneGraph.h"
#include "render/SceneModel.h"
#include "render/Sky.h"
#include "terrain/LandscapeConfig.h"
#include "ui/MapScreen.h"
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif

SceneModel* g_flagModels[NAT_Pirate + 1];
SceneModel* g_flagModelClones[NAT_Pirate + 1];

// The cities with fixed data (MAJOR_CITY_COUNT) and the three places after them: the generated ones follow.
static const int s_fixedPlaces = 47;
static const int s_placeAttempts = 10000;
static const int s_locationNamesPerList = 20;
static const int s_locationNamesAllTaken = 0xfffff;
static const int s_topPirateBases = 10;
// The last places generated are pirate havens until every top pirate has a base.
static const int s_firstForcedHaven = 108;
// The landmark kinds a named landmark is logged with (AddOrUpdateOldEventLog).
static const int s_landmarkKinds = 13;
// The old event log's entries for map features take one of 16 kinds.
static const int s_featureKinds = 16;
// g_landCountMap counts the land among a cell's nine probes: s_fullLandCount is a cell all land. Minor places go on
// cells with at least s_placeMinLandCount, named landmarks on coast cells with at most s_landmarkMaxLandCount.
static const int s_fullLandCount = 9;
static const int s_placeMinLandCount = 5;
static const int s_landmarkMaxLandCount = 4;
// The generated places and features keep to y s_generatedMinY .. s_generatedMaxY and off the south-west corner
// (x * 2 + y * 3 above s_generatedCornerCut); minor places are tried at x s_placeMinX .. + s_placeXRange, y
// s_placeMinY .. + s_placeYRange.
static const int s_generatedMinY = 33;
static const int s_generatedMaxY = 245;
static const int s_generatedCornerCut = 519;
static const int s_placeMinX = 51;
static const int s_placeXRange = 404;
static const int s_placeMinY = 20;
static const int s_placeYRange = 263;
// A named landmark on about one in s_landmarkSpacing coast cells, a treasure temple on one in s_templeSpacing.
static const int s_landmarkSpacing = 17;
static const int s_templeSpacing = 27;
// eras: a hex digit per era of s_yearsPerEra years from s_firstEraYear, the last era's the lowest.
static const int s_firstEraYear = 1600;
static const int s_yearsPerEra = 20;
static const int s_lastEra = 4;
// The ship models' numbered nodes: D_Crew_1.., gunport_p_ / _s_ 1.., cannon_p_ / _s_ 1...
static const int s_crewNodes = 7;
static const int s_gunportNodes = 10;
static const int s_cannonNodes = 9;

// The map data files the landscape is made into when they are missing.
static int s_mapDataFile;

void LoadLocationModels()
{
    NiNode* parent = g_spActorRoot;
    g_landmarkModels[LANDMARK_MODEL_INDIAN_VILLAGE].Load("native_town.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                         MODEL_WHITE, 0, 0, 0, 0);
    g_landmarkModels[LANDMARK_MODEL_MISSION].Load("mission.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0, MODEL_WHITE, 0,
                                                  0, 0, 0);
    g_landmarkModels[LANDMARK_MODEL_PIRATE_HAVEN].Load("pirate_hideout_iconic.nif", SMF_BACKGROUND, parent, 0, 0, 0,
                                                       0, MODEL_WHITE, 0, 0, 0, 0);
    g_landmarkModels[LANDMARK_MODEL_TREASURE].Load("treasure_locale.kfm", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                   MODEL_WHITE, 0, 0, 0, 0);
    g_landmarkModels[LANDMARK_MODEL_HOSTAGE].Load("hostage_locale.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                  MODEL_WHITE, 0, 0, 0, 0);
    g_landmarkModels[LANDMARK_MODEL_MONOLITH].Load("monolith.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0, MODEL_WHITE, 0,
                                                   0, 0, 0);
    g_landmarkModels[LANDMARK_MODEL_LAND_BATTLE_TOWN].Load("landbat_town_uv.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                           MODEL_WHITE, 0, 0, 0, 0);
    g_landmarkModels[LANDMARK_MODEL_SKULL_ROCK].Load("lm_skull_rock.nif", SMF_BACKGROUND, g_spSetRoot, 0, 0, 0, 0,
                                                     MODEL_WHITE, 0, 0, 0, 0);
    g_landmarkModels[MFE_DesertedCabin1].Load("lm_deserted_cabin.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                              MODEL_WHITE, 0, 0, 0, 0);
    g_landmarkModels[MFE_StoneHead].Load("lm_stonehead.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                                         0);
    g_landmarkModels[MFE_ArchRock].Load("rock_arch.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landmarkModels[LANDMARK_MODEL_REEF_CURVE].Load("reef_anim_CURVE1.nif", SMF_BACKGROUND, g_spSetRoot, 0, 0, 0, 0,
                                                     MODEL_WHITE, 0, 0, 0, 0);
    g_landmarkModels[LANDMARK_MODEL_REEF_STRAIGHT].Load("reef_anim_STRAIGHT.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                        MODEL_WHITE, 0, 0, 0, 0);
    g_landmarkModels[MFE_Geyser].Load("geyser.kfm", SMF_BACKGROUND, parent, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landmarkModels[MFE_TreasureTemple].Load("temple.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                                              0);
    g_landmarkModels[MFE_IncaTemple].Load("oldtemple.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landmarkModels[MFE_PalmTrees].Load("tall_palmtree.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                         0, 0);
    g_landmarkModels[MFE_TotemPole].Load("totem.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landmarkModels[LANDMARK_MODEL_SHIPWRECK].Load("ship_wreck_1.nif", SMF_BACKGROUND, g_spSetRoot, 0, 0, 0, 0,
                                                    MODEL_WHITE, 0, 0, 0, 0);
    g_landmarkModels[LANDMARK_MODEL_DOLPHIN_SPLASH].Load("fx_dolphin_splash.nif", SMF_BACKGROUND, g_spSetRoot, 0, 0,
                                                         0, 0, MODEL_WHITE, 0, 0, 0, 0);
    g_landmarkModels[MFE_DeadTrees].Load("lm_deadtrees.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                                         0);
    g_landmarkModels[LANDMARK_MODEL_HANGING_SKELETON].Load("lm_skel_hng.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                           MODEL_WHITE, 0, 0, 0, 0);
    g_landmarkModels[LANDMARK_MODEL_PROJECTED].Load("projected.nif", SMF_BACKGROUND, g_spCutsceneRoot, 0, 0, 0, 0,
                                                    MODEL_WHITE, 0, 0, 0, 0);
    g_landmarkModels[LANDMARK_MODEL_PROJECTED].GetRoot();
    g_landmarkModels[LANDMARK_MODEL_PROJECTED].SetZBuffer(false, false);
#ifdef PIRATES_DC
    if (IsDcEnabled(DC_Waterfalls)) {
        g_dcWaterfallModel = new SceneModel("waterfall.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    }
#endif
    g_cityModels[NAT_Spanish][CM_Small] = new SceneModel("nav_s_small.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                         MODEL_WHITE, 0, 0, 0, 0);
    g_cityModels[NAT_Spanish][CM_Settlement] = new SceneModel("nav_s_set.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                              MODEL_WHITE, 0, 0, 0, 0);
    g_cityModels[NAT_Spanish][CM_Scattered] = new SceneModel("nav_s_scat.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                             MODEL_WHITE, 0, 0, 0, 0);
    g_cityModels[NAT_Spanish][CM_Port] = new SceneModel("nav_puerto_s.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                        MODEL_WHITE, 0, 0, 0, 0);
    g_cityModels[NAT_English][CM_Small] = new SceneModel("nav_e_small.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                         MODEL_WHITE, 0, 0, 0, 0);
    g_cityModels[NAT_English][CM_Settlement] = new SceneModel("nav_e_set.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                              MODEL_WHITE, 0, 0, 0, 0);
    g_cityModels[NAT_English][CM_Scattered] = new SceneModel("nav_e_scat.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                             MODEL_WHITE, 0, 0, 0, 0);
    g_cityModels[NAT_English][CM_Port] = new SceneModel("nav_puerto_e.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                        MODEL_WHITE, 0, 0, 0, 0);
    g_cityModels[NAT_French][CM_Small] = new SceneModel("nav_f_small.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                        MODEL_WHITE, 0, 0, 0, 0);
    g_cityModels[NAT_French][CM_Settlement] = new SceneModel("nav_f_set.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                             MODEL_WHITE, 0, 0, 0, 0);
    g_cityModels[NAT_French][CM_Scattered] = new SceneModel("nav_f_scat.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                            MODEL_WHITE, 0, 0, 0, 0);
    g_cityModels[NAT_French][CM_Port] = new SceneModel("nav_puerto_f.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                       MODEL_WHITE, 0, 0, 0, 0);
    g_cityModels[NAT_Dutch][CM_Small] = new SceneModel("nav_d_small.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                       MODEL_WHITE, 0, 0, 0, 0);
    g_cityModels[NAT_Dutch][CM_Settlement] = new SceneModel("nav_d_set.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                            MODEL_WHITE, 0, 0, 0, 0);
    g_cityModels[NAT_Dutch][CM_Scattered] = new SceneModel("nav_d_scat.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                           MODEL_WHITE, 0, 0, 0, 0);
    g_cityModels[NAT_Dutch][CM_Port] = new SceneModel("nav_puerto_d.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                      MODEL_WHITE, 0, 0, 0, 0);
    g_fortCornerModel = new SceneModel("fort_corner1.nif", SMF_BACKGROUND, g_spSetRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                       0, 0);
    g_cityFlagModel = new SceneModel("flag_no_billboard.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                     0, 0);
    g_flagModels[NAT_Spanish] = new SceneModel("Flag_Sp.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                               0, 0);
    g_flagModels[NAT_English] = new SceneModel("Flag_En.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0, MODEL_WHITE, 0, 0,
                                               0, 0);
    g_flagModels[NAT_French] = new SceneModel("Flag_Fr.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                                              0);
    g_flagModels[NAT_Dutch] = new SceneModel("Flag_Du.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                                             0);
    g_flagModels[NAT_Pirate] = new SceneModel("Flag_Pi.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                                              0);
#ifdef PIRATES_DC
    DcLoadTownModels(parent);
#endif
}

// The cities in a random order, seeded from the clock.
static __forceinline void ShuffleCities(int* order)
{
    for (int i = 0; i < CITY_COUNT; i++) {
        order[i] = i;
    }
#ifdef PIRATES_MODERN
    srand((unsigned int)GetElapsedTimeMs());  // a seed: whole ms
#else
    srand(GetElapsedTimeMs());
#endif
    for (int i = 0; i < CITY_COUNT; i++) {
        int other = rand() % CITY_COUNT;
        int swap = order[i];
        order[i] = order[other];
        order[other] = swap;
    }
}

void MarkRandomSettlement()
{
    int order[CITY_COUNT];
    ShuffleCities(order);
    int count = 0;
    int nation = rand() % NAT_Pirate;
    int city;
    for (int i = 0; i < CITY_COUNT; i++) {
        city = order[i];
        if (g_cityStats[city].type == CT_Settlement) {
            count++;
            if (g_cityStats[city].nation == nation) {
                goto found;
            }
        }
    }
    {
        int pick = rand1(count);
        for (int i = 0; i < CITY_COUNT; i++) {
            city = order[i];
            if (g_cityStats[city].type == CT_Settlement) {
                if (pick == 0) {
                    goto found;
                }
                pick--;
            }
        }
    }
    for (int i = 0; i < CITY_COUNT; i++) {
        city = order[i];
        if (!(g_cityStats[city].flags & CF_Invisible) && (g_cityStats[city].flags & CF_HasPort)) {
            goto found;
        }
    }
    return;
found:
    g_cityStats[city].flags = g_cityStats[city].flags | CF_SpecialStranger;
}

void MarkRandomMission()
{
    int order[CITY_COUNT];
    ShuffleCities(order);
    int count = 0;
    int nation = rand() % NAT_Pirate;
    int city;
    for (int i = 0; i < CITY_COUNT; i++) {
        city = order[i];
        if (g_cityStats[city].type == CT_JesuitMission) {
            count++;
            if (g_cityStats[city].nation == nation) {
                goto found;
            }
        }
    }
    {
        int pick = rand1(count);
        for (int i = 0; i < CITY_COUNT; i++) {
            city = order[i];
            if (g_cityStats[city].type == CT_JesuitMission) {
                if (pick == 0) {
                    goto found;
                }
                pick--;
            }
        }
    }
    for (int i = 0; i < CITY_COUNT; i++) {
        city = order[i];
        if (!(g_cityStats[city].flags & CF_Invisible) && (g_cityStats[city].flags & CF_HasPort)) {
            goto found;
        }
    }
    return;
found:
    g_cityStats[city].flags = g_cityStats[city].flags | CF_SpecialAbbot;
}

NameRecord* TakeLocationName(int list, int index)
{
#ifdef PIRATES_DC
    if (list == NAT_Venice && IsDcEnabled(DC_Venice)) {
        return DcTakeVenetianName(index);
    }
#endif
    unsigned int taken = g_locationNamesUsed[list];
    if (taken < s_locationNamesAllTaken) {
        while (taken & (1 << index)) {
            index = (index + 1) % s_locationNamesPerList;
        }
        g_locationNamesUsed[list] = (1 << index) | taken;
    }
    return &g_locationNames[list * s_locationNamesPerList + index];
}

// Done on first use, inline wherever the generator tests a cell (not read by it).
static __forceinline void InitUnusedGeneratorLimits()
{
    if (g_unusedGeneratorLimit0 == -1) {
        g_unusedGeneratorLimit0 = 36;
        g_unusedGeneratorLimit1 = 43;
        g_unusedGeneratorLimit2 = 10;
    }
}

// The place's name is the name's text, gender and number.
static __forceinline void SetPlaceName(int city, const NameRecord* name)
{
    g_cityNames[city].text = name->text.m_chars;
    g_cityNames[city].gender = name->gender;
    g_cityNames[city].plural = name->plural;
}

void InitializeWorld(bool loaded)
{
    memcpy(g_cityStats, g_defaultCityStats, sizeof(g_cityStats));
    WaitCursor waitCursor;
    g_pSkyDome->m_pEntity->SetPosition(0.0f, 0.0f, g_skyDomeHeight);
    g_pSkyDome->m_pEntity->Update(0.0f);
    memset(g_heightMap, 0xff, sizeof(g_heightMap));
    memset(g_mapFlags, 0, sizeof(g_mapFlags));
    memset(g_featureMap, MFE_Uncharted, sizeof(g_featureMap));
#ifdef PIRATES_BUGFIX
    // The original keeps the flat spots: only PrepareTerrains (after a load) clears them, so a second new career in
    // one session levels the ground where the previous world's places and temples stood. A new world starts with
    // none, as in a fresh process (with none to delete this does nothing). The terrains still loaded from the previous
    // career (nothing unloads them on the way back to the main menu) are levelled by its spots and would never get
    // the new world's: they are dropped, to be read again when streamed in (none are loaded before a first career).
    g_pLandscapeManager->UnloadTerrains();
    g_pLandscapeManager->DeleteFlatSpots();
#endif
    for (MapQuest* quest = g_mapQuests; quest < g_mapQuests + MQ_MontalbansHideout + 1; quest++) {
        quest->xPosLo = 0;
    }
    memset(g_oldEventLog, 0xff, sizeof(g_oldEventLog));
    g_hintFlags = 0;
    g_unusedSavedValue = 0;
    g_gameFlags = 0;

    // The map data: land counts, heights, land directions.
    AssetStream stream;
    if (stream.Open("piratemap.dta", FM_Read, FF_None, FILE_STREAM_BUFFER_SIZE) == FR_Ok) {
        stream.Read(g_landCountMap, sizeof(g_landCountMap));
        stream.Close();
        if (stream.Open("piratemapz.dta", FM_Read, FF_None, FILE_STREAM_BUFFER_SIZE) == FR_Ok) {
            stream.Read(g_heightMap, sizeof(g_heightMap));
        }
        stream.Close();
        if (stream.Open("piratemap8.dta", FM_Read, FF_None, FILE_STREAM_BUFFER_SIZE) == FR_Ok) {
            stream.Read(g_landDirsMap, sizeof(g_landDirsMap));
        }
        stream.Close();
    } else {
        int cell = 0;
        short* height = g_heightMap;
        for (int xMed = 0; height < g_heightMap + MAP_WIDTH * MAP_HEIGHT; xMed += MED_PER_LO) {
            float x = (float)xMed;
            for (int yMed = 0; yMed < MAP_HEIGHT * MED_PER_LO; yMed += MED_PER_LO) {
                signed char dirs = (signed char)g_pLandscapeManager->ProbeLand(xMed, yMed, 2);
                g_landDirsMap[cell] = dirs;
                g_landCountMap[cell] = 0;
                for (int bit = 0; bit < s_fullLandCount; bit++) {
                    if (dirs & (1 << bit)) {
                        g_landCountMap[cell]++;
                    }
                }
                *height = (short)g_pLandscapeManager->GetGroundHeight(true, x, (float)yMed, true);
                cell++;
                height++;
            }
        }
        s_mapDataFile = _open("assets/data/piratemap.dta", _O_BINARY | _O_TRUNC | _O_CREAT | _O_RDWR);
        _write(s_mapDataFile, g_landCountMap, sizeof(g_landCountMap));
        _close(s_mapDataFile);
        s_mapDataFile = _open("assets/data/piratemap8.dta", _O_BINARY | _O_TRUNC | _O_CREAT | _O_RDWR);
        _write(s_mapDataFile, g_landDirsMap, sizeof(g_landDirsMap));
        _close(s_mapDataFile);
        s_mapDataFile = _open("assets/data/piratemapz.dta", _O_BINARY | _O_TRUNC | _O_CREAT | _O_RDWR);
        _write(s_mapDataFile, g_heightMap, sizeof(g_heightMap));
        _close(s_mapDataFile);
        s_mapDataFile = _open("assets/data/piratemap.txt", _O_BINARY | _O_TRUNC | _O_CREAT | _O_WRONLY);
        for (int y = 0; y < MAP_HEIGHT; y++) {
            char line[MAP_WIDTH + 1] = {0};
            for (int x = 0; x < MAP_WIDTH; x++) {
                line[x] = g_landCountMap[x * MAP_HEIGHT + y] + '0';
            }
            _write(s_mapDataFile, line, sizeof(line));
            line[0] = '\n';
            line[1] = '\r';
            _write(s_mapDataFile, line, 2);
        }
        _close(s_mapDataFile);
    }

    if (!loaded) {
        // The fixed cities, and the cities of the era.
        LoadCityLocations();
#ifdef PIRATES_DC
        DcSetUpBermuda();
#endif
        for (int i = 0; i < MAJOR_CITIES; i++) {
            CityLocation& location = g_cityLocations[i];
            CityStats& stats = g_cityStats[i];
            stats.xPosLo = (location.xPosMed + MED_PER_LO / 2) / MED_PER_LO;
            stats.yPosLo = (location.yPosMed + MED_PER_LO / 2) / MED_PER_LO;
            g_cities[i].shipLaunchDirection =
                (short)((((location.pierHeading + ANGLE_DEGREES(15)) >> 24) + 16) >> 5 & 7);
            if (!(stats.flags & CF_HasPort)) {
                stats.flags = stats.flags | CF_NoHarbour;
            }
        }
        // eras has a digit (base 16) per 20 years from 1600 for the eras; 0: the city is not there. This and the two
        // coast loops below take the major cities only; the places after them are generated further down.
        int eraShift = s_lastEra - (g_eraStartYear - s_firstEraYear) / s_yearsPerEra;
        for (int i = 0; i < MAJOR_CITIES; i++) {
            CityStats& stats = g_cityStats[i];
            int eras = stats.eras;
            for (int k = eraShift; k > 0; k--) {
                eras /= 16;
            }
            if (eras % 16 == 0) {
                stats.flags = stats.flags | CF_Invisible;
            }
            if (!(stats.flags & CF_Invisible)) {
                int cell = stats.xPosLo * MAP_HEIGHT + stats.yPosLo;
                if (g_landCountMap[cell] == 0) {
                    g_landCountMap[cell] = 1;
                }
                g_mapFlags[cell] = MF_HasCity;
                g_featureMap[cell] = MFE_City;
            }
        }
        // The coast distances are taken with the cities' cells and their neighbours as land.
        signed char* landCount = (signed char*)malloc(sizeof(g_landCountMap));
        memcpy(landCount, g_landCountMap, sizeof(g_landCountMap));
        for (int i = 0; i < MAJOR_CITIES; i++) {
            CityStats& stats = g_cityStats[i];
            if (!(stats.flags & (CF_Invisible | CF_NoHarbour))) {
                int x = stats.xPosLo;
                int y = stats.yPosLo;
                g_landCountMap[x * MAP_HEIGHT + y] = s_fullLandCount;
                for (int d = 0; d < DIR_COUNT; d++) {
                    g_landCountMap[(g_dirToXOffset[d] + x) * MAP_HEIGHT + g_dirToYOffset[d] + y] = s_fullLandCount;
                }
            }
        }
        InitializeMinDistFromCoastMap();
        memcpy(g_landCountMap, landCount, sizeof(g_landCountMap));
        free(landCount);
        for (int i = 0; i < MAJOR_CITIES; i++) {
            CityStats& stats = g_cityStats[i];
            if (!(stats.flags & (CF_Invisible | CF_NoHarbour))) {
                int x = stats.xPosLo;
                int y = stats.yPosLo;
                for (int d = 0; d < DIR_COUNT; d++) {
                    int cell = (g_dirToXOffset[d] + x) * MAP_HEIGHT + g_dirToYOffset[d] + y;
                    if (g_landCountMap[cell] < s_fullLandCount) {
                        g_distFromLandMap[cell] = 1;
                    }
                }
            }
        }
        for (int i = 0; i < s_fixedPlaces; i++) {
            g_cityStats[i].type = (eCityType)g_cityStats[i].nation;
        }

        // The minor places, each on land by the sea and away from the places before it; the nearest place's kind
        // decides what it is.
        int topPirateBases = 1;
#ifdef PIRATES_DC
        DcBeginSettlements();
#endif
        LoadLocationNames();
        for (int i = s_fixedPlaces; i < CITY_COUNT; i++) {
            bool placed;
            int x;
            int y;
            int nearestCity;
            for (int attempt = 0; attempt < s_placeAttempts; attempt++) {
                x = rand() % s_placeXRange + s_placeMinX;
                y = rand() % s_placeYRange + s_placeMinY;
                InitUnusedGeneratorLimits();
                placed = true;
                if (y > s_generatedMaxY) {
                    placed = false;
                }
                if (y < s_generatedMinY) {
                    placed = false;
                }
                if (y * 3 + x * 2 <= s_generatedCornerCut) {
                    placed = false;
                }
                int cell = x * MAP_HEIGHT + y;
                if (g_landCountMap[cell] < s_placeMinLandCount || g_heightMap[cell] == 0) {
                    placed = false;
                    continue;
                }
                if (!placed) {
                    continue;
                }
                if (x - y + g_hudHeight < g_hudWidth / 2) {
                    placed = false;
                }
                int waterSides = 0;
                for (int d = 0; d < DIR_COUNT; d += 2) {
                    if (g_landCountMap[(g_dirToXOffset[d] + x) * MAP_HEIGHT + g_dirToYOffset[d] + y] == 0) {
                        waterSides++;
                    }
                }
                if (waterSides == 0) {
                    placed = false;
                }
                int nearestDistance = 0xfff;
                nearestCity = -1;
                for (int other = 0; other < i; other++) {
                    int distance = GetRoughDistanceFromComponents(g_cityStats[other].xPosLo - x,
                                                                  g_cityStats[other].yPosLo - y);
                    if (distance < nearestDistance) {
                        nearestDistance = distance;
                        nearestCity = other;
                    }
                }
                if (nearestDistance < g_mapViewScale - attempt / 2000 + 2) {
                    placed = false;
                    continue;
                }
                if (placed) {
                    break;
                }
            }
            if (!placed) {
                break;
            }

            CityStats& stats = g_cityStats[i];
            CityLocation& location = g_cityLocations[i];
            stats.xPosLo = x;
            location.yPosMed = y * MED_PER_LO + MED_PER_LO / 2;
            stats.yPosLo = y;
            location.xPosMed = x * MED_PER_LO + MED_PER_LO / 2;
            stats.flags = CF_HasPort;
            stats.nation = NAT_Indian;
            g_pLandscapeManager->AddFeature(true, (float)location.xPosMed, (float)location.yPosMed, 5.0f,
                                               500.0f);
            switch (g_cityStats[nearestCity].type) {
                case CT_SpanishCity:
                    stats.nation = (char)((rand() % 3 != 0) + CT_JesuitMission);
                    break;
                case CT_EnglishCity:
                    stats.nation = rand() % 4 != 0 ? CT_Settlement : CT_PirateHaven;
                    break;
                case CT_FrenchCity:
                    stats.nation = (char)((rand() % 4 != 0) + CT_JesuitMission);
                    break;
                case CT_DutchCity:
                    stats.nation = rand() % 5 != 0 ? CT_Settlement : CT_PirateHaven;
                    break;
                case CT_PirateHaven:
                    stats.nation = rand() % 2 != 0 ? CT_IndianVillage : CT_Settlement;
                    break;
                case CT_IndianVillage:
                    stats.nation = rand() % 3 != 0 ? CT_Settlement : CT_PirateHaven;
                    break;
                case CT_JesuitMission:
                    stats.nation = (char)((rand() % 3 != 0) + CT_PirateHaven);
                    break;
                case CT_Settlement:
                    stats.nation = rand() % 3 != 0 ? CT_PirateHaven : CT_JesuitMission;
                    break;
            }
            if (topPirateBases < s_topPirateBases && i >= s_firstForcedHaven) {
                stats.nation = CT_PirateHaven;
            }
            stats.type = (eCityType)stats.nation;
            g_cities[i].sophistication = 0;
            switch (stats.type) {
                case CT_PirateHaven: {
                    stats.wealthLevel = rand() % 50;
                    stats.populationLevel = (unsigned char)(rand() % 5 + 2);
                    stats.treasure = rand() % 25;
                    SetPlaceName(i, TakeLocationName(stats.type, i % s_locationNamesPerList));
                    if (topPirateBases < s_topPirateBases
                        && (g_cityStats[GetClosestCity(x, y, ALL_NATIONS, ANY_DISTANCE,
                                                       CF_Invisible | CF_NoHarbour | CF_Inland)]
                                .flags & CF_HasPort)) {
                        g_topPirates[topPirateBases].baseCity = (short)i;
                        topPirateBases++;
                    }
                    break;
                }
                case CT_IndianVillage: {
                    stats.wealthLevel = rand() % 20;
                    stats.populationLevel = (unsigned char)(rand() % 10 + 2);
                    int size = rand() % 10;
                    stats.treasure = size * size;
                    SetPlaceName(i, TakeLocationName(stats.type, i % s_locationNamesPerList));
                    stats.flags = stats.flags | CF_FriendlyToPlayer;
                    break;
                }
                case CT_JesuitMission: {
                    stats.wealthLevel = 100;
                    stats.populationLevel = (unsigned char)(rand() % 3 + 1);
                    int size = rand() % 20;
                    stats.treasure = size * size;
                    SetPlaceName(i, TakeLocationName(stats.type, i % s_locationNamesPerList));
                    stats.flags = stats.flags | CF_FriendlyToPlayer;
                    break;
                }
                case CT_Settlement: {
                    char nation;
                    if (nearestCity < MAJOR_CITY_COUNT && rand() % 3 != 0) {
                        nation = g_cityStats[nearestCity].nation;
                    } else {
#ifdef PIRATES_DC
                        nation = (char)(IsDcEnabled(DC_Venice) ? DcRandomSettlementNation() : rand() % 3 + NAT_English);
#else
                        nation = (char)(rand() % 3 + NAT_English);
#endif
                    }
#ifdef PIRATES_DC
                    if (IsDcEnabled(DC_Venice)) {
                        nation = (char)DcSettlementNation(nation);
                    }
#endif
                    g_cities[i].sophistication = 50;
                    stats.nation = nation;
                    stats.wealthLevel = 100;
                    stats.populationLevel = (unsigned char)(rand() % 8 + 2);
                    stats.treasure = rand() % 20;
                    SetPlaceName(i, TakeLocationName(stats.nation, i % s_locationNamesPerList));
                    break;
                }
            }
            int cell = x * MAP_HEIGHT + y;
            g_mapFlags[cell] |= MF_HasCity;
            g_featureMap[cell] = MFE_City;
        }
        MarkRandomSettlement();
        MarkRandomMission();

        // The map's features: named landmarks on the coast, treasure temples inland.
        int phase = rand() % 100;
        for (int x = 1; x < MAP_WIDTH - 1; x++) {
            for (int y = 1; y < MAP_HEIGHT - 1; y++) {
                InitUnusedGeneratorLimits();
                bool open = true;
                if (y > s_generatedMaxY) {
                    open = false;
                }
                if (y < s_generatedMinY) {
                    open = false;
                }
                if (x * 2 + y * 3 <= s_generatedCornerCut) {
                    open = false;
                }
                for (int d = 0; d < DIR_COUNT; d++) {
                    if (g_featureMap[(g_dirToXOffset[d] + x) * MAP_HEIGHT + g_dirToYOffset[d] + y] > 0) {
                        open = false;
                    }
                }
                int cell = x * MAP_HEIGHT + y;
#ifdef PIRATES_MODERN
                // Gameplay fix: the original skips the land-count-9 cells here, the only ones the temples below are
                // placed on, so no world has a treasure temple; the fix lets them through (the landmarks need 4 or
                // less and are not affected, but the temples' rand() calls shift every roll after them).
                if (!open || (g_landCountMap[cell] == s_fullLandCount && !IsFixEnabled(FIX_TreasureTemples))) {
                    continue;
                }
#else
                if (!open || g_landCountMap[cell] == s_fullLandCount) {
                    continue;
                }
#endif
                int location = y * MAP_WIDTH + x;
                int seed = x + y * 5 + phase;
                if (g_landCountMap[cell] <= s_landmarkMaxLandCount && g_landCountMap[cell] != 0
                    && seed % s_landmarkSpacing == 0 && g_heightMap[cell] == 0) {
                    char landmarkKinds[s_landmarkKinds] = {
                        0, 2, 8, 0x20, 6, 9, 0x12, 0x21, 0x18, 0x24, 0x16, 0x19, 0x25,
                    };
                    g_featureMap[cell] = MFE_NamedLandmark;
                    AddOrUpdateOldEventLog(0, location, landmarkKinds[rand() % s_landmarkKinds]);
                }
                // Never true in the original: the cell was tested for 9 above.
                if (g_landCountMap[cell] == s_fullLandCount
                    && (g_landCountMap[cell - 1] <= s_placeMinLandCount
                        || g_landCountMap[cell + 1] <= s_placeMinLandCount)
                    && seed % s_templeSpacing == 0
#ifdef PIRATES_MODERN
                    // Gameplay fix (TreasureTemples; only reached with it on): not on a place's own cell. The open
                    // test above looks only at the neighbours, and 13 cities stand on all-land cells; a temple
                    // there would take the city's feature until RefreshMapQuestFeatures gives it back.
                    && g_featureMap[cell] <= 0
#endif
                ) {
                    short groundHeight = g_heightMap[cell];
                    g_featureMap[cell] = MFE_TreasureTemple;
                    g_pLandscapeManager->AddFeature(true, x * 1000.0f, y * 1000.0f, (float)groundHeight, 500.0f);
                    AddOrUpdateOldEventLog(0, location, rand() % s_featureKinds);
                }
            }
        }
    }

    g_flagModels[NAT_Pirate]->GetRoot();
    for (int nation = NAT_Spanish; nation <= NAT_Pirate; nation++) {
#ifdef PIRATES_BUGFIX
        // The original clones again for every world and keeps the previous clones (nothing else refers to them).
        delete g_flagModelClones[nation];
#endif
        g_flagModelClones[nation] = g_flagModels[nation]->Clone(true);
        g_flagModelClones[nation]->m_pParent = g_spInterfaceRoot;
    }
    // The ship models' crew, gunports and cannon are shown by the sea battle as it needs them.
#ifdef PIRATES_DC
    // With the Carrack's and the Galleass's (the 2004 patch left it out of this loop); a kind whose feature is off
    // has no model loaded, and its slot is skipped.
    for (SceneModel* model = g_shipTypeModels; model < g_shipTypeModels + DcShipKindCount(); model++) {
        if (model->m_pRoot == NULL) {
            continue;
        }
#else
    for (SceneModel* model = g_shipTypeModels; model < g_shipTypeModels + SHIP_KINDS; model++) {
#endif
        ShowNumberedNodes(model->GetRoot(), "D_Crew_", s_crewNodes, -1, -1);
        ShowNumberedNodes(model->GetRoot(), "gunport_p_", s_gunportNodes, -1, -1);
        ShowNumberedNodes(model->GetRoot(), "gunport_s_", s_gunportNodes, -1, -1);
        ShowNumberedNodes(model->GetRoot(), "cannon_p_", s_cannonNodes, -1, -1);
        ShowNumberedNodes(model->GetRoot(), "cannon_s_", s_cannonNodes, -1, -1);
    }
}

#ifdef PIRATES_BUGFIX
// Puts the named landmarks back in a world that has none and no temples: ChooseMapQuestSite can never site a
// buried-treasure map in one (it looks for a landmark within s_mapQuestLandmarkRange of the X, and retries
// forever when there is none to find — the tavern's Mysterious Traveler hangs the game on it). The generation
// pass's landmark test, on the world's own maps, with the same seeds; the temples are not restored: they level
// the ground where they stand (AddFeature above), and the original's worlds had none. Does nothing when the
// world has a landmark or a temple already.
void RepairMissingLandmarks()
{
    for (int cell = 0; cell < MAP_WIDTH * MAP_HEIGHT; cell++) {
        if (g_featureMap[cell] == MFE_NamedLandmark || g_featureMap[cell] == MFE_TreasureTemple) {
            return;
        }
    }
    char landmarkKinds[s_landmarkKinds] = {
        0, 2, 8, 0x20, 6, 9, 0x12, 0x21, 0x18, 0x24, 0x16, 0x19, 0x25,
    };
    int phase = rand() % 100;
    for (int x = 1; x < MAP_WIDTH - 1; x++) {
        for (int y = 1; y < MAP_HEIGHT - 1; y++) {
            bool open = true;
            if (y > s_generatedMaxY || y < s_generatedMinY || x * 2 + y * 3 <= s_generatedCornerCut) {
                open = false;
            }
            for (int d = 0; d < DIR_COUNT; d++) {
                if (g_featureMap[(g_dirToXOffset[d] + x) * MAP_HEIGHT + g_dirToYOffset[d] + y] > 0) {
                    open = false;
                }
            }
            int cell = x * MAP_HEIGHT + y;
            if (!open || g_landCountMap[cell] == 0 || g_landCountMap[cell] > s_landmarkMaxLandCount
                || g_heightMap[cell] != 0 || (x + y * 5 + phase) % s_landmarkSpacing != 0) {
                continue;
            }
            g_featureMap[cell] = MFE_NamedLandmark;
            AddOrUpdateOldEventLog(0, y * MAP_WIDTH + x, landmarkKinds[rand() % s_landmarkKinds]);
        }
    }
}
#endif
