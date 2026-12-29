#include "dc/DcVenice.h"

#include "game/GameTypes.h"
#include "game/EventLog.h"
#include "game/Challenge.h"
#include "core/TextFormat.h"
#include "quest/TreasureMaps.h"
#include "quest/DeliveryMissions.h"
#include "game/CityQueries.h"
#include "game/ShipSpawn.h"

#include <stdlib.h>
#include "render/SceneModel.h"
#include "render/ModelParts.h"

#ifdef PIRATES_DC

int DcSceneTableNation(int nation)
{
    if (nation == NAT_Venice && IsDcEnabled(DC_Venice)) {
        return DC_VENICE_SCENES;
    }
    if (nation > NAT_Pirate) {
        return NAT_Pirate;
    }
    return nation < 0 ? 0 : nation;
}

int DcTavernNation(int nation)
{
    if (nation == NAT_Venice && IsDcEnabled(DC_Venice)) {
        return DC_VENICE_SCENES;
    }
    if (nation == NAT_Indian && IsDcEnabled(DC_AllOwners)) {
        return NAT_Pirate;
    }
    return nation;
}

int DcVeniceAsSpain(int nation)
{
    return nation == NAT_Venice && IsDcEnabled(DC_Venice) ? DC_VENICE_SCENES : nation;
}

bool DcVenetianDress(int cityIndex, int* rank, int* nation)
{
    if (!IsDcEnabled(DC_Venice) || cityIndex < 0 || cityIndex >= CITY_COUNT
        || g_cityStats[cityIndex].nation != NAT_Venice) {
        return false;
    }
    int promotion = (unsigned char)g_player.promotions[NAT_Venice];
    *rank = promotion < R_None ? R_None : promotion > R_Duke ? R_Duke : promotion;
    *nation = NAT_Venice;
    return true;
}

int DcMapTownType(int cityIndex)
{
    const CityStats& stats = g_cityStats[cityIndex];
    if (IsDcEnabled(DC_AllOwners) && stats.nation == NAT_Indian && stats.type == CT_IndianVillage
        && cityIndex < MAJOR_CITIES) {
        return CT_SpanishCity;
    }
    return stats.type;
}

const char* DcTownFlagCode(int cityIndex)
{
    const CityStats& stats = g_cityStats[cityIndex];
    if (!IsDcEnabled(DC_Venice) && !IsDcEnabled(DC_AllOwners)) {
        return g_nationCodes[stats.type];
    }
    if (stats.nation == NAT_Indian) {
        return "inp";  // Pak9's flag_inp0-3 (the original's flag_ind3 placeholder would win over Pak9's copy)
    }
    return stats.nation >= 0 && stats.nation < NATION_SLOTS ? g_nationCodes[stats.nation] : g_nationCodes[stats.type];
}

int DcPickEnemy(int nation, int firstDraw)
{
    const eWarPeace* row = &g_warPeace[nation * NATION_SLOTS];
    for (int draw = firstDraw + 1; draw <= 90; draw++) {
        int range = draw < 10 ? 4 : draw < 50 ? 5 : 8;
        int enemy = rand() % range;
        if (row[enemy] == WP_War) {
            return enemy;
        }
    }
    return NAT_Pirate;
}

// The event's nation: 0-7 the crowns (double weight), 8-9 Venice (double), 10 Indians, 11 Jesuits, 12 Pirates.
static int DiplomacyNation(int draw)
{
    if (draw == 12) {
        return NAT_Pirate;
    }
    if (draw < 8) {
        return draw >> 1;
    }
    if (draw < 10) {
        return NAT_Venice;
    }
    return draw - 5;
}

