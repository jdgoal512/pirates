#include "ui/MapScreen.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <NiPalette.h>
#include <NiPixelData.h>
#include <NiSourceTexture.h>

#include "audio/AudioControl.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "battle/BattleShipMotion.h"
#include "core/Angles.h"
#include "core/AssetIndex.h"
#include "core/MathUtil.h"
#include "core/String.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/CityEconomy.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#include "platform/MovieAndGamepad.h"
#include "quest/VillainQuests.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/HudPanel.h"
#include "render/InterfaceTexture.h"
#include "render/SceneModel.h"
#include "render/Sky.h"
#include "render/Widescreen.h"
#include "town/TownGossip.h"
#include "ui/FFont.h"
#include "ui/FxWidgets.h"
#include "ui/LogScreen.h"
#include "ui/MessageBox.h"
#ifdef PIRATES_MODERN
#include "ui/PadLegend.h"
#include "ui/RegionFocus.h"
#endif
#include "ui/StatusScreen.h"

// The map image: the world (MAP_WIDTH x MAP_HEIGHT lo) is drawn s_mapImageWidth x s_mapImageHeight pixels at
// (s_mapImageLeft, s_mapImageTop), north up.
static const int s_mapImageWidth = 800;
static const int s_mapImageHeight = 640;
static const int s_mapImageLeft = 100;
static const int s_mapImageTop = 5;
// The screen units a map view spans at zoom 1, and the HUD band at the bottom it leaves out.
static const int s_mapViewWidth = 1024;
static const int s_mapViewHeight = 646;
static const int s_mapViewBottomBand = 40;

// The CaribbeanMap<zoom>.bmp files: 8 bits a pixel, bottom row first; a 1024 x s_mapViewHeight window of one is
// copied into the map texture.
static const int s_mapTextureSize = 1024;
static const int s_mapBitmapColours = 256;
#if defined(PIRATES_MODERN) && WIDESCREEN_WIDE_MAP
// Widescreen: the map view reaches past the 640 layout's sides on a wide screen ("Wider IMO", DECISIONS.md), by up
// to s_mapWideMarginMax bitmap pixels a side; the texture is wide enough for that.
static const int s_mapWideMarginMax = 512;
static const int s_mapWideTextureWidth = s_mapTextureSize + 2 * s_mapWideMarginMax;
static int GetMapWideMarginPixels(int zoom);
#endif

static const int s_routeDashIntervalMs = 200;
static const int s_routeMaxDashes = 100000;
static const int s_routeDashSize = 150;
// A dash is drawn only this far (rough distance, screen units) from the previous one.
static const int s_routeDashSpacing = 12;
static const int s_routeIconSize = 50;
static const float s_routeFlagRotation = 8.3819032e-08f;
static const int s_routeTitleTop = 4;
static const int s_routeTitleHeight = 42;
static const int s_cityRouteTitleHeight = 44;
static const int s_routeTitleTextTop = 16;
static const unsigned int s_routeTitleShade = 0x80000000;
static const unsigned int s_routeLabelColour = 0xff000000;
// The zoom is about 200 / the length of the route (lo), 2 to 6; a route of length 0 counts as 100.
static const int s_routeZoomScale = 200;
static const int s_routeMinZoom = 2;
static const int s_routeMaxZoom = 6;
static const int s_routeLengthIfZero = 100;
// A route between cities is shown at zoom 6 up to this length (lo), at 4 up to the next, else at 2.
static const int s_cityRouteNear = 10;
static const int s_cityRouteMiddle = 50;

static const int s_pricesTitleSize = 100;
static const int s_pricesSize = 75;
static const int s_pricesRowHeight = 20;
static const float s_pricesIconSize = 30.0f;

// The route views' state, kept between ShowMap's frames.
static char s_mapRouteTitle[128];
static int s_mapRouteKind;
static int s_mapRouteDashCount;
static int s_mapRouteShip;
static int s_mapRouteFromCity = -1;  // -1 when no route is shown
static int s_mapRouteToCity = -1;
static int s_mapRouteDashTime = -1;
#ifdef PIRATES_MODERN
// The route's dashes grow by one every s_routeDashIntervalMs of game time, the time past it kept for the next. The
// original added at most one a frame and dropped what was past the interval, so they grew with the frame rate (a dash
// every 233 ms at 30 fps, 217 at 60, 201 at 144). A gap of more than a second (a new route, a pause) adds one and
// starts the count again.
static void StepRouteDashes() {
    // Whole ms: the dashes come 200 ms apart, the time past each kept.
    int elapsedMs = (int)g_currentScaledInputLogTimeMs - s_mapRouteDashTime;
    if ((unsigned int)elapsedMs <= (unsigned int)s_routeDashIntervalMs) {
        return;
    }
    if ((unsigned int)elapsedMs > 1000u + s_routeDashIntervalMs) {
        ++s_mapRouteDashCount;
        s_mapRouteDashTime = (int)g_currentScaledInputLogTimeMs;
        return;
    }
    while (g_currentScaledInputLogTimeMs - s_mapRouteDashTime > s_routeDashIntervalMs) {
        ++s_mapRouteDashCount;
        s_mapRouteDashTime += s_routeDashIntervalMs;
    }
}
#endif
static NameRecord s_mapRouteShipName;
static PathFinder* s_mapRoutes[MAP_ROUTE_COUNT];
static SceneModel* s_mapRouteDash;

// The map image, and the three bitmaps by zoom / 2 - 1.
struct MapBitmap {
    NiPalettePtr palette;
    int dataOffset;  // of the pixels in the file
    int width;
    int height;
};
static NiTexturePtr s_mapTexture;
static MapBitmap s_mapBitmaps[3];
static int s_mapImageZoom = -1;
static int s_mapImageLeftShown = -1;
static int s_mapImageTopShown = -1;

static MapLabelSet s_mapLabels[MAP_LABEL_SETS];

void FillInMinDistanceToCoastMap(int xPosLo, int yPosLo, int distance)
{
    signed char& cell = g_distFromLandMap[xPosLo * MAP_HEIGHT + yPosLo];
    if (cell > distance) {
        cell = (signed char)distance;
        if (distance != MAX_COAST_DISTANCE) {
            for (int direction = 0; direction < DIR_COUNT; ++direction) {
                int x = g_dirToXOffset[direction] + xPosLo;
                int y = g_dirToYOffset[direction] + yPosLo;
                if (x >= 0 && y >= 0 && x < MAP_WIDTH && y < MAP_HEIGHT && g_landCountMap[x * MAP_HEIGHT + y] < 1) {
                    FillInMinDistanceToCoastMap(x, y, distance + 1);
                }
            }
        }
    }
}

void InitializeMinDistFromCoastMap()
{
    memset(g_distFromLandMap, MAX_COAST_DISTANCE, sizeof(g_distFromLandMap));
    // The border cells are left out, so their neighbours need no bounds test here.
    for (int xPosLo = 1; xPosLo < MAP_WIDTH - 1; ++xPosLo) {
        for (int yPosLo = 1; yPosLo < MAP_HEIGHT - 1; ++yPosLo) {
            if (g_landCountMap[xPosLo * MAP_HEIGHT + yPosLo] >= 1) {
                g_distFromLandMap[xPosLo * MAP_HEIGHT + yPosLo] = 0;
                for (int direction = 0; direction < DIR_COUNT; ++direction) {
                    int x = g_dirToXOffset[direction] + xPosLo;
                    int y = g_dirToYOffset[direction] + yPosLo;
                    if (g_landCountMap[x * MAP_HEIGHT + y] < 1) {
                        FillInMinDistanceToCoastMap(x, y, 1);
                    }
                }
            }
        }
    }
}

bool IsMapPointUnderPauseMenu(int x, int y)
{
    if (y > 410) {
        return true;
    }
    if (GetRoughDistanceFromComponents(y - 358, x - 577) < 125) {
        return true;
    }
    if (GetRoughDistanceFromComponents(y - 396, x - 460) < 50) {
        return true;
    }
    if (GetRoughDistanceFromComponents(y - 428, x - 419) < 30) {
        return true;
    }
    return GetRoughDistanceFromComponents(y - 350, x - 473) < 30;
}

// A city's label value; past the label tables (Bermuda, DC) the values ResetMapLabels gives every city (2004
// 'bermuda_gaps': the original read the next zoom level's town 0).
#define MAP_LABEL(set, field, level, city, reset) ((city) < MAP_LABEL_CITIES ? (set).field[level][city] : (reset))

void GetCityDescription(int cityIndex)
{
    if ((g_cityStats[cityIndex].flags & (CF_DetailsKnown | CF_LocationKnown)) == 0 && (g_gameFlags & GF_DebugMode) == 0) {
        g_textFormatter.SetText("@CITYNAME is @ANATIONALITY city. ", g_cityNames[cityIndex],
                          g_cityStats[cityIndex].nation);
        if ((g_cityStats[cityIndex].flags & CF_ChangedHands) == 0 && cityIndex < MAJOR_CITY_COUNT) {
            g_textFormatter.AppendText("@UNIQUES", cityIndex);  // (the list has the original 44 entries)
            strcat(g_strBuffer, " ");
        }
    } else {
        eCityRank rank = GetCityRank(cityIndex);
        g_textFormatter.SetText("@CITYNAME is a @ECONOMY @NATIONALITY @CITYTYPE.", g_cityNames[cityIndex],
                          g_cityStats[cityIndex].wealthLevel / 50, g_cityStats[cityIndex].nation, rank);
        g_textFormatter.AppendText(" The town has a population of @NUM @URBAN.",
                             g_cityStats[cityIndex].populationLevel * 200,
                             g_cityStats[cityIndex].wealthLevel / 101 + g_cities[cityIndex].sophistication / 67 * 2);
        if (g_cityStats[cityIndex].garrisonLevel != 0) {
            g_textFormatter.AppendText(" The town garrison consists of @NUM soldiers. ",
                                 g_cityStats[cityIndex].garrisonLevel * 20);
        } else {
            g_textFormatter.AppendText(" There are no soldiers guarding the town. ");
        }
        if ((g_cityStats[cityIndex].flags & CF_ChangedHands) == 0 && cityIndex < MAJOR_CITY_COUNT) {
            g_textFormatter.AppendText("@UNIQUES", cityIndex);
        }
        #ifdef PIRATES_DC
        int upgrade = (g_cities[cityIndex].daughterBeauty + cityIndex) % DcUpgradeKinds();
#else
        int upgrade = (g_cities[cityIndex].daughterBeauty + cityIndex) % 8;
#endif
        String text;
        text = g_strBuffer;
        text.TrimEnd();
        strcpy(g_strBuffer, text.m_chars);
        g_textFormatter.AppendText(" The shipwright can supply @UPGRADE. ", upgrade);
    }
    if (g_cityStats[cityIndex].flags & CF_MetDaughter) {
        g_textFormatter.AppendText("The governor's daughter is @BEAUTY. ", g_cities[cityIndex].daughterBeauty & 3);
    }
    strcat(g_strBuffer, "\n");
}

#ifdef PIRATES_MODERN
// While alive, the HUD primitives take the map scroll's fraction of a HUD unit (MapPositionToScreen): the items drawn
// meanwhile move with the chart exactly.
struct MapItemSubShift {
    MapItemSubShift(int zoom, int originX, int originY)
    {
        double scrollX = (double)originX * g_hudWidth * zoom / s_mapViewWidth;
        double scrollY = (double)originY * (g_hudHeight - s_mapViewBottomBand) * zoom / s_mapViewHeight;
        g_hudDrawSubX = -(float)(scrollX - floor(scrollX));
        g_hudDrawSubY = -(float)(scrollY - floor(scrollY));
    }
    ~MapItemSubShift()
    {
        g_hudDrawSubX = 0.0f;
        g_hudDrawSubY = 0.0f;
    }
};

// The other way round, for what an overlay draws in a fixed place (a route's title box) among the map's items.
struct NoMapItemSubShift {
    NoMapItemSubShift() : m_savedX(g_hudDrawSubX), m_savedY(g_hudDrawSubY)
    {
        g_hudDrawSubX = 0.0f;
        g_hudDrawSubY = 0.0f;
    }
    ~NoMapItemSubShift()
    {
        g_hudDrawSubX = m_savedX;
        g_hudDrawSubY = m_savedY;
    }
    float m_savedX;
    float m_savedY;
};
#endif

bool MapPositionToScreen(int xPosMed, int yPosMed, int zoom, int originX, int originY, int* x, int* y)
{
    int mapX = ScaleToRange(xPosMed, 0, MAP_WIDTH * MED_PER_LO, s_mapImageWidth, s_mapImageLeft);
    int mapY = ScaleToRange(MAP_HEIGHT * MED_PER_LO - yPosMed, 0, MAP_HEIGHT * MED_PER_LO, s_mapImageHeight,
                            s_mapImageTop);
#ifdef PIRATES_MODERN
    // The chart scrolls by exactly zoom bitmap pixels an origin step (DrawMapImage), a fraction of a HUD unit's worth
    // the original's whole units could not follow: each item was truncated anew every frame, so the labels wobbled
    // against the chart while it scrolled. Each item keeps its own rounding (constant while scrolling) less the
    // scroll's whole units; the scroll's fraction is the HUD's sub-unit shift while the items are drawn
    // (MapItemSubShift).
    double scaleX = (double)g_hudWidth * zoom / s_mapViewWidth;
    double scaleY = (double)(g_hudHeight - s_mapViewBottomBand) * zoom / s_mapViewHeight;
    *x = (int)floor(mapX * scaleX + 0.5) - (int)floor(originX * scaleX);
    *y = (int)floor(mapY * scaleY + 0.5) - (int)floor(originY * scaleY);
#else
    *x = (mapX - originX) * g_hudWidth * zoom / s_mapViewWidth;
    *y = (mapY - originY) * (g_hudHeight - s_mapViewBottomBand) * zoom / s_mapViewHeight;
#endif
    return -(g_hudWidth / 2) <= *x && *x <= g_hudWidth * 3 / 2 && -(g_hudHeight / 2) <= *y
        && *y <= g_hudHeight * 3 / 2;
}

