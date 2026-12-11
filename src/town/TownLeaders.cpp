#include "town/TownLeaders.h"
#include "dc/DcVenice.h"
#include "dc/DcWorld.h"
#include "dc/DcMissions.h"

#include <stdlib.h>

#include "audio/AudioControl.h"
#include "audio/GameAudio.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/Challenge.h"
#include "game/CityQueries.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "quest/DeliveryMissions.h"
#include "quest/Missions.h"
#include "quest/TreasureMaps.h"
#include "quest/VillainQuests.h"
#include "scene/PirateCaptainEncounter.h"
#include "scene/PlunderScene.h"
#include "scene/TownInterior.h"
#include "town/Tavern.h"
#include "town/TownGossip.h"
#include "town/TownScene.h"
#include "ui/MapScreen.h"
#include "ui/MessageBox.h"
#include "ui/StatusScreen.h"

// The options of the leaders' and the daughter's questions, as the box returns them: the cities offered come first
// (the colony picked; the last option declines), or these.
enum eAmnestyChoice {
    AMNESTY_CHOICE_ESCORT = 0,       // "I will escort Brother Paolo personally."
};
enum eDaughterItemChoice {
    DAUGHTER_ITEM_CHOICE_TAKE = 0,   // "I'll take it."
    DAUGHTER_ITEM_CHOICE_OTHERS = 1, // "What else have you got?"
};

static const int s_leaderUnreachableCityFlags = CF_Unreachable;
// A colony this close (GetRoughDistanceBetweenCities) can be raided or sent a ship.
static const int s_leaderColonyReach = 154;
static const int s_leaderColonyChoices = NAT_Pirate;  // one per colonial nation

// The mayor's new governor goes to the poorest nearby city of the nation: the lowest (distance + 3) * (wealth + 30),
// below this, and poorer than the "booming" wealth.
static const int s_mayorGovernorScoreLimit = 15400;
static const int s_mayorGovernorMaxWealth = 150;
static const int s_mayorDeliveryNearby = 115;

static const float s_daughterBoxAnchor = -0.5f;
static const int s_daughterTopY = 8;
static const int s_daughterFarewellTimeout = 9999;
static const int s_daughterMaxRelatives = 4;
static const int s_daughterMaxLostCities = 4;
// With a high score, a plain or attractive daughter gives as the next more beautiful one, two levels lower.
static const int s_daughterBeautyBonusAbove = 3;
static const int s_daughterBeautyBonusLevels = 2;
// A beautiful daughter's news of a lost relative, below this score level; above the second its villain is named.
static const int s_daughterRelativeNewsBelow = 4;
static const int s_daughterRelativeVillainAbove = 2;
// A nation's favour below this puts a price on the player's head.
static const int s_priceOnHeadFavorBelow = -1;
#ifdef PIRATES_MODERN
// The artifact levels the Minor Relations leaders ask for: the Jesuit one's Sacred Relic for the abbot's amnesty, the
// Indian one's Shaman Stick for the chief's raid (with the Shrunken Head he still refuses).
static const int s_abbotAmnestyArtifactLevel = 2;
static const int s_chiefRaidArtifactLevel = 2;
#endif
// SetMessagePicture's nation for a picture without a flag.
static const int s_leaderPictureNoFlag = 4;
// She offers scoreLevel + 1 items, at most this many, drawn from the first eight special items.
static const int s_daughterMaxItemIndex = 9;
static const int s_daughterItemKinds = 8;
static const int s_daughterItemTries = 100;
static const int s_daughterItemMaxLevel = 2;  // an item the player has at this level is not offered
// A criminal's reward in thousands: the score level, + 2 where his nation has a price on the player's head, + 1 when
// he is far, within 1..5.
static const int s_criminalRewardUnit = 1000;
static const int s_criminalMinLevel = 1;
static const int s_criminalMaxLevel = 5;
static const int s_criminalFarDistance = 115;
static const int s_criminalLetterCount = 26;

void DrawLeaderScene()
{
    UpdateLeaderScene(g_leaderSceneAnimation);
}

static __forceinline int ShowLeaderBox(int x, int y)
{
    return ShowMessageBox(x, y, "", 0, MESSAGE_BOX_NO_TIMEOUT, DrawLeaderScene, NULL, -1, false, false);
}

static __forceinline int ShowDaughterBox(int x, int y, unsigned int timeoutMs)
{
    g_pendingScreenFlash = s_daughterBoxAnchor;
    return ShowMessageBox(x, y, "", 0, timeoutMs, (MessageBoxSceneFn)DrawTownScene, NULL, -1, false, false);
}

static __forceinline void StopLeaderMusic()
{
    if (g_bMusicPlaying) {
        ReleaseSound2D(&g_musicSound);
        g_bMusicPlaying = 0;
    }
}

static __forceinline void PlayLeaderMusic(int track)
{
    StopLeaderMusic();
    PrepareMusic(track, -1, -1, -1);
    StartPreparedMusic();
}

