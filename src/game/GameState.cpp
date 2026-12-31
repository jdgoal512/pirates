#include "game/GameState.h"
#include "dc/DcWorld.h"

#include <stdlib.h>
#include <string.h>

#include "audio/AudioControl.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "audio/TownSounds.h"
#include "core/Angles.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "duel/Duel.h"
#include "game/Challenge.h"
#include "game/CityEconomy.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/NameTables.h"
#include "game/SaveGame.h"
#include "game/ShipSpawn.h"
#include "land/LandBattleLoop.h"
#include "render/SceneModel.h"
#include "render/Wake.h"
#include "scene/MaroonAndPrison.h"
#include "scene/PlunderScene.h"
#include "sneak/SneakAroundTown.h"
#include "terrain/LandscapeConfig.h"
#include "town/TownMenu.h"
#include "town/Tavern.h"
#include "town/Governor.h"
#include "town/TownLeaders.h"
#include "town/TradeScreen.h"
#include "ui/MessageBox.h"
#include "input/Input.h"

// ApproachTown's choices.
enum {
    APPROACH_Leave = 0,
    APPROACH_Enter = 1,  // enter the town openly, or sneak in
    APPROACH_Attack = 2,
};

static void ResetShipWake(int shipIndex) {
    ShipWake* wake = g_shipWakes[shipIndex];
    if (wake != 0) {
        delete wake;
        g_shipWakes[shipIndex] = 0;
    }
    ++g_shipWakeAges[shipIndex];
}

static __forceinline void AssignShipName(NameRecord& dst, const NameRecord& src) {
    dst.text = src.text.m_chars;
    dst.gender = src.gender;
    dst.plural = src.plural;
}

