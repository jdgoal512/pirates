#include "town/TownGossip.h"
#include "town/Tavern.h"

#include <NiLight.h>
#include <stdlib.h>

#include "audio/GameAudio.h"
#include "core/TextFormat.h"
#include "game/CityQueries.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "input/Input.h"
#ifdef PIRATES_MODERN
#include "platform/Gamepad.h"
#include "ui/PadGlyphs.h"
#include "ui/PadLegend.h"
#include "ui/RegionFocus.h"
#endif
#include "platform/MovieAndGamepad.h"
#include "quest/Missions.h"
#include "quest/VillainQuests.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/ModelNodes.h"
#include "render/ModelParts.h"
#include "render/SceneModel.h"
#include "render/TimedEffects.h"
#include "render/Widescreen.h"
#include "scene/PlunderScene.h"
#include "scene/TownInterior.h"
#include "ui/FFont.h"

// A city within this rough distance counts as nearby for gossip.
static const int s_gossipNearbyDistance = 154;
static const int s_gossipDaysPerMonth = 30;
// Cargo below this many tons is not worth a tip on where to sell it.
static const int s_gossipMinCargoTons = 10;
// Added to the distance when weighing a price against the trip, so that a near city does not win on distance alone.
static const int s_gossipPriceDistanceBias = 200;

// The lantern's and the candle's change between dim and bright takes this long.
static const int s_tavernFxFadeMs = 250;
static const float s_tavernLightDim = 1.0f;
static const float s_tavernLightBright = 4.0f;
// The prompt's text size in percent; at the bottom of the screen it is also scaled with the window width (against
// the interface's design width).
static const int s_tavernPromptSize = 100;
static const int s_tavernPromptTop = 8;
static const int s_tavernPromptBottomMargin = 12;

// The "Menu" input map's keys (input/Input.h: characters as they are, other keys INPUT_KEY_VIRTUAL + the key).
static const int s_tavernKeyLeft = INPUT_KEY_VIRTUAL + VK_LEFT;
static const int s_tavernKeyRight = INPUT_KEY_VIRTUAL + VK_RIGHT;
static const int s_tavernKeySelect = INPUT_KEY_VIRTUAL + VK_CLEAR;
static const int s_tavernKeyEnter = '\r';
static const int s_tavernKeyEscape = '\x1b';

// The animations of the lantern's and the candle's effects (fx_tav_e_lantern.kfm, fx_candle_flame.kfm).
enum eTavernLanternState {
    LANTERN_DIM = 0,
    LANTERN_BRIGHTENING = 1,
    LANTERN_BRIGHT = 2,
    LANTERN_DIMMING = 3,
};
enum eTavernCandleState {
    CANDLE_DIM = 1,
    CANDLE_BRIGHTENING = 2,
    CANDLE_BRIGHT = 3,
    CANDLE_DIMMING = 4,
};
// QueueTimedEffectState's duration: until the next state is queued.
static const int s_tavernFxHold = -1;

// Per tavern slot: the index of the lantern and candle dummies by the person (-1: none) and their light.
static const int s_tavernLanternIndex[TAVERN_SLOT_COUNT] = { 1, -1, 4, 5 };
static const int s_tavernCandleIndex[TAVERN_SLOT_COUNT] = { -1, 1, -1, -1 };
static const char* const s_tavernLightNames[TAVERN_SLOT_COUNT] = {
    "cl_interface05", "cl_interface03", "cl_interface02", "cl_interface01"
};

static int RoughDistanceFromDeltas(int dx, int dy)
{
    if (dx < 0) {
        dx = -dx;
    }
    if (dy < 0) {
        dy = -dy;
    }
    if (dx > dy) {
        return (dy + dx * 2) / 2;
    }
    return (dx + dy * 2) / 2;
}

int GetRoughDistanceToCity(int cityIndex, int shipIndex)
{
    const Ship& s = g_ships[shipIndex];
    int distanceMed = RoughDistanceFromDeltas(s.xPosHi / 1000 - g_cityStats[cityIndex].xPosLo * 1000,
                                              s.yPosHi / 1000 - g_cityStats[cityIndex].yPosLo * 1000);
    return distanceMed / 1000;
}

