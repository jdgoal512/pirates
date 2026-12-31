#include "menu/LoadSaveMenu.h"

#include <string.h>
#ifdef PIRATES_MODERN
#include <algorithm>
#include <vector>
#endif

#include "audio/AudioControl.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/Challenge.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/SaveGame.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#ifdef PIRATES_PVP
#include "menu/PvpMenu.h"
#endif
#ifdef PIRATES_MODERN
#include "platform/Gamepad.h"
#endif
#include "platform/WinMain.h"
#include "quest/VillainQuests.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/InterfaceTexture.h"
#include "render/SceneModel.h"
#include "render/Widescreen.h"
#include "sailing/SailingLoop.h"
#ifdef PIRATES_MODERN
#include "ui/FxWidgets.h"
#include "ui/PadGlyphs.h"
#include "ui/PadLegend.h"
#endif
#include "ui/MessageBox.h"

// The Files tab's two lines (their click regions too), 26 units apart from 40 below a quarter of the screen.
enum {
    FILES_LINE_LOAD = 0,
    FILES_LINE_SAVE = 1,
};
static const int s_filesLineCount = 2;
static const int s_filesLineSpacing = 26;
static const int s_filesTop = 40;
// The slot lists' lines are a thirtieth of the screen apart; Cancel is one line below the last slot.
static const int s_slotLinesPerScreen = 30;
static const int s_slotLineSize = 85;
// Where the map of the slot's position is: LoadSaveMap.dds over [260, 530) x [84, 299) of the 640 x 480 interface.
static const int s_slotMapLeft = 260;
static const int s_slotMapWidth = 270;
static const int s_slotMapTop = 84;
static const int s_slotMapHeight = 215;

#ifdef PIRATES_MODERN
// The Iron-man careers' saves in the save folder (ScanIronManSaves), newest first. The load page shows
// LOAD_IRON_MAN_SLOTS of them from s_ironManFirst, scrolled by a scrollbar, the wheel and the arrow keys.
struct IronManSaveEntry {
    String name;
    FILETIME time;
};
static std::vector<IronManSaveEntry> s_ironManSaves;
static int s_ironManFirst;

// Finds the Iron-man saves in the save folder ("ironman_*.pirates_savegame", game/Challenge.h).
static void ScanIronManSaves()
{
    static const char s_saveExtension[] = ".pirates_savegame";
    s_ironManSaves.clear();
    s_ironManFirst = 0;
    String pattern;
    pattern = GetUserGameDirectory();
    pattern += g_ironManSavePrefix;
    pattern += "*";
    pattern += s_saveExtension;
    WIN32_FIND_DATAA data;
    HANDLE search = FindFirstFileA(pattern.m_chars, &data);
    if (search == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            continue;
        }
        // The save name is the file's name without the extension; one that GetSaveFilePath would take for a path
        // (another '.') is left out.
        size_t length = strlen(data.cFileName);
        size_t extension = sizeof(s_saveExtension) - 1;
        if (length <= extension || _stricmp(data.cFileName + length - extension, s_saveExtension) != 0) {
            continue;
        }
        data.cFileName[length - extension] = '\0';
        if (strchr(data.cFileName, '.') != NULL) {
            continue;
        }
        IronManSaveEntry entry;
        entry.name = data.cFileName;
        entry.time = data.ftLastWriteTime;
        s_ironManSaves.push_back(entry);
    } while (FindNextFileA(search, &data));
    FindClose(search);
    std::stable_sort(s_ironManSaves.begin(), s_ironManSaves.end(),
                     [](const IronManSaveEntry& a, const IronManSaveEntry& b) {
                         return CompareFileTime(&a.time, &b.time) > 0;
                     });
}

// The first Iron-man save shown can go up to this.
static int GetIronManFirstMax()
{
    int count = (int)s_ironManSaves.size();
    return count > LOAD_IRON_MAN_SLOTS ? count - LOAD_IRON_MAN_SLOTS : 0;
}
#endif