void InitializeGameData() {
    g_elapsedGameTicks = 0;
    g_sailingFrameCount = 0;
    g_logEventCount = 0;
    memset(g_warPeace, 0, sizeof(g_warPeace));

    int a, b;
    do {
        a = rand() % 4;
        b = rand() % 4;
    } while (a == b);
    if (g_difficulty != 0) {
        g_warPeace[a + b * NATION_SLOTS] = WP_PeaceTreaty;
        g_warPeace[b + a * NATION_SLOTS] = WP_PeaceTreaty;
    }
    // Pirates and Indians are at war with the four crowns; each crown starts at war with one other, more
    // often than not with Spain.
    for (int nation = 0; nation < NAT_Pirate; ++nation) {
        do {
            a = rand1(rand() % 2 ? 1 : 4);
            b = rand() % 4;
        } while (a == b);
        if (g_warPeace[b + a * NATION_SLOTS] != WP_War) {
            g_warPeace[a + b * NATION_SLOTS] = WP_War;
            g_warPeace[b + a * NATION_SLOTS] = WP_War;
        }
        g_warPeace[NAT_Pirate * NATION_SLOTS + nation] = WP_War;
        g_warPeace[NAT_Indian * NATION_SLOTS + nation] = WP_War;
        g_warPeace[nation * NATION_SLOTS + NAT_Pirate] = WP_War;
        g_warPeace[nation * NATION_SLOTS + NAT_Indian] = WP_War;
    }
#ifdef PIRATES_DC
    // Director's Cut: Venice starts at war with Spain (a nation with no enemy would spin the 'nation at war with'
    // picks forever).
    if (IsDcEnabled(DC_Venice)) {
        g_warPeace[NAT_Venice + NAT_Spanish * NATION_SLOTS] = WP_War;
        g_warPeace[NAT_Spanish + NAT_Venice * NATION_SLOTS] = WP_War;
    }
#endif

    memset(g_cities, 0, sizeof(g_cities));
    memset(g_cityLastShipTicks, 0, sizeof(g_cityLastShipTicks));
    memset(g_ships, 0, sizeof(g_ships));
    for (Ship* s = g_ships; s < g_ships + SHIP_COUNT; ++s) {
        s->type = ST_None;
    }
    LoadShipNames();
    LoadCityNames();
#ifdef PIRATES_DC
    DcNameBermuda();
#endif
    LoadPirateNames();
    NamePlayerShipsRevenge();

    for (City* c = g_cities; c < g_cities + MAJOR_CITIES; ++c) {
        int beauty = rand() % 3;
        c->escortOrAttackMission = -1;
        c->unusedMission = -1;
        c->daughterBeauty = beauty;
    }
    for (int i = 0; i < CITY_COUNT; ++i) {
        City& c = g_cities[i];
        CityStats& stats = g_cityStats[i];
        CityLocation& loc = g_cityLocations[i];
        memset(c.townHeights, 0xff, sizeof(c.townHeights));
        if (stats.populationLevel < 5) {
            stats.populationLevel = 5;
        }
        int population = stats.populationLevel;
        stats.populationLevel = (unsigned char)((stats.populationLevel + 1) / 2 + rand1(population));
        int wealth = stats.wealthLevel;
        int swing = wealth < 100 ? wealth : 200 - wealth;
        stats.wealthLevel += rand1(swing * 2) - swing;
        stats.garrisonLevel = (char)(rand1(stats.wealthLevel / 5 + stats.populationLevel) + 1);
        if (stats.nation == NAT_Spanish || stats.nation == NAT_Dutch) {
            c.sophistication = (short)stats.wealthLevel;
        } else {
            c.sophistication = (short)(stats.wealthLevel / 2);
        }
        short dir;
        if (i < MAJOR_CITIES) {
            dir = (short)(((int)((unsigned int)loc.pierHeading >> 24) + 16) >> 5 & 7);
        } else {
            dir = (short)GetShipLaunchDirection(i);
            loc.pierHeading = (DirectionToHeading(dir) - 0x0f000001) & 0xff000000;
        }
        c.shipLaunchDirection = dir;
        g_landCountMap[(g_dirToXOffset[dir] + stats.xPosLo) * MAP_HEIGHT + g_dirToYOffset[dir] + stats.yPosLo] = 0;
    }
    UpdateAllCityAveragesAndGoodStatsAndReduceAnger(1);

    memset(&g_topPirates[0], 0, sizeof(TopPirate));
    for (int i = 1; i < TOP_PIRATE_COUNT; ++i) {
        TopPirate& tp = g_topPirates[i];
        tp.flags = TPF_None;
        tp.goldPlundered = (28000 / (i + 1) + rand() % 100 + 36000 - 4000 * i) * 2;
        tp.shipsCaptured = (short)(50 / (i + 1));
        tp.citiesRansacked = (short)(6 / (i + 1));
        tp.promotionsEarned = (short)(30 / (i + 2));
        tp.treasuresFound = (short)(12 / (i + 2));
        tp.ordinal = (short)i;
        tp.uniqueItems = (short)(30 / (i + 3));
        switch (i) {
            case 1:
                tp.shipType = ST_LargeFrigate;
                break;
            case 2:
                tp.shipType = ST_Frigate;
                break;
            case 3:
                tp.shipType = ST_BrigOfWar;
                break;
            case 4:
                tp.shipType = ST_Brig;
                break;
            case 5:
            case 6:
                tp.shipType = ST_Brigantine;
                break;
            case 7:
                tp.shipType = ST_RoyalSloop;
                break;
            case 8:
            case 9:
                tp.shipType = ST_SloopOfWar;
                break;
        }
    }
    memset(g_mapQuests, 0, sizeof(g_mapQuests));
    // The appearance the intro's tables chose survives the reset (docs/features/player_model.md).
    char appearance = g_player.appearance;
    memset(&g_player, 0, sizeof(g_player));
    g_player.appearance = appearance;
    ResetPlayer(true, RST_LoseEverything);
    g_player.topPirateOrdinalNoticed = 10;
    g_topPirates[0].ordinal = 10;
    for (int i = 1; i < TOP_PIRATE_COUNT; ++i) {
        TopPirate& tp = g_topPirates[i];
        if (tp.goldPlundered == 0) {
            continue;
        }
        short shipIndex = (short)CreateVillainShip(tp.baseCity, tp.shipType);
        tp.shipIndex = shipIndex;
        Ship& s = g_ships[shipIndex];
        s.nameIndex = (short)i;
        if (i == 1) {
            s.nameIndex = 28;
        } else if (i == 3) {
            s.nameIndex = 1;
        } else if (i == 5) {
            s.nameIndex = 30;
        }
        s.stock.topPirate.topPirateOwner = (short)i;
        s.stock.topPirate.gold = (short)(rand() % 100 + tp.goldPlundered / 10);
        s.flags = s.flags | SF_HasTopPirate | SF_Persistent;
        for (int k = 0; k <= i; ++k) {
            s.upgrades &= ~(1 << rand() % 8);
        }
    }
}

int GetDayOfMonth(int ticks) {
    int year = g_eraStartYear + g_elapsedYears;
    bool leapYear = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    int month = ticks / TICKS_PER_MONTH % 12;
    int days = g_daysPerMonth[month];
    if (leapYear && month == MON_February) {
        ++days;
    }
    return ticks % TICKS_PER_MONTH * days / TICKS_PER_MONTH + 1;
}

