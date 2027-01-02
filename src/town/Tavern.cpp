#include "town/Tavern.h"
#include "dc/DcVillains.h"
#include "dc/DcWorld.h"
#include "dc/DcTavern.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/AudioManager.h"
#include "audio/AudioQueue.h"
#include "audio/GameAudio.h"
#include "audio/TownSounds.h"
#include "battle/BattleShipMotion.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "duel/Duel.h"
#include "game/Challenge.h"
#include "game/CityEconomy.h"
#include "game/CityQueries.h"
#include "game/CrewAllocation.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#ifdef PIRATES_PVP
#include "net/NetSession.h"
#endif
#include "quest/Missions.h"
#include "quest/TreasureMaps.h"
#include "quest/VillainQuests.h"
#include "render/FrameRender.h"
#include "render/SceneLighting.h"
#include "render/TimedEffects.h"
#include "render/Wake.h"
#include "scene/MaroonAndPrison.h"
#include "scene/PirateCaptainEncounter.h"
#include "scene/PlunderScene.h"
#include "scene/TownInterior.h"
#include "terrain/LandscapeConfig.h"
#include "town/TownGossip.h"
#include "town/TownLeaders.h"
#include "town/TownMenu.h"
#include "town/TownScene.h"
#include "ui/MapScreen.h"
#include "ui/MessageBox.h"
#include "ui/StatusScreen.h"
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif

// The tavern's conversations (TownSceneAnimation's numbering: the hundreds are the person, the units the step),
// named after their event codes in the .kfm files. Each conversation ends with the player's idle beside the person.
enum eTavernAnimation {
    TAVERN_ANIM_AFTER_BARTENDER = 5011,
    TAVERN_ANIM_AFTER_BARMAID = 5021,
    TAVERN_ANIM_AFTER_RECRUITS = 5031,
    TAVERN_ANIM_AFTER_TRAVELER = 5041,
    TAVERN_ANIM_BARTENDER_GOSSIP = 5110,
    TAVERN_ANIM_BARTENDER_GOSSIP_EXIT = 5118,
    TAVERN_ANIM_BARTENDER_SECRET = 5120,
    TAVERN_ANIM_BARTENDER_SECRET_POINT = 5123,
    TAVERN_ANIM_BARTENDER_POINT_RIGHT = 5124,
    TAVERN_ANIM_BARTENDER_SECRET_EXIT = 5128,
    TAVERN_ANIM_BARMAID_GENERIC = 5210,
    TAVERN_ANIM_BARMAID_SECRET = 5220,
    TAVERN_ANIM_BARMAID_ADMIRATION = 5230,
    TAVERN_ANIM_EXIT_STEP = 8,     // + a greeting: its exit (the captain's: "annoy_duel_no")
    TAVERN_ANIM_RECRUITS_GREET = 5310,
    TAVERN_ANIM_RECRUITS_ACCEPT = 5316,
    TAVERN_ANIM_RECRUITS_DECLINE = 5318,
    TAVERN_ANIM_TRAVELER_OFFER_ITEM = 5410,
    TAVERN_ANIM_TRAVELER_BUY_ITEM = 5416,
    TAVERN_ANIM_TRAVELER_DECLINE_ITEM = 5418,
    TAVERN_ANIM_TRAVELER_OFFER_MAP = 5420,
    TAVERN_ANIM_TRAVELER_BUY_MAP = 5426,
    TAVERN_ANIM_TRAVELER_DECLINE_MAP = 5428,
    TAVERN_ANIM_TRAVELER_OFFER_SECRET = 5430,
    TAVERN_ANIM_TRAVELER_OFFER_SECRET_IDLE = 5431,
    TAVERN_ANIM_TRAVELER_BUY_SECRET = 5436,
    TAVERN_ANIM_TRAVELER_DECLINE_SECRET = 5438,
    TAVERN_ANIM_CAPTAIN_GREET = 5510,
    TAVERN_ANIM_CAPTAIN_DUEL = 5516,
};

// The options of the tavern's boxes, one enum per question.
enum {
    TAVERN_CHOICE_CONFRONT_VILLAIN = 0,  // "Yes, he must answer to me."
};
enum {
    TAVERN_CHOICE_BRIBE_ACCEPTED = 1,    // the criminal's last box in the duel: "Excellent, I'll take it."
};
enum {
    TAVERN_CHOICE_APOLOGISE = 0,         // the captain of the guard: "Pardon my insolence, sir."
    TAVERN_CHOICE_CHALLENGE_CAPTAIN = 1, // "I'll teach you some manners, knave!"
};
enum {
    TAVERN_CHOICE_HIRE_RECRUITS = 0,     // "Welcome aboard mates!"
};
enum {
    TAVERN_CHOICE_BUY = 0,               // the traveler's map or item: "I'll take it."
};
enum {
    TAVERN_CHOICE_HEAR_NEWS = 0,         // the traveler's news or family news: "Sure, tell me more." / "Tell me more."
};

// The barmaid's news, one picked at random until one has something to say.
enum eBarmaidRumour {
    BARMAID_RUMOUR_PROMOTION = 0,     // the player's promotion here this visit
    BARMAID_RUMOUR_SPECIALIST = 1,    // a smuggler near the player with a specialist aboard
    BARMAID_RUMOUR_NOTORIETY = 2,     // the player's new rank among the pirates
    BARMAID_RUMOUR_TREASURE_FLEET = 3,
    BARMAID_RUMOUR_TOP_PIRATE = 4,    // the nearest top pirate's haven
    BARMAID_RUMOUR_BOUNTY = 5,        // the price a nation has put on the player's head
    BARMAID_RUMOUR_QUIET = 6,
    BARMAID_RUMOUR_RICH_SHIP = 7,     // the richest ship near the player
    BARMAID_RUMOUR_PEER_SIGHTING = 8, // a fellow pirate's flagship last seen near a town (the town hints)
    BARMAID_RUMOUR_COUNT = 9,
};

// VillainKind: how the bartender names a villain.
enum eVillainKind {
    VILLAIN_KIND_TOP_PIRATE = 0,  // by his name (@TOP10)
    VILLAIN_KIND_CRIMINAL = 1,    // by adjective, letter and name
    VILLAIN_KIND_EVIL = 2,        // Mendoza, Raymondo, Montalban (@EVILNAME)
};

// SetTavernLighting's light sets of the tavern's room: one by each person, and the whole room.
enum eTavernLightSet {
    TAVERN_LIGHTS_TRAVELER = 1,
    TAVERN_LIGHTS_BARMAID = 2,
    TAVERN_LIGHTS_BARTENDER = 3,
    TAVERN_LIGHTS_RECRUITS = 4,
    TAVERN_LIGHTS_ROOM = 5,
};

enum {
    CRIMINAL_LETTER_COUNT = 'Z' - 'A' + 1,  // a criminal's initial: 'A' + a number modulo this
    TOWN_CITY_FLAGS_UNREACHABLE = CF_Unreachable,
};

// Rough distances: a villain or a city the bartender and the barmaid call near, a ship near enough for the barmaid's
// rumour, a top pirate's haven near enough for her to name it.
static const int s_tavernNearbyDistance = 115;
static const int s_tavernShipNearbyDistance = 20;
static const int s_tavernPirateHideoutDistance = 92;
static const int s_tavernDaysPerMonth = 30;
// SetMessagePicture's nation for a picture without a flag.
static const int s_tavernPictureNoFlag = 4;
// The favour with the issuing city for bringing in a criminal.
static const int s_tavernCriminalCaughtFavor = 2;
// Beating the captain of the guard brings this many more men to the recruiting table.
static const int s_tavernCaptainRecruits = 10;
static const int s_tavernFamilyNewsPrice = 1000;
// The zoom (ShowMap's 2, 4 or 6) of the map the traveler's news shows.
static const int s_tavernNewsMapZoom = 6;
// With less gold than this the traveler is less likely to offer a map.
static const int s_tavernMapOfferPoorGold = 1000;
static const int s_tavernLostRelatives = 4;
static const int s_tavernNewsTries = 100;
// The bartender's remarks on the town: its wealth below the first is poor; above the second plus up to the spread
// rich.
static const int s_tavernPoorWealth = 60;
static const int s_tavernRichWealth = 140;
static const int s_tavernRichWealthSpread = 50;
static const int s_tavernWealthPerBand = 50;
// A ship the barmaid tips the player off about carries at least this much gold from then on.
static const int s_tavernRumouredShipMinGold = 1000;
// A map to the treasure of a top pirate numbered above this costs half.
static const int s_tavernCheapMapPirateRank = 5;
// The traveler's prices: a map is (difficulty + 2) times the first, an item (prosperity / 10 + 5) * (difficulty + 2)
// times the second, its better kind three times that.
static const int s_tavernMapPriceUnit = 100;
static const int s_tavernItemPriceUnit = 50;
static const int s_tavernBetterItemPriceFactor = 3;
// The boxes that only wait for the scene's animation (g_sceneEndsBoxWait) time out after this long.
static const unsigned int s_tavernSceneWaitMs = 9999;
static const unsigned int s_tavernNewsWaitMs = 500;
static const unsigned int s_tavernLeaveMs = 100;
// The player's events in the log come before the world's; for these the citizens discuss "the fact that" he did it.
static const int s_tavernPlayerEventFirst = LE_PlayerAttackedShip;
static const int s_tavernPlayerEventLast = LE_SpanishTreasureFleetGoingToCity - 1;
// A duel's screen: the one it replaces without the sky and the water; in a landing party with shadows.
static const int s_tavernDuelScreenHidden = SCREEN_DRAW_SKY | SCREEN_DRAW_WATER;
static const int s_tavernDuelScreenLanding = SCREEN_DRAW_SHADOWS;
// The landscape's streaming interval: the frame after the tavern's screen is popped streams the terrain.
static const unsigned int s_tavernStreamAtOnce = 10;
// Negative: the screen flashes for half a second when the next box closes.
static const float s_tavernFlashWhenBoxCloses = -0.5f;
static const float s_tavernAmbienceStopAtOnce = -1.0f;
static const float s_tavernMusicFadeIn = 2.0f;

