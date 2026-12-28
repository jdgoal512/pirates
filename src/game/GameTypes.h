// The game's data structs and enums, seeded from the IDA database (tools/types/mkheader.py, tools/plan/headers.py).
// Shared by every unit and owned by the lead: a worker that needs a field renamed, retyped or added
// says so in its report.
#pragma once
#include <windows.h>

#include "core/String.h"

struct ShipType;
struct TopPirate;
struct Ship;
struct BattleShip;
struct GamepadInput;
struct GamepadChannel;
struct GamepadInputs;
struct CityStats;
struct City;
struct PlayerData;
struct NameRecord;
struct LogEntry;
struct Mission;
struct DeliveryMission;
struct VillainQuest;
struct CityLocation;
struct MapQuest;
struct LandmarkRecord;
struct LandingParty;
struct DuelOutcome;
struct CargoStock;
struct TopPirateStock;
union ShipStock;
struct CannonBall;

enum eGoodType
{
    GT_Gold = 0,
    GT_Food = 1,
    GT_Luxuries = 2,
    GT_Goods = 3,
    GT_Spice = 4,
    GT_Sugar = 5,
    GT_Cannons = 6,
};

enum {
    SPECIAL_ITEM_COUNT = 17,  // PlayerData::specialItems
    GOOD_TYPE_COUNT = GT_Cannons + 1,
};

enum ePlayerSkill
{
    PS_Fencing = 0,
    PS_Gunnery = 1,
    PS_Navigation = 2,
    PS_Medicine = 3,
    PS_Romance = 4,
};

enum eItemLevel
{
    IL_None = 0,
    IL_Basic = 1,
    IL_Advanced = 2,
};

enum eItemType
{
    IT_Swords = 0,
    IT_Pistols = 1,
    IT_Armor = 2,
    IT_FencingShirt = 3,
    IT_Telescope = 4,
    IT_Rutter = 5,
    IT_Barometer = 6,
    IT_Instrument = 7,
    IT_Disguise = 8,
    IT_Medicine = 9,
    IT_IndianArtifact = 10,
    IT_JesuitArtifact = 11,
    IT_Jewelry = 12,
    IT_DancingShoes = 13,
    IT_StylishHat = 14,
    IT_Lockpicks = 15,
    IT_ShipSignal = 16,
};

enum eSpecialists
{
    SP_None = 0,
    SP_Carpenter = 1,
    SP_Sailmaker = 2,
    SP_Cooper = 4,
    SP_Gunner = 8,
    SP_Surgeon = 16,
    SP_Navigator = 32,
    SP_Quartermaster = 64,
    SP_Cook = 128,
};

enum {
    SPECIALIST_COUNT = 8,  // the eSpecialists bits
};

enum eTopPirateFlags
{
    TPF_PlayerGotTreasure = 1,
    TPF_HasVillainQuest = 2,
    // The duel the player won against the pirate, for the career page's replay: how the pirate went (his ending, 0, 2
    // or 3: duel/DuelIntro's RandomPirateEnding), and the deck's and the sky's time of day.
    TPF_PirateEnding0 = 4,
    TPF_PirateEnding2 = 8,
    TPF_PirateEnding3 = 16,
    TPF_DeckAtNoon = 32,
    TPF_DeckAtSunset = 64,
    TPF_DeckAtNight = 128,
    TPF_None = 0,
};

enum eShipUpgrades
{
    SU_None = 0,
    SU_CopperPlating = 1,
    SU_CottonSails = 2,
    SU_TripleHammocks = 4,
    SU_IronScantlings = 8,
    SU_ChainShot = 16,
    SU_GrapeShot = 32,
    SU_FinePowder = 64,
    SU_BronzeCannon = 128,
    SU_GunUpgrades = SU_ChainShot | SU_GrapeShot | SU_FinePowder | SU_BronzeCannon,  // shot, powder and cannon
    SU_AllUpgrades = SU_CopperPlating | SU_CottonSails | SU_TripleHammocks | SU_IronScantlings | SU_GunUpgrades,
};

enum eFileMode
{
    FM_Read = 1,
    FM_Write = 2,
    FM_ReadWrite = 3,
};

enum eFileFlags
{
    FF_None = 0,
    FF_RandomAccess = 2,
    FF_TriedOnDisk = 4,
};

enum eInputLoggingMode
{
    ILM_Uninitialized = 0,
    ILM_NoLogging = 1,
    ILM_SaveInput = 2,
    ILM_LoadInput = 3,
};

enum eShipType
{
    ST_WarCanoe = 0,  // low-tier ships
    ST_Sloop = 1,
    ST_Brigantine = 2,
    ST_CoastalBarque = 3,
    ST_Fluyt = 4,
    ST_Merchantman = 5,
    ST_Frigate = 6,
    ST_FastGalleon = 7,
    ST_TradeGalleon = 8,
    ST_Pinnace = 9,  // middle-tier ships
    ST_SloopOfWar = 10,
    ST_Brig = 11,
    ST_Barque = 12,
    ST_LargeFluyt = 13,
    ST_LargeMerchantman = 14,
    ST_LargeFrigate = 15,
    ST_WarGalleon = 16,
    ST_RoyalGalleon = 17,
    ST_MailRunner = 18,  // top-tier ships
    ST_RoyalSloop = 19,
    ST_BrigOfWar = 20,
    ST_OceanBarque = 21,
    ST_WestIndiaman = 22,
    ST_EastIndiaman = 23,
    ST_ShipOfTheLine = 24,
    ST_FlagGalleon = 25,
    ST_TreasureGalleon = 26,
#ifdef PIRATES_DC
    ST_Carrack = 27,   // Director's Cut (DC_Carrack): Venice's ship; its own hull (kind 9), tier 1
    ST_Galleass = 28,  // Director's Cut (DC_Galleass): Venice's warship; its own hull (kind 10), tier 2
#endif
    ST_None = -1,  // a free g_ships slot
};