SaveSlotInfo ReadSaveSlot(int slot)
{
    SaveSlotInfo info;
#ifdef PIRATES_MODERN
    if (slot >= LOAD_SLOT_IRON_MAN) {
        int index = s_ironManFirst + slot - LOAD_SLOT_IRON_MAN;
        if (index >= (int)s_ironManSaves.size()) {
            return info;
        }
        g_textFormatter.SetText(s_ironManSaves[index].name.m_chars);
    } else {
        g_textFormatter.SetText("@SAVEGAME_SLOT", slot);
    }
#else
    g_textFormatter.SetText("@SAVEGAME_SLOT", slot);
#endif
    info.saveName = g_strBuffer;
    if (!LoadSavedGame(&info.x, g_strBuffer, 1, false, &info.y)) {
        return info;
    }
    info.used = true;
    String description;
    description = g_strBuffer;
    int bar = description.ReverseFind('|');
    if (bar >= 0) {
        info.date = description.Mid(bar + 1, description.Length() - (bar + 1));
    }
    int pos = 0;
    info.captain = description.Tokenize(&pos, '|');
    info.difficulty = description.Tokenize(&pos, '|');
    info.location = description.Tokenize(&pos, '|');
    return info;
}

bool RunFilesPage(bool standalone)
{
    int cursor = -1;
    int lastCursorX = -1;
    int lastCursorY = -1;
    if (standalone) {
        return RunLoadGamePage(standalone);
    }
    int lineWidth = g_hudWidth / 3;
    for (;;) {
        if (g_bQuitting) {
            g_clickRegionCount = 0;
            return true;
        }
        g_clickRegionCount = 0;
#ifdef PIRATES_MODERN
        // The pad has no pointer: while it is the device in use the cursor starts on Load Game.
        if (cursor == -1 && IsLastInputGamepad()) {
            cursor = FILES_LINE_LOAD;
        }
#endif
        DrawPauseMenuBackdrop(g_pPauseMenu, false);
        for (int line = 0; line < s_filesLineCount; line++) {
            unsigned int colour = 0xffffffff;
            if (line == cursor) {
                colour = MENU_GOLD_COLOUR;
                DrawHudQuad(NULL, 0, 0, 0, 0, (g_hudWidth - lineWidth) / 2,
                         g_hudHeight / 4 + s_filesTop + line * s_filesLineSpacing, lineWidth + 32, 24, MENU_BAR_COLOUR,
                         MENU_BAR_FLAGS);
            }
            switch (line) {
            case FILES_LINE_LOAD:
                g_textFormatter.SetText("Load Game");
                break;
            case FILES_LINE_SAVE:
                g_textFormatter.SetText("Save Game");
                break;
            }
            DrawSceneModelScaled(&g_menuBulletDownModel, (g_hudWidth - lineWidth) / 2 + 12,
                                 g_hudHeight / 4 + (line + 2) * s_filesLineSpacing, 12.0f);
            DrawHudText(NULL, g_strBuffer, (g_hudWidth - lineWidth) / 2 + 24,
                        g_hudHeight / 4 + s_filesTop + line * s_filesLineSpacing, 100, colour, HUD_ALIGN_LEFT, -1,
                        0);
            AddClickRegion(line, (g_hudWidth - lineWidth) / 2,
                           g_hudHeight / 4 + s_filesTop + line * s_filesLineSpacing,
                           (g_hudWidth - lineWidth) / 2 + lineWidth + 32,
                           g_hudHeight / 4 + s_filesTop + line * s_filesLineSpacing + 24);
        }
        int hit = HitTestClickRegions(g_cursorX, g_cursorY);
#ifdef PIRATES_MODERN
        // While the pad is the device in use the mouse's resting place does not take the cursor from it.
        if (UsePadPrompts()) {
            lastCursorX = g_cursorX;
            lastCursorY = g_cursorY;
        }
#endif
        if (lastCursorX != g_cursorX || lastCursorY != g_cursorY) {
            lastCursorX = g_cursorX;
            lastCursorY = g_cursorY;
            if (hit != -1 && cursor != hit) {
                QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            }
            cursor = hit;
        }
        int key = GetPauseMenuInput(g_pPauseMenu, false);
        if (key == MI_Enter) {
            key = cursor + INPUT_KEY_REGION;
        }
        switch (key) {
        case MI_PageChanged:
        case MI_Escape:
            g_clickRegionCount = 0;
            return false;
        case INPUT_KEY_VIRTUAL + VK_UP:
            if (--cursor < 0) {
                cursor = s_filesLineCount - 1;
            }
            QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            break;
        case INPUT_KEY_VIRTUAL + VK_DOWN:
            if (++cursor >= s_filesLineCount) {
                cursor = 0;
            }
            QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            break;
        case INPUT_KEY_REGION + FILES_LINE_LOAD:
            QueuePlayOrResume2D(&g_menuSelectSound, S2D_Generic_IFButtonClick, -1, -1, -1, -1.0f, -1);
            if (RunLoadGamePage(false)) {
                g_clickRegionCount = 0;
                return true;
            }
            break;
        case INPUT_KEY_REGION + FILES_LINE_SAVE:
            PlayMenuSound(MNS_ButtonClick);
            if (RunSaveGamePage(false)) {
                g_clickRegionCount = 0;
                return true;
            }
            break;
        }
    }
}

