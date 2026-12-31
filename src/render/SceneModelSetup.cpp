#include "render/SceneModelSetup.h"
#include "dc/DcVenice.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <NiAlphaProperty.h>
#include <NiControllerSequence.h>
#include <NiGeometry.h>
#include <NiKFMTool.h>
#include <NiSourceTexture.h>
#include <NiStringExtraData.h>
#include <NiTexturingProperty.h>
#include <NiTriStrips.h>
#include <NiVertexColorProperty.h>

#include "core/Angles.h"
#include "core/Remarks.h"
#include "game/GameGlobals.h"
#include "game/PlayerAppearance.h"
#include "platform/WinMain.h"
#include "render/FShadowManager.h"
#include "render/FTrail.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/InterfaceTexture.h"
#include "render/ModelParts.h"
#include "render/Renderer.h"
#include "render/SceneGraph.h"
#include "render/Sky.h"
#include "terrain/FLandscapeCells.h"
#include "ui/FFont.h"

LONG g_sceneModelLoadCount;


// The last four characters of a path, upper case (the case bit cleared), as Load compares them.
#define PATH_EXTENSION(a, b, c, d) \
    ((unsigned int)(a) | ((unsigned int)(b) << 8) | ((unsigned int)(c) << 16) | ((unsigned int)(d) << 24))
static const unsigned int s_extensionCaseMask = 0xdfdfdfff;

void SceneModel::SetWarColours(bool war) {
    if (m_pLowDetail != NULL) {
        m_pLowDetail->SetWarColours(war);
    }
    m_flags |= war ? SMF_WAR_COLOURS : SMF_PEACE_COLOURS;
    if (m_pLoading != NULL && GetCurrentThreadId() == g_mainThreadId) {
        return;
    }
    NiTexturingProperty* property = FindBaseTextureProperty(m_pRoot, "ship_playercolor_*");
    if (property == NULL || property->GetDecalMapCount() == 0) {
        return;
    }
    NiTexturingProperty::Map* decal = property->GetDecalMap(0);
    NiSourceTexture* source = NiDynamicCast(NiSourceTexture, decal->GetTexture());
    if (source == NULL) {
        return;
    }
    const char* current = source->GetFilename();
    char name[260];
    strcpy(name, current);
    char* p = strrchr(name, '.');
    if (p != NULL) {
        *p = '\0';
    }
    p = strstr(name, "_war");
    if (p != NULL) {
        *p = '\0';
    }
    strcat(name, war ? "_war" : "");
    strcat(name, ".dds");
    if (!MatchName(name, current)) {
        decal->SetTexture(LoadTexture(name, NULL));
    }
}

void SceneModel::ApplyShipOptions(unsigned int options) {
    if (g_bDisableShadersActive) {
        return;
    }
    GetRoot();
    if (m_pLowDetail != NULL) {
        m_pLowDetail->ApplyShipOptions(options);
    }
    NiTexturingProperty* property = FindBaseTextureProperty(m_pRoot, "ship_playercolor_*");
    m_shipOptions = options;
    if (property == NULL || property->GetDecalMapCount() == 0) {
        return;
    }
    NiTexturingProperty::Map* decal = property->GetDecalMap(0);
    NiSourceTexture* source = NiDynamicCast(NiSourceTexture, decal->GetTexture());
#ifdef PIRATES_BUGFIX
    // Without a source texture the original appends "_copper" to an uninitialised buffer (and then does not use it).
    if (source == NULL) {
        return;
    }
#endif
    char name[260];
    if (source != NULL) {
        strcpy(name, source->GetFilename());
        char* p = strrchr(name, '.');
        if (p != NULL) {
            *p = '\0';
        }
        p = strstr(name, "_war");
        if (p != NULL) {
            *p = '\0';
        }
    }
    if (options & SHIP_OPTION_COPPER) {
        strcat(name, "_copper");
        strcat(name, ".dds");
    } else {
        strcpy(name, "ship_upgrade_empty.dds");
    }
    if (source != NULL) {
        NiTexture* texture = LoadTexture(name, NULL);
        property->SetDetailMap(new NiTexturingProperty::Map(texture, decal->GetTextureIndex(),
                                                            NiTexturingProperty::WRAP_S_WRAP_T,
                                                            NiTexturingProperty::FILTER_BILERP, NULL));
    }
}

void SceneModel::SetCopperPlating(unsigned char on) {
    if (m_pLowDetail != NULL) {
        m_pLowDetail->SetCopperPlating(on);
    }
    unsigned int options = m_shipOptions;
    if (on) {
        if (!(options & SHIP_OPTION_COPPER)) {
            m_shipOptions = options | SHIP_OPTION_COPPER;
            ApplyShipOptions(options | SHIP_OPTION_COPPER);
        }
    } else if (options & SHIP_OPTION_COPPER) {
        m_shipOptions = options & ~SHIP_OPTION_COPPER;
        ApplyShipOptions(options & ~SHIP_OPTION_COPPER);
    }
}

void SceneModel::SetCottonSails(unsigned char on) {
    if (m_pLowDetail != NULL) {
        m_pLowDetail->SetCottonSails(on);
    }
    if (on) {
        m_shipOptions |= SHIP_OPTION_COTTON;
        ApplyShipOptions(m_shipOptions);
    } else {
        m_shipOptions &= ~SHIP_OPTION_COTTON;
        ApplyShipOptions(m_shipOptions);
    }
}

