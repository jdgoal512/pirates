#include "game/CityEconomy.h"

#include <new>
#include <stdlib.h>

#include <NiMain.h>
#include <NiTStringMap.h>

#include "audio/SceneSounds.h"
#include "core/Angles.h"
#include "core/AssetIndex.h"
#include "core/IniFile.h"
#include "core/TextFormat.h"
#include "duel/Duel.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/NameKeyboard.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "menu/IntroScene.h"
#include "menu/PauseMenu.h"
#include "pedia/Pedia.h"
#include "platform/MovieAndGamepad.h"
#include "platform/WinMain.h"
#include "render/GameCamera.h"
#include "render/HudDraw.h"
#include "render/ModelParts.h"
#include "render/Renderer.h"
#include "render/SceneGraph.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/ScreenShot.h"
#include "render/Sky.h"
#include "render/TimedEffects.h"
#include "render/Wake.h"
#include "render/Water.h"
#include "render/WaterSparkle.h"
#include "sailing/SeaLife.h"
#include "terrain/LandscapeConfig.h"
#include "terrain/LandscapeStreaming.h"
#include "terrain/LandscapeTypes.h"
#include "terrain/TerrainShader.h"
#include "ui/FFont.h"

// Pirate havens grow their pool of recruits towards this, exclusive.
static const int PIRATE_HAVEN_RECRUIT_LIMIT = 26;

// The price curve's angle: a 240th of a full turn per population level, a quarter turn at most.
static const int PRICE_CURVE_HEADING_STEP = 0x1111111;
static const int PRICE_CURVE_MAX_LEVEL = 60;

// Every update pulls the major cities' wealth towards this average.
static const int TARGET_AVERAGE_WEALTH = 100;
static const int MAX_WEALTH_LEVEL = 199;
static const int MAX_SHOP_STOCK = 99;

static const float QUARTER_PI = 0.7853982f;

// The duel stages over open water: they get the scene lights (and lose "standing_water" on slow machines).
static bool IsLitDuelLocation() {
    return g_duelLocation == DST_ShipDeck1 || g_duelLocation == DST_ShipDeck2
        || g_duelLocation == DST_ShipDeck3 || g_duelLocation == DST_Ramparts;
}

void UnloadLandscapeForDuel() {
    LandscapeManager* controller = g_pLandscapeManager;
    NiPoint3 farAway(-200000.0f, -200000.0f, 0.0f);
    controller->m_pStreamController->UnloadAllCells();
    controller->m_pStreamController->SetControlMode(0);
    controller->m_pStreamController->Update(&farAway);
    controller->m_bActive = false;
    LoadKeypadModels(KPL_Duel);
}

void ReloadLandscapeAfterDuel() {
    LandscapeManager* controller = g_pLandscapeManager;
    controller->m_framesSinceStreaming = 10;
    controller->m_pStreamController->Update(NULL);
    controller->m_pStreamController->RefreshAllLandscapes();
    controller->m_bActive = true;
    StopDuelSounds(g_duelLocation);
}

void AttachStageLights(SceneModel* stage) {
    if (IsLitDuelLocation()) {
        if (g_bIsSlowMachine) {
            DetachObjectsNamed(stage->GetRoot(), "standing_water", 14);
            DetachEnvironmentMaps(stage->GetRoot());
            NiAVObject* object = stage->GetRoot();
            if (object != 0 && NiIsKindOf(NiNode, object)) {
                NiNode* node = NiDynamicCast(NiNode, object);
                for (int i = node->GetArrayCount() - 1; i >= 0; --i) {
                    NiAVObject* child = node->GetAt(i);
                    if (child != 0) {
                        RemoveTextureMap(child, TM_GLOSS);
                    }
                }
            }
            NiTexturingProperty* texturing =
                static_cast<NiTexturingProperty*>(object->GetProperty(NiProperty::TEXTURING));
            if (texturing != 0) {
                texturing->SetGlossMap(NULL);
            }
            stage->GetRoot()->Update(0.0f, true);
            stage->GetRoot()->UpdateEffects();
        }
        g_pSceneLight->SetSwitch(true);
        g_pAmbientLight->SetSwitch(true);
        g_pSceneLight->AttachAffectedNode(g_spWaterRoot);
        g_pAmbientLight->AttachAffectedNode(g_spWaterRoot);
        {
            NiNodePtr water = g_pWater->m_spBasin;
            g_pSceneLight->AttachAffectedNode(water);
        }
        {
            NiNodePtr water = g_pWater->m_spBasin;
            g_pAmbientLight->AttachAffectedNode(water);
        }
    }
    stage->GetRoot();
    stage->SetLitNode(g_spActorRoot);
    stage->SetLitNode(g_spCutsceneRoot);
    stage->SetLitNode(g_spSetRoot);
    g_bUpdateEffects = 1;
}

