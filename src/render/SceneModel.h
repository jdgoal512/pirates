#ifndef RENDER_SCENEMODEL_H
#define RENDER_SCENEMODEL_H

#include <NiAVObject.h>
#include <NiControllerSequence.h>
#include <NiKFMTool.h>
#include <NiNode.h>
#include <NiPoint3.h>
#include <NiRefObject.h>
#include <NiSmartPointer.h>
#include <NiTArray.h>
#include <NiTPointerList.h>
#include <NiTPointerMap.h>
#include <NiTStringMap.h>
#include <NiTextKeyExtraData.h>
#include <NiTimeController.h>

#include "core/Thread.h"
#include "game/GameTypes.h"
#include "render/ModelParts.h"

class NiDynamicEffect;
class SceneModel;
class SceneModelLoad;
struct SceneModelShadow;
class ShadowProjector;
class FTrail;

extern LONG g_sceneModelLoadCount;  // SceneModelLoads made

// ---- The scene model: a .nif / .kfm model (or a textured quad) the game places in the scene or on the HUD

// A reference-counted copy of a name: an animation's, or one of the objects it drives. The animations cloned from one
// share the names, so the count tells the last owner.
class SceneModelName : public NiRefObject {
public:
    explicit SceneModelName(const char* name);
    virtual ~SceneModelName();

    char* m_pcName;
};
typedef NiPointer<SceneModelName> SceneModelNamePtr;

// A named bone's rest pose, snapshotted from a freshly loaded skeleton before any animation poses it. Two uses:
// the town rig's own rest at load (SceneModel::SnapshotRetargetRests -- a lazy animation load can run with the
// bones posed, so the rest cannot be read off them then) and the source skeleton's rest (the manifest's model,
// pc.nif; SceneModel.cpp's source-rest cache).
struct SceneModelRestPose {
    char m_name[64];
    NiTransform m_rest;
};

// One bone of an animation a town rig retargets (SceneModelAnimation::m_bRetarget): the duel's keyframes were
// made for the manifest's own model (pc.nif), whose bones rest elsewhere than the town rig's. Each bone's local
// transform is rebased over the town rig's rest -- M <- K * M, K = rest * srcRest^-1, a per-bone constant --
// which carries the keyframes' bone-local motion delta onto the town rig. m_rest comes from the model's load-time
// snapshot; the constants are computed at the first SetTime/Blend (SetupRetargetKeys, once the source skeleton
// is loaded).
struct SceneModelRetarget {
    bool m_bOk;             // a bone both rigs share, rigid, not head-held, driven by a transform controller
    NiAVObject* m_pBone;    // the town rig's node (re-found under a clone's root)
    NiTransform m_rest;     // the bone's rest at load (the town rig's)
    NiTransform m_srcRest;  // the source bone's rest (pc.nif)
    NiTransform m_k;        // K = m_rest * m_srcRest^-1, the arm bones' less the untuck (SceneModel.cpp)
    NiTransform m_kInv;     // K^-1 = m_srcRest * m_rest^-1, exact for m_k as stored (the hand fix recovers through it)
};

// The town rig's weapon-hand fix (SceneModel::m_bRetargetAtRest): the retarget carries the keyframes' motion onto
// the rig, but the hand's world orientation ends up the rig's own rest-aligned version of the source's, and the
// sword (driven raw under the hand) angles into the ground at contact. Each frame the hand's world orientation is
// set to the source rig's hand's, so the blade and fist follow the choreography. The chain is the retargeted bones
// from "Bip01 NonAccum" to "Bip01 R Hand"; a bone's source-local rotation is recovered as kInv * its local (the
// retarget's own inverse map, time-independent and valid under Blend), their product is the source hand's world
// above NonAccum's parent, and the hand's new local is that world above the forearm's -- the wrist absorbs the
// difference. Built lazily from any retargeted animation (the constants are the same across all of them: same rig,
// same source rest); NULL when the rig's hand is not found, and the retargeted pose then stands.
struct SceneModelHandFix {
    NiAVObject* m_pFrame;      // NonAccum's parent ("Bip01"): the world frame the source chain hangs from
    NiAVObject* m_pHand;       // "Bip01 R Hand": the bone whose world orientation is set
    NiAVObject* m_pForearm;    // "Bip01 R Forearm": the hand's parent, the new local's frame
    unsigned int m_boneCount;  // the chain, NonAccum first
    NiAVObject** m_ppBones;    // NonAccum .. Hand
    NiMatrix3* m_pInvRots;     // per bone: K^-1's rotation (srcRest * rest^-1)
};