void SceneModel::SetShipNation(const char* code, bool ownFlag, bool plainSails) {
    if (_stricmp(code, "pir") == 0) {
        m_flags |= SMF_FLAG_PIRATE;
    } else if (_stricmp(code, "eng") == 0) {
        m_flags |= SMF_FLAG_ENGLISH;
    } else if (_stricmp(code, "fre") == 0) {
        m_flags |= SMF_FLAG_FRENCH;
    } else if (_stricmp(code, "dut") == 0) {
        m_flags |= SMF_FLAG_DUTCH;
    } else if (_stricmp(code, "spa") == 0) {
        m_flags |= SMF_FLAG_SPANISH;
    } else if (_stricmp(code, "ind") == 0) {
        m_flags |= SMF_FLAG_INDIAN;
    } else if (_stricmp(code, "mis") == 0) {
        m_flags |= SMF_FLAG_MISSION;
#ifdef PIRATES_DC
    } else if (_stricmp(code, "ven") == 0) {
        m_flags |= SMF_FLAG_VENICE;
#endif
    } else {
        return;
    }
    if (m_pLoading != NULL && GetCurrentThreadId() == g_mainThreadId) {
        return;
    }
    if (!ownFlag) {
        SetFlagTexture(code, -1);
    }
    SetCrewNation(code);
    SetHullNation(code);
    if (!plainSails) {
        SetSailEmblems(code);
    }
    SetPennantNation(code);
}

void SceneModel::SetSailEmblems(const char* code) {
    if (m_pLowDetail != NULL) {
        m_pLowDetail->SetSailEmblems(code);
    }
    SetDecalNationTexture(m_pRoot, "ship_sail_emblem_lrg_*", code);
    SetDecalNationTexture(m_pRoot, "ship_sail_emblem_sml_*", code);
}

void SceneModel::SetSailDamage(int damage) {
    int percent = damage;
    if (percent < 0) {
        percent = 0;
    } else if (percent > 100) {
        percent = 100;
    }
    int shown = percent / 6 * 6;
    if (m_sailDamage == shown) {
        return;
    }
    m_sailDamage = shown;
    ShowSailDamage(m_pRoot, shown);
    if (m_pLowDetail != NULL) {
        m_pLowDetail->SetSailDamage(damage);
    }
}

void SceneModel::SetHullDamage(int damage) {
    int percent = damage;
    if (percent < 0) {
        percent = 0;
    } else if (percent > 100) {
        percent = 100;
    }
    int step = percent / 20;
    if (m_hullDamage == step) {
        return;
    }
    m_hullDamage = step;
    ShowHullDamage(step, m_pRoot, m_bHullShader);
    if (m_pLowDetail != NULL) {
        m_pLowDetail->SetHullDamage(damage);
    }
}

void SceneModel::ShowRopes(bool show) {
    if (show != m_bRopesHidden) {
        return;
    }
    m_bRopesHidden = !show;
    ShowRopeGeometry(m_pRoot, show);
    if (m_pLowDetail != NULL) {
        m_pLowDetail->ShowRopes(show);
    }
}

void SceneModel::SetSailSpread(int percent) {
    if (percent < 0) {
        percent = 0;
    } else if (percent > 100) {
        percent = 100;
    }
    if (m_sailSpread == percent) {
        return;
    }
    m_sailSpread = percent;
    if (m_pLowDetail != NULL) {
        SetVisibleByName(m_pLowDetail->GetRoot(), "Sails_F", 7, m_sailSpread != 100);
        SetVisibleByName(m_pLowDetail->GetRoot(), "Sails_U", 7, m_sailSpread == 100);
        SetVisibleByName(m_pLowDetail->GetRoot(), "Sail_U", 6, m_sailSpread == 100);
    }
    SetSailShape(m_pRoot, m_sailSpread * 0.01f, 0.0f);
}

void SceneModel::TurnSailsWithMainSail() {
    if (m_sailSpread == 100) {
        return;
    }
    bool sloop = memcmp(m_pRoot->GetName(), "sloop1.nif", sizeof("sloop1.nif")) == 0;
    NiAVObject* dummy = FindObject(m_pRoot, sloop ? "Dummy MainSail" : "Bone_CNTR_sail_main*", NULL);
    if (dummy == NULL) {
        return;
    }
    for (int i = 0; _strnicmp(dummy->GetName(), "Dummy", 5) != 0;) {
        dummy = dummy->GetParent();
        if (dummy == NULL) {
            return;
        }
        if (++i >= 3) {
            break;
        }
    }
    NiMatrix3 rotation = dummy->GetRotate();
    float angleZ;
    float angleY;
    float angleX;
    rotation.ToEulerAnglesZYX(angleZ, angleY, angleX);
    SetSailShape(m_pRoot, m_sailSpread * 0.01f, angleZ / (sloop + 3));
}

void SceneModel::SetZRotation(int angle) {
    if (m_pLowDetail != NULL) {
        m_pLowDetail->SetZRotation(angle);
    }
    NiAVObject* root = m_pRoot;
    NiMatrix3 rotation;
    rotation.MakeZRotation(HeadingToRadians(angle));
    SetFlagPivotRotation(root, rotation);
    SetPennantRotation(root, rotation);
}

