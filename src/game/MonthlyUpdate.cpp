#include "game/MonthlyUpdate.h"
#include "dc/DcVillains.h"
#include "dc/DcVenice.h"
#include "dc/DcWorld.h"

#include "audio/AudioControl.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "core/Angles.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/Challenge.h"
#include "game/CityEconomy.h"
#include "game/CityQueries.h"
#include "game/CrewAllocation.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/GameTypes.h"
#include "game/ShipSpawn.h"
#include "quest/DeliveryMissions.h"
#include "sailing/FleetAndLandmarks.h"
#include "sailing/MoveShip.h"
#include "ui/MessageBox.h"

#include <stdlib.h>
#include <string.h>

static const int s_landingPartySize = sizeof(g_landingParty.xPosHi) / sizeof(g_landingParty.xPosHi[0]);
static const int s_europeanNationCount = NAT_Pirate;

// A random city near the player is one within this rough distance, unless 99 draws found none.
static const int s_nearbyCityDistance = 154;
static const int s_nearbyCityTries = 99;

static void MarkDeliveryMissionShip(int missionIndex, int cityIndex)
{
    g_missions[missionIndex].city = cityIndex;
    Ship& carrier = g_ships[g_missions[missionIndex].ship];
    carrier.flags = carrier.flags | SF_MissionUnseen;
}

