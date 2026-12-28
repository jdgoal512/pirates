#include "sailing/OverworldHud.h"
#include "dc/DcVillains.h"

#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "core/Angles.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "game/CityQueries.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "render/HudDraw.h"
#include "render/HudPanel.h"
#include "render/InterfaceTexture.h"
#include "render/SceneModel.h"
#include "render/Sky.h"
#include "render/Widescreen.h"
#include "ui/PadGlyphs.h"
#include "sailing/SailingLoop.h"
#include "ui/CareerScreen.h"

// DrawKeypad's highlights: the sail key the player would press next, and the approach key blinking while a ship is near.
static const int s_hudShipNearDistance = 150;
static const unsigned int s_hudKeyNoShipNear = 0x10;
static const int s_hudKeyBitFullSails = KEYPAD_HIGHLIGHT_SHIFT + 1;    // the 8 key: full sails
static const int s_hudKeyBitReefedSails = KEYPAD_HIGHLIGHT_SHIFT + 7;  // the 2 key: battle sails
// The quest icons run along the top left, 24 apart; the cursor is over one within 15 of its centre.
static const int s_hudIconsLeft = 10;
static const int s_hudIconsY = 20;
static const int s_hudIconSpacing = 24;
static const int s_hudIconHoverRange = 15;
static const int s_hudTooltipY = 32;
static const int s_hudTooltipDelayFrames = 15;
static const unsigned int s_hudTooltipColour = 0xff000000;
static const unsigned int s_hudFameColour = 0xffff4060;
static const unsigned int s_hudNoticeColour = 0xff1a3e1a;
// The compass frame for texts at least this wide is the localized (wider) one.
static const int s_hudWideTextWidth = 45;
static const int s_hudFoodMonthsWithoutCrew = 12;
// A north-up compass rose is turned by the smallest angle, not by none.
static const int s_hudNorthUpRoseHeading = 1;

static __forceinline bool IsHudIconHovered(int x)
{
#ifdef PIRATES_MODERN
    if (IsPadSpyglassUp()) {
        return false;
    }
    // HUD anchoring: the icon is drawn moved by the scope's shift; the cursor is compared in the layout's units.
    return GetRoughDistanceFromComponents(g_cursorX - g_hudDrawShiftX - x + 1, g_cursorY - g_hudDrawShiftY - 19) <=
           s_hudIconHoverRange;
#else
    return GetRoughDistanceFromComponents(g_cursorX - x + 1, g_cursorY - 19) <= s_hudIconHoverRange;
#endif
}

