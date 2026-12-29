#include "game/CityQueries.h"

#include <stdlib.h>
#include <string.h>

#include "audio/AudioControl.h"
#include "audio/AudioManager.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "battle/BattleSetup.h"
#include "core/Angles.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "dc/DcVenice.h"
#include "game/Challenge.h"
#include "game/CrewAllocation.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/SaveGame.h"
#include "game/ShipSpawn.h"
#include "quest/Missions.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/SceneLighting.h"
#include "render/Water.h"
#include "sailing/LandingParty.h"
#include "sailing/MapShips.h"
#include "sailing/MoveShip.h"
#include "sailing/SailingLoop.h"
#include "scene/MaroonAndPrison.h"
#include "scene/PirateCaptainEncounter.h"
#include "scene/PlunderScene.h"
#include "town/TownGossip.h"
#include "ui/MessageBox.h"

// Ship::hullDamage marking the ship the player has just taken.
static const int HULL_DAMAGE_CAPTURED = 999;

static void ShowCenteredMessage()
{
    ShowMessageBox(g_hudWidth / 16, g_hudHeight / 16, g_emptyText, 0, (unsigned long)-1,
                          DrawPlunderScene, 0, -1, 0, 0);
}

static void PleaseNearestPirateHaven()
{
    int haven = GetClosestCityEx(g_playerXPosLo, g_playerYPosLo, NM_Pirate, ANY_DISTANCE, ANY_CITY_TYPE,
                                 CF_HiddenOrInland);
    if (haven != -1) {
        AddCityFavorAndUpdateLog(haven, 1);
    }
}

static void RecordTopPirateDefeated(int topPirateIndex)
{
    TopPirate& pirate = g_topPirates[topPirateIndex];
    pirate.goldPlundered = 0;
    AddLogEvent(LE_PlayerDefeatedTopPirate, topPirateIndex, 0, 0);
    g_mostRecentTopPirateDefeatedOrdinal = pirate.ordinal;
    g_mostRecentTopPirateDefeatedCountdown = 2;
    g_mostRecentTopPirateDefeated = topPirateIndex;
    if (pirate.flags & TPF_HasVillainQuest) {
        g_villainQuests[pirate.villainQuestIndex].type = VQ_None;
    }
}

static void PassTimeAtSea(int shipIndex)
{
    g_gameFlags |= GF_PassingTime;
    for (int i = 500; i != 0; i--) {
        MoveShip(shipIndex);
    }
    g_gameFlags &= ~GF_PassingTime;
}

int GetOverallCityAnger(int cityIndex)
{
    return (g_cities[cityIndex].angerAtPlayer / 50 - g_player.favorWithNations[g_cityStats[cityIndex].nation])
        * (g_difficulty + 2) / 2;
}

