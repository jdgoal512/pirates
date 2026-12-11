#include "town/TownMenu.h"
#include "dc/DcVenice.h"
#include "dc/DcWorld.h"

#include <NiKFMTool.h>
#include <string.h>

#include "audio/AudioControl.h"
#include "audio/AudioManager.h"
#include "audio/GameAudio.h"
#include "audio/TownSounds.h"
#include "core/Angles.h"
#include "core/MathUtil.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/Challenge.h"
#include "game/CityEconomy.h"
#include "game/CrewAllocation.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/MonthlyUpdate.h"
#include "game/SaveGame.h"
#include "game/ShipSpawn.h"
#include "menu/PauseMenu.h"
#include "render/FrameRender.h"
#include "render/ModelParts.h"
#include "render/SceneLighting.h"
#include "render/ShaderChoice.h"
#include "render/Sky.h"
#include "render/Water.h"
#include "sailing/ShipNavigation.h"
#include "sailing/WorldLocations.h"
#include "scene/PirateCaptainEncounter.h"
#include "scene/PlunderScene.h"
#include "scene/TownInterior.h"
#include "terrain/LandscapeConfig.h"
#include "town/Governor.h"
#include "town/Shipwright.h"
#include "town/Tavern.h"
#include "town/TownScene.h"
#include "town/TradeScreen.h"
#include "ui/MessageBox.h"
#include "ui/RetirementScreen.h"
#ifdef PIRATES_MODERN
#include "platform/Gamepad.h"
#include "render/TimedEffects.h"
#include "render/Widescreen.h"
#include "input/Input.h"
#endif

// Scene fades (render/TimedEffects.h), where the original cuts; vanilla cuts. Going from the card into a scene: the
// original's way into the governor's, one more polled frame of the card with the flash pending, which captures it.
// The copy must match the card the player left: the same highlight, and laid out as the card, not as a scene's box
// (ShowMessageBox moves a box in a town scene to the bottom of the screen when its y is even; the tavern sets
// GF_InTownScene before it comes here, and g_hudHeight / 24 is even at some window sizes).
static inline void FadeIntoTownScene(int disabledOptions, int cityIndex)
{
#ifdef PIRATES_MODERN
    if (CanStartSceneFade()) {
        ArmSceneFade();
        unsigned int inTownScene = g_gameFlags & GF_InTownScene;
        g_gameFlags &= ~GF_InTownScene;
        ShowTownCard(TOWN_CARD_POLLED, disabledOptions, cityIndex, g_lastMessageBoxHighlight);
        g_gameFlags |= inTownScene;
    }
#endif
}

// Coming out of a scene, after its last frame and before it is torn down: that frame fades out over the card.
static inline void FadeOutOfTownScene()
{
#ifdef PIRATES_MODERN
    CaptureSceneFade();
#endif
}

// The world the town's screens leave out of the frame (the sky and the sea), and the shadows a landing party's
// town screen draws.
static const int s_townScreenCleared = SCREEN_DRAW_SKY | SCREEN_DRAW_WATER;
static const int s_townScreenLanding = SCREEN_DRAW_SHADOWS;
// The landscape manager's streaming interval: set to it, the landscape streams at its next update.
static const unsigned int s_townLandscapeStreamingInterval = 10;
#ifdef PIRATES_DC
#define s_townUpgradeKinds DcUpgradeKinds()  // Director's Cut: the Boarding Platform's towns too
#else
static const int s_townUpgradeKinds = 8;
#endif
static const float s_townArrivalFade = 1.0f;
static const float s_townMusicFade = 2.0f;
static const float s_townAmbienceStopAtOnce = -1.0f;
static const float s_townMayorAmbienceFade = 1.0f;
static const float s_townCardAnchor = 1.0f;
static const float s_townLeaderAnchor = 2.0f;
static const float s_townPlunderAnchor = -0.5f;
static const int s_townTimePassingMs = 1500;
// A colony's shop: a third of the merchant's gold, at most 99 of a good; a settlement's stock is random.
static const int s_townShopGoldShare = 3;
static const int s_townMaxStock = 99;
static const int s_townSettlementStockScale = 200;
static const int s_townJewelryOfferChance = 3;  // one day in this many the shop offers jewelry, until he has some
// A major city turns the player away at the gate when his favour there is below the difficulty less this, or its
// anger reaches 50 for each point of (his favour + his rank there - the difficulty + this).
static const int s_townHostileFavorMargin = 4;
static const int s_townAngerToleranceBase = 5;
static const int s_townMajorCityFavorAnger = 50;
static const int s_townAnnoyingCaptainChance = 40;
static const int s_townAnnoyingCaptainMinGold = 1000;
// The menu's offers as the player leaves (Apprentice only, but the merchant's).
static const int s_townRecruitOfferMin = 5;
static const int s_townRecruitOfferTicks = 12000;
static const int s_townSellOfferMinGoods = 100;
static const int s_townSellOfferTicks = 36000;
static const int s_townMutinyMinCrew = 40;
static const int s_townMinDeserters = 2;  // and up to a quarter of the crew more
// Dividing the plunder is offered after so many months: of the voyage in a settlement, of the game elsewhere.
static const int s_settlementDivideMonths = 2;
static const int s_settlementDivideMonthsApprentice = 12;
static const int s_townDivideMonths = 2;
static const int s_townDivideMonthsApprentice = 6;
static const int s_townWealthPerDescription = 20;
static const int s_townWealthRich = 50;
static const int s_townPeoplePerPopulationLevel = 200;
// Divide the plunder: the player's share in percent by difficulty, a share's description per 25 gold a man.
static const int s_plunderGoldPerShareText = 25;
static const int s_plunderLevelUpGold = 10000;
static const int s_plunderNewVoyageFood = 1000;
static const int s_plunderMinMonths = 6;
static const int s_plunderMonthsSpread = 6;
static const int s_plunderMonthTimeout = 1000;
static const int s_plunderAgeRetired = 7;
static const int s_plunderHealthyAgeLevel = 2;  // up to this age level the player's health is still good
static const int s_plunderMinGold = 100;
static const int s_plunderMaxGold = 99999;
static const int s_monthsPerYear = 12;

// The options of the town's questions, as the box returns them.
enum ePlunderChoice {
    PLUNDER_CHOICE_DIVIDE = 0,        // "OK, sounds good."
    PLUNDER_CHOICE_CONTINUE = 0,      // the second box: "Continue as ... captain."
    PLUNDER_CHOICE_CHANGE_LEVEL = 1,  // "Advance to" / "Revert to"; without either, the retirement is this option
};
enum eRetireChoice {
    RETIRE_CHOICE_YES = 1,            // "Yes, it is time."
};
// The crew's suggestions as the player leaves on Apprentice: "Let's sign them up.", "Very well, tell him I'm
// coming.", "Let's sell them then." against "No matter, cast off!".
enum eTownSuggestionChoice {
    SUGGESTION_CHOICE_ACCEPT = 0,
};

