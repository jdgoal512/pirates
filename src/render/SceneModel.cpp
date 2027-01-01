#include "render/SceneModel.h"

#include <ctype.h>
#include <math.h>
#include <new>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#if defined(PIRATES_MACOS)
#include <algorithm>
#include <utility>
#include <vector>
#endif

#include <NiPSysModifierCtlr.h>
#include <NiTextureTransformController.h>

#include "audio/GameAudio.h"
#include "battle/BattleShipMotion.h"
#include "battle/ShipBattleCore.h"
#include "core/Angles.h"
#include "core/AssetIndex.h"
#ifdef PIRATES_MODERN
#include "core/FrameTime.h"
#endif
#include "core/Remarks.h"
#include "game/GameGlobals.h"
#include "input/Input.h"
#if defined(PIRATES_MACOS)
#include "platform/SdlHost.h"
#endif
#include "quest/TreasureMaps.h"
#include "render/AdvancedLighting.h"
#include "render/EngineExtras.h"
#include "render/FShadowManager.h"
#include "render/FTrail.h"
#include "render/HudDraw.h"
#include "render/ModelParts.h"
#include "render/Renderer.h"
#include "render/SceneModelSetup.h"
#include "render/ShadowProjector.h"
#include "render/Sky.h"
#include "render/TimedEffects.h"
#include "render/Widescreen.h"
#include "terrain/FLandscape.h"
#include "terrain/FLandscapeCells.h"
#include "ui/FxDragAndDrop.h"
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif

// Defined below: the copy constructor re-finds the retargeted bones under a clone's own root.
NiObjectNET* FindAnimationTarget(const char* name, NiAVObject* root, const char* sceneRoot);

Mutex g_sceneModelMutex;
NiTArray<SceneModel*> g_sceneModels;
// Hash buckets; the engine's default is 37.
static const unsigned int s_attachedSceneModelsHashSize = 127;
#ifdef PIRATES_MODERN
// The frame the models' per-frame eases were tuned at: the scenes' ~31 ms (FRAME_MS).
static const double SCENE_MODEL_FRAME_MS = 31.0;
#endif
NiTPointerMap<SceneModel*, int> g_attachedSceneModels(s_attachedSceneModelsHashSize);
NiTStringMap<SceneModelPtr> g_effectModels;
NiTPointerMap<NiAVObject*, SceneModel*> g_sceneModelsByRoot;
unsigned int g_maxAttachedSceneModels;
bool g_bHudDepthReversed;
NiNodePtr g_spPennantModel;
const char* g_object3dRemarkGroup = "Object3d";
// Registered when the program starts, as the original's static initialiser does (the id is not used).
static const char* s_object3dRemarkGroupId = RegisterRemarkGroup(g_object3dRemarkGroup);

static bool TextKeyIsSpace(int c) {
    return c >= -128 && c < 256 && isspace((unsigned char)c) != 0;
}

// Copies the text key line at p (up to the line break) into line; returns where the line ends.
static __forceinline const char* CopyTextKeyLine(const char* p, char* line) {
    char c = *p;
    do {
        if (c == '\n' || c == '\r') {
            break;
        }
        *line++ = c;
        c = *++p;
    } while (c != '\0');
    *line = '\0';
    return p;
}

bool OutputObject3DRemarksF(int level, const char* format, ...) {
    if (!g_bOutputRemarks || (level != RL_Always && g_remarkLevels == 0)) {
        return false;
    }
    va_list args;
    va_start(args, format);
    return OutputRemarksVF(g_object3dRemarkGroup, level, format, args);
}

// The effect model of that name, if one is loaded.
__declspec(noinline) SceneModel* FindEffectModel(const char* name) {
    SceneModelPtr spEffect = NULL;
    g_effectModels.GetAt(name, spEffect);
    return spEffect;
}

// Loads the effect models the text keys play, or takes another reference on the loaded ones.
__declspec(noinline) void LoadTextKeyEffects(NiTextKeyExtraData* textKeys) {
    if (textKeys == NULL) {
        return;
    }
    unsigned int count;
    NiTextKey* keys = textKeys->GetKeys(count);
    for (unsigned int i = 0; i < count; i++) {
        const char* p = keys[i].GetText();
        float time = keys[i].GetTime();
        if (p == NULL) {
            continue;
        }
        while (*p != '\0') {
            while (TextKeyIsSpace(*p)) {
                p++;
            }
            if (*p == '\0') {
                break;
            }
            char line[256];
            p = CopyTextKeyLine(p, line);
            if (_strnicmp(line, "PlayEffect,", 11) == 0) {
                char* name = line + 11;
                char* comma = strchr(name, ',');
                if (comma != NULL) {
                    *comma = '\0';
                }
                _strlwr(name);
                SceneModelPtr spEffect = NULL;
                if (g_effectModels.GetAt(name, spEffect)) {
                    spEffect->IncRefCount();
                } else {
                    char path[260];
                    sprintf(path, "%s.NIF", name);
                    if (AssetExists(path)) {
                        spEffect = new SceneModel(path, SMF_BACKGROUND, g_spActorRoot, 0, 0, 0, 0, MODEL_WHITE, 0,
                                                  0, 0, 0);
                        g_effectModels.SetAt(name, spEffect);
                        OutputObject3DRemarksF(RL_Warning, "Loading fx: %5.2f - %s", time, name);
                    }
                }
            }
        }
    }
}

// Gives up the references LoadTextKeyEffects took; an effect model nothing else plays is removed.
__declspec(noinline) void RemoveTextKeyEffects(NiTextKeyExtraData* textKeys) {
    if (textKeys == NULL) {
        return;
    }
    unsigned int count;
    NiTextKey* keys = textKeys->GetKeys(count);
    for (unsigned int i = 0; i < count; i++) {
        const char* p = keys[i].GetText();
        float time = keys[i].GetTime();
        if (p == NULL) {
            continue;
        }
        while (*p != '\0') {
            while (TextKeyIsSpace(*p)) {
                p++;
            }
            if (*p == '\0') {
                break;
            }
            char line[256];
            p = CopyTextKeyLine(p, line);
            if (_strnicmp(line, "PlayEffect,", 11) == 0) {
                char* name = line + 11;
                char* comma = strchr(name, ',');
                if (comma != NULL) {
                    *comma = '\0';
                }
                _strlwr(name);
                SceneModelPtr spEffect = NULL;
                if (g_effectModels.GetAt(name, spEffect)) {
                    if (spEffect->GetRefCount() == 2) {
                        g_effectModels.RemoveAt(name);
                        OutputObject3DRemarksF(RL_Warning, "Removing fx: %5.2f - %s", time, name);
                    } else {
                        spEffect->DecRefCount();
                    }
                }
            }
        }
    }
}

// "PlayEffect,<effect>,<node>": plays the effect model at the node of the root, or on it for the fires that move
// with an arm or a torch.
__declspec(noinline) void PlayTextKeyEffect(char* args, NiAVObject* root) {
    char* comma = strchr(args, ',');
    if (comma == NULL) {
        return;
    }
    _strlwr(args);
    *comma = '\0';
    char* nodeName = comma + 1;
    char* name = args;
    while (TextKeyIsSpace(*name)) {
        name++;
    }
    while (TextKeyIsSpace(*nodeName)) {
        nodeName++;
    }
    char* end = name + strlen(name);
    while (TextKeyIsSpace(*--end)) {
        *end = '\0';
    }
    if (end <= name) {
        return;
    }
    end = nodeName + strlen(nodeName);
    while (TextKeyIsSpace(*--end)) {
        *end = '\0';
    }
    if (end <= nodeName) {
        return;
    }
    if (_stricmp(name, "fx_sword_hit_thrust") == 0 || _stricmp(name, "fx_sword_hit_slash") == 0) {
        return;
    }
    SceneModel* effect = FindEffectModel(name);
    if (effect == NULL || effect->m_pLoading != NULL) {
        return;
    }
    NiAVObject* object = root->GetObjectByName(nodeName);
    if (object == NULL) {
        return;
    }
    NiNode* node = NiDynamicCast(NiNode, object);
    if (node == NULL) {
        return;
    }
    bool follow = false;
    if (_stricmp(name, "fx_arm_fire_upper") == 0 || _stricmp(name, "fx_arm_fire_lower") == 0 ||
        _stricmp(name, "fx_arm_fire_light") == 0 || _stricmp(name, "fx_torch_fire") == 0) {
        follow = true;
    }
    int size = 100;
    if (_stricmp(name, "fx_mast_break") == 0) {
        size = 20;
    }
    if (_stricmp(name, "fx_ship_destruction_explosion") == 0) {
        if (g_sinkingShipType < 0) {
            size = 40;
        } else {
#ifdef PIRATES_DC
            size = g_shipExplosionSizes[DcSharedShipKind(g_sinkingShipType)];  // Carrack: the treasure galleon's
#else
            size = g_shipExplosionSizes[g_sinkingShipType % SHIP_KINDS];
#endif
        }
        PlaySoundAtObject("SHIP_EXPLODE", root);
    }
    TimedEffect* timed;
    if (follow) {
        timed = AddTimedEffect(&g_timedEffects, effect, node, 0, 0, 0, 0, 0, 0, 100,
                               (int)(effect->m_duration * 1000.0f), 100, -1);
    } else {
        NiPoint3 position = node->GetWorldTranslate();
        float angleZ;
        float angleX;
        float angleY;
        node->GetWorldRotate().ToEulerAnglesZXY(angleZ, angleX, angleY);
        // The effect takes binary angles and gets the radians cast to int (X, Z, Y): it is never turned. Kept, not fixed:
        // the effects were made for that, and the dummies are turned 90-180 degrees (dust impacts would spray sideways).
        timed = AddTimedEffect(&g_timedEffects, effect, (int)position.x, (int)position.y, (int)position.z, (int)angleX,
                               (int)angleZ, (int)angleY, size, (int)(effect->m_duration * 1000.0f), 100, -1);
    }
    if (timed != NULL) {
        timed->flags |= 1;
    }
}

SceneModelName::SceneModelName(const char* name) {
    m_pcName = new char[strlen(name) + 1];
    strcpy(m_pcName, name);
}

SceneModelName::~SceneModelName() {
    delete[] m_pcName;
}

