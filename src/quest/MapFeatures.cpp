#include "quest/MapFeatures.h"

#include <stdlib.h>
#include <string.h>

#include "core/TextFormat.h"
#include "game/CityQueries.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "sailing/WorldLocations.h"

static const int s_mapFeatureCells = sizeof(g_featureMap);
static const int s_mapQuestCount = sizeof(g_mapQuests) / sizeof(g_mapQuests[0]);
static const int s_mapQuestFeatureCount = sizeof(g_mapQuests[0].mapFeaturesXLo) / sizeof(g_mapQuests[0].mapFeaturesXLo[0]);
// Feature 0 of a quest's map is its landmark, feature 1 its X; ChooseMapQuestSite adds scenery up to here.
static const int s_mapQuestSceneryEnd = 12;
static const int s_mapQuestSceneryTries = 100;
// The scenery is drawn this far around the middle of the X and the landmark.
static const int s_mapQuestSceneryRange = 4;
static const int s_mapQuestLandmarkCount = 1;
// A cell whose 3 x 3 block is all land; its diagonal neighbours must be at least half land.
static const int s_mapQuestInland = 9;
static const int s_mapQuestMostlyLand = 5;
// The X stays this far (in med units, 1000 to a cell) from the map's edges.
static const int s_mapQuestEdgeMed = 15000;
static const int s_mapQuestMaxYMed = 280000;
static const int s_mapQuestMaxXMed = 437300;
// The landmark: farther than this from the X, and no farther than s_mapQuestLandmarkRange (or the tries allow).
static const int s_mapQuestLandmarkMinDistance = 4;
static const int s_mapQuestLandmarkRange = 9;
static const int s_mapQuestNoDistance = 0x7fff;
// After this many tries any feature will do as the landmark, not only a named landmark or a temple.
static const int s_mapQuestAnyLandmarkTries = 100000;
static const int s_mapQuestTriesPerDistance = 1000;

// The scenery kinds: MFE_IncaTemple onwards.
static const int s_mapSceneryKinds = 9;

// Names of the rock kinds by an older numbering; only MFE_ArchRock (24) can reach them.
enum eRockVariant {
    RV_ArchRock = 24,
    RV_HorseshoeRock = 25,
    RV_ArchRock2 = 26,
    RV_StoneHead = 27,
    RV_DesertedCabin = 28,
};

static const int s_mapTreasureWords = 20;
static const int s_mapRockWords = 7;

void RefreshMapQuestFeatures()
{
    for (int quest = 0; quest < s_mapQuestCount; ++quest) {
        MapQuest& site = g_mapQuests[quest];
        if (site.xPosLo == 0) {
            continue;
        }
        signed char& x = g_featureMap[site.xPosLo * MAP_HEIGHT + site.yPosLo];
        if (x != MFE_TreasureX) {
            x = MFE_TreasureX;
        }
        for (int i = 1; i < s_mapQuestFeatureCount; ++i) {
            if (site.mapFeaturesXLo[i] == -1) {
                continue;
            }
            int cell = site.mapFeaturesXLo[i] * MAP_HEIGHT + site.mapFeaturesYLo[i];
            if (!(g_mapFlags[cell] & MF_HasCity)
                && GetCityAtPosition(site.mapFeaturesXLo[i], site.mapFeaturesYLo[i]) == -1) {
                continue;
            }
            g_featureMap[cell] = MFE_City;
            if (i < s_mapQuestFeatureCount - 1) {
                size_t following = (s_mapQuestFeatureCount - 1 - i) * sizeof(site.mapFeaturesXLo[0]);
                memmove(&site.mapFeaturesXLo[i], &site.mapFeaturesXLo[i + 1], following);
                memmove(&site.mapFeaturesYLo[i], &site.mapFeaturesYLo[i + 1], following);
                site.mapFeaturesXLo[s_mapQuestFeatureCount - 1] = -1;
                site.mapFeaturesYLo[s_mapQuestFeatureCount - 1] = -1;
                --i;
            }
        }
    }
    for (int row = 0; row < s_mapFeatureCells; row += MAP_HEIGHT) {
        for (int y = 0; y < MAP_HEIGHT; ++y) {
            if ((g_mapFlags[row + y] & MF_HasCity) && g_featureMap[row + y] != MFE_City) {
                g_featureMap[row + y] = MFE_City;
            }
        }
    }
}