void DetachStageLights(SceneModel* stage) {
    stage->ClearLitNode(g_spSetRoot);
    stage->ClearLitNode(g_spCutsceneRoot);
    stage->ClearLitNode(g_spActorRoot);
    if (IsLitDuelLocation()) {
        g_pSceneLight->DetachAffectedNode(g_spWaterRoot);
        g_pAmbientLight->DetachAffectedNode(g_spWaterRoot);
        {
            NiNodePtr water = g_pWater->m_spBasin;
            g_pSceneLight->DetachAffectedNode(water);
        }
        {
            NiNodePtr water = g_pWater->m_spBasin;
            g_pAmbientLight->DetachAffectedNode(water);
        }
    }
}

void DrawHudTextCentred(const char* text, int x, int y, int colour, FFont* font) {
    DrawHudText(font, text, x, y, g_hudTextSize, colour, HUD_ALIGN_CENTRED, -1, 0);
}

NiPoint3 SwapLightDirection(const NiPoint3& direction) {
    NiPoint3 previous = g_lightDirection;
    g_lightDirection = direction;
    return previous;
}

// Prices of the seven goods (gold is always 1) from the town's size and wealth against the averages of the major
// cities; some ports have specialties.
void SetGoodPrices(int cityIndex) {
    City& c = g_cities[cityIndex];
    const CityStats& stats = g_cityStats[cityIndex];
    int population = stats.populationLevel;
    c.goodPrices[GT_Gold] = 1;
    int level = population;
    if (level < 0) {
        level = 0;
    } else if (level > PRICE_CURVE_MAX_LEVEL) {
        level = PRICE_CURVE_MAX_LEVEL;
    }
    int curve = SafeGetAxisAlignedDistance(level * PRICE_CURVE_HEADING_STEP, 200);
    int wealth = stats.wealthLevel;
    c.goodPrices[GT_Food] = (short)(curve / 20 + 3);
    c.goodPrices[GT_Luxuries] = (short)(337500 / (wealth + 50) / (250 - curve));
    c.goodPrices[GT_Goods] = (short)(2000 / (wealth + curve + 100));
    c.goodPrices[GT_Spice] = (short)(wealth / (curve / 20 + 10) + 4);
    int curveTenth = curve / 10;
    if (curveTenth < 0) {
        curveTenth = 0;
    } else if (curveTenth > 15) {
        curveTenth = 15;
    }
    wealth = stats.wealthLevel;
    c.goodPrices[GT_Sugar] = (short)(wealth / (25 - curveTenth) + 2);

    int populationRatio = population * 100 / g_avgMajorCityPopulationLevel;
    if (populationRatio < 10) {
        populationRatio = 10;
    } else if (populationRatio > 200) {
        populationRatio = 200;
    }
    int wealthRatio = wealth * 100 / g_avgMajorCityWealthLevel;
    if (wealthRatio < 10) {
        wealthRatio = 10;
    } else if (wealthRatio > 200) {
        wealthRatio = 200;
    }
    int staples = (wealthRatio * 3 + 300) * 2;
    int fineGoods = (wealthRatio + 50) * 16;
    short food = (short)(staples / 200);
    c.goodPrices[GT_Food] = food;
    short luxuries = (short)(fineGoods / (populationRatio + 80) + 2);
    c.goodPrices[GT_Luxuries] = luxuries;
    short goods = (short)(staples / (populationRatio + 80));
    c.goodPrices[GT_Goods] = goods;
    short spice = (short)(fineGoods / (290 - populationRatio) + 2);
    c.goodPrices[GT_Spice] = spice;
    short sugar = (short)(staples / (290 - populationRatio));
    c.goodPrices[GT_Sugar] = sugar;
    int garrison = stats.garrisonLevel + 10;
    if (garrison < 0) {
        garrison = 0;
    }
    c.goodPrices[GT_Cannons] = (short)(50 / (garrison + 1));

    switch (cityIndex) {
    case C_Antigua:
        c.goodPrices[GT_Goods] = goods - goods / 3;
        break;
    case C_Barbados:
    case C_StKitts:
        c.goodPrices[GT_Spice] = spice + spice / 2;
        break;
    case C_Campeche:
        c.goodPrices[GT_Sugar] = sugar + sugar / 2;
        break;
    case C_Cumana:
    case C_Guadeloupe:
    case C_PetitGoave:
    case C_PortDePaix:
        c.goodPrices[GT_Goods] = goods + goods / 2;
        break;
    case C_Curacao:
        c.goodPrices[GT_Spice] = spice + spice / 3;
        c.goodPrices[GT_Sugar] = sugar + sugar / 3;
        break;
    case C_Eleuthera:
    case C_SantoDomingo:
        c.goodPrices[GT_Luxuries] = luxuries + luxuries / 2;
        break;
    case C_Gibraltar:
        c.goodPrices[GT_Luxuries] = luxuries + (10 - luxuries) / 2;
        break;
    case C_Montserrat:
    case C_SantaMarta:
    case C_VillaHermosa:
        c.goodPrices[GT_Food] = food - food / 2;
        break;
    case C_SanJuan:
    case C_Santiago:
        c.goodPrices[GT_Spice] = spice + spice / 3;
        c.goodPrices[GT_Sugar] = sugar + sugar / 3;
        // fall through
    case C_Maracaibo:
    case C_PuertoPrincipe:
    case C_StEustatius:
    case C_VeraCruz:
        c.goodPrices[GT_Luxuries] = luxuries + luxuries / 3;
        c.goodPrices[GT_Goods] = goods + goods / 3;
        break;
    }
}

