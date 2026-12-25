#include "cheats/CheatCommands.h"

#ifdef PIRATES_MODERN
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "battle/BattleShipMotion.h"
#include "battle/ShipBattleCore.h"
#include "core/TextFormat.h"
#include "game/Challenge.h"
#include "game/CrewAllocation.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/GameTypes.h"
#include "game/MonthlyUpdate.h"
#include "game/ShipSpawn.h"
#include "quest/DeliveryMissions.h"
#include "quest/MapFeatures.h"
#include "quest/Missions.h"
#include "quest/TreasureMaps.h"
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif

bool g_bCheatsEnabled = true;
bool g_bCheatInvulnerable;
bool g_bCheatNoReload;
bool g_bCheatImmortal;
bool g_bCheatDanceAuto;
bool g_bCheatDancePerfect;
int g_cheatFleetSpeedPercent = 100;
const char* g_cheatInputType;

static int s_cheatDuelDepth;
static bool s_bCheatDuelWin;

enum {
    CHEAT_WORDS_MAX = 16,
    CHEAT_NAME_CAPACITY = 64,
    CHEAT_LINE_CAPACITY = 512,
    CHEAT_CANDIDATES_SHOWN = 12,  // an ambiguous name lists this many of its matches
    STARTING_AGE = 18,            // the age shown at g_elapsedYears 0 (ui/StatusScreen.cpp)
    PEOPLE_PER_POPULATION_LEVEL = 200,
    WEALTH_LEVEL_MAX = 199,
    MONTHS_AT_ONCE_MAX = 120,
    LOG_LINES_DEFAULT = 8,
    TELEPORT_OFFSET_LO = 3,       // cells east of a ship teleported to or spawned near
    BOUNTY_GOLD_PER_FAVOR = 1000, // a point of disfavour is a 1000-gold bounty (the career page)
};
static const int s_cheatSpeedPercentMin = 10;
static const int s_cheatSpeedPercentMax = 1000;
static const double s_cheatTimeScaleMin = 0.1;
static const double s_cheatTimeScaleMax = 10.0;
static const int s_cheatHealMorale = 10;

CheatDuelScope::CheatDuelScope() {
    s_cheatDuelDepth++;
}

CheatDuelScope::~CheatDuelScope() {
    if (--s_cheatDuelDepth == 0) {
        s_bCheatDuelWin = false;
    }
}

bool TakeCheatDuelWin() {
    bool win = s_bCheatDuelWin;
    s_bCheatDuelWin = false;
    return win;
}

void CheatOutput::Print(const char* format, ...) {
    char text[CHEAT_LINE_CAPACITY];
    va_list args;
    va_start(args, format);
    _vsnprintf(text, sizeof(text) - 1, format, args);
    va_end(args);
    text[sizeof(text) - 1] = '\0';
    char* line = text;
    for (;;) {
        char* end = strchr(line, '\n');
        if (end != NULL) {
            *end = '\0';
        }
        if (end == NULL || line[0] != '\0') {
            Line(line);
        }
        if (end == NULL) {
            break;
        }
        line = end + 1;
        if (*line == '\0') {
            break;
        }
    }
}

// ---- Names

// The lists a name argument is matched against.
enum eCheatNameList {
    CNL_None,
    CNL_Command,
    CNL_City,
    CNL_Nation,        // Spanish .. Pirate
    CNL_Good,
    CNL_Item,          // each special item's first-level name, then its second-level name
    CNL_Specialist,
    CNL_Skill,
    CNL_Difficulty,
    CNL_ShipType,
    CNL_TopPirate,     // by top pirate, 1 .. TOP_PIRATE_COUNT - 1 (index 0 is the player's)
    CNL_Villain,       // Mendoza, Raymondo, Montalban
    CNL_OnOff,
    CNL_Beauty,
    CNL_Upgrade,       // the upgrades' bits in order, then "all"
    CNL_EnemyPart,
    CNL_Career,
    CNL_MapQuest,
    CNL_Full,
    CNL_DanceMode,
    CNL_DuelAction,
    CNL_Here,
    CNL_Teleport,      // toppirate, villain, then the cities
};

static const char* const s_onOffNames[] = {"off", "on"};
static const char* const s_beautyNames[] = {"plain", "attractive", "beautiful"};
static const char* const s_upgradeNames[] = {"copper",  "cotton", "hammocks", "iron",
                                             "chainshot", "grapeshot", "powder", "bronze", "all"};
static const char* const s_enemyPartNames[] = {"sails", "crew", "hull"};
static const int s_careers[] = {CAR_NothingSpecial, CAR_PirateHunter, CAR_Privateer, CAR_Raider, CAR_Smuggler,
                                CAR_Escort};
static const char* const s_careerNames[] = {"trader", "hunter", "privateer", "raider", "smuggler", "escort"};
static const char* const s_mapQuestNames[] = {"treasure", "relatives", "lostcity", "hideout"};
static const char* const s_fullNames[] = {"full"};
static const char* const s_danceModeNames[] = {"auto", "perfect"};
static const char* const s_duelActionNames[] = {"win"};
static const char* const s_hereNames[] = {"here"};
static const char* const s_teleportKeywords[] = {"toppirate", "villain"};
enum {
    UPGRADE_NAME_ALL = 8,
    TELEPORT_KEYWORDS = 2,
};

#define CHEAT_COUNT(names) ((int)(sizeof(names) / sizeof((names)[0])))

static int GetCheatCommandCount();

// A formatted name from the game's text (g_textFormatter's tokens, as the status pages show them): the first line,
// without a closing full stop.
static void CopyFormattedName(char* name, const char* text) {
    strncpy(name, text, CHEAT_NAME_CAPACITY - 1);
    name[CHEAT_NAME_CAPACITY - 1] = '\0';
    char* end = strchr(name, '\n');
    if (end != NULL) {
        *end = '\0';
    }
    size_t length = strlen(name);
    while (length != 0 && (name[length - 1] == '.' || name[length - 1] == ' ' || name[length - 1] == '\r')) {
        name[--length] = '\0';
    }
}

static int GetNameCount(eCheatNameList list) {
    switch (list) {
    case CNL_Command:
        return GetCheatCommandCount();
    case CNL_City:
        return CITY_COUNT;
    case CNL_Nation:
        return NAT_Pirate + 1;
    case CNL_Good:
        return GOOD_TYPE_COUNT;
    case CNL_Item:
        return SPECIAL_ITEM_COUNT * 2;
    case CNL_Specialist:
        return SPECIALIST_COUNT;
    case CNL_Skill:
        return PS_Romance + 1;
    case CNL_Difficulty:
        return DIF_Swashbuckler + 1;
    case CNL_ShipType:
#ifdef PIRATES_DC
        return DcShipTypeCount();  // with the Carrack and the Galleass
#else
        return SHIP_TYPE_COUNT;
#endif
    case CNL_TopPirate:
        return TOP_PIRATE_COUNT;
    case CNL_Villain:
        return V_Montalban - V_Mendoza + 1;
    case CNL_OnOff:
        return CHEAT_COUNT(s_onOffNames);
    case CNL_Beauty:
        return CHEAT_COUNT(s_beautyNames);
    case CNL_Upgrade:
        return CHEAT_COUNT(s_upgradeNames);
    case CNL_EnemyPart:
        return CHEAT_COUNT(s_enemyPartNames);
    case CNL_Career:
        return CHEAT_COUNT(s_careerNames);
    case CNL_MapQuest:
        return CHEAT_COUNT(s_mapQuestNames);
    case CNL_Full:
        return CHEAT_COUNT(s_fullNames);
    case CNL_DanceMode:
        return CHEAT_COUNT(s_danceModeNames);
    case CNL_DuelAction:
        return CHEAT_COUNT(s_duelActionNames);
    case CNL_Here:
        return CHEAT_COUNT(s_hereNames);
    case CNL_Teleport:
        return (int)TELEPORT_KEYWORDS + CITY_COUNT;
    default:
        return 0;
    }
}