enum eGameFlags
{
    GF_None = 0,
    GF_Paused = 4,
    GF_NoFrameLimit = 8,  // the sneak's frame limiter does not wait; nothing in the game sets it
    // Debug displays (the map cells', the land battle's, the duel's), and the sea battle and the duel run at slower
    // frames (100 and 120 ms). Nothing in the game sets it.
    GF_DebugMode = 32,
    GF_CloseView = 64,
    GF_InLandingParty = 128,
    GF_CrewComplained = 512,
    GF_PassingTime = 1024,  // used, for instance, after dividing plunder or while the character is in prison
    GF_CloseUpCamera = 2048,
    GF_Digging = 4096,
    GF_LostShipBattle = 8192,
    GF_ShortOfCrew = 16384,
    GF_Spyglass = 32768,
    GF_Practice = 65536,
    GF_LostDuel = 131072,
    GF_FailedDance = 262144,
    GF_DefeatedMontalban = 524288,
    GF_InTownScene = 1048576,
    GF_Married = 2097152,
    GF_HalfScale = 268435456,
};

enum eNation
{
    NAT_Spanish = 0,
    NAT_English = 1,
    NAT_French = 2,
    NAT_Dutch = 3,
    NAT_Pirate = 4,
    NAT_Indian = 5,
    NAT_Jesuit = 6,
#ifdef PIRATES_DC
    NAT_Venice = 7,  // Director's Cut: the eighth owner (DC_Venice); the settlements' slot of the per-nation tables
#endif
    NAT_None = -1,
};

enum eCityFlags
{
    CF_None = 0,
    CF_DetailsKnown = 1,
    // A coastal city: ships trade and carry missions to it. The 41 coastal major cities and every generated place
    // have it; the inland major cities do not.
    CF_HasPort = 2,
    CF_SmallTown = 4,
    CF_MarriedDaughter = 8,  // the player married the governor's daughter
    CF_DaughterCameThisVisit = 32,
    CF_TravelerSoldMap = 128,  // the tavern's traveller sold the player a treasure map; the monthly update clears it
    CF_LocationKnown = 256,
    CF_PromotedThisVisit = 512,
    CF_FriendlyToPlayer = 1024,
    CF_SentPirateHunter = 2048,
    CF_HadMonthlyEvent = 4096,
    CF_HasAnnoyingCaptainInTavern = 8192,
    CF_DeclinedMarriage = 16384,  // the player turned down the daughter's hand; she does not come in again
    CF_Inland = 32768,
    // A minor place has done its one thing for the player for now (the pirate haven's raid is out, the mayor has told
    // of a delivery) or has been let down (its relic, seedlings or immigrants lost). The monthly update clears it at
    // random; a Jesuit mission or an Indian village shows as friendly on the map only without it.
    CF_Cooldown = 65536,
    CF_ChangedHands = 131072,  // the city has been taken, by the player or by another nation
    CF_MetDaughter = 262144,
    // The player took the city and put in its governor; cleared when another nation takes it, and when the player
    // is reset.
    CF_PlayerInstalledGovernor = 524288,
    CF_SpecialAbbot = 268435456,  // one random Jesuit mission (MarkRandomMission)
    CF_SpecialStranger = 536870912,  // one random settlement (MarkRandomSettlement)
    CF_NoHarbour = 1073741824,  // set at the world's creation on each major city without CF_HasPort
    CF_Invisible = (-2147483647 - 1),  // a major city that does not exist in the game's era
    // The cities no ship can reach, and the hidden and inland ones.
    CF_Unreachable = CF_Invisible | CF_NoHarbour | CF_Inland,
    CF_HiddenOrInland = CF_Invisible | CF_Inland,
};

enum eCityType
{
    CT_SpanishCity = 0,
    CT_EnglishCity = 1,
    CT_FrenchCity = 2,
    CT_DutchCity = 3,
    CT_PirateHaven = 4,
    CT_IndianVillage = 5,
    CT_JesuitMission = 6,
    CT_Settlement = 7,
};

// A nation's town models (g_cityModels).
enum eCityModel
{
    CM_Small = 0,       // nav_<n>_small: a city with CF_HasPort
    CM_Settlement = 1,
    CM_Scattered = 2,   // one of the buildings around a city
    CM_Port = 3,        // nav_puerto_<n>: a city without CF_HasPort (the inland ones), despite the file's name
    CITY_MODEL_COUNT = 4,
};

enum eLogEntryType
{
    LE_ImmigrantsFlockingToCity = 3,
    LE_MalariaStruckCity = 4,
    LE_NewGovernorOutcome = 5,
    LE_PiratesAttackedCity = 6,
    LE_NationCapturedCity = 7,
    LE_HealthySugarCrop = 8,
    LE_IndiansAttackedCity = 9,
    LE_ReinforcementsArrive = 10,
    LE_GoldDiscoveredInCity = 12,
    LE_BountyOnPlayerInCity = 14,
    LE_PirateHunterFromCity = 15,
    LE_WarDeclared = 16,
    LE_TruceDeclared = 17,
    LE_PeaceTreatySigned = 18,
    LE_PeaceTreatyCanceled = 19,
    LE_NationOfferingPirateAmnesty = 20,
    LE_NationCapturedSettlement = 21,
    LE_PlayerAttackedShip = 32,
    LE_PlayerCapturedShip = 33,
    LE_PlayerSunkShip = 34,
    LE_PlayerVisitedCity = 35,
    LE_PlayerGotPromoted = 36,
    LE_PlayerGotItem = 37,
    LE_PlayerGotSpecialist = 38,
    LE_PlayerCapturedVillain = 39,
    LE_PlayerMetDaughter = 40,
    LE_PlayerDueledSuitor = 41,
    LE_PlayerRescuedDaughter = 42,
    LE_PlayerMarried = 43,
    LE_PlayerFoundTreasure = 44,
    LE_PlayerRescuedRelative = 45,
    LE_PlayerFoundLostCity = 46,
    LE_PlayerCapturedTown = 47,
    LE_PlayerDefeatedTopPirate = 48,
    LE_PlayerMaroonedOrImprisoned = 49,
    LE_PlayerDefeatedEvilCaptain = 50,
    LE_PlayerDefeatedMontalban = 51,
    LE_SpanishTreasureFleetGoingToCity = 64,
    LE_SilverTrainInCity = 65,
    LE_SmugglerGoingToCity = 66,
    LE_TopPirateBasedInCity = 67,
    LE_VillainSeenInCity = 68,
    LE_BountyOfferedForCharacter = 69,
};

enum eBasicMissionType
{
    BMT_Delivery = 10,
    BMT_DeliverTreasure = 12,
    BMT_DeliverMilitaryPayroll = 13,
    BMT_DeliverGrain = 14,
    BMT_DeliverWarship = 15,
    BMT_HuntPerson = 30,
    BMT_VillainRoaming = 40,
    BMT_Invalid = -1,
};

