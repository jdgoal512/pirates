#include "pedia/Pedia.h"

#include <string.h>

#include "core/TextFormat.h"
#include "game/GameGlobals.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#include "pedia/PediaNavigation.h"
#include "pedia/PediaScreen.h"
#include "ui/FxWidgets.h"

Pedia g_pedia;

Pedia::Pedia() {
    m_topics = NULL;
    m_sortedTopics = NULL;
    m_pageTopics = NULL;
    m_bOpen = false;
    m_bOwnsWidgetLibrary = false;
}

Pedia::~Pedia() {
    m_spCamera = NULL;
    m_lineCount = 0;
    m_spPictureModel = NULL;
    m_pictureKind = PEDIA_PICTURE_OTHER;
    m_picture.Reset();
    m_bOpen = false;
    m_bArticleShown = false;
    m_linkCount = 0;
    m_selectedLink.text.Clear();
    m_selectedLink.value = -1;
    m_letters.Clear();
    m_spacedLetters.Clear();
    if (m_topics != NULL) {
        delete m_topics;
        m_topics = NULL;
    }
}

void Pedia::Init() {
    m_spCamera = NULL;
    m_lineCount = 0;
    m_lines.SetSize(PEDIA_LINES_INITIAL_SIZE);
    m_pictureKind = PEDIA_PICTURE_OTHER;
    m_spPictureModel = NULL;
    m_picture.Reset();
    m_bOpen = false;
    m_bArticleShown = false;
    m_linkCount = 0;
    m_selectedLink.text.Clear();
    m_selectedLink.value = -1;
    m_lastCursorX = -1;
    m_lastCursorY = -1;
    LoadTitles();
    g_textFormatter.SetText("ABCDEFGHIJKLMNOPQRSTUVWXYZ");
    m_letters = g_strBuffer;
    m_currentTopic.AssignChar(m_letters.m_chars[0]);
    m_letterCount = m_letters.Length();
    g_textFormatter.SetText("A B C D E F G H I J K L M N O P Q R S T U V W X Y Z");
    m_spacedLetters = g_strBuffer;
}

void Pedia::Open() {
    String path;
    GetPediaFileName(&path);
    if (m_file.OpenText(path.m_chars, FM_Read, FF_None, 0) == FR_Ok) {
#ifdef PIRATES_DC
        // The add-on, when the game has one: ReadArticle reads its articles from it while the pedia is open.
        String addonPath;
        GetPediaAddonFileName(&addonPath);
        if (m_addonFile.OpenText(addonPath.m_chars, FM_Read, FF_None, 0) != FR_Ok) {
            m_addonPositions.RemoveAll();
        }
#endif
        if (g_pInterface == NULL) {
            m_bOwnsWidgetLibrary = true;
            g_pInterface = new FInterface;
            g_pInterface->m_widgets = g_pPauseMenu->m_widgets;
        } else {
            m_bOwnsWidgetLibrary = false;
        }
        ClearHistory();
        m_currentTopic.AssignChar(m_letters.m_chars[0]);
        m_bOpen = true;
        m_nextPage = PEDIA_PAGE_INDEX;
        SortTopics();
    }
}

void Pedia::Close() {
    if (m_bOwnsWidgetLibrary && g_pPauseMenu != NULL && g_pInterface != NULL) {
        delete g_pInterface;
        g_pInterface = NULL;
    }
    m_bOpen = false;
    ClearHistory();
    FlushInput();
    m_file.Close();
#ifdef PIRATES_DC
    m_addonFile.Close();
#endif
    if (m_sortedTopics != NULL) {
        delete m_sortedTopics;
        m_sortedTopics = NULL;
    }
}

void GetPediaFileName(String* path) {
#ifdef PIRATES_DC
    if (IsDcEnabled(DC_Venice)) {
        *path = "opediv" + g_textFormatter.GetLanguageCode() + ".txt";  // Pak9: with the Venice entry
        // Pak9 ships it for English alone; another language would find nothing there and the pedia would not open,
        // so the base file takes over.
        if (AssetExists(path->m_chars)) {
            return;
        }
    }
#endif
    *path = "opedia" + g_textFormatter.GetLanguageCode() + ".txt";
}

#ifdef PIRATES_DC
// The add-on's text, found through the asset index like the base file's: a custom\opedidc<language suffix>.txt
// overrides a pack's copy.
void GetPediaAddonFileName(String* path) {
    *path = "opedidc" + g_textFormatter.GetLanguageCode() + ".txt";
}
#endif

bool Pedia::HasCursorMoved() {
    if (m_lastCursorX == g_cursorX && m_lastCursorY == g_cursorY) {
        return false;
    }
    return true;
}

