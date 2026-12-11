#include "town/Governor.h"
#include "dc/DcVenice.h"

#include <stdlib.h>
#include <string.h>

#include "audio/GameAudio.h"
#include "audio/TownSounds.h"
#include "core/Angles.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "dance/Dance.h"
#include "duel/Duel.h"
#include "game/Challenge.h"
#include "game/CrewAllocation.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/CityQueries.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "quest/DeliveryMissions.h"
#include "quest/Missions.h"
#include "quest/TreasureMaps.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/Sky.h"
#include "sailing/MoveShip.h"
#include "sailing/ShipNavigation.h"
#include "scene/PlunderScene.h"
#include "scene/TownInterior.h"
#include "scene/WeddingAndLostCity.h"
#include "terrain/LandscapeConfig.h"
#include "town/TownMenu.h"
#include "town/Tavern.h"
#include "town/TownGossip.h"
#include "town/TownLeaders.h"
#include "ui/MapScreen.h"
#include "ui/MessageBox.h"

// The governor's animations (PlayTownSceneAnimation), named after their sequences in the governor's .kfm.
enum eGovernorAnimation {
    GOVERNOR_ANIM_GREETING = 1000,
    GOVERNOR_ANIM_RESCUED = 1005,         // his daughter brought back
    GOVERNOR_ANIM_LETTER = 1010,          // a letter of marque
    GOVERNOR_ANIM_WAR = 1020,             // the nation's wars and treaties
    GOVERNOR_ANIM_MAP = 1030,
    GOVERNOR_ANIM_PLUCK_PRIZES = 1040,    // a ship to prey on; also the fencing master's offer
    GOVERNOR_ANIM_CONGRATS = 1060,
    GOVERNOR_ANIM_PROMOTE = 1070,         // a promotion above a letter of marque
    GOVERNOR_ANIM_RESCUE_PLEA = 1080,
    GOVERNOR_ANIM_RESCUE_ACCEPT = 1086,
    GOVERNOR_ANIM_RESCUE_DECLINE = 1088,
    GOVERNOR_ANIM_AT_PEACE = 1090,        // played for a price named and for an estate granted
    GOVERNOR_ANIM_EXIT_DAUGHTER = 1478,   // the player leaves, the daughter in the room
    GOVERNOR_ANIM_EXIT = 1498,
};

// How the visit ends: no farewell (the daughter or a closing animation has ended the scene), the governor's with
// the daughter not come in, or with her in the room.
enum eGovernorFarewell {
    GOVERNOR_FAREWELL_NONE = -1,
    GOVERNOR_FAREWELL_ALONE = 0,
    GOVERNOR_FAREWELL_DAUGHTER = 1,
};

// The options of the visit's questions, as the box returns them.
enum eLetterChoice {
    LETTER_CHOICE_PAY = 0,       // "That seems reasonable."
    LETTER_CHOICE_PASS = 1,      // "I'll pass."
};
enum eFencingChoice {
    FENCING_CHOICE_SCRATCH = 0,  // "No, it is but a scratch."
    FENCING_CHOICE_PRACTICE = 1,
};
enum eBallChoice {
    BALL_CHOICE_ACCEPT = 0,
    BALL_CHOICE_RETREAT = 1,     // "Beat a hasty retreat."
};
enum eJewelryChoice {
    JEWELRY_CHOICE_GIVE = 0,     // "I just happen to have ..." (or "I hope that I shall" without one)
};
enum eSuitorChoice {
    SUITOR_CHOICE_FIGHT = 0,     // "Have no fear madam, I will deal with him quickly."
};
enum eRescueChoice {
    RESCUE_CHOICE_DECLINE = 0,   // "That's a real shame." (CreateMendozaQuest's options)
    RESCUE_CHOICE_ACCEPT = 1,
};
enum eProposalChoice {
    PROPOSAL_CHOICE_ASK = 0,     // "Sir, I ask for your daughter's hand in marriage."
};
enum eEscortChoice {
    ESCORT_CHOICE_ESCORT = 0,    // "I will escort it personally."
};

// The level of her gift after a dance, by the dance's score: at least this much for each level (more than this for
// level 1).
enum {
    DANCE_GIFT_SCORE_LEVEL1 = 50,
    DANCE_GIFT_SCORE_LEVEL2 = 100,
    DANCE_GIFT_SCORE_LEVEL3 = 150,
    DANCE_GIFT_SCORE_LEVEL4 = 250,
    DANCE_GIFT_SCORE_LEVEL5 = 500,
};

static const float s_governorBoxAnchor = -0.5f;
static const int s_governorWaitTimeout = 9999;
static const int s_governorWeddingTimeout = 99999;
static const int s_governorDaughterTop = 8;
// The log events the governor looks back over for the player's deeds (pleasing, then offending), at most two told.
static const int s_governorPleasedEvents = 15;
static const int s_governorOffendedEvents = 16;
static const int s_governorMaxEventsTold = 2;
// A letter of marque costs 250 gold, doubled for each other nation's commission the player holds, less 250 for
// each point of favor, at most 5000; with disfavor, 1000 for each point to be forgiven. Free on the easiest level.
static const int s_governorLetterBaseCost = 250;
static const int s_governorLetterCostPerFavor = 250;
static const int s_governorLetterMaxCost = 5000;
static const int s_governorPardonCostPerDisfavor = 1000;
static const int s_governorFavorForLetter = 3;  // the letter is given unasked
static const int s_governorAcresPerFavor = 50;
// Above these the governor's hopes for the player's promotion are less vague (standing is negative until then).
static const int s_promotionSomedayBelow = -5;
static const int s_promotionWellOnWayBelow = -2;
static const int s_governorMapReach = 250;
static const int s_governorShortDistance = 30;
static const int s_governorMapWaitMs = 500;
static const int s_governorBlockadeMinDistance = 8;
static const int s_governorShipClasses = 9;  // the ship types are three tiers of nine classes
static const int s_governorShipTiers = 3;
static const int s_governorBrigManeuverability = 2;
static const int s_governorTraderManeuverability = 1;
static const int s_governorTraderCargo = 10;
static const int s_governorTraderGold = 500;
static const int s_governorTraderGoldSpread = 100;
static const int s_governorTraderHeadStart = 150;  // MoveShip calls
// g_tavernHighlightMask's bit that sets the study's props (the butler) going.
static const int s_governorHighlightProps = 0x1000;
static const int s_governorDeliveryReach = 154;
// The landscape manager's streaming interval: set to it, the landscape streams at its next update.
static const unsigned int s_governorLandscapeStreamingInterval = 10;
// The duels in the garden: the player's fighting level, the fencing master's, and the fiance's before her beauty.
static const int s_governorDuelPlayerLevel = 4;
static const int s_fencingMasterLevel = 2;
static const int s_fianceBaseLevel = 3;
static const int s_governorDuelNoCrew = -1;           // Duel: no crews fighting around the duel
static const int s_governorDuelNoPirateCaptain = -1;
// SetMessagePicture's nation for a picture without a flag.
static const int s_governorPictureNoFlag = 4;
static const float s_governorMusicFade = 2.0f;
static const float s_governorFirstWeddingFade = 1.0f;
static const float s_governorWeddingFade = 8.0f;
static const int s_daughterRescueDanceScore = 500;
static const int s_daughterJewelryDanceScore = 250;
static const int s_daughterGiftScorePerLevel = 100;
static const int s_daughterMinGift = 1;
static const int s_daughterMaxGift = 5;
static const int s_daughterMaxLostCityMaps = 4;
// The stylish hat that makes up for too low a rank for the ball: at least this level, at most her beauty.
static const int s_daughterHatLevelMin = 1;
static const int s_daughterHatLevelMax = 2;

// In the English languages the lists run on in a sentence; the others put each item on a line.
static __forceinline bool GovernorListsRunOn()
{
    return g_textFormatter.m_language >= LANGUAGE_ENGLISH_US && g_textFormatter.m_language <= LANGUAGE_ENGLISH_LAST;
}

// The player's rank with the nation, as the governor reads it (a byte of the 16-bit entry).
static __forceinline unsigned char RankWith(int nation)
{
    return (unsigned char)g_player.promotions[nation];
}

// g_warPeace is by nation, then the other nation, eight of each.
static __forceinline eWarPeace RelationOf(int nation, int other)
{
    return g_warPeace[nation * 8 + other];
}