void ChooseMapQuestSite(int quest, int nearXPosLo, int nearYPosLo)
{
#ifdef PIRATES_BUGFIX
    // A world with no landmarks at all can never pass the search below, and the retry never ends; put the named
    // landmarks back first (does nothing on a world that has any). Before the snapshot below, so the repaired
    // landmarks are in it and the restore at the end keeps them.
    RepairMissingLandmarks();
#endif
    int attempts = 0;
    char* savedFeatures = (char*)malloc(s_mapFeatureCells);
    memcpy(savedFeatures, g_featureMap, s_mapFeatureCells);
    MapQuest& site = g_mapQuests[quest];
    int x;
    int y;
    bool bLandmarkFound;

retry:
    memset(&site, -1, sizeof(site));
    ++attempts;
    memset(site.unused118, 0, sizeof(site.unused118));
    for (;;) {
        x = rand() % MAP_WIDTH;
        y = rand() % MAP_HEIGHT;
        ++attempts;
        int cell = x * MAP_HEIGHT + y;
        bool bInland = g_landCountMap[cell] == s_mapQuestInland
                       && g_landCountMap[cell + MAP_HEIGHT + 1] >= s_mapQuestMostlyLand
                       && g_landCountMap[cell - MAP_HEIGHT - 1] >= s_mapQuestMostlyLand
                       && g_landCountMap[cell + MAP_HEIGHT - 1] >= s_mapQuestMostlyLand
                       && g_landCountMap[cell - MAP_HEIGHT + 1] >= s_mapQuestMostlyLand;
        if (y * 1000 < s_mapQuestEdgeMed || x * 1000 < s_mapQuestEdgeMed || y * 1000 > s_mapQuestMaxYMed
            || x * 1000 > s_mapQuestMaxXMed || !bInland) {
            continue;
        }
        if (quest < MQ_LostCity
            && GetRoughDistanceFromComponents(x - nearXPosLo, y - nearYPosLo)
                   > attempts / s_mapQuestTriesPerDistance + (g_difficulty + (quest + 1) * 3) * 10) {
            continue;
        }
        if (g_featureMap[cell] > 0) {
            continue;
        }
        // The lost city and Montalban's hideout lie on the near side of Campeche's diagonal.
        if (quest >= MQ_LostCity
            && x + y > g_cityStats[C_Campeche].xPosLo + g_cityStats[C_Campeche].yPosLo) {
            continue;
        }
        break;
    }
    {
        bool bClear = true;
        for (int dir = 0; dir < DIR_COUNT; ++dir) {
            if (g_featureMap[(x + g_dirToXOffset[dir]) * MAP_HEIGHT + y + g_dirToYOffset[dir]] > 0) {
                bClear = false;
            }
        }
        if (!bClear) {
            goto retry;
        }
    }
    site.xPosLo = x;
    site.yPosLo = y;
    g_featureMap[x * MAP_HEIGHT + y] = MFE_Uncharted;

    {
        int landmarks = 0;
        bLandmarkFound = false;
        do {
            int bestX = -1;
            int bestY;
            int bestDistance = s_mapQuestNoDistance;
            for (int lx = 0; lx < MAP_WIDTH; ++lx) {
                for (int ly = 0; ly < MAP_HEIGHT; ++ly) {
                    signed char feature = g_featureMap[lx * MAP_HEIGHT + ly];
                    if (feature > 0 && feature != MFE_TreasureX && feature != MFE_City
                        && !(g_mapFlags[lx * MAP_HEIGHT + ly] & MF_HasCity)
                        && (feature == MFE_NamedLandmark || feature == MFE_TreasureTemple
                            || attempts >= s_mapQuestAnyLandmarkTries)) {
                        int distance = GetRoughDistanceFromComponents(lx - x, ly - y);
                        if (distance > s_mapQuestLandmarkMinDistance && distance < bestDistance) {
                            bestDistance = distance;
                            bestX = lx;
                            bestY = ly;
                        }
                    }
                }
            }
            if (bestDistance > s_mapQuestLandmarkRange && quest < MQ_LostCity) {
                goto retry;
            }
            if (landmarks == 0 && bestDistance >= attempts / s_mapQuestTriesPerDistance + 10) {
                goto retry;
            }
            if (bestX != -1) {
                g_featureMap[bestX * MAP_HEIGHT + bestY] = MFE_Uncharted;
                bLandmarkFound = true;
                site.landmarkXPosLo[landmarks] = bestX;
                site.landmarkYPosLo[landmarks] = bestY;
                ++landmarks;
            }
        } while (landmarks < s_mapQuestLandmarkCount);
    }
    memcpy(g_featureMap, savedFeatures, s_mapFeatureCells);
    if (!bLandmarkFound) {
        goto retry;
    }

    int landmarkX = site.landmarkXPosLo[0];
    int landmarkY = site.landmarkYPosLo[0];
    site.mapFeaturesXLo[0] = landmarkX;
    site.mapFeaturesYLo[0] = landmarkY;
    site.mapFeaturesXLo[1] = site.xPosLo;
    site.mapFeaturesYLo[1] = site.yPosLo;
    int signX = Sign(site.xPosLo - landmarkX);
    int signY = Sign(site.yPosLo - landmarkY);
    site.treasureDirXPlus = __max(signX, 0);
    site.treasureDirXMinus = __min(signX, 0);
    site.treasureDirYPlus = __max(signY, 0);
    site.treasureDirYMinus = __min(signY, 0);
    site.flags = MQF_MissingNWCorner | MQF_MissingNECorner | MQF_MissingSECorner | MQF_MissingSWCorner;

    for (int n = 2; n < s_mapQuestSceneryEnd; ++n) {
        int tries = 0;
        int sx;
        int sy;
        for (;;) {
            sx = rand() % (2 * s_mapQuestSceneryRange + 1) - s_mapQuestSceneryRange
                 + (site.xPosLo + site.landmarkXPosLo[0]) / 2;
            sy = rand() % (2 * s_mapQuestSceneryRange + 1) - s_mapQuestSceneryRange
                 + (site.landmarkYPosLo[0] + site.yPosLo) / 2;
            int cell = sx * MAP_HEIGHT + sy;
            signed char feature = g_featureMap[cell];
            if (feature == MFE_NamedLandmark || feature == MFE_TreasureTemple) {
                break;
            }
            int neighbours = g_featureMap[cell + 1] > 0 ? 1 : 0;
            if (g_featureMap[cell - 1] > 0) {
                ++neighbours;
            }
            if (g_featureMap[cell + MAP_HEIGHT] > 0) {
                ++neighbours;
            }
            if (g_featureMap[cell - MAP_HEIGHT] > 0) {
                ++neighbours;
            }
            if (++tries > s_mapQuestSceneryTries) {
                break;
            }
            if (g_landCountMap[cell] >= s_mapQuestMostlyLand && feature <= 0 && neighbours < 1) {
                break;
            }
        }
        if (tries > s_mapQuestSceneryTries) {
            break;
        }
        signed char& scenery = g_featureMap[sx * MAP_HEIGHT + sy];
        if (scenery != MFE_NamedLandmark && scenery != MFE_TreasureTemple) {
            int draw = n;
            for (;;) {
                scenery = (char)(draw % s_mapSceneryKinds + MFE_IncaTemple);
                if (scenery != MFE_PalmTrees && scenery != MFE_DesertedCabin2) {
                    break;
                }
                draw = rand();
            }
        }
        site.mapFeaturesXLo[n] = sx;
        site.mapFeaturesYLo[n] = sy;
    }
    g_featureMap[site.xPosLo * MAP_HEIGHT + site.yPosLo] = MFE_TreasureX;
    free(savedFeatures);
}

