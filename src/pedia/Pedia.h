#ifndef PEDIA_PEDIA_H
#define PEDIA_PEDIA_H

#include <NiCamera.h>
#include <NiMatrix3.h>
#include <NiObject.h>
#include <NiPoint3.h>
#include <NiTArray.h>
#include <NiTMap.h>

#include "core/String.h"
#include "core/TextFile.h"
#include "menu/PauseMenu.h"
#include "render/SceneModel.h"
#include "ui/FxWidgets.h"

// The Pirate-O-Pedia, the in-game encyclopedia: one object, g_pedia, built at start-up and alive for the whole
// run. Its text is opedia<language suffix>.txt: a line "%Title" starts an article and the lines up to the next
// such line are its text; lines starting with ';' are comments. A title that ends in PEDIA_TITLE_MARK is an
// article the alphabetical index does not list (the maps to the ports, the easter eggs).
#ifdef PIRATES_DC
// The Director's Cut adds an add-on file, opedidc<language suffix>.txt, found through the asset index like the
// base file's (a custom\ copy overrides a pack's): its articles join the index, and its article of a title the
// base file also has stands in place of it. A game without the file keeps the base file's pedia alone.
#endif
//
// The pedia's units: pedia/PediaIndex (the object's life, the titles and the article text), PediaNavigation,
// PediaText, PediaPages (the screen loop, the index page, the article page's layout), PediaScreen.

const char PEDIA_TITLE_MARK = '%';
const char PEDIA_COMMENT_MARK = ';';

// The page the screen loop opens next (Pedia::m_nextPage).
enum ePediaPage {
    PEDIA_PAGE_NONE = -1,
    PEDIA_PAGE_INDEX = 0,
    PEDIA_PAGE_ARTICLE = 1,
};

// What a history entry (Pedia::m_history) holds: an index page at a letter, an index page from a title on, an
// article.
enum ePediaHistoryKind {
    PEDIA_HISTORY_LETTER = 0,
    PEDIA_HISTORY_INDEX_TITLE = 1,
    PEDIA_HISTORY_ARTICLE = 2,
};

// The click regions of the navigation buttons. The page's links follow them, from PEDIA_FIRST_LINK on: a link's
// region id is its index in Pedia::m_links.
enum ePediaRegion {
    PEDIA_REGION_BACK = 0,
    PEDIA_REGION_FORWARD = 1,
    PEDIA_REGION_INDEX = 2,
    PEDIA_REGION_LEFT = 3,
    PEDIA_REGION_RIGHT = 4,
    PEDIA_FIRST_LINK = 5,
};

// The navigation buttons' slots among the pause menu's buttons.
enum ePediaButton {
    PEDIA_BUTTON_BACK = PAUSE_MENU_PAGE_BUTTONS,
    PEDIA_BUTTON_FORWARD,
    PEDIA_BUTTON_INDEX,
    PEDIA_BUTTON_LEFT,
    PEDIA_BUTTON_RIGHT,
};

// What an article's picture is, by its file's extension.
enum ePediaPictureKind {
    PEDIA_PICTURE_OTHER = 0,
    PEDIA_PICTURE_MODEL = 1,    // .nif, .kfm: a model turned to the picture's angles
    PEDIA_PICTURE_TEXTURE = 2,  // .dds: a rectangle of the texture
};

// The index page's columns of titles.
const int PEDIA_INDEX_COLUMNS = 4;
// The text size (percent) of the article's text and the index page's titles.
const int PEDIA_TEXT_SIZE = 67;
// The page's margins, in the interface's 640 units.
const int PEDIA_PAGE_LEFT = 42;
const int PEDIA_PAGE_RIGHT = 598;

// A hash map from strings to values. The map's keys are String pointers; with m_bCopy the map keeps its own copy of
// each key and frees it, otherwise it keeps the caller's pointer.
template <class TVAL>
class StringKeyMap : public NiTMap<String*, TVAL> {
public:
    StringKeyMap(unsigned int hashSize = 37, bool caseSensitive = true, bool copy = true)
        : NiTMap<String*, TVAL>(hashSize), m_bCaseSensitive(caseSensitive), m_bCopy(copy) {
    }
    virtual ~StringKeyMap() {
        if (m_bCopy) {
            for (unsigned int i = 0; i < this->m_uiHashSize; i++) {
                NiTMapItem<String*, TVAL>* item = this->m_ppkHashTable[i];
                while (item != NULL) {
                    String* key = item->m_key;
                    item = item->m_pkNext;
                    delete key;
                }
            }
        }
    }

    virtual unsigned int KeyToHashIndex(String* key) const {
        unsigned int hash = 0;
        const char* c = key->m_chars;
        if (c != NULL) {
            while (*c != '\0') {
                hash = hash * 33 + *c;
                c++;
            }
        }
        return hash % this->m_uiHashSize;
    }
    virtual bool IsKeysEqual(String* key1, String* key2) const {
        if (m_bCaseSensitive) {
            return strcmp(key1->m_chars, key2->m_chars) == 0;
        }
        return _stricmp(key1->m_chars, key2->m_chars) == 0;
    }
    virtual void SetValue(NiTMapItem<String*, TVAL>* item, String* key, TVAL val) {
        if (m_bCopy) {
            item->m_key = new String(*key);
        } else {
            item->m_key = key;
        }
        item->m_val = val;
    }
    virtual void ClearValue(NiTMapItem<String*, TVAL>* item) {
        if (m_bCopy) {
            delete item->m_key;
        }
    }

