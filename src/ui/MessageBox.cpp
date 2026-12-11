#include "ui/MessageBox.h"
#include "dc/DcVillains.h"

#include <stdlib.h>
#include <string.h>

#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/GameGlobals.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#ifdef PIRATES_MODERN
#include "platform/Gamepad.h"
#endif
#include "platform/WinMain.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/HudPanel.h"
#include "render/InterfaceTexture.h"
#include "render/SceneModelSetup.h"
#include "render/Sky.h"
#include "render/Widescreen.h"
#include "sailing/WorldLocations.h"
#include "ui/FFont.h"
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
#include "platform/SdlHost.h"
#endif
#ifdef PIRATES_MODERN
#include "ui/PadGlyphs.h"
#include "ui/PadLegend.h"
#endif
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif

// Lines of a box's text.
static const int s_messageBoxMaxLines = 64;
// The box's text shrinks in these steps until it fits the screen, to no less than the floor; it is drawn at no less
// than the minimum.
static const int s_messageBoxSizeStep = 10;
static const int s_messageBoxSizeFloor = 30;
static const int s_messageBoxMinTextSize = 40;
static const int s_messageBoxMinRows = 4;
static const int s_messageBoxMargin = 16;    // the frame around the text
static const int s_messageBoxPadding = 37;   // added to the text's width and height for the box
static const int s_optionIndent = 16;
static const int s_firstOptionGap = 5;       // above the options when text comes before them
static const unsigned int s_copyrightColour = 0xffffff80;
static const int s_copyrightTextSize = 50;
// The main menu's notice and version, raised over the pad's legend bar while it shows (HUD units).
static const int s_copyrightLegendLift = 22;
static const int s_copyrightWrapWidth = 900;
// The Continue button's animation while the cursor is over it.
static const int s_continueHoverAnimation = 7;
static const int s_continueButtonHalfWidth = 20;
static const int s_continueButtonHalfHeight = 12;
static const int s_continueTipTextSize = 70;

#define MESSAGE_BOX_COPYRIGHT_NOTICE                                                                                   \
    "\xa9 2005 Take-Two Interactive Software and its subsidiaries. All rights reserved. 2K Games, the 2K Games logo, "  \
    "and Take-Two Interactive Software are all trademarks and/or registered trademarks of Take-Two Interactive "       \
    "Software, Inc.\n\xa9 2005 Firaxis Games, Inc. All rights reserved. Firaxis Games and Sid Meier's Pirates! are "   \
    "registered trademarks of Firaxis Games, Inc. The ratings icon is a trademark of the Entertainment Software "      \
    "Association. All other marks and trademarks are the property of their respective owners."