void SpawnDeliveryMissionsNearPlayer()
{
#ifdef PIRATES_BUGFIX
    // Indexed by the owner: an Indian or Jesuit major town (an edited save, a mod) wrote past the original's five.
    int citiesPerNation[NATION_SLOTS] = { 0 };
#else
    int citiesPerNation[NAT_Pirate + 1] = { 0 };
#endif
    for (int i = 0; i < MAJOR_CITIES; ++i) {
        char nation = g_cityStats[i].nation;
        if (nation != NAT_None) {
            ++citiesPerNation[nation];
        }
    }

    int tries = 0;
    int cityIndex;
    for (;;) {
        cityIndex = rand() % MAJOR_CITIES;
        if (++tries < s_nearbyCityTries
            && GetRoughDistanceFromComponents(g_playerXPosLo - g_cityStats[cityIndex].xPosLo,
                                              g_playerYPosLo - g_cityStats[cityIndex].yPosLo) > s_nearbyCityDistance) {
            continue;
        }
        if ((g_cityStats[cityIndex].flags & CF_HasPort)
            && !(g_cityStats[cityIndex].flags & (CF_Invisible | CF_NoHarbour | CF_HadMonthlyEvent))) {
            break;
        }
    }

    CityStats& city = g_cityStats[cityIndex];
    city.flags = city.flags | CF_HadMonthlyEvent;
#ifdef PIRATES_BUGFIX
    // An unowned town has no count (the original read [-1]) and no enemies to send.
    bool invadable = city.nation != NAT_None && citiesPerNation[city.nation] > 2;
#else
    bool invadable = citiesPerNation[city.nation] > 2;
#endif
#ifdef PIRATES_DC
    // Director's Cut: Pirate, Indian and Jesuit towns can always be invaded; any owner at war may invade.
    bool allOwners = IsDcEnabled(DC_AllOwners);
    if (allOwners && city.nation >= NAT_Pirate && city.nation <= NAT_Jesuit) {
        invadable = true;
    }
#endif
    if (rand1(city.wealthLevel) > city.garrisonLevel * 5 && invadable) {
        int attacker = PickNationAtWarWith(city.nation);
        bool canInvade = attacker < s_europeanNationCount;
#ifdef PIRATES_DC
        if (allOwners) {
            canInvade = attacker >= 0 && attacker <= 7 && g_warPeace[city.nation * 8 + attacker] == WP_War;
        }
#endif
        if (canInvade) {
            int fromCity = GetClosestCity(city.xPosLo, city.yPosLo, 1 << attacker, ANY_DISTANCE,
                                          CF_Unreachable);
            if (fromCity != -1 && g_cityStats[fromCity].garrisonLevel > city.garrisonLevel * 2) {
                eShipType invader = g_cityStats[fromCity].nation != NAT_Spanish ? ST_Frigate : ST_WarGalleon;
#ifdef PIRATES_DC
                if (allOwners) {
                    invader = DcInvasionShip(g_cityStats[fromCity].nation);
                }
#endif
                int mission = SpawnDeliveryMission(fromCity, cityIndex, invader, NAT_None,
                                                   MT_NationAttacksTown);
                if (mission != -1) {
                    MarkDeliveryMissionShip(mission, cityIndex);
                }
            }
        }
    }

    int fromCity;
    eShipType shipType;
    eMissionType missionType;
    switch (rand() % 5) {
    case 0: {
        char nation = city.nation;
        fromCity = GetClosestCityEx(city.xPosLo, city.yPosLo, 1 << nation, ANY_DISTANCE, CT_Settlement, CF_HiddenOrInland);
        if (fromCity == -1) {
            fromCity = C_Europe2;
        }
        missionType = MT_DeliverTroops;
        shipType = nation != NAT_Spanish ? ST_BrigOfWar : ST_FastGalleon;
        break;
    }
    case 1: {
        char nation = city.nation;
        fromCity = GetClosestCityEx(city.xPosLo, city.yPosLo, 1 << nation, ANY_DISTANCE, CT_Settlement, CF_HiddenOrInland);
        if (fromCity == -1) {
            fromCity = C_Europe2;
        }
        missionType = MT_DeliverImmigrants;
        shipType = nation != NAT_Spanish ? ST_Merchantman : ST_TradeGalleon;
        break;
    }
    case 2:
        fromCity = GetClosestCityEx(city.xPosLo, city.yPosLo, NM_Indian, ANY_DISTANCE, ANY_CITY_TYPE, CF_HiddenOrInland);
        if (fromCity == -1) {
            fromCity = C_Europe2;
        }
        missionType = MT_IndiansAttackTown;
        shipType = ST_WarCanoe;
        break;
    case 3: {
        char nation = city.nation;
        fromCity = GetClosestCityEx(city.xPosLo, city.yPosLo, 1 << nation, ANY_DISTANCE, CT_Settlement, CF_HiddenOrInland);
        if (fromCity == -1) {
            fromCity = C_Europe2;
        }
        missionType = MT_DeliverNewGovernor;
        shipType = nation != NAT_Spanish ? ST_Brigantine : ST_Barque;
        break;
    }
    default:
        fromCity = GetClosestCityEx(city.xPosLo, city.yPosLo, NM_Pirate, ANY_DISTANCE, ANY_CITY_TYPE, CF_HiddenOrInland);
        if (fromCity == -1) {
            fromCity = C_Europe2;
        }
        missionType = MT_PiratesAttackTown;
        shipType = rand() % 2 != 0 ? ST_Sloop : ST_Brigantine;
        break;
    }
#ifdef PIRATES_DC
    bool flyTargetFlag = false;
    if (allOwners && city.nation >= NAT_Pirate && city.nation <= NAT_Jesuit) {
        if ((missionType == MT_PiratesAttackTown && city.nation == NAT_Pirate)
            || (missionType == MT_IndiansAttackTown && city.nation == NAT_Indian)) {
            return;  // no raids on their own towns
        }
        if (missionType == MT_DeliverTroops || missionType == MT_DeliverImmigrants || missionType == MT_DeliverNewGovernor) {
            // From their own kind of minor town (haven, village, mission), on their own kind of ship.
            // Minor towns only, as the 2004 patch searched (from town 45 on): the town itself is of that kind too
            // and was picked as its own source - a ship docked outside, bound for its own port.
            int own = DcNearestOwnMinorTown(city.xPosLo, city.yPosLo, city.nation, CF_HiddenOrInland);
            if (own != -1) {
                fromCity = own;
            }
            shipType = city.nation == NAT_Pirate ? ST_Brigantine
                       : city.nation == NAT_Indian ? ST_WarCanoe : ST_MailRunner;
            flyTargetFlag = true;
        }
    }
#endif
#ifdef PIRATES_DC
    if (fromCity == cityIndex) {
        return;  // never a ship bound for the port it starts in
    }
    // The 2004 patch flies the target's flag on every supply ship (the 'Europe' fallback source is Spanish).
    if (allOwners && (missionType == MT_DeliverTroops || missionType == MT_DeliverImmigrants
                      || missionType == MT_DeliverNewGovernor)) {
        flyTargetFlag = true;
    }
#endif
    int mission = SpawnDeliveryMission(fromCity, cityIndex, shipType, NAT_None, missionType);
    if (mission != -1) {
        MarkDeliveryMissionShip(mission, cityIndex);
#ifdef PIRATES_DC
        if (flyTargetFlag) {
            g_ships[g_missions[mission].ship].nation = city.nation;
        }
#endif
    }
}