// Wars a nation fights, the Pirates not counted.
static int CountWars(int nation)
{
    // (A plain loop over the row with the Pirates skipped crashed the x64 optimizer: C1001.)
    const eWarPeace* row = &g_warPeace[nation * NATION_SLOTS];
    int wars = (row[0] == WP_War) + (row[1] == WP_War) + (row[2] == WP_War) + (row[3] == WP_War)
               + (row[5] == WP_War) + (row[6] == WP_War) + (row[7] == WP_War);
    return wars;
}

bool DcDiplomacyEvent()
{
    if (!IsDcEnabled(DC_Venice)) {
        return false;
    }
    int a = DiplomacyNation(rand() % 13);
    int b = DiplomacyNation(rand() % 13);
    if (a == b || rand() % 3 != 0) {
        return true;
    }
    int warsA = CountWars(a);
    int warsB = CountWars(b);
    int pair = b << 4 | a;  // the low nibble declares
    eWarPeace& ab = g_warPeace[b + a * NATION_SLOTS];
    eWarPeace& ba = g_warPeace[a + b * NATION_SLOTS];
    if (ab == WP_PeaceTreaty) {
        AddLogEvent(LE_PeaceTreatyCanceled, pair, 0, 0);
        ab = ba = WP_Neutral;
    } else if (ab == WP_Neutral) {
        if (warsA + warsB >= 4) {
            AddLogEvent(LE_PeaceTreatySigned, pair, 0, 0);
            ab = ba = WP_PeaceTreaty;
        } else if (a != NAT_Jesuit || b == NAT_Indian) {
            // The Jesuits only declare war on the Indians; others may declare war on the Jesuits.
            AddLogEvent(LE_WarDeclared, pair, 0, 0);
            ab = ba = WP_War;
        }
#ifdef PIRATES_MODERN
    } else if (ab == WP_War && warsA > 1 && warsB > 1 && !g_bEndlessWars) {
#else
    } else if (ab == WP_War && warsA > 1 && warsB > 1) {
#endif
        AddLogEvent(LE_TruceDeclared, pair, 0, 0);
        ab = ba = WP_Neutral;
    }
    return true;
}

const char* DcEnemyTitle(int nation)
{
    switch (nation) {
    case NAT_Pirate:
        return "the bloodthirsty Pirates";
    case NAT_Indian:
        return "the savage Indians";
    case NAT_Jesuit:
        return "the meddling Jesuits";
    default:
        return "the scheming Venetians";
    }
}

static int s_venetianSettlements;
static unsigned int s_venetianNamesUsed;
static NameRecord s_venetianNames[20];
static const char* const s_venetianNameTexts[20] = {
    "Nuova Venezia", "San Marco", "Murano", "Burano", "Torcello", "Chioggia", "Lido", "Rialto", "Dorsoduro",
    "Giudecca", "Mestre", "Nuova Treviso", "Nuova Padova", "Vicenza", "Nuova Verona", "Zara", "Spalato", "Corfu",
    "Candia", "Ragusa",
};

void DcBeginSettlements()
{
    s_venetianSettlements = 0;
    s_venetianNamesUsed = 0;
}

int DcRandomSettlementNation()
{
    int draw = rand() % 7;
    return draw == 6 ? NAT_Venice : (draw >> 1) + NAT_English;
}

int DcSettlementNation(int nation)
{
    if (nation == NAT_Venice) {
        s_venetianSettlements++;
    } else if (s_venetianSettlements < 3) {
        s_venetianSettlements++;
        nation = NAT_Venice;
    }
    return nation;
}

NameRecord* DcTakeVenetianName(int index)
{
    if (s_venetianNames[0].text.Length() == 0) {
        for (int i = 0; i < 20; i++) {
            s_venetianNames[i].text = s_venetianNameTexts[i];
            s_venetianNames[i].gender = 0;
            s_venetianNames[i].plural = 0;
        }
    }
    if (s_venetianNamesUsed < 0xfffff) {
        while (s_venetianNamesUsed & (1u << index)) {
            index = (index + 1) % 20;
        }
        s_venetianNamesUsed |= 1u << index;
    }
    return &s_venetianNames[index];
}