SceneModelAnimation::SceneModelAnimation(NiControllerSequence* sequence, NiAVObject* root) {
#ifdef PIRATES_MODERN
    // 1.2.2 turns each of the .kf's name / controller pairs into one slot per interpolator of the controller, keeping
    // the controller and the name until a manager binds the sequence, which these never are
    // (NiControllerSequence::PostLinkObject). Below: back to one entry per pair.
    unsigned int count = sequence->GetArraySize();
#else
    unsigned int count = sequence->GetCount();
#endif
    m_spName = new SceneModelName(sequence->GetName());
    m_lastTime = -1.0f;
    m_pTargets = NULL;
    m_bCloneControllers = false;
    m_bHoldHead = false;
    m_bRetarget = false;
    m_bRetargetKeys = false;
    m_spSourceModel = NULL;
    m_retargetCount = 0;
    m_pRetarget = NULL;
    m_pRoot = root;
    m_spSkeletonRoot = NULL;
    m_duration = sequence->GetEndKeyTime();
    m_spTextKeys = sequence->GetTextKeys();
    PrintTextKeys();
    m_pTargetNames = new NiTArray<SceneModelNamePtr>(count);
    m_pControllers = new NiTArray<NiTimeControllerPtr>(count, 1);
#ifdef PIRATES_MODERN
    // The particle emitter controllers have two interpolators (birth rate, emitter active), so they fill two slots,
    // and the arrays, sized to the pairs, grow by 12 for them: empty slots at the end. Each controller is kept once,
    // at its first slot, the empty slots left out, the rest packed from slot 0 (the arrays' size is the number
    // kept). Kept twice, the copy constructor would clone an emitter twice and both clones would emit: double the
    // birth rate. NOTES 2026-11-13.
    unsigned int kept = 0;
#endif
    for (unsigned int i = 0; i < count; i++) {
        NiTimeController* controller = sequence->GetControllerAt(i);
#ifdef PIRATES_MODERN
        if (controller == NULL || (i > 0 && sequence->GetControllerAt(i - 1) == controller)) {
            continue;
        }
        // The same "<node>" or "<node>\nPROP\n<class>" name, made from the slot's ID tag into a new string. Every
        // slot with a controller has an interpolator (all shipped .kf), so it is never NULL here.
        char* objectName;
        sequence->GetObjectNameAt(i, objectName);
        SceneModelName* targetName = new SceneModelName(objectName);
        delete[] objectName;
        m_pControllers->SetAt(kept, controller);
        m_pTargetNames->SetAt(kept, targetName);
        kept++;
#else
        SceneModelName* targetName = new SceneModelName(sequence->GetObjectNameAt(i));
        m_pControllers->SetAt(i, controller);
        m_pTargetNames->SetAt(i, targetName);
#endif
        m_cycleType = controller->GetCycleType();
        m_bCloneControllers |= controller->IsKindOf(&NiPSysModifierCtlr::m_RTTI);
        controller->SetAnimType(NiTimeController::APP_TIME);
        controller->SetCycleType(NiTimeController::CLAMP);
    }
    LoadTextKeyEffects(m_spTextKeys);
}

SceneModelAnimation::SceneModelAnimation(const SceneModelAnimation& source, NiAVObject* root) {
    m_spName = source.m_spName;
    m_lastTime = -1.0f;
    m_pTargets = NULL;
    m_pRoot = root;
    m_spSkeletonRoot = source.m_spSkeletonRoot;
    m_bCloneControllers = source.m_bCloneControllers;
    m_bHoldHead = source.m_bHoldHead;
    m_bRetarget = source.m_bRetarget;
    m_bRetargetKeys = source.m_bRetargetKeys;
    m_spSourceModel = source.m_spSourceModel;
    m_retargetCount = source.m_retargetCount;
    m_pRetarget = NULL;
    if (source.m_pRetarget != NULL) {
        m_pRetarget = new SceneModelRetarget[source.m_retargetCount];
        memcpy(m_pRetarget, source.m_pRetarget, sizeof(SceneModelRetarget) * source.m_retargetCount);
        // The bones point into the source's tree: re-find them under the clone's root.
        const char* sceneRoot = m_spSkeletonRoot != NULL ? m_spSkeletonRoot->m_pcName : NULL;
        for (unsigned int i = 0; i < m_retargetCount; i++) {
            if (!m_pRetarget[i].m_bOk) {
                continue;
            }
            NiAVObject* bone = NiDynamicCast(NiAVObject,
                FindAnimationTarget(m_pTargetNames->GetAt(i)->m_pcName, m_pRoot, sceneRoot));
            if (bone == NULL) {
                m_pRetarget[i].m_bOk = false;
            } else {
                m_pRetarget[i].m_pBone = bone;
            }
        }
    }
    m_duration = source.m_duration;
    m_spTextKeys = source.m_spTextKeys;
    m_pTargetNames = source.m_pTargetNames;
    m_pControllers = source.m_pControllers;
    if (m_bCloneControllers) {
        m_pControllers = new NiTArray<NiTimeControllerPtr>(source.m_pControllers->GetSize(), 1);
        for (unsigned int i = 0; i < source.m_pControllers->GetSize(); i++) {
            m_pControllers->SetAt(i, static_cast<NiTimeController*>(source.m_pControllers->GetAt(i)->Clone()));
        }
    }
    LoadTextKeyEffects(m_spTextKeys);
}

SceneModelAnimation::~SceneModelAnimation() {
    RemoveTextKeyEffects(m_spTextKeys);
    if (m_spName->GetRefCount() == 1) {
        delete m_pTargetNames;
        delete m_pControllers;
    } else if (m_bCloneControllers) {
        delete m_pControllers;
    }
    delete m_pTargets;
    delete[] m_pRetarget;
}

// The node at or under object whose name matches name ignoring case; NULL when there is none. The chosen character's
// model spells a bone or two differently from the scene's skeleton ("Bip01 L ForeArm" against the governor's hall's
// "RankPC_Bip02 L Forearm"), so an exact lookup misses them.
static NiAVObject* FindObjectByNameIgnoreCase(NiAVObject* object, const char* name) {
    if (object == NULL || name == NULL) {
        return NULL;
    }
    const char* objectName = object->GetName();
    if (objectName != NULL && _stricmp(objectName, name) == 0) {
        return object;
    }
    NiNode* node = NiDynamicCast(NiNode, object);
    if (node == NULL) {
        return NULL;
    }
    unsigned int count = node->GetArrayCount();
    for (unsigned int i = 0; i < count; i++) {
        NiAVObject* found = FindObjectByNameIgnoreCase(node->GetAt(i), name);
        if (found != NULL) {
            return found;
        }
    }
    return NULL;
}

// The node under root for a bone the scene's animation names with the scene's own skeleton but the model names with
// its own ("RankPC_Bip02 L Forearm" to "Bip01 L ForeArm", the root bone "RankPC_Bip02" to "Bip01"): the scene root's
// prefix for the root's own name, then an exact look, then one ignoring case. NULL when the name is not the scene
// root's or the root has no such bone.
static NiAVObject* FindRemappedNode(const char* boneName, NiAVObject* root, const char* sceneRoot) {
    size_t sceneRootLength = strlen(sceneRoot);
    if (strncmp(boneName, sceneRoot, sceneRootLength) != 0) {
        return NULL;
    }
    char afterRoot = boneName[sceneRootLength];
    if (afterRoot != '\0' && afterRoot != ' ') {
        return NULL;
    }
    const char* rootName = root->GetName();
    if (rootName == NULL) {
        return NULL;
    }
    char remapped[256];
    if (afterRoot == '\0') {
        strcpy(remapped, rootName);  // the scene's root bone itself
    } else {
        sprintf(remapped, "%s%s", rootName, boneName + sceneRootLength);
    }
    NiAVObject* object = root->GetObjectByName(remapped);
    if (object == NULL) {
        object = FindObjectByNameIgnoreCase(root, remapped);
    }
    return object;
}

// The object a controller drives: the node of that name under the root, or with "<node>\nPROP\n<class>" that node's
// property of that class (the node when it has none). sceneRoot, when not NULL, is the skeleton the animation was
// authored for and the model's bones are named differently (the governor's hall's "RankPC_Bip02" against a chosen
// character's "Bip01"): a node the root lacks is retried under the root's own name.
__declspec(noinline) NiObjectNET* FindAnimationTarget(const char* name, NiAVObject* root, const char* sceneRoot) {
    if (name == NULL) {
        return NULL;
    }
    char objectName[256];
    char kind[260];
    char className[260];
    strcpy(objectName, name);
    bool hasProperty = false;
    char* lineEnd = strchr(objectName, '\n');
    if (lineEnd != NULL) {
        strcpy(kind, lineEnd + 1);
        *lineEnd = '\0';
        lineEnd = strchr(kind, '\n');
        strcpy(className, lineEnd + 1);
        *lineEnd = '\0';
        hasProperty = true;
    }
    NiAVObject* object = root->GetObjectByName(objectName);
    if (object == NULL) {
        // The animation names a bone with different case than the model spells it (the duel keyframes' "Bip01 L
        // ForeArm" against a town rig's "Bip01 L Forearm"): retry ignoring case, the same fallback the remap below
        // uses. Without it the controller is dropped and the bone never moves -- a town rig's forearms stay straight
        // through a whole duel. Only reached when the exact lookup missed, which today drops the controller
        // entirely, so original content (whose lookups always hit) is unaffected.
        object = FindObjectByNameIgnoreCase(root, objectName);
    }
    if (object == NULL && sceneRoot != NULL) {
        object = FindRemappedNode(objectName, root, sceneRoot);
    }
    if (object != NULL && hasProperty && memcmp(kind, "PROP", 5) == 0) {
        NiTListIterator pos = object->GetPropertyList().GetHeadPos();
        while (pos != NULL) {
            NiProperty* property = object->GetPropertyList().GetNext(pos);
            if (strcmp(property->GetRTTI()->GetName(), className) == 0) {
                return property;
            }
        }
    }
    return object;
}

void SceneModelAnimation::FindTargets() {
    unsigned int count = m_pTargetNames->GetSize();
    m_pTargets = new NiTArray<NiObjectNET*>(count);
    const char* sceneRoot = m_spSkeletonRoot != NULL ? m_spSkeletonRoot->m_pcName : NULL;
    for (unsigned int i = 0; i < count; i++) {
        const char* name = m_pTargetNames->GetAt(i)->m_pcName;
        NiObjectNET* target = FindAnimationTarget(name, m_pRoot, sceneRoot);
        if (target == NULL) {
            OutputObject3DRemarksF(RL_Info, "%s not found in %s", name, m_spName->m_pcName);
        }
        m_pTargets->SetAt(i, target);
    }
}

