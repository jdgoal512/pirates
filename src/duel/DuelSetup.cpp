#include "duel/DuelSetup.h"

#include <stdlib.h>

#include <NiMain.h>

#include "core/String.h"
#include "core/TextFormat.h"
#include "duel/Duel.h"
#include "game/GameGlobals.h"
#include "game/NameTables.h"
#include "render/ModelParts.h"
#include "render/Reflection.h"
#include "render/Renderer.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "sailing/SailingLoop.h"
#include "ui/MessageBox.h"

// The stage and difficulty menus are asked again after a cancel.
#define DUEL_TEST_STAGE_MENU \
    "Select Stage...\n Ship Deck 1\n Ship Deck 2\n Ship Deck 3\n Garden/Fountain\n Garden/Pool\n Tavern\n Ramparts\n"
#define DUEL_TEST_DIFFICULTY_MENU \
    "Select Difficulty...\n Easy (Tutorial)\n Moderate\n Difficult\n Very Difficult\n Impossible\n"

eDuelingSkill GetRandomDuelingSkill(bool firstThree)
{
    int count = firstThree ? 3 : 6;
    switch (count > 0 ? rand() % count : 0) {
        case 0:
            return DS_QuickThrust;
        case 1:
            return DS_HighChop;
        case 2:
            return DS_LowSlash;
        case 3:
            return DS_Jump;
        case 4:
            return DS_Parry;
        case 5:
            return DS_Duck;
    }
    return DS_None;
}

static int AskDuelTest(int y)
{
    return ShowMessageBox(g_hudWidth / 8, y, "mutiny.pcx", 0, (unsigned long)-1, NULL, NULL, -1, 0, 0);
}