    bool m_bCaseSensitive;
    bool m_bCopy;
};

// One title in a list of titles, linked both ways. Deleting a node deletes the nodes after it.
struct PediaTopic {
    PediaTopic() : m_next(NULL), m_prev(NULL) {
    }
    ~PediaTopic() {
        if (m_next != NULL) {
            delete m_next;
            m_next = NULL;
        }
    }

    String m_title;
    PediaTopic* m_next;
    PediaTopic* m_prev;
};

// A title (or an index letter) and a number: one of the page's links and its click region's id, or a page in the
// history (the number is then an ePediaHistoryKind).
struct PediaLink {
    // Called, not inlined, at most of the original's call sites.
    __declspec(noinline) void Set(String newText, int newValue) {
        text = newText;
        value = newValue;
    }
    void Clear() {
        text.Clear();
        value = -1;
    }

    String text;
    int value;
};

// Where and how the article's picture is shown. The numbers come from the article's picture line (Pedia::ReadPicture):
// a texture's are the rectangle of the texture to show, which the layout then replaces with the place on the page;
// a model's are its size, its offset, the scale, its angles in degrees and its animation. Reset (in PediaScreen)
// puts it back to nothing shown.
struct PediaPicture {
    void Reset();

    int left;
    int top;
    int width;
    int height;
    float scale;
    int offset[3];          // a model's, from its place on the page: across, up, and a third DrawArticle does not use
    int angles[3];          // degrees
    int animation;          // -1 when reset: the model's own
#ifdef PIRATES_MODERN
    double startTime;       // ms, GetElapsedTimeMs when the picture was read (exact: the model's animation clock)
#else
    int startTime;          // ms, GetElapsedTimeMs when the picture was read
#endif
    NiPoint3 rootPosition;  // the model's "Bip01 NonAccum" (or "Bip01 Pelvis") node's world position
    NiObjectPtr object;
    NiMatrix3 rotation;
};

// The tags of an article's text: <B>...</B> bold, <C:colour>...</C> a colour by name (pedia/PediaText's
// ParseColour), <L:title>...</L> a link to the article. A tag starting with '/' closes the last one opened.
enum ePediaTag {
    PEDIA_TAG_NONE = -1,
    PEDIA_TAG_BOLD = 0,
    PEDIA_TAG_LINK = 1,
    PEDIA_TAG_COLOUR = 2,
};

// The colour links are drawn in, and the selected link's.
const unsigned int PEDIA_LINK_COLOUR = MENU_GOLD_COLOUR;
const unsigned int PEDIA_SELECTED_LINK_COLOUR = 0xffff0000;

// A tag that is open: its text starts at start in the line being drawn (0 on the lines after the first).
struct PediaStyle {
    // Called, not inlined, where the original copies a style.
    __declspec(noinline) PediaStyle& operator=(const PediaStyle& other) {
        kind = other.kind;
        start = other.start;
        link = other.link;
        return *this;
    }

    int kind;      // ePediaTag
    int start;
    String link;   // a link's title
};

// The tags open while the article's lines are drawn, the last opened on top; emptied every frame. In the original it
// has a vtable of its own (its destructor is its only virtual function).
const unsigned int PEDIA_STYLE_CAPACITY = 10;

class PediaStyleStack {
public:
    PediaStyleStack() : m_count(0) {
    }
    virtual ~PediaStyleStack() {
        m_count = 0;
    }

    PediaStyle m_entries[PEDIA_STYLE_CAPACITY];
    unsigned int m_count;
};

const int PEDIA_HISTORY_SIZE = 200;
const int PEDIA_LINK_MAX = 200;
// The size PediaIndex's Init gives m_lines.
const unsigned int PEDIA_LINES_INITIAL_SIZE = 1024;

class Pedia {
public:
    Pedia();
    ~Pedia();

    // pedia/PediaIndex
    void Init();
    void Open();
    void Close();
    bool HasCursorMoved();
    void LoadTitles();
#ifdef PIRATES_DC
    void LoadAddonTitles();
#endif
    String ReadArticle(String title);
    String FindArticleTitle(String title);
    String FindTitle(String title);

    // pedia/PediaPages
    void Run();
    int GetScrollLine();
    void SetUpPictureCamera();
    void AddScrollbar();
    void RemoveScrollbar();
    void PlacePicture();
    void AddNavigationButtons();
    void LayOutText(String text);
    void ReadPicture(const String& text, int* start, int* end);
    void RunIndex();
    void OpenIndex();
    void CloseIndex();
    void LayOutIndex();
    void SortTopics();
    void BuildIndexPage();