// True for the neck, head and jaw bones: a town rig dueling under a duel manifest (SceneModel::m_bHoldHeadAtRest)
// keeps these at their rest pose while the body plays the choreography, so the face is not contorted by keyframes
// made for the player's taller spine. A controller's target name is "<node>" or "<node>\nPROP\n<class>"; the bone is
// the part before any newline.
static bool IsHeadHoldTarget(const char* name) {
    if (name == NULL) {
        return false;
    }
    const char* newline = strchr(name, '\n');
    size_t len = newline != NULL ? (size_t)(newline - name) : strlen(name);
    if (len == 0 || len >= 32) {
        return false;
    }
    char bone[32];
    memcpy(bone, name, len);
    bone[len] = '\0';
    return _stricmp(bone, "Bip01 Neck") == 0 || _stricmp(bone, "Bip01 Head") == 0
        || _stricmp(bone, "Neck") == 0 || _stricmp(bone, "Head") == 0 || _stricmp(bone, "f_jaw") == 0
        || _stricmp(bone, "Bip01 f_jaw") == 0;
}

// ---- Retargeting a town rig's duel animations (SceneModelAnimation::m_bRetarget)

// Walks a freshly loaded skeleton, collecting its named nodes' rest poses (SceneModelRestPose): the count pass,
// then the fill. Used for the source skeleton's cache below and the town rig's load-time snapshot
// (SceneModel::SnapshotRetargetRests). A node's child slots can be NULL -- the engine's own walks skip them
// (NiNode::Update checks each child) -- so the walk does too.
static void CountRestPoses(NiAVObject* object, unsigned int& count) {
    if (object == NULL) {
        return;
    }
    const char* name = object->GetName();
    if (name != NULL && strlen(name) < 64) {
        count++;
    }
    NiNode* node = NiDynamicCast(NiNode, object);
    if (node == NULL) {
        return;
    }
    unsigned int children = node->GetArrayCount();
    for (unsigned int i = 0; i < children; i++) {
        CountRestPoses(node->GetAt(i), count);
    }
}

static void FillRestPoses(NiAVObject* object, SceneModelRestPose* poses, unsigned int& index) {
    if (object == NULL) {
        return;  // An empty child slot, as in CountRestPoses above.
    }
    const char* name = object->GetName();
    if (name != NULL && strlen(name) < 64) {
        strcpy(poses[index].m_name, name);
        poses[index].m_rest = object->GetLocalTransform();
        index++;
    }
    NiNode* node = NiDynamicCast(NiNode, object);
    if (node == NULL) {
        return;
    }
    unsigned int children = node->GetArrayCount();
    for (unsigned int i = 0; i < children; i++) {
        FillRestPoses(node->GetAt(i), poses, index);
    }
}

// The source skeleton's rest poses: the manifest's own model, the skeleton the keyframes were made for (pc.nif under
// the duel manifests, pc_govm.nif under the governor's hall's). A town rig dueling and one in the governor's hall
// retarget over different sources, so the cache holds one entry per source path; each is loaded at the first
// retargeted SetTime/Blend -- the game loop, the background stream idle -- and kept for the process's lifetime.
struct SourceRestSkeleton {
    char m_path[260];
    NiNode* m_pRoot;  // kept: the process's lifetime
    SceneModelRestPose* m_pBones;
    unsigned int m_boneCount;
};
static const unsigned int s_sourceRestCacheSize = 16;
static SourceRestSkeleton s_sourceRests[s_sourceRestCacheSize];
static unsigned int s_sourceRestCount = 0;

// The source skeleton for a path: the cached one, or loaded now; NULL when the model will not load or the cache is
// full (the animation keeps the keyframes' unretargeted motion).
static SourceRestSkeleton* LoadSourceRest(const char* path) {
    for (unsigned int i = 0; i < s_sourceRestCount; i++) {
        if (strcmp(s_sourceRests[i].m_path, path) == 0) {
            return &s_sourceRests[i];
        }
    }
    if (s_sourceRestCount >= s_sourceRestCacheSize) {
        return NULL;
    }
    NiNode* root = LoadNif(path);
    if (root == NULL) {
        return NULL;
    }
    SourceRestSkeleton& source = s_sourceRests[s_sourceRestCount];
    strcpy(source.m_path, path);
    source.m_pRoot = root;  // kept: the process's lifetime
    source.m_pBones = NULL;
    source.m_boneCount = 0;
    unsigned int count = 0;
    CountRestPoses(root, count);
    if (count > 0) {
        source.m_pBones = new SceneModelRestPose[count];
        source.m_boneCount = count;
        unsigned int index = 0;
        FillRestPoses(root, source.m_pBones, index);
    }
    s_sourceRestCount++;
    return &source;
}

// A bone's rest by name: an exact match, then one ignoring case. NULL when the skeleton has no such bone.
static const SceneModelRestPose* FindRestPose(const SceneModelRestPose* poses, unsigned int count,
                                              const char* boneName) {
    unsigned int i;
    for (i = 0; i < count; i++) {
        if (strcmp(poses[i].m_name, boneName) == 0) {
            return &poses[i];
        }
    }
    for (i = 0; i < count; i++) {
        if (_stricmp(poses[i].m_name, boneName) == 0) {
            return &poses[i];
        }
    }
    return NULL;
}

// A bone's rest in a source skeleton by name; NULL when the skeleton has no such bone.
static const SceneModelRestPose* FindSourceRest(const SourceRestSkeleton* source, const char* boneName) {
    if (source == NULL) {
        return NULL;
    }
    return FindRestPose(source->m_pBones, source->m_boneCount, boneName);
}

// Rebases a bone's local transform: M <- k * M, the rotation by matrix product (reorthogonalized against drift)
// and the translation by the same rotation plus the constant's. Scale is left alone: the bones retargeted are
// rigid (scale 1 on both rigs, checked when the constants were computed).
static void ApplyTransformMap(NiAVObject* bone, const NiTransform& k) {
    const NiTransform& current = bone->GetLocalTransform();
    if (current.m_fScale != 1.0f) {
        return;
    }
    NiMatrix3 rotate = k.m_Rotate * current.m_Rotate;
    rotate.Reorthogonalize();
    NiPoint3 translate = k.m_Rotate * current.m_Translate + k.m_Translate;
    bone->SetRotate(rotate);
    bone->SetTranslate(translate);
}

// Marks the controllers whose bones retarget, reading the rig's rest poses from the model's load-time snapshot
// (rests: however late the animation loads -- a lazy single-animation load can run with the bones posed -- the
// snapshot is the truth). The head-held bones are included: with the retarget active they animate over the rig's
// rest (the head-hold skip in SetTime/Blend then only falls back when the bone is not retargeted). What does not
// retarget: property targets, bones the rig lacks, bones whose rest is not rigid, and particle/texture controllers.
void SceneModelAnimation::SetupRetarget(const SceneModelRestPose* rests, unsigned int restCount) {
    unsigned int count = m_pControllers->GetSize();
    m_retargetCount = count;
    m_pRetarget = new SceneModelRetarget[count];
    for (unsigned int i = 0; i < count; i++) {
        SceneModelRetarget& retarget = m_pRetarget[i];
        retarget.m_bOk = false;
        retarget.m_pBone = NULL;
        const char* name = m_pTargetNames->GetAt(i)->m_pcName;
        NiTimeController* controller = m_pControllers->GetAt(i);
        if (controller == NULL || strchr(name, '\n') != NULL
            || controller->IsKindOf(&NiPSysModifierCtlr::m_RTTI)
            || NiIsExactKindOf(NiTextureTransformController, controller)) {
            continue;  // Not a bone transform: the rig's local transform is not what it writes.
        }
        const char* sceneRoot = m_spSkeletonRoot != NULL ? m_spSkeletonRoot->m_pcName : NULL;
        NiAVObject* bone = NiDynamicCast(NiAVObject, FindAnimationTarget(name, m_pRoot, sceneRoot));
        if (bone == NULL) {
            continue;  // The rig lacks the bone (the duel keyframes' "Bip01 Spine3"): it is not driven.
        }
        // The rig's rest by the bone's own name, not the keyframe's: the governor's hall's keyframes name the scene
        // skeleton's bones ("RankPC_Bip02 L Forearm") while the rig spells them its own ("Bip01 L Forearm"), and the
        // snapshot above is keyed by the rig's names. (The duel keyframes already name the rig's, so this is the same
        // lookup there.) The source rest in SetupRetargetKeys stays on the keyframe's name -- the source skeleton
        // (pc.nif, pc_govm.nif) carries those.
        const SceneModelRestPose* rest =
            rests != NULL ? FindRestPose(rests, restCount, bone->GetName()) : NULL;
        if (rest == NULL || rest->m_rest.m_fScale != 1.0f) {
            // Bone found but no rigid rest: the town rig's sword proxy (added after the load-time snapshot). The
            // controller takes the non-retargeted path and drives it with the raw keys -- the sword's own channel.
            continue;  // No rest snapshot for it, or not rigid: the retarget assumes scale 1.
        }
        retarget.m_bOk = true;
        retarget.m_pBone = bone;
        retarget.m_rest = rest->m_rest;
    }
}

// The town rig arm untuck, tunable: the town rigs' clavicle and upper arm rest rotated inboard of the player
// skeleton the town animations were authored against -- measured 2027-01-01 at ~20deg each, identical for
// tav_player_character.nif, Player_Character.nif and pc_govm.nif -- and the retarget keeps the rig's rest as the
// base every gesture moves from, so the tuck rides every conversation and dance figure. Each entry cancels
// m_fCancel of K's rotation: K's own angle/axis scaled toward zero, which is exactly the rotation back toward the
// authored frame -- no axis guessed, the arm moves outward by construction. K's translation is re-anchored so the
// bone head stays at the rig's rest: only the angle moves. m_kInv is recomputed as the corrected K's inverse, so
// Blend's round trip and the hand fix's source-frame recovery stay exact. Tune by eye: 0 leaves a bone as it is,
// 1 puts it fully in the authored frame.
struct SceneModelArmUntuck {
    const char* m_pcBone;  // substring of the animation's bone name (the keyframes' spelling)
    float m_fCancel;
};
static const SceneModelArmUntuck s_armUntucks[] = {
    // The measured tuck (2027-01-01): clavicle 20.0deg, upper arm 22.2deg. The cancel times the tuck is the
    // outward correction: 1.00/0.90 correct ~20deg of each, where the arms read best (user, 2027-01-01).
    { "Clavicle", 1.00f },
    { "UpperArm", 0.90f },
};