void DuelTestMenu()
{
    int stage;
    int enemyCrew;
    int nation;
    int villain;
    int captain;
    int playerCrew;
    int choice;
    DuelOutcome outcome;

    if (g_bQuitting) {
        return;
    }
    LoadPirateNames();
    DuelOptions options;
    options.city = 0;
    g_bNotInDuelTest = false;
    g_duelMoveMask = 0;
    g_textFormatter.SetText(DUEL_TEST_STAGE_MENU);
    stage = AskDuelTest(g_hudHeight / 2);
    if (stage == -1) {
        return;
    }
    do {
        g_textFormatter.SetText(DUEL_TEST_DIFFICULTY_MENU);
        g_difficulty = AskDuelTest(g_hudHeight * 2 / 3);
        if (g_difficulty != -1) {
            goto pickTime;
        }
    askStage:
        g_textFormatter.SetText(DUEL_TEST_STAGE_MENU);
        stage = AskDuelTest(g_hudHeight / 2);
    } while (stage != -1);
    return;

pickTime:
    SetTimeOfDay(DUEL_NOON_TIME);
    enemyCrew = rand() % 4 + 48;
    if (stage <= DST_ShipDeck3) {
        g_textFormatter.SetText("Select Stage Time...\n Noon\n Sunset (1 pistol)\n Night (2 pistols)\n");
        switch (AskDuelTest(g_hudHeight * 2 / 3)) {
            case -1:
                goto cancelled;
            case 0:
                SetTimeOfDay(DUEL_NOON_TIME);
                g_player.specialItems[IT_Pistols] = 0;
                g_player.specialItems[IT_Swords] = 0;
                options.pirateEnding = 0;
                break;
            case 1:
                SetTimeOfDay(DUEL_SUNSET_TIME);
                g_player.specialItems[IT_Pistols] = 1;
                g_player.specialItems[IT_Swords] = 1;
                options.pirateEnding = 2;
                break;
            case 2:
                SetTimeOfDay(DUEL_NIGHT_TIME);
                g_player.specialItems[IT_Pistols] = 2;
                g_player.specialItems[IT_Swords] = 2;
                options.pirateEnding = 3;
                break;
            case 3:
                g_duelIntro = 1;
                g_textFormatter.SetText("Select Character...\n 01\n 02\n 03\n 04\n");
                enemyCrew = AskDuelTest(g_hudHeight * 2 / 3) + 48;
                break;
        }
    }

pickNation:
    if (g_difficulty == 0) {
        g_gameFlags |= GF_Practice;
    }
    g_textFormatter.SetText("Select Nationality...\n Spanish\n English\n French\n Dutch\n Pirate\n");
    nation = AskDuelTest(g_hudHeight * 2 / 3);
    if (nation == -1) {
        goto cancelled;
    }
    captain = -1;
    playerCrew = stage <= DST_ShipDeck3 ? 50 : -1;
    villain = rand() % 10;
    if (stage == DST_Tavern) {
        if (nation == NAT_Pirate) {
            g_textFormatter.SetText("Select Bad Guy...\n Chatterly\n Farthingsworth\n Connery\n Shawshank\n Faulkes\n"
                              " Evil Foreigner\n Mendoza\n Raymondo\n Montalban\n");
            choice = AskDuelTest(g_hudHeight / 2);
            if (choice == -1) {
                goto pickNation;
            }
            if (choice < 5) {
                villain = choice + V_Chatterly;
                g_difficulty = 2;
            }
            if (choice == 5) {
                villain = 0;
                g_difficulty = 2;
            } else if (choice == 6) {
                villain = V_Mendoza;
                g_difficulty = 2;
            } else if (choice == 7) {
                villain = V_Raymondo;
                g_difficulty = 2;
            } else if (choice == 8) {
                villain = V_Montalban;
                g_difficulty = 4;
            }
        }
    } else if (stage == DST_Ramparts) {
        if (nation == NAT_Pirate) {
            g_difficulty = 4;
            villain = V_Montalban;
        }
    } else if (stage <= DST_ShipDeck3 && nation == NAT_Pirate) {
        g_textFormatter.SetText("Select Bad Guy...\n First Mate\n Mendoza\n Raymondo\n Montalban\n");
        g_textFormatter.AppendText(" Pirate Captain 1 (Morgan variant)\n Pirate Captain 2 (Blackbeard variant)\n"
                             " Pirate Captain 3 (Kidd variant)\n");
        g_textFormatter.AppendText(" Pirate Captain 4 (Bonnet variant)\n Pirate Captain 5 (L'Olonnais variant)\n"
                             " Pirate Captain 6 (Roberts variant)\n");
        g_textFormatter.AppendText(" Pirate Captain 7 (Rackham variant)\n Pirate Captain 8 (Uber Villain variant)\n");
        for (int i = 1; i < 10; ++i) {
            g_textFormatter.AppendText(" @TOP10\n", g_topPirateNames[i]);
        }
        choice = AskDuelTest(0);
        if (choice == -1) {
            goto pickNation;
        }
        if (choice == 1) {
            nation = NAT_English;
            villain = V_Mendoza;
            g_difficulty = 4;
        } else if (choice == 2) {
            nation = NAT_English;
            villain = V_Raymondo;
            g_difficulty = 4;
        } else if (choice == 3) {
            nation = NAT_English;
            villain = V_Montalban;
            g_difficulty = 4;
        } else {
            if (choice >= 4 && choice <= 11) {
                captain = choice - 4;
            }
            if (choice > 11) {
                villain = choice - 11;
                g_difficulty = 4;
            }
        }
    }
    g_textFormatter.SetText("Bad Guy");
    Duel(stage, &outcome, playerCrew, 4, enemyCrew, g_difficulty + 1, nation, (eVillain)villain, captain, NULL,
         &options);
    g_gameFlags &= ~GF_Practice;
    g_bNotInDuelTest = true;
    return;

cancelled:
    g_textFormatter.SetText(DUEL_TEST_DIFFICULTY_MENU);
    g_difficulty = AskDuelTest(g_hudHeight * 2 / 3);
    if (g_difficulty != -1) {
        goto pickTime;
    }
    goto askStage;
}

void ForgetDuelAnimResults()
{
    for (int i = 0; i < DUEL_ANIM_RESULT_COUNT; ++i) {
        if (rand() % 2 != 0) {
            g_duelAnimResults[i] = 0;
        }
    }
}