void DressPlayerModel(SceneModel* model, eRank rank, eNation nation, int aging) {
    model->GetRoot();
#ifdef PIRATES_DC
    // A chosen appearance keeps its own look: the rank outfits, the hats and the feathers are the player
    // character's, and the node they hang from is not on another character's model.
    if (model->m_pRoot->GetObjectByName("PC_rank:0") == NULL) {
        return;
    }
#endif
    char head[256];
    char gloss[256];
    char outfit[256];
    sprintf(head, "Player_head_%s.dds", g_ageSkins[aging]);
    sprintf(outfit, "PC_%s_%c.dds", g_rankOutfitNames[rank], DcNationLetter("SEFD", nation));
    sprintf(gloss, "%s_Gloss.dds", g_rankOutfitNames[rank]);
    ReplaceTexture(model->m_pRoot, "PC_rank:1", "", head);
    NiTexturingProperty* property = static_cast<NiTexturingProperty*>(
        model->m_pRoot->GetObjectByName("PC_rank:0")->GetProperty(NiProperty::TEXTURING));
    if (g_bIsSlowMachine) {
        property->SetShaderMap(0, NULL);
        property->SetShaderMap(1, NULL);
        property->SetShaderMap(2, NULL);
        NiTexturingProperty::Map* base = property->GetBaseMap();
        NiSourceTexture* source = NiDynamicCast(NiSourceTexture, base->GetTexture());
        property->SetApplyMode(NiTexturingProperty::APPLY_MODULATE);
        if (!MatchName(outfit, source->GetFilename())) {
            base->SetTexture(LoadTexture(outfit, NULL));
        }
    } else {
        // EnvironmentMapNSF's shader maps: 0 environment, 1 gloss, 2 base (bcd90 compares map 1 with the gloss name
        // and map 2 with the outfit's).
        NiTexturingProperty::ShaderMap* glossMap = property->GetShaderMap(1);
        NiTexturingProperty::ShaderMap* outfitMap = property->GetShaderMap(2);
        NiSourceTexture* source = NiDynamicCast(NiSourceTexture, glossMap->GetTexture());
        if (!MatchName(gloss, source->GetFilename())) {
            glossMap->SetTexture(LoadTexture(gloss, NULL));
        }
        source = NiDynamicCast(NiSourceTexture, outfitMap->GetTexture());
        if (!MatchName(outfit, source->GetFilename())) {
            outfitMap->SetTexture(LoadTexture(outfit, NULL));
        }
    }
    // The hats and feathers each rank wears; the shadows of the hats not worn go.
    const char* noShadow;
    switch (rank) {
    case R_None:
    case R_LetterOfMarque:
    case R_Captain:
    case R_Major:
    case R_Colonel:
        model->ShowNode("PC_hair", true);
        model->HideNode("PC hat duke:0", true);
        model->HideNode("PC hat duke", true);
        model->HideNode("PC hat admiral:0", true);
        model->HideNode("PC Blue Feather admrl", true);
        model->HideNode("PC red feather admirl 1", true);
        model->HideNode("PC red feather admirl 2", true);
        {
            NiAVObject* dukeShadow = model->m_pRoot->GetObjectByName("PC hat duke shadow");
            if (dukeShadow != NULL) {
                model->RemoveShadow(dukeShadow);
            }
        }
        noShadow = "PC hat admiral shadow";
        break;
    case R_Admiral:
        model->HideNode("PC_hair", true);
        model->HideNode("PC hat duke:0", true);
        model->HideNode("PC hat duke", true);
        model->ShowNode("PC hat admiral:0", true);
        model->HideNode("PC Blue Feather admrl", true);
        model->HideNode("PC red feather admirl 1", true);
        model->HideNode("PC red feather admirl 2", true);
        noShadow = "PC hat duke shadow";
        break;
    case R_Baron:
        model->HideNode("PC_hair", true);
        model->HideNode("PC hat duke:0", true);
        model->HideNode("PC hat duke", true);
        model->ShowNode("PC hat admiral:0", true);
        model->ShowNode("PC Blue Feather admrl", true);
        model->HideNode("PC red feather admirl 1", true);
        model->HideNode("PC red feather admirl 2", true);
        noShadow = "PC hat duke shadow";
        break;
    case R_Count:
        model->HideNode("PC_hair", true);
        model->HideNode("PC hat duke:0", true);
        model->HideNode("PC hat duke", true);
        model->ShowNode("PC hat admiral:0", true);
        model->ShowNode("PC Blue Feather admrl", true);
        model->ShowNode("PC red feather admirl 2", true);
        model->HideNode("PC red feather admirl 1", true);
        noShadow = "PC hat duke shadow";
        break;
    case R_Marquis:
        model->HideNode("PC_hair", true);
        model->HideNode("PC hat duke:0", true);
        model->HideNode("PC hat duke", true);
        model->ShowNode("PC hat admiral:0", true);
        model->ShowNode("PC Blue Feather admrl", true);
        model->ShowNode("PC red feather admirl 1", true);
        model->ShowNode("PC red feather admirl 2", true);
        noShadow = "PC hat duke shadow";
        break;
    case R_Duke:
        model->HideNode("PC_hair", true);
        model->ShowNode("PC hat duke:0", true);
        model->ShowNode("PC hat duke", true);
        model->HideNode("PC hat admiral:0", true);
        model->HideNode("PC Blue Feather admrl", true);
        model->HideNode("PC red feather admirl 1", true);
        model->HideNode("PC red feather admirl 2", true);
        noShadow = "PC hat admiral shadow";
        break;
    default:
        return;
    }
    NiAVObject* shadowNode = model->m_pRoot->GetObjectByName(noShadow);
    if (shadowNode != NULL) {
        model->RemoveShadow(shadowNode);
    }
}

