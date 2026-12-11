#include "game/EventLog.h"
#include "dc/DcVillains.h"

#include <new>
#include <string.h>

#include "core/String.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/CityQueries.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "menu/PauseMenu.h"
#include "render/HudDraw.h"
#include "render/InterfaceTexture.h"
#include "ui/FFont.h"

// Set in LogEntry::type on an entry the logbook does not show (yet).
static const int LOG_ENTRY_HIDDEN = 0x80;

// LE_BountyOfferedForCharacter's arg1 is either this or MT_ApprehendCriminal.
static const int BOUNTY_PRIVATEER_ANNOYS_GOVERNOR = 2;

// One line of a logbook page; an entry that wraps fills several, and its last line carries the entry.
struct LogbookLine
{
    String text;
    int importance;
    int eventIndex;
};

// Lines of text on a logbook page, top to bottom.
static const int LOGBOOK_LINES = 23;
static const int LOGBOOK_WRAP_COLUMNS = 72;
static const int LOGBOOK_WRAP_MAX_LINES = 8;
static const int LOGBOOK_TOP = 65;
static const int LOGBOOK_LINE_HEIGHT = 15;
static const int LOGBOOK_TEXT_SIZE = 75;
static const int LOGBOOK_BACKDROP_PAUSE_MENU = 2;

// What the pause menu's input poll returns for the inputs that close the logbook.
static const int MENU_INPUT_CLICK = 1;
static const int MENU_INPUT_ESCAPE = 27;
static const int MENU_INPUT_SPACE = 32;

// A language from 6 to 11 leaves news lines without the leading dash and the line break.
static bool LogLinesAreDashed()
{
    return g_textFormatter.m_language < 6 || g_textFormatter.m_language > 11;
}

void DrawHudTextRight(const char* text, int x, int y, int colour, FFont* font)
{
    DrawHudText(font, text, x, y, g_hudTextSize, colour, HUD_ALIGN_RIGHT, -1, 0);
}

int AddLogEvent(char eventType, int arg1, int arg2, int arg3)
{
    int index = g_logEventCount;
    memset(&g_eventLog[index], 0, sizeof(LogEntry));
    g_eventLog[index].type = eventType;
    g_eventLog[index].arg1 = arg1;
    g_eventLog[index].arg2 = arg2;
    g_eventLog[index].arg3 = arg3;
    g_eventLog[index].time = g_elapsedGameTicks;
    g_eventLog[index].xPosHi = g_ships[0].xPosHi;
    g_eventLog[index].yPosHi = g_ships[0].yPosHi;
    if (index < EVENT_LOG_CAPACITY - 1) {
        g_logEventCount = index + 1;
    } else {
        memcpy(&g_eventLog[0], &g_eventLog[1], (EVENT_LOG_CAPACITY - 1) * sizeof(LogEntry));
    }
    return index;
}

