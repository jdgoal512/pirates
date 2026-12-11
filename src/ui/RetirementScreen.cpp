#include "ui/RetirementScreen.h"

#include <NiD3DShaderFactory.h>
#include <string.h>

#include "audio/AudioControl.h"
#include "audio/AudioManager.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "battle/BattleSetup.h"
#include "core/Angles.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "duel/Duel.h"
#include "duel/DuelIntro.h"
#include "duel/DuelSetup.h"
#include "game/CityEconomy.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#include "render/CameraOrbit.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/ModelNodes.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/Sky.h"
#include "render/Water.h"
#include "scene/MaroonAndPrison.h"
#include "scene/PirateCaptainEncounter.h"
#include "scene/TownInterior.h"
#include "scene/WeddingAndLostCity.h"
#include "ui/CareerScreen.h"
#include "ui/HallOfFame.h"
#include "ui/MessageBox.h"
#ifdef PIRATES_MODERN
#include "ui/PadGlyphs.h"
#include "ui/PadLegend.h"
#include "ui/RegionFocus.h"
#endif

static const int s_retireScreenId = SCREEN_DRAW_INTERFACE;
static const int s_retireTextWidth = 72;
static const int s_retireJobLineHeight = 15;
static const int s_retireRankModels = R_Duke + 1;
static const unsigned int s_retireTextColour = 0xffffffff;
// The town music's variant, which is by nation: the pirate haven's.
static const int s_retireMusicVariant = NAT_Pirate;
// The exit button's animation while the cursor is over it.
static const int s_retireExitHighlight = 7;

// The screen's click regions; GetInput reports a click as INPUT_KEY_REGION + the region.
static const int s_retireRegionRanks = 0;       // + the nation, 4
static const int s_retireRegionMontalban = 4;
static const int s_retireRegionRelatives = 5;   // + the relative, 4
static const int s_retireRegionPirates = 8;     // + the top pirate defeated (1..9)
static const int s_retireRegionTreasures = 17;  // + the top pirate whose treasure was found (1..9)
static const int s_retireRegionWedding = 27;
static const int s_retireRegionLostCities = 28;  // + the city, 4
static const int s_retireRegionExit = 32;

// The replays' scene, as on the career page (ui/CareerScreen).
static const int s_retireReplayScreenId = SCREEN_DRAW_ALL;
static const float s_retireReplaySkyHeight = -250.0f;
static const float s_retireReplayCloudTime = 20.0f;
static const float s_retireReplaySkyScale = 0.65f;
static const int s_retireReplayOpponentLevel = 5;
static const int s_retireReplayNoon = 1200;
static const int s_retireReplaySunset = 1930;
static const int s_retireReplayNight = 2300;
static const int s_retireReplayWaterHeight = 100;
static const float s_retireReplayWaterTexScale = 2.5f;
static const int s_retirePirateEnding3 = 3;  // DuelOptions::pirateEnding's for TPF_PirateEnding3
static const int s_retireMessageWidth = 40;
static const int s_retireDigMessageWidth = 44;
static const int s_retireLostCityMessageWidth = 32;
static const int s_retirePromotionWrap = 48;
static const int s_retirePromotionAnimation = 0x424;
static const int s_retirePromotionBowAnimation = 0x3f2;
static const int s_retirePromotionTitleAnimation = 0x42e;
static const int s_retireTreasurePerPlace = 1000;

