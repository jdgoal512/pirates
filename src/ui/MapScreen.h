#ifndef UI_MAPSCREEN_H
#define UI_MAPSCREEN_H

#include "game/GameState.h"
#include "game/GameTypes.h"
#include "render/SceneModel.h"

struct PathNode;
class PathFinder;

// The world map: the map screen (ShowMap), the views of a route on it, the coast-distance map, and the map's
// images and labels.

// The part of the map shown: the map image's pixel at origin comes to the screen's corner, zoom times enlarged.
struct MapView {
    int zoom;
    int originX;
    int originY;
};

// Drawn by ShowMap over the map each frame; returns 0.
typedef int (*MapOverlayFn)(const MapView* view);

// What ShowMap does: run until the map is left, or draw one frame and return (nobody passes that).
enum eShowMapMode {
    MAP_MODE_RUN = 0,
    MAP_MODE_ONE_FRAME = 2,
};
// The map screen centred on the cell, at zoom 2, 4 or 6 (other zooms but 1 are rounded up to even; no caller
// passes 1), until it is left. overlay (or NULL) is drawn over the map each frame; a nonzero return skips the rest of
// the frame. inPauseMenu: the pause menu's map page, with its buttons, filter check boxes and city click regions; a
// city clicked there is shown as with focusCity until Escape. focusCity: the one city labelled and described, -1 for
// all. mode: an eShowMapMode.
void ShowMap(int xPosLo, int yPosLo, int zoom, int mode, MapOverlayFn overlay, bool inPauseMenu, int focusCity);

// The distance from land, by map cell: 0 on land, then 1, 2, ... out to sea, MAX_COAST_DISTANCE everywhere
// farther.
enum {
    MAX_COAST_DISTANCE = 5,
};
void FillInMinDistanceToCoastMap(int xPosLo, int yPosLo, int distance);
void InitializeMinDistFromCoastMap();

// True where a city on the pause menu's map gets no click region: below y 410, or near one of four points (screen
// units): the zoom and arrow buttons and the filter check boxes at the lower right.
bool IsMapPointUnderPauseMenu(int x, int y);
// Into g_strBuffer: what the player knows of the city, ending with a line break.
void GetCityDescription(int cityIndex);
// The screen position of a map position (med units) in the view; false when it is farther than half a screen
// outside it.
bool MapPositionToScreen(int xPosMed, int yPosMed, int zoom, int originX, int originY, int* x, int* y);

// What ShowShipRouteOnMap labels the ship with.
enum eShipRouteKind {
    SRK_None = 0,
    SRK_EvilSpaniard = 1,
    SRK_Smuggler = 2,
    SRK_ShipName = 3,
};

// ShowShipRouteOnMap's overlay: the route's dashes, the ship and the title.
int DrawShipRouteOverlay(const MapView* view);
// Shows the map around the ship's route from its starting city to its destination, with the title over it; kind
// is an eShipRouteKind. g_strBuffer is kept.
void ShowShipRouteOnMap(const char* title, int shipIndex, int kind);
// ShowCityRouteOnMap's overlay: the title and the route's dashes.
int DrawCityRouteOverlay(const MapView* view);
// Shows the map around the sea route between the two cities, with the title over it. Empties g_strBuffer.
void ShowCityRouteOnMap(const char* title, int fromCity, int toCity);

// The two routes a route view draws, each found once (under the wait cursor) and kept until ShowMap returns.
enum {
    MAP_ROUTE_COUNT = 2,
};
// The routes' path finder callbacks: the straight-line distance between two cells, and the cost of a step (more
// on high ground, a little less far from the coast).
int MapRouteEstimate(int x0, int y0, int x1, int y1);
int MapRouteStepCost(PathNode* from, PathNode* to, int event, void* userData, PathFinder* finder);
int MapRouteCanStep(PathNode* from, PathNode* to, int event, void* userData, PathFinder* finder);
// Finds a sea route from cell (xFrom, yFrom) to (xTo, yTo) (lo units) into route slot `slot`, if that slot has
// none yet.
void FindMapRoute(int slot, int xFrom, int yFrom, int xTo, int yTo);
// Draws the routes' first dashCount dashes in the view, one dash every 13 screen units or so; 1 when the routes
// ran out first.
int DrawMapRoutes(int dashCount, const MapView* view);

// The goods' prices in the city, right of the map, when they are known.
void DrawCityPrices(int cityIndex);

// The map image at a zoom of 2, 4 or 6: a 1024 x 646 part of CaribbeanMap<zoom>.bmp with its corner at
// (originX, originY) of the map in the view's pixels, drawn into the screen rectangle.
void DrawMapImage(int zoom, int originX, int originY, int x, int y, int width, int height, unsigned int colour);
// Reads CaribbeanMap<zoom>.bmp's headers and palette.
void LoadMapBitmapHeader(int zoom);
// Gives back the map image and the route dash model.
void FreeMapImages();

// The labels of the map: for each of the three zooms (2, 4, 6) and each city, where its name goes and how.
enum {
    MAP_LABEL_ZOOMS = 3,
    MAP_LABEL_CITIES = MAJOR_CITY_COUNT,  // (maplabel.dta's layout; DC: Bermuda's labels are the reset values)
    MAP_LABEL_SETS = 2,
};
struct MapLabelSet {
    int red;
    int green;
    int blue;
    int font;  // 1, 2, else the default font
    int unused10;  // cleared and loaded, never read
    int xOffset[MAP_LABEL_ZOOMS][MAP_LABEL_CITIES];
    int yOffset[MAP_LABEL_ZOOMS][MAP_LABEL_CITIES];
    int size[MAP_LABEL_ZOOMS][MAP_LABEL_CITIES];
    int angle[MAP_LABEL_ZOOMS][MAP_LABEL_CITIES];
};
typedef char _check_size_MapLabelSet[sizeof(MapLabelSet) == 0x854 ? 1 : -1];
// The labels when assets\data\maplabel.dta is missing.
void ResetMapLabels();
void LoadMapLabels();

#endif