// The slots' pages: the backdrop and the title.
static __forceinline void DrawSlotPageFrame(bool standalone, const char* title)
{
    if (standalone) {
        int textureHeight = DESIGN_HEIGHT;
        int textureWidth = DESIGN_WIDTH;
        NiTexture* backdrop = LoadInterfaceTexture("pauseMenuBG.dds", 0, 0, &textureWidth, &textureHeight);
        DrawHudQuad(backdrop, 0, 0, textureWidth, textureHeight, 0, 0, g_hudWidth, g_hudHeight, 0xffffffff, 0);
#ifdef PIRATES_MODERN
        // Widescreen: the 4:3 backdrop centred with black bars; vanilla's fills a 4:3 screen.
        PillarboxFrame();
#endif
    } else {
        DrawPauseMenuBackdrop(g_pPauseMenu, true);
    }
    g_textFormatter.SetText(title);
    g_hudTextSize = 100;
    DrawHudText(g_fonts[MENU_FONT_TITLE], g_strBuffer, g_hudWidth / 2, 12, 100, 0xffffffff, HUD_ALIGN_CENTRED, -1, 0);
}

#ifdef PIRATES_MODERN
// The slot pages' line pitch (SetSlotLinePitch): a thirtieth of the screen, closer in the pause menu when Cancel would
// reach the tab bar, the pad's legend over it included (ui/PadLegend.cpp's, from y 404). The load page's three
// Iron-man lines put Cancel under the tabs.
static int s_slotLinePitch;
static const int s_slotPageBottomOverTabs = 398;

static __forceinline int GetSlotLinePitch()
{
    return s_slotLinePitch;
}

static void SetSlotLinePitch(int cancelLine, bool standalone)
{
    s_slotLinePitch = g_hudHeight / s_slotLinesPerScreen;
    int top = g_hudHeight / 4 - 50;
    if (!standalone && top + s_slotLinePitch * (cancelLine + 1) > s_slotPageBottomOverTabs) {
        s_slotLinePitch = (s_slotPageBottomOverTabs - top) / (cancelLine + 1);
    }
}

// The lines' text size, smaller with the lines closer.
static __forceinline int GetSlotLineSize()
{
    return s_slotLineSize * s_slotLinePitch / (g_hudHeight / s_slotLinesPerScreen);
}
#else
static __forceinline int GetSlotLinePitch()
{
    return g_hudHeight / s_slotLinesPerScreen;
}

static __forceinline int GetSlotLineSize()
{
    return s_slotLineSize;
}
#endif

// The y of a slot page's line (Cancel's is one past the last slot's).
static __forceinline int GetSlotLineY(int line)
{
    return GetSlotLinePitch() * line - 50 + g_hudHeight / 4;
}

// The bar behind the line of the cursor.
static __forceinline void DrawSlotCursorBar(int line)
{
    DrawHudQuad(NULL, 0, 0, 0, 0, g_hudWidth / 9 - 32, GetSlotLinePitch() * line - 48 + g_hudHeight / 4,
             g_hudWidth / 4, GetSlotLinePitch() / 2 + 8, 0xff1d5d90, MENU_BAR_FLAGS);
}