#ifdef PIRATES_MODERN
// Gameplay fix (FIX_AllegiancePledge): the allegiance follows only a promotion to a rank above every other, so ranks
// tied at the top (Duke with every crown, at the end) hold it where it was for good. A governor may offer his crown's
// allegiance to a player with a rank there as high as any he holds and no more favour with another crown.
static bool CanPledgeAllegiance(int nation)
{
    if (nation < NAT_Spanish || nation > NAT_Dutch || nation == g_player.allegiance || RankWith(nation) == R_None) {
        return false;
    }
    for (int other = NAT_Spanish; other <= NAT_Dutch; ++other) {
        if (other != nation && (RankWith(other) > RankWith(nation)
                                || g_player.favorWithNations[other] > g_player.favorWithNations[nation])) {
            return false;
        }
    }
    return true;
}

enum {
    PLEDGE_CHOICE_YES = 0,  // "Yes, I will serve the ... crown."
};
#endif

// The nations a governor lists as enemies or allies (Director's Cut: all eight owners).
#ifdef PIRATES_DC
#define GOVERNOR_LIST_NATIONS (DcAllNations() ? NATION_SLOTS : NAT_Pirate)
#else
#define GOVERNOR_LIST_NATIONS NAT_Pirate
#endif

static __forceinline int ShowGovernorBox(int x, int y, unsigned int timeoutMs)
{
    return ShowMessageBox(x, y, "", 0, timeoutMs, (MessageBoxSceneFn)DrawTownScene, NULL, -1, false, false);
}

// The town scene's sounds for the city last visited, by its nation and its daughter's beauty.
static __forceinline void StartGovernorSceneSounds(bool newMusic)
{
    StartMansionSounds(g_cityStats[g_lastCityVisited].nation, g_cities[g_lastCityVisited].daughterBeauty % 4, newMusic);
}

static __forceinline void RestoreTownCamera()
{
    if (g_townSceneModels[TSC_CAMERA] == 0) {
        PopCamera();
    } else {
        PushModelCamera(g_townSceneModels[TSC_CAMERA], "Camera All");
    }
}