bool IsDuelStairsAnim(int anim)
{
    return (anim >= DAN_StairsDownAdvance31B && anim <= DAN_StairsDownRetreat25B) ||
           (anim >= DAN_StairsUpAdvance31B && anim <= DAN_StairsUpRetreat25B) ||
           (anim >= DAN_TavernFallsANear && anim <= DAN_TavernFallsBFar) ||
           (anim >= DAN_TavernUpstairsNear && anim <= DAN_TavernUpstairsFar) ||
           (anim >= DAN_StairsDownAdvance31 && anim <= DAN_StairsUpRetreat25);
}

int DuelFightersFree()
{
    if (!(g_gameFlags & GF_Paused) && !IsDuelStairsAnim(g_duelFighters[0].anim) &&
        !IsDuelStairsAnim(g_duelFighters[1].anim)) {
        return 1;
    }
    return 0;
}

// The duel rig (pc.nif, the manifest's MODEL) places its sword via sword_dummy's transform, and the duel keyframes
// animate that node with hand-relative keys -- the sword's own channel, the angle every other character's blade
// rides. A town rig has no sword_dummy, so that controller finds no target and the sword never gets the channel: the
// blade only follows the hand (a thrust points it at the floor). This reads the dummy's placement off pc.nif so a
// proxy named sword_dummy can be hung at the hand and driven by the same keys.
// localRest is the dummy's own local transform (the keyframes' keys); parentChain is the transform from the hand
// down to the dummy's parent (identity when the dummy is a direct child of the hand). False when the rig or dummy is
// missing, or the dummy is not under the hand.
static bool ReadTownRigSwordDummy(NiTransform& localRest, NiTransform& parentChain, bool& directChild) {
    localRest.MakeIdentity();
    parentChain.MakeIdentity();
    directChild = false;
    NiNode* rig = LoadNif("pc.nif");
    if (rig == NULL) {
        return false;
    }
    NiAVObject* hand = rig->GetObjectByName("Bip01 R Hand");
    NiAVObject* dummy = rig->GetObjectByName("sword_dummy");
    if (hand == NULL || dummy == NULL || dummy->GetParent() == NULL) {
        return false;
    }
    localRest = dummy->GetLocalTransform();
    directChild = (dummy->GetParent() == hand);
    NiAVObject* node = dummy->GetParent();
    bool reachedHand = false;
    while (node != NULL) {
        if (node == hand) {
            reachedHand = true;
            break;
        }
        // Hand-most node on the left (world = parent * local), composing up from the dummy's parent to the hand.
        parentChain = node->GetLocalTransform() * parentChain;
        node = node->GetParent();
    }
    return reachedHand;
}

// Hangs the duel sword at a town rig's right hand (the rig has no sword nodes) and gives the sword its animation
// channel: a proxy node named sword_dummy, at the duel rig's dummy placement, which the keyframes' sword_dummy
// controller drives with the raw hand-relative keys. That controller is dropped from the retarget (no rest snapshot
// for the proxy), so it takes the non-retargeted path and writes the keys straight to the proxy -- the same channel
// every other character's sword rides. The sword hangs off the proxy, keeping its own rest transform. replace is
// false on purpose: the hand has finger bones under it, and AttachAtNode's EmptyNode would detach them (and
// AttachChild's bFirstAvail would place the sword in the first empty slot, not the last). The props passed to the
// sword hangers have no hand bone, so this stays a no-op for them.
static bool AttachSwordAtHand(SceneModel* model, const char* swordPath) {
    NiAVObject* hand = model->GetRoot()->GetObjectByName("Bip01 R Hand");
    if (hand == NULL || !NiIsKindOf(NiNode, hand)) {
        return false;
    }
    NiTransform localRest;
    NiTransform parentChain;
    bool directChild = false;
    bool haveDummy = ReadTownRigSwordDummy(localRest, parentChain, directChild);

    // When the dummy is not a direct child of the hand, an intermediate node carries the hand-to-parent chain, so the
    // proxy's raw (parent-relative) keys land where the duel rig's dummy sits relative to the hand.
    NiNode* proxyParent = NiDynamicCast(NiNode, hand);
    if (haveDummy && !directChild) {
        NiNode* chain = new NiNode;
        chain->SetRotate(parentChain.m_Rotate);
        chain->SetTranslate(parentChain.m_Translate);
        chain->SetScale(parentChain.m_fScale);
        if (AttachAtNode(hand, model, chain, false)) {
            proxyParent = chain;
        }
    }
    NiNode* proxy = new NiNode;
    proxy->SetName("sword_dummy");
    proxy->SetRotate(localRest.m_Rotate);
    proxy->SetTranslate(localRest.m_Translate);
    proxy->SetScale(localRest.m_fScale);
    if (!AttachAtNode(proxyParent, model, proxy, false)) {
        return false;
    }
    NiNode* sword = LoadNif(swordPath);
    if (sword == NULL) {
        return false;
    }
    return AttachAtNode(proxy, model, sword, false);
}