#include "dc/DcShipNames.inc"

eShipType DcVenetianShipType()
{
    // 2004: patch_venice's ship_type 0x15 (Ocean Barque) -> 27 with the carrack section.
    return IsDcEnabled(DC_Carrack) ? ST_Carrack : ST_OceanBarque;
}

eShipType DcMissionWarship(int nation, eShipType baseType)
{
    // Venice's mission warships draw from the clamped pirate row, whose two largest warships are the Frigate
    // and the Large Frigate; her Galleass (DC_Galleass) stands in for them, so the heaviest ships she fields
    // on a warship delivery, a military payroll or a pirate hunt are her own warship, not a prize-ship type.
    if (nation == NAT_Venice && IsDcEnabled(DC_Galleass)
        && (baseType == ST_Frigate || baseType == ST_LargeFrigate)) {
        return ST_Galleass;
    }
    return baseType;
}

const char* DcShipName(int shipIndex, int nation, int role)
{
    int group;
    if (nation == NAT_Venice && IsDcEnabled(DC_Venice)) {
        group = 0;
    } else if (nation == NAT_Indian && IsDcEnabled(DC_AllOwners)) {
        group = 3;
    } else {
        return NULL;
    }
    group += role < 0 ? 0 : role > 2 ? 2 : role;
    Ship& ship = g_ships[shipIndex];
    if (ship.nameIndex < 0 || ship.nameIndex >= s_dcShipNameCounts[group]) {
        ship.nameIndex = (short)(rand() % s_dcShipNameCounts[group]);
    }
    return s_dcShipNames[group][ship.nameIndex];
}

static int s_leaderLostCityPending = -1;

bool DcLeaderGrants(int cityIndex)
{
    if (!IsDcEnabled(DC_AllOwners) || cityIndex < 0 || cityIndex >= MAJOR_CITIES) {
        return false;
    }
    int nation = g_cityStats[cityIndex].nation;
    if (nation < NAT_Pirate || nation > NAT_Jesuit) {
        return false;
    }
    static const char* const marque[3] = {
        "The Brethren of the Coast welcome you. Sail under our colours and plunder the ships of our enemies!",
        "The council of elders names you a friend of our people. Strike at the ships of our enemies and you will be "
        "honoured!",
        "The Society of Jesus grants you its blessing. Protect our missions from the ships of those who would harm "
        "them!",
    };
    static const char* const promotion[3] = {
        "In recognition of your deeds, the @NATIONALITY captains name you @RANK! ",
        "In recognition of your service to the @NATIONALITY people, the council of elders names you @RANK! ",
        "In recognition of your service to the @NATIONALITY missions, the Father Superior names you @RANK! ",
    };
    short& rankRef = g_player.promotions[nation];
    int rank = (unsigned char)rankRef;
    int favor = g_player.favorWithNations[nation];
    if (rank == R_None) {
        if (favor < 1) {
            return false;
        }
        rankRef = R_LetterOfMarque;
        AddLogEvent(LE_PlayerGotPromoted, nation << 4 | R_LetterOfMarque, 0, 0);
        g_textFormatter.SetText(marque[nation - NAT_Pirate]);
        return true;
    }
    if (rank >= R_Duke) {
        return false;
    }
    City& town = g_cities[cityIndex];
    if (favor - (rank + 1) * (rank + 1) / 2 - rank + town.playerFavor < 0) {
        return false;
    }
    rank++;
    rankRef = (short)rank;
    g_player.promotionCities[nation] = (short)cityIndex;
    town.playerFavor++;
    AddLogEvent(LE_PlayerGotPromoted, nation << 4 | rank, 0, 0);
    g_textFormatter.SetText(promotion[nation - NAT_Pirate], nation, rank);
    g_textFormatter.AppendText("(@RANKBONUS in @NATIONALITY ports)\n", rank, nation);
    if (nation == NAT_Indian && rank >= R_Baron && g_player.nLostCitiesFound < 4
        && ((g_mapQuests[MQ_LostCity].flags & MAP_QUEST_MISSING_PIECES) || g_mapQuests[MQ_LostCity].xPosLo == 0)) {
        s_leaderLostCityPending = cityIndex;
        g_textFormatter.AppendText("\n'Our elders still speak of the lost city of the @LOSTCITY, where our ancestors "
                                   "once lived. Take these markings, they will guide you there.'\n",
                                   (int)g_player.nLostCitiesFound);
    }
    return true;
}