enum eMissionType
{
    MT_DeliverUltimatum = 1,
    MT_DeliverPeaceProposal = 2,
    MT_DeliverImmigrants = 3,
    MT_DeliverMedicineMan = 4,
    MT_DeliverNewGovernor = 5,
    MT_PiratesAttackTown = 6,  // pirate raiders
    MT_NationAttacksTown = 7,  // invasion force
    MT_DeliverSeedlings = 8,
    MT_IndiansAttackTown = 9,  // war canoe
    MT_DeliverTroops = 10,
    MT_DeliverAmnestyProposal = 11,
    MT_DeliverTreasure = 12,
    MT_DeliverMilitaryPayroll = 13,
    MT_DeliverGrain = 14,
    MT_DeliverWarship = 15,
    MT_DeliverHolyRelic = 20,
    MT_NationAttacksIndians = 21,  // bombard indian village
    MT_ApprehendCriminal = 30,
    MT_DefeatRaymondo = 40,
    MT_DefeatMendoza = 41,
    MT_DefeatMontalban = 42,
    MT_Any = -1,
};

enum eMissionStatus
{
    MS_ShipDestroyed = 0,
    MS_ShipArrived = 1,
    MS_ShipLost = 2,
    MS_ShipCaptured = 3,
    MS_Canceled = 99,
    MS_Dismiss = -1,
};

enum eResetPlayer
{
    RST_LoseEverything = 0,
    RST_KeepAllShips = 1,
    RST_KeepFlagship = -1,
};

enum eVillainQuestType
{
    VQ_None = 0,
    VQ_HuntPirate = 6,
    VQ_ApprehendCriminal = 30,
    VQ_HuntRaymondo = 40,
    VQ_HuntMendoza = 41,
    VQ_HuntMontalban = 42,
};

enum eVillain
{
    V_HenryMorgan = 1,
    V_Blackbeard = 2,
    V_CaptainKidd = 3,
    V_JeanLafitte = 4,
    V_StedeBonnet = 5,
    V_LOlonnais = 6,
    V_RocBrasiliano = 7,
    V_BartRoberts = 8,
    V_JackRackham = 9,
    V_Chatterly = 30,
    V_Farthingsworth = 31,
    V_Connery = 32,
    V_Shawshank = 33,
    V_Faulkes = 34,
    V_Mendoza = 40,
    V_Raymondo = 41,
    V_Montalban = 42,
    V_None = -1,
};

// The duel's moves, as text.ini [DUELINGSKILL] names them.
enum eDuelingSkill
{
    DS_Idle = 0,
    DS_HighChop = 1,
    DS_Jump = 2,
    DS_Swing = 3,
    DS_Parry = 4,
    DS_Dodge = 5,
    DS_Duck = 6,
    DS_LowSlash = 7,
    DS_QuickThrust = 8,
    DS_Taunt = 9,
    DS_None = -1,
};

enum eShipFlags
{
    SF_None = 0,
    SF_Escorting = 1,  // the escort of another ship (escortEscorting)
    SF_ColorsAnnounced = 4,
    SF_InView = 8,  // in view of the player (the ship has a model; DrawMapShip); also set on captured ships
    SF_SnapToCourse = 16,
    SF_Fighting = 32,
    SF_Attacker = 64,
    SF_ReturningHome = 128,
    SF_EnteringPort = 256,
    SF_Docked = 512,  // created at its port and not sailed yet
    // Stays in the world however long it is out of view: the player's ships, top pirates, villains, the treasure fleet.
    SF_Persistent = 1024,
    SF_Warship = 2048,
    SF_TreasureFleet = 4096,
    SF_HasVillain = 8192,  // carries Mendoza, Raymondo or Montalban
    SF_HasTopPirate = 16384,
    SF_TippedOff = 32768,
    SF_BeyondSightRange = 65536,  // beyond one and a half times the sight range (DrawMapShip)
    SF_Rumoured = 131072,  // the player has heard of the ship (the tavern's news, a mission's)
    SF_NoCargo = 262144,
    SF_HasSpecialist = 524288,
    SF_Plundered = 1048576,
    SF_FollowingPlayer = 4194304,
    SF_MissionUnseen = 8388608,
    SF_AttackOffered = 16777216,
    SF_DirectCourseBlocked = 33554432,
};

enum eVillainQuestFlags
{
    VQF_None = 0,
    VQF_Active = 1,
    VQF_ShipNameKnown = 2,
    VQF_ShipUpgradeKnown = 4,
    VQF_BaseCityKnown = 8,
    VQF_SpecialMoveKnown = 16,
    VQF_HideoutLocationKnown = 32,
    VQF_LastLocationKnown = 64,
};

enum eMissionPleased
{
    MP_GreatlyAffected = 128,
};

enum eNationMask
{
    NM_Spanish = 1,
    NM_English = 2,
    NM_French = 4,
    NM_Dutch = 8,
    NM_Pirate = 16,
    NM_Indian = 32,
    NM_Jesuit = 64,
#ifdef PIRATES_DC
    NM_Venice = 128,
#endif
    NM_All = -1,
};

enum eShipClass
{
    SC_VerySmall = 0,
    SC_Sloop = 1,
    SC_Brig = 2,
    SC_Barque = 3,
    SC_Fluyt = 4,
    SC_Merchantman = 5,
    SC_Frigate = 6,
    SC_WarGalleon = 7,
    SC_TradeGalleon = 8,
};

enum eRank
{
    R_None = 0,
    R_LetterOfMarque = 1,
    R_Captain = 2,
    R_Major = 3,
    R_Colonel = 4,
    R_Admiral = 5,
    R_Baron = 6,
    R_Count = 7,
    R_Marquis = 8,
    R_Duke = 9,
};