// Computes each bone's retarget constants, at the first SetTime/Blend: the source skeleton's rest (pc.nif, loaded
// there) and the rig's rest (snapshotted at load). K = rest * srcRest^-1 carries the keyframes' bone-local motion
// delta onto the rig; K^-1 maps a retargeted pose back to the source's frame (SceneModelAnimation::Blend).
void SceneModelAnimation::SetupRetargetKeys() {
    if (m_bRetargetKeys) {
        return;
    }
    m_bRetargetKeys = true;
    SourceRestSkeleton* sourceSkeleton = m_spSourceModel != NULL ? LoadSourceRest(m_spSourceModel->m_pcName) : NULL;
    if (sourceSkeleton == NULL) {
        // No source skeleton: the bones keep the keyframes' unretargeted motion.
        for (unsigned int i = 0; i < m_retargetCount; i++) {
            m_pRetarget[i].m_bOk = false;
        }
        return;
    }
    for (unsigned int i = 0; i < m_retargetCount; i++) {
        SceneModelRetarget& retarget = m_pRetarget[i];
        if (!retarget.m_bOk) {
            continue;
        }
        const char* name = m_pTargetNames->GetAt(i)->m_pcName;
        const SceneModelRestPose* source = FindSourceRest(sourceSkeleton, name);
        if (source == NULL || source->m_rest.m_fScale != 1.0f) {
            retarget.m_bOk = false;
            continue;
        }
        NiTransform inverse;
        source->m_rest.Invert(inverse);
        retarget.m_srcRest = source->m_rest;
        retarget.m_k = retarget.m_rest * inverse;
        retarget.m_rest.Invert(inverse);
        retarget.m_kInv = source->m_rest * inverse;
        // The untuck (s_armUntucks above): cancel part of K's rotation and re-anchor the head at the rig's rest.
        for (unsigned int u = 0; u < sizeof(s_armUntucks) / sizeof(s_armUntucks[0]); u++) {
            if (s_armUntucks[u].m_fCancel == 0.0f || strstr(name, s_armUntucks[u].m_pcBone) == NULL) {
                continue;
            }
            float angle, x, y, z;
            retarget.m_k.m_Rotate.ExtractAngleAndAxis(angle, x, y, z);
            retarget.m_k.m_Rotate.MakeRotation((1.0f - s_armUntucks[u].m_fCancel) * angle, NiPoint3(x, y, z));
            retarget.m_k.m_Rotate.Reorthogonalize();
            retarget.m_k.m_Translate =
                retarget.m_rest.m_Translate - retarget.m_k.m_Rotate * source->m_rest.m_Translate;
            retarget.m_k.Invert(retarget.m_kInv);
            break;  // one entry per bone
        }
    }
}

// A town rig dueling (m_bRetargetAtRest): the rig's bones' rest poses, snapshotted at load, before any animation
// poses them. Called from LoadKfmFile (the inline path, right after LoadNifFile) and OnBackgroundLoaded (the
// background path), once the model's root is final; the m_pRoot guard makes the wrong path a no-op. The retarget
// reads this snapshot however late its animation loads -- a lazy single-animation load can run while an earlier
// animation has the bones posed, so their live transforms are not their rest by then.
void SceneModel::SnapshotRetargetRests() {
    if (m_pRoot == NULL || m_pRestPoses != NULL) {
        return;
    }
    unsigned int count = 0;
    CountRestPoses(m_pRoot, count);
    if (count == 0) {
        return;
    }
    m_pRestPoses = new SceneModelRestPose[count];
    m_retargetRestCount = count;
    unsigned int index = 0;
    FillRestPoses(m_pRoot, m_pRestPoses, index);
}

// Builds the weapon-hand fix state from a retargeted animation: the chain from NonAccum to the hand (the retargeted
// bones between them), each bone's kInv rotation, and the hand, forearm and NonAccum's parent pointers. Every
// retargeted animation of the model shares the state (same rig, same source rest), so it is built once, lazily,
// from whichever animation Animate first sees retargeted. A chain bone the retarget does not drive (its kInv would
// not recover the source-local) fails the build: the fix then never applies and the retargeted pose stands.
void SceneModel::BuildHandFix(SceneModelAnimation* animation) {
    m_pHandFix = NULL;
    if (animation == NULL || !animation->m_bRetarget || animation->m_pRetarget == NULL
        || animation->m_pTargetNames == NULL) {
        return;
    }
    // The hand, the forearm and NonAccum among the retargeted bones (the keyframes spell "ForeArm", the rig
    // "Forearm"; the names are the animation's, as SetupRetarget matched them).
    SceneModelRetarget* hand = NULL;
    SceneModelRetarget* forearm = NULL;
    SceneModelRetarget* nonAccum = NULL;
    unsigned int i;
    for (i = 0; i < animation->m_retargetCount; i++) {
        SceneModelRetarget& retarget = animation->m_pRetarget[i];
        if (!retarget.m_bOk || retarget.m_pBone == NULL) {
            continue;
        }
        const char* name = animation->m_pTargetNames->GetAt(i)->m_pcName;
        if (_stricmp(name, "Bip01 R Hand") == 0) {
            hand = &retarget;
        } else if (_stricmp(name, "Bip01 R ForeArm") == 0) {
            forearm = &retarget;
        } else if (_stricmp(name, "Bip01 NonAccum") == 0) {
            nonAccum = &retarget;
        }
    }
    if (hand == NULL || forearm == NULL || nonAccum == NULL || nonAccum->m_pBone->GetParent() == NULL) {
        return;
    }
    // The chain: the hand up to NonAccum through the rig's own hierarchy -- the Spine3 proxy and whatever sits
    // between the clavicle and NonAccum come along. Walked hand-first, filled NonAccum-first (the product's order).
    enum { HAND_FIX_CHAIN_MAX = 32 };
    NiAVObject* chain[HAND_FIX_CHAIN_MAX];
    unsigned int count = 0;
    NiAVObject* bone = hand->m_pBone;
    while (bone != NULL && count < HAND_FIX_CHAIN_MAX) {
        chain[count++] = bone;
        if (bone == nonAccum->m_pBone) {
            break;
        }
        bone = bone->GetParent();
    }
    if (count == 0 || chain[count - 1] != nonAccum->m_pBone) {
        return;
    }
    SceneModelHandFix* fix = new SceneModelHandFix;
    fix->m_pFrame = nonAccum->m_pBone->GetParent();
    fix->m_pHand = hand->m_pBone;
    fix->m_pForearm = forearm->m_pBone;
    fix->m_boneCount = count;
    fix->m_ppBones = new NiAVObject*[count];
    fix->m_pInvRots = new NiMatrix3[count];
    for (i = 0; i < count; i++) {
        NiAVObject* chainBone = chain[count - 1 - i];
        fix->m_ppBones[i] = chainBone;
        bool found = false;
        unsigned int j;
        for (j = 0; j < animation->m_retargetCount && !found; j++) {
            const SceneModelRetarget& retarget = animation->m_pRetarget[j];
            if (retarget.m_bOk && retarget.m_pBone == chainBone) {
                fix->m_pInvRots[i] = retarget.m_kInv.m_Rotate;
                found = true;
            }
        }
        if (!found) {
            delete[] fix->m_ppBones;
            delete[] fix->m_pInvRots;
            delete fix;
            return;
        }
    }
    m_pHandFix = fix;
}

// Sets the hand's world orientation to the source rig's hand's, after Animate's downward pass has made the worlds
// fresh: the sword proxy under the hand is driven raw, so its blade follows the hand's world rotation, and the
// retarget leaves that orientation the rig's own rest-aligned version of the source's -- which angles the blade
// into the ground at contact. Mpc is the source hand's world above NonAccum's parent: the product of the chain's
// source-local rotations, each recovered as kInv * the bone's local (the retarget's own inverse map; time-
// independent, valid under Blend). The hand's new local is that world above the forearm's; the wrist absorbs the
// difference (the rig's hand rest is not aligned to the forearm's axis). The hand's translation is left as the
// retarget left it -- the lunge's motion is correct; only the orientation was wrong.
void SceneModel::ApplyHandFix(float time) {
    if (m_pHandFix == NULL && !m_bHandFixTried) {
        SceneModelAnimation* animation = GetAnimation(m_animation);
        if (animation != NULL && animation->m_bRetarget) {
            m_bHandFixTried = true;
            BuildHandFix(animation);
        }
    }
    SceneModelHandFix* fix = m_pHandFix;
    if (fix == NULL) {
        return;
    }
    NiMatrix3 mpc;
    mpc.MakeIdentity();
    unsigned int i;
    for (i = 0; i < fix->m_boneCount; i++) {
        NiMatrix3 src = fix->m_pInvRots[i] * fix->m_ppBones[i]->GetLocalTransform().m_Rotate;
        src.Reorthogonalize();
        mpc = mpc * src;
    }
    NiMatrix3 handRot = fix->m_pForearm->GetWorldRotate().Transpose() * fix->m_pFrame->GetWorldRotate() * mpc;
    handRot.Reorthogonalize();
    fix->m_pHand->SetRotate(handRot);
    fix->m_pHand->UpdateDownwardPass(time, false);
}