static const char* GetCommandName(int i);

// The list's i-th name into name; empty for an entry that is not there (an unused city slot, the player's top-pirate
// index).
static void GetName(eCheatNameList list, int i, char* name) {
    name[0] = '\0';
    switch (list) {
    case CNL_Command:
        CopyFormattedName(name, GetCommandName(i));
        break;
    case CNL_City:
        if (!(g_cityStats[i].flags & CF_Invisible) && g_cityNames[i].text.m_chars != NULL) {
            CopyFormattedName(name, g_cityNames[i].text.m_chars);
        }
        break;
    case CNL_Nation:
        CopyFormattedName(name, g_textFormatter.SetText("@NATIONALITY", i));
        break;
    case CNL_Good:
        CopyFormattedName(name, g_textFormatter.SetText("@ITEM", i));
        break;
    case CNL_Item:
        CopyFormattedName(name, g_textFormatter.SetText(i < SPECIAL_ITEM_COUNT ? "@PROP1" : "@PROP2",
                                                        i % SPECIAL_ITEM_COUNT));
        break;
    case CNL_Specialist:
        CopyFormattedName(name, g_textFormatter.SetText("@SPEC", i));
        break;
    case CNL_Skill:
        CopyFormattedName(name, g_textFormatter.SetText("@SPECIALSKILL", i));
        break;
    case CNL_Difficulty:
        CopyFormattedName(name, g_textFormatter.SetText("@DIFFICULTY", i));
        break;
    case CNL_ShipType:
        CopyFormattedName(name, g_textFormatter.SetText("@SHIPTYPE", i));
        break;
    case CNL_TopPirate:
        if (i != 0 && g_topPirateNames[i].text.m_chars != NULL) {
            CopyFormattedName(name, g_topPirateNames[i].text.m_chars);
        }
        break;
    case CNL_Villain:
        if (g_evilNames[i].text.m_chars != NULL) {
            CopyFormattedName(name, g_evilNames[i].text.m_chars);
        }
        break;
    case CNL_OnOff:
        strcpy(name, s_onOffNames[i]);
        break;
    case CNL_Beauty:
        strcpy(name, s_beautyNames[i]);
        break;
    case CNL_Upgrade:
        strcpy(name, s_upgradeNames[i]);
        break;
    case CNL_EnemyPart:
        strcpy(name, s_enemyPartNames[i]);
        break;
    case CNL_Career:
        strcpy(name, s_careerNames[i]);
        break;
    case CNL_MapQuest:
        strcpy(name, s_mapQuestNames[i]);
        break;
    case CNL_Full:
        strcpy(name, s_fullNames[i]);
        break;
    case CNL_DanceMode:
        strcpy(name, s_danceModeNames[i]);
        break;
    case CNL_DuelAction:
        strcpy(name, s_duelActionNames[i]);
        break;
    case CNL_Here:
        strcpy(name, s_hereNames[i]);
        break;
    case CNL_Teleport:
        if (i < TELEPORT_KEYWORDS) {
            strcpy(name, s_teleportKeywords[i]);
        } else {
            GetName(CNL_City, i - TELEPORT_KEYWORDS, name);
        }
        break;
    default:
        break;
    }
}

// The name as names are compared: lower case letters and digits only.
static void NormalizeName(const char* name, char* key) {
    size_t length = 0;
    for (; *name != '\0' && length + 1 < CHEAT_NAME_CAPACITY; name++) {
        unsigned char c = (unsigned char)*name;
        if (isalnum(c)) {
            key[length++] = (char)tolower(c);
        }
    }
    key[length] = '\0';
}

// The name as completion writes it: one word, spaces as '_'.
static void CompletionForm(const char* name, char* word) {
    size_t length = 0;
    for (; *name != '\0' && length + 1 < CHEAT_NAME_CAPACITY; name++) {
        word[length++] = *name == ' ' ? '_' : *name;
    }
    word[length] = '\0';
}

// Whether the normalised key starts the name (wholeName), or starts one of its words after the first.
static bool NameStartsWith(const char* name, const char* key, size_t keyLength, bool wholeName) {
    char nameKey[CHEAT_NAME_CAPACITY];
    if (wholeName) {
        NormalizeName(name, nameKey);
        return nameKey[0] != '\0' && strncmp(nameKey, key, keyLength) == 0;
    }
    for (const char* word = name; *word != '\0'; word++) {
        if (word != name && !isalnum((unsigned char)word[-1]) && isalnum((unsigned char)*word)) {
            NormalizeName(word, nameKey);
            if (strncmp(nameKey, key, keyLength) == 0) {
                return true;
            }
        }
    }
    return false;
}

// The index in the list the argument names: the name it equals, else the one name it starts, else the one name with a
// later word it starts ("rapier" for "Fine Rapier"). -1 (with the reason printed) for none or several.
static int MatchName(eCheatNameList list, const char* arg, const char* what, CheatOutput& out) {
    char key[CHEAT_NAME_CAPACITY];
    NormalizeName(arg, key);
    size_t keyLength = strlen(key);
    if (keyLength == 0) {
        out.Print("No %s \"%s\".", what, arg);
        return -1;
    }
    int count = GetNameCount(list);
    for (int i = 0; i < count; i++) {
        char name[CHEAT_NAME_CAPACITY];
        char nameKey[CHEAT_NAME_CAPACITY];
        GetName(list, i, name);
        NormalizeName(name, nameKey);
        if (nameKey[0] != '\0' && strcmp(nameKey, key) == 0) {
            return i;
        }
    }
    for (int pass = 0; pass < 2; pass++) {
        bool wholeName = pass == 0;
        int found = -1;
        int matches = 0;
        for (int i = 0; i < count; i++) {
            char name[CHEAT_NAME_CAPACITY];
            GetName(list, i, name);
            if (NameStartsWith(name, key, keyLength, wholeName)) {
                if (matches == 0) {
                    found = i;
                }
                matches++;
            }
        }
        if (matches == 1) {
            return found;
        }
        if (matches == 0) {
            continue;
        }
        char text[CHEAT_LINE_CAPACITY];
        int length = sprintf(text, "\"%s\" could be:", arg);
        int shown = 0;
        for (int i = 0; i < count && shown < CHEAT_CANDIDATES_SHOWN; i++) {
            char name[CHEAT_NAME_CAPACITY];
            GetName(list, i, name);
            if (NameStartsWith(name, key, keyLength, wholeName)) {
                length += _snprintf(text + length, sizeof(text) - length - 1, " %s%s", name,
                                    ++shown < matches ? "," : "");
            }
        }
        text[sizeof(text) - 1] = '\0';
        out.Print("%s%s", text, shown < matches ? " ..." : "");
        return -1;
    }
    out.Print("No %s \"%s\".", what, arg);
    return -1;
}

static bool ParseInt(const char* arg, int* value) {
    char* end;
    long parsed = strtol(arg, &end, 10);
    if (end == arg || *end != '\0') {
        return false;
    }
    *value = (int)parsed;
    return true;
}

static bool ParseIntArg(const char* arg, int minimum, int maximum, int* value, const char* what, CheatOutput& out) {
    if (!ParseInt(arg, value) || *value < minimum || *value > maximum) {
        out.Print("%s must be a number from %d to %d.", what, minimum, maximum);
        return false;
    }
    return true;
}