enum eCity
{
    C_Antigua = 0,
    C_Barbados = 1,
    C_Campeche = 2,
    C_Caracas = 3,
    C_Cartagen = 4,
    C_Coro = 5,
    C_Cumana = 6,
    C_Curacao = 7,
    C_Eleuthera = 8,
    C_FloridaKeys = 9,
    C_Gibraltar = 10,
    C_GranGranada = 11,
    C_GrandBahama = 12,
    C_Guadeloupe = 13,
    C_Havana = 14,
    C_Leogane = 15,
    C_Maracaibo = 16,
    C_Margarita = 17,
    C_Martinique = 18,
    C_Montserrat = 19,
    C_Nevis = 20,
    C_Nassau = 21,
    C_NombreDeDios = 22,
    C_Panama = 23,
    C_PetitGoave = 24,
    C_PortDePaix = 25,
    C_PortRoyale = 26,
    C_PuertoBello = 27,
    C_PuertoCabello = 28,
    C_PuertoPrincipe = 29,
    C_RioDeLaHacha = 30,
    C_SanJuan = 31,
    C_SantaCatalina = 32,
    C_SantoDomingo = 33,
    C_Santiago = 34,
    C_SantaMarta = 35,
    C_StAugustine = 36,
    C_StEustatius = 37,
    C_StKitts = 38,
    C_StMartin = 39,
    C_Tortuga = 40,
    C_Trinidad = 41,
    C_VeraCruz = 42,
    C_VillaHermosa = 43,
    C_FloridaChannel = 44,  // CityNames' "Florida Chan."; the land battle at Montalban's hideout is fought as this place
    C_Europe1 = 45,
    C_Europe2 = 46,
};

enum {
    // The world map, in cells (lo units). Map tables are indexed x * MAP_HEIGHT + y.
    MAP_WIDTH = 462,
    MAP_HEIGHT = 293,
    MAP_CELL_COUNT = MAP_WIDTH * MAP_HEIGHT,
    // Positions come in three units: lo (a map cell), med and hi.
    MED_PER_LO = 1000,
    HI_PER_MED = 1000,
    HI_PER_LO = HI_PER_MED * MED_PER_LO,

    SHIP_COUNT = 256,                           // g_ships; slots below FLEET_SIZE are the player's fleet
    FLEET_SIZE = 8,                             // the player's ships are g_ships[0 .. FLEET_SIZE - 1], the flagship first
    SHIP_TYPE_COUNT = ST_TreasureGalleon + 1,
    SHIP_KINDS = ST_Pinnace - ST_WarCanoe,      // eShipType % SHIP_KINDS is the hull, the same in each tier
    SHIP_TIERS = SHIP_TYPE_COUNT / SHIP_KINDS,  // eShipType / SHIP_KINDS
    CITY_COUNT = 128,
    MAJOR_CITY_COUNT = 44,                      // the cities with fixed data; the rest are placed per game
#ifdef PIRATES_DC
    DC_MAJOR_CITY_SLOTS = 45,                   // Director's Cut: room for Bermuda (slot 44) in the per-major tables
    DC_BERMUDA = 44,
    // Director's Cut: room for the Carrack (type 27) and the Galleass (type 28) in the tables by ship type (not
    // saved), and for their hull kinds 9 and 10 (own model and speed row) in the tables by hull kind they do not
    // share with the treasure galleon.
    DC_SHIP_TYPE_SLOTS = ST_Galleass + 1,
    DC_CARRACK_KIND = SHIP_KINDS,
    DC_GALLEASS_KIND = SHIP_KINDS + 1,
    DC_SHIP_KIND_SLOTS = DC_GALLEASS_KIND + 1,
#endif
    FIXED_PLACE_COUNT = C_Europe2 + 1,          // eCity's places: the major cities and the three special ones
    NATION_SLOTS = 8,                           // per-nation tables: eNation's seven and the settlements'
    MISSION_COUNT = 64,
    DELIVERY_MISSION_COUNT = 16,
    VILLAIN_QUEST_COUNT = 32,
    EVENT_LOG_CAPACITY = 1000,                  // g_eventLog keeps the last ones; once it is full the oldest is dropped
    OLD_EVENT_LOG_SIZE = 256,
    BATTLE_SHIP_COUNT = 8,
    CANNONBALLS_PER_SHIP = 24,                  // g_cannonBalls: battle ship index * CANNONBALLS_PER_SHIP + ball
    CANNON_BALL_COUNT = BATTLE_SHIP_COUNT * CANNONBALLS_PER_SHIP,

    TICKS_PER_MONTH = 6000,
    TICKS_PER_YEAR = 12 * TICKS_PER_MONTH,
};

#ifdef PIRATES_DC
#define MAJOR_CITY_SLOTS DC_MAJOR_CITY_SLOTS
#else
#define MAJOR_CITY_SLOTS MAJOR_CITY_COUNT
#endif
#ifdef PIRATES_DC
// The major towns in this world: 45 with Bermuda (DC_Bermuda, in a career begun with it), else MAJOR_CITY_COUNT.
int DcMajorCityCount();
#define MAJOR_CITIES DcMajorCityCount()
#else
#define MAJOR_CITIES MAJOR_CITY_COUNT
#endif

enum eDifficulty
{
    DIF_Apprentice = 0,
    DIF_Journeyman = 1,
    DIF_Adventurer = 2,
    DIF_Rogue = 3,
    DIF_Swashbuckler = 4,
};

enum eHintFlags
{
    HF_None = 0,
    HF_CapturedShip = 1,
    HF_WonDuel = 2,
    HF_GaveSpanishPromotionHint = 4096,
    HF_GaveEnglishPromotionHint = 8192,
    HF_GaveFrenchPromotionHint = 16384,
    HF_GaveDutchPromotionHint = 32768,
    HF_GaveKeypadHint = 65536,
    HF_GaveFameHint = 131072,
};

enum eMapQuestFlag
{
    MQF_None = 0,
    MQF_HideNearestCity = 1,
    MQF_HideOddFeatures = 2,
    MQF_HideSearchHint = 4,
    MQF_HideEvenFeatures = 8,
    MQF_HideAllFeatures = 16,
    MQF_MissingNWCorner = 256,
    MQF_MissingNECorner = 512,
    MQF_MissingSECorner = 1024,
    MQF_MissingSWCorner = 2048,
    MQF_Found = (-2147483647 - 1),
    // A map quest with any of these still has pieces to find.
    MQF_MissingPieces = MQF_MissingNWCorner | MQF_MissingNECorner | MQF_MissingSECorner | MQF_MissingSWCorner,
};

// g_questIcons: the HUD's quest and villain icons.
enum eQuestIcon
{
    QI_FirstRelative = 0,    // sister, uncle, aunt, father
    QI_FirstTopPirate = 4,   // by top-pirate index (the player first): + eVillain for the pirates
    QI_FirstCriminal = 13,   // + the mission's reward / 1000: degenerate .. evil foreigner
    QI_LostCity = 20,
    QI_MontalbansHideout = 21,
    QI_PirateCaptain = 22,
    QI_TreasureMap = 23,
    QI_FirstEvilSpaniard = 24,  // + eVillain - V_Mendoza
    QUEST_ICON_COUNT = 27,
};