void DressPlayerInRags(SceneModel* model, int aging) {
    model->GetRoot();
    char head[256];
    if (model->GetRoot()->GetObjectByName("Player_Character_01_rags:1") != NULL ||
        model->GetRoot()->GetObjectByName("jailed_pc.nif") != NULL) {
        sprintf(head, "Player_head_%s_rags.dds", g_headAgeNames[aging]);
    } else {
        sprintf(head, "Player_head_%s.dds", g_headAgeNames[aging]);
    }
    ReplaceTexture(model->m_pRoot, "Player_Character_01:1", "", head);
    ReplaceTexture(model->m_pRoot, "pc_armor:1", "", head);
    ReplaceTexture(model->m_pRoot, "pc_puffy:1", "", head);
    ReplaceTexture(model->m_pRoot, "pc_leather:1", "", head);
}

void SetQuadColour(SceneModel* model, unsigned int colour) {
    SetQuadColours(model->m_pRoot->GetAt(0), colour, colour, colour, colour);
}

void SetQuadTexture(SceneModel* model, NiTexture* texture) {
    NiTexturingProperty* property = static_cast<NiTexturingProperty*>(
        model->m_pRoot->GetAt(0)->GetProperty(NiProperty::TEXTURING));
    if (property == NULL) {
        property = new NiTexturingProperty;
        model->m_pRoot->GetAt(0)->AttachProperty(property);
        model->m_pRoot->GetAt(0)->UpdateProperties();
    }
    property->SetBaseTexture(texture);
}

void SetModelLightDirection(SceneModel* model, NiPoint3 direction) {
    model->m_lightDirection = direction;
    model->m_lightDirection.Unitize();
    if (model->m_pShadows == NULL) {
        return;
    }
    for (unsigned int i = 0; i < model->m_pShadows->GetSize(); i++) {
        SceneModelShadow* shadow = model->m_pShadows->GetAt(i);
        if (shadow != NULL) {
            shadow->m_direction = model->m_lightDirection;
            shadow->m_direction.Unitize();
            shadow->m_bDirty = true;
        }
    }
}

void SceneModel::BlendShadowDirection(float fraction) {
    if (m_pShadows == NULL || m_pShadows->GetSize() == 0) {
        return;
    }
    NiPoint3 current = m_pShadows->GetAt(0)->m_direction;
    NiPoint3 direction = current - (current - m_lightDirection) * fraction;
    for (unsigned int i = 0; i < m_pShadows->GetSize(); i++) {
        SceneModelShadow* shadow = m_pShadows->GetAt(i);
        if (shadow != NULL) {
            shadow->m_direction = direction;
            shadow->m_direction.Unitize();
            shadow->m_bDirty = true;
        }
    }
}

void SceneModel::FindShadowCasters(NiAVObject* object) {
    NiExtraData* extra = object->GetExtraData("UserPropBuffer");
    if (extra != NULL) {
        NiStringExtraData* properties = NiDynamicCast(NiStringExtraData, extra);
        const char* value = properties->GetValue();
        OutputObject3DRemarksF(RL_Detail, "%s / %s / %s", object->GetName(), properties->GetName(), value);
        if (_strnicmp(value, "CastShadow", 10) == 0) {
            AddShadows(object);
        }
    }
    if (NiIsKindOf(NiNode, object)) {
        NiNode* node = static_cast<NiNode*>(object);
        for (unsigned int i = 0; i < node->GetArrayCount(); i++) {
            NiAVObject* child = node->GetAt(i);
            if (child != NULL) {
                FindShadowCasters(child);
            }
        }
    }
}

void SceneModel::AddShadows(NiAVObject* object) {
    if (object == NULL) {
        return;
    }
    if (NiIsKindOf(NiGeometry, object)) {
        if (m_pShadows == NULL) {
            m_pShadows = new NiTArray<SceneModelShadow*>;
        }
        SceneModelShadow* shadow = new SceneModelShadow(object);
        shadow->m_direction = m_lightDirection;
        shadow->m_direction.Unitize();
        shadow->m_bDirty = true;
        shadow->m_unused04 = 0.5f;
        m_pShadows->Add(shadow);
        PrecacheGeometryTree(object, NiGeometryData::STATIC, -1,
                             NiGeometryData::KEEP_XYZ | NiGeometryData::KEEP_NORM | NiGeometryData::KEEP_INDICES |
                                 NiGeometryData::KEEP_BONEDATA,
                             NULL, 0, 0);
        return;
    }
    if (NiIsKindOf(NiNode, object)) {
        NiNode* node = static_cast<NiNode*>(object);
        for (unsigned int i = 0; i < node->GetArrayCount(); i++) {
            NiAVObject* child = node->GetAt(i);
            if (child != NULL) {
                AddShadows(child);
            }
        }
    }
}

void SceneModel::QueueShadows() {
    if (!g_bEnableShadows || !(g_screenId & SCREEN_DRAW_SHADOWS) || m_pShadows == NULL || m_pShadowProjector != NULL) {
        return;
    }
    for (unsigned int i = 0; i < m_pShadows->GetSize(); i++) {
        g_pShadowManager->m_pShadows->Add(m_pShadows->GetAt(i));
    }
}