void OverworldHudDraw()
{
    String tooltip;
    unsigned int keys = 0;
    // The attack key blinks while a ship is near. The peer's flagship is not a Ship -- the nearest-ship distance
    // never sees it -- so under a session the blink asks the peer directly: it lights exactly when pressing the
    // key would find the peer (the attack prompt's own gate, sailing/SailingLoop.cpp).
#ifdef PIRATES_PVP
    bool shipNear = g_nearestShipDistance <= s_hudShipNearDistance || pvp_peer_in_attack_range();
#else
    bool shipNear = g_nearestShipDistance <= s_hudShipNearDistance;
#endif
    if (!shipNear) {
        keys = s_hudKeyNoShipNear;
    } else if (g_sailingFrameCount & 8) {
        keys = KPH_Num5;
    }
    keys |= 1 << ((g_player.gameFlags & PGF_FullSails) ? s_hudKeyBitFullSails : s_hudKeyBitReefedSails);
    if (g_gameFlags & GF_Paused) {
        keys |= KPH_Num7;
    }
    g_hudHoverId = HUD_HOVER_NONE;
    if (g_gameFlags & GF_InLandingParty) {
        keys = 0;
    }
    DrawKeypad(keys, 0, (g_gameFlags & GF_InLandingParty) != 0);
    int tooltipFramesBefore = g_hudTooltipFrames;
    int windSpeed = g_windSpeed = CalculateWindSpeed(g_ships[0].xPosHi, g_ships[0].yPosHi, 1);

#ifdef PIRATES_MODERN
    // HUD anchoring: the notice at the bottom, the quest icons at the top left, the compass group (with its plates,
    // the fame banner and the date) at the bottom left of the view. Vanilla lays them out in the 640 x 480 space.
    HudAnchorScope anchor(HUD_ANCHOR_BOTTOM);
#endif
    if (g_transientMessageLife) {
        int stripHeight = g_hudHeight / 6;
        int width = 256;
        int height = 128;
        NiTexture* paper = LoadInterfaceTexture("tornPaper.dds", 0, 0, &width, &height);
        DrawHudQuad(paper, 0, 0, width, height, g_hudWidth * 3 / 8 - 16, g_hudHeight - stripHeight - 4,
                 g_hudWidth / 4, stripHeight, 0xffffffff, 0);
        DrawHudText(NULL, g_noticeText, g_hudWidth * 3 / 8 + 3, g_hudHeight - g_hudHeight / 6, 50,
                    s_hudNoticeColour, HUD_ALIGN_LEFT, 200, 0);
    }

#ifdef PIRATES_MODERN
    anchor.Anchor(HUD_ANCHOR_LEFT | HUD_ANCHOR_TOP);
#endif
    g_strBuffer[0] = '\0';
    int x = s_hudIconsLeft;
    if (g_hudQuestIconCount != 0) {
        g_textFormatter.SetText("Quests:");
        int labelWidth = (int)MeasureTextScaled(NULL, g_strBuffer);
        DrawHudPanel(10, 12, labelWidth + g_hudQuestIconCount * s_hudIconSpacing + 6, 14, 2);
        g_hudTextSize = 75;
        DrawHudText(NULL, g_strBuffer, 16, 10, 75, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
        x = labelWidth + 21;
    }
    g_hudQuestIconCount = 0;
    int tooltipX;
    int tooltipY;
    for (int quest = 0; quest <= MQ_MontalbansHideout; quest++) {
        if (g_mapQuests[quest].xPosLo == 0 || (g_mapQuests[quest].flags & MQF_Found)) {
            continue;
        }
        if (IsHudIconHovered(x)) {
            g_hudHoverId = quest + HUD_HOVER_QUEST;
            g_hudTooltipFrames++;
            tooltipX = x;
            tooltipY = s_hudTooltipY;
            switch (quest) {
            case MQ_BuriedTreasure:
                g_textFormatter.SetText("@TOP10's Treasure", g_topPirateNames[g_mapQuests[MQ_BuriedTreasure].topPirate]);
                break;
            case MQ_LostRelative:
                g_textFormatter.SetText("Lost @RELATIVE", (int)g_player.nRelativesFound);
                break;
            case MQ_LostCity:
                g_textFormatter.SetText("Lost City");
                break;
            case MQ_MontalbansHideout:
                g_textFormatter.SetText("Marquis Montalban's Hideout");
                break;
            }
            tooltip = g_strBuffer;
        }
        int icon;
        int scale;
        switch (quest) {
        case MQ_BuriedTreasure:
            icon = QI_TreasureMap;
            scale = 65;
            break;
        case MQ_LostRelative:
            icon = QI_FirstRelative + g_player.nRelativesFound;
            scale = 60;
            break;
        case MQ_LostCity:
            icon = QI_LostCity;
            scale = 45;
            break;
        case MQ_MontalbansHideout:
            icon = QI_MontalbansHideout;
            scale = 45;
            break;
        default:
            icon = QI_PirateCaptain;
            scale = 75;
            break;
        }
        DrawHudModel(&g_questIcons[icon], x, s_hudIconsY, (float)scale, 0.0f);
        x += s_hudIconSpacing;
        g_hudQuestIconCount++;
    }

    for (int i = 0; i < VILLAIN_QUEST_COUNT; i++) {
        const VillainQuest& vq = g_villainQuests[i];
        if (vq.type == VQ_None) {
            continue;
        }
        int villain = vq.villain;
        int icon;
        if (villain >= V_Mendoza) {
            icon = QI_FirstEvilSpaniard + villain - V_Mendoza;
        } else if (villain >= V_Chatterly) {
            icon = QI_FirstCriminal + g_missions[vq.missionIndex].reward / 1000;
        } else {
            icon = QI_FirstTopPirate + villain;
        }
        if (IsHudIconHovered(x)) {
            g_hudHoverId = i + HUD_HOVER_VILLAIN;
            g_hudTooltipFrames++;
            tooltipX = x;
            tooltipY = s_hudTooltipY;
            if (villain >= V_Mendoza) {
#ifdef PIRATES_DC
                g_textFormatter.SetText("@EVILNAME", DcEvilName(villain, vq.missionIndex));  // this icon's own
#else
                g_textFormatter.SetText("@EVILNAME", g_evilNames[villain - V_Mendoza]);
#endif
            } else if (villain >= V_Chatterly) {
                g_textFormatter.SetText("Mr. @CHAR. @NPCNAME", (char)(vq.missionIndex % 26 + 'A'),
                                  g_criminalNames[villain - V_Chatterly]);
            } else {
                g_textFormatter.SetText("@TOP10", g_topPirateNames[villain]);
            }
            tooltip = g_strBuffer;
        }
        DrawHudModel(&g_questIcons[icon], x, s_hudIconsY, 65.0f, 0.0f);
        g_hudQuestIconCount++;
        x += s_hudIconSpacing;
    }

    int mood = GetCrewHappiness();
    int eaters = (g_player.crew + 1) / (((g_player.specialists & SP_Cooper) | 8) >> 2);
    int foodMonths;
    if (eaters == 0) {
        foodMonths = s_hudFoodMonthsWithoutCrew;
    } else {
        foodMonths = (g_nFoodTenthTonsExtra + g_player.stock[GT_Food] * 10) / eaters;
    }
    int widest = 0;
    g_hudTextSize = 75;
    g_textFormatter.SetText("@NUM", g_player.stock[GT_Gold]);
    int width = (int)MeasureTextScaled(NULL, g_strBuffer);
    if (width > widest) {
        widest = width;
    }
    g_hudTextSize = 50;
    g_textFormatter.SetText("@NUM months", foodMonths);
    width = (int)MeasureTextScaled(NULL, g_strBuffer);
    if (width > widest) {
        widest = width;
    }
    g_hudTextSize = 50;
    g_textFormatter.SetText("@NUM crew", g_player.crew);
    width = (int)MeasureTextScaled(NULL, g_strBuffer);
    if (width > widest) {
        widest = width;
    }

#ifdef PIRATES_MODERN
    anchor.Anchor(HUD_ANCHOR_LEFT | HUD_ANCHOR_BOTTOM);
#endif
    int compassX = g_hudWidth / 13;
    int compassY = g_hudHeight - g_hudHeight / 7;
    int frameX = compassX - 47;
    int frameY = compassY - 100;
    if (widest < s_hudWideTextWidth) {
        DrawSceneModelScaled(&g_compassFrame, frameX, frameY, 62.5f);
    } else {
        DrawSceneModelScaled(&g_compassFrameLocalized, frameX, frameY, 62.5f);
    }
    int windHeading;
    if ((g_gameFlags & GF_CloseView) && !(g_gameFlags & GF_InLandingParty)) {
        DrawHudModel(&g_compassRose, compassX, compassY, 25.0f, HeadingToDegrees(-g_ships[0].heading));
        windHeading = g_windFromHeading - g_ships[0].heading - ANGLE_HALF_TURN;
    } else if (g_gameFlags & GF_InLandingParty) {
        DrawHudModel(&g_compassRose, compassX, compassY, 25.0f, HeadingToDegrees(-g_landingParty.heading[0]));
        windHeading = g_windFromHeading - g_landingParty.heading[0] - ANGLE_HALF_TURN;
    } else {
        DrawHudModel(&g_compassRose, compassX, compassY, 25.0f, HeadingToDegrees(s_hudNorthUpRoseHeading));
        windHeading = g_windFromHeading + ANGLE_HALF_TURN;
    }
    DrawHudModel(&g_windArrow, compassX, compassY, (float)(windSpeed / 2 + 10), HeadingToDegrees(windHeading));
    g_textFormatter.SetText("@NUM knots", windSpeed);
    g_hudTextSize = 50;
    DrawHudText(NULL, g_strBuffer, compassX, compassY + g_hudHeight / 20, 50, 0xffffffff, HUD_ALIGN_CENTRED, -1,
                0);

    g_textFormatter.SetText("@NUM", g_player.stock[GT_Gold]);
    g_hudTextSize = 75;
    DrawHudText(NULL, g_strBuffer, frameX + 100, frameY + 66, 75, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
    g_textFormatter.SetText("@NUM months", foodMonths);
    g_hudTextSize = 50;
    DrawHudText(NULL, g_strBuffer, frameX + 107, frameY + 93, 50, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
    // A crew without a mood blinks.
    if (mood != 0 || (g_sailingFrameCount & 4)) {
        int moodIcon;
        if (mood < 0) {
            moodIcon = 0;
        } else if (mood > 3) {
            moodIcon = 3;
        } else {
            moodIcon = mood;
        }
        DrawHudModel(&g_moraleIcons[moodIcon], frameX + 88, frameY + 124, 24.0f, 0.0f);
    }
    g_textFormatter.SetText("@NUM crew", g_player.crew);
    g_hudTextSize = 50;
    DrawHudText(NULL, g_strBuffer, frameX + 99, frameY + 118, 50, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);

    int fameY = g_hudHeight - g_hudHeight / 3;
    g_strBuffer[0] = '\0';
    g_hudTextSize = 100;
    g_textFormatter.SetText("@NUM", GetFamePoints());
    DrawHudText(NULL, g_strBuffer, g_hudWidth / 13, fameY, g_hudTextSize, s_hudFameColour,
                HUD_ALIGN_CENTRED, -1, 0);
    g_textFormatter.SetText("Fame");
    g_hudTextSize = 75;
    DrawHudText(NULL, g_strBuffer, g_hudWidth / 13, fameY + 34, 75, 0xffffffff, HUD_ALIGN_CENTRED, -1, 0);

    if (g_hudPrevHoverId != g_hudHoverId && g_hudHoverId != HUD_HOVER_NONE) {
        switch (g_hudHoverId) {
        case HUD_HOVER_FLEET:
        case HUD_HOVER_UNUSED10:
        case HUD_HOVER_PEDIA:
        case HUD_HOVER_UNUSED12:
        case HUD_HOVER_PLAYER:
        case HUD_HOVER_UNUSED15:
            QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            break;
        }
    }
    g_hudPrevHoverId = g_hudHoverId;
#ifdef PIRATES_MODERN
    // The tooltip belongs to a quest icon.
    anchor.Anchor(HUD_ANCHOR_LEFT | HUD_ANCHOR_TOP);
#endif
#ifdef PIRATES_MODERN
    // The delay is the original's 15 frames of its pace (SAILING_TICK_MS) on the real clock, which also runs while
    // paused, as the original's frames did.
    static double s_tooltipHoverMs;
    if (g_hudTooltipFrames > tooltipFramesBefore) {
        s_tooltipHoverMs += g_elapsedInputLogTimeSecs * 1000.0;
    } else {
        s_tooltipHoverMs = 0.0;
    }
    if (g_hudTooltipFrames > tooltipFramesBefore) {
        if (s_tooltipHoverMs > s_hudTooltipDelayFrames * SAILING_TICK_MS && tooltip.Length() != 0) {
#else
    if (g_hudTooltipFrames > tooltipFramesBefore) {
        if (g_hudTooltipFrames > s_hudTooltipDelayFrames && tooltip.Length() != 0) {
#endif
            g_hudTextSize = 67;
            if (tooltipY > 430) {
                DrawHudText(NULL, tooltip.m_chars, tooltipX, tooltipY - 16, 67, s_hudTooltipColour, HUD_ALIGN_CENTRED,
                            -1, 0);
            } else {
                DrawHudText(NULL, tooltip.m_chars, tooltipX, tooltipY - 8, 67, s_hudTooltipColour, HUD_ALIGN_LEFT, -1,
                            0);
            }
        }
    } else {
        g_hudTooltipFrames = 0;
    }

#ifdef PIRATES_MODERN
    anchor.Anchor(HUD_ANCHOR_LEFT | HUD_ANCHOR_BOTTOM);
#endif
    int ticks = g_elapsedGameTicks;
    int year = g_elapsedYears + g_eraStartYear;
    g_textFormatter.SetText("@MONTH @NUM, @NUM", ticks / TICKS_PER_MONTH % 12, GetDayOfMonth(ticks), year);
    g_hudTextSize = 67;
    DrawHudText(NULL, g_strBuffer, 8, g_hudHeight - 18, 67, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
}