static bool ParseOnOff(const char* arg, bool* value, CheatOutput& out) {
    int index = MatchName(CNL_OnOff, arg, "setting (on or off)", out);
    if (index < 0) {
        return false;
    }
    *value = index != 0;
    return true;
}

// ---- Where the game is

static bool InSeaBattle() {
    return g_bBattleActive && g_battleEndCode == BEC_Running;
}

// The sailing screen itself, which alone reads the "Sail" input (sailing/SailingLoop.cpp), and not its landing party.
static bool AtSea() {
    return g_bIronManSailing && g_cheatInputType != NULL && strcmp(g_cheatInputType, "Sail") == 0 &&
           !InSeaBattle() && !(g_gameFlags & GF_InLandingParty) && s_cheatDuelDepth == 0;
}

static bool RequireAtSea(CheatOutput& out) {
    if (!AtSea()) {
        out.Print("Only at sea (not in port, a battle or a landing party).");
        return false;
    }
    return true;
}

static bool RequireSeaBattle(CheatOutput& out) {
    if (!InSeaBattle()) {
        out.Print("Only in a sea battle.");
        return false;
    }
    return true;
}

static bool RequireNoScene(CheatOutput& out) {
    if (InSeaBattle() || s_cheatDuelDepth != 0) {
        out.Print("Not during a battle or a duel.");
        return false;
    }
    return true;
}

// A name for a message: a few at once may be in one message, each in its own buffer.
static const char* ListName(eCheatNameList list, int i) {
    static char s_names[4][CHEAT_NAME_CAPACITY];
    static int s_next;
    char* name = s_names[s_next++ % 4];
    GetName(list, i, name);
    return name;
}

static const char* CityName(int city) {
    return ListName(CNL_City, city);
}

// A ship slot of the player's fleet that holds a ship.
static int ParseFleetSlot(const char* arg, CheatOutput& out) {
    int slot;
    if (!ParseIntArg(arg, 0, FLEET_SIZE - 1, &slot, "The slot", out)) {
        return -1;
    }
    if (g_ships[slot].type == ST_None) {
        out.Print("The fleet has no ship in slot %d (the flagship is 0).", slot);
        return -1;
    }
    return slot;
}

// The flagship (and the fleet behind it) put at sea at or near the map cell.
static void MoveFleetTo(int xPosLo, int yPosLo) {
    if (xPosLo < 1) {
        xPosLo = 1;
    } else if (xPosLo > MAP_WIDTH - 2) {
        xPosLo = MAP_WIDTH - 2;
    }
    if (yPosLo < 1) {
        yPosLo = 1;
    } else if (yPosLo > MAP_HEIGHT - 2) {
        yPosLo = MAP_HEIGHT - 2;
    }
    PlaceShipAtSea(0, xPosLo, yPosLo);
    g_ships[0].speed = 0;
    g_playerXPosLo = g_ships[0].xPosHi / HI_PER_LO;
    g_playerYPosLo = g_ships[0].yPosHi / HI_PER_LO;
    UpdateCrewAndCargoAllocation(1, 0);
}

// ---- The commands

typedef bool (*CheatHandler)(int argc, char** argv, CheatOutput& out);

struct CheatCommand {
    const char* name;
    const char* args;
    const char* help;
    CheatHandler handler;
    int minArgs;
    eCheatNameList lists[3];  // what each argument's completion offers
};

static bool CmdHelp(int argc, char** argv, CheatOutput& out);

static bool CmdGold(int, char** argv, CheatOutput& out) {
    int gold;
    if (!ParseIntArg(argv[1], 0, 99999999, &gold, "Gold", out)) {
        return false;
    }
    g_player.stock[GT_Gold] = gold;
    out.Print("Gold: %d.", gold);
    return true;
}

static bool CmdCrew(int, char** argv, CheatOutput& out) {
    int crew;
    if (!ParseIntArg(argv[1], 0, 9999, &crew, "The crew", out)) {
        return false;
    }
    g_player.crew = crew;
    UpdateCrewAndCargoAllocation(0, 0);
    out.Print("Crew: %d (what the fleet's ships hold).", g_player.crew);
    return true;
}

static bool SetCargo(int good, const char* amount, CheatOutput& out) {
    int value;
    if (!ParseIntArg(amount, 0, 99999, &value, "The amount", out)) {
        return false;
    }
    g_player.stock[good] = value;
    if (good != GT_Gold) {
        UpdateCrewAndCargoAllocation(0, 1);
    }
    out.Print("%s: %d%s.", ListName(CNL_Good, good), g_player.stock[good],
              g_player.stock[good] < value ? " (the rest did not fit in the holds)" : "");
    return true;
}

static bool CmdFood(int, char** argv, CheatOutput& out) {
    return SetCargo(GT_Food, argv[1], out);
}

static bool CmdCargo(int, char** argv, CheatOutput& out) {
    int good = MatchName(CNL_Good, argv[1], "good", out);
    return good >= 0 && SetCargo(good, argv[2], out);
}

static bool CmdItem(int argc, char** argv, CheatOutput& out) {
    int match = MatchName(CNL_Item, argv[1], "item", out);
    if (match < 0) {
        return false;
    }
    int item = match % SPECIAL_ITEM_COUNT;
    int level = match / SPECIAL_ITEM_COUNT + IL_Basic;
    if (argc > 2 && !ParseIntArg(argv[2], IL_None, IL_Advanced, &level, "The level", out)) {
        return false;
    }
    g_player.specialItems[item] = (char)level;
    if (level == IL_None) {
        out.Print("%s taken away.", ListName(CNL_Item, item));
    } else {
        out.Print("%s.", ListName(CNL_Item, item + (level - IL_Basic) * SPECIAL_ITEM_COUNT));
    }
    return true;
}

static bool CmdSpecialist(int argc, char** argv, CheatOutput& out) {
    int specialist = MatchName(CNL_Specialist, argv[1], "specialist", out);
    if (specialist < 0) {
        return false;
    }
    bool on = true;
    if (argc > 2 && !ParseOnOff(argv[2], &on, out)) {
        return false;
    }
    if (on) {
        g_player.specialists |= 1 << specialist;
    } else {
        g_player.specialists &= ~(1 << specialist);
    }
    out.Print("%s: %s.", ListName(CNL_Specialist, specialist), on ? "aboard" : "gone");
    return true;
}

static bool CmdSkill(int, char** argv, CheatOutput& out) {
    int skill = MatchName(CNL_Skill, argv[1], "skill", out);
    if (skill < 0) {
        return false;
    }
    g_playerSkill = (ePlayerSkill)skill;
    out.Print("Skill: %s.", ListName(CNL_Skill, skill));
    return true;
}

static bool CmdDifficulty(int, char** argv, CheatOutput& out) {
    int difficulty = MatchName(CNL_Difficulty, argv[1], "difficulty", out);
    if (difficulty < 0) {
        return false;
    }
    g_difficulty = difficulty;
    out.Print("Difficulty: %s.", ListName(CNL_Difficulty, difficulty));
    return true;
}

static bool CmdAge(int, char** argv, CheatOutput& out) {
    int age;
    if (!ParseIntArg(argv[1], STARTING_AGE, 99, &age, "The age", out)) {
        return false;
    }
    // The age is the years since the career began; the month is kept.
    g_elapsedGameTicks = (age - STARTING_AGE) * TICKS_PER_YEAR + g_elapsedGameTicks % TICKS_PER_YEAR;
    g_elapsedYears = g_elapsedGameTicks / TICKS_PER_YEAR;
    GetAgeLevel();
    out.Print("Age: %d (the year is %d).", g_elapsedYears + STARTING_AGE, g_eraStartYear + g_elapsedYears);
    return true;
}