// One animation of a scene model: a sequence of its .kfm with its controllers bound to the model's nodes, played by
// time. The text keys "PlaySound,<sound>" and "PlayEffect,<effect>,<node>" fire as the time passes them.
class SceneModelAnimation : public NiRefObject {
public:
    SceneModelAnimation(NiControllerSequence* sequence, NiAVObject* root);
    // A copy for a clone of the model (root): it shares the names and, unless it has particle controllers, the
    // controllers.
    SceneModelAnimation(const SceneModelAnimation& source, NiAVObject* root);
    virtual ~SceneModelAnimation();

    // Looks up each controller's target under the root.
    void FindTargets();
    // A town rig dueling (SceneModel::m_bRetarget): marks the retargetable controllers, reading the rig's bones'
    // rest poses from the model's load-time snapshot (rests; however late the animation loads, the lazy
    // single-animation load can run with the bones posed); SetupRetargetKeys computes each bone's constants at the
    // first SetTime/Blend, once the source skeleton (the manifest's model, pc.nif) is loaded.
    void SetupRetarget(const SceneModelRestPose* rests, unsigned int restCount);
    void SetupRetargetKeys();
    void SetTime(float time);
    void Blend(float time, float weight);
    // Fires the text keys between the last time and this one.
    void ProcessTextKeys(float time);
    void PrintTextKeys();
    // The time of the first text key line that starts with textKey; with no textKey the length.
    float GetKeyTime(const char* textKey);

    SceneModelNamePtr m_spName;
    float m_duration;  // seconds
    float m_lastTime;  // of the last ProcessTextKeys; -1 before the first
    bool m_bCloneControllers;  // a controller is a particle system's: copies get their own
    // True for a town rig's animations under a retargeting manifest -- a duel or the governor's hall (SceneModel::
    // m_bHoldHeadAtRest): the neck, head and jaw controllers are skipped in SetTime/Blend, so those bones hold their
    // rest pose while the body plays the keyframes.
    bool m_bHoldHead;
    // The keyframes were made for the manifest's own model (pc.nif, pc_govm.nif), whose bones rest elsewhere than this
    // rig's: each retargetable bone's local transform is rebased over this rig's rest (M <- K * M, K a per-bone
    // constant), so the motion plays as this rig's version of it. SceneModel::m_bRetargetAtRest.
    bool m_bRetarget;
    bool m_bRetargetKeys;  // SetupRetargetKeys has run, even on failure: never retry
    SceneModelNamePtr m_spSourceModel;  // the manifest's own MODEL: the skeleton the keyframes were made for
    unsigned int m_retargetCount;       // controllers; 0 when !m_bRetarget
    SceneModelRetarget* m_pRetarget;   // by controller; NULL when !m_bRetarget
    NiAVObject* m_pRoot;
    // The skeleton the animations were authored for, when a chosen appearance's model is drawn under them and the two
    // skeletons are named differently (the governor's hall's "RankPC_Bip02" against the character's "Bip01"); NULL
    // otherwise. FindTargets retries a target bone the model lacks under the model's own name.
    SceneModelNamePtr m_spSkeletonRoot;
    unsigned int m_cycleType;  // NiTimeController::CycleType of the last controller
    NiTArray<NiObjectNET*>* m_pTargets;  // by controller; NULL until the first SetTime
    NiTArray<SceneModelNamePtr>* m_pTargetNames;
    NiTArray<NiTimeControllerPtr>* m_pControllers;
    NiTextKeyExtraDataPtr m_spTextKeys;
};
typedef NiPointer<SceneModelAnimation> SceneModelAnimationPtr;

// A load of a scene model's file that runs in the background (render/Renderer's loader). Only what the model uses.
class SceneModelLoad {
public:
    SceneModelLoad() {
        m_pModel = NULL;
        InterlockedIncrement(&g_sceneModelLoadCount);
    }
    // Deletes the model of a load nobody will finish (DestroyRenderer); the base's slot 0 is empty.
    virtual void DiscardModel();
    virtual ~SceneModelLoad();

    // Called when the stream has finished the load (render/Renderer, GameStream::BackgroundLoadOnExit).
    void (*m_pfnLoaded)(SceneModelLoad* load);
    SceneModelNamePtr m_spPath;  // the file to load
    NiNode* m_pScene;  // the loaded scene; NULL when its top object is not a NiNode
    SceneModel* m_pModel;  // NULL once the model has given the load up
};

enum {
    SCENE_MODEL_PART_LISTS = 4,
};