    // pedia/PediaNavigation
    void DrawNavigationLabel();
    void ShowNext(int page);
    void ShowPrevious(int page);
    String GetNextTopic(int page);
    String GetPreviousTopic(int page);
    void ClearHistory();
    void PushHistory(String topic, int kind);
    void ApplyHistoryMove(int page);
    void HistoryForward();
    void HistoryBack();
    void ScrollDown(int steps);
    void ScrollUp(int steps);

    // pedia/PediaText
    void RunArticle(String title);
    bool HasArticle(String title);
    void OpenArticle(String title);
    void CloseArticle();
    void DrawArticle();
    void PushStyle(const String& tag, unsigned int* colour, int start);
    void DrawStyledText(int end, const PediaStyle& style, unsigned int* colour, const String& line, int* x, int* y);
    bool DrawTaggedText(String line, int* pos, int* end, int* x, int* y);
    void HandleArticleInput(int input);

    // pedia/PediaScreen: the index page's drawing and input. Its links are m_links from PEDIA_FIRST_LINK: the letters
    // across the top, then the titles column by column, GetTopicsPerColumn() to a column.
    void HandleIndexInput(int input);
    void DrawIndex();
    void SelectRightLink();
    void SelectLeftLink();
    void SelectUpperLink();
    void SelectLowerLink();
    void SelectFirstLink();
    int GetIndexRow(int link);
    int GetIndexColumn(int link);
    int GetLetterColumn(int link);
    int GetColumnLetter(int column);
    void RefreshSelectedLink();

    // The index in m_links of the page's link with the region id, -1 for none.
    __forceinline int FindLink(int value) const {
        for (int i = PEDIA_FIRST_LINK; i < m_linkCount; i++) {
            if (m_links[i].value == value) {
                return i;
            }
        }
        return -1;
    }

    // The article's lines that fit on the page at once.
    int GetLinesPerPage() const {
        return 620 / (int)m_lineHeight / 2;
    }
    // The scrollbar's positions for the article (none when it fits on the page).
    int GetScrollRange() const {
        return (m_lineCount - GetLinesPerPage()) * 2 + 4;
    }
    // The titles in one of the index page's columns.
    int GetTopicsPerColumn() const {
        return 280 / (int)m_lineHeight;
    }

    bool m_bOpen;
    TextFileStream m_file;                 // the pedia's text, open from Init on
    StringKeyMap<int> m_titlePositions;    // lower-case title -> the file position after its title line
    NiTArray<String> m_titles;             // as written, in file order
#ifdef PIRATES_DC
    TextFileStream m_addonFile;            // the add-on's text, open while the pedia is open
    StringKeyMap<int> m_addonPositions;    // its lower-case title -> its position after the title line
#endif
    PediaTopic* m_topics;                  // an empty head node, then m_titles' titles in order
    NiCameraPtr m_spCamera;                // the article's model picture is seen through it
    int m_nextPage;                        // ePediaPage
    String m_currentTopic;                 // the index letter or title the index page starts at; the article's title
    bool m_bOwnsWidgetLibrary;             // Open made g_pInterface, so Close deletes it
    int m_lastCursorX;
    int m_lastCursorY;
    PediaLink m_history[PEDIA_HISTORY_SIZE];  // a ring
    int m_historyPos;                      // -1 for none
    int m_historyFirst;
    int m_historyLast;
    int m_historyMove;                     // 1 forward, 0 back: ApplyHistoryMove opens m_historyPos; -1 for none
    bool m_bRecordHistory;                 // false while a history move opens its page: PushHistory skips it
    int m_linkCount;
    PediaLink m_links[PEDIA_LINK_MAX];     // the page's links, by click region id
    PediaLink m_selectedLink;              // the link the keys or the mouse picked (its region id; -1 for none)
#ifdef PIRATES_MODERN
    String m_padIndexTopic;                // the article the pad's B left, selected on the index it goes back to
#endif
    NiPointer<FxScrollbar> m_spScrollbar;  // the article's, when it does not fit on the page
    SceneModelPtr m_spPictureModel;
    int m_pictureKind;                     // ePediaPictureKind
    PediaPicture m_picture;
    bool m_bIndexShown;
    String m_letters;                      // the alphabet of the index, "ABC...Z" through the text formatter
    String m_spacedLetters;                // the same, a space between letters
    int m_letterCount;
    int m_sortedTopicCount;
    int m_pageTopicCount;
    PediaTopic* m_sortedTopics;            // an empty head node, then the listed titles in alphabetical order
    PediaTopic* m_pageTopics;              // an empty head node, then the index page's headings and titles
    bool m_bArticleShown;
    String m_articleTitle;
    NiTArray<String> m_lines;              // the article's text broken into lines
    int m_lineCount;
    float m_lineHeight;                    // in the interface's units, at the article's text size
    SceneModelPtr m_spArticleOverlay;      // PediaAlpha2.dds over the whole screen, drawn after the picture
    PediaStyleStack m_styles;
};

extern Pedia g_pedia;

void GetPediaFileName(String* path);
#ifdef PIRATES_DC
// The Director's Cut add-on's text: opedidc<language suffix>.txt, found through the asset index.
void GetPediaAddonFileName(String* path);
#endif

#endif