// The special move (eDuelingSkill) of a pirate the barmaid names, by rand() % 6, for his new villain quest.
static const short s_tavernPirateSpecialMoves[] = { DS_QuickThrust, DS_HighChop, DS_LowSlash, DS_Jump, DS_Parry,
                                                    DS_Duck };

static SceneModel* DuelSceneModel()
{
    switch (g_townSceneModelChoice) {
        case TOWN_SCENE_TAVERN:
            return g_townSceneModel0;
        case TOWN_SCENE_MANSION:
            return g_townSceneModel1;
        default:
            return NULL;
    }
}

static void TavernPopScreen()
{
    PopScreenState();
    g_pLandscapeManager->m_framesSinceStreaming = s_tavernStreamAtOnce;
}

static void StopDialogSounds()
{
    ReleaseSound2D(&g_tavernRecruitsSpeech);
    ReleaseSound2D(&g_sceneSpeech);
}

static int ShowTavernBox(int x, int y, unsigned int timeoutMs)
{
    return ShowMessageBox(x, y, "", 0, timeoutMs, (MessageBoxSceneFn)DrawTownScene, NULL, -1, false, false);
}

// The bartender's line about a villain, by the kind of villain: the evil captains by name, the criminals by
// adjective, letter and name, the pirates by name.
static eVillainKind VillainKind(int villain)
{
    if (villain >= V_Mendoza) {
        return VILLAIN_KIND_EVIL;
    }
    if (villain >= V_Chatterly) {
        return VILLAIN_KIND_CRIMINAL;
    }
    return VILLAIN_KIND_TOP_PIRATE;
}