eCityRank GetCityRank(int cityIndex) {
    const CityStats& stats = g_cityStats[cityIndex];
    if (cityIndex > MAJOR_CITY_COUNT) {
        return (eCityRank)(stats.type + CL_TradingPost);
    }
    int population = stats.populationLevel;
    int wealth = stats.wealthLevel;
    int fortified = stats.garrisonLevel * 300 / g_avgMajorCityGarrisonLevel / (wealth + population);
    if (fortified < 0) {
        fortified = 0;
    } else if (fortified > 1) {
        fortified = 1;
    }
    return (eCityRank)g_cityRanks[population >= g_avgMajorCityPopulationLevel][wealth >= g_avgMajorCityWealthLevel]
                                 [fortified];
}

// 1 to 100, from the town's wealth and size.
int GetCityProsperity(int cityIndex) {
    const CityStats& stats = g_cityStats[cityIndex];
    int sizeWeight = (stats.flags & CF_ChangedHands) ? 0 : 25;
    int prosperity = sizeWeight * stats.populationLevel / g_avgMajorCityPopulationLevel
        + stats.wealthLevel / 4;
    if (prosperity < 1) {
        return 1;
    }
    return prosperity > 100 ? 100 : prosperity;
}

// mode 1 (a new game) sets shop gold and recruits outright; 0 and -1 (a month passing) let them drift a third of the
// way, and 0 lets the stock drift too.
void UpdateAllCityAveragesAndGoodStatsAndReduceAnger(int mode) {
    int populationSum = 0;
    int cityCount = 0;
    g_avgMajorCitySophistication = 0;
    g_avgMajorCityGarrisonLevel = 0;
    int wealthSum = 0;
    for (int i = 0; i < MAJOR_CITIES; ++i) {
        const CityStats& stats = g_cityStats[i];
        City& c = g_cities[i];
        if (!(stats.flags & CF_Invisible)) {
            populationSum += stats.populationLevel;
            wealthSum += stats.wealthLevel;
            g_avgMajorCitySophistication += c.sophistication;
            g_avgMajorCityGarrisonLevel += stats.garrisonLevel;
            for (int good = 0; good < GOOD_TYPE_COUNT; ++good) {
                c.shopGoods[good] = 0;
            }
            ++cityCount;
        }
    }
    int totalStock[GOOD_TYPE_COUNT];
    for (int good = 0; good < GOOD_TYPE_COUNT; ++good) {
        totalStock[good] = 0;
    }
    g_avgMajorCityPopulationLevel = populationSum / cityCount;
    g_avgMajorCityWealthLevel = wealthSum / cityCount;
    g_avgMajorCitySophistication /= cityCount;
    g_avgMajorCityGarrisonLevel /= cityCount;

    for (int i = 0; i < MAJOR_CITIES; ++i) {
        CityStats& stats = g_cityStats[i];
        City& c = g_cities[i];
        if (stats.flags & CF_Invisible) {
            continue;
        }
        int population = stats.populationLevel;
        int wealth = stats.wealthLevel;
#ifdef PIRATES_MODERN
        // A town past the original's population byte (FIX_PopulationOverflow) offers as many men as a full one.
        int recruitPopulation = population > CITY_BYTE_POPULATION_MAX ? CITY_BYTE_POPULATION_MAX : population;
        int men = (recruitPopulation + 10) * 150 / (wealth + 100);
#else
        int men = (population + 10) * 150 / (wealth + 100);
#endif
        int gold = (GetCityProsperity(i) + 4) * 50;
        unsigned char rank = (unsigned char)g_player.promotions[stats.nation];
        if (rank >= R_Captain) {
            men += 15;
        }
        if (rank >= R_Baron) {
            men += 25;
        }
        if (rank >= R_Colonel) {
            gold += gold / 2;
        }
        if (rank >= R_Marquis) {
            gold += gold / 2;
        }
        if (mode == 1) {
            c.baseRecruitableMen = (short)men;
            c.baseShopGold = gold;
        } else if (mode != -1) {
            c.baseRecruitableMen = (short)((men - c.baseRecruitableMen) / 3 + c.baseRecruitableMen);
            c.baseShopGold = (gold - c.baseShopGold) / 3 + c.baseShopGold;
        }
        for (int good = GT_Food; good <= GT_Sugar; ++good) {
            int stock = (wealth + (population + 5) * 5) * 4 / (c.goodPrices[good] + 2);
            if (good == GT_Luxuries || good == GT_Spice) {
                stock /= 2;
            }
            if (mode == 0) {
                stock = (stock - c.shopGoods[good]) / 3 + c.shopGoods[good];
            }
            c.shopGoods[good] = stock;
            if (stock > MAX_SHOP_STOCK) {
                c.shopGoods[good] = MAX_SHOP_STOCK;
            }
        }
        for (int good = 0; good < GOOD_TYPE_COUNT; ++good) {
            totalStock[good] += c.shopGoods[good];
        }
        int garrisonGap = GetCityProsperity(i) - stats.garrisonLevel * 4;
        char step;
        if (garrisonGap > 0) {
            step = 1;
        } else {
            step = garrisonGap >= 0 ? 0 : -1;
        }
        stats.garrisonLevel += step;
        if (stats.garrisonLevel < 0) {
            stats.garrisonLevel = 0;
        }
    }

    for (int i = MAJOR_CITY_COUNT; i < CITY_COUNT; ++i) {
        if (g_cityStats[i].type == CT_PirateHaven) {
            short& men = g_cities[i].baseRecruitableMen;
            men += (short)rand1(PIRATE_HAVEN_RECRUIT_LIMIT - men);
        }
    }

    int totalWealth = 0;
    for (int i = 0; i < MAJOR_CITY_COUNT; ++i) {
        totalWealth += g_cityStats[i].wealthLevel;
    }
    for (int i = 0; i < MAJOR_CITIES; ++i) {
        CityStats& stats = g_cityStats[i];
        if (stats.flags & CF_Invisible) {
            continue;
        }
        int wealth = (TARGET_AVERAGE_WEALTH * MAJOR_CITY_COUNT - totalWealth) / MAJOR_CITY_COUNT + stats.wealthLevel;
        if (wealth < 0) {
            wealth = 0;
        } else if (wealth > MAX_WEALTH_LEVEL) {
            wealth = MAX_WEALTH_LEVEL;
        }
        stats.wealthLevel = wealth;
        SetGoodPrices(i);
        City& c = g_cities[i];
        c.angerAtPlayer -= (short)rand1(c.angerAtPlayer / 3);
        switch (i) {
        case C_Antigua:
        case C_Coro:
            c.shopGoods[GT_Goods] += c.shopGoods[GT_Goods] / 2;
            break;
        case C_Cartagen:
        case C_GranGranada:
        case C_NombreDeDios:
        case C_PuertoBello:
        case C_Santiago:
        case C_VeraCruz:
            if (c.playerFavor > 0) {
                c.playerFavor = 0;
            }
            break;
        case C_Cumana:
            if (c.playerFavor < 1) {
                c.playerFavor = 1;
            }
            break;
        case C_Gibraltar:
        case C_Nevis:
        case C_SantaMarta:
        case C_VillaHermosa:
            c.shopGoods[GT_Food] += c.shopGoods[GT_Food] / 3;
            break;
        case C_GrandBahama:
            if (c.shopGoods[GT_Food] < 20) {
                c.shopGoods[GT_Food] = 20;
            }
            // fall through
        case C_FloridaKeys:
            c.shopGoods[GT_Gold] -= c.shopGoods[GT_Gold] / 3;
            break;
        case C_Havana:
        case C_Panama:
        case C_SanJuan:
            if (c.playerFavor > -1) {
                c.playerFavor = -1;
            }
            c.shopGoods[GT_Gold] += c.shopGoods[GT_Gold] / 3;
            break;
        case C_RioDeLaHacha:
            c.shopGoods[GT_Spice] += c.shopGoods[GT_Spice] / 2;
            // fall through
        case C_Caracas:
        case C_Martinique:
        case C_StMartin:
            c.shopGoods[GT_Sugar] += c.shopGoods[GT_Sugar] / 2;
            break;
        }
    }
}