void DoShipBattle(int shipIndex)
{
    StopSeaAmbience();
    if (g_ships[shipIndex].type == ST_None) {
        return;
    }
#ifdef PIRATES_MODERN
    // Iron-man: no battle save, which would let a lost battle be fought again; the career's save notes the battle
    // instead (game/Challenge.h).
    IronManFightGuard ironManFight(IMF_SeaBattle, shipIndex);
    if (!g_bIronManCareer) {
        g_textFormatter.SetText("battle");
        SaveGame(g_strBuffer, 0, false);
    }
#else
    g_textFormatter.SetText("battle");
    SaveGame(g_strBuffer, 0, false);
#endif
    bool wasCloseView = (g_gameFlags >> 6 & 1) != 0;
    g_lastAutoSave = AUTOSAVE_Battle;
    int savedZoomLevel = g_zoomLevel;
    g_zoomLevel = 0;
    ReleaseShipModels();
    int savedWaterHeight = (int)g_pWater->m_height;
    int nearestCity = GetClosestCity(g_playerXPosLo, g_playerYPosLo, ALL_NATIONS, ANY_DISTANCE, CF_Unreachable);
    g_ships[0].speed /= 2;
    short escorted = g_ships[shipIndex].escortEscorting;
    if (escorted < 0 && g_ships[-escorted].type != ST_None && g_ships[-escorted].hullDamage < 100) {
        shipIndex = -escorted;
    }
    bool bRichPrize;
    if (shipIndex == -1) {
        bRichPrize = false;
    } else {
        bRichPrize = g_ships[shipIndex].stock.normal.gold / 500 >= 2;
    }
    LeaveSailingScreen(false);
#ifdef PIRATES_MODERN
    // Iron-man (game/Challenge.h): the battle's result is saved with the ships as the battle left them; a loaded save
    // replays it from here: the decided battle's result, or lost with the flagship sunk if a close cut it short.
    ironManFight.SetTarget(shipIndex);
    int outcome;
    {
        IronManScene battleScene;
        int crew;
        int replay = battleScene.Replay(&outcome, &crew);
        if (replay == IRP_Lost) {
            outcome = SBO_PlayerShipSunk;
        } else if (replay == IRP_Play) {
            battleScene.Started();
            outcome = CreateBattleShipsAndDoBattle(shipIndex);
        }
        if (replay != IRP_Recorded) {
            battleScene.Result(outcome, g_player.crew, true);
        }
    }
#else
    int outcome = CreateBattleShipsAndDoBattle(shipIndex);
#endif
    ReturnToSailingScreen(false);
    Ship& enemy = g_ships[shipIndex];
    short missionIndex = enemy.missionIndex;
    int missionType = -1;
    if (missionIndex > 0) {
        missionType = g_missions[missionIndex].detailedType;
    }
    if (wasCloseView) {
        g_gameFlags |= GF_CloseView;
    }
    g_zoomLevel = savedZoomLevel;
    PushScreenState(g_screenId | SCREEN_DRAW_SHADOWS);

    switch (outcome) {
    case SBO_PlayerShipSunk:
        g_player.morale--;
        g_ships[0].sailDamage = 100;
        g_ships[0].hullDamage = 100;
        break;
    case SBO_MaroonedOrImprisoned:
        if (enemy.nation < NAT_Pirate) {
            int prison = GetClosestCity(g_playerXPosLo, g_playerYPosLo, 1 << enemy.nation, ANY_DISTANCE,
                                        CF_Unreachable);
            if (prison == -1) {
                prison = GetClosestCity(g_playerXPosLo, g_playerYPosLo, ALL_NATIONS, ANY_DISTANCE, CF_Unreachable);
            }
            g_textFormatter.SetText("You are captured and locked away in the @CITYNAME prison.\n", g_cityNames[prison]);
            WordWrap(32, 0);
            LeaveSailingScreen(false);
            SpendTimeInPrison(prison);
            ReturnToSailingScreen(false);
        } else {
            g_textFormatter.SetText("You are captured and put ashore on a deserted island. Many months pass before you are "
                         "rescued by a passing pirate ship. ");
            g_textFormatter.AppendText("The men elect you as captain.\n");
            WordWrapToThreeLines(36);
            StartLandSounds(true);
            MaroonOnDesertIsland(shipIndex);
            g_gameFlags |= GF_LostShipBattle;
            StartSeaSounds(true);
            PassTimeAtSea(shipIndex);
        }
        SetTimeOfDay(1200);
        g_worldTimeOfDay = 1200;
        break;
    case SBO_SunkShip: {
        int nation = enemy.nation;
        enemy.speed = 0;
        AddLogEvent(LE_PlayerSunkShip, enemy.type | nation << 8, nearestCity, missionType);
        g_player.morale++;
        ApplyAttackDiplomacy(nation);
        if (enemy.nation != NAT_Pirate && enemy.maneuverability > 2) {
            PleaseNearestPirateHaven();
        }
        if (enemy.hullDamage > 200) {
            EndShipGroupMission(shipIndex, MS_ShipDestroyed);
        }
        if (enemy.flags & SF_HasTopPirate) {
            SortTopPirates();
            RecordTopPirateDefeated(enemy.stock.topPirate.topPirateOwner);
        }
        goto checkPirateHunter;
    }
    case SBO_PlayerCapturedShip:
    case SBO_EnemySurrendered: {
        g_hintFlags |= HF_CapturedShip;
        if (missionIndex > 0) {
            HandleMissionOutcome(missionIndex, MS_ShipCaptured);
            if (g_gameFlags & GF_LostShipBattle) {
                break;
            }
        }
        UpdateCrewAndCargoAllocation(0, 1);
        QueuePlaySound2D(S2D_Sailing_Cheer,-1, -1, -1, NULL, -1.0f, -1);
        int specialist = shipIndex % SPECIALIST_COUNT;
        BeginPlunderScene(PS_SPECIALIST + bRichPrize, specialist, false);
        short enemyCrew = enemy.crewCount;
        if ((rand1((g_player.specialists != 0) * 4 + 4) + 1 < enemyCrew * g_crewRescued / 50
                 + enemy.maneuverability
             || (enemy.flags & SF_HasSpecialist) || missionType == MT_DeliverImmigrants)
            && enemyCrew != 0) {
            int bit = 1 << specialist;
            if (!(g_player.specialists & bit) && enemy.nation != NAT_Indian) {
                g_textFormatter.SetText("One of the @NATIONALITY crewman is a skilled @SPEC who can @SPECED. ",
                             enemy.nation, specialist, specialist);
                g_textFormatter.AppendText("He is quickly persuaded to join our crew.\n");
                WordWrap(40, 0);
                g_pendingScreenFlash = -0.5f;
                ShowCenteredMessage();
                g_player.specialists |= bit;
                AddLogEvent(LE_PlayerGotSpecialist, specialist, 0, 0);
            }
        } else {
            g_strBuffer[0] = '\0';
            if (CommentAboutNearbyVillainQuests(enemy.startingCity)
                || CommentAboutNearbyVillainQuests(enemy.destinationCity)) {
                WordWrap(44, 0);
                ShowCenteredMessage();
            }
        }
        int volunteers;
        if (enemy.nation == NAT_Indian) {
            volunteers = 0;
        } else {
            int crew = enemy.crewCount;
            if (crew < 0) {
                crew = 0;
            } else if (crew > 50) {
                crew = 50;
            }
            volunteers = rand1(GetCrewHappiness() * (4 - g_difficulty) * crew / 16);
        }
        int space = GetCrewSpaceAvailable();
        if (volunteers > space) {
            volunteers = space;
        }
        if (volunteers != 0 && volunteers >= g_player.crew / 10) {
            EndPlunderScene();
            BeginPlunderScene(PS_CREW_JOINS + bRichPrize, -1, false);
            g_textFormatter.SetText("Your courage has impressed the enemy; an eager group of @NUM sailors volunteer to join your "
                         "crew of @NUM.\n Welcome aboard lads.\n We've got enough men.\n",
                         volunteers, g_player.crew);
            WordWrap(40, 0);
            g_pendingScreenFlash = -0.5f;
            if (ShowMessageBox(g_hudWidth / 16, g_hudHeight / 16, g_emptyText, 0, (unsigned long)-1,
                                      DrawPlunderScene, 0, -1, 0, 0) == 0) {
                g_player.crew += volunteers;
                UpdateCrewAndCargoAllocation(0, 1);
            }
        }
        EndPlunderScene();
        bool bKept = CaptureShip(shipIndex);
        for (int i = 0; i < GOOD_TYPE_COUNT; i++) {
            g_capturedCargoPrices[i] = 0;
        }
        enemy.hullDamage = HULL_DAMAGE_CAPTURED;
        const short* cargo = &enemy.stock.normal.gold;
        for (int i = 0; i < GOOD_TYPE_COUNT; i++) {
            g_capturedCargo[i] = cargo[i];
        }
        if (enemy.flags & SF_HasTopPirate) {
            g_capturedCargo[GT_Gold] = (g_topPirates[enemy.stock.topPirate.topPirateOwner].goldPlundered / 1000 + 1) * 100;
        }
        g_capturedCargo[GT_Cannons] = enemy.cannon;
        int fleetSize = g_player.nShips;
        if (bKept) {
            fleetSize--;
        }
        ShowCapturedLootScreen(1, g_capturedCargo, g_capturedCargoPrices, g_hudHeight / 8, -1, fleetSize, bKept);
        UpdateCrewAndCargoAllocation(0, 1);
        short nation = enemy.nation;
        AddLogEvent(LE_PlayerCapturedShip + (enemy.hullDamage != HULL_DAMAGE_CAPTURED), enemy.type | nation << 8, nearestCity,
                    missionType);
        int homeCity = enemy.startingCity;
        if (nation == g_cityStats[homeCity].nation) {
            g_cities[homeCity].playerFavor--;
            g_cities[homeCity].angerAtPlayer += 100;
        }
        int city = GetClosestCity(g_playerXPosLo, g_playerYPosLo, ALL_NATIONS, 57, CF_Unreachable);
        if (city != -1) {
            bool notHostile = (enemy.career == CAR_Smuggler && g_cityStats[city].nation != nation)
                              || missionType == MT_DefeatRaymondo;
#ifdef PIRATES_DC
            // Director's Cut: defeating a notorious pirate is never a hostile act.
            if ((enemy.flags & SF_HasTopPirate) && IsDcEnabled(DC_FamousPirates)) {
                notHostile = true;
            }
#endif
            if (notHostile) {
                AdjustFavorAfterAttack(enemy.maneuverability <= 2 || nation == NAT_Pirate ? 1 : 2, 0,
                                       (eNation)nation);
            } else {
                AdjustFavorAfterAttack(enemy.maneuverability <= 2 || nation == NAT_Pirate ? 1 : 2, 1,
                                       (eNation)nation);
            }
        }
        if (nation != NAT_Pirate && enemy.maneuverability > 2) {
            PleaseNearestPirateHaven();
        }
        if (city != -1) {
            char cityNation = g_cityStats[city].nation;
            if ((city != homeCity && nation == cityNation) || g_warPeace[nation * NATION_SLOTS + cityNation] == WP_PeaceTreaty
                || (city == enemy.destinationCity && enemy.career == CAR_NothingSpecial)) {
                g_cities[city].playerFavor--;
                g_cities[city].angerAtPlayer += 100;
            }
            if (city == enemy.startingCity || city == enemy.destinationCity) {
                g_cityStats[city].wealthLevel -= g_cityStats[city].wealthLevel / 8;
            }
            if (nation == cityNation || g_warPeace[nation * NATION_SLOTS + cityNation] == WP_PeaceTreaty
                || (city == enemy.destinationCity && enemy.career == CAR_NothingSpecial
                    && g_warPeace[nation * NATION_SLOTS + cityNation] != WP_War)) {
                int reach = GetOverallCityAnger(city) / 2;
                if (GetRoughDistanceToCity(city, 0) <= reach && g_difficulty != DIF_Apprentice
                    && !(g_cityStats[city].flags & CF_SentPirateHunter)) {
                    short hunter = g_cities[city].pirateHunterShip;
                    if (hunter > 0) {
                        g_ships[hunter].flags = g_ships[hunter].flags & ~SF_ReturningHome;
                    } else {
                        int fleet = cityNation;
                        if (fleet < 0) {
                            fleet = 0;
                        } else if (fleet > NAT_Pirate) {
                            fleet = NAT_Pirate;
                        }
                        int strength = (g_cities[city].angerAtPlayer + g_cityStats[city].wealthLevel) / 150;
                        int minStrength = g_player.favorWithNations[cityNation] / -10;
                        if (strength < minStrength) {
                            strength = minStrength;
                        }
                        if (strength > 3) {
                            strength = 3;
                        }
                        int pick = rand1(strength + 1);
                        if (pick < 0) {
                            pick = 0;
                        } else if (pick > 4) {
                            pick = 4;
                        }
                        eShipType hunterType = (eShipType)g_nationWarshipTypes[fleet][pick];
#ifdef PIRATES_DC
                        hunterType = DcMissionWarship(cityNation, hunterType);
#endif
                        int hunterShip = SpawnShip(city, hunterType);
                        int skill = 2 - g_player.favorWithNations[g_cityStats[city].nation] / 5;
                        g_ships[hunterShip].career = CAR_PirateHunter;
                        if (skill < 2) {
                            skill = 2;
                        } else if (skill > 4) {
                            skill = 4;
                        }
                        g_cities[city].pirateHunterShip = (short)hunterShip;
                        g_ships[hunterShip].maneuverability = (short)skill;
                        g_cityStats[city].flags = g_cityStats[city].flags | CF_SentPirateHunter;
                        AddLogEvent(LE_PirateHunterFromCity, city, 0, 0);
                    }
                }
            }
        }
        for (int i = FLEET_SIZE; i < SHIP_COUNT; i++) {
            Ship& other = g_ships[i];
            if (other.type == ST_None || other.hullDamage > 50 || other.sailDamage > 50 || other.nation != enemy.nation) {
                continue;
            }
            short otherEscort = other.escortEscorting;
            if (-otherEscort == shipIndex || (other.career != CAR_Raider && other.career != CAR_Escort)
                || enemy.career == CAR_PirateHunter) {
                continue;
            }
            int distance = GetRoughDistanceFromComponents(other.yPosHi - g_ships[0].yPosHi,
                                                          other.xPosHi - g_ships[0].xPosHi);
            if (distance * 2 / 1000 / 10 / g_mapViewScale >= 300) {
                continue;
            }
            other.career = CAR_PirateHunter;
            if (otherEscort < 0) {
                g_ships[-otherEscort].escortEscorting = 0;
                other.flags = other.flags & ~SF_Escorting;
                other.escortEscorting = 0;
                int home = GetClosestCity(g_playerXPosLo, g_playerYPosLo, 1 << other.nation, ANY_DISTANCE,
                                          CF_Unreachable);
                if (home != -1) {
                    other.startingCity = (short)home;
                }
            }
            if (other.flags & SF_TreasureFleet) {
                g_ships[i].flags = g_ships[i].flags & ~SF_TreasureFleet;
                break;
            }
        }
        if (enemy.flags & SF_HasTopPirate) {
            SortTopPirates();
            int topPirateIndex = enemy.stock.topPirate.topPirateOwner;
            g_topPirates[topPirateIndex].goldPlundered = 0;
            AddLogEvent(LE_PlayerDefeatedTopPirate, topPirateIndex, 0, 0);
#ifdef PIRATES_DC
            AdjustFavorAfterAttack(2, IsDcEnabled(DC_FamousPirates) ? 0 : 1, NAT_Pirate);
#else
            AdjustFavorAfterAttack(2, 1, NAT_Pirate);
#endif
            g_mostRecentTopPirateDefeatedOrdinal = g_topPirates[topPirateIndex].ordinal;
            g_mostRecentTopPirateDefeatedCountdown = 2;
            g_mostRecentTopPirateDefeated = topPirateIndex;
            if (g_topPirates[topPirateIndex].flags & TPF_HasVillainQuest) {
                g_villainQuests[g_topPirates[topPirateIndex].villainQuestIndex].type = VQ_None;
            }
        }
        g_player.morale++;
        g_topPirates[0].shipsCaptured++;
    }
    checkPirateHunter:
        if (g_bHunterBattle && FindActivePirateHunter() == -1) {
            g_bHunterGoneCuePending = 1;
            g_bLeavePortMusicArmed = 0;
        }
        break;
    case SBO_Draw:
        if (enemy.sailDamage != 0 || enemy.hullDamage != 0) {
            int nation = enemy.nation;
            AddLogEvent(LE_PlayerAttackedShip, enemy.type | nation << 8, nearestCity, 0);
            ApplyAttackDiplomacy(nation);
        }
        if (!(enemy.flags & (SF_HasTopPirate | SF_Persistent)) && missionIndex <= 0) {
            EndShipGroupMission(shipIndex, MS_ShipArrived);
        } else {
            PassTimeAtSea(shipIndex);
        }
        break;
    case SBO_PlayerWentAshore:
        StartLandingParty(true);
        g_player.morale--;
        g_shoreCooldown = 20;
        return;
    }

    g_strBuffer[0] = '\0';
    for (int nation = 0; nation < NAT_Pirate; nation++) {
        if (g_difficulty != DIF_Apprentice || (unsigned char)g_player.promotions[nation] >= R_Captain) {
            continue;
        }
        int hint = HF_GaveSpanishPromotionHint << nation;
        if (g_hintFlags & hint) {
            continue;
        }
        int city = GetClosestCity(g_playerXPosLo, g_playerYPosLo, 1 << nation, ANY_DISTANCE, CF_Unreachable);
        if (city == -1
            || g_cities[city].playerFavor - g_player.promotions[g_cityStats[city].nation]
                       + g_player.favorWithNations[nation] - 2 < 0) {
            continue;
        }
        if (g_strBuffer[0] == '\0') {
            g_textFormatter.AppendText("News of your victory spreads quickly...\n\n");
        }
        g_textFormatter.AppendText("The @NATIONALITY Governor of @CITYNAME may be inclined to give you a promotion the next time "
                        "you're in town. \n",
                        nation, g_cityNames[city]);
        g_hintFlags |= hint;
    }
    if (g_strBuffer[0] != '\0') {
        WordWrap(40, 0);
        g_pendingMessageDelay = 3;
        g_pendingMessage = g_strBuffer;
    }
    PopScreenState();
    if (g_worldTimeOfDay > 1200) {
        g_worldTimeOfDay = 2400 - g_worldTimeOfDay;
    }
    g_gameFlags &= ~GF_LostShipBattle;
    g_ships[0].speed = 0;
    g_bBattleActive = 0;
    g_defaultWindFromHeading = ANGLE_QUARTER_TURN;
    g_sailingFrameMarker = -1;
    g_pWater->SetHeight(savedWaterHeight);
    UpdateCrewAndCargoAllocation(0, 1);
    QueueStopMusic(S2D_Generic_Plunder,1.0f);
    if (g_bHunterGoneCuePending) {
        QueuePlaySound2D(S2D_Sailing_SingSong,-1, -1, -1, &g_hunterGoneCue, -1.0f, -1);
        g_bHunterGoneCuePending = 0;
    }
    g_framesToSkip = 1;
}