void SceneModelAnimation::SetTime(float time) {
    if (m_pTargets == NULL) {
        FindTargets();
    }
    if (m_bRetarget) {
        SetupRetargetKeys();
    }
    for (unsigned int i = 0; i < m_pControllers->GetSize(); i++) {
        NiTimeController* controller = m_pControllers->GetAt(i);
        NiObjectNET* target = m_pTargets->GetAt(i);
        if (controller != NULL && target != NULL) {
            if (NiIsExactKindOf(NiTextureTransformController, controller)) {
                static_cast<NiTextureTransformController*>(controller)->SetMap(NULL, NULL);
            }
            bool retarget = m_bRetarget && i < m_retargetCount && m_pRetarget[i].m_bOk;
            if (m_bHoldHead && !retarget && IsHeadHoldTarget(m_pTargetNames->GetAt(i)->m_pcName)) {
                continue;  // A town rig's duel head hold, the fallback: this bone is not retargeted (no source
                           // skeleton), so it keeps its rest pose and the face stays clean. Retargeted head bones
                           // fall through: they carry the keyframes' angles over the rig's rest, on her spine.
            }
            if (retarget) {
                // The bone at the source rig's rest first: the keyframes leave the channels they do not animate
                // at the source's rest (they never move there), not at last frame's retargeted write, which
                // would drift frame after frame.
                SceneModelRetarget& r = m_pRetarget[i];
                r.m_pBone->SetRotate(r.m_srcRest.m_Rotate);
                r.m_pBone->SetTranslate(r.m_srcRest.m_Translate);
                r.m_pBone->SetScale(1.0f);
            }
            controller->SetTarget(target);
            controller->ForceNextUpdate();
            controller->Update(time);
            if (retarget) {
                ApplyTransformMap(m_pRetarget[i].m_pBone, m_pRetarget[i].m_k);
            }
            controller->SetTarget(NULL);
        }
    }
    ProcessTextKeys(time);
}

void SceneModelAnimation::Blend(float time, float weight) {
    if (m_pTargets == NULL) {
        FindTargets();
    }
    if (m_bRetarget) {
        SetupRetargetKeys();
    }
    for (unsigned int i = 0; i < m_pControllers->GetSize(); i++) {
        NiTimeController* controller = m_pControllers->GetAt(i);
        NiObjectNET* target = m_pTargets->GetAt(i);
        if (controller != NULL && target != NULL) {
            if (NiIsExactKindOf(NiTextureTransformController, controller)) {
                static_cast<NiTextureTransformController*>(controller)->SetMap(NULL, NULL);
            }
            bool retarget = m_bRetarget && i < m_retargetCount && m_pRetarget[i].m_bOk;
            if (m_bHoldHead && !retarget && IsHeadHoldTarget(m_pTargetNames->GetAt(i)->m_pcName)) {
                continue;  // A town rig's duel head hold, the fallback: this bone is not retargeted (no source
                           // skeleton), so it keeps its rest pose and the face stays clean. Retargeted head bones
                           // fall through: they carry the keyframes' angles over the rig's rest, on her spine.
            }
            if (retarget) {
                // Map the bone from its retargeted pose back to the source's frame: the blend goes from the
                // target's current value toward the keyframes', in the source's frame; mapping the result keeps
                // both ends in the rig's frame.
                ApplyTransformMap(m_pRetarget[i].m_pBone, m_pRetarget[i].m_kInv);
            }
            controller->SetTarget(target);
#ifdef PIRATES_MODERN
            // 1.1.2's Blend(time, weight, first time): the target from its current value toward the animation's at
            // time by weight. The engine patch gives 1.2.2's controllers the same member, without the flag.
            controller->Blend(time, weight);
#else
            controller->Blend(time, weight, true);
#endif
            if (retarget) {
                ApplyTransformMap(m_pRetarget[i].m_pBone, m_pRetarget[i].m_k);
            }
            controller->SetTarget(NULL);
        }
    }
}

void SceneModelAnimation::ProcessTextKeys(float time) {
    if (m_spTextKeys == NULL) {
        return;
    }
    if (time < m_lastTime) {
        m_lastTime = -1.0f;
    }
    unsigned int count;
    NiTextKey* keys = m_spTextKeys->GetKeys(count);
    for (unsigned int i = 0; i < count; i++) {
        const char* p = keys[i].GetText();
        float keyTime = keys[i].GetTime();
        if (p == NULL || !(m_lastTime < keyTime) || !(keyTime <= time)) {
            continue;
        }
        while (*p != '\0') {
            while (TextKeyIsSpace(*p)) {
                p++;
            }
            if (*p == '\0') {
                break;
            }
            char line[256];
            p = CopyTextKeyLine(p, line);
            if (_stricmp(line, "Start") != 0) {
                if (_strnicmp(line, "PlaySound,", 10) == 0) {
                    PlaySoundAtObject(line + 10, m_pRoot);
                } else if (_strnicmp(line, "PlayEffect,", 11) == 0) {
                    PlayTextKeyEffect(line + 11, m_pRoot);
                } else if (_stricmp(line, "End") == 0) {
                }
            }
            OutputObject3DRemarksF(RL_Detail, "%s: %s @ %6.3f / %6.3f", m_spName->m_pcName, line, time, keyTime);
        }
    }
    m_lastTime = time;
}

void SceneModelAnimation::PrintTextKeys() {
    if (m_spTextKeys == NULL) {
        return;
    }
    unsigned int count;
    NiTextKey* keys = m_spTextKeys->GetKeys(count);
    for (unsigned int i = 0; i < count; i++) {
        if (i == 0) {
            OutputObject3DRemarksF(RL_Detail, m_spName->m_pcName);
        }
        OutputObject3DRemarksF(RL_Detail, "%6.3f - %s", keys[i].GetTime(), keys[i].GetText());
    }
}

float SceneModelAnimation::GetKeyTime(const char* textKey) {
    if (textKey == NULL) {
        return m_duration;
    }
    if (m_spTextKeys == NULL) {
        return 0.0f;
    }
    unsigned int count;
    NiTextKey* keys = m_spTextKeys->GetKeys(count);
    for (unsigned int i = 0; i < count; i++) {
        float keyTime = keys[i].GetTime();
        const char* p = keys[i].GetText();
        while (*p != '\0') {
            while (TextKeyIsSpace(*p)) {
                p++;
            }
            if (*p == '\0') {
                break;
            }
            char line[256];
            p = CopyTextKeyLine(p, line);
            if (_strnicmp(line, textKey, strlen(textKey)) == 0) {
                return keyTime;
            }
        }
    }
    return 0.0f;
}

SceneModel::SceneModel(NiNode* parent, const char* path, int x, int y, int width, int height, unsigned int colour,
                       int u0, int v0, int u1, int v1, unsigned int flags) {
    Load(path, flags, parent, x, y, width, height, colour, u0, v0, u1, v1);
}

NiNode* SceneModel::GetRoot() {
    SceneModel* model = this;
    for (;;) {
        while (model->m_pLoading != NULL) {
            g_pBackgroundStream->BackgroundLoadFinish();
            PollBackgroundLoads();
        }
        if (model->m_pLowDetail == NULL || g_objectDetail > 1) {
            break;
        }
        model = model->m_pLowDetail;
    }
    return model->m_pRoot;
}

void SceneModel::Reset(NiNode* parent) {
    m_magic = SCENE_MODEL_RESET;
#ifdef PIRATES_MODERN
    m_createdMs = (int)GetElapsedTimeMs();  // whole ms: a stamp nothing reads
#else
    m_createdMs = GetElapsedTimeMs();
#endif
    m_pNextInstance = NULL;
    m_pPrevInstance = NULL;
    m_pLoading = NULL;
    m_flags = 0;
    m_bDrawn = false;
    m_bLightsScene = false;
    m_time = 0.0f;
    m_duration = 0.0f;
    m_animation = -2;
    m_sailDamage = 0;
    m_hullDamage = -1;
    m_bHullShader = true;
    m_shipOptions = 0;
    m_sailSpread = 100;
    m_pParent = parent;
    m_pRoot = NULL;
    m_pShadows = NULL;
    memcpy(&m_lightDirection, &g_lightDirection, sizeof(m_lightDirection));
    m_pAnimationRoot = NULL;
    m_pAnimations = NULL;
    m_pTrail = NULL;
    m_bRopesHidden = false;
    m_lightSet = 0;
    m_spKfm = NULL;
    m_spNativeModelRoot = NULL;
    m_pAppearanceTexture = NULL;
    m_bSkipSceneAnimations = false;
    m_bHoldHeadAtRest = false;
    m_bRetargetAtRest = false;
    m_bPegLegs = false;
    m_spSourceModel = NULL;
    m_pRestPoses = NULL;
    m_retargetRestCount = 0;
    m_pHandFix = NULL;
    m_bHandFixTried = false;
    m_width = 0;
    m_height = 0;
    m_pLitNode = NULL;
    m_pfnOnLoaded = NULL;
    m_shadowPoint = NiPoint3::ZERO;
    m_pShadowProjector = NULL;
    m_opacity = 1.0f;
    m_bProjected = false;
    m_projectedX = 0;
    m_projectedY = 0;
    m_unusedB8 = -1;
    m_pSails = NULL;
    m_pLowDetail = NULL;
    if (parent != NULL) {
        m_pLights = new NiTArray<NiDynamicEffect*>;
        for (int i = 0; i < SCENE_MODEL_PART_LISTS; i++) {
            m_parts[i] = new NiTArray<NiAVObject*>;
        }
    }
}

void SceneModel::Register() {
    g_sceneModelMutex.Lock();
    g_sceneModels.Add(this);
    if (m_pRoot != NULL) {
        FindShadowCasters(m_pRoot);
        SetUpTrail(m_pRoot);
        CollectLights(m_pRoot);
        SortParts(m_pRoot);
        m_pRoot->UpdateProperties();
        m_pRoot->UpdateEffects();
        ApplyEnvironmentMapShader(m_pRoot);
        if (m_pfnOnLoaded != NULL) {
            m_pfnOnLoaded();
        }
    }
    ReleaseMutex(g_sceneModelMutex.m_handle);
    m_magic = SCENE_MODEL_REGISTERED;
}