enum eMapQuestType
{
    MQ_BuriedTreasure = 0,
    MQ_LostRelative = 1,
    MQ_LostCity = 2,
    MQ_MontalbansHideout = 3,
};

enum eMonth
{
    MON_January = 0,
    MON_February = 1,
    MON_March = 2,
    MON_April = 3,
    MON_May = 4,
    MON_June = 5,
    MON_July = 6,
    MON_August = 7,
    MON_September = 8,
    MON_October = 9,
    MON_November = 10,
    MON_December = 11,
};

enum eRomanceProgress
{
    RP_None = 0,
    RP_DancedWell = 1,
    RP_GaveJewelry = 2,
    RP_WonDuel = 3,
    RP_DancedWellAgain = 4,
    RP_Kidnapped = 5,
    RP_Rescued = 6,
    RP_GotRescueReward = 7,
    RP_Married = 8,
};

enum eWarPeace
{
    WP_Neutral = 0,
    WP_War = 1,
    WP_PeaceTreaty = -1,
};

enum eDanceScore
{
    DANCE_PASS_SCORE = 50,
};

enum eBeauty
{
    DB_Plain = 0,
    DB_Attractive = 1,
    DB_Beautiful = 2,
};

enum eTavernPeople
{
    TP_Bartender = 1,
    TP_Barmaid = 2,
    TP_MysteriousTraveler = 8,
};

enum eDuelOutcome
{
    DO_Won = 1,
    DO_Lost = -1,
};

enum ePlayerGameFlags
{
    PGF_None = 0,
    PGF_FullSails = 1,
    PGF_PlayerHasDancedBefore = 2,
};

enum eCareer
{
    CAR_NothingSpecial = 0,  // used by traders and other ships that just go to a destination
    CAR_PirateHunter = 1,
    CAR_Privateer = 2,
    CAR_Raider = 3,
    CAR_Smuggler = 4,
    CAR_Escort = 6,
};

enum eCityRank
{
    CL_Capital = 0,
    CL_Town = 1,
    CL_Port = 2,
    CL_Colony = 3,
    CL_TradingPost = 4,
    CL_Stronghold = 5,
    CL_Village = 6,
    CL_Outpost = 7,
};

enum eShipBattleOutcome
{
    SBO_PlayerShipSunk = 0,
    SBO_MaroonedOrImprisoned = 1,
    SBO_SunkShip = 2,
    SBO_PlayerCapturedShip = 3,
    SBO_EnemySurrendered = 4,
    SBO_Draw = 5,
    SBO_PlayerWentAshore = 6,  // nothing in the game sets it; the battle's end handles it
    SBO_Undecided = -1,
};

enum eMapFeature
{
    MFE_None = 0,
    MFE_Shipwreck = 2,
    MFE_City = 12,
    MFE_NamedLandmark = 16,
    MFE_TreasureX = 17,
    MFE_TreasureTemple = 18,
    MFE_IncaTemple = 19,
    MFE_DesertedCabin1 = 20,
    MFE_DesertedCabin2 = 21,
    MFE_Geyser = 22,
    MFE_DeadTrees = 23,  // numTrees = y%3 + 1
    MFE_ArchRock = 24,
    MFE_PalmTrees = 25,  // numTrees = y%3 + 1
    MFE_StoneHead = 26,
    MFE_TotemPole = 27,
    MFE_Uncharted = -1,  // a quest's site (quest/MapFeatures places them)
};

enum eMapFlags
{
    MF_None = 0,
    MF_HasCity = 1,
    MF_Reef = 2,  // a reef is drawn in this cell (DrawMapCellFeatures); the ships' route search avoids it
};

enum eBattleShipFlags
{
    BSF_None = 0,
    BSF_FullSails = 1,
    BSF_InBattle = 2,  // cleared when the ship has sunk
    BSF_Astern = 4,    // drifting downwind (speed below 0); MoveBattleShip sets it each frame
    BSF_Sinking = 8,   // the sinking animation has started
};

// Flags enums combine without casts. The operators work on the enum's bits as unsigned int. They are not constant
// expressions (C++03): a combination a constant needs is an enumerator of its enum (CF_Unreachable). Write
// x = x | F and x = x & ~F: with cl 13.10 the compound operators compile differently from the original's code.
#define DEFINE_FLAG_OPERATORS(E) \
    __forceinline E operator|(E a, E b) { return (E)((unsigned int)a | (unsigned int)b); } \
    __forceinline E operator&(E a, E b) { return (E)((unsigned int)a & (unsigned int)b); } \
    __forceinline E operator^(E a, E b) { return (E)((unsigned int)a ^ (unsigned int)b); } \
    __forceinline E operator~(E a) { return (E)~(unsigned int)a; } \
    __forceinline E& operator|=(E& a, E b) { a = (E)((unsigned int)a | (unsigned int)b); return a; } \
    __forceinline E& operator&=(E& a, E b) { a = (E)((unsigned int)a & (unsigned int)b); return a; } \
    __forceinline E& operator^=(E& a, E b) { a = (E)((unsigned int)a ^ (unsigned int)b); return a; }
DEFINE_FLAG_OPERATORS(eGameFlags)
DEFINE_FLAG_OPERATORS(ePlayerGameFlags)
DEFINE_FLAG_OPERATORS(eShipFlags)
DEFINE_FLAG_OPERATORS(eCityFlags)
DEFINE_FLAG_OPERATORS(eTopPirateFlags)
DEFINE_FLAG_OPERATORS(eShipUpgrades)
DEFINE_FLAG_OPERATORS(eSpecialists)
DEFINE_FLAG_OPERATORS(eVillainQuestFlags)
DEFINE_FLAG_OPERATORS(eMapQuestFlag)
DEFINE_FLAG_OPERATORS(eHintFlags)
DEFINE_FLAG_OPERATORS(eNationMask)
DEFINE_FLAG_OPERATORS(eBattleShipFlags)
DEFINE_FLAG_OPERATORS(eMapFlags)
DEFINE_FLAG_OPERATORS(eFileFlags)

// ShipType::type: what a hull is built for (from g_shipTypes' data).
enum eShipRole
{
    SR_Merchant = 0,
    SR_Warship = 1,
    SR_Sloop = 2,  // the sloop alone
};