// SceneModel::m_flags. The low bits are Load's flags argument; the rest are set as the model is used.
enum eSceneModelFlags {
    SMF_NONE = 0,                     // a load now, in the foreground
    SMF_BACKGROUND = 0x1,             // load in the background (Load's argument only)
    SMF_RESET_PARTICLES = 0x2,        // ResetParticles was called (applied again on load)
    SMF_WAR_COLOURS = 0x4,            // SetWarColours(true) was called (applied again on load)
    SMF_PEACE_COLOURS = 0x8,          // SetWarColours(false) was called
    SMF_FLAG_PIRATE = 0x10,           // SetShipNation's nation, applied again on load
    SMF_FLAG_ENGLISH = 0x20,
    SMF_FLAG_FRENCH = 0x40,
    SMF_FLAG_DUTCH = 0x80,
    SMF_FLAG_SPANISH = 0x100,
    SMF_FLAG_INDIAN = 0x200,
    SMF_FLAG_MISSION = 0x400,
    SMF_LIT_NODE = 0x800,             // SetLitNode was called (m_pLitNode)
    SMF_LIGHT_SET = 0x1000,           // SetLightSet was called (m_lightSet)
    SMF_NEEDS_UPDATE = 0x2000,        // placed or animated since the last Animate
    SMF_LOCAL_PARTICLES = 0x4000,     // SetLocalParticles was called (applied again on load)
    SMF_UPDATE_CULLED = 0x8000,       // Animate updates culled children too
    SMF_LOAD_ANIMATIONS = 0x10000,    // a .kfm model loads every animation with the model (and drops the .kfm)
    SMF_COPY_GEOMETRY = 0x20000,      // clones get their own geometry data (CopyGeometryData)
    SMF_NO_SORTER = 0x40000,          // the geometry is drawn unsorted (SetNoSorterAll) once the background load is in
#ifdef PIRATES_DC
    SMF_FLAG_VENICE = 0x80000,        // Director's Cut: SetShipNation("ven")
#endif
    SMF_CLONED_FLAGS = SMF_UPDATE_CULLED | SMF_COPY_GEOMETRY,
};

// SceneModel::m_shipOptions: the ship's upgrades the model shows.
enum eSceneModelShipOptions {
    SHIP_OPTION_COPPER = 0x1,  // copper plating
    SHIP_OPTION_COTTON = 0x2,  // cotton sails
};

// The colour argument for an untinted quad or text model (a .nif model does not use it).
const unsigned int MODEL_WHITE = 0xffffffff;

// m_magic: Reset writes the first, Register the second ("FIRE", "AXIS").
const unsigned int SCENE_MODEL_RESET = 0x46495245;
const unsigned int SCENE_MODEL_REGISTERED = 0x41584953;

typedef NiTPointerMap<unsigned int, SceneModelAnimationPtr> SceneModelAnimationMap;

// A model loaded from a .nif / .kfm file (a .dds / .tga / .pcx path, or none, makes a textured quad at (x, y, width,
// height) in screen units), drawn as a HUD model (DrawHudModel) or placed in the scene (Draw). Each draw in a frame takes
// a free copy from the model's pool of instances (m_pNextInstance); on low object detail the low-detail model is drawn
// instead. Reference counted (NiRefObject).
class SceneModel : public NiRefObject {
public:
    // The static models (arrays of them) are made empty and loaded later.
    SceneModel() {}
    // Inline at most of its call sites in the original; the same as the constructor below.
    SceneModel(const char* path, unsigned int flags, NiNode* parent, int x, int y, int width, int height,
               unsigned int colour, int u0, int v0, int u1, int v1) {
        Load(path, flags, parent, x, y, width, height, colour, u0, v0, u1, v1);
    }
    SceneModel(NiNode* parent, const char* path, int x, int y, int width, int height, unsigned int colour, int u0,
               int v0, int u1, int v1, unsigned int flags = SMF_BACKGROUND);
    virtual ~SceneModel();