int DrawShipRouteOverlay(const MapView* view)
{
    int shipIndex = s_mapRouteShip;
#ifdef PIRATES_MODERN
    StepRouteDashes();
#else
    if ((unsigned int)(g_currentScaledInputLogTimeMs - s_mapRouteDashTime) > (unsigned int)s_routeDashIntervalMs) {
        ++s_mapRouteDashCount;
        s_mapRouteDashTime = g_currentScaledInputLogTimeMs;
    }
#endif
    if (s_mapRouteDashCount < 0) {
        s_mapRouteDashCount = 0;
    } else if (s_mapRouteDashCount > s_routeMaxDashes) {
        s_mapRouteDashCount = s_routeMaxDashes;
    }
    DrawMapRoutes(s_mapRouteDashCount, view);
#ifdef PIRATES_BUGFIX
    // The ship is read before the shipIndex != -1 test below: no ship, nothing to draw.
    if (shipIndex == -1) {
        return 0;
    }
#endif
    int x;
    int y;
    const Ship& s = g_ships[shipIndex];
    if (MapPositionToScreen(s.xPosHi / HI_PER_MED, s.yPosHi / HI_PER_MED, view->zoom, view->originX, view->originY,
                            &x, &y)) {
        if (s_mapRouteKind == SRK_EvilSpaniard) {
            DrawHudModelAt(&g_mapRouteVillainIcon, x, y, s_routeIconSize);
        } else if (shipIndex != -1) {
            DrawHudModel(&g_nationFlagIcons[s.nation], x, y, (float)s_routeIconSize, s_routeFlagRotation);
        }
        if (s_mapRouteTitle[0] != '\0') {
#ifdef PIRATES_MODERN
            // Widescreen: the interface's width in pixels (MeasureTextScaled); vanilla's window width, the same at
            // 4:3.
            int pixelWidth = GetInterfacePixelWidth();
            int size = pixelWidth * 100 / DESIGN_WIDTH;
            g_hudTextSize = 100;
            g_pCurrentFont = g_pDefaultFont;
            int width = (int)(g_interfaceWidth * MeasureText(g_pDefaultFont, s_mapRouteTitle, false) / pixelWidth
                              * size * 0.01f);
#else
            int size = g_windowWidth * 100 / DESIGN_WIDTH;
            g_hudTextSize = 100;
            g_pCurrentFont = g_pDefaultFont;
            int width = (int)(g_interfaceWidth * MeasureText(g_pDefaultFont, s_mapRouteTitle, false) / g_windowWidth
                              * size * 0.01f);
#endif
#ifdef PIRATES_MODERN
            NoMapItemSubShift fixedTitle;  // the title box stays put while the chart scrolls
#endif
            int left = g_hudWidth / 2 - width / 2 - 16;
            if (width + 32 > s_routeTitleHeight) {
                DrawDialogFrame(width + 32, s_routeTitleHeight, left, s_routeTitleTop);
            } else {
                DrawHudQuad(NULL, 0, 0, 0, 0, left, s_routeTitleTop, width + 32, s_routeTitleHeight, s_routeTitleShade,
                         0);
            }
            DrawHudText(NULL, s_mapRouteTitle, g_hudWidth / 2, s_routeTitleTextTop, g_hudTextSize,
                        0xffffffff, HUD_ALIGN_CENTRED, -1, 0);
        }
        switch (s_mapRouteKind) {
        case SRK_None:
            g_strBuffer[0] = '\0';
            break;
        case SRK_EvilSpaniard:
#ifdef PIRATES_DC
            g_textFormatter.SetText(IsDcEnabled(DC_VillainPools) ? "Evil Foreigner" : "Evil Spaniard");
#else
            g_textFormatter.SetText("Evil Spaniard");
#endif
            break;
        case SRK_Smuggler:
            g_textFormatter.SetText("Smuggler");
            break;
        case SRK_ShipName:
            g_textFormatter.SetText("@SHIPNAME", s_mapRouteShipName);
            break;
        }
        DrawHudText(NULL, g_strBuffer, x, y + 4, g_hudTextSize, s_routeLabelColour, HUD_ALIGN_CENTRED, -1,
                    0);
    }
    return 0;
}

void ShowShipRouteOnMap(const char* title, int shipIndex, int kind)
{
    char savedText[2048];
    strcpy(s_mapRouteTitle, title);
#ifdef PIRATES_BUGFIX
    // g_strBuffer holds up to 4096 characters.
    strncpy(savedText, g_strBuffer, sizeof(savedText) - 1);
    savedText[sizeof(savedText) - 1] = '\0';
#else
    strcpy(savedText, g_strBuffer);
#endif
    s_mapRouteKind = kind;
    s_mapRouteShipName.text = g_sTmpShipName.text.m_chars;
    s_mapRouteShipName.gender = g_sTmpShipName.gender;
    s_mapRouteShipName.plural = g_sTmpShipName.plural;
    const Ship& s = g_ships[shipIndex];
    s_mapRouteFromCity = s.startingCity;
    s_mapRouteToCity = s.destinationCity;
    s_mapRouteShip = shipIndex;
#ifdef PIRATES_BUGFIX
    // A ship without a starting city or a destination has no route between cities: g_cityStats[-1] would be read
    // for its length and for the centre. Measure and centre on the ship's end of it instead.
    int fromX = s.xPosHi / HI_PER_LO;
    int fromY = s.yPosHi / HI_PER_LO;
    int toX = fromX;
    int toY = fromY;
    if (s_mapRouteFromCity != -1) {
        fromX = g_cityStats[s_mapRouteFromCity].xPosLo;
        fromY = g_cityStats[s_mapRouteFromCity].yPosLo;
    }
    if (s_mapRouteToCity != -1) {
        toX = g_cityStats[s_mapRouteToCity].xPosLo;
        toY = g_cityStats[s_mapRouteToCity].yPosLo;
    }
    int length = GetRoughDistanceFromComponents(fromX - toX, fromY - toY);
#else
    int length = GetRoughDistanceBetweenCities(s_mapRouteToCity, s_mapRouteFromCity);
#endif
    if (length == 0) {
        length = s_routeLengthIfZero;
    }
    if (s_mapRouteToCity != -1) {
        const CityLocation& to = g_cityLocations[s_mapRouteToCity];
        FindMapRoute(1, s.xPosHi / HI_PER_LO, s.yPosHi / HI_PER_LO, to.xPosMed / MED_PER_LO,
                     to.yPosMed / MED_PER_LO);
    }
    if (s_mapRouteFromCity != -1 && s_mapRouteToCity != s_mapRouteFromCity) {
        const CityLocation& from = g_cityLocations[s_mapRouteFromCity];
        FindMapRoute(0, from.xPosMed / MED_PER_LO, from.yPosMed / MED_PER_LO, s.xPosHi / HI_PER_LO,
                     s.yPosHi / HI_PER_LO);
    }
    int zoom = s_routeZoomScale / (length + 1);
    g_strBuffer[0] = '\0';
    if (zoom < s_routeMinZoom) {
        zoom = s_routeMinZoom;
    } else if (zoom > s_routeMaxZoom) {
        zoom = s_routeMaxZoom;
    }
#ifdef PIRATES_BUGFIX
    ShowMap((fromX + toX) / 2, (fromY + toY) / 2, zoom, 0, DrawShipRouteOverlay, false, -1);
#else
    ShowMap((g_cityStats[s_mapRouteFromCity].xPosLo + g_cityStats[s_mapRouteToCity].xPosLo) / 2,
            (g_cityStats[s_mapRouteFromCity].yPosLo + g_cityStats[s_mapRouteToCity].yPosLo) / 2, zoom, 0,
            DrawShipRouteOverlay, false, -1);
#endif
    QueuePlaySound2D(S2D_Generic_IFBack, -1, -1, -1, NULL, -1.0f, -1);
    strcpy(g_strBuffer, savedText);
    s_mapRouteToCity = -1;
    s_mapRouteFromCity = -1;
}

