#include "quest/VillainQuests.h"
#include "dc/DcVillains.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <NiD3DShaderFactory.h>
#include <NiTexture.h>

#include "audio/GameAudio.h"
#include "battle/BattleSetup.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/CityQueries.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "platform/MovieAndGamepad.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/InterfaceTexture.h"
#include "render/ModelParts.h"
#include "render/SceneModelSetup.h"
#include "render/Wake.h"
#include "render/Widescreen.h"
#include "sailing/MapShips.h"
#include "ui/FFont.h"
#include "ui/FxWidgets.h"
#ifdef PIRATES_MODERN
#include "ui/PadLegend.h"
#ifdef PIRATES_MODERN
#include "menu/PauseMenu.h"
#endif
#endif
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif

// A hint is drawn at random among those not given yet; after this many draws of given ones there is none.
static const int s_villainHintTries = 100;
#ifdef PIRATES_DC
static const int s_villainUpgradeCount = 9;  // Director's Cut: with the Boarding Platform (bit 8)
#else
static const int s_villainUpgradeCount = 8;
#endif
// Every hint of a quest given (the VQF_ bits below the top bit).
static const int s_villainAllHints = (1 << VILLAIN_QUEST_HINT_COUNT) - 1;
// Farther than any two places on the map.
static const int s_villainFarDistance = 0xffff;
static const int s_villainCriminalLetters = 26;

// The summary screen.
static const int s_villainSummaryScreenId = SCREEN_DRAW_WORLD_TEXT | SCREEN_DRAW_INTERFACE;
static const int s_villainSummaryScreenDrawn = SCREEN_DRAW_BACKDROP;
static const int s_villainSummaryBackgroundFlags = 0x200;
// Angles of HUD models: 2^32 to a full turn.
static const int s_villainSummaryAngle10 = 0x071c71c7;
static const int s_villainSummaryAngle30 = 0x15555555;
static const int s_villainSummaryTextSize = 99;
static const int s_villainSummaryDetailsSize = 55;
static const int s_villainSummaryDetailsWrap = 52;
static const int s_villainSummaryUpgradeSize = 51;
static const int s_villainSummaryUpgradeSpacing = 16;
static const int s_villainSummaryMarkerTextSize = 51;
static const int s_villainSummaryExitTextSize = 68;
static const unsigned int s_villainSummaryMarkerColour = 0xffc00000;
// A quest seen this recently is "last seen" without saying how long ago.
static const int s_villainSummaryRecentTicks = 2 * TICKS_PER_MONTH;
// How long a frame waits at least.
static const int s_villainSummaryFrameSleepMs = 5;

// Where pirateInfoBG.dds has the world map (screen units).
static const int s_villainMapLeft = 264;
static const int s_villainMapTop = 45;
static const int s_villainMapDrawWidth = 280;
static const int s_villainMapDrawHeight = 222;
static const int s_villainMapBlinkMs = 1000;

// The summary screen's click regions.
enum eVillainSummaryRegion {
    VSR_You = 0,
    VSR_City = 1,
    VSR_Exit = 2,
    VSR_Text = 3,
#ifdef PIRATES_MODERN
    // As a page of the pause menu's Quests tab: its previous and next arrows (the tab's buttons).
    VSR_PagePrevious = 4,
    VSR_PageNext = 5,
#endif
};

#ifdef PIRATES_MODERN
// As a page of the Quests tab (docs/features/gamepad.md D53): the text column moves right, clear of the tab's left
// arrow, and the ship with its upgrades goes under the chart, clear of the tab bar (screen units).
static const int s_villainPageTextShift = 30;
// The caption under the chart's frame, the ship under the text column, its upgrades in two columns of four under the
// caption (above the tab bar and the legend).
static const int s_villainPageShipTextX = s_villainMapLeft - 14;
static const int s_villainPageShipTextY = 298;
static const int s_villainPageShipX = 110;
static const int s_villainPageShipY = 360;
static const int s_villainPageUpgradeX = s_villainMapLeft + 8;
static const int s_villainPageUpgradeY = 330;
static const int s_villainPageUpgradeRows = 4;
static const int s_villainPageUpgradeColumn = 150;
static const int s_villainPageLabelSize = 67;  // the arrows' Previous / Next, as the map pages draw them
static const int s_villainPageLabelBelow = 16;
#endif

// The defeated top pirate's parchment.
static const int s_defeatedPirateWrap = 38;
static const int s_defeatedPirateTextSize = 75;
static const unsigned int s_defeatedPirateTextColour = 0xff8f661e;
static const int s_defeatedPirateFirstWaitMs = 1000;
static const int s_defeatedPirateSecondWaitMs = 500;

static __forceinline int RoundHalfTowardZero(double value)
{
    double whole;
    double fraction = modf(value, &whole);
    if (fraction < 0.0) {
        return (int)(whole - (fraction < -0.5 ? 1 : 0));
    }
    return (int)(whole + (fraction > 0.5 ? 1 : 0));
}

int GetRoundedDistance(double xDist, double yDist)
{
    return RoundHalfTowardZero(sqrt(xDist * xDist + yDist * yDist));
}

int AddVillainQuest(eVillainQuestType type, int targetShip, int missionIndex, eVillain villain)
{
    for (int i = 1; i < VILLAIN_QUEST_COUNT; ++i) {
        if (g_villainQuests[i].type <= VQ_None) {
            VillainQuest& quest = g_villainQuests[i];
            memset(&quest, 0xff, sizeof(quest));
            quest.type = (short)type;
            quest.targetShip = (short)targetShip;
            quest.missionIndex = (short)missionIndex;
            quest.villain = villain;
            quest.flags = VQF_Active;
            quest.lastSeenTime = g_elapsedGameTicks;
            return i;
        }
    }
    return 0;
}