void DcGiveLeaderLostCity(int cityIndex)
{
    if (s_leaderLostCityPending != cityIndex) {
        return;
    }
    s_leaderLostCityPending = -1;
    const CityStats& stats = g_cityStats[cityIndex];
    if (g_mapQuests[MQ_LostCity].xPosLo != 0) {
        GiveMapPiece(MQ_LostCity, stats.xPosLo, stats.yPosLo, -1, 0);
    }
    GiveMapPiece(MQ_LostCity, stats.xPosLo, stats.yPosLo, 1, 0);
}

int DcLeaderErrand(int cityIndex)
{
    if (!IsDcEnabled(DC_AllOwners) || g_cities[cityIndex].escortOrAttackMission != 0) {
        return -1;
    }
    const CityStats& stats = g_cityStats[cityIndex];
    int owner = stats.nation;
    if (owner < NAT_Pirate || owner > NAT_Jesuit || g_player.favorWithNations[owner] < 0) {
        return -1;
    }
    int recipient = -1;
    int target = -1;
    for (int tries = 0; tries < 24; tries++) {
        int nation = rand() & 7;
        if (nation == owner || nation == NAT_Pirate || (nation == NAT_Venice && !IsDcEnabled(DC_Venice))) {
            continue;
        }
        if (owner == NAT_Jesuit && nation != NAT_Indian && g_warPeace[nation + owner * NATION_SLOTS] != WP_War) {
            continue;
        }
        target = GetClosestCity(stats.xPosLo, stats.yPosLo, 1 << nation, 9999,
                                CF_Invisible | CF_NoHarbour | CF_Inland);
        if (target != -1) {
            recipient = nation;
            break;
        }
    }
    if (target == -1) {
        return -1;
    }
    int hunter = DcPickEnemy(owner, 9);
    eShipType type = owner == NAT_Pirate ? ST_Sloop : owner == NAT_Indian ? ST_WarCanoe : ST_MailRunner;
    int mission = SpawnDeliveryMission(cityIndex, target, type, (eNation)hunter, MT_Any);
    if (mission <= 0) {
        return -1;
    }
    g_cities[cityIndex].escortOrAttackMission = mission;
    int ship = g_missions[mission].ship;
    bool peace = g_warPeace[recipient + owner * NATION_SLOTS] == WP_War;
    g_missions[mission].detailedType = peace ? MT_DeliverPeaceProposal : MT_DeliverUltimatum;
    GetShipName(ship);
    static const char* const ultimatum[3] = {
        // (The 2004 patch gave the pirate captains the Indian elders' lines.)
        "The Brethren of the Coast have chosen to send an ultimatum to the @NATIONALITY city of @CITYNAME which will "
        "surely lead to war with @NATION.",
        "The council of elders has chosen to send an ultimatum to the @NATIONALITY city of @CITYNAME which will surely "
        "lead to war with @NATION.",
        "The Father Superior has ordered me to dispatch an ultimatum to the @NATIONALITY city of @CITYNAME which will "
        "surely lead to war with @NATION.",
    };
    static const char* const offer[3] = {
        "The Brethren of the Coast wish to offer peace to the @NATIONALITY city of @CITYNAME.",
        "The council of elders wishes to offer peace to the @NATIONALITY city of @CITYNAME.",
        "The Father Superior has ordered me to dispatch an offer of peace to the @NATIONALITY city of @CITYNAME.",
    };
    g_textFormatter.SetText((peace ? offer : ultimatum)[owner - NAT_Pirate], recipient, g_cityNames[target], recipient);
    if (peace) {
        g_textFormatter.AppendText(" The offer will be carried by the @SHIPTYPE '@SHIPNAME'.", (int)g_ships[ship].type,
                                   g_sTmpShipName);
    } else {
        g_textFormatter.AppendText(" The ultimatum will be carried by the @SHIPTYPE '@SHIPNAME'.",
                                   (int)g_ships[ship].type, g_sTmpShipName);
    }
    g_textFormatter.AppendText(" Please insure that this vessel arrives safely at it's destination.\n");
    g_textFormatter.AppendText(" I will escort it personally.\n I doubt an escort is necessary.\n");
    return ship;
}