bool CreateWorldScene() {
    WaitCursor waitCursor;

    g_pLandscapeManager = new LandscapeManager(32000.0f, 25.0f, 1000.0f, 1000.0f, 10.0f, 1.0f, 1.0f);
    g_spSetRoot->AttachChild(g_pLandscapeManager->m_spRoot, true);
    g_pLandscapeManager->m_bUnused79 = true;
    g_pWater = new Water;
    g_pWater->Init(g_spCamera, g_spWaterRoot, g_spSceneRoot);
    g_pWater->SetDetail(g_waterDetail);
    g_pLandscapeManager->m_worldDetail = g_worldDetail;
    g_pLandscapeManager->m_bHighDetail = g_worldDetail > 2;
    LoadWaterSparkleSettings(String("WaterSparkle.ini"));
    LoadNavLights("Landscape.ini");

    SetCameraNearFar(g_spCamera, 1000.0f, 30000.0f);
    g_spCamera->SetTranslate(NiPoint3(10000.0f, 10000.0f, 3000.0f));
    NiMatrix3 turn;
    turn.MakeYRotation(QUARTER_PI);
    g_spCamera->SetRotate(g_spCamera->GetRotate() * turn);
    turn.MakeZRotation(QUARTER_PI);
    g_spCamera->SetRotate(g_spCamera->GetRotate() * turn);
    CenterCameraOn(g_spCamera, NiPoint3(1550.0f, 1550.0f, 0.0f));
    AnimateCamera(g_spCamera, 0.0f);

    g_pSkyDome = new SkyDome(g_spCamera, "assets\\terrain\\skydome006.nif", 0.65f, false, 0.0f);
    g_spTimeOfDay = LoadNif("TimeOfDay.nif");
    NiColor horizonColour(93.0f / 255, 163.0f / 255, 225.0f / 255);
    NiColor skyColour(49.0f / 255, 60.0f / 255, 181.0f / 255);
    SetSkyColors(&skyColour, &horizonColour);
    SetTimeOfDay(1200);
    SetFogDepthPercent(40);
    g_pSpyGlass = new SpyGlass(g_spCamera);
    g_pScreenShot = new PiratesScreenShot;

    if (g_playerName.text.Length() == 0) {
        g_playerName.text = g_textFormatter.SetText("Incognito");
    }
    String playerName(g_playerName.text);
    TrimNameToFit(&playerName);
    g_playerName.text = playerName.m_chars;

    if (g_customSailName.Length() != 0) {
        if (AssetExists(g_customSailName.m_chars)) {
            g_spPlayerSailLargeTexture = LoadTexture(g_customSailName.m_chars, 0);
        } else {
            g_customSailName.Clear();
            WriteConfigFile("Config.ini");
        }
    }
    if (g_customFlagName.Length() != 0) {
        if (AssetExists(g_customFlagName.m_chars)) {
            g_spPlayerFlagTexture = LoadTexture(g_customFlagName.m_chars, 0);
        } else {
            g_customFlagName.Clear();
            WriteConfigFile("Config.ini");
        }
    }

    g_pedia.Init();
    LoadKeyMaps();
    SetUpNameKeyboard();
    g_pPauseMenu = new PauseMenu;
    return true;
}

void DestroyWorldScene() {
    g_spTimeOfDay = 0;
    UnloadKeypadModels();
    ReleaseSeaLife();
    ShutdownWaterSparkles();
    ClearTimedEffects(&g_timedEffects);
    if (g_pPauseMenu != 0) {
        delete g_pPauseMenu;
        g_pPauseMenu = 0;
    }
    if (g_pLandscapeManager != 0) {
        delete g_pLandscapeManager;
        g_pLandscapeManager = 0;
    }
    if (g_pWater != 0) {
        delete g_pWater;
        g_pWater = 0;
    }
    if (g_pSkyDome != 0) {
        delete g_pSkyDome;
        g_pSkyDome = 0;
    }
    if (g_pSpyGlass != 0) {
        delete g_pSpyGlass;
        g_pSpyGlass = 0;
    }
    if (g_pScreenShot != 0) {
        delete g_pScreenShot;
        g_pScreenShot = 0;
    }
    delete g_boundKeyToGameKey;
    delete g_gameKeyToBoundKey;
    ReleasePlayerSkin();
}
