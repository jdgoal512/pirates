#include "ui/CareerScreen.h"

#include <NiD3DShaderFactory.h>
#include <string.h>

#include "audio/AudioControl.h"
#include "audio/AudioDefines.h"
#include "audio/AudioManager.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "audio/TownSounds.h"
#include "battle/BattleSetup.h"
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
#include "quest/DeliveryMissions.h"
#include "render/CameraOrbit.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/ModelNodes.h"
#include "render/ModelParts.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/Sky.h"
#include "render/Water.h"
#include "scene/MaroonAndPrison.h"
#include "scene/TownInterior.h"
#include "scene/WeddingAndLostCity.h"
#include "ui/HallOfFame.h"
#include "ui/MessageBox.h"
#ifdef PIRATES_MODERN
#include "ui/RegionFocus.h"
#endif

// The points of each achievement: the most there are (the page shows "(points/most)").
static const int s_careerMostWealthPoints = 24;
static const int s_careerMostRankPoints = 8;
static const int s_careerMostPiratePoints = 9;
static const int s_careerMostQuestPoints = 16;
static const int s_careerMostRomancePoints = 10;
static const int s_careerMostVillainPoints = 10;
// A quest map has four pieces; a quest found is worth them all.
static const int s_careerMapPieces = 4;
static const int s_careerVillainPointsPerPiece = 2;
// Wealth points: one for each step of the worth (gold banked and 500 a unit of land), the steps 1000, 2000, ... gold
// apart.
static const int s_careerWealthStep = 1000;
static const int s_careerWealthLastStep = 25000;
static const int s_careerGoldPerEstate = 500;
static const int s_careerAcresPerEstate = 50;
// A bounty's gold icons: one for each 4,000 gold (3 - favour over 4), 14 at most, 12 units apart.
static const int s_careerMostBountyIcons = 14;
static const int s_careerMostRankIcons = R_Duke;
static const int s_careerRomanceBeautyMask = 3;
static const int s_careerMostRomanceProgress = 8;
static const int s_careerRankModels = R_Duke + 1;
// The colonial nations, the ones that give ranks.
static const int s_careerRankNations = NAT_Dutch + 1;
// City::romanceFlags: the player married the daughter. Not CF_MarriedDaughter, and nothing in the game sets the
// bit, so "(Married)" never shows (the PIRATES_BUGFIX sites test CF_MarriedDaughter).
static const int s_careerCityMarried = 8;

static const unsigned int s_careerTextColour = 0xffffffff;

// The page's click regions; GetPauseMenuInput reports a click as INPUT_KEY_REGION + the region.
static const int s_careerRegionMontalban = 4;
static const int s_careerRegionRelatives = 5;   // + the relative, 4
static const int s_careerRegionPirates = 9;     // + the pirate defeated, as listed, 9
static const int s_careerRegionTreasures = 18;  // + the treasure found, as listed, 9
static const int s_careerRegionRomance = 27;
static const int s_careerRegionLostCities = 28;  // + the city, 4
// A rank's region: s_careerRegionRanks - 10 * nation - rank, for the ranks 2 .. 9 of the four nations.
static const int s_careerRegionRanks = 199;
#ifdef PIRATES_DC
// Director's Cut (DC_Venice): the ranks of all eight owners, regions 120 .. 199; their rows are 33/58 of the
// original's and the reward text sits on the icon line, right of the icons (2004 'status_ranks').
static const int s_careerRegionFirstRank = s_careerRegionRanks - 80 + 1;
static const int s_dcRankRowStart = 74;
static const int s_dcMostBountyIcons = 6;
static int DcRankRows() { return IsDcEnabled(DC_Venice) ? NATION_SLOTS : NAT_Pirate; }
static int DcRankRowHeight() { return (g_hudHeight / 9 + 5) * 33 / 58; }
#else
static const int s_careerRegionFirstRank = s_careerRegionRanks - 40 + 1;
#endif

// The replays' scene: the screen id they run under, and the sky dome placed for them.
static const int s_careerReplayScreenId = SCREEN_DRAW_ALL & ~SCREEN_DRAW_WIDGETS;
static const float s_careerReplaySkyHeight = -250.0f;
static const float s_careerReplayCloudTime = 20.0f;
static const float s_careerReplaySkyFade = 0.65f;
static const int s_careerReplayOpponentLevel = 5;
static const int s_careerReplayNoon = 1200;
static const int s_careerReplaySunset = 1930;
static const int s_careerReplayNight = 2300;
static const int s_careerReplayWaterHeight = 100;
static const float s_careerReplayWaterTexScale = 2.5f;
// DuelOptions::pirateEnding's endings.
static const int s_careerPirateEnding2 = 2;
static const int s_careerPirateEnding3 = 3;
static const int s_careerMessageWidth = 40;
static const int s_careerDigMessageWidth = 44;
static const int s_careerLostCityMessageWidth = 32;
static const int s_careerPromotionWrap = 48;
static const int s_careerPromotionAnimation = 0x424;
static const int s_careerPromotionBowAnimation = 0x3f2;
static const int s_careerPromotionTitleAnimation = 0x42e;
static const int s_careerTreasurePerPlace = 1000;

// GetFamePoints counts the map pieces by their MQF_Missing* bits, from MQF_MissingNWCorner's.
static const int s_fameFirstCornerBit = 8;