bool SceneModel::RemoveShadow(NiAVObject* node) {
    if (m_pShadows == NULL) {
        return false;
    }
    for (unsigned int i = 0; i < m_pShadows->GetSize(); i++) {
        SceneModelShadow* shadow = m_pShadows->GetAt(i);
        if (shadow->m_pNode == node) {
            g_pShadowManager->RemoveShadow(shadow);
            m_pShadows->RemoveAtAndFill(i);
            delete shadow;
            return true;
        }
    }
    return false;
}

void SceneModel::SetUpTrail(NiAVObject* root) {
    if (m_pTrail != NULL) {
        RemoveTrail(m_pTrail->m_pTop);
    }
    NiAVObject* top = root->GetObjectByName("fx_dummy_trail_top");
    NiAVObject* bottom = root->GetObjectByName("fx_dummy_trail_bottom");
    if (top != NULL && bottom != NULL) {
        m_pTrail = new FTrail(top, bottom, "fx_sword_trail.dds");
    }
}

bool SceneModel::RemoveTrail(NiAVObject* node) {
    if (m_pTrail == NULL || node == NULL) {
        return false;
    }
    if (m_pTrail->m_pTop != node && m_pTrail->m_pBottom != node) {
        return false;
    }
    if (m_pTrail->m_bOn) {
        m_pTrail->m_bOn = false;
    }
    g_pTrailList->Remove(m_pTrail);
    if (m_pTrail != NULL) {
        delete m_pTrail;
        m_pTrail = NULL;
    }
    return true;
}

void SceneModel::Load(const char* path, unsigned int flags, NiNode* parent, int x, int y, int width, int height,
                      unsigned int colour, int u0, int v0, int u1, int v1) {
    GetCurrentThreadId();
    Reset(parent);
    m_flags = flags & ~SMF_BACKGROUND;
    if (path != NULL) {
        size_t length = strlen(path);
#ifdef PIRATES_BUGFIX
        // A text shorter than an extension: the original reads the bytes before it.
        if (length < 4) {
            LoadText(path, colour);
            goto loaded;
        }
#endif
        unsigned int extension;
        memcpy(&extension, path + length - 4, sizeof(extension));
        switch (extension & s_extensionCaseMask) {
        case PATH_EXTENSION('.', 'N', 'I', 'F'):
            m_flags |= flags & SMF_BACKGROUND;
            LoadNifFile(path);
            goto loaded;
        case PATH_EXTENSION('.', 'K', 'F', 'M'):
            m_flags |= flags & SMF_BACKGROUND;
            LoadKfmFile(path);
            goto loaded;
        case 0:
        case PATH_EXTENSION('.', 'T', 'G', 'A'):
        case PATH_EXTENSION('.', 'D', 'D', 'S'):
        case PATH_EXTENSION('.', 'P', 'C', 'X'):
            break;
        default:
            LoadText(path, colour);
            goto loaded;
        }
    }
    LoadQuad(path, x, y, width, height, colour, (unsigned char)flags, u0, v0, u1, v1);
loaded:
    if (!(m_flags & SMF_BACKGROUND)) {
        Register();
    }
}

bool SceneModel::SetLowDetailModel(const char* path) {
    m_pLowDetail = new SceneModel(path, SMF_NONE, m_pParent, 0, 0, 0, 0, MODEL_WHITE, 0, 0, 0, 0);
    return true;
}

bool SceneModel::LoadText(const char* text, unsigned int colour) {
    FFontText* label = CreateFontText(g_pWorldTextFont, NiPoint3(0.0f, 0.0f, 0.0f), text,
                                      FTF_CENTRED | FTF_MIDDLE, ArgbToColor(colour));
    NiAVObject* object = label->m_spRoot;
    m_pRoot = new NiNode;
    m_pRoot->AttachChild(object, true);
    m_pRoot->Update(0.0f, true);
    m_pRoot->UpdateEffects();
    m_pRoot->UpdateProperties();
    delete label;
    return true;
}

// Gives the town rig the duel keyframes' "Bip01 Spine3" back as a proxy node. The town rig's spine is one bone
// shorter: "Bip01 Spine3" is the only bone it lacks, and the duel keyframes' Spine3 controller -- the lunge the
// thrust leans the torso into, against which the sword's thrust keys level the blade -- is dropped ("NOT driven,
// rig lacks it"), so the lunge is lost and the blade toe-points (field test 8, post sword_dummy proxy). The proxy
// is a boneless NiNode at identity where the rig dropped the bone: Spine2's children -- everything above the
// spine -- move under it, and it moves under Spine2. At identity it changes nothing at rest (the rig's rest pose
// is exactly what it was); the rest snapshot taken after this records it at identity, so the retarget's K =
// rigRest * srcRest^-1 reduces to srcRest^-1 -- the keyframes' Spine3 channel lands on the proxy as a delta over
// the rig's own rest, and the whole upper chain inherits the lunge. False when the root has no Spine2 or already
// has a Spine3 (not the short-spined rig, or the proxy is already in); the duel then plays as before.
static bool AttachSpine3Proxy(NiNode* root) {
    if (root == NULL || root->GetObjectByName("Bip01 Spine3") != NULL) {
        return false;
    }
    NiNode* spine2 = NiDynamicCast(NiNode, root->GetObjectByName("Bip01 Spine2"));
    if (spine2 == NULL) {
        return false;
    }
    NiNode* proxy = new NiNode;
    proxy->SetName("Bip01 Spine3");
    NiTransform identity;
    identity.MakeIdentity();
    proxy->SetRotate(identity.m_Rotate);
    proxy->SetTranslate(identity.m_Translate);
    proxy->SetScale(identity.m_fScale);
    // Spine2's children move under the proxy, highest index first: attaching a child detaches it from Spine2
    // (NiAVObject::AttachParent), so the array shrinks as we go and a low-to-high loop would skip elements.
    for (int i = (int)spine2->GetArrayCount() - 1; i >= 0; i--) {
        proxy->AttachChild(spine2->GetAt(i), true);
    }
    spine2->AttachChild(proxy, true);
    return true;
}