struct ShipType
{
    int size;  // price is n*75, upgrade cost is (n+1)*100, and min. crew is n*2
    int handling;  // divides the turn rate (up to 1/6) and so acts as a turn radius. also affects acceleration. and speed in some ways
    int type;  // eShipRole (int: g_shipTypes' generated initialiser gives numbers)
    int maxCrew;
    int maxCannons;
    int maxCargo;
    char fullModel;
    int collisionExtentX;  // the hull's collision box (battle): half extents and centre
    int collisionExtentY;
    int collisionExtentZ;
    int collisionCentreX;
    int collisionCentreY;
    int collisionCentreZ;
    int unused34;  // always 64
    int unused38;  // always 64
    int unused3C;  // always 64
    int unused40;  // always 64
};
typedef char _check_size_ShipType[sizeof(ShipType) == 68 ? 1 : -1];

enum {
    TOP_PIRATE_COUNT = 10,  // g_topPirates; [1] .. [9] are the rival pirates
};

struct TopPirate
{
    int goldPlundered;
    enum eTopPirateFlags flags;
    short villainQuestIndex;
    short baseCity;
    short shipType;
    short shipIndex;
    short ordinal;
    short shipsCaptured;
    short citiesRansacked;
    short promotionsEarned;
    short treasuresFound;
    short uniqueItems;
};
typedef char _check_size_TopPirate[sizeof(TopPirate) == 28 ? 1 : -1];

// By eGoodType (cannon are Ship::cannon).
struct CargoStock
{
    short gold;
    short food;
    short luxuries;
    short goods;
    short spice;
    short sugar;
};
typedef char _check_size_CargoStock[sizeof(CargoStock) == 12 ? 1 : -1];

struct TopPirateStock
{
    short gold;
    short food;
    short luxuries;
    short goods;
    short topPirateOwner;  // the top pirate (g_topPirates) whose ship it is, where others carry spice
    short unusedA;
};
typedef char _check_size_TopPirateStock[sizeof(TopPirateStock) == 12 ? 1 : -1];

union ShipStock
{
    CargoStock normal;
    TopPirateStock topPirate;
};
typedef char _check_size_ShipStock[sizeof(ShipStock) == 12 ? 1 : -1];

struct Ship
{
    short type;
    short career;  // enum eCareer
    short nation;
    short missionIndex;  // the mission the ship is carrying out (if positive?)
    short targetShip;
    int xPosHi;
    int yPosHi;
    int heading;
    int speed;
    int turnRate;  // large number. zero (or nearly zero) when not turning. negative when turning to port and positive to starboard. used to alter heading?
    short sailDamage;  // normally 0-100
    short hullDamage;  // normally 0-100, but sometimes set to ~1000 (probably to ensure destruction or prevent destruction animation)
    short rudder;  // -2 to 2? something to do with ship turning/movement? set based on the input device (joystick/gamepad only?) or auto-turning (targetHeading)
    short crewCount;
    short cannon;
    short maneuverability;  // 0-4. affects turn rate. 0 is none, 1 is about half, and 4 is full. used to handicap traders, representing inexperience
    short upgrades;  // enum eShipUpgrades
    short nameIndex;  // for non-player ships. player ship names are in g_playerShipNames
    ShipStock stock;
    unsigned char stockCannons[2];
    short startingCity;
    short destinationCity;
    int targetHeading;  // the ship will automatically turn towards this heading if substantially different from current heading
    int createdTime;  // the time (in game ticks) when the ship was created. reset in some circumstances, though... (when a villain heads back out to sea after stopping at a port?)
    short hailFrame;  // determines which description to show (e.g. "we're bound for <city>" or "stay away!")
    short sailTrimTimeMs;  // the time of the ship's sailing animation (DrawMapShip)
    // The fade (DrawMapShip): -100 invisible and fading in, 0 shown, 100 invisible and fading out; a trader near its
    // port counts it up from the frame time and is removed at 100 (MoveShip).
    short fade;
    short watchedShip;  // the ship the AI last chose to watch (the nearest, or the player)
    short nearestCity;  // the nearest city
    enum eShipFlags flags;  // SF_Fighting: in a fight; SF_Attacker: started it
    short waitTicks;  // changes very rapidly. often counts downwards. initialized to a semi-random number. if zero, the ship won't "think"
    short broadsideTimer;  // the broadside countdown of a ship in a fight
    short opponent;  // the opponent in a fight (-1 for a city being raided)
    short escortEscorting;  // index of escort if positive, index of escorted ship if negative
    short screenX;  // with screenY: the two values WorldToScreenAround gives for the ship's position (DrawMapShip)
    short screenY;
    // The route ChooseSailingDirection planned: [0] the destination it was planned for, [1..7] the cells after the
    // next one and the direction (eDirection) into each; pathX 0 ends it, pathDirection -1.
    short pathX[8];
    short pathY[8];
    short pathDirection[8];
    char reserved98[964];  // no instruction addresses it; kept: g_ships is saved whole
};
typedef char _check_size_Ship[sizeof(Ship) == 1116 ? 1 : -1];

struct BattleShip
{
    int type;
    int xPos;
    int yPos;
    int heading;
    int speed;  // knots * 100; below 0 the ship drifts downwind
    int turnRate;  // half of it is added to the heading each frame; eases towards the rate the helm asks for
    int cannons;
    int crewCount;
    int maneuverability;
    int shipIndex;
    int hullDamage;  // 0-100 (%)
    int sailDamage;  // 0-100 (%)
    int helm;           // -2..2: the turn asked for, from the input or the ship AI (doubled while it avoids land)
    int helmShown;      // the helm as the hull's animation 12 shows it, 16 times finer; one step towards helm a frame
    int steerHeading;   // a heading the helm is put over for until it is reached (the player's click, a ship turning
                        // away from a reef); 0 for none
    int reloadTimeLeft;  // starts equal to 'reloadTime' and counts down. at zero, all cannons are loaded
    int reloadTime;  // the time needed to reload all guns
    int cannonsLoaded;
    int selectedShotType;
    int shotsRemainingInSalvo;
    short burnFrames;       // frames the ship has burnt
    // The player's: frames until a sail change is done (nonzero turns the sail keypad buttons off). The enemy's: the
    // sail spread in percent, a step a frame towards 100 under full sails and 50 under battle sails.
    short sailChangeLeft;
    short sailChangeLength; // the change's length
    short wreckTimeMs;      // time into the hull's animation 1 (wrecked)
    short sinkTimeMs;       // time into the hull's animation 2 (sinking)
    short unused5A;
    short unused5C;
    enum eNation nation;
    enum eBattleShipFlags flags;
    enum eShipUpgrades upgrades;
#ifdef PIRATES_MODERN
    double sailTrimTimeMs;  // time into the hull's animation 0 (the sails' trim), exact
#else
    int sailTrimTimeMs;     // time into the hull's animation 0 (the sails' trim)
#endif
    int wakeX[90];          // the wake history: WAKE_LENGTH samples, newest first
    int wakeY[90];
    int wakeHeading[90];
};
// The original's layout; the modern build's trim time is a double (whole ms held the sails' pose above 1000 frames a
// second; a battle is never saved).
#ifndef PIRATES_MODERN
typedef char _check_size_BattleShip[sizeof(BattleShip) == 1192 ? 1 : -1];
#endif