void AttachCrewSwords(SceneModel* model)
{
    if (model != NULL) {
        model->GetRoot();
        bool attached =
            AttachNifAtNode(model, "Cutlass_01_belt", g_crewSwordModels[g_crewSwordSet][g_crewSwordIndex], 1);
        attached |= AttachNifAtNode(model, "Cutlass_02", g_crewSwordModels[g_crewSwordSet][g_crewSwordIndex], 1);
        attached |= AttachNifAtNode(model, "Cutlass_03", g_crewSwordModels[g_crewSwordSet][g_crewSwordIndex], 1);
        attached |= AttachNifAtNode(model, "sword_dummy", g_crewSwordModels[g_crewSwordSet][g_crewSwordIndex], 1);
        if (!attached) {
            // The player (fighters[0]) comes through here, and a town rig has no sword nodes, so none of the above
            // attached and she'd duel bare-handed. Hang the sword at the right hand, angled as the duel rigs do.
            attached = AttachSwordAtHand(model, g_crewSwordModels[g_crewSwordSet][g_crewSwordIndex]);
        }
        if (attached) {
            g_bUpdateEffects = 1;
        }
    }
}

void AttachDuelSword(SceneModel* model)
{
    if (model != NULL && g_duelSwordModel != -1) {
        model->GetRoot();
        bool attached = AttachNifAtNode(model, "Cutlass_01_belt", g_swordModels[g_duelSwordModel], 1);
        attached |= AttachNifAtNode(model, "Cutlass_02", g_swordModels[g_duelSwordModel], 1);
        attached |= AttachNifAtNode(model, "Cutlass_03", g_swordModels[g_duelSwordModel], 1);
        attached |= AttachNifAtNode(model, "sword_dummy", g_swordModels[g_duelSwordModel], 1);
        if (!attached) {
            // A town rig has no sword nodes, so none of the above attached. Hang the sword at the right hand,
            // angled as the duel rigs do.
            attached = AttachSwordAtHand(model, g_swordModels[g_duelSwordModel]);
        }
        if (attached) {
            g_bUpdateEffects = 1;
        }
    }
}

