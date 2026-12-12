#include "ui/LogScreen.h"

#include <stdlib.h>
#include <string.h>

#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#include "render/HudDraw.h"
#include "render/InterfaceTexture.h"
#include "render/SceneModel.h"
#include "render/Widescreen.h"
#include "ui/FxWidgets.h"
#ifdef PIRATES_MODERN
#include "ui/PadLegend.h"
#endif

// An entry of the log as the page lays it out.
struct LogScreenEntry {
    LogScreenEntry() : importance(0), eventIndex(-1), height(0), width(0) {
    }

    String text;
    int importance;  // eLogbookImportance: anything but news gets the fame icon
    int eventIndex;  // -1 until formatted
    int height;      // of the wrapped text; 0 for an entry not shown
    int width;       // of its last line
};

// An icon beside an entry (the fame icon, a nation's flag) with its tooltip: where the tooltip goes and what it says
// (0 fame, 1 + nation pleased, 6 + nation very pleased).
struct LogScreenIcon {
    short x;
    short y;
    short kind;
};

// Pairs of the four nations at war or with a treaty, as the relations column lists them.
struct LogScreenRelation {
    char nation1;
    char nation2;
    char state;  // eWarPeace
};

enum {
    LOG_SCREEN_ICONS = 0x2400 / sizeof(LogScreenIcon),
    LOG_SCREEN_RELATIONS = 6,
    // The relations' flags: [kind][nation], the treaty and war variants of the left and right flag.
    LOG_SCREEN_FLAG_TREATY_LEFT = 0,
    LOG_SCREEN_FLAG_WAR_LEFT = 1,
    LOG_SCREEN_FLAG_TREATY_RIGHT = 2,
    LOG_SCREEN_FLAG_WAR_RIGHT = 3,
    LOG_SCREEN_FLAG_KINDS = 4,
    LOG_SCREEN_NATIONS = 4,
};

#ifdef PIRATES_DC
// Director's Cut (DC_Venice): the relations of all eight owners, up to 28 pairs at half size in two columns of 14
// rows (2004 'relations'); their regions are DC_LOG_RELATION_REGION + the pair, clear of the icons'.
static const int DC_LOG_NATIONS = 8;
static const int DC_LOG_RELATIONS = 28;
static const int DC_LOG_RELATION_REGION = 0x400;
static const int DC_LOG_ROWS = 14;
static int DcLogNations() { return IsDcEnabled(DC_Venice) ? DC_LOG_NATIONS : LOG_SCREEN_NATIONS; }
static int DcLogRowHeight() { return g_hudHeight * 27 / 480; }
static int DcLogPairX(int pair) { return g_hudWidth / 64 + pair / DC_LOG_ROWS * (g_hudWidth * 62 / 640); }
static int DcLogPairY(int pair) { return pair % DC_LOG_ROWS * DcLogRowHeight() + g_hudHeight / 12; }
#endif

// How far down the entries are scrolled, in screen units; the mouse wheel and the arrow keys move it, the
// scrollbar follows (and moves it when dragged).
static int s_logScroll = -1;
static bool s_logScrolledByKey;      // moved by a key this frame, the scrollbar follows
static const int s_logScrollStep = 32;
static const int s_logWheelStep = 16;
static const int s_logWrapColumns = 76;
static const int s_logWrapMaxLines = 8;
static const int s_logTextSize = 67;
static const int s_logBottomMargin = 48;
static const int s_logFameIcon = 7;  // g_nationFlagIcons[7] marks an entry that gained fame
static const int s_logFirstIconRegion = LOG_SCREEN_RELATIONS;
static const int s_logIconVeryPleased = 6;
static const int s_logIconPleased = 1;
static const unsigned int s_logTextColour = 0xffffffff;
static const unsigned int s_logShadowColour = 0xff000000;
static const int s_logTooltipSize = 60;