    // .kfm / .nif files load in the background when flags has SMF_BACKGROUND.
    void Load(const char* path, unsigned int flags, NiNode* parent, int x, int y, int width, int height,
              unsigned int colour, int u0, int v0, int u1, int v1);
    // Frees what Load made (cancelling a background load) and the timed effects playing the model; the copies of the
    // pool go with the original.
    void Unload();
    // Empties the model for a load under parent (NULL: for good).
    void Reset(NiNode* parent);
    // Done when the root is loaded: lists the model, sets up its parts, and marks it registered.
    void Register();
    // Applies the load flags to the loaded model.
    void ApplyLoadFlags();
    // The root node, once the background load has finished; the low-detail model's on low object detail.
    NiNode* GetRoot();
    // Attaches the root to the parent for drawing, once a frame; true when it was not attached yet.
    bool Attach(int size);
    // Takes the root off its parent; true when it was attached.
    bool Detach();
    // The first copy in the pool not drawn this frame, a new copy when all are.
    SceneModel* GetFreeInstance(bool copyGeometry);
    // A new model sharing this one's loaded data (copyGeometry: with its own geometry data, CopyGeometryData).
    SceneModel* Clone(bool copyGeometry);
    void SetUpdateCulled(bool on);
    // The model's particle systems (NiParticleSystem) in local space, here and on the low-detail model.
    void SetLocalParticles();
    // Every NiParticleSystem at or under object in local space (not world space).
    void SetLocalParticles(NiAVObject* object);
    // Resets the old-style particle systems (NiParticleSystemController) at and under object; NULL: the root's, and the
    // low-detail model's.
    void ResetParticles(NiAVObject* object);
    // Switches the model's lights on that are in the light set (a light whose own or parent's "UserPropBuffer" names
    // "setNN"; set 0: every light), the others off.
    void SetLightSet(int set);
    // Lets the model's lights affect the node.
    void SetLitNode(NiNode* node);
    // Takes the model's lights off the node again.
    void ClearLitNode(NiNode* node);
    // The animation with that id, loaded from the model's .kfm the first time; NULL when it has none.
    SceneModelAnimation* GetAnimation(int animation);
    // How long the animation runs in seconds; animation -1 is the model's own.
    float GetAnimationDuration(int animation)
    {
        if (animation == -1) {
            return m_duration;
        }
        SceneModelAnimation* found = GetAnimation(animation);
        return found != NULL ? found->m_duration : 0.0f;
    }
    // In ms: the time of the animation's text key of that name, or with no name its length (animation -1: the
    // model's own length). Mostly inlined, where it reads as GetAnimationDuration * 1000.
    int GetAnimationKeyTimeMs(int animation, const char* textKey);
    // The same in seconds; 0 for an animation the model does not have. Inline in the original.
    float GetAnimationKeyTime(int animation, const char* textKey)
    {
        if (animation == -1) {
            return m_duration;
        }
        float time = 0.0f;
        SceneModelAnimation* found = GetAnimation(animation);
        if (found != NULL) {
            time = found->GetKeyTime(textKey);
        }
        return time;
    }
    int GetAnimationDurationMs(int animation)
    {
        return GetAnimationKeyTimeMs(animation, NULL);
    }
    // Places and draws the model for this frame at (x, y, z), turned by the rotation; size in percent; the
    // animation (-1: the model's own) at timeMs into it. Returns the copy drawn (each draw of a frame takes the next
    // copy from the model's pool; land/LandBattleDraw sets the flag texture on it), NULL while the model is not loaded.
#ifdef PIRATES_MODERN
    // timeMs in exact milliseconds (the clocks are, game/GameGlobals.h): whole ones held the pose over the frames
    // sharing a millisecond above 1000 frames a second.
    SceneModel* Draw(int x, int y, int z, const NiMatrix3& rotation, int size, int animation, double timeMs);
    // The same at a position in fractions of a unit (DrawModelAtF); the int one is this one.
    SceneModel* Draw(float x, float y, float z, const NiMatrix3& rotation, int size, int animation, double timeMs);
#else
    SceneModel* Draw(int x, int y, int z, const NiMatrix3& rotation, int size, int animation, int timeMs);
#endif
    // Draws a copy (with its own geometry) of a model with a "ProjectedPlane" strip (land/'s Projected.nif) for this
    // frame: the plane laid on the terrain around the heightmap sample nearest (x, y), the texture (a file name for
    // LoadInterfaceTexture; NULL keeps the one it has) on it centred on (x, y), turned to the heading and larger as
    // size (percent) grows. While the copy is still at (x, y) it is only marked drawn, unless force. Returns the
    // copy, NULL while the model is not loaded or has no such strip.
    SceneModel* DrawProjected(int x, int y, int heading, int size, const char* texture, bool force);
    // Sets the animation's time (and the low-detail model's) without drawing.
#ifdef PIRATES_MODERN
    SceneModel* SetAnimationTime(int animation, double timeMs);
#else
    SceneModel* SetAnimationTime(int animation, int timeMs);
#endif
    // Blends another animation in at a weight in percent, at timeMs into it (wrapped to its length). Returns this.
#ifdef PIRATES_MODERN
    SceneModel* BlendAnimation(int animation, double timeMs, int weightPercent);
#else
    SceneModel* BlendAnimation(int animation, int timeMs, int weightPercent);
#endif
    // Applies the animation time to the nodes and updates them.
    void Animate();
    // Shows or hides (app-culls) the node of that name, or the root, here and on the low-detail model. False when
    // there is no such node.
    bool ShowNode(const char* name, bool show);
    // Mostly inline in the original.
    bool HideNode(const char* name, bool hide)
    {
        if (m_pLowDetail != NULL) {
            m_pLowDetail->HideNode(name, hide);
        }
        return ShowNode(name, !hide);
    }
    // The ship model's damage, in percent: the hull in steps of 20 (the "ship_hull_damage%03d.dds" decal), the sails
    // in steps of 6; on the low-detail model too.
    void SetHullDamage(int damage);
    void SetSailDamage(int damage);
    // The hull's "ship_playercolor_*" decal with or without its "_war" variant.
    void SetWarColours(bool war);
    // The ship's upgrades shown (m_shipOptions): the copper plating as the playercolor decal's "_copper" detail map.
    void ApplyShipOptions(unsigned int options);
    // Copper plating on the hull (bit 0 of m_shipOptions), for this model and the low-detail one.
    void SetCopperPlating(unsigned char on);
    // Cotton sails (bit 1 of m_shipOptions), for this model and the low-detail one.
    void SetCottonSails(unsigned char on);
    // The ship model in the colours of the nation code ("pir", "eng", "fre", "dut", "spa", "ind", "mis"; anything else
    // changes nothing): its flag unless ownFlag (a named captain's), crew, hull colour, sail emblems unless
    // plainSails (the player's fleet), pennant. Kept in m_flags for a model still loading.
    void SetShipNation(const char* code, bool ownFlag, bool plainSails);
    // Swaps the texture of the model's "flag_*" node for the one the code names (a nation code of g_nationCodes, a
    // captain's name such as "henrymorgan") with the variant (land battle flags: 0 tattered .. 3 whole; ships pass
    // -1), on the low-detail model too. Mostly inline in the original, like the three below.
    void SetFlagTexture(const char* code, int variant)
    {
        if (m_pLowDetail != NULL) {
            m_pLowDetail->SetFlagTexture(code, variant);
        }
        SetFlagNodeTexture(m_pRoot, code, variant);
    }
    // The nation's textures on the crew ("ship_crewman_*"), the hull colour ("ship_playercolor_*"), the pennant
    // ("pennant_*") and the sails' emblems (the decals "ship_sail_emblem_lrg_*" / "_sml_*").
    void SetCrewNation(const char* code)
    {
        if (m_pLowDetail != NULL) {
            m_pLowDetail->SetCrewNation(code);
        }
        SetNationTexture(m_pRoot, "ship_crewman_*", code);
    }
    void SetHullNation(const char* code)
    {
        if (m_pLowDetail != NULL) {
            m_pLowDetail->SetHullNation(code);
        }
        SetNationTexture(m_pRoot, "ship_playercolor_*", code);
    }
    void SetPennantNation(const char* code)
    {
        if (m_pLowDetail != NULL) {
            m_pLowDetail->SetPennantNation(code);
        }
        SetNationTexture(m_pRoot, "pennant_*", code);
    }
    void SetSailEmblems(const char* code);
    // Shows or hides the rigging (the geometry textured "ship_rope*"), here and on the low-detail model, when it is
    // not so already.
    void ShowRopes(bool show);
    // The ship's pennant (the "Dummy_pennant" node) at a size in percent; 100 is 80 on a sloop and 70 on a tartane;
    // 0 takes it off.
    void SetPennant(int size);
    // How far the sails are spread in percent (100 on a ship under sail, 33 on a captured or sinking one); a ship
    // with a low-detail model shows its "Sails_F" set below 100 and its "Sails_U" / "Sail_U" sets at 100.
    void SetSailSpread(int percent);
    // Turns the flag pivots and pennants about their Z axis (2^32 to a full turn), and the low-detail model's.
    void SetZRotation(int angle);
    // Below full sail spread: the sails take the main sail dummy's turn (its Z angle, a third of it, a quarter on
    // sloop1.nif); the dummy is "Dummy MainSail" on sloop1.nif, else the first "Dummy..." at or up to three parents
    // above "Bone_CNTR_sail_main*".
    void TurnSailsWithMainSail();
    // The model's opacity in percent (0..100), as its materials' alpha and an alpha property on the root (taken off
    // again at 100); blendGeometry: the geometry's own alpha properties are switched to blending too (the low-detail
    // model is not given it).
    void SetOpacity(int percent, bool blendGeometry);
    // The material alpha of every geometry at or under object; blendGeometry: their alpha properties blend (source
    // alpha, inverse source alpha).
    void SetMaterialAlpha(NiAVObject* object, float alpha, bool blendGeometry);
    // Whether hull damage attaches the ship hull shader again (ShowHullDamage); false for ship type 0.
    void SetHullShader(bool on);
    // A second model drawn instead of this one on low object detail, loaded from path under the same parent.
    bool SetLowDetailModel(const char* path);
    // Through the object and its children: geometry whose "UserPropBuffer" starts with "CastShadow" casts a shadow.
    void FindShadowCasters(NiAVObject* object);
    // A shadow (SceneModelShadow) for each geometry at or under the object.
    void AddShadows(NiAVObject* object);
    // Removes the shadow cast from the node; false when it has none.
    bool RemoveShadow(NiAVObject* node);
    // The sword trail between the root's "fx_dummy_trail_top" and "fx_dummy_trail_bottom", replacing any other.
    void SetUpTrail(NiAVObject* root);
    // Takes the trail off and deletes it when the node is one of its two ends; false otherwise.
    bool RemoveTrail(NiAVObject* node);
    // Adds every light under the nodes at or under object to m_pLights.
    void CollectLights(NiAVObject* object);
    // At and under object: the "sail*" geometry into m_pSails; each geometry and billboard into the part list of its
    // layer ("L:<digit>" in its or its parent's "UserPropBuffer"; L:0 is layer 1 unless the name has "hull" or
    // "rudder", L:1 is layer 2, none is layer 1).
    void SortParts(NiAVObject* object);
    // Moves the parts of every other list into the list keep, here and on the low-detail model.
    void MergeParts(int keep);
    // Places and draws the textured quad (a model made by LoadQuad) for this frame: four corners, their texture
    // coordinates in thousandths and their ARGB colours. Returns the copy drawn.
    SceneModel* DrawQuad(int x0, int y0, int z0, int x1, int y1, int z1, int x2, int y2, int z2, int x3, int y3, int z3,
                         int u0, int v0, int u1, int v1, int u2, int v2, int u3, int v3, unsigned int colour0,
                         unsigned int colour1, unsigned int colour2, unsigned int colour3);
    // Detaches every child of the node, removing the timed effects attached to them, the sword trail ending at one,
    // the shadows of geometry, recursively.
    void EmptyNode(NiNode* node);
    // Binds the model's animations to its nodes again (after a node was attached).
    void RebindAnimations();
    // The root's z-buffer property (made when it has none): test and write. Nothing while the model is loading on
    // another thread.
    void SetZBuffer(bool test, bool write);
    // Turns the shadows' light directions towards m_lightDirection by the fraction.
    void BlendShadowDirection(float fraction);
    // Hands the model's shadows to the shadow manager for this frame.
    void QueueShadows();