int DrawCityRouteOverlay(const MapView* view)
{
    if (s_mapRouteTitle[0] != '\0') {
#ifdef PIRATES_MODERN
        // Widescreen: the interface's width in pixels (MeasureTextScaled); vanilla's window width, the same at 4:3.
        int pixelWidth = GetInterfacePixelWidth();
        int size = pixelWidth * 100 / DESIGN_WIDTH;
        g_hudTextSize = 100;
        g_pCurrentFont = g_pDefaultFont;
        int width = (int)(g_interfaceWidth * MeasureText(g_pDefaultFont, s_mapRouteTitle, false) / pixelWidth
                          * size * 0.01f);
#else
        int size = g_windowWidth * 100 / DESIGN_WIDTH;
        g_hudTextSize = 100;
        g_pCurrentFont = g_pDefaultFont;
        int width = (int)(g_interfaceWidth * MeasureText(g_pDefaultFont, s_mapRouteTitle, false) / g_windowWidth
                          * size * 0.01f);
#endif
#ifdef PIRATES_MODERN
        NoMapItemSubShift fixedTitle;  // the title box stays put while the chart scrolls
#endif
        int left = g_hudWidth / 2 - width / 2 - 16;
        if (width + 32 > s_cityRouteTitleHeight) {
            DrawDialogFrame(width + 32, s_cityRouteTitleHeight, left, s_routeTitleTop);
        } else {
            DrawHudQuad(NULL, 0, 0, 0, 0, left, s_routeTitleTop, width + 32, s_cityRouteTitleHeight, s_routeTitleShade,
                     0);
        }
        DrawHudText(NULL, s_mapRouteTitle, g_hudWidth / 2, s_routeTitleTextTop, g_hudTextSize,
                    0xffffffff, HUD_ALIGN_CENTRED, -1, 0);
    }
    if (s_mapRouteFromCity != -1 && s_mapRouteToCity != -1) {
        DrawMapRoutes(s_mapRouteDashCount, view);
#ifdef PIRATES_MODERN
        StepRouteDashes();
        {
#else
        if ((unsigned int)(g_currentScaledInputLogTimeMs - s_mapRouteDashTime) > (unsigned int)s_routeDashIntervalMs) {
            ++s_mapRouteDashCount;
            s_mapRouteDashTime = g_currentScaledInputLogTimeMs;
#endif
            if (s_mapRouteDashCount < 0) {
                s_mapRouteDashCount = 0;
            } else if (s_mapRouteDashCount > s_routeMaxDashes) {
                s_mapRouteDashCount = s_routeMaxDashes;
            }
        }
    }
    return 0;
}

void ShowCityRouteOnMap(const char* title, int fromCity, int toCity)
{
    strcpy(s_mapRouteTitle, title);
    s_mapRouteFromCity = fromCity;
    s_mapRouteToCity = toCity;
    s_mapRouteDashCount = 3;
    if (fromCity != toCity) {
        FindMapRoute(0, g_cityLocations[fromCity].xPosMed / MED_PER_LO,
                     g_cityLocations[fromCity].yPosMed / MED_PER_LO, g_cityLocations[toCity].xPosMed / MED_PER_LO,
                     g_cityLocations[toCity].yPosMed / MED_PER_LO);
    }
    g_strBuffer[0] = '\0';
    int zoom;
    if (GetRoughDistanceBetweenCities(toCity, fromCity) <= s_cityRouteNear) {
        zoom = 6;
    } else {
        zoom = GetRoughDistanceBetweenCities(toCity, fromCity) <= s_cityRouteMiddle ? 4 : 2;
    }
    ShowMap((g_cityStats[toCity].xPosLo + g_cityStats[fromCity].xPosLo) / 2,
            (g_cityStats[toCity].yPosLo + g_cityStats[fromCity].yPosLo) / 2, zoom, 0, DrawCityRouteOverlay, false,
            -1);
    s_mapRouteToCity = -1;
    s_mapRouteFromCity = -1;
    QueuePlaySound2D(S2D_Generic_IFBack, -1, -1, -1, NULL, -1.0f, -1);
}

int MapRouteEstimate(int x0, int y0, int x1, int y1)
{
    return GetRoundedDistance(x0 - x1, y0 - y1);
}

int MapRouteStepCost(PathNode* from, PathNode* to, int event, void* userData, PathFinder* finder)
{
    int cell = to->x * MAP_HEIGHT + to->y;
    return (abs(to->y - from->y) + abs(to->x - from->x) + 2 + g_heightMap[cell] * 100) * 3
        - g_distFromLandMap[cell];
}

int MapRouteCanStep(PathNode* from, PathNode* to, int event, void* userData, PathFinder* finder)
{
    return 1;
}

void FindMapRoute(int slot, int xFrom, int yFrom, int xTo, int yTo)
{
    WaitCursor wait;
    if (s_mapRoutes[slot] == NULL) {
        s_mapRoutes[slot] = new PathFinder;
        s_mapRoutes[slot]->Init(MAP_WIDTH, MAP_HEIGHT, false, false, NULL, MapRouteEstimate, MapRouteStepCost,
                                MapRouteCanStep, NULL, NULL, NULL);
        // From the end back: the found node's parents then run from (xFrom, yFrom) to (xTo, yTo).
        s_mapRoutes[slot]->FindPath(xTo, yTo, xFrom, yFrom, false, 0, false);
        s_mapRouteDash = new SceneModel("treasuremap_icon_dash01.nif", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0,
                                        0, 0, 0);
    }
}

int DrawMapRoutes(int dashCount, const MapView* view)
{
    PathNode* node = NULL;
    int drawn = 0;
    if (dashCount > 0) {
        int route = -1;
        int lastX = -1;
        int lastY = -1;
        do {
            if (node == NULL) {
                if (++route >= MAP_ROUTE_COUNT) {
                    return 1;
                }
                node = s_mapRoutes[route] != NULL ? s_mapRoutes[route]->m_found : NULL;
            } else {
                node = node->parent;
            }
            int x;
            int y;
            if (node != NULL && MapPositionToScreen(node->x * MED_PER_LO, node->y * MED_PER_LO, view->zoom,
                                                    view->originX, view->originY, &x, &y)) {
                if (lastX != -1 && GetRoughDistanceFromComponents(lastX - x, lastY - y) <= s_routeDashSpacing) {
                    continue;
                }
                if (abs(x - lastX) == 0) {
                    ++x;
                }
                if (abs(y - lastY) == 0) {
                    --y;
                }
                if (lastX != -1) {
                    int heading = GetHeadingFromVector(x - lastX, y - lastY);
                    DrawHudModel(s_mapRouteDash, lastX, lastY, (float)s_routeDashSize,
                              HeadingToDegrees(0x40000000 - heading));
                }
                ++drawn;
                lastX = x;
                lastY = y;
            }
        } while (drawn < dashCount);
    }
    return 0;
}

void DrawCityPrices(int cityIndex)
{
    if ((g_cityStats[cityIndex].flags & (CF_DetailsKnown | CF_LocationKnown)) != 0 || (g_gameFlags & GF_DebugMode) != 0) {
#ifdef PIRATES_BUGFIX
        // g_strBuffer holds up to 4096 characters.
        char savedText[sizeof(g_strBuffer)];
#else
        char savedText[1024];
#endif
        strcpy(savedText, g_strBuffer);
        g_textFormatter.SetText("Prices...");
        String title;
        title = g_strBuffer;
        title.TrimEnd(".\x85");
        g_hudTextSize = s_pricesTitleSize;
        DrawHudText(NULL, title.m_chars, g_hudWidth * 7 / 10 - 32, g_hudHeight / 24 + 4,
                    g_hudTextSize, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
        for (int good = GT_Food; good < GT_Cannons; ++good) {
            g_textFormatter.SetText("@ITEM: @NUM", good, g_cities[cityIndex].goodPrices[good]);
            g_hudTextSize = s_pricesSize;
            DrawHudText(NULL, g_strBuffer, g_hudWidth * 4 / 5 - 66,
                        g_hudHeight / 24 + 24 + good * s_pricesRowHeight, g_hudTextSize, 0xffffffff,
                        HUD_ALIGN_LEFT, -1, 0);
            DrawHudModel(&g_goodIcons[good], g_hudWidth * 7 / 10 - 22,
                      g_hudHeight / 24 + 32 + good * s_pricesRowHeight, s_pricesIconSize, 0.0f);
        }
        strcpy(g_strBuffer, savedText);
    }
}

#if defined(PIRATES_MODERN) && WIDESCREEN_WIDE_MAP
// Widescreen: the view is wideMargin bitmap pixels wider on each side (GetMapWideMarginPixels), read into a texture
// wide enough for it and drawn that much further out; at 4:3 the margin is 0 and this is vanilla's DrawMapImage.
// Vanilla's view is the 640 layout's width.
void DrawMapImage(int zoom, int originX, int originY, int x, int y, int width, int height, unsigned int colour)
{
    int wideMargin = GetMapWideMarginPixels(zoom);
    int columns = s_mapTextureSize + 2 * wideMargin;
    int left = zoom * originX - wideMargin;
    int top = zoom * originY;
    if (left < 0) {
        left = 0;
    }
    if (zoom != s_mapImageZoom || left != s_mapImageLeftShown || top != s_mapImageTopShown) {
        int level = zoom / 2 - 1;
        s_mapImageZoom = zoom;
        s_mapImageLeftShown = left;
        s_mapImageTopShown = top;
        NiPixelFormat format = NiPixelFormat::PAL8;
        if (s_mapTexture == NULL) {
            LoadMapBitmapHeader(2);
            LoadMapBitmapHeader(4);
            LoadMapBitmapHeader(6);
            NiPixelData* pixels = new NiPixelData(s_mapWideTextureWidth, s_mapTextureSize, format);
            pixels->SetPalette(s_mapBitmaps[level].palette);
            s_mapTexture = NiSourceTexture::Create(pixels);
        }
        NiSourceTexture* texture = NiDynamicCast(NiSourceTexture, s_mapTexture);
        NiPixelData* pixels = texture->GetSourcePixelData();
        pixels->SetPalette(s_mapBitmaps[level].palette);
        texture->SetStatic(false);
        int stride = s_mapBitmaps[level].width;
        if (left + columns > stride) {
            left = stride - columns;
            s_mapImageLeftShown = left;
        }
        unsigned char* row = pixels->GetPixels();
        AssetStream file;
        switch (zoom) {
        case 2:
            file.Open("CaribbeanMap2.bmp", FM_Read, FF_None, FILE_STREAM_BUFFER_SIZE);
            break;
        case 4:
            file.Open("CaribbeanMap4.bmp", FM_Read, FF_None, FILE_STREAM_BUFFER_SIZE);
            break;
        case 6:
            file.Open("CaribbeanMap6.bmp", FM_Read, FF_None, FILE_STREAM_BUFFER_SIZE);
            break;
        }
        // As PIRATES_BUGFIX's vanilla read below: image row r is file row height - 1 - r, the last row repeated past
        // the image's bottom.
        int rows = s_mapBitmaps[level].height - top;
        if (rows > s_mapViewHeight) {
            rows = s_mapViewHeight;
        }
        file.Seek((s_mapBitmaps[level].height - 1 - top) * stride + s_mapBitmaps[level].dataOffset + left,
                  FILE_BEGIN);
        for (int i = 0; i < s_mapViewHeight; ++i) {
            if (i < rows) {
                file.Read(row, columns);
                if (i + 1 < rows) {
                    file.Seek(-columns - stride, FILE_CURRENT);
                }
            } else {
                memcpy(row, row - s_mapWideTextureWidth, columns);
            }
            row += s_mapWideTextureWidth;
        }
        file.Close();
        pixels->MarkAsChanged();
    }
    int wideHud = wideMargin * g_hudWidth / s_mapViewWidth;
    DrawHudQuad(s_mapTexture, 0, 0, columns, s_mapViewHeight, x - wideHud, y, width + 2 * wideHud, height, colour, 0);
}
#else
void DrawMapImage(int zoom, int originX, int originY, int x, int y, int width, int height, unsigned int colour)
{
    int left = zoom * originX;
    int top = zoom * originY;
    if (zoom != s_mapImageZoom || left != s_mapImageLeftShown || top != s_mapImageTopShown) {
        int level = zoom / 2 - 1;
        s_mapImageZoom = zoom;
        s_mapImageLeftShown = left;
        s_mapImageTopShown = top;
        NiPixelFormat format = NiPixelFormat::PAL8;
        if (s_mapTexture == NULL) {
            LoadMapBitmapHeader(2);
            LoadMapBitmapHeader(4);
            LoadMapBitmapHeader(6);
            NiPixelData* pixels = new NiPixelData(s_mapTextureSize, s_mapTextureSize, format);
            pixels->SetPalette(s_mapBitmaps[level].palette);
            s_mapTexture = NiSourceTexture::Create(pixels);
        }
        NiSourceTexture* texture = NiDynamicCast(NiSourceTexture, s_mapTexture);
        NiPixelData* pixels = texture->GetSourcePixelData();
        pixels->SetPalette(s_mapBitmaps[level].palette);
        texture->SetStatic(false);
        int stride = s_mapBitmaps[level].width;
        unsigned char* row = pixels->GetPixels();
        AssetStream file;
        switch (zoom) {
        case 2:
            file.Open("CaribbeanMap2.bmp", FM_Read, FF_None, FILE_STREAM_BUFFER_SIZE);
            break;
        case 4:
            file.Open("CaribbeanMap4.bmp", FM_Read, FF_None, FILE_STREAM_BUFFER_SIZE);
            break;
        case 6:
            file.Open("CaribbeanMap6.bmp", FM_Read, FF_None, FILE_STREAM_BUFFER_SIZE);
            break;
        }
        // The rows are stored bottom up: each row read is followed by a step back over it and the row before.
#ifdef PIRATES_BUGFIX
        // Image row r is file row height - 1 - r: the original started at the row above top. The bitmaps are
        // 645 * zoom rows, so at the bottom of the map (originY at its clamp) the window ran 1, 5, 9 rows (zoom 2, 4,
        // 6) past the image, into the header; those rows repeat the image's last one.
        int rows = s_mapBitmaps[level].height - top;
        if (rows > s_mapViewHeight) {
            rows = s_mapViewHeight;
        }
        file.Seek((s_mapBitmaps[level].height - 1 - top) * stride + s_mapBitmaps[level].dataOffset + left,
                  FILE_BEGIN);
        for (int i = 0; i < s_mapViewHeight; ++i) {
            if (i < rows) {
                file.Read(row, s_mapTextureSize);
                if (i + 1 < rows) {
                    file.Seek(-s_mapTextureSize - stride, FILE_CURRENT);
                }
            } else {
                memcpy(row, row - s_mapTextureSize, s_mapTextureSize);
            }
            row += s_mapTextureSize;
        }
#else
        file.Seek((s_mapBitmaps[level].height - top) * stride + s_mapBitmaps[level].dataOffset + left, FILE_BEGIN);
        for (int i = 0; i < s_mapViewHeight; ++i) {
            file.Read(row, s_mapTextureSize);
            file.Seek(-s_mapTextureSize - stride, FILE_CURRENT);
            row += s_mapTextureSize;
        }
#endif
        file.Close();
        pixels->MarkAsChanged();
    }
    DrawHudQuad(s_mapTexture, 0, 0, s_mapTextureSize, s_mapViewHeight, x, y, width, height, colour, 0);
}
#endif

void LoadMapBitmapHeader(int zoom)
{
    int level = zoom / 2 - 1;
    AssetStream file;
    switch (level) {
    case 0:
        file.Open("CaribbeanMap2.bmp", FM_Read, FF_None, FILE_STREAM_BUFFER_SIZE);
        break;
    case 1:
        file.Open("CaribbeanMap4.bmp", FM_Read, FF_None, FILE_STREAM_BUFFER_SIZE);
        break;
    case 2:
        file.Open("CaribbeanMap6.bmp", FM_Read, FF_None, FILE_STREAM_BUFFER_SIZE);
        break;
    }
    BITMAPFILEHEADER fileHeader;
    BITMAPINFOHEADER info;
    RGBQUAD colours[s_mapBitmapColours];
    file.Read(&fileHeader, sizeof(fileHeader));
    file.Read(&info, sizeof(info));
    file.Read(colours, sizeof(colours));
    file.Close();
    s_mapBitmaps[level].dataOffset = fileHeader.bfOffBits;
    s_mapBitmaps[level].width = info.biWidth;
    s_mapBitmaps[level].height = info.biHeight;
    s_mapBitmaps[level].palette = new NiPalette(false, s_mapBitmapColours);
    for (int i = 0; i < s_mapBitmapColours; ++i) {
        s_mapBitmaps[level].palette->GetEntries()[i].m_ucRed = colours[i].rgbRed;
        s_mapBitmaps[level].palette->GetEntries()[i].m_ucGreen = colours[i].rgbGreen;
        s_mapBitmaps[level].palette->GetEntries()[i].m_ucBlue = colours[i].rgbBlue;
    }
}

void ResetMapLabels()
{
    for (int i = 0; i < MAP_LABEL_SETS; ++i) {
        MapLabelSet& set = s_mapLabels[i];
        for (int zoom = 0; zoom < MAP_LABEL_ZOOMS; ++zoom) {
            for (int city = 0; city < MAP_LABEL_CITIES; ++city) {
                set.xOffset[zoom][city] = 0;
                set.yOffset[zoom][city] = -10;
                set.angle[zoom][city] = 0;
                set.size[zoom][city] = 40 + zoom * 10;
            }
        }
        set.unused10 = 0;
        set.red = 180;
        set.green = 110;
        set.blue = 10;
        set.font = 2;
    }
}

void LoadMapLabels()
{
    AssetStream file;
    if (file.Open("assets\\data\\maplabel.dta", FM_Read, FF_None, FILE_STREAM_BUFFER_SIZE) != 0) {
        ResetMapLabels();
    } else {
        file.Read(s_mapLabels, sizeof(s_mapLabels));
        file.Close();
    }
}

void FreeMapImages()
{
    s_mapTexture = NULL;
    for (int level = 0; level < 3; ++level) {
        s_mapBitmaps[level].palette = NULL;
    }
    if (s_mapRouteDash != NULL) {
        delete s_mapRouteDash;
        s_mapRouteDash = NULL;
    }
}

// ShowMap's layout: the pause menu's map page has its buttons and filters around (w * 4 / 5, h * 2 / 3) of the
// interface (g_hudWidth x g_hudHeight).
static const int s_mapZoomMin = 2;
static const int s_mapZoomMax = 6;
static const int s_mapOriginMinX = 100;
static const int s_mapOriginMinY = 1;
// The region ids of the page's fixed click regions; a city's is s_mapCityRegion + the city. The page's buttons (ids
// 15..25 of the pause menu) report the same inputs: INPUT_KEY_REGION + the region id.
enum {
    MAP_REGION_ZOOM_IN = 0,
    MAP_REGION_ZOOM_OUT = 1,
    MAP_REGION_UP = 2,
    MAP_REGION_DOWN = 3,
    MAP_REGION_LEFT = 4,
    MAP_REGION_RIGHT = 5,
    MAP_REGION_EVENTS = 6,
    MAP_REGION_ROMANCE = 7,
    MAP_REGION_SOLDIERS = 8,
    MAP_REGION_WEALTH = 9,
    MAP_REGION_CLOSE = 10,
    MAP_REGION_CITY = 11,
    MAP_REGION_END = 128,
};
static const int s_mapButtonFirst = 15;  // the pause menu's ids of zoomIn .. mapRight
static const int s_mapButtonEnd = 26;    // and the ids the page hides with them
static const int s_mapFilterIdFirst = 21;
// The check boxes on the pause menu's map page, by index.
enum {
    MAP_FILTER_EVENTS = 0,
    MAP_FILTER_SOLDIERS = 1,
    MAP_FILTER_ROMANCE = 2,
    MAP_FILTER_WEALTH = 3,
    MAP_FILTER_COUNT = 4,
};
// The two passes over the cities each frame: the icons (placed by s_mapLabels[1]), then the names (s_mapLabels[0]).
enum {
    MAP_PASS_ICONS = 0,
    MAP_PASS_LABELS = 1,
    MAP_PASS_COUNT = 2,
};
// The places after the major cities and the two after them (missions, villages, ...): their names at zoom 4 and 6.
static const int s_mapSiteFirst = 47;
static const int s_mapLabelFlagSize = 60;
static const int s_mapHintSize = 60;
static const int s_mapEventSize = 50;
static const int s_mapEventRowHeight = 12;
static const int s_mapEventCount = 20;
static const int s_mapEventRows = 75;
// eLogEntryType: the player's own events (LE_PlayerAttackedShip and after) have this bit.
static const int s_mapPlayerEventBit = 0x20;
#ifdef PIRATES_BUGFIX
// The rows ShowMap's rowTaken covers (900 units): MapPositionToScreen lets y reach 3 / 2 of the interface height
// (720 of 480), so an interface taller than 600 indexed past the array (and could reach the return address).
static const int s_mapEventRowsHeight = s_mapEventRows * s_mapEventRowHeight;
#endif
static const unsigned int s_mapVillainColour = 0xffc00000;
static const int s_mapScrollStep = 12;  // / zoom; five times that for the arrow buttons
#define MAP_HEADING_PER_DEGREE (4294967296.0 / 360.0)

// The width of the text on the HUD at size (percent) in the font (NULL: the default), in interface units; makes the
// size and the font the current ones.
static double MeasureHudText(FFont* font, const char* text, int size)
{
#ifdef PIRATES_MODERN
    // Widescreen: the interface's width in pixels (MeasureTextScaled); vanilla's window width, the same at 4:3.
    int pixelWidth = GetInterfacePixelWidth();
    int scaled = pixelWidth * size / DESIGN_WIDTH;
    g_hudTextSize = size;
    g_pCurrentFont = font != NULL ? font : g_pDefaultFont;
    return g_interfaceWidth * MeasureText(g_pCurrentFont, text, false) / pixelWidth * scaled * 0.01f;
#else
    int scaled = g_windowWidth * size / DESIGN_WIDTH;
    g_hudTextSize = size;
    g_pCurrentFont = font != NULL ? font : g_pDefaultFont;
    return g_interfaceWidth * MeasureText(g_pCurrentFont, text, false) / g_windowWidth * scaled * 0.01f;
#endif
}

// A label set's font: 1 and 2 are menu fonts, anything else the default.
static FFont* GetMapLabelFont(int font)
{
    if (font == 1) {
        return g_fonts[MENU_FONT_HANDWRITING];
    } else if (font == 2) {
        return g_fonts[MENU_FONT_TITLE];
    }
    return g_pDefaultFont;
}

#if defined(PIRATES_MODERN) && WIDESCREEN_WIDE_MAP
// How far (bitmap pixels of the zoom's map) the view reaches past each side of the 640 layout: the screen's extra
// width, at most what keeps the view inside the map's origin range and the texture, a multiple of 8 so that it is a
// whole number of HUD units (1024 pixels to 640 units).
static int GetMapWideMarginPixels(int zoom)
{
    if (zoom < 2) {
        return 0;
    }
    int screenLeft;
    int screenTop;
    int screenWidth;
    int screenHeight;
    GetHudScreenRect(&screenLeft, &screenTop, &screenWidth, &screenHeight);
    int margin = (-screenLeft * s_mapViewWidth / g_hudWidth + 7) & ~7;
    int widest = (s_mapViewWidth - s_mapViewWidth / zoom - s_mapOriginMinX) / 2 * zoom;
    if (margin > widest) {
        margin = widest;
    }
    if (margin > s_mapWideMarginMax) {
        margin = s_mapWideMarginMax;
    }
    if (margin < 0) {
        margin = 0;
    }
    return margin & ~7;
}
#endif

static void ClampMapOrigin(int zoom, int* originX, int* originY)
{
#if defined(PIRATES_MODERN) && WIDESCREEN_WIDE_MAP
    // Widescreen: the wider view's sides stay inside the range vanilla keeps the 640 layout's in.
    int wideMargin = (GetMapWideMarginPixels(zoom) + zoom - 1) / zoom;
    if (*originX < s_mapOriginMinX + wideMargin) {
        *originX = s_mapOriginMinX + wideMargin;
    } else if (*originX > s_mapViewWidth - s_mapViewWidth / zoom - wideMargin) {
        *originX = s_mapViewWidth - s_mapViewWidth / zoom - wideMargin;
    }
#else
    if (*originX < s_mapOriginMinX) {
        *originX = s_mapOriginMinX;
    } else if (*originX > s_mapViewWidth - s_mapViewWidth / zoom) {
        *originX = s_mapViewWidth - s_mapViewWidth / zoom;
    }
#endif
    if (*originY < s_mapOriginMinY) {
        *originY = s_mapOriginMinY;
    } else if (*originY > s_mapViewHeight - s_mapViewHeight / zoom) {
        *originY = s_mapViewHeight - s_mapViewHeight / zoom;
    }
}

#ifdef PIRATES_MODERN
// Whether a rutter names a hidden settlement (city, at or past the first site) the player has not found. Gameplay fix:
// in the original either rutter names all of them, though the Pedia gives the Dutch rutter "some" and the Spanish
// "many"; the fix lets the Dutch rutter name every other one (the Challenge Pack's choice) and the Spanish all.
static bool DoesRutterShowSite(int city)
{
    int rutter = (unsigned char)g_player.specialItems[IT_Rutter];
    if (!IsFixEnabled(FIX_RutterDetail)) {
        return rutter != 0;
    }
    return rutter >= 2 || (rutter == 1 && (city & 1) != 0);
}

// Dragging the pause menu's map with the left button, as in a map program: a press on the map (a city or the open
// map, not the page's buttons) waits; held and moved past s_mapDragThreshold it drags the map under the cursor, and
// released without that it is the click it would have been, delivered then. Not the original's, which scrolls only by
// keys and the screen's edges.
static const int s_mapDragThreshold = 4;  // interface units
// A held scroll key: one key step (s_mapScrollStep / zoom) every this many milliseconds, about the original's edge
// scrolling at 25 frames a second; a long frame counts as at most s_mapKeyScrollMaxFrameMs.
static const unsigned int s_mapKeyScrollMsPerStep = 40;
static const unsigned int s_mapKeyScrollMaxFrameMs = 100;
struct MapDrag {
    bool pressed;
    bool dragging;
    int pressX;
    int pressY;
    int pressOriginX;
    int pressOriginY;
    int pressZoom;
    int pendingInput;  // the press's input, for the click on release
};

static int TrackMapDrag(MapDrag& drag, int input, int* originX, int* originY, int zoom)
{
    if (!drag.pressed) {
        if (g_clickButton != MOUSE_BUTTON_LEFT) {
            return input;
        }
        // On the open map (a plain click, no region) or a city; anything else the press brought (the page's tabs,
        // its buttons) goes through untouched.
        bool onMap = input == INPUT_KEY_VIRTUAL + VK_LBUTTON
                     || (input >= INPUT_KEY_REGION + MAP_REGION_CITY
                         && input < INPUT_KEY_REGION + MAP_REGION_CITY + MAJOR_CITIES);
        if (!onMap) {
            return input;
        }
        drag.pressed = true;
        drag.dragging = false;
        drag.pressX = g_clickX;
        drag.pressY = g_clickY;
        drag.pressOriginX = *originX;
        drag.pressOriginY = *originY;
        drag.pressZoom = zoom;
        drag.pendingInput = input;
        return 0;
    }
    if (!(g_mouseButtons & MOUSE_BUTTON_LEFT)) {
        drag.pressed = false;
        return drag.dragging ? input : drag.pendingInput;
    }
    if (zoom != drag.pressZoom) {
        // The wheel zoomed during the drag: it goes on from here.
        drag.pressX = g_cursorX;
        drag.pressY = g_cursorY;
        drag.pressOriginX = *originX;
        drag.pressOriginY = *originY;
        drag.pressZoom = zoom;
    }
    int dx = g_cursorX - drag.pressX;
    int dy = g_cursorY - drag.pressY;
    if (!drag.dragging && (abs(dx) > s_mapDragThreshold || abs(dy) > s_mapDragThreshold)) {
        drag.dragging = true;
    }
    if (drag.dragging) {
        // MapPositionToScreen's scale, the other way: the map point under the cursor stays under it.
        *originX = drag.pressOriginX - dx * s_mapViewWidth / (g_hudWidth * zoom);
        *originY = drag.pressOriginY - dy * s_mapViewHeight / ((g_hudHeight - s_mapViewBottomBand) * zoom);
    }
    return input;
}

// The Xbox's city list, for the pad (its X button; the Xbox's map has no pointer to hover a city with): the cities
// the map shows, by name, ten lines at a time under a row of their initials. Up and down move a line, left and right
// to the next initial; the map follows the line's city and draws it as hovered, and A shows the city close up as a
// click on it does. Unlike the Xbox's (every city of the era), the list holds only the cities the map shows.
static const int s_mapListLines = 10;
static const int s_mapListX = 24;
static const int s_mapListY = 44;
static const int s_mapListWidth = 196;
static const int s_mapListTitleSize = 100;
static const int s_mapListLetterSize = 70;
static const int s_mapListLetterSpacing = 12;
static const int s_mapListLineSize = 75;
static const int s_mapListLineHeight = 16;
static const int s_mapListNameCapacity = 64;
// The list's lines' click regions: MAP_REGION_END + the line shown.
static const int s_mapListRegionFirst = MAP_REGION_END;
struct MapCityList {
    bool open;
    int count;
    int selected;  // the index in cities
    int first;     // the first line shown
    int cities[MAJOR_CITY_SLOTS];
    char names[MAJOR_CITY_SLOTS][s_mapListNameCapacity];
};

static int CompareMapListNames(const void* a, const void* b)
{
    return _stricmp((const char*)a, (const char*)b);
}

// Fills the list from the cities the map shows; false when there are none.
static bool BuildMapCityList(MapCityList& list)
{
    struct Entry {
        char name[s_mapListNameCapacity];
        int city;
    };
    Entry entries[MAJOR_CITY_SLOTS];
    int count = 0;
    for (int city = 0; city < MAJOR_CITIES; ++city) {
        const CityStats& stats = g_cityStats[city];
        if ((int)stats.flags < 0
            || ((stats.flags & (CF_DetailsKnown | CF_LocationKnown)) == 0 && (g_gameFlags & GF_DebugMode) == 0)) {
            continue;
        }
        strncpy(entries[count].name, g_cityNames[city].text.m_chars, s_mapListNameCapacity - 1);
        entries[count].name[s_mapListNameCapacity - 1] = '\0';
        entries[count].city = city;
        ++count;
    }
    qsort(entries, count, sizeof(Entry), CompareMapListNames);
    list.count = count;
    for (int i = 0; i < count; ++i) {
        list.cities[i] = entries[i].city;
        strcpy(list.names[i], entries[i].name);
    }
    if (list.selected >= count) {
        list.selected = count - 1;
    }
    if (list.selected < 0) {
        list.selected = 0;
    }
    return count != 0;
}

static __forceinline char GetMapListInitial(const MapCityList& list, int index)
{
    char c = list.names[index][0];
    return c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
}

// Moves the selection by a line, or to the first city of the next or previous initial; keeps it shown.
static void MoveMapListSelection(MapCityList& list, int lines, int initials)
{
    int selected = list.selected;
    if (initials > 0) {
        char initial = GetMapListInitial(list, selected);
        while (selected < list.count - 1 && GetMapListInitial(list, selected) == initial) {
            ++selected;
        }
    } else if (initials < 0) {
        char initial = GetMapListInitial(list, selected);
        // To the first of this initial; from the first, to the first of the one before.
        if (selected > 0 && GetMapListInitial(list, selected - 1) == initial) {
            while (selected > 0 && GetMapListInitial(list, selected - 1) == initial) {
                --selected;
            }
        } else if (selected > 0) {
            --selected;
            initial = GetMapListInitial(list, selected);
            while (selected > 0 && GetMapListInitial(list, selected - 1) == initial) {
                --selected;
            }
        }
    }
    selected += lines;
    if (selected < 0) {
        selected = 0;
    } else if (selected > list.count - 1) {
        selected = list.count - 1;
    }
    if (selected != list.selected) {
        list.selected = selected;
        QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
    } else if (lines != 0 || initials != 0) {
        QueuePlayOrResume2D(&g_menuRefusedSound, S2D_Generic_IFError, -1, -1, -1, -1.0f, -1);
    }
    if (list.selected < list.first) {
        list.first = list.selected;
    } else if (list.selected >= list.first + s_mapListLines) {
        list.first = list.selected - s_mapListLines + 1;
    }
}

// The list in the message boxes' look: a dialog frame, the title, the initials (the selected city's in gold), the
// lines with the selected one on the menus' bar, "..." where there are more.
static void DrawMapCityList(const MapCityList& list)
{
    int shown = list.count - list.first < s_mapListLines ? list.count - list.first : s_mapListLines;
    int height = 58 + (s_mapListLines + 1) * s_mapListLineHeight;
    DrawDialogFrame(s_mapListWidth, height, s_mapListX - 8, s_mapListY - 8);
    g_textFormatter.SetText("Select City");
    DrawHudText(NULL, g_strBuffer, s_mapListX, s_mapListY, s_mapListTitleSize, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
    int x = s_mapListX;
    char selectedInitial = GetMapListInitial(list, list.selected);
    for (int i = 0; i < list.count; ++i) {
        char initial = GetMapListInitial(list, i);
        if (i > 0 && GetMapListInitial(list, i - 1) == initial) {
            continue;
        }
        char letter[2] = {initial, '\0'};
        DrawHudText(NULL, letter, x, s_mapListY + 22, s_mapListLetterSize,
                    initial == selectedInitial ? MENU_GOLD_COLOUR : 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
        x += s_mapListLetterSpacing;
    }
    int y = s_mapListY + 42;
    if (list.first > 0) {
        DrawHudText(NULL, "...", s_mapListX + 16, y - 10, s_mapListLineSize, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
    }
    int markerSize = s_mapListLineSize * 12 / 100;
    for (int line = 0; line < shown; ++line, y += s_mapListLineHeight) {
        int index = list.first + line;
        bool selected = index == list.selected;
        if (selected) {
            DrawHudQuad(NULL, 0, 0, 0, 0, s_mapListX, y + 1, s_mapListWidth - 24, s_mapListLineHeight, MENU_BAR_COLOUR,
                        MENU_BAR_FLAGS);
        }
        DrawSceneModelScaled(selected ? &g_menuBulletModel : &g_menuBulletDownModel, s_mapListX + 14, y + markerSize,
                             (float)markerSize);
        DrawHudText(NULL, list.names[index], s_mapListX + 24, y, s_mapListLineSize,
                    selected ? MENU_GOLD_COLOUR : 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
        AddClickRegion(s_mapListRegionFirst + line, s_mapListX, y, s_mapListX + s_mapListWidth - 24,
                       y + s_mapListLineHeight);
    }
    if (list.first + shown < list.count) {
        DrawHudText(NULL, "...", s_mapListX + 16, y - 4, s_mapListLineSize, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
    }
}

// The map's origin that puts the city in the middle of the part of the screen right of the list.
static void CentreMapOnCity(int city, int zoom, int* originX, int* originY)
{
    int screenX;
    int screenY;
    MapPositionToScreen(g_cityLocations[city].xPosMed, g_cityLocations[city].yPosMed, zoom, 0, 0, &screenX, &screenY);
    int listRight = (s_mapListX + s_mapListWidth) * s_mapViewWidth / g_hudWidth;
    *originX = screenX * s_mapViewWidth / (g_hudWidth * zoom) - (listRight + s_mapViewWidth) / (2 * zoom);
    *originY = screenY * s_mapViewHeight / ((g_hudHeight - s_mapViewBottomBand) * zoom) - s_mapViewHeight / (2 * zoom);
}

// The filter check box a region of the map's panel is.
static int GetMapFilterOfRegion(int region)
{
    switch (region) {
    case MAP_REGION_EVENTS:
        return MAP_FILTER_EVENTS;
    case MAP_REGION_ROMANCE:
        return MAP_FILTER_ROMANCE;
    case MAP_REGION_SOLDIERS:
        return MAP_FILTER_SOLDIERS;
    case MAP_REGION_WEALTH:
        return MAP_FILTER_WEALTH;
    }
    return -1;
}
#endif

void ShowMap(int xPosLo, int yPosLo, int zoom, int mode, MapOverlayFn overlay, bool inPauseMenu, int focusCity)
{
    // [0] is drawn on no city: the town icons by population are [1] .. [4].
    SceneModelPtr townIcons[5];
    SceneModelPtr cityMarker;
    SceneModelPtr xMark = new SceneModel("xMark.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    SceneModelPtr townIcon = new SceneModel("mapTownIcon.nif", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0,
                                            0);
    SceneModelPtr heartIcon = new SceneModel("mapHeartIcon01.nif", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0,
                                             0, 0);
    SceneModelPtr edgeMaskLarge = new SceneModel("mapEdgeMaskLarge.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff,
                                                 0, 0, 0, 0);
    SceneModelPtr edgeMask = new SceneModel("mapEdgeMask.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0,
                                            0);
    SceneModelPtr panel = new SceneModel("mapPanel.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    FxCheckBoxPtr filters[MAP_FILTER_COUNT];
    int originX = -1;
    int originY = -1;
    int x = -1;
    int y = -1;
    bool done = false;
    int focus = focusCity;
    int hoveredRegion = -1;
    MapView view;
#ifdef PIRATES_MODERN
    MapDrag drag = {};
    // The scroll keys' timing (s_mapKeyScrollMsPerStep): the time of the last frame and the part of a step owed.
    // Whole ms: the stamps' differences add up to the clock's time, and the owed parts carry the rest.
    unsigned int keyScrollTimeMs = (unsigned int)GetElapsedTimeMs();
    float keyScrollOwed = 0.0f;
    // The same for the screen's edges.
    float edgeScrollOwed = 0.0f;
    // The pad's ways to what the mouse points at: X the city list, Y the panel's buttons (zoom, scroll and the
    // filters), moved over by the arrows and pressed by A; B (or the same button) goes back to the map. The list is
    // kept between showings, so it opens on the city chosen last.
    static MapCityList s_mapCityList;
    MapCityList& cityList = s_mapCityList;
    cityList.open = false;
    RegionFocus panelFocus(MAP_REGION_ZOOM_IN, MAP_REGION_CLOSE);
    bool panelActive = false;
    // The pad's legend (ui/PadLegend.h, D37), over the pause menu's page legend: it follows the list, the panel and
    // the close-up.
    PadLegendScope legend(NULL);
#endif
    view.zoom = zoom;
    view.originX = -1;
    view.originY = -1;
    int screenX;
    int screenY;
    cityMarker = new SceneModel("townIcon_0.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    townIcons[0] = new SceneModel("townIcon_1.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    townIcons[1] = new SceneModel("townIcon_2.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    townIcons[2] = new SceneModel("townIcon_3.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    townIcons[3] = new SceneModel("townIcon_4.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    townIcons[4] = new SceneModel("townIcon_5.dds", 0, g_spInterfaceRoot, 0, 0, 0, 0, 0xffffffff, 0, 0, 0, 0);
    if (!g_pPauseMenu->m_open) {
        for (int font = 0; font < 3; ++font) {
            LoadMenuFont(font);
        }
    }
    if (zoom != 1) {
        zoom = (zoom + 1) & ~1;
    }
    MapPositionToScreen(xPosLo * MED_PER_LO, yPosLo * MED_PER_LO, zoom, 0, 0, &screenX, &screenY);
    switch (zoom) {
    case 2:
        originX = screenX * s_mapViewWidth / (g_hudWidth * 2) - 261;
        originY = screenY * s_mapViewHeight / ((g_hudHeight - s_mapViewBottomBand) * 2) - 150;
        if (focusCity != -1) {
            originY -= 60;
        }
        break;
    case 4:
        originX = screenX * s_mapViewWidth / (g_hudWidth * 4) - 127;
        originY = screenY * s_mapViewHeight / ((g_hudHeight - s_mapViewBottomBand) * 4) - 70;
        break;
    case 6:
        originX = screenX * s_mapViewWidth / (g_hudWidth * 6) - 87;
        originY = screenY * s_mapViewHeight / ((g_hudHeight - s_mapViewBottomBand) * 6) - 50;
        if (focusCity != -1) {
            originY -= 20;
        }
        break;
    }
    s_mapRouteDashCount = 0;
#ifdef PIRATES_MODERN
    s_mapRouteDashTime = (int)g_currentScaledInputLogTimeMs;  // whole ms (StepRouteDashes)
#else
    s_mapRouteDashTime = g_currentScaledInputLogTimeMs;
#endif
    g_framesToSkip = 1;
    LoadMapLabels();

    if (inPauseMenu) {
        if (!g_pPauseMenu->m_open) {
            g_pInterface = new FInterface;
            g_pInterface->m_widgets = g_pPauseMenu->m_widgets;
        }
        AddPauseMenuButton(g_pPauseMenu, 15, "zoomIn", "button_zoomIn.kfm", g_hudWidth * 4 / 5 - 20,
                           g_hudHeight * 2 / 3 + 48, -10);
        AddPauseMenuButton(g_pPauseMenu, 16, "zoomOut", "button_zoomOut.kfm", g_hudWidth * 4 / 5 + 102,
                           g_hudHeight * 2 / 3 + 48, -10);
        AddPauseMenuButton(g_pPauseMenu, 17, "mapUp", "button_upArrow.kfm", g_hudWidth * 4 / 5 + 42,
                           g_hudHeight * 2 / 3 + 4, -10);
        AddPauseMenuButton(g_pPauseMenu, 18, "mapDown", "button_downArrow.kfm", g_hudWidth * 4 / 5 + 42,
                           g_hudHeight * 2 / 3 + 74, -10);
        AddPauseMenuButton(g_pPauseMenu, 19, "mapLeft", "button_leftArrow.kfm", g_hudWidth * 4 / 5 + 4,
                           g_hudHeight * 2 / 3 + 39, -10);
        AddPauseMenuButton(g_pPauseMenu, 20, "mapRight", "button_rightArrow.kfm", g_hudWidth * 4 / 5 + 76,
                           g_hudHeight * 2 / 3 + 39, -10);
        for (int i = 0; i < MAP_FILTER_COUNT; ++i) {
            String name;
            String model;
            float filterX;
            float filterY;
            // From the interface's 640 units to the widgets' 1024.
            switch (i) {
            case MAP_FILTER_EVENTS:
                name = "mapLogFilter";
                model = "button_events.kfm";
                filterX = ((float)(g_hudWidth * 4 / 5) + 16.0f) * (float)DESIGN_WIDTH * (1.0f / LAYOUT_WIDTH);
                filterY = ((float)(g_hudHeight * 2 / 3) + 14.0f) * (float)DESIGN_WIDTH * (1.0f / LAYOUT_WIDTH);
                break;
            case MAP_FILTER_SOLDIERS:
                name = "mapFrtFilter";
                model = "button_fortification.kfm";
                filterX = ((float)(g_hudWidth * 4 / 5) + 19.0f) * (float)DESIGN_WIDTH * (1.0f / LAYOUT_WIDTH);
                filterY = ((float)(g_hudHeight * 2 / 3) + 64.0f) * (float)DESIGN_WIDTH * (1.0f / LAYOUT_WIDTH);
                break;
            case MAP_FILTER_ROMANCE:
                name = "mapRmnFilter";
                model = "button_romance.kfm";
                filterX = ((float)(g_hudWidth * 4 / 5) + 68.0f) * (float)DESIGN_WIDTH * (1.0f / LAYOUT_WIDTH);
                filterY = ((float)(g_hudHeight * 2 / 3) + 16.0f) * (float)DESIGN_WIDTH * (1.0f / LAYOUT_WIDTH);
                break;
            case MAP_FILTER_WEALTH:
                name = "mapEcnFilter";
                model = "button_wealth.kfm";
                filterX = ((float)(g_hudWidth * 4 / 5) + 64.0f) * (float)DESIGN_WIDTH * (1.0f / LAYOUT_WIDTH);
                filterY = ((float)(g_hudHeight * 2 / 3) + 64.0f) * (float)DESIGN_WIDTH * (1.0f / LAYOUT_WIDTH);
                break;
            }
            filters[i] = new FxCheckBox(name.m_chars, model.m_chars, filterX, filterY, -10.0f, 1.0f, 0);
            FxCheckBox* filter = filters[i];
            filter->m_sequence[0] = 0;
            filter->m_sequence[1] = 1;
            filter->m_id = s_mapFilterIdFirst + i;
            FxWidgetManager* widgets = g_pPauseMenu->m_widgets;
            widgets->AddWidget(filter);
            widgets->m_root->AttachChild(filter, true);
            filter->UpdateProperties();
            filter->Update(0.0f, true);
            filter->SetChecked(1);
            // Shown checked from the start, not checking.
            filter->m_animation->StopAll();
            filter->m_animation->m_queue.RemoveAll();
            filter->m_animation->Queue(1, 1.0f, 0, 0.0f, 1.0f);
        }
    }

    g_framesToSkip = 1;
    do {
        if (g_bQuitting) {
            break;
        }
        DrawMapImage(zoom, originX, originY, 0, 0, g_hudWidth, g_hudHeight - s_mapViewBottomBand,
                     0xffffffff);
#if defined(PIRATES_MODERN) && !WIDESCREEN_WIDE_MAP
        // Widescreen: the 4:3 chart centred with black bars; vanilla's fills a 4:3 screen.
        PillarboxFrame();
#endif
        g_clickRegionCount = 0;
        if (inPauseMenu) {
            int left = g_hudWidth * 4 / 5;
            int top = g_hudHeight * 2 / 3;
            AddClickRegion(MAP_REGION_ZOOM_IN, left - 32, top + 28, left - 8, top + 71);
            AddClickRegion(MAP_REGION_ZOOM_OUT, left + 92, top + 28, left + 116, top + 71);
            AddClickRegion(MAP_REGION_LEFT, left - 1, top + 30, left + 16, top + 50);
            AddClickRegion(MAP_REGION_RIGHT, left + 69, top + 30, left + 86, top + 50);
            AddClickRegion(MAP_REGION_UP, left + 34, top - 5, left + 54, top + 15);
            AddClickRegion(MAP_REGION_DOWN, left + 34, top + 67, left + 54, top + 87);
            AddClickRegion(MAP_REGION_EVENTS, left + 8, top + 10, left + 27, top + 26);
            AddClickRegion(MAP_REGION_SOLDIERS, left + 12, top + 58, left + 31, top + 74);
            AddClickRegion(MAP_REGION_ROMANCE, left + 60, top + 10, left + 79, top + 26);
            AddClickRegion(MAP_REGION_WEALTH, left + 56, top + 58, left + 75, top + 74);
        }

#ifdef PIRATES_MODERN
        {
            MapItemSubShift itemSub(zoom, originX, originY);
#endif
        for (int pass = MAP_PASS_ICONS; pass < MAP_PASS_COUNT; ++pass) {
            for (int city = 0; city < CITY_COUNT; ++city) {
                const CityStats& stats = g_cityStats[city];
                bool hovered = false;
                if ((int)stats.flags < 0
                    || !MapPositionToScreen(g_cityLocations[city].xPosMed, g_cityLocations[city].yPosMed, zoom,
                                            originX, originY, &x, &y)) {
                    continue;
                }
                if (s_mapRouteFromCity != -1 && city != s_mapRouteFromCity && city != s_mapRouteToCity) {
                    continue;
                }
                if (hoveredRegion - MAP_REGION_CITY == city) {
                    hovered = true;
                }
                int level = (zoom - 1) / 2;
                if (city < MAJOR_CITIES) {
                    bool clickable = inPauseMenu && !IsMapPointUnderPauseMenu(x, y);
                    if (pass == MAP_PASS_ICONS) {
                        if (clickable) {
                            switch (zoom) {
                            case 6:
                                AddClickRegion(MAP_REGION_CITY + city, x - 10, y - 10, x + 10, y + 10);
                                break;
                            case 4:
                                AddClickRegion(MAP_REGION_CITY + city, x - 8, y - 8, x + 8, y + 8);
                                break;
                            case 2:
                                AddClickRegion(MAP_REGION_CITY + city, x - 6, y - 6, x + 6, y + 6);
                                break;
                            }
                        }
                        const MapLabelSet& icons = s_mapLabels[1];
                        int iconX = MAP_LABEL(icons, xOffset, level, city, 0);
                        int iconY = MAP_LABEL(icons, yOffset, level, city, -10);
                        int iconSize = MAP_LABEL(icons, size, level, city, 40 + level * 10) / 3;
                        int angle = MAP_LABEL(icons, angle, level, city, 0);
                        // The filters' icons are lined up from (iconX, iconY) along the label's angle.
                        int stepX = SafeGetAxisAlignedDistance(0x40000000 - X87Ftol(angle * -MAP_HEADING_PER_DEGREE),
                                                               iconSize);
                        int heading = X87Ftol(angle * MAP_HEADING_PER_DEGREE);
                        int stepY = SafeGetAxisAlignedDistance(heading, iconSize);
                        int count = 0;
                        if (((stats.flags & (CF_DetailsKnown | CF_LocationKnown)) != 0 || (g_gameFlags & GF_DebugMode) != 0)
                            && (focus == -1 || focus == city)) {
                            int size = stats.populationLevel * 2 / g_avgMajorCityPopulationLevel + 1;
                            if (size < 1) {
                                size = 1;
                            } else if (size > 4) {
                                size = 4;
                            }
                            switch (zoom) {
                            case 6:
                                DrawSceneModelScaled(townIcons[size], x - 18, y - 28, 55.0f);
                                break;
                            case 4:
                                DrawSceneModelScaled(townIcons[size], x - 14, y - 24, 48.0f);
                                break;
                            case 2:
                                DrawSceneModelScaled(townIcons[size], x - 12, y - 20, 41.0f);
                                break;
                            }
                            if (focus == -1) {
                                if (filters[MAP_FILTER_WEALTH] != NULL && filters[MAP_FILTER_WEALTH]->m_checked == 1) {
                                    int coins = stats.wealthLevel / 50;
                                    if (coins < 0) {
                                        coins = 0;
                                    } else if (coins > 3) {
                                        coins = 3;
                                    }
                                    DrawHudModel(&g_mapCoinIcons[coins], x + iconX, y + iconY, (float)iconSize,
                                              HeadingToDegrees(heading));
                                    count = 1;
                                }
                                if (filters[MAP_FILTER_SOLDIERS] != NULL && stats.garrisonLevel >= 5
                                    && filters[MAP_FILTER_SOLDIERS]->m_checked == 1) {
                                    int guns = (stats.garrisonLevel + 5) / 10 - 1;
                                    if (guns < 0) {
                                        guns = 0;
                                    } else if (guns > 3) {
                                        guns = 3;
                                    }
                                    DrawHudModel(&g_mapCannonIcons[guns], x + iconX + count * stepX,
                                              y + iconY + count * stepY, (float)iconSize, HeadingToDegrees(heading));
                                    ++count;
                                }
                                if (filters[MAP_FILTER_ROMANCE] != NULL && g_cities[city].romanceProgress != 0
                                    && filters[MAP_FILTER_ROMANCE]->m_checked == 1) {
                                    int hearts = g_cities[city].romanceProgress - 1;
                                    if (hearts < 0) {
                                        hearts = 0;
                                    } else if (hearts > 3) {
                                        hearts = 3;
                                    }
                                    DrawHudModel(&g_mapHeartIcons[hearts], x + iconX + count * stepX,
                                              y + iconY + count * stepY, (float)iconSize, HeadingToDegrees(heading));
                                }
                            }
                        }
                        if (focus == -1 || focus == city) {
                            DrawHudModel(cityMarker, x, y, (float)(hovered ? 60 : 40), 0.0f);
                        }
                    } else if (pass == MAP_PASS_LABELS && (focus == -1 || focus == city)) {
                        const MapLabelSet& labels = s_mapLabels[0];
                        int labelX = MAP_LABEL(labels, xOffset, level, city, 0) + x;
                        int labelY = MAP_LABEL(labels, yOffset, level, city, -10) + y;
                        unsigned int colour = 0xff000000 | labels.red << 16 | labels.green << 8 | labels.blue;
                        int size = MAP_LABEL(labels, size, level, city, 40 + level * 10);
                        int angle = MAP_LABEL(labels, angle, level, city, 0);
                        int space = size * 16 / 100;
                        if (hovered) {
                            colour = 0xffff0000;
                        }
                        FFont* font = GetMapLabelFont(labels.font);
                        g_textFormatter.SetText("@CITYNAME", g_cityNames[city]);
                        if (focus == city) {
                            DrawHudText(font, g_strBuffer, x, y - 72, 75, colour, HUD_ALIGN_CENTRED, -1, 0);
                            DrawHudModel(&g_nationFlagIcons[stats.nation], x, y - 24, (float)s_mapLabelFlagSize,
                                      s_routeFlagRotation);
                        } else {
                            DrawHudText(font, g_strBuffer, labelX, labelY, size, colour, HUD_ALIGN_LEFT, -1, -angle);
                            int width = (int)MeasureHudText(font, g_strBuffer, size);
                            // The nation's flag after the name, along the name's angle.
                            if (s_mapLabels[1].font == 0) {
                                int heading = X87Ftol(angle * MAP_HEADING_PER_DEGREE);
                                int across = 0x40000000 - X87Ftol(angle * -MAP_HEADING_PER_DEGREE);
                                int back = -space * 2;
                                int along = space * 3 / 2 + width;
                                DrawHudModel(&g_nationFlagIcons[stats.nation],
                                          labelX + SafeGetAxisAlignedDistance(heading, back)
                                              + SafeGetAxisAlignedDistance(across, along),
                                          labelY - SafeGetAxisAlignedDistance(across, back)
                                              + SafeGetAxisAlignedDistance(heading, along),
                                          (float)size, HeadingToDegrees(heading));
                            }
                        }
                    }
                }
                if (city >= s_mapSiteFirst && zoom >= 4
#ifdef PIRATES_MODERN
                    && ((stats.flags & CF_LocationKnown) != 0 || DoesRutterShowSite(city)
#else
                    && ((stats.flags & CF_LocationKnown) != 0 || g_player.specialItems[5] != 0
#endif
                        || (g_gameFlags & GF_DebugMode) != 0)
                    && focus == -1) {
                    FFont* font = GetMapLabelFont(s_mapLabels[0].font);
                    unsigned int colour = 0xff000000 | s_mapLabels[0].red << 16 | s_mapLabels[0].green << 8
                        | s_mapLabels[0].blue;
                    g_hudTextSize = zoom / 2 * 8 + 10;
                    if (pass == MAP_PASS_ICONS) {
                        g_textFormatter.SetText("@CITYNAME", g_cityNames[city]);
                        int negativeHalfWidth = (int)-MeasureHudText(font, g_strBuffer, g_hudTextSize) / 2;
                        DrawHudModel(&g_nationFlagIcons[stats.nation], (zoom == 4 ? 3 : 5) - negativeHalfWidth + x,
                                  y - (zoom == 4 ? 8 : 10), (float)(zoom == 4 ? 35 : 45), s_routeFlagRotation);
                        DrawHudModel(cityMarker, x, y, 35.0f, 0.0f);
                    } else {
                        g_textFormatter.SetText("@CITYNAME", g_cityNames[city]);
                        DrawHudText(font, g_strBuffer, x - 5, y + (zoom == 4 ? 8 : 4) - 24, g_hudTextSize,
                                    colour, HUD_ALIGN_CENTRED, -1, 0);
                    }
                }
            }

            if (zoom > 4 && s_mapRouteFromCity == -1 && inPauseMenu && filters[MAP_FILTER_EVENTS]->m_checked == 1
                && pass == MAP_PASS_LABELS && focus == -1) {
                // The last log events and the villains' whereabouts, one text to a row of the screen.
                char rowTaken[s_mapEventRows];
                memset(rowTaken, 0, sizeof(rowTaken));
#ifdef PIRATES_MODERN
                // The rows are the chart's, not the screen's: they scroll with it (the scroll's whole HUD units, as
                // MapPositionToScreen takes them off), so a note stays on its row while the map scrolls. The
                // original's rows were the screen's, and the notes jumped a row at a time as the map scrolled up or
                // down. Row arithmetic below is on y + rowPhase; the notes are drawn rowPhase higher.
                const int rowPhase = (int)floor((double)originY * (g_hudHeight - s_mapViewBottomBand) * zoom
                                                / s_mapViewHeight)
                                     % s_mapEventRowHeight;
#else
                const int rowPhase = 0;
#endif
                for (int age = s_mapEventCount; age > 0; --age) {
                    const LogEntry& entry = g_eventLog[(g_logEventCount + EVENT_LOG_CAPACITY - age) % EVENT_LOG_CAPACITY];
                    if (entry.xPosHi != 0 && entry.type != LE_PlayerVisitedCity && (entry.type & s_mapPlayerEventBit) != 0
                        && MapPositionToScreen(entry.xPosHi / HI_PER_MED, entry.yPosHi / HI_PER_MED, zoom, originX,
                                               originY, &x, &y)
                        && y >= 0) {
                        // The older, the paler.
                        int fade = age * 5;
                        ShowLogScreen(0, "", -1, 0x80, -age, 0xff000000 | fade << 16 | fade << 8 | fade);
                        y = (y + rowPhase) / s_mapEventRowHeight * s_mapEventRowHeight;
#ifdef PIRATES_BUGFIX
                        if (y >= s_mapEventRowsHeight) {
                            continue;
                        }
#endif
                        g_hudTextSize = s_mapEventSize;
                        while (rowTaken[y / s_mapEventRowHeight] && y < g_hudHeight - s_mapEventRowHeight
#ifdef PIRATES_BUGFIX
                               && y < s_mapEventRowsHeight - s_mapEventRowHeight
#endif
                        ) {
                            y += s_mapEventRowHeight;
                        }
                        DrawHudText(NULL, g_strBuffer, x, y + 4 - rowPhase, s_mapEventSize, 0xff000000,
                                    HUD_ALIGN_CENTRED, -1, 0);
                        rowTaken[y / s_mapEventRowHeight] = 1;
                    }
                }
                for (int questIndex = 0; questIndex < VILLAIN_QUEST_COUNT; ++questIndex) {
                    const VillainQuest& quest = g_villainQuests[questIndex];
                    if (quest.type <= 0) {
                        continue;
                    }
                    if ((quest.flags & VQF_BaseCityKnown) != 0 && quest.baseCity != -1) {
                        if (!MapPositionToScreen(g_cityLocations[quest.baseCity].xPosMed,
                                                 g_cityLocations[quest.baseCity].yPosMed, zoom, originX, originY,
                                                 &x, &y)
                            || y < 0) {
                            continue;
                        }
                        char initial = (char)(quest.missionIndex % 26 + 'A');
                        if (quest.villain >= 40) {
                            g_textFormatter.SetText("Home port of @EVILNAME", g_evilNames[quest.villain - 40]);
                        } else if (quest.villain >= 30) {
                            g_textFormatter.SetText("Home port of Mr. @CHAR. @NPCNAME", initial,
                                              g_criminalNames[quest.villain - 30]);
                        } else {
                            g_textFormatter.SetText("Home port of @TOP10", g_topPirateNames[quest.villain]);
                        }
                    } else if ((quest.flags & VQF_LastLocationKnown) != 0 && quest.destinationCity != -1) {
                        if (!MapPositionToScreen(g_cityLocations[quest.destinationCity].xPosMed,
                                                 g_cityLocations[quest.destinationCity].yPosMed, zoom, originX,
                                                 originY, &x, &y)
                            || y < 0) {
                            continue;
                        }
                        if (quest.startingCity == quest.destinationCity) {
                            if (quest.villain >= 40) {
                                g_textFormatter.SetText("@EVILNAME last seen here.", g_evilNames[quest.villain - 40]);
                            } else if (quest.villain >= 30) {
                                g_textFormatter.SetText("Mr. @NPCNAME last seen here.", g_criminalNames[quest.villain - 30]);
                            } else {
                                g_textFormatter.SetText("@TOP10 last seen here.", g_topPirateNames[quest.villain]);
                            }
                        } else {
                            if (quest.villain >= 40) {
                                g_textFormatter.SetText("@EVILNAME traveling here.", g_evilNames[quest.villain - 40]);
                            } else if (quest.villain >= 30) {
                                g_textFormatter.SetText("Mr. @NPCNAME traveling here.", g_criminalNames[quest.villain - 30]);
                            } else {
                                g_textFormatter.SetText("@TOP10 traveling here.", g_topPirateNames[quest.villain]);
                            }
                        }
                    } else {
                        continue;
                    }
                    y += rowPhase;
#ifdef PIRATES_BUGFIX
                    if (y >= s_mapEventRowsHeight) {
                        continue;
                    }
#endif
                    while (rowTaken[y / s_mapEventRowHeight] && y < g_hudHeight - s_mapEventRowHeight
#ifdef PIRATES_BUGFIX
                           && y < s_mapEventRowsHeight - s_mapEventRowHeight
#endif
                    ) {
                        y += s_mapEventRowHeight;
                    }
                    g_hudTextSize = s_mapEventSize;
                    DrawHudText(NULL, g_strBuffer, x + 1, y + 1 - rowPhase, s_mapEventSize, 0xff000000,
                                HUD_ALIGN_CENTRED, -1, 0);
                    g_hudTextSize = s_mapEventSize;
                    DrawHudText(NULL, g_strBuffer, x, y - rowPhase, s_mapEventSize, s_mapVillainColour,
                                HUD_ALIGN_CENTRED, -1, 0);
                    rowTaken[y / s_mapEventRowHeight] = 1;
                }
            }
            if (focus == -1) {
                MapPositionToScreen(g_ships[0].xPosHi / HI_PER_MED, g_ships[0].yPosHi / HI_PER_MED, zoom, originX,
                                    originY, &x, &y);
                if (pass == MAP_PASS_ICONS) {
                    DrawHudModel(xMark, x, y, (float)(zoom * 5 + 30), 0.0f);
                } else {
                    g_textFormatter.SetText((g_gameFlags & GF_InLandingParty) != 0 ? "Your ship is here." : "You are here.");
                    g_hudTextSize = zoom * 5 / 2 + 55;
                    DrawHudText(g_fonts[MENU_FONT_HEADING], g_strBuffer, x, y, g_hudTextSize, 0xff000000, HUD_ALIGN_CENTRED,
                                -1, 0);
                }
            }
        }

#ifdef PIRATES_MODERN
        }
#endif
#if defined(PIRATES_MODERN) && WIDESCREEN_WIDE_MAP
        // Widescreen: the torn edge along the bottom is stretched across the whole screen with the map; vanilla's
        // spans the 640 layout. The panel and the compass stay where the zoom and scroll buttons are.
        int maskX;
        int maskY;
        int maskWidth;
        int maskHeight;
        GetHudScreenRect(&maskX, &maskY, &maskWidth, &maskHeight);
        if (maskWidth == g_hudWidth) {
            if (inPauseMenu && focus == -1) {
                DrawSceneModelScaled(edgeMaskLarge, 0, g_hudHeight / 3, 62.5f);
                DrawSceneModelScaled(panel, g_hudWidth * 4 / 5 - 19, g_hudHeight * 2 / 3 - 22, 50.0f);
                DrawSceneModelScaled(&g_compassRose, g_hudWidth * 4 / 5 + 44, g_hudHeight * 2 / 3 + 41,
                                     18.0f, 0.1f);
            } else {
                DrawSceneModelScaled(edgeMask, 0, g_hudHeight * 2 / 3, 62.5f);
            }
        } else if (inPauseMenu && focus == -1) {
            int textureWidth = 0;
            int textureHeight = 0;
            NiTexture* mask = LoadInterfaceTexture("mapEdgeMaskLarge.dds", 0, 0, &textureWidth, &textureHeight);
            DrawHudQuad(mask, 0, 0, textureWidth, textureHeight, maskX, g_hudHeight / 3,
                        maskWidth * edgeMaskLarge->m_width * 5 / 8 / g_hudWidth, edgeMaskLarge->m_height * 5 / 8,
                        0xffffffff, 0);
            DrawSceneModelScaled(panel, g_hudWidth * 4 / 5 - 19, g_hudHeight * 2 / 3 - 22, 50.0f);
            DrawSceneModelScaled(&g_compassRose, g_hudWidth * 4 / 5 + 44, g_hudHeight * 2 / 3 + 41,
                                 18.0f, 0.1f);
        } else {
            int textureWidth = 0;
            int textureHeight = 0;
            NiTexture* mask = LoadInterfaceTexture("mapEdgeMask.dds", 0, 0, &textureWidth, &textureHeight);
            DrawHudQuad(mask, 0, 0, textureWidth, textureHeight, maskX, g_hudHeight * 2 / 3,
                        maskWidth * edgeMask->m_width * 5 / 8 / g_hudWidth, edgeMask->m_height * 5 / 8, 0xffffffff,
                        0);
        }
#else
        if (inPauseMenu && focus == -1) {
            DrawSceneModelScaled(edgeMaskLarge, 0, g_hudHeight / 3, 62.5f);
            DrawSceneModelScaled(panel, g_hudWidth * 4 / 5 - 19, g_hudHeight * 2 / 3 - 22, 50.0f);
            DrawSceneModelScaled(&g_compassRose, g_hudWidth * 4 / 5 + 44, g_hudHeight * 2 / 3 + 41,
                                 18.0f, 0.1f);
        } else {
            DrawSceneModelScaled(edgeMask, 0, g_hudHeight * 2 / 3, 62.5f);
        }
#endif
        for (int i = 0; i < MAP_FILTER_COUNT; ++i) {
            if (filters[i] != NULL) {
                filters[i]->SetAppCulled(!inPauseMenu);
            }
        }
        for (int id = s_mapButtonFirst; id < s_mapButtonEnd; ++id) {
            FxButton* button = g_pPauseMenu->GetButton(id);
            if (button != NULL) {
                button->SetAppCulled(!inPauseMenu);
            }
        }
#ifdef PIRATES_MODERN
        int region;
        if (cityList.open && inPauseMenu && focus == -1) {
            DrawMapCityList(cityList);
            region = MAP_REGION_CITY + cityList.cities[cityList.selected];
        } else if (panelActive) {
            region = panelFocus.Hover();
            if (region != -1 && panelFocus.IsShown()) {
                for (int i = 0; i < g_clickRegionCount; ++i) {
                    if (g_clickRegionIds[i] == region) {
                        DrawHudQuad(NULL, 0, 0, 0, 0, g_clickRegionX0[i] - 2, g_clickRegionY0[i] - 2,
                                    g_clickRegionX1[i] - g_clickRegionX0[i] + 4,
                                    g_clickRegionY1[i] - g_clickRegionY0[i] + 4, MENU_BAR_COLOUR, 0);
                        break;
                    }
                }
            }
        } else {
            region = HitTestClickRegions(g_cursorX, g_cursorY);
        }
#else
        int region = HitTestClickRegions(g_cursorX, g_cursorY);
#endif
        if (mode == MAP_MODE_ONE_FRAME) {
            s_mapImageZoom = -1;
            FreeMapImages();
            return;
        }
        if (overlay != NULL) {
            view.zoom = zoom;
            view.originX = originX;
            view.originY = originY;
            ClampMapOrigin(zoom, &originX, &originY);
#ifdef PIRATES_MODERN
            MapItemSubShift overlaySub(view.zoom, view.originX, view.originY);
#endif
            if (overlay(&view) != 0) {
                continue;
            }
        }

        if (region >= MAP_REGION_CITY && region < MAP_REGION_END) {
            if (hoveredRegion == -1) {
                QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            }
            hoveredRegion = region;
        } else {
            hoveredRegion = -1;
        }
        if (region != -1) {
            // What the button under the mouse does; nothing for a city.
            g_strBuffer[0] = '\0';
            int align = HUD_ALIGN_LEFT;
            switch (region) {
            case MAP_REGION_ZOOM_IN:
                g_textFormatter.SetText("Zoom In");
                screenX = g_hudWidth * 4 / 5;
                screenY = g_hudHeight * 2 / 3 + 68;
                align = HUD_ALIGN_RIGHT;
                break;
            case MAP_REGION_ZOOM_OUT:
                screenX = g_hudWidth * 4 / 5 + 82;
                screenY = g_hudHeight * 2 / 3 + 68;
                g_textFormatter.SetText("Zoom Out");
                break;
            case MAP_REGION_UP:
                screenY = g_hudHeight * 2 / 3 - 20;
                screenX = g_hudWidth * 4 / 5 + 42;
                g_textFormatter.SetText("Up");
                align = HUD_ALIGN_CENTRED;
                break;
            case MAP_REGION_DOWN:
                screenY = g_hudHeight * 2 / 3 + 84;
                screenX = g_hudWidth * 4 / 5 + 42;
                g_textFormatter.SetText("Down");
                align = HUD_ALIGN_CENTRED;
                break;
            case MAP_REGION_LEFT:
                screenX = g_hudWidth * 4 / 5 + 12;
                screenY = g_hudHeight * 2 / 3 + 45;
                g_textFormatter.SetText("Left");
                break;
            case MAP_REGION_RIGHT:
                screenX = g_hudWidth * 4 / 5 + 74;
                screenY = g_hudHeight * 2 / 3 + 45;
                g_textFormatter.SetText("Right");
                align = HUD_ALIGN_RIGHT;
                break;
            case MAP_REGION_EVENTS:
                g_textFormatter.SetText(filters[MAP_FILTER_EVENTS]->m_checked == 1 ? "Hide\nEvents" : "Show\nEvents");
                screenX = g_hudWidth * 4 / 5 + 16;
                screenY = g_hudHeight * 2 / 3 - 18;
                align = HUD_ALIGN_RIGHT;
                break;
            case MAP_REGION_ROMANCE:
                g_textFormatter.SetText(filters[MAP_FILTER_ROMANCE]->m_checked == 1 ? "Hide\nRomance" : "Show\nRomance");
                screenX = g_hudWidth * 4 / 5 + 68;
                screenY = g_hudHeight * 2 / 3 - 18;
                break;
            case MAP_REGION_SOLDIERS:
                g_textFormatter.SetText(filters[MAP_FILTER_SOLDIERS]->m_checked == 1 ? "Hide\nSoldiers" : "Show\nSoldiers");
                screenX = g_hudWidth * 4 / 5 + 20;
                screenY = g_hudHeight * 2 / 3 + 78;
                align = HUD_ALIGN_RIGHT;
                break;
            case MAP_REGION_WEALTH:
                g_textFormatter.SetText(filters[MAP_FILTER_WEALTH]->m_checked == 1 ? "Hide\nWealth" : "Show\nWealth");
                screenX = g_hudWidth * 4 / 5 + 64;
                screenY = g_hudHeight * 2 / 3 + 78;
                break;
            }
            // Kept on the screen at the right.
            if (align != HUD_ALIGN_RIGHT) {
                int width = (int)MeasureHudText(NULL, g_strBuffer, s_mapHintSize);
                if (align == HUD_ALIGN_CENTRED) {
                    width /= 2;
                }
                if (screenX + width > g_hudWidth - 5) {
                    screenX = g_hudWidth - width - 10;
                }
            }
            DrawHudText(NULL, g_strBuffer, screenX, screenY, s_mapHintSize, 0xffffffff, align, -1, 0);
        }
        if (focus != -1) {
            GetCityDescription(focus);
            DrawDialogFrame(g_hudWidth - g_hudWidth / 6, g_hudHeight / 3, g_hudWidth / 24,
                            g_hudHeight / 24);
            WordWrap(70, 0);
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 16, g_hudHeight / 8, 60, 0xffffffff, HUD_ALIGN_LEFT,
                        -1, 0);
            g_textFormatter.SetText("@CITYNAME Information", g_cityNames[focus]);
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 16, g_hudHeight / 24 + 4, 95, 0xffffffff,
                        HUD_ALIGN_LEFT, -1, 0);
            DrawCityPrices(focus);
        }
        if (!inPauseMenu) {
            if (focus == -1) {
                DrawContinueButton(g_hudHeight - 100, 0, g_hudWidth - 40, 10);
            } else {
                DrawContinueButton(g_hudHeight - 340, 0, g_hudWidth - 60, 10);
            }
        }

#ifdef PIRATES_MODERN
        if (!g_pPauseMenu->m_open) {
            legend.Set("<A> Continue");
        } else if (focus != -1) {
            legend.Set("<B> Back");
        } else if (cityList.open) {
            legend.Set("<DPAD> Choose   <A> Show   <B> Close");
        } else if (panelActive) {
            legend.Set("<A> Select   <B> Close");
        } else {
            legend.Set("<LS> Scroll   <RS> Zoom   <X> Cities   <Y> Panel   <B> Resume");
        }
#endif
        g_clickButton = 0;
        int input;
        if (g_pPauseMenu->m_open) {
            DrawPauseMenuBackdrop(g_pPauseMenu, true);
            input = GetPauseMenuInput(g_pPauseMenu, false);
#ifdef PIRATES_MODERN
            // WASD scheme: the page's input comes through the "Menu" bindings, which that map leaves empty so names
            // can be typed, so the map's own keys (KeyMap_WASD.ini's [Map], which the maps below read directly) are
            // applied here, after the pause menu has had the key (it takes only F keys, End and PgDn).
            if (g_controlScheme == CTRL_SCHEME_Wasd && g_boundKeyToGameKey != NULL && !WasRawInputFromGamepad()) {
                char name[32];
                sprintf(name, "Map_%03X", input);
                g_boundKeyToGameKey->GetAt(name, input);
            }
#endif
        } else {
            RenderFrame(false, 0.0f, NULL);
            input = GetInput("Map");
        }
#ifdef PIRATES_MODERN
        if (inPauseMenu) {
            input = TrackMapDrag(drag, input, &originX, &originY, zoom);
        } else {
            drag.pressed = false;
        }
        if (inPauseMenu && focus == -1) {
            if (cityList.open) {
                switch (input) {
                case INPUT_KEY_VIRTUAL + VK_UP:
                    MoveMapListSelection(cityList, -1, 0);
                    input = 0;
                    break;
                case INPUT_KEY_VIRTUAL + VK_DOWN:
                    MoveMapListSelection(cityList, 1, 0);
                    input = 0;
                    break;
                case INPUT_KEY_VIRTUAL + VK_LEFT:
                    MoveMapListSelection(cityList, 0, -1);
                    input = 0;
                    break;
                case INPUT_KEY_VIRTUAL + VK_RIGHT:
                    MoveMapListSelection(cityList, 0, 1);
                    input = 0;
                    break;
                case MI_Enter:
                    input = INPUT_KEY_REGION + MAP_REGION_CITY + cityList.cities[cityList.selected];
                    break;
                case MI_Escape:
                case INPUT_KEY_GAMEPAD + GPAD_X:
                    PlayMenuSound(MNS_Back);
                    cityList.open = false;
                    input = 0;
                    break;
                default:
                    if (input >= INPUT_KEY_REGION + s_mapListRegionFirst
                        && input < INPUT_KEY_REGION + s_mapListRegionFirst + s_mapListLines
                        && cityList.first + input - (INPUT_KEY_REGION + s_mapListRegionFirst) < cityList.count) {
                        cityList.selected = cityList.first + input - (INPUT_KEY_REGION + s_mapListRegionFirst);
                        input = INPUT_KEY_REGION + MAP_REGION_CITY + cityList.cities[cityList.selected];
                    }
                    break;
                }
                if (cityList.open) {
                    CentreMapOnCity(cityList.cities[cityList.selected], zoom, &originX, &originY);
                }
            } else if (panelActive) {
                // A click on a filter checks it itself (its widget); Enter on one does it here.
                bool enter = input == MI_Enter;
                input = panelFocus.Filter(input);
                int filter = enter && input >= INPUT_KEY_REGION ? GetMapFilterOfRegion(input - INPUT_KEY_REGION) : -1;
                if (filter != -1) {
                    filters[filter]->SetChecked(filters[filter]->m_checked == 0);
                    PlayMenuSound(MNS_CheckBoxClick);
                    input = 0;
                } else if (input == MI_Escape || input == INPUT_KEY_GAMEPAD + GPAD_Y) {
                    PlayMenuSound(MNS_Back);
                    panelActive = false;
                    input = 0;
                }
            } else if (input == INPUT_KEY_GAMEPAD + GPAD_X) {
                if (BuildMapCityList(cityList)) {
                    PlayMenuSound(MNS_Select);
                    cityList.open = true;
                    MoveMapListSelection(cityList, 0, 0);
                } else {
                    PlayMenuSound(MNS_Error);
                }
                input = 0;
            } else if (input == INPUT_KEY_GAMEPAD + GPAD_Y) {
                PlayMenuSound(MNS_Select);
                panelActive = true;
                if (panelFocus.GetId() == -1) {
                    panelFocus.SetId(MAP_REGION_EVENTS);
                }
                input = 0;
            }
        }
#endif
        if (input >= INPUT_KEY_REGION + MAP_REGION_CITY
            && input < INPUT_KEY_REGION + MAP_REGION_CITY + MAJOR_CITIES) {
            // A city clicked on the pause menu's map: shown close up, as a focus city, until Escape.
            PlayMenuSound(MNS_Select);
            view.zoom = zoom;
            view.originX = originX;
            view.originY = originY;
            focus = input - (INPUT_KEY_REGION + MAP_REGION_CITY);
            inPauseMenu = false;
            zoom = 6;
            MapPositionToScreen(g_cityLocations[focus].xPosMed, g_cityLocations[focus].yPosMed, 6, 0, 0,
                                &screenX, &screenY);
            originX = screenX * s_mapViewWidth / (g_hudWidth * 6) - 87;
            originY = screenY * s_mapViewHeight / ((g_hudHeight - s_mapViewBottomBand) * 6) - 70;
        }
        int step = s_mapScrollStep / zoom;
        switch (input) {
        case MI_PageChanged:
            done = true;
            break;
        case MI_Enter:
        case MI_Escape:
        case MI_Space:
        case INPUT_KEY_REGION + MAP_REGION_CLOSE:
            PlayUiSound(UIS_ButtonClick);
            if (focus == -1 || focusCity != -1) {
                done = true;
            } else {
                focus = -1;
                zoom = view.zoom;
                originX = view.originX;
                originY = view.originY;
                inPauseMenu = true;
            }
            break;
        case '+':
        case INPUT_KEY_VIRTUAL + VK_PRIOR:
        case INPUT_KEY_REGION + MAP_REGION_ZOOM_IN:
            g_zoomLevel = -1;
            break;
        case '-':
        case INPUT_KEY_VIRTUAL + VK_HOME:
        case INPUT_KEY_REGION + MAP_REGION_ZOOM_OUT:
            g_zoomLevel = 1;
            break;
        case INPUT_KEY_REGION + MAP_REGION_UP:
            PlayMenuSound(MNS_Select);
            input = INPUT_KEY_VIRTUAL + VK_UP;
            step *= 5;
            break;
        case INPUT_KEY_REGION + MAP_REGION_DOWN:
            PlayMenuSound(MNS_Select);
            input = INPUT_KEY_VIRTUAL + VK_DOWN;
            step *= 5;
            break;
        case INPUT_KEY_REGION + MAP_REGION_LEFT:
            PlayMenuSound(MNS_Select);
            input = INPUT_KEY_VIRTUAL + VK_LEFT;
            step *= 5;
            break;
        case INPUT_KEY_REGION + MAP_REGION_RIGHT:
            PlayMenuSound(MNS_Select);
            input = INPUT_KEY_VIRTUAL + VK_RIGHT;
            step *= 5;
            break;
        }
#ifdef PIRATES_MODERN
        // The on-screen arrows' click (a step five times a key's); the keys themselves are read as held below.
        bool arrowButtonScroll = step != s_mapScrollStep / zoom;
#endif
        if (inPauseMenu) {
            // The view stays centred on about the same point.
            if (g_zoomLevel < 0 && zoom < s_mapZoomMax) {
                PlayMenuSound(MNS_Select);
                zoom += 2;
                if (zoom == 6) {
                    originX += 40;
                    originY += 27;
                } else {
                    originX += 120;
                    originY += 80;
                }
            }
            if (g_zoomLevel > 0 && zoom > s_mapZoomMin) {
                PlayMenuSound(MNS_Select);
                zoom -= 2;
                if (zoom == 4) {
                    originX -= 40;
                    originY -= 27;
                } else {
                    originX -= 120;
                    originY -= 80;
                }
            }
        }
        g_zoomLevel = 0;
        if (inPauseMenu) {
            // The arrow keys, or the mouse at an edge of the screen.
#ifdef PIRATES_MODERN
            // Widescreen: the real screen's edges. The cursor goes past 0..640 beside the centred 4:3 box, so
            // vanilla's 640 x 480 edges would scroll wherever the mouse is in a side strip.
            int screenLeft;
            int screenTop;
            int screenWidth;
            int screenHeight;
            GetHudScreenRect(&screenLeft, &screenTop, &screenWidth, &screenHeight);
            // The scroll keys (the arrows, or WASD's letters) scroll every frame while held, as the screen's edges
            // do; the original took one step per key press, so a held key crept along by its auto-repeat (and WASD's
            // letters, which do not repeat as arrows, not at all). The edges keep still while the map is dragged.
            float heldX = GetInputAxis(INPUT_AXIS_X, "Map");
            float heldY = GetInputAxis(INPUT_AXIS_Y, "Map");
            // The pad's d-pad scrolls as the left stick (GetInputAxis's fallback) does; the arrows' and sticks' moves
            // are the city list's or the panel's while one is open.
            const GamepadInput& pad = g_gamepads.pads[g_activeGamepadPort];
            if (pad.channels[GPAD_DPAD_LEFT].value != 0.0f || pad.channels[GPAD_DPAD_RIGHT].value != 0.0f) {
                heldX = pad.channels[GPAD_DPAD_LEFT].value != 0.0f ? -1.0f : 1.0f;
            }
            if (pad.channels[GPAD_DPAD_UP].value != 0.0f || pad.channels[GPAD_DPAD_DOWN].value != 0.0f) {
                heldY = pad.channels[GPAD_DPAD_UP].value != 0.0f ? 1.0f : -1.0f;
            }
            if (cityList.open || panelActive) {
                heldX = 0.0f;
                heldY = 0.0f;
            }
            bool edges = !drag.dragging;
            // A held key moves by time, not by frame: a key's step every s_mapKeyScrollMsPerStep, whatever the frame
            // rate (the page draws as fast as it can, so a step a frame made a tap jump).
            unsigned int nowMs = (unsigned int)GetElapsedTimeMs();
            unsigned int elapsedMs = nowMs - keyScrollTimeMs;
            keyScrollTimeMs = nowMs;
            int keyStep = 0;
            if (heldX < -0.5f || heldX > 0.5f || heldY < -0.5f || heldY > 0.5f) {
                if (elapsedMs > s_mapKeyScrollMaxFrameMs) {
                    elapsedMs = s_mapKeyScrollMaxFrameMs;
                }
                keyScrollOwed += (float)(s_mapScrollStep / zoom) * elapsedMs / s_mapKeyScrollMsPerStep;
                keyStep = (int)keyScrollOwed;
                keyScrollOwed -= keyStep;
            } else {
                keyScrollOwed = 0.0f;
            }
            // The screen's edges scroll by time as the held keys do (a step a frame went as fast as the page drew);
            // the arrow buttons' presses are a step each.
            bool edgeLeft = edges && g_cursorX < screenLeft + 2;
            bool edgeRight = edges && g_cursorX >= screenLeft + screenWidth - 2;
            bool edgeUp = edges && g_cursorY < screenTop + 2;
            bool edgeDown = edges && g_cursorY >= screenTop + screenHeight - 2;
            int edgeStep = 0;
            if (edgeLeft || edgeRight || edgeUp || edgeDown) {
                unsigned int edgeMs = elapsedMs > s_mapKeyScrollMaxFrameMs ? s_mapKeyScrollMaxFrameMs : elapsedMs;
                edgeScrollOwed += (float)step * edgeMs / s_mapKeyScrollMsPerStep;
                edgeStep = (int)edgeScrollOwed;
                edgeScrollOwed -= edgeStep;
            } else {
                edgeScrollOwed = 0.0f;
            }
            if (edgeLeft) {
                originX -= edgeStep;
            }
            if (edgeRight) {
                originX += edgeStep;
            }
            if (edgeUp) {
                originY -= edgeStep;
            }
            if (edgeDown) {
                originY += edgeStep;
            }
            if (arrowButtonScroll && input == INPUT_KEY_VIRTUAL + VK_LEFT) {
                originX -= step;
            }
            if (arrowButtonScroll && input == INPUT_KEY_VIRTUAL + VK_RIGHT) {
                originX += step;
            }
            if (arrowButtonScroll && input == INPUT_KEY_VIRTUAL + VK_UP) {
                originY -= step;
            }
            if (arrowButtonScroll && input == INPUT_KEY_VIRTUAL + VK_DOWN) {
                originY += step;
            }
            if (heldX < -0.5f) {
                originX -= keyStep;
            } else if (heldX > 0.5f) {
                originX += keyStep;
            }
            if (heldY > 0.5f) {
                originY -= keyStep;
            } else if (heldY < -0.5f) {
                originY += keyStep;
            }
#else
            if (g_cursorX < 2 || input == INPUT_KEY_VIRTUAL + VK_LEFT) {
                originX -= step;
            }
            if (g_cursorX >= g_hudWidth - 2 || input == INPUT_KEY_VIRTUAL + VK_RIGHT) {
                originX += step;
            }
            if (g_cursorY < 2 || input == INPUT_KEY_VIRTUAL + VK_UP) {
                originY -= step;
            }
            if (g_cursorY >= g_hudHeight - 2 || input == INPUT_KEY_VIRTUAL + VK_DOWN) {
                originY += step;
            }
#endif
        }
        ClampMapOrigin(zoom, &originX, &originY);
    } while (!done);

    g_clickRegionCount = 0;
    s_mapImageZoom = -1;
    FreeMapImages();
    if (!g_pPauseMenu->m_open) {
        FreeMenuFonts();
    }
    if (inPauseMenu || focus != -1) {
        for (int id = s_mapButtonFirst; id < s_mapButtonEnd; ++id) {
            RemovePauseMenuButton(g_pPauseMenu, id);
        }
        for (int i = 0; i < MAP_FILTER_COUNT; ++i) {
            if (filters[i] != NULL) {
                g_pPauseMenu->m_widgets->RemoveWidget(filters[i]);
                filters[i]->GetParent()->DetachChild(filters[i]);
            }
            filters[i] = NULL;
        }
        if (!g_pPauseMenu->m_open && g_pInterface != NULL) {
            delete g_pInterface;
            g_pInterface = NULL;
        }
    }
    for (int slot = 0; slot < MAP_ROUTE_COUNT; ++slot) {
        if (s_mapRoutes[slot] != NULL) {
            delete s_mapRoutes[slot];
            s_mapRoutes[slot] = NULL;
        }
    }
}
