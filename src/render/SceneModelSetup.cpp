#include "render/SceneModelSetup.h"
#include "dc/DcVenice.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <NiAlphaProperty.h>
#include <NiControllerSequence.h>
#include <NiGeometry.h>
#include <NiKFMTool.h>
#include <NiMaterialProperty.h>
#include <NiSourceTexture.h>
#include <NiStringExtraData.h>
#include <NiTexturingProperty.h>
#include <NiTriShape.h>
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

// The bartender's peg leg, split into two shapes so each half carries its own material: a dark-grey ball joint on
// the knee and the tapered wooden dowel below it, eight sides on both. The Calf bone's origin is the knee -- a knee
// bend rotates the bone around it -- so the ball is centred there and the dowel's top ring sits on that same pivot
// (its 4.2 inside the ball's 4.7): a crouch swings neither out from under the other. The dowel's top used to tuck
// above the thigh's cut (z ~25.3 in the root frame against the Calf origin's ~19.8) and swung clear of the ball on a
// bend. The ball's radius, 4.7, is the knee joint -- 15% under the 5.5 that once reached the cut plane from below;
// the grafted thigh (MakeMorganThigh) covers the cut above it now, and the ball still swallows the dowel's top. The
// dowel runs from 0 to 20.2, landing at the floor (the rest pose's ankle is ~4.4 up and the toes ~0.6). The split
// lets the joint read as a dark-grey ball rather than a continuation of the wood.
static NiTriShape* MakePegBall() {
    static const int kSides = 8;
    static const int kRings = 5;  // the ball's latitude rings between its two poles
    static const float kBallR = 4.675f;  // 15% under the 5.5 that reached the cut plane; the graft covers above now
    static const int kVerts = 2 + kRings * kSides;
    static const int kTris = 2 * kSides + (kRings - 1) * 2 * kSides;
    // The geometry data keeps the arrays, it does not copy them (NiTriShapeData stores the pointers): they are
    // heap-allocated and stay alive with the geometry.
    NiPoint3* verts = new NiPoint3[kVerts];
    NiPoint3* norms = new NiPoint3[kVerts];
    unsigned short* indices = new unsigned short[3 * kTris];
    // The ball: the north pole, then the rings at 30..150 degrees from the bone's -x (its up), then the south pole.
    // The rings take the tube's negative-angle convention, so the ball facets with the tube.
    verts[0] = NiPoint3(-kBallR, 0.0f, 0.0f);
    norms[0] = NiPoint3(-1.0f, 0.0f, 0.0f);
    for (int j = 0; j < kRings; j++) {
        float th = 3.1415927f * (float)(j + 1) / 6.0f;
        float x = -kBallR * cosf(th);
        float r = kBallR * sinf(th);
        for (int k = 0; k < kSides; k++) {
            float a = -2.0f * 3.1415927f * k / kSides;
            float c = cosf(a);
            float s = sinf(a);
            int v = 1 + j * kSides + k;
            verts[v] = NiPoint3(x, r * c, r * s);
            norms[v] = NiPoint3(x / kBallR, r * c / kBallR, r * s / kBallR);
        }
    }
    const int kSouth = 1 + kRings * kSides;
    verts[kSouth] = NiPoint3(kBallR, 0.0f, 0.0f);
    norms[kSouth] = NiPoint3(1.0f, 0.0f, 0.0f);
    // Every triangle winds counter-clockwise seen from outside -- the front under the renderer's default cull
    // (D3DCULL_CW, NiD3DRenderState's InitRenderModes; the same way the .nif meshes wind). The two pole fans and
    // the bands' zigzag (upper, lower, upper / lower, lower, upper).
    int n = 0;
    for (int k = 0; k < kSides; k++) {
        indices[n++] = 0;
        indices[n++] = 1 + k;
        indices[n++] = 1 + (k + 1) % kSides;
    }
    for (int j = 0; j + 1 < kRings; j++) {
        for (int k = 0; k < kSides; k++) {
            int k1 = (k + 1) % kSides;
            int u0 = 1 + j * kSides + k;
            int u1 = 1 + j * kSides + k1;
            int l0 = u0 + kSides;
            int l1 = u1 + kSides;
            indices[n++] = u0;
            indices[n++] = l0;
            indices[n++] = u1;
            indices[n++] = l0;
            indices[n++] = l1;
            indices[n++] = u1;
        }
    }
    for (int k = 0; k < kSides; k++) {
        indices[n++] = kSouth;
        indices[n++] = 1 + (kRings - 1) * kSides + (k + 1) % kSides;
        indices[n++] = 1 + (kRings - 1) * kSides + k;
    }
    NiTriShape* ball = new NiTriShape(kVerts, verts, norms, NULL, NULL, 0,
                                      NiGeometryData::NBT_METHOD_NONE, kTris, indices);
    NiMaterialProperty* grey = new NiMaterialProperty;
    grey->SetAmbientColor(NiColor(0.08f, 0.08f, 0.08f));
    grey->SetDiffuseColor(NiColor(0.20f, 0.20f, 0.20f));
    ball->AttachProperty(grey);
    return ball;
}