void ShowRetirementScreen()
{
    bool done = false;
    int exitAnimation = 0;
    int lastHover = -1;
    SortTopPirates();
    QueueStopAllMusic(0);
    PushScreenState(s_retireScreenId);
    PushWorldLightsOn();
    bool wasPaused = (g_gameFlags >> 2) & 1;
    g_gameFlags &= ~GF_Paused;
    ChampionRecord record;
    ComputeChampionRecord(&record);

    g_marriageCityIndex = -1;
    for (int city = 0; city < MAJOR_CITIES; ++city) {
        if (g_cityStats[city].flags & CF_MarriedDaughter) {
            g_marriageCityIndex = city;
            break;
        }
    }

    SceneModelPtr background = new SceneModel("pauseMenuBG.dds", 0, g_spInterfaceRoot, 0, 0, g_interfaceWidth,
                                              g_interfaceHeight, 0xffffffff, 0, 0, 0x400, 0x300);
    String portraitPath = GetRetirementPortraitPath(record.retirementJob);
    SceneModelPtr portrait = new SceneModel(portraitPath.m_chars, 0, g_spInterfaceRoot, 0, 0, 0x100, 0x200, 0xffffffff, 0,
                                            0, 0x100, 0x200);
    SceneModelPtr rankModels[s_retireRankModels];
    SceneModelPtr marquis = new SceneModel("marquis_256.dds", 0, g_spInterfaceRoot, 0, 0, 0x100, 0x100, 0xffffffff, 0,
                                           0, 0, 0);
    SceneModelPtr daughter;
    SceneModelPtr exitButton = new SceneModel("button_continueExit.kfm", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff,
                                              0, 0, 0, 0);
    SceneModelPtr xMark = new SceneModel("xMark.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    if (g_marriageCityIndex != -1) {
        daughter = new SceneModel(GetDaughterIconPath(g_marriageCityIndex).m_chars, 0, g_spInterfaceRoot, 0, 0, 0x100,
                                  0x100, 0xffffffff, 0, 0, 0, 0);
    }
    for (int rank = 0; rank < s_retireRankModels; ++rank) {
        rankModels[rank] = CreateRankModel(rank);
    }
    LoadMenuFonts();
#ifdef PIRATES_MODERN
    DismissKeys dismiss;
    // The icons by the arrows and the pad: the focused one is named as the mouse's is, and Enter (A) clicks it,
    // replaying its scene. While the pad is the device in use the Exit button gives way to the legend (it sits where
    // the legend is drawn): B leaves.
    RegionFocus focus(0, s_retireRegionExit);
    PadLegendScope legend(NULL);
#endif

    do {
        if (g_bQuitting) {
            done = true;
        }
        g_audioManager.PlayMusicIfIdle(true, S2D_Carib_Town_Main_Music, 100, 0, 0, true, 1.0f, false, NULL,
                                       s_retireMusicVariant);
        g_clickRegionCount = 0;
        DrawSceneModelScaled(background, 0, 0, 100.0f);
#ifdef PIRATES_MODERN
        // Widescreen: the 4:3 painting centred with black bars; vanilla's fills a 4:3 screen.
        PillarboxFrame();
#endif

        // The account of the career, and the professions with the one retired to in the title font.
        FormatRetirementText(record);
        WordWrap(s_retireTextWidth, 0);
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 24, g_hudHeight / 16, 55, s_retireTextColour,
                    HUD_ALIGN_LEFT, -1, 0);
        DrawHudModel(portrait, g_hudWidth * 2 / 3, g_hudHeight / 3 + 32, 50.0f, 0.0f);
        for (int job = 0, y = 0; y < RETIREMENT_JOB_COUNT * s_retireJobLineHeight; ++job, y += s_retireJobLineHeight) {
            g_textFormatter.SetText("@QUAYLE", job);
            TruncateTextToWidth(g_hudWidth * 2 / 7, NULL);
            if (job == record.retirementJob) {
                DrawHudText(g_fonts[MENU_FONT_HEADING], g_strBuffer, g_hudWidth * 6 / 7, g_hudHeight / 16 + y - 6, 75,
                            s_retireTextColour, HUD_ALIGN_CENTRED, -1, 0);
            } else {
                DrawHudText(NULL, g_strBuffer, g_hudWidth * 6 / 7, g_hudHeight / 16 + y, 75,
                            s_retireTextColour, HUD_ALIGN_CENTRED, -1, 0);
            }
        }

        g_textFormatter.SetText("Rank");
        DrawHudText(g_fonts[MENU_FONT_TITLE], g_strBuffer, g_hudWidth / 24, g_hudHeight / 2 + 16, 51, s_retireTextColour,
                    HUD_ALIGN_LEFT, -1, 0);
        g_textFormatter.SetText("Villain Avenged");
        DrawHudText(g_fonts[MENU_FONT_TITLE], g_strBuffer, g_hudWidth / 2 - 64, g_hudHeight / 2 + 16, 51,
                    s_retireTextColour, HUD_ALIGN_LEFT, -1, 0);
        g_textFormatter.SetText("Relatives Rescued");
        DrawHudText(g_fonts[MENU_FONT_TITLE], g_strBuffer, g_hudWidth / 24, g_hudHeight * 3 / 4, 51, s_retireTextColour,
                    HUD_ALIGN_LEFT, -1, 0);
        g_textFormatter.SetText("Pirates");
        DrawHudText(g_fonts[MENU_FONT_TITLE], g_strBuffer, g_hudWidth / 3, g_hudHeight * 3 / 4, 51, s_retireTextColour,
                    HUD_ALIGN_LEFT, -1, 0);
        g_textFormatter.SetText("Treasures");
        DrawHudText(g_fonts[MENU_FONT_TITLE], g_strBuffer, g_hudWidth / 2, g_hudHeight * 3 / 4, 51, s_retireTextColour,
                    HUD_ALIGN_LEFT, -1, 0);
        g_textFormatter.SetText("Romance");
        DrawHudText(g_fonts[MENU_FONT_TITLE], g_strBuffer, g_hudWidth * 2 / 3, g_hudHeight * 3 / 4, 51, s_retireTextColour,
                    HUD_ALIGN_LEFT, -1, 0);
        g_textFormatter.SetText("Fame");
        DrawHudText(g_fonts[MENU_FONT_TITLE], g_strBuffer, g_hudWidth * 5 / 6, g_hudHeight * 3 / 4, 51, s_retireTextColour,
                    HUD_ALIGN_LEFT, -1, 0);
        g_textFormatter.SetText("Lost Cities Found");
        DrawHudText(g_fonts[MENU_FONT_TITLE], g_strBuffer, g_hudWidth / 24, g_hudHeight * 7 / 8 - 8, 51, s_retireTextColour,
                    HUD_ALIGN_LEFT, -1, 0);

        // The four nations, two to a row: the rank's insignia, or a cross for none or a letter of marque.
        for (int nation = 0; nation < NAT_Pirate; ++nation) {
            g_textFormatter.SetText("@NATIONALITY", nation);
            int row = nation / 2 * 40;
            int column = nation % 2 * 112;
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 24 + column, g_hudHeight / 2 + 56 + row, 55,
                        s_retireTextColour, HUD_ALIGN_LEFT, -1, 0);
            unsigned char rank = (unsigned char)g_player.promotions[nation];
            if (rank > R_LetterOfMarque) {
                DrawHudModel(rankModels[rank], g_hudWidth / 24 + 70 + column, g_hudHeight / 2 + 61 + row, 60.0f,
                          0.0f);
            } else {
                DrawSceneModelScaled(xMark, g_hudWidth / 24 + 62 + column, g_hudHeight / 2 + 53 + row, 81.0f);
            }
            int left = g_hudWidth / 24 + 54 + column;
            int top = g_hudHeight / 2 + 45 + row;
            AddClickRegion(s_retireRegionRanks + nation, left, top, left + 32, top + 32);
        }

        if (g_gameFlags & GF_DefeatedMontalban) {
            DrawHudModel(marquis, g_hudWidth / 2 - 4, g_hudHeight / 2 + 81, 30.0f, 0.0f);
            int left = g_hudWidth / 2 - 32;
            int top = g_hudHeight / 2 + 45;
            AddClickRegion(s_retireRegionMontalban, left, top, left + 56, top + 72);
        }

        for (int relative = 0, left = 0; relative < 4; ++relative, left += 32) {
            if (relative < g_player.nRelativesFound) {
                DrawHudModel(&g_questIcons[QI_FirstRelative + relative], g_hudWidth / 24 + 8 + left,
                          g_hudHeight * 3 / 4 + 38, 60.0f, 0.0f);
                int x = g_hudWidth / 24 + left;
                int y = g_hudHeight * 3 / 4 + 30;
                AddClickRegion(s_retireRegionRelatives + relative, x, y, x + 16, y + 16);
            }
        }

        for (int city = 0, left = 0; left < 4 * 32; ++city, left += 32) {
            if (city < g_player.nLostCitiesFound) {
                DrawHudModel(&g_questIcons[QI_LostCity], g_hudWidth / 24 + 8 + left, g_hudHeight * 7 / 8 + 30,
                          50.0f, 0.0f);
                int x = g_hudWidth / 24 - 6 + left;
                int y = g_hudHeight * 7 / 8 + 18;
                AddClickRegion(s_retireRegionLostCities + city, x, y, x + 28, y + 24);
            }
        }

        // The top pirates defeated and those whose treasure was found, three to a row; a click replays the duel or
        // the dig.
        int defeated = 0;
        int found = 0;
        for (int pirate = 1; pirate < 10; ++pirate) {
            if (g_topPirates[pirate].goldPlundered == 0) {
                int row = defeated / 3 * 28;
                int column = defeated % 3 * 28;
                DrawHudModel(&g_questIcons[QI_FirstTopPirate + pirate], g_hudWidth / 3 + 8 + column,
                          g_hudHeight * 3 / 4 + 38 + row, 55.0f, 0.0f);
                int x = g_hudWidth / 3 - 6 + column;
                int y = g_hudHeight * 3 / 4 + 26 + row;
                AddClickRegion(s_retireRegionPirates + pirate, x, y, x + 28, y + 24);
                ++defeated;
            }
            if (g_topPirates[pirate].flags & TPF_PlayerGotTreasure) {
                int row = found / 3 * 28;
                int column = found % 3 * 28;
                DrawHudModel(&g_pirateFlagIcons[pirate - 1], g_hudWidth / 2 + 8 + column,
                          g_hudHeight * 3 / 4 + 38 + row, 75.0f, 0.0f);
                int x = g_hudWidth / 2 - 6 + column;
                int y = g_hudHeight * 3 / 4 + 26 + row;
                AddClickRegion(s_retireRegionTreasures + pirate, x, y, x + 28, y + 24);
                ++found;
            }
        }

        if ((g_gameFlags & GF_Married) && daughter != NULL) {
            DrawHudModel(daughter, g_hudWidth * 2 / 3 + 32, g_hudHeight * 3 / 4 + 64, 50.0f, 0.0f);
            int x = g_hudWidth * 2 / 3 + 4;
            int y = g_hudHeight * 3 / 4 + 28;
            AddClickRegion(s_retireRegionWedding, x, y, x + 56, y + 72);
        }

        DrawSceneModelScaled(&g_famePointsFrame, g_hudWidth * 5 / 6, g_hudHeight * 3 / 4 + 32, 60.0f);
        g_textFormatter.SetText("@NUM", GetFamePoints());
        DrawHudText(NULL, g_strBuffer, g_hudWidth * 5 / 6 + 18, g_hudHeight * 3 / 4 + 32, 68,
                    s_retireTextColour, HUD_ALIGN_CENTRED, -1, 0);