void DescribeLogEvent(int eventIndex)
{
    int arg2 = g_eventLog[eventIndex].arg2;
    int arg3 = g_eventLog[eventIndex].arg3;
    int arg1 = g_eventLog[eventIndex].arg1;
    if (LogLinesAreDashed()) {
        strcat(g_strBuffer, "- ");
    }
    switch (g_eventLog[eventIndex].type) {
    case LE_ImmigrantsFlockingToCity:
        g_textFormatter.AppendText("immigrants are flocking to @CITYNAME", g_cityNames[arg1]);
        break;
    case LE_MalariaStruckCity:
        g_textFormatter.AppendText("malaria's struck in @CITYNAME", g_cityNames[arg1]);
        break;
    case LE_NewGovernorOutcome:
        if (arg2 == -1) {
            g_textFormatter.AppendText("you intercepted the new Governor of @CITYNAME", g_cityNames[arg1]);
        } else {
            g_textFormatter.AppendText("there's a new Governor in @CITYNAME", g_cityNames[arg1]);
        }
        break;
    case LE_PiratesAttackedCity:
        g_textFormatter.AppendText("pirates attacked @CITYNAME", g_cityNames[arg1]);
        break;
    case LE_NationCapturedCity:
        g_textFormatter.AppendText("@NATION has captured the city of @CITYNAME", arg1, g_cityNames[arg2]);
        break;
    case LE_HealthySugarCrop:
        g_textFormatter.AppendText("there's a healthy sugar crop in @CITYNAME", g_cityNames[arg1]);
        break;
    case LE_IndiansAttackedCity:
        g_textFormatter.AppendText("indians attacked @CITYNAME", g_cityNames[arg1]);
        break;
    case LE_ReinforcementsArrive:
        g_textFormatter.AppendText("reinforcements arrive in @CITYNAME", g_cityNames[arg1]);
        break;
    case LE_GoldDiscoveredInCity:
        g_textFormatter.AppendText("gold's been discovered in @CITYNAME", g_cityNames[arg1]);
        break;
    case LE_BountyOnPlayerInCity:
        g_textFormatter.AppendText("there's a price on your head in @CITYNAME", g_cityNames[arg1]);
        break;
    case LE_PirateHunterFromCity:
        g_textFormatter.AppendText("a pirate hunter sails from @CITYNAME", g_cityNames[arg1]);
        break;
    case LE_WarDeclared:
#ifdef PIRATES_DC
        // Director's Cut: the random diplomacy logs its wars with arg2 1 too, so the gossip told of the player's
        // ultimatum for every war; the tavern tells who is at war.
        if (IsDcEnabled(DC_TavernNews)) {
            arg2 = 0;
        }
#endif
        if (arg2 != 0) {
            g_textFormatter.AppendText("you delivered an ultimatum to the @NATIONALITY", arg1 >> 4);
        } else {
            g_textFormatter.AppendText("@NATION is at war with @NATION", arg1 & 0xf, arg1 >> 4);
        }
        break;
    case LE_TruceDeclared:
        g_textFormatter.AppendText("@NATION is no longer at war with @NATION", arg1 & 0xf, arg1 >> 4);
        break;
    case LE_PeaceTreatySigned:
#ifdef PIRATES_DC
        if (IsDcEnabled(DC_TavernNews)) {
            arg2 = 0;
        }
#endif
        if (arg2 != 0) {
            g_textFormatter.AppendText("you delivered a peace treaty to the @NATIONALITY", arg1 >> 4);
        } else {
            g_textFormatter.AppendText("@NATION and @NATION have signed a Peace Treaty", arg1 & 0xf, arg1 >> 4);
        }
        break;
    case LE_PeaceTreatyCanceled:
        g_textFormatter.AppendText("@NATION and @NATION have canceled their Peace Treaty", arg1 & 0xf, arg1 >> 4);
        break;
    case LE_NationOfferingPirateAmnesty:
        g_textFormatter.AppendText("@NATION is offering Pirate Amnesty", arg1 & 0xf);
        break;
    case LE_NationCapturedSettlement:
        g_textFormatter.AppendText("@NATION has captured the settlement of @CITYNAME", arg1, g_cityNames[arg2]);
        break;
    case LE_PlayerAttackedShip:
        g_textFormatter.AppendText("you attacked @ANATIONALITY @SHIPTYPE", arg1 >> 8, arg1 & 0xff);
        break;
    case LE_PlayerCapturedShip:
        switch (arg3) {
        case MT_PiratesAttackTown:
            g_textFormatter.AppendText("you captured a band of Pirate raiders");
            break;
        case MT_NationAttacksTown:
            g_textFormatter.AppendText("you intercepted @ANATIONALITY invasion force", arg1 >> 8);
            break;
        case MT_IndiansAttackTown:
            g_textFormatter.AppendText("you captured an Indian war party");
            break;
        case MT_DeliverTreasure:
            g_textFormatter.AppendText("you captured @ANATIONALITY treasure ship", arg1 >> 8);
            break;
        case MT_DeliverMilitaryPayroll:
            g_textFormatter.AppendText("you captured @ANATIONALITY payroll courier", arg1 >> 8);
            break;
        case MT_DeliverGrain:
            g_textFormatter.AppendText("you captured @ANATIONALITY grain transport", arg1 >> 8);
            break;
        default:
            g_textFormatter.AppendText("you captured @ANATIONALITY @SHIPTYPE", arg1 >> 8, arg1 & 0xff);
            break;
        }
        break;
    case LE_PlayerSunkShip:
        switch (arg3) {
        case MT_PiratesAttackTown:
            g_textFormatter.AppendText("you intercepted some Pirate raiders");
            break;
        case MT_NationAttacksTown:
            g_textFormatter.AppendText("you intercepted @ANATIONALITY invasion force", arg1 >> 8);
            break;
        case MT_IndiansAttackTown:
            g_textFormatter.AppendText("you intercepted an Indian war party");
            break;
        case MT_DeliverTreasure:
            g_textFormatter.AppendText("you sank @ANATIONALITY treasure ship", arg1 >> 8);
            break;
        case MT_DeliverMilitaryPayroll:
            g_textFormatter.AppendText("you sank @ANATIONALITY payroll courier", arg1 >> 8);
            break;
        case MT_DeliverGrain:
            g_textFormatter.AppendText("you sank @ANATIONALITY grain transport", arg1 >> 8);
            break;
        default:
            g_textFormatter.AppendText("you sank @ANATIONALITY @SHIPTYPE", arg1 >> 8, arg1 & 0xff);
            break;
        }
        break;
    case LE_PlayerVisitedCity:
        switch (g_cityStats[arg1].type) {
        case CT_PirateHaven:
            g_textFormatter.AppendText("you visited the haven of @CITYNAME", g_cityNames[arg1]);
            break;
        case CT_IndianVillage:
            g_textFormatter.AppendText("you visited the village of @CITYNAME", g_cityNames[arg1]);
            break;
        case CT_JesuitMission:
            g_textFormatter.AppendText("you visited the mission of @CITYNAME", g_cityNames[arg1]);
            break;
        case CT_Settlement:
            g_textFormatter.AppendText("you visited the settlement of @CITYNAME", g_cityNames[arg1]);
            break;
        default:
            g_textFormatter.AppendText("you visited the town of @CITYNAME", g_cityNames[arg1]);
            break;
        }
        break;
    case LE_PlayerGotPromoted: {
        int rank = arg1 & 0xf;
        int nation = arg1 >> 4;
        if (rank > 1) {
            g_textFormatter.AppendText("you were promoted to @NATIONALITY @RANK", nation, rank);
        } else {
            g_textFormatter.AppendText("you received @ANATIONALITY Letter of Marque", nation);
        }
        break;
    }
    case LE_PlayerGotItem:
        if (arg2 == 0) {
            g_textFormatter.AppendText("you acquired @APROP1", arg1);
        } else if (arg2 == 1) {
            g_textFormatter.AppendText("you acquired @APROP2", arg1);
        }
        break;
    case LE_PlayerGotSpecialist:
        g_textFormatter.AppendText("you recruited a skilled @SPEC", arg1);
        break;
    case LE_PlayerCapturedVillain:
        switch (arg1) {
        case MT_ApprehendCriminal:
            g_textFormatter.AppendText("you captured a wanted criminal in @CITYNAME", g_cityNames[arg2]);
            break;
        case MT_DefeatRaymondo:
#ifdef PIRATES_DC
            if (const NameRecord* name = DcCapturedVillainName(arg1, arg2)) {  // arg2: which evil foreigner
                g_textFormatter.AppendText("you captured the evil @EVILNAME", *name);
                break;
            }
#endif
            g_textFormatter.AppendText("you captured the evil Baron Raymondo");
            break;
        case MT_DefeatMendoza:
#ifdef PIRATES_DC
            if (const NameRecord* name = DcCapturedVillainName(arg1, arg2)) {
                g_textFormatter.AppendText("you captured the evil @EVILNAME", *name);
                break;
            }
#endif
            g_textFormatter.AppendText("you captured the evil Colonel Mendoza");
            break;
        case MT_DefeatMontalban:
            g_textFormatter.AppendText("you captured the Marquis de la Montalban");
            break;
        }
        break;
    case LE_PlayerMetDaughter:
        g_textFormatter.AppendText("you met the Governor of @CITYNAME's daughter", g_cityNames[arg1]);
        break;
    case LE_PlayerDueledSuitor:
        g_textFormatter.AppendText("you dueled a jealous suitor in @CITYNAME", g_cityNames[arg1]);
        break;
    case LE_PlayerRescuedDaughter:
        g_textFormatter.AppendText("you rescued the governor of @CITYNAME's daughter", g_cityNames[arg1]);
        break;
    case LE_PlayerMarried:
        g_textFormatter.AppendText("you married the governor of @CITYNAME's @BEAUTY daughter", g_cityNames[arg1],
                        g_cities[arg1].daughterBeauty & 3);
        break;
    case LE_PlayerFoundTreasure:
        g_textFormatter.AppendText("you found @TOP10's treasure worth @NUM gold!", g_topPirateNames[arg1], arg2);
        break;
    case LE_PlayerRescuedRelative:
        g_textFormatter.AppendText("you rescued your @RELATIVE", arg1);
        break;
    case LE_PlayerFoundLostCity:
        g_textFormatter.AppendText("you found a great lost treasure!");
        break;
    case LE_PlayerCapturedTown:
        if (arg2 == -1) {
            g_textFormatter.AppendText("you sacked the town of @CITYNAME", g_cityNames[arg1]);
        } else {
            g_textFormatter.AppendText("you installed @ANATIONALITY governor in @CITYNAME", arg2,
                            g_cityNames[arg1]);
        }
        break;
    case LE_PlayerDefeatedTopPirate:
        g_textFormatter.AppendText("you defeated the notorious pirate @TOP10", g_topPirateNames[arg1]);
        break;
    case LE_PlayerMaroonedOrImprisoned:
        if (arg1 == -1) {
            g_textFormatter.AppendText("you were marooned on an island");
        } else {
            g_textFormatter.AppendText("you were imprisoned in @CITYNAME", g_cityNames[arg1]);
        }
        break;
    case LE_PlayerDefeatedEvilCaptain:
        g_textFormatter.AppendText("you defeated an evil captain");
        break;
    case LE_PlayerDefeatedMontalban:
        g_textFormatter.AppendText("you vanquished the Marquis Montalban");
        break;
    case LE_SpanishTreasureFleetGoingToCity:
        g_textFormatter.AppendText("the Spanish Treasure fleet is headed for @CITYNAME", g_cityNames[arg1]);
        break;
    case LE_SilverTrainInCity:
        g_textFormatter.AppendText("the Silver train is in @CITYNAME", g_cityNames[arg1]);
        break;
#ifdef PIRATES_DC
    case DC_LE_FeverReported:
        g_textFormatter.AppendText("a strange fever is spreading in @CITYNAME", g_cityNames[arg1]);
        break;
    case DC_LE_TopPirateRaids:
        g_textFormatter.AppendText("@TOP10 is sailing to raid @CITYNAME", g_topPirateNames[arg1], g_cityNames[arg2]);
        break;
    case DC_LE_RaidersGather:
        g_textFormatter.AppendText("@NATIONALITY raiders are gathering to strike @CITYNAME", arg2, g_cityNames[arg1]);
        break;
    case DC_LE_Bandits:
        g_textFormatter.AppendText("bandits have raided the road to @CITYNAME", g_cityNames[arg1]);
        break;
    case DC_LE_TradeCaravan:
        g_textFormatter.AppendText("a trade caravan has reached @CITYNAME", g_cityNames[arg1]);
        break;
    case DC_LE_GovernorOverland:
        g_textFormatter.AppendText("a new Governor came overland to @CITYNAME", g_cityNames[arg1]);
        break;
    case DC_LE_TroopColumn:
        g_textFormatter.AppendText("a troop column has marched overland into @CITYNAME", g_cityNames[arg1]);
        break;
    case DC_LE_SettlersOverland:
        g_textFormatter.AppendText("settlers have come overland to @CITYNAME", g_cityNames[arg1]);
        break;
#endif
    case LE_SmugglerGoingToCity:
        g_textFormatter.AppendText("@ANATIONALITY smuggler is headed for @CITYNAME", arg1, g_cityNames[arg2]);
        break;
    case LE_TopPirateBasedInCity: {
        const CityStats& base = g_cityStats[g_topPirates[arg1].baseCity];
        int nearCity = GetClosestCity(base.xPosLo, base.yPosLo, NM_All, ANY_DISTANCE,
                                      CF_Unreachable);
        g_textFormatter.AppendText("@TOP10 sails out of @CITYNAME near @CITYNAME", g_topPirateNames[arg1],
                        g_cityNames[g_topPirates[arg1].baseCity], g_cityNames[nearCity]);
        break;
    }
    case LE_VillainSeenInCity:
        if (arg2 >= MT_DefeatRaymondo) {
            g_textFormatter.AppendText("@EVILNAME was seen in @CITYNAME", g_evilNames[arg2 - MT_DefeatRaymondo],
                            g_cityNames[arg1]);
        } else if (arg2 >= MT_ApprehendCriminal) {
            if (arg3 != 0) {
                g_textFormatter.AppendText("Mr. @CHAR. @NPCNAME was seen in @CITYNAME", arg3,
                                g_criminalNames[arg2 - MT_ApprehendCriminal], g_cityNames[arg1]);
            } else {
                g_textFormatter.AppendText("Mr. @NPCNAME was seen in @CITYNAME",
                                g_criminalNames[arg2 - MT_ApprehendCriminal], g_cityNames[arg1]);
            }
        } else {
            g_textFormatter.AppendText("@TOP10 was seen in @CITYNAME", g_topPirateNames[arg2], g_cityNames[arg1]);
        }
        break;
    case LE_BountyOfferedForCharacter:
        if (arg1 == BOUNTY_PRIVATEER_ANNOYS_GOVERNOR) {
            g_textFormatter.AppendText("Gov. of @CITYNAME annoyed by @NATIONALITY privateer", g_cityNames[arg2],
                            (arg3 >> 8) & 0xff);
        } else if (arg1 == MT_ApprehendCriminal) {
            g_textFormatter.AppendText("a wanted criminal is hiding in @CITYNAME", g_cityNames[arg2]);
        }
        break;
    }
    if (LogLinesAreDashed()) {
        strcat(g_strBuffer, "\n");
    }
}

