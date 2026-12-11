#include "dc/DcVillains.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/TextFormat.h"
#include "game/GameTypes.h"

#ifdef PIRATES_DC

// 2004: EVIL_POOL. The first five keep their order: Raymondo-slot villains spawned before 2026-11-23c are % 5.
static const DcVillain s_evilPool[] = {
    {"Baron Raymondo", "Spaniard", 3, NAT_Spanish, ST_WarGalleon, "war galleon"},
    {"Count Ortega", "Spaniard", 1, NAT_Spanish, ST_WarGalleon, "war galleon"},
    {"Lord Blackmoore", "Englishman", 2, NAT_English, ST_LargeFrigate, "large frigate"},
    {"Vicomte de Sabran", "Frenchman", 6, NAT_French, ST_BrigOfWar, "brig of war"},
    {"Admiral van Hoorn", "Dutchman", 5, NAT_Dutch, ST_LargeFrigate, "large frigate"},
    {"Don Esteban de Alcazar", "Spaniard", 7, NAT_Spanish, ST_FlagGalleon, "flag galleon"},
    {"Conde de Villafranca", "Spaniard", 8, NAT_Spanish, ST_WarGalleon, "war galleon"},
    {"Sir Reginald Ashcombe", "Englishman", 9, NAT_English, ST_ShipOfTheLine, "ship of the line"},
    {"Lord Harrow", "Englishman", 10, NAT_English, ST_LargeFrigate, "large frigate"},
    {"Comte de Montrevel", "Frenchman", 11, NAT_French, ST_LargeFrigate, "large frigate"},
    {"Chevalier de Rocheblanc", "Frenchman", 12, NAT_French, ST_BrigOfWar, "brig of war"},
    {"Heer Pieter Vos", "Dutchman", 13, NAT_Dutch, ST_LargeFrigate, "large frigate"},
    {"Jonkheer van der Meulen", "Dutchman", 14, NAT_Dutch, ST_BrigOfWar, "brig of war"},
};
// 2004: MZ_POOL. s15-s21 are recoloured s04s.
static const DcVillain s_kidnapperPool[] = {
    {"Colonel Mendoza", "Spaniard", 4, NAT_Spanish, ST_FastGalleon, "fast galleon"},
    {"Coronel Ruiz de Castro", "Spaniard", 15, NAT_Spanish, ST_FastGalleon, "fast galleon"},
    {"Major Thaddeus Crane", "Englishman", 16, NAT_English, ST_Frigate, "frigate"},
    {"Colonel Edmund Grimsby", "Englishman", 17, NAT_English, ST_Brig, "brig"},
    {"Capitaine Lucien Marchand", "Frenchman", 18, NAT_French, ST_Frigate, "frigate"},
    {"Colonel de Ravignac", "Frenchman", 19, NAT_French, ST_Brig, "brig"},
    {"Kapitein Joost Brandt", "Dutchman", 20, NAT_Dutch, ST_Frigate, "frigate"},
    {"Kolonel Maarten Dekker", "Dutchman", 21, NAT_Dutch, ST_Brig, "brig"},
};
static const int s_evilCount = sizeof(s_evilPool) / sizeof(s_evilPool[0]);
static const int s_kidnapperCount = sizeof(s_kidnapperPool) / sizeof(s_kidnapperPool[0]);
// The pool size of the formula used before identities were stored (2026-11-23c).
static const int s_evilOldCount = 5;
// The first random settlement: its position (saved) seeds the Raymondo-slot pick.
static const int s_villainSeedCity = 48;
static const int s_mapPieces = 4;

// The two slots, as g_evilNames: [0] the kidnapper (V_Mendoza), [1] Raymondo's (V_Raymondo).
enum { SLOT_KIDNAPPER = 0, SLOT_RAYMONDO = 1, SLOT_COUNT = 2 };
static int s_live[SLOT_COUNT];
static NameRecord s_originalNames[SLOT_COUNT];  // g_evilNames as loaded
static bool s_haveOriginals;
static NameRecord s_evilNames[s_evilCount];
static NameRecord s_kidnapperNames[s_kidnapperCount];