int GetRoughDistanceBetweenShips(int shipIndex1, int shipIndex2)
{
    int distanceHi = RoughDistanceFromDeltas(g_ships[shipIndex1].xPosHi - g_ships[shipIndex2].xPosHi,
                                             g_ships[shipIndex1].yPosHi - g_ships[shipIndex2].yPosHi);
    return distanceHi / 1000 / 1000;
}

int CommentAboutNearbyVillainQuests(int cityIndex)
{
    int missionIndex = GetClosestCityMission(cityIndex, BMT_VillainRoaming, MT_Any);
    if (missionIndex <= 0) {
        return 0;
    }
    int shipIndex = g_missions[missionIndex].ship;
    if (cityIndex > MAJOR_CITY_COUNT) {
        cityIndex = GetClosestCity(g_cityStats[cityIndex].xPosLo, g_cityStats[cityIndex].yPosLo, ALL_NATIONS, ANY_DISTANCE,
                                   CF_Invisible | CF_NoHarbour | CF_Inland);
    }
    const Ship& villainShip = g_ships[shipIndex];
    if (villainShip.type < 0) {
        return 0;
    }
    if (villainShip.flags & SF_Docked) {
        return 0;
    }
    int loggedCity;
    if (villainShip.destinationCity == cityIndex) {
        int daysAgo = (g_elapsedGameTicks - villainShip.createdTime) * s_gossipDaysPerMonth / TICKS_PER_MONTH + 2;
        int villain = g_villainQuests[g_missions[missionIndex].villainQuestIndex].villain;
        const char* format;
        const NameRecord* name;
        if (villain >= V_Mendoza) {
            name = &g_evilNames[villain - V_Mendoza];
            format = "The evil @EVILNAME is on his way to @CITYNAME, he set sail from @CITYNAME @NUM days ago.\n";
        } else if (villain >= V_Chatterly) {
            name = &g_criminalNames[villain - V_Chatterly];
            format = "The evil Mr. @NPCNAME is on his way to @CITYNAME, he set sail from @CITYNAME @NUM days ago.\n";
        } else {
            name = &g_topPirateNames[villain];
            format = "The evil @TOP10 is on his way to @CITYNAME, he set sail from @CITYNAME @NUM days ago.\n";
        }
        g_textFormatter.AppendText(format, *name, g_cityNames[cityIndex],
                        g_cityNames[villainShip.startingCity], daysAgo);
        loggedCity = villainShip.startingCity;
    } else {
        if (villainShip.startingCity != cityIndex) {
            return 0;
        }
        int daysAgo = (g_elapsedGameTicks - villainShip.createdTime) * s_gossipDaysPerMonth / TICKS_PER_MONTH + 2;
        int villain = g_villainQuests[g_missions[missionIndex].villainQuestIndex].villain;
        const char* format;
        const NameRecord* name;
        if (villain >= V_Mendoza) {
            name = &g_evilNames[villain - V_Mendoza];
            format = "The evil @EVILNAME was seen in @CITYNAME, but set sail @NUM days ago in the direction of "
                     "@CITYNAME.\n";
        } else if (villain >= V_Chatterly) {
            name = &g_criminalNames[villain - V_Chatterly];
            format = "The evil Mr. @NPCNAME was seen in @CITYNAME, but set sail @NUM days ago in the direction of "
                     "@CITYNAME.\n";
        } else {
            name = &g_topPirateNames[villain];
            format = "The evil @TOP10 was seen in @CITYNAME, but set sail @NUM days ago in the direction of "
                     "@CITYNAME.\n";
        }
        g_textFormatter.AppendText(format, *name, g_cityNames[cityIndex], daysAgo,
                        g_cityNames[villainShip.destinationCity]);
        loggedCity = villainShip.destinationCity;
    }
    g_textFormatter.AppendText(" Hmmmm, I'll note that in my log.\n");
    int questIndex = g_missions[missionIndex].villainQuestIndex;
    AddLogEvent(LE_VillainSeenInCity, loggedCity, g_villainQuests[questIndex].villain, 0);
    if (questIndex > 0) {
        UpdateVillainQuestInfo(questIndex);
    }
    return 1;
}