void FormatLogbookEntry(int arg1, int eventIndex, int arg2, int arg3, int* pImportance)
{
    *pImportance = LI_News;
    int months = g_eventLog[eventIndex].time / TICKS_PER_MONTH;
    g_textFormatter.SetText("@MONTH @NUM: ", months % 12, months / 12 + g_eraStartYear);
    switch (g_eventLog[eventIndex].type) {
    case LE_ImmigrantsFlockingToCity:
        g_textFormatter.AppendText("Immigrants are flocking to @CITYNAME.", g_cityNames[arg1]);
        break;
    case LE_MalariaStruckCity:
        g_textFormatter.AppendText("Malaria strikes @CITYNAME.", g_cityNames[arg1]);
        break;
    case LE_NewGovernorOutcome:
        if (arg2 == -1) {
            g_textFormatter.AppendText("New Governor for @CITYNAME disappears.", g_cityNames[arg1]);
        } else {
            g_textFormatter.AppendText("New Governor in @CITYNAME.", g_cityNames[arg1]);
        }
        break;
    case LE_PiratesAttackedCity:
        g_textFormatter.AppendText("Pirates attack @CITYNAME.", g_cityNames[arg1]);
        break;
    case LE_NationCapturedCity:
        g_textFormatter.AppendText("@NATION captures the city of @CITYNAME.", arg1, g_cityNames[arg2]);
        break;
    case LE_HealthySugarCrop:
        g_textFormatter.AppendText("Healthy sugar crop in @CITYNAME.", g_cityNames[arg1]);
        break;
    case LE_IndiansAttackedCity:
        g_textFormatter.AppendText("Indians attack @CITYNAME.", g_cityNames[arg1]);
        break;
    case LE_ReinforcementsArrive:
        g_textFormatter.AppendText("Reinforcements arrive in @CITYNAME.", g_cityNames[arg1]);
        break;
    case LE_GoldDiscoveredInCity:
        g_textFormatter.AppendText("Gold discovered in @CITYNAME.", g_cityNames[arg1]);
        break;
    case LE_BountyOnPlayerInCity:
        g_textFormatter.AppendText("Price on your head in @CITYNAME.", g_cityNames[arg1]);
        break;
    case LE_PirateHunterFromCity:
        g_textFormatter.AppendText("Pirate hunter sails from @CITYNAME.", g_cityNames[arg1]);
        break;
    case LE_WarDeclared:
        g_textFormatter.AppendText("@NATION at war with @NATION.", arg1 & 0xf, arg1 >> 4);
        break;
    case LE_TruceDeclared:
        g_textFormatter.AppendText("@NATION no longer at war with @NATION.", arg1 & 0xf, arg1 >> 4);
        break;
    case LE_PeaceTreatySigned:
        g_textFormatter.AppendText("@NATION and @NATION sign Peace Treaty.", arg1 & 0xf, arg1 >> 4);
        break;
    case LE_PeaceTreatyCanceled:
        g_textFormatter.AppendText("@NATION and @NATION cancel Peace Treaty.", arg1 & 0xf, arg1 >> 4);
        break;
    case LE_NationOfferingPirateAmnesty:
        g_textFormatter.AppendText("@NATION offers Pirate Amnesty.", arg1 & 0xf);
        break;
    case LE_NationCapturedSettlement:
        g_textFormatter.AppendText("@NATION captures settlement of @CITYNAME.", arg1, g_cityNames[arg2]);
        break;
    case LE_PlayerAttackedShip:
        g_textFormatter.AppendText("Engaged @ANATIONALITY @SHIPTYPE near @CITYNAME.", arg1 >> 8, arg1 & 0xff,
                        g_cityNames[arg2]);
        break;
    case LE_PlayerCapturedShip:
        switch (arg3) {
        case MT_PiratesAttackTown:
            g_textFormatter.AppendText("Captured Pirate raiders near @CITYNAME.", g_cityNames[arg2]);
            break;
        case MT_NationAttacksTown:
            g_textFormatter.AppendText("Intercepted @ANATIONALITY invasion force.", arg1 >> 8);
            break;
        case MT_IndiansAttackTown:
            g_textFormatter.AppendText("Captured an Indian war canoe near @CITYNAME.", g_cityNames[arg2]);
            break;
        case MT_DeliverTreasure:
            g_textFormatter.AppendText("Captured @ANATIONALITY treasure ship near @CITYNAME.", arg1 >> 8,
                            g_cityNames[arg2]);
            break;
        case MT_DeliverMilitaryPayroll:
            g_textFormatter.AppendText("Captured @ANATIONALITY payroll courier near @CITYNAME.", arg1 >> 8,
                            g_cityNames[arg2]);
            break;
        case MT_DeliverGrain:
            g_textFormatter.AppendText("Captured @ANATIONALITY grain transport near @CITYNAME.", arg1 >> 8,
                            g_cityNames[arg2]);
            break;
        default:
            g_textFormatter.AppendText("Captured @ANATIONALITY @SHIPTYPE near @CITYNAME.", arg1 >> 8, arg1 & 0xff,
                            g_cityNames[arg2]);
            break;
        }
        break;
    case LE_PlayerSunkShip:
        switch (arg3) {
        case MT_PiratesAttackTown:
            g_textFormatter.AppendText("Sank Pirate raiders near @CITYNAME.", g_cityNames[arg2]);
            break;
        case MT_NationAttacksTown:
            g_textFormatter.AppendText("Intercepted @ANATIONALITY invasion force.", arg1 >> 8);
            break;
        case MT_IndiansAttackTown:
            g_textFormatter.AppendText("Sank an Indian war canoe near @CITYNAME.", g_cityNames[arg2]);
            break;
        case MT_DeliverTreasure:
            g_textFormatter.AppendText("Sank @ANATIONALITY treasure ship near @CITYNAME.", arg1 >> 8,
                            g_cityNames[arg2]);
            break;
        case MT_DeliverMilitaryPayroll:
            g_textFormatter.AppendText("Sank @ANATIONALITY payroll courier near @CITYNAME.", arg1 >> 8,
                            g_cityNames[arg2]);
            break;
        case MT_DeliverGrain:
            g_textFormatter.AppendText("Sank @ANATIONALITY grain transport near @CITYNAME.", arg1 >> 8,
                            g_cityNames[arg2]);
            break;
        default:
            g_textFormatter.AppendText("Sank @ANATIONALITY @SHIPTYPE near @CITYNAME.", arg1 >> 8, arg1 & 0xff,
                            g_cityNames[arg2]);
            break;
        }
        break;
    case LE_PlayerVisitedCity:
        switch (g_cityStats[arg1].type) {
        case CT_PirateHaven:
            g_textFormatter.AppendText("Visited the haven of @CITYNAME.", g_cityNames[arg1]);
            break;
        case CT_IndianVillage:
            g_textFormatter.AppendText("Visited the village of @CITYNAME.", g_cityNames[arg1]);
            break;
        case CT_JesuitMission:
            g_textFormatter.AppendText("Visited the mission of @CITYNAME.", g_cityNames[arg1]);
            break;
        case CT_Settlement:
            g_textFormatter.AppendText("Visited the settlement of @CITYNAME.", g_cityNames[arg1]);
            break;
        default:
            g_textFormatter.AppendText("Visited the town of @CITYNAME.", g_cityNames[arg1]);
            break;
        }
        break;
    case LE_PlayerGotPromoted: {
        int rank = arg1 & 0xf;
        if (rank > 1) {
            *pImportance = LI_PlayerDeed;
            g_textFormatter.AppendText("Promoted to @NATIONALITY @RANK.", arg1 >> 4, rank);
        } else if (arg2 == 0) {
            g_textFormatter.AppendText("Received @NATIONALITY Letter of Marque.", arg1 >> 4);
        } else {
            // arg2: the nations the governor wants plundered, one bit per nation
            int first = -1;
            int second = -1;
            int third = -1;
            for (int nation = NAT_Spanish; nation <= NAT_Dutch; nation++) {
                if (arg2 & (1 << nation)) {
                    if (first == -1) {
                        first = nation;
                    } else if (second == -1) {
                        second = nation;
                    } else {
                        third = nation;
                    }
                }
            }
            if (first == -1) {
                break;
            }
            if (second == -1) {
                g_textFormatter.AppendText("Governor encourages plundering @NATIONALITY ships.", first);
            } else if (third == -1) {
                g_textFormatter.AppendText("Governor encourages plundering @NATIONALITY and @NATIONALITY ships.",
                                first, second);
            } else {
                g_textFormatter.AppendText("Governor encourages plundering @NATIONALITY, @NATIONALITY and @NATIONALITY ships.",
                                first, second, third);
            }
        }
        break;
    }
    case LE_PlayerGotItem:
        if (arg2 == 0) {
            g_textFormatter.AppendText("Acquired @APROP1.", arg1);
        } else if (arg2 == 1) {
            g_textFormatter.AppendText("Acquired @APROP2.", arg1);
        }
        break;
    case LE_PlayerGotSpecialist:
        g_textFormatter.AppendText("Recruited a skilled @SPEC.", arg1);
        break;
    case LE_PlayerCapturedVillain:
        switch (arg1) {
        case MT_ApprehendCriminal:
            g_textFormatter.AppendText("Captured wanted criminal in @CITYNAME.", g_cityNames[arg2]);
            break;
        case MT_DefeatRaymondo:
#ifdef PIRATES_DC
            if (const NameRecord* name = DcCapturedVillainName(arg1, arg2)) {  // arg2: which evil foreigner
                g_textFormatter.AppendText("Captured the evil @EVILNAME.", *name);
                *pImportance = LI_PlayerDeed;
                break;
            }
#endif
            g_textFormatter.AppendText("Captured the evil Baron Raymondo.");
            *pImportance = LI_PlayerDeed;
            break;
        case MT_DefeatMendoza:
#ifdef PIRATES_DC
            if (const NameRecord* name = DcCapturedVillainName(arg1, arg2)) {
                g_textFormatter.AppendText("Captured the evil @EVILNAME.", *name);
                *pImportance = LI_PlayerDeed;
                break;
            }
#endif
            g_textFormatter.AppendText("Captured the evil Colonel Mendoza.");
            *pImportance = LI_PlayerDeed;
            break;
        case MT_DefeatMontalban:
            g_textFormatter.AppendText("Captured the Marquis de la Montalban.");
            break;
        }
        break;
    case LE_PlayerMetDaughter:
        g_textFormatter.AppendText("Met Governor of @CITYNAME's @BEAUTY daughter.", g_cityNames[arg1],
                        g_cities[arg1].daughterBeauty & 3);
        break;
    case LE_PlayerDueledSuitor:
        *pImportance = LI_PlayerDeed;
        g_textFormatter.AppendText("Dueled daughter's jealous suitor in @CITYNAME.", g_cityNames[arg1]);
        break;
    case LE_PlayerRescuedDaughter:
        *pImportance = LI_PlayerDeed;
        g_textFormatter.AppendText("Rescued Governor of @CITYNAME's @BEAUTY daughter.", g_cityNames[arg1],
                        g_cities[arg1].daughterBeauty & 3);
        break;
    case LE_PlayerMarried:
        *pImportance = LI_PlayerDeed;
        g_textFormatter.AppendText("Married Governor of @CITYNAME's @BEAUTY daughter.", g_cityNames[arg1],
                        g_cities[arg1].daughterBeauty & 3);
        break;
    case LE_PlayerFoundTreasure:
        *pImportance = LI_PlayerDeed;
        g_textFormatter.AppendText("Found @TOP10's treasure worth @NUM gold!", g_topPirateNames[arg1], arg2);
        break;
    case LE_PlayerRescuedRelative:
        *pImportance = LI_PlayerDeed;
        g_textFormatter.AppendText("Rescued my @RELATIVE.", arg1);
        break;
    case LE_PlayerFoundLostCity:
        *pImportance = LI_PlayerDeed;
        g_textFormatter.AppendText("Found great lost treasure!");
        break;
    case LE_PlayerCapturedTown:
        if (arg2 == -1) {
            g_textFormatter.AppendText("Sacked the town of @CITYNAME.", g_cityNames[arg1]);
        } else {
            g_textFormatter.AppendText("Installed @ANATIONALITY Governor in @CITYNAME.", arg2, g_cityNames[arg1]);
        }
        break;
    case LE_PlayerDefeatedTopPirate:
        *pImportance = LI_PlayerDeed;
        g_textFormatter.AppendText("Defeated notorious pirate @TOP10.", g_topPirateNames[arg1]);
        break;
    case LE_PlayerMaroonedOrImprisoned:
        if (arg1 == -1) {
            g_textFormatter.AppendText("Marooned on a deserted island.");
        } else {
            g_textFormatter.AppendText("Imprisoned in the city of @CITYNAME.", g_cityNames[arg1]);
        }
        break;
    case LE_PlayerDefeatedEvilCaptain:
        g_textFormatter.AppendText("Took command of a Pirate ship.");
        break;
    case LE_PlayerDefeatedMontalban:
        *pImportance = LI_Montalban;
        g_textFormatter.AppendText("Vanquished the Marquis Montalban!");
        break;
    case LE_SpanishTreasureFleetGoingToCity:
        g_textFormatter.AppendText("Treasure fleet headed for @CITYNAME.", g_cityNames[arg1]);
        break;
    case LE_SilverTrainInCity:
        g_textFormatter.AppendText("Silver train in @CITYNAME.", g_cityNames[arg1]);
        break;
#ifdef PIRATES_DC
    case DC_LE_FeverReported:
        g_textFormatter.AppendText("Strange fever reported in @CITYNAME.", g_cityNames[arg1]);
        break;
    case DC_LE_TopPirateRaids:
        g_textFormatter.AppendText("@TOP10 sails to raid @CITYNAME.", g_topPirateNames[arg1], g_cityNames[arg2]);
        break;
    case DC_LE_RaidersGather:
        g_textFormatter.AppendText("@NATIONALITY raiders gather to strike @CITYNAME.", arg2, g_cityNames[arg1]);
        break;
    case DC_LE_Bandits:
        g_textFormatter.AppendText("Bandits raid the road to @CITYNAME.", g_cityNames[arg1]);
        break;
    case DC_LE_TradeCaravan:
        g_textFormatter.AppendText("Trade caravan reaches @CITYNAME.", g_cityNames[arg1]);
        break;
    case DC_LE_GovernorOverland:
        g_textFormatter.AppendText("New Governor arrives overland in @CITYNAME.", g_cityNames[arg1]);
        break;
    case DC_LE_TroopColumn:
        g_textFormatter.AppendText("Troop column marches into @CITYNAME.", g_cityNames[arg1]);
        break;
    case DC_LE_SettlersOverland:
        g_textFormatter.AppendText("Settlers arrive overland in @CITYNAME.", g_cityNames[arg1]);
        break;
#endif
    case LE_SmugglerGoingToCity:
        g_textFormatter.AppendText("@NATIONALITY smuggler headed for @CITYNAME.", arg1, g_cityNames[arg2]);
        break;
    case LE_TopPirateBasedInCity: {
        const CityStats& base = g_cityStats[g_topPirates[arg1].baseCity];
        int nearCity = GetClosestCity(base.xPosLo, base.yPosLo, NM_All, ANY_DISTANCE,
                                      CF_Unreachable);
        g_textFormatter.AppendText("@TOP10 sails out of @CITYNAME near @CITYNAME.", g_topPirateNames[arg1],
                        g_cityNames[g_topPirates[arg1].baseCity], g_cityNames[nearCity]);
        break;
    }
    case LE_VillainSeenInCity:
        if (arg2 >= MT_DefeatRaymondo) {
            g_textFormatter.AppendText("@EVILNAME seen in @CITYNAME.", g_evilNames[arg2 - MT_DefeatRaymondo],
                            g_cityNames[arg1]);
        } else if (arg2 >= MT_ApprehendCriminal) {
            if (arg3 != 0) {
                g_textFormatter.AppendText("Mr. @CHAR. @NPCNAME seen in @CITYNAME.", arg3,
                                g_criminalNames[arg2 - MT_ApprehendCriminal], g_cityNames[arg1]);
            } else {
                g_textFormatter.AppendText("Mr. @NPCNAME seen in @CITYNAME.",
                                g_criminalNames[arg2 - MT_ApprehendCriminal], g_cityNames[arg1]);
            }
        } else {
            g_textFormatter.AppendText("@TOP10 seen in @CITYNAME.", g_topPirateNames[arg2], g_cityNames[arg1]);
        }
        break;
    case LE_BountyOfferedForCharacter:
        if (arg1 == BOUNTY_PRIVATEER_ANNOYS_GOVERNOR) {
            g_textFormatter.AppendText("Gov. of @CITYNAME annoyed by @NATIONALITY privateer.", g_cityNames[arg2],
                            (arg3 >> 8) & 0xff);
        } else if (arg1 == MT_ApprehendCriminal) {
            g_textFormatter.AppendText("Wanted criminal hiding in @CITYNAME.", g_cityNames[arg2]);
        }
        break;
    }
}