bool IsMapQuestFeature(int xPosLo, int yPosLo)
{
    for (int quest = 0; quest < s_mapQuestCount; ++quest) {
        const MapQuest& site = g_mapQuests[quest];
        if (site.xPosLo == 0) {
            continue;
        }
        for (int i = 1; i < s_mapQuestFeatureCount; ++i) {
            if (site.mapFeaturesXLo[i] != -1 && site.mapFeaturesXLo[i] == xPosLo
                && site.mapFeaturesYLo[i] == yPosLo) {
                return true;
            }
        }
    }
    return false;
}

void RemoveMapQuestAt(int xPosLo, int yPosLo)
{
    int quest = 0;
    for (int i = 0; i < s_mapQuestCount; ++i) {
        if (g_mapQuests[i].xPosLo == xPosLo && g_mapQuests[i].yPosLo == yPosLo) {
            quest = i;
        }
    }
    g_featureMap[xPosLo * MAP_HEIGHT + yPosLo] = MFE_None;
    MapQuest& site = g_mapQuests[quest];
    for (int i = 1; i < s_mapQuestFeatureCount; ++i) {
        int x = site.mapFeaturesXLo[i];
        if (x != -1) {
            int y = site.mapFeaturesYLo[i];
            site.mapFeaturesYLo[i] = -1;
            site.mapFeaturesXLo[i] = -1;
            if (!IsMapQuestFeature(x, y)) {
                g_featureMap[x * MAP_HEIGHT + y] = MFE_None;
            }
        }
    }
    site.xPosLo = 0;
}