static void EnsureNames()
{
    if (s_haveOriginals) {
        return;
    }
    s_haveOriginals = true;
    for (int slot = 0; slot < SLOT_COUNT; ++slot) {
        s_originalNames[slot] = g_evilNames[slot];
    }
    for (int i = 0; i < s_evilCount; ++i) {
        s_evilNames[i].gender = g_evilNames[SLOT_RAYMONDO].gender;
        s_evilNames[i].plural = g_evilNames[SLOT_RAYMONDO].plural;
        s_evilNames[i].text = s_evilPool[i].name;
    }
    for (int i = 0; i < s_kidnapperCount; ++i) {
        s_kidnapperNames[i].gender = g_evilNames[SLOT_KIDNAPPER].gender;
        s_kidnapperNames[i].plural = g_evilNames[SLOT_KIDNAPPER].plural;
        s_kidnapperNames[i].text = s_kidnapperPool[i].name;
    }
}

// Pool index 0 is the vanilla villain: his name as loaded.
static const NameRecord& PoolName(int slot, int index)
{
    EnsureNames();
    if (index == 0) {
        return s_originalNames[slot];
    }
    return slot == SLOT_RAYMONDO ? s_evilNames[index] : s_kidnapperNames[index];
}

static void SetEvilName(int slot, const NameRecord& name)
{
    const char* now = g_evilNames[slot].text.m_chars;
    if (now == NULL || strcmp(now, name.text.m_chars) != 0) {
        g_evilNames[slot].text = name.text.m_chars;
    }
}

// @EVILNAME follows the villains in focus.
static void ApplyNames()
{
    for (int slot = 0; slot < SLOT_COUNT; ++slot) {
        SetEvilName(slot, PoolName(slot, s_live[slot]));
    }
}

static int SlotOfVillain(int villain)
{
    if (villain == V_Raymondo) {
        return SLOT_RAYMONDO;
    }
    if (villain == V_Mendoza) {
        return SLOT_KIDNAPPER;
    }
    return -1;
}

// The slot of a living villain's mission, -1 for any other mission.
static int SlotOfMission(int missionIndex)
{
    if (missionIndex <= 0 || missionIndex >= MISSION_COUNT) {
        return -1;
    }
    const Mission& m = g_missions[missionIndex];
    if (m.basicType != BMT_VillainRoaming) {
        return -1;
    }
    if (m.detailedType == MT_DefeatRaymondo) {
        return SLOT_RAYMONDO;
    }
    if (m.detailedType == MT_DefeatMendoza) {
        return SLOT_KIDNAPPER;
    }
    return -1;
}

static int SeedOffset()
{
    return g_cityStats[s_villainSeedCity].xPosLo + g_cityStats[s_villainSeedCity].yPosLo;
}

// The identity stored in a villain's mission. 0 there = spawned without the pools: a Raymondo-slot villain gets the
// formula of 2026-11-23 ((relatives + seed) % 5), a kidnapper is Mendoza.
static int MissionIdentity(int slot, int missionIndex)
{
    int id = g_missions[missionIndex].issuingCity;
    if (slot == SLOT_RAYMONDO) {
        if (id >= 1 && id <= s_evilCount) {
            return id - 1;
        }
        return (int)((unsigned)((g_player.nRelativesFound + SeedOffset()) & 0x7fffffff) % s_evilOldCount);
    }
    if (id >= 1 && id <= s_kidnapperCount) {
        return id - 1;
    }
    return 0;
}

// A new Raymondo-slot villain: (relatives * 4 + map pieces held for the current relative + seed) % N, so that each
// piece brings a different one.
static int NextRaymondoIdentity()
{
    int value = g_player.nRelativesFound * s_mapPieces;
    const MapQuest& relativeMap = g_mapQuests[MQ_LostRelative];
    if (relativeMap.xPosLo > 0 && !(relativeMap.flags & MQF_Found)) {
        for (int piece = 0; piece < s_mapPieces; ++piece) {
            if (!(relativeMap.flags & (MQF_MissingNWCorner << piece))) {
                ++value;
            }
        }
    }
    return (int)((unsigned)((value + SeedOffset()) & 0x7fffffff) % s_evilCount);
}