static bool CmdFavor(int, char** argv, CheatOutput& out) {
    int nation = MatchName(CNL_Nation, argv[1], "nation", out);
    int favor;
    if (nation < 0 || !ParseIntArg(argv[2], -999, 999, &favor, "The favour", out)) {
        return false;
    }
    g_player.favorWithNations[nation] = (short)favor;
    out.Print("%s favour: %d.", ListName(CNL_Nation, nation), favor);
    return true;
}

static bool CmdRank(int, char** argv, CheatOutput& out) {
    int nation = MatchName(CNL_Nation, argv[1], "nation", out);
    int rank;
    if (nation < 0 || !ParseIntArg(argv[2], R_None, R_Duke, &rank, "The rank", out)) {
        return false;
    }
    g_player.promotions[nation] = (short)rank;
    char title[CHEAT_NAME_CAPACITY] = "none";
    if (rank != R_None) {
        CopyFormattedName(title, g_textFormatter.SetText("@NATIONALITY @RANK", nation, rank));
    }
    out.Print("%s rank: %s.", ListName(CNL_Nation, nation), title);
    return true;
}

static bool CmdWanted(int, char** argv, CheatOutput& out) {
    int nation = MatchName(CNL_Nation, argv[1], "nation", out);
    int gold;
    if (nation < 0 || !ParseIntArg(argv[2], 0, 999000, &gold, "The bounty", out)) {
        return false;
    }
    g_player.favorWithNations[nation] = (short)-(gold / BOUNTY_GOLD_PER_FAVOR);
    out.Print("%s bounty: %d gold (favour %d).", ListName(CNL_Nation, nation),
              gold / BOUNTY_GOLD_PER_FAVOR * BOUNTY_GOLD_PER_FAVOR, g_player.favorWithNations[nation]);
    return true;
}

static bool CmdHeal(int, char**, CheatOutput& out) {
    g_player.weariness = 0;
    g_player.morale = (short)(g_player.morale + s_cheatHealMorale);
    out.Print("Weariness 0, morale %d.", g_player.morale);
    return true;
}

static bool CmdShip(int, char** argv, CheatOutput& out) {
    if (!RequireNoScene(out)) {
        return false;
    }
    int slot = ParseFleetSlot(argv[1], out);
    int type = slot < 0 ? -1 : MatchName(CNL_ShipType, argv[2], "ship type", out);
    if (type < 0) {
        return false;
    }
    Ship& ship = g_ships[slot];
    ship.type = (short)type;
    if (ship.cannon > g_shipTypes[type].maxCannons) {
        ship.cannon = (short)g_shipTypes[type].maxCannons;
    }
    UpdateCrewAndCargoAllocation(0, 1);
    out.Print("Ship %d: %s.", slot, ListName(CNL_ShipType, type));
    return true;
}

static bool CmdUpgrade(int, char** argv, CheatOutput& out) {
    int slot = ParseFleetSlot(argv[1], out);
    int upgrade = slot < 0 ? -1 : MatchName(CNL_Upgrade, argv[2], "upgrade", out);
    if (upgrade < 0) {
        return false;
    }
    eShipUpgrades bits = upgrade == UPGRADE_NAME_ALL ? SU_AllUpgrades : (eShipUpgrades)(1 << upgrade);
    g_ships[slot].upgrades = (short)(g_ships[slot].upgrades | bits);
    out.Print("Ship %d: %s.", slot, upgrade == UPGRADE_NAME_ALL ? "every upgrade" : s_upgradeNames[upgrade]);
    return true;
}

static bool CmdRepair(int argc, char** argv, CheatOutput& out) {
    int first = 0;
    int last = FLEET_SIZE - 1;
    if (argc > 1) {
        first = last = ParseFleetSlot(argv[1], out);
        if (first < 0) {
            return false;
        }
    }
    for (int i = first; i <= last; i++) {
        g_ships[i].hullDamage = 0;
        g_ships[i].sailDamage = 0;
    }
    // The battle's own ship is copied back to the flagship when it ends.
    if (InSeaBattle() && first == 0) {
        g_battleShips[0].hullDamage = 0;
        g_battleShips[0].sailDamage = 0;
    }
    out.Print(argc > 1 ? "Ship %d repaired." : "The fleet is repaired.", first);
    return true;
}

static bool CmdSink(int, char** argv, CheatOutput& out) {
    if (!RequireNoScene(out)) {
        return false;
    }
    int slot = ParseFleetSlot(argv[1], out);
    if (slot < 0) {
        return false;
    }
    if (slot == 0) {
        out.Print("Not the flagship.");
        return false;
    }
    RemoveShipFromFleet(slot);
    UpdateCrewAndCargoAllocation(0, 1);
    out.Print("Ship %d is gone; the fleet has %d.", slot, g_player.nShips);
    return true;
}

static bool CmdInvulnerable(int, char** argv, CheatOutput& out) {
    if (!ParseOnOff(argv[1], &g_bCheatInvulnerable, out)) {
        return false;
    }
    out.Print("Invulnerable: %s.", g_bCheatInvulnerable ? "on" : "off");
    return true;
}

static bool CmdSpeed(int, char** argv, CheatOutput& out) {
    double factor = atof(argv[1]);
    int percent = (int)(factor * 100.0 + 0.5);
    if (percent < s_cheatSpeedPercentMin || percent > s_cheatSpeedPercentMax) {
        out.Print("The factor must be from %.1f to %.0f.", s_cheatSpeedPercentMin / 100.0,
                  s_cheatSpeedPercentMax / 100.0);
        return false;
    }
    g_cheatFleetSpeedPercent = percent;
    out.Print("Sailing speed: %d%%.", percent);
    return true;
}

static bool CmdTeleport(int argc, char** argv, CheatOutput& out) {
    if (!RequireAtSea(out)) {
        return false;
    }
    int x;
    int y;
    if (argc > 2 && ParseInt(argv[1], &x) && ParseInt(argv[2], &y)) {
        if (x < 0 || x >= MAP_WIDTH || y < 0 || y >= MAP_HEIGHT) {
            out.Print("The map is %d x %d cells.", MAP_WIDTH, MAP_HEIGHT);
            return false;
        }
    } else {
        int target = MatchName(CNL_Teleport, argv[1], "place", out);
        if (target < 0) {
            return false;
        }
        int ship = -1;
        if (target == 0) {
            if (argc < 3) {
                out.Print("Which top pirate?");
                return false;
            }
            int pirate = MatchName(CNL_TopPirate, argv[2], "top pirate", out);
            if (pirate < 0) {
                return false;
            }
            ship = g_topPirates[pirate].shipIndex;
            if (ship <= 0 || g_ships[ship].type == ST_None || !(g_ships[ship].flags & SF_HasTopPirate)) {
                out.Print("%s is not at sea.", ListName(CNL_TopPirate, pirate));
                return false;
            }
        } else if (target == 1) {
            for (int quest = 0; quest < VILLAIN_QUEST_COUNT && ship < 0; quest++) {
                const VillainQuest& villain = g_villainQuests[quest];
                if (villain.type != VQ_None && villain.targetShip > 0 &&
                    g_ships[villain.targetShip].type != ST_None) {
                    ship = villain.targetShip;
                }
            }
            if (ship < 0) {
                out.Print("No villain is at sea.");
                return false;
            }
        }
        if (ship >= 0) {
            x = g_ships[ship].xPosHi / HI_PER_LO + TELEPORT_OFFSET_LO;
            y = g_ships[ship].yPosHi / HI_PER_LO;
        } else {
            int city = target - TELEPORT_KEYWORDS;
            x = g_cityStats[city].xPosLo;
            y = g_cityStats[city].yPosLo;
        }
    }
    MoveFleetTo(x, y);
    out.Print("The fleet is at %d, %d.", g_playerXPosLo, g_playerYPosLo);
    return true;
}