// The nearest colony of each colonial nation within reach that has a port, each listed with the line for its nation
// (evenLine for Spain and France, oddLine for England and Holland). Returns how many went into cities.
// Bermuda is farther than the reach from every town: its captain looks as far as 260 (2004 'bermuda').
#ifdef PIRATES_DC
#define LEADER_COLONY_REACH(city) ((city) == DC_BERMUDA && DcHasBermuda() ? 260 : s_leaderColonyReach)
#else
#define LEADER_COLONY_REACH(city) s_leaderColonyReach
#endif
static __forceinline int ListNearbyColonies(int cityIndex, int* cities, const char* evenLine, const char* oddLine)
{
    int count = 0;
#ifdef PIRATES_DC
    // Director's Cut: Venice joins the crowns and the town's own owner is left out; with five candidates the one
    // whose town is farthest is dropped (four choices fit the box).
    if (IsDcEnabled(DC_Venice)) {
        int candidates[5];
        int distances[5];
        int found = 0;
        static const int nations[5] = { NAT_Spanish, NAT_English, NAT_French, NAT_Dutch, NAT_Venice };
        for (int k = 0; k < 5; ++k) {
            if (nations[k] == g_cityStats[cityIndex].nation) {
                continue;
            }
            int city = GetClosestCity(g_cityStats[cityIndex].xPosLo, g_cityStats[cityIndex].yPosLo, 1 << nations[k],
                                      ANY_DISTANCE, s_leaderUnreachableCityFlags);
            if (city != -1 && GetRoughDistanceBetweenCities(city, cityIndex) < LEADER_COLONY_REACH(cityIndex) &&
                (g_cityStats[city].flags & CF_HasPort)) {
                candidates[found] = city;
                distances[found] = GetRoughDistanceBetweenCities(city, cityIndex);
                found++;
            }
        }
        int drop = -1;
        if (found > s_leaderColonyChoices) {
            drop = 0;
            for (int k = 1; k < found; ++k) {
                if (distances[k] > distances[drop]) {
                    drop = k;
                }
            }
        }
        for (int k = 0; k < found; ++k) {
            if (k == drop) {
                continue;
            }
            int city = candidates[k];
            cities[count++] = city;
            g_textFormatter.AppendText(g_cityStats[city].nation & 1 ? oddLine : evenLine, g_cityNames[city]);
        }
        return count;
    }
#endif
    for (int nation = 0; nation < s_leaderColonyChoices; ++nation) {
        int city = GetClosestCity(g_cityStats[cityIndex].xPosLo, g_cityStats[cityIndex].yPosLo, 1 << nation,
                                  ANY_DISTANCE, s_leaderUnreachableCityFlags);
        if (city != -1 && GetRoughDistanceBetweenCities(city, cityIndex) < LEADER_COLONY_REACH(cityIndex) &&
            (g_cityStats[city].flags & CF_HasPort)) {
            cities[count++] = city;
            if (nation & 1) {
                g_textFormatter.AppendText(oddLine, g_cityNames[city]);
            } else {
                g_textFormatter.AppendText(evenLine, g_cityNames[city]);
            }
        }
    }
    return count;
}

static __forceinline int ShowPirateCaptainBox()
{
    return ShowMessageBox(g_hudWidth / 16, g_hudHeight / 12, "", 0, MESSAGE_BOX_NO_TIMEOUT,
                                 DrawPirateCaptainScene, 0, -1, 0, 0);
}

// The captain says the text: he starts speaking once his current animation has run, with his music.
static __forceinline int PirateCaptainSays()
{
    WordWrap(48, 0);
    g_pirateCaptainNextAnimation = PIRATE_CAPTAIN_ANIM_SPEAK;
    g_pirateCaptainAnimationMs =
        1 - (int)(g_spPirateCaptain->GetAnimationDuration(g_pirateCaptainAnimation) * -1000.0f);
    PlayLeaderMusic(S2D_Carib_HavenTalk);
    return ShowPirateCaptainBox();
}

void SpeakToPirateCaptain(int cityIndex)
{
    g_bMusicPlaying = 0;
    g_bMusic2Playing = 0;
    int captain = -1;
    for (int pirate = 1; pirate < TOP_PIRATE_COUNT; ++pirate) {
        if (g_topPirates[pirate].goldPlundered != 0 && g_topPirates[pirate].baseCity == cityIndex
#ifdef PIRATES_DC
            && !DcTopPirateAway(pirate)  // Director's Cut: a pirate out raiding or roaming is not at home
#endif
            ) {
            captain = pirate;
        }
    }
    BeginPirateCaptainScene(cityIndex, captain - 1);
    if (captain == -1) {
#ifdef PIRATES_DC
        // Director's Cut: the captain of a large Pirate town grants marques and ranks like a governor.
        if (DcLeaderGrants(cityIndex)) {
            PirateCaptainSays();
        } else if (g_cityStats[cityIndex].flags & CF_Cooldown && DcLeaderErrand(cityIndex) != -1) {
            // A diplomatic errand where the captain has nothing new.
            DcLeaderErrandAnswer(g_missions[g_cities[cityIndex].escortOrAttackMission].ship, PirateCaptainSays());
        } else
#endif
        if (g_cityStats[cityIndex].flags & CF_Cooldown) {
            g_textFormatter.SetText("'Since you were last here the men have set out to sea seeking plunder. They should "
                              "return in a few months.'\n");
            PirateCaptainSays();
#ifdef PIRATES_MODERN
        } else if (g_bPirateHavenRelations && g_player.favorWithNations[NAT_Pirate] < HAVEN_RAID_FAVOR) {
            // The raid is offered only to a friend of the pirates. The refusal leaves the haven's month unused, as a
            // declined offer does: only an accepted raid sets the cooldown.
            if (g_player.favorWithNations[NAT_Pirate] < HAVEN_HOSTILE_FAVOR_BELOW) {
                g_textFormatter.SetText(g_textPirateHunter);
            } else {
                g_textFormatter.SetText(g_textHavenPlunder);
            }
            PirateCaptainSays();
#endif
        } else {
            g_textFormatter.SetText("My men have gambled away their last golden doubloons. It is time to take to the seas to "
                              "plunder and pillage! ");
            g_textFormatter.AppendText("Which city is most weakly defended?\n");
            int cities[s_leaderColonyChoices];
            int count = ListNearbyColonies(cityIndex, cities, " @CITYNAME has very few soldiers.\n",
                                           " @CITYNAME needs plundering.\n");
            if (count != 0) {
                g_textFormatter.AppendText(" The time is not right, captain.\n");
                int choice = PirateCaptainSays();
                if (choice != MBR_CANCELLED && choice < count) {
#ifdef PIRATES_DC
                    // Director's Cut: the target's own crown hunts the raiders, not the pirates themselves.
                    eNation hunters = IsDcEnabled(DC_FamousPirates) ? (eNation)g_cityStats[cities[choice]].nation
                                                                    : (eNation)g_cityStats[cityIndex].nation;
#else
                    eNation hunters = (eNation)g_cityStats[cityIndex].nation;
#endif
                    int mission = SpawnDeliveryMission(cityIndex, cities[choice], ST_Sloop, hunters, MT_PiratesAttackTown);
                    g_cities[cityIndex].escortOrAttackMission = mission;
                    g_textFormatter.SetText("Very well, plunder awaits!\n");
                    ShowPirateCaptainBox();
                    ShowShipRouteOnMap("", g_missions[mission].ship, SRK_None);
                    g_cityStats[cityIndex].flags = (eCityFlags)(g_cityStats[cityIndex].flags | CF_Cooldown);
                }
            }
        }
        EndPirateCaptainScene();
        StopLeaderMusic();
        return;
    }
    if (g_topPirates[captain].ordinal > g_topPirates[0].ordinal) {
        g_textFormatter.SetText("I understand you are now the @ORDINAL ranked pirate in the Caribbean. Well, I am not "
                          "impressed.",
                          g_topPirates[0].ordinal);
    } else {
        g_textFormatter.SetText("I am @TOP10, the @ORDINAL ranked pirate in the Caribbean, and you are not!",
                          g_topPirateNames[captain], g_topPirates[captain].ordinal);
    }
    if (g_topPirates[captain].flags & TPF_PlayerGotTreasure) {
        g_textFormatter.SetText("You'll soon regret stealing my buried treasure.");
    }
    g_textFormatter.AppendText(" Now go away you little pile of dog poop or I'll give you the Black Spot.\n");
    PirateCaptainSays();
    StopLeaderMusic();
    EndPirateCaptainScene();
}