void SpeakToLeader(int cityIndex)
{
    ForgetSound2D(&g_governorSpeech);
    CityStats& stats = g_cityStats[cityIndex];
    City& town = g_cities[cityIndex];
    if (stats.type == CT_PirateHaven) {
        SpeakToPirateCaptain(cityIndex);
        return;
    }
    if (stats.type == CT_Settlement) {
        SpeakToMayor(cityIndex);
        return;
    }
    if (stats.nation == NAT_Jesuit) {
        SpeakToAbbot(cityIndex);
        return;
    }
    if (stats.nation == NAT_Indian) {
        SpeakToIndianChief(cityIndex);
        return;
    }
#ifdef PIRATES_DC
    if (stats.nation > NAT_Dutch && !(stats.nation == NAT_Venice && IsDcEnabled(DC_Venice))) {
        return;
    }
#else
    if (stats.nation > NAT_Dutch) {
        return;
    }
#endif

    StartGovernorSceneSounds(false);
    g_gameFlags |= GF_InTownScene;
    int romance = town.romanceProgress;
    g_tavernHighlightMask = 0;
    SetTownSceneText("", 1);
    BeginTownScene(TOWN_SCENE_MANSION, cityIndex);
    int farewell;
    int atWarMask;
    int enemies;
    int enemyCity;
    int enemyDistance;
    // The player's deeds the governor praised; later what the daughter's gift returned. Either keeps the nation's
    // errand from being offered.
    int rewarded;
    int standing;
    int beauty;
    int danceRank;
#ifdef PIRATES_MODERN
    bool promoted = false;  // ResetFavorOnPromotion
#endif

    if (romance == RP_Rescued) {
        PlayTownSceneAnimation(GOVERNOR_ANIM_RESCUED);
#ifdef PIRATES_DC
        // The kidnapper need not have been Mendoza (DC_VillainPools).
        g_textFormatter.SetText(IsDcEnabled(DC_VillainPools)
                                    ? "'Father, brave @RANK @PCNAME has rescued me from that vile kidnapper!'\n"
                                    : "'Father, brave @RANK @PCNAME has rescued me from the evil Colonel Mendoza!'\n",
                                RankWith(stats.nation), g_playerName);
#else
        g_textFormatter.SetText("'Father, brave @RANK @PCNAME has rescued me from the evil Colonel Mendoza!'\n",
                          RankWith(stats.nation), g_playerName);
#endif
        WordWrap(48, 0);
        ShowGovernorBox(g_hudWidth / 8, s_governorDaughterTop, MESSAGE_BOX_NO_TIMEOUT);
        StopTownDialogSounds();
        town.totalDanceScore += s_daughterRescueDanceScore;
        town.romanceProgress++;
        town.playerFavor++;
        AddLogEvent(LE_PlayerRescuedDaughter, cityIndex, 0, 0);
        if (g_player.nLostCitiesFound < s_daughterMaxLostCityMaps) {
            g_textFormatter.SetText("'I have an amazing story to tell you, my love. ");
            g_textFormatter.AppendText("While held captive I managed to obtain this piece of a map to the legendary lost "
                                 "city of the @LOSTCITY! ",
                                 (int)g_player.nLostCitiesFound);
            g_textFormatter.AppendText("I will trust it to you for safekeeping.'\n");
            WordWrap(56, 0);
            g_pendingScreenFlash = s_governorBoxAnchor;
            PlayTownSceneAnimation(DAUGHTER_ANIM_REWARD_INFO);
            ShowGovernorBox(g_hudWidth / 8, s_governorDaughterTop, MESSAGE_BOX_NO_TIMEOUT);
            StopTownDialogSounds();
            GiveMapPiece(MQ_LostCity, stats.xPosLo, stats.yPosLo, 1, 0);
        }
        if (!(g_gameFlags & GF_Married)) {
            g_textFormatter.SetText("'Father, I have much to tell you. However, I believe when @RANK @PCNAME returns he will "
                              "have a very important question to ask you!'\n",
                              RankWith(stats.nation), g_playerName);
            WordWrap(48, 0);
            g_pendingScreenFlash = s_governorBoxAnchor;
            PlayTownSceneAnimation(DAUGHTER_ANIM_RING_REQUEST);
            ShowGovernorBox(g_hudWidth / 8, s_governorDaughterTop, MESSAGE_BOX_NO_TIMEOUT);
            StopTownDialogSounds();
        }
        farewell = GOVERNOR_FAREWELL_DAUGHTER;
        goto sayFarewell;
    }

    PlayTownSceneAnimation(GOVERNOR_ANIM_GREETING);
    g_textFormatter.SetText("My dear @RANK @PCNAME, please come in...\n", RankWith(stats.nation), g_playerName);
    WordWrap(48, 0);
    g_pendingScreenFlash = s_governorBoxAnchor;
    ShowGovernorBox(g_hudWidth / 8, g_hudHeight / 12, MESSAGE_BOX_NO_TIMEOUT);
    StopTownDialogSounds();

    // The nation's wars and treaties.
    {
        const char* format;
        if (GovernorListsRunOn()) {
            if (RankWith(stats.nation) == R_None) {
                format = "You may be interested to know that we are at War with ";
            } else {
                format = "As you know we are at War with ";
            }
        } else if (RankWith(stats.nation) == R_None) {
            format = "You may be interested to know that we are at War with:";
        } else {
            format = "As you know we are at War with:";
        }
        g_textFormatter.SetText(format);
        atWarMask = 0;
        int warCount = 0;
        for (int other = 0; other < GOVERNOR_LIST_NATIONS; ++other) {
            if (RelationOf(stats.nation, other) == WP_War) {
                atWarMask |= 1 << other;
                warCount++;
            }
        }
        enemies = 0;
        for (int other = 0; other < GOVERNOR_LIST_NATIONS; ++other) {
            if (RelationOf(stats.nation, other) == WP_War) {
                if (!GovernorListsRunOn()) {
                    strcat(g_strBuffer, "\n- ");
                } else if (enemies != 0) {
                    if (enemies == warCount - 1) {
                        g_textFormatter.AppendText(" and ");
                    } else {
                        strcat(g_strBuffer, ", ");
                    }
                }
                switch (other) {
                    case NAT_Spanish:
                        g_textFormatter.AppendText("the evil Spanish");
                        break;
                    case NAT_English:
                        g_textFormatter.AppendText("the perfidious English");
                        break;
                    case NAT_French:
                        g_textFormatter.AppendText("the slimy French");
                        break;
                    case NAT_Dutch:
                        g_textFormatter.AppendText("the greedy Dutch");
                        break;
#ifdef PIRATES_DC
                    default:
                        g_textFormatter.AppendText(DcEnemyTitle(other));
                        break;
#endif
                }
                enemies++;
            }
        }
        if (enemies == 0) {
            if (RankWith(stats.nation) == R_None) {
                g_textFormatter.SetText("You may be interested to know that we are at peace with our neighbors.");
            } else {
                g_textFormatter.SetText("As you know we are at peace with our neighbors.");
            }
        } else if (GovernorListsRunOn()) {
            strcat(g_strBuffer, ".");
        } else {
            strcat(g_strBuffer, "\n");
        }
        int treatyCount = 0;
        for (int other = 0; other < GOVERNOR_LIST_NATIONS; ++other) {
            if (RelationOf(stats.nation, other) == WP_PeaceTreaty) {
                treatyCount++;
            }
        }
        int treaties = 0;
        for (int other = 0; other < GOVERNOR_LIST_NATIONS; ++other) {
            if (RelationOf(stats.nation, other) == WP_PeaceTreaty) {
                if (GovernorListsRunOn()) {
                    if (treaties == 0) {
                        g_textFormatter.AppendText(" We have a peace treaty with ");
                    } else if (treaties == treatyCount - 1) {
                        g_textFormatter.AppendText(" and ");
                    } else {
                        strcat(g_strBuffer, ", ");
                    }
                } else {
                    if (treaties == 0) {
                        g_textFormatter.AppendText("We have a peace treaty with:");
                    }
                    strcat(g_strBuffer, "\n- ");
                }
                g_textFormatter.AppendText("the @NATIONALITY", other);
                treaties++;
            }
        }
        if (GovernorListsRunOn() && treaties != 0) {
            strcat(g_strBuffer, ".");
        }
        strcat(g_strBuffer, "\n");
        WordWrap(48, 0);
        PlayTownSceneAnimation(GOVERNOR_ANIM_WAR);
        g_pendingScreenFlash = s_governorBoxAnchor;
        ShowGovernorBox(g_hudWidth / 12, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT);
        StopTownDialogSounds();
    }

    // The nearest enemy port among the major cities.
    enemyCity = -1;
    enemyDistance = ANY_DISTANCE;
    for (int other = 0; other < MAJOR_CITIES; ++other) {
        if (!(g_cityStats[other].flags & (CF_Invisible | CF_NoHarbour))) {
            int distance = GetRoughDistanceBetweenCities(cityIndex, other);
            if (distance < enemyDistance && RelationOf(stats.nation, g_cityStats[other].nation) == WP_War &&
                (g_cityStats[other].flags & CF_HasPort)) {
                enemyCity = other;
                enemyDistance = distance;
            }
        }
    }

    // What the player did lately that pleased the nation, and what offended it.
    {
        rewarded = 0;
        if (GovernorListsRunOn()) {
            g_textFormatter.SetText("I understand that recently ");
        } else {
            g_textFormatter.SetText("I understand that recently:\n");
        }
        int told = -1;
        for (int event = g_logEventCount - 1; event > g_logEventCount - s_governorPleasedEvents; --event) {
            if (event <= 0 || rewarded >= s_governorMaxEventsTold) {
                break;
            }
            if ((g_eventLog[event].pleased & (1 << stats.nation)) &&
                (told == -1 || g_eventLog[event].type != g_eventLog[told].type ||
                 g_eventLog[event].arg1 != g_eventLog[told].arg1)) {
                if (GovernorListsRunOn() && rewarded != 0) {
                    g_textFormatter.AppendText(" and ");
                }
                DescribeLogEvent(event);
                rewarded++;
                told = event;
            }
        }
        if (rewarded != 0 && GovernorListsRunOn()) {
            strcat(g_strBuffer, ". ");
        }
        unsigned char rank = RankWith(stats.nation);
#ifdef PIRATES_MODERN
        // PromotionDifficulty: the requirement (the Duke's included) multiplied; NoGovernorDiscount: the town's own
        // favour left out.
        int required = (rank + 1) * (rank + 1) / 2 + g_player.promotions[stats.nation];
        if (g_player.promotions[stats.nation] == R_Duke) {
            required -= R_Duke;
        }
        standing = g_player.favorWithNations[stats.nation] - required * g_promotionDifficulty;
        if (!g_bNoGovernorDiscount) {
            standing += town.playerFavor;
        }
        farewell = GOVERNOR_FAREWELL_ALONE;
#else
        standing = g_player.favorWithNations[stats.nation] - (rank + 1) * (rank + 1) / 2 -
                   g_player.promotions[stats.nation] + town.playerFavor;
        farewell = GOVERNOR_FAREWELL_ALONE;
        if (g_player.promotions[stats.nation] == R_Duke) {
            standing += R_Duke;
        }
#endif
        if (RankWith(stats.nation) == R_None) {
            standing = 0;
        }
        if (rewarded != 0) {
            g_textFormatter.AppendText("Excellent! The King will be pleased.");
            rank = RankWith(stats.nation);
            if (rank < R_Duke && standing < 0) {
                if (standing < s_promotionSomedayBelow) {
                    g_textFormatter.AppendText(" Someday you might be promoted to @RANK.", rank + 1);
                } else if (standing < s_promotionWellOnWayBelow) {
                    g_textFormatter.AppendText(" You're well on your way to the rank of @RANK.", rank + 1);
                } else {
                    g_textFormatter.AppendText(" Soon you will be promoted to @RANK.", rank + 1);
                }
            }
            strcat(g_strBuffer, "\n");
            PlayTownSceneAnimation(GOVERNOR_ANIM_CONGRATS);
            WordWrap(52, 0);
            g_pendingScreenFlash = s_governorBoxAnchor;
            ShowGovernorBox(g_hudWidth / 12, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT);
            StopTownDialogSounds();
        }
        if (standing <= 0) {
            const char* format;
            if (GovernorListsRunOn()) {
                if (rewarded != 0) {
                    format = "However, it has also come to my attention that ";
                } else {
                    format = "I am troubled to hear that recently ";
                }
            } else if (rewarded != 0) {
                format = "However, it has also come to my attention that:\n";
            } else {
                format = "I am troubled to hear that recently:\n";
            }
            g_textFormatter.SetText(format);
            int offences = 0;
            for (int event = g_logEventCount - 1; event > g_logEventCount - s_governorOffendedEvents; --event) {
                if (event <= 0 || offences >= s_governorMaxEventsTold) {
                    break;
                }
                if (g_eventLog[event].offended & (1 << stats.nation)) {
                    if (GovernorListsRunOn() && offences != 0) {
                        g_textFormatter.AppendText(" and ");
                    }
                    DescribeLogEvent(event);
                    offences++;
                }
            }
            if (offences != 0) {
                if (GovernorListsRunOn()) {
                    strcat(g_strBuffer, ". ");
                }
                g_textFormatter.AppendText(" Such offenses will not go unpunished!\n");
                WordWrap(52, 0);
                g_pendingScreenFlash = s_governorBoxAnchor;
                ShowGovernorBox(g_hudWidth / 12, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT);
                StopTownDialogSounds();
            }
        }
    }

    // A letter of marque, or a promotion and an estate.
    if (g_player.promotions[stats.nation] >= R_Duke) {
        goto grantEstate;
    }
#ifdef PIRATES_MODERN
    if (RankWith(stats.nation) == R_None &&
        g_player.favorWithNations[stats.nation] >= s_governorFavorForLetter * g_promotionDifficulty) {
#else
    if (RankWith(stats.nation) == R_None && g_player.favorWithNations[stats.nation] >= s_governorFavorForLetter) {
#endif
        g_player.promotions[stats.nation]++;
    }
    if (standing < 0 && RankWith(stats.nation) != R_None) {
        goto fencingMaster;
    }
    if (enemies == 0 && RankWith(stats.nation) == R_None) {
        goto fencingMaster;
    }
    if (RankWith(stats.nation) == R_None) {
        int cost = 0;
        for (int other = 0; other <= NAT_Dutch; ++other) {
            if (other != stats.nation && RankWith(other) != R_None) {
                cost += cost == 0 ? s_governorLetterBaseCost : cost;
            }
        }
        if (g_difficulty == DIF_Apprentice) {
            cost = 0;
        }
        g_textFormatter.SetText("I am pleased to offer a Letter of Marque which authorizes you to plunder and sink the ships "
                          "of our enemies!");
        short favor = g_player.favorWithNations[stats.nation];
        if (favor < 0) {
            cost = favor * -s_governorPardonCostPerDisfavor;
            g_textFormatter.AppendText(" A discreet payment of @NUM gold pieces will allow us to forgive your previous "
                                 "offenses against the @NATIONALITY crown.\n 'That seems reasonable.'\n 'I'll pass.'\n",
                                 cost, (int)stats.nation);
        } else {
            cost -= favor * s_governorLetterCostPerFavor;
            if (cost < 0) {
                cost = 0;
            } else if (cost > s_governorLetterMaxCost) {
                cost = s_governorLetterMaxCost;
            }
            if (cost != 0) {
                g_textFormatter.AppendText(" The cost of this valuable document is a mere @NUM gold pieces.\n 'That seems "
                                     "reasonable.'\n 'I'll pass.'",
                                     cost);
            }
            strcat(g_strBuffer, "\n");
        }
        if (cost != 0) {
            PlayTownSceneAnimation(GOVERNOR_ANIM_AT_PEACE);
        } else {
            PlayTownSceneAnimation(RankWith(stats.nation) > R_LetterOfMarque ? GOVERNOR_ANIM_PROMOTE : GOVERNOR_ANIM_LETTER);
        }
        WordWrap(48, 0);
        if (g_player.stock[GT_Gold] >= cost) {
            g_pendingScreenFlash = s_governorBoxAnchor;
            int choice = ShowGovernorBox(g_hudWidth / 12, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT);
            StopTownDialogSounds();
            if (choice != LETTER_CHOICE_PASS) {
                g_player.stock[GT_Gold] -= cost;
                g_player.promotions[stats.nation]++;
                if (g_difficulty == DIF_Apprentice) {
                    g_player.favorWithNations[stats.nation]++;
                }
                if (atWarMask != 0) {
                    AddLogEvent(LE_PlayerGotPromoted, stats.nation << 4 | RankWith(stats.nation), atWarMask, 0);
                } else {
                    AddLogEvent(LE_PlayerGotPromoted, stats.nation << 4 | RankWith(stats.nation), 0, 0);
                }
            }
        }
        goto nearestEnemy;
    }
    {
        if (g_player.promotions[stats.nation] < R_Duke) {
            g_player.promotions[stats.nation]++;
            g_textFormatter.SetText("In recognition of your service to the @NATIONALITY crown, I am pleased to promote you "
                              "to the rank of @RANK, Congratulations! ",
                              (int)stats.nation, (int)g_player.promotions[stats.nation]);
            g_player.promotionCities[stats.nation] = (short)cityIndex;
            g_textFormatter.AppendText("(@RANKBONUS in @NATIONALITY ports)\n", RankWith(stats.nation), (int)stats.nation);
            town.playerFavor++;
            RedressTownScenePlayer(cityIndex, -1);
            QueuePlaySound2D(S2D_Generic_FameSting, -1, -1, -1, NULL, -1.0f, -1);
            g_topPirates[0].promotionsEarned++;
#ifdef PIRATES_MODERN
            promoted = true;
#endif
        }
        bool highest = true;
        for (int other = 0; other <= NAT_Dutch; ++other) {
            if (other != stats.nation && RankWith(other) >= RankWith(stats.nation)) {
                highest = false;
            }
        }
        if (highest) {
            g_player.allegiance = stats.nation;
        }
        stats.flags = (eCityFlags)(stats.flags | CF_PromotedThisVisit);
        PlayTownSceneAnimation(RankWith(stats.nation) > R_LetterOfMarque ? GOVERNOR_ANIM_PROMOTE : GOVERNOR_ANIM_LETTER);
        WordWrap(48, 0);
        if (g_player.stock[GT_Gold] >= 0) {
            g_pendingScreenFlash = s_governorBoxAnchor;
            ShowGovernorBox(g_hudWidth / 12, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT);
            StopTownDialogSounds();
        }
        AddLogEvent(LE_PlayerGotPromoted, RankWith(stats.nation) | stats.nation << 4, 0, 0);
        g_player.morale++;
    }
grantEstate:
    if (standing > 0) {
        if (town.playerEstate == 0) {
            g_textFormatter.SetText("I am also pleased to grant you an estate of @NUM acres on the outskirts of town.\n",
                              standing * s_governorAcresPerFavor);
        } else {
            g_textFormatter.SetText("I am happy to increase the size of your estate by @NUM acres.\n",
                              standing * s_governorAcresPerFavor);
        }
        town.playerEstate += standing;
        PlayTownSceneAnimation(GOVERNOR_ANIM_AT_PEACE);
        WordWrap(48, 0);
        g_pendingScreenFlash = s_governorBoxAnchor;
        ShowGovernorBox(g_hudWidth / 12, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT);
#ifdef PIRATES_BUGFIX
        // Every other box of the visit stops the dialog sounds it started; this one left them playing.
        StopTownDialogSounds();
#endif
        g_player.favorWithNations[stats.nation] -= standing;
    }
#ifdef PIRATES_MODERN
    // ResetFavorOnPromotion: the estate has taken what was over the requirement; the promotion spends the rest. The
    // favour is a running total (each rank's requirement includes the ones before), so taking the requirement away
    // instead would leave minus the town's favour: a price on the head for a promotion.
    if (g_bResetFavorOnPromotion && promoted && g_player.favorWithNations[stats.nation] > 0) {
        g_player.favorWithNations[stats.nation] = 0;
    }
#endif

nearestEnemy:
#ifdef PIRATES_MODERN
    // The pledge of allegiance (CanPledgeAllegiance): asked once a visit, free; the player's dress follows it.
    if (IsFixEnabled(FIX_AllegiancePledge) && CanPledgeAllegiance(stats.nation)) {
        g_textFormatter.SetText("@RANK @PCNAME, your deeds have not gone unnoticed at court. Would you swear your "
                                "allegiance to the @NATIONALITY crown?\n I would be honored.\n Perhaps another time.\n",
                                RankWith(stats.nation), g_playerName, (int)stats.nation);
        WordWrap(48, 0);
        PlayTownSceneAnimation(GOVERNOR_ANIM_AT_PEACE);
        g_pendingScreenFlash = s_governorBoxAnchor;
        if (ShowGovernorBox(g_hudWidth / 12, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT) == PLEDGE_CHOICE_YES) {
            g_player.allegiance = stats.nation;
            RedressTownScenePlayer(cityIndex, -1);
        }
        StopTownDialogSounds();
    }
#endif
    // A new privateer is shown the nearest enemy port and, sailing for his first nation, a ship to follow there.
    if (enemyCity != -1 && RankWith(stats.nation) == R_LetterOfMarque && enemyDistance < s_governorMapReach) {
        PlayTownSceneAnimation(GOVERNOR_ANIM_MAP);
        const CityStats& enemy = g_cityStats[enemyCity];
        int direction = GetDirectionFromVector(enemy.xPosLo - stats.xPosLo, enemy.yPosLo - stats.yPosLo);
        if (enemyDistance < s_governorShortDistance) {
            g_textFormatter.SetText("As this map will show, the nearest enemy city is the @NATIONALITY city of @CITYNAME, "
                              "which lies a short distance to the @DIRECTION.\n",
                              (int)enemy.nation, g_cityNames[enemyCity], direction);
        } else {
            g_textFormatter.SetText("As this map will show, the nearest enemy city is the @NATIONALITY city of @CITYNAME, "
                              "which lies a long distance to the @DIRECTION.\n",
                              (int)enemy.nation, g_cityNames[enemyCity], direction);
        }
        WordWrap(48, 0);
        ShowGovernorBox(g_hudWidth / 12, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT);
        StopTownDialogSounds();
        g_textFormatter.SetText("Nearest Enemy City: @CITYNAME", g_cityNames[enemyCity]);
        ShowCityRouteOnMap(g_strBuffer, cityIndex, enemyCity);
        Sleep(s_governorMapWaitMs);
        FlushInput();
        if (g_player.allegiance == stats.nation &&
            GetRoughDistanceBetweenCities(enemyCity, cityIndex) > s_governorBlockadeMinDistance &&
            (stats.flags & CF_HasPort)) {
            if (g_difficulty >= DIF_Adventurer) {
                int shipIndex = SpawnShip(cityIndex, ST_Brig);
#ifdef PIRATES_BUGFIX
                // SpawnShip returns -1 when every ship slot is taken; the original fills in g_ships[-1] first.
                if (shipIndex == -1) {
                    goto fencingMaster;
                }
#endif
                Ship& brig = g_ships[shipIndex];
                brig.destinationCity = (short)enemyCity;
                brig.flags = (eShipFlags)(brig.flags | SF_TippedOff);
                brig.career = CAR_Raider;
                brig.maneuverability = s_governorBrigManeuverability;
                brig.startingCity = (short)GetCityNearShip(shipIndex);
                if (shipIndex == -1) {
                    goto fencingMaster;
                }
                GetShipName(shipIndex);
                g_textFormatter.SetText("I am about to send the Brig '@SHIPNAME' to blockade @CITYNAME. Perhaps you would "
                                  "like to tag along and pluck a few @NATIONALITY prizes!\n",
                                  g_sTmpShipName, g_cityNames[enemyCity], (int)enemy.nation);
                SetMessagePicture(PIC_SHIP_CLASS + ST_Brig % s_governorShipClasses, stats.nation);
            } else {
                int shipIndex = SpawnTradeShip(cityIndex);
                if (shipIndex == -1) {
                    goto fencingMaster;
                }
                Ship& trader = g_ships[shipIndex];
                trader.nation = enemy.nation;
                trader.type = (short)(rand() % s_governorShipTiers * s_governorShipClasses + ST_CoastalBarque);
                trader.destinationCity = (short)enemyCity;
                trader.flags = (eShipFlags)(trader.flags | SF_TippedOff);
                int quarter = g_shipTypes[trader.type].maxCrew / 4;
                int extra = quarter > 0 ? rand() % quarter : 0;
                trader.crewCount = (short)(g_shipTypes[trader.type].maxCrew / 4 + extra);
                quarter = g_shipTypes[trader.type].maxCannons / 4;
                extra = quarter > 0 ? rand() % quarter : 0;
                // an even number of cannon
                trader.cannon = (short)((g_shipTypes[trader.type].maxCannons / 4 + extra + 1) & 0xfe);
                int gold = rand() % s_governorTraderGoldSpread;
                trader.stock.normal.spice = s_governorTraderCargo;
                trader.stock.normal.luxuries = s_governorTraderCargo;
                trader.maneuverability = s_governorTraderManeuverability;
                trader.stock.normal.gold += (short)(gold + s_governorTraderGold);
                g_textFormatter.SetText("In fact a juicy @NATIONALITY @SHIPTYPE was seen this morning headed in that "
                                  "direction!\n",
                                  (int)trader.nation, (int)trader.type);
                g_cityLastShipTicks[cityIndex] = g_elapsedGameTicks;
                SetMessagePicture(PIC_SHIP_CLASS + ST_CoastalBarque, enemy.nation);
                g_gameFlags |= GF_PassingTime;
                for (int move = 0; move < s_governorTraderHeadStart; ++move) {
                    MoveShip(shipIndex);
                }
                g_gameFlags &= ~GF_PassingTime;
            }
            PlayTownSceneAnimation(GOVERNOR_ANIM_PLUCK_PRIZES);
            g_pendingScreenFlash = s_governorBoxAnchor;
            WordWrap(40, 0);
            ShowGovernorBox(g_hudWidth / 4, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT);
            StopTownDialogSounds();
            g_tavernHighlightMask = s_governorHighlightProps;
        }
    }

fencingMaster:
    if ((g_gameFlags & GF_LostDuel) && g_difficulty < DIF_Adventurer) {
        g_textFormatter.SetText("I see by the scar on your cheek that you have been wounded in battle. Perhaps a brief "
                          "session with my fencing master will sharpen your skills.");
        g_textFormatter.AppendText("\n No, it is but a scratch.\n Well, practice makes perfect.\n");
        PlayTownSceneAnimation(GOVERNOR_ANIM_PLUCK_PRIZES);
        g_pendingScreenFlash = s_governorBoxAnchor;
        WordWrap(48, 0);
        int choice = ShowGovernorBox(g_hudWidth / 12, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT);
        StopTownDialogSounds();
        if (choice == FENCING_CHOICE_PRACTICE) {
            g_gameFlags |= GF_Practice;
            StopMansionSounds(true);
            PopCamera();
            g_textFormatter.SetText("Instructor");
            DuelOutcome result;
            DuelOutcome outcome =
                *Duel(DST_GardenPool, &result, s_governorDuelNoCrew, s_governorDuelPlayerLevel, s_governorDuelNoCrew,
                      s_fencingMasterLevel, stats.nation, V_None, s_governorDuelNoPirateCaptain, NULL, NULL);
            if (outcome.wonLost == DO_Won) {
                g_gameFlags &= ~GF_LostDuel;
            }
            RestoreTownCamera();
            StartGovernorSceneSounds(true);
            QueuePlayMusic(S2D_Carib_Town_GovMansion_Music, true, s_governorMusicFade, true, -1, -1, -1, NULL, g_townMusicVariant);
            g_gameFlags &= ~GF_Practice;
        }
        g_gameFlags &= ~GF_LostDuel;
    }

    // The governor's daughter: she comes in once a visit, to a player of rank enough for her beauty (less for a
    // romancer), or one with a stylish hat, or one she knows.
    beauty = town.daughterBeauty % 4;
    danceRank = ((g_playerSkill != PS_Romance) + 1) * beauty + 2;
    if (stats.flags & (CF_DeclinedMarriage | CF_DaughterCameThisVisit)) {
        goto governorBusiness;
    }
    if (town.romanceProgress == RP_None && !(stats.flags & CF_PromotedThisVisit) &&
        RankWith(stats.nation) < danceRank) {
        goto governorBusiness;
    }
    stats.flags = (eCityFlags)(stats.flags | CF_DaughterCameThisVisit);
    if (RankWith(stats.nation) != R_Captain && RankWith(stats.nation) < danceRank - 1 &&
        g_player.specialItems[IT_StylishHat] < beauty) {
        goto governorBusiness;
    }
    PlayTownSceneAnimation(DAUGHTER_ANIM_ENTERS);
    if (romance == RP_None || romance == RP_DancedWellAgain || (stats.flags & CF_MarriedDaughter)) {
        // The ball.
        int animation;
        int needed;
        if (RankWith(stats.nation) < danceRank) {
            needed = beauty;
            if (needed < s_daughterHatLevelMin) {
                needed = s_daughterHatLevelMin;
            } else if (needed > s_daughterHatLevelMax) {
                needed = s_daughterHatLevelMax;
            }
            if (g_player.specialItems[IT_StylishHat] < needed) {
                g_textFormatter.SetText("The governor's @BEAUTY daughter enters the room, 'My Mr. @PCNAME, you are quite a "
                                  "handsome young ruffian. Perhaps when you have achieved the rank of @RANK, you could "
                                  "escort me to the grand ball!'\n",
                                  beauty, g_playerName, danceRank);
                animation = DAUGHTER_ANIM_ENTERS;
                goto inviteShown;
            }
        }
        if (g_player.specialItems[IT_StylishHat] != 0) {
            g_textFormatter.SetText("The governor's @BEAUTY daughter enters the room, she admires your stylish clothing and "
                              "invites you to this evening's grand ball. Do you...\n Accept her invitation.\n Beat a "
                              "hasty retreat.\n",
                              beauty);
        } else {
            g_textFormatter.SetText("The governor's @BEAUTY daughter enters the room, she seems quite taken with you and "
                              "invites you to this evening's grand ball. Do you...\n Accept her invitation.\n Beat a "
                              "hasty retreat.\n",
                              beauty);
        }
        animation = DAUGHTER_ANIM_INVITES;
    inviteShown:
        PlayTownSceneAnimation(animation);
        if (stats.flags & CF_MarriedDaughter) {
            g_textFormatter.SetText("'Darling! How wonderful to see you again. Surely you will accompany me to this evening's "
                              "grand ball.' Do you...\n Accept her invitation.\n Beat a hasty retreat.\n",
                              beauty);
        }
        WordWrap(48, 0);
        g_pendingScreenFlash = s_governorBoxAnchor;
        int choice = ShowGovernorBox(g_hudWidth / 4 + 16, 12, MESSAGE_BOX_NO_TIMEOUT);
        StopTownDialogSounds();
        if (romance == RP_None && !(stats.flags & CF_MetDaughter)) {
            AddLogEvent(LE_PlayerMetDaughter, cityIndex, 0, 0);
            stats.flags = (eCityFlags)(stats.flags | CF_MetDaughter);
        }
        if (choice == BALL_CHOICE_ACCEPT) {
            if (g_difficulty == DIF_Apprentice) {
                PlayTownSceneAnimation(DAUGHTER_ANIM_INVITE_IDLE);
                g_textFormatter.SetText("Excellent! Just follow my hand gestures and you'll do just fine.\n");
                g_pendingScreenFlash = s_governorBoxAnchor;
                WordWrap(48, 0);
                ShowGovernorBox(g_hudWidth / 4 + 16, 12, MESSAGE_BOX_NO_TIMEOUT);
                StopTownDialogSounds();
            }
            PlayTownSceneAnimation(DAUGHTER_ANIM_TO_BALL);
            g_sceneEndsBoxWait = 1;
            g_strBuffer[0] = '\0';
            ShowGovernorBox(g_hudWidth / 8, g_hudHeight / 16, s_governorWaitTimeout);
            StopTownDialogSounds();
            g_sceneEndsBoxWait = 0;
            EndTownScene();
            if (g_townSceneModelChoice == TOWN_SCENE_TAVERN) {
                g_townSceneModel0->ClearLitNode(g_spActorRoot);
            }
            StopMansionSounds(true);
            int score = Dance(beauty, TRUE, cityIndex);
            StartGovernorSceneSounds(true);
            if (g_townSceneModelChoice == TOWN_SCENE_TAVERN) {
                g_townSceneModel0->SetLitNode(g_spActorRoot);
            }
            BeginTownScene(TOWN_SCENE_MANSION, cityIndex);
            if (score < DANCE_PASS_SCORE) {
                g_textFormatter.SetText("Why, @RANK @PCNAME you are so witty and charming. However, I hope your seamanship "
                                  "is better than your terpsichory!\n",
                                  RankWith(stats.nation), g_playerName);
                PlayTownSceneAnimation(DAUGHTER_ANIM_REWARD_INFO);
            } else {
                if (!(stats.flags & CF_MarriedDaughter)) {
                    town.romanceProgress++;
                }
                town.playerFavor++;
                town.totalDanceScore += score;
                // Her gift's level by the dance's score.
                int level = score > DANCE_GIFT_SCORE_LEVEL1;
                if (score >= DANCE_GIFT_SCORE_LEVEL2) {
                    level = 2;
                }
                if (score >= DANCE_GIFT_SCORE_LEVEL3) {
                    level = 3;
                }
                if (score >= DANCE_GIFT_SCORE_LEVEL4) {
                    level = 4;
                }
                if (score >= DANCE_GIFT_SCORE_LEVEL5) {
                    level = 5;
                }
                if (level < 0) {
                    level = 0;
                } else if (level > s_daughterMaxGift) {
                    level = s_daughterMaxGift;
                }
                rewarded = ReceiveGiftFromDaughter(cityIndex, level);
                farewell = GOVERNOR_FAREWELL_NONE;
                if (g_townSceneAnimation == DAUGHTER_ANIM_FAREWELL) {
                    goto sayFarewell;
                }
            }
            if (g_strBuffer[0] != '\0') {
                WordWrap(56, 0);
                g_pendingScreenFlash = s_governorBoxAnchor;
                ShowGovernorBox(g_hudWidth / 4, s_governorDaughterTop, MESSAGE_BOX_NO_TIMEOUT);
                StopTownDialogSounds();
            }
        } else if (choice == BALL_CHOICE_RETREAT) {
            PlayTownSceneAnimation(DAUGHTER_ANIM_BALL_REFUSED);
            g_strBuffer[0] = '\0';
            g_sceneEndsBoxWait = 1;
            ShowGovernorBox(g_hudWidth / 8, g_hudHeight / 16, s_governorWaitTimeout);
            StopTownDialogSounds();
            g_sceneEndsBoxWait = 0;
            farewell = GOVERNOR_FAREWELL_NONE;
            goto sayFarewell;
        }
    } else if (romance != RP_Kidnapped) {
        g_textFormatter.SetText("The governor's @BEAUTY daughter enters the room, '@RANK @PCNAME, how nice to see you "
                          "again.'\n",
                          beauty, RankWith(stats.nation), g_playerName);
        if (romance > RP_Rescued) {
            g_textFormatter.SetText("The governor's @BEAUTY daughter enters the room, 'Darling! How wonderful to see you "
                              "again.'\n",
                              beauty);
        }
        WordWrap(40, 0);
        g_pendingScreenFlash = s_governorBoxAnchor;
        ShowGovernorBox(g_hudWidth / 6, 16, MESSAGE_BOX_NO_TIMEOUT);
        StopTownDialogSounds();
    }

    if (romance == RP_DancedWell) {
        // The jewelry she dreams of.
        g_textFormatter.SetText("'@RANK @PCNAME, I understand you are quite a successful young swashbuckler. ",
                          RankWith(stats.nation), g_playerName);
        g_textFormatter.AppendText("I have always dreamt of wearing a flashing ruby ring or sparkling diamond necklace. "
                             "Perhaps you shall come upon one in your travels.'");
        if (g_player.specialItems[IT_Jewelry] == 0) {
            g_textFormatter.AppendText("\n I hope that I shall, madam.\n");
        } else {
            if (g_player.specialItems[IT_Jewelry] == 1) {
                g_textFormatter.AppendText("\n I just happen to have @APROP1!\n", IT_Jewelry);
            }
            if (g_player.specialItems[IT_Jewelry] == 2) {
                g_textFormatter.AppendText("\n I just happen to have @APROP2!\n", IT_Jewelry);
            }
            g_textFormatter.AppendText(" Ummm, I wouldn't know where to look.\n");
        }
        WordWrap(56, 0);
        g_pendingScreenFlash = s_governorBoxAnchor;
        PlayTownSceneAnimation(DAUGHTER_ANIM_RING_REQUEST);
        int choice = ShowGovernorBox(g_hudWidth / 8, s_governorDaughterTop, MESSAGE_BOX_NO_TIMEOUT);
        StopTownDialogSounds();
        if (choice == JEWELRY_CHOICE_GIVE && g_player.specialItems[IT_Jewelry] != 0) {
            g_textFormatter.SetText("Oh my goodness, you shouldn't.\nWell OK. I'm overwhelmed!\n");
            char jewelry = g_player.specialItems[IT_Jewelry];
            town.romanceProgress++;
            town.playerFavor++;
            town.totalDanceScore += jewelry * s_daughterJewelryDanceScore;
            g_player.specialItems[IT_Jewelry] = jewelry - 1;
            PlayTownSceneAnimation(DAUGHTER_ANIM_JEWELRY_GIVEN);
            ShowGovernorBox(g_hudWidth / 4, 16, MESSAGE_BOX_NO_TIMEOUT);
            StopTownDialogSounds();
        } else {
            PlayTownSceneAnimation(g_player.specialItems[IT_Jewelry] == 0 ? DAUGHTER_ANIM_RING_HOPE : DAUGHTER_ANIM_JEWELRY_KEPT);
            g_strBuffer[0] = '\0';
            g_sceneEndsBoxWait = 1;
            ShowGovernorBox(g_hudWidth / 4, 16, s_governorWaitTimeout);
            StopTownDialogSounds();
            town.totalDanceScore -= town.totalDanceScore / 10;
            g_sceneEndsBoxWait = 0;
        }
    } else if (romance == RP_GaveJewelry) {
        // The jealous fiance's challenge.
        g_textFormatter.SetText("'@RANK @PCNAME, I was so hoping you would return. ", RankWith(stats.nation), g_playerName);
        g_textFormatter.AppendText("However, your generous gift has come to the attention of my fiance, a very jealous senior "
                             "lieutenant. ");
        g_textFormatter.AppendText("In fact, he has challenged you to a duel upon your next visit!\n");
        WordWrap(56, 0);
        PlayTownSceneAnimation(DAUGHTER_ANIM_FIANCE);
        g_pendingScreenFlash = s_governorBoxAnchor;
        ShowGovernorBox(g_hudWidth / 8, s_governorDaughterTop, MESSAGE_BOX_NO_TIMEOUT);
        StopTownDialogSounds();
        g_textFormatter.SetText("As much as I detest the thought of bloodshed, I do hope that you will prove yourself to be "
                          "a fearless swordsman upon your return.\n");
        WordWrap(48, 0);
        ShowGovernorBox(g_hudWidth / 6, 16, MESSAGE_BOX_NO_TIMEOUT);
        StopTownDialogSounds();
        stats.flags = (eCityFlags)(stats.flags & ~CF_DaughterCameThisVisit);
        town.romanceProgress++;
    } else if (romance == RP_WonDuel) {
        // The duel with the fiance.
        g_textFormatter.SetText("'@RANK @PCNAME, I knew that your courage would not desert you. ", RankWith(stats.nation),
                          g_playerName);
        g_textFormatter.AppendText("My jealous fiance awaits you by the fountain. ");
        g_textFormatter.AppendText("I pray no harm will come to you.'\n");
        g_textFormatter.AppendText(" Have no fear madam, I will deal with him quickly.\n");
        g_textFormatter.AppendText(" Oh darn, I forgot my sword.\n");
        WordWrap(56, 0);
        PlayTownSceneAnimation(DAUGHTER_ANIM_DUEL);
        g_pendingScreenFlash = s_governorBoxAnchor;
        int choice = ShowGovernorBox(g_hudWidth / 8, s_governorDaughterTop, MESSAGE_BOX_NO_TIMEOUT);
        StopTownDialogSounds();
        if (choice != SUITOR_CHOICE_FIGHT) {
            PlayTownSceneAnimation(DAUGHTER_ANIM_DUEL_REFUSED);
            g_strBuffer[0] = '\0';
            g_sceneEndsBoxWait = 1;
            ShowGovernorBox(g_hudWidth / 4, 16, s_governorWaitTimeout);
            StopTownDialogSounds();
            g_sceneEndsBoxWait = 0;
            farewell = GOVERNOR_FAREWELL_NONE;
            goto sayFarewell;
        }
        PlayTownSceneAnimation(DAUGHTER_ANIM_DUEL_ACCEPTED);
        g_strBuffer[0] = '\0';
        g_sceneEndsBoxWait = 1;
        ShowGovernorBox(g_hudWidth / 4, 16, s_governorWaitTimeout);
        StopTownDialogSounds();
        PopScreenState();
        g_sceneEndsBoxWait = 0;
        g_pLandscapeManager->m_framesSinceStreaming = s_governorLandscapeStreamingInterval;
        StopMansionSounds(true);
        PopCamera();
        g_textFormatter.SetText("Fiance");
        DuelOutcome result;
        DuelOutcome outcome =
            *Duel(DST_GardenFountain, &result, s_governorDuelNoCrew, s_governorDuelPlayerLevel, s_governorDuelNoCrew,
                  s_fianceBaseLevel + beauty, stats.nation, V_None, s_governorDuelNoPirateCaptain, NULL, NULL);
        RestoreTownCamera();
        PushTownScreenState();
        StartGovernorSceneSounds(true);
        QueuePlayMusic(S2D_Carib_Town_GovMansion_Music, true, s_governorMusicFade, true, -1, -1, -1, NULL, g_townMusicVariant);
        AddLogEvent(LE_PlayerDueledSuitor, cityIndex, 0, 0);
        if (outcome.wonLost != DO_Won) {
            g_textFormatter.SetText("'My my, @RANK @PCNAME, I trust you are not seriously injured. ", RankWith(stats.nation),
                              g_playerName);
            g_textFormatter.AppendText("Perhaps you would do well to meet my younger sister. Good bye.'\n");
            WordWrap(48, 0);
            PlayTownSceneAnimation(DAUGHTER_ANIM_DUEL);
            ShowGovernorBox(g_hudWidth / 8, s_governorDaughterTop, MESSAGE_BOX_NO_TIMEOUT);
            StopTownDialogSounds();
            town.romanceProgress = RP_None;
            town.totalDanceScore = 0;
            farewell = GOVERNOR_FAREWELL_NONE;
            goto sayFarewell;
        }
        town.romanceProgress++;
        town.playerFavor++;
    } else if (romance == RP_Kidnapped) {
        // Mendoza has taken her: the plea is in g_strBuffer.
        CreateMendozaQuest(cityIndex);
        PlayTownSceneAnimation(GOVERNOR_ANIM_RESCUE_PLEA);
        WordWrap(48, 0);
        g_pendingScreenFlash = s_governorBoxAnchor;
        SetMessagePicture(PIC_MENDOZA, s_governorPictureNoFlag);
        int animation;
        if (ShowGovernorBox(g_hudWidth / 5, s_governorDaughterTop, MESSAGE_BOX_NO_TIMEOUT) == RESCUE_CHOICE_ACCEPT) {
            StopTownDialogSounds();
            animation = GOVERNOR_ANIM_RESCUE_ACCEPT;
        } else {
            StopTownDialogSounds();
            animation = GOVERNOR_ANIM_RESCUE_DECLINE;
        }
        PlayTownSceneAnimation(animation);
        g_strBuffer[0] = '\0';
        g_sceneEndsBoxWait = 1;
        ShowGovernorBox(g_hudWidth / 8, s_governorDaughterTop, s_governorWaitTimeout);
        StopTownDialogSounds();
        g_sceneEndsBoxWait = 0;
        farewell = GOVERNOR_FAREWELL_NONE;
        g_strBuffer[0] = '\0';
        goto sayFarewell;
    }

    // Her gift when the romance went on this visit (the jewelry taken, the fiance beaten).
    {
        int progress = town.romanceProgress;
        if (progress > romance && romance != RP_None && romance != RP_DancedWellAgain && romance < RP_Rescued &&
            romance != RP_GaveJewelry) {
            int level = town.totalDanceScore / s_daughterGiftScorePerLevel / progress;
            g_strBuffer[0] = '\0';
            if (level < s_daughterMinGift) {
                level = s_daughterMinGift;
            } else if (level > s_daughterMaxGift) {
                level = s_daughterMaxGift;
            }
            rewarded = ReceiveGiftFromDaughter(cityIndex, level);
            if (g_strBuffer[0] != '\0') {
                WordWrap(48, 0);
                g_pendingScreenFlash = s_governorBoxAnchor;
                ShowGovernorBox(g_hudWidth / 4, s_governorDaughterTop, MESSAGE_BOX_NO_TIMEOUT);
                StopTownDialogSounds();
            } else {
                farewell = GOVERNOR_FAREWELL_NONE;
                if (g_townSceneAnimation == DAUGHTER_ANIM_FAREWELL) {
                    goto sayFarewell;
                }
            }
        }
    }

    if (romance == RP_GotRescueReward && !(g_gameFlags & GF_Married)) {
        // The proposal.
        PlayTownSceneAnimation(DAUGHTER_ANIM_RING_HOPE);
        g_textFormatter.SetText("'@RANK @PCNAME, I believe you have a very important question to ask my father...'\n Sir, "
                          "I ask for your daughter's hand in marriage.\n Sorry, got to run.\n",
                          RankWith(stats.nation), g_playerName);
        WordWrap(48, 0);
        if (ShowGovernorBox(g_hudWidth / 8, s_governorDaughterTop, MESSAGE_BOX_NO_TIMEOUT) == PROPOSAL_CHOICE_ASK) {
            StopTownDialogSounds();
            PlayTownSceneAnimation(DAUGHTER_ANIM_PROPOSAL_ACCEPTED);
            g_textFormatter.SetText("'Oh @RANK @PCNAME, I am the luckiest woman in the Western Hemisphere!'\n",
                              RankWith(stats.nation), g_playerName);
            WordWrap(48, 0);
            g_sceneEndsBoxWait = 1;
            ShowGovernorBox(g_hudWidth / 8, s_governorDaughterTop, s_governorWeddingTimeout);
            StopTownDialogSounds();
            g_textFormatter.SetText("'I now pronounce you man and wife - you may kiss the bride.'\n");
            WordWrap(40, 0);
            g_sceneEndsBoxWait = 0;
            PlayWeddingScene(g_lastCityVisited, 0, 0);
            float fade;
            if (!g_bWeddingMusicPlaying) {
                fade = s_governorFirstWeddingFade;
                g_bWeddingMusicPlaying = 1;
            } else {
                fade = s_governorWeddingFade;
            }
            QueuePlayMusic(S2D_Carib_Town_Main_Music, true, fade, true, -1, -1, -1, NULL, g_townMusicVariant);
            g_gameFlags |= GF_Married;
            town.romanceProgress++;
            stats.flags = (eCityFlags)(stats.flags | CF_MarriedDaughter);
            AddLogEvent(LE_PlayerMarried, cityIndex, 0, 0);
        } else {
            StopTownDialogSounds();
            PlayTownSceneAnimation(DAUGHTER_ANIM_PROPOSAL_DECLINED);
            g_pendingScreenFlash = s_governorBoxAnchor;
            g_sceneEndsBoxWait = 1;
            g_strBuffer[0] = '\0';
            ShowGovernorBox(g_hudWidth / 8, s_governorDaughterTop, s_governorWeddingTimeout);
            StopTownDialogSounds();
            stats.flags = (eCityFlags)(stats.flags | CF_DeclinedMarriage);
            g_sceneEndsBoxWait = 0;
        }
        farewell = GOVERNOR_FAREWELL_NONE;
        goto sayFarewell;
    }

    DescribeNearbyDeliveryMission(cityIndex, s_governorDeliveryReach, -1);
    strcpy(g_townSceneDialogText, "");
    g_townSceneTextPending = 1;
    farewell = GOVERNOR_FAREWELL_DAUGHTER;

governorBusiness:
    // The nation's errand under way, or a new one: an ultimatum or an offer of peace to a nearby colony.
    PlayTownSceneAnimation(GOVERNOR_ANIM_MAP);
    if (town.escortOrAttackMission > 0) {
        int shipIndex = g_missions[town.escortOrAttackMission].ship;
        GetShipName(shipIndex);
        if (g_missions[town.escortOrAttackMission].detailedType == MT_DeliverUltimatum) {
            g_textFormatter.SetText("I trust you will tend to the @SHIPTYPE '@SHIPNAME' which is delivering an ultimatum to "
                              "@CITYNAME.\n",
                              (int)g_ships[shipIndex].type, g_sTmpShipName,
                              g_cityNames[g_ships[shipIndex].destinationCity]);
        }
        if (g_missions[town.escortOrAttackMission].detailedType == MT_DeliverPeaceProposal) {
            g_textFormatter.SetText("I trust you will tend to the @SHIPTYPE '@SHIPNAME' which is delivering a peace treaty to "
                              "@CITYNAME.\n",
                              (int)g_ships[shipIndex].type, g_sTmpShipName,
                              g_cityNames[g_ships[shipIndex].destinationCity]);
        }
        WordWrap(48, 0);
        ShowGovernorBox(g_hudWidth / 8, g_hudHeight / 12, MESSAGE_BOX_NO_TIMEOUT);
        StopTownDialogSounds();
        ShowShipRouteOnMap("", shipIndex, SRK_ShipName);
    }
    if (rewarded == 0 && town.escortOrAttackMission <= 0 &&
        g_player.favorWithNations[stats.nation] + town.playerFavor >= 0 && (stats.flags & CF_HasPort) &&
        (RankWith(stats.nation) > R_LetterOfMarque || enemies == 0) && town.romanceProgress != RP_Kidnapped) {
        int recipient;
        int hunter;
#ifdef PIRATES_DC
        // Director's Cut: the errand may go to the Indians, the Jesuits or Venice too; the hunter is drawn with a
        // bound (a governor whose nation fights no war waited forever).
        if (DcAllNations()) {
            do {
                recipient = rand() & 7;
            } while (recipient == stats.nation || recipient == NAT_Pirate);
            hunter = DcPickEnemy(stats.nation, 9);
        } else
#endif
        {
        do {
            if (rand() % 3 == 0) {
                recipient = NAT_Spanish;
            } else {
                recipient = rand() % (NAT_Dutch + 1);
            }
        } while (recipient == stats.nation);
        do {
            hunter = rand() % (NAT_Pirate + 1);
        } while (RelationOf(hunter, stats.nation) != WP_War);
        }
        int target = GetClosestCity(stats.xPosLo, stats.yPosLo, 1 << recipient, ANY_DISTANCE,
                                    CF_Invisible | CF_NoHarbour | CF_Inland);
        if (target != -1 && town.escortOrAttackMission <= 0) {
            int mission = SpawnDeliveryMission(cityIndex, target, rand() % 2 != 0 ? ST_MailRunner : ST_RoyalSloop,
                                               (eNation)hunter, MT_Any);
            town.escortOrAttackMission = mission;
            int shipIndex = g_missions[mission].ship;
            GetShipName(shipIndex);
            if (RelationOf(stats.nation, g_cityStats[target].nation) == WP_War) {
                g_textFormatter.SetText("The King has ordered me to dispatch an offer of peace to the @NATIONALITY city of "
                                  "@CITYNAME.",
                                  recipient, g_cityNames[target]);
                g_textFormatter.AppendText(" The offer will be carried by the @SHIPTYPE '@SHIPNAME'.",
                                     (int)g_ships[shipIndex].type, g_sTmpShipName);
                g_missions[mission].detailedType = MT_DeliverPeaceProposal;
            } else {
                g_textFormatter.SetText("The King has ordered me to dispatch an ultimatum to the @NATIONALITY city of "
                                  "@CITYNAME which will surely lead to war with @NATION.",
                                  recipient, g_cityNames[target], recipient);
                g_textFormatter.AppendText(" The ultimatum will be carried by the @SHIPTYPE '@SHIPNAME'.",
                                     (int)g_ships[shipIndex].type, g_sTmpShipName);
                g_missions[mission].detailedType = MT_DeliverUltimatum;
            }
            g_textFormatter.AppendText(" Please insure that this vessel arrives safely at it's destination.\n");
            g_textFormatter.AppendText(" I will escort it personally.\n I doubt an escort is necessary.\n");
            WordWrap(58, 0);
            g_pendingScreenFlash = s_governorBoxAnchor;
            if (ShowGovernorBox(g_hudWidth / 5, s_governorDaughterTop, MESSAGE_BOX_NO_TIMEOUT) == ESCORT_CHOICE_ESCORT) {
                g_ships[shipIndex].flags = (eShipFlags)(g_ships[shipIndex].flags | SF_FollowingPlayer);
            }
            StopTownDialogSounds();
        }
    }

sayFarewell:
    {
        g_pendingScreenFlash = s_governorBoxAnchor;
        const char* format;
        switch (stats.nation) {
            case NAT_Spanish:
                format = "Good Bye, @RANK @PCNAME.\n";
                break;
            case NAT_French:
                format = "Au revoir, @RANK @PCNAME.\n";
                break;
            case NAT_Dutch:
                format = "'Till next time, @RANK @PCNAME.\n";
                break;
            default:
                format = "Good day @RANK @PCNAME.\n";
                break;
        }
        g_textFormatter.SetText(format, RankWith(stats.nation), g_playerName);
        if (farewell == GOVERNOR_FAREWELL_DAUGHTER) {
            g_sceneEndsBoxWait = 1;
            PlayTownSceneAnimation(GOVERNOR_ANIM_EXIT_DAUGHTER);
            ShowGovernorBox(g_hudWidth / 4, g_hudHeight / 12, s_governorWaitTimeout);
            StopTownDialogSounds();
        } else if (farewell == GOVERNOR_FAREWELL_ALONE) {
            g_sceneEndsBoxWait = 1;
            PlayTownSceneAnimation(GOVERNOR_ANIM_EXIT);
            ShowGovernorBox(g_hudWidth / 4, g_hudHeight / 12, s_governorWaitTimeout);
            StopTownDialogSounds();
        }
        g_sceneEndsBoxWait = 0;
        EndTownScene();
        g_gameFlags &= ~GF_InTownScene;
        StopMansionSounds(false);
    }
}