void OnNewMonth()
{
#ifdef PIRATES_DC
    DcRefreshVillains();  // the evil foreigners in focus (2004: ev_ref / mz_ref on this tick)
#endif
    g_elapsedYears = g_elapsedGameTicks / (12 * TICKS_PER_MONTH);
#ifdef PIRATES_MODERN
    // Indian relations: the Indians forgive, one month in four, by 1 a time until they are neutral again.
    if (g_bIndianRelations && g_player.favorWithNations[NAT_Indian] < 0 && (rand() & 3) == 0) {
        ++g_player.favorWithNations[NAT_Indian];
    }
    // Pirate-haven relations: the pirates forgive the same way.
    if (g_bPirateHavenRelations && g_player.favorWithNations[NAT_Pirate] < 0 && (rand() & 3) == 0) {
        ++g_player.favorWithNations[NAT_Pirate];
    }
#endif

    int treasureShips = 0;
    for (int i = 0; i < SHIP_COUNT; ++i) {
        if (g_ships[i].type != ST_None && (g_ships[i].flags & SF_TreasureFleet)) {
            ++treasureShips;
        }
    }
    if (treasureShips == 0) {
        g_treasureShipCity = -1;
    }
    if (g_treasureShipCity == -1 && g_elapsedGameTicks / TICKS_PER_MONTH % 12 == MON_February) {
        SpawnTreasureFleet();
    }

    // The second lieutenant complains first (GF_CrewComplained records it); if he has reason to come back the
    // month after, he leaves with one of the fleet's ships.
    int shipIndex = rand1(FLEET_SIZE - ((g_player.specialists & SP_Quartermaster) ? 1 : 4)) + 1;
    if ((GetCrewHappiness() == 0
         || (g_player.stock[GT_Food] == 0 && (g_gameFlags & GF_CrewComplained) && g_ships[shipIndex].type != ST_None))
        && g_player.monthsAtSea > 1 && !(g_gameFlags & (GF_InLandingParty | GF_PassingTime))
        && g_player.crew > 10) {
        QueuePlaySound2D(S2D_Sailing_Unhappy, -1, -1, -1, NULL, -1.0f, -1);
        g_textFormatter.SetText("Your second lieutenant approaches you on the quarterdeck. ");
        if ((g_gameFlags & GF_CrewComplained) && g_ships[shipIndex].type != ST_None) {
            g_textFormatter.AppendText("'Captain, we've been sailing for @NUM long months. I'm taking the '@SHIPNAME' and "
                            "heading back to port with some of the boys.' 'Good riddance, you slackers', you reply.\n",
                            (int)g_player.monthsAtSea, g_playerShipNames[shipIndex]);
        } else {
            g_textFormatter.AppendText("'Captain, we've been sailing over @NUM months with only @NUM gold pieces to show for "
                            "it. Perhaps we should return to port and divide up the plunder.'\n",
                            (int)g_player.monthsAtSea, g_player.stock[GT_Gold]);
        }
        WordWrap(32, 0);
        ShowMessageBox(g_hudWidth / 20, g_hudHeight / 4 + 1, "snap", 0, (unsigned long)-1, 0, 0, -1,
                              0, 0);
        if ((g_gameFlags & GF_CrewComplained) && g_ships[shipIndex].type != ST_None) {
            for (int slot = FLEET_SIZE; slot < SHIP_COUNT; ++slot) {
                if (g_ships[slot].type == ST_None) {
                    Ship& deserter = g_ships[slot];
                    deserter = g_ships[shipIndex];
                    deserter.career = CAR_NothingSpecial;
                    deserter.nation = NAT_Pirate;
                    int haven = GetClosestCityEx(g_playerXPosLo, g_playerYPosLo, NM_Pirate, ANY_DISTANCE, ANY_CITY_TYPE,
                                                 CF_HiddenOrInland);
                    deserter.destinationCity = (short)haven;
                    deserter.startingCity = (short)haven;
                    deserter.crewCount = (short)(g_player.crew / 4);
                    deserter.stock.normal.gold = (short)(g_player.stock[GT_Gold] / 8);
                    deserter.flags = deserter.flags & ~SF_Persistent;
                    g_gameFlags |= GF_PassingTime;
                    for (int step = 0; step < 100; ++step) {
                        MoveShip(slot);
                    }
                    g_gameFlags &= ~GF_PassingTime;
                    break;
                }
            }
            RemoveShipAndCargoFromFleet(shipIndex);
            g_player.crew -= g_player.crew / 4;
            UpdateCrewAndCargoAllocation(0, 1);
            g_player.weariness -= 3;
            g_player.stock[GT_Gold] -= g_player.stock[GT_Gold] / 8;
            g_gameFlags &= ~GF_CrewComplained;
        } else {
            g_gameFlags |= GF_CrewComplained;
        }
    } else {
        g_gameFlags &= ~GF_CrewComplained;
    }

    if (g_sailingFrameCount != 0) {
        ++g_player.weariness;
        ++g_player.monthsAtSea;
    }

    // Food is counted in tenths of a ton: whole tons in the stock, the rest in g_nFoodTenthTonsExtra.
    if (!(g_player.specialists & SP_Cooper)) {
        g_player.stock[GT_Food] += g_player.stock[GT_Food] / -10;
    }
    int eaten = (g_player.crew + 1) / (((g_player.specialists & SP_Cooper) | 8) >> 2);
    int tenths = g_nFoodTenthTonsExtra + g_player.stock[GT_Food] * 10;
    int monthsOfFood;
    if (eaten == 0) {
        monthsOfFood = 12;
    } else {
        monthsOfFood = tenths / eaten;
    }
    tenths -= eaten;
    g_player.stock[GT_Food] = tenths / 10;
    g_nFoodTenthTonsExtra = tenths % 10;
    if (tenths < 0) {
        g_nFoodTenthTonsExtra = 0;
        g_player.stock[GT_Food] = 0;
        if (!(g_gameFlags & GF_PassingTime)) {
            g_textFormatter.SetText("Captain, the men are starving.");
            --g_player.morale;
            ++g_player.weariness;
            WordWrap(32, 0);
            strcpy(g_noticeText, g_strBuffer);
            g_transientMessageLife = 100;
            QueuePlaySound2D(S2D_Generic_Starving, -1, -1, -1, NULL, -1.0f, -1);
            g_gameFlags |= GF_CrewComplained;
        }
    } else {
        g_textFormatter.SetText(monthsOfFood > 3 ? "@NUM months food." : "Captain, we only have food for @NUM months.",
                     monthsOfFood);
    }

    int carpenter = g_player.specialists & SP_Carpenter;
    int sailmaker = g_player.specialists & SP_Sailmaker;
    for (int i = 0; i < FLEET_SIZE; ++i) {
        if (carpenter) {
            g_ships[i].hullDamage -= g_ships[i].hullDamage / 4;
        }
        if (sailmaker) {
            g_ships[i].sailDamage -= g_ships[i].sailDamage / 4;
        }
    }

#ifdef PIRATES_DC
    DcMonthly();
#endif
    // Four times in five, a delivery that has no ship takes effect on its own.
    for (int i = 0; i < DELIVERY_MISSION_COUNT; ++i) {
        DeliveryMission& delivery = g_deliveryMissions[i];
#ifdef PIRATES_DC
        // Director's Cut: one time in five (the news has time to spread), and a plague waits out its warning months.
        if (IsDcEnabled(DC_WorldEvents)) {
            if (delivery.type <= 0 || rand() % 5 != 0 || delivery.ship != -1 || DcPlagueWaiting(i)) {
                continue;
            }
        } else
#endif
        if (delivery.type <= 0 || rand() % 5 == 0 || delivery.ship != -1) {
            continue;
        }
        int target = delivery.targetCity;
        switch (delivery.type) {
        case MT_DeliverImmigrants:
            AddLogEvent(LE_ImmigrantsFlockingToCity, target, 0, 0);
            AddCityPopulation(g_cityStats[target], 10);
            break;
        case MT_DeliverMedicineMan:
            AddLogEvent(LE_MalariaStruckCity, target, 0, 0);
            g_cityStats[target].populationLevel -= g_cityStats[target].populationLevel / 3;
            break;
        case MT_DeliverNewGovernor:
            AddLogEvent(LE_NewGovernorOutcome, target, 0, 0);
            g_cityStats[target].wealthLevel += (200 - g_cityStats[target].wealthLevel) / 3;
            g_cities[target].playerFavor = 0;
            break;
        case MT_PiratesAttackTown:
            AddLogEvent(LE_PiratesAttackedCity, target, 0, 0);
            g_cityStats[target].wealthLevel -= g_cityStats[target].wealthLevel / 2;
            break;
        case MT_DeliverSeedlings:
            AddLogEvent(LE_HealthySugarCrop, target, 0, 0);
            g_cityStats[target].wealthLevel -= g_cityStats[target].wealthLevel / 3;
            break;
        }
        delivery.type = -1;
    }

    // Three random cities near the player move their opinion of him one step towards neutral.
    for (int n = 3; n != 0; --n) {
        int tries = 0;
        int cityIndex;
        for (;;) {
            cityIndex = rand() % MAJOR_CITIES;
            if (++tries < s_nearbyCityTries
                && GetRoughDistanceFromComponents(g_playerXPosLo - g_cityStats[cityIndex].xPosLo,
                                                  g_playerYPosLo - g_cityStats[cityIndex].yPosLo)
                       > s_nearbyCityDistance) {
                continue;
            }
            if (!(g_cityStats[cityIndex].flags & (CF_Invisible | CF_NoHarbour))) {
                break;
            }
        }
        short favor = g_cities[cityIndex].playerFavor;
        short step;
        if (favor > 0) {
            step = 1;
        } else {
            step = (favor >= 0) - 1;
        }
        g_cities[cityIndex].playerFavor = favor - step;
        g_cityStats[cityIndex].flags = g_cityStats[cityIndex].flags & ~(CF_DetailsKnown | CF_TravelerSoldMap);
    }

    for (int i = 1; i < TOP_PIRATE_COUNT; ++i) {
        if (g_topPirates[i].goldPlundered != 0) {
            while (rand() % 13 > i + 1) {
                ++g_topPirates[i].shipsCaptured;
                g_topPirates[i].goldPlundered += rand() % 1000;
            }
        }
    }

    UpdateAllCityAveragesAndGoodStatsAndReduceAnger(g_sailingFrameCount != 0 ? 0 : -1);

    for (int i = 0; i < MAJOR_CITIES; ++i) {
        if (rand() % 2 == 0) {
            g_cityStats[i].flags = g_cityStats[i].flags & ~CF_SentPirateHunter;
        }
        g_cityStats[i].flags = g_cityStats[i].flags & ~CF_HadMonthlyEvent;
    }

    for (int i = 0; i < CITY_COUNT; ++i) {
        int odds;
        switch (g_cityStats[i].type) {
        // The Indian artifact was meant for Indian villages; the original tests CT_EnglishCity.
        case CT_EnglishCity:
#ifdef PIRATES_MODERN
        // Gameplay fix: the original gives the Indian artifact's odds to the English cities (slow without it) and
        // the villages the default; the fix gives them to the villages and the English cities the default.
        case CT_IndianVillage:
            if (IsFixEnabled(FIX_ArtifactVillages) != (g_cityStats[i].type == CT_IndianVillage)) {
                odds = g_difficulty + 6;
                break;
            }
#endif
            odds = 12 / (g_player.specialItems[IT_IndianArtifact] + 1) + g_difficulty;
            break;
        case CT_JesuitMission:
            odds = 12 / (g_player.specialItems[IT_JesuitArtifact] + 1) + g_difficulty;
            break;
        default:
            odds = g_difficulty + 6;
            break;
        }
        if (rand1(odds) == 0) {
            g_cityStats[i].flags = g_cityStats[i].flags & ~CF_Cooldown;
        }
        if (rand1(g_difficulty + 4) == 0) {
            g_cityStats[i].flags = g_cityStats[i].flags & ~CF_Cooldown;
        }
    }

    // Two European nations may change their relation: neutral nations go to war, or sign a treaty when
    // between them they already fight four wars; nations at war make a truce when both fight more than one;
    // a treaty is cancelled.
#ifdef PIRATES_DC
    if (DcDiplomacyEvent()) {
        return;
    }
#endif
    int a = rand() % s_europeanNationCount;
    int b = rand() % s_europeanNationCount;
    if (a != b && rand() % 3 == 0) {
        int warsA = 0;
        int warsB = 0;
        for (int j = 0; j < s_europeanNationCount; ++j) {
            if (g_warPeace[a * NATION_SLOTS + j] == WP_War) {
                ++warsA;
            }
            if (g_warPeace[b * NATION_SLOTS + j] == WP_War) {
                ++warsB;
            }
        }
        int pair = b << 4 | a;
        eWarPeace relation = g_warPeace[a * NATION_SLOTS + b];
        if (relation == WP_PeaceTreaty) {
            AddLogEvent(LE_PeaceTreatyCanceled, pair, 0, 0);
            g_warPeace[b * NATION_SLOTS + a] = WP_Neutral;
            g_warPeace[a * NATION_SLOTS + b] = WP_Neutral;
        } else if (relation == WP_Neutral) {
            if (warsA + warsB >= 4) {
                AddLogEvent(LE_PeaceTreatySigned, pair, 0, 0);
                g_warPeace[b * NATION_SLOTS + a] = WP_PeaceTreaty;
                g_warPeace[a * NATION_SLOTS + b] = WP_PeaceTreaty;
            } else {
                AddLogEvent(LE_WarDeclared, pair, 0, 0);
                g_warPeace[b * NATION_SLOTS + a] = WP_War;
                g_warPeace[a * NATION_SLOTS + b] = WP_War;
            }
#ifdef PIRATES_MODERN
        // EndlessWars (game/Challenge.h): no truce. The draw is the same, so the rest of the game's chances are too.
        } else if (relation == WP_War && warsA > 1 && warsB > 1 && !g_bEndlessWars) {
#else
        } else if (relation == WP_War && warsA > 1 && warsB > 1) {
#endif
            AddLogEvent(LE_TruceDeclared, pair, 0, 0);
            g_warPeace[b * NATION_SLOTS + a] = WP_Neutral;
            g_warPeace[a * NATION_SLOTS + b] = WP_Neutral;
        }
    }
}