#ifdef PIRATES_MODERN
        if (!ShowPadPrompts()) {
#endif
        exitButton->Draw(g_hudWidth - g_interfaceWidth / 2 - 40, -10, -(g_hudHeight - g_interfaceHeight / 2 - 28),
                         MakeEulerRotation(0.0f, 0.0f, 0.0f), 60, exitAnimation, g_currentScaledInputLogTimeMs);
        AddClickRegion(s_retireRegionExit, g_hudWidth - 56, g_hudHeight - 36, g_hudWidth - 56 + 38,
                       g_hudHeight - 36 + 28);
#ifdef PIRATES_MODERN
        }
#endif

        // What the cursor is over, named in the highlight colour.
#ifdef PIRATES_MODERN
        int hover = focus.Hover();
        // A rank not reached (none, or a letter of marque) has nothing to replay.
        bool noReplay = hover == -1 || hover == s_retireRegionExit
                     || (hover >= s_retireRegionRanks && hover <= s_retireRegionRanks + 3
                         && (unsigned char)g_player.promotions[hover - s_retireRegionRanks] <= R_LetterOfMarque);
        if (noReplay) {
            legend.Set("<B> Exit");
        } else {
            legend.Set("<A> Replay   <B> Exit");
        }
#else
        int hover = HitTestClickRegions(g_cursorX, g_cursorY);