    // Load's parts: a .nif (in the background with SMF_BACKGROUND), a .kfm and its .nif, a text (any other path) in
    // the colour, a quad textured with the image (or untextured, path NULL).
    bool LoadNifFile(const char* path);
    bool LoadKfmFile(const char* path);
    bool LoadText(const char* text, unsigned int colour);
    bool LoadQuad(const char* path, int x, int y, int width, int height, unsigned int colour, unsigned char flags,
                  int u0, int v0, int u1, int v1);
    // When the background load of the model's .nif has finished (SceneModelLoad::m_pfnLoaded).
    static void OnBackgroundLoaded(SceneModelLoad* load);
    // A town rig dueling (m_bRetargetAtRest): snapshots the rig's bones' rest poses at load, before any animation
    // poses them, for the retarget (SceneModelAnimation::SetupRetarget reads them however late it loads).
    void SnapshotRetargetRests();
    // The weapon-hand fix (m_bRetargetAtRest, SceneModelHandFix): BuildHandFix runs once, lazily, from the first
    // retargeted animation Animate sees; ApplyHandFix runs each Animate after the downward pass and sets the hand's
    // world orientation to the source rig's hand's, so the sword follows the choreography instead of angling into
    // the ground at contact.
    void BuildHandFix(SceneModelAnimation* animation);
    void ApplyHandFix(float time);