int GetCrewHappiness() {
#ifdef PIRATES_MODERN
    if (g_bReformedCrewHappiness) {
        return GetReformedCrewHappiness();
    }
#endif
    int n = g_player.weariness - 4 + g_difficulty;
    n = n * n / 4 - g_player.specialItems[IT_Instrument] * 4;
    if (n < 1) {
        n = 1;
    } else if (n > 999) {
        n = 999;
    }
    int crew = g_player.crew + ((g_player.specialists & SP_Cook) ? 1 : 20);
    int level = (g_player.stock[GT_Gold] + 500) / crew / n;
    if (level < 0) {
        return 0;
    }
    if (level > 4) {
        level = 4;
    }
    return level;
}

// 0 (young) to 7; also sets the player's portrait age, 0 to 2.
int GetAgeLevel() {
#ifdef PIRATES_MODERN
    // The Challenge Pack's slower aging ([Challenge] AgingRate): the effects of age come from a slower count of years.
    int level = GetAgingYears(g_elapsedYears) * 2
                / ((g_playerSkill == PS_Medicine) * 2 + 6 + g_player.specialItems[IT_Medicine]);
#else
    int level = g_elapsedYears * 2 / ((g_playerSkill == PS_Medicine) * 2 + 6 + g_player.specialItems[IT_Medicine]);
#endif
    if (level < 0) {
        level = 0;
    } else if (level > 7) {
        level = 7;
    }
    int aging = level / ((g_playerSkill == PS_Medicine) + 2);
    if (aging < 0) {
        g_player.aging = 0;
        return level;
    }
    if (aging > 2) {
        aging = 2;
    }
    g_player.aging = (char)aging;
    return level;
}

int GetAvailableCargoSpace(bool bIncludeLastShip) {
    int space = 0;
    int lastShipCargo = 0;
    for (int i = 0; i < FLEET_SIZE; ++i) {
        if (g_ships[i].type != ST_None) {
            space += g_shipTypes[g_ships[i].type].maxCargo;
            lastShipCargo = g_shipTypes[g_ships[i].type].maxCargo;
        }
    }
    space -= g_player.stock[GT_Food] + g_player.stock[GT_Luxuries] + g_player.stock[GT_Goods] +
             g_player.stock[GT_Spice] + g_player.stock[GT_Sugar] + g_player.stock[GT_Cannons];
    if (!bIncludeLastShip) {
        space -= lastShipCargo;
    }
    return space;
}

int GetCrewCapacity(bool bIncludeLastShip) {
    int capacity = 0;
    int lastShipCrew = 0;
    for (int i = 0; i < FLEET_SIZE; ++i) {
        if (g_ships[i].type != ST_None) {
            lastShipCrew = g_shipTypes[g_ships[i].type].maxCrew;
            capacity += lastShipCrew;
            if (g_ships[i].upgrades & SU_TripleHammocks) {
                capacity += lastShipCrew / 2;
            }
        }
    }
    if (!bIncludeLastShip) {
        capacity -= lastShipCrew;
    }
    return capacity;
}

// Adds g_ships[shipIndex] to the player's fleet; false when the fleet is full.
bool CaptureShip(int shipIndex) {
    for (int i = 0; i < FLEET_SIZE; ++i) {
        if (g_ships[i].type == ST_None) {
            ++g_player.nShips;
            Ship& s = g_ships[i];
            s = g_ships[shipIndex];
            s.flags = SF_Persistent | SF_InView;
            s.career = 0;
            s.heading = g_ships[0].heading;
            s.escortEscorting = 0;
            s.opponent = 0;
            s.maneuverability = 3;
            GetShipName(shipIndex);
            AssignShipName(g_playerShipNames[i], g_sTmpShipName);
            return true;
        }
    }
    QueuePlaySound2D(S2D_Carib_Boing,-1, -1, -1, NULL, -1.0f, -1);
    return false;
}

