#include "dc/DcTavern.h"
#ifdef PIRATES_DC

#include <string.h>

#include "core/TextFormat.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/GameTypes.h"

enum { DC_NEWS_WINDOW = 12, DC_TOLD_BITS = 1024 };

// The world news the tavern talks about (the player's own entries are not news).
static bool IsTavernNews(int type)
{
    switch (type) {
    case LE_ImmigrantsFlockingToCity: case LE_MalariaStruckCity: case LE_PiratesAttackedCity:
    case LE_NationCapturedCity: case LE_HealthySugarCrop: case LE_IndiansAttackedCity: case LE_ReinforcementsArrive:
    case LE_GoldDiscoveredInCity: case LE_PirateHunterFromCity: case LE_WarDeclared: case LE_TruceDeclared:
    case LE_PeaceTreatySigned: case LE_PeaceTreatyCanceled: case LE_NationOfferingPirateAmnesty:
    case LE_NationCapturedSettlement: case LE_SpanishTreasureFleetGoingToCity: case LE_SilverTrainInCity:
    case LE_SmugglerGoingToCity: case LE_TopPirateBasedInCity:
        return true;
    default:
        return type >= DC_LE_FeverReported && type <= DC_LE_SettlersOverland;
    }
}

// The barmaid's ranks (lower is more urgent); -1: she does not pass it on (common, or the game announces it).
static int BarmaidRank(int type)
{
    switch (type) {
    case LE_MalariaStruckCity: case DC_LE_FeverReported:
        return 0;
    case DC_LE_TopPirateRaids: case DC_LE_RaidersGather:
        return 1;
    case LE_SilverTrainInCity: case LE_TopPirateBasedInCity: case LE_GoldDiscoveredInCity:
        return 3;
    case DC_LE_Bandits: case DC_LE_TradeCaravan: case DC_LE_GovernorOverland: case DC_LE_TroopColumn:
    case DC_LE_SettlersOverland:
        return 4;
    default:
        return -1;
    }
}

int DcTavernNewsEntry()
{
    if (!IsDcEnabled(DC_TavernNews)) {
        return -1;
    }
    for (int i = g_logEventCount - 1, n = DC_NEWS_WINDOW; i >= 0 && n != 0; i--, n--) {
        if (IsTavernNews(g_eventLog[i].type)) {
            return i;
        }
    }
    return -1;
}

static unsigned char s_told[DC_TOLD_BITS / 8];  // told entries by log index (not saved: one may repeat after a load)
static int s_toldCount;

bool DcBarmaidNews()
{
    if (g_logEventCount < s_toldCount) {
        memset(s_told, 0, sizeof(s_told));  // a shorter log: another game was loaded
    }
    s_toldCount = g_logEventCount;
    int best = -1;
    int bestRank = 0x100;
    for (int i = g_logEventCount - 1, n = DC_NEWS_WINDOW; i >= 0 && n != 0; i--, n--) {
        int rank = BarmaidRank(g_eventLog[i].type);
        int bit = i & (DC_TOLD_BITS - 1);
        if (rank < 0 || (s_told[bit >> 3] & (1 << (bit & 7))) || rank >= bestRank) {
            continue;  // newest first, so a tie keeps the newer one
        }
        best = i;
        bestRank = rank;
    }
    if (best == -1) {
        return false;
    }
    int bit = best & (DC_TOLD_BITS - 1);
    s_told[bit >> 3] |= (unsigned char)(1 << (bit & 7));
    g_textFormatter.SetText("'Have you heard - ");
    DescribeLogEvent(best);
    g_textFormatter.AppendText("?' the barmaid whispers.\n");
    return true;
}
#endif