int CalculateWindSpeed(int xPosHi, int yPosHi, int bSetGlobalWind)
{
    int xPosMed = xPosHi / 1000;
    int yPosMed = yPosHi / 1000;
    int nearest = 0xffff;
    for (int storm = 0; storm < MAX_STORMS; storm++) {
        int distance = GetRoughDistanceFromComponents(yPosMed - g_stormYMed[storm],
                                                      xPosMed - g_stormXMed[storm]);
        // only the first storm is a real one
        if (storm != 0) {
            distance += 2000;
        }
        if (distance < nearest) {
            nearest = distance;
        }
    }
    int speed = 128000 / (nearest + 4000);
    if (bSetGlobalWind) {
        float level = (speed - 10.0f) * (1.0f / 6.0f);
        if (level < 0.0f) {
            level = 0.0f;
        } else if (level > 1.0f) {
            level = 1.0f;
        }
        g_audioManager.SetSound2DPitchShiftAndScale(true, S2D_Sailing_SmoothWind, &g_windSound, speed * speed * 60 - 11000,
                                                    level);
        g_windSpeed = speed;
    }
    return speed;
}

void ResetStormPositions()
{
    for (int storm = 0; storm < MAX_STORMS; storm++) {
        g_stormXMed[storm] = (rand() % 21 + g_playerXPosLo - 10) * 1000;
        g_stormYMed[storm] = (rand() % 21 + g_playerYPosLo - 10) * 1000;
        if (storm == 0) {
            g_stormXMed[0] = (g_playerXPosLo + 10) * 1000;
        }
    }
}