#endif
        g_strBuffer[0] = '\0';
        exitAnimation = 0;
        if (hover != -1) {
            if (lastHover != hover) {
                QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            }
            int x = g_hudWidth / 2;
            int y = g_hudHeight / 2;
            int size = 70;
            if (hover >= s_retireRegionRanks && hover <= s_retireRegionRanks + 3) {
                int nation = hover - s_retireRegionRanks;
                if ((unsigned char)g_player.promotions[nation] > R_LetterOfMarque) {
                    g_textFormatter.SetText("@RANK", (unsigned char)g_player.promotions[nation]);
                } else {
                    g_textFormatter.SetText("No Rank");
                }
                x = nation % 2 * 112 + g_hudWidth / 24 + 70;
                y = g_hudHeight / 2 + 76 + nation / 2 * 40;
                size = 51;
            } else if (hover == s_retireRegionMontalban) {
                g_textFormatter.SetText("@EVILNAME", g_evilNames[2]);
                x = g_hudWidth / 2 - 4;
                y = g_hudHeight / 2 + 116;
                size = 51;
            } else if (hover >= s_retireRegionRelatives && hover <= s_retireRegionRelatives + 3) {
                g_textFormatter.SetText("@RELATIVE", hover - s_retireRegionRelatives);
                x = (hover - s_retireRegionRelatives) * 32 + g_hudWidth / 24 + 8;
                y = g_hudHeight * 3 / 4 + 50;
                size = 51;
            } else if (hover >= s_retireRegionPirates + 1 && hover <= s_retireRegionPirates + 9) {
                int listed = 0;
                for (int pirate = 1; pirate < hover - s_retireRegionPirates; ++pirate) {
                    if (g_topPirates[pirate].goldPlundered == 0) {
                        ++listed;
                    }
                }
                g_textFormatter.SetText("@TOP10", g_topPirateNames[hover - s_retireRegionPirates]);
                size = 51;
                x = listed % 3 * 28 + g_hudWidth / 3 + 8;
                y = g_hudHeight * 3 / 4 + 50 + listed / 3 * 28;
            } else if (hover >= s_retireRegionTreasures + 1 && hover <= s_retireRegionTreasures + 9) {
                int listed = 0;
                for (int pirate = 1; pirate < hover - s_retireRegionTreasures; ++pirate) {
                    if (g_topPirates[pirate].flags & TPF_PlayerGotTreasure) {
                        ++listed;
                    }
                }
                g_textFormatter.SetText("@TOP10", g_topPirateNames[hover - s_retireRegionTreasures]);
                size = 51;
                x = listed % 3 * 28 + g_hudWidth / 2 + 8;
                y = g_hudHeight * 3 / 4 + 50 + listed / 3 * 28;
            } else if (hover >= s_retireRegionLostCities && hover <= s_retireRegionLostCities + 3) {
                g_textFormatter.SetText("@LOSTCITY", hover - s_retireRegionLostCities);
                x = (hover - s_retireRegionLostCities) * 32 + g_hudWidth / 24 + 8;
                y = g_hudHeight * 7 / 8 + 42;
                size = 51;
            } else if (hover == s_retireRegionWedding) {
                g_textFormatter.SetText("Wedding");
                x = g_hudWidth * 2 / 3 + 32;
                y = g_hudHeight * 3 / 4 + 96;
                size = 51;
            } else if (hover == s_retireRegionExit) {
                g_textFormatter.SetText("Exit");
                x = g_hudWidth - 40;
                exitAnimation = s_retireExitHighlight;
                y = g_hudHeight - 48;
            }
            DrawHudText(NULL, g_strBuffer, x, y, size, MENU_GOLD_COLOUR, HUD_ALIGN_CENTRED, -1, 0);
        }
        lastHover = hover;

        RenderFrame(0, 0.0f, NULL);
        // The modern build paces frames at the present (render/FramePacing.h).