void DcRefreshVillains()
{
    if (!IsDcEnabled(DC_VillainPools)) {
        if (s_haveOriginals) {
            SetEvilName(SLOT_KIDNAPPER, s_originalNames[SLOT_KIDNAPPER]);
            SetEvilName(SLOT_RAYMONDO, s_originalNames[SLOT_RAYMONDO]);
        }
        return;
    }
    // Raymondo's slot: the living one, else the next.
    int raymondo = -1;
    for (int i = 1; i < MISSION_COUNT; ++i) {
        if (SlotOfMission(i) == SLOT_RAYMONDO) {
            raymondo = MissionIdentity(SLOT_RAYMONDO, i);
            break;
        }
    }
    s_live[SLOT_RAYMONDO] = raymondo >= 0 ? raymondo : NextRaymondoIdentity();
    // The kidnapper nearest the player's ship (the one he can fight); Mendoza when none sails.
    s_live[SLOT_KIDNAPPER] = 0;
    unsigned nearest = 0x7fffffff;
    for (int i = 1; i < MISSION_COUNT; ++i) {
        int ship = g_missions[i].ship;
        if (SlotOfMission(i) != SLOT_KIDNAPPER || ship <= 0 || ship >= SHIP_COUNT) {
            continue;
        }
        unsigned dx = (unsigned)abs(g_ships[ship].xPosHi - g_ships[0].xPosHi);
        unsigned dy = (unsigned)abs(g_ships[ship].yPosHi - g_ships[0].yPosHi);
        unsigned distance = dx / 2 + dy / 2;
        if (distance < nearest) {
            nearest = distance;
            s_live[SLOT_KIDNAPPER] = MissionIdentity(SLOT_KIDNAPPER, i);
        }
    }
    ApplyNames();
}

void DcFocusVillainMission(int missionIndex)
{
    if (!IsDcEnabled(DC_VillainPools)) {
        return;
    }
    int slot = SlotOfMission(missionIndex);
    if (slot < 0) {
        return;
    }
    s_live[slot] = MissionIdentity(slot, missionIndex);
    ApplyNames();
}

void DcFocusVillainShip(int shipIndex)
{
    if (shipIndex <= 0 || shipIndex >= SHIP_COUNT || !(g_ships[shipIndex].flags & SF_HasVillain)) {
        return;
    }
    DcFocusVillainMission(g_ships[shipIndex].missionIndex);
}

void DcPickKidnapper()
{
    if (!IsDcEnabled(DC_VillainPools)) {
        return;
    }
    int pick = rand() % s_kidnapperCount;
    for (int tries = 0; tries < s_kidnapperCount; ++tries) {
        bool sailing = false;
        for (int i = 1; i < MISSION_COUNT; ++i) {
            if (SlotOfMission(i) == SLOT_KIDNAPPER && MissionIdentity(SLOT_KIDNAPPER, i) == pick) {
                sailing = true;
                break;
            }
        }
        if (!sailing) {
            break;
        }
        pick = (pick + 1) % s_kidnapperCount;
    }
    s_live[SLOT_KIDNAPPER] = pick;
    ApplyNames();
}

const DcVillain* DcLiveVillain(int villain)
{
    if (!IsDcEnabled(DC_VillainPools)) {
        return NULL;
    }
    int slot = SlotOfVillain(villain);
    if (slot < 0) {
        return NULL;
    }
    return slot == SLOT_RAYMONDO ? &s_evilPool[s_live[slot]] : &s_kidnapperPool[s_live[slot]];
}

int DcVillainHomeNation(int villain, int vanillaNation)
{
    const DcVillain* live = DcLiveVillain(villain);
    return live != NULL ? live->nation : vanillaNation;
}

int DcVillainShipType(int villain, int vanillaType)
{
    const DcVillain* live = DcLiveVillain(villain);
    return live != NULL ? live->shipType : vanillaType;
}