void SpeakToMayor(int cityIndex)
{
    BeginLeaderScene(cityIndex, false);
    ForgetSound2D(&g_governorSpeech);
    if (g_cities[cityIndex].escortOrAttackMission == 0 && !(g_cityStats[cityIndex].flags & CF_Cooldown)) {
        g_cityStats[cityIndex].flags = (eCityFlags)(g_cityStats[cityIndex].flags | CF_Cooldown);
        DescribeNearbyDeliveryMission(cityIndex, s_mayorDeliveryNearby, MT_DeliverNewGovernor);
        char nation = g_cityStats[cityIndex].nation;
        int governorCity = -1;
        int bestScore = s_mayorGovernorScoreLimit;
        for (int city = 0; city < MAJOR_CITIES; ++city) {
            if (g_cityStats[city].nation == nation && !(g_cityStats[city].flags & (CF_Invisible | CF_NoHarbour))) {
                int score = (GetRoughDistanceBetweenCities(city, cityIndex) + 3) * (g_cityStats[city].wealthLevel + 30);
                if (score < bestScore) {
                    bestScore = score;
                    governorCity = city;
                }
            }
        }
        if (governorCity != -1 && g_cityStats[governorCity].wealthLevel < s_mayorGovernorMaxWealth) {
            g_textFormatter.SetText("'I have been appointed as the new governor of @CITYNAME. ", g_cityNames[governorCity]);
            g_textFormatter.AppendText("I have big plans for economic growth. ");
            g_textFormatter.AppendText("@PCNAME, I assume you will protect my ship from harm as I travel to assume my new "
                                 "duties.'\n",
                                 g_playerName);
            WordWrap(48, 0);
            g_leaderSceneAnimation = LEADER_ANIM_MAYOR_BRAG;
            ShowLeaderBox(g_hudWidth / 12, g_hudHeight / 24);
            int enemy;
#ifdef PIRATES_DC
            if (DcAllNations()) {
                enemy = DcPickEnemy(g_cityStats[cityIndex].nation, 9);
            } else
#endif
            do {
                enemy = rand() % (NAT_Pirate + 1);
            } while (g_warPeace[enemy * 8 + g_cityStats[cityIndex].nation] != WP_War);
            int mission = SpawnDeliveryMission(cityIndex, governorCity, ST_Sloop, (eNation)enemy,
                                               MT_DeliverNewGovernor);
            g_cities[cityIndex].escortOrAttackMission = mission;
            int ship = g_missions[mission].ship;
            g_ships[ship].flags = (eShipFlags)(g_ships[ship].flags | SF_FollowingPlayer);
            ShowShipRouteOnMap("", ship, SRK_None);
            ReleaseSound2D(&g_governorSpeech);
            EndLeaderScene();
            return;
        }
#ifdef PIRATES_DC
        // Director's Cut: with an Indian village near, the mayor may want it bombarded and settled instead.
        if (DcMayorMayOfferBombard(cityIndex)) {
            g_textFormatter.SetText("'The Indians of the nearby villages contest our claim to this land. Our ship stands "
                              "ready to bombard their village and settle it ourselves.'\n");
            int villages[s_leaderColonyChoices];
            int count = DcListBombardTargets(cityIndex, villages, s_leaderColonyChoices, false, " Bombard @CITYNAME.\n");
            if (count != 0) {
                g_textFormatter.AppendText(" Leave the Indians in peace.\n");
                WordWrap(48, 0);
                g_leaderSceneAnimation = LEADER_ANIM_MAYOR_BRAG;
                int choice = ShowLeaderBox(g_hudWidth / 12, g_hudHeight / 24);
                if (choice != MBR_CANCELLED && choice < count) {
                    g_cities[cityIndex].escortOrAttackMission = DcLaunchBombard(cityIndex, villages[choice], false);
                    g_textFormatter.SetText("We will send them at once, @PCNAME.\n", g_playerName);
                    ShowLeaderBox(g_hudWidth / 12, g_hudHeight / 24);
                }
                ReleaseSound2D(&g_governorSpeech);
                EndLeaderScene();
                return;
            }
        }
#endif
        g_textFormatter.SetText("Our farmers have developed a disease-resistant variety of sugar cane, which we gladly share "
                          "with our fellow colonists.\n");
        int cities[s_leaderColonyChoices];
        int count = ListNearbyColonies(cityIndex, cities, " @CITYNAME could use these plants.\n",
                                       " @CITYNAME could benefit from your discovery.\n");
        if (count != 0) {
            g_textFormatter.AppendText(" I care little for agriculture.\n");
            WordWrap(48, 0);
            g_leaderSceneAnimation = LEADER_ANIM_MAYOR_BRAG;
            int choice = ShowLeaderBox(g_hudWidth / 12, g_hudHeight / 24);
            if (choice != MBR_CANCELLED && choice < count) {
                int city = cities[choice];
                g_cities[cityIndex].escortOrAttackMission =
                    SpawnDeliveryMission(cityIndex, city, ST_Pinnace, PickNationAtWarWith(g_cityStats[city].nation),
                                         MT_DeliverSeedlings);
                g_textFormatter.SetText("We will send them at once, @PCNAME.\n", g_playerName);
                ShowLeaderBox(g_hudWidth / 12, g_hudHeight / 24);
            }
        }
        ReleaseSound2D(&g_governorSpeech);
        EndLeaderScene();
        return;
    }
    g_textFormatter.SetText("'So you have returned? Things here are much the same as last time you visited.'");
    WordWrap(32, 0);
    g_leaderSceneAnimation = LEADER_ANIM_MAYOR_BRAG;
    ShowLeaderBox(g_hudWidth / 12, g_hudHeight / 12);
    ReleaseSound2D(&g_governorSpeech);
    EndLeaderScene();
}