// The wooden dowel: the tapered tube from the knee (the Calf bone's origin) down to the ankle, capped at the top.
// Its top ring sits on the knee pivot, inside the ball (radius 4.2 against the ball's 4.7), so a bending knee swings
// it nowhere and it never pokes out -- the old top, tucked above the cut, swung clear of the ball on a crouch. The
// same eight sides and negative-angle convention as the ball, so the two facet together. Plain wood, no texture yet:
// the shape and the reach are what the eye checks.
static NiTriShape* MakePegTube() {
    static const int kSides = 8;
    static const float kTopX = 0.0f;  // the knee end: on the Calf bone's origin (the knee pivot), inside the ball
    static const float kBotX = 20.2f;
    static const float kTopR = 4.2f;  // the knee end, inside the ball
    static const float kBotR = 1.5f;  // the ankle end
    static const float kSlope = (kBotR - kTopR) / (kBotX - kTopX);  // the taper's dr/dx
    static const float kInvLen = 1.0f / sqrtf(1.0f + kSlope * kSlope);
    static const int kTubeVerts = 2 * kSides;
    static const int kVerts = kTubeVerts + 1;  // ... plus the cap's centre
    static const int kTris = kTubeVerts + kSides;
    NiPoint3* verts = new NiPoint3[kVerts];
    NiPoint3* norms = new NiPoint3[kVerts];
    unsigned short* indices = new unsigned short[3 * kTris];
    // The tube's two rings and the taper's normals; the cap closes the top ring.
    for (int k = 0; k < kSides; k++) {
        float a = -2.0f * 3.1415927f * k / kSides;
        float c = cosf(a);
        float s = sinf(a);
        verts[k] = NiPoint3(kTopX, kTopR * c, kTopR * s);
        verts[kSides + k] = NiPoint3(kBotX, kBotR * c, kBotR * s);
        norms[k] = NiPoint3(-kSlope * kInvLen, c * kInvLen, s * kInvLen);
        norms[kSides + k] = norms[k];
    }
    verts[kTubeVerts] = NiPoint3(kTopX, 0.0f, 0.0f);
    norms[kTubeVerts] = NiPoint3(-1.0f, 0.0f, 0.0f);
    // Counter-clockwise seen from outside (the renderer's default cull is D3DCULL_CW): the tube's quads, then the
    // cap's fan, which closes the top seen from above the bone.
    int n = 0;
    for (int k = 0; k < kSides; k++) {
        int k1 = (k + 1) % kSides;
        indices[n++] = k;
        indices[n++] = kSides + k;
        indices[n++] = k1;
        indices[n++] = kSides + k;
        indices[n++] = kSides + k1;
        indices[n++] = k1;
    }
    for (int k = 0; k < kSides; k++) {
        indices[n++] = kTubeVerts;
        indices[n++] = k;
        indices[n++] = (k + 1) % kSides;
    }
    NiTriShape* tube = new NiTriShape(kVerts, verts, norms, NULL, NULL, 0,
                                      NiGeometryData::NBT_METHOD_NONE, kTris, indices);
    NiMaterialProperty* wood = new NiMaterialProperty;
    wood->SetAmbientColor(NiColor(0.22f, 0.15f, 0.08f));
    wood->SetDiffuseColor(NiColor(0.45f, 0.30f, 0.16f));
    tube->AttachProperty(wood);
    return tube;
}