struct GamepadChannel
{
    float value;
    int pressTimeMs;
    int releaseTimeMs;
    int nextRepeatMs;
};
typedef char _check_size_GamepadChannel[sizeof(GamepadChannel) == 16 ? 1 : -1];

struct GamepadInput
{
    GamepadChannel channels[20];
};
typedef char _check_size_GamepadInput[sizeof(GamepadInput) == 320 ? 1 : -1];

struct GamepadInputs
{
    GamepadInput pads[5];
};
typedef char _check_size_GamepadInputs[sizeof(GamepadInputs) == 1600 ? 1 : -1];

struct CityStats
{
    int xPosLo;
    int yPosLo;
    enum eCityFlags flags;
    char nation;
#ifdef PIRATES_MODERN
    // Wider than the original's byte, which wrapped at 256 levels (51,200 people) back to almost none. Saves keep
    // the original's layout: game/SaveGame.cpp writes the byte saturated and the full level in its extension.
    unsigned short populationLevel;
#else
    unsigned char populationLevel;  // each level represents 200 people (MOVZX where it is divided)
#endif
    char garrisonLevel;  // each level represents 20 soldiers
    char unused0F;
    int treasure;  // quartered when the city is sacked (except for french cities)
    int wealthLevel;  // 0-199. < 60 economy "stinks", < 50 "times are tough", < 100 "jobs are scarce", < 150 "mostly content", >= 150 "booming economy"
    enum eCityType type;
    int eras;
};
#ifndef PIRATES_MODERN
typedef char _check_size_CityStats[sizeof(CityStats) == 32 ? 1 : -1];

#endif
// The highest population and garrison levels the original's fields hold.
enum {
    CITY_BYTE_POPULATION_MAX = 255,
    CITY_BYTE_GARRISON_MAX = 127,
};

struct City
{
    // The career screen tests bit 8 for "(Married)". Nothing in the game sets it (only the reset's zeroing and a load
    // write it): the marriage sets CityStats' CF_MarriedDaughter instead.
    char romanceFlags;
    int daughterBeauty;  // 0=plain, 1=attractive, 2=beautiful
    short romanceProgress;  // enum eRomanceProgress
    short totalDanceScore;
    short playerFavor;  // how much the city likes the player. more stable than anger
    short angerAtPlayer;  // increased by aggressive actions against the city (or its ships). decreased monthly. fairly high range (can probably be thousands)
    short sophistication;  // 0-199? low sophistication means farmers or landowners. medium means colonists or citizens. high means craftsmen and merchants
    short pirateHunterShip;  // index of the most recent ship with a mission from the city. used for pirate hunters (exclusively???)
    int escortOrAttackMission;  // index of escort mission from the city, or pirate/indian attack mission from the city
    int unusedMission;  // not sure if this is used...
    int criminalMission;  // mission index (not quest index) for a villain quest relating to a criminal hiding in the city
    int playerEstate;  // acres = estate * 50
    int baseShopGold;  // only 1/3rd is available for trade with the player on a given visit
    int shopGoods[7];  // there's an element for gold but it's unused
    short goodPrices[7];  // the element for gold is set to 1
    short baseRecruitableMen;  // the number of men available to recruit. may be modified by player rank and whatnot
    // The ground height under each place of the town's 5 x 5 grid of buildings (DrawMapCells), column by column; -1
    // not measured yet (InitializeGameData). A settlement's flag is drawn at the height in [0].
    short townHeights[25];
    short shipLaunchDirection;  // eDirection (0-7)
    int fortXPosMed;
    int fortYPosMed;
    int unused90;
};
typedef char _check_size_City[sizeof(City) == 148 ? 1 : -1];

struct PlayerData
{
    char reserved00[3];  // no instruction addresses it; kept: g_player is saved whole
    char aging;  // used to select player head skin
    short morale;  // morale of the crew
    short weariness;  // increases gradually (usually 1 per month at sea) in most cases. the square is used to divide happiness, causing dissatisfaction to overtake income
    short favorWithNations[8];  // indexed by nation. can be negative to indicate disfavor. one positive point will get you 50 acres of land (and progress towards promotion). one negative point gets a 1000 gold bounty
    short promotions[8];  // enum eRank. indexed by nation
    short promotionCities[8];  // the most recent cities to give promotions. indexed by nation
    short allegiance;  // enum eNation: the start town's nation, then that of a promotion to a rank higher than every other
    enum ePlayerGameFlags gameFlags;
    int crew;  // current crew count
    int stock[7];
    short nShips;  // number of ships in the player's fleet
    char appearance;  // enum ePlayerAppearance: the character model the player chose; 0 = the character they created
    char reserved62[65];  // no instruction addresses it; kept: g_player is saved whole
    int bankedGold;  // gold "banked" (i.e. stashed away after dividing loot)
    short topPirateOrdinalNoticed;  // the highest top pirate ordinal noticed by a barmaid (when the current ordinal is greater, she remarks)
    short monthsAtSea;  // how long the player has been at sea on the current voyage
    short nRelativesFound;
    short nLostCitiesFound;
    char specialItems[17];  // which special items the player owns
    int specialists;  // a bit mask of the specialists the player has recruited
    // No instruction addresses it; kept: g_player is saved whole. Saves of the old format end before it
    // (OldPlayerData).
    char reservedC8[16];
};
typedef char _check_size_PlayerData[sizeof(PlayerData) == 216 ? 1 : -1];

