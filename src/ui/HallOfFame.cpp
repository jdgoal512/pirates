#include "ui/HallOfFame.h"
#include "dc/DcVenice.h"

#include <string.h>

#include <NiTArray.h>
#include <NiTexture.h>

#include "audio/AudioManager.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "core/String.h"
#include "core/TextFile.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/SaveGame.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/InterfaceTexture.h"
#include "render/SceneModel.h"
#include "render/Widescreen.h"
#include "ui/CareerScreen.h"
#include "ui/FFont.h"
#include "ui/MessageBox.h"
#ifdef PIRATES_MODERN
#include "ui/PadGlyphs.h"
#include "ui/PadLegend.h"
#include "ui/RegionFocus.h"
#endif

static const char* const s_championsFile = "champ.ion";

// As GetFamePoints counts them (ui/CareerScreen).
static const int s_championWealthStep = 1000;
static const int s_championWealthLastStep = 25000;
static const int s_championGoldPerEstate = 500;
static const int s_championAcresPerEstate = 50;
static const int s_championRomanceBeautyMask = 3;
static const int s_championMapPieces = 4;
static const int s_championFirstCornerBit = 8;  // MQF_MissingNWCorner's
static const int s_championMontalbanPoints = 10;

void ComputeChampionRecord(ChampionRecord* record)
{
    int fame = GetFamePoints();
    record->fame = fame;
    record->city = g_lastCityVisited;
    record->difficulty = g_difficulty;
    int estate = 0;
    for (int city = 0; city < MAJOR_CITIES; ++city) {
        estate += g_cities[city].playerEstate;
    }
    record->wealthPoints = 0;
    int needed = 0;
    for (int step = s_championWealthStep, points = 1; step < s_championWealthLastStep;
         step += s_championWealthStep, ++points) {
        needed += step;
        if (g_player.bankedGold + estate * s_championGoldPerEstate >= needed) {
            record->wealthPoints = points;
        }
    }
    record->rankPoints = 0;
    for (int nation = 0; nation < NAT_Pirate; ++nation) {
        if ((unsigned char)g_player.promotions[nation] != R_None) {
            record->rankPoints += (unsigned char)g_player.promotions[nation] - 1;
        }
    }
    record->piratesDefeated = 0;
    record->treasuresFound = 0;
    for (int pirate = 1; pirate < TOP_PIRATE_COUNT; ++pirate) {
        if (g_topPirates[pirate].goldPlundered == 0) {
            ++record->piratesDefeated;
        }
        if (g_topPirates[pirate].flags & TPF_PlayerGotTreasure) {
            ++record->treasuresFound;
        }
    }
    record->romancePoints = 0;
    record->romanceCity = -1;
    for (int city = 0; city < MAJOR_CITIES; ++city) {
        if (g_cities[city].romanceProgress != 0 && (g_cityStats[city].flags & CF_Invisible) == 0) {
            int score = g_cities[city].romanceProgress + (g_cities[city].daughterBeauty & s_championRomanceBeautyMask);
            if (score > record->romancePoints) {
                record->romancePoints = score;
                record->romanceCity = city;
            }
        }
    }
    record->questPoints = 0;
    record->questPoints = g_player.nRelativesFound * s_championMapPieces;
    record->questPoints += g_player.nLostCitiesFound * s_championMapPieces;
    for (int corner = s_championFirstCornerBit; corner < s_championFirstCornerBit + s_championMapPieces; ++corner) {
        if (g_mapQuests[MQ_LostRelative].xPosLo != 0 && g_mapQuests[MQ_LostRelative].flags >= 0 &&
            (g_mapQuests[MQ_LostRelative].flags & (1 << corner)) == 0) {
            ++record->questPoints;
        }
        if (g_mapQuests[MQ_LostCity].xPosLo != 0 && g_mapQuests[MQ_LostCity].flags >= 0 &&
            (g_mapQuests[MQ_LostCity].flags & (1 << corner)) == 0) {
            ++record->questPoints;
        }
        if (g_mapQuests[MQ_MontalbansHideout].xPosLo != 0 && g_mapQuests[MQ_MontalbansHideout].flags >= 0 &&
            (g_mapQuests[MQ_MontalbansHideout].flags & (1 << corner)) == 0) {
            record->questPoints += 2;
        }
    }
    if (g_gameFlags & GF_DefeatedMontalban) {
        record->questPoints += s_championMontalbanPoints;
    }
    // The profession: the n-th once the points times 1.5 reach 1 + 2 + ... + n.
    int remaining = fame * 3 / 2;
    record->retirementJob = RJ_Pickpocket;
    if (remaining > 0) {
        int job = 0;
        do {
            ++job;
            remaining -= job;
        } while (remaining > 0);
        record->retirementJob = job;
    }
    if (record->retirementJob > RETIREMENT_JOB_COUNT - 1) {
        record->retirementJob = RETIREMENT_JOB_COUNT - 1;
    }
}