// One line of a slot's details: the label and the text, cut to fit half the screen.
static __forceinline void DrawSaveSlotDetail(const char* label, const String& text, int y, int size)
{
    g_textFormatter.SetText(label);
    strcat(g_strBuffer, text.m_chars);
    TruncateTextToWidth(g_hudWidth / 2, NULL);
    DrawHudText(NULL, g_strBuffer, g_hudWidth / 2 - 32, y, size, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
}

// The slot's captain, date, difficulty and location under the map, and where it is on the map.
static __forceinline void DrawSaveSlotDetails(const SaveSlotInfo& slot, SceneModel* townIcon)
{
    DrawSaveSlotDetail("Name: ", slot.captain, g_hudHeight * 2 / 3 + 16, 100);
    DrawSaveSlotDetail("Date: ", slot.date, g_hudHeight * 2 / 3 + 38, 68);
    DrawSaveSlotDetail("Difficulty: ", slot.difficulty, g_hudHeight * 2 / 3 + 50, 68);
    DrawSaveSlotDetail("Location: ", slot.location, g_hudHeight * 2 / 3 + 62, 68);
    int x = ScaleToRange(slot.x, 0, MAP_WIDTH, s_slotMapWidth, s_slotMapLeft);
    int y = ScaleToRange(MAP_HEIGHT - slot.y, 0, MAP_HEIGHT, s_slotMapHeight, s_slotMapTop);
    g_hudModelCount += 100;
    g_textFormatter.SetText("You are here.");
    DrawHudText(NULL, g_strBuffer, x, y - 20, 51, 0xffc00000, HUD_ALIGN_CENTRED, -1, 0);
    DrawHudModel(townIcon, x + 4, y + 4, 50.0f, 0.0f);
    g_hudModelCount -= 100;
}

// Cancel (with its cross), its click region, and the map.
static __forceinline void DrawSlotPageCancelAndMap(int cancelLine, int cancelId, int colour, SceneModel* xMark)
{
    g_textFormatter.SetText("Cancel");
    DrawHudText(NULL, g_strBuffer, g_hudWidth / 9, GetSlotLineY(cancelLine), GetSlotLineSize(), colour,
                HUD_ALIGN_LEFT, -1, 0);
    DrawSceneModelScaled(xMark, g_hudWidth / 9 - 21, GetSlotLineY(cancelLine) + 2, 50.0f);
    AddClickRegion(cancelId, g_hudWidth / 9, GetSlotLineY(cancelLine), g_hudWidth / 9 + g_hudWidth / 2,
                   GetSlotLineY(cancelLine) + GetSlotLinePitch());
    int mapHeight = 510;
    int mapWidth = 512;
    NiTexture* map = LoadInterfaceTexture("LoadSaveMap.dds", 0, 0, &mapWidth, &mapHeight);
    DrawHudQuad(map, 0, 0, mapWidth, mapHeight, g_hudWidth / 2 - 80, g_hudHeight / 4 - 50, g_hudWidth / 2 + 40,
             g_hudHeight * 2 / 3 + 40, 0xffffffff, 0);
}

#ifdef PIRATES_MODERN
// Shows the Iron-man saves from first on in the load page's Iron-man lines.
static void ScrollIronManSaves(SaveSlotInfo* slots, int first, FxScrollbar* scroller)
{
    int max = GetIronManFirstMax();
    s_ironManFirst = first < 0 ? 0 : first > max ? max : first;
    for (int i = LOAD_SLOT_IRON_MAN; i < LOAD_SLOT_COUNT; i++) {
        slots[i] = ReadSaveSlot(i);
    }
    if (scroller != NULL) {
        scroller->SetStep(s_ironManFirst);
    }
}

// The Iron-man lines' scrollbar, as the status page's (ui/StatusScreen.cpp): left of the lines' bullets, as tall as
// the lines; NULL when they all fit.
static NiPointer<FxScrollbar> AddIronManScrollbar()
{
    if (GetIronManFirstMax() == 0) {
        return NULL;
    }
    int top = GetSlotLineY(LOAD_SLOT_IRON_MAN);
    int bottom = GetSlotLineY(LOAD_SLOT_COUNT);
    NiPointer<FxScrollbar> scroller =
        new FxScrollbar("IronManScroller", "ScrollBarTile.tga", "ScrollBarThumb.nif", "ScrollBarUP.nif",
                        "ScrollBarDOWN.nif", (float)(g_hudWidth / 9 - 28) * 1.6f, (float)(top + bottom) / 2 * 1.6f,
                        -10.0f, (float)(bottom - top) * 1.6f, 16.0f, -1.0f, 0, true);
    FxWidgetManager* widgets = g_pPauseMenu->m_widgets;
    widgets->AddWidget(scroller);
    widgets->m_root->AttachChild(scroller, true);
    scroller->UpdateProperties();
    scroller->Update(0.0f);
    scroller->SetStepCount(GetIronManFirstMax());
    scroller->SetStep(0);
    return scroller;
}
#endif

// The input of a slot page: the pause menu's, or standalone the "Menu" keys.
static __forceinline int GetSlotPageInput(bool standalone)
{
    if (standalone) {
        RenderFrame(false, 0.0f, NULL);
        return GetInput("Menu");
    }
    return GetPauseMenuInput(g_pPauseMenu, false);
}

#ifdef PIRATES_MODERN
// The slot pages' delete key, which the Xbox's pages had on Y and the PC's never had: the pad's Y, the keyboard's
// Delete.
static __forceinline bool IsDeleteSaveKey(int key)
{
    return key == INPUT_KEY_GAMEPAD + GPAD_Y || key == INPUT_KEY_VIRTUAL + VK_DELETE;
}

// Asks (the Xbox's question, No first) and deletes the slot's save; true when it went.
static bool AskAndDeleteSave(const SaveSlotInfo& slot)
{
    PlayMenuSound(MNS_Select2);
    g_textFormatter.SetText("Are you sure you want to delete this game?\n Yes \n No\n");
    WordWrap(48, 0);
    g_clickRegionCount = 0;
    if (ShowMessageBox(g_hudWidth / 4, g_hudHeight / 4 | 1, "pauseMenuBG.dds", 0, MESSAGE_BOX_NO_TIMEOUT, NULL, NULL,
                       1, 0, 0) != 0) {
        return false;
    }
    String path;
    path = GetSaveFilePath(slot.saveName.m_chars);
    return DeleteFileA(path.m_chars) != 0;
}
#endif

bool RunLoadGamePage(bool standalone)
{
    SaveSlotInfo slots[LOAD_SLOT_COUNT];
    int cursor = -1;
    int lastCursorX = -1;
    int lastCursorY = -1;
    int step = 1;  // the way the cursor last moved: it skips empty slots that way
    bool loaded = false;
    if (standalone) {
        for (int i = 0; i < 3; i++) {
            LoadMenuFont(i);
        }
    }
#ifdef PIRATES_MODERN
    ScanIronManSaves();
    // Cancel follows the last line shown: without an Iron-man save the three Iron-man lines are not kept for them.
    int cancelLine = s_ironManSaves.empty() ? LOAD_SLOT_IRON_MAN + 1 : LOAD_SLOT_COUNT + 1;
    SetSlotLinePitch(cancelLine, standalone);
#else
    int cancelLine = LOAD_SLOT_COUNT + 1;
#endif
    for (int i = 0; i < LOAD_SLOT_COUNT; i++) {
        slots[i] = ReadSaveSlot(i);
    }
    SceneModelPtr xMark = new SceneModel("xMark.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    SceneModelPtr townIcon = new SceneModel("townicon_0.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0,
                                            0);
#ifdef PIRATES_MODERN
    // The scrollbar is a widget: standalone (the main menu) there is no interface to take its mouse, so the page
    // makes one, as the sign-up sheet does (menu/NewGame.cpp).
    bool ownInterface = false;
    if (GetIronManFirstMax() != 0 && g_pInterface == NULL) {
        g_pInterface = new FInterface;
        g_pInterface->m_widgets = g_pPauseMenu->m_widgets;
        ownInterface = true;
    }
    NiPointer<FxScrollbar> ironManScroller = AddIronManScrollbar();
    g_zoomLevel = 0;
    PadLegendScope legend(NULL);
#endif
    while (!g_bQuitting) {
        g_clickRegionCount = 0;
#ifdef PIRATES_MODERN
        // The wheel (g_zoomLevel, as the status page takes it) and the scrollbar move the Iron-man lines.
        if (ironManScroller != NULL) {
            int first = s_ironManFirst;
            if (g_zoomLevel != 0) {
                first += g_zoomLevel > 0 ? 1 : -1;
                QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            } else {
                first = ironManScroller->GetStep();
            }
            g_zoomLevel = 0;
            if (first != s_ironManFirst) {
                ScrollIronManSaves(slots, first, ironManScroller);
            } else {
                ironManScroller->SetStep(s_ironManFirst);
            }
        }
#endif
#ifdef PIRATES_MODERN
        // The pad has no pointer: while it is the device in use the cursor starts on the first save.
        if (cursor == -1 && IsLastInputGamepad()) {
            cursor = 0;
            step = 1;
        }
#endif
        DrawSlotPageFrame(standalone, "Load");
        if (cursor != -1) {
#ifdef PIRATES_BUGFIX
            // Cancel (LOAD_SLOT_COUNT) has no slot: the original read the byte past the slots for it.
            while (cursor >= 0 && cursor < LOAD_SLOT_COUNT && !slots[cursor].used) {
#else
            while (cursor >= 0 && cursor <= LOAD_SLOT_COUNT && !slots[cursor].used) {
#endif
                cursor += step;
            }
            if (cursor < 0 || cursor > LOAD_SLOT_COUNT) {
                cursor = LOAD_SLOT_COUNT;
            }
            int line = cursor == LOAD_SLOT_COUNT ? cancelLine : cursor;
            DrawSlotCursorBar(line);
            if (line >= 0 && line < LOAD_SLOT_COUNT && slots[line].used) {
                DrawSaveSlotDetails(slots[line], townIcon);
            }
        }
        int line;
        for (line = 0; line < LOAD_SLOT_COUNT; line++) {
#ifdef PIRATES_MODERN
            // An Iron-man line without a save is left blank.
            if (slots[line].saveName.Length() == 0) {
                continue;
            }
#endif
            DrawSceneModelScaled(&g_menuBulletDownModel, g_hudWidth / 9 - 12, GetSlotLineY(line) + 10, 12.0f);
            if (slots[line].used) {
                DrawHudText(NULL, slots[line].saveName.m_chars, g_hudWidth / 9, GetSlotLineY(line),
                            GetSlotLineSize(), cursor == line ? MENU_GOLD_COLOUR : 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
                AddClickRegion(line, g_hudWidth / 9 - g_hudWidth / 2 / 2, GetSlotLineY(line),
                               g_hudWidth / 9 - g_hudWidth / 2 / 2 + g_hudWidth / 2,
                               GetSlotLineY(line) + GetSlotLinePitch());
            } else {
                DrawHudText(NULL, slots[line].saveName.m_chars, g_hudWidth / 9, GetSlotLineY(line),
                            GetSlotLineSize(), MENU_DISABLED_COLOUR, HUD_ALIGN_LEFT, -1, 0);
            }
        }
        DrawSlotPageCancelAndMap(cancelLine, LOAD_SLOT_COUNT, cursor == LOAD_SLOT_COUNT ? MENU_GOLD_COLOUR : 0xffffffff,
                                 xMark);
        int hit = HitTestClickRegions(g_cursorX, g_cursorY);
#ifdef PIRATES_MODERN
        // While the pad is the device in use the mouse's resting place does not take the cursor from it.
        if (UsePadPrompts()) {
            lastCursorX = g_cursorX;
            lastCursorY = g_cursorY;
        }
#endif
        if (lastCursorX != g_cursorX || lastCursorY != g_cursorY) {
            lastCursorX = g_cursorX;
            lastCursorY = g_cursorY;
            if (hit != -1 && hit != cursor) {
                QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            }
            cursor = hit;
        }
#ifdef PIRATES_MODERN
        legend.Set(cursor >= 0 && cursor < LOAD_SLOT_COUNT && slots[cursor].used
                       ? "<A> Load   <Y> Delete   <B> Back"
                       : "<A> Select   <B> Back");
#endif
        int key = GetSlotPageInput(standalone);
        if (key == MI_Enter && cursor != -1) {
            key = cursor + INPUT_KEY_REGION;
        }
#ifdef PIRATES_MODERN
        if (IsDeleteSaveKey(key) && cursor >= 0 && cursor < LOAD_SLOT_COUNT && slots[cursor].used) {
            if (AskAndDeleteSave(slots[cursor])) {
                PlayMenuSound(MNS_ButtonClick);
                if (cursor >= LOAD_SLOT_IRON_MAN) {
                    int first = s_ironManFirst;
                    ScanIronManSaves();
                    if (ironManScroller != NULL) {
                        ironManScroller->SetStepCount(GetIronManFirstMax());
                    }
                    ScrollIronManSaves(slots, first, ironManScroller);
                }
                for (int i = 0; i < LOAD_SLOT_IRON_MAN; i++) {
                    slots[i] = ReadSaveSlot(i);
                }
            }
            continue;
        }
        // The arrow keys past the first or last Iron-man line scroll the lines while there are more.
        if (key == INPUT_KEY_VIRTUAL + VK_UP && cursor == LOAD_SLOT_IRON_MAN && s_ironManFirst > 0) {
            QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            ScrollIronManSaves(slots, s_ironManFirst - 1, ironManScroller);
            continue;
        }
        if (key == INPUT_KEY_VIRTUAL + VK_DOWN && cursor == LOAD_SLOT_COUNT - 1
            && s_ironManFirst < GetIronManFirstMax()) {
            QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            ScrollIronManSaves(slots, s_ironManFirst + 1, ironManScroller);
            continue;
        }
#endif
        if (key == INPUT_KEY_VIRTUAL + VK_UP) {
            QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            cursor--;
            step = -1;
            if (cursor < 0) {
                cursor = LOAD_SLOT_COUNT;
            }
            continue;
        }
        if (key == INPUT_KEY_VIRTUAL + VK_DOWN) {
            QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            cursor++;
            step = 1;
            if (cursor > LOAD_SLOT_COUNT) {
                cursor = 0;
            }
            continue;
        }
        if (key == MI_PageChanged || key == MI_Escape || key == INPUT_KEY_REGION + LOAD_SLOT_COUNT) {
            PlayMenuSound(MNS_Back);
            break;
        }
        int slot = key - INPUT_KEY_REGION;
        if (slot < 0 || slot > LOAD_SLOT_COUNT - 1) {
            continue;
        }
        PlayUiSound(UIS_ButtonClick);
        if (standalone) {
            g_commandLineSaveFile = slots[slot].saveName;
            loaded = true;
            break;
        }
        g_textFormatter.SetText("You will lose all unsaved progress in the current game. Are you sure?\n Yes \n No\n");
        WordWrap(48, 0);
        g_clickRegionCount = 0;
        if (ShowMessageBox(g_hudWidth / 4, g_hudHeight / 4 | 1, "pauseMenuBG.dds", 0, MESSAGE_BOX_NO_TIMEOUT, NULL,
                                  NULL, -1, 0, 0) == 0) {
            LoadSavedGame(NULL, slots[slot].saveName.m_chars, 0, true, NULL);
            PrepareSailing(g_gameFlags, true);
#ifdef PIRATES_PVP
            // The pause-menu load set a different character: hand it to the session, so STATUS carries the new
            // save's identity (the menu flows' PvpSyncIdentity ran before their deferred loads).
            PvpSyncIdentity();
#endif
            loaded = true;
            break;
        }
    }
#ifdef PIRATES_MODERN
    if (ironManScroller != NULL) {
        g_pPauseMenu->m_widgets->RemoveWidget(ironManScroller);
        ironManScroller->GetParent()->DetachChild(ironManScroller);
    }
    if (ownInterface) {
        delete g_pInterface;
        g_pInterface = NULL;
    }
#endif
    if (standalone) {
        FreeMenuFonts();
    }
    g_clickRegionCount = 0;
    return loaded;
}

bool RunSaveGamePage(bool standalone)
{
    SaveSlotInfo slots[SAVE_SLOT_COUNT];
    int cursor = -1;
    int lastCursorX = -1;
    int lastCursorY = -1;
    bool saved = false;
    if (standalone) {
        for (int i = 0; i < 3; i++) {
            LoadMenuFont(i);
        }
    }
    for (int i = 0; i < SAVE_SLOT_COUNT; i++) {
        slots[i] = ReadSaveSlot(i);
    }
#ifdef PIRATES_MODERN
    SetSlotLinePitch(SAVE_SLOT_COUNT + 1, standalone);
#endif
    SceneModelPtr xMark = new SceneModel("xMark.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    SceneModelPtr townIcon = new SceneModel("townicon_0.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0,
                                            0);
#ifdef PIRATES_MODERN
    PadLegendScope legend(NULL);
#endif
    for (;;) {
        g_clickRegionCount = 0;
        if (g_bQuitting) {
            break;
        }
#ifdef PIRATES_MODERN
        // The pad has no pointer: while it is the device in use the cursor starts on the first slot.
        if (cursor == -1 && IsLastInputGamepad()) {
            cursor = 0;
        }
#endif
        DrawSlotPageFrame(standalone, "Save");
        if (cursor != -1 && cursor >= 0 && cursor <= SAVE_SLOT_COUNT) {
            int line = cursor == SAVE_SLOT_COUNT ? SAVE_SLOT_COUNT + 1 : cursor;
            DrawSlotCursorBar(line);
            if (line >= 0 && line < SAVE_SLOT_COUNT) {
                if (!slots[line].used) {
                    g_textFormatter.SetText("Empty Slot");
                    DrawHudText(NULL, g_strBuffer, g_hudWidth / 2 - 32, g_hudHeight * 2 / 3 + 16, 100,
                                0xffffffff, HUD_ALIGN_LEFT, -1, 0);
                } else {
                    DrawSaveSlotDetails(slots[line], townIcon);
                }
            }
        }
        int line;
        for (line = 0; line < SAVE_SLOT_COUNT; line++) {
            unsigned int colour = cursor == line ? MENU_GOLD_COLOUR : 0xffffffff;
            DrawSceneModelScaled(&g_menuBulletDownModel, g_hudWidth / 9 - 12, GetSlotLineY(line) + 10, 12.0f);
            const char* text;
            if (!slots[line].used && line != SAVE_SLOT_COUNT - 1) {
                text = g_textFormatter.SetText("Empty Slot");
            } else {
                text = slots[line].saveName.m_chars;
            }
            DrawHudText(NULL, text, g_hudWidth / 9, GetSlotLineY(line), GetSlotLineSize(), colour, HUD_ALIGN_LEFT, -1,
                        0);
            AddClickRegion(line, g_hudWidth / 9 - g_hudWidth / 2 / 2, GetSlotLineY(line),
                           g_hudWidth / 9 - g_hudWidth / 2 / 2 + g_hudWidth / 2,
                           GetSlotLineY(line) + GetSlotLinePitch());
        }
        DrawSlotPageCancelAndMap(line + 1, SAVE_SLOT_COUNT, cursor == SAVE_SLOT_COUNT ? MENU_GOLD_COLOUR : 0xffffffff,
                                 xMark);
        int hit = HitTestClickRegions(g_cursorX, g_cursorY);
#ifdef PIRATES_MODERN
        // While the pad is the device in use the mouse's resting place does not take the cursor from it.
        if (UsePadPrompts()) {
            lastCursorX = g_cursorX;
            lastCursorY = g_cursorY;
        }
#endif
        if (lastCursorX != g_cursorX || lastCursorY != g_cursorY) {
            lastCursorX = g_cursorX;
            lastCursorY = g_cursorY;
            if (hit != -1 && hit != cursor) {
                QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            }
            cursor = hit;
        }
#ifdef PIRATES_MODERN
        legend.Set(cursor < 0 || cursor >= SAVE_SLOT_COUNT ? "<A> Select   <B> Back"
                   : slots[cursor].used                    ? "<A> Save   <Y> Delete   <B> Back"
                                                           : "<A> Save   <B> Back");
#endif
        int key = GetSlotPageInput(standalone);
        if (key == MI_Enter && cursor != -1) {
            key = cursor + INPUT_KEY_REGION;
        }
#ifdef PIRATES_MODERN
        if (IsDeleteSaveKey(key) && cursor >= 0 && cursor < SAVE_SLOT_COUNT && slots[cursor].used) {
            if (AskAndDeleteSave(slots[cursor])) {
                PlayMenuSound(MNS_ButtonClick);
                slots[cursor] = ReadSaveSlot(cursor);
            }
            continue;
        }
#endif
        if (key == INPUT_KEY_VIRTUAL + VK_UP) {
            QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            if (--cursor < 0) {
                cursor = SAVE_SLOT_COUNT;
            }
            continue;
        }
        if (key == INPUT_KEY_VIRTUAL + VK_DOWN) {
            QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            if (++cursor > SAVE_SLOT_COUNT) {
                cursor = 0;
            }
            continue;
        }
        if (key == MI_PageChanged || key == MI_Escape || key == INPUT_KEY_REGION + SAVE_SLOT_COUNT) {
            PlayMenuSound(MNS_Back);
            break;
        }
        int slot = key - INPUT_KEY_REGION;
        if (slot < 0 || slot > SAVE_SLOT_COUNT - 1) {
            continue;
        }
        PlayUiSound(UIS_ButtonClick);
        if (standalone) {
            g_commandLineSaveFile = slots[slot].saveName;
            saved = true;
            break;
        }
        slots[slot].saveName.Unlock();
        if (SaveGame(slots[slot].saveName.m_chars, "pauseMenuBG.dds", true)) {
            saved = true;
            break;
        }
    }
    if (standalone) {
        FreeMenuFonts();
    }
    g_clickRegionCount = 0;
    return saved;
}