// Adds a captured PvP ship -- the peer's flagship's class, with its upgrades, handling and guns -- to the player's
// fleet; the captured ship's fleet slot, or -1 when the fleet is full (the "boing" as CaptureShip's). The peer's
// ship is not a local Ship, so the capture fills a free fleet slot from the type and nation instead of copying one:
// it takes the flagship's heading, stands a fleet spacing behind it, carries the peer's ship state (its upgrades,
// handling and guns -- net/NetProto.h's presence fields, version 11; before, a placeholder handling and the
// winner's own guns), carries no cargo, and its crew comes from the caller's UpdateCrewAndCargoAllocation (as a
// single-player capture's does). The name is a fresh pick from the nation's list for the class (GetNewShipName).
int CapturePvpShip(int shipType, int shipNation, int upgrades, int maneuverability, int cannons) {
    for (int i = 0; i < FLEET_SIZE; ++i) {
        if (g_ships[i].type == ST_None) {
            ++g_player.nShips;
            Ship& s = g_ships[i];
            memset(&s, 0, sizeof(Ship));
            s.type = (short)shipType;
            s.nation = (short)shipNation;
            s.flags = SF_Persistent | SF_InView;
            s.career = 0;
            s.heading = g_ships[0].heading;
            // A fleet spacing behind the flagship, the formation offset game/CrewAllocation.cpp's gathering uses.
            s.xPosHi = g_ships[0].xPosHi - SafeGetAxisAlignedDistance(g_ships[0].heading, 333333);
            s.yPosHi = g_ships[0].yPosHi - SafeGetAxisAlignedDistance(g_ships[0].heading + ANGLE_QUARTER_TURN,
                                                                      333333);
            // The peer's own ship state (the wire's presence fields): its upgrades, its handling and its guns.
            s.upgrades = (short)upgrades;
            s.maneuverability = (short)maneuverability;
            s.cannon = (short)cannons;
            s.hailFrame = -1;
            s.nameIndex = -1;
            s.createdTime = g_elapsedGameTicks;
            GetNewShipName(i);
            AssignShipName(g_playerShipNames[i], g_sTmpShipName);
            return i;
        }
    }
    QueuePlaySound2D(S2D_Carib_Boing,-1, -1, -1, NULL, -1.0f, -1);
    return -1;
}

void RemoveShipFromFleet(int shipIndex) {
    if (shipIndex == 0 && g_player.nShips > 1) {
        int x = g_ships[0].xPosHi;
        g_ships[0].xPosHi = g_ships[1].xPosHi;
        g_ships[1].xPosHi = x;
        int y = g_ships[0].yPosHi;
        g_ships[0].yPosHi = g_ships[1].yPosHi;
        g_ships[1].yPosHi = y;
        int heading = g_ships[0].heading;
        g_ships[0].heading = g_ships[1].heading;
        g_ships[1].heading = heading;
    }
    NameRecord* names = g_playerShipNames;
    for (int i = shipIndex; i < FLEET_SIZE - 1; ++i) {
        g_ships[i] = g_ships[i + 1];
        ResetShipWake(i);
        AssignShipName(names[i], names[i + 1]);
    }
#ifdef PIRATES_BUGFIX
    // The slot emptied is the fleet's last; 3 is left from a fleet of four.
    ResetShipWake(FLEET_SIZE - 1);
#else
    ResetShipWake(3);
#endif
    --g_player.nShips;
    g_ships[FLEET_SIZE - 1].type = ST_None;
}

// Makes the fleet's ship shipIndex the flagship; the old flagship goes to the end of the fleet.
void MakeFlagship(int shipIndex) {
    NameRecord* names = g_playerShipNames;
    Ship oldFlagship = g_ships[0];
    int nameGender = names[0].gender;
    int namePlural = names[0].plural;
    String oldName(names[0].text);
    g_ships[0].type = ST_None;
    CaptureShip(shipIndex);
    RemoveShipFromFleet(shipIndex);

    int last = g_player.nShips - 1;
    g_ships[last] = oldFlagship;
    names[last].text = oldName.m_chars;
    names[last].gender = nameGender;
    names[last].plural = namePlural;
    Ship& moved = g_ships[g_player.nShips - 1];
    int x = moved.xPosHi;
    moved.xPosHi = g_ships[0].xPosHi;
    g_ships[0].xPosHi = x;
    int y = moved.yPosHi;
    moved.yPosHi = g_ships[0].yPosHi;
    g_ships[0].yPosHi = y;
    int heading = moved.heading;
    moved.heading = g_ships[0].heading;
    g_ships[0].heading = heading;
    int speed = moved.speed;
    moved.speed = g_ships[0].speed;
    g_ships[0].speed = speed;
    ResetShipWake(0);
    ResetShipWake(g_player.nShips - 1);
    g_ships[g_player.nShips - 1].flags = SF_Persistent | SF_InView;
}