SceneModel* LoadTavernInterface(int nation)
{
    g_bTavernInterfaceLoaded = true;
    switch (nation) {
        case NAT_Spanish:
            return new SceneModel(g_spSetRoot, "tav_s_iface.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
        case NAT_English:
            return new SceneModel(g_spSetRoot, "tav_e_iface.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
        case NAT_French:
            return new SceneModel(g_spSetRoot, "tav_f_iface.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
        default:
            return new SceneModel(g_spSetRoot, "tav_d_iface.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
    }
}

void FreeTavernInterface(SceneModel* model)
{
    if (g_bTavernInterfaceLoaded) {
        g_bTavernInterfaceLoaded = false;
        delete model;
    }
}

void InitDuelWaterReflection(NiNode* stage, Reflection* reflection)
{
    unsigned int vertexShader;
    unsigned int pixelShader;
    GetSupportedShaderVersions(&vertexShader, &pixelShader);
    if (pixelShader > 10) {
        NiNode* shaderWater = static_cast<NiNode*>(stage->GetObjectByName("dg2_water_shader"));
        NiNode* plainWater = static_cast<NiNode*>(stage->GetObjectByName("dg2_water"));
        plainWater->GetAt(0)->SetAppCulled(true);
        shaderWater->SetAppCulled(false);
        shaderWater->GetAt(0)->SetAppCulled(false);
        stage->UpdateEffects();
        stage->UpdateProperties();
        reflection->Init(shaderWater->GetAt(0), g_spCamera);
    }
}

void ReleaseDuelWaterReflection(Reflection* reflection)
{
    unsigned int vertexShader;
    unsigned int pixelShader;
    GetSupportedShaderVersions(&vertexShader, &pixelShader);
    if (pixelShader > 10) {
        reflection->Release();
    }
}

void RenderDuelWaterReflection(Reflection* reflection, NiAVObject* reflected)
{
    unsigned int vertexShader;
    unsigned int pixelShader;
    GetSupportedShaderVersions(&vertexShader, &pixelShader);
    if (pixelShader > 10) {
        g_spSceneRoot->UpdateEffects();
        reflection->m_spScene->AttachChild(g_spCutsceneRoot, true);
        reflection->m_spScene->Update(0.0f, true);
        reflection->m_spScene->AttachChild(g_spSetRoot, true);
        reflection->m_spScene->Update(0.0f, true);
        NiAVObject* waterShader = g_spSetRoot->GetObjectByName("dg2_water_shader");
        waterShader->SetAppCulled(true);
        reflection->Render(reflected);
        waterShader->SetAppCulled(false);
        reflection->m_spScene->DetachChild(g_spCutsceneRoot);
        reflection->m_spScene->Update(0.0f, true);
        reflection->m_spScene->DetachChild(g_spSetRoot);
        reflection->m_spScene->Update(0.0f, true);
        g_spSceneRoot->AttachChild(g_spCutsceneRoot, true);
        g_spSceneRoot->AttachChild(g_spSetRoot, true);
        g_spSceneRoot->UpdateEffects();
    }
}

void SetDuelShadowPoints(int shadow, SceneModelPtr* fighters, SceneModel* stage, SceneModelPtr* extras1,
                         SceneModelPtr* extras2)
{
    String nodeName;
    nodeName.Format("shadow_%02d", shadow);
    NiPoint3 point;
    point = GetNodePosition(stage, nodeName.m_chars);
    fighters[0]->m_shadowPoint = point;
    fighters[1]->m_shadowPoint = point;
    for (int i = 0; i < 3; ++i) {
        if (extras1 != NULL && extras1[i] != NULL) {
            extras1[i]->m_shadowPoint = point;
        }
        if (extras2 != NULL && extras2[i] != NULL) {
            extras2[i]->m_shadowPoint = point;
        }
    }
}

unsigned int DrawDuelKeypad(unsigned int highlight, int expanded)
{
    int move = g_duelFighters[0].move;
    if (move == DS_HighChop) {
        return DrawKeypad(highlight | KPH_Num7, expanded, KPM_Duel);
    }
    if (move == DS_QuickThrust) {
        return DrawKeypad(highlight | KPH_Num4, expanded, KPM_Duel);
    }
    if (move == DS_LowSlash) {
        return DrawKeypad(highlight | KPH_Num1, expanded, KPM_Duel);
    }
    if (move == DS_Jump) {
        return DrawKeypad(highlight | KPH_Num8, expanded, KPM_Duel);
    }
    if (move == DS_Duck) {
        return DrawKeypad(highlight | KPH_Num2, expanded, KPM_Duel);
    }
    if (move == DS_Parry) {
        return DrawKeypad(highlight | KPH_Num5, expanded, KPM_Duel);
    }
    if (move == DS_Taunt) {
        highlight |= KPH_Num6;
    }
    return DrawKeypad(highlight, expanded, KPM_Duel);
}

int SetDuelTimeOfDay(int time, bool apply)
{
    if (time >= DUEL_DAY_START && time < DUEL_SUNSET_START) {
        if (apply) {
            SetTimeOfDay(DUEL_NOON_TIME);
        }
        return DL_Noon;
    }
    if (time >= DUEL_SUNSET_START && time < DUEL_NIGHT_START) {
        if (apply) {
            SetTimeOfDay(DUEL_SUNSET_TIME);
            SetFogColor(NiColor(237.0f, 117.0f, 83.0f));
        }
        return DL_Sunset;
    }
    if (apply) {
        SetTimeOfDay(DUEL_NIGHT_TIME);
    }
    return DL_Night;
}