// The upgrade a city's shipwright offers, fixed per city for the game.
static int GossipUpgradeOfferedIn(int cityIndex)
{
#ifdef PIRATES_DC
    return (g_cities[cityIndex].daughterBeauty + cityIndex) % DcUpgradeKinds();
#else
    return (g_cities[cityIndex].daughterBeauty + cityIndex) % SHIP_UPGRADE_COUNT;
#endif
}

int CommentAboutDaughterOrUpgradeOrGoods(int cityIndex)
{
    int good = -1;
    int bestCity = -1;
    switch (rand() % 3) {
        case 0: {
            int mostTons = 0;
            for (int g = GT_Luxuries; g <= GT_Sugar; ++g) {
                if (g_player.stock[g] > mostTons) {
                    mostTons = g_player.stock[g];
                    good = g;
                }
            }
            if (mostTons < s_gossipMinCargoTons) {
                break;
            }
            int bestValue = 0;
            for (int i = 0; i < MAJOR_CITIES; ++i) {
                if (g_player.favorWithNations[g_cityStats[i].nation] >= 0 && !(g_cityStats[i].flags & CF_Invisible)) {
                    int value = g_cities[i].goodPrices[good] * 1000 /
                                (GetRoughDistanceBetweenCities(i, cityIndex) + s_gossipPriceDistanceBias);
                    if (value > bestValue) {
                        bestValue = value;
                        bestCity = i;
                    }
                }
            }
            if (bestValue == 0) {
                break;
            }
            const char* format;
            if (bestCity == cityIndex) {
                format = "'The best place to sell the @ITEM you're hauling is right here in @CITYNAME, the merchant's "
                         "paying @NUM \x01 per ton.'";
            } else {
                switch (good) {
                    case GT_Luxuries:
                        format = "'The best place to sell the @ITEM you're hauling is a small wealthy city like "
                                 "@CITYNAME, they're paying @NUM \x01 per ton.'";
                        break;
                    case GT_Goods:
                        format = "'The best place to sell the @ITEM you're hauling is a small but prosperous city like "
                                 "@CITYNAME, they're paying @NUM \x01 per ton.'";
                        break;
                    case GT_Spice:
                        format = "'The best place to sell the @ITEM you're hauling is a large wealthy city like "
                                 "@CITYNAME, they're paying @NUM \x01 per ton.'";
                        break;
                    case GT_Sugar:
                        format = "'The best place to sell the @ITEM you're hauling is a large prosperous city like "
                                 "@CITYNAME, they're paying @NUM \x01 per ton.'";
                        break;
                    default:
                        format = "'The best place to sell the @ITEM you're hauling is a city like @CITYNAME, they're "
                                 "paying @NUM \x01 per ton.'";
                        break;
                }
            }
            g_textFormatter.SetText(format, good, g_cityNames[bestCity], g_cities[bestCity].goodPrices[good]);
            return 1;
        }
        case 1: {
            int bestDistance = s_gossipNearbyDistance;
            for (int i = 0; i < MAJOR_CITIES; ++i) {
                if (g_player.favorWithNations[g_cityStats[i].nation] >= 0 && cityIndex != i &&
                    !(g_cityStats[i].flags & (CF_Invisible | CF_NoHarbour))) {
                    g_curUpgradeOffered = GossipUpgradeOfferedIn(i);
                    if (!(g_ships[0].upgrades & (1 << g_curUpgradeOffered))) {
                        int distance = GetRoughDistanceBetweenCities(i, cityIndex);
                        if (distance < bestDistance) {
                            bestDistance = distance;
                            bestCity = i;
                        }
                    }
                }
            }
            if (bestCity == -1) {
                break;
            }
            g_textFormatter.SetText("'The shipwright in @CITYNAME can upgrade your ship with @UPGRADE if you like. ",
                         g_cityNames[bestCity], GossipUpgradeOfferedIn(bestCity));
            g_textFormatter.AppendText("Your ship will @UPGRADED.'\n", GossipUpgradeOfferedIn(bestCity));
            return 1;
        }
        case 2: {
            int bestDistance = s_gossipNearbyDistance;
            for (int i = 0; i < MAJOR_CITIES; ++i) {
                if (g_player.favorWithNations[g_cityStats[i].nation] >= 0 &&
                    (g_cities[i].daughterBeauty & 3) >= DB_Beautiful &&
                    g_cities[i].romanceProgress < RP_DancedWell && !(g_cityStats[i].flags & CF_Invisible)) {
                    int distance = GetRoughDistanceBetweenCities(i, cityIndex);
                    if (distance < bestDistance) {
                        bestDistance = distance;
                        bestCity = i;
                    }
                }
            }
            if (bestCity == -1) {
                break;
            }
            if (g_cities[bestCity].romanceProgress != RP_None) {
                if (bestCity == cityIndex) {
                    g_textFormatter.SetText("'I hear you've been introduced to the governor's daughter. Ain't she a real beauty!'");
                    return 1;
                }
                g_textFormatter.SetText("'I hear you've been introduced to the governor of @CITYNAME's daughter? Ain't she a real "
                             "beauty!'",
                             g_cityNames[bestCity]);
                return 1;
            }
            if (bestCity == cityIndex) {
                g_textFormatter.SetText("'Have you been introduced to the governor's daughter? They say she's a real beauty.'");
                return 1;
            }
            g_textFormatter.SetText("'Have you been introduced to the governor of @CITYNAME's daughter? They say she's a real "
                         "beauty.'",
                         g_cityNames[bestCity]);
            return 1;
        }
    }
    return 0;
}