// Angers attackedNation (and, on harder levels, its allies) and pleases its enemies, noting both in the newest
// event log entry. Sacking a town costs the victim's favour twice while it is still positive.
void AdjustFavorAfterAttack(int favorPoints, int bAngerNations, eNation attackedNation) {
    LogEntry& entry = g_eventLog[g_logEventCount - 1];
    if (bAngerNations != 0 && (g_difficulty != 0 || favorPoints > 1)) {
        g_player.favorWithNations[attackedNation] -= (short)favorPoints;
        if (g_player.favorWithNations[attackedNation] > 0) {
            g_player.favorWithNations[attackedNation] -= (short)favorPoints;
        }
#ifdef PIRATES_MODERN
        // AttackMakesWanted and AttackCostsRank (game/Challenge.h): the European nations only, where the original
        // angers them.
        if (attackedNation >= NAT_Spanish && attackedNation <= NAT_Dutch) {
            if (g_bAttackMakesWanted && g_player.favorWithNations[attackedNation] > -favorPoints) {
                g_player.favorWithNations[attackedNation] = (short)-favorPoints;
            }
            if (g_attackRankCost == ATTACK_RANK_EVERY) {
                TakeRankForAttack(attackedNation);
            }
        }
#endif
        entry.offended |= 1 << attackedNation;
    }
    for (int nation = 0; nation < NAT_Pirate; ++nation) {
        eWarPeace relation = g_warPeace[attackedNation + nation * NATION_SLOTS];
        if (relation == WP_War) {
            g_player.favorWithNations[nation] += (short)favorPoints;
            entry.pleased |= 1 << nation;
            if (favorPoints > 1) {
                entry.pleased |= MP_GreatlyAffected;
            }
        }
        if (bAngerNations != 0 && relation == WP_PeaceTreaty && g_difficulty != 0) {
            g_player.favorWithNations[nation] -= (short)favorPoints;
            entry.offended |= 1 << nation;
        }
    }
#ifdef PIRATES_DC
    DcFavorForOwners(attackedNation, favorPoints, bAngerNations != 0);
#endif
}

#ifdef PIRATES_DC
void DcFavorForOwners(int victim, int amount, bool hostile)
{
    if (!IsDcEnabled(DC_Venice) && !IsDcEnabled(DC_AllOwners)) {
        return;
    }
    if (victim < 0 || victim >= NATION_SLOTS) {
        return;
    }
    for (int nation = NAT_Pirate; nation < NATION_SLOTS; ++nation) {
        eWarPeace relation = g_warPeace[victim + nation * NATION_SLOTS];
        short& favor = g_player.favorWithNations[nation];
        if (relation == WP_War) {
            favor += (short)amount;
        } else if (relation == WP_PeaceTreaty && hostile && g_difficulty != 0 && favor > -5) {
            favor -= (short)amount;
            if (favor < -5) {
                favor = -5;
            }
        }
    }
}
#endif

void AddCityFavorAndUpdateLog(int cityIndex, int favorPoints) {
    g_cities[cityIndex].playerFavor += (short)favorPoints;
    char nation = g_cityStats[cityIndex].nation;
    g_player.favorWithNations[nation] += (short)favorPoints;
    LogEntry& entry = g_eventLog[g_logEventCount - 1];
    if (entry.time == g_elapsedGameTicks) {
        entry.pleased |= 1 << nation;
        if (favorPoints > 1) {
            entry.pleased |= MP_GreatlyAffected;
        }
    }
}

// Draws the plunder screen's coins: one stack for every 20 of shownGold's share of totalGold.
void DrawGoldPile(int shownGold, int totalGold, int x, int y) {
    float shownFraction = (float)shownGold / totalGold;
    int savedVariant = g_hudModelCount;
    if (totalGold < 0) {
        totalGold = 0;
    } else if (totalGold > 1500) {
        totalGold = 1500;
    }
    int coins = (int)(totalGold * shownFraction);
    int spacing;
    while ((spacing = g_hudWidth * 28 / (totalGold + 2000)) == 0) {
        totalGold /= 2;
        coins /= 2;
    }
    int stacks = coins / 20;
    if (stacks > 0) {
        int stackHeight = totalGold / 2000 + 3;
        x -= totalGold / 20 * spacing / 2;
        g_hudModelCount = 2;
        for (int i = 0; i < stacks; ++i) {
            g_hudModelCount = (unsigned int)(g_hudModelCount - 2) % 50 + 2;
            DrawHudModel(&g_goodIcons[GT_Gold], (int)(x + g_goodIcons[GT_Gold].m_width * 0.25f),
                      (int)(y - i * 5 % 8 * stackHeight - 12 + g_goodIcons[GT_Gold].m_height * 0.25f), 50.0f, 0.0f);
            x += spacing;
        }
    }
    g_hudModelCount = savedVariant;
}