    unsigned int m_magic;  // SCENE_MODEL_RESET, SCENE_MODEL_REGISTERED
    int m_createdMs;       // GetElapsedTimeMs at the last Reset
    SceneModel* m_pNextInstance;
    SceneModel* m_pPrevInstance;  // NULL on the original model
    NiNode* m_pParent;            // the node the model is attached under
    NiNodePtr m_pRoot;
    unsigned int m_flags;         // eSceneModelFlags
    bool m_bDrawn;                // drawn this frame
    bool m_bLightsScene;          // the model's lights light the scene root while it is attached
#ifdef PIRATES_MODERN
    // In double: a float's step passes a millisecond after 2.3 hours of the clock, and Draw compares it to tell a
    // new frame's time from the last.
    double m_time;                // seconds into the animation
#else
    float m_time;                 // seconds into the animation
#endif
    float m_duration;             // seconds, of the model's own animation; -1 for one that does not end
    int m_animation;              // drawn with; -2 before the first draw
    int m_width;
    int m_height;
    unsigned int m_shipOptions;   // bit 0: copper plating, bit 1: cotton sails
    int m_hullDamage;             // SetHullDamage's step, 0..5; -1 before the first
    int m_sailDamage;             // SetSailDamage's percent, a multiple of 6
    int m_sailSpread;             // percent
    bool m_bHullShader;           // ShowHullDamage attaches the hull shader again
    bool m_bRopesHidden;          // ShowRopes(false)
    SceneModelLoad* m_pLoading;   // non-null while the background load runs (GetRoot waits for it)
    void (*m_pfnOnLoaded)();      // called once the model is registered
    NiNode* m_pLitNode;           // SetLitNode's node
    int m_lightSet;               // SetLightSet's
    NiAVObject* m_pAnimationRoot; // the node of the .kfm's model root
    NiPointer<NiKFMTool> m_spKfm;
    // The scene manifest's own model root, captured before a chosen appearance's override (LoadKfmFile) replaces it;
    // set only when the two differ, so LoadAnimations hands it to the animations to remap their bone names.
    SceneModelNamePtr m_spNativeModelRoot;
    // The chosen appearance's texture override (PlayerAppearanceInfo::texture), drawn over the model's own once the
    // model is loaded: inline in LoadKfmFile, or in OnBackgroundLoaded for the background-loaded player manifests
    // (the leader and shipwright scenes). NULL keeps the .nif's own textures.
    const char* m_pAppearanceTexture;
    // True when a town appearance (PlayerAppearanceInfo::townRig) is drawn under a scene manifest it does not
    // animate (PlayerAppearanceTownRigRetargets false -- the intro, the land battle, MainCharTest): the manifest's
    // animations were made for the player's rig and contort this one's face, so none are loaded or played
    // (GetAnimation returns NULL) and the model is drawn at its rest pose.
    bool m_bSkipSceneAnimations;
    // True when a town appearance is drawn under a retargeting manifest instead -- a duel, the governor's hall, the
    // tavern, the ball, the town's other leader meetings: the body plays the manifest's keyframes (the town rig has
    // every bone but "Bip01 Spine3"), but the neck, head and jaw are held at their rest pose so the face stays clean
    // (SceneModelAnimation::m_bHoldHead skips those controllers).
    bool m_bHoldHeadAtRest;
    // True when a town appearance holds its head (m_bHoldHeadAtRest) and the manifest names its model
    // (m_spSourceModel): the keyframes are retargeted over the town rig's rest pose (SceneModelAnimation::
    // SetupRetarget).
    bool m_bRetargetAtRest;
    // True for an appearance whose model needs geometry the packs do not draw (PlayerAppearanceInfo::pegLegs -- the
    // bartender's bust mesh): the fix goes on at load, on both paths, once the root exists (AttachPegLegs).
    bool m_bPegLegs;
    SceneModelNamePtr m_spSourceModel;  // the manifest's own MODEL (pc.nif, pc_govm.nif), captured in LoadKfmFile
                                        // before the town rig's model replaces it
    // The rig's bones' rest poses, snapshotted at load (SnapshotRetargetRests, before any animation poses them):
    // the retarget reads them however late its animation loads (SceneModelAnimation::SetupRetarget).
    SceneModelRestPose* m_pRestPoses;
    unsigned int m_retargetRestCount;
    // The weapon-hand fix state (SceneModelHandFix): built lazily from the first retargeted animation (ApplyHandFix);
    // NULL until then, or when the build fails. m_bHandFixTried: the build has run, success or failure -- never retry.
    SceneModelHandFix* m_pHandFix;
    bool m_bHandFixTried;
    FTrail* m_pTrail;             // the sword trail
    NiPoint3 m_lightDirection;
    NiPoint3 m_shadowPoint;
    NiTArray<SceneModelShadow*>* m_pShadows;
    NiTArray<NiDynamicEffect*>* m_pLights;
    NiTArray<NiAVObject*>* m_pSails;  // the "sail*" geometry (SortParts): lit by the advanced lighting with cotton sails
    ShadowProjector* m_pShadowProjector;
    NiTArray<NiAVObject*>* m_parts[SCENE_MODEL_PART_LISTS];  // [1]: the pennant
    SceneModelAnimationMap* m_pAnimations;
    float m_opacity;
    bool m_bProjected;            // DrawProjected placed the model at m_projectedX / Y
    int m_projectedX;
    int m_projectedY;
    int m_unusedB8;               // -1 from Reset; nothing reads it
    NiPointer<SceneModel> m_pLowDetail;
};
typedef NiPointer<SceneModel> SceneModelPtr;