// A name as the text formatter takes it: the grammatical gender (eNameGender), whether it is plural, the text.
struct NameRecord
{
    int gender;
    int plural;
    String text;
};
typedef char _check_size_NameRecord[sizeof(void*) != 4 || sizeof(NameRecord) == 12 ? 1 : -1];

struct LogEntry
{
    char type;
    char pleased;  // bit field of nations. high bit means "very pleased"
    char offended;  // bit field of nations. high bit means "very offended"
    int arg1;
    int arg2;
    int arg3;
    int time;  // may be the time in ticks when the entry was logged?
    int xPosHi;
    int yPosHi;
};
typedef char _check_size_LogEntry[sizeof(LogEntry) == 28 ? 1 : -1];

struct Mission
{
    int basicType;
    int city;
    int issuingCity;
    int ship;
    int startTime;  // g_elapsedGameTicks when the mission was added
    int detailedType;
    int reward;
    int villainQuestIndex;
};
typedef char _check_size_Mission[sizeof(Mission) == 32 ? 1 : -1];

struct DeliveryMission
{
    short type;  // enum eMissionType
    short targetCity;
    short ship;
    // No instruction addresses it but the reset's -1 fill of the whole array; kept: g_deliveryMissions is saved whole.
    char reserved06[6];
};
typedef char _check_size_DeliveryMission[sizeof(DeliveryMission) == 12 ? 1 : -1];

struct VillainQuest
{
    short type;
    short targetShip;
    short baseCity;
    short missionIndex;
    short flags;
    short specialMove;
    short hideoutXPosLo;
    short hideoutYPosLo;
    int villain;
    int lastSeenTime;
    int xPosHi;
    int yPosHi;
    short startingCity;
    short destinationCity;
};
typedef char _check_size_VillainQuest[sizeof(VillainQuest) == 36 ? 1 : -1];

struct CityLocation
{
    int xPosMed;  // 1000 units per grid square, unlike lo (1) and hi (1000000)
    int yPosMed;
    // Binary angles (2^32 to a full turn). The major cities' pier headings are whole multiples of 2^24 (the database's
    // eDirection16 read the top byte); InitializeGameData derives shipLaunchDirection from it.
    int pierHeading;
    int fortHeading;  // where the town's fort stands from the town
};
typedef char _check_size_CityLocation[sizeof(CityLocation) == 16 ? 1 : -1];

struct MapQuest
{
    int xPosLo;  // 0 if the quest is inactive
    // The landmarks the X is found from: ChooseMapQuestSite stores the n-th it places at [n] and places one
    // (s_mapQuestLandmarkCount); the rest stay -1. There may be other landmarks on the map, but only these are the
    // quest's.
    int landmarkXPosLo[15];
    int yPosLo;
    int landmarkYPosLo[15];
    int mapFeaturesXLo[16];  // the X coordinates of up to 16 features displayed on the map (incl. the X and landmark)
    int mapFeaturesYLo[16];  // the Y coordinates of up to 16 features displayed on the map (incl. the X and landmark)
    int treasureDirXPlus;  // initialized to 1?
    int treasureDirXMinus;
    int treasureDirYPlus;  // initialized to 1?
    int treasureDirYMinus;
    int flags;
    int topPirate;  // nonzero if the quest is about finding pirate treasure
    char unused118[48];  // ChooseMapQuestSite zeroes it after the -1 fill; nothing reads it
};
typedef char _check_size_MapQuest[sizeof(MapQuest) == 328 ? 1 : -1];

struct LandmarkRecord
{
    int kind;          // -1: a free slot
    int locationLo;    // y * MAP_WIDTH + x, unlike the map tables' x * MAP_HEIGHT + y; with kind, the record's key
    int flags;         // AddOrUpdateOldEventLog sets them on the record with the key
};
typedef char _check_size_LandmarkRecord[sizeof(LandmarkRecord) == 12 ? 1 : -1];

struct LandingParty
{
    int memberKind[8];  // 1 the captain (the first), 2 or 3 the others; PlaceLandingParty sets them
    int xPosHi[8];  // the first element seems to contain the current position
    int yPosHi[8];  // the first element seems to contain the current position
    int groundHeight[8];  // the ground's height under the member (MoveLandingParty)
    int heading[8];  // the sailing HUD's compass turns with heading[0]
    int animation[8];  // the member's animation (eLandingPartyAnimation)
    int animationTime[8];  // the time into it
    int destXPosHi[8];  // where a click sent the leader ([0]); 0 for none
    int destYPosHi[8];
};
typedef char _check_size_LandingParty[sizeof(LandingParty) == 288 ? 1 : -1];

// One piece of the scenery around the landing party (g_landScenery, 41 x 41 around it, one per 300000 hi units).
struct LandScenery
{
    float x;  // hi units, from g_landSceneryOriginX / Y
    float y;
    float z;
    int heading;  // binary angle (2^32 to a full turn)
    char kind;  // 0..9
    char size;  // 85..114
    char opacity;  // 0 or 100: hidden near a landmark (HideSceneryNearLandmark)
};
typedef char _check_size_LandScenery[sizeof(LandScenery) == 0x14 ? 1 : -1];

// A text label the map draws over a map cell (g_mapLegends).
struct MapLegend {
    short xPosLo;
    short yPosLo;
    short angle;  // degrees
    short size;
};

struct DuelOutcome
{
    enum eDuelOutcome wonLost;
    int playerCrew;
    int enemyCrew;
};
typedef char _check_size_DuelOutcome[sizeof(DuelOutcome) == 12 ? 1 : -1];

struct CannonBall
{
    int xPos;  // if non-zero, the cannonball slot is in use
    int yPos;
    int heading;
    int altitude;  // normally the square of the distance of the progress from an edge, but chain shot has a higher arc
    int progress;  // starts equal to 'maxProgress' and counts down. when equal to maxProgress/2, the cannonball is at maximum altitude. when equal to 0, the cannonball hits the water. at some negative value, it disappears. from 0 to 19, it can hit a ship
    int maxProgress;  // determines the maximum height and distance of the shot (they are related since distance is increased by elevating the guns)
    int firedFromX;  // initialized to xPos. seems to be the position where the cannonball was fired ?
    int firedFromY;  // initialized to yPos
    int hitState;  // initialized to -1. changes upon scoring a hit
    int shotType;
};
typedef char _check_size_CannonBall[sizeof(CannonBall) == 40 ? 1 : -1];