void ShowLogScreen(int backdrop, const char* image, int showTypes, int unhideTypes, int x, unsigned int colour)
{
    if (backdrop == 0) {
        ShowLogbookPage(0, image, showTypes, unhideTypes, x);
        return;
    }
    bool done = false;
    LogScreenEntry entries[EVENT_LOG_CAPACITY];
    int hover = -1;
    int lastCursorX = -1;
    int lastCursorY = -1;
#ifdef PIRATES_DC
    SceneModelPtr flags[LOG_SCREEN_FLAG_KINDS][DC_LOG_NATIONS];
    LogScreenRelation dcRelations[DC_LOG_RELATIONS];
#else
    SceneModelPtr flags[LOG_SCREEN_FLAG_KINDS][LOG_SCREEN_NATIONS];
#endif
    s_logScroll = 0;
    int savedWheel = g_zoomLevel;
    SceneModelPtr warIcon;
    SceneModelPtr treatyIcon;
    NiPointer<FxScrollbar> scroller;
#ifdef PIRATES_DC
    for (int nation = 0; nation < DcLogNations(); ++nation) {
#else
    for (int nation = 0; nation < LOG_SCREEN_NATIONS; ++nation) {
#endif
        for (int kind = 0; kind < LOG_SCREEN_FLAG_KINDS; ++kind) {
            String name;
            const char* side = kind == LOG_SCREEN_FLAG_TREATY_LEFT || kind == LOG_SCREEN_FLAG_WAR_LEFT ? "left"
                                                                                                         : "right";
            const char* state =
                kind == LOG_SCREEN_FLAG_TREATY_LEFT || kind == LOG_SCREEN_FLAG_TREATY_RIGHT ? "treaty" : "war";
            name.Format("flag_%s_%s_%s.dds", state, g_nationCodes[nation], side);
            flags[kind][nation] = new SceneModel(name.m_chars, 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
        }
    }
    warIcon = new SceneModel("war_icon.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    treatyIcon = new SceneModel("treaty.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    LogScreenIcon icons[LOG_SCREEN_ICONS];
    memset(icons, 0, sizeof(icons));
    LogScreenRelation relations[LOG_SCREEN_RELATIONS];

    // Format and measure the entries shown.
    g_zoomLevel = 0;
    int totalHeight = 0;
    for (int i = 0; i < g_logEventCount; ++i) {
        LogEntry& entry = g_eventLog[i];
        if (entry.type & unhideTypes) {
            entry.type &= 0x7f;
        }
        if (entry.type >= 0 && (entry.type & showTypes)) {
            int importance;
            FormatLogbookEntry(entry.arg1, i, entry.arg2, entry.arg3, &importance);
            int lines = WordWrap(s_logWrapColumns, s_logWrapMaxLines);
            entries[i].text = g_strBuffer;
            g_hudTextSize = s_logTextSize;
            if (lines - 1 > 0) {
                String last;
                last = g_strBuffer;
                int newline = last.ReverseFind('\n');
                last = last.Right(last.Length() - newline);
                entries[i].width = (int)MeasureTextScaled(NULL, last.m_chars);
            } else {
                entries[i].width = (int)MeasureTextScaled(NULL, g_strBuffer);
            }
            int height = (int)GetHudTextHeight(NULL, g_strBuffer);
            entries[i].importance = importance;
            totalHeight += height;
            entries[i].eventIndex = i;
            entries[i].height = height;
        }
    }

    int viewHeight = g_hudHeight * 2 / 3;
    totalHeight += s_logBottomMargin;
    if (totalHeight <= viewHeight - 20) {
        s_logScroll = -s_logScrollStep;
    } else {
        s_logScroll = totalHeight - viewHeight;
        scroller = new FxScrollbar("LogScroller", "ScrollBarTile.tga", "ScrollBarThumb.nif", "ScrollBarUP.nif",
                                   "ScrollBarDOWN.nif", (float)(g_hudWidth * 15 / 16) * 1.6f,
                                   (float)(g_hudHeight / 2) * 1.6f, -10.0f,
                                   (float)(g_hudHeight * 2 / 3) * 1.6f, 16.0f, -1.0f, 0, true);
        FxWidgetManager* widgets = g_pPauseMenu->m_widgets;
        widgets->AddWidget(scroller);
        widgets->m_root->AttachChild(scroller, true);
        scroller->UpdateProperties();
        scroller->Update(0.0f);
        scroller->SetStepCount(totalHeight - g_hudHeight * 2 / 3);
        scroller->SetStep(totalHeight - g_hudHeight * 2 / 3);
    }

    int hit;
#ifdef PIRATES_MODERN
    DismissKeys dismiss;
    // The pad's legend, over the page's (menu/PauseMenu.cpp): the scrolling only when the log takes more than the
    // page.
    PadLegendScope legend(scroller != NULL ? "<DPADUP> <DPADDOWN> Scroll   <B> Resume"
                                           : "<B> Resume");
#endif
    do {
        if (g_bQuitting) {
            done = true;
        }
        g_clickRegionCount = 0;
        if (scroller != NULL) {
            bool moved = s_logScrolledByKey;
            if (g_zoomLevel > 0 || g_zoomLevel < 0) {
                s_logScroll += g_zoomLevel * s_logWheelStep;
                moved = true;
            }
            g_zoomLevel = 0;
            if (!moved) {
                // The scrollbar dragged: the page follows it a step at a time while close, at once when far.
                int step = scroller->GetStep();
                if (abs(step - s_logScroll) < s_logScrollStep && !scroller->m_thumb->m_pressed) {
                    int diff = scroller->GetStep() - s_logScroll;
                    if (diff > 0) {
                        s_logScroll += 1 * s_logScrollStep;
                    } else {
                        s_logScroll += ((diff >= 0) - 1) * s_logScrollStep;
                    }
                } else {
                    s_logScroll = scroller->GetStep();
                }
            }
            if (s_logScroll < 0) {
                s_logScroll = 0;
            } else if (s_logScroll > totalHeight - g_hudHeight * 2 / 3) {
                s_logScroll = totalHeight - g_hudHeight * 2 / 3;
            }
            s_logScrolledByKey = false;
            scroller->SetStep(s_logScroll);
        }
        DrawPauseMenuBackdrop(g_pPauseMenu, false);

        int iconCount = 0;
        for (int i = 0, y = 0; i < g_logEventCount; y += entries[i].height, ++i) {
            if (y < s_logScroll - 28 || !(y <= g_hudHeight * 2 / 3 + s_logScroll)) {
                continue;
            }
            DrawHudText(NULL, entries[i].text.m_chars, g_hudWidth / 4 - 24,
                        g_hudHeight / 8 - s_logScroll + y + 28, s_logTextSize, s_logTextColour, 1, -1, 0);
            bool fame = entries[i].importance != LI_News;
            int shown = 0;
            if (fame) {
#ifdef PIRATES_DC
                DrawSceneModelScaled(&g_dcFameIcon, g_hudWidth / 4 - 28 + entries[i].width,
#else
                DrawSceneModelScaled(&g_nationFlagIcons[s_logFameIcon], g_hudWidth / 4 - 28 + entries[i].width,
#endif
                                     g_hudHeight / 8 - s_logScroll + entries[i].height + y, 60.0f);
                short iconX = (short)(g_hudWidth / 4 + entries[i].width - 28);
                short iconY = (short)(g_hudHeight / 8 - s_logScroll + y + entries[i].height);
                icons[iconCount].y = iconY;
                AddClickRegion(iconCount + s_logFirstIconRegion, iconX + 12, iconY + 14, iconX + 26, iconY + 28);
                icons[iconCount].x = iconX + 16;
                icons[iconCount].kind = 0;
                ++iconCount;
            }
            shown = fame;
            const char* pleased = &g_eventLog[entries[i].eventIndex].pleased;
            int offset = fame << 4;
            LogScreenIcon* icon = &icons[iconCount];
            for (int nation = 0; nation < NAT_Pirate + 1; ++nation) {
                if (!(*pleased & (1 << nation))) {
                    continue;
                }
                int left = g_hudWidth / 4;
                icon->x = (short)((shown << 4) + entries[i].width - 15 + left);
                int top = g_hudHeight / 8;
                icon->y = (short)(entries[i].height - s_logScroll + y + 17 + top);
                short x0;
                short y0;
                if (*pleased < 0) {
                    DrawSceneModelScaled(&g_nationFlagIcons[nation], offset + left + entries[i].width - 16,
                                         entries[i].height - s_logScroll + y + 12 + top, 50.0f);
                    x0 = icon->x;
                    y0 = icon->y;
                    icon->kind = (short)(nation + s_logIconVeryPleased);
                    AddClickRegion(iconCount + s_logFirstIconRegion, x0, y0, x0 + 14, y0 + 14);
                } else {
                    DrawSceneModelScaled(&g_nationFlagIcons[nation], offset + left + entries[i].width - 16,
                                         entries[i].height - s_logScroll + y + 15 + top, 40.0f);
                    x0 = icon->x;
                    y0 = icon->y;
                    icon->kind = (short)(nation + s_logIconPleased);
                    AddClickRegion(iconCount + s_logFirstIconRegion, x0, y0, x0 + 10, y0 + 10);
                }
                icon->x = x0 + 2;
                icon->y = y0 - 16;
                ++shown;
                offset += 16;
                ++iconCount;
                ++icon;
            }
        }

        int textureWidth = DESIGN_WIDTH;
        int textureHeight = DESIGN_HEIGHT;
        NiTexture* texture = LoadInterfaceTexture("PediaAlpha2.dds", 0, 0, &textureWidth, &textureHeight);
        DrawHudQuad(texture, 0, 0, textureWidth, textureHeight, 0, 0, g_hudWidth, g_hudHeight, 0xffffffff, 0);
#ifdef PIRATES_MODERN
        // Widescreen: the 4:3 backdrop centred with black bars; vanilla's fills a 4:3 screen.
        PillarboxFrame();
#endif
        g_textFormatter.SetText("@PAUSEMENU", PMP_Log);
        g_hudTextSize = 100;
        DrawHudText(g_fonts[MENU_FONT_TITLE], g_strBuffer, g_hudWidth / 2, 12, g_hudTextSize, s_logTextColour,
                    HUD_ALIGN_CENTRED, -1, 0);

        // The relations: each pair of nations at war or with a treaty, their two flags and the war or treaty icon.
        int pair = 0;
#ifdef PIRATES_DC
        if (IsDcEnabled(DC_Venice)) {
            for (int nation1 = 0; nation1 < DC_LOG_NATIONS; ++nation1) {
                for (int nation2 = nation1 + 1; nation2 < DC_LOG_NATIONS && pair < DC_LOG_RELATIONS; ++nation2) {
                    int state = g_warPeace[nation1 * NATION_SLOTS + nation2];
                    if (state != WP_War && state != WP_PeaceTreaty) {
                        continue;
                    }
                    int x = DcLogPairX(pair);
                    int rowY = DcLogPairY(pair);
                    DrawSceneModelScaled(flags[state == WP_War][nation1], x, rowY, 27.5f);
                    DrawSceneModelScaled(flags[LOG_SCREEN_FLAG_WAR_RIGHT - (state != WP_War)][nation2],
                                         x + (g_hudWidth / 20 + 4) / 2, rowY, 27.5f);
                    if (state == WP_War) {
                        DrawSceneModelScaled(warIcon, x + 5, rowY + 19, 27.5f);
                    } else {
                        DrawSceneModelScaled(treatyIcon, x + 19, rowY + 14, 27.5f);
                    }
                    dcRelations[pair].nation1 = (char)nation1;
                    dcRelations[pair].state = (char)state;
                    dcRelations[pair].nation2 = (char)nation2;
                    AddClickRegion(DC_LOG_RELATION_REGION + pair, x, rowY, x + (g_hudWidth / 8 + 24) / 2,
                                   rowY + DcLogRowHeight() - 2);
                    ++pair;
                }
            }
        } else
#endif
        for (int nation1 = 0; nation1 < LOG_SCREEN_NATIONS; ++nation1) {
            for (int nation2 = nation1 + 1; nation2 < LOG_SCREEN_NATIONS; ++nation2) {
                int state = g_warPeace[nation1 * NATION_SLOTS + nation2];
                if (state != WP_War && state != WP_PeaceTreaty) {
                    continue;
                }
                int rowY = g_hudHeight / 8 * pair + g_hudHeight / 12;
                DrawSceneModelScaled(flags[state == WP_War][nation1], g_hudWidth / 64, rowY, 55.0f);
                DrawSceneModelScaled(flags[LOG_SCREEN_FLAG_WAR_RIGHT - (state != WP_War)][nation2],
                                     g_hudWidth / 64 + g_hudWidth / 20 + 4, rowY, 55.0f);
                if (state == WP_War) {
                    DrawSceneModelScaled(warIcon, g_hudWidth / 64 + 10, rowY + 38, 55.0f);
                } else {
                    DrawSceneModelScaled(treatyIcon, g_hudWidth / 64 + 38, rowY + 28, 55.0f);
                }
                relations[pair].nation1 = (char)nation1;
                relations[pair].state = (char)state;
                relations[pair].nation2 = (char)nation2;
                int rowHeight = g_hudHeight / 8;
                int regionY = pair * rowHeight + g_hudHeight / 12 + 12;
                AddClickRegion(pair, g_hudWidth / 64, regionY, g_hudWidth / 8 + g_hudWidth / 64 + 24,
                               regionY + rowHeight - 4);
                ++pair;
            }
        }
        g_textFormatter.SetText("International Relations");
        g_hudTextSize = 75;
        DrawHudText(g_fonts[MENU_FONT_HEADING], g_strBuffer, 16, g_hudHeight / 12 - 20, g_hudTextSize, s_logTextColour,
                    1, -1, 0);

        if (lastCursorX != g_cursorX || lastCursorY != g_cursorY) {
            lastCursorX = g_cursorX;
            lastCursorY = g_cursorY;
            hit = HitTestClickRegions(g_cursorX, g_cursorY);
            if (hit != hover && hit != -1) {
                QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            }
            hover = hit;
        }
        if (hit != -1) {
#ifdef PIRATES_DC
            if (hover >= DC_LOG_RELATION_REGION && hover < DC_LOG_RELATION_REGION + DC_LOG_RELATIONS) {
                const LogScreenRelation& relation = dcRelations[hover - DC_LOG_RELATION_REGION];
                g_textFormatter.SetText("@NATIONALITY and @NATIONALITY\n", relation.nation1, relation.nation2);
                g_textFormatter.AppendText(relation.state == WP_War ? "War" : "Treaty");
                WordWrap(24, 0);
                int x = DcLogPairX(hover - DC_LOG_RELATION_REGION) + 56;
                int y = DcLogPairY(hover - DC_LOG_RELATION_REGION) + 8;
                DrawHudText(NULL, g_strBuffer, x + 1, y + 1, s_logTooltipSize, s_logShadowColour, HUD_ALIGN_CENTRED, -1,
                            0);
                DrawHudText(NULL, g_strBuffer, x, y, s_logTooltipSize, s_logTextColour, HUD_ALIGN_CENTRED, -1, 0);
            } else
#endif
            if (hover >= 0 && hover <= LOG_SCREEN_RELATIONS - 1) {
                g_textFormatter.SetText("@NATIONALITY and @NATIONALITY\n", relations[hover].nation1,
                                  relations[hover].nation2);
                g_textFormatter.AppendText(relations[hover].state == WP_War ? "War" : "Treaty");
                WordWrap(24, 0);
                DrawHudText(NULL, g_strBuffer, g_hudWidth / 64 + 57,
                            g_hudHeight / 8 * hover + g_hudHeight / 12 + 25, s_logTooltipSize,
                            s_logShadowColour, HUD_ALIGN_CENTRED, -1, 0);
                DrawHudText(NULL, g_strBuffer, g_hudWidth / 64 + 56,
                            g_hudHeight / 8 * hover + g_hudHeight / 12 + 24, s_logTooltipSize,
                            s_logTextColour, HUD_ALIGN_CENTRED, -1, 0);
            } else {
                LogScreenIcon& icon = icons[hover - s_logFirstIconRegion];
                if (icon.y >= g_hudHeight / 8 &&
                    icon.y <= g_hudHeight * 2 / 3 + g_hudHeight / 8 - 24) {
                    if (hit != hover) {
                        QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
                    }
                    if (icon.kind == 0) {
                        g_textFormatter.SetText("Gained Fame");
                    } else if (icon.kind >= s_logIconPleased && icon.kind <= s_logIconPleased + NAT_Pirate) {
                        int nation = icon.kind - s_logIconPleased;
                        g_textFormatter.SetText(nation == NAT_Pirate ? "Pirates Happy" : "@NATIONALITY Happy", nation);
                    } else {
                        int nation = icon.kind - s_logIconVeryPleased;
                        g_textFormatter.SetText(nation == NAT_Pirate ? "Pirates Very Happy" : "@NATIONALITY Very Happy",
                                          nation);
                    }
                    DrawHudText(NULL, g_strBuffer, icon.x + 1, icon.y + 1, s_logTooltipSize, s_logShadowColour,
                                HUD_ALIGN_CENTRED, -1, 0);
                    DrawHudText(NULL, g_strBuffer, icon.x, icon.y, s_logTooltipSize, MENU_GOLD_COLOUR,
                                HUD_ALIGN_CENTRED, -1, 0);
                }
            }
        }

        int input = GetPauseMenuInput(g_pPauseMenu, false);
#ifdef PIRATES_MODERN
        // Enter (the message boxes' keys) leaves too; the original takes only Escape and the tabs.
        if (dismiss.Accepts(input)) {
            input = MI_Escape;
        }
#endif
        if (input == INPUT_KEY_VIRTUAL + VK_UP) {
            if (scroller != NULL) {
                s_logScroll -= s_logScrollStep;
                s_logScrolledByKey = true;
            }
        } else if (input == MI_PageChanged || input == MI_Escape) {
            break;
        } else if (input == INPUT_KEY_VIRTUAL + VK_DOWN && scroller != NULL) {
            s_logScroll += s_logScrollStep;
            s_logScrolledByKey = true;
        }
    } while (!done);

    s_logScroll = -1;
    if (scroller != NULL) {
        g_pPauseMenu->m_widgets->RemoveWidget(scroller);
        scroller->GetParent()->DetachChild(scroller);
        scroller = NULL;
    }
    g_zoomLevel = savedWheel;
}