// ---- The models' globals

extern Mutex g_sceneModelMutex;  // held while a model is registered, unloaded or set up
extern NiTArray<SceneModel*> g_sceneModels;  // the registered models
// The models attached for drawing, with the time they were attached (GetElapsedTimeMs).
extern NiTPointerMap<SceneModel*, int> g_attachedSceneModels;
// The effect models the text keys play ("PlayEffect,<name>"), by name; a reference per animation that plays it.
extern NiTStringMap<SceneModelPtr> g_effectModels;
// The attached models whose parent is g_spModelRoot, by root.
extern NiTPointerMap<NiAVObject*, SceneModel*> g_sceneModelsByRoot;
extern unsigned int g_maxAttachedSceneModels;
extern bool g_bHudDepthReversed;
extern NiNodePtr g_spPennantModel;  // "Pennant_Morphing.nif", cloned for each pennant
extern NiTPointerList<SceneModelLoad*>* g_pSceneModelLoads;  // the background loads not finished
extern const char* g_object3dRemarkGroup;
// The first address past the game's static data: a model at or below it is a static one (unloaded, not deleted).
extern char g_endOfStaticData;

// A ship type's model is g_shipTypeModels[type % 9]; each villain ship's model is a clone of it.
#ifdef PIRATES_DC
extern SceneModel g_shipTypeModels[DC_SHIP_KIND_SLOTS];  // Director's Cut: [DC_CARRACK_KIND] carrack.kfm, [DC_GALLEASS_KIND] barque.kfm
#else
extern SceneModel g_shipTypeModels[9];
#endif
// One per ship upgrade (bit of eShipUpgrades).
#ifdef PIRATES_DC
extern SceneModel g_upgradeIconModels[9];
#else
extern SceneModel g_upgradeIconModels[8];
#endif