// Map limits, in medium units.
static const int s_seaCornerXMed = 215000;
#ifdef PIRATES_DC
// Director's Cut (2004 patch_bounds): the north-east corner opens to 287,500 so Bermuda is reachable, and the
// landing party may walk to x 447,500 / y 287,500 (Barbados).
static const int s_seaCornerYMed = 287500;
#else
static const int s_seaCornerYMed = 270000;
#endif
static const int s_seaEdgeXMed = 451200;
static const int s_seaNotchXMed = 437300;
static const int s_seaNotchYMed = 34680;
static const int s_landMinMed = 15000;
#ifdef PIRATES_DC
static const int s_landMaxXMed = 447500;
static const int s_landMaxYMed = 287500;
#else
static const int s_landMaxXMed = 437300;
static const int s_landMaxYMed = 280000;
#endif

static int ClampInt(int value, int lo, int hi)
{
    return __min(__max(value, lo), hi);
}

bool CheckIfOffTheMap(int xPosMed, int yPosMed, bool bForceLandingParty, bool bTurnAroundAndNotifyUser,
                      bool bInLandingParty)
{
    if (!bForceLandingParty) {
        bInLandingParty = (g_gameFlags & GF_InLandingParty) != 0;
    }
    if (!bInLandingParty) {
        Ship& flagship = g_ships[0];
        if (yPosMed > s_seaCornerYMed && xPosMed > s_seaCornerXMed) {
            if (bTurnAroundAndNotifyUser) {
                flagship.heading = ANGLE_HALF_TURN;
                if (abs(s_seaCornerXMed * HI_PER_MED - flagship.xPosHi)
                    < abs(s_seaCornerYMed * HI_PER_MED - flagship.yPosHi)) {
                    flagship.xPosHi = xPosMed * HI_PER_MED;
                    if (flagship.xPosHi >= s_seaCornerXMed * HI_PER_MED) {
                        flagship.xPosHi = s_seaCornerXMed * HI_PER_MED;
                    }
                } else {
                    flagship.yPosHi = yPosMed * HI_PER_MED;
                    if (flagship.yPosHi >= s_seaCornerYMed * HI_PER_MED) {
                        flagship.yPosHi = s_seaCornerYMed * HI_PER_MED;
                    }
                }
            }
        } else if (xPosMed > s_seaEdgeXMed) {
            if (bTurnAroundAndNotifyUser) {
                flagship.xPosHi = xPosMed * HI_PER_MED;
                flagship.heading = ANGLE_THREE_QUARTER_TURN;
                if (flagship.xPosHi >= s_seaEdgeXMed * HI_PER_MED) {
                    flagship.xPosHi = s_seaEdgeXMed * HI_PER_MED;
                }
            }
        } else if (xPosMed > s_seaNotchXMed && yPosMed < s_seaNotchYMed) {
            if (bTurnAroundAndNotifyUser) {
                if (abs(s_seaNotchXMed * HI_PER_MED - flagship.xPosHi)
                    < abs(s_seaNotchYMed * HI_PER_MED - flagship.yPosHi)) {
                    flagship.xPosHi = xPosMed * HI_PER_MED;
                    if (flagship.xPosHi >= s_seaNotchXMed * HI_PER_MED) {
                        flagship.xPosHi = s_seaNotchXMed * HI_PER_MED;
                    }
                    flagship.heading = ANGLE_THREE_QUARTER_TURN;
                } else {
                    flagship.yPosHi = yPosMed * HI_PER_MED;
                    if (flagship.yPosHi <= s_seaNotchYMed * HI_PER_MED) {
                        flagship.yPosHi = s_seaNotchYMed * HI_PER_MED;
                    }
                    flagship.heading = 0;
                }
            }
        } else {
            return false;
        }
        if (bTurnAroundAndNotifyUser) {
            g_textFormatter.SetText("You have strayed too far from the action. You turn around and set sail for "
                                     "the heart of the Caribbean!\n");
            WordWrap(48, 0);
            ShowMessageBox(g_hudWidth / 6, g_hudHeight / 16, "SNAP", 0, (unsigned long)-1, 0, 0, -1, 0,
                                  0);
        }
        return true;
    }

#ifdef PIRATES_MODERN
    // Gameplay fix: the original's eastern limit on land is the sea's south-eastern notch, west of Barbados (x 442000),
    // so a party that landed there was put into the water off its west coast, again and again. The fix takes the sea's
    // own edge, the notch included.
    int landMaxXMed =
        IsFixEnabled(FIX_BarbadosLanding) && yPosMed >= s_seaNotchYMed ? s_seaEdgeXMed : s_landMaxXMed;
#else
    const int landMaxXMed = s_landMaxXMed;
#endif
    if (yPosMed >= s_landMinMed && xPosMed >= s_landMinMed && yPosMed <= s_landMaxYMed && xPosMed <= landMaxXMed) {
        return false;
    }
    if (bTurnAroundAndNotifyUser) {
        for (int i = 0; i < s_landingPartySize; ++i) {
            g_landingParty.xPosHi[i] =
                ClampInt(g_landingParty.xPosHi[i], s_landMinMed * HI_PER_MED, landMaxXMed * HI_PER_MED);
            g_landingParty.yPosHi[i] =
                ClampInt(g_landingParty.yPosHi[i], s_landMinMed * HI_PER_MED, s_landMaxYMed * HI_PER_MED);
            g_landingParty.heading[i] += ANGLE_HALF_TURN;
            g_landingParty.destXPosHi[i] = g_landingParty.xPosHi[i];
            g_landingParty.destYPosHi[i] = g_landingParty.yPosHi[i];
            g_landingParty.animation[i] = 0;
        }
        UpdateSailingSounds(g_landingPartyModels[g_landingParty.memberKind[0]], -1);
    }
    if (bTurnAroundAndNotifyUser) {
        g_textFormatter.SetText("You have strayed too far from the action. You turn around and walk further inland.\n");
        WordWrap(48, 0);
        ShowMessageBox(g_hudWidth / 6, g_hudHeight / 16, "SNAP", 0, (unsigned long)-1, 0, 0, -1, 0, 0);
    }
    return true;
}