void DcVillainSpawned(int villain, int missionIndex)
{
    const DcVillain* live = DcLiveVillain(villain);
    if (live == NULL || missionIndex <= 0) {
        return;
    }
    g_missions[missionIndex].issuingCity = s_live[SlotOfVillain(villain)] + 1;
    int ship = g_missions[missionIndex].ship;
    if (ship > 0 && ship < SHIP_COUNT) {
        g_ships[ship].nation = (short)live->nation;  // also when no port of his nation was found
    }
}

int DcFindKidnapperMission(int cityIndex)
{
    for (int i = 1; i < MISSION_COUNT; ++i) {
        if (SlotOfMission(i) == SLOT_KIDNAPPER && g_missions[i].city == cityIndex) {
            return i;
        }
    }
    return -1;
}

void DcVillainDuelModel(int villain, String* name)
{
    if (const DcVillain* live = DcLiveVillain(villain)) {
        name->Format("evil_foreigner_s%02d_", live->skin);
    }
}

void DcVillainSceneModel(int villain, String* fileName)
{
    if (const DcVillain* live = DcLiveVillain(villain)) {
        fileName->Format("evil_foreigner_s%02d.kfm", live->skin);
    }
}

void DcVillainPortrait(int villain, char* path)
{
    if (const DcVillain* live = DcLiveVillain(villain)) {
        sprintf(path, "evilForeigner%02d_128.dds", live->skin);
    }
}

bool DcAppendVillainIntro(int villain)
{
    const DcVillain* live = DcLiveVillain(villain);
    if (live == NULL) {
        return false;
    }
    char line[256];
    if (villain == V_Raymondo) {
        sprintf(line, "The Evil %s: %s, has information which will be of great value to you. ", live->noun, live->name);
    } else {
        char noun[32];
        int i = 0;
        for (; live->noun[i] != '\0' && i < (int)sizeof(noun) - 1; ++i) {
            noun[i] = (char)tolower((unsigned char)live->noun[i]);
        }
        noun[i] = '\0';
        sprintf(line, "My daughter has been kidnapped by the evil %s: %s. ", noun, live->name);
    }
    g_textFormatter.AppendText(line);
    return true;
}

// The ship's name is in g_sTmpShipName (GetShipName).
bool DcAppendVillainTravel(int villain, int city)
{
    const DcVillain* live = DcLiveVillain(villain);
    if (live == NULL) {
        return false;
    }
    char line[256];
    if (villain == V_Raymondo) {
        sprintf(line, "At the moment he is traveling to @CITYNAME on the %s '@SHIPNAME'.\n", live->shipTypeName);
    } else {
        sprintf(line, "He is said to be traveling to @CITYNAME on the %s '@SHIPNAME'.'\n", live->shipTypeName);
    }
    g_textFormatter.AppendText(line, g_cityNames[city], g_sTmpShipName);
    return true;
}

const NameRecord& DcEvilName(int villain, int missionIndex)
{
    int slot = SlotOfVillain(villain);
    if (!IsDcEnabled(DC_VillainPools) || slot < 0 || SlotOfMission(missionIndex) != slot) {
        return g_evilNames[villain - V_Mendoza];
    }
    return PoolName(slot, MissionIdentity(slot, missionIndex));
}

int DcVillainLogId(int missionIndex)
{
    int slot = SlotOfMission(missionIndex);
    if (!IsDcEnabled(DC_VillainPools) || slot < 0) {
        return 0;
    }
    return MissionIdentity(slot, missionIndex) + 1;
}

const NameRecord* DcCapturedVillainName(int missionType, int logId)
{
    if (!IsDcEnabled(DC_VillainPools)) {
        return NULL;
    }
    if (missionType == MT_DefeatRaymondo && logId >= 2 && logId <= s_evilCount) {
        return &PoolName(SLOT_RAYMONDO, logId - 1);
    }
    if (missionType == MT_DefeatMendoza && logId >= 2 && logId <= s_kidnapperCount) {
        return &PoolName(SLOT_KIDNAPPER, logId - 1);
    }
    return NULL;
}

#endif