bool CanTalkToPersonInBar(int slot)
{
    switch (slot) {
        case TS_Recruits:
            return g_curRecruitableMen >= TAVERN_MIN_RECRUITS;
        case TS_MysteriousTraveler:
            return !(g_talkedToInTavern & TP_MysteriousTraveler);
        case TS_Barmaid:
            return !(g_talkedToInTavern & TP_Barmaid);
        case TS_Bartender:
            return !(g_talkedToInTavern & TP_Bartender);
        default:
            return false;
    }
}

int HandleTavernMenuInput(int selected, int* pHovered)
{
    int cursorX = g_cursorX;
    int cursorY = g_cursorY;
    *pHovered = selected;
#ifdef PIRATES_MODERN
    // While the pad is the device in use the mouse's resting place does not choose (it took the highlight at the
    // first frame); a real mouse move makes the mouse the device again.
    if (UsePadPrompts()) {
        g_tavernMenuCursorX = cursorX;
        g_tavernMenuCursorY = cursorY;
    }
#endif
    if (cursorX != g_tavernMenuCursorX || cursorY != g_tavernMenuCursorY) {
        *pHovered = HitTestClickRegions(cursorX, cursorY);
        g_tavernMenuCursorX = cursorX;
        g_tavernMenuCursorY = cursorY;
    }
    if (g_clickButton != 0 && *pHovered != -1) {
        g_clickButton = 0;
        return TC_Person + *pHovered;
    }
    int key = GetInput("Menu");
    if (g_bQuitting) {
        return TC_Leave;
    }
#ifdef PIRATES_MODERN
    // The pad goes where it points (D44): the people stand about the room, so the d-pad and the stick go to the
    // nearest one that way who will talk (each person is a click region); the keyboard's Left and Right keep the
    // original's round.
    if (IsLastInputGamepad() && selected >= 0 && selected < TAVERN_SLOT_COUNT
        && (key == INPUT_KEY_VIRTUAL + VK_LEFT || key == INPUT_KEY_VIRTUAL + VK_RIGHT
            || key == INPUT_KEY_VIRTUAL + VK_UP || key == INPUT_KEY_VIRTUAL + VK_DOWN)) {
        int toward = FindRegionToward(selected, key, CanTalkToPersonInBar);
        if (toward >= 0 && toward < TAVERN_SLOT_COUNT) {
            *pHovered = toward;
        }
        return TC_None;
    }
#endif
    if (key == s_tavernKeyLeft) {
        if (selected < 0 || selected >= TAVERN_SLOT_COUNT) {
            selected = TAVERN_SLOT_COUNT - 1;
            *pHovered = TAVERN_SLOT_COUNT - 1;
        } else {
            *pHovered = selected - 1;
            if (*pHovered < 0) {
                *pHovered = TAVERN_SLOT_COUNT - 1;
            }
        }
        do {
            if (CanTalkToPersonInBar(*pHovered)) {
                break;
            }
            *pHovered = (*pHovered + TAVERN_SLOT_COUNT - 1) % TAVERN_SLOT_COUNT;
        } while (*pHovered != selected);
        if (!CanTalkToPersonInBar(*pHovered)) {
            *pHovered = -1;
        }
    } else if (key == s_tavernKeyRight) {
        if (selected < 0 || selected >= TAVERN_SLOT_COUNT) {
            selected = 0;
            *pHovered = 0;
        } else {
            *pHovered = selected + 1;
            if (*pHovered >= TAVERN_SLOT_COUNT) {
                *pHovered = 0;
            }
        }
        do {
            if (CanTalkToPersonInBar(*pHovered)) {
                break;
            }
            *pHovered = (*pHovered + 1) % TAVERN_SLOT_COUNT;
        } while (*pHovered != selected);
        if (!CanTalkToPersonInBar(*pHovered)) {
            *pHovered = -1;
        }
    } else if (key == s_tavernKeyEnter || key == s_tavernKeySelect) {
        return TC_Person + *pHovered;
    } else if (key == s_tavernKeyEscape) {
        return TC_Leave;
    }
    return TC_None;
}