void SceneModel::ApplyLoadFlags() {
    if (m_pRoot == NULL) {
        return;
    }
    g_sceneModelMutex.Lock();
    if (m_flags & SMF_LOCAL_PARTICLES) {
        SetLocalParticles();
    }
    if (m_flags & SMF_RESET_PARTICLES) {
        ResetParticles(0);
    }
    if (m_flags & SMF_WAR_COLOURS) {
        SetWarColours(true);
    } else if (m_flags & SMF_PEACE_COLOURS) {
        SetWarColours(false);
    }
    if ((m_flags & SMF_NO_SORTER) && m_pRoot != NULL) {
        SetNoSorterAll(m_pRoot, true);
    }
    const char* nation;
    if (m_flags & SMF_FLAG_PIRATE) {
        nation = "pir";
    } else if (m_flags & SMF_FLAG_ENGLISH) {
        nation = "eng";
    } else if (m_flags & SMF_FLAG_FRENCH) {
        nation = "fre";
    } else if (m_flags & SMF_FLAG_DUTCH) {
        nation = "dut";
    } else if (m_flags & SMF_FLAG_SPANISH) {
        nation = "spa";
    } else if (m_flags & SMF_FLAG_INDIAN) {
        nation = "ind";
    } else if (m_flags & SMF_FLAG_MISSION) {
        nation = "mis";
#ifdef PIRATES_DC
    } else if (m_flags & SMF_FLAG_VENICE) {
        nation = "ven";
#endif
    } else {
        goto flagDone;
    }
    SetShipNation(nation, false, false);
flagDone:
    if ((m_flags & SMF_LIT_NODE) && m_pLitNode != NULL) {
        SetLitNode(m_pLitNode);
    }
    if (m_flags & SMF_LIGHT_SET) {
        SetLightSet(m_lightSet);
    }
    ReleaseMutex(g_sceneModelMutex.m_handle);
}

SceneModel::~SceneModel() {
    Unload();
}

void SceneModel::Unload() {
    if (m_magic != SCENE_MODEL_RESET && m_magic != SCENE_MODEL_REGISTERED) {
        return;
    }
    if (m_pLoading != NULL) {
        SceneModelLoad* loading = m_pLoading;
        g_pBackgroundStream->BackgroundLoadFinish();
        g_pSceneModelLoads->Remove(loading);
        if (m_pLoading != NULL) {
            SceneModelLoad* load = m_pLoading;
            if (m_pLoading->m_pModel == this) {
                m_pLoading->m_pModel = NULL;
            }
            m_pLoading = NULL;
            delete load;
            return;
        }
    }
    if (m_magic != SCENE_MODEL_REGISTERED) {
        return;
    }
    g_sceneModelMutex.Lock();
    Detach();
    RemoveTimedEffectsPlaying(this);
    if (m_pLitNode != NULL) {
        ClearLitNode(m_pLitNode);
    }
    int i;
    for (i = 0; i < SCENE_MODEL_PART_LISTS; i++) {
        if (m_parts[i] != NULL) {
            m_parts[i]->RemoveAll();
        }
    }
    if (m_pLights != NULL) {
        delete m_pLights;
        m_pLights = NULL;
    }
    if (m_pSails != NULL) {
        delete m_pSails;
        m_pSails = NULL;
    }
    for (i = 0; i < SCENE_MODEL_PART_LISTS; i++) {
        if (m_parts[i] != NULL) {
            delete m_parts[i];
            m_parts[i] = NULL;
        }
    }
    m_pRoot = NULL;
    m_spKfm = NULL;
    m_spNativeModelRoot = NULL;
    delete[] m_pRestPoses;
    m_pRestPoses = NULL;
    m_retargetRestCount = 0;
    if (m_pHandFix != NULL) {
        delete[] m_pHandFix->m_ppBones;
        delete[] m_pHandFix->m_pInvRots;
        delete m_pHandFix;
        m_pHandFix = NULL;
    }
    m_bHandFixTried = false;
    delete m_pAnimations;
    if (m_pShadows != NULL) {
        while (m_pShadows->GetSize() != 0) {
            SceneModelShadow* shadow = m_pShadows->RemoveEnd();
            NiTArray<SceneModelShadow*>* queued = g_pShadowManager->m_pShadows;
            unsigned int index;
            for (index = 0; index < queued->GetAllocatedSize(); index++) {
                if (queued->GetAt(index) == shadow) {
                    break;
                }
            }
            if (index == queued->GetAllocatedSize()) {
                index = 0xffffffff;
            }
            queued->RemoveAtAndFill(index);
            delete shadow;
        }
        delete m_pShadows;
    }
    if (m_pTrail != NULL) {
        g_pTrailList->Remove(m_pTrail);
        if (m_pTrail != NULL) {
            delete m_pTrail;
            m_pTrail = NULL;
        }
    }
    for (unsigned int j = 0; j < g_sceneModels.GetSize(); j++) {
        if (g_sceneModels.GetAt(j) == this) {
            g_sceneModels.RemoveAtAndFill(j);
            break;
        }
    }
    ReleaseMutex(g_sceneModelMutex.m_handle);
    if (m_pLowDetail != NULL) {
        m_pLowDetail = NULL;
    }
    if (m_pPrevInstance == NULL) {
        SceneModel* instance = m_pNextInstance;
        while (instance != NULL) {
            SceneModel* next = instance->m_pNextInstance;
            delete instance;
            instance = next;
        }
    }
    if (m_pNextInstance != NULL) {
        m_pNextInstance->m_pPrevInstance = m_pPrevInstance;
    }
    if (m_pPrevInstance != NULL) {
        m_pPrevInstance->m_pNextInstance = m_pNextInstance;
    }
    Reset(NULL);
}

#if defined(PIRATES_MACOS)
#include <mach-o/getsect.h>
#include <mach-o/ldsyms.h>
#elif defined(PIRATES_LINUX)
extern "C" char __executable_start;
extern "C" char _end;
#endif

