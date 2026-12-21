#ifndef RENDER_FRAMERENDER_H
#define RENDER_FRAMERENDER_H

#include <NiDynamicEffect.h>
#include <NiPoint3.h>
#include <NiTPointerList.h>
#include <NiTextureAccumulator.h>

// Skips both glow passes -- the cotton-sail bloom (AdvancedLighting::RenderReflectiveGlow) and the advanced
// lighting's world glow. On by default on Android (the bloom's render-to-texture path is broken in the d3d9gles
// backend: a bright top-left region and a sail trail in sea battles); the /noglow cmdline flag forces it off on the
// other platforms for an A/B.
extern bool g_bNoSailGlow;

// The frame: RenderFrame runs one (input clocks, scene updates, DrawScene, present, the screen flash), DrawScene draws
// the world camera's passes. checks/lanes/framerender.md describes the order.

// g_screenId's bits: what the current screen has DrawScene draw (and RenderFrame update). Screens push a whole id
// (PushScreenState) or the current one with bits set or cleared; these are the only names for the bits.
enum eScreenDrawFlags {
    SCREEN_DRAW_SKY = 0x1,                // the sky dome (g_pSkyDome)
    SCREEN_DRAW_TERRAIN = 0x2,            // the landscape's terrains and models, g_spSetRoot
    SCREEN_DRAW_WATER = 0x4,              // the sea's basin (when shown) and its reflection, g_spWaterRoot
    SCREEN_DRAW_CANOPY = 0x8,             // the terrains' canopies
    SCREEN_DRAW_MODELS = 0x10,            // the scene models' layer 0, by texture: opaque first, translucent later
    SCREEN_DRAW_SHADOWS = 0x20,           // the shadow manager's queue (with g_bEnableShadows)
    SCREEN_DRAW_ACTORS = 0x40,            // g_spActorRoot, through a texture accumulator of its own
    SCREEN_DRAW_TRAILS = 0x80,            // g_pTrailList's node
    SCREEN_DRAW_WORLD_TEXT = 0x100,       // g_spWorldTextRoot (DrawWorldText's texts)
    SCREEN_DRAW_SCREEN_POLYS = 0x200,     // the world camera's screen polygons and textures
    SCREEN_DRAW_INTERFACE = 0x400,        // the interface camera (g_spInterfaceRoot: the HUD)
    SCREEN_DRAW_WAKES = 0x800,            // the ships' wakes (g_shipWakes)
    SCREEN_DRAW_BACKDROP = 0x1000,        // g_spBackdropRoot with the interface camera first; DrawScene clears it
    SCREEN_DRAW_MODEL_LAYER1 = 0x2000,    // the scene models' part layers 1..3
    SCREEN_DRAW_MODEL_LAYER2 = 0x4000,
    SCREEN_DRAW_MODEL_LAYER3 = 0x8000,
    SCREEN_DRAW_CUTSCENE = 0x10000,       // g_spCutsceneRoot
    SCREEN_DRAW_BATTLE_MODELS = 0x20000,  // g_spBattleModelParent
    SCREEN_DRAW_TIMED_EFFECTS = 0x40000,  // RenderFrame updates g_timedEffects
    SCREEN_DRAW_WIDGETS = 0x80000,        // g_pInterface, after the world
    // Every pass. Bits 20..27 come with it, though nothing tests them.
    SCREEN_DRAW_ALL = 0x0fffffff,
    // With g_bEnableAdvLighting, RenderFrame renders the advanced lighting's world glow (tested as g_screenId < 0).
    SCREEN_WORLD_GLOW = (int)0x80000000,
};

enum {
    // Direct3D's fixed-function pipeline lights at most eight at once.
    ACTIVE_LIGHT_COUNT = 8,
    // SwitchNearestLights' table.
    SORTED_LIGHT_CAPACITY = 64,
};

// A light of the scene root and its squared distance from the point SwitchNearestLights is given (0 for a
// directional light: always among the nearest).
struct LightDistance {
    int distanceSq;
    NiLight* light;
};

// The game's texture accumulator (its vtable keeps NiTextureAccumulator's type record): every object, blended or not,
// goes into the texture hash, keyed on its base texture and its first decal's texture together, so objects that
// share both are drawn together. NiTextureAccumulator sends blended objects to the back-to-front list instead.
class FDecalTextureAccumulator : public NiTextureAccumulator {
public:
    virtual bool RegisterObject(NiGeometry* pkObject);
};
typedef NiPointer<FDecalTextureAccumulator> FDecalTextureAccumulatorPtr;

// One frame of the game: hides or shows the cursor, advances the input-log clock and the gamepads, updates the
// scene, draws it (DrawScene) and presents it, starts a requested screen flash. keepHud: this frame's HUD quads and
// texts stay for the next (ClearHudNodes is not called), and when the last frame kept them too the scene models are
// not updated. flashDuration > 0 starts a screen flash (g_pendingScreenFlash > 0 replaces it). lightCentre: when
// given, only the eight lights of the scene root nearest it are switched on (the sneaking game's player).
void RenderFrame(bool keepHud, float flashDuration, const NiPoint3* lightCentre);

// Switches on the eight lights of the scene root nearest the point (directional lights first) whose dimmer is above
// 0, and every ambient light whose dimmer is; switches the rest off.
void SwitchNearestLights(const NiPoint3* centre);
// The sea's reflections for the frame: the scene models (the low-detail node on low object detail) and at detail 3
// g_spSetRoot and g_spActorRoot are handed to the water's reflection for its update, then put back on the
// scene root.
void UpdateWaterReflections();
// Draws one part layer of the scene models under g_spModelRoot that the world camera can see. Layer 0 is drawn in
// two passes: the opaque models (opacity 0.35 or more), then with translucent set the others; it also hides a model's
// ropes beyond 4000 units of the camera and shows them again within.
void DrawSceneModelLayer(int layer, bool translucent);
// Empties the HUD for the next frame: the interface root's first child (the HUD's quads and texts) is replaced by a
// new node and every child of g_spWorldTextRoot and g_spBackdropRoot detached; then, with updateModels, the scene
// models are updated.
void ClearHudNodes(bool updateModels);
// Draws the world camera's passes for g_screenId between the renderer's BeginPaint and EndPaint, then the interface
// camera and the widgets. Also the draw function of the screen flash's capture and the screenshot's second frame.
void DrawScene();
#ifdef PIRATES_MODERN
// DrawScene with the last frame's HUD, world text and backdrops put back for the draw (ClearHudNodes holds them until
// the next frame's are cleared): the last frame once more, for a scene fade's capture (render/TimedEffects.h).
void DrawLastFrame();
// Lets go of the last frame's HUD, world text and backdrops: at shutdown, while the engine still exists.
void ReleaseLastFrame();
// DrawScene and the frame's aspect bars (render/Widescreen.h): the frame as presented, for a capture at the back
// buffer's size.
void DrawSceneWithAspectBars();
// Frames drawn over a held picture while the game stands still (the cheat console, cheats/Console.h): Begin sets the
// HUD being drawn aside and gives the overlay an empty node; each PresentOverlayFrame shows that HUD when the screen
// had drawn one, else the last frame (as DrawLastFrame), with this frame's overlay over it, presents it, and empties
// the overlay; End puts the HUD back.
// Nothing of the scene is updated, and the scaled clock stands.
void BeginOverlayFrames();
void PresentOverlayFrame();
void EndOverlayFrames();
#endif

#endif