void UpdateVillainQuestInfo(int questIndex)
{
    VillainQuest& quest = g_villainQuests[questIndex];
    if (quest.targetShip > 0) {
        int shipIndex = quest.targetShip;
        quest.lastSeenTime = g_elapsedGameTicks;
        if (shipIndex > 0) {
            const Ship& villainShip = g_ships[shipIndex];
            quest.flags |= VQF_LastLocationKnown;
            quest.startingCity = villainShip.startingCity;
            quest.destinationCity = villainShip.destinationCity;
            quest.xPosHi = villainShip.xPosHi;
            quest.yPosHi = villainShip.yPosHi;
        }
    }
}

int GetClosestVillainQuestInfo(int xPosLo, int yPosLo)
{
    int closest = -1;
    int closestDistance = s_villainFarDistance;
    for (int i = 1; i < VILLAIN_QUEST_COUNT; ++i) {
        const VillainQuest& quest = g_villainQuests[i];
        if (quest.type == VQ_None || quest.flags < 0 || (quest.flags & s_villainAllHints) == s_villainAllHints) {
            continue;
        }
        int distance;
        if (quest.targetShip != -1) {
            const Ship& villainShip = g_ships[quest.targetShip];
            distance = GetRoughDistanceFromComponents(villainShip.yPosHi / 1000 / 1000 - yPosLo,
                                                      villainShip.xPosHi / 1000 / 1000 - xPosLo);
        } else {
            if (quest.missionIndex == -1) {
                continue;
            }
            const Mission& questMission = g_missions[quest.missionIndex];
            if (questMission.ship != -1) {
                const Ship& villainShip = g_ships[questMission.ship];
                distance = GetRoughDistanceFromComponents(villainShip.yPosHi / 1000 / 1000 - yPosLo,
                                                          villainShip.xPosHi / 1000 / 1000 - xPosLo);
            } else {
                if (questMission.city == -1) {
                    continue;
                }
                const CityStats& city = g_cityStats[questMission.city];
#ifdef PIRATES_MODERN
                // Gameplay fix: the city's position is in lo units already, and the original's conversion from hi
                // leaves 0 (the distance is to the map's corner); the fix uses the position as it is.
                if (IsFixEnabled(FIX_ClosestVillainQuest)) {
                    distance = GetRoughDistanceFromComponents(city.yPosLo - yPosLo, city.xPosLo - xPosLo);
                } else {
                    distance = GetRoughDistanceFromComponents(city.yPosLo / 1000 / 1000 - yPosLo,
                                                              city.xPosLo / 1000 / 1000 - xPosLo);
                }
#else
                distance = GetRoughDistanceFromComponents(city.yPosLo / 1000 / 1000 - yPosLo,
                                                          city.xPosLo / 1000 / 1000 - xPosLo);
#endif
            }
        }
        if (distance < closestDistance) {
            closest = i;
            closestDistance = distance;
        }
    }
    if (closest == -1) {
        return 0;
    }
    return GetVillainQuestInfo(closest, -1) != 0 ? closest : 0;
}