SceneModelPtr CreateSpecialItemModel(int item)
{
    char path[128];
    switch (item) {
    case IT_Swords:
        strcpy(path, "balanced_sword.nif");
        break;
    case IT_Pistols:
        strcpy(path, "one_shot_pistol.nif");
        break;
    case IT_Armor:
        strcpy(path, "leather_vest.nif");
        break;
    case IT_FencingShirt:
        strcpy(path, "fencingshirt_puffy.nif");
        break;
    case IT_Telescope:
        strcpy(path, "quality_spyglass.nif");
        break;
    case IT_Rutter:
        strcpy(path, "dutch_rutter.nif");
        break;
    case IT_Barometer:
        strcpy(path, "weather_glass.nif");
        break;
    case IT_Instrument:
        strcpy(path, "3_string_fiddle.nif");
        break;
    case IT_Disguise:
        strcpy(path, "false_mustache.nif");
        break;
    case IT_Medicine:
        strcpy(path, "medicinal_herbs.nif");
        break;
    case IT_IndianArtifact:
        strcpy(path, "shrunken_head.nif");
        break;
    case IT_JesuitArtifact:
        strcpy(path, "golden_cross.nif");
        break;
    case IT_Jewelry:
        strcpy(path, "ruby_ring.nif");
        break;
    case IT_DancingShoes:
        strcpy(path, "calfskin_boots.nif");
        break;
    case IT_StylishHat:
        strcpy(path, "french_chapeau.nif");
        break;
    case IT_Lockpicks:
        strcpy(path, "lock_picking_kit.nif");
        break;
    case IT_ShipSignal:
        strcpy(path, "signaling_mirror.nif");
        break;
    case IT_Swords + SPECIAL_ITEM_COUNT:
        strcpy(path, "perfectly_balanced_rapier.nif");
        break;
    case IT_Pistols + SPECIAL_ITEM_COUNT:
        strcpy(path, "brace_pistols.nif");
        break;
    case IT_Armor + SPECIAL_ITEM_COUNT:
        strcpy(path, "metal_curaiss.nif");
        break;
    case IT_FencingShirt + SPECIAL_ITEM_COUNT:
        strcpy(path, "silk_fencing_shirt.nif");
        break;
    case IT_Telescope + SPECIAL_ITEM_COUNT:
        strcpy(path, "fine_telescope.nif");
        break;
    case IT_Rutter + SPECIAL_ITEM_COUNT:
        strcpy(path, "spanish_rutter.nif");
        break;
    case IT_Barometer + SPECIAL_ITEM_COUNT:
        strcpy(path, "percision_barometer.nif");
        break;
    case IT_Instrument + SPECIAL_ITEM_COUNT:
        strcpy(path, "concertina.nif");
        break;
    case IT_Disguise + SPECIAL_ITEM_COUNT:
        strcpy(path, "theatrical_disguise.nif");
        break;
    case IT_Medicine + SPECIAL_ITEM_COUNT:
        strcpy(path, "incan_mystic_salve.nif");
        break;
    case IT_IndianArtifact + SPECIAL_ITEM_COUNT:
        strcpy(path, "shaman_stick.nif");
        break;
    case IT_JesuitArtifact + SPECIAL_ITEM_COUNT:
        strcpy(path, "sacred_relic.nif");
        break;
    case IT_Jewelry + SPECIAL_ITEM_COUNT:
        strcpy(path, "diamond_necklace.nif");
        break;
    case IT_DancingShoes + SPECIAL_ITEM_COUNT:
        strcpy(path, "dancing_slippers.nif");
        break;
    case IT_StylishHat + SPECIAL_ITEM_COUNT:
        strcpy(path, "ostrich_feather_hat.nif");
        break;
    case IT_Lockpicks + SPECIAL_ITEM_COUNT:
        strcpy(path, "skeleton_key.nif");
        break;
    case IT_ShipSignal + SPECIAL_ITEM_COUNT:
        strcpy(path, "signal_flare.nif");
        break;
    }
    return new SceneModel(path, 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
}

SceneModelPtr CreatePortraitModel(int portrait)
{
    char path[128];
    switch (portrait) {
    case PORTRAIT_TOP_PIRATE + V_HenryMorgan:
        strcpy(path, "Morgan_128.dds");
        break;
    case PORTRAIT_TOP_PIRATE + V_Blackbeard:
        strcpy(path, "Blackbeard_128.dds");
        break;
    case PORTRAIT_TOP_PIRATE + V_CaptainKidd:
        strcpy(path, "Kidd_128.dds");
        break;
    case PORTRAIT_TOP_PIRATE + V_JeanLafitte:
        strcpy(path, "LaFitte_128.dds");
        break;
    case PORTRAIT_TOP_PIRATE + V_StedeBonnet:
        strcpy(path, "Bonnet_128.dds");
        break;
    case PORTRAIT_TOP_PIRATE + V_LOlonnais:
        strcpy(path, "LOllonais_128.dds");
        break;
    case PORTRAIT_TOP_PIRATE + V_RocBrasiliano:
        strcpy(path, "brasilliano_128.dds");
        break;
    case PORTRAIT_TOP_PIRATE + V_BartRoberts:
        strcpy(path, "Roberts_128.dds");
        break;
    case PORTRAIT_TOP_PIRATE + V_JackRackham:
        strcpy(path, "Rackam_128.dds");
        break;
    case PORTRAIT_RELATIVE:
        strcpy(path, "Sister_128.dds");
        break;
    case PORTRAIT_RELATIVE + 1:
        strcpy(path, "Uncle_128.dds");
        break;
    case PORTRAIT_RELATIVE + 2:
        strcpy(path, "Aunt_128.dds");
        break;
    case PORTRAIT_RELATIVE + 3:
        strcpy(path, "Father_128.dds");
        break;
    case PORTRAIT_CRIMINAL:
        strcpy(path, "Degenerate_128.dds");
        break;
    case PORTRAIT_CRIMINAL + V_Farthingsworth - V_Chatterly:
        strcpy(path, "Embezzler_128.dds");
        break;
    case PORTRAIT_CRIMINAL + V_Connery - V_Chatterly:
        strcpy(path, "spy_128.dds");
        break;
    case PORTRAIT_CRIMINAL + V_Shawshank - V_Chatterly:
        strcpy(path, "extortionist_128.dds");
        break;
    case PORTRAIT_CRIMINAL + V_Faulkes - V_Chatterly:
        strcpy(path, "Traitor_128.dds");
        break;
    case PORTRAIT_EVIL_SPANIARD:
        strcpy(path, "evilForeigner04_128.dds");
        break;
    case PORTRAIT_EVIL_SPANIARD + V_Raymondo - V_Mendoza:
        strcpy(path, "evilForeigner03_128.dds");
        break;
    case PORTRAIT_EVIL_SPANIARD + V_Montalban - V_Mendoza:
        strcpy(path, "Marquis_128.dds");
        break;
    case PORTRAIT_SPECIALIST:
        strcpy(path, "carpenter_128.dds");
        break;
    case PORTRAIT_SPECIALIST + 1:
        strcpy(path, "sailmaker_128.dds");
        break;
    case PORTRAIT_SPECIALIST + 2:
        strcpy(path, "cooper_128.dds");
        break;
    case PORTRAIT_SPECIALIST + 3:
        strcpy(path, "gunner_128.dds");
        break;
    case PORTRAIT_SPECIALIST + 4:
        strcpy(path, "surgeon_128.dds");
        break;
    case PORTRAIT_SPECIALIST + 5:
        strcpy(path, "navigator_128.dds");
        break;
    case PORTRAIT_SPECIALIST + 6:
        strcpy(path, "quartermaster_128.dds");
        break;
    case PORTRAIT_SPECIALIST + 7:
        strcpy(path, "cook_128.dds");
        break;
    }
#ifdef PIRATES_DC
    DcVillainPortrait(portrait - PORTRAIT_EVIL_SPANIARD + V_Mendoza, path);  // the evil foreigner in focus
#endif
    return new SceneModel(path, 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
}

// A rank's icon (a quad).
static __forceinline SceneModel* NewIconModel(const char* path)
{
    return new SceneModel(g_spInterfaceRoot, path, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0, 0);
}

void SetMessagePicture(int picture, int nation)
{
    int index = picture % MESSAGE_PICTURE_GROUP;
    g_messagePictureId = picture;
    g_bMessagePictureIsModel = 0;
    switch (picture - index) {
    case PIC_ITEM:
        g_messagePicture = CreateSpecialItemModel(index);
        break;
    case PIC_MODEL:
        g_messagePicture = g_messagePictureModels[index].Clone(false);
        g_bMessagePictureIsModel = 1;
        break;
    case PIC_SHIP_CLASS:
#ifdef PIRATES_DC
        g_messagePicture = g_shipTypeModels[DcKeepShipKind(index)].Clone(false);  // the Carrack's kind 9 kept
#else
        g_messagePicture = g_shipTypeModels[index % SHIP_KINDS].Clone(false);
#endif
        g_messagePicture->SetShipNation(g_nationCodes[nation], false, false);
        break;
    case PIC_VILLAIN: {
        int portrait;
        if (index >= V_Mendoza) {
            portrait = index + (PORTRAIT_EVIL_SPANIARD - V_Mendoza);
        } else if (index >= V_Chatterly) {
            portrait = index + (PORTRAIT_CRIMINAL - V_Chatterly);
        } else {
            portrait = index + PORTRAIT_TOP_PIRATE;
            g_bMessagePictureIsModel = 1;
        }
        g_messagePicture = CreatePortraitModel(portrait);
        break;
    }
    case PIC_RANK:
        switch (index) {
        case R_Major:
            g_messagePicture = NewIconModel("major_icon.dds");
            break;
        case R_Colonel:
            g_messagePicture = NewIconModel("colonel_icon.dds");
            break;
        case R_Admiral:
            g_messagePicture = NewIconModel("admiral_icon.dds");
            break;
        case R_Baron:
            g_messagePicture = NewIconModel("baron_icon.dds");
            break;
        case R_Count:
            g_messagePicture = NewIconModel("count_icon.dds");
            break;
        case R_Marquis:
            g_messagePicture = NewIconModel("marquis_rank_icon.dds");
            break;
        case R_Duke:
            g_messagePicture = NewIconModel("duke_icon.dds");
            break;
        default:
            g_messagePicture = NewIconModel("captain_icon.dds");
            break;
        }
        break;
    case PIC_PORTRAIT:
        g_messagePicture = CreatePortraitModel(index);
        break;
    }
}

void DrawMessagePicture()
{
    if (g_messagePictureId == PIC_NONE) {
        return;
    }
    int index = g_messagePictureId % MESSAGE_PICTURE_GROUP;
    SetCameraNearFar(g_pSpyGlass->m_spCamera, 100.0f, 10000.0f);
    switch (g_messagePictureId - index) {
    case PIC_ITEM:
        DrawHudModelAt(g_messagePicture, g_hudWidth / 12,
                       (g_gameFlags & GF_InTownScene) ? g_hudHeight * 5 / 6 : g_hudHeight / 8, 40);
        return;
    case PIC_MODEL:
    case PIC_VILLAIN:
    case PIC_PORTRAIT:
        DrawHudModel(g_messagePicture, g_hudWidth / 10,
                  (g_gameFlags & GF_InTownScene) ? g_hudHeight * 5 / 6 : g_hudHeight / 5, 62.0f, 0.0f);
        return;
    case PIC_RANK:
        DrawHudModelAt(g_messagePicture, g_hudWidth / 16,
                       (g_gameFlags & GF_InTownScene) ? g_hudHeight * 5 / 6 : g_hudHeight / 6, 100);
        return;
    case PIC_SHIP_CLASS:
        g_pSpyGlass->PlaceCamera(-2000, -2000, 300, 0x20000000, 0, 0, 0x20000000);
        g_pSpyGlass->SetViewedModel(g_messagePicture, 0x40000000, 0, 0, 70);
        break;
    case PIC_BOUNTY:
        g_pSpyGlass->PlaceCamera(-250, -2500, 1500, 0, 0, 0, 0x20000000);
        g_pSpyGlass->SetViewedModel(g_flagModels[index % 5], 0x40000000, 0, 0, 150);
        break;
    }
    g_pSpyGlass->Show(g_hudWidth / 10, (g_gameFlags & GF_InTownScene) ? g_hudHeight * 5 / 6 : g_hudHeight / 7,
                      50, -10);
}

void DrawContinueButton(int y, bool noHover, int x, int regionId)
{
    int animation = 0;
    if (!noHover && g_cursorX >= x - s_continueButtonHalfWidth && g_cursorX <= x + s_continueButtonHalfWidth
        && g_cursorY >= y - s_continueButtonHalfHeight && g_cursorY <= y + s_continueButtonHalfHeight) {
        animation = s_continueHoverAnimation;
    }
    if (animation != g_continueButtonAnimation) {
        g_continueButtonAnimationMs = 0;
        g_continueButtonAnimation = animation;
    } else {
#ifdef PIRATES_MODERN
        g_continueButtonAnimationMs += g_elapsedScaledInputLogTimeMs;  // exact
#else
        g_continueButtonAnimationMs += (int)(g_elapsedScaledInputLogTimeSecs * 1000.0f);
#endif
    }
    int below = g_continueButtonModel.m_height * 3 / 5 - g_interfaceHeight + y + 14;
    if (below < 0) {
        below = 0;
    }
    int top = y - below;
    DrawHudModel(&g_continueButtonModel, (int)(g_continueButtonModel.m_width * 0.3f + x),
              (int)(g_continueButtonModel.m_height * 0.3f + top), 60.0f, 0.0f)
        ->SetAnimationTime(g_continueButtonAnimation, g_continueButtonAnimationMs);
    if (g_continueButtonAnimation == s_continueHoverAnimation) {
        memmove(g_savedStrBuffer, g_strBuffer, sizeof(g_strBuffer));
        g_textFormatter.SetText("Continue");
        g_hudTextSize = s_continueTipTextSize;
        int width = (int)MeasureTextScaled(NULL, g_strBuffer);
        int height = (int)GetHudTextHeight(NULL, g_strBuffer);
        int tipY = y + 15;
        if (tipY + height >= g_hudHeight - 5) {
            tipY = y - height - 10;
        }
        int tipX = x - width / 2;
        if (tipX + width > g_hudWidth - 5) {
            tipX = g_hudWidth - width - 5;
        }
        if (tipX < 5) {
            tipX = 5;
        }
        DrawHudText(NULL, g_strBuffer, tipX, tipY, g_hudTextSize, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
        memmove(g_strBuffer, g_savedStrBuffer, sizeof(g_strBuffer));
    }
    if (regionId != -1) {
        AddClickRegion(regionId, x - s_continueButtonHalfWidth, top - s_continueButtonHalfHeight,
                       x + s_continueButtonHalfWidth, top + s_continueButtonHalfHeight);
    }
}

// The height of a line of the box's text in the default font at the text size, before the -0.01 scale.
static __forceinline float MessageBoxLineHeight()
{
#ifdef PIRATES_MODERN
    // Widescreen: the interface's size in pixels (GetHudTextHeight); vanilla's window width and height disagree on
    // any shape but 4:3.
    int size = GetInterfacePixelWidth() * g_hudTextSize / DESIGN_WIDTH;
    FFont* font = g_pDefaultFont;
    g_pCurrentFont = font;
    return (font->m_lineHeight * g_interfaceHeight / GetInterfacePixelHeight() + 2.0f) * size;
#else
    int size = g_windowWidth * g_hudTextSize / DESIGN_WIDTH;
    FFont* font = g_pDefaultFont;
    g_pCurrentFont = font;
    return (font->m_lineHeight * g_interfaceHeight / g_windowHeight + 2.0f) * size;
#endif
}

static __forceinline void PlayHighlightSound()
{
    QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
}

#ifdef PIRATES_MODERN
int g_lastMessageBoxHighlight = -1;
#endif

int ShowMessageBox(int x, int y, const char* image, unsigned int disabledOptions, unsigned int timeoutMs,
                   MessageBoxSceneFn drawScene, MessageBoxFrameFn onFrame, int defaultOption, bool playMusic,
                   bool noEscape)
{
    HCURSOR waitCursor = g_hWaitCursor;
    if (waitCursor == NULL) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        waitCursor = SdlLoadCursor(IDC_WAIT);
#else
        waitCursor = LoadCursorA(NULL, IDC_WAIT);
#endif
    }
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    HCURSOR previousCursor = SdlGetCursor();
    SdlSetCursor(waitCursor);
#else
    HCURSOR previousCursor = GetCursor();
    SetCursor(waitCursor);
#endif

    char* lines[s_messageBoxMaxLines] = {0};
    int lineCount = 0;
    int firstOption = -1;
    int optionCount = -1;
    int highlighted = -1;
    bool hadFlag15 = (g_gameFlags & GF_Spyglass) != 0;
    if (hadFlag15) {
        g_gameFlags &= ~GF_Spyglass;
    }
#ifdef PIRATES_BUGFIX
    // The text can be as long as g_strBuffer.
    char savedText[sizeof(g_strBuffer)];
#else
    char savedText[1024];
#endif
    strcpy(savedText, g_strBuffer);
    int length = (int)strlen(g_strBuffer);
    if (g_strBuffer[0] != '\0') {
        char* start = g_strBuffer;
        int i = 0;
        for (char* p = g_strBuffer; *p != '\0'; p++, i++) {
            if (*p == '\n') {
                *p = '\0';
            } else if (firstOption != -1 || i != length - 1) {
                continue;
            }
#ifdef PIRATES_BUGFIX
            // lines has room for s_messageBoxMaxLines.
            if (lineCount == s_messageBoxMaxLines) {
                if (*p == '\0') {
                    *p = '\n';
                }
                break;
            }
#endif
            char* line = new char[strlen(start) + 1];
            strcpy(line, start);
            lines[lineCount] = line;
            if (*p == '\0') {
                *p = '\n';
            }
            if (firstOption == -1 && *start == ' ') {
                firstOption = lineCount;
            }
            start = p + 1;
            lineCount++;
        }
        if (firstOption != -1) {
            optionCount = lineCount - firstOption;
        }
    }

    g_hudTextSize = 100;
    int lineHeight;
    int textWidth;
    int top;
    int right;
    int boxHeight;
    for (;;) {
        lineHeight = -2 - (int)(MessageBoxLineHeight() * -0.01f);
        textWidth = 0;
        for (int i = 0; i < lineCount; i++) {
            int width = (int)MeasureTextScaled(NULL, lines[i]);
            if (width > textWidth) {
                textWidth = width;
            }
        }
        int rows = lineCount < s_messageBoxMinRows ? s_messageBoxMinRows : lineCount;
        if ((g_gameFlags & GF_InTownScene) && y < g_hudHeight / 5 && !(y & 1)) {
            y = g_hudHeight - (rows * lineHeight & 0xfffe) - 24;
        }
        top = y - s_messageBoxMargin;
        right = x - s_messageBoxMargin + textWidth + s_messageBoxPadding;
        boxHeight = rows * lineHeight + s_messageBoxPadding;
        bool tooBig = right >= g_hudWidth - 5
                      || (top + boxHeight >= g_hudHeight - 20 && !(g_gameFlags & GF_InTownScene));
        if (tooBig) {
            g_hudTextSize -= s_messageBoxSizeStep;
        }
        if (!tooBig || g_hudTextSize <= s_messageBoxSizeFloor) {
            break;
        }
    }
    int textSize = g_hudTextSize < s_messageBoxMinTextSize ? s_messageBoxMinTextSize : g_hudTextSize;

    NiTexturePtr spPicture;
    SceneModelPtr spBox;
    if (g_bShowMenuBox) {
        spBox = new SceneModel(g_spInterfaceRoot, NULL, 0, 0, textWidth + s_messageBoxPadding, boxHeight, 0xa0000000,
                               0, 0, 0, 0, 0);
    } else {
        spBox = new SceneModel(g_spInterfaceRoot, NULL, 0, 0, textWidth + s_messageBoxPadding, boxHeight, 0, 0, 0, 0,
                               0, 0);
    }
    int pictureWidth = 0;
    int pictureHeight = 0;
    if (image != NULL && *image != '\0') {
        spPicture = LoadInterfaceTexture(image, 0, 0, &pictureWidth, &pictureHeight);
    }
    int lastCursorX = 0;
    int lastCursorY = 0;
    bool noChoice = true;
#ifdef PIRATES_MODERN
    g_messageBoxStartMs = (unsigned int)GetElapsedTimeMs();  // whole ms: a timeout of seconds
#else
    g_messageBoxStartMs = GetElapsedTimeMs();
#endif
    if (firstOption != -1) {
        highlighted = defaultOption;
    }
    FlushInput();
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    SdlSetCursor(previousCursor);
#else
    SetCursor(previousCursor);
#endif
#ifdef PIRATES_MODERN
    // The pad's legend (ui/PadLegend.h): a choice, or a message to go on from; a timed message closes itself.
    // The main menu (the box with the notice) has nowhere to go back to: its Escape only opens it again.
    bool mainMenu = image != NULL && strcmp(image, "pauseMenuBG.dds") == 0 && !g_bNoCopyrightNotice;
    PadLegendScope legend(optionCount > 0 ? (noEscape || mainMenu ? "<A> Select" : "<A> Select   <B> Back")
                          : timeoutMs == MESSAGE_BOX_NO_TIMEOUT ? "<A> Continue" : NULL);
#endif

    int result;
    for (;;) {
        if (GetElapsedTimeMs() - g_messageBoxStartMs >= timeoutMs) {
            result = highlighted;
            goto done;
        }
        if (playMusic) {
            QueuePlayMusicIfIdle(S2D_Generic_Plunder, false, 1.0f, false, -1, -1, -1, NULL, -1);
        }
#ifdef PIRATES_MODERN
        // The pad points at no line: while it is the device in use, a box of choices with none highlighted
        // highlights its default one (the mouse's first frame took it away) or else its first enabled one, so A
        // takes a line that is shown, not none. Not a box that times out, which takes its highlighted line then.
        if (highlighted == -1 && optionCount > 0 && timeoutMs == MESSAGE_BOX_NO_TIMEOUT && IsLastInputGamepad()) {
            if (defaultOption >= 0 && defaultOption < optionCount && !(disabledOptions & 1 << defaultOption)) {
                highlighted = defaultOption;
            } else {
                for (int option = 0; option < optionCount; option++) {
                    if (!(disabledOptions & 1 << option)) {
                        highlighted = option;
                        break;
                    }
                }
            }
        }
#endif
        if (spPicture != NULL) {
            if (_strnicmp(image + strlen(image) - 3, "dds", 3) == 0) {
                // A 4:3 picture in a square texture.
                if (pictureWidth == DESIGN_WIDTH) {
                    pictureHeight = DESIGN_HEIGHT;
                } else if (pictureWidth == 512) {
                    pictureHeight = 384;
                }
            }
#ifdef PIRATES_MODERN
            // Widescreen: a snapshot ("SNAP...") is the whole screen and covers it; a painting is 4:3, centred, with
            // black bars beside it ("empty.dds" is left alone). Vanilla stretches either over the 640 x 480 HUD.
            if (_strnicmp(image, "SNAP", 4) == 0) {
                int screenX;
                int screenY;
                int screenWidth;
                int screenHeight;
                GetHudScreenRect(&screenX, &screenY, &screenWidth, &screenHeight);
                DrawHudQuad(spPicture, 0, 0, pictureWidth, pictureHeight, screenX, screenY, screenWidth, screenHeight,
                            0xffffffff, 0);
            } else {
                DrawHudQuad(spPicture, 0, 0, pictureWidth, pictureHeight, 0, 0, g_hudWidth, g_hudHeight, 0xffffffff,
                            0);
                if (_stricmp(image, "empty.dds") != 0) {
                    PillarboxFrame();
                }
            }
#else
            DrawHudQuad(spPicture, 0, 0, pictureWidth, pictureHeight, 0, 0, g_hudWidth, g_hudHeight, 0xffffffff,
                     0);
#endif
        }
        bool sceneDrawn = false;
        if (drawScene != NULL) {
            sceneDrawn = true;
#ifdef PIRATES_BUGFIX
            char frameText[sizeof(g_strBuffer)];
#else
            char frameText[1984];
#endif
            strcpy(frameText, g_strBuffer);
            drawScene();
            strcpy(g_strBuffer, frameText);
        }
        bool framed = (y & 1) != 0;
        if (framed && g_strBuffer[0] != '\0') {
            DrawDialogFrame(textWidth + s_messageBoxPadding, boxHeight + 8, x - s_messageBoxMargin, top);
        }
        for (int i = 0; i < lineCount && noChoice; i++) {
            if (lines[i][0] == ' ' && !(disabledOptions & 1 << (i - firstOption))) {
                noChoice = false;
            }
        }
        if (timeoutMs == MESSAGE_BOX_NO_TIMEOUT && noChoice) {
            DrawContinueButton(lineHeight * lineCount + y + 12, false, right - 20, -1);
        }
        int optionTop = y;
        int lineX = x;
        int lineY = y;
        for (int i = 0; i < lineCount; i++) {
            const char* line = lines[i];
            int option = i - firstOption;
            g_hudTextSize = textSize;
            if (line[0] != ' ') {
                if (!framed && sceneDrawn) {
                    DrawHudText(NULL, line, lineX, lineY, textSize, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
                } else {
                    DrawHudText(NULL, line, lineX, lineY, textSize, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
                }
            } else {
                if (option == 0) {
                    lineX += s_optionIndent;
                    lineY += firstOption != 0 ? s_firstOptionGap : 0;
                    optionTop = lineY;
                }
                if (disabledOptions & 1 << option) {
                    DrawHudText(NULL, line, lineX, lineY, textSize, MENU_DISABLED_COLOUR, HUD_ALIGN_LEFT, -1, 0);
                } else if (highlighted == option) {
                    DrawHudQuad(NULL, 0, 0, 0, 0, lineX - 24, lineY + 1, textWidth, lineHeight, MENU_BAR_COLOUR,
                             MENU_BAR_FLAGS);
                    DrawHudText(NULL, line, lineX, lineY, g_hudTextSize, MENU_GOLD_COLOUR,
                                HUD_ALIGN_LEFT, -1, 0);
                    int markerSize = textSize * 12 / 100;
                    DrawSceneModelScaled(&g_menuBulletModel, lineX - 10, lineY + markerSize, (float)markerSize);
                } else {
                    DrawHudText(NULL, line, lineX, lineY, textSize, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
                    int markerSize = textSize * 12 / 100;
                    DrawSceneModelScaled(&g_menuBulletDownModel, lineX - 10, lineY + markerSize, (float)markerSize);
                }
            }
            lineY += lineHeight;
        }
        if (g_messagePictureId != PIC_NONE) {
            DrawMessagePicture();
        }
        if (onFrame != NULL) {
            onFrame(highlighted);
        }

        int key = GetInput("Menu");
        int cursorY = g_cursorY + 1;
#ifdef PIRATES_MODERN
        // While the pad is the device in use the mouse's place does not choose: the box opened with its line
        // selected (D26), and a mouse resting over the box took that from it at the first frame. A real mouse move
        // makes the mouse the device in use again (platform/Gamepad.h).
        if (UsePadPrompts()) {
            lastCursorX = g_cursorX;
            lastCursorY = cursorY;
        }
#endif
        if (lastCursorX != g_cursorX || lastCursorY != cursorY) {
            int option = (int)((unsigned int)(cursorY - optionTop) / (unsigned int)lineHeight);
            lastCursorX = g_cursorX;
            if (option >= optionCount || (disabledOptions & 1 << option)) {
                option = -1;
            }
            if (g_cursorX < x - 8 || g_cursorX > right - 8 || optionCount == 0) {
                option = -1;
            }
            lastCursorY = cursorY;
            if (highlighted != option) {
                highlighted = option;
                if (option != -1) {
                    PlayHighlightSound();
                }
            }
        }
#ifdef PIRATES_MODERN
        // The pad's A with no line selected (the mouse had moved off the box) selects one first rather than
        // answering blind: the default line, else the first that can be chosen.
        if (key == MI_Enter && highlighted == -1 && optionCount > 0 && IsLastInputGamepad()) {
            int option = defaultOption >= 0 && defaultOption < optionCount && !(disabledOptions & 1 << defaultOption)
                ? defaultOption : 0;
            while (option < optionCount && (disabledOptions & 1 << option)) {
                option++;
            }
            if (option < optionCount) {
                highlighted = option;
                PlayHighlightSound();
                key = 0;
            }
        }
#endif
        switch (key) {
        case MI_Enter:
        case MI_Space:
        case INPUT_KEY_VIRTUAL + VK_CLEAR:
            PlayMenuSound(MNS_Select);
            timeoutMs = 0;
            break;
        case MI_Escape:
            if (!noEscape) {
                highlighted = MBR_CANCELLED;
                timeoutMs = 0;
                PlayMenuSound(MNS_Select);
            }
            goto keysDone;
        case INPUT_KEY_VIRTUAL + VK_UP:
            if (optionCount > 0) {
                int option = highlighted == -1 ? 0 : highlighted;
                do {
                    option = (option - 1 + optionCount) % optionCount;
                } while ((disabledOptions & 1 << option) && option != highlighted);
                bool changed = option != highlighted;
                highlighted = option;
                if (changed) {
                    PlayHighlightSound();
                }
            }
            goto keysDone;
        case INPUT_KEY_VIRTUAL + VK_DOWN:
            if (optionCount > 0) {
                int option = highlighted;
                do {
                    option = (option + 1) % optionCount;
                } while ((disabledOptions & 1 << option) && option != highlighted);
                bool changed = option != highlighted;
                highlighted = option;
                if (changed) {
                    PlayHighlightSound();
                }
            }
            goto keysDone;
        default:
            if (optionCount != 0 && key > 0 && key < INPUT_KEY_VIRTUAL) {
                // The next enabled option after the highlighted one that starts with the key's letter.
                char letter = (char)key;
                int option = highlighted < 0 || highlighted >= optionCount ? optionCount - 1 : highlighted;
                for (int tries = 0; tries < optionCount; tries++) {
                    option++;
                    int candidate = option % optionCount;
                    if (!(disabledOptions & 1 << candidate)
                        && _strnicmp(lines[candidate + firstOption] + 1, &letter, 1) == 0) {
                        if (highlighted != candidate) {
                            PlayHighlightSound();
                            highlighted = candidate;
                        }
                        break;
                    }
                }
            }
            break;
        }
        if (key >= MBR_REGION_FIRST && key < MBR_REGION_END) {
            result = key;
            goto done;
        }
    keysDone:
        if (g_clickButton != 0 && (highlighted != -1 || noChoice)) {
            PlayMenuSound(MNS_Select);
            timeoutMs = 0;
        }
        if (g_bQuitting) {
            result = MBR_CANCELLED;
            goto done;
        }

        if (timeoutMs == 0 && g_pendingScreenFlash < 0.0f) {
            g_pendingScreenFlash = -g_pendingScreenFlash;
        }
        if (image != NULL && strcmp(image, "pauseMenuBG.dds") == 0 && !g_bNoCopyrightNotice) {
            strcpy(g_strBuffer, MESSAGE_BOX_COPYRIGHT_NOTICE);
            WordWrap(120, 0);
            // The pad's legend takes the bottom right: the notice and the version move up out of its way.
            int legendLift = 0;
#ifdef PIRATES_MODERN
            if (IsPadLegendShown()) {
                legendLift = s_copyrightLegendLift;
            }
#endif
            g_hudTextSize = s_copyrightTextSize;
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, g_hudHeight - g_hudHeight / 8 - legendLift,
                        s_copyrightTextSize, s_copyrightColour, HUD_ALIGN_WRAP | HUD_ALIGN_CENTRED,
                        s_copyrightWrapWidth, 0);
            String version;
            version.Format(g_app.m_version.major < 1 ? "Beta Version %s\n" : "Version %s\n",
                           g_versionText.m_chars);
            g_hudTextSize = s_copyrightTextSize;
            DrawHudText(NULL, version.m_chars, g_hudWidth - g_hudWidth / 32,
                        g_hudHeight - g_hudHeight / 6 - legendLift, s_copyrightTextSize, s_copyrightColour,
                        HUD_ALIGN_RIGHT, -1, 0);
        }
        float anchor = 0.0f;
        if (g_pendingScreenFlash < -1000.0f) {
            g_pendingScreenFlash = g_pendingScreenFlash * -1.0f - 1000.0f;
            anchor = g_pendingScreenFlash;
        }
        RenderFrame(0, 0.0f, NULL);
        if (anchor != 0.0f) {
            g_pendingScreenFlash = -anchor;
        }
        // The modern build paces frames at the present (render/FramePacing.h).
#ifndef PIRATES_MODERN
        Sleep(10);
#endif
    }

done:
#ifdef PIRATES_MODERN
    g_lastMessageBoxHighlight = highlighted;
#endif
    if (timeoutMs != 0 && GetElapsedTimeMs() - g_messageBoxStartMs >= timeoutMs) {
        result = MBR_TIMED_OUT;
    }
    for (int i = 0; i < lineCount; i++) {
        delete[] lines[i];
    }
    if (hadFlag15) {
        g_gameFlags |= GF_Spyglass;
    }
    if (g_messagePictureId != PIC_NONE) {
        g_messagePictureId = PIC_NONE;
        g_messagePicture = NULL;
    }
    strcpy(g_strBuffer, savedText);
    g_clickRegionCount = 0;
    FlushInput();
    spBox = NULL;
    spPicture = NULL;
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    SdlSetCursor(previousCursor);
#else
    SetCursor(previousCursor);
#endif
    return result;
}