void DcLeaderErrandAnswer(int ship, int choice)
{
    if (ship > 0 && choice == 0) {
        g_ships[ship].flags = (eShipFlags)(g_ships[ship].flags | SF_FollowingPlayer);
    }
}

bool DcIsLargeOwnerTown(int cityIndex)
{
    if (!IsDcEnabled(DC_AllOwners) || cityIndex < 0 || cityIndex >= MAJOR_CITIES) {
        return false;
    }
    int nation = g_cityStats[cityIndex].nation;
    return nation >= NAT_Pirate && nation <= NAT_Jesuit && !(g_cityStats[cityIndex].flags & CF_Invisible);
}

int DcTownMusicVariant(int variant, int nation)
{
    if (nation != NAT_Venice || !IsDcEnabled(DC_Venice)) {
        return variant;
    }
    return variant == NAT_Venice + 7 ? 16 : variant == NAT_Venice + 11 ? 17 : 15;
}

void DcLoadTownModels(NiNode* parent)
{
    if (IsDcEnabled(DC_Venice)) {
        // CM_Small, CM_Settlement, CM_Scattered, CM_Port
        g_cityModels[NAT_Venice][CM_Small] = new SceneModel("nav_s_lrg.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0,
                                                            MODEL_WHITE, 0, 0, 0, 0);
        g_cityModels[NAT_Venice][CM_Settlement] = new SceneModel("sp_town_tiny.nif", SMF_BACKGROUND, parent, 0, 0,
                                                                 0, 0, MODEL_WHITE, 0, 0, 0, 0);
        g_cityModels[NAT_Venice][CM_Scattered] = new SceneModel("nav_s_scat.nif", SMF_BACKGROUND, parent, 0, 0, 0,
                                                                0, MODEL_WHITE, 0, 0, 0, 0);
        g_cityModels[NAT_Venice][CM_Port] = g_cityModels[NAT_Venice][CM_Small];
    }
    if (IsDcEnabled(DC_AllOwners)) {
        SceneModel* port = new SceneModel("nav_ind_lrg.nif", SMF_BACKGROUND, parent, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0,
                                          0);
        g_cityModels[NAT_Indian][CM_Small] = port;
        g_cityModels[NAT_Indian][CM_Scattered] = port;
        g_cityModels[NAT_Indian][CM_Port] = port;
        g_cityModels[NAT_Indian][CM_Settlement] = new SceneModel("native_town.nif", SMF_BACKGROUND, parent, 0, 0, 0,
                                                                 0, MODEL_WHITE, 0, 0, 0, 0);
    }
}

SceneModel* DcCreateVenetianGovernor(int cityIndex, const char* texture)
{
    (void)cityIndex;
    SceneModel* governor = new SceneModel("gov_f_govm.kfm", SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE,
                                          0, 0, 0, 0);
    ReplaceTexture(governor->GetRoot(), NULL, "gov_f_1.dds", texture != NULL ? texture : "gov_ven.dds");
    return governor;
}

#endif