static const char s_townNationLetters[] = "sefdp";
// The flag on the town card, by 2 * (the nation, or 5 + the nation for a settlement) + whether the town is rich:
// its position, its angles in degrees and its size in percent.
static const int s_townCardFlagPositions[20][3] = {
    { -60, 10, 90 },  { -21, 0, 110 }, { -280, -1, 41 }, { -234, 0, 84 }, { -147, 0, 58 },
    { -104, 0, 148 }, { -92, 0, 190 }, { -398, 0, 57 },  { -9, 0, 252 },  { -9, 0, 252 },
    { -170, 0, 38 },  { -170, 0, 38 }, { -71, 0, 113 },  { -71, 0, 113 }, { 51, 0, 135 },
    { 51, 0, 135 },   { -95, 0, 111 }, { -95, 0, 111 },  { -9, 0, 252 },  { -9, 0, 252 },
};
static const int s_townCardFlagAngles[20][3] = {
    { -137, 2, 0 },  { -134, 2, 0 }, { -159, -2, 0 }, { -182, 0, 0 },  { -144, 0, 0 },
    { -226, 0, 10 }, { -150, 0, 0 }, { -148, 0, 0 },  { -153, 9, 17 }, { -153, 9, 17 },
    { -149, 0, 0 },  { -149, 0, 0 }, { -153, 0, 0 },  { -153, 0, 0 },  { -143, 0, 0 },
    { -143, 0, 0 },  { -191, 0, 5 }, { -191, 0, 5 },  { -153, 9, 17 }, { -153, 9, 17 },
};
static const int s_townCardFlagSizes[20] = {
    18, 18, 20, 19, 21, 18, 15, 22, 25, 25, 22, 22, 16, 16, 16, 16, 16, 16, 25, 25,
};
static const int s_townSettlementFlagOffset = 5;
static const int s_townMaxFlagLevel = 3;

void PlayTownAmbience(int group)
{
    if (!g_audioManager.m_queueDisabled) {
        AudioCommand command;
        command.type = AC_PlaySoundGroup;
        command.args[0] = group;
        command.args[1] = -1;
        command.values[0] = -1.0f;
        command.objects[0] = &g_townAmbience;
        g_audioManager.m_queue.Post(command);
    }
}

void StopTownAmbience(float fadeTime)
{
    AudioCommand command;
    command.type = AC_StopSoundGroup;
    command.objects[0] = &g_townAmbience;
    command.values[0] = fadeTime;
    g_audioManager.m_queue.Post(command);
}

static __forceinline void StartTownMusic(int music)
{
    QueuePlayMusic(music, true, s_townMusicFade, true, -1, -1, -1, NULL, g_townMusicVariant);
}

// Villages and missions have no music of their own.
static __forceinline bool HasTownMusic(const CityStats& stats)
{
    return stats.nation < NAT_Indian || stats.nation > NAT_Jesuit;
}

static __forceinline int ShowPlunderBox(unsigned int timeoutMs)
{
    return ShowMessageBox(g_hudWidth / 16, g_hudHeight / 16, "", 0, timeoutMs, DrawPlunderScene, NULL, -1, false,
                          false);
}

bool WillCityTradeWithPlayer(int cityIndex)
{
    const CityStats& stats = g_cityStats[cityIndex];
#ifdef PIRATES_MODERN
    // Indian relations: a village trades with a player who has the Indian artifact and has not wronged the Indians.
    if (g_bIndianRelations && stats.nation == NAT_Indian) {
        return g_player.specialItems[IT_IndianArtifact] != 0 && g_player.favorWithNations[NAT_Indian] >= 0;
    }
    // Pirate-haven relations: a haven does not trade with a pirate-hunter or with the one who dug up its captain's
    // treasure.
    if (g_bPirateHavenRelations && stats.nation == NAT_Pirate) {
        return g_player.favorWithNations[NAT_Pirate] >= HAVEN_HOSTILE_FAVOR_BELOW && !HasHavenCaptainGrudge(cityIndex);
    }
#endif
    if (stats.nation == NAT_Spanish && g_player.allegiance != NAT_Spanish) {
        int disguise = g_player.specialItems[IT_Disguise];
        if (((unsigned char)g_player.promotions[NAT_Spanish] <= -disguise ||
             g_cities[cityIndex].playerFavor + g_player.favorWithNations[NAT_Spanish] < disguise * -5) &&
            stats.wealthLevel / 5 + stats.populationLevel > 25 && stats.type != CT_Settlement) {
            return false;
        }
    }
#ifdef PIRATES_MODERN
    // EnemyMerchantsRefuse: the rule above for every European nation, its rank part for a nation at war with the
    // player's own (as Spain is with every other, to the Spaniards) and its favour part for any.
    if (g_bEnemyMerchantsRefuse && stats.nation >= NAT_Spanish && stats.nation <= NAT_Dutch) {
        int disguise = g_player.specialItems[IT_Disguise];
        bool enemy = stats.nation != g_player.allegiance && g_player.allegiance >= NAT_Spanish &&
                     g_player.allegiance < NATION_SLOTS &&
                     g_warPeace[stats.nation * NATION_SLOTS + g_player.allegiance] == WP_War;
        if (((enemy && (unsigned char)g_player.promotions[stats.nation] <= -disguise) ||
             g_cities[cityIndex].playerFavor + g_player.favorWithNations[stats.nation] < disguise * -5) &&
            stats.wealthLevel / 5 + stats.populationLevel > 25 && stats.type != CT_Settlement) {
            return false;
        }
    }
#endif
    return true;
}

bool CanCityBuyPlayerGoods(int cityIndex)
{
    bool canBuy = false;
    int gold = g_curCityStock[GT_Gold];
    for (int good = GT_Food; good <= GT_Sugar; ++good) {
        if (g_player.stock[good] != 0 && g_cities[cityIndex].goodPrices[good] <= gold) {
            canBuy = true;
        }
    }
    return canBuy;
}