void SceneModel::OnBackgroundLoaded(SceneModelLoad* load) {
    SceneModel* model = load->m_pModel;
    model->m_pRoot = load->m_pScene;
    if (model->m_pAppearanceTexture != NULL) {
        ReplaceTexture(model->m_pRoot, NULL, "*", model->m_pAppearanceTexture);
    }
    // A town rig retargeting (a duel, the governor's hall): the Spine3 proxy goes in first (the rig's only missing
    // bone), then the bones' rest poses are snapshotted, before any animation poses them -- the animations load lazily,
    // per code, and a later one loads with the bones posed by the earlier.
    if (model->m_bRetargetAtRest) {
        AttachSpine3Proxy(model->m_pRoot);
        model->SnapshotRetargetRests();
    }
    if ((model->m_flags & SMF_LOAD_ANIMATIONS) && !model->m_bSkipSceneAnimations) {
        LoadAnimations(model, 0);
    }
    if (model->m_duration == 0.0f) {
        model->m_duration = GetAnimationLength(model->m_pRoot);
    }
    model->Register();
    model->ApplyLoadFlags();
    delete model->m_pLoading;
    model->m_pLoading = NULL;
}

bool SceneModel::LoadNifFile(const char* path) {
    if (m_flags & SMF_BACKGROUND) {
        m_pLoading = new SceneModelLoad;
        m_pLoading->m_pfnLoaded = OnBackgroundLoaded;
        m_pLoading->m_spPath = new SceneModelName(path);
        m_pLoading->m_pScene = NULL;
        m_pLoading->m_pModel = this;
        QueueBackgroundLoad(m_pLoading);
        return true;
    }
    m_pRoot = LoadNif(path);
    if (m_duration == 0.0f) {
        m_duration = GetAnimationLength(m_pRoot);
    }
    return true;
}

bool SceneModel::LoadKfmFile(const char* path) {
    m_spKfm = new NiKFMTool;
    m_spKfm->StreamFile(false, path);
#ifdef PIRATES_DC
    // A chosen appearance (docs/features/player_model.md): the scene's manifest keeps its event codes and
    // animations; the chosen character's model is drawn under them instead of the player's. The animations bind
    // bones by name; the bones a model lacks are skipped. The model's own root goes with it: LoadAnimations
    // resolves the root by name and loads nothing without it.
    if (g_player.appearance != 0 && PlayerAppearanceIsSceneManifest(path)) {
        const PlayerAppearanceInfo& info = g_playerAppearanceInfos[PlayerAppearanceValidate(g_player.appearance)];
        // The manifest's own model root when it names its skeleton differently from the character's (the governor's
        // hall's "RankPC_Bip02" against the character's "Bip01"): its animations name bones the character's model
        // does not have, and the animation retries them under the character's root name (its skeleton root). The
        // characters share the Biped skeleton, so this is set for the odd manifest alone.
        const char* nativeRoot = m_spKfm->GetModelRoot();
        if (nativeRoot != NULL && nativeRoot[0] != '\0' && strcmp(nativeRoot, info.root) != 0) {
            m_spNativeModelRoot = new SceneModelName(nativeRoot);
        }
        // A town rig that plays this manifest's animations (the duels' choreography, the governor's hall's
        // conversation) is retargeted over the manifest's own model -- the skeleton the keyframes were made for
        // (SceneModel::m_bRetargetAtRest). Before SetModelPath replaces it with the town rig's.
        const bool townRigRetargets = info.townRig && PlayerAppearanceTownRigRetargets(path);
        if (townRigRetargets) {
            const char* nativeModel = m_spKfm->GetModelPath();
            if (nativeModel != NULL && nativeModel[0] != '\0') {
                m_spSourceModel = new SceneModelName(nativeModel);
            }
        }
        String nif;
        nif.Format("%s.nif", info.base);
        m_spKfm->SetModelPath(nif.m_chars);
        m_spKfm->SetModelRoot(info.root);
        m_pAppearanceTexture = info.texture;
        if (info.townRig) {
            if (townRigRetargets) {
                // The town rig's body plays the manifest's keyframes retargeted over its rest -- the town rig has
                // every bone but "Bip01 Spine3", which a proxy node restores (AttachSpine3Proxy, below the load) --
                // while the neck, head and jaw are held at their rest pose so the face stays clean. The body's
                // keyframes are retargeted over the town rig's rest (the manifest's model is the source skeleton).
                m_bHoldHeadAtRest = true;
                m_bRetargetAtRest = m_spSourceModel != NULL;
            } else {
                // The town rig's face is contorted by the player scenes' animations, made for the player's rig: draw
                // the model at its rest pose and load none of them (GetAnimation returns NULL for it).
                m_bSkipSceneAnimations = true;
            }
        }
    }
#endif
    LoadNifFile(m_spKfm->GetModelPath());
    // A town rig retargeting (a duel, the governor's hall): the Spine3 proxy goes in first (the rig's only missing
    // bone), then the bones' rest poses are snapshotted -- the proxy's identity rest is part of the retarget's rig
    // rests. The inline path sets the root above; the background path's no-op here (no root yet), OnBackgroundLoaded
    // attaches and snapshots there. Before any animation poses them.
    if (m_bRetargetAtRest) {
        AttachSpine3Proxy(m_pRoot);
        SnapshotRetargetRests();
    }
    // The chosen appearance's texture, over the model's own now that it is loaded. The background-loaded player
    // manifests (the leader and shipwright scenes) have no root yet: OnBackgroundLoaded draws it there instead.
    if (m_pAppearanceTexture != NULL && !(m_flags & SMF_BACKGROUND)) {
        ReplaceTexture(m_pRoot, NULL, "*", m_pAppearanceTexture);
    }
    if ((m_flags & SMF_LOAD_ANIMATIONS) && !(m_flags & SMF_BACKGROUND) && !m_bSkipSceneAnimations) {
        LoadAnimations(this, 0);
    }
    return true;
}