int GetCityAtPosition(int xPosLo, int yPosLo)
{
    for (int city = 0; city < CITY_COUNT; city++) {
        const CityStats& stats = g_cityStats[city];
        if (!(stats.flags & CF_Invisible) && stats.xPosLo == xPosLo && stats.yPosLo == yPosLo) {
            return city;
        }
    }
    return -1;
}

int GetClosestCity(int xPosLo, int yPosLo, int nationMask, int maxDistance, int unwantedFlags)
{
    int closest = -1;
    int count = nationMask == NM_Pirate ? CITY_COUNT : MAJOR_CITIES;
    for (int city = 0; city < count; city++) {
        const CityStats& stats = g_cityStats[city];
        if ((nationMask & 1 << stats.nation) && !(stats.flags & unwantedFlags)) {
            int distance = GetRoughDistanceFromComponents(stats.yPosLo - yPosLo, stats.xPosLo - xPosLo);
            if (distance < maxDistance) {
                maxDistance = distance;
                closest = city;
            }
        }
    }
    return closest;
}

int GetClosestCityMed(int xPosMed, int yPosMed, int nationMask, int maxDistance, int unwantedFlags)
{
    int closest = -1;
    for (int city = 0; city < CITY_COUNT; city++) {
        const CityStats& stats = g_cityStats[city];
        if ((nationMask & 1 << stats.nation) && !(stats.flags & unwantedFlags)) {
            const CityLocation& location = g_cityLocations[city];
            int distance = GetRoughDistanceFromComponents(location.yPosMed - yPosMed,
                                                          location.xPosMed - xPosMed);
            if (distance < maxDistance) {
                maxDistance = distance;
                closest = city;
            }
        }
    }
    return closest;
}

int GetClosestCityEx(int xPosLo, int yPosLo, int nationMask, int maxDistance, int typeFilter, int unwantedFlags)
{
    int closest = -1;
    for (int city = 0; city < CITY_COUNT; city++) {
        const CityStats& stats = g_cityStats[city];
        if ((nationMask & 1 << stats.nation) && (typeFilter == ANY_CITY_TYPE || stats.type == typeFilter)
            && !(stats.flags & unwantedFlags)) {
            int distance = GetRoughDistanceFromComponents(stats.yPosLo - yPosLo, stats.xPosLo - xPosLo);
            if (distance < maxDistance) {
                maxDistance = distance;
                closest = city;
            }
        }
    }
    return closest;
}

void ShowTransientPopupMessage()
{
    WordWrap(32, 0);
#ifdef PIRATES_BUGFIX
    // g_strBuffer holds up to 4095 characters, the notice 255.
    strncpy(g_noticeText, g_strBuffer, sizeof(g_noticeText) - 1);
    g_noticeText[sizeof(g_noticeText) - 1] = '\0';
#else
    strcpy(g_noticeText, g_strBuffer);
#endif
    g_transientMessageLife = 100;
}