void ShowLogbookPage(int backdrop, const char* backgroundImage, int showTypes, int unhideTypes, int x)
{
    int importance = LI_News;
    bool quit = false;
    LogbookLine lines[LOGBOOK_LINES];
    for (int i = 0; i < LOGBOOK_LINES; i++) {
        lines[i].importance = LI_News;
        lines[i].eventIndex = -1;
    }

    // Fill the page bottom up, newest entry last; a negative x only formats the entry that many back from the
    // newest into g_strBuffer.
    int row = LOGBOOK_LINES - 1;
    for (int age = LOGBOOK_LINES - 1; age >= 0 && row >= 0; age--, row--) {
        if (x < 0) {
            age = x + LOGBOOK_LINES;
        }
        int index = (g_logEventCount + age + EVENT_LOG_CAPACITY - LOGBOOK_LINES) % EVENT_LOG_CAPACITY;
        if (x < 0) {
            age = 0;
        }
        if (unhideTypes & g_eventLog[index].type) {
            g_eventLog[index].type &= ~LOG_ENTRY_HIDDEN;
        }
        if (g_eventLog[index].type < 0 || !(showTypes & g_eventLog[index].type)) {
            continue;
        }
        FormatLogbookEntry(g_eventLog[index].arg1, index, g_eventLog[index].arg2, g_eventLog[index].arg3,
                           &importance);
        if (x < 0) {
            return;
        }
        int lineCount = WordWrap(LOGBOOK_WRAP_COLUMNS, LOGBOOK_WRAP_MAX_LINES);
        row += 1 - lineCount;
        if (row < 0) {
            break;
        }
        if (lineCount == 1) {
            lines[row].text = g_strBuffer;
            lines[row].importance = importance;
            lines[row].eventIndex = index;
        } else {
            String text;
            text = g_strBuffer;
            int pos = 0;
            LogbookLine* line = &lines[row];
            do {
                row++;
                line->text = text.Tokenize(&pos, '\n');
                line++;
            } while (pos >= 0);
            row--;
            lines[row].importance = importance;
            lines[row].eventIndex = index;
            row += 1 - lineCount;
        }
    }
    if (x < 0) {
        return;
    }

    int input;
    do {
        if (g_bQuitting) {
            quit = true;
        }
        if (backdrop == LOGBOOK_BACKDROP_PAUSE_MENU) {
            DrawPauseMenuBackdrop(g_pPauseMenu, false);
        } else {
            int screenWidth = g_hudWidth;
            int screenHeight = g_hudHeight;
            int width = screenWidth;
            int height = screenHeight;
            NiTexture* texture = LoadInterfaceTexture(backgroundImage, 0, 0, &width, &height);
            DrawHudQuad(texture, 0, 0, width, height, 0, 0, screenWidth, screenHeight, 0xffffffff, 0);
        }
        int y = LOGBOOK_TOP;
        for (int i = 0; i < LOGBOOK_LINES; i++) {
            if (lines[i].text.Length() != 0) {
                g_hudTextSize = LOGBOOK_TEXT_SIZE;
                g_pCurrentFont = g_pDefaultFont;
                MeasureText(g_pDefaultFont, lines[i].text.m_chars, false);
                DrawHudText(NULL, lines[i].text.m_chars, x, y, g_hudTextSize, -1, HUD_ALIGN_LEFT, -1, 0);
                y += LOGBOOK_LINE_HEIGHT;
            }
        }
        input = GetPauseMenuInput(g_pPauseMenu, false);
    } while (input != MENU_INPUT_CLICK && input != MENU_INPUT_ESCAPE && input != MENU_INPUT_SPACE && !quit);
}

bool AddOrUpdateOldEventLog(int kind, int location, int flags) {
    for (int i = 0; i < OLD_EVENT_LOG_SIZE; i++) {
        if (g_oldEventLog[i].kind == kind && g_oldEventLog[i].locationLo == location) {
            g_oldEventLog[i].flags = flags;
            return true;
        }
    }
    for (int i = 0; i < OLD_EVENT_LOG_SIZE; i++) {
        if (g_oldEventLog[i].kind == -1) {
            g_oldEventLog[i].kind = kind;
            g_oldEventLog[i].locationLo = location;
            g_oldEventLog[i].flags = flags;
            return true;
        }
    }
    return false;
}