int GetVillainQuestInfo(int questIndex, int pirateOrdinal)
{
    VillainQuest& quest = g_villainQuests[questIndex];
    int tries = 0;
    int hint;
    for (;;) {
        do {
            hint = rand() % VILLAIN_QUEST_HINT_COUNT;
            if (!(quest.flags & (1 << hint))) {
                break;
            }
        } while (++tries < s_villainHintTries);
        if (tries >= s_villainHintTries) {
            return 0;
        }
        int shipIndex = quest.targetShip;
        g_strBuffer[0] = '\0';
        switch (1 << hint) {
            case VQF_ShipNameKnown: {
                if (shipIndex <= 0 || g_ships[shipIndex].type == ST_None) {
                    continue;
                }
                GetShipName(shipIndex);
                int villain = quest.villain;
                g_strBuffer[0] = '\0';
                const Ship& villainShip = g_ships[shipIndex];
                if (villain >= V_Mendoza) {
                    g_textFormatter.SetText("@PCNAME, you may be interested to know that @EVILNAME sails in the "
                                      "@NATIONALITY @SHIPTYPE '@SHIPNAME'.\n",
                                      g_playerName, g_evilNames[villain - V_Mendoza], villainShip.nation,
                                      villainShip.type, g_sTmpShipName);
                } else if (villain >= V_Chatterly) {
                    g_textFormatter.SetText("@PCNAME, you may be interested to know that Mr. @NPCNAME sails in the "
                                      "@NATIONALITY @SHIPTYPE '@SHIPNAME'.\n",
                                      g_playerName, g_criminalNames[villain - V_Chatterly], villainShip.nation,
                                      villainShip.type, g_sTmpShipName);
                } else {
                    if (pirateOrdinal != -1) {
                        g_textFormatter.SetText("@PCNAME, you may be interested in some information about the "
                                          "@ORDINAL most notorious pirate @TOP10:",
                                          g_playerName, pirateOrdinal, g_topPirateNames[villain]);
                    } else {
                        g_textFormatter.SetText("@PCNAME, you may be interested in some information about @TOP10:",
                                          g_playerName, g_topPirateNames[villain]);
                    }
                    g_textFormatter.AppendText(" @TOP10 sails in the Pirate @SHIPTYPE '@SHIPNAME'.\n",
                                         g_topPirateNames[quest.villain], villainShip.type, g_sTmpShipName);
                }
                break;
            }
            case VQF_ShipUpgradeKnown: {
                if (!(quest.flags & VQF_ShipNameKnown)) {
                    continue;
                }
                short upgrades = g_ships[shipIndex].upgrades;
                g_strBuffer[0] = '\0';
                int villain = quest.villain;
                if (upgrades != 0) {
                    int upgrade;
                    for (upgrade = 0; upgrade < s_villainUpgradeCount; ++upgrade) {
                        if (upgrades & (1 << upgrade)) {
                            break;
                        }
                    }
                    if (villain >= V_Mendoza) {
                        g_textFormatter.SetText("@PCNAME, you may be interested to know that @EVILNAME's ship has "
                                          "been upgraded with @UPGRADE.\n",
                                          g_playerName, g_evilNames[villain - V_Mendoza], upgrade);
                    } else if (villain >= V_Chatterly) {
                        g_textFormatter.SetText("@PCNAME, you may be interested to know that Mr. @NPCNAME's ship has "
                                          "been upgraded with @UPGRADE.\n",
                                          g_playerName, g_criminalNames[villain - V_Chatterly], upgrade);
                    } else if (pirateOrdinal != -1) {
                        g_textFormatter.SetText("@PCNAME, you may be interested to know that the @ORDINAL most "
                                          "notorious pirate @TOP10's ship has been upgraded with @UPGRADE.\n",
                                          g_playerName, pirateOrdinal, g_topPirateNames[villain], upgrade);
                    } else {
                        g_textFormatter.SetText("@PCNAME, you may be interested to know that @TOP10's ship has been "
                                          "upgraded with @UPGRADE.\n",
                                          g_playerName, g_topPirateNames[villain], upgrade);
                    }
                } else if (villain >= V_Mendoza) {
                    g_textFormatter.SetText("@PCNAME, you may be interested to know that @EVILNAME's ship has no "
                                      "special upgrades.\n",
                                      g_playerName, g_evilNames[villain - V_Mendoza]);
                } else if (villain >= V_Chatterly) {
                    g_textFormatter.SetText("@PCNAME, you may be interested to know that Mr. @NPCNAME's ship has no "
                                      "special upgrades.\n",
                                      g_playerName, g_criminalNames[villain - V_Chatterly]);
                } else if (pirateOrdinal != -1) {
                    g_textFormatter.SetText("@PCNAME, you may be interested to know that the @ORDINAL most notorious "
                                      "pirate @TOP10's ship has no special upgrades.\n",
                                      g_playerName, pirateOrdinal, g_topPirateNames[villain]);
                } else {
                    g_textFormatter.SetText("@PCNAME, you may be interested to know that @TOP10's ship has no "
                                      "special upgrades.\n",
                                      g_playerName, g_topPirateNames[villain]);
                }
                break;
            }
            case VQF_BaseCityKnown: {
                if (quest.baseCity == -1) {
                    quest.flags |= VQF_BaseCityKnown;
                    continue;
                }
                int villain = quest.villain;
                int city = quest.baseCity;
                g_strBuffer[0] = '\0';
                if (villain >= V_Mendoza) {
                    g_textFormatter.SetText("@PCNAME, you may be interested to know that @EVILNAME is based in the "
                                      "city of @CITYNAME.\n",
                                      g_playerName, g_evilNames[villain - V_Mendoza], g_cityNames[city]);
                } else if (villain >= V_Chatterly) {
                    g_textFormatter.SetText("@PCNAME, you may be interested to know that Mr. @NPCNAME is based in the "
                                      "city of @CITYNAME.\n",
                                      g_playerName, g_criminalNames[villain - V_Chatterly], g_cityNames[city]);
                } else if (pirateOrdinal != -1) {
                    g_textFormatter.SetText("@PCNAME, you may be interested to know that the @ORDINAL most notorious "
                                      "pirate @TOP10 is based in the city of @CITYNAME.\n",
                                      g_playerName, pirateOrdinal, g_topPirateNames[villain], g_cityNames[city]);
                } else {
                    g_textFormatter.SetText("@PCNAME, you may be interested to know that @TOP10 is based in the city "
                                      "of @CITYNAME.\n",
                                      g_playerName, g_topPirateNames[villain], g_cityNames[city]);
                }
                g_cityStats[quest.baseCity].flags = (eCityFlags)(g_cityStats[quest.baseCity].flags | CF_LocationKnown);
                break;
            }
            case VQF_SpecialMoveKnown: {
                if (quest.specialMove == -1) {
                    quest.flags |= VQF_SpecialMoveKnown;
                    continue;
                }
                int villain = quest.villain;
                g_strBuffer[0] = '\0';
                if (villain >= V_Mendoza) {
                    g_textFormatter.SetText("@PCNAME, you may be interested to know that @EVILNAME has a "
                                      "lightning-quick @DUELINGSKILL dueling skill.\n",
                                      g_playerName, g_evilNames[villain - V_Mendoza], quest.specialMove);
                } else if (villain >= V_Chatterly) {
                    g_textFormatter.SetText("@PCNAME, you may be interested to know that Mr. @NPCNAME has a "
                                      "lightning-quick @DUELINGSKILL dueling skill.\n",
                                      g_playerName, g_criminalNames[villain - V_Chatterly], quest.specialMove);
                } else if (pirateOrdinal != -1) {
                    g_textFormatter.SetText("@PCNAME, you may be interested to know that the @ORDINAL most notorious "
                                      "pirate @TOP10 has a lightning-quick @DUELINGSKILL dueling skill.\n",
                                      g_playerName, pirateOrdinal, g_topPirateNames[villain], quest.specialMove);
                } else {
                    g_textFormatter.SetText("@PCNAME, you may be interested to know that @TOP10 has a lightning-quick "
                                      "@DUELINGSKILL dueling skill.\n",
                                      g_playerName, g_topPirateNames[villain], quest.specialMove);
                }
                break;
            }
            case VQF_HideoutLocationKnown: {
                if (quest.hideoutXPosLo == -1) {
                    quest.flags |= VQF_HideoutLocationKnown;
                    continue;
                }
                int city = GetClosestCity(quest.hideoutXPosLo, quest.hideoutYPosLo, ALL_NATIONS,
                                          ANY_DISTANCE,
                                          CF_Invisible | CF_NoHarbour | CF_Inland);
                int villain = quest.villain;
                g_strBuffer[0] = '\0';
                if (villain >= V_Mendoza) {
                    g_textFormatter.SetText("@PCNAME, you may be interested to know that @EVILNAME has a hideout "
                                      "near the city of @CITYNAME.\n",
                                      g_playerName, g_evilNames[villain - V_Mendoza], g_cityNames[city]);
                } else if (villain >= V_Chatterly) {
                    g_textFormatter.SetText("@PCNAME, you may be interested to know that Mr. @NPCNAME has a hideout "
                                      "near the city of @CITYNAME.\n",
                                      g_playerName, g_criminalNames[villain - V_Chatterly], g_cityNames[city]);
                } else if (pirateOrdinal != -1) {
                    g_textFormatter.SetText("@PCNAME, you may be interested to know that the @ORDINAL most notorious "
                                      "pirate @TOP10 has a hideout near the city of @CITYNAME.\n",
                                      g_playerName, pirateOrdinal, g_topPirateNames[villain], g_cityNames[city]);
                } else {
                    g_textFormatter.SetText("@PCNAME, you may be interested to know that @TOP10 has a hideout near "
                                      "the city of @CITYNAME.\n",
                                      g_playerName, g_topPirateNames[villain], g_cityNames[city]);
                }
                break;
            }
            case VQF_LastLocationKnown:
                quest.flags |= VQF_LastLocationKnown;
                continue;
        }
        break;
    }
    quest.flags |= 1 << hint;
    return g_strBuffer[0] != '\0' ? questIndex : 0;
}