void ShowCapturedLootScreen(int mode, int* capturedStock, int* itemPrices, int unused, int cityIndex, int shipIndex,
                            bool prizeOffered) {
    delete new TradeScreen(prizeOffered, cityIndex, mode, capturedStock, itemPrices, shipIndex);
    g_framesToSkip = 1;
}

// Throws cargo overboard, one unit at a time in a fixed order of goods, until the fleet's holds suffice.
void DumpExtraCargo() {
    int dumpOrder[6] = {GT_Sugar, GT_Goods, GT_Spice, GT_Luxuries, GT_Food, GT_Cannons};
    while (GetAvailableCargoSpace(true) < 0) {
        for (int i = 0; i < 6; ++i) {
            if (g_player.stock[dumpOrder[i]] > 0) {
                --g_player.stock[dumpOrder[i]];
                break;
            }
        }
    }
}

// The player arrives at a town that fires on him, or at any town over land: leave, enter or sneak in, or attack.
// Returns 1 when the player enters the town openly or has sacked it, else 0.
int ApproachTown(int cityIndex) {
    NameRecord* cityNames = g_cityNames;
    CityStats& stats = g_cityStats[cityIndex];
    g_screenStack[g_screenDepth] = g_screenId;
    g_screenId |= ((g_gameFlags & GF_InLandingParty) | 0x14) >> 2;
    ++g_screenDepth;
    g_textFormatter.SetText("As you approach the town of @CITYNAME the harbor batteries open fire! Do you...\n Sail away.\n "
                 "Sneak into town.\n Attack the town. (@NUM pirates vs. @NUM soldiers)\n",
                 cityNames[cityIndex], g_player.crew, stats.garrisonLevel * SOLDIERS_PER_GARRISON_LEVEL);
    WordWrap(48, 0);
    int disabledChoices = 0;
    if (g_player.crew < stats.garrisonLevel * 7) {
        disabledChoices = 1 << APPROACH_Attack;
    }
    int choice;
#ifdef PIRATES_MODERN
    // The replay of a loaded Iron-man town fight (game/Challenge.h): the choice the fight was.
    if (g_bIronManResolving
        && (g_ironManFight.kind == IMF_TownAttack || g_ironManFight.kind == IMF_TownSneak)) {
        choice = g_ironManFight.kind == IMF_TownAttack ? APPROACH_Attack : APPROACH_Enter;
    } else
#endif
    if (g_gameFlags & GF_InLandingParty) {
        City& c = g_cities[cityIndex];
#ifdef PIRATES_MODERN
        // Disguises on foot: the disguise counts as favour with the town, both against its batteries' threshold and
        // against its anger.
        int favor = c.playerFavor;
        if (g_bDisguisesOnFoot) {
            favor += DISGUISE_FAVOR_PER_LEVEL * (unsigned char)g_player.specialItems[IT_Disguise];
        }
        if (g_player.favorWithNations[stats.nation] + favor < g_difficulty - 4 ||
            c.angerAtPlayer >= ((unsigned char)g_player.promotions[stats.nation] - g_difficulty + 5 + favor) * 50) {
#else
        if (g_player.favorWithNations[stats.nation] + c.playerFavor < g_difficulty - 4 ||
            c.angerAtPlayer >=
                ((unsigned char)g_player.promotions[stats.nation] - g_difficulty + 5 + c.playerFavor) * 50) {
#endif
            g_textFormatter.SetText("As you approach the town of @CITYNAME the town batteries open fire! ",
                         cityNames[cityIndex]);
            g_textFormatter.AppendText("Do you...\n Leave town.\n Sneak into town.\n Attack the town. (@NUM pirates vs. @NUM "
                            "soldiers)\n",
                            g_player.crew, stats.garrisonLevel * SOLDIERS_PER_GARRISON_LEVEL);
            WordWrap(48, 0);
            choice = ShowMessageBox(g_hudWidth / 6, g_hudHeight / 16 + 1, "SNAP", disabledChoices, -1,
                                           0, 0, -1, 0, 0);
        } else {
            g_textFormatter.SetText("You approach the town of @CITYNAME. ", cityNames[cityIndex]);
            g_textFormatter.AppendText("Do you...\n Leave town.\n Enter the town.\n Attack the town. (@NUM pirates vs. @NUM "
                            "soldiers)\n",
                            g_player.crew, stats.garrisonLevel * SOLDIERS_PER_GARRISON_LEVEL);
            WordWrap(48, 0);
            choice = ShowMessageBox(g_hudWidth / 6, g_hudHeight / 16 + 1, "SNAP", disabledChoices, -1,
                                           0, 0, -1, 0, 0);
            if (choice == APPROACH_Enter) {
                PopScreenState();
                return 1;
            }
        }
    } else {
        choice = ShowMessageBox(g_hudWidth / 3, g_hudHeight / 16 + 1, "SNAP", disabledChoices, -1, 0,
                                       0, -1, 0, 0);
    }
    PopScreenState();

    if (choice == APPROACH_Attack) {
#ifdef PIRATES_MODERN
        // Iron-man: the career's save notes the attack and its duel or battle (game/Challenge.h), so that loading it
        // replays the attack: as decided, or lost if a close cut the fight short.
        IronManFightGuard ironManFight(IMF_TownAttack, cityIndex);
#endif
        StopSailingSounds();
        int soldiers = stats.garrisonLevel * SOLDIERS_PER_GARRISON_LEVEL;
        DuelOutcome result;
        DuelOutcome outcome;
        bool won;
        if (stats.garrisonLevel < 5) {
            g_textFormatter.SetText("As your men storm the ramparts, the Captain of the Guard blocks your path.\n");
            WordWrap(40, 0);
            ShowMessageBox(g_hudWidth / 6, g_hudHeight / 16 + 1, "SNAP", 0, -1, 0, 0, -1, 0, 0);
            g_textFormatter.SetText("Captain of the Guard");
            outcome = *Duel(DST_Ramparts,&result, g_player.crew, 4, stats.garrisonLevel * SOLDIERS_PER_GARRISON_LEVEL, 4,
                            stats.nation, V_None, -1, 0, 0);
            g_player.crew = outcome.playerCrew;
            won = outcome.wonLost == DO_Won;
        } else {
            outcome = RunLandBattle(cityIndex);
            if (outcome.playerCrew < g_player.crew) {
                g_player.crew = outcome.playerCrew;
            }
            won = outcome.wonLost == DO_Won;
            if (won) {
                stats.garrisonLevel /= 2;
            }
        }
        if (!won) {
            if (outcome.playerCrew <= 1) {
                g_textFormatter.SetText("You are captured and locked away in the @CITYNAME prison.\n",
                             cityNames[cityIndex]);
                WordWrap(32, 0);
                SpendTimeInPrison(cityIndex);
            }
            StartSailingSounds();
            return 0;
        }

        int ransom = GetCityProsperity(cityIndex) * 50;
        ransom += rand1(ransom * 2);
        ransom -= ransom % 100;
        BeginPlunderScene(PS_LAND_BATTLE, -1, false);
        g_textFormatter.SetText("The sack of @CITYNAME yields a ransom of @NUM gold pieces!\n", cityNames[cityIndex],
                     ransom);
#ifdef PIRATES_DC
        int silver = DcSilverTrainSack(cityIndex);
        if (silver != 0) {
            g_textFormatter.AppendText("The Silver Train was waiting in the town! Its silver is worth another @NUM gold "
                                       "pieces.\n", silver);
            ransom += silver;
        }
#endif
        WordWrap(48, 0);
        ShowMessageBox(g_hudWidth / 16, g_hudHeight / 16, "", 0, -1,
                              DrawPlunderScene, 0, -1, 0, 0);
        g_player.stock[GT_Gold] += ransom;
        g_topPirates[0].goldPlundered += ransom;
        AddLogEvent(LE_PlayerCapturedTown, cityIndex, -1, 0);
        AdjustFavorAfterAttack(2, 1, (eNation)stats.nation);
#ifdef PIRATES_MODERN
        // AttackCostsRank at "sacking towns": the sack costs a rank with the town's nation (at "every attack",
        // AdjustFavorAfterAttack has taken it already).
        if (g_attackRankCost == ATTACK_RANK_TOWNS) {
            TakeRankForAttack(stats.nation);
        }
#endif
        if (g_player.crew > soldiers && !(stats.flags & CF_MarriedDaughter)) {
            g_textFormatter.SetText("Would you like to appoint a new governor?\n");
            int lastGovernor = NAT_Dutch;
#ifdef PIRATES_DC
            // Director's Cut: all eight owners, in id order (the choice is the nation). Pirates, Indians and
            // Jesuits make the town a haven, village or mission (type = owner, as the crowns'); Venice keeps the
            // town's crown type (or the settlement's).
            if (IsDcEnabled(DC_Venice) || IsDcEnabled(DC_AllOwners)) {
                g_textFormatter.AppendText(" Yes, a Spanish Viceroy.\n Yes, an English Lord.\n Yes, a French "
                                            "Nobleman.\n Yes, a Dutch Burgher.\n Yes, a Pirate Captain.\n Yes, an "
                                            "Indian Chief.\n Yes, a Jesuit Abbot.\n Yes, a Venetian Patrician.\n "
                                            "No thanks.\n");
                lastGovernor = NAT_Venice;
            } else
#endif
            g_textFormatter.AppendText(" Yes, a Spanish Viceroy.\n Yes, an English Lord.\n Yes, a French "
                                        "Nobleman.\n Yes, a Dutch Burgher.\n No thanks.\n");
            int governor = ShowMessageBox(g_hudWidth / 16, g_hudHeight / 16, "", 1 << stats.nation,
                                                 -1, DrawPlunderScene, 0, -1, 0, 0);
            g_framesToSkip = 1;
            if (governor != -1 && governor <= lastGovernor && governor != stats.nation) {
                char nation = (char)governor;
                int type = governor;
#ifdef PIRATES_DC
                if (governor == NAT_Venice) {
                    type = stats.type == CT_Settlement || stats.type < CT_PirateHaven ? stats.type : CT_SpanishCity;
                }
#endif
                stats.type = (eCityType)type;
                stats.nation = nation;
                AddLogEvent(LE_PlayerCapturedTown, cityIndex, nation, 0);
                AddCityFavorAndUpdateLog(cityIndex, 2);
                if (g_player.favorWithNations[nation] <= 0) {
                    g_player.favorWithNations[nation] = 1;
                }
                g_cities[cityIndex].romanceProgress = 0;
                g_cities[cityIndex].angerAtPlayer = 0;
                stats.flags = stats.flags | CF_ChangedHands | CF_PlayerInstalledGovernor;
            }
        }
        EndPlunderScene();
        QueueStopMusic(S2D_Generic_Plunder,1.0f);
        City& c = g_cities[cityIndex];
        if (c.playerFavor <= 0) {
            c.playerFavor = 1;
        }
        if (stats.nation != NAT_French) {
            stats.treasure /= 4;
        }
        if (stats.nation != NAT_Dutch) {
            stats.populationLevel -= rand1(stats.populationLevel >> 1);
        }
        c.sophistication -= (short)rand1(c.sophistication / 2);
        ++g_topPirates[0].citiesRansacked;
        stats.wealthLevel = 0;
        return 1;
    }
    if (choice != APPROACH_Enter) {
        return 0;
    }

    StopSailingSounds();
    unsigned int savedGameFlags = g_gameFlags;
    g_screenStack[g_screenDepth] = g_screenId;
    ++g_screenDepth;
    SetCameraNearFar(g_spCamera, 1000.0f, 100000.0f);
#ifdef PIRATES_MODERN
    // Iron-man: the career's save notes the sneak (game/Challenge.h), so that loading it has the player caught if a
    // close cut it short; caught, the prison takes over.
    IronManFightGuard ironManFight(IMF_TownSneak, cityIndex);
#endif
    if (SneakAroundTown(cityIndex, (eNation)stats.nation, 0, 0) == 0) {
        SpendTimeInPrison(cityIndex);
        PopScreenState();
        StartSailingSounds();
        return 0;
    }
#ifdef PIRATES_MODERN
    // In: the town that follows is a visit, not the fight.
    ironManFight.End();
#endif
    if (g_bQuitting) {
        return 0;
    }
    PushTownScreenState();
    StartTownSounds(false);
#ifdef PIRATES_MODERN
    PadTownMenuScope padTownMenu;
#endif
    switch (g_sneakDestination) {
        case SD_GovernorsMansion:
            if (stats.nation < NAT_Indian || stats.nation > NAT_Jesuit) {
                QueuePlayMusic(S2D_Carib_Town_GovMansion_Music,1, 2.0f, 1, -1, -1, -1, 0, g_townMusicVariant);
            }
            SpeakToLeader(cityIndex);
            g_framesToSkip = 1;
            break;
        case SD_Tavern:
            if (stats.nation < NAT_Indian || stats.nation > NAT_Jesuit) {
                QueuePlayMusic(S2D_Carib_Town_Tavern_Music,1, 2.0f, 1, -1, -1, -1, 0, g_townMusicVariant);
            }
            g_gameFlags |= GF_InTownScene;
            g_talkedToInTavern = 0;
            VisitTavern(cityIndex);
            g_gameFlags &= ~GF_InTownScene;
            g_framesToSkip = 1;
            break;
    }
    PopScreenState();
    g_pLandscapeManager->m_framesSinceStreaming = 10;
    StopTownSounds(false);
    PopScreenState();
    g_gameFlags = savedGameFlags;
    StartSailingSounds();
    return 0;
}
