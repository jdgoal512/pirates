#ifndef RENDER_HUDDRAW_H
#define RENDER_HUDDRAW_H

#include <NiColor.h>
#include <NiGeometry.h>
#include <NiNode.h>
#include <NiPoint3.h>
#include <NiTArray.h>
#include <NiTStringMap.h>
#include <NiTexture.h>
#include <NiTriStrips.h>

#include "core/String.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/GameTypes.h"
#include "render/Widescreen.h"
#include "ui/FFont.h"

class SceneModel;


// ---- The interface's coordinates
//
// The interface is drawn in a space g_interfaceWidth x g_interfaceHeight (640 x 480) with (0, 0) top left, whatever the
// window size: DrawHudQuad, DrawHudText and the HUD models (DrawHudModel) place their quads and texts at
// (x - g_interfaceWidth / 2, depth, -(y - g_interfaceHeight / 2)) under the interface root, which the interface camera
// views. Text sizes are percentages scaled by g_windowWidth / DESIGN_WIDTH.
enum {
    DESIGN_WIDTH = 1024,  // the window the interface art and its sizes are made for
    DESIGN_HEIGHT = 768,  // the full-screen backdrops' height
    LAYOUT_WIDTH = 640,   // menu layouts are given in a 640 x 480 space and scaled to the design size
    LAYOUT_HEIGHT = 480,
};

// LoadKeypadModels' layout: a row of g_keypadKeyNames, the nine keys' picture names.
enum eKeypadLayout {
    KPL_Blank = 0,
    KPL_Sailing = 1,
    KPL_ShipBattle = 2,
    KPL_Duel = 3,
    KPL_Dance = 4,
    KPL_Sneak = 5,                     // blank keys (sneak/SneakAroundTown)
    KPL_LandBattle = 6,                // blank keys
    KEYPAD_LAYOUT_COUNT = 7,
};

// DrawHudText's and DrawWorldText's align: one of the horizontal ones, with HUD_ALIGN_WRAP for DrawHudText's word wrap.
enum eHudTextAlign {
    HUD_ALIGN_LEFT = 1,
    HUD_ALIGN_RIGHT = 2,
    HUD_ALIGN_CENTRED = 4,
    HUD_ALIGN_WRAP = 0x40000000,  // wrap at DrawHudText's wrapWidth
};

// DrawHudQuad's flags: the corners' alpha halved or zero (the corners are bottom left, bottom right, top left, top right).
enum eHudQuadFlags {
    HQF_HALF_ALPHA_BOTTOM_LEFT = 0x1,
    HQF_HALF_ALPHA_BOTTOM_RIGHT = 0x2,
    HQF_HALF_ALPHA_TOP_LEFT = 0x4,
    HQF_HALF_ALPHA_TOP_RIGHT = 0x8,
    HQF_NO_ALPHA_BOTTOM_LEFT = 0x10,
    HQF_NO_ALPHA_BOTTOM_RIGHT = 0x20,
    HQF_NO_ALPHA_TOP_LEFT = 0x40,
    HQF_NO_ALPHA_TOP_RIGHT = 0x80,
    HQF_NO_DEPTH_TEST = 0x100,  // drawn over a 3D model that writes depth (test and write off, as DrawHudText's)
    HQF_BACKDROP = 0x200,  // under g_spBackdropRoot instead of the interface root's first child
};

// A text DrawWorldText / DrawHudText drew, kept for the next frame (0x14 bytes) under its text, or its text and
// drawing arguments ("%s,%08x,%d,%d,%d": text, font, x, y, and a number counting the texts of the same key). Drawing
// it again sets used; PurgeTextCache deletes the entries not used since its last call.
struct TextCacheEntry {
    FFontText* text;
    FFont* font;
    bool used;
    int align;
    short angle;  // DrawHudText's angle; 0 for DrawWorldText
};
extern NiTStringPointerMap<TextCacheEntry*> g_textCache;

// ---- World and screen

// Where the world point appears, in interface units; false when it is behind the camera.
bool WorldToScreen(int x, int y, int z, int* screenX, int* screenY);
// WorldToScreen of the point, or else of the first of its four diagonal neighbours at distance that is in front of
// the camera (+,+), (+,-), (-,+), (-,-); false when none is.
bool WorldToScreenAround(int z, int* screenX, int* screenY, int x, int y, int distance);
// The nearest object hit by the ray (origin, dir) under root, its intersection in hit.
bool PickWorldPoint(NiAVObject* root, const NiPoint3& origin, const NiPoint3& dir, NiPoint3& hit);
// The world point under the interface point. With z, the scene under g_spSetRoot hit by the ray, its height in
// z; without (or when nothing is hit), where the ray crosses height 0. False when the point gives no ray.
bool ScreenToWorld(int screenX, int screenY, int* x, int* y, int* z = NULL);

// Switches the scene root's wireframe property on or off (the options page's "Enable Wireframe").
void ToggleWireframe();

// ---- Text

// The colour of an ARGB value.
NiColorA ArgbToColor(unsigned int argb);
// The cached text for the text and arguments not used yet this frame, marked used; NULL when there is none, with key
// left as the key to cache a new one under.
FFontText* FindCachedText(String& key, const char* text, FFont* font, int x, int y, int align, int angle);
// The text at the world point (x, y, z), turned by the three angles (2^32 to a full turn) about Z, X and Y; size in
// percent (of 80); align as DrawHudText's; font NULL for the default font. Resets the text size
// (g_hudTextSize) to 100.
void DrawWorldText(const char* text, unsigned int colour, int x, int y, int z, int angleZ, int angleX, int angleY,
                   int size, int align, FFont* font);