// The bartender's upper legs, grafted from Henry Morgan's -- the other half of PlayerAppearanceInfo::pegLegs.
// bart_p.nif's body mesh stops at the thighs and the cut shows when he is drawn full-body as a player. Henry Morgan
// is a game character: his model is in the player's own install and the game loads it for him as a player, and his
// skeleton is the same Biped rig at the same scale, bone for bone (the thigh axes agree to a degree or two), so his
// thigh lifts straight onto the bartender's. The graft is the body mesh's vertices that a Thigh bone weights most --
// no other bone claims a vertex more than its own thigh does -- re-expressed in that Thigh bone's local frame and
// hung on the bartender's matching Thigh bone as one rigid static shape. A thigh does not bend at the knee, so it
// needs no skinning and rides the leg's animation like any bone child; Morgan's thigh runs ~1.6 further than the
// bartender's shorter knee, and the dark-grey ball on the Calf bone (MakePegBall) covers that overshoot and the
// joint where the two meet. The graft carries Morgan's texture and UVs -- the mismatch with the bartender's own
// cloth is accepted -- under a bright material (ambient = diffuse = 1), so the day light shapes it like the rest.
//
// Morgan's model is loaded through render/Renderer's LoadNif at runtime -- the same load the duel's sword placement
// reads pc.nif with (duel/DuelSetup's ReadTownRigSwordDummy) -- once, on the first bartender load, and cached: the
// per-side vertex arrays and a reference to Morgan's texture, so later bartender loads rebuild the shapes from the
// cache instead of loading Morgan again. The scene is released when the build returns; the texture is held by its
// own reference so it outlives the scene.
struct MorganThighSide {
    unsigned int nVerts;
    NiPoint3* verts;       // in the Thigh bone's local frame
    NiPoint3* norms;
    NiPoint2* uvs;
    unsigned int nTris;
    unsigned short* tris;  // 3 * nTris indices, remapped into this side's verts
};

struct MorganThighGraft {
    bool built;                // the extraction has run, successfully or not
    NiTexture* texture;        // Morgan's body texture, held by our own reference
    MorganThighSide sides[2];  // 0 = left, 1 = right
};
static MorganThighGraft s_morganThigh = {};