void Pedia::LoadTitles() {
    String path;
    String line;
    String title;
    GetPediaFileName(&path);
    TextFileStream* file = &m_file;
    if (file->OpenText(path.m_chars, FM_Read, FF_None, 0) == FR_Ok) {
        m_titles.RemoveAll();
        m_titlePositions.RemoveAll();
        if (m_topics != NULL) {
            delete m_topics;
            m_topics = NULL;
        }
        m_topics = new PediaTopic;
        PediaTopic* last = m_topics;
        do {
            if (file->ReadLineNarrow(&line) != 0 && line.Length() != 0 &&
                line.m_chars[0] == PEDIA_TITLE_MARK) {
                title = line.Mid(1, line.Length() - 1);
                m_titles.Add(title);
                _strlwr(title.m_chars);
                m_titlePositions.SetAt(&title, file->Seek(0, FILE_CURRENT));
                last->m_next = new PediaTopic;
                last->m_next->m_prev = last;
                last = last->m_next;
                last->m_title = title;
            }
        } while (!file->AtEnd());
        file->Close();
    }
#ifdef PIRATES_DC
    LoadAddonTitles();
#endif
}

#ifdef PIRATES_DC
// The add-on's titles: its articles join the index, and the one of a title the base file also has stands in place
// of it (m_addonPositions; ReadArticle looks there first). A game without the add-on file keeps the base file's
// pedia alone.
void Pedia::LoadAddonTitles() {
    String path;
    String line;
    String title;
    GetPediaAddonFileName(&path);
    m_addonPositions.RemoveAll();
    if (m_addonFile.OpenText(path.m_chars, FM_Read, FF_None, 0) != FR_Ok) {
        return;
    }
    if (m_topics == NULL) {
        // The base file had none of its own to build on.
        m_topics = new PediaTopic;
    }
    PediaTopic* last = m_topics;
    while (last->m_next != NULL) {
        last = last->m_next;
    }
    do {
        if (m_addonFile.ReadLineNarrow(&line) != 0 && line.Length() != 0 &&
            line.m_chars[0] == PEDIA_TITLE_MARK) {
            title = line.Mid(1, line.Length() - 1);
            String lower = title;
            _strlwr(lower.m_chars);
            m_addonPositions.SetAt(&lower, m_addonFile.Seek(0, FILE_CURRENT));
            // A title the base file does not have joins the index; one it has is overridden here alone.
            int position;
            if (!m_titlePositions.GetAt(&lower, position)) {
                m_titles.Add(title);
                last->m_next = new PediaTopic;
                last->m_next->m_prev = last;
                last = last->m_next;
                last->m_title = lower;
            }
        }
    } while (!m_addonFile.AtEnd());
    m_addonFile.Close();
}
#endif

// The text of an article, its lines each ending in a newline and the comment lines left out; the hidden article of
// that title when there is one.
String Pedia::ReadArticle(String title) {
    String text;
    String line;
    String key;
    String hiddenKey;
    key = title;
    _strlwr(key.m_chars);
    hiddenKey = key + PEDIA_TITLE_MARK;
    int position;
    TextFileStream* file = &m_file;
#ifdef PIRATES_DC
    // The add-on's article of that title, when it has one, stands in place of the base file's.
    if (m_addonPositions.GetAt(&hiddenKey, position) || m_addonPositions.GetAt(&key, position)) {
        file = &m_addonFile;
    } else
#endif
    if (!m_titlePositions.GetAt(&hiddenKey, position)) {
#ifdef PIRATES_BUGFIX
        // A title the file does not have has no article; the original read from an uninitialised position.
        if (!m_titlePositions.GetAt(&key, position)) {
            return text;
        }
#else
        m_titlePositions.GetAt(&key, position);
#endif
    }
    file->Seek(0, FILE_BEGIN);
    file->Seek(position, FILE_BEGIN);
    text.Clear();
    do {
        file->ReadLineNarrow(&line);
        if (line.Length() != 0 && line.m_chars[0] == PEDIA_TITLE_MARK) {
            break;
        }
        if (line.Length() == 0) {
            text.Append("\n", 1);
        } else if (line.m_chars[0] != PEDIA_COMMENT_MARK) {
            text += line + "\n";
        }
    } while (!file->AtEnd());
    if (text.Length() != 0) {
        text.TrimEnd("\n");
        text += "\n";
    }
    return text;
}

// The title as the pedia writes it, found ignoring case; the hidden article's title when there is one, else "".
String Pedia::FindArticleTitle(String title) {
    String found;
    found.Clear();
    for (unsigned int i = 0; i < m_titles.GetSize(); i++) {
        if (_stricmp(title.m_chars, m_titles.GetAt(i).m_chars) == 0) {
            found = m_titles.GetAt(i);
            break;
        }
    }
    title = title + PEDIA_TITLE_MARK;
    for (unsigned int i = 0; i < m_titles.GetSize(); i++) {
        if (_stricmp(title.m_chars, m_titles.GetAt(i).m_chars) == 0) {
            found = m_titles.GetAt(i);
            break;
        }
    }
    return found;
}

// The title as the pedia writes it, found ignoring case, or "".
String Pedia::FindTitle(String title) {
    int count = m_titles.GetSize();
    for (int i = 0; i < count; i++) {
        if (_stricmp(m_titles.GetAt(i).m_chars, title.m_chars) == 0) {
            return m_titles.GetAt(i);
        }
    }
    return "";
}