// The width of the text in the font (NULL: the default font) at the text size (g_hudTextSize), in interface
// units. Inline at most of its call sites in the original.
inline double MeasureTextScaled(FFont* font, const char* text)
{
#ifdef PIRATES_MODERN
    // Widescreen: the interface's width in pixels for vanilla's window width (the same at 4:3).
    int pixelWidth = GetInterfacePixelWidth();
    int size = pixelWidth * g_hudTextSize / 1024;
#else
    int size = g_windowWidth * g_hudTextSize / 1024;
#endif
    if (font == NULL) {
        font = g_pDefaultFont;
    }
    g_pCurrentFont = font;
#ifdef PIRATES_MODERN
    return MeasureText(font, text, false) * g_interfaceWidth / pixelWidth * size * 0.01f;
#else
    return MeasureText(font, text, false) * g_interfaceWidth / g_windowWidth * size * 0.01f;
#endif
}
// The height of a line of text in the font (NULL: the default font) at the text size, in interface units. Inline at
// most of its call sites in the original.
inline float GetHudTextHeight(FFont* font, const char* text)
{
#ifdef PIRATES_MODERN
    // Widescreen: the interface's size in pixels for vanilla's window size (the same at 4:3). Vanilla mixes the
    // window's width with its height, so on any other shape its heights are off by (W / H) / (4 / 3).
    int size = GetInterfacePixelWidth() * g_hudTextSize / 1024;
#else
    int size = g_windowWidth * g_hudTextSize / 1024;
#endif
    if (font == NULL) {
        font = g_pDefaultFont;
    }
    g_pCurrentFont = font;
#ifdef PIRATES_MODERN
    return (float)((MeasureTextHeight(text, font) * g_interfaceHeight / GetInterfacePixelHeight() + 2.0f) * size *
                   0.01f);
#else
    return (float)((MeasureTextHeight(text, font) * g_interfaceHeight / g_windowHeight + 2.0f) * size * 0.01f);
#endif
}
// The text at (x, y) in interface units in the font (NULL: the default font); size in percent; align eHudTextAlign,
// with HUD_ALIGN_WRAP wrapped at wrapWidth (interface units); angle in degrees. Resets the text size
// (g_hudTextSize) to 100.
void DrawHudText(FFont* font, const char* text, int x, int y, int size, unsigned int colour, int align, int wrapWidth,
                 int angle);
// "Paused", centred on the screen.
void DrawPausedText(unsigned int colour);

// ---- Quads

// Draws the (srcWidth x srcHeight) part at (u, v) of the texture (NULL: untextured) into the interface rectangle
// (x, y, width, height); flags eHudQuadFlags. Returns the quad, which is attached for this frame.
NiTriStrips* DrawHudQuad(NiTexture* texture, int u, int v, int srcWidth, int srcHeight, int x, int y, int width,
                      int height, unsigned int colour, int flags);
// DrawHudQuad with the texture loaded by name (srcWidth and srcHeight as the loader leaves them).
void DrawHudImage(const char* name, int u, int v, int srcWidth, int srcHeight, int x, int y, int width, int height,
                  unsigned int colour, int flags);

// The cinematic bars: a black quad the width of the screen and an eighth of its height.
SceneModel* CreateLetterbox();
// Draws the bars at the top and the bottom of the screen.
void DrawLetterbox(SceneModel* bars);
// The text over the bottom bar of the letterbox, in the default font, over a shadow that fades upwards.
void DrawLetterboxCaption(const char* text);

// ---- Models

// Sets the alpha property's no-sorter flag on the geometry, making the property when it has none (only to set it).
void SetNoSorter(NiGeometry* geometry, const bool& noSorter);
// SetNoSorter on every geometry under object.
void SetNoSorterAll(NiAVObject* object, bool noSorter);
// A character model loaded under the parent (SceneModel's arguments); a model without the "PC_rank:0" node is
// dressed as the player at his age. Sorted without the alpha sorter, and simplified on a slow machine.
SceneModel* LoadCharacterModel(NiNodePtr parent, const char* path, int x, int y, int width, int height,
                               unsigned int colour, unsigned int flags, int u0, int v0, int u1, int v1);
// Puts the player's flag, colour and sail emblem textures on the ship model.
void RefreshPlayerSkin(SceneModel* model);
// Releases the player's ship textures (and g_pUnusedPlayerAssetIndex).
void ReleasePlayerSkin();
// Loads the on-screen keypad's key pictures (dimmed, normal, highlighted) of the layout (an eKeypadLayout).
void LoadKeypadModels(int layout);
void UnloadKeypadModels();
// Gives the geometry under object that uses "EnvironmentMapNSF" the environment map shader the device supports.
void ApplyEnvironmentMapShader(NiAVObject* object);
// Takes the environment map shaders off the geometry under object, making the environment map (shader map 2) the
// base map.
void StripEnvironmentMaps(NiAVObject* object);
// On a slow machine: strips the environment maps and lowers the textures of the model.
void SimplifyForSlowMachine(NiAVObject* root);

// ---- Other

// Whether the ship carries 1000 gold or more (the plunder pictures' rich variant); false for ship -1.
bool IsRichPrize(int shipIndex);
// Lists the custom files matching the filter (patterns separated by ';') in the user's and the game's custom
// folders into list, each once; returns how many it added.
int EnumerateCustom(String filter, NiTArray<String>* list);
// The first index at or after start of the slot holding name, -1 when there is none.
int FindString(const NiTArray<String>& list, const String& name, unsigned int start);
// Whether a saved game is in one of the save slots (SAVEGAME_SLOT).
bool AnySaveGameExists();
// Sets the Num Lock key's state (the keyboard state on Windows 9x, a key press otherwise).
void SetNumLock(bool on);

#endif