void VisitMerchant(int cityIndex)
{
    if (!WillCityTradeWithPlayer(cityIndex)) {
        BeginLeaderScene(cityIndex, true);
        g_leaderScenePlayingAnim = LEADER_ANIM_MERCHANT_IDLE;
        g_leaderScenePrevAnim = LEADER_ANIM_MERCHANT_SOLD;
#ifdef PIRATES_MODERN
        // The Minor Relations refusals (WillCityTradeWithPlayer), in a wider box than the Spaniards' one line.
        const char* refusal = NULL;
        if (g_bIndianRelations && g_cityStats[cityIndex].nation == NAT_Indian) {
            refusal = g_player.specialItems[IT_IndianArtifact] == 0 ? g_textIndianNoHelp : g_textIndianCruel;
        } else if (g_bPirateHavenRelations && g_cityStats[cityIndex].nation == NAT_Pirate) {
            refusal = g_player.favorWithNations[NAT_Pirate] < HAVEN_HOSTILE_FAVOR_BELOW ? g_textPirateHunter
                                                                                       : g_textCaptainGrudge;
        } else if (g_bEnemyMerchantsRefuse && g_cityStats[cityIndex].nation >= NAT_Spanish
                   && g_cityStats[cityIndex].nation <= NAT_Dutch
                   && !(g_cityStats[cityIndex].nation == NAT_Spanish && g_player.allegiance != NAT_Spanish)) {
            // EnemyMerchantsRefuse: the Spaniards' "heretics" stays theirs; another nation's merchant turns away the
            // enemy of his King, or a villain in bad standing with the town and the nation.
            int nation = g_cityStats[cityIndex].nation;
            bool enemy = nation != g_player.allegiance && g_player.allegiance >= NAT_Spanish
                         && g_player.allegiance < NATION_SLOTS
                         && g_warPeace[nation * NATION_SLOTS + g_player.allegiance] == WP_War;
            refusal = enemy ? g_textMerchantEnemy : g_textMerchantVillain;
        }
        if (refusal != NULL) {
            g_textFormatter.SetText(refusal);
            WordWrap(48, 0);
            ShowMessageBox(g_hudWidth / 16, g_hudHeight / 16, "", 0, MESSAGE_BOX_NO_TIMEOUT, NULL, UpdateLeaderScene,
                           -1, false, false);
        } else {
            g_textFormatter.SetText("We do not trade with @NATIONALITY heretics.\n", (int)g_player.allegiance);
            ShowMessageBox(g_hudWidth / 4, g_hudHeight / 12, "", 0, MESSAGE_BOX_NO_TIMEOUT, NULL, UpdateLeaderScene,
                           -1, false, false);
        }
#else
        g_textFormatter.SetText("We do not trade with @NATIONALITY heretics.\n", (int)g_player.allegiance);
        ShowMessageBox(g_hudWidth / 4, g_hudHeight / 12, "", 0, MESSAGE_BOX_NO_TIMEOUT, NULL, UpdateLeaderScene, -1,
                       false, false);
#endif
        FadeOutOfTownScene();
        EndLeaderScene();
        return;
    }
    if (g_townMusicVariant != NAT_Indian && g_townMusicVariant != NAT_Jesuit) {
        PlayTownAmbience(TOWN_AMBIENCE_MERCHANT);
    }
    memcpy(g_curCityPrevStock, g_curCityStock, sizeof(g_curCityPrevStock));
#ifdef PIRATES_MODERN
    {
        TradeScreen* screen = new TradeScreen(false, cityIndex, TM_Merchant, g_curCityStock, g_curCityPrices, -1);
        // A village's or mission's trader leaves with the original's flash (EndLeaderScene).
        if (!g_bLeaderSceneIsVillage && !g_bLeaderSceneIsMission) {
            FadeOutOfTownScene();
        }
        delete screen;
    }
#else
    delete new TradeScreen(false, cityIndex, TM_Merchant, g_curCityStock, g_curCityPrices, -1);
#endif
    g_framesToSkip = 1;
    City& town = g_cities[cityIndex];
    for (int good = GT_Food; good < GT_Cannons; ++good) {
        town.shopGoods[good] += g_curCityStock[good] - g_curCityPrevStock[good];
    }
    town.baseShopGold += g_curCityStock[GT_Gold] - g_curCityPrevStock[GT_Gold];
    SetGoodPrices(cityIndex);
    if (g_townMusicVariant != NAT_Indian && g_townMusicVariant != NAT_Jesuit) {
        QueueStopSound2D(&g_governorSpeech, -1, -1.0f);
        StopTownAmbience(s_townAmbienceStopAtOnce);
    }
}

void VisitShipwright(int cityIndex)
{
    PlayTownAmbience(TOWN_AMBIENCE_SHIPWRIGHT);
    int upgrade = (g_cities[cityIndex].daughterBeauty + cityIndex) % s_townUpgradeKinds;
    const CityStats& stats = g_cityStats[cityIndex];
    bool hasShipwright = stats.nation <= NAT_Pirate;
#ifdef PIRATES_DC
    // Director's Cut: Venice's towns, and the large Indian and Jesuit towns.
    if ((stats.nation == NAT_Venice && IsDcEnabled(DC_Venice))
        || ((stats.nation == NAT_Indian || stats.nation == NAT_Jesuit) && cityIndex < MAJOR_CITIES
            && IsDcEnabled(DC_AllOwners))) {
        hasShipwright = true;
    }
#endif
    if (hasShipwright) {
        if (stats.type == CT_Settlement) {
            upgrade = -1;
        }
        delete new Shipwright(upgrade, cityIndex);
    }
    StopTownAmbience(s_townAmbienceStopAtOnce);
}

#ifdef PIRATES_MODERN
// The crew's morale after the plunder is divided: the original's gold per man, or the Challenge Pack's formula.
static void SetDivisionMorale()
{
    if (g_bReformedCrewHappiness) {
        g_player.morale = (short)GetReformedDivisionMorale();
    } else if (g_player.crew != 0) {
        g_player.morale = (short)((g_player.stock[GT_Gold] / g_player.crew / 4 + g_player.morale) / 2);
    }
}
#endif