// A model that is one of the game's global objects (unloaded at shutdown) and not one made with new (deleted).
static bool IsStaticSceneModel(const SceneModel* model) {
#ifdef PIRATES_MODERN
    // The original tells them apart by address, below or above the end of its static data. That holds only where
    // the linker put every global model before that marker and the heap lies above the image: here neither does
    // (a global model past the marker was deleted, which corrupted the heap at exit). Whether the address lies in
    // the program's image says the same thing without depending on either.
#if defined(PIRATES_MACOS)
    // The executable's Mach-O header (_mh_execute_header, at its load address, so ASLR's slide is in it) to the end
    // of its last segment, found through getsegmentdata (which also adds the slide); the heap lies outside.
    static const char* s_imageStart = (const char*)&_mh_execute_header;
    static const char* s_imageEnd = [] {
        const char* end = s_imageStart;
        for (const char* name : {"__TEXT", "__DATA_CONST", "__DATA"}) {
            unsigned long size = 0;
            const char* data = (const char*)getsegmentdata(&_mh_execute_header, name, &size);
            if (data != NULL && data + size > end) {
                end = data + size;
            }
        }
        return end;
    }();
#elif defined(PIRATES_LINUX)
    // The linker's own marks of where the program's image starts and ends.
    static const char* s_imageStart = &__executable_start;
    static const char* s_imageEnd = &_end;
#else
    static const char* s_imageStart = NULL;
    static const char* s_imageEnd = NULL;
#endif
    if (s_imageStart == NULL) {
        const char* base = (const char*)GetModuleHandleA(NULL);
        const IMAGE_NT_HEADERS* headers =
            (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
        s_imageEnd = base + headers->OptionalHeader.SizeOfImage;
        s_imageStart = base;
    }
    return (const char*)model >= s_imageStart && (const char*)model < s_imageEnd;
#else
    return (char*)model <= &g_endOfStaticData;
#endif
}

void ReleaseSceneModels() {
    g_pBackgroundStream->BackgroundLoadFinish();
    OutputObject3DRemarksF(RL_Info, "Object3d max attach size = %d", g_maxAttachedSceneModels);
    while (g_sceneModels.GetSize() != 0) {
        SceneModel* model = g_sceneModels.GetAt(0);
        if (model->GetRefCount() != 0) {
            g_sceneModels.RemoveAtAndFill(0);
        } else if (IsStaticSceneModel(model)) {
            model->Unload();
        } else {
            delete model;
        }
    }
    g_spPennantModel = NULL;
    while (g_pSceneModelLoads->GetSize() != 0) {
        SceneModelLoad* load = g_pSceneModelLoads->RemoveHead();
        SceneModel* model = load->m_pModel;
#ifdef PIRATES_BUGFIX
        // A model that gave its load up (Unload) has left it with no model: NULL is below the static data too.
        if (model == NULL) {
            continue;
        }
#endif
        if (IsStaticSceneModel(model)) {
            model->Unload();
        } else {
            delete model;
        }
    }
}

void UpdateSceneModels() {
#if defined(PIRATES_MACOS)
    // Seeded: the particle systems draw rand in Animate, so the order must not follow heap addresses.
    static std::vector<std::pair<int, SceneModel*> > s_toAnimate;
    const bool ordered = SimClockEnabled();
    s_toAnimate.clear();
#endif
    NiTMapIterator pos = g_attachedSceneModels.GetFirstPos();
    while (pos != NULL) {
        SceneModel* model;
        int attachedMs;
        g_attachedSceneModels.GetNext(pos, model, attachedMs);
        if (model->m_bDrawn) {
            model->m_bDrawn = false;
#if defined(PIRATES_MACOS)
            if (ordered) {
                s_toAnimate.push_back(std::make_pair(attachedMs, model));
                continue;
            }
#endif
            model->Animate();
        } else {
            model->Detach();
            if (model->m_pPrevInstance != NULL) {
                // Deleting the copy can free the map item pos is at.
                NiTMapItem<SceneModel*, int>* item = static_cast<NiTMapItem<SceneModel*, int>*>(pos);
                NiTMapItem<SceneModel*, int>* next = NULL;
                if (item != NULL) {
                    next = item->m_pkNext;
                }
                delete model;
                if (item == NULL) {
                    break;
                }
                if (item->m_key == NULL) {
                    pos = next;
                }
            }
        }
    }
#if defined(PIRATES_MACOS)
    if (ordered) {
        std::sort(s_toAnimate.begin(), s_toAnimate.end());
        for (size_t i = 0; i < s_toAnimate.size(); i++) {
            s_toAnimate[i].second->Animate();
        }
    }
#endif
    g_hudModelCount = 0;
}

__declspec(noinline) SceneModel* SceneModel::GetFreeInstance(bool copyGeometry) {
    SceneModel* last;
    for (SceneModel* model = this; model != NULL; model = model->m_pNextInstance) {
        if (!model->m_bDrawn) {
            return model;
        }
        last = model;
    }
    SceneModel* instance = Clone(copyGeometry);
    last->m_pNextInstance = instance;
    instance->m_pPrevInstance = last;
    return instance;
}

SceneModel* SceneModel::Clone(bool copyGeometry) {
    SceneModel* clone = new SceneModel;
    GetRoot();
    clone->Reset(m_pParent);
    clone->m_pRoot = static_cast<NiNode*>(m_pRoot->Clone());
    if (copyGeometry || (m_flags & SMF_COPY_GEOMETRY)) {
        CopyGeometryData(clone->m_pRoot);
    }
    if (m_pAnimationRoot != NULL && m_pAnimations != NULL) {
        clone->m_pAnimationRoot = clone->m_pRoot->GetObjectByName(m_pAnimationRoot->GetName());
        clone->m_pAnimations = new SceneModelAnimationMap(GetHashSize(m_pAnimations->GetCount()));
        NiTMapIterator pos = m_pAnimations->GetFirstPos();
        while (pos != NULL) {
            unsigned int id;
            SceneModelAnimationPtr spAnimation = NULL;
            m_pAnimations->GetNext(pos, id, spAnimation);
            SceneModelAnimationPtr spCopy = new SceneModelAnimation(*spAnimation, clone->m_pAnimationRoot);
            clone->m_pAnimations->SetAt(id, spCopy);
        }
    }
    if (m_pShadowProjector != NULL) {
        clone->m_pShadowProjector = new ShadowProjector;
        clone->m_pShadowProjector->Init();
        clone->m_pShadowProjector->m_direction = m_lightDirection;
        clone->m_pShadowProjector->m_direction.Unitize();
        clone->m_pShadowProjector->m_pRoot = clone->m_pRoot;
        clone->m_pShadowProjector->m_spCamera->SetScene(clone->m_pRoot);
        ShadowProjector* projector = clone->m_pShadowProjector;
        NiNode* node = m_pShadowProjector->m_pNode;
        node->AttachEffect(projector->m_spEffect);
        node->UpdateEffects();
        projector->m_pNode = node;
    }
    clone->m_width = m_width;
    clone->m_height = m_height;
    clone->m_bLightsScene = m_bLightsScene;
    clone->m_duration = m_duration;
    clone->m_spKfm = m_spKfm;
    clone->m_lightDirection = m_lightDirection;
    clone->m_shadowPoint = m_shadowPoint;
    clone->m_bRopesHidden = false;
    clone->m_bSkipSceneAnimations = m_bSkipSceneAnimations;
    clone->m_bHoldHeadAtRest = m_bHoldHeadAtRest;
    clone->m_bRetargetAtRest = m_bRetargetAtRest;
    clone->m_bPegLegs = m_bPegLegs;
    clone->m_spSourceModel = m_spSourceModel;
    clone->m_retargetRestCount = m_retargetRestCount;
    clone->m_pRestPoses = NULL;
    if (m_pRestPoses != NULL && m_retargetRestCount > 0) {
        clone->m_pRestPoses = new SceneModelRestPose[m_retargetRestCount];
        memcpy(clone->m_pRestPoses, m_pRestPoses, sizeof(SceneModelRestPose) * m_retargetRestCount);
    }
    if (m_pLowDetail != NULL) {
        clone->m_pLowDetail = m_pLowDetail->Clone(copyGeometry);
    } else {
        clone->m_pLowDetail = NULL;
    }
    clone->m_flags |= m_flags & SMF_CLONED_FLAGS;
    clone->Register();
    return clone;
}

bool SceneModel::Attach(int size) {
    float scale = size * 0.01f;
    if ((m_shipOptions & 2) && m_pSails != NULL && m_pParent != g_spLowDetailModelRoot) {
        g_pAdvancedLighting->m_pReflectiveLists->AddFirstEmpty(m_pSails);
    }
    int attachedMs;
    if (g_attachedSceneModels.GetAt(this, attachedMs)) {
        if (m_bLightsScene) {
            SetLightsAffectedNode(m_pRoot, g_spSceneRoot, scale);
            m_pRoot->UpdateEffects();
        }
        return false;
    }
#if defined(PIRATES_MACOS)
    // A seeded run stores an attach serial: UpdateSceneModels animates in this order, not in the map's (heap address) order.
    static int s_attachSerial;
    g_attachedSceneModels.SetAt(this, SimClockEnabled() ? ++s_attachSerial : (int)GetElapsedTimeMs());
#elif defined(PIRATES_MODERN)
    g_attachedSceneModels.SetAt(this, (int)GetElapsedTimeMs());  // whole ms: a stamp nothing reads
#else
    g_attachedSceneModels.SetAt(this, GetElapsedTimeMs());
#endif
    if (g_maxAttachedSceneModels < g_attachedSceneModels.GetCount()) {
        g_maxAttachedSceneModels = g_attachedSceneModels.GetCount();
    }
    m_pParent->AttachChild(m_pRoot, true);
    if (m_pParent == g_spModelRoot) {
        g_sceneModelsByRoot.SetAt(m_pRoot, this);
    }
    if (m_bLightsScene) {
        SetLightsAffectedNode(m_pRoot, g_spSceneRoot, scale);
    }
    m_pRoot->UpdateEffects();
    m_pRoot->UpdateProperties();
    return true;
}

bool SceneModel::Detach() {
    if (!g_attachedSceneModels.RemoveAt(this)) {
        return false;
    }
    m_pRoot->GetParent()->DetachChild(m_pRoot);
    if (m_pSails != NULL) {
        g_pAdvancedLighting->RemoveReflectiveList(m_pSails);
    }
    if (m_pParent == g_spModelRoot) {
        g_sceneModelsByRoot.RemoveAt(m_pRoot);
    }
    if (m_bLightsScene) {
        SetLightsAffectedNode(m_pRoot, NULL, 1.0f);
        m_pParent->UpdateEffects();
    }
    m_bLightsScene = false;
    return true;
}

// The depth of the next HUD model: each one drawn in a frame a little nearer.
__declspec(noinline) float NextHudModelDepth() {
    float step = g_bHudDepthReversed ? -100.0f : 100.0f;
    return (unsigned int)g_hudModelCount++ / step;
}

SceneModel* DrawHudModel(SceneModel* model, int x, int y, float scale, float rotation) {
    while (model != NULL && model->GetRoot() != NULL) {
        SceneModel* next;
        if (model->m_pLowDetail != NULL && g_objectDetail <= 1) {
            next = model->m_pLowDetail;
        } else {
            next = model->GetFreeInstance(false);
            if (next == model) {
                model->Attach(100);
                float depth = NextHudModelDepth();
                model->m_pRoot->SetScale(fabsf(scale * 0.01f));
#ifdef PIRATES_MODERN
                // HUD anchoring: moved with its group (HudAnchorScope); vanilla has no anchoring.
                model->m_pRoot->SetTranslate(x + g_hudDrawShiftX + g_hudDrawSubX - g_interfaceWidth / 2, -depth,
                                             -(y + g_hudDrawShiftY + g_hudDrawSubY - g_interfaceHeight / 2));
#else
                model->m_pRoot->SetTranslate(x - g_interfaceWidth / 2, -depth, -(y - g_interfaceHeight / 2));
#endif
                if (rotation == 0.0f) {
                    model->m_pRoot->SetRotate(NiMatrix3::IDENTITY);
                } else {
                    NiMatrix3 turn;
                    turn.MakeYRotation((float)(-rotation * 0.017453292519943295));
                    model->m_pRoot->SetRotate(turn);
                }
                model->m_flags |= SMF_NEEDS_UPDATE;
                model->m_time = 0.0f;
                model->m_bDrawn = true;
                return model;
            }
        }
        model = next;
    }
    return NULL;
}

#ifdef PIRATES_MODERN
SceneModel* DrawInterfaceModelAt(int z, int x, int y, SceneModel* model, int angleX, int angleY, int angleZ, int size,
                         int animation, double timeMs) {
#else
SceneModel* DrawInterfaceModelAt(int z, int x, int y, SceneModel* model, int angleX, int angleY, int angleZ, int size,
                         int animation, int timeMs) {
#endif
    NiMatrix3 rotation = MakeEulerRotation(HeadingToRadians(angleX), HeadingToRadians(angleY),
                                           HeadingToRadians(angleZ));
    return model->Draw(x - g_interfaceWidth / 2, -z, -(y - g_interfaceHeight / 2), rotation, size, animation, timeMs);
}

#ifdef PIRATES_MODERN
SceneModel* DrawModelAt(SceneModel* model, int x, int y, int z, int angleX, int angleY, int angleZ, int animation,
                         double timeMs, int size) {
#else
SceneModel* DrawModelAt(SceneModel* model, int x, int y, int z, int angleX, int angleY, int angleZ, int animation,
                         int timeMs, int size) {
#endif
    NiMatrix3 rotation = MakeEulerRotation(HeadingToRadians(angleX), HeadingToRadians(angleY),
                                           HeadingToRadians(angleZ));
    return model->Draw(x, y, z, rotation, size, animation, timeMs);
}

#ifdef PIRATES_MODERN
SceneModel* DrawModelAtF(SceneModel* model, float x, float y, float z, int angleX, int angleY, int angleZ,
                         int animation, double timeMs, int size) {
    NiMatrix3 rotation = MakeEulerRotation(HeadingToRadians(angleX), HeadingToRadians(angleY),
                                           HeadingToRadians(angleZ));
    return model->Draw(x, y, z, rotation, size, animation, timeMs);
}

SceneModel* SceneModel::Draw(int x, int y, int z, const NiMatrix3& rotation, int size, int animation, double timeMs) {
    return Draw((float)x, (float)y, (float)z, rotation, size, animation, timeMs);
}

SceneModel* SceneModel::Draw(float x, float y, float z, const NiMatrix3& rotation, int size, int animation,
                             double timeMs) {
#else
SceneModel* SceneModel::Draw(int x, int y, int z, const NiMatrix3& rotation, int size, int animation, int timeMs) {
#endif
    SceneModel* model = this;
    while (model != NULL && model->GetRoot() != NULL) {
        SceneModel* next;
        if (model->m_pLowDetail != NULL) {
            if (g_objectDetail <= 1) {
                model = model->m_pLowDetail;
                continue;
            }
            // The low-detail model is drawn too, off the scene, so that it stays animated.
            NiNode* parent = model->m_pLowDetail->m_pParent;
            model->m_pLowDetail->m_pParent = g_spLowDetailModelRoot;
            model->m_pLowDetail->Draw(x, y, z, rotation, size, animation, timeMs);
            model->m_pLowDetail->m_pParent = parent;
        }
        next = model->GetFreeInstance(false);
        if (next == model) {
            model->Attach(size);
            model->QueueShadows();
            float scale = size * 0.01f;
#ifdef PIRATES_MODERN
            // Exact: a frame's time differs from the last one's unless the caller holds it (paused, a still pose),
            // as at the original's 30 ms frames, so the update below is skipped only where the original skipped it.
            double time = timeMs * 0.001;
#else
            float time = timeMs * 0.001f;
#endif
            NiPoint3 position((float)x, (float)y, (float)z);
            if (model->m_animation != animation || model->m_time != time || model->m_pRoot->GetScale() != scale ||
                model->m_pRoot->GetTranslate() != position || !(model->m_pRoot->GetRotate() == rotation)) {
                model->m_pRoot->SetScale(fabsf(scale));
                model->m_pRoot->SetRotate(rotation);
                model->m_pRoot->SetTranslate(position);
                model->m_time = time;
                model->m_animation = animation;
                model->m_flags |= SMF_NEEDS_UPDATE;
            }
            model->m_bDrawn = true;
            if (animation < 0) {
                return model;
            }
            return model->SetAnimationTime(animation, timeMs);
        }
        model = next;
    }
    return NULL;
}

#ifdef PIRATES_MODERN
SceneModel* SceneModel::SetAnimationTime(int animation, double timeMs) {
#else
SceneModel* SceneModel::SetAnimationTime(int animation, int timeMs) {
#endif
    if (m_pLowDetail != NULL && g_objectDetail <= 1) {
        m_pLowDetail->SetAnimationTime(animation, timeMs);
    }
    SceneModelAnimation* found = GetAnimation(animation);
    if (found != NULL) {
        float duration = found->m_duration;
#ifdef PIRATES_MODERN
        // Wrapped in double, then narrowed: a float of the clock's seconds steps by more than a millisecond after
        // 2.3 hours, by 4 after 9.
        double time = timeMs * 0.001;
        if (duration != 0.0f) {
            time = fmod(time, (double)duration);
        }
        found->SetTime((float)time);
#else
        float time = timeMs * 0.001f;
        if (duration != 0.0f) {
            time = (float)fmod(time, duration);
        }
        found->SetTime(time);
#endif
        m_flags |= SMF_NEEDS_UPDATE;
    }
    return this;
}

#ifdef PIRATES_MODERN
SceneModel* SceneModel::BlendAnimation(int animation, double timeMs, int weightPercent) {
#else
SceneModel* SceneModel::BlendAnimation(int animation, int timeMs, int weightPercent) {
#endif
    SceneModelAnimation* found = GetAnimation(animation);
    if (found != NULL) {
        float duration = found->m_duration;
#ifdef PIRATES_MODERN
        double time = timeMs * 0.001;
        if (duration != 0.0f) {
            time = fmod(time, (double)duration);
        }
        found->Blend((float)time, weightPercent * 0.01f);
#else
        float time = timeMs * 0.001f;
        if (duration != 0.0f) {
            time = (float)fmod(time, duration);
        }
        found->Blend(time, weightPercent * 0.01f);
#endif
    }
    return this;
}

// Updates the shadows' nodes with the model.
__declspec(noinline) void UpdateShadowNodes(NiTArray<SceneModelShadow*>* shadows, float time) {
    if (shadows == NULL) {
        return;
    }
    for (unsigned int i = 0; i < shadows->GetSize(); i++) {
        SceneModelShadow* shadow = shadows->GetAt(i);
        if (shadow != NULL) {
            shadow->m_pNode->UpdateDownwardPass(time, true);
        }
    }
}

void SceneModel::Animate() {
    SceneModel* model = this;
    while (model->m_pLowDetail != NULL && g_objectDetail <= 1) {
        model = model->m_pLowDetail;
    }
#ifdef PIRATES_MODERN
    if (model->m_duration > 0.0f) {
        model->m_time = fmod(model->m_time, (double)model->m_duration);
    }
    if (model->m_flags & SMF_NEEDS_UPDATE) {
        // The engine's time is float seconds: narrowed after the wrap above (a model with no length of its own
        // passes the clock's seconds, as the original's float did).
        float time = (float)model->m_time;
        if (model->m_flags & SMF_UPDATE_CULLED) {
            model->m_pRoot->UpdateDownwardPass(time, true);
            if (model->m_bRetargetAtRest) {
                model->ApplyHandFix(time);  // the hand's world orientation: the source rig's hand's
            }
        } else {
            UpdateDownwardPassVisible(model->m_pRoot, time, true);
            if (model->m_bRetargetAtRest) {
                model->ApplyHandFix(time);  // the hand's world orientation: the source rig's hand's
            }
            UpdateShadowNodes(model->m_pShadows, time);
        }
#else
    if (model->m_duration > 0.0f) {
        model->m_time = (float)fmod(model->m_time, model->m_duration);
    }
    if (model->m_flags & SMF_NEEDS_UPDATE) {
        if (model->m_flags & SMF_UPDATE_CULLED) {
            model->m_pRoot->UpdateDownwardPass(model->m_time, true);
            if (model->m_bRetargetAtRest) {
                model->ApplyHandFix(model->m_time);  // the hand's world orientation: the source rig's hand's
            }
        } else {
            UpdateDownwardPassVisible(model->m_pRoot, model->m_time, true);
            if (model->m_bRetargetAtRest) {
                model->ApplyHandFix(model->m_time);  // the hand's world orientation: the source rig's hand's
            }
            UpdateShadowNodes(model->m_pShadows, model->m_time);
        }
#endif
        model->m_flags &= ~SMF_NEEDS_UPDATE;
    }
    if (model->m_shadowPoint != NiPoint3::ZERO) {
        NiAVObject* pelvis = model->m_pRoot->GetObjectByName("Bip01 Pelvis");
        if (pelvis != NULL) {
            SetModelLightDirection(model, pelvis->GetWorldTranslate() - model->m_shadowPoint);
        } else {
            SetModelLightDirection(model, model->m_pRoot->GetWorldTranslate() - model->m_shadowPoint);
        }
    } else {
#ifdef PIRATES_MODERN
        // 0.15 of the way a frame of the scenes' ~31 ms (UpdateSceneModels animates a drawn model once a frame), over
        // this frame's share of one: the shadows swung round faster the higher the frame rate.
        model->BlendShadowDirection((float)EaseOverFrame(0.15, FrameTicks(SCENE_MODEL_FRAME_MS)));
#else
        model->BlendShadowDirection(0.15f);
#endif
    }
    if (model->m_pShadowProjector != NULL) {
        model->m_pShadowProjector->m_direction = model->m_lightDirection;
        model->m_pShadowProjector->m_direction.Unitize();
        model->m_pShadowProjector->Update();
    }
}

SceneModelAnimation* SceneModel::GetAnimation(int animation) {
    if (m_bSkipSceneAnimations) {
        return NULL;  // A town appearance under a player scene: drawn at its rest pose, no animation.
    }
    SceneModelAnimationPtr spAnimation = NULL;
    if (m_pAnimations != NULL && m_pAnimations->GetAt(animation, spAnimation)) {
        return spAnimation;
    }
    if (m_spKfm != NULL) {
        LoadAnimations(this, 1, animation);
        if (m_pAnimations->GetAt(animation, spAnimation)) {
            return spAnimation;
        }
    }
#ifdef PIRATES_BUGFIX
    // The English governors' .kfm file the 2710 suitor scene under code 38; the plain wide-faced daughter's, her
    // displeased 21 under 36 (a dance model has dropped its .kfm after loading every animation, so no kfm test).
    if (animation == 2710 || animation == 21) {
        SceneModelAnimation* misfiled = GetAnimation(animation == 2710 ? 38 : 36);
        if (misfiled != NULL
            && strcmp(misfiled->m_spName->m_pcName, animation == 2710 ? "suitor_forshadow_ec2710" : "sad") == 0) {
            return misfiled;
        }
    }
#endif
    return NULL;
}

int SceneModel::GetAnimationKeyTimeMs(int animation, const char* textKey) {
    float seconds = 0.0f;
    if (animation == -1) {
        return (int)(m_duration * 1000.0f);
    }
    SceneModelAnimation* found = GetAnimation(animation);
    if (found != NULL) {
        return (int)(found->GetKeyTime(textKey) * 1000.0f);
    }
    return (int)(seconds * 1000.0f);
}

bool SceneModel::ShowNode(const char* name, bool show) {
    if (m_pLowDetail != NULL) {
        m_pLowDetail->ShowNode(name, show);
    }
    NiAVObject* object = GetRoot();
    if (name != NULL) {
        object = object->GetObjectByName(name);
    }
    if (object != NULL) {
        if (!show) {
            object->SetAppCulled(true);
        } else {
            object->SetAppCulled(false);
        }
    }
    return object != NULL;
}

void SceneModel::SetPennant(int size) {
    if (m_pLowDetail != NULL) {
        m_pLowDetail->SetPennant(size);
    }
    if (size == 100) {
        if (_strnicmp(GetRoot()->GetName(), "sloop", 5) == 0) {
            size = 80;
        }
        if (_strnicmp(GetRoot()->GetName(), "tartane", 7) == 0) {
            size = 70;
        }
    }
    NiNode* pennant = NiDynamicCast(NiNode, GetRoot()->GetObjectByName("Dummy_pennant"));
    if (pennant == NULL) {
        return;
    }
    if (size != 0) {
        pennant->SetScale(fabsf(size * 0.01f));
        if (pennant->GetChildCount() == 0) {
            if (g_spPennantModel == NULL) {
                g_spPennantModel = LoadNif("Pennant_Morphing.nif");
            }
            NiAVObject* flag = static_cast<NiAVObject*>(g_spPennantModel->Clone());
            if (flag != NULL) {
                pennant->AttachChild(flag, true);
                m_parts[1]->AddFirstEmpty(flag);
                if (m_duration == 0.0f) {
                    m_duration = GetAnimationLength(flag);
                }
                GetRoot()->UpdateProperties();
            }
        }
    } else {
        NiAVObjectPtr spFlag = pennant->DetachChildAt(0);
        if (spFlag != NULL) {
            for (unsigned int i = 0; i < m_parts[1]->GetSize(); i++) {
                if (m_parts[1]->GetAt(i) == spFlag) {
                    m_parts[1]->RemoveAt(i);
                    GetRoot()->UpdateProperties();
                    break;
                }
            }
        }
    }
}