static bool CmdWar(int, char** argv, CheatOutput& out) {
    int a = MatchName(CNL_Nation, argv[1], "nation", out);
    int b = a < 0 ? -1 : MatchName(CNL_Nation, argv[2], "nation", out);
    bool war;
    if (b < 0 || !ParseOnOff(argv[3], &war, out)) {
        return false;
    }
    if (a == b || a == NAT_Pirate || b == NAT_Pirate) {
        out.Print("Two of the four European nations.");
        return false;
    }
    // As the monthly update declares wars and truces: both halves of the table, and the log's entry.
    AddLogEvent((char)(war ? LE_WarDeclared : LE_TruceDeclared), b << 4 | a, 0, 0);
    g_warPeace[b * NATION_SLOTS + a] = war ? WP_War : WP_Neutral;
    g_warPeace[a * NATION_SLOTS + b] = war ? WP_War : WP_Neutral;
    out.Print("%s and %s: %s.", ListName(CNL_Nation, a), ListName(CNL_Nation, b), war ? "war" : "peace");
    return true;
}

static bool CmdOwner(int, char** argv, CheatOutput& out) {
    int city = MatchName(CNL_City, argv[1], "city", out);
    int nation = city < 0 ? -1 : MatchName(CNL_Nation, argv[2], "nation", out);
    if (nation < 0) {
        return false;
    }
    CityStats& stats = g_cityStats[city];
    if (stats.type > CT_PirateHaven && stats.type != CT_Settlement) {
        out.Print("Only a colonial town or a settlement changes hands.");
        return false;
    }
    // As a nation's fleet takes a city (quest/Missions.cpp).
    stats.nation = (char)nation;
    if (city < MAJOR_CITY_COUNT) {
        stats.type = (eCityType)nation;
    }
    if (g_cities[city].playerFavor < 0) {
        g_cities[city].playerFavor = 0;
    }
    AddLogEvent(LE_NationCapturedCity, nation, city, 0);
    stats.flags = (stats.flags & ~CF_PlayerInstalledGovernor) | CF_ChangedHands;
    g_cities[city].romanceProgress = RP_None;
    out.Print("%s is %s.", CityName(city), ListName(CNL_Nation, nation));
    return true;
}

static bool CmdPop(int, char** argv, CheatOutput& out) {
    int city = MatchName(CNL_City, argv[1], "city", out);
    int people;
    if (city < 0 || !ParseIntArg(argv[2], 0, 0xffff * PEOPLE_PER_POPULATION_LEVEL, &people, "The population", out)) {
        return false;
    }
    CityStats& stats = g_cityStats[city];
    AddCityPopulation(stats, people / PEOPLE_PER_POPULATION_LEVEL - stats.populationLevel);
    out.Print("%s: %d people.", CityName(city), stats.populationLevel * PEOPLE_PER_POPULATION_LEVEL);
    return true;
}

static bool CmdGarrison(int, char** argv, CheatOutput& out) {
    int city = MatchName(CNL_City, argv[1], "city", out);
    int soldiers;
    if (city < 0 || !ParseIntArg(argv[2], 0, (int)CITY_BYTE_GARRISON_MAX * SOLDIERS_PER_GARRISON_LEVEL, &soldiers,
                                 "The garrison", out)) {
        return false;
    }
    CityStats& stats = g_cityStats[city];
    AddCityGarrison(stats, soldiers / SOLDIERS_PER_GARRISON_LEVEL - stats.garrisonLevel);
    out.Print("%s: %d soldiers.", CityName(city), stats.garrisonLevel * SOLDIERS_PER_GARRISON_LEVEL);
    return true;
}

static bool CmdWealth(int, char** argv, CheatOutput& out) {
    int city = MatchName(CNL_City, argv[1], "city", out);
    int wealth;
    if (city < 0 || !ParseIntArg(argv[2], 0, WEALTH_LEVEL_MAX, &wealth, "The wealth", out)) {
        return false;
    }
    g_cityStats[city].wealthLevel = wealth;
    out.Print("%s: wealth %d.", CityName(city), wealth);
    return true;
}

static bool CmdDaughter(int, char** argv, CheatOutput& out) {
    int city = MatchName(CNL_City, argv[1], "city", out);
    int beauty = city < 0 ? -1 : MatchName(CNL_Beauty, argv[2], "looks", out);
    if (beauty < 0) {
        return false;
    }
    g_cities[city].daughterBeauty = beauty;
    out.Print("%s: the governor's daughter is %s.", CityName(city), s_beautyNames[beauty]);
    return true;
}

static bool CmdReveal(int, char** argv, CheatOutput& out) {
    bool all = _stricmp(argv[1], "all") == 0;
    int city = all ? -1 : MatchName(CNL_City, argv[1], "city", out);
    if (!all && city < 0) {
        return false;
    }
    int revealed = 0;
    for (int i = 0; i < CITY_COUNT; i++) {
        if ((all || i == city) && !(g_cityStats[i].flags & CF_Invisible) && g_cityStats[i].xPosLo != 0) {
            g_cityStats[i].flags = g_cityStats[i].flags | CF_DetailsKnown | CF_LocationKnown;
            revealed++;
        }
    }
    if (all) {
        out.Print("%d places revealed.", revealed);
    } else {
        out.Print("%s revealed.", CityName(city));
    }
    return true;
}

static bool CmdMonth(int argc, char** argv, CheatOutput& out) {
    if (!RequireNoScene(out)) {
        return false;
    }
    int months = 1;
    if (argc > 1 && !ParseIntArg(argv[1], 1, MONTHS_AT_ONCE_MAX, &months, "The months", out)) {
        return false;
    }
    // As the town's plunder division passes months: the crew's complaints wait for the game's own clock.
    unsigned int passing = g_gameFlags & GF_PassingTime;
    g_gameFlags |= GF_PassingTime;
    for (int i = 0; i < months; i++) {
        g_elapsedGameTicks += TICKS_PER_MONTH;
        OnNewMonth();
    }
    g_gameFlags = (g_gameFlags & ~GF_PassingTime) | passing;
    out.Print("%d month%s passed; it is %d/%d.", months, months != 1 ? "s" : "",
              g_elapsedGameTicks / TICKS_PER_MONTH % 12 + 1, g_eraStartYear + g_elapsedYears);
    return true;
}

static bool CmdSpawn(int argc, char** argv, CheatOutput& out) {
    if (!RequireAtSea(out)) {
        return false;
    }
    int type = MatchName(CNL_ShipType, argv[1], "ship type", out);
    int nation = type < 0 ? -1 : MatchName(CNL_Nation, argv[2], "nation", out);
    int career = 0;
    if (nation < 0 || (argc > 3 && (career = MatchName(CNL_Career, argv[3], "career", out)) < 0)) {
        return false;
    }
    int city = g_flagshipNearestCity;
    if (city < 0 || city >= CITY_COUNT) {
        out.Print("No town is near enough to send the ship from.");
        return false;
    }
    int ship = SpawnShip(city, (eShipType)type);
    if (ship < 0) {
        out.Print("No free ship slot.");
        return false;
    }
    Ship& spawned = g_ships[ship];
    spawned.nation = (short)nation;
    spawned.career = (short)s_careers[career];
    spawned.flags = spawned.flags & ~SF_Docked;
    spawned.waitTicks = 0;
    PlaceShipAtSea(ship, g_ships[0].xPosHi / HI_PER_LO + TELEPORT_OFFSET_LO, g_ships[0].yPosHi / HI_PER_LO);
    out.Print("%s %s (%s) in ship slot %d.", ListName(CNL_Nation, nation), ListName(CNL_ShipType, type),
              s_careerNames[career], ship);
    return true;
}