bool DivideLoot()
{
    short sharePercents[5];
    sharePercents[0] = 5;
    sharePercents[1] = 10;
    sharePercents[2] = 20;
    sharePercents[3] = 30;
    sharePercents[4] = 50;
    int playerShare = sharePercents[g_difficulty] * g_player.stock[GT_Gold] / 100;
    int crewShare;
    if (g_player.crew != 0) {
        crewShare = (g_player.stock[GT_Gold] - playerShare) / g_player.crew;
    } else {
        crewShare = 0;
    }
    int age;
    int choice;
    bool twoChoices;
#ifdef PIRATES_MODERN
    bool moraleDivided = false;
#endif
    for (;;) {
        g_textFormatter.SetText("With great anticipation, the loot is divided among the crew. ");
        const char* shareText;
#ifdef PIRATES_MODERN
        int shareStep = g_bReformedCrewHappiness ? GetReformedShareStep()
                                                 : g_player.stock[GT_Gold] / (g_player.crew + 1) / s_plunderGoldPerShareText;
        switch (shareStep) {
#else
        switch (g_player.stock[GT_Gold] / (g_player.crew + 1) / s_plunderGoldPerShareText) {
#endif
            case 0:
                shareText = "Each man angrily takes a paltry @NUM \x01 as his share. ";
                break;
            case 1:
                shareText = "Each man grudgingly takes a modest @NUM \x01 as his share. ";
                break;
            case 2:
                shareText = "Each man willingly takes @NUM \x01 as his share. ";
                break;
            case 3:
                shareText = "Each man gladly takes a pile of @NUM \x01 as his share. ";
                break;
            default:
                shareText = "Each man eagerly takes a small fortune of @NUM \x01 as his share. ";
                break;
        }
        g_textFormatter.AppendText(shareText, crewShare);
#ifdef PIRATES_MODERN
        // Gameplay fix: the original sets the crew's morale from the division here, as the offer is shown, so merely
        // looking at it (and saying "divide later") moves the morale, usually down; the fix sets it once, when the
        // player agrees to divide.
        if (!IsFixEnabled(FIX_DivideLootMorale)) {
            SetDivisionMorale();
        }
#else
        if (g_player.crew != 0) {
            g_player.morale = (short)((g_player.stock[GT_Gold] / g_player.crew / 4 + g_player.morale) / 2);
        }
#endif
        g_textFormatter.AppendText("You'll be able to keep your flagship @SHIPNAME. ", g_playerShipNames[0]);
        g_textFormatter.AppendText("As @DIFFICULTY captain, your @SHARE percent share of the loot comes to @NUM \x01.\n",
                             g_difficulty, g_difficulty, playerShare);
        g_textFormatter.AppendText(" OK, sounds good.\n Never mind, we'll divide later.\n");
        WordWrap(32, 0);
        BeginPlunderScene(PS_DIVIDE_PLUNDER_ASK, -1, false);
        g_pendingScreenFlash = s_townPlunderAnchor;
        if (ShowPlunderBox(MESSAGE_BOX_NO_TIMEOUT) != PLUNDER_CHOICE_DIVIDE) {
            EndPlunderScene();
            return false;
        }
#ifdef PIRATES_MODERN
        if (IsFixEnabled(FIX_DivideLootMorale) && !moraleDivided) {
            SetDivisionMorale();
            moraleDivided = true;
        }
#endif
        EndPlunderScene();
        BeginPlunderScene(PS_DIVIDE_PLUNDER, -1, false);
        twoChoices = false;
        age = GetAgeLevel();
        if (age <= s_plunderHealthyAgeLevel) {
            g_textFormatter.SetText("Your health is @HEALTH and as the months pass you quickly become bored with life on "
                              "land. ",
                              age);
        } else {
            g_textFormatter.SetText("Though your health is @HEALTH, still as the months pass you quickly become bored with "
                              "life on land. ",
                              age);
        }
        g_textFormatter.AppendText("And so your flagship is refit and a bold crew assembled as you prepare to set sail for "
                             "further adventures!\n");
        if (g_difficulty < DIF_Swashbuckler && g_player.stock[GT_Gold] >= s_plunderLevelUpGold) {
            g_textFormatter.AppendText(" Continue as @DIFFICULTY captain.\n", g_difficulty);
            g_textFormatter.AppendText(" Advance to @DIFFICULTY captain.\n", g_difficulty + 1);
            g_textFormatter.AppendText(" Retire from pirating.\n");
        } else if (g_difficulty > DIF_Apprentice && g_player.stock[GT_Gold] < s_plunderLevelUpGold) {
            g_textFormatter.AppendText(" Continue as @DIFFICULTY captain.\n", g_difficulty);
            g_textFormatter.AppendText(" Revert to @DIFFICULTY captain.\n", g_difficulty - 1);
            g_textFormatter.AppendText(" Retire from pirating.\n");
        } else {
            g_textFormatter.AppendText(" Continue as @DIFFICULTY captain.\n", g_difficulty);
            g_textFormatter.AppendText(" Retire from pirating.\n");
            twoChoices = true;
        }
        if (age == s_plunderAgeRetired) {
            g_textFormatter.SetText("Time and the ravages of the sea have taken their toll on your health. ");
            g_textFormatter.AppendText("After @NUM years of action and adventure, it is finally time to retire.\n",
                                 g_elapsedYears);
        }
        WordWrap(30, 0);
        choice = ShowPlunderBox(MESSAGE_BOX_NO_TIMEOUT);
        if (age == s_plunderAgeRetired) {
            choice = !twoChoices + 1;
        }
        if (choice == MBR_CANCELLED) {
            EndPlunderScene();
            continue;
        }
        if (choice != !twoChoices + 1) {
            break;
        }
        // Retire.
        if (age == s_plunderAgeRetired) {
            goto retire;
        }
        g_textFormatter.SetText("Are you sure you want to retire and end your career?\n No, adventure awaits.\n Yes, it is "
                          "time.\n");
        WordWrap(30, 0);
        if (ShowPlunderBox(MESSAGE_BOX_NO_TIMEOUT) == RETIRE_CHOICE_YES) {
            goto retire;
        }
        EndPlunderScene();
    }

    // A new voyage: some months ashore, then the flagship sails with a tenth of what is left.
    if (choice == PLUNDER_CHOICE_CHANGE_LEVEL && !twoChoices) {
        g_difficulty += (g_player.stock[GT_Gold] >= s_plunderLevelUpGold) * 2 - 1;
    }
    g_player.bankedGold += playerShare;
    g_talkedToInTavern = 0;
    g_player.stock[GT_Food] = s_plunderNewVoyageFood;
    PassTime(s_townTimePassingMs);
    g_gameFlags |= GF_PassingTime;
    for (int month = 0; month < rand() % s_plunderMonthsSpread + s_plunderMinMonths; ++month) {
        g_elapsedGameTicks += TICKS_PER_MONTH;
        OnNewMonth();
        QueuePlaySound2D(S2D_Generic_ShipBell, -1, -1, -1, NULL, -1.0f, -1);
        g_textFormatter.SetText("@MONTH @NUM\n", g_elapsedGameTicks / TICKS_PER_MONTH % s_monthsPerYear, g_eraStartYear + g_elapsedYears);
        ShowPlunderBox(s_plunderMonthTimeout);
    }
    EndPlunderScene();
    g_gameFlags &= ~GF_PassingTime;
    int gold;  // not initialised here: the goto retire above jumps past it
    gold = g_player.stock[GT_Gold] - sharePercents[g_difficulty] * g_player.stock[GT_Gold] / 100;
    g_framesToSkip = 1;
    ResetPlayer(false, RST_KeepFlagship);
    UpdateCrewAndCargoAllocation(0, 1);
    gold /= 10;
    if (gold < s_plunderMinGold) {
        g_player.stock[GT_Gold] = s_plunderMinGold;
        return true;
    }
    if (gold > s_plunderMaxGold) {
        gold = s_plunderMaxGold;
    }
    g_player.stock[GT_Gold] = gold;
    return true;

retire:
    EndPlunderScene();
    g_player.bankedGold += playerShare;
    ShowRetirementScreen();
    if (!g_bQuitting) {
        g_bQuitting = 1;
        g_bAudioDuringQuit = 1;
    }
    return false;
}

void BuildTownCardScene(int cityIndex)
{
    if (g_spTownCardScene != 0) {
        return;
    }
    const CityStats& stats = g_cityStats[cityIndex];
    int nation = stats.nation;
    if (nation < NAT_Spanish) {
        nation = NAT_Spanish;
    } else if (nation > NAT_Pirate) {
        nation = NAT_Pirate;
    }
    String path;
    path.Format("tm_%c_menu.nif", s_townNationLetters[nation]);
    g_spTownCardScene = new SceneModel(path.m_chars, 0, g_spSetRoot, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    if (nation != NAT_Pirate) {
        String backdrop;
        if (stats.type == CT_Settlement) {
            backdrop.Format("Tm_%c_settlement.dds", s_townNationLetters[nation]);
        } else {
            backdrop.Format("Tm_%c_townback_%s.dds", s_townNationLetters[nation],
                            stats.wealthLevel / s_townWealthRich < 1 ? "poor" : "rich");
        }
        ReplaceTexture(g_spTownCardScene->GetRoot(), 0, "transparent.tga", backdrop.m_chars);
    }
    PushModelCamera(g_spTownCardScene, "Camera01");
    g_spCamera->Update(0.0f, true);
    SetCameraNearFar(g_spCamera, 1.0f, 100000.0f);
    g_townCardCity = cityIndex;
    g_bTownCardSceneBuilt = 1;
}

void DrawTownCardScene()
{
    const CityStats& stats = g_cityStats[g_townCardCity];
    int rich = stats.wealthLevel / s_townWealthRich >= 1;
    int kind = stats.type;
    int place = stats.nation;
    if (kind == CT_Settlement) {
        rich = 0;
        kind = place;
        place += s_townSettlementFlagOffset;
    }
    NiMatrix3 rotation = MakeEulerRotation(0.0f, 0.0f, 0.0f);
#ifdef PIRATES_MODERN
    // Exact: whole ms held the town's animations above 1000 frames a second.
    g_spTownCardScene->Draw(0, 0, 0, rotation, 100, -1, g_currentScaledInputLogTimeMs);
#else
    g_spTownCardScene->Draw(0, 0, 0, rotation, 100, -1, (int)(g_currentScaledInputLogTimeSecs * 1000.0f));
#endif
#ifdef PIRATES_MODERN
    // Widescreen: the card is a 4:3 painting (the town's backdrop on a plane of tm_?_menu.nif) with the 3D town
    // composed against it, not a set: centred with black bars, as the 2D paintings. Past the painting's edge the
    // widened camera saw the bare sky and sea. Vanilla has a 4:3 screen.
    PillarboxFrame();
#endif
    int flag = rich + place * 2;
    SceneModel* model = DrawModelAt(g_cityFlagModel, s_townCardFlagPositions[flag][0], s_townCardFlagPositions[flag][1],
                                     s_townCardFlagPositions[flag][2],
                                     DegreesToHeading(s_townCardFlagAngles[flag][0]),
                                     DegreesToHeading(s_townCardFlagAngles[flag][1]),
                                     DegreesToHeading(s_townCardFlagAngles[flag][2]), -1,
#ifdef PIRATES_MODERN
                                     g_currentScaledInputLogTimeMs, s_townCardFlagSizes[flag]);
#else
                                     (int)(g_currentScaledInputLogTimeSecs * 1000.0f), s_townCardFlagSizes[flag]);
#endif
    int level = stats.wealthLevel / s_townWealthRich;
    if (level < 0) {
        level = 0;
    } else if (level > s_townMaxFlagLevel) {
        level = s_townMaxFlagLevel;
    }
    model->SetFlagTexture(g_nationCodes[kind], level);
}

void PrepareTownCard(int cityIndex, String* background)
{
    int nation = g_cityStats[cityIndex].nation;
    if (nation >= NAT_Spanish && nation <= NAT_Pirate) {
        BuildTownCardScene(cityIndex);
        return;
    }
    if (nation == NAT_Indian) {
        background->Format("native_back.dds");
        return;
    }
    if (nation == NAT_Jesuit) {
        background->Format("mission_back.dds");
        return;
    }
    background->Format("Tm_f_townback_rich.dds");
}

#ifdef PIRATES_MODERN
int ShowTownCard(int timeout, int disabledOptions, int cityIndex, int highlighted)
#else
int ShowTownCard(int timeout, int disabledOptions, int cityIndex)
#endif
{
#ifndef PIRATES_MODERN
    const int highlighted = -1;
#endif
    String background;
    PrepareTownCard(cityIndex, &background);
    const char* picture;
    MessageBoxSceneFn draw;
    if (g_bTownCardSceneBuilt) {
        picture = "";
        draw = DrawTownCardScene;
    } else {
        picture = background.m_chars;
        draw = 0;
    }
    int choice = ShowMessageBox(g_hudWidth / 12, g_hudHeight / 24, picture, disabledOptions, timeout, draw, NULL,
                                highlighted, false, false);
    if (g_spTownCardScene != 0) {
        PopCamera();
        g_spTownCardScene = 0;
        g_bTownCardSceneBuilt = 0;
    }
    return choice;
}

bool VisitTown(int cityIndex)
{
#ifdef PIRATES_MODERN
    PadTownMenuScope padTownMenu;
#endif
    PushTownScreenState();
    CityStats& stats = g_cityStats[cityIndex];
    City& town = g_cities[cityIndex];
#ifdef PIRATES_MODERN
    // Gameplay fix (FIX_AppointedTownAttack): a town the player gave a governor is approached like any other. The
    // original skipped the approach for it (and so the attack, by sea or on foot) until the plunder was next divided.
    bool appointed = (stats.flags & CF_PlayerInstalledGovernor) && !IsFixEnabled(FIX_AppointedTownAttack);
#else
    bool appointed = (stats.flags & CF_PlayerInstalledGovernor) != 0;
#endif
    if (cityIndex < MAJOR_CITIES && !appointed) {
        // A town that hates the player (or any town, to a landing party) has to be approached first.
        int favor = g_player.favorWithNations[stats.nation] + town.playerFavor;
        if (favor < g_difficulty - s_townHostileFavorMargin ||
            town.angerAtPlayer >= (town.playerFavor + (unsigned char)g_player.promotions[stats.nation] - g_difficulty + s_townAngerToleranceBase) *
                                      s_townMajorCityFavorAnger ||
            (g_gameFlags & GF_InLandingParty)) {
            if (favor < g_difficulty - s_townHostileFavorMargin ||
                town.angerAtPlayer >=
                    (town.playerFavor + (unsigned char)g_player.promotions[stats.nation] - g_difficulty + s_townAngerToleranceBase) *
                        s_townMajorCityFavorAnger) {
                QueuePlaySound2D(S2D_Sailing_ECannon, -1, -1, -1, NULL, -1.0f, -1);
            }
            PopScreenState();
            g_pLandscapeManager->m_framesSinceStreaming = s_townLandscapeStreamingInterval;
            if (!ApproachTown(cityIndex)) {
                return false;
            }
            PushTownScreenState();
        }
    }
    StopSailingSounds();
    StartTownSounds(false);
    WaitCursor wait;
    AddLogEvent(LE_PlayerVisitedCity, cityIndex, 0, 0);
    QueuePlayMusic(S2D_Carib_Town_Main_Music, true, s_townArrivalFade, false, -1, -1, -1, NULL, g_townMusicVariant);
    g_lastCityVisited = cityIndex;

    int disabledOptions;
    int pirateHere;
    int choice;
    int waterDetail;
#ifdef PIRATES_MODERN
    int padLine = -1;  // the menu's line the pad left it by (-1: the menu's own start)
#endif
restock:
    // The day's offers and the shop's stock.
    g_curUpgradeOffered = (town.daughterBeauty + cityIndex) % s_townUpgradeKinds;
    disabledOptions = 0;
    g_curSpecialItemOffered = rand() % SPECIAL_ITEM_COUNT;
    if (rand() % s_townJewelryOfferChance == 0 && g_player.specialItems[IT_Jewelry] == 0) {
        g_curSpecialItemOffered = IT_Jewelry;
    }
    g_tavernRecruitResult = (g_curRecruitableMen >= TAVERN_MIN_RECRUITS) - 1;
    for (int good = 0; good < GOOD_TYPE_COUNT; ++good) {
        g_curCityStock[good] = 0;
        g_curCityPrices[good] = 0;
    }
    g_talkedToInTavern = 0;
    stats.flags = (eCityFlags)(stats.flags & ~(CF_PromotedThisVisit | CF_DaughterCameThisVisit));
#ifdef PIRATES_DC
    // Director's Cut: a large Pirate, Indian or Jesuit town's merchant trades from the town's economy.
    switch (DcIsLargeOwnerTown(cityIndex) ? (int)NAT_Spanish : (int)stats.nation) {
#else
    switch (stats.nation) {
#endif
        case NAT_Pirate:
            g_curCityStock[GT_Gold] = rand() % 100;
            g_curCityPrices[GT_Gold] = 1;
            g_curCityStock[GT_Food] = rand() % 10 + 5;
            g_curCityPrices[GT_Food] = 5;
            g_curCityPrices[GT_Spice] = 5;
            g_curCityPrices[GT_Luxuries] = 10;
            g_curCityPrices[GT_Goods] = 2;
            g_curCityPrices[GT_Sugar] = 2;
            disabledOptions = 0;
            g_curRecruitableMen = town.baseRecruitableMen;
            break;
        case NAT_Indian:
            g_curCityStock[GT_Gold] = rand() % 50;
            g_curCityPrices[GT_Gold] = 1;
            g_curCityStock[GT_Food] = rand() % 10 + 5;
            g_curCityPrices[GT_Food] = 25 / (g_curCityStock[GT_Food] + 1);
            g_curCityPrices[GT_Luxuries] = 10;
            g_curCityPrices[GT_Goods] = 10;
            g_curCityStock[GT_Spice] = rand() % 5;
            g_curCityPrices[GT_Spice] = 2;
            g_curCityStock[GT_Sugar] = rand() % 10;
            g_curCityPrices[GT_Sugar] = 1;
            g_curRecruitableMen = 0;
            g_tavernRecruitResult = TAVERN_RECRUITS_ABSENT;
            goto stocked;
        case NAT_Jesuit:
            g_curCityStock[GT_Gold] = rand() % 100;
            g_curCityPrices[GT_Gold] = 1;
            g_curCityStock[GT_Food] = rand() % 10 + 2;
            g_curCityPrices[GT_Food] = 10;
            g_curCityPrices[GT_Luxuries] = 2;
            g_curCityPrices[GT_Spice] = 2;
            g_curCityPrices[GT_Goods] = 2;
            g_curCityPrices[GT_Sugar] = 1;
            g_curRecruitableMen = 0;
            g_tavernRecruitResult = TAVERN_RECRUITS_ABSENT;
            goto stocked;
        default: {
            g_curCityStock[GT_Gold] = town.baseShopGold / s_townShopGoldShare;
            g_curCityPrices[GT_Gold] = 1;
            SetGoodPrices(cityIndex);
            for (int good = GT_Food; good <= GT_Cannons; ++good) {
                int price = town.goodPrices[good];
                int stock = town.shopGoods[good];
                g_curCityPrices[good] = price;
                if (stock < 0) {
                    stock = 0;
                } else if (stock > s_townMaxStock) {
                    stock = s_townMaxStock;
                }
                g_curCityStock[good] = stock;
                if (stats.type == CT_Settlement) {
                    int most = s_townSettlementStockScale / (price + 1);
                    g_curCityStock[good] = most > 0 ? rand() % most : 0;
                }
                if (good == GT_Luxuries || good == GT_Spice) {
                    g_curCityStock[good] /= 2;
                }
                if (good == GT_Cannons) {
                    g_curCityStock[GT_Cannons] /= 4;
                }
            }
            int men = GetCrewHappiness() * town.baseRecruitableMen * 20 / (g_topPirates[0].ordinal + 10);
            g_curRecruitableMen = men / (GetAgeLevel() + 3);
            if (g_curRecruitableMen < TAVERN_MIN_RECRUITS) {
                g_curRecruitableMen = 0;
            }
            if (stats.type == CT_Settlement) {
                g_curCityStock[GT_Gold] = rand() % 100 + 50;
                g_curCityStock[GT_Food] = rand() % 10 + 5;
            }
            if (rand() % s_townAnnoyingCaptainChance <= g_difficulty + 2 &&
                g_player.stock[GT_Gold] > s_townAnnoyingCaptainMinGold && cityIndex < MAJOR_CITIES) {
                stats.flags = (eCityFlags)(stats.flags | CF_HasAnnoyingCaptainInTavern);
            }
            if (stats.flags & CF_NoHarbour) {
                disabledOptions = 1 << TOWN_OPTION_SHIPWRIGHT;
            }
            break;
        }
    }
    g_tavernRecruitResult = g_curRecruitableMen == 0 ? TAVERN_RECRUITS_ABSENT : TAVERN_RECRUITS_WAITING;
stocked:
    // A pirate haven's captain: the top pirate based here, if any.
    pirateHere = -1;
    if (stats.nation == NAT_Pirate) {
        for (int pirate = 1; pirate < TOP_PIRATE_COUNT; ++pirate) {
            if (g_topPirates[pirate].goldPlundered != 0 && g_topPirates[pirate].baseCity == cityIndex
#ifdef PIRATES_DC
            && !DcTopPirateAway(pirate)  // Director's Cut: a pirate out raiding or roaming is not at home
#endif
            ) {
                pirateHere = pirate;
                disabledOptions = 0;
            }
        }
    }
    g_gameFlags |= GF_PassingTime;
    g_pendingScreenFlash = s_townCardAnchor;
    PassTime(s_townTimePassingMs);
    g_gameFlags &= ~GF_PassingTime;
    wait.Restore();

    for (;;) {
        UpdateTownListener();
        stats.flags = (eCityFlags)(stats.flags | CF_DetailsKnown);
        const char* description;
        switch (stats.wealthLevel / s_townWealthPerDescription) {
            case 0:
            case 1:
                description = "The @NATIONALITY @CITYTYPE of @CITYNAME (pop. @NUM) is quiet and desolate. ";
                break;
            case 2:
            case 3:
                description = "The @NATIONALITY @CITYTYPE of @CITYNAME (pop. @NUM) is baking in the sun. ";
                break;
            case 4:
            case 5:
                description = "The @NATIONALITY @CITYTYPE of @CITYNAME (pop. @NUM) is bustling with activity. ";
                break;
            case 6:
            case 7:
                description = "The @NATIONALITY @CITYTYPE of @CITYNAME (pop. @NUM) is clean and prosperous. ";
                break;
            case 8:
            case 9:
                description = "The @NATIONALITY @CITYTYPE of @CITYNAME (pop. @NUM) is brimming with wealth. ";
                break;
            default:
                description = "The @NATIONALITY @CITYTYPE of @CITYNAME (pop. @NUM). ";
                break;
        }
        g_textFormatter.SetText(description, (int)stats.nation, GetCityRank(cityIndex), g_cityNames[cityIndex],
                          stats.populationLevel * s_townPeoplePerPopulationLevel);
        if (cityIndex < MAJOR_CITY_COUNT && !(stats.flags & CF_ChangedHands)) {
            g_textFormatter.AppendText("@UNIQUES", cityIndex);
        }
        WordWrap(44, 0);
        const char* options;
        switch (stats.type) {
            case CT_PirateHaven:
                g_textFormatter.AppendText("\nDo you...\n");
                if (pirateHere == -1) {
                    g_textFormatter.AppendText(" Talk to the Captain\n");
                } else {
                    int ship = g_topPirates[pirateHere].shipIndex;
                    if (ship != -1 && !(g_ships[ship].flags & SF_Docked)) {
                        // He is at sea: he cannot be spoken to, and sails home.
                        g_textFormatter.AppendText(" Talk to @TOP10 (at sea)\n", g_topPirateNames[pirateHere]);
                        g_ships[ship].flags = (eShipFlags)(g_ships[ship].flags | SF_ReturningHome);
                        disabledOptions |= 1 << TOWN_OPTION_TALK;
                        g_ships[ship].startingCity = (short)GetCityNearShip(ship);
                    } else {
                        g_textFormatter.AppendText(" Talk to @TOP10\n", g_topPirateNames[pirateHere]);
                    }
                }
                options = " Visit the Tavern\n Trade with the Merchant\n Consult with the Shipwright\n Divide the "
                          "Plunder\n";
                goto colonyOptions;
            case CT_IndianVillage:
#ifdef PIRATES_DC
                // Director's Cut: a large Indian town has the governor's menu (with the chief).
                if (DcIsLargeOwnerTown(cityIndex)) {
                    options = "\nDo you...\n Talk to the Chief\n Visit the Tavern\n Trade with the Merchant\n Consult "
                              "with the Shipwright\n Divide the Plunder\n";
                    goto colonyOptions;
                }
#endif
                g_textFormatter.AppendText("\nDo you...\n Talk to the Chief\n Trade with the Chief\n");
                break;
            case CT_JesuitMission:
#ifdef PIRATES_DC
                // Director's Cut: a large Jesuit town has a shipwright.
                if (DcIsLargeOwnerTown(cityIndex)) {
                    g_textFormatter.AppendText("\nDo you...\n Talk to the Abbot\n Trade with the Abbot\n Consult with the "
                                               "Shipwright\n");
                    break;
                }
#endif
                g_textFormatter.AppendText("\nDo you...\n Talk to the Abbot\n Trade with the Abbot\n");
                break;
            case CT_Settlement:
                g_textFormatter.AppendText("\nDo you...\n Talk to the Mayor\n Visit the Tavern\n Trade with the Merchant\n "
                                     "Consult with the Shipwright\n Divide the Plunder\n");
                // Not early in a voyage.
                if (g_player.monthsAtSea <
                    (g_difficulty != DIF_Apprentice ? s_settlementDivideMonths : s_settlementDivideMonthsApprentice)) {
                    disabledOptions |= 1 << TOWN_OPTION_DIVIDE_PLUNDER;
                }
                break;
            default:
                options = " Do you...\n Talk to the Governor\n Visit the Tavern\n Trade with the Merchant\n Consult with "
                          "the Shipwright\n Divide the Plunder\n";
            colonyOptions:
                g_textFormatter.AppendText(options);
                // Not early in the game.
                if (g_elapsedGameTicks / TICKS_PER_MONTH <
                    (g_difficulty == DIF_Apprentice ? s_townDivideMonthsApprentice : s_townDivideMonths)) {
                    disabledOptions |= 1 << TOWN_OPTION_DIVIDE_PLUNDER;
                }
                break;
        }
        g_textFormatter.AppendText(" Check Status\n");
        const char* leave;
        if (g_gameFlags & GF_InLandingParty) {
            switch (stats.type) {
                case CT_PirateHaven:
                    leave = " Leave Pirate Haven\n";
                    break;
                case CT_IndianVillage:
                    leave = " Leave Village\n";
                    break;
                case CT_JesuitMission:
                    leave = " Leave Mission\n";
                    break;
                default:
                    leave = " Leave Town\n";
                    break;
            }
        } else {
            leave = " Sail away\n";
        }
        g_textFormatter.AppendText(leave);
        if (g_pendingScreenFlash != 0.0f) {
            PushScreenState(g_screenId | s_townScreenCleared);
            RenderFrame(false, g_pendingScreenFlash, NULL);
            PopScreenState();
        }
#ifdef PIRATES_MODERN
        // The pad (D35): the menu comes back on the line the player left it by, as console menus do (the keyboard
        // and mouse start as vanilla). B, which leaves the town at once as the original's Escape, moves the
        // highlight to the leave line instead, so a B pressed once too often on the way out of a screen does not sail
        // away; A on that line leaves.
        choice = ShowTownCard(TOWN_CARD_WAIT, disabledOptions, cityIndex, IsLastInputGamepad() ? padLine : -1);
        if (choice == MBR_CANCELLED && IsLastInputGamepad() && !g_bQuitting) {
            padLine = stats.type == CT_JesuitMission || stats.type == CT_IndianVillage ? 3 : 6;
            continue;
        }
        padLine = choice >= 0 ? choice : -1;
#else
        choice = ShowTownCard(TOWN_CARD_WAIT, disabledOptions, cityIndex);
#endif
        // A village's or a mission's menu is talk, trade, status, leave.
#ifdef PIRATES_DC
        if (DcIsLargeOwnerTown(cityIndex) && stats.type == CT_IndianVillage) {
            // The governor's order.
        } else if (DcIsLargeOwnerTown(cityIndex) && stats.type == CT_JesuitMission) {
            // Talk, trade, shipwright, status, leave.
            if (choice > 0) {
                choice = choice == 1 ? TOWN_OPTION_MERCHANT : choice == 2 ? TOWN_OPTION_SHIPWRIGHT : choice + 2;
            }
        } else
#endif
        if ((stats.type == CT_JesuitMission || stats.type == CT_IndianVillage) && choice > 0) {
            choice += choice != 1 ? 3 : 1;
        }
        g_spSetRoot->DetachChild(g_pLandscapeManager->m_spRoot);
        waterDetail = g_pWater->m_detail;
        if (waterDetail > 0) {
            g_pWater->SetDetail(1);
        }
        switch (choice) {
            case TOWN_OPTION_TALK:
                if (stats.nation == NAT_Indian || stats.nation == NAT_Jesuit) {
                    g_pendingScreenFlash = s_townCardAnchor;
                } else {
                    g_pendingScreenFlash = s_townLeaderAnchor;
                }
                ShowTownCard(TOWN_CARD_POLLED, disabledOptions, cityIndex);
            talk:
                if (HasTownMusic(stats)) {
                    StartTownMusic(S2D_Carib_Town_GovMansion_Music);
                }
                if (stats.type == CT_Settlement) {
                    PlayTownAmbience(TOWN_AMBIENCE_MAYOR);
                }
                // Only from the Apprentice suggestion's goto: the menu's path has the original's flash running. The way back has
                // the original's farewell flash.
                FadeIntoTownScene(disabledOptions, cityIndex);
                SpeakToLeader(cityIndex);
                if (stats.type == CT_Settlement) {
                    StopTownAmbience(s_townMayorAmbienceFade);
                }
                if (HasTownMusic(stats) && !g_bWeddingMusicPlaying) {
                    QueuePlayMusic(S2D_Carib_Town_Main_Music, 1, s_townMusicFade, 1, -1, -1, -1, 0, g_townMusicVariant);
                }
                g_bWeddingMusicPlaying = 0;
                break;
            case TOWN_OPTION_TAVERN:
            tavern:
                if (HasTownMusic(stats)) {
                    StartTownMusic(S2D_Carib_Town_Tavern_Music);
                }
                g_gameFlags |= GF_InTownScene;
                FadeIntoTownScene(disabledOptions, cityIndex);
                VisitTavern(cityIndex);
                g_gameFlags &= ~GF_InTownScene;
                if (HasTownMusic(stats)) {
                    StartTownMusic(S2D_Carib_Town_Main_Music);
                }
                break;
            case TOWN_OPTION_MERCHANT:
            merchant:
                if (HasTownMusic(stats)) {
                    StartTownMusic(S2D_Carib_Town_Merchant_Music);
                }
                if (stats.nation == NAT_Indian || stats.nation == NAT_Jesuit) {
                    g_leaderSceneFlash = 1.0f;
                    g_bMusicPlaying = 0;
                    g_bMusic2Playing = 0;
                }
                FadeIntoTownScene(disabledOptions, cityIndex);  // not a village's or mission's: it has the original's flash
                VisitMerchant(cityIndex);
                if (HasTownMusic(stats)) {
                    StartTownMusic(S2D_Carib_Town_Main_Music);
                }
                if (stats.nation == NAT_Indian || stats.nation == NAT_Jesuit) {
                    if (g_bMusicPlaying) {
                        ReleaseSound2D(&g_musicSound);
                        g_bMusicPlaying = 0;
                    }
                } else if (stats.nation <= NAT_Dutch) {
                    ReleaseSound2D(&g_merchantSpeech);
                }
                break;
            case TOWN_OPTION_SHIPWRIGHT:
                if (HasTownMusic(stats)) {
                    StartTownMusic(S2D_Carib_Town_Shipwright_Music);
                }
                FadeIntoTownScene(disabledOptions, cityIndex);
                VisitShipwright(cityIndex);
                if (HasTownMusic(stats)) {
                    StartTownMusic(S2D_Carib_Town_Main_Music);
                }
                break;
            case TOWN_OPTION_DIVIDE_PLUNDER:
                if (DivideLoot()) {
#ifdef PIRATES_BUGFIX
                    // The menu lowered the sea's detail and took the landscape out of the scene for the option; the
                    // jump back skipped putting them back, so the next menu saved the lowered detail as the player's.
                    g_pWater->SetDetail(waterDetail);
                    g_spSetRoot->AttachChild(g_pLandscapeManager->m_spRoot, true);
#endif
                    goto restock;
                }
                break;
            case TOWN_OPTION_STATUS:
                g_pPauseMenu->Run(PMP_Status, false, true, false);
                break;
            default: {
                // Leaving: on Apprentice the crew points out recruits waiting in the tavern, or the governor sends
                // for the player; then the merchant's offer for the goods aboard.
                if (g_difficulty == DIF_Apprentice) {
                    if (g_curRecruitableMen >= s_townRecruitOfferMin &&
                        g_ships[0].crewCount < g_shipTypes[g_ships[0].type].maxCrew * 2 / 3 &&
                        g_sailingFrameCount < s_townRecruitOfferTicks && g_talkedToInTavern == 0) {
                        g_textFormatter.SetText("'Captain, there's a group of @NUM men back at the tavern eager to join our "
                                          "crew.'\n",
                                          g_curRecruitableMen);
                        WordWrap(32, 0);
                        g_textFormatter.AppendText(" Let's sign them up.\n No matter, cast off!\n");
                        if (ShowTownCard(TOWN_CARD_WAIT, 0, cityIndex) == SUGGESTION_CHOICE_ACCEPT) {
                            goto tavern;
                        }
                        goto mutiny;
                    }
                    unsigned char rank = (unsigned char)g_player.promotions[stats.nation];
                    if (cityIndex < MAJOR_CITIES && !(stats.flags & CF_DaughterCameThisVisit) &&
                        rank < R_Duke && rank != R_None &&
                        town.playerFavor + g_player.favorWithNations[stats.nation] - (rank + 1) * (rank + 1) / 2 -
                                g_player.promotions[stats.nation] >=
                            0) {
                        g_textFormatter.SetText("'@RANK @PCNAME, the governor requests the pleasure of your company!'\n",
                                          (int)rank, g_playerName);
                        WordWrap(32, 0);
                        g_textFormatter.AppendText(" Very well, tell him I'm coming.\n No matter, cast off!\n");
                        if (ShowTownCard(TOWN_CARD_WAIT, 0, cityIndex) == SUGGESTION_CHOICE_ACCEPT) {
                            goto talk;
                        }
                        goto mutiny;
                    }
                }
                {
                    int goods = 0;
                    for (int good = GT_Luxuries; good <= GT_Sugar; ++good) {
                        goods += g_player.stock[good];
                    }
                    if (WillCityTradeWithPlayer(cityIndex) && CanCityBuyPlayerGoods(cityIndex) &&
                        g_difficulty == DIF_Apprentice && goods >= s_townSellOfferMinGoods &&
                        g_sailingFrameCount < s_townSellOfferTicks) {
                        g_textFormatter.SetText("'Captain, the merchant will offer a good price for those goods we're "
                                          "hauling.'\n");
                        WordWrap(32, 0);
                        g_textFormatter.AppendText(" Let's sell them then.\n No matter, cast off!\n");
                        if (ShowTownCard(TOWN_CARD_WAIT, 0, cityIndex) == SUGGESTION_CHOICE_ACCEPT) {
                            goto merchant;
                        }
                    }
                }
            mutiny:
                // A crew with no heart left deserts in part as the ship sails.
                if (GetCrewHappiness() == 0 && g_player.crew > s_townMutinyMinCrew) {
                    int quarter = g_player.crew / 4;
                    int deserters = (quarter > 0 ? rand() % quarter : 0) + s_townMinDeserters;
                    if (g_player.specialists & SP_Quartermaster) {
                        deserters /= 2;
                    }
                    if (deserters == 1) {
                        g_textFormatter.SetText("The crew is mutinous after @NUM months of sailing. Roll call reveals that 1 "
                                          "crewman has deserted.\n",
                                          (int)g_player.monthsAtSea);
                    } else {
                        g_textFormatter.SetText("The crew is mutinous after @NUM months of sailing. Roll call reveals that "
                                          "@NUM crewmen have deserted.\n",
                                          (int)g_player.monthsAtSea, deserters);
                    }
                    WordWrap(44, 0);
                    ShowTownCard(TOWN_CARD_WAIT, 0, cityIndex);
                    g_player.crew -= deserters;
                    UpdateCrewAndCargoAllocation(0, 0);
                    g_strBuffer[0] = '\0';
                }
                stats.flags = (eCityFlags)(stats.flags & ~(CF_PromotedThisVisit | CF_DaughterCameThisVisit));
                g_pendingScreenFlash = s_townCardAnchor;
                g_pWater->SetDetail(waterDetail);
                g_spSetRoot->AttachChild(g_pLandscapeManager->m_spRoot, true);
                ShowTownCard(TOWN_CARD_POLLED, disabledOptions, cityIndex);
                goto leave;
            }
        }
        g_pWater->SetDetail(waterDetail);
        g_spSetRoot->AttachChild(g_pLandscapeManager->m_spRoot, true);
        if (g_bQuitting) {
            break;
        }
    }
leave:
    PopScreenState();
    g_pLandscapeManager->m_framesSinceStreaming = s_townLandscapeStreamingInterval;
    StopTownSounds(false);
    StartSailingSounds();
    return true;
}

void PushTownScreenState()
{
    if (g_gameFlags & GF_InLandingParty) {
        PushScreenState((g_screenId & ~s_townScreenCleared) | s_townScreenLanding);
    } else {
        PushScreenState(g_screenId & ~s_townScreenCleared);
    }
}