void LoadAnimations(SceneModel* model, unsigned int count, ...) {
    if (model->m_pRoot == NULL) {
        return;
    }
    NiKFMTool* kfm = model->m_spKfm;
    if (kfm == NULL) {
        return;
    }
    OutputObject3DRemarksF(RL_Detail, "ModelPath = %s", kfm->GetModelPath());
    OutputObject3DRemarksF(RL_Detail, "ModelRoot = %s", kfm->GetModelRoot());
    OutputObject3DRemarksF(RL_Detail, "DefaultPaths = %s", kfm->GetDefaultPaths() ? "true" : "false");
    OutputObject3DRemarksF(RL_Detail, "DefaultKFPath = %s", kfm->GetDefaultKFPath());
    OutputObject3DRemarksF(RL_Detail, "DefaultNIFPath = %s", kfm->GetDefaultNIFPath());
    unsigned int* codes;
    unsigned int codeCount;
    kfm->GetEventCodes(codes, codeCount);
    if (model->m_pAnimations == NULL) {
        model->m_pAnimations = new SceneModelAnimationMap(GetHashSize(codeCount));
    }
    model->m_pAnimationRoot = model->m_pRoot->GetObjectByName(kfm->GetModelRoot());
    if (model->m_pAnimationRoot == NULL) {
        return;
    }
    va_list args;
    va_start(args, count);
    unsigned int total = count != 0 ? count : codeCount;
    for (unsigned int i = 0; i < total; i++) {
        unsigned int code;
        if (count != 0) {
            code = va_arg(args, unsigned int);
        } else {
            code = codes[i];
        }
        SceneModelAnimationPtr spLoaded = NULL;
        if (model->m_pAnimations->GetAt(code, spLoaded)) {
            continue;
        }
        const char* name;
        if (kfm->GetName(code, name) != NiKFMTool::KFM_SUCCESS) {
            continue;
        }
        const char* filename;
        int index;
        if (kfm->GetFilename(code, filename, index) != NiKFMTool::KFM_SUCCESS) {
            continue;
        }
        OutputObject3DRemarksF(RL_Detail, "%d/%d:%s - %s(%d)", i, code, name, filename, index);
        NiControllerSequencePtr spSequence = NiControllerSequence::CreateSequenceFromFile(filename, index);
        SceneModelAnimationPtr spAnimation = new SceneModelAnimation(spSequence, model->m_pAnimationRoot);
        // The manifest's skeleton may name its bones differently from the chosen appearance's model (the governor's
        // hall's "RankPC_Bip02" against the character's "Bip01"); the animation retries a bone the model lacks under
        // the model's own root name. NULL when the two share a name, and the look is unchanged.
        spAnimation->m_spSkeletonRoot = model->m_spNativeModelRoot;
        // A town rig dueling: hold its neck, head and jaw at rest while the body plays the choreography.
        spAnimation->m_bHoldHead = model->m_bHoldHeadAtRest;
        // A town rig dueling: rebase the keyframes' bone deltas over its rest pose. The rest is read from the
        // load-time snapshot (SnapshotRetargetRests) -- a lazy single-animation load may run with the bones posed
        // by an earlier animation, so their live transforms are not their rest by then. The constants are computed
        // at the first play (SetupRetargetKeys).
        spAnimation->m_spSourceModel = model->m_spSourceModel;
        if (model->m_bRetargetAtRest && model->m_spSourceModel != NULL) {
            spAnimation->m_bRetarget = true;
            spAnimation->SetupRetarget(model->m_pRestPoses, model->m_retargetRestCount);
        }
        model->m_pAnimations->SetAt(code, spAnimation);
    }
    delete codes;
    if (count == 0) {
        model->m_spKfm = NULL;
    }
}

// The smallest power of two at or above size (1 for none): the size the texture was loaded at.
static inline int TextureSize(int size) {
    int power = 1;
    while (power < size) {
        power += power;
    }
    return power;
}