void AddChampion(const ChampionRecord* record, const NameRecord* name)
{
    NameRecord names[CHAMPION_COUNT];
    for (int i = 0; i < CHAMPION_COUNT; ++i) {
        names[i].gender = 0;
        names[i].plural = 0;
    }
    ChampionRecord records[CHAMPION_COUNT];
    memset(records, 0, sizeof(records));
    int newest = 0;
    if (LoadChampions(s_championsFile, &newest, records, names, CHAMPION_COUNT)) {
        int place;
        for (place = 0; place < CHAMPION_COUNT; ++place) {
            if (record->fame >= records[place].fame) {
                break;
            }
        }
        if (place < CHAMPION_COUNT) {
            for (int i = CHAMPION_COUNT - 1; i > place; --i) {
                memmove(&records[i], &records[i - 1], sizeof(ChampionRecord));
                names[i].text = names[i - 1].text.m_chars;
                names[i].gender = names[i - 1].gender;
                names[i].plural = names[i - 1].plural;
            }
            memmove(&records[place], record, sizeof(ChampionRecord));
            names[place].text = name->text.m_chars;
            names[place].gender = name->gender;
            names[place].plural = name->plural;
            if (place >= 0) {
                SaveChampions(s_championsFile, place, records, names, CHAMPION_COUNT);
            }
        }
    }
}

void ClearChampions()
{
    NameRecord names[CHAMPION_COUNT];
    for (int i = 0; i < CHAMPION_COUNT; ++i) {
        names[i].gender = 0;
        names[i].plural = 0;
    }
    ChampionRecord records[CHAMPION_COUNT];
    memset(records, 0, sizeof(records));
    for (int i = 0; i < CHAMPION_COUNT; ++i) {
        names[i].text = "";
    }
    SaveChampions(s_championsFile, CHAMPION_COUNT, records, names, CHAMPION_COUNT);
}

// The hall's columns: the points (ChampionRecord's first six), the profession, then the name and difficulty on the
// left. They are its click regions too (HALL_HEADING_NAME for every name), with the exit and clear buttons.
enum {
    HALL_COLUMN_FAME = 0,
    HALL_COLUMN_WEALTH = 1,
    HALL_COLUMN_RANK = 2,
    HALL_COLUMN_PIRATES = 3,
    HALL_COLUMN_TREASURES = 4,
    HALL_COLUMN_ROMANCE = 5,
    HALL_COLUMN_CAREER = 6,
    HALL_COLUMN_COUNT = 7,
    HALL_HEADING_NAME = 7,
    HALL_HEADING_DIFFICULTY = 8,
    HALL_REGION_EXIT = 9,
    HALL_REGION_CLEAR = 10,
    HALL_HEADING_COUNT = 11,
};
static const unsigned int s_hallTextColour = 0xffffffff;
static const int s_hallButtonHighlight = 7;
static const int s_hallButtonZ = 10;