static bool CmdStorm(int, char** argv, CheatOutput& out) {
    if (MatchName(CNL_Here, argv[1], "storm place (here)", out) < 0 || !RequireAtSea(out)) {
        return false;
    }
    g_stormXMed[0] = g_ships[0].xPosHi / HI_PER_MED;
    g_stormYMed[0] = g_ships[0].yPosHi / HI_PER_MED;
    out.Print("A storm is on the fleet.");
    return true;
}

static bool CmdWhere(int, char**, CheatOutput& out) {
    int month = g_elapsedGameTicks / TICKS_PER_MONTH % 12 + 1;
    out.Print("Flagship at %d, %d; %d/%d, age %d.", g_ships[0].xPosHi / HI_PER_LO, g_ships[0].yPosHi / HI_PER_LO, month,
              g_eraStartYear + g_elapsedYears, g_elapsedYears + STARTING_AGE);
    int city = g_flagshipNearestCity;
    out.Print("Nearest town: %s. %s.", city >= 0 && city < CITY_COUNT ? CityName(city) : "none",
              InSeaBattle()           ? "In a sea battle"
              : s_cheatDuelDepth != 0 ? "In a duel"
              : AtSea()               ? "At sea"
                                      : "Not at sea");
    return true;
}

static bool CmdLog(int argc, char** argv, CheatOutput& out) {
    int lines = LOG_LINES_DEFAULT;
    if (argc > 1 && !ParseIntArg(argv[1], 1, EVENT_LOG_CAPACITY, &lines, "The lines", out)) {
        return false;
    }
    int first = g_logEventCount > lines ? g_logEventCount - lines : 0;
    for (int i = first; i < g_logEventCount; i++) {
        g_strBuffer[0] = '\0';
        DescribeLogEvent(i);
        out.Print("%s", g_strBuffer);
    }
    if (g_logEventCount == 0) {
        out.Print("The log is empty.");
    }
    return true;
}

static bool CmdTimeScale(int, char** argv, CheatOutput& out) {
    double scale = atof(argv[1]);
    if (scale < s_cheatTimeScaleMin || scale > s_cheatTimeScaleMax) {
        out.Print("The scale must be from %.1f to %.0f.", s_cheatTimeScaleMin, s_cheatTimeScaleMax);
        return false;
    }
    g_inputLogTimeScale = scale;
    out.Print("Time scale: %.2f.", scale);
    return true;
}

static bool CmdTreasureFleet(int, char**, CheatOutput& out) {
    if (!RequireNoScene(out)) {
        return false;
    }
    for (int i = FLEET_SIZE; i < SHIP_COUNT; i++) {
        if (g_ships[i].type != ST_None && (g_ships[i].flags & SF_TreasureFleet)) {
            out.Print("A treasure fleet is at sea already.");
            return false;
        }
    }
    SpawnTreasureFleet();
    out.Print("The treasure fleet sails for %s.",
              g_treasureShipCity >= 0 && g_treasureShipCity < CITY_COUNT ? CityName(g_treasureShipCity) : "?");
    return true;
}

static bool CmdNoReload(int, char** argv, CheatOutput& out) {
    if (!ParseOnOff(argv[1], &g_bCheatNoReload, out)) {
        return false;
    }
    out.Print("Instant reload: %s.", g_bCheatNoReload ? "on" : "off");
    return true;
}

// The enemy flagship: the first ship of the second side.
static BattleShip& EnemyBattleShip() {
    return g_battleShips[BATTLE_SIDE_SLOTS];
}

static bool CmdWin(int, char**, CheatOutput& out) {
    if (!RequireSeaBattle(out)) {
        return false;
    }
    // A wreck: it burns and sinks as one shot to pieces does.
    EnemyBattleShip().hullDamage = WRECK_DAMAGE;
    out.Print("The enemy is a wreck.");
    return true;
}

static bool CmdLose(int, char**, CheatOutput& out) {
    if (!RequireSeaBattle(out)) {
        return false;
    }
    g_battleShips[0].hullDamage = WRECK_DAMAGE;
    out.Print("The flagship is a wreck.");
    return true;
}

static bool CmdEnemy(int, char** argv, CheatOutput& out) {
    if (!RequireSeaBattle(out)) {
        return false;
    }
    int part = MatchName(CNL_EnemyPart, argv[1], "part (sails, crew or hull)", out);
    int value;
    if (part < 0 || !ParseIntArg(argv[2], 0, part == 1 ? 9999 : WRECK_DAMAGE, &value,
                                 part == 1 ? "The crew" : "The damage", out)) {
        return false;
    }
    BattleShip& enemy = EnemyBattleShip();
    if (part == 0) {
        enemy.sailDamage = value;
    } else if (part == 1) {
        enemy.crewCount = value;
    } else {
        enemy.hullDamage = value;
    }
    out.Print("Enemy %s: %d.", s_enemyPartNames[part], value);
    return true;
}

static bool CmdImmortal(int, char** argv, CheatOutput& out) {
    if (!ParseOnOff(argv[1], &g_bCheatImmortal, out)) {
        return false;
    }
    out.Print("Immortal land troops: %s.", g_bCheatImmortal ? "on" : "off");
    return true;
}

static bool CmdMap(int, char** argv, CheatOutput& out) {
    int quest = MatchName(CNL_MapQuest, argv[1], "map", out);
    if (quest < 0 || MatchName(CNL_Full, argv[2], "map state (full)", out) < 0 || !RequireNoScene(out)) {
        return false;
    }
    MapQuest& map = g_mapQuests[quest];
    if (map.xPosLo == 0 || map.flags < 0) {
        // Started as the game starts a quest without its map screen, its site chosen near the fleet.
        GiveMapPiece((eMapQuestType)quest, g_ships[0].xPosHi / HI_PER_LO, g_ships[0].yPosHi / HI_PER_LO,
                     MAP_PIECE_START, false);
        if (map.xPosLo == 0 || map.flags < 0) {
            out.Print("The quest cannot start (no top pirate's treasure is left).");
            return false;
        }
    }
    map.flags &= ~MQF_MissingPieces;
    RefreshMapQuestFeatures();
    out.Print("The %s map is whole.", s_mapQuestNames[quest]);
    return true;
}

// Starts Baron Raymondo's hunt as the game does (his ship sent out, the quest on the HUD and the log's Quests view).
// Mendoza and Montalban come with their story (a kidnapping, the last relative) and are not started here.
static bool CmdHunt(int, char** argv, CheatOutput& out) {
    int villain = MatchName(CNL_Villain, argv[1], "villain (Raymondo)", out);
    if (villain < 0 || !RequireNoScene(out)) {
        return false;
    }
    if (villain != V_Raymondo - V_Mendoza) {
        out.Print("Only Raymondo's hunt can be started here.");
        return false;
    }
    if (CreateRaymondoQuest() < 0) {
        out.Print("Raymondo's hunt cannot start (every relative is found).");
        return false;
    }
    // Everything about him known, as the taverns' rumours would tell it in time.
    for (int quest = 0; quest < VILLAIN_QUEST_COUNT; quest++) {
        if (g_villainQuests[quest].type == VQ_HuntRaymondo) {
            g_villainQuests[quest].flags |=
                VQF_ShipNameKnown | VQF_ShipUpgradeKnown | VQF_BaseCityKnown | VQF_SpecialMoveKnown;
        }
    }
    out.Print("Raymondo is at sea, his ship and its upgrades known.");
    return true;
}