bool SceneModel::LoadQuad(const char* path, int x, int y, int width, int height, unsigned int colour,
                          unsigned char flags, int u0, int v0, int u1, int v1) {
    int textureWidth = 0;
    int textureHeight = 0;
    if (path != NULL && _stricmp(path + strlen(path) - 3, "pcx") == 0) {
        textureWidth = width;
        textureHeight = height;
    }
    NiTexture* texture = LoadInterfaceTexture(path, x, y, &textureWidth, &textureHeight);
    if ((u0 | v0 | u1 | v1) == 0 && path != NULL) {
        u1 = textureWidth;
        v1 = textureHeight;
        m_width = textureWidth;
        m_height = textureHeight;
    } else {
        m_width = width;
        m_height = height;
    }
    NiColorA* colours = new NiColorA[4];
    NiPoint3* vertices = new NiPoint3[4];
    NiPoint2* uvs = new NiPoint2[4];
    NiColorA corner = ArgbToColor(colour);
    colours[0] = corner;
    colours[1] = corner;
    colours[2] = corner;
    colours[3] = corner;
    if (flags & HQF_HALF_ALPHA_BOTTOM_LEFT) {
        colours[0].a *= 0.5f;
    }
    if (flags & HQF_HALF_ALPHA_BOTTOM_RIGHT) {
        colours[1].a *= 0.5f;
    }
    if (flags & HQF_HALF_ALPHA_TOP_LEFT) {
        colours[2].a *= 0.5f;
    }
    if (flags & HQF_HALF_ALPHA_TOP_RIGHT) {
        colours[3].a *= 0.5f;
    }
    if (flags & HQF_NO_ALPHA_BOTTOM_LEFT) {
        colours[0].a = 0.0f;
    }
    if (flags & HQF_NO_ALPHA_BOTTOM_RIGHT) {
        colours[1].a = 0.0f;
    }
    if (flags & HQF_NO_ALPHA_TOP_LEFT) {
        colours[2].a = 0.0f;
    }
    if (flags & HQF_NO_ALPHA_TOP_RIGHT) {
        colours[3].a = 0.0f;
    }
    float halfWidth = m_width * 0.5f;
    float halfHeight = m_height * 0.5f;
    vertices[0] = NiPoint3(-halfWidth, 0.0f, -halfHeight);
    vertices[1] = NiPoint3(halfWidth, 0.0f, -halfHeight);
    vertices[2] = NiPoint3(-halfWidth, 0.0f, halfHeight);
    vertices[3] = NiPoint3(halfWidth, 0.0f, halfHeight);
    float left = (float)u0 / TextureSize(textureWidth);
    float top = (float)v0 / TextureSize(textureHeight);
    float right = (float)u1 / TextureSize(textureWidth);
    float bottom = (float)v1 / TextureSize(textureHeight);
    if (path == NULL) {
        left = 0.0f;
        right = 1.0f;
        top = 0.0f;
        bottom = 1.0f;
    }
    uvs[0] = NiPoint2(left, bottom);
    uvs[1] = NiPoint2(right, bottom);
    uvs[2] = NiPoint2(left, top);
    uvs[3] = NiPoint2(right, top);
    unsigned short* stripLengths = new unsigned short(4);
    unsigned short* indices = new unsigned short[4];
    indices[0] = 0;
    indices[1] = 1;
    indices[2] = 2;
    indices[3] = 3;
    NiTriStrips* strips = new NiTriStrips(4, vertices, NULL, colours, uvs, 1, NiGeometryData::NBT_METHOD_NONE, 2, 1,
                                          stripLengths, indices);
    if (texture != NULL) {
        NiTexturingProperty* texturing = new NiTexturingProperty;
        texturing->SetBaseTexture(texture);
        texturing->SetBaseFilterMode(NiTexturingProperty::FILTER_BILERP);
        texturing->SetBaseClampMode(NiTexturingProperty::CLAMP_S_CLAMP_T);
        strips->AttachProperty(texturing);
    }
    NiVertexColorProperty* vertexColours = new NiVertexColorProperty;
    vertexColours->SetLightingMode(NiVertexColorProperty::LIGHTING_E);
    vertexColours->SetSourceMode(NiVertexColorProperty::SOURCE_EMISSIVE);
    strips->AttachProperty(vertexColours);
    NiAlphaProperty* alpha = new NiAlphaProperty;
    alpha->SetAlphaBlending(true);
    alpha->SetSrcBlendMode(NiAlphaProperty::ALPHA_SRCALPHA);
    alpha->SetDestBlendMode(NiAlphaProperty::ALPHA_INVSRCALPHA);
    alpha->SetAlphaTesting(true);
    alpha->SetTestMode(NiAlphaProperty::TEST_NOTEQUAL);
    alpha->SetNoSorter(false);
    alpha->SetTestRef(0);
    strips->AttachProperty(alpha);
    m_pRoot = new NiNode;
    m_pRoot->AttachChild(strips, true);
    m_pRoot->Update(0.0f, true);
    m_pRoot->UpdateEffects();
    m_pRoot->UpdateProperties();
    return true;
}

void FShadowManager::RemoveShadow(SceneModelShadow* shadow) {
    unsigned int index;
    for (index = 0; index < m_pShadows->GetAllocatedSize(); index++) {
        if (m_pShadows->GetAt(index) == shadow) {
            break;
        }
    }
    if (index == m_pShadows->GetAllocatedSize()) {
        index = 0xffffffff;
    }
    m_pShadows->RemoveAtAndFill(index);
}

void SceneModel::SetHullShader(bool on) {
    if (m_pLowDetail != NULL) {
        m_pLowDetail->SetHullShader(on);
    }
    m_bHullShader = on;
}