void VisitTavern(int cityIndex)
{
    int nation = g_cityStats[g_lastCityVisited].nation % 4;
    int musicNation = nation;
    if (g_cityStats[g_lastCityVisited].flags & CF_SpecialStranger) {
        musicNation = NAT_Pirate;
    }
    StartTavernSounds(nation, musicNation, false, true);
    int command = 0;
    strcpy(g_townSceneDialogText, "");
    g_townSceneTextPending = 1;
    BeginTownScene(TOWN_SCENE_TAVERN, cityIndex);
    int animation = TOWN_ANIM_IDLE;
    g_tavernMenuCursorX = -1;
    g_tavernMenuCursorY = -1;
#ifdef PIRATES_MODERN
    // Pirate-haven relations: a haven's tavern turns away a pirate-hunter at the door, as its merchant does.
    if (g_bPirateHavenRelations && g_cityStats[cityIndex].nation == NAT_Pirate &&
        g_player.favorWithNations[NAT_Pirate] < HAVEN_HOSTILE_FAVOR_BELOW) {
        PlayTownSceneAnimation(animation);
        SetTavernLighting(TAVERN_LIGHTS_ROOM);
        g_textFormatter.SetText(g_textPirateHunter);
        WordWrap(48, 0);
        ShowTavernBox(g_hudWidth / 16, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT);
        EndTownScene();
        g_clickRegionCount = 0;
        StopTavernSounds(false, true);
        return;
    }
#endif
    for (;;) {
        SortTopPirates();
        PlayTownSceneAnimation(animation);
        SetTavernLighting(TAVERN_LIGHTS_ROOM);

        // The four people, a fifth of the screen each from the second fifth, and the door along the bottom.
        int regionWidth = g_hudWidth / 5;
        int regionHeight = g_hudHeight / 3;
        int leftTimesFive = g_hudWidth;
        short region = 0;
        for (int slot = 0; slot < TAVERN_SLOT_COUNT; ++slot) {
            g_clickRegionX0[region] = (short)(leftTimesFive / 5);
            g_clickRegionY1[region] = (short)(regionHeight * 2);
            g_clickRegionX1[region] = (short)(leftTimesFive / 5 + regionWidth);
            g_clickRegionIds[region] = (short)slot;
            g_clickRegionY0[region] = (short)regionHeight;
            region++;
            leftTimesFive += g_hudWidth;
        }
        int doorTop = g_hudHeight * 5 / 6;
        g_clickRegionX1[region] = (short)g_hudWidth;
        g_clickRegionCount = region + 1;
        g_clickRegionY1[region] = (short)(g_hudHeight / 6 + doorTop);
        g_clickRegionIds[region] = TC_Leave - TC_Person;
        g_clickRegionX0[region] = 0;
        g_clickRegionY0[region] = (short)doorTop;

        int eventIndex = g_logEventCount - 1;
        if (g_eventLog[eventIndex].type == LE_PlayerVisitedCity) {
            eventIndex = g_logEventCount - 2;
        }
#ifdef PIRATES_DC
        // Director's Cut: the newest world news of the last 12 entries rather than the player's own last entry.
        if (DcTavernNewsEntry() != -1) {
            eventIndex = DcTavernNewsEntry();
        }
#endif
        if (eventIndex == -1) {
            g_textFormatter.SetText("A motley collection of @CITYNAME's finest have gathered at the tavern this "
                                    "evening.",
                                    g_cityNames[cityIndex]);
        } else {
            const char* format;
            int language = g_textFormatter.m_language;
            bool playerEvent = g_eventLog[eventIndex].type >= s_tavernPlayerEventFirst &&
                               g_eventLog[eventIndex].type <= s_tavernPlayerEventLast;
            if (language >= LANGUAGE_ENGLISH_US && language <= LANGUAGE_ENGLISH_LAST) {
                if (playerEvent) {
                    format = "The citizens of @CITYNAME have gathered at the tavern this evening to discuss the latest "
                             "happenings - including the fact that ";
                } else {
                    format = "A motley collection of @CITYNAME's finest have gathered at the tavern this evening to "
                             "discuss the latest happenings - apparently ";
                }
            } else if (playerEvent) {
                format = "The citizens of @CITYNAME have gathered at the tavern this evening to discuss the latest "
                         "happenings - including the fact that:\n";
            } else {
                format = "A motley collection of @CITYNAME's finest have gathered at the tavern this evening to "
                         "discuss the latest happenings - apparently:\n";
            }
            g_textFormatter.SetText(format, g_cityNames[cityIndex]);
            DescribeLogEvent(eventIndex);
            if (g_textFormatter.m_language >= LANGUAGE_ENGLISH_US &&
                g_textFormatter.m_language <= LANGUAGE_ENGLISH_LAST) {
                strcat(g_strBuffer, "! ");
            }
        }
        if ((g_talkedToInTavern & (TP_Bartender | TP_Barmaid | TP_MysteriousTraveler)) ==
                (TP_Bartender | TP_Barmaid | TP_MysteriousTraveler) &&
            g_curRecruitableMen == 0) {
            g_textFormatter.AppendText(" Your inquiries here are completed.\n");
        } else {
            g_textFormatter.AppendText(" Who would you like to talk to?\n");
        }
        WordWrap(56, 0);
        command = ChooseTavernPerson(command);
        g_clickRegionCount = 0;
        if (g_gameFlags & GF_DebugMode) {
            g_talkedToInTavern = 0;
        }
        if (g_tavernRecruitResult == TAVERN_RECRUITS_JOINED) {
            g_tavernRecruitResult = TAVERN_RECRUITS_ABSENT;
        }

        if (command == TC_Person + TS_Bartender) {
            if (!(g_talkedToInTavern & TP_Bartender)) {
                PlayTownSceneAnimation(TAVERN_ANIM_BARTENDER_GOSSIP);
                SetTavernLighting(TAVERN_LIGHTS_BARTENDER);
                if (g_cityStats[cityIndex].flags & CF_HasAnnoyingCaptainInTavern) {
                    g_textFormatter.SetText("'Shhh, can't talk now. The captain of the guard'll lock me up for loose "
                                            "talk.'\n");
                    WordWrap(40, 0);
                    PlayTownSceneAnimation(TAVERN_ANIM_BARTENDER_SECRET_POINT);
                    ShowTavernBox(g_hudWidth / 6, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT);
                    StopDialogSounds();
                } else {
                    g_talkedToInTavern |= TP_Bartender;
                    g_textFormatter.SetText("The bartender motions you over, ");
                    int deliveryShip = 0;
                    int delivery;
                    if (rand() % 3 != 0 ||
                        (delivery = DescribeNearbyDeliveryMission(cityIndex, s_tavernNearbyDistance, -1)) <= 0 ||
                        (deliveryShip = g_deliveryMissions[delivery].ship) == 0) {
                        if (CommentAboutDaughterOrUpgradeOrGoods(cityIndex) ||
                            CommentAboutDaughterOrUpgradeOrGoods(cityIndex)) {
                            if (rand() % 2) {
                                PlayTownSceneAnimation(TAVERN_ANIM_BARTENDER_SECRET);
                            }
                            strcat(g_strBuffer, "\n");
                        } else {
                            const CityStats& stats = g_cityStats[cityIndex];
                            const char* remark;
                            if (stats.nation == NAT_Pirate || stats.type > CT_DutchCity) {
                                remark = "'Where's your parrot?' he asks.\n";
                            } else if (stats.wealthLevel < s_tavernPoorWealth) {
                                remark = "'The economy here stinks, I'll bet if we got a new governor from a nearby "
                                         "settlement things would really pick up.'\n";
                            } else if (stats.wealthLevel > rand() % s_tavernRichWealthSpread + s_tavernRichWealth) {
                                remark = "'There's a whole lot of stinkin' rich folks in this town. A pirate attack "
                                         "might put the fear of God in 'em!'\n";
                            } else if (stats.populationLevel < g_avgMajorCityPopulationLevel) {
                                remark = "'This town needs some fresh blood. I understand some European immigrants "
                                         "have arrived at the nearest Jesuit Mission.'\n";
                            } else {
                                remark = "'This town is bustin' at the seams. An indian attack might run off some of "
                                         "the riff-raff.'\n";
                            }
                            g_textFormatter.AppendText(remark);
                        }
                    }
                    bool tellGossip = true;
                    int mission = GetClosestCityMission(cityIndex, BMT_HuntPerson, MT_Any);
                    if (mission <= 0 || g_missions[mission].city != cityIndex) {
                        mission = GetClosestCityMission(cityIndex, BMT_VillainRoaming, MT_Any);
                    }
                    if (mission > 0) {
#ifdef PIRATES_DC
                        DcFocusVillainMission(mission);  // the bartender's evil foreigner: name, portrait, duel
#endif
                        PlayTownSceneAnimation(TAVERN_ANIM_BARTENDER_SECRET_POINT);
                        int villainShip = g_missions[mission].ship;
                        if ((villainShip != -1 && g_ships[villainShip].type >= 0 &&
                             g_ships[villainShip].destinationCity == cityIndex &&
                             (g_ships[villainShip].flags & SF_Docked)) ||
                            (g_missions[mission].basicType == BMT_HuntPerson &&
                             g_missions[mission].city == cityIndex)) {
                            tellGossip = false;
                            int villain = g_villainQuests[g_missions[mission].villainQuestIndex].villain;
                            switch (VillainKind(villain)) {
                                case VILLAIN_KIND_EVIL:
                                    g_textFormatter.SetText("The bartender motions you over, 'The @EVILNAME is hiding "
                                                            "in the back. If you wish, I will take you to him.'\n",
                                                            g_evilNames[villain - V_Mendoza]);
                                    break;
                                case VILLAIN_KIND_CRIMINAL:
                                    g_textFormatter.SetText("The bartender motions you over, 'The @NPCADJECTIVE "
                                                            "@CHAR. @NPCNAME is hiding in the back. If you wish, I "
                                                            "will take you to him.'\n",
                                                            villain - V_Chatterly,
                                                            (char)(mission % CRIMINAL_LETTER_COUNT + 'A'),
                                                            g_criminalNames[villain - V_Chatterly]);
                                    break;
                                default:
                                    g_textFormatter.SetText("The bartender motions you over, 'The @TOP10 is hiding in "
                                                            "the back. If you wish, I will take you to him.'\n",
                                                            g_topPirateNames[villain]);
                                    break;
                            }
                            g_textFormatter.AppendText(" Yes, he must answer to me.\n No, the time is not right.\n");
                            SetMessagePicture(g_villainQuests[g_missions[mission].villainQuestIndex].villain +
                                                  PIC_VILLAIN,
                                              s_tavernPictureNoFlag);
                            WordWrap(48, 0);
                            if (ShowTavernBox(g_hudWidth / 5, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT) ==
                                TAVERN_CHOICE_CONFRONT_VILLAIN) {
                                StopDialogSounds();
                                DuelOptions options;
                                options.city = cityIndex;
                                g_textFormatter.SetText("'You have found me at last Mr. @PCNAME, but you will regret "
                                                        "crossing swords with me! En Garde!'\n",
                                                        g_playerName);
                                WordWrapToThreeLines(48);
                                options.text0 = g_strBuffer;
                                g_textFormatter.SetText("'Guards, take this pathetic creature and escort him to the "
                                                        "prison. ");
                                g_textFormatter.AppendText("Perhaps he will think twice before challenging a master "
                                                           "swordsman such as myself!'\n");
                                WordWrapToThreeLines(48);
                                options.text2 = g_strBuffer;
                                switch (g_missions[mission].detailedType) {
                                    case MT_ApprehendCriminal: {
                                        g_textFormatter.SetText("'You are a master swordsman, sir. ");
                                        g_textFormatter.AppendText("I will return to face justice in @CITYNAME. ",
                                                                   g_cityNames[g_missions[mission].issuingCity]);
                                        int item = rand() % SPECIAL_ITEM_COUNT;
                                        if (g_player.specialItems[IT_Jewelry] == 0 && rand() % 3 == 0) {
                                            item = IT_Jewelry;
                                        }
                                        if (g_player.specialItems[item] < IL_Advanced) {
                                            g_textFormatter.AppendText("You have certainly earned your reward. (@NUM "
                                                                       "\x01)",
                                                                       g_missions[mission].reward);
                                            if (g_player.specialItems[item] == 0) {
                                                g_textFormatter.AppendText(" But perhaps a gift of @RAREPROP1 will "
                                                                           "encourage you to overlook the overblown "
                                                                           "charges against me.'\n",
                                                                           item);
                                            } else {
                                                g_textFormatter.AppendText(" But perhaps a gift of @RAREPROP2 will "
                                                                           "encourage you to overlook the overblown "
                                                                           "charges against me.'\n",
                                                                           item);
                                            }
                                            g_textFormatter.AppendText(" No, you must stand trial.\n Excellent, I'll "
                                                                       "take it.\n");
                                        } else {
                                            g_textFormatter.AppendText("You have certainly earned your reward.' (@NUM "
                                                                       "\x01)",
                                                                       g_missions[mission].reward);
                                            strcat(g_strBuffer, "\n");
                                        }
                                        WordWrapToThreeLines(72);
                                        options.text1 = g_strBuffer;
                                        options.bribeItem = item;
                                        options.villain = MT_ApprehendCriminal;
                                        break;
                                    }
                                    case MT_DefeatRaymondo:
                                        g_textFormatter.SetText("'You are a master swordsman, sir. I will reveal to "
                                                                "you the truth that you seek. ");
                                        g_textFormatter.AppendText("Your @RELATIVE is held captive in a remote "
                                                                   "location. ",
                                                                   g_player.nRelativesFound);
                                        g_textFormatter.AppendText("This map should help you in your quest to restore "
                                                                   "your family.'\n");
                                        WordWrapToThreeLines(48);
                                        options.text1 = g_strBuffer;
                                        options.villain = MT_DefeatRaymondo;
                                        break;
                                    case MT_DefeatMontalban:
                                        g_textFormatter.SetText("The evil Marquis leaps out of the window and "
                                                                "disappears. ");
                                        g_textFormatter.AppendText("Among the papers in his room is a fragment of a "
                                                                   "map showing the location of his secret hideout, "
                                                                   "deep in indian territory.");
                                        WordWrapToThreeLines(48);
                                        options.text1 = g_strBuffer;
                                        options.villain = MT_DefeatMontalban;
                                        break;
                                }
                                StopTownAmbience(s_tavernAmbienceStopAtOnce);
                                TavernPopScreen();
                                StopTownSounds(false);
                                eVillain opponent = V_None;
                                int opponentLevel = DUEL_VILLAIN_LEVEL;
                                int questIndex = g_missions[mission].villainQuestIndex;
                                if (questIndex > 0) {
                                    int villainHere = g_villainQuests[questIndex].villain;
                                    if (villainHere >= V_Mendoza) {
                                        g_textFormatter.SetText("@EVILNAME", g_evilNames[villainHere - V_Mendoza]);
                                    } else if (villainHere >= V_Chatterly) {
                                        g_textFormatter.SetText("Mr. @CHAR. @NPCNAME",
                                                                (char)(mission % CRIMINAL_LETTER_COUNT + 'A'),
                                                                g_criminalNames[villainHere - V_Chatterly]);
                                        opponentLevel = DUEL_MILITARY_LEVEL;
                                    } else {
                                        g_textFormatter.SetText("@TOP10", g_topPirateNames[villainHere]);
                                    }
                                    opponent = (eVillain)g_villainQuests[g_missions[mission].villainQuestIndex].villain;
                                } else {
                                    g_textFormatter.SetText("Mendoza");
                                }
                                DuelOutcome result;
                                DuelOutcome outcome = *Duel(DST_Tavern, &result, -1, 4, -1, opponentLevel,
                                                            g_cityStats[cityIndex].nation, opponent, -1,
                                                            DuelSceneModel(), &options);
                                PushTownScreenState();
                                StartTavernSounds(nation, musicNation, true, false);
                                if (outcome.wonLost == DO_Won) {
                                    if (g_missions[mission].detailedType == MT_ApprehendCriminal) {
                                        StopDialogSounds();
                                        if (options.victoryChoice == TAVERN_CHOICE_BRIBE_ACCEPTED) {
                                            g_player.specialItems[options.bribeItem]++;
#ifdef PIRATES_DC
                                            DcArtifactFavor(options.bribeItem);
#endif
                                            g_topPirates[0].uniqueItems++;
                                        } else {
                                            g_player.stock[GT_Gold] += g_missions[mission].reward;
                                            AddLogEvent(LE_PlayerCapturedVillain, MT_ApprehendCriminal,
                                                        g_missions[mission].city, 0);
                                            AddCityFavorAndUpdateLog(g_missions[mission].issuingCity,
                                                                     s_tavernCriminalCaughtFavor);
                                        }
                                    } else {
#ifdef PIRATES_DC
                                        AddLogEvent(LE_PlayerCapturedVillain, g_missions[mission].detailedType,
                                                    DcVillainLogId(mission), 0);  // arg2: which evil foreigner
#else
                                        AddLogEvent(LE_PlayerCapturedVillain, g_missions[mission].detailedType, 0, 0);
#endif
                                    }
                                    if (g_missions[mission].detailedType == MT_DefeatRaymondo) {
                                        StopDialogSounds();
                                        GiveMapPiece(MQ_LostRelative, g_cityStats[cityIndex].xPosLo,
                                                     g_cityStats[cityIndex].yPosLo, MAP_PIECE_GIVE, false);
                                    }
                                    if (g_missions[mission].detailedType == MT_DefeatMendoza) {
                                        int daughterCity = g_missions[mission].city;
                                        g_textFormatter.SetText("The governor's daughter is held hostage in a back "
                                                                "room. ");
                                        g_textFormatter.AppendText(
                                            "'Oh dear @RANK @PCNAME, I dreamt every night that you would come to "
                                            "rescue me! ",
                                            (unsigned char)g_player.promotions[g_cityStats[daughterCity].nation],
                                            g_playerName);
                                        g_textFormatter.AppendText("Let us return to my father in @CITYNAME and speak "
                                                                   "of our future together.'\n",
                                                                   g_cityNames[daughterCity]);
                                        WordWrapToThreeLines(32);
                                        QueueStopAllMusic(0.0f);
                                        StopTownAmbience(s_tavernAmbienceStopAtOnce);
                                        StopDialogSounds();
                                        PlayFoundPersonAnimationAndUpdateState(LR_Daughter, daughterCity, false);
                                        QueuePlayMusic(S2D_Carib_Town_Tavern_Music, true, s_tavernMusicFadeIn, true, -1, -1, -1,
                                                       NULL, g_townMusicVariant);
                                        PlayTownAmbience(TOWN_AMBIENCE_TAVERN);
                                        g_cities[g_missions[mission].city].romanceProgress++;
                                    }
                                    if (g_missions[mission].detailedType == MT_DefeatMontalban) {
                                        StopDialogSounds();
                                        GiveMapPiece(MQ_MontalbansHideout, g_cityStats[cityIndex].xPosLo,
                                                     g_cityStats[cityIndex].yPosLo, MAP_PIECE_GIVE, false);
                                    }
                                    HandleMissionOutcome(mission, MS_Dismiss);
                                    if (villainShip != -1) {
                                        g_ships[villainShip].type = ST_None;
                                    }
                                    EndTownScene();
                                    StopTavernSounds(false, true);
                                    return;
                                }
                                g_player.morale--;
                                g_textFormatter.SetText("You are arrested and locked away in the @CITYNAME prison.\n",
                                                        g_cityNames[cityIndex]);
                                WordWrapToThreeLines(32);
                                TavernPopScreen();
                                EndTownScene();
                                StopTavernSounds(true, false);
                                SpendTimeInPrison(cityIndex);
                                g_bOutOfPrison = 0;
                                PushTownScreenState();
                                StartTownSounds(false);
                                QueuePlayMusic(S2D_Carib_Town_Main_Music, true, s_tavernMusicFadeIn, true, -1, -1, -1, NULL,
                                               g_townMusicVariant);
                                HandleMissionOutcome(mission, MS_Dismiss);
                                if (villainShip != -1) {
                                    g_ships[villainShip].type = ST_None;
                                }
                                return;
                            }
                            StopDialogSounds();
                        }
                        if (villainShip != -1 && g_ships[villainShip].type >= 0) {
                            Ship& s = g_ships[villainShip];
                            if (!(s.flags & SF_Docked)) {
                                int villain = g_villainQuests[g_missions[mission].villainQuestIndex].villain;
                                if (s.destinationCity == cityIndex) {
                                    int daysAgo = (g_elapsedGameTicks - s.createdTime) * s_tavernDaysPerMonth /
                                                      TICKS_PER_MONTH + 2;
                                    switch (VillainKind(villain)) {
                                        case VILLAIN_KIND_EVIL:
                                            g_textFormatter.SetText("The bartender motions you over, 'The evil "
                                                                    "@EVILNAME is on his way here, he set sail from "
                                                                    "@CITYNAME @NUM days ago.'\n",
                                                                    g_evilNames[villain - V_Mendoza],
                                                                    g_cityNames[s.startingCity], daysAgo);
                                            break;
                                        case VILLAIN_KIND_CRIMINAL:
                                            g_textFormatter.SetText("The bartender motions you over, 'The evil "
                                                                    "@NPCADJECTIVE @CHAR. @NPCNAME is on his way "
                                                                    "here, he set sail from @CITYNAME @NUM days "
                                                                    "ago.'\n",
                                                                    villain - V_Chatterly,
                                                                    (char)(mission % CRIMINAL_LETTER_COUNT + 'A'),
                                                                    g_criminalNames[villain - V_Chatterly],
                                                                    g_cityNames[s.startingCity], daysAgo);
                                            break;
                                        default:
                                            g_textFormatter.SetText("The bartender motions you over, 'The evil @TOP10 "
                                                                    "is on his way here, he set sail from @CITYNAME "
                                                                    "@NUM days ago.'\n",
                                                                    g_topPirateNames[villain],
                                                                    g_cityNames[s.startingCity], daysAgo);
                                            break;
                                    }
                                    g_textFormatter.AppendText(" I see. I'll note that in my log.\n");
                                    WordWrap(48, 0);
                                    SetMessagePicture(g_villainQuests[g_missions[mission].villainQuestIndex].villain +
                                                          PIC_VILLAIN,
                                                      s_tavernPictureNoFlag);
                                    ShowTavernBox(g_hudWidth / 5, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT);
                                    StopDialogSounds();
                                    int questIndex = g_missions[mission].villainQuestIndex;
                                    AddLogEvent(LE_VillainSeenInCity, s.startingCity,
                                                g_villainQuests[questIndex].villain,
                                                villainShip % CRIMINAL_LETTER_COUNT + 'A');
                                    tellGossip = false;
                                    if (questIndex > 0) {
                                        UpdateVillainQuestInfo(questIndex);
                                        ShowVillainQuestSummary(questIndex);
                                    } else {
                                        ShowShipRouteOnMap("", villainShip, SRK_EvilSpaniard);
                                    }
                                } else if (s.startingCity == cityIndex) {
                                    int daysAgo = (g_elapsedGameTicks - s.createdTime) * s_tavernDaysPerMonth /
                                                      TICKS_PER_MONTH + 2;
                                    switch (VillainKind(villain)) {
                                        case VILLAIN_KIND_EVIL:
                                            g_textFormatter.SetText("The bartender motions you over, 'The evil "
                                                                    "@EVILNAME was seen in town, but set sail @NUM "
                                                                    "days ago in the direction of @CITYNAME.'\n",
                                                                    g_evilNames[villain - V_Mendoza], daysAgo,
                                                                    g_cityNames[s.destinationCity]);
                                            break;
                                        case VILLAIN_KIND_CRIMINAL:
                                            g_textFormatter.SetText("The bartender motions you over, 'The evil "
                                                                    "@NPCADJECTIVE @NPCNAME was seen in town, but set "
                                                                    "sail @NUM days ago in the direction of "
                                                                    "@CITYNAME.'\n",
                                                                    villain - V_Chatterly,
                                                                    g_criminalNames[villain - V_Chatterly], daysAgo,
                                                                    g_cityNames[s.destinationCity]);
                                            break;
                                        default:
                                            g_textFormatter.SetText("The bartender motions you over, 'The evil @TOP10 "
                                                                    "was seen in town, but set sail @NUM days ago in "
                                                                    "the direction of @CITYNAME.'\n",
                                                                    g_topPirateNames[villain], daysAgo,
                                                                    g_cityNames[s.destinationCity]);
                                            break;
                                    }
                                    g_textFormatter.AppendText(" Hmmmm, I'll note that in my log.\n");
                                    WordWrap(48, 0);
                                    SetMessagePicture(g_villainQuests[g_missions[mission].villainQuestIndex].villain +
                                                          PIC_VILLAIN,
                                                      s_tavernPictureNoFlag);
                                    ShowTavernBox(g_hudWidth / 5, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT);
                                    StopDialogSounds();
                                    int questIndex = g_missions[mission].villainQuestIndex;
                                    AddLogEvent(LE_VillainSeenInCity, s.destinationCity,
                                                g_villainQuests[questIndex].villain, 0);
                                    tellGossip = false;
                                    if (questIndex > 0) {
                                        UpdateVillainQuestInfo(questIndex);
                                        ShowVillainQuestSummary(questIndex);
                                    } else {
                                        ShowShipRouteOnMap("", villainShip, SRK_EvilSpaniard);
                                    }
                                }
                            }
                            if (s.type >= 0 &&
                                GetRoughDistanceToCity(cityIndex, villainShip) < s_tavernNearbyDistance &&
                                g_eventLog[g_logEventCount - 1].type != LE_VillainSeenInCity) {
                                int villain = g_villainQuests[g_missions[mission].villainQuestIndex].villain;
                                if (!(s.flags & SF_Docked)) {
                                    switch (VillainKind(villain)) {
                                        case VILLAIN_KIND_EVIL:
                                            g_textFormatter.SetText("The bartender scratches his head, 'The evil "
                                                                    "@EVILNAME? Last I heard he had left @CITYNAME "
                                                                    "and was headed in the direction of @CITYNAME.'\n",
                                                                    g_evilNames[villain - V_Mendoza],
                                                                    g_cityNames[s.startingCity],
                                                                    g_cityNames[s.destinationCity]);
                                            break;
                                        case VILLAIN_KIND_CRIMINAL:
                                            g_textFormatter.SetText("The bartender scratches his head, 'The evil "
                                                                    "@NPCADJECTIVE @NPCNAME? Last I heard he had left "
                                                                    "@CITYNAME and was headed in the direction of "
                                                                    "@CITYNAME.'\n",
                                                                    villain - V_Chatterly,
                                                                    g_criminalNames[villain - V_Chatterly],
                                                                    g_cityNames[s.startingCity],
                                                                    g_cityNames[s.destinationCity]);
                                            break;
                                        default:
                                            g_textFormatter.SetText("The bartender scratches his head, 'The evil "
                                                                    "@TOP10? Last I heard he had left @CITYNAME and "
                                                                    "was headed in the direction of @CITYNAME.'\n",
                                                                    g_topPirateNames[villain],
                                                                    g_cityNames[s.startingCity],
                                                                    g_cityNames[s.destinationCity]);
                                            break;
                                    }
                                } else {
                                    switch (VillainKind(villain)) {
                                        case VILLAIN_KIND_EVIL:
                                            g_textFormatter.SetText("The bartender scratches his head, 'The evil "
                                                                    "@EVILNAME? Last I heard he was holed up in "
                                                                    "@CITYNAME.'\n",
                                                                    g_evilNames[villain - V_Mendoza],
                                                                    g_cityNames[s.destinationCity]);
                                            break;
                                        case VILLAIN_KIND_CRIMINAL:
                                            g_textFormatter.SetText("The bartender scratches his head, 'The evil "
                                                                    "@NPCADJECTIVE @NPCNAME? Last I heard he was "
                                                                    "holed up in @CITYNAME.'\n",
                                                                    villain - V_Chatterly,
                                                                    g_criminalNames[villain - V_Chatterly],
                                                                    g_cityNames[s.destinationCity]);
                                            break;
                                        default:
                                            g_textFormatter.SetText("The bartender scratches his head, 'The evil "
                                                                    "@TOP10? Last I heard he was holed up in "
                                                                    "@CITYNAME.'\n",
                                                                    g_topPirateNames[villain],
                                                                    g_cityNames[s.destinationCity]);
                                            break;
                                    }
                                }
                                g_textFormatter.AppendText(" Well, I'll note that in my log.\n");
                                WordWrap(48, 0);
                                SetMessagePicture(g_villainQuests[g_missions[mission].villainQuestIndex].villain +
                                                      PIC_VILLAIN,
                                                  s_tavernPictureNoFlag);
                                ShowTavernBox(g_hudWidth / 5, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT);
                                StopDialogSounds();
                                int questIndex = g_missions[mission].villainQuestIndex;
                                AddLogEvent(LE_VillainSeenInCity, s.destinationCity,
                                            g_villainQuests[questIndex].villain, 0);
                                if (questIndex > 0) {
                                    UpdateVillainQuestInfo(questIndex);
                                    ShowVillainQuestSummary(questIndex);
                                } else {
                                    ShowShipRouteOnMap("", villainShip, SRK_EvilSpaniard);
                                }
                                goto bartenderDone;
                            }
                        }
                        if (!tellGossip) {
                            goto bartenderDone;
                        }
                    }
                    g_pendingScreenFlash = s_tavernFlashWhenBoxCloses;
                    WordWrap(48, 0);
                    ShowTavernBox(g_hudWidth / 6, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT);
                    StopDialogSounds();
                    if (deliveryShip > 0) {
                        g_pendingScreenFlash = 0.0f;
                        GetShipName(deliveryShip);
                        ShowShipRouteOnMap("", deliveryShip, SRK_ShipName);
                    }
                }
                g_sceneEndsBoxWait = SCENE_BOX_WAIT_ANIMATION;
                if (g_townSceneAnimation == TAVERN_ANIM_BARTENDER_SECRET_POINT) {
                    PlayTownSceneAnimation(TAVERN_ANIM_BARTENDER_POINT_RIGHT);
                    g_sceneEndsBoxWait = SCENE_BOX_WAIT_LOOP;
                } else {
                    int end = TAVERN_ANIM_BARTENDER_SECRET_EXIT;
                    if (g_townSceneAnimation != TAVERN_ANIM_BARTENDER_SECRET) {
                        end = TAVERN_ANIM_BARTENDER_GOSSIP_EXIT;
                    }
                    PlayTownSceneAnimation(end);
                }
                g_strBuffer[0] = '\0';
                ShowTavernBox(g_hudWidth / 6, g_hudHeight / 16, s_tavernSceneWaitMs);
                StopDialogSounds();
                g_sceneEndsBoxWait = SCENE_BOX_WAIT_NONE;
                animation = TAVERN_ANIM_AFTER_BARTENDER;
            bartenderDone:;
            }
        } else if (command == TC_Person + TS_Barmaid && !(g_talkedToInTavern & TP_Barmaid)) {
            bool waitedForKey = false;
            int shipToShow = -1;
            SetTavernLighting(TAVERN_LIGHTS_BARMAID);
            CityStats& stats = g_cityStats[cityIndex];
            if (stats.flags & CF_HasAnnoyingCaptainInTavern) {
                PlayTownSceneAnimation(TAVERN_ANIM_CAPTAIN_GREET);
                g_textFormatter.SetText("The barmaid is annoyed by the pushy captain of the guard. 'Buzz off you "
                                        "young whippersnapper or I'll run you through,' he threatens. You reply...\n");
                g_textFormatter.AppendText(" Pardon my insolence, sir.\n I'll teach you some manners, knave!\n");
                WordWrap(48, 0);
                if (ShowTavernBox(g_hudWidth / 6, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT) ==
                    TAVERN_CHOICE_CHALLENGE_CAPTAIN) {
                    StopDialogSounds();
                    PlayTownSceneAnimation(TAVERN_ANIM_CAPTAIN_DUEL);
                    g_sceneEndsBoxWait = SCENE_BOX_WAIT_ANIMATION;
                    g_strBuffer[0] = '\0';
                    ShowTavernBox(g_hudWidth / 6, g_hudHeight / 16, s_tavernSceneWaitMs);
                    StopDialogSounds();
                    g_sceneEndsBoxWait = SCENE_BOX_WAIT_NONE;
                    ShowSnapPicture();
                    TavernPopScreen();
                    StopTavernSounds(true, false);
                    PopCamera();
                    g_textFormatter.SetText("Annoying Captain");
                    DuelOptions options;
                    options.city = cityIndex;
                    DuelOutcome result;
                    DuelOutcome outcome = *Duel(DST_Tavern, &result, -1, 4, -1, 2, stats.nation, V_None, -1, 0,
                                                &options);
                    if (g_townSceneModels[TSC_CAMERA] == 0) {
                        PopCamera();
                    } else {
                        PushModelCamera(g_townSceneModels[TSC_CAMERA], "Camera All");
                    }
                    if (g_gameFlags & GF_InLandingParty) {
                        PushScreenState((g_screenId & ~s_tavernDuelScreenHidden) | s_tavernDuelScreenLanding);
                    } else {
                        PushScreenState(g_screenId & ~s_tavernDuelScreenHidden);
                    }
                    StartTavernSounds(nation, musicNation, true, false);
                    if (outcome.wonLost != DO_Won) {
                        goto leaveTavern;
                    }
                    stats.flags = stats.flags & ~CF_HasAnnoyingCaptainInTavern;
                    PlayTownSceneAnimation(TAVERN_ANIM_BARMAID_ADMIRATION);
                    g_textFormatter.SetText("'My, but you're a bold one. That quick sword of yours will come in handy "
                                            "around these parts. Looks like more men are looking to join your "
                                            "crew.'\n");
                    WordWrap(48, 0);
                    ShowTavernBox(g_hudWidth / 6, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT);
                    StopDialogSounds();
                    g_cities[cityIndex].baseRecruitableMen += s_tavernCaptainRecruits;
                    g_curRecruitableMen += s_tavernCaptainRecruits;
                    g_tavernRecruitResult = TAVERN_RECRUITS_WAITING;
                    PlayTownSceneAnimation(TAVERN_ANIM_BARMAID_GENERIC);
                    animation = TAVERN_ANIM_AFTER_BARMAID;
                } else {
                    StopDialogSounds();
                    animation = TOWN_ANIM_IDLE;
                }
            } else {
                PlayTownSceneAnimation(TAVERN_ANIM_BARMAID_GENERIC);
                int questToShow = 0;
#ifdef PIRATES_DC
                // Director's Cut: the barmaid leads with the most urgent world news she has not told yet.
                if (DcBarmaidNews()) {
                    g_talkedToInTavern |= TP_Barmaid;
                } else
#endif
                if (rand() % 3 != 0 || (questToShow = GetClosestVillainQuestInfo(stats.xPosLo, stats.yPosLo)) == 0) {
                    do {
                        g_strBuffer[0] = '\0';
                        switch (rand() % BARMAID_RUMOUR_COUNT) {
                            case BARMAID_RUMOUR_PROMOTION:
                                if (stats.flags & CF_PromotedThisVisit) {
                                    if ((char)g_player.promotions[stats.nation] == R_LetterOfMarque) {
                                        g_textFormatter.SetText("The barmaid eyes you warmly, 'Congratulations "
                                                                "@PCNAME, I hear you've been given an @NATIONALITY "
                                                                "Letter of Marque. ",
                                                                g_playerName, stats.nation);
                                        g_textFormatter.AppendText("I expect you'll be dripping in gold the next time "
                                                                   "you visit this tavern.'\n");
                                    } else {
                                        g_textFormatter.SetText("The barmaid eyes you warmly, 'Congratulations "
                                                                "@PCNAME, I hear you've been promoted to @RANK.'\n",
                                                                g_playerName,
                                                                (unsigned char)g_player.promotions[stats.nation]);
                                        g_textFormatter.AppendText("'Well, shucks', you reply modestly.\n");
                                        SetMessagePicture((unsigned char)g_player.promotions[stats.nation] + PIC_RANK,
                                                          s_tavernPictureNoFlag);
                                    }
                                    PlayTownSceneAnimation(TAVERN_ANIM_BARMAID_ADMIRATION);
                                    stats.flags = stats.flags & ~CF_PromotedThisVisit;
                                }
                                break;
                            case BARMAID_RUMOUR_SPECIALIST: {
                                int bestDistance = s_tavernShipNearbyDistance;
                                for (int i = FLEET_SIZE; i < SHIP_COUNT; ++i) {
                                    const Ship& s = g_ships[i];
                                    if (s.type != -1 && s.career == CAR_Smuggler && s.nation != stats.nation &&
                                        !(g_player.specialists & (1 << (i % SPECIALIST_COUNT)))) {
                                        int distance = GetRoughDistanceBetweenShips(i, 0);
                                        if (distance < bestDistance &&
                                            distance <= GetRoughDistanceToCity(s.destinationCity, i)) {
                                            bestDistance = distance;
                                            shipToShow = i;
                                        }
                                    }
                                }
                                if (shipToShow != -1) {
                                    g_talkedToInTavern |= TP_Barmaid;
                                    GetShipName(shipToShow);
                                    int specialist = shipToShow % SPECIALIST_COUNT;
                                    g_textFormatter.SetText("'It's rumored that there's a skilled @SPEC on board the "
                                                            "'@SHIPNAME'. ",
                                                            specialist, g_sTmpShipName);
                                    Ship& s = g_ships[shipToShow];
                                    g_textFormatter.AppendText(" I believe she's @ANATIONALITY @SHIPTYPE bound for "
                                                               "@CITYNAME', the barmaid whispers.\n",
                                                               s.nation, s.type, g_cityNames[s.destinationCity]);
                                    s.flags = s.flags | (SF_HasSpecialist | SF_Rumoured | SF_TippedOff);
                                    s.speed = 0;
                                    AddLogEvent(LE_SmugglerGoingToCity, s.nation, s.destinationCity, specialist);
                                    SetMessagePicture(specialist + PIC_SPECIALIST, s.nation);
                                }
                                break;
                            }
                            case BARMAID_RUMOUR_NOTORIETY:
                                if (g_player.topPirateOrdinalNoticed > g_topPirates[0].ordinal) {
                                    g_textFormatter.SetText("The barmaid notices you immediately, 'I tremble with "
                                                            "apprehension @PCNAME. It's said you're now the @ORDINAL "
                                                            "most notorious pirate on the entire Spanish Main.'\n",
                                                            g_playerName, g_topPirates[0].ordinal);
                                    g_textFormatter.AppendText("'Fear not, madam', you reply graciously.\n");
                                    g_player.topPirateOrdinalNoticed = g_topPirates[0].ordinal;
                                    SetMessagePicture(PIC_NOTORIETY, s_tavernPictureNoFlag);
                                    PlayTownSceneAnimation(TAVERN_ANIM_BARMAID_ADMIRATION);
                                }
                                break;
                            case BARMAID_RUMOUR_TREASURE_FLEET:
                                if (g_treasureShipCity != -1 &&
                                    g_eventLog[g_logEventCount - 1].type != LE_SpanishTreasureFleetGoingToCity &&
                                    GetRoughDistanceBetweenCities(cityIndex, g_treasureShipCity) <
                                        s_tavernNearbyDistance) {
                                    g_textFormatter.SetText("'It's rumored that the Spanish Treasure Fleet is headed "
                                                            "for @CITYNAME with a fortune in gold bullion!'\n Indeed! "
                                                            "I'll note that in my log.\n",
                                                            g_cityNames[g_treasureShipCity]);
                                    AddLogEvent(LE_SpanishTreasureFleetGoingToCity, g_treasureShipCity, 0, 0);
                                    for (int i = FLEET_SIZE; i < SHIP_COUNT; ++i) {
                                        if (g_ships[i].flags & SF_TreasureFleet) {
                                            g_ships[i].flags = g_ships[i].flags | SF_Rumoured;
                                        }
                                    }
                                    SetMessagePicture(PIC_TREASURE_FLEET, NAT_Spanish);
                                    g_talkedToInTavern |= TP_Barmaid;
                                    PlayTownSceneAnimation(TAVERN_ANIM_BARMAID_SECRET);
                                }
                                break;
                            case BARMAID_RUMOUR_TOP_PIRATE: {
                                int pirate = 0;
                                int bestDistance = s_tavernPirateHideoutDistance;
                                for (int p = 1; p < TOP_PIRATE_COUNT; ++p) {
                                    int distance = GetRoughDistanceBetweenCities(g_topPirates[p].baseCity, cityIndex);
                                    if (g_topPirates[p].goldPlundered != 0 && distance < bestDistance &&
                                        distance != 0) {
                                        bestDistance = distance;
                                        pirate = p;
                                    }
                                }
                                if (pirate == 0) {
                                    break;
                                }
                                TopPirate& tp = g_topPirates[pirate];
                                int baseCity = tp.baseCity;
                                int nearCity = GetClosestCity(g_cityStats[baseCity].xPosLo,
                                                              g_cityStats[baseCity].yPosLo, ALL_NATIONS,
                                                              ANY_DISTANCE, TOWN_CITY_FLAGS_UNREACHABLE);
                                if (tp.shipIndex == 0) {
                                    short newShip = (short)CreateVillainShip(baseCity, tp.shipType);
                                    tp.shipIndex = newShip;
                                    Ship& s = g_ships[newShip];
                                    s.nameIndex = (short)pirate;
                                    int extraGold = rand() % 100;
                                    s.stock.topPirate.topPirateOwner = (short)pirate;
                                    s.stock.normal.gold = (short)(extraGold + tp.goldPlundered / 10);
                                    s.flags = s.flags | (SF_HasTopPirate | SF_Persistent);
                                    for (int k = 0; k <= pirate; ++k) {
                                        s.upgrades &= ~(1 << (rand() % SHIP_UPGRADE_COUNT));
                                    }
                                }
                                short pirateShip = tp.shipIndex;
                                if (!(tp.flags & TPF_HasVillainQuest)) {
                                    tp.flags = tp.flags | TPF_HasVillainQuest;
                                    int quest = (short)AddVillainQuest(VQ_HuntPirate, pirateShip, -1, (eVillain)pirate);
                                    tp.villainQuestIndex = (short)quest;
                                    g_villainQuests[quest].baseCity = tp.baseCity;
                                    short move;
                                    switch (rand() % 6) {
                                        case 0:
                                            move = s_tavernPirateSpecialMoves[0];
                                            break;
                                        case 1:
                                            move = s_tavernPirateSpecialMoves[1];
                                            break;
                                        case 2:
                                            move = s_tavernPirateSpecialMoves[2];
                                            break;
                                        case 3:
                                            move = s_tavernPirateSpecialMoves[3];
                                            break;
                                        case 4:
                                            move = s_tavernPirateSpecialMoves[4];
                                            break;
                                        case 5:
                                            move = s_tavernPirateSpecialMoves[5];
                                            break;
                                        default:
                                            move = -1;
                                            break;
                                    }
                                    g_villainQuests[quest].flags |= VQF_BaseCityKnown;
                                    g_villainQuests[quest].specialMove = move;
                                    UpdateVillainQuestInfo(quest);
                                    GetShipName(pirateShip);
                                    g_textFormatter.SetText("@TOP10, (the @ORDINAL most notorious pirate in the "
                                                            "Caribbean), sails out of the pirate haven '@CITYNAME' "
                                                            "near the city of @CITYNAME. ",
                                                            g_topPirateNames[pirate], tp.ordinal,
                                                            g_cityNames[tp.baseCity], g_cityNames[nearCity]);
                                    g_textFormatter.AppendText("He's known to carry over @NUM gold doubloons!\n",
                                                               g_ships[pirateShip].stock.normal.gold / 100 * 100);
                                    g_cityStats[tp.baseCity].flags =
                                        g_cityStats[tp.baseCity].flags | CF_DetailsKnown | CF_LocationKnown;
                                    questToShow = quest;
                                } else {
                                    questToShow = GetVillainQuestInfo(tp.villainQuestIndex, tp.ordinal);
                                }
                                g_talkedToInTavern |= TP_Barmaid;
                                shipToShow = -1;
                                if (questToShow != 0) {
                                    SetMessagePicture(pirate + PIC_TOP_PIRATE, s_tavernPictureNoFlag);
                                    g_talkedToInTavern |= TP_Barmaid;
                                }
                                break;
                            }
                            case BARMAID_RUMOUR_BOUNTY:
                                if (rand() % 3 == 0) {
                                    int leastFavor = 0;
                                    int bountyNation;
                                    for (int n = NAT_Spanish; n <= NAT_Dutch; ++n) {
                                        if (g_player.favorWithNations[n] < leastFavor) {
                                            leastFavor = g_player.favorWithNations[n];
                                            bountyNation = n;
                                        }
                                    }
                                    if (leastFavor != 0) {
                                        g_textFormatter.SetText("'It's rumored the @NATIONALITY have put a price on "
                                                                "your head of @NUM,000 gold pieces', the barmaid "
                                                                "whispers.\n",
                                                                bountyNation, -leastFavor);
                                        SetMessagePicture(bountyNation + PIC_BOUNTY, s_tavernPictureNoFlag);
                                        g_talkedToInTavern |= TP_Barmaid;
                                    }
                                }
                                break;
                            case BARMAID_RUMOUR_QUIET:
                                if (rand() % 5 == 0) {
                                    g_textFormatter.SetText("It's pretty quiet around here, sweetie.\n");
                                    g_talkedToInTavern |= TP_Barmaid;
                                }
                                break;
                            case BARMAID_RUMOUR_RICH_SHIP: {
                                int mostGold = 0;
                                for (int i = FLEET_SIZE; i < SHIP_COUNT; ++i) {
                                    const Ship& s = g_ships[i];
                                    if (s.type != -1 && s.nation != NAT_Pirate && s.nation != stats.nation &&
                                        !(s.flags & SF_Docked) && s.career != CAR_Escort) {
                                        int distance = GetRoughDistanceBetweenShips(i, 0);
                                        if (distance < s_tavernShipNearbyDistance &&
                                            distance <= GetRoughDistanceToCity(s.destinationCity, i) &&
                                            s.stock.normal.gold > mostGold) {
                                            mostGold = s.stock.normal.gold;
                                            shipToShow = i;
                                        }
                                    }
                                }
                                if (shipToShow != -1) {
                                    g_talkedToInTavern |= TP_Barmaid;
                                    GetShipName(shipToShow);
                                    Ship& s = g_ships[shipToShow];
                                    short gold = s.stock.normal.gold;
                                    if (gold <= s_tavernRumouredShipMinGold) {
                                        gold = s_tavernRumouredShipMinGold;
                                    }
                                    s.stock.normal.gold = gold;
                                    g_textFormatter.SetText("'It's rumored that the '@SHIPNAME' bound for @CITYNAME "
                                                            "is carrying over @NUM in gold!",
                                                            g_sTmpShipName, g_cityNames[s.destinationCity],
                                                            gold / 100 * 100);
                                    g_textFormatter.AppendText(" I believe she's @ANATIONALITY @SHIPTYPE', the "
                                                               "barmaid whispers.\n",
                                                               s.nation, s.type);
                                    s.flags = s.flags | (SF_Rumoured | SF_TippedOff);
                                    s.speed = 0;
#ifdef PIRATES_DC
                                    // The Carrack's own model (the 2004 patch's helper C8 here showed the
                                    // treasure galleon).
                                    SetMessagePicture(DcShipKind(s.type) + PIC_SHIP_CLASS, s.nation);
#else
                                    SetMessagePicture(s.type % SHIP_KINDS + PIC_SHIP_CLASS, s.nation);
#endif
                                    PlayTownSceneAnimation(TAVERN_ANIM_BARMAID_SECRET);
                                }
                                break;
                            }
#ifdef PIRATES_PVP
                            case BARMAID_RUMOUR_PEER_SIGHTING: {
                                // The town hints (docs/features/multiplayer.md Phase 4 task 4): the barmaid repeats
                                // the last place this side saw a fellow pirate's flagship -- the sighting was
                                // recorded on the overworld (sailing/FleetAndLandmarks.cpp), no wire; you only know
                                // what you saw. The age is relative (field round 4): players don't keep track of
                                // the in-game date, so the line says how many days ago rather than on what day --
                                // the villain rumours' reading of the clock (months x 30 days).
                                char peerName[NET_NAME_LEN];
                                int town;
                                unsigned int ticks;
                                if (Net_GetLatestSighting(peerName, (int)sizeof peerName, &town, &ticks)) {
                                    g_talkedToInTavern |= TP_Barmaid;
                                    int daysAgo = (g_elapsedGameTicks - (int)ticks) * s_tavernDaysPerMonth /
                                                  TICKS_PER_MONTH;
                                    if (daysAgo < 1)
                                        daysAgo = 1;
                                    snprintf(g_strBuffer, sizeof g_strBuffer,
                                             "'It's rumored that %s was last seen near %s %d day%s ago', the "
                                             "barmaid whispers.\n",
                                             peerName, g_cityNames[town].text.m_chars, daysAgo,
                                             daysAgo == 1 ? "" : "s");
                                    PlayTownSceneAnimation(TAVERN_ANIM_BARMAID_SECRET);
                                }
                                break;
                            }
#endif
                        }
                    } while (g_strBuffer[0] == '\0');
                }
                WordWrap(52, 0);
                if (g_strBuffer[0] != '\0') {
                    ShowTavernBox(g_hudWidth / 5, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT);
                    StopDialogSounds();
                }
                if (shipToShow >= 0) {
                    GetShipName(shipToShow);
                    const Ship& s = g_ships[shipToShow];
                    g_textFormatter.SetText("@NATIONALITY @SHIPTYPE headed for @CITYNAME", s.nation, s.type,
                                            g_cityNames[s.destinationCity]);
                    ShowShipRouteOnMap(g_strBuffer, shipToShow, SRK_ShipName);
                    waitedForKey = true;
                    FlushInput();
                    g_talkedToInTavern |= TP_Barmaid;
                }
                if (questToShow != 0) {
                    ShowVillainQuestSummary(questToShow);
                    waitedForKey = true;
                    FlushInput();
                    g_talkedToInTavern |= TP_Barmaid;
                }
                animation = TAVERN_ANIM_AFTER_BARMAID;
            }
            PlayTownSceneAnimation(g_townSceneAnimation + TAVERN_ANIM_EXIT_STEP);
            g_sceneEndsBoxWait = SCENE_BOX_WAIT_ANIMATION;
            g_strBuffer[0] = '\0';
            if (!waitedForKey) {
                ShowTavernBox(g_hudWidth / 6, g_hudHeight / 16, s_tavernSceneWaitMs);
            }
            StopDialogSounds();
            g_sceneEndsBoxWait = SCENE_BOX_WAIT_NONE;
        }

        if (command == TC_Person + TS_Recruits) {
            if (g_curRecruitableMen >= TAVERN_MIN_RECRUITS) {
                bool joined = false;
                int men = g_curRecruitableMen;
                switch (g_cityStats[cityIndex].wealthLevel / s_tavernWealthPerBand) {
                    case 0:
                        g_textFormatter.SetText("Times are tough in @CITYNAME. A hardy band of @NUM men offers to "
                                                "join your current crew of @NUM.\n Welcome aboard mates!\n Sorry "
                                                "lads, we're full.\n",
                                                g_cityNames[cityIndex], men, g_player.crew);
                        break;
                    case 1:
                        g_textFormatter.SetText("Jobs are scarce in @CITYNAME. An experienced band of @NUM men offers "
                                                "to join your current crew of @NUM.\n Welcome aboard mates!\n Sorry "
                                                "lads, we're full.\n",
                                                g_cityNames[cityIndex], men, g_player.crew);
                        break;
                    case 2:
                        g_textFormatter.SetText("The locals are mostly content, yet a eager band of @NUM men offers "
                                                "to join your current crew of @NUM.\n Welcome aboard mates!\n Sorry "
                                                "lads, we're full.\n",
                                                men, g_player.crew);
                        break;
                    default:
                        g_textFormatter.SetText("Despite the booming economy, an adventurous band of @NUM men offers "
                                                "to join your current crew of @NUM.\n Welcome aboard mates!\n Sorry "
                                                "lads, we're full.\n",
                                                men, g_player.crew);
                        break;
                }
                WordWrap(56, 0);
                PlayTownSceneAnimation(TAVERN_ANIM_RECRUITS_GREET);
                StopDialogSounds();
                QueuePlaySound2D(S2D_Tavern_Tav_CrewGreet, -1, -1, -1, &g_tavernRecruitsSpeech, -1.0f, -1);
                SetTavernLighting(TAVERN_LIGHTS_RECRUITS);
                if (ShowMessageBox(g_hudWidth / 6, 6, "", GetRoomForMoreCrew() == 0, MESSAGE_BOX_NO_TIMEOUT,
                                   (MessageBoxSceneFn)DrawTownScene, NULL, -1, false, false) ==
                    TAVERN_CHOICE_HIRE_RECRUITS) {
                    g_player.crew += g_curRecruitableMen;
                    g_cities[cityIndex].baseRecruitableMen = 0;
                    g_curRecruitableMen = 0;
                    UpdateCrewAndCargoAllocation(0, 0);
                    PlayTownSceneAnimation(TAVERN_ANIM_RECRUITS_ACCEPT);
                    StopDialogSounds();
                    QueuePlaySound2D(S2D_Tavern_Tav_CrewAccept, -1, -1, -1, &g_tavernRecruitsSpeech, -1.0f, -1);
                    g_tavernRecruitResult = TAVERN_RECRUITS_JOINED;
                    joined = true;
                } else {
                    PlayTownSceneAnimation(TAVERN_ANIM_RECRUITS_DECLINE);
                    StopDialogSounds();
                    QueuePlaySound2D(S2D_Tavern_Tav_CrewDecline, -1, -1, -1, &g_tavernRecruitsSpeech, -1.0f, -1);
                    g_tavernRecruitResult = TAVERN_RECRUITS_DECLINED;
                }
                g_sceneEndsBoxWait = SCENE_BOX_WAIT_ANIMATION;
                g_strBuffer[0] = '\0';
                ShowTavernBox(g_hudWidth / 6, g_hudHeight / 16, s_tavernSceneWaitMs);
                StopDialogSounds();
                g_sceneEndsBoxWait = SCENE_BOX_WAIT_NONE;
                animation = TAVERN_ANIM_AFTER_RECRUITS;
                if (joined) {
                    StopDialogSounds();
                    QueuePlaySound2D(S2D_Tavern_Tav_CrewExit, -1, -1, -1, &g_tavernRecruitsSpeech, -1.0f, -1);
                }
            }
        } else if (command == TC_Person + TS_MysteriousTraveler) {
            if (!(g_talkedToInTavern & TP_MysteriousTraveler)) {
                g_talkedToInTavern |= TP_MysteriousTraveler;
                int mapPrice = (g_difficulty + 2) * s_tavernMapPriceUnit;
                if (g_mapQuests[MQ_BuriedTreasure].xPosLo != 0 &&
                    g_mapQuests[MQ_BuriedTreasure].topPirate > s_tavernCheapMapPirateRank) {
                    mapPrice /= 2;
                }
                int travelerAnimation;
                if (g_player.stock[GT_Gold] >= mapPrice && !(g_cityStats[cityIndex].flags & CF_TravelerSoldMap) &&
                    ((g_mapQuests[MQ_BuriedTreasure].flags & MAP_QUEST_MISSING_PIECES) ||
                     g_mapQuests[MQ_BuriedTreasure].xPosLo == 0) &&
                    rand1((g_player.stock[GT_Gold] < s_tavernMapOfferPoorGold) + 2) != 0) {
                    if (g_mapQuests[MQ_BuriedTreasure].xPosLo == 0) {
                        GiveMapPiece(MQ_BuriedTreasure, g_cityStats[cityIndex].xPosLo, g_cityStats[cityIndex].yPosLo,
                                     MAP_PIECE_START, false);
                        if (g_mapQuests[MQ_BuriedTreasure].topPirate == -1) {
                            g_mapQuests[MQ_BuriedTreasure].xPosLo = 0;
                            goto travelerOffers;
                        }
                        g_textFormatter.SetText("A mysterious traveler offers to sell you part of a secret map "
                                                "showing the location of the pirate @TOP10's buried treasure for @NUM "
                                                "\x01.\n I'll take it.\n No, thanks.\n",
                                                g_topPirateNames[g_mapQuests[MQ_BuriedTreasure].topPirate], mapPrice);
                    } else {
                        g_textFormatter.SetText("A mysterious traveler offers to sell you an additional part of a "
                                                "secret map showing the location of @TOP10's buried treasure for @NUM "
                                                "\x01.\n I'll take it.\n No, thanks.\n",
                                                g_topPirateNames[g_mapQuests[MQ_BuriedTreasure].topPirate], mapPrice);
                    }
                    WordWrap(56, 0);
                    PlayTownSceneAnimation(TAVERN_ANIM_TRAVELER_OFFER_MAP);
                    SetTavernLighting(TAVERN_LIGHTS_TRAVELER);
                    if (ShowTavernBox(g_hudWidth / 16, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT) == TAVERN_CHOICE_BUY) {
                        StopDialogSounds();
                        g_player.stock[GT_Gold] -= mapPrice;
                        GiveMapPiece(MQ_BuriedTreasure, g_cityStats[cityIndex].xPosLo, g_cityStats[cityIndex].yPosLo,
                                     MAP_PIECE_GIVE, false);
                        g_cityStats[cityIndex].flags = g_cityStats[cityIndex].flags | CF_TravelerSoldMap;
                        travelerAnimation = TAVERN_ANIM_TRAVELER_BUY_MAP;
                    } else {
                        StopDialogSounds();
                        if (g_mapQuests[MQ_BuriedTreasure].flags == MAP_QUEST_MISSING_PIECES) {
                            g_mapQuests[MQ_BuriedTreasure].xPosLo = 0;
                        }
                        travelerAnimation = TAVERN_ANIM_TRAVELER_DECLINE_MAP;
                    }
                } else {
                    if (g_player.stock[GT_Gold] < 0) {
                        goto travelerDone;
                    }
                travelerOffers:
                    int item;
                    int price;
                    do {
                        PlayTownSceneAnimation(TAVERN_ANIM_TRAVELER_OFFER_ITEM);
                        SetTavernLighting(TAVERN_LIGHTS_TRAVELER);
                        if (rand() % 3 == 0) {
                            goto travelerNews;
                        }
                        int raymondoMission = GetClosestCityMission(-1, BMT_VillainRoaming, MT_DefeatRaymondo);
                        if (rand() % 3 == 0 && raymondoMission <= 0 &&
                            g_player.stock[GT_Gold] >= s_tavernFamilyNewsPrice &&
                            g_player.nRelativesFound < s_tavernLostRelatives &&
                            (g_mapQuests[MQ_LostRelative].xPosLo == 0 ||
                             (g_mapQuests[MQ_LostRelative].flags & MAP_QUEST_MISSING_PIECES))) {
                            goto travelerFamily;
                        }
                        price = (GetCityProsperity(cityIndex) / 10 + 5) * (g_difficulty + 2) * s_tavernItemPriceUnit;
                        item = g_curSpecialItemOffered;
                        while (g_player.specialItems[item] == IL_Advanced && rand() % 100 != 0) {
                            item = rand() % SPECIAL_ITEM_COUNT;
                        }
                        if (g_player.specialItems[IT_Jewelry] == 0 &&
                            (g_cities[cityIndex].romanceProgress == RP_DancedWell || rand() % 3 == 0)) {
                            item = IT_Jewelry;
                        }
                    } while (g_player.specialItems[item] >= IL_Advanced);
                    {
                        int cost = price * s_tavernBetterItemPriceFactor;
                        if (g_player.specialItems[item] == 0) {
                            cost = price;
                            g_textFormatter.SetText("A mysterious traveler offers to sell you @APROP1. '@PCNAME, "
                                                    "@PROP3 and can be yours for only @NUM gold pieces.' ",
                                                    item, g_playerName, item, cost);
                        } else {
                            g_textFormatter.SetText("A mysterious traveler offers to sell you @APROP2. '@PCNAME, "
                                                    "@PROP3 and can be yours for only @NUM gold pieces.' ",
                                                    item, g_playerName, item, cost);
                        }
                        if (g_player.stock[GT_Gold] < cost) {
                            g_textFormatter.AppendText("Unfortunately you only have @NUM gold pieces.\n",
                                                       g_player.stock[GT_Gold]);
                        } else {
                            g_textFormatter.AppendText("(You currently have @NUM \x01.)\n", g_player.stock[GT_Gold]);
                            g_textFormatter.AppendText(" I'll take it.\n That's too much for me.\n");
                        }
                        WordWrap(48, 0);
                        SetMessagePicture(item + g_player.specialItems[item] * SPECIAL_ITEM_COUNT + PIC_ITEM,
                                          s_tavernPictureNoFlag);
                        PlayTownSceneAnimation(TAVERN_ANIM_TRAVELER_OFFER_ITEM);
                        if (ShowTavernBox(g_hudWidth / 6, 8, MESSAGE_BOX_NO_TIMEOUT) == TAVERN_CHOICE_BUY) {
                            StopDialogSounds();
                            AddLogEvent(LE_PlayerGotItem, item, g_player.specialItems[item], 0);
                            g_player.stock[GT_Gold] -= cost;
                            g_topPirates[0].uniqueItems++;
                            g_player.specialItems[item]++;
#ifdef PIRATES_DC
                            DcArtifactFavor(item);
#endif
                            travelerAnimation = TAVERN_ANIM_TRAVELER_BUY_ITEM;
                        } else {
                            StopDialogSounds();
                            g_talkedToInTavern |= TP_MysteriousTraveler;
                            travelerAnimation = TAVERN_ANIM_TRAVELER_DECLINE_ITEM;
                        }
                    }
                    goto travelerAnimate;
                travelerNews: {
                    int newsCity;
                    for (int tries = 0; tries < s_tavernNewsTries; ++tries) {
                        newsCity = rand() % MAJOR_CITIES;
                        if (!(g_cityStats[newsCity].flags & CF_DetailsKnown) &&
                            !(g_cityStats[newsCity].flags & CF_Invisible)) {
                            break;
                        }
                    }
                    g_textFormatter.SetText("A mysterious traveler offers to share with you information from his "
                                            "recent visit to @CITYNAME.\n Sure, tell me more.\n Not interested.\n",
                                            g_cityNames[newsCity]);
                    WordWrap(56, 0);
                    PlayTownSceneAnimation(TAVERN_ANIM_TRAVELER_OFFER_SECRET);
                    if (ShowTavernBox(g_hudWidth / 16, 8, MESSAGE_BOX_NO_TIMEOUT) == TAVERN_CHOICE_HEAR_NEWS) {
                        StopDialogSounds();
                        g_cityStats[newsCity].flags = g_cityStats[newsCity].flags | CF_DetailsKnown;
                        ShowMap(g_cityStats[newsCity].xPosLo, g_cityStats[newsCity].yPosLo, s_tavernNewsMapZoom,
                                MAP_MODE_RUN, NULL, false, newsCity);
                        PlayTownSceneAnimation(TAVERN_ANIM_TRAVELER_OFFER_SECRET_IDLE);
                        g_talkedToInTavern |= TP_MysteriousTraveler;
                        goto travelerDone;
                    }
                    StopDialogSounds();
                    g_talkedToInTavern |= TP_MysteriousTraveler;
                    travelerAnimation = TAVERN_ANIM_TRAVELER_DECLINE_SECRET;
                    goto travelerAnimate;
                }
                travelerFamily: {
                    g_textFormatter.SetText("I have heard amazing news of your family which I will reveal to you for "
                                            "1000 \x01.\n Tell me more.\n I'm not interested.\n");
                    WordWrap(56, 0);
                    PlayTownSceneAnimation(TAVERN_ANIM_TRAVELER_OFFER_SECRET);
                    if (ShowTavernBox(g_hudWidth / 16, 8, MESSAGE_BOX_NO_TIMEOUT) != TAVERN_CHOICE_HEAR_NEWS) {
                        StopDialogSounds();
                        g_talkedToInTavern |= TP_MysteriousTraveler;
                        travelerAnimation = TAVERN_ANIM_TRAVELER_DECLINE_SECRET;
                        goto travelerAnimate;
                    }
                    StopDialogSounds();
                    int raymondoShip = CreateRaymondoQuest();
                    WordWrap(56, 0);
                    SetMessagePicture(g_player.nRelativesFound + PIC_RELATIVE, s_tavernPictureNoFlag);
                    ShowTavernBox(g_hudWidth / 5, 8, MESSAGE_BOX_NO_TIMEOUT);
                    PlayTownSceneAnimation(TAVERN_ANIM_TRAVELER_BUY_SECRET);
                    StopDialogSounds();
                    int quest = g_missions[g_ships[raymondoShip].missionIndex].villainQuestIndex;
                    if (quest > 0) {
                        UpdateVillainQuestInfo(quest);
                        ShowVillainQuestSummary(quest);
                    }
                    g_player.stock[GT_Gold] -= s_tavernFamilyNewsPrice;
                    goto travelerDone;
                }
                }
            travelerAnimate:
                PlayTownSceneAnimation(travelerAnimation);
            travelerDone:
                g_sceneEndsBoxWait = SCENE_BOX_WAIT_ANIMATION;
                g_strBuffer[0] = '\0';
                unsigned int timeoutMs = s_tavernSceneWaitMs;
                if (g_townSceneAnimation == TAVERN_ANIM_TRAVELER_OFFER_SECRET_IDLE) {
                    timeoutMs = s_tavernNewsWaitMs;
                    g_pendingScreenFlash = s_tavernFlashWhenBoxCloses;
                }
                ShowTavernBox(g_hudWidth / 6, g_hudHeight / 16, timeoutMs);
                StopDialogSounds();
                g_sceneEndsBoxWait = SCENE_BOX_WAIT_NONE;
                animation = TAVERN_ANIM_AFTER_TRAVELER;
            }
        } else if (command == TC_Leave) {
            PlayMenuSound(MNS_Back);
            strcpy(g_townSceneDialogText, "");
            g_townSceneTextPending = 1;
            g_clickRegionCount = 0;
            PlayTownSceneAnimation(TOWN_ANIM_NONE);
            PlayTownSceneAnimation(animation);
            g_textFormatter.SetText("'Good day, lads.'\n");
            ShowTavernBox(g_hudWidth / 3, g_hudHeight / 12, s_tavernLeaveMs);
            StopDialogSounds();
#ifdef PIRATES_MODERN
            // Scene fades: the tavern's last frame fades out over the town card (render/TimedEffects.h); not after a
            // lost duel (the jump below), whose last frame is the duel's. Vanilla cuts.
            CaptureSceneFade();
#endif
        leaveTavern:
            EndTownScene();
            g_clickRegionCount = 0;
            StopTavernSounds(false, true);
            return;
        }
        PlayTownSceneAnimation(TOWN_ANIM_IDLE);
    }
}