#ifdef PIRATES_BUGFIX
// The abbot's "nothing new" box, for the visits the original ended with no box at all.
static void ShowAbbotNothingNew()
{
    g_textFormatter.SetText("'Peace be with you, my son. The brothers have no tasks for you at the moment, "
                            "but the Lord's work never ends.'");
    WordWrap(32, 0);
    g_leaderSceneAnimation = LEADER_ANIM_TRADER_GENERIC;
    PlayLeaderMusic(S2D_Carib_Monk_GenFidget);
    ShowLeaderBox(g_hudWidth / 12, g_hudHeight / 12);
}
#endif

void SpeakToAbbot(int cityIndex)
{
    BeginLeaderScene(cityIndex, false);
    g_bMusicPlaying = 0;
    g_bMusic2Playing = 0;
#ifdef PIRATES_DC
    // Director's Cut: the abbot of a large Jesuit town grants marques and ranks like a governor.
    if (DcLeaderGrants(cityIndex)) {
        WordWrap(32, 0);
        g_leaderSceneAnimation = LEADER_ANIM_TRADER_GENERIC;
        PlayLeaderMusic(S2D_Carib_Monk_GenFidget);
        ShowLeaderBox(g_hudWidth / 12, g_hudHeight / 12);
    } else if (g_cityStats[cityIndex].flags & CF_Cooldown && DcLeaderErrand(cityIndex) != -1) {
        // A diplomatic errand where the abbot has nothing new (the errand's ship is the town's mission ship).
        WordWrap(48, 0);
        g_leaderSceneAnimation = LEADER_ANIM_TRADER_GENERIC;
        PlayLeaderMusic(S2D_Carib_Monk_GenFidget);
        DcLeaderErrandAnswer(g_missions[g_cities[cityIndex].escortOrAttackMission].ship,
                             ShowLeaderBox(g_hudWidth / 16, g_hudHeight / 16));
    } else
#endif
    if (g_cityStats[cityIndex].flags & CF_Cooldown) {
        g_textFormatter.SetText("'Back so soon? Not much has happened since your last visit.'");
        WordWrap(32, 0);
        g_leaderSceneAnimation = LEADER_ANIM_TRADER_GENERIC;
        PlayLeaderMusic(S2D_Carib_Monk_GenFidget);
        ShowLeaderBox(g_hudWidth / 12, g_hudHeight / 12);
#ifdef PIRATES_MODERN
    } else if (g_bJesuitRelations && g_player.specialItems[IT_JesuitArtifact] == 0) {
        // Jesuit relations: nothing for a player without the Jesuit artifact; the mission's month is used up as by
        // any visit.
        g_cityStats[cityIndex].flags = (eCityFlags)(g_cityStats[cityIndex].flags | CF_Cooldown);
        g_textFormatter.SetText(g_textAbbotNoHelp);
        WordWrap(48, 0);
        g_leaderSceneAnimation = LEADER_ANIM_TRADER_GENERIC;
        PlayLeaderMusic(S2D_Carib_Monk_GenFidget);
        ShowLeaderBox(g_hudWidth / 12, g_hudHeight / 12);
#endif
    } else {
        g_cityStats[cityIndex].flags = (eCityFlags)(g_cityStats[cityIndex].flags | CF_Cooldown);
        if (GetClosestCityMission(-1, BMT_VillainRoaming, MT_DefeatRaymondo) <= 0 &&
            g_player.nRelativesFound < s_daughterMaxRelatives &&
            (g_mapQuests[MQ_LostRelative].xPosLo == 0 ||
             (g_mapQuests[MQ_LostRelative].flags & MAP_QUEST_MISSING_PIECES))) {
            int ship = CreateRaymondoQuest();
            WordWrap(48, 0);
            SetMessagePicture(g_player.nRelativesFound + PIC_RELATIVE, s_leaderPictureNoFlag);
            g_leaderSceneAnimation = LEADER_ANIM_TRADER_GENERIC;
            PlayLeaderMusic(S2D_Carib_Monk_GenFidget);
            ShowLeaderBox(g_hudWidth / 5, g_hudHeight / 16);
            int quest = g_missions[g_ships[ship].missionIndex].villainQuestIndex;
            if (quest > 0) {
                UpdateVillainQuestInfo(quest);
                ShowVillainQuestSummary(quest);
            } else {
                ShowShipRouteOnMap("", ship, SRK_EvilSpaniard);
            }
            g_clickRegionCount = 0;
        } else if (g_cities[cityIndex].escortOrAttackMission == 0) {
            int city = GetClosestCity(g_cityStats[cityIndex].xPosLo, g_cityStats[cityIndex].yPosLo, -1,
                                      ANY_DISTANCE, s_leaderUnreachableCityFlags);
#ifdef PIRATES_MODERN
            // Jesuit relations: only the Sacred Relic gets a wanted player the amnesty; the Golden Cross gets the
            // refugees as anyone else does.
            if (g_player.favorWithNations[g_cityStats[city].nation] >= s_priceOnHeadFavorBelow ||
                (g_bJesuitRelations && g_player.specialItems[IT_JesuitArtifact] < s_abbotAmnestyArtifactLevel)) {
#else
            if (g_player.favorWithNations[g_cityStats[city].nation] >= s_priceOnHeadFavorBelow) {
#endif
                g_textFormatter.SetText("A ship carrying refugees from Europe has arrived at our mission. ");
                g_textFormatter.AppendText("These hard-working immigrants seek a home in the New World, can you help "
                                     "them?\n");
                int cities[s_leaderColonyChoices];
                int count = ListNearbyColonies(cityIndex, cities, " I will deliver them to @CITYNAME.\n",
                                               " I will escort them to @CITYNAME.\n");
                if (count != 0) {
                    g_textFormatter.AppendText(" Their problems do not concern me.\n");
                    WordWrap(32, 0);
                    g_leaderSceneAnimation = LEADER_ANIM_TRADER_GENERIC;
                    PlayLeaderMusic(S2D_Carib_Monk_GenFidget);
                    int choice = ShowLeaderBox(g_hudWidth / 16, g_hudHeight / 12);
                    if (choice != MBR_CANCELLED && choice < count) {
                        int target = cities[choice];
                        int mission = SpawnDeliveryMission(cityIndex, target, ST_Merchantman,
                                                           PickNationAtWarWith(g_cityStats[target].nation),
                                                           MT_DeliverImmigrants);
                        g_cities[cityIndex].escortOrAttackMission = mission;
                        int ship = g_missions[mission].ship;
                        g_ships[ship].nation = g_cityStats[target].nation;
                        g_ships[ship].flags = (eShipFlags)(g_ships[ship].flags | SF_FollowingPlayer);
                        g_textFormatter.SetText("Godspeed, good captain @PCNAME.\n", g_playerName);
                        ShowLeaderBox(g_hudWidth / 16, g_hudHeight / 8);
                    }
                }
#ifdef PIRATES_BUGFIX
                // No colony to take the refugees to: the original showed nothing and the visit ended.
                else {
                    ShowAbbotNothingNew();
                }
#endif
                StopLeaderMusic();
                EndLeaderScene();
                return;
            }
            g_textFormatter.SetText("'I see that the @NATIONALITY have put a price on your head, yet I sense that you are a "
                              "basically good person. ",
                              g_cityStats[city].nation);
            g_textFormatter.AppendText("If you wish I will send Brother Paolo to my friend, the Governor of @CITYNAME, and he "
                                 "will grant you amnesty upon my recommendation.'\n",
                                 g_cityNames[city]);
            WordWrap(44, 0);
            g_textFormatter.AppendText(" I will escort Brother Paolo personally.\n No, I despise the @NATIONALITY.\n",
                                 g_cityStats[city].nation);
            g_leaderSceneAnimation = LEADER_ANIM_ABBOT_AMNESTY;
            PlayLeaderMusic(S2D_Carib_Monk_Amnesty);
            if (ShowLeaderBox(g_hudWidth / 16, g_hudHeight / 8) == AMNESTY_CHOICE_ESCORT) {
                int mission = SpawnDeliveryMission(cityIndex, city, ST_Pinnace, NAT_Pirate, MT_DeliverAmnestyProposal);
                g_cities[cityIndex].escortOrAttackMission = mission;
                int ship = g_missions[mission].ship;
                g_ships[ship].flags = (eShipFlags)(g_ships[ship].flags | SF_FollowingPlayer);
                ShowShipRouteOnMap("", ship, SRK_None);
                g_textFormatter.SetText("Godspeed, good captain @PCNAME.\n", g_playerName);
                ShowLeaderBox(g_hudWidth / 16, g_hudHeight / 8);
            } else {
                g_textFormatter.SetText("As you wish captain @PCNAME.\n", g_playerName);
                ShowLeaderBox(g_hudWidth / 16, g_hudHeight / 12);
            }
        }
#ifdef PIRATES_BUGFIX
        // The abbot's last errand still under way (or ended elsewhere): the original showed nothing and the visit
        // ended.
        else {
            ShowAbbotNothingNew();
        }
#endif
    }
    EndLeaderScene();
    StopLeaderMusic();
}

void SpeakToIndianChief(int cityIndex)
{
    BeginLeaderScene(cityIndex, false);
    g_leaderSceneAnimation = LEADER_ANIM_TRADER_IDLE;
    g_bMusicPlaying = 0;
    g_bMusic2Playing = 0;
#ifdef PIRATES_DC
    // Director's Cut: a plague nearby that no medicine man is on his way to - the chief asks for an escort.
    int plague = DcPlagueNearVillage(cityIndex);
    if (plague != -1 && g_cities[cityIndex].escortOrAttackMission == 0) {
        DeliveryMission& d = g_deliveryMissions[plague];
        int town = d.targetCity;
        g_textFormatter.SetText("'A strange sickness has struck the @NATIONALITY city of @CITYNAME. Our medicine man knows "
                                "this illness and can cure it, but the journey is dangerous. Will you protect his "
                                "canoe?'\n",
                                g_cityStats[town].nation, g_cityNames[town]);
        g_textFormatter.AppendText(" I will escort him to @CITYNAME.\n", g_cityNames[town]);
        g_textFormatter.AppendText(" I cannot help you now, chief.\n");
        WordWrap(48, 0);
        int choice = ShowLeaderBox(g_hudWidth / 16, g_hudHeight / 16);
        bool escorted = choice == 0;
        int medicineMission = DcSendMedicineManFrom(cityIndex, d, escorted);
        if (medicineMission > 0) {
            g_cities[cityIndex].escortOrAttackMission = medicineMission;  // (none spawned: the slot stays free)
        }
        if (escorted) {
            g_textFormatter.SetText("'The spirits watch over you, @PCNAME.'\n", g_playerName);
        } else {
            g_textFormatter.SetText("'Then he must travel alone. May the spirits protect him from the dangers at sea.'\n");
        }
        ShowLeaderBox(g_hudWidth / 16, g_hudHeight / 16);
        EndLeaderScene();
        StopLeaderMusic();
        return;
    }
    // The chief of a large Indian town grants marques and ranks like a governor.
    if (DcLeaderGrants(cityIndex)) {
        WordWrap(32, 0);
        StopLeaderMusic();
        ShowLeaderBox(g_hudWidth / 12, g_hudHeight / 12);
        DcGiveLeaderLostCity(cityIndex);
        EndLeaderScene();
        StopLeaderMusic();
        return;
    }
#endif
    if (g_cities[cityIndex].escortOrAttackMission == 0 && !(g_cityStats[cityIndex].flags & CF_Cooldown)) {
#ifdef PIRATES_MODERN
        if (g_bIndianRelations) {
            // Indian relations: the raid is offered only to a player who knows the Indians' ways (the artifact's
            // second level) and has not wronged them; a refusal uses up the village's month as the offer does.
            int artifact = (unsigned char)g_player.specialItems[IT_IndianArtifact];
            const char* refusal = NULL;
            if (artifact == 0) {
                refusal = g_textIndianNoHelp;
            } else if (artifact < s_chiefRaidArtifactLevel) {
                refusal = g_textIndianNoRisk;
            } else if (g_player.favorWithNations[NAT_Indian] < 0) {
                refusal = g_textIndianCruel;
            }
            if (refusal != NULL) {
                g_cityStats[cityIndex].flags = (eCityFlags)(g_cityStats[cityIndex].flags | CF_Cooldown);
                g_textFormatter.SetText(refusal);
                WordWrap(32, 0);
                StopLeaderMusic();
                ShowLeaderBox(g_hudWidth / 12, g_hudHeight / 12);
                EndLeaderScene();
                StopLeaderMusic();
                return;
            }
        }
#endif
        g_cityStats[cityIndex].flags = (eCityFlags)(g_cityStats[cityIndex].flags | CF_Cooldown);
#ifdef PIRATES_DC
        // Director's Cut: when the Indians hold a major port, the chief may send a war party against a settlement.
        if (DcChiefMayOfferRaid(cityIndex)) {
            g_textFormatter.SetText("'The settlers take more of our land every season. Our brothers in the great city will "
                              "send a war party across the sea to drive them out.'\n");
            int settlements[s_leaderColonyChoices];
            int count = DcListBombardTargets(cityIndex, settlements, s_leaderColonyChoices, true,
                                             " Drive the settlers from @CITYNAME.\n");
            if (count != 0) {
                g_textFormatter.AppendText(" The time is not yet right, chief.\n");
                WordWrap(48, 0);
                PlayLeaderMusic(S2D_Carib_Chief_WeRaid);
                g_leaderSceneAnimation = LEADER_ANIM_CHIEF_MAD;
                int choice = ShowLeaderBox(g_hudWidth / 16, g_hudHeight / 16);
                if (choice != MBR_CANCELLED && choice < count) {
                    g_cities[cityIndex].escortOrAttackMission = DcLaunchBombard(cityIndex, settlements[choice], true);
                    g_textFormatter.SetText("We will crush the weaklings, @PCNAME.\n", g_playerName);
                    ShowLeaderBox(g_hudWidth / 16, g_hudHeight / 16);
                }
                EndLeaderScene();
                StopLeaderMusic();
                return;
            }
        }
#endif
        g_textFormatter.SetText("Our warriors grow tired of the presence of the European colonists. Our war canoe is "
                          "prepared.");
        g_textFormatter.AppendText("Which city is weak and ripe for destruction?\n");
        int cities[s_leaderColonyChoices];
        int count = ListNearbyColonies(cityIndex, cities, " @CITYNAME is corrupt and weak.\n",
                                       " @CITYNAME is weak and corrupt.\n");
        if (count != 0) {
            g_textFormatter.AppendText(" The time is not yet right, chief.\n");
            WordWrap(48, 0);
            PlayLeaderMusic(S2D_Carib_Chief_WeRaid);
            g_leaderSceneAnimation = LEADER_ANIM_CHIEF_MAD;
            int choice = ShowLeaderBox(g_hudWidth / 16, g_hudHeight / 16);
            if (choice != MBR_CANCELLED && choice < count) {
                g_cities[cityIndex].escortOrAttackMission =
                    SpawnDeliveryMission(cityIndex, cities[choice], ST_WarCanoe, NAT_Pirate, MT_IndiansAttackTown);
                g_textFormatter.SetText("We will crush the weaklings, @PCNAME.\n", g_playerName);
                ShowLeaderBox(g_hudWidth / 16, g_hudHeight / 16);
            }
        }
    } else {
#ifdef PIRATES_DC
        // Director's Cut: a diplomatic errand where the chief has nothing new.
        int errand = DcLeaderErrand(cityIndex);
        if (errand != -1) {
            WordWrap(48, 0);
            StopLeaderMusic();
            DcLeaderErrandAnswer(errand, ShowLeaderBox(g_hudWidth / 16, g_hudHeight / 16));
            EndLeaderScene();
            StopLeaderMusic();
            return;
        }
#endif
        g_textFormatter.SetText("'Your face looks very familiar. Our war canoe is presently under repair.'");
        WordWrap(32, 0);
        StopLeaderMusic();
        ShowLeaderBox(g_hudWidth / 12, g_hudHeight / 12);
    }
    EndLeaderScene();
    StopLeaderMusic();
}

static __forceinline int ClampDaughterItemIndex(int scoreLevel)
{
    if (scoreLevel < 0) {
        return 0;
    }
    if (scoreLevel > s_daughterMaxItemIndex) {
        return s_daughterMaxItemIndex;
    }
    return scoreLevel;
}

int ReceiveGiftFromDaughter(int cityIndex, int scoreLevel)
{
    PlayTownSceneAnimation(DAUGHTER_ANIM_REWARD_INFO);
    // A plain or attractive daughter with a high score gives as the next more beautiful one would with less.
    int beauty = g_cities[cityIndex].daughterBeauty;
    if (scoreLevel > s_daughterBeautyBonusAbove && beauty < DB_Beautiful) {
        beauty++;
        scoreLevel -= s_daughterBeautyBonusLevels;
    }
    int items[s_daughterMaxItemIndex + 1];
    switch (beauty % (DB_Beautiful + 1)) {
        case DB_Beautiful:
            if (scoreLevel < s_daughterRelativeNewsBelow && g_player.nRelativesFound < s_daughterMaxRelatives) {
                int ship = CreateRaymondoQuest();
                WordWrap(56, 0);
                g_pendingScreenFlash = s_daughterBoxAnchor;
                SetMessagePicture(g_player.nRelativesFound + PIC_RELATIVE, s_leaderPictureNoFlag);
                ShowMessageBox(g_hudWidth / 5, s_daughterTopY, "", 0, MESSAGE_BOX_NO_TIMEOUT,
                                      (MessageBoxSceneFn)DrawTownScene, 0, -1, 0, 0);
                StopTownDialogSounds();
                g_strBuffer[0] = '\0';
                if (ship != -1 && scoreLevel > s_daughterRelativeVillainAbove) {
                    GetVillainQuestInfo(g_missions[g_ships[ship].missionIndex].villainQuestIndex, -1);
                }
                return 1;
            }
            if (GetClosestCityMission(-1, BMT_VillainRoaming, MT_DefeatMontalban) == -1 &&
                !(g_gameFlags & GF_DefeatedMontalban)) {
                if (GiveMontalbanMission(0) > 0) {
                    SetMessagePicture(PIC_MONTALBAN, s_leaderPictureNoFlag);
                    return 1;
                }
            } else if (g_player.nLostCitiesFound < s_daughterMaxLostCities &&
                       ((g_mapQuests[MQ_LostCity].flags & MAP_QUEST_MISSING_PIECES) ||
                        g_mapQuests[MQ_LostCity].xPosLo == 0)) {
                g_textFormatter.SetText("'I almost forgot, a recent visitor told wondrous tales of the fabled Lost City of "
                                  "the @LOSTCITY. ",
                                  g_player.nLostCitiesFound);
                g_textFormatter.AppendText("I was able to make some quick notes - I will trust these to you for "
                                     "safekeeping.'\n");
                WordWrap(48, 0);
                ShowDaughterBox(g_hudWidth / 8, s_daughterTopY, MESSAGE_BOX_NO_TIMEOUT);
                StopTownDialogSounds();
                if (g_mapQuests[MQ_LostCity].xPosLo != 0) {
                    GiveMapPiece(MQ_LostCity, g_cityStats[cityIndex].xPosLo, g_cityStats[cityIndex].yPosLo, -1, 0);
                }
                GiveMapPiece(MQ_LostCity, g_cityStats[cityIndex].xPosLo, g_cityStats[cityIndex].yPosLo, 1, 0);
                g_strBuffer[0] = '\0';
                return 1;
            }
            // fall through
        case DB_Attractive: {
            // scoreLevel + 1 different items she can still give; when there are not enough, the news of a criminal.
            unsigned int offered = 0;
            for (int i = 0; i <= ClampDaughterItemIndex(scoreLevel); ++i) {
                int item;
                int tries = 0;
                do {
                    item = rand() % s_daughterItemKinds;
                    if (g_player.specialItems[item] < s_daughterItemMaxLevel && !(offered & (1 << item))) {
                        break;
                    }
                } while (++tries < s_daughterItemTries);
                items[i] = item;
                offered |= 1 << item;
                if (tries >= s_daughterItemTries) {
                    goto criminal;
                }
            }
            char nation = g_cityStats[cityIndex].nation;
            int item;
            for (;;) {
                g_textFormatter.SetText("My, @RANK @PCNAME you are such a charming rogue. Perhaps you could use one of "
                                  "these items...\n ",
                                  (unsigned char)g_player.promotions[nation], g_playerName);
                for (int i = 0; i <= ClampDaughterItemIndex(scoreLevel); ++i) {
                    if (g_player.specialItems[items[i]] == 0) {
                        g_textFormatter.AppendText("@PROP1.\n ", items[i]);
                    } else {
                        g_textFormatter.AppendText("@PROP2.\n ", items[i]);
                    }
                }
                WordWrap(52, 0);
                PlayTownSceneAnimation(DAUGHTER_ANIM_ITEMS);
                int choice = ShowDaughterBox(g_hudWidth / 8, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT);
                g_strBuffer[0] = '\0';
                StopTownDialogSounds();
                if (choice == MBR_CANCELLED) {
                    return 1;
                }
                item = items[choice];
                if (g_player.specialItems[item] == 0) {
                    g_textFormatter.SetText("The @PROP1, apparently @PROP3.", item, item);
                } else {
                    g_textFormatter.SetText("The @PROP2, apparently @PROP3.", item, item);
                }
                g_textFormatter.AppendText("\n I'll take it.\n What else have you got?\n");
                SetMessagePicture(item + g_player.specialItems[item] * SPECIAL_ITEM_COUNT + PIC_ITEM, s_leaderPictureNoFlag);
                WordWrap(48, 0);
                PlayTownSceneAnimation(DAUGHTER_ANIM_ITEM);
                if (ShowDaughterBox(g_hudWidth / 6, s_daughterTopY, MESSAGE_BOX_NO_TIMEOUT) != DAUGHTER_ITEM_CHOICE_OTHERS) {
                    break;
                }
                StopTownDialogSounds();
            }
            StopTownDialogSounds();
            char level = g_player.specialItems[item];
            AddLogEvent(LE_PlayerGotItem, item, level, 0);
            g_topPirates[0].uniqueItems++;
            g_player.specialItems[item] = level + 1;
#ifdef PIRATES_DC
            DcArtifactFavor(item);
#endif
            g_textFormatter.SetText("Please come back soon, I look forward to hearing more of your daring adventures.\n");
            PlayTownSceneAnimation(DAUGHTER_ANIM_FAREWELL);
            WordWrap(48, 0);
            g_pendingScreenFlash = s_daughterBoxAnchor;
            g_sceneEndsBoxWait = 1;
            ShowMessageBox(g_hudWidth / 4, s_daughterTopY, "", 0, s_daughterFarewellTimeout,
                                  (MessageBoxSceneFn)DrawTownScene, 0, -1, 0, 0);
            StopTownDialogSounds();
            g_sceneEndsBoxWait = 0;
            g_strBuffer[0] = '\0';
            return 1;
        }
        criminal:
        case DB_Plain: {
            char nation = g_cityStats[cityIndex].nation;
            int mission = g_cities[cityIndex].criminalMission;
            int reward;
            if (mission > 0) {
                reward = g_missions[mission].reward;
                g_textFormatter.SetText("My, @RANK @PCNAME you are such a charming rogue. ",
                                  (unsigned char)g_player.promotions[nation], g_playerName);
                g_textFormatter.AppendText("I believe I mentioned this to you earlier...\n");
            } else {
                int city;
                do {
                    city = rand() % MAJOR_CITIES;
                } while (city == cityIndex || (g_cityStats[city].flags & s_leaderUnreachableCityFlags) ||
                         GetRoughDistanceBetweenCities(city, cityIndex) > s_leaderColonyReach);
                if (g_player.favorWithNations[g_cityStats[city].nation] < s_priceOnHeadFavorBelow) {
                    scoreLevel += 2;
                }
                if (GetRoughDistanceBetweenCities(city, cityIndex) > s_criminalFarDistance) {
                    scoreLevel++;
                }
                if (scoreLevel < s_criminalMinLevel) {
                    scoreLevel = s_criminalMinLevel;
                } else if (scoreLevel > s_criminalMaxLevel) {
                    scoreLevel = s_criminalMaxLevel;
                }
                reward = scoreLevel * s_criminalRewardUnit;
                mission = AddMission(-1, BMT_HuntPerson, city, MT_ApprehendCriminal);
                g_cities[cityIndex].criminalMission = mission;
                g_missions[mission].reward = reward;
                g_missions[mission].issuingCity = cityIndex;
                eVillain villain;
                switch (reward / s_criminalRewardUnit) {
                    case 1:
                        villain = V_Chatterly;
                        break;
                    case 2:
                        villain = V_Farthingsworth;
                        break;
                    case 3:
                        villain = V_Connery;
                        break;
                    case 4:
                        villain = V_Shawshank;
                        break;
                    default:
                        villain = V_Faulkes;
                        break;
                }
                int quest = AddVillainQuest(VQ_ApprehendCriminal, -1, mission, villain);
                short hideout = (short)g_missions[mission].city;
                g_villainQuests[quest].startingCity = hideout;
                g_villainQuests[quest].destinationCity = hideout;
                g_villainQuests[quest].lastSeenTime = g_elapsedGameTicks;
                g_missions[mission].villainQuestIndex = quest;
                g_villainQuests[quest].flags = VQF_LastLocationKnown;
                g_textFormatter.SetText("My, @RANK @PCNAME you are such a charming rogue. ",
                                  (unsigned char)g_player.promotions[nation], g_playerName);
                g_textFormatter.AppendText("I have information that may interest you...\n");
            }
            WordWrap(52, 0);
            ShowDaughterBox(g_hudWidth / 8, g_hudHeight / 16, MESSAGE_BOX_NO_TIMEOUT);
            StopTownDialogSounds();
            char letter = (char)(mission % s_criminalLetterCount + 'A');
            switch (reward / s_criminalRewardUnit) {
                case 1:
                    g_textFormatter.SetText("A 1000 gold reward is offered for a certain Mr. @CHAR. Chatterley who is wanted "
                                      "by the crown for indecency. ",
                                      letter);
                    reward = 1000;
                    break;
                case 2:
                    g_textFormatter.SetText("A 2000 gold reward is offered for a certain Mr. @CHAR. Farthingsworth who is "
                                      "wanted by the crown for embezzlement. ",
                                      letter);
                    reward = 2000;
                    break;
                case 3:
                    g_textFormatter.SetText("A 3000 gold reward is offered for a certain Mr. @CHAR. Connery who is wanted by "
                                      "the crown for espionage. ",
                                      letter);
                    reward = 3000;
                    break;
                case 4:
                    g_textFormatter.SetText("A 4000 gold reward is offered for a certain Mr. @CHAR. Shawshank who is wanted "
                                      "by the crown for blackmail. ",
                                      letter);
                    reward = 4000;
                    break;
                default:
                    g_textFormatter.SetText("A 5000 gold reward is offered for a certain Mr. @CHAR. Faulkes who is wanted by "
                                      "the crown for treason. ",
                                      letter);
                    reward = 5000;
                    break;
            }
            g_textFormatter.AppendText("I have reason to believe he is hiding in the city of @CITYNAME, the tavernkeeper "
                                 "there will assist you.\n",
                                 g_cityNames[g_missions[mission].city]);
            g_textFormatter.AppendText(" Excellent, I'll note that in my log.\n");
            g_missions[mission].reward = reward;
            PlayTownSceneAnimation(DAUGHTER_ANIM_REWARD_INFO);
            AddLogEvent(LE_BountyOfferedForCharacter, MT_ApprehendCriminal, g_missions[mission].city, 0);
            SetMessagePicture(g_villainQuests[g_missions[mission].villainQuestIndex].villain + PIC_VILLAIN, s_leaderPictureNoFlag);
            return 1;
        }
    }
    return 1;
}