void ShowHallOfChampions()
{
    NameRecord names[CHAMPION_COUNT];
    for (int i = 0; i < CHAMPION_COUNT; ++i) {
        names[i].gender = 0;
        names[i].plural = 0;
    }
    ChampionRecord records[CHAMPION_COUNT];
    memset(records, 0, sizeof(records));
    if (g_bQuitting) {
        return;
    }
    int newest;
    LoadChampions(s_championsFile, &newest, records, names, CHAMPION_COUNT);
    bool done = false;
    int lastHover = -1;
    int exitAnimation = 0;
    int clearAnimation = 0;
    SceneModelPtr exitButton = new SceneModel("button_continueExit.kfm", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff,
                                              0, 0, 0, 0);
    SceneModelPtr clearButton = new SceneModel("button_abandon.kfm", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0,
                                               0, 0, 0);
    SceneModelPtr headings[HALL_HEADING_COUNT];
    headings[0] = new SceneModel("hall_score.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    headings[1] = new SceneModel("hall_gold.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    headings[2] = new SceneModel("hall_rank.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    headings[3] = new SceneModel("hall_pirates.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    headings[4] = new SceneModel("hall_treasures.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    headings[5] = new SceneModel("hall_romance.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    headings[HALL_HEADING_NAME] =
        new SceneModel("hall_name.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    headings[HALL_COLUMN_CAREER] =
        new SceneModel("hall_career.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    headings[HALL_HEADING_DIFFICULTY] =
        new SceneModel("hall_difficulty.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    for (int font = 0; font < 3; ++font) {
        LoadMenuFont(font);
    }
#ifdef PIRATES_MODERN
    DismissKeys dismiss;
    // The headings by the arrows and the pad: the focused one is named as the mouse's is. While the pad is the device
    // in use the Exit and Clear Entries buttons give way to the legend (they sit where it is drawn): B leaves, Y
    // clears (Clear Entries had no key).
    RegionFocus focus(0, HALL_REGION_EXIT);
    PadLegendScope legend(NULL);
#endif

    for (;;) {
        if (g_bQuitting) {
            done = true;
        }
        g_clickRegionCount = 0;
        int textureHeight = DESIGN_HEIGHT;
        int textureWidth = DESIGN_WIDTH;
        NiTexture* backdrop = LoadInterfaceTexture("pauseMenuBG.dds", 0, 0, &textureWidth, &textureHeight);
        DrawHudQuad(backdrop, 0, 0, textureWidth, textureHeight, 0, 0, g_hudWidth, g_hudHeight, 0xffffffff, 0);
#ifdef PIRATES_MODERN
        // Widescreen: the 4:3 backdrop centred with black bars; vanilla's fills a 4:3 screen.
        PillarboxFrame();
#endif
        g_textFormatter.SetText("The Hall Of Champions!");
        g_hudTextSize = 100;
        DrawHudText(g_fonts[MENU_FONT_TITLE], g_strBuffer, g_hudWidth / 2, 12, 100, s_hallTextColour, HUD_ALIGN_CENTRED, -1, 0);
        if (names[0].text.Length() == 0) {
            g_textFormatter.SetText("There are currently no champions.\nWill you be the first?");
            DrawHudText(g_fonts[MENU_FONT_TITLE], g_strBuffer, g_hudWidth / 2, g_hudHeight / 3, 68, s_hallTextColour,
                        HUD_ALIGN_CENTRED, -1, 0);
        } else {
            for (int column = 0; column < HALL_COLUMN_COUNT; ++column) {
                DrawHudModel(headings[column], column * g_hudWidth / 11 + g_hudWidth / 3, g_hudHeight / 4 - 30,
                          60.0f, 0.0f);
                int x = column * g_hudWidth / 11 - 24 + g_hudWidth / 3;
                int y = g_hudHeight / 4 - 46;
                AddClickRegion(column, x, y, x + 48, y + g_hudHeight * 3 / 4);
            }
            DrawHudModel(headings[HALL_HEADING_NAME], (g_hudWidth / 20 + g_hudWidth / 3) / 2 - 16,
                      g_hudHeight / 4 - 30, 60.0f, 0.0f);
            for (int place = 0; place < CHAMPION_COUNT; ++place) {
                if (names[place].text.Length() == 0) {
                    continue;
                }
                g_textFormatter.SetText("@NUM. @PCNAME", place + 1, names[place]);
                TruncateTextToWidth(g_hudWidth / 3 - 20, NULL);
                DrawHudText(NULL, g_strBuffer, g_hudWidth / 20, place * g_hudHeight / 15 + 3 + g_hudHeight / 4,
                            85, s_hallTextColour, HUD_ALIGN_LEFT, -1, 0);
                int x = g_hudWidth / 20;
                int y = g_hudHeight / 4 - 46;
                AddClickRegion(HALL_HEADING_NAME, x, y, x + g_hudWidth / 3 - 40, y + g_hudHeight * 3 / 4 + 8);
                g_textFormatter.SetText("(@DIFFICULTY)", records[place].difficulty);
                TruncateTextToWidth(g_hudWidth / 3 - 20, NULL);
                DrawHudText(NULL, g_strBuffer, g_hudWidth / 20,
                            place * g_hudHeight / 15 + 20 + g_hudHeight / 4, 68, s_hallTextColour,
                            HUD_ALIGN_LEFT, -1, 0);
                for (int column = 0; column < HALL_COLUMN_COUNT; ++column) {
                    switch (column) {
                    case HALL_COLUMN_FAME:
                        g_textFormatter.SetText("@NUM", records[place].fame);
                        break;
                    case HALL_COLUMN_WEALTH:
                        g_textFormatter.SetText("@NUM", records[place].wealthPoints);
                        break;
                    case HALL_COLUMN_RANK:
                        g_textFormatter.SetText("@NUM", records[place].rankPoints);
                        break;
                    case HALL_COLUMN_PIRATES:
                        g_textFormatter.SetText("@NUM", records[place].piratesDefeated);
                        break;
                    case HALL_COLUMN_TREASURES:
                        g_textFormatter.SetText("@NUM", records[place].treasuresFound);
                        break;
                    case HALL_COLUMN_ROMANCE:
                        g_textFormatter.SetText("@NUM", records[place].romancePoints);
                        break;
                    case HALL_COLUMN_CAREER:
                        g_textFormatter.SetText("@QUAYLE", records[place].retirementJob);
                        TruncateTextToWidth(g_hudWidth / 6, NULL);
                        break;
                    case HALL_HEADING_DIFFICULTY:
                        g_textFormatter.SetText("@DIFFICULTY", records[place].difficulty);
                        break;
                    }
                    DrawHudText(NULL, g_strBuffer, column * g_hudWidth / 11 + g_hudWidth / 3,
                                place * g_hudHeight / 15 + 6 + g_hudHeight / 4, 68, s_hallTextColour,
                                HUD_ALIGN_CENTRED, -1, 0);
                }
            }
#ifdef PIRATES_MODERN
            if (!ShowPadPrompts()) {
#endif
            DrawInterfaceModelAt(s_hallButtonZ, g_hudWidth - 88, g_hudHeight - 25, clearButton, 0, 0, 0, 80,
                         clearAnimation, g_currentScaledInputLogTimeMs);
            AddClickRegion(HALL_REGION_CLEAR, g_hudWidth - 100, g_hudHeight - 36, g_hudWidth - 62,
                           g_hudHeight - 8);
#ifdef PIRATES_MODERN
            }
#endif
        }
#ifdef PIRATES_MODERN
        if (!ShowPadPrompts()) {
#endif
        DrawInterfaceModelAt(s_hallButtonZ, g_hudWidth - 40, g_hudHeight - 28, exitButton, 0, 0, 0, 60, exitAnimation,
                     g_currentScaledInputLogTimeMs);
        AddClickRegion(HALL_REGION_EXIT, g_hudWidth - 56, g_hudHeight - 36, g_hudWidth - 18,
                       g_hudHeight - 8);
#ifdef PIRATES_MODERN
        }
#endif

        // What the cursor is over, named in the highlight colour (the headings' two-line names on one line).
        exitAnimation = 0;
        clearAnimation = 0;
#ifdef PIRATES_MODERN
        int hover = focus.Hover();
#else
        int hover = HitTestClickRegions(g_cursorX, g_cursorY);
#endif
        if (hover != -1) {
            if (hover != lastHover) {
                QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
                lastHover = hover;
            }
            hover = lastHover;
            switch (hover) {
            case HALL_COLUMN_FAME:
                g_textFormatter.SetText("Total\nScore");
                break;
            case HALL_COLUMN_WEALTH:
                g_textFormatter.SetText("Gold\nPlundered");
                break;
            case HALL_COLUMN_RANK:
                g_textFormatter.SetText("Rank\nGained");
                break;
            case HALL_COLUMN_PIRATES:
                g_textFormatter.SetText("Pirates\nRetired");
                break;
            case HALL_COLUMN_TREASURES:
                g_textFormatter.SetText("Treasures\nFound");
                break;
            case HALL_COLUMN_ROMANCE:
                g_textFormatter.SetText("Romances\nAcquired");
                break;
            case HALL_COLUMN_CAREER:
                g_textFormatter.SetText("Career\nEntered");
                break;
            case HALL_HEADING_NAME:
                g_textFormatter.SetText("Name &\nDifficulty");
                break;
            case HALL_HEADING_DIFFICULTY:
                g_textFormatter.SetText("Difficulty");
                break;
            case HALL_REGION_EXIT:
                g_textFormatter.SetText("Exit");
                break;
            case HALL_REGION_CLEAR:
                g_textFormatter.SetText("Clear Entries");
                break;
            }
            String label = g_strBuffer;
            for (char* c = label.m_chars; c < label.m_chars + label.Length(); ++c) {
                if (*c == '\n') {
                    *c = ' ';
                }
            }
            if (hover >= 0 && hover < HALL_COLUMN_COUNT) {
                DrawHudText(NULL, label.m_chars, g_hudWidth * hover / 11 + g_hudWidth / 3,
                            g_hudHeight / 4 - 9, 55, MENU_GOLD_COLOUR, HUD_ALIGN_CENTRED, -1, 0);
            } else if (hover == HALL_HEADING_NAME) {
                DrawHudText(NULL, label.m_chars, (g_hudWidth / 20 + g_hudWidth / 3) / 2 - 16,
                            g_hudHeight / 4 - 9, 55, MENU_GOLD_COLOUR, HUD_ALIGN_CENTRED, -1, 0);
            } else if (hover == HALL_REGION_EXIT) {
                DrawHudText(NULL, g_strBuffer, g_hudWidth - 34, g_hudHeight - 48, 68, s_hallTextColour,
                            HUD_ALIGN_CENTRED, -1, 0);
                exitAnimation = s_hallButtonHighlight;
            } else if (hover == HALL_REGION_CLEAR) {
                DrawHudText(NULL, g_strBuffer, g_hudWidth - 82, g_hudHeight - 48, 68, s_hallTextColour,
                            HUD_ALIGN_CENTRED, -1, 0);
                clearAnimation = s_hallButtonHighlight;
            }
        }

#ifdef PIRATES_MODERN
        // The headings only name themselves.
        legend.Set(names[0].text.Length() != 0 ? "<Y> Clear Entries   <B> Back" : "<B> Back");
#endif
        RenderFrame(0, 0.0f, NULL);
        int input = GetInput("Menu");
#ifdef PIRATES_MODERN
        input = focus.Filter(input);
        if (input == INPUT_KEY_GAMEPAD + GPAD_Y && names[0].text.Length() != 0) {
            input = INPUT_KEY_REGION + HALL_REGION_CLEAR;
        }
        // Enter (the message boxes' keys) leaves too; the original takes only Escape and Exit.
        if (dismiss.Accepts(input)) {
            input = MI_Escape;
        }
#endif
        if (input == MI_Escape || input == INPUT_KEY_REGION + HALL_REGION_EXIT) {
            QueuePlayOrResume2D(&g_menuSelectSound, S2D_Generic_IFButtonClick, -1, -1, -1, -1.0f, -1);
            break;
        }
        if (input == INPUT_KEY_REGION + HALL_REGION_CLEAR) {
            PlayMenuSound(MNS_ButtonClick);
            g_textFormatter.SetText("This will clear all Hall Of Champions entries. Are you sure?\n Yes\n No\n");
            g_hudTextSize = 150;
            WordWrap(48, 0);
            g_clickRegionCount = 0;
            if (ShowMessageBox(g_hudWidth / 4, g_hudHeight / 4 + 1, "pauseMenuBG.dds", 0,
                               MESSAGE_BOX_NO_TIMEOUT, NULL, NULL, -1, false, false) == 0) {
                for (int i = 0; i < CHAMPION_COUNT; ++i) {
                    names[i].text = "";
                }
                ClearChampions();
            }
        }
        if (done) {
            break;
        }
    }
    g_clickRegionCount = 0;
    FreeMenuFonts();
}

// The credits file's lines are "|size;font;red;green;blue|text": the part between the bars is cut off the line and
// read from the front, as far as it goes (size in percent of the text size; a font of the menu's, or
// "signupfont_48pt" loaded for the credits); a line without it is drawn in the default font, size and colour.
static const int s_creditsDefaultSize = 67;
static const unsigned int s_creditsDefaultColour = 0xffffffff;
static const int s_creditsScreenId = SCREEN_DRAW_WORLD_TEXT | SCREEN_DRAW_SCREEN_POLYS | SCREEN_DRAW_INTERFACE;
static const int s_creditsScrollStepMs = 15;  // the text rises one interface unit per step

static inline int ParseCreditsNumber(const String& text)
{
    return text.ParseInt(10);
}

void ShowCredits()
{
    WaitCursor waitCursor;
    String path;
    String format;
    NiTArray<String> lines;
    NiTexturePtr backdrop;
    SceneModelPtr frame;
    SceneModelPtr picture;
    QueueStopAllMusic(0.0f);
    g_audioManager.PlayMusic(true, S2D_Town_Sneak_Level2_Music, 100, 0, 0, true, 1.0f, false, NULL, -1);
    int textureWidth = 1024;
    int textureHeight = 1024;
    backdrop = LoadInterfaceTexture("pauseMenuBG.dds", 0, 0, &textureWidth, &textureHeight);
    frame = new SceneModel("PediaAlpha2.dds", 0, g_spInterfaceRoot, 0, 0, g_interfaceWidth, g_interfaceHeight, 0xffffffff,
                           0, 0, DESIGN_WIDTH, DESIGN_HEIGHT);
    picture = new SceneModel("meow.tga", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    path = "Credits" + g_textFormatter.GetLanguageCode() + ".txt";
    ReadTextAssetLines(&lines, path.m_chars, true);

    bool menuFontsLoaded = false;
    FFont* signupFont = NULL;
    FFont** fonts = new FFont*[lines.GetSize()];
    unsigned int* colours = new unsigned int[lines.GetSize()];
    int* sizes = new int[lines.GetSize()];
    int totalHeight = 0;
    for (unsigned int i = 0; i < lines.GetSize(); ++i) {
        String& line = lines.GetBase()[i];
        int pos = 0;
        format = line.Between(&pos, '|', '|');
        fonts[i] = NULL;
        sizes[i] = s_creditsDefaultSize;
        colours[i] = s_creditsDefaultColour;
        if (format.Length() != 0) {
            line.Delete(0, pos);
            int semicolon = format.Find(';');
            pos = semicolon;
            int sizeLength;
            if (semicolon >= 0) {
                pos = semicolon + 1;
                sizeLength = semicolon;
            } else {
                sizeLength = format.Length();
            }
            sizes[i] = ParseCreditsNumber(format.Mid(0, sizeLength));
            if (pos >= 0) {
                String fontName = format.Tokenize(&pos, ';');
                if (_stricmp(fontName.m_chars, "capt kidd 30pt") == 0) {
                    if (!menuFontsLoaded) {
                        LoadMenuFonts();
                        menuFontsLoaded = true;
                    }
                    fonts[i] = g_fonts[MENU_FONT_HEADING];
                } else if (_stricmp(fontName.m_chars, "capt kidd 48pt") == 0) {
                    if (!menuFontsLoaded) {
                        LoadMenuFonts();
                        menuFontsLoaded = true;
                    }
                    fonts[i] = g_fonts[MENU_FONT_TITLE];
                } else if (_stricmp(fontName.m_chars, "piratesHand") == 0) {
                    if (!menuFontsLoaded) {
                        LoadMenuFonts();
                        menuFontsLoaded = true;
                    }
                    fonts[i] = g_fonts[MENU_FONT_HANDWRITING];
                } else if (_stricmp(fontName.m_chars, "signupfont_48pt") == 0) {
                    if (signupFont == NULL) {
                        signupFont = new FFont;
                        signupFont->Load(fontName.m_chars);
                        signupFont->CreateGeometryGroup();
                    }
                    fonts[i] = signupFont;
                }
                if (pos >= 0) {
                    int red = ParseCreditsNumber(format.Tokenize(&pos, ';'));
                    int green = ParseCreditsNumber(format.Tokenize(&pos, ';'));
                    int blue = ParseCreditsNumber(format.Tokenize(&pos, ';'));
                    colours[i] = ((0xffffff00u | red) << 8 | green) << 8 | blue;
                }
            }
        }
        g_hudTextSize = sizes[i];
        totalHeight += (int)GetHudTextHeight(fonts[i], line.m_chars);
    }

    PushScreenState(s_creditsScreenId);
    int scrollY = g_hudHeight - g_hudHeight / 8;
    int lastStepMs = 0;
    waitCursor.Restore();
    FlushInput();
#ifdef PIRATES_MODERN
    // Any button ends the credits, as any key does.
    PadLegendScope legend("<B> Back");
#endif
    // Until a key or a click, or the picture after the last line has risen to the top.
    while (!g_bQuitting && GetRawInput(NULL) == 0 &&
           scrollY > g_hudHeight / 8 - picture->m_height / 2 - totalHeight) {
        DrawHudQuad(backdrop, 0, 0, DESIGN_WIDTH, DESIGN_HEIGHT, 0, 0, g_hudWidth, g_hudHeight, 0xffffffff, HQF_BACKDROP);
#ifdef PIRATES_MODERN
        // Widescreen: the 4:3 backdrop centred with black bars; vanilla's fills a 4:3 screen.
        PillarboxFrame();
#endif
        g_screenId |= SCREEN_DRAW_BACKDROP;
        int y = scrollY;
        for (unsigned int i = 0; i < lines.GetSize(); ++i) {
            if (y >= g_hudHeight - g_hudHeight / 8) {
                break;
            }
            const char* text = lines.GetBase()[i].m_chars;
            if (y >= 0) {
                DrawHudText(fonts[i], text, g_hudWidth / 2, y, sizes[i], colours[i], HUD_ALIGN_CENTRED, -1, 0);
            }
            g_hudTextSize = sizes[i];
            y += (int)GetHudTextHeight(fonts[i], text);
        }
        int top = g_hudHeight / 8;
        if (y >= top - picture->m_height && y < g_hudHeight - top) {
            DrawHudModel(picture, (int)(picture->m_width * 0.25f + g_hudWidth / 4),
                      (int)(picture->m_height * 0.25f + y), 50.0f, 0.0f);
        }
#ifdef PIRATES_MODERN
        // A unit every 16 ms (the shortest wait the test lets through), the time past it kept for the next. The
        // original stepped at most once a frame and dropped what was past the 15 ms, so the speed went with the frame
        // rate: a unit a frame at 60 Hz, every third frame (48 a second) at 144, 30 a second at 30 fps. A frame of
        // more than 100 ms late (the first, a hitch) takes one step and starts the count again.
        unsigned int creditsNowMs = (unsigned int)GetElapsedTimeMs();  // whole ms: steps of 16
        if ((int)(creditsNowMs - lastStepMs) > s_creditsScrollStepMs) {
            if (creditsNowMs - (unsigned int)lastStepMs > 100u + s_creditsScrollStepMs) {
                --scrollY;
                lastStepMs = (int)creditsNowMs;
            } else {
                while ((int)(creditsNowMs - lastStepMs) > s_creditsScrollStepMs) {
                    --scrollY;
                    lastStepMs += s_creditsScrollStepMs + 1;
                }
            }
        }
#else
        if ((int)(GetElapsedTimeMs() - lastStepMs) > s_creditsScrollStepMs) {
            --scrollY;
            lastStepMs = GetElapsedTimeMs();
        }
#endif
        if (frame != NULL) {
            DrawHudModel(frame, (int)(frame->m_width * 0.5f), (int)(frame->m_height * 0.5f), 100.0f, 0.0f);
        }
        RenderFrame(0, 0.0f, NULL);
    }

    waitCursor.Show();
    if (menuFontsLoaded) {
        FreeMenuFonts();
    }
    delete signupFont;
    delete[] fonts;
    delete[] colours;
    delete[] sizes;
    QueueStopAllMusic(0.0f);
    PopScreenState();
}

String GetRetirementPortraitPath(int job)
{
    switch (job) {
    case RJ_Pauper:
        return "retired_PC_pauper.dds";
    case RJ_Clerk:
        return "retired_PC_clerk.dds";
    case RJ_Fisherman:
        return "retired_PC_fisherman.dds";
    case RJ_Mortician:
        return "retired_PC_mortician.dds";
    case RJ_Bartender:
        return "retired_PC_bartender.dds";
    case RJ_Constable:
        return "retired_PC_constable.dds";
    case RJ_Butler:
        return "retired_PC_butler.dds";
    case RJ_Farmer:
        return "retired_PC_farmer.dds";
    case RJ_Parson:
        return "retired_PC_parson.dds";
    case RJ_Merchant:
        return "retired_PC_merchant.dds";
    case RJ_Innkeeper:
        return "retired_PC_innkeeper.dds";
    case RJ_Shipwright:
        return "retired_PC_shipwright.dds";
    case RJ_FencingMaster:
        return "retired_PC_fencing_master.dds";
    case RJ_Magistrate:
        return "retired_PC_magistrate.dds";
    case RJ_Surgeon:
        return "retired_PC_surgeon.dds";
    case RJ_Mayor:
        return "retired_PC_mayor.dds";
    case RJ_Bishop:
        return "retired_PC_bishop.dds";
    case RJ_Governor:
        return "retired_PC_governor.dds";
    default:
        return "retired_PC_pickpocket.dds";
    }
}

SceneModel* CreateRankModel(int rank)
{
    switch (rank) {
    case R_Captain:
        return new SceneModel(g_spInterfaceRoot, "captain_icon.dds", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
    case R_Major:
        return new SceneModel(g_spInterfaceRoot, "major_icon.dds", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
    case R_Colonel:
        return new SceneModel(g_spInterfaceRoot, "colonel_icon.dds", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
    case R_Admiral:
        return new SceneModel(g_spInterfaceRoot, "admiral_icon.dds", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
    case R_Baron:
        return new SceneModel(g_spInterfaceRoot, "baron_icon.dds", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
    case R_Count:
        return new SceneModel(g_spInterfaceRoot, "count_icon.dds", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
    case R_Marquis:
        return new SceneModel(g_spInterfaceRoot, "marquis_rank_icon.dds", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
    case R_Duke:
        return new SceneModel(g_spInterfaceRoot, "duke_icon.dds", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
    default:
        return new SceneModel("transparent.tga", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    }
}

void FormatRetirementText(ChampionRecord record)
{
    g_textFormatter.SetText("You retire at the age of @NUM in @HEALTH health. ", g_elapsedYears + 18, GetAgeLevel());
    g_textFormatter.AppendText("You take up residence in the city of @CITYNAME with the profession of @QUAYLE. ",
                         g_cityNames[record.city], record.retirementJob);
    if (g_marriageCityIndex != -1) {
        g_textFormatter.AppendText("You are joined by your wife, the @BEAUTY daughter of the Governor of @CITYNAME. ",
                             g_cities[g_marriageCityIndex].daughterBeauty & s_championRomanceBeautyMask,
                             g_cityNames[g_marriageCityIndex]);
    } else if (record.romanceCity != -1) {
        g_textFormatter.AppendText(
            "Though a bachelor, you retain fond memories of the @BEAUTY daughter of the Governor of @CITYNAME. ",
            g_cities[record.romanceCity].daughterBeauty & s_championRomanceBeautyMask, g_cityNames[record.romanceCity]);
    }
    strcat(g_strBuffer, "\n\n");

    // The highest rank with any nation, the first nation to give it.
    int nation = -1;
    unsigned int rank = R_LetterOfMarque;
    for (int other = 0; other < NAT_Pirate; ++other) {
        if ((unsigned char)g_player.promotions[other] > rank) {
            nation = other;
            rank = (unsigned char)g_player.promotions[other];
        }
    }
    if (nation != -1) {
        const char* text;
        if (rank < R_Colonel) {
            text = "Your promotion to @NATIONALITY @RANK gains you little respect. ";
        } else if (rank < R_Baron) {
            text = "Your rank of @NATIONALITY @RANK gains you some small influence. ";
        } else {
            text = "Your title of @NATIONALITY @RANK makes you an influential citizen. ";
        }
        g_textFormatter.AppendText(text, nation, rank);
    }

    int estate = 0;
    for (int city = 0; city < MAJOR_CITIES; ++city) {
        estate += g_cities[city].playerEstate;
    }
    const char* wealth;
    if (g_player.bankedGold < 5000) {
        wealth = "Your accumulated wealth of @NUM gold pieces and @NUM acres of land provide you just the bare "
                 "necessities in a small room near the docks. ";
    } else if (g_player.bankedGold < 10000) {
        wealth = "Your accumulated wealth of @NUM gold pieces and @NUM acres of land provide you some modest luxuries "
                 "and a pleasant house near the edge of town. ";
    } else {
        wealth = "Your accumulated wealth of @NUM gold pieces and @NUM acres of land provide you an extravagant "
                 "lifestyle in a mansion near the town center. ";
    }
    g_textFormatter.AppendText(wealth, g_player.bankedGold, estate * s_championAcresPerEstate);
    strcat(g_strBuffer, "\n\n");

    if (g_gameFlags & GF_DefeatedMontalban) {
        g_textFormatter.AppendText("Vanquishing the evil Marquis de la Montalban remains the highlight of your career. ");
    } else {
        g_textFormatter.AppendText(
            "Sadly, the evil Marquis de la Montalban remains at large - a threat to good people everywhere. ");
    }
    if (g_player.nRelativesFound == 0) {
        g_textFormatter.AppendText("Unfortunately, you were unable to rescue any members of your family. This omission "
                             "haunts you throughout your remaining years. ");
    } else if (g_player.nRelativesFound == 4) {
        g_textFormatter.AppendText("Happily, you were able to rescue all of your missing family members. Joyous family "
                             "gatherings highlight your remaining years. ");
    } else {
        g_textFormatter.AppendText("You were able to rescue @NUM of your missing family members. Joy is tempered with "
                             "sadness as you live out your remaining years. ",
                             g_player.nRelativesFound);
    }
    strcat(g_strBuffer, "\n\n");

    short ordinal = g_topPirates[0].ordinal;
    if (ordinal < 3) {
        g_textFormatter.AppendText(
            "Your bold exploits make you the @ORDINAL most notorious pirate on the entire Spanish Main. ", ordinal);
        g_textFormatter.AppendText(
            "The legend of your dazzling victories and incredible adventures grows with each passing year. ");
    } else if (ordinal < 5) {
        g_textFormatter.AppendText("Your adventure-filled travels make you the @ORDINAL most notorious pirate on the entire "
                             "Spanish Main. ",
                             ordinal);
        g_textFormatter.AppendText(
            "The tale of your brave exploits and bloody battles is handed down from generation to generation. ");
    } else if (ordinal < 7) {
        g_textFormatter.AppendText(
            "Your hard-won victories make you the @ORDINAL most notorious pirate on the entire Spanish Main. ", ordinal);
        g_textFormatter.AppendText(
            "The story of your dramatic encounters and far-ranging travels is told around the fireside. ");
    } else {
        g_textFormatter.AppendText("Your limited success makes you merely the @ORDINAL most notorious pirate on the entire "
                             "Spanish Main. ",
                             ordinal);
        g_textFormatter.AppendText("Your exploits are rather quickly forgotten. ");
    }
    strcat(g_strBuffer, "\n");
}

String GetDaughterIconPath(int city)
{
    const char* looks[3];
    looks[0] = "plain";
    looks[1] = "attr";
    looks[2] = "beau";
    String path;
    path.Format("daug_%s_%c%1d_icon.dds", looks[g_cities[city].daughterBeauty],
                DcNationLetter("sefdv", g_cityStats[city].nation == 7 ? 4 : g_cityStats[city].nation), (city & 1) + 1);
    return path;
}