static bool CmdDance(int, char** argv, CheatOutput& out) {
    int mode = MatchName(CNL_DanceMode, argv[1], "dance cheat (auto or perfect)", out);
    bool* flag = mode == 0 ? &g_bCheatDanceAuto : &g_bCheatDancePerfect;
    if (mode < 0 || !ParseOnOff(argv[2], flag, out)) {
        return false;
    }
    out.Print("Dance %s: %s.", s_danceModeNames[mode], *flag ? "on" : "off");
    return true;
}

static bool CmdDuel(int, char** argv, CheatOutput& out) {
    if (MatchName(CNL_DuelAction, argv[1], "duel action (win)", out) < 0) {
        return false;
    }
    if (s_cheatDuelDepth == 0) {
        out.Print("Only in a duel.");
        return false;
    }
    s_bCheatDuelWin = true;
    out.Print("The duel is won.");
    return true;
}

static bool CmdClear(int, char**, CheatOutput&) {
    // The console clears its own lines; elsewhere there is nothing to clear.
    return true;
}

static const CheatCommand s_cheatCommands[] = {
    {"help", "[command]", "the commands, or one command's arguments", CmdHelp, 0, {CNL_Command}},
    {"clear", "", "clears the console", CmdClear, 0, {}},
    {"gold", "<n>", "sets the gold", CmdGold, 1, {}},
    {"crew", "<n>", "sets the crew (no more than the ships hold)", CmdCrew, 1, {}},
    {"food", "<n>", "sets the food", CmdFood, 1, {}},
    {"cargo", "<good> <n>", "sets a good in the holds", CmdCargo, 2, {CNL_Good}},
    {"item", "<item> [level 0-2]", "gives a special item (0 takes it)", CmdItem, 1, {CNL_Item}},
    {"specialist", "<specialist> [off]", "signs a specialist on (or off)", CmdSpecialist, 1,
     {CNL_Specialist, CNL_OnOff}},
    {"skill", "<skill>", "sets the special skill", CmdSkill, 1, {CNL_Skill}},
    {"difficulty", "<difficulty>", "sets the difficulty", CmdDifficulty, 1, {CNL_Difficulty}},
    {"age", "<years>", "moves the calendar so the captain is that old", CmdAge, 1, {}},
    {"favor", "<nation> <n>", "sets the nation's favour", CmdFavor, 2, {CNL_Nation}},
    {"rank", "<nation> <0-9>", "sets the rank with the nation (0 none, 9 duke)", CmdRank, 2, {CNL_Nation}},
    {"wanted", "<nation> <gold>", "sets the nation's bounty (its favour, -1 per 1000)", CmdWanted, 2, {CNL_Nation}},
    {"heal", "", "weariness to 0, morale up", CmdHeal, 0, {}},
    {"ship", "<slot> <type>", "changes a fleet ship's type (0 is the flagship)", CmdShip, 2, {CNL_None, CNL_ShipType}},
    {"upgrade", "<slot> <upgrade>|all", "gives a fleet ship an upgrade", CmdUpgrade, 2, {CNL_None, CNL_Upgrade}},
    {"repair", "[slot]", "repairs one ship or the fleet", CmdRepair, 0, {}},
    {"sink", "<slot>", "takes a ship out of the fleet", CmdSink, 1, {}},
    {"invulnerable", "on|off", "the fleet takes no hull or sail damage", CmdInvulnerable, 1, {CNL_OnOff}},
    {"speed", "<factor>", "the fleet sails this many times as fast (1 normal)", CmdSpeed, 1, {}},
    {"teleport", "<city>|<x> <y>|toppirate <name>|villain", "moves the fleet", CmdTeleport, 1,
     {CNL_Teleport, CNL_TopPirate}},
    {"war", "<nation> <nation> on|off", "war or peace between two nations", CmdWar, 3,
     {CNL_Nation, CNL_Nation, CNL_OnOff}},
    {"owner", "<city> <nation>", "gives a town to a nation", CmdOwner, 2, {CNL_City, CNL_Nation}},
    {"pop", "<city> <people>", "sets a town's population", CmdPop, 2, {CNL_City}},
    {"garrison", "<city> <soldiers>", "sets a town's garrison", CmdGarrison, 2, {CNL_City}},
    {"wealth", "<city> <0-199>", "sets a town's wealth", CmdWealth, 2, {CNL_City}},
    {"daughter", "<city> plain|attractive|beautiful", "sets the governor's daughter's looks", CmdDaughter, 2,
     {CNL_City, CNL_Beauty}},
    {"reveal", "<city>|all", "puts places on the map", CmdReveal, 1, {CNL_City}},
    {"month", "[n]", "passes months through the game's monthly update", CmdMonth, 0, {}},
    {"spawn", "<type> <nation> [career]", "a ship near the fleet", CmdSpawn, 2, {CNL_ShipType, CNL_Nation, CNL_Career}},
    {"storm", "here", "moves the storm onto the fleet", CmdStorm, 1, {CNL_Here}},
    {"where", "", "the fleet's place, the date and the scene", CmdWhere, 0, {}},
    {"log", "[n]", "the last log entries", CmdLog, 0, {}},
    {"timescale", "<n>", "the scenes' clock (1 normal)", CmdTimeScale, 1, {}},
    {"treasurefleet", "", "sends out a Spanish treasure fleet", CmdTreasureFleet, 0, {}},
    {"noreload", "on|off", "the guns reload at once in a sea battle", CmdNoReload, 1, {CNL_OnOff}},
    {"win", "", "wrecks the enemy in a sea battle", CmdWin, 0, {}},
    {"lose", "", "wrecks the flagship in a sea battle", CmdLose, 0, {}},
    {"enemy", "sails|crew|hull <n>", "the enemy's damage or crew in a sea battle", CmdEnemy, 2, {CNL_EnemyPart}},
    {"immortal", "on|off", "the landing party's troops lose no men", CmdImmortal, 1, {CNL_OnOff}},
    {"map", "treasure|relatives|lostcity|hideout full", "a whole quest map", CmdMap, 2, {CNL_MapQuest, CNL_Full}},
    {"hunt", "raymondo", "starts Baron Raymondo's hunt, all about him known", CmdHunt, 1, {CNL_Villain}},
    {"dance", "auto|perfect on|off", "the dance steps itself, or every step is on the beat", CmdDance, 2,
     {CNL_DanceMode, CNL_OnOff}},
    {"duel", "win", "wins the duel", CmdDuel, 1, {CNL_DuelAction}},
};

static int GetCheatCommandCount() {
    return CHEAT_COUNT(s_cheatCommands);
}

static const char* GetCommandName(int i) {
    return s_cheatCommands[i].name;
}

static bool CmdHelp(int argc, char** argv, CheatOutput& out) {
    if (argc > 1) {
        int command = MatchName(CNL_Command, argv[1], "command", out);
        if (command < 0) {
            return false;
        }
        const CheatCommand& entry = s_cheatCommands[command];
        out.Print("%s %s: %s.", entry.name, entry.args, entry.help);
        return true;
    }
    char text[CHEAT_LINE_CAPACITY];
    int length = 0;
    for (int i = 0; i < GetCheatCommandCount(); i++) {
        length += sprintf(text + length, "%s%s", length != 0 ? " " : "", s_cheatCommands[i].name);
        if (length > 80 || i + 1 == GetCheatCommandCount()) {
            out.Line(text);
            length = 0;
        }
    }
    out.Print("Names: any unique start, with or without their spaces. Tab completes. help <command> for its arguments.");
    return true;
}