int DescribeMapFeature(eMapFeature defaultFeature, int xPosLo, int yPosLo, eMapQuestType mapQuestType)
{
    // Which treasure and which rock a cell's name uses.
    int variant = (xPosLo * 33 + yPosLo * 47) % 1000;
    g_strBuffer[0] = '\0';
    signed char cell = g_featureMap[xPosLo * MAP_HEIGHT + yPosLo];
    int feature = defaultFeature;
    if (cell > 0) {
        feature = cell;
    }
    switch (feature) {
        case MFE_City:
            g_textFormatter.SetText("@CITYNAME", g_cityNames[GetCityAtPosition(xPosLo, yPosLo)]);
            return MFI_Building;
        case MFE_NamedLandmark:
            g_textFormatter.SetText("@TREASURE @ROCK", variant % s_mapTreasureWords,
                              variant / s_mapTreasureWords % s_mapRockWords);
            return MFI_NamedLandmark;
        case MFE_TreasureX:
            switch (mapQuestType) {
                case MQ_LostRelative:
                    g_textFormatter.SetText("Lost @RELATIVE!", g_player.nRelativesFound);
                    return MFI_Treasure;
                case MQ_LostCity:
                    g_textFormatter.SetText("Lost City of the @LOSTCITY!", g_player.nLostCitiesFound);
                    return MFI_Treasure;
                case MQ_MontalbansHideout:
                    g_textFormatter.SetText("Montalban's Hideout");
                    return MFI_Treasure;
                default:
                    g_textFormatter.SetText("@TOP10's Treasure!", g_topPirateNames[g_mapQuests[MQ_BuriedTreasure].topPirate]);
                    return MFI_Treasure;
            }
        case MFE_TreasureTemple:
            g_textFormatter.SetText("@TREASURE @TEMPLE", variant % s_mapTreasureWords,
                              variant / s_mapTreasureWords % s_mapRockWords);
            return MFI_Temple;
        case MFE_IncaTemple:
            g_textFormatter.SetText("Inca Temple");
            return MFI_Temple;
        case MFE_DesertedCabin1:
        case MFE_DesertedCabin2:
            g_textFormatter.SetText("Deserted Cabin");
            return MFI_Building;
        case MFE_Geyser:
            g_textFormatter.SetText("Geyser");
            return MFI_Geyser;
        case MFE_DeadTrees:
            switch (yPosLo % 3) {
                case 0:
                    g_textFormatter.SetText("Dead Tree");
                    break;
                case 1:
                    g_textFormatter.SetText("2 Dead Trees");
                    break;
                case 2:
                    g_textFormatter.SetText("3 Dead Trees");
                    break;
            }
            return MFI_Trees;
        case MFE_ArchRock:
            switch (cell) {
                case RV_ArchRock:
                case RV_ArchRock2:
                    g_textFormatter.SetText("Arch rock");
                    break;
                case RV_HorseshoeRock:
                    g_textFormatter.SetText("Horseshoe rock");
                    break;
                case RV_StoneHead:
                    g_textFormatter.SetText("Stone Head");
                    break;
                case RV_DesertedCabin:
                    g_textFormatter.SetText("Deserted cabin");
                    break;
            }
            return MFI_Rock;
        case MFE_PalmTrees:
            switch (yPosLo % 3) {
                case 0:
                    g_textFormatter.SetText("Palm Tree");
                    break;
                case 1:
                    g_textFormatter.SetText("2 Palm Trees");
                    break;
                case 2:
                    g_textFormatter.SetText("3 Palm Trees");
                    break;
            }
            return MFI_Trees;
        case MFE_StoneHead:
            g_textFormatter.SetText("Stone Head");
            return MFI_StoneHead;
        case MFE_TotemPole:
            g_textFormatter.SetText("Indian Totem");
            return MFI_TotemPole;
        default:
            return MFI_Tree;
    }
}