int GetFamePoints()
{
    int points = 0;
    int estate = 0;
    for (int city = 0; city < MAJOR_CITIES; ++city) {
        estate += g_cities[city].playerEstate;
    }
    int needed = 0;
    for (int step = s_careerWealthStep, level = 1; step < s_careerWealthLastStep; step += s_careerWealthStep, ++level) {
        needed += step;
        if (estate * s_careerGoldPerEstate + g_player.bankedGold >= needed) {
            points = level;
        }
    }
    for (int nation = 0; nation < s_careerRankNations; ++nation) {
        if ((unsigned char)g_player.promotions[nation] != 0) {
            points += (unsigned char)g_player.promotions[nation] - 1;
        }
    }
    for (int pirate = 1; pirate < TOP_PIRATE_COUNT; ++pirate) {
        if (g_topPirates[pirate].goldPlundered == 0) {
            ++points;
        }
        if (g_topPirates[pirate].flags & TPF_PlayerGotTreasure) {
            ++points;
        }
    }
    int romance = 0;
    for (int city = 0; city < MAJOR_CITIES; ++city) {
        if (g_cities[city].romanceProgress != 0 && (g_cityStats[city].flags & CF_Invisible) == 0) {
            int score = g_cities[city].romanceProgress + (g_cities[city].daughterBeauty & s_careerRomanceBeautyMask);
            if (score > romance) {
                romance = score;
            }
        }
    }
    points += romance + (g_player.nLostCitiesFound + g_player.nRelativesFound) * s_careerMapPieces;
    for (int corner = s_fameFirstCornerBit; corner < s_fameFirstCornerBit + s_careerMapPieces; ++corner) {
        if (g_mapQuests[MQ_LostRelative].xPosLo != 0 && g_mapQuests[MQ_LostRelative].flags >= 0 &&
            (g_mapQuests[MQ_LostRelative].flags & (1 << corner)) == 0) {
            ++points;
        }
        if (g_mapQuests[MQ_LostCity].xPosLo != 0 && g_mapQuests[MQ_LostCity].flags >= 0 &&
            (g_mapQuests[MQ_LostCity].flags & (1 << corner)) == 0) {
            ++points;
        }
        if (g_mapQuests[MQ_MontalbansHideout].xPosLo != 0 && g_mapQuests[MQ_MontalbansHideout].flags >= 0 &&
            (g_mapQuests[MQ_MontalbansHideout].flags & (1 << corner)) == 0) {
            points += 2;
        }
    }
    if (g_gameFlags & GF_DefeatedMontalban) {
        points += s_careerMostVillainPoints;
    }
    return points;
}
#ifdef PIRATES_DC
// The Director's Cut rank list: a row per owner, its name and rank over an icon line (insignia, letter of marque or
// bounty) with the reward text right of the icons.
static void DrawDcRanks(SceneModelPtr* rankModels, SceneModel* xMark)
{
    int rowHeight = DcRankRowHeight();
    int y = g_infoRowY[1] + s_dcRankRowStart;
    int left = g_infoColumnX[0] - 32;
    for (int nation = 0; nation < DcRankRows(); ++nation, y += rowHeight) {
        int rank = (unsigned char)g_player.promotions[nation];
        int favor = g_player.favorWithNations[nation];
        if (rank - 1 > 0) {
            g_textFormatter.SetText("@NATIONALITY: @RANK (@NUM/@NUM)", nation, rank, rank - 1, s_careerMostRankPoints);
        } else {
            g_textFormatter.SetText("@NATIONALITY: No Rank (@NUM/@NUM)", nation, 0, s_careerMostRankPoints);
        }
        DrawHudText(NULL, g_strBuffer, left, y - 12, 60, s_careerTextColour, HUD_ALIGN_LEFT, -1, 0);
        int textX = left + 24;
        g_strBuffer[0] = '\0';
        if (rank == R_None) {
            if (favor < 0) {
                int icons = (3 - favor) / 4;
                icons = icons > s_dcMostBountyIcons ? s_dcMostBountyIcons : icons < 1 ? 1 : icons;
                for (int icon = 0; icon < icons; ++icon) {
                    DrawSceneModelScaled(&g_goodIcons[GT_Gold], left + 4 + icon * 12, y, 30.0f);
                }
                textX = left + 4 + icons * 12 + 12;
                g_textFormatter.SetText("@NUM,000 gold reward", -favor);
            } else {
                DrawSceneModelScaled(xMark, left + 4, y, 38.0f);
                g_textFormatter.SetText("No Rank");
            }
        } else if (rank == R_LetterOfMarque) {
            // A nation that gave a letter and is now hostile shows its bounty too (2004 'cap_type_lm').
            DrawSceneModelScaled(&g_mapIcon, left, y, 30.0f);
            if (favor < 0) {
                g_textFormatter.SetText("Letter of Marque, @NUM,000 gold reward", -favor);
            } else {
                g_textFormatter.SetText("Letter of Marque");
            }
        } else {
            int shown = rank > s_careerMostRankIcons ? s_careerMostRankIcons : rank;
            for (int won = R_Captain; won <= shown; ++won) {
                int x = 46 + (won - R_Captain) * 23 + g_infoColumnX[0] - 78;
                DrawSceneModelScaled(rankModels[won], x, y + 4, 30.0f);
                AddClickRegion(s_careerRegionRanks - nation * 10 - won, x, y + 4, x + 24, y + 4 + 22);
            }
            // One rank name further right, so the hovered badge's name never covers it.
            textX = 46 + (shown - R_Captain + 1) * 23 + g_infoColumnX[0] - 78 + 76;
            if (favor < 0) {
                g_textFormatter.SetText("@NUM,000 gold reward", -favor);
            }
        }
        DrawHudText(NULL, g_strBuffer, textX, y + 8, 51, s_careerTextColour, HUD_ALIGN_LEFT, -1, 0);
    }
}
#endif