// Extracts one side's thigh out of Morgan's loaded body into that Thigh bone's local frame. toLocal carries mesh
// space into the frame (the body shape's world transform, then the inverse of the thigh's). Returns the vertex
// count, 0 when the side is missing or empty; on success the arrays are heap-allocated for the caller.
static unsigned int ExtractMorganThighSide(NiTriShape* body, NiSkinInstance* skin, int thighSlot,
        const NiTransform& toLocal, MorganThighSide& out) {
    out.nVerts = 0;
    out.verts = NULL;
    out.norms = NULL;
    out.uvs = NULL;
    out.nTris = 0;
    out.tris = NULL;
    NiSkinData* skinData = skin->GetSkinData();
    NiSkinData::BoneData* boneData = skinData->GetBoneData();
    NiGeometryData* mesh = body->GetModelData();
    NiTriShapeData* triData = NiDynamicCast(NiTriShapeData, mesh);
    if (triData == NULL) {
        return 0;
    }
    unsigned int nVerts = mesh->GetVertexCount();
    const NiPoint3* srcVerts = mesh->GetVertices();
    const NiPoint3* srcNorms = mesh->GetNormals();
    const NiPoint2* srcUvs = mesh->GetTextures();
    if (srcVerts == NULL || srcNorms == NULL || srcUvs == NULL) {
        return 0;
    }
    // The bone that weights each vertex most: a vertex joins the graft only through its own thigh, which leaves the
    // coat tails hanging over the legs (they belong to the spine) behind.
    float* topWeight = new float[nVerts];
    unsigned short* topBone = new unsigned short[nVerts];
    for (unsigned int v = 0; v < nVerts; v++) {
        topWeight[v] = 0.0f;
        topBone[v] = 0xFFFF;
    }
    unsigned int boneCount = skinData->GetBoneCount();
    for (unsigned int b = 0; b < boneCount; b++) {
        unsigned int n = boneData[b].m_usVerts;
        NiSkinData::BoneVertData* weights = boneData[b].m_pkBoneVertData;
        for (unsigned int j = 0; j < n; j++) {
            unsigned int v = weights[j].m_usVert;
            if (v < nVerts && weights[j].m_fWeight > topWeight[v]) {
                topWeight[v] = weights[j].m_fWeight;
                topBone[v] = (unsigned short)b;
            }
        }
    }
    unsigned short* remap = new unsigned short[nVerts];
    unsigned int count = 0;
    for (unsigned int v = 0; v < nVerts; v++) {
        remap[v] = topBone[v] == (unsigned short)thighSlot ? (unsigned short)count++ : 0xFFFF;
    }
    if (count == 0) {
        delete[] topWeight;
        delete[] topBone;
        delete[] remap;
        return 0;
    }
    NiPoint3* verts = new NiPoint3[count];
    NiPoint3* norms = new NiPoint3[count];
    NiPoint2* uvs = new NiPoint2[count];
    for (unsigned int v = 0; v < nVerts; v++) {
        if (remap[v] == 0xFFFF) {
            continue;
        }
        unsigned int dst = remap[v];
        verts[dst] = toLocal * srcVerts[v];
        norms[dst] = toLocal.m_Rotate * srcNorms[v];
        uvs[dst] = srcUvs[v];
    }
    // The triangles among the selected vertices, remapped; a triangle survives only whole.
    const unsigned short* triList = triData->GetTriList();
    unsigned int triLen = triData->GetTriListLength();
    unsigned short* tris = new unsigned short[triLen];
    unsigned int nTris = 0;
    for (unsigned int t = 0; t + 2 < triLen; t += 3) {
        unsigned short i0 = triList[t];
        unsigned short i1 = triList[t + 1];
        unsigned short i2 = triList[t + 2];
        if (remap[i0] != 0xFFFF && remap[i1] != 0xFFFF && remap[i2] != 0xFFFF) {
            tris[nTris++] = remap[i0];
            tris[nTris++] = remap[i1];
            tris[nTris++] = remap[i2];
        }
    }
    delete[] topWeight;
    delete[] topBone;
    delete[] remap;
    if (nTris == 0) {
        delete[] verts;
        delete[] norms;
        delete[] uvs;
        return 0;
    }
    out.nVerts = count;
    out.verts = verts;
    out.norms = norms;
    out.uvs = uvs;
    out.nTris = nTris;
    out.tris = tris;
    return count;
}