void SummarizeVillainQuest(int questIndex)
{
    const VillainQuest& quest = g_villainQuests[questIndex];
    switch (quest.type) {
        case VQ_HuntPirate:
            g_textFormatter.AppendText("@ORDINAL ranked pirate", g_topPirates[quest.villain].ordinal);
            break;
        case VQ_ApprehendCriminal:
            g_textFormatter.AppendText("Wanted Criminal");
            break;
        case VQ_HuntMendoza:
            g_textFormatter.AppendText("Kidnapped the Governor of @CITYNAME's Daughter",
                                 g_cityNames[g_missions[quest.missionIndex].city]);
            break;
        case VQ_HuntRaymondo:
            g_textFormatter.AppendText("Has information regarding your lost @RELATIVE", g_player.nRelativesFound);
            break;
        case VQ_HuntMontalban:
            g_textFormatter.AppendText("Evil villain who wronged your family");
            break;
        default:
#ifdef PIRATES_DC
            g_textFormatter.AppendText(IsDcEnabled(DC_VillainPools) ? "Evil Foreigner" : "Evil Spaniard");
#else
            g_textFormatter.AppendText("Evil Spaniard");
#endif
            break;
    }
}

SceneModel* CreateVillainModel(int villain)
{
    String fileName;
    switch (villain) {
        case V_HenryMorgan:
            fileName = "henry_morgan.kfm";
            break;
        case V_Blackbeard:
            fileName = "blackbeard.kfm";
            break;
        case V_CaptainKidd:
            fileName = "william_kidd.kfm";
            break;
        case V_JeanLafitte:
            fileName = "jean_lafitte.kfm";
            break;
        case V_StedeBonnet:
            fileName = "stede_bonnet.kfm";
            break;
        case V_LOlonnais:
            fileName = "lolonnais.kfm";
            break;
        case V_RocBrasiliano:
            fileName = "roc_brasiliano.kfm";
            break;
        case V_BartRoberts:
            fileName = "bart_roberts.kfm";
            break;
        case V_JackRackham:
            fileName = "jack_rackham.kfm";
            break;
        case V_Chatterly:
            fileName = "quest_degenerate.kfm";
            break;
        case V_Farthingsworth:
            fileName = "quest_embezzler.kfm";
            break;
        case V_Connery:
            fileName = "quest_spy.kfm";
            break;
        case V_Shawshank:
            fileName = "quest_extortionist.kfm";
            break;
        case V_Faulkes:
            fileName = "quest_traitor.kfm";
            break;
        case V_Mendoza:
            fileName = "evil_foreigner_s04.kfm";
            break;
        case V_Raymondo:
            fileName = "evil_foreigner_s03.kfm";
            break;
        case V_Montalban:
            fileName = "uber_villain.kfm";
            break;
    }
#ifdef PIRATES_DC
    DcVillainSceneModel(villain, &fileName);  // the evil foreigner in focus
#endif
    return new SceneModel(fileName.m_chars, 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
}

int ScaleToRange(int value, int origin, int range, int size, int offset)
{
    return RoundHalfTowardZero((double)(value - origin) / range * size) + offset;
}

#ifdef PIRATES_MODERN
// The summary on its own (page false), or as a page of the Quests tab (page true: drawn over the pause menu's tabs
// with the summary's background as the menu's backdrop, no sword, the tab's arrows; returns the key that leaves it,
// left or right for the next quest, Escape, or MI_PageChanged). previous / next: the tab's arrows are enabled.
static int RunVillainQuestSummary(int questIndex, bool page, bool previous, bool next);

void ShowVillainQuestSummary(int questIndex)
{
    RunVillainQuestSummary(questIndex, false, false, false);
}

int ShowVillainQuestPage(int questIndex, bool previous, bool next)
{
    return RunVillainQuestSummary(questIndex, true, previous, next);
}

static int RunVillainQuestSummary(int questIndex, bool page, bool previous, bool next)
#else
void ShowVillainQuestSummary(int questIndex)
#endif
{
    VillainQuest& quest = g_villainQuests[questIndex];
    int shipIndex = quest.targetShip;
    int mapCity = -1;
    int hovered = -1;
    bool wasPaused = (g_gameFlags & GF_Paused) != 0;
    g_gameFlags &= ~GF_Paused;
    SceneModelPtr spVillain;
    SceneModelPtr spXMark;
    SceneModelPtr spTownIcon;
    SceneModelPtr spShip;
    SceneModelPtr spExit;
    bool done = false;
    int exitAnimation = FXB_Normal;
    NiD3DShaderFactory::UpdateGlobalShaderConstant("f4Depths", sizeof(g_f4DepthsOverlay), g_f4DepthsOverlay);
#ifdef PIRATES_DC
    DcFocusVillainMission(quest.missionIndex);  // the summary's evil foreigner: model and name
#endif
    spVillain = CreateVillainModel(quest.villain);
    spXMark = new SceneModel("xMark.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    spTownIcon = new SceneModel("townIcon_0.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    spExit = new SceneModel("button_continueExit.kfm", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    g_screenStack[g_screenDepth] = g_screenId;
    ++g_screenDepth;
#ifdef PIRATES_MODERN
    // As a page the menu's screen stays (its tabs are drawn with it); the summary's is added.
    g_screenId = page ? g_screenId | s_villainSummaryScreenId : s_villainSummaryScreenId;
#else
    g_screenId = s_villainSummaryScreenId;
#endif
    if (shipIndex > 0 && g_ships[shipIndex].type != ST_None) {
        const Ship& villainShip = g_ships[shipIndex];
#ifdef PIRATES_DC
        spShip = g_shipTypeModels[DcShipKind(villainShip.type)].Clone(0);  // the Carrack's own (2004: helper C9)
#else
        spShip = g_shipTypeModels[villainShip.type % 9].Clone(0);
#endif
        spShip->m_pParent = g_spInterfaceRoot;
        spShip->m_pLowDetail->m_pParent = g_spInterfaceRoot;
        spShip->SetLitNode(spShip->GetRoot());
        spShip->SetHullShader(true);
        spShip->SetHullDamage(villainShip.hullDamage);
        spShip->SetSailDamage(villainShip.sailDamage);
        spShip->SetCopperPlating((unsigned char)(villainShip.upgrades & SU_CopperPlating));
        spShip->SetShipNation(g_nationCodes[villainShip.nation], FliesCaptainsFlag(shipIndex),
                     shipIndex < FLEET_SIZE);
        SetAlphaTestReference(spShip->GetRoot(), 0x80);
        int villain = quest.villain;
        g_strBuffer[0] = '\0';
        if (villain >= V_HenryMorgan && villain <= V_JackRackham) {
            switch (villain) {
                case V_HenryMorgan:
                    strcpy(g_strBuffer, "henrymorgan");
                    break;
                case V_Blackbeard:
                    strcpy(g_strBuffer, "blackbeard");
                    break;
                case V_CaptainKidd:
                    strcpy(g_strBuffer, "williamkidd");
                    break;
                case V_JeanLafitte:
                    strcpy(g_strBuffer, "jeanlafitte");
                    break;
                case V_StedeBonnet:
                    strcpy(g_strBuffer, "stedebonnet");
                    break;
                case V_LOlonnais:
                    strcpy(g_strBuffer, "l'ollonnais");
                    break;
                case V_RocBrasiliano:
                    strcpy(g_strBuffer, "rocbrasiliano");
                    break;
                case V_BartRoberts:
                    strcpy(g_strBuffer, "bartroberts");
                    break;
                case V_JackRackham:
                    strcpy(g_strBuffer, "jackrackham");
                    break;
            }
        } else if (villain >= V_Mendoza && villain <= V_Montalban) {
            strcpy(g_strBuffer, "ubervillain");
        }
        if (g_strBuffer[0] != '\0') {
            spShip->SetFlagTexture(g_strBuffer, -1);
        }
    }
    PushWorldLightsOn();
    g_bUpdateEffects = 1;
    if (shipIndex != -1) {
        GetShipName(shipIndex);
    }
#ifdef PIRATES_MODERN
    DismissKeys dismiss;
    // As a page, the tab's legend (quest/TreasureMaps.cpp) is the one shown.
    PadLegendScope* legend = page ? NULL : new PadLegendScope("<A> Continue");
    int result = 0;
    // As a page, the summary's background is the pause menu's backdrop while it is shown: the menu draws it under
    // its tabs, as it draws its own under the other pages.
    NiTexturePtr menuBackdrop;
    if (page) {
        int width = DESIGN_WIDTH;
        int height = DESIGN_HEIGHT;
        menuBackdrop = g_pPauseMenu->m_spBackdrop;
        g_pPauseMenu->m_spBackdrop = LoadInterfaceTexture("pirateInfoBG.dds", 0, 0, &width, &height);
    }
    const int textX = page ? 30 + s_villainPageTextShift : 30;
    const int shipTextX = page ? s_villainPageShipTextX : 30;
    const int shipTextY = page ? s_villainPageShipTextY : g_hudHeight * 7 / 8 - 120;
    const int shipX = page ? s_villainPageShipX : 75;
    const int shipY = page ? s_villainPageShipY : g_hudHeight * 7 / 8;
    const int upgradeX = page ? s_villainPageUpgradeX : g_hudWidth / 4;
    const int upgradeY = page ? s_villainPageUpgradeY : g_hudHeight * 7 / 8 - 90;
#else
    const int textX = 30;
    const int shipTextX = 30;
    const int shipTextY = g_hudHeight * 7 / 8 - 120;
    const int shipX = 75;
    const int shipY = g_hudHeight * 7 / 8;
    const int upgradeX = g_hudWidth / 4;
    const int upgradeY = g_hudHeight * 7 / 8 - 90;
#endif
    do {
        g_clickRegionCount = 0;
#ifdef PIRATES_MODERN
        if (page) {
            DrawPauseMenuBackdrop(g_pPauseMenu, true);
        } else
#endif
        {
            int backgroundWidth = DESIGN_WIDTH;
            int backgroundHeight = DESIGN_HEIGHT;
            NiTexture* background = LoadInterfaceTexture("pirateInfoBG.dds", 0, 0, &backgroundWidth, &backgroundHeight);
            DrawHudQuad(background, 0, 0, backgroundWidth, backgroundHeight, 0, 0, g_hudWidth, g_hudHeight,
                     0xffffffff, s_villainSummaryBackgroundFlags);
#ifdef PIRATES_MODERN
            // Widescreen: the 4:3 background centred with black bars; vanilla's fills a 4:3 screen.
            PillarboxFrame();
#endif
        }
        g_screenId |= s_villainSummaryScreenDrawn;
        DrawInterfaceModelAt(-200, g_hudWidth / 8 - 10, g_hudHeight / 2 - 64, spVillain, s_villainSummaryAngle10, 0,
                     0, 280, 0, g_currentScaledInputLogTimeMs);
        int textLeft = g_hudWidth / 8 - 20 + textX - 30;
        int textTop = g_hudHeight / 2 - g_hudHeight / 3 - 48;
        AddClickRegion(VSR_Text, textLeft, textTop, g_hudWidth / 4 - 32 + textLeft,
                       textTop + g_hudHeight / 3);
        int villain = quest.villain;
        if (villain >= V_Mendoza) {
            g_textFormatter.SetText("@EVILNAME", g_evilNames[villain - V_Mendoza]);
        } else if (villain >= V_Chatterly) {
            g_textFormatter.SetText("Mr. @CHAR. @NPCNAME", (char)('A' + quest.missionIndex % s_villainCriminalLetters),
                              g_criminalNames[villain - V_Chatterly]);
        } else {
            g_textFormatter.SetText("@TOP10", g_topPirateNames[villain]);
        }
        DrawHudText(NULL, g_strBuffer, textX, g_hudHeight / 2 - 40, s_villainSummaryTextSize, 0xffffffff,
                    HUD_ALIGN_LEFT, -1, 0);
        g_strBuffer[0] = '\0';
        SummarizeVillainQuest(questIndex);
        strcat(g_strBuffer, "\n");
        if ((quest.flags & VQF_BaseCityKnown) && quest.baseCity != -1) {
            g_textFormatter.AppendText("Home port: @CITYNAME", g_cityNames[quest.baseCity]);
            strcat(g_strBuffer, "\n");
            mapCity = quest.baseCity;
        }
        if ((quest.flags & VQF_SpecialMoveKnown) && quest.specialMove != -1) {
            g_textFormatter.AppendText("Special dueling skill: @DUELINGSKILL", quest.specialMove);
            strcat(g_strBuffer, "\n");
        }
        if ((quest.flags & VQF_LastLocationKnown) && quest.destinationCity != -1) {
            if (quest.startingCity == quest.destinationCity) {
                if (quest.lastSeenTime > g_elapsedGameTicks - s_villainSummaryRecentTicks) {
                    g_textFormatter.AppendText("Last seen in @CITYNAME.", g_cityNames[quest.destinationCity]);
                } else {
                    g_textFormatter.AppendText("Last seen in @CITYNAME, @NUM months ago.",
                                         g_cityNames[quest.destinationCity],
                                         (g_elapsedGameTicks - quest.lastSeenTime) / TICKS_PER_MONTH);
                }
            } else if (quest.lastSeenTime > g_elapsedGameTicks - s_villainSummaryRecentTicks) {
                g_textFormatter.AppendText("Last seen traveling from @CITYNAME to @CITYNAME.",
                                     g_cityNames[quest.startingCity], g_cityNames[quest.destinationCity]);
            } else {
                g_textFormatter.AppendText("Last seen traveling from @CITYNAME to @CITYNAME, @NUM months ago.",
                                     g_cityNames[quest.startingCity], g_cityNames[quest.destinationCity],
                                     (g_elapsedGameTicks - quest.lastSeenTime) / TICKS_PER_MONTH);
            }
            mapCity = quest.destinationCity;
        }
        WordWrap(s_villainSummaryDetailsWrap, 0);
        DrawHudText(NULL, g_strBuffer, textX, g_hudHeight / 2 - 8, s_villainSummaryDetailsSize, 0xffffffff,
                    HUD_ALIGN_LEFT, -1, 0);
        if (shipIndex > 0) {
            const Ship& villainShip = g_ships[shipIndex];
            if (villainShip.type != ST_None && (quest.flags & VQF_ShipNameKnown)) {
                int xOffset;
                int size;
                int angle;
                int yOffset;
                GetShipHudModelPose(&xOffset, &size, &angle, &yOffset, (eShipType)villainShip.type);
                DrawInterfaceModelAt(-30, shipX, shipY + yOffset, spShip, angle - s_villainSummaryAngle30,
                             -s_villainSummaryAngle10, 0, size, -1, 0)
                    ->SetAnimationTime(0, g_currentScaledInputLogTimeMs);
                g_textFormatter.SetText("Sails on the @SHIPTYPE: '@SHIPNAME'", villainShip.type, g_sTmpShipName);
                DrawHudText(NULL, g_strBuffer, shipTextX, shipTextY, s_villainSummaryTextSize,
                            0xffffffff, HUD_ALIGN_LEFT, -1, 0);
                if (quest.flags & VQF_ShipUpgradeKnown) {
                    int row = 0;
#ifdef PIRATES_MODERN
                    int column = 0;  // as a page, a second column after s_villainPageUpgradeRows
                    int shown = 0;
#endif
                    for (int upgrade = 0; upgrade < s_villainUpgradeCount; ++upgrade) {
                        if (villainShip.upgrades & (1 << upgrade)) {
#ifdef PIRATES_MODERN
                            if (page) {
                                row = shown % s_villainPageUpgradeRows * s_villainSummaryUpgradeSpacing;
                                column = shown / s_villainPageUpgradeRows * s_villainPageUpgradeColumn;
                            }
                            shown++;
                            DrawSceneModelScaled(&g_upgradeIconModels[upgrade], upgradeX + column, upgradeY + row,
                                                 60.0f);
                            g_textFormatter.SetText("@UPGRADE", upgrade);
                            DrawHudText(NULL, g_strBuffer, upgradeX + column + 20, upgradeY + 2 + row,
                                        s_villainSummaryUpgradeSize, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
#else
                            DrawSceneModelScaled(&g_upgradeIconModels[upgrade], upgradeX, upgradeY + row, 60.0f);
                            g_textFormatter.SetText("@UPGRADE", upgrade);
                            DrawHudText(NULL, g_strBuffer, upgradeX + 20, upgradeY + 2 + row,
                                        s_villainSummaryUpgradeSize, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
#endif
                            row += s_villainSummaryUpgradeSpacing;
                        }
                    }
                }
            }
        }
        int cityX;
        int cityY;
#ifdef PIRATES_BUGFIX
        // With no city known mapCity is -1, and the original marks whatever lies before g_cityStats.
        if (mapCity != -1)
#endif
        {
            const CityStats& city = g_cityStats[mapCity];
            cityX = ScaleToRange(city.xPosLo, 0, MAP_WIDTH, s_villainMapDrawWidth, s_villainMapLeft);
            cityY = ScaleToRange(MAP_HEIGHT - 1 - city.yPosLo, 0, MAP_HEIGHT, s_villainMapDrawHeight,
                                 s_villainMapTop);
            if ((unsigned int)g_currentScaledInputLogTimeMs % s_villainMapBlinkMs < s_villainMapBlinkMs / 2) {
                DrawSceneModelScaled(spXMark, cityX, cityY, 40.0f);
            }
            AddClickRegion(VSR_City, cityX, cityY, cityX + 10, cityY + 10);
        }
        int youX = ScaleToRange(g_ships[0].xPosHi / 1000, 0, MAP_WIDTH * 1000, s_villainMapDrawWidth,
                                s_villainMapLeft);
        int youY = ScaleToRange(MAP_HEIGHT - 1 - g_ships[0].yPosHi / 1000000, 0, MAP_HEIGHT,
                                s_villainMapDrawHeight, s_villainMapTop);
        DrawSceneModelScaled(spTownIcon, youX - 7, youY - 7, 40.0f);
        AddClickRegion(VSR_You, youX - 9, youY - 9, youX + 9, youY + 9);
#ifdef PIRATES_MODERN
        if (page) {
            // The tab's arrows (its buttons, quest/TreasureMaps.cpp), with the map pages' regions and labels.
            int arrowY = g_hudHeight / 2 - 9;
            if (previous) {
                int arrowX = g_hudWidth / 15 - 11;
                AddClickRegion(VSR_PagePrevious, arrowX, arrowY, arrowX + 20, arrowY + 20);
            }
            if (next) {
                int arrowX = g_hudWidth - g_hudWidth / 15 - 9;
                AddClickRegion(VSR_PageNext, arrowX, arrowY, arrowX + 20, arrowY + 20);
            }
            if (g_pPauseMenu->m_hoveredButton == PAUSE_MENU_PAGE_BUTTONS) {
                g_textFormatter.SetText("Previous");
                DrawHudText(NULL, g_strBuffer, g_hudWidth / 15, g_hudHeight / 2 + s_villainPageLabelBelow,
                            g_hudTextSize = s_villainPageLabelSize, 0xffffffff, HUD_ALIGN_CENTRED, -1, 0);
            } else if (g_pPauseMenu->m_hoveredButton == PAUSE_MENU_PAGE_BUTTONS + 1) {
                g_textFormatter.SetText("Next");
                DrawHudText(NULL, g_strBuffer, g_hudWidth - g_hudWidth / 15, g_hudHeight / 2 + s_villainPageLabelBelow,
                            g_hudTextSize = s_villainPageLabelSize, 0xffffffff, HUD_ALIGN_CENTRED, -1, 0);
            }
        } else
#endif
        {
            DrawInterfaceModelAt(-10, g_hudWidth - 21, g_hudHeight - 21, spExit, 0, 0, 0, 60, exitAnimation,
                         g_currentScaledInputLogTimeMs);
            int exitLeft = g_hudWidth - 43;
            int exitTop = g_hudHeight - 35;
            AddClickRegion(VSR_Exit, exitLeft, exitTop, exitLeft + 38, exitTop + 28);
        }
        if (g_cursorX != -1 || g_cursorY != -1) {
            int region = HitTestClickRegions(g_cursorX, g_cursorY);
            if (hovered != region) {
                if (hovered == VSR_Exit) {
                    exitAnimation = FXB_Normal;
                } else if (region == VSR_Exit) {
                    exitAnimation = FXB_Highlight;
                }
                if (region != VSR_Text && hovered == -1) {
                    QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
                }
            }
            hovered = region;
        }
        switch (hovered) {
            case VSR_You:
                g_textFormatter.SetText("You are here.");
                DrawHudText(NULL, g_strBuffer, youX + 3, youY - 10, s_villainSummaryMarkerTextSize,
                            s_villainSummaryMarkerColour, HUD_ALIGN_CENTRED, -1, 0);
                break;
            case VSR_City:
                g_textFormatter.SetText("@CITYNAME", g_cityNames[mapCity]);
                DrawHudText(NULL, g_strBuffer, cityX, cityY - 15, s_villainSummaryMarkerTextSize,
                            s_villainSummaryMarkerColour, HUD_ALIGN_CENTRED, -1, 0);
                break;
            case VSR_Exit:
                g_textFormatter.SetText("Exit");
                DrawHudText(NULL, g_strBuffer, g_hudWidth - 26, g_hudHeight - 46, s_villainSummaryExitTextSize,
                            0xffffffff, HUD_ALIGN_CENTRED, -1, 0);
                break;
        }
#ifdef PIRATES_MODERN
        if (page) {
            // The menu's input: left / right the other quests (the arrows' regions too), Escape, Enter (as on the
            // map pages) and the tabs leave.
            int key = GetPauseMenuInput(g_pPauseMenu, false);
            if (dismiss.Accepts(key)) {
                key = VK_ESCAPE;
            }
            if (key == INPUT_KEY_REGION + VSR_PagePrevious) {
                key = INPUT_KEY_VIRTUAL + VK_LEFT;
            } else if (key == INPUT_KEY_REGION + VSR_PageNext) {
                key = INPUT_KEY_VIRTUAL + VK_RIGHT;
            }
            if (key == INPUT_KEY_VIRTUAL + VK_LEFT || key == INPUT_KEY_VIRTUAL + VK_RIGHT || key == VK_ESCAPE ||
                key == MI_PageChanged) {
                result = key;
                done = true;
            }
            continue;
        }
#endif
        RenderFrame(false, 0.0f, NULL);
        // The modern build paces frames at the present (render/FramePacing.h).
#ifndef PIRATES_MODERN
        Sleep(s_villainSummaryFrameSleepMs);
#endif
        int key = GetRawInput(NULL);
#ifdef PIRATES_MODERN
        // Enter (the message boxes' keys) closes it too; the original takes only Escape and the sword.
        if (dismiss.Accepts(key)) {
            key = VK_ESCAPE;
        }
        // The pad's B leaves too (it goes back everywhere, docs/features/gamepad.md D35).
        if (key == INPUT_KEY_GAMEPAD + GPAD_B) {
            key = VK_ESCAPE;
        }
#endif
        if (key == VK_ESCAPE || key == INPUT_KEY_REGION + VSR_Exit) {
            QueuePlayOrResume2D(&g_menuSelectSound, S2D_Generic_IFButtonClick, -1, -1, -1, -1.0f, -1);
            done = true;
        }
    } while (!g_bQuitting && !done);
    spVillain = 0;
    spXMark = 0;
    spTownIcon = 0;
    spShip = 0;
    NiD3DShaderFactory::UpdateGlobalShaderConstant("f4Depths", sizeof(g_f4DepthsDefault), g_f4DepthsDefault);
    if (wasPaused) {
        g_gameFlags |= GF_Paused;
    }
    --g_screenDepth;
    g_screenId = g_screenStack[g_screenDepth];
    PopWorldLights();
    g_bUpdateEffects = 1;
#ifdef PIRATES_MODERN
    if (page) {
        g_pPauseMenu->m_spBackdrop = menuBackdrop;
        // The menu's page change (a tab clicked) is kept for its page loop: no flush.
        return result;
    }
    delete legend;
    FlushInput();
    return result;
#else
    FlushInput();
#endif
}

// The parchment with the portrait and the text, over the snapshot of the screen.
static __forceinline void DrawDefeatedTopPirateParchment(NiTexture* snapshot, int snapshotWidth, int snapshotHeight,
                                                         int topPirate, const char* text, int textY)
{
#ifdef PIRATES_MODERN
    // Widescreen: the snapshot is the whole screen and covers it; vanilla's covers the 640 x 480 HUD.
    int screenX;
    int screenY;
    int screenWidth;
    int screenHeight;
    GetHudScreenRect(&screenX, &screenY, &screenWidth, &screenHeight);
    DrawHudQuad(snapshot, 0, 0, snapshotWidth, snapshotHeight, screenX, screenY, screenWidth, screenHeight,
                0xffffffff, 0);
#else
    DrawHudQuad(snapshot, 0, 0, snapshotWidth, snapshotHeight, 0, 0, g_hudWidth, g_hudHeight, 0xffffffff, 0);
#endif
    int width = 1024;
    int height = 512;
    NiTexture* parchment = LoadInterfaceTexture("bigParchment.dds", 0, 0, &width, &height);
    DrawHudQuad(parchment, 0, 0, width, height, 20, g_hudHeight / 7, 640, 320, 0xffffffff, 0);
    width = 256;
    height = 256;
    NiTexture* portrait = LoadInterfaceTexture(g_topPiratePortraitNames[topPirate], 0, 0, &width, &height);
    DrawHudQuad(portrait, 0, 0, width, height, 126, 128, 120, 122, 0xffffffff, 0);
    g_hudTextSize = s_defeatedPirateTextSize;
    DrawHudText(NULL, text, 242, textY, s_defeatedPirateTextSize, s_defeatedPirateTextColour, HUD_ALIGN_LEFT, -1, 0);
}

// One stroke of the cross over the portrait.
static __forceinline void DrawDefeatedTopPirateCross(const char* image)
{
    int width = 256;
    int height = 256;
    NiTexture* cross = LoadInterfaceTexture(image, 0, 0, &width, &height);
    DrawHudQuad(cross, 0, 0, width, height, 136, 128, 120, 122, 0xffffffff, 0);
}

void ShowDefeatedTopPirateAnimation(int topPirate)
{
    String text;
    g_textFormatter.SetText("The sordid career of the @ORDINAL most notorious pirate: @TOP10, has come to an end!\n",
                      g_mostRecentTopPirateDefeatedOrdinal, g_topPirateNames[topPirate]);
    WordWrap(s_defeatedPirateWrap, 0);
    text = g_strBuffer;
#ifdef PIRATES_MODERN
    // Widescreen: the interface's size in pixels (GetHudTextHeight); vanilla's window width and height disagree on
    // any shape but 4:3.
    int scale = GetInterfacePixelWidth() * g_hudTextSize / 1024;
    g_pCurrentFont = g_pDefaultFont;
    int textHeight = (int)((MeasureTextHeight(text.m_chars, g_pDefaultFont) * g_interfaceHeight /
                            GetInterfacePixelHeight() + 2.0f) * scale * 0.01f);
#else
    int scale = g_windowWidth * g_hudTextSize / 1024;
    g_pCurrentFont = g_pDefaultFont;
    int textHeight =
        (int)((MeasureTextHeight(text.m_chars, g_pDefaultFont) * g_interfaceHeight / g_windowHeight + 2.0f) * scale *
              0.01f);
#endif
    FlushInput();
#ifdef PIRATES_MODERN
    PadLegendScope legend("<A> Continue");
#endif
    int snapshotWidth = 0;
    int snapshotHeight = 0;
    NiPointer<NiTexture> spSnapshot = LoadInterfaceTexture("snap", 0, 0, &snapshotWidth, &snapshotHeight);
    int textY = 189 - textHeight / 2;
    g_pCurrentFont = g_pDefaultFont;
    DrawDefeatedTopPirateParchment(spSnapshot, snapshotWidth, snapshotHeight, topPirate, text.m_chars, textY);
    RenderFrame(false, 0.0f, NULL);
    int key = WaitForKey(s_defeatedPirateFirstWaitMs);
    QueuePlaySound2D(S2D_Sailing_BeatPirateSwish, -1, -1, -1, NULL, -1.0f, -1);
    DrawDefeatedTopPirateParchment(spSnapshot, snapshotWidth, snapshotHeight, topPirate, text.m_chars, textY);
    DrawDefeatedTopPirateCross("x_1.dds");
    RenderFrame(false, 0.0f, NULL);
    if (key == 0 && WaitForKey(s_defeatedPirateSecondWaitMs) == 0) {
        int input;
        do {
            DrawDefeatedTopPirateParchment(spSnapshot, snapshotWidth, snapshotHeight, topPirate, text.m_chars, textY);
            DrawDefeatedTopPirateCross("x_1.dds");
            DrawDefeatedTopPirateCross("x_2.dds");
            RenderFrame(false, 0.0f, NULL);
            input = GetInput("Duel");
        } while (input == 0 && !g_bQuitting);
    }
}