void ShowCareerScreen()
{
    // At sea (the sailing sounds' context loaded last) the page stops the sailing sounds and plays its own music;
    // elsewhere it quiets the ambience.
    bool atSea = g_audioManager.GetLastLoadedContext() == SC_Sailing;
    bool wasPaused = (g_gameFlags >> 2) & 1;
    g_gameFlags &= ~GF_Paused;
    int idleMusic;
    int promotionMusic;
    if (atSea) {
        QueueStopAllMusic(0);
        StopSailingSounds();
        idleMusic = S2D_Sailing_TownMusic;
        promotionMusic = S2D_Sailing_GovMusic;
        g_audioManager.Resume(true);
    } else {
        StopTownSounds(true);
        idleMusic = S2D_Carib_Town_Main_Music;
        promotionMusic = S2D_Carib_Town_GovMansion_Music;
    }

    // Computed and not used.
    int moraleLevel = 0;
    for (int morale = g_player.morale / 2; morale >= moraleLevel;) {
        ++moraleLevel;
        morale += -1 << moraleLevel;
    }

    int piratesDefeated = 0;
    for (int pirate = 1; pirate < TOP_PIRATE_COUNT; ++pirate) {
        if (g_topPirates[pirate].goldPlundered == 0) {
            ++piratesDefeated;
        }
    }
    int treasuresFound = 0;
    for (int pirate = 1; pirate < TOP_PIRATE_COUNT; ++pirate) {
        if (g_topPirates[pirate].flags & TPF_PlayerGotTreasure) {
            ++treasuresFound;
        }
    }

    int romancePoints = 0;
    int bestCity = -1;
    for (int city = 0; city < MAJOR_CITIES; ++city) {
        if (g_cities[city].romanceProgress != 0 && g_cityStats[city].flags >= 0) {
            int progress = g_cities[city].romanceProgress;
            int beauty = g_cities[city].daughterBeauty & s_careerRomanceBeautyMask;
            if (beauty + progress > romancePoints) {
                if (progress < 0) {
                    progress = 0;
                } else if (progress > s_careerMostRomanceProgress) {
                    progress = s_careerMostRomanceProgress;
                }
                romancePoints = beauty + progress;
                bestCity = city;
            }
        }
    }

    int villainPoints = 0;
    int relativePieces = 0;
    if (g_gameFlags & GF_DefeatedMontalban) {
        villainPoints = s_careerMostVillainPoints;
    } else if (g_mapQuests[MQ_MontalbansHideout].xPosLo != 0) {
        for (int piece = 0; piece < s_careerMapPieces; ++piece) {
            if ((g_mapQuests[MQ_MontalbansHideout].flags & MQF_Found) == 0 &&
                g_mapQuests[MQ_MontalbansHideout].xPosLo > 0 &&
                (g_mapQuests[MQ_MontalbansHideout].flags & (MQF_MissingNWCorner << piece)) == 0) {
                villainPoints += s_careerVillainPointsPerPiece;
            }
        }
    }
    int lostCityPieces = 0;
    for (int piece = 0; piece < s_careerMapPieces; ++piece) {
        if ((g_mapQuests[MQ_LostRelative].flags & MQF_Found) == 0 && g_mapQuests[MQ_LostRelative].xPosLo > 0 &&
            (g_mapQuests[MQ_LostRelative].flags & (MQF_MissingNWCorner << piece)) == 0) {
            ++relativePieces;
        }
        if ((g_mapQuests[MQ_LostCity].flags & MQF_Found) == 0 && g_mapQuests[MQ_LostCity].xPosLo > 0 &&
            (g_mapQuests[MQ_LostCity].flags & (MQF_MissingNWCorner << piece)) == 0) {
            ++lostCityPieces;
        }
    }

    int estate = 0;
    int wealthPoints = 0;
    for (int city = 0; city < MAJOR_CITIES; ++city) {
        estate += g_cities[city].playerEstate;
        int needed = 0;
        for (int step = s_careerWealthStep, points = 1; step < s_careerWealthLastStep;
             step += s_careerWealthStep, ++points) {
            needed += step;
            if (estate * s_careerGoldPerEstate + g_player.bankedGold >= needed) {
                wealthPoints = points;
            }
        }
    }
    int fame = GetFamePoints();

    SceneModelPtr mapPieces[s_careerMapPieces];
    for (int piece = 0; piece < s_careerMapPieces; ++piece) {
        String name;
        name.Format("smallMap_%s.dds", g_mapPieceCorners[piece]);
        mapPieces[piece] = new SceneModel(name.m_chars, 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    }
    SceneModelPtr daughter;
    if (bestCity != -1) {
        daughter = new SceneModel(GetDaughterIconPath(bestCity).m_chars, 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff,
                                  0, 0, 0, 0);
    }
    SceneModelPtr rankModels[s_careerRankModels];
    for (int rank = 0; rank < s_careerRankModels; ++rank) {
        rankModels[rank] = CreateRankModel(rank);
    }
    SceneModelPtr xMark = new SceneModel("xMark.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);

    bool done = false;
    int lastHover = -1;
#ifdef PIRATES_MODERN
    DismissKeys dismiss;
    // The icons by the arrows and the pad: the one with the focus is named as the mouse's is, and Enter (A) replays
    // its scene.
    RegionFocus focus;
#endif
    do {
        if (g_bQuitting) {
            break;
        }
        g_clickRegionCount = 0;
        DrawPauseMenuBackdrop(g_pPauseMenu, false);

        g_textFormatter.SetText("The Illustrious Captain @PCNAME", g_playerName);
        TruncateTextToWidth(g_hudWidth / 2 + 40, g_fonts[MENU_FONT_HEADING]);
        g_hudTextSize = 100;
        DrawHudText(g_fonts[MENU_FONT_HEADING], g_strBuffer, g_infoColumnX[0] - 32, g_infoRowY[1] - 30, g_hudTextSize,
                    s_careerTextColour, HUD_ALIGN_LEFT, -1, 0);
        g_textFormatter.SetText("Achievement Points: @NUM", fame);
        TruncateTextToWidth(g_hudWidth / 4 + 50, g_fonts[MENU_FONT_HEADING]);
        g_hudTextSize = 100;
        DrawHudText(g_fonts[MENU_FONT_HEADING], g_strBuffer, g_hudWidth - 32, g_infoRowY[1] - 30, g_hudTextSize,
                    s_careerTextColour, HUD_ALIGN_RIGHT, -1, 0);
        if (fame > 1) {
            g_textFormatter.SetText("(click an icon to relive your adventures)");
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, g_infoRowY[1] - 32, 50, s_careerTextColour,
                        HUD_ALIGN_CENTRED, -1, 0);
        }

        g_textFormatter.SetText("Wealth: @NUM gold", g_player.bankedGold);
        DrawHudText(NULL, g_strBuffer, g_infoColumnX[0] - 32, g_infoRowY[1] + 32, 55, s_careerTextColour,
                    HUD_ALIGN_LEFT, -1, 0);
        g_textFormatter.SetText("Land: @NUM acres", estate * s_careerAcresPerEstate);
        DrawHudText(NULL, g_strBuffer, g_infoColumnX[0] - 32, g_infoRowY[1] + 48, 55, s_careerTextColour,
                    HUD_ALIGN_LEFT, -1, 0);
        g_textFormatter.SetText("Wealth Points: (@NUM/@NUM)", wealthPoints, s_careerMostWealthPoints);
        DrawHudText(NULL, g_strBuffer, g_infoColumnX[0] - 32, g_infoRowY[1] + 8, 75, s_careerTextColour,
                    HUD_ALIGN_LEFT, -1, 0);

        // The ranks with the four nations: the rank's insignia, one for each rank won from Captain up (a click on
        // one replays that promotion); a letter of marque; or the bounty on the player's head.
        int rowHeight = g_hudHeight / 9 + 5;
        int y = g_infoRowY[1] + 102;
#ifdef PIRATES_DC
        if (IsDcEnabled(DC_Venice)) {
            DrawDcRanks(rankModels, xMark);
        } else
#endif
        for (int nation = 0; nation < NAT_Pirate; ++nation) {
            int rank = (unsigned char)g_player.promotions[nation];
            if (rank - 1 > 0) {
                g_textFormatter.SetText("@NATIONALITY: @RANK (@NUM/@NUM)", nation, rank, rank - 1, s_careerMostRankPoints);
            } else {
                g_textFormatter.SetText("@NATIONALITY: No Rank (@NUM/@NUM)", nation, 0, s_careerMostRankPoints);
            }
            DrawHudText(NULL, g_strBuffer, g_infoColumnX[0] - 32, y - 16, 75, s_careerTextColour,
                        HUD_ALIGN_LEFT, -1, 0);
            if ((unsigned char)g_player.promotions[nation] == R_None) {
                if (g_player.favorWithNations[nation] < 0) {
                    g_textFormatter.SetText("@NUM,000 gold reward ", -g_player.favorWithNations[nation]);
                    for (int icon = 0, left = 0; icon < ((3 - g_player.favorWithNations[nation]) / 4 >
                                                                 s_careerMostBountyIcons
                                                             ? s_careerMostBountyIcons
                                                             : (3 - g_player.favorWithNations[nation]) / 4);
                         ++icon, left += 12) {
                        DrawSceneModelScaled(&g_goodIcons[GT_Gold], left + g_infoColumnX[0] - 28, y, 35.0f);
                    }
                } else {
                    g_textFormatter.SetText("No Rank");
                    DrawSceneModelScaled(xMark, g_infoColumnX[0] - 28, y, 45.0f);
                }
            } else if ((unsigned char)g_player.promotions[nation] == R_LetterOfMarque) {
#ifdef PIRATES_BUGFIX
                // The original's letter row never showed the bounty of a nation that turned hostile.
                if (g_player.favorWithNations[nation] < 0) {
                    g_textFormatter.SetText("Letter of Marque, @NUM,000 gold reward", -g_player.favorWithNations[nation]);
                } else
#endif
                g_textFormatter.SetText("Letter of Marque");
                DrawSceneModelScaled(&g_mapIcon, g_infoColumnX[0] - 32, y, 35.0f);
            } else {
                if (g_player.favorWithNations[nation] < 0) {
                    g_textFormatter.SetText("@NUM,000 gold reward ", -g_player.favorWithNations[nation]);
                    DrawHudText(NULL, g_strBuffer, g_infoColumnX[0] - 32, y, 55, s_careerTextColour,
                                HUD_ALIGN_LEFT, -1, 0);
                }
                g_strBuffer[0] = '\0';
                for (int won = R_Captain, left = 46;
                     won <= ((unsigned char)g_player.promotions[nation] > s_careerMostRankIcons
                                 ? s_careerMostRankIcons
                                 : (unsigned char)g_player.promotions[nation]);
                     ++won, left += 23) {
                    int x = left + g_infoColumnX[0] - 78;
                    DrawSceneModelScaled(rankModels[won], x, y + 12, 35.0f);
                    AddClickRegion(s_careerRegionRanks - nation * 10 - won, x, y + 12, x + 24, y + 12 + 24);
                }
            }
            DrawHudText(NULL, g_strBuffer, g_infoColumnX[0] - 32, y + 22, 51, s_careerTextColour, HUD_ALIGN_LEFT,
                        -1, 0);
            y += rowHeight;
        }

        // The pirates defeated, two to a row; a click replays the duel.
        g_textFormatter.SetText("Pirates Defeated: (@NUM/@NUM)", piratesDefeated, s_careerMostPiratePoints);
        DrawHudText(NULL, g_strBuffer, g_infoColumnX[1] - 16, g_infoRowY[1] + 8, 75, s_careerTextColour,
                    HUD_ALIGN_LEFT, -1, 0);
        int listed = 0;
        for (int pirate = 1; pirate < TOP_PIRATE_COUNT; ++pirate) {
            if (g_topPirates[pirate].goldPlundered == 0) {
                int x = listed % 2 * 96 + g_infoColumnX[1] - 16;
                int top = g_infoRowY[1] + listed / 2 * 24 + 22;
                DrawSceneModelScaled(&g_questIcons[QI_FirstTopPirate + pirate], x, top, 55.0f);
                g_textFormatter.SetText("@TOP10", g_topPirateNames[pirate]);
                g_hudTextSize = 51;
                DrawHudText(NULL, g_strBuffer, x + 28, top + 10, g_hudTextSize, s_careerTextColour,
                            HUD_ALIGN_LEFT, -1, 0);
                g_hudTextSize = 51;
                int width = (int)MeasureTextScaled(NULL, g_strBuffer);
                AddClickRegion(listed + s_careerRegionPirates, x, top + 4, x + width + 28, top + 4 + 18);
                ++listed;
            }
        }

        // Their treasures found; a click replays the dig.
        g_textFormatter.SetText("Treasure Found: (@NUM/@NUM)", treasuresFound, s_careerMostPiratePoints);
        DrawHudText(NULL, g_strBuffer, g_infoColumnX[1] - 16, g_hudHeight / 3 + g_infoRowY[1], 75,
                    s_careerTextColour, HUD_ALIGN_LEFT, -1, 0);
        listed = 0;
        for (int pirate = 1; pirate < TOP_PIRATE_COUNT; ++pirate) {
            if (g_topPirates[pirate].flags & TPF_PlayerGotTreasure) {
                int x = listed % 2 * 96 + g_infoColumnX[1] - 6;
                int top = g_hudHeight / 3 + g_infoRowY[1] + (listed / 2 + 1) * 24;
                DrawSceneModelScaled(&g_pirateFlagIcons[pirate - 1], x, top, 55.0f);
                g_textFormatter.SetText("@TOP10", g_topPirateNames[pirate]);
                g_hudTextSize = 51;
                DrawHudText(NULL, g_strBuffer, x + 18, top + 2, g_hudTextSize, s_careerTextColour,
                            HUD_ALIGN_LEFT, -1, 0);
                g_hudTextSize = 51;
                int width = (int)MeasureTextScaled(NULL, g_strBuffer);
                AddClickRegion(listed + s_careerRegionTreasures, x - 2, top - 2, x - 2 + width + 21, top - 2 + 18);
                ++listed;
            }
        }

        // The lost relatives: the pieces of the current quest's map, and each relative found (a click replays the
        // rescue).
        g_textFormatter.SetText("Lost Relatives Quest: (@NUM/@NUM)", relativePieces + g_player.nRelativesFound * 4,
                          s_careerMostQuestPoints);
        g_hudTextSize = 75;
        int x = g_infoColumnX[2] + 16;
        if ((int)MeasureTextScaled(NULL, g_strBuffer) + x > g_hudWidth - 5) {
            x = g_hudWidth - (int)MeasureTextScaled(NULL, g_strBuffer) - 10;
        }
        DrawHudText(NULL, g_strBuffer, x, g_infoRowY[1] + 8, 75, s_careerTextColour, HUD_ALIGN_LEFT, -1, 0);
        for (int found = 0, left = 0; found <= (g_player.nRelativesFound > 3 ? 3 : g_player.nRelativesFound);
             ++found, left += 48) {
            for (int piece = 0; piece < s_careerMapPieces; ++piece) {
                if (found < g_player.nRelativesFound ||
                    ((g_mapQuests[MQ_LostRelative].flags & (MQF_MissingNWCorner << piece)) == 0 &&
                     g_mapQuests[MQ_LostRelative].xPosLo > 0)) {
                    DrawSceneModelScaled(mapPieces[piece], left + g_infoColumnX[2] + 16, g_infoRowY[1] + 28, 65.0f);
                }
            }
            if (found < g_player.nRelativesFound) {
                int iconX = left + g_infoColumnX[2] + 34;
                int iconY = g_infoRowY[1] + 44;
                DrawHudModel(&g_questIcons[QI_FirstRelative + found], iconX, iconY, 55.0f, 0.0f);
                g_textFormatter.SetText("@RELATIVE", found);
                DrawHudText(NULL, g_strBuffer, iconX, iconY + 14, 50, s_careerTextColour, HUD_ALIGN_CENTRED, -1, 0);
                AddClickRegion(found + s_careerRegionRelatives, iconX - 20, iconY - 17, iconX - 20 + 40,
                               iconY - 17 + 44);
            }
        }

        // The lost cities, the same way (a click replays the search of the city).
        g_textFormatter.SetText("Lost Cities Quest: (@NUM/@NUM)", lostCityPieces + g_player.nLostCitiesFound * 4,
                          s_careerMostQuestPoints);
        g_hudTextSize = 75;
        x = g_infoColumnX[2] + 16;
        if ((int)MeasureTextScaled(NULL, g_strBuffer) + x > g_hudWidth - 5) {
            x = g_hudWidth - (int)MeasureTextScaled(NULL, g_strBuffer) - 10;
        }
        DrawHudText(NULL, g_strBuffer, x, g_hudHeight / 7 + 8 + g_infoRowY[1], 75, s_careerTextColour,
                    HUD_ALIGN_LEFT, -1, 0);
        for (int found = 0, left = 0; found <= (g_player.nLostCitiesFound > 3 ? 3 : g_player.nLostCitiesFound);
             ++found, left += 48) {
            for (int piece = 0; piece < s_careerMapPieces; ++piece) {
                if (found < g_player.nLostCitiesFound ||
                    ((g_mapQuests[MQ_LostCity].flags & (MQF_MissingNWCorner << piece)) == 0 &&
                     g_mapQuests[MQ_LostCity].xPosLo > 0)) {
                    DrawSceneModelScaled(mapPieces[piece], left + g_infoColumnX[2] + 16,
                                         g_hudHeight / 7 + g_infoRowY[1] + 28, 65.0f);
                }
            }
            if (found < g_player.nLostCitiesFound) {
                int iconX = left + g_infoColumnX[2] + 34;
                int iconY = g_hudHeight / 7 + g_infoRowY[1] + 44;
                DrawHudModel(&g_questIcons[QI_LostCity], iconX, iconY, 55.0f, 0.0f);
                g_textFormatter.SetText("@LOSTCITY", found);
                DrawHudText(NULL, g_strBuffer, iconX, iconY + 14, 50, s_careerTextColour, HUD_ALIGN_CENTRED, -1, 0);
                AddClickRegion(found + s_careerRegionLostCities, iconX - 20, iconY - 17, iconX - 20 + 40,
                               iconY - 17 + 44);
            }
        }

        // The romance that went furthest: the daughter, her city, the hearts won and her looks (a click replays the
        // wedding).
        g_textFormatter.SetText("Romance: (@NUM/@NUM)", romancePoints, s_careerMostRomancePoints);
        DrawHudText(NULL, g_strBuffer, g_infoColumnX[2] + 16, g_hudHeight * 2 / 7 + g_infoRowY[1] + 8, 75,
                    s_careerTextColour, HUD_ALIGN_LEFT, -1, 0);
        if (bestCity != -1) {
            int left = g_infoColumnX[2] - 16;
            int top = g_hudHeight * 2 / 7 + g_infoRowY[1];
            DrawSceneModelScaled(daughter, left, top, 50.0f);
            g_textFormatter.SetText("City: @CITYNAME", g_cityNames[bestCity]);
            DrawHudText(NULL, g_strBuffer, g_infoColumnX[2] + 80, g_hudHeight * 2 / 7 + g_infoRowY[1] + 32, 50,
                        s_careerTextColour, HUD_ALIGN_LEFT, -1, 0);
            g_hudTextSize = 50;
            int width = (int)MeasureTextScaled(NULL, g_strBuffer);
            g_textFormatter.SetText("Romance: ");
            g_hudTextSize = 50;
            int heartsLeft = (int)MeasureTextScaled(NULL, g_strBuffer);
            DrawHudText(NULL, g_strBuffer, g_infoColumnX[2] + 80, g_hudHeight * 2 / 7 + g_infoRowY[1] + 46, 50,
                        s_careerTextColour, HUD_ALIGN_LEFT, -1, 0);
            for (int heart = 0; heart < g_cities[bestCity].romanceProgress; ++heart) {
                DrawHudModel(&g_mapHeartIcons[0], g_infoColumnX[2] + heartsLeft + 88 + heart * 8,
                          g_hudHeight * 2 / 7 + g_infoRowY[1] + 52, 30.0f, 0.0f);
            }
            if (heartsLeft + g_cities[bestCity].romanceProgress * 8 > width) {
                width = heartsLeft + g_cities[bestCity].romanceProgress * 8;
            }
            g_textFormatter.SetText("Attractiveness: @BEAUTY", g_cities[bestCity].daughterBeauty);
            g_hudTextSize = 50;
            DrawHudText(NULL, g_strBuffer, g_infoColumnX[2] + 80, g_hudHeight * 2 / 7 + g_infoRowY[1] + 60,
                        g_hudTextSize, s_careerTextColour, HUD_ALIGN_LEFT, -1, 0);
            g_hudTextSize = 50;
            int lineWidth = (int)MeasureTextScaled(NULL, g_strBuffer);
            if (lineWidth > width) {
                width = lineWidth;
            }
#ifdef PIRATES_BUGFIX
            // The marriage sets CF_MarriedDaughter on the city's CityStats; romanceFlags is never set.
            if ((g_gameFlags & GF_Married) && (g_cityStats[bestCity].flags & CF_MarriedDaughter)) {
#else
            if ((g_gameFlags & GF_Married) && (g_cities[bestCity].romanceFlags & s_careerCityMarried)) {
#endif
                g_textFormatter.SetText("(Married)");
                DrawHudText(NULL, g_strBuffer, g_infoColumnX[2] + 80, g_hudHeight * 2 / 7 + g_infoRowY[1] + 74,
                            50, s_careerTextColour, HUD_ALIGN_LEFT, -1, 0);
                g_hudTextSize = 50;
                lineWidth = (int)MeasureTextScaled(NULL, g_strBuffer);
                if (lineWidth > width) {
                    width = lineWidth;
                }
            }
            AddClickRegion(s_careerRegionRomance, left + 36, top + 28, width + left + 36 + 64, top + 28 + 72);
        }

        // The villains: the pieces of the map to Montalban's hideout, and Montalban once defeated (a click replays
        // the duel on the ramparts).
        g_textFormatter.SetText("Villains Avenged: (@NUM/@NUM)", villainPoints, s_careerMostVillainPoints);
        DrawHudText(NULL, g_strBuffer, g_infoColumnX[2] + 16, g_hudHeight / 2 + g_infoRowY[1] + 8, 75,
                    s_careerTextColour, HUD_ALIGN_LEFT, -1, 0);
        for (int piece = 0; piece < s_careerMapPieces; ++piece) {
            if ((g_gameFlags & GF_DefeatedMontalban) ||
                (g_mapQuests[MQ_MontalbansHideout].xPosLo > 0 &&
                 (g_mapQuests[MQ_MontalbansHideout].flags & (MQF_MissingNWCorner << piece)) == 0)) {
                DrawSceneModelScaled(mapPieces[piece], g_infoColumnX[2] + 80,
                                     g_hudHeight / 2 + g_infoRowY[1] + 28, 85.0f);
            }
        }
        if (g_gameFlags & GF_DefeatedMontalban) {
            int left = g_infoColumnX[2] + 82;
            int top = g_hudHeight / 2 + g_infoRowY[1] + 26;
            DrawSceneModelScaled(&g_questIcons[QI_FirstEvilSpaniard + V_Montalban - V_Mendoza], left, top, 75.0f);
            AddClickRegion(s_careerRegionMontalban, left - 2, top + 2, left - 2 + 53, top + 2 + 44);
        }

        // What the cursor is over, named in the highlight colour.
#ifdef PIRATES_MODERN
        int hover = focus.Hover();
        // The pad's focus is marked as the map panel's is (ui/MapScreen.cpp): the menus' bar behind the region; the
        // name alone (the mouse's hover) is small for a focus.
        if (hover != -1 && focus.IsShown()) {
            for (int i = 0; i < g_clickRegionCount; ++i) {
                if (g_clickRegionIds[i] == hover) {
                    DrawHudQuad(NULL, 0, 0, 0, 0, g_clickRegionX0[i] - 2, g_clickRegionY0[i] - 2,
                                g_clickRegionX1[i] - g_clickRegionX0[i] + 4,
                                g_clickRegionY1[i] - g_clickRegionY0[i] + 4, MENU_BAR_COLOUR, 0);
                    break;
                }
            }
        }
#else
        int hover = HitTestClickRegions(g_cursorX, g_cursorY);
#endif
        g_strBuffer[0] = '\0';
        if (hover != -1) {
            if (lastHover != hover) {
                QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            }
            if (hover >= s_careerRegionFirstRank && hover <= s_careerRegionRanks) {
                int won = (s_careerRegionRanks - hover) % 10;
                int nation;
                if (hover > s_careerRegionRanks - 10) {
                    nation = 0;
                } else if (hover > s_careerRegionRanks - 20) {
                    nation = 1;
                } else {
                    nation = (hover <= s_careerRegionRanks - 30) + 2;
                }
#ifdef PIRATES_DC
                nation = (s_careerRegionRanks - hover) / 10;
#endif
                g_textFormatter.SetText("@RANK", won);
#ifdef PIRATES_DC
                if (IsDcEnabled(DC_Venice)) {
                    // Right of the row's badges.
                    int badges = (unsigned char)g_player.promotions[nation];
                    badges = badges > s_careerMostRankIcons ? s_careerMostRankIcons : badges;
                    DrawHudText(NULL, g_strBuffer, badges * 23 + g_infoColumnX[0] - 78 + 30,
                                DcRankRowHeight() * nation + s_dcRankRowStart + 4 + g_infoRowY[1], 51,
                                MENU_GOLD_COLOUR, HUD_ALIGN_LEFT, -1, 0);
                } else
#endif
                DrawHudText(NULL, g_strBuffer, won * 23 + g_infoColumnX[0] - 78 + 12,
                            (g_hudHeight / 9 + 5) * nation + 131 + g_infoRowY[1], 51, MENU_GOLD_COLOUR,
                            HUD_ALIGN_CENTRED, -1, 0);
            } else if (hover == s_careerRegionMontalban) {
                g_textFormatter.SetText("@EVILNAME", g_evilNames[2]);
                DrawHudText(NULL, g_strBuffer, g_infoColumnX[2] + 82 + 26, g_hudHeight / 2 + g_infoRowY[1] + 26 + 43,
                            51, MENU_GOLD_COLOUR, HUD_ALIGN_CENTRED, -1, 0);
            } else if (hover >= s_careerRegionRelatives && hover <= s_careerRegionRelatives + 3) {
                int relative = hover - s_careerRegionRelatives;
                int iconX = relative * 48 + g_infoColumnX[2] + 34;
                int iconY = g_infoRowY[1] + 44;
                g_textFormatter.SetText("@RELATIVE", relative);
                g_hudTextSize = 50;
                MeasureTextScaled(NULL, g_strBuffer);
                g_pCurrentFont = g_pDefaultFont;
                g_hudTextSize = 50;
                DrawHudText(NULL, g_strBuffer, iconX, iconY + 14, 50, MENU_GOLD_COLOUR, HUD_ALIGN_CENTRED, -1, 0);
            } else if (hover >= s_careerRegionPirates && hover <= s_careerRegionPirates + 8) {
                int pirate;
                int listed = 0;
                for (pirate = 0; pirate < 9; ++pirate) {
                    if (g_topPirates[pirate + 1].goldPlundered == 0) {
                        if (listed == hover - s_careerRegionPirates) {
                            break;
                        }
                        ++listed;
                    }
                }
                int x = listed % 2 * 96 + g_infoColumnX[1] - 16;
                int top = g_infoRowY[1] + listed / 2 * 24 + 22;
                g_textFormatter.SetText("@TOP10", g_topPirateNames[pirate + 1]);
                g_hudTextSize = 50;
                MeasureTextScaled(NULL, g_strBuffer);
                g_pCurrentFont = g_pDefaultFont;
                g_hudTextSize = 50;
                DrawHudText(NULL, g_strBuffer, x + 28, top + 10, 51, MENU_GOLD_COLOUR, HUD_ALIGN_LEFT, -1, 0);
            } else if (hover >= s_careerRegionTreasures && hover <= s_careerRegionTreasures + 8) {
                int pirate;
                int listed = 0;
                for (pirate = 0; pirate < 9; ++pirate) {
                    if (g_topPirates[pirate + 1].flags & TPF_PlayerGotTreasure) {
                        if (listed == hover - s_careerRegionTreasures) {
                            break;
                        }
                        ++listed;
                    }
                }
                int x = listed % 2 * 96 + g_infoColumnX[1] - 6;
                int top = g_hudHeight / 3 + g_infoRowY[1] + (listed / 2 + 1) * 24;
                g_textFormatter.SetText("@TOP10", g_topPirateNames[pirate + 1]);
                g_hudTextSize = 50;
                MeasureTextScaled(NULL, g_strBuffer);
                g_hudTextSize = 50;
                g_pCurrentFont = g_pDefaultFont;
                DrawHudText(NULL, g_strBuffer, x + 18, top + 2, 51, MENU_GOLD_COLOUR, HUD_ALIGN_LEFT, -1, 0);
            } else if (hover >= s_careerRegionLostCities && hover <= s_careerRegionLostCities + 3) {
                int city = hover - s_careerRegionLostCities;
                int iconX = city * 48 + g_infoColumnX[2] + 34;
                int iconY = g_hudHeight / 7 + g_infoRowY[1] + 44;
                g_textFormatter.SetText("@LOSTCITY", city);
                g_hudTextSize = 50;
                MeasureTextScaled(NULL, g_strBuffer);
                g_hudTextSize = 50;
                g_pCurrentFont = g_pDefaultFont;
                DrawHudText(NULL, g_strBuffer, iconX, iconY + 14, 50, MENU_GOLD_COLOUR, HUD_ALIGN_CENTRED, -1, 0);
            } else if (hover == s_careerRegionRomance) {
                int left = g_infoColumnX[2] - 16;
                int top = g_hudHeight * 2 / 7 + g_infoRowY[1];
                g_textFormatter.SetText("City: @CITYNAME", g_cityNames[bestCity]);
                DrawHudText(NULL, g_strBuffer, g_infoColumnX[2] + 80, g_hudHeight * 2 / 7 + g_infoRowY[1] + 32,
                            50, MENU_GOLD_COLOUR, HUD_ALIGN_LEFT, -1, 0);
                g_textFormatter.SetText("Romance: ");
                g_hudTextSize = 50;
                MeasureTextScaled(NULL, g_strBuffer);
                DrawHudText(NULL, g_strBuffer, g_infoColumnX[2] + 80, g_hudHeight * 2 / 7 + g_infoRowY[1] + 46,
                            50, MENU_GOLD_COLOUR, HUD_ALIGN_LEFT, -1, 0);
                g_textFormatter.SetText("Attractiveness: @BEAUTY", g_cities[bestCity].daughterBeauty);
                DrawHudText(NULL, g_strBuffer, g_infoColumnX[2] + 80, g_hudHeight * 2 / 7 + g_infoRowY[1] + 60,
                            50, MENU_GOLD_COLOUR, HUD_ALIGN_LEFT, -1, 0);
#ifdef PIRATES_BUGFIX
                if ((g_gameFlags & GF_Married) && (g_cityStats[bestCity].flags & CF_MarriedDaughter)) {
#else
                if ((g_gameFlags & GF_Married) && (g_cities[bestCity].romanceFlags & s_careerCityMarried)) {
#endif
                    g_textFormatter.SetText("(Married)");
                    DrawHudText(NULL, g_strBuffer, g_infoColumnX[2] + 80,
                                g_hudHeight * 2 / 7 + g_infoRowY[1] + 74, 50, MENU_GOLD_COLOUR,
                                HUD_ALIGN_LEFT, -1, 0);
                }
                char nation = g_cityStats[bestCity].nation;
                g_strBuffer[0] = '\0';
                if (nation == NAT_Spanish) {
                    g_textFormatter.SetText("Spanish Daughter");
                } else if (nation == NAT_French) {
                    g_textFormatter.SetText("French Daughter");
                } else if (nation == NAT_English) {
                    g_textFormatter.SetText("English Daughter");
                } else {
                    g_textFormatter.SetText("Dutch Daughter");
                }
                g_hudTextSize = 51;
                MeasureTextScaled(NULL, g_strBuffer);
                DrawHudText(NULL, g_strBuffer, left + 64, top + 96, 51, MENU_GOLD_COLOUR, HUD_ALIGN_CENTRED, -1, 0);
            }
        }
        lastHover = hover;

        int input = GetPauseMenuInput(g_pPauseMenu, false);
#ifdef PIRATES_MODERN
        input = focus.Filter(input);
        // Enter (the message boxes' keys) leaves too; the original takes only Escape and the tabs.
        if (dismiss.Accepts(input)) {
            input = MI_Escape;
        }
#endif
        if (input > INPUT_KEY_REGION + s_careerRegionFirstRank - 1 &&
            input < INPUT_KEY_REGION + s_careerRegionRanks + 1) {
            // The promotion replayed: the rank and the city's nation are as they were for it, and put back after.
            int region = input - INPUT_KEY_REGION;
            int nation;
            if (region > s_careerRegionRanks - 10) {
                nation = 0;
            } else if (region > s_careerRegionRanks - 20) {
                nation = 1;
            } else {
                nation = (region <= s_careerRegionRanks - 30) + 2;
            }
#ifdef PIRATES_DC
            nation = (s_careerRegionRanks - region) / 10;
#endif
            short* rank = &g_player.promotions[nation];
            if ((unsigned char)*rank <= R_LetterOfMarque) {
                PlayMenuSound(MNS_Back);
                break;
            }
            QueueStopAllMusic(0);
            short* city = &g_player.promotionCities[nation];
            int savedRank = *rank;
            char savedNation = g_cityStats[*city].nation;
            g_cityStats[*city].nation = (char)nation;
            *rank = (short)((INPUT_KEY_REGION + s_careerRegionRanks - input) % 10);
            if (g_bMusicPlaying) {
                ReleaseSound2D(&g_musicSound);
                g_bMusicPlaying = 0;
            }
            if (g_bMusic2Playing) {
                g_bMusic2Playing = 0;
            }
            QueueStopAllMusic(0);
            PushScreenState(s_careerReplayScreenId);
            strcpy(g_townSceneDialogText, "");
            g_townSceneTextPending = 1;
            BeginTownScene(1, *city);
            PlayTownSceneAnimation(s_careerPromotionAnimation);
            g_textFormatter.SetText("In recognition of your service to the @NATIONALITY crown, I am pleased to promote you to "
                              "the rank of @RANK, Congratulations! ",
                              nation, (unsigned char)*rank);
            RedressTownScenePlayer(*city, -1);
            g_textFormatter.AppendText("(@RANKBONUS in @NATIONALITY ports)\n", (unsigned char)*rank, nation);
            PlayTownSceneAnimation((unsigned char)*rank > R_LetterOfMarque ? s_careerPromotionTitleAnimation
                                                                           : s_careerPromotionBowAnimation);
            WordWrap(s_careerPromotionWrap, 0);
            unsigned int savedFlags = g_gameFlags;
            g_gameFlags |= GF_InTownScene;
            WordWrap(s_careerPromotionWrap, 0);
            g_audioManager.PushScene(AS_Mansion);
            g_audioManager.LoadSoundContext(SC_MansionGov, nation);
            QueuePlayMusic(promotionMusic, 1, 0.0f, 0, -1, -1, -1, 0, nation);
            ShowMessageBox(g_hudWidth / 12, g_hudHeight / 16, "", 0, MESSAGE_BOX_NO_TIMEOUT,
                                  (MessageBoxSceneFn)DrawTownScene, 0, -1, 0, 0);
            ReleaseSound2D(&g_governorSpeech);
            QueueStopAllMusic(1.0f);
            g_audioManager.PopScene(AS_Mansion);
            EndTownScene();
            PopScreenState();
            g_cityStats[*city].nation = savedNation;
            *rank = (short)savedRank;
            g_gameFlags = savedFlags;
        }

        switch (input) {
        case MI_PageChanged:
        case MI_Escape:
            done = true;
            break;
        case INPUT_KEY_REGION + s_careerRegionMontalban: {
            StopPreparedMusic(true, true, 0.0f);
            DuelOptions options;
            g_duelLocation = DST_Ramparts;
            g_duelIntro = DUEL_INTRO_RAMPARTS;
            g_duelOpponentLevel = s_careerReplayOpponentLevel;
            g_textFormatter.SetText("'You are a master tactician, sir. Truly I have done your family a terrible injustice. ");
            g_textFormatter.AppendText("I give you 100,000 gold pieces which are rightfully yours. ");
            g_textFormatter.AppendText(
                "Among my crew are eight specialists of extraordinary skill, henceforth they will serve you. ");
            g_textFormatter.AppendText("I myself will serve as your cabin steward.'\n");
            WordWrapToThreeLines(s_careerMessageWidth);
            options.text0 = g_strBuffer;
            g_textFormatter.SetText("Marquis Montalban");
            String opponentModel;
            opponentModel = GetDuelOpponentModel(NAT_Spanish, -1, s_careerReplayOpponentLevel, V_Montalban, -1, false);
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
            PushScreenState(s_careerReplayScreenId);
            g_gameFlags &= ~GF_Paused;
            g_pSkyDome->m_pEntity->SetPosition(0.0f, 0.0f, s_careerReplaySkyHeight);
            g_pSkyDome->m_pEntity->Update(0.0f);
            g_pSkyDome->MoveClouds(s_careerReplayCloudTime);
            int savedTime = g_timeOfDay;
            SetTimeOfDay(s_careerReplayNoon);
            PlayDuelVictory(winCameraModel, stage, uberSword, NULL, fighters, crew, props, duelProps, &options);
            SetTimeOfDay(savedTime);
            g_pSkyDome->m_pEntity->SetPosition(0.0f, 0.0f, g_skyDomeHeight);
            g_pSkyDome->m_pEntity->Update(0.0f);
            g_pSkyDome->MoveClouds(s_careerReplayCloudTime);
            PopScreenState();
            break;
        }
        case INPUT_KEY_REGION + s_careerRegionRelatives:
        case INPUT_KEY_REGION + s_careerRegionRelatives + 1:
        case INPUT_KEY_REGION + s_careerRegionRelatives + 2:
        case INPUT_KEY_REGION + s_careerRegionRelatives + 3:
            StopPreparedMusic(true, true, 0.0f);
            g_textFormatter.SetText("You have rescued your long lost @RELATIVE! ",
                              input - INPUT_KEY_REGION - s_careerRegionRelatives);
            PlayFoundPersonAnimationAndUpdateState(input - INPUT_KEY_REGION - s_careerRegionRelatives, -1, false);
            break;
        case INPUT_KEY_REGION + s_careerRegionPirates:
        case INPUT_KEY_REGION + s_careerRegionPirates + 1:
        case INPUT_KEY_REGION + s_careerRegionPirates + 2:
        case INPUT_KEY_REGION + s_careerRegionPirates + 3:
        case INPUT_KEY_REGION + s_careerRegionPirates + 4:
        case INPUT_KEY_REGION + s_careerRegionPirates + 5:
        case INPUT_KEY_REGION + s_careerRegionPirates + 6:
        case INPUT_KEY_REGION + s_careerRegionPirates + 7:
        case INPUT_KEY_REGION + s_careerRegionPirates + 8: {
            int index;
            int listed = 0;
            for (index = 0; index < 9; ++index) {
                if (g_topPirates[index + 1].goldPlundered == 0) {
#ifdef PIRATES_BUGFIX
                    // The pirate clicked. The original takes the region under the cursor this frame (lastHover),
                    // which need not be the click's; for none it finds no pirate and reads g_topPirates[10].
                    if (listed == input - INPUT_KEY_REGION - s_careerRegionPirates) {
#else
                    if (listed == lastHover - s_careerRegionPirates) {
#endif
                        break;
                    }
                    ++listed;
                }
            }
            QueueStopAllMusic(0);
            StopPreparedMusic(true, true, 0.0f);
            PushWorldLightsOff();
            DuelOptions options;
            g_bUpdateEffects = 1;
            PushScreenState(s_careerReplayScreenId);
            OrbitCamera(0, 0, 0, 0, 0, 0, 0, 45);
            options.text1 = "";
            int pirate = index + 1;
            g_duelLocation = DST_ShipDeck1;
            g_duelOpponentLevel = s_careerReplayOpponentLevel;
            g_duelIntro = DUEL_INTRO_PIRATE;
            if (g_topPirates[pirate].flags & TPF_PirateEnding3) {
                options.pirateEnding = s_careerPirateEnding3;
            } else {
                options.pirateEnding = ((char)g_topPirates[pirate].flags & TPF_PirateEnding2) >> 2;
            }
            String opponentModel;
            opponentModel = GetDuelOpponentModel(NAT_Pirate, -1, s_careerReplayOpponentLevel, pirate, -1, false);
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
                g_pSkyDome->SetModel("skydome_night.nif", s_careerReplaySkyFade);
                SetTimeOfDay(s_careerReplayNight);
            } else if (g_topPirates[pirate].flags & TPF_DeckAtSunset) {
                stage = new SceneModel(g_spSetRoot, "Ship_Deck_01s.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
                g_pSkyDome->SetModel("skydome_lateday.nif", s_careerReplaySkyFade);
                SetTimeOfDay(s_careerReplaySunset);
            } else {
                stage = new SceneModel(g_spSetRoot, "Ship_Deck_01.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
                SetTimeOfDay(s_careerReplayNoon);
            }
            SceneModelPtr crew[3];
            crew[0] = crew[1] = crew[2] = NULL;
            SceneModelPtr duelProps[2];
            duelProps[0] = new SceneModel(g_spActorRoot, "duel_props.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            duelProps[1] = new SceneModel(g_spActorRoot, "duel_props.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            duelProps[1]->GetRoot();
            int savedWaterHeight = (int)g_pWater->m_height;
            g_pWater->SetHeight(s_careerReplayWaterHeight);
            float waterTexScale = s_careerReplayWaterTexScale;
            NiD3DShaderFactory::UpdateGlobalShaderConstant("fWaterTexScale", sizeof(waterTexScale), &waterTexScale);
            g_gameFlags &= ~GF_Paused;
            g_pSkyDome->m_pEntity->SetPosition(0.0f, 0.0f, s_careerReplaySkyHeight);
            g_pSkyDome->m_pEntity->Update(0.0f);
            g_pSkyDome->MoveClouds(s_careerReplayCloudTime);
            AttachStageLights(stage);
            PlayDuelVictory(winCameraModel, stage, NULL, NULL, fighters, crew, props, duelProps, &options);
            DetachStageLights(stage);
            g_pSkyDome->SetModel("skydome006.nif", s_careerReplaySkyFade);
            g_pSkyDome->m_pEntity->SetPosition(0.0f, 0.0f, g_skyDomeHeight);
            g_pSkyDome->m_pEntity->Update(0.0f);
            g_pWater->SetHeight(savedWaterHeight);
            g_pSkyDome->m_pEntity->SetPosition(0.0f, 0.0f, g_skyDomeHeight);
            g_pSkyDome->m_pEntity->Update(0.0f);
            g_pSkyDome->MoveClouds(s_careerReplayCloudTime);
            if (blackbeard) {
                RemoveEffectFromDummies(fighters[1], "fx_blackbeard_fire", fire);
                RemoveEffectFromDummies(fighters[1], "fx_blackbeard_fire", smoke);
            }
            SetTimeOfDay(savedTime);
            RestoreWorldLights();
            PopScreenState();
            break;
        }
        case INPUT_KEY_REGION + s_careerRegionTreasures:
        case INPUT_KEY_REGION + s_careerRegionTreasures + 1:
        case INPUT_KEY_REGION + s_careerRegionTreasures + 2:
        case INPUT_KEY_REGION + s_careerRegionTreasures + 3:
        case INPUT_KEY_REGION + s_careerRegionTreasures + 4:
        case INPUT_KEY_REGION + s_careerRegionTreasures + 5:
        case INPUT_KEY_REGION + s_careerRegionTreasures + 6:
        case INPUT_KEY_REGION + s_careerRegionTreasures + 7:
        case INPUT_KEY_REGION + s_careerRegionTreasures + 8: {
            int index;
            int listed = 0;
            for (index = 0; index < 9; ++index) {
                if (g_topPirates[index + 1].flags & TPF_PlayerGotTreasure) {
#ifdef PIRATES_BUGFIX
                    // As for the pirates above: the treasure clicked, not the one under the cursor.
                    if (listed == input - INPUT_KEY_REGION - s_careerRegionTreasures) {
#else
                    if (listed == lastHover - s_careerRegionTreasures) {
#endif
                        break;
                    }
                    ++listed;
                }
            }
            StopPreparedMusic(true, true, 0.0f);
            g_textFormatter.SetText("A few hours of digging uncovers @TOP10's buried treasure worth @NUM gold pieces!\n",
                              g_topPirateNames[index + 1], (10 - index) * s_careerTreasurePerPlace);
            WordWrapToThreeLines(s_careerDigMessageWidth);
            PlayTreasureDigScene();
            break;
        }
        case INPUT_KEY_REGION + s_careerRegionRomance:
            if (g_gameFlags & GF_Married) {
                StopPreparedMusic(true, true, 0.0f);
                g_textFormatter.SetText("'I now pronounce you man and wife - you may kiss the bride.'\n");
                WordWrapToThreeLines(s_careerMessageWidth);
                PlayWeddingScene(bestCity, NULL, NULL);
            }
            break;
        case INPUT_KEY_REGION + s_careerRegionLostCities:
        case INPUT_KEY_REGION + s_careerRegionLostCities + 1:
        case INPUT_KEY_REGION + s_careerRegionLostCities + 2:
        case INPUT_KEY_REGION + s_careerRegionLostCities + 3:
            StopPreparedMusic(true, true, 0.0f);
            g_textFormatter.SetText("A thorough search of the legendary lost city of the @LOSTCITY reveals treasure worth "
                              "over 50,000 gold pieces!\n",
                              input - INPUT_KEY_REGION - s_careerRegionLostCities);
            WordWrapToThreeLines(s_careerLostCityMessageWidth);
            PlayLostCityScene(NULL);
            break;
        }
        if (!atSea) {
            QueuePlayMusicIfIdle(idleMusic, 1, 2.0f, 0, -1, -1, -1, 0, g_townMusicVariant);
        }
    } while (!done);

    if (atSea) {
        QueueStopAllMusic(0);
        g_audioManager.Pause(true, true);
        StartSailingSounds();
    } else {
        StartTownSounds(true);
    }
    g_clickRegionCount = 0;
    g_gameFlags |= wasPaused ? GF_Paused : 0;
    FlushInput();
}