// Loads Henry Morgan once and lifts each thigh into the cache. Called from AttachPegLegs on the first bartender
// load; the built flag keeps it to once. A model that will not load, or a body without a skin, leaves the graft off
// -- the ball-and-dowel legs alone still cover the cut, so this degrades rather than fails the load.
static void BuildMorganThighGraft() {
    if (s_morganThigh.built) {
        return;
    }
    s_morganThigh.built = true;
    NiNodePtr morgan = LoadNif("henry_morgan.nif");
    if (morgan == NULL) {
        return;
    }
    NiTriShape* body = NiDynamicCast(NiTriShape, morgan->GetObjectByName("henry_morgan"));
    NiSkinInstance* skin = body != NULL ? body->GetSkinInstance() : NULL;
    if (skin == NULL) {
        return;
    }
    NiSkinData* skinData = skin->GetSkinData();
    NiAVObject* const* bones = skin->GetBones();
    unsigned int boneCount = skinData->GetBoneCount();
    int thighSlot[2] = { -1, -1 };
    for (unsigned int b = 0; b < boneCount; b++) {
        NiAVObject* bone = bones[b];
        const char* name = bone != NULL ? bone->GetName() : NULL;
        if (name == NULL) {
            continue;
        }
        if (strcmp(name, "Bip01 L Thigh") == 0) {
            thighSlot[0] = (int)b;
        } else if (strcmp(name, "Bip01 R Thigh") == 0) {
            thighSlot[1] = (int)b;
        }
    }
    NiTransform bodyWorld = body->GetWorldTransform();
    for (int side = 0; side < 2; side++) {
        if (thighSlot[side] < 0) {
            continue;
        }
        NiTransform thighWorld = bones[thighSlot[side]]->GetWorldTransform();
        NiTransform thighInverse;
        thighWorld.Invert(thighInverse);
        // Mesh space into this Thigh bone's frame: the body shape's world transform, then the inverse of the thigh's.
        NiTransform toLocal = thighInverse * bodyWorld;
        ExtractMorganThighSide(body, skin, thighSlot[side], toLocal, s_morganThigh.sides[side]);
    }
    NiTexturingProperty* texturing = (NiTexturingProperty*)body->GetProperty(NiProperty::TEXTURING);
    NiTexture* texture = texturing != NULL ? texturing->GetBaseTexture() : NULL;
    if (texture != NULL) {
        texture->IncRefCount();  // held by us now: it outlives the scene, which the smart pointer releases at return
        s_morganThigh.texture = texture;
    }
}

// Builds one side's graft shape from the cache: the arrays copied into ones the shape owns, Morgan's texture on a
// fresh texturing property, and the bright material the day light shapes it with. NULL when the side lifted nothing.
static NiTriShape* MakeMorganThigh(int side) {
    const MorganThighSide& src = s_morganThigh.sides[side];
    if (src.nVerts == 0 || src.nTris == 0) {
        return NULL;
    }
    NiPoint3* verts = new NiPoint3[src.nVerts];
    NiPoint3* norms = new NiPoint3[src.nVerts];
    NiPoint2* uvs = new NiPoint2[src.nVerts];
    unsigned short* tris = new unsigned short[3 * src.nTris];
    memcpy(verts, src.verts, sizeof(NiPoint3) * src.nVerts);
    memcpy(norms, src.norms, sizeof(NiPoint3) * src.nVerts);
    memcpy(uvs, src.uvs, sizeof(NiPoint2) * src.nVerts);
    memcpy(tris, src.tris, sizeof(unsigned short) * 3 * src.nTris);
    NiTriShape* shape = new NiTriShape((unsigned short)src.nVerts, verts, norms, NULL, uvs, 1,
                                       NiGeometryData::NBT_METHOD_NONE, (unsigned short)src.nTris, tris);
    if (s_morganThigh.texture != NULL) {
        NiTexturingProperty* texturing = new NiTexturingProperty;
        texturing->SetBaseTexture(s_morganThigh.texture);
        shape->AttachProperty(texturing);
    }
    NiMaterialProperty* material = new NiMaterialProperty;
    material->SetAmbientColor(NiColor(1.0f, 1.0f, 1.0f));
    material->SetDiffuseColor(NiColor(1.0f, 1.0f, 1.0f));
    shape->AttachProperty(material);
    return shape;
}