#ifndef PIRATES_MODERN
        Sleep(5);
#endif
        int input = GetInput("Menu");
#ifdef PIRATES_MODERN
        input = focus.Filter(input);
        // Enter (the message boxes' keys) leaves too; the original takes only Escape and Exit.
        if (dismiss.Accepts(input)) {
            input = MI_Escape;
        }
#endif
        g_gameFlags &= ~GF_Paused;
        if (input != -1 && input > INPUT_KEY_REGION && input != MI_Space) {
            QueuePlayOrResume2D(&g_menuSelectSound, S2D_Generic_IFButtonClick, -1, -1, -1, -1.0f, -1);
        }

        switch (input) {
        case INPUT_KEY_REGION + s_retireRegionRanks:
        case INPUT_KEY_REGION + s_retireRegionRanks + 1:
        case INPUT_KEY_REGION + s_retireRegionRanks + 2:
        case INPUT_KEY_REGION + s_retireRegionRanks + 3: {
            // The promotion replayed in the governor's study of the city that gave it, the city under that nation for
            // the time.
            int nation = input - INPUT_KEY_REGION - s_retireRegionRanks;
            if ((unsigned char)g_player.promotions[nation] <= R_LetterOfMarque) {
                PlayMenuSound(MNS_Back);
                break;
            }
            short* city = &g_player.promotionCities[nation];
            char savedNation = g_cityStats[*city].nation;
            g_cityStats[*city].nation = (char)nation;
            if (g_bMusicPlaying) {
                ReleaseSound2D(&g_musicSound);
                g_bMusicPlaying = 0;
            }
            if (g_bMusic2Playing) {
                g_bMusic2Playing = 0;
            }
            QueueStopAllMusic(0);
            PushScreenState(s_retireReplayScreenId);
            strcpy(g_townSceneDialogText, "");
            g_townSceneTextPending = 1;
            BeginTownScene(1, *city);
            PlayTownSceneAnimation(s_retirePromotionAnimation);
            g_textFormatter.SetText("In recognition of your service to the @NATIONALITY crown, I am pleased to promote you to "
                              "the rank of @RANK, Congratulations! ",
                              nation, (unsigned char)g_player.promotions[nation]);
            RedressTownScenePlayer(*city, -1);
            g_textFormatter.AppendText("(@RANKBONUS in @NATIONALITY ports)\n", (unsigned char)g_player.promotions[nation],
                                 nation);
            PlayTownSceneAnimation((unsigned char)g_player.promotions[nation] > R_LetterOfMarque
                                       ? s_retirePromotionTitleAnimation
                                       : s_retirePromotionBowAnimation);
            WordWrap(s_retirePromotionWrap, 0);
            unsigned int savedFlags = g_gameFlags;
            g_gameFlags |= GF_InTownScene;
            WordWrap(s_retirePromotionWrap, 0);
            g_audioManager.PopScene(AS_Carib);
            g_audioManager.PushScene(AS_Mansion);
            g_audioManager.LoadSoundContext(SC_MansionGov, nation);
            QueuePlayMusic(S2D_Carib_Town_Main_Music, true, 1.0f, false, -1, -1, -1, NULL, nation);
            ShowMessageBox(g_hudWidth / 12, g_hudHeight / 16, "", 0, MESSAGE_BOX_NO_TIMEOUT,
                           (MessageBoxSceneFn)DrawTownScene, NULL, -1, false, false);
            ReleaseSound2D(&g_governorSpeech);
            QueueStopAllMusic(1.0f);
            g_audioManager.PopScene(AS_Mansion);
            g_audioManager.PushScene(AS_Carib);
            EndTownScene();
            PopScreenState();
            g_cityStats[*city].nation = savedNation;
            g_gameFlags = savedFlags;
            break;
        }
        case INPUT_KEY_REGION + s_retireRegionMontalban: {
            StopPreparedMusic(true, true, 0.0f);
            DuelOptions options;
            g_duelLocation = DST_Ramparts;
            g_duelIntro = DUEL_INTRO_RAMPARTS;
            g_duelOpponentLevel = s_retireReplayOpponentLevel;
            g_textFormatter.SetText("'You are a master tactician, sir. Truly I have done your family a terrible injustice. ");
            g_textFormatter.AppendText("I give you 100,000 gold pieces which are rightfully yours. ");
            g_textFormatter.AppendText(
                "Among my crew are eight specialists of extraordinary skill, henceforth they will serve you. ");
            g_textFormatter.AppendText("I myself will serve as your cabin steward.'\n");
            WordWrapToThreeLines(s_retireMessageWidth);
            options.text0 = g_strBuffer;
            g_textFormatter.SetText("Marquis Montalban");
            String opponentModel;
            opponentModel = GetDuelOpponentModel(NAT_Spanish, -1, s_retireReplayOpponentLevel, V_Montalban, -1, false);
            SceneModelPtr fighters[2];
            fighters[1] = new SceneModel(g_spCutsceneRoot, opponentModel.m_chars, 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            SceneModelPtr props[3];
            char loseCamera[128];
            char winCamera[128];
            LoadDuelStage(NAT_Spanish, props, winCamera, loseCamera);
            fighters[0] = LoadCharacterModel(g_spCutsceneRoot, g_strBuffer, 0, 0, 0, 0, -1, 1, 0, 0, 0, 0);
            SceneModelPtr uberSword = new SceneModel(g_spCutsceneRoot, "uber_sword.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            SceneModelPtr loseCameraModel = new SceneModel(g_spSetRoot, loseCamera, 0, 0, 0, 0, -1, 0, 0, 0, 0);
            SceneModelPtr winCameraModel = new SceneModel(g_spSetRoot, winCamera, 0, 0, 0, 0, -1, 0, 0, 0, 0);
            SceneModelPtr stage = new SceneModel(g_spSetRoot, "ramparts_01.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            SceneModelPtr crew[3];
            crew[0] = crew[1] = crew[2] = NULL;
            SceneModelPtr duelProps[2];
            duelProps[0] = new SceneModel(g_spActorRoot, "duel_props.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            duelProps[1] = new SceneModel(g_spActorRoot, "duel_props.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            duelProps[1]->GetRoot();
            PushScreenState(s_retireReplayScreenId);
            g_gameFlags &= ~GF_Paused;
            g_pSkyDome->m_pEntity->SetPosition(0.0f, 0.0f, s_retireReplaySkyHeight);
            g_pSkyDome->m_pEntity->Update(0.0f);
            g_pSkyDome->MoveClouds(s_retireReplayCloudTime);
            int savedTime = g_timeOfDay;
            SetTimeOfDay(s_retireReplayNoon);
            PlayDuelVictory(winCameraModel, stage, uberSword, NULL, fighters, crew, props, duelProps, &options);
            SetTimeOfDay(savedTime);
            g_pSkyDome->m_pEntity->SetPosition(0.0f, 0.0f, g_skyDomeHeight);
            g_pSkyDome->m_pEntity->Update(0.0f);
            g_pSkyDome->MoveClouds(s_retireReplayCloudTime);
            PopScreenState();
            break;
        }
        case INPUT_KEY_REGION + s_retireRegionRelatives:
        case INPUT_KEY_REGION + s_retireRegionRelatives + 1:
        case INPUT_KEY_REGION + s_retireRegionRelatives + 2:
        case INPUT_KEY_REGION + s_retireRegionRelatives + 3:
            StopPreparedMusic(true, true, 0.0f);
            g_textFormatter.SetText("You have rescued your long lost @RELATIVE! ",
                              input - INPUT_KEY_REGION - s_retireRegionRelatives);
            PlayFoundPersonAnimationAndUpdateState(input - INPUT_KEY_REGION - s_retireRegionRelatives, -1, false);
            break;
        case INPUT_KEY_REGION + s_retireRegionPirates + 1:
        case INPUT_KEY_REGION + s_retireRegionPirates + 2:
        case INPUT_KEY_REGION + s_retireRegionPirates + 3:
        case INPUT_KEY_REGION + s_retireRegionPirates + 4:
        case INPUT_KEY_REGION + s_retireRegionPirates + 5:
        case INPUT_KEY_REGION + s_retireRegionPirates + 6:
        case INPUT_KEY_REGION + s_retireRegionPirates + 7:
        case INPUT_KEY_REGION + s_retireRegionPirates + 8:
        case INPUT_KEY_REGION + s_retireRegionPirates + 9: {
            StopPreparedMusic(true, true, 0.0f);
            PushWorldLightsOff();
            DuelOptions options;
            PushScreenState(s_retireReplayScreenId);
            OrbitCamera(0, 0, 0, 0, 0, 0, 0, 45);
            options.text1 = "";
            int pirate = input - INPUT_KEY_REGION - s_retireRegionPirates;
            g_duelLocation = DST_ShipDeck1;
            g_duelOpponentLevel = s_retireReplayOpponentLevel;
            g_duelIntro = DUEL_INTRO_PIRATE;
            if (g_topPirates[pirate].flags & TPF_PirateEnding3) {
                options.pirateEnding = s_retirePirateEnding3;
            } else {
                options.pirateEnding = ((char)g_topPirates[pirate].flags & TPF_PirateEnding2) >> 2;
            }
            String opponentModel;
            opponentModel = GetDuelOpponentModel(NAT_Pirate, -1, s_retireReplayOpponentLevel, pirate, -1, false);
            bool blackbeard = _strnicmp(opponentModel.m_chars, "blackbeard", 10) == 0;
            SceneModelPtr fighters[2];
            fighters[1] = new SceneModel(g_spCutsceneRoot, opponentModel.m_chars, 0, 0, 0, 0, -1, 0, 0, 0, 0);
            SceneModelPtr fire;
            SceneModelPtr smoke;
            if (blackbeard) {
                fire = new SceneModel(g_spActorRoot, "fx_blackbeard_fire.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
                fire->SetLocalParticles();
                smoke = new SceneModel(g_spActorRoot, "fx_blackbeard_smoke.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
                AttachEffectToDummies(fighters[1], "fx_blackbeard_fire", fire, 100, -1);
                AttachEffectToDummies(fighters[1], "fx_blackbeard_fire", smoke, 100, -1);
            }
            SceneModelPtr props[3];
            char loseCamera[128];
            char winCamera[128];
            LoadDuelStage(NAT_Pirate, props, winCamera, loseCamera);
            fighters[0] = LoadCharacterModel(g_spCutsceneRoot, g_strBuffer, 0, 0, 0, 0, -1, 1, 0, 0, 0, 0);
            AttachCrewSwords(fighters[0]);
            AttachCrewSwords(props[0]);
            AttachCrewSwords(props[1]);
            SceneModelPtr loseCameraModel = new SceneModel(g_spSetRoot, loseCamera, 0, 0, 0, 0, -1, 0, 0, 0, 0);
            SceneModelPtr winCameraModel = new SceneModel(g_spSetRoot, winCamera, 0, 0, 0, 0, -1, 0, 0, 0, 0);
            int savedTime = g_timeOfDay;
            SceneModelPtr stage;
            if (g_topPirates[pirate].flags & TPF_DeckAtNight) {
                stage = new SceneModel(g_spSetRoot, "Ship_Deck_01n.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
                g_pSkyDome->SetModel("skydome_night.nif", s_retireReplaySkyScale);
                SetTimeOfDay(s_retireReplayNight);
            } else if (g_topPirates[pirate].flags & TPF_DeckAtSunset) {
                stage = new SceneModel(g_spSetRoot, "Ship_Deck_01s.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
                g_pSkyDome->SetModel("skydome_lateday.nif", s_retireReplaySkyScale);
                SetTimeOfDay(s_retireReplaySunset);
            } else {
                stage = new SceneModel(g_spSetRoot, "Ship_Deck_01.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
                SetTimeOfDay(s_retireReplayNoon);
            }
            SceneModelPtr crew[3];
            crew[0] = crew[1] = crew[2] = NULL;
            SceneModelPtr duelProps[2];
            duelProps[0] = new SceneModel(g_spActorRoot, "duel_props.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            duelProps[1] = new SceneModel(g_spActorRoot, "duel_props.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            duelProps[1]->GetRoot();
            int savedWaterHeight = (int)g_pWater->m_height;
            g_pWater->SetHeight(s_retireReplayWaterHeight);
            float waterTexScale = s_retireReplayWaterTexScale;
            NiD3DShaderFactory::UpdateGlobalShaderConstant("fWaterTexScale", sizeof(waterTexScale), &waterTexScale);
            g_gameFlags &= ~GF_Paused;
            g_pSkyDome->m_pEntity->SetPosition(0.0f, 0.0f, s_retireReplaySkyHeight);
            g_pSkyDome->m_pEntity->Update(0.0f);
            g_pSkyDome->MoveClouds(s_retireReplayCloudTime);
            AttachStageLights(stage);
            PlayDuelVictory(winCameraModel, stage, NULL, NULL, fighters, crew, props, duelProps, &options);
            DetachStageLights(stage);
            g_pSkyDome->SetModel("skydome006.nif", s_retireReplaySkyScale);
            g_pSkyDome->m_pEntity->SetPosition(0.0f, 0.0f, g_skyDomeHeight);
            g_pSkyDome->m_pEntity->Update(0.0f);
            g_pWater->SetHeight(savedWaterHeight);
            g_pSkyDome->m_pEntity->SetPosition(0.0f, 0.0f, g_skyDomeHeight);
            g_pSkyDome->m_pEntity->Update(0.0f);
            g_pSkyDome->MoveClouds(s_retireReplayCloudTime);
            if (blackbeard) {
                RemoveEffectFromDummies(fighters[1], "fx_blackbeard_fire", fire);
                RemoveEffectFromDummies(fighters[1], "fx_blackbeard_fire", smoke);
            }
            SetTimeOfDay(savedTime);
            RestoreWorldLights();
            PopScreenState();
            break;
        }
        case INPUT_KEY_REGION + s_retireRegionTreasures + 1:
        case INPUT_KEY_REGION + s_retireRegionTreasures + 2:
        case INPUT_KEY_REGION + s_retireRegionTreasures + 3:
        case INPUT_KEY_REGION + s_retireRegionTreasures + 4:
        case INPUT_KEY_REGION + s_retireRegionTreasures + 5:
        case INPUT_KEY_REGION + s_retireRegionTreasures + 6:
        case INPUT_KEY_REGION + s_retireRegionTreasures + 7:
        case INPUT_KEY_REGION + s_retireRegionTreasures + 8:
        case INPUT_KEY_REGION + s_retireRegionTreasures + 9: {
            int pirate = input - INPUT_KEY_REGION - s_retireRegionTreasures;
            StopPreparedMusic(true, true, 0.0f);
            g_textFormatter.SetText("A few hours of digging uncovers @TOP10's buried treasure worth @NUM gold pieces!\n",
                              g_topPirateNames[pirate], (11 - pirate) * s_retireTreasurePerPlace);
            WordWrapToThreeLines(s_retireDigMessageWidth);
            PlayTreasureDigScene();
            break;
        }
        case INPUT_KEY_REGION + s_retireRegionWedding:
            StopPreparedMusic(true, true, 0.0f);
            g_textFormatter.SetText("'I now pronounce you man and wife - you may kiss the bride.'\n");
            WordWrapToThreeLines(s_retireMessageWidth);
            PlayWeddingScene(g_marriageCityIndex, NULL, NULL);
            break;
        case INPUT_KEY_REGION + s_retireRegionLostCities:
        case INPUT_KEY_REGION + s_retireRegionLostCities + 1:
        case INPUT_KEY_REGION + s_retireRegionLostCities + 2:
        case INPUT_KEY_REGION + s_retireRegionLostCities + 3:
            StopPreparedMusic(true, true, 0.0f);
            g_textFormatter.SetText("A thorough search of the legendary lost city of the @LOSTCITY reveals treasure worth "
                              "over 50,000 gold pieces!\n",
                              input - INPUT_KEY_REGION - s_retireRegionLostCities);
            WordWrapToThreeLines(s_retireLostCityMessageWidth);
            PlayLostCityScene(NULL);
            break;
        case MI_Escape:
        case INPUT_KEY_REGION + s_retireRegionExit:
            PlayMenuSound(MNS_Back);
            done = true;
            break;
        }
    } while (!done);

    AddChampion(&record, &g_playerName);
    g_clickRegionCount = 0;
    g_gameFlags |= wasPaused ? GF_Paused : 0;
    FreeMenuFonts();
    RestoreWorldLights();
    PopScreenState();
    QueueStopAllMusic(0);
}