// The line's words, split at spaces in place.
static int SplitWords(char* line, char** words) {
    int count = 0;
    char* next = strtok(line, " \t");
    while (next != NULL && count < CHEAT_WORDS_MAX) {
        words[count++] = next;
        next = strtok(NULL, " \t");
    }
    return count;
}

class SilentCheatOutput : public CheatOutput {
public:
    virtual void Line(const char*) {}
};

// The names a command's argument takes, the arguments before it given.
static eCheatNameList GetArgumentList(int command, int position, char** words) {
    if (position < 1 || position > 3) {
        return CNL_None;
    }
    // teleport toppirate <name>
    SilentCheatOutput silent;
    if (s_cheatCommands[command].handler == CmdTeleport && position == 2 &&
        MatchName(CNL_Teleport, words[1], "place", silent) != 0) {
        return CNL_None;
    }
    return s_cheatCommands[command].lists[position - 1];
}

// Puts the words of a name typed with its spaces ("garrison Santa Catalina 80") back together in the line they were
// split from: the most words that start one name of the argument's list. Returns the new count of words.
static int JoinNameWords(char** words, int count) {
    SilentCheatOutput silent;
    int command = count > 1 ? MatchName(CNL_Command, words[0], "command", silent) : -1;
    if (command < 0) {
        return count;
    }
    for (int position = 1; position <= 3 && position + 1 < count; position++) {
        eCheatNameList list = GetArgumentList(command, position, words);
        if (list == CNL_None) {
            continue;
        }
        int nameCount = GetNameCount(list);
        for (int last = count - 1; last > position; last--) {
            char typed[CHEAT_LINE_CAPACITY] = "";
            for (int i = position; i <= last; i++) {
                strcat(typed, words[i]);
            }
            char key[CHEAT_NAME_CAPACITY];
            NormalizeName(typed, key);
            bool found = false;
            for (int i = 0; i < nameCount && key[0] != '\0' && !found; i++) {
                char name[CHEAT_NAME_CAPACITY];
                GetName(list, i, name);
                found = NameStartsWith(name, key, strlen(key), true);
            }
            if (!found) {
                continue;
            }
            for (int i = position; i < last; i++) {
                for (char* gap = words[i] + strlen(words[i]); gap < words[i + 1]; gap++) {
                    *gap = ' ';
                }
            }
            for (int i = last + 1; i < count; i++) {
                words[position + i - last] = words[i];
            }
            count -= last - position;
            break;
        }
    }
    return count;
}

// The formatter's buffer is the screens' too: a command run between their frames leaves it as it found it.
struct StrBufferKeeper {
    StrBufferKeeper() {
        memcpy(m_saved, g_strBuffer, sizeof(m_saved));
    }
    ~StrBufferKeeper() {
        memcpy(g_strBuffer, m_saved, sizeof(m_saved));
    }
    char m_saved[sizeof(g_strBuffer)];
};

static bool CheatsAvailable(CheatOutput& out) {
    if (!g_bCheatsEnabled) {
        out.Print("Cheats are off (Config.ini [Cheats] Enabled).");
        return false;
    }
    if (g_bIronManCareer) {
        out.Print("No cheats in an Iron-man career.");
        return false;
    }
    return true;
}

bool RunCheatCommand(const char* line, CheatOutput& out) {
    if (!CheatsAvailable(out)) {
        return false;
    }
    StrBufferKeeper keeper;
    char copy[CHEAT_LINE_CAPACITY];
    strncpy(copy, line, sizeof(copy) - 1);
    copy[sizeof(copy) - 1] = '\0';
    char* words[CHEAT_WORDS_MAX];
    int count = JoinNameWords(words, SplitWords(copy, words));
    if (count == 0) {
        return false;
    }
    int command = MatchName(CNL_Command, words[0], "command", out);
    if (command < 0) {
        return false;
    }
    const CheatCommand& entry = s_cheatCommands[command];
    if (count - 1 < entry.minArgs) {
        out.Print("%s %s", entry.name, entry.args);
        return false;
    }
    // The world exists while the career's sailing loop runs (its scenes included); the scene cheats and the flags work
    // in the main menu's practice scenes too.
    static const CheatHandler s_anywhere[] = {CmdHelp,     CmdClear,    CmdWhere, CmdInvulnerable, CmdSpeed,
                                              CmdTimeScale, CmdNoReload, CmdWin,   CmdLose,         CmdEnemy,
                                              CmdImmortal,  CmdDance,    CmdDuel};
    bool anywhere = false;
    for (int i = 0; i < CHEAT_COUNT(s_anywhere); i++) {
        anywhere = anywhere || entry.handler == s_anywhere[i];
    }
    if (!anywhere && !g_bIronManSailing) {
        out.Print("Only during a career.");
        return false;
    }
    return entry.handler(count, words, out);
}

void CompleteCheatCommand(char* line, size_t capacity, CheatOutput& out) {
    if (!CheatsAvailable(out)) {
        return;
    }
    StrBufferKeeper keeper;
    size_t lineLength = strlen(line);
    char copy[CHEAT_LINE_CAPACITY];
    strncpy(copy, line, sizeof(copy) - 1);
    copy[sizeof(copy) - 1] = '\0';
    char* words[CHEAT_WORDS_MAX];
    int count = JoinNameWords(words, SplitWords(copy, words));
    bool newWord = lineLength == 0 || line[lineLength - 1] == ' ';
    int position = newWord ? count : count - 1;
    const char* partial = newWord ? "" : words[count - 1];
    eCheatNameList list = CNL_None;
    if (position == 0) {
        list = CNL_Command;
    } else {
        SilentCheatOutput silent;
        int command = MatchName(CNL_Command, words[0], "command", silent);
        if (command >= 0) {
            list = GetArgumentList(command, position, words);
        }
    }
    if (list == CNL_None) {
        return;
    }
    char key[CHEAT_NAME_CAPACITY];
    NormalizeName(partial, key);
    size_t keyLength = strlen(key);
    char common[CHEAT_NAME_CAPACITY] = "";
    int matches = 0;
    char shown[CHEAT_LINE_CAPACITY] = "";
    size_t shownLength = 0;
    int nameCount = GetNameCount(list);
    for (int i = 0; i < nameCount; i++) {
        char name[CHEAT_NAME_CAPACITY];
        char nameKey[CHEAT_NAME_CAPACITY];
        GetName(list, i, name);
        NormalizeName(name, nameKey);
        if (nameKey[0] == '\0' || strncmp(nameKey, key, keyLength) != 0) {
            continue;
        }
        char word[CHEAT_NAME_CAPACITY];
        CompletionForm(name, word);
        if (matches == 0) {
            strcpy(common, word);
        } else {
            size_t same = 0;
            while (common[same] != '\0' && tolower((unsigned char)common[same]) == tolower((unsigned char)word[same])) {
                same++;
            }
            common[same] = '\0';
        }
        if (shownLength + strlen(word) + 2 < sizeof(shown)) {
            shownLength += sprintf(shown + shownLength, "%s%s", shownLength != 0 ? " " : "", word);
        }
        matches++;
    }
    if (matches == 0) {
        return;
    }
    if (matches > 1) {
        out.Print("%s", shown);
        char commonKey[CHEAT_NAME_CAPACITY];
        NormalizeName(common, commonKey);
        if (strlen(commonKey) <= keyLength) {
            return;
        }
    } else {
        strcat(common, " ");
    }
    size_t start = lineLength - strlen(partial);
    if (start + strlen(common) < capacity) {
        strcpy(line + start, common);
    }
}
#endif