bool OutputObject3DRemarksF(int level, const char* format, ...);
// Unloads (static ones) or deletes every model, when the engine shuts down.
void ReleaseSceneModels();
// Once a frame: animates the models drawn this frame and detaches the rest (deleting the pool copies among them).
void UpdateSceneModels();
// The depth of the next HUD model, quad or text: each one drawn in a frame a little nearer (g_hudModelCount / 100, or
// / -100 with g_bHudDepthReversed). Inline in DrawHudQuad and DrawHudText in the original.
float NextHudModelDepth();
// The model on the HUD at (x, y) in screen units, the size in percent, turned by rotation degrees. Returns the copy
// drawn, NULL while the model is not loaded.
SceneModel* DrawHudModel(SceneModel* model, int x, int y, float scale, float rotation);

// (left, top) is the corner of the scaled model. The same helper is in game/ShipSpawn.cpp as DrawHudModelScaled.
__forceinline SceneModel* DrawSceneModelScaled(SceneModel* model, int left, int top, float scale, float rotation = 0.0f)
{
    if (model == NULL) {
        return NULL;
    }
    int y = (int)(model->m_height * scale * 0.005f + top);
    int x = (int)(model->m_width * scale * 0.005f + left);
    return DrawHudModel(model, x, y, scale, rotation);
}
// Draws the model on the HUD at (x, y) in screen units (z, negative, towards the viewer), turned by three angles
// (2^32 to a full turn); size in percent; the animation (-1: the model's own) at timeMs into it. Returns the model.
#ifdef PIRATES_MODERN
SceneModel* DrawInterfaceModelAt(int z, int x, int y, SceneModel* model, int angleX, int angleY, int angleZ, int size,
                         int animation, double timeMs);
#else
SceneModel* DrawInterfaceModelAt(int z, int x, int y, SceneModel* model, int angleX, int angleY, int angleZ, int size,
                         int animation, int timeMs);
#endif
// Places the model at (x, y, z), turned by three angles; size in percent; the animation (-1: the model's own) at
// timeMs into it. Returns the copy drawn.
#ifdef PIRATES_MODERN
SceneModel* DrawModelAt(SceneModel* model, int x, int y, int z, int angleX, int angleY, int angleZ, int animation,
                         double timeMs, int size);
#else
SceneModel* DrawModelAt(SceneModel* model, int x, int y, int z, int angleX, int angleY, int angleZ, int animation,
                         int timeMs, int size);
#endif
#ifdef PIRATES_MODERN
// DrawModelAt at a position in fractions of a unit, for what moves less than a unit a frame at high frame rates (the
// original's whole units made it step on some frames and stand on others).
SceneModel* DrawModelAtF(SceneModel* model, float x, float y, float z, int angleX, int angleY, int angleZ,
                         int animation, double timeMs, int size);
#endif

#endif