static SceneModel* TavernSceneModel()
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

void HighlightTavernPerson(int previous, int current)
{
    if (current < 0 || current >= TAVERN_SLOT_COUNT) {
        current = -1;
    }
    if (previous < 0 || previous >= TAVERN_SLOT_COUNT) {
        previous = -1;
    }
    if (current == previous) {
        return;
    }
    SceneModel* lantern = g_fxLanternTemplate;
    SceneModel* candle = g_fxCandleTemplate;
    if (previous != -1) {
        TimedEffect* fx = FindDummyEffect("fx_lantern", s_tavernLanternIndex[previous], lantern, TavernSceneModel());
        if (fx) {
            QueueTimedEffectState(fx, LANTERN_DIMMING, s_tavernFxFadeMs);
            QueueTimedEffectState(fx, LANTERN_DIM, s_tavernFxHold);
        }
        fx = FindDummyEffect("fx_candle", s_tavernCandleIndex[previous], candle, TavernSceneModel());
        if (fx) {
            QueueTimedEffectState(fx, CANDLE_DIMMING, s_tavernFxFadeMs);
            QueueTimedEffectState(fx, CANDLE_DIM, s_tavernFxHold);
        }
        NiLight* light =
            static_cast<NiLight*>(TavernSceneModel()->GetRoot()->GetObjectByName(s_tavernLightNames[previous]));
        if (light) {
            light->SetDimmer(s_tavernLightDim);
        }
    }
    if (current != -1) {
        TimedEffect* fx = FindDummyEffect("fx_lantern", s_tavernLanternIndex[current], lantern, TavernSceneModel());
        if (fx) {
            QueueTimedEffectState(fx, LANTERN_BRIGHTENING, s_tavernFxFadeMs);
            QueueTimedEffectState(fx, LANTERN_BRIGHT, s_tavernFxHold);
        }
        fx = FindDummyEffect("fx_candle", s_tavernCandleIndex[current], candle, TavernSceneModel());
        if (fx) {
            QueueTimedEffectState(fx, CANDLE_BRIGHTENING, s_tavernFxFadeMs);
            QueueTimedEffectState(fx, CANDLE_BRIGHT, s_tavernFxHold);
        }
        NiLight* light =
            static_cast<NiLight*>(TavernSceneModel()->GetRoot()->GetObjectByName(s_tavernLightNames[current]));
        if (light) {
            light->SetDimmer(s_tavernLightBright);
        }
    }
}