// Gives the bartender his legs back (PlayerAppearanceInfo::pegLegs). bart_p.nif is a bust: the tavern keeps him
// behind the bar, so its body mesh stops at the thighs -- every leg bone is there (Thigh, Calf, Foot, Toe0), but not
// one vertex is weighted to a Calf, a Foot or a Toe, and drawn full-body as a player the cut shows. Two fixes: the
// upper legs, Morgan's thighs grafted onto the Thigh bones (MakeMorganThigh, from the cache LoadKfmFile builds on
// the main thread), and the lower legs, a dark-grey ball joint and a tapered wooden dowel on each Calf bone
// (MakePegBall, MakePegTube): the ball sits on the bone's origin, the knee, so a bending knee cannot open the
// joint; the dowel rides the leg's animation like any bone child. No-op when the root has no Calf bone (not the
// bust rig), so the call is safe from either load path.
static void AttachPegLegs(NiNode* root) {
    if (root == NULL) {
        return;
    }
    for (int side = 0; side < 2; side++) {
        NiNode* calf = NiDynamicCast(NiNode, root->GetObjectByName(side == 0 ? "Bip01 L Calf" : "Bip01 R Calf"));
        if (calf == NULL) {
            continue;
        }
        NiTriShape* ball = MakePegBall();
        ball->SetName(side == 0 ? "peg_ball_L" : "peg_ball_R");
        calf->AttachChild(ball, true);
        NiTriShape* tube = MakePegTube();
        tube->SetName(side == 0 ? "peg_tube_L" : "peg_tube_R");
        calf->AttachChild(tube, true);
    }
    // The upper legs: a rigid shape on each Thigh bone, Morgan's texture and UVs. The cache may hold nothing (the
    // build failed, or this is not the rig it was built for); the legs then stay the ball and dowel alone.
    for (int side = 0; side < 2; side++) {
        NiNode* thigh = NiDynamicCast(NiNode, root->GetObjectByName(side == 0 ? "Bip01 L Thigh" : "Bip01 R Thigh"));
        if (thigh == NULL) {
            continue;
        }
        NiTriShape* graft = MakeMorganThigh(side);
        if (graft == NULL) {
            continue;
        }
        graft->SetName(side == 0 ? "morgan_thigh_L" : "morgan_thigh_R");
        thigh->AttachChild(graft, true);
    }
}

// The bartender's body material carries a black ambient (17 - Default: amb 0 0 0, diff 1 1 1) -- made for the
// tavern's overhead lamp, where one directional light shapes him. Drawn as the player -- the signup preview's
// ambient + sun, a town's day light -- the ambient term multiplies to zero and everything the sun does not face
// goes black; the first mate's material, by contrast, carries amb = diff = 1 and lights fine. Give this rig's
// zero-ambient materials the ambient response their diffuse already has: parity with the other town rigs. Nothing
// else is touched -- the shadow shell's material has a zero diffuse too and stays as it is, and the rig's helper
// boxes already carry a nonzero ambient.
static void BrightenZeroAmbientMaterials(NiAVObject* object) {
    if (object == NULL) {
        return;
    }
    NiMaterialProperty* mat = (NiMaterialProperty*)object->GetProperty(NiProperty::MATERIAL);
    if (mat != NULL) {
        NiColor amb = mat->GetAmbientColor();
        NiColor diff = mat->GetDiffuseColor();
        if (amb.r == 0.0f && amb.g == 0.0f && amb.b == 0.0f
            && (diff.r != 0.0f || diff.g != 0.0f || diff.b != 0.0f)) {
            mat->SetAmbientColor(diff);
        }
    }
    if (NiIsKindOf(NiNode, object)) {
        NiNode* node = (NiNode*)object;
        for (unsigned int i = 0; i < node->GetArrayCount(); i++) {
            BrightenZeroAmbientMaterials(node->GetAt(i));
        }
    }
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
    // The bartender's peg legs (the bust rig's missing lower legs) and his black-ambient body material: the
    // background path's fixes, once the root is in.
    if (model->m_bPegLegs) {
        AttachPegLegs(model->m_pRoot);
        BrightenZeroAmbientMaterials(model->m_pRoot);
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
        m_bPegLegs = info.pegLegs;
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
    // The bartender's upper legs: Morgan's thighs are lifted into the cache once, here on the main thread -- the
    // background load's callback runs on the loading thread, where a LoadNif would wait on its own thread and
    // deadlock. The cache is ready for either load path's AttachPegLegs (SceneModelSetup's graft functions).
    if (m_bPegLegs) {
        BuildMorganThighGraft();
    }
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
    // The bartender's peg legs and his black-ambient body material: the graft and the dowels go on now that the
    // model is loaded, after the texture replace -- the graft carries Morgan's own texture, which the whole-model
    // replace must not catch. The background path does both in OnBackgroundLoaded -- no root yet here, and the
    // fix-ups no-op on a NULL root.
    if (m_bPegLegs) {
        AttachPegLegs(m_pRoot);
        BrightenZeroAmbientMaterials(m_pRoot);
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