int ChooseTavernPerson(int command)
{
    int selected = -1;
    if (command != TC_None) {
        selected = command - TC_Person;
    }
    int result;
#ifdef PIRATES_MODERN
    // The pad's legend (ui/PadLegend.h, D37); the people are in a row, left to right.
    PadLegendScope legend(NULL);
#endif
    do {
        int hovered = -1;
#ifdef PIRATES_MODERN
        {
            int talkable = 0;
            for (int slot = 0; slot < TAVERN_SLOT_COUNT; ++slot) {
                talkable += CanTalkToPersonInBar(slot);
            }
            legend.Set(talkable > 1   ? "<DPAD> Choose   <A> Talk   <B> Leave"
                       : talkable > 0 ? "<A> Talk   <B> Leave"
                                      : "<B> Leave");
        }
#endif
        DrawTownScene();
        g_hudTextSize = s_tavernPromptSize;
        int y;
        if (g_gameFlags & GF_InTownScene) {
#ifdef PIRATES_MODERN
            // Widescreen: the interface's size in pixels (GetHudTextHeight); vanilla's window width and height
            // disagree on any shape but 4:3.
            int scale = GetInterfacePixelWidth() * s_tavernPromptSize / DESIGN_WIDTH;
            g_pCurrentFont = g_pDefaultFont;
            float textHeight = MeasureTextHeight(g_strBuffer, g_pDefaultFont);
            int height = (int)((textHeight * g_interfaceHeight / GetInterfacePixelHeight() + 2.0f) * scale * 0.01f);
#else
            int scale = g_windowWidth * s_tavernPromptSize / DESIGN_WIDTH;
            g_pCurrentFont = g_pDefaultFont;
            float textHeight = MeasureTextHeight(g_strBuffer, g_pDefaultFont);
            int height = (int)((textHeight * g_interfaceHeight / g_windowHeight + 2.0f) * scale * 0.01f);
#endif
            y = g_hudHeight - (height & 0xfffe) - s_tavernPromptBottomMargin;
        } else {
            y = s_tavernPromptTop;
        }
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 8, y, s_tavernPromptSize, -1, HUD_ALIGN_LEFT, -1, 0);
        result = HandleTavernMenuInput(selected, &hovered);
#ifdef PIRATES_MODERN
        // The pad has no pointer: while it is the device in use the first person who will talk is highlighted, so
        // A picks someone who is shown (with none, Enter picked "no one").
        if (hovered == -1 && result == TC_None && IsLastInputGamepad()) {
            for (int slot = 0; slot < TAVERN_SLOT_COUNT; ++slot) {
                if (CanTalkToPersonInBar(slot)) {
                    hovered = slot;
                    break;
                }
            }
        }
#endif
        if (hovered >= 0 && hovered < TAVERN_SLOT_COUNT) {
            if (!CanTalkToPersonInBar(hovered)) {
                hovered = -1;
            } else if (selected != hovered) {
                QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            }
        }
        HighlightTavernPerson(selected, hovered);
        selected = hovered;
        g_tavernHighlightMask = 0;
        if (hovered != -1) {
            g_tavernHighlightMask = 1 << hovered;
        }
        RenderFrame(false, 0.0f, NULL);
    } while (result == TC_None);
    return result;
}

int GetRoomForMoreCrew()
{
    int berths = 0;
    for (int i = 0; i < FLEET_SIZE; ++i) {
        if (g_ships[i].type != -1) {
            int shipBerths = g_shipTypes[g_ships[i].type].maxCrew;
            if (g_ships[i].upgrades & SU_TripleHammocks) {
                shipBerths += shipBerths / 2;
            }
            berths += shipBerths;
        }
    }
    return berths - g_player.crew;
}
