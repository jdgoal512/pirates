#include "duel/Duel.h"
#include "dc/DcVenice.h"
#include "dc/DcVillains.h"

#include <NiD3DShaderFactory.h>
#include <stdlib.h>
#include <string.h>

#include "audio/AudioControl.h"
#include "audio/AudioManager.h"
#include "audio/GameAudio.h"
#include "audio/SceneSounds.h"
#include "battle/BattleSetup.h"
#include "cheats/CheatCommands.h"
#include "core/Angles.h"
#include "core/MathUtil.h"
#ifdef PIRATES_MODERN
#include "core/FrameTime.h"
#include "core/Remarks.h"
#endif
#include "core/String.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "duel/DuelIntro.h"
#include "duel/DuelSetup.h"
#include "game/Challenge.h"
#include "game/CityEconomy.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/PlayerAppearance.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#ifdef PIRATES_MODERN
#include "platform/MovieAndGamepad.h"
#endif
#include "menu/IntroScene.h"
#include "menu/PauseMenu.h"
#include "render/CameraOrbit.h"
#include "render/FTrail.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/InterfaceTexture.h"
#include "render/ModelParts.h"
#include "render/Reflection.h"
#include "render/Renderer.h"
#include "render/SceneGraph.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/Sky.h"
#include "render/TimedEffects.h"
#include "render/Water.h"
#include "render/Widescreen.h"
#include "sailing/SailingLoop.h"
#include "scene/CrewModels.h"
#include "terrain/FLandscapeCells.h"
#include "ui/MessageBox.h"
#ifdef PIRATES_PVP
#include "net/NetSession.h"  // the host-authoritative duel's input/state/outcome channels (Phase 2b task 3)
#endif

int GetDuelViewDeckPos()
{
    int anim = g_duelFighters[0].anim;
    int pos = g_duelFighters[0].deckPos;
    int otherAnim = g_duelFighters[1].anim;
    if (anim == DAN_HitHigh || anim == DAN_HitLow) {
        pos += 2;
    } else if (anim == DAN_Hit || anim == DAN_ParryRetreatHigh || anim == DAN_ParryRetreatLow) {
        pos++;
    } else if (anim == DAN_HighChop || anim == DAN_LowSlash) {
        if (otherAnim == DAN_HitHigh || otherAnim == DAN_HitLow) {
            pos -= 2;
        } else if (otherAnim == DAN_ParryRetreatHigh || otherAnim == DAN_ParryRetreatLow) {
            pos--;
        }
    } else if (anim == DAN_Thrust && otherAnim == DAN_Hit) {
        pos--;
    }
    if (pos < -DUEL_DECK_END) {
        return -DUEL_DECK_END;
    }
    if (pos > DUEL_DECK_END) {
        pos = DUEL_DECK_END;
    }
    return pos;
}

String GetDuelOpponentModel(int nation, int crew, int level, int villain, int pirateCaptain,
                            bool victoryScene)
{
    String name;
    g_duelOpponentCaptain = -1;
    g_bDuelOpponentSurrenders = false;
    g_bDuelBlackbeard = false;
    g_bDuelUberVillain = false;
    if (g_duelLocation == DST_Tavern) {
        if (level >= DUEL_MILITARY_LEVEL) {
            g_duelWeapons[1] = DW_Cutlass;
            if (villain >= V_Chatterly && villain < V_Mendoza) {
                switch (villain) {
                case V_Chatterly:
                    name = "quest_degenerate";
                    break;
                case V_Farthingsworth:
                    name = "quest_embezzler";
                    break;
                case V_Connery:
                    name = "quest_spy";
                    break;
                case V_Shawshank:
                    name = "quest_extortionist";
                    break;
                case V_Faulkes:
                    name = "quest_traitor";
                    break;
                }
                g_duelIntro = DUEL_INTRO_CRIMINAL;
                goto extension;
            } else if (villain >= V_Mendoza) {
                switch (villain) {
                case V_Mendoza:
                    name = "evil_foreigner_s04_";
                    break;
                case V_Raymondo:
                    name = "evil_foreigner_s03_";
                    break;
                case V_Montalban:
                    name = "uber_villain_";
                    g_bDuelUberVillain = true;
                    break;
                }
#ifdef PIRATES_DC
                DcVillainDuelModel(villain, &name);  // the evil foreigner in focus (the 2004 patch missed this one)
#endif
                g_duelIntro = DUEL_INTRO_FOREIGNER;
            } else {
                switch (nation) {
                case 0:
                    name = "evil_foreigner_s04_";
                    break;
                case 1:
                    name = "evil_foreigner_s02_";
                    break;
                case 2:
                    name = "evil_foreigner_s03_";
                    break;
                default:
                    name = "evil_foreigner_s01_";
                    break;
                }
                g_duelIntro = DUEL_INTRO_FOREIGNER;
            }
        } else {
            g_duelSwordModel = nation + DUEL_GUARD_SWORD_MODEL;
            g_duelWeapons[1] = g_swordWeapons[g_duelSwordModel];
            switch (nation) {
            case 1:
                name = "cpt_grd_e_";
                break;
            case 2:
                name = "cpt_grd_f_";
                break;
            case 3:
                name = "cpt_grd_d_";
                break;
            default:
                name = "cpt_grd_s_";
                break;
            }
        }
    } else if (g_duelLocation == DST_GardenFountain) {
        g_duelSwordModel = rand() % 5 + DUEL_GUARD_SWORD_MODEL;
        g_duelWeapons[1] = g_swordWeapons[g_duelSwordModel];
        switch (nation) {
        case 0:
            name = "cpt_grd_s_";
            break;
        case 1:
            name = "cpt_grd_e_";
            break;
        case 2:
            name = "cpt_grd_f_";
            break;
        default:
            name = "cpt_grd_d_";
            break;
        }
    } else if (g_duelLocation == DST_GardenPool) {
        g_bDuelOpponentSurrenders = true;
        name = "fencing_instructor";
        if (g_bTalkLikeAPirateDay) {
            g_duelSwordModel = DUEL_INSTRUCTOR_SWORD_MODEL;
        }
        g_duelWeapons[1] = DW_Longsword;
        goto extension;
    } else if (g_duelLocation == DST_Ramparts) {
        g_duelSwordModel = rand() % 5 + DUEL_GUARD_SWORD_MODEL;
        g_duelWeapons[1] = g_swordWeapons[g_duelSwordModel];
        switch (nation) {
        case 0:
            name = "cpt_grd_s_";
            break;
        case 1:
            name = "cpt_grd_e_";
            break;
        case 2:
            name = "cpt_grd_f_";
            break;
        default:
            name = "cpt_grd_d_";
            break;
        }
        if (level >= DUEL_VILLAIN_LEVEL) {
            switch (villain) {
            case V_Mendoza:
                name = "evil_foreigner_s04_";
                break;
            case V_Raymondo:
                name = "evil_foreigner_s03_";
                break;
            case V_Montalban:
                name = "uber_villain_";
                g_bDuelUberVillain = true;
                break;
            }
#ifdef PIRATES_DC
            DcVillainDuelModel(villain, &name);  // the evil foreigner in focus
#endif
            g_duelSwordModel = -1;
            g_duelWeapons[1] = DW_Cutlass;
            g_duelIntro = DUEL_INTRO_RAMPARTS;
        }
    } else if (nation == DUEL_NATION_PIRATE) {
        if (level >= DUEL_VILLAIN_LEVEL && villain != -1) {
            switch (villain) {
            case V_Blackbeard:
                name = "blackbeard_";
                g_bDuelBlackbeard = true;
                break;
            case V_CaptainKidd:
                name = "william_kidd_";
                break;
            case V_JeanLafitte:
                name = "jean_lafitte_";
                break;
            case V_StedeBonnet:
                name = "stede_bonnet_";
                break;
            case V_LOlonnais:
                name = "lolonnais_";
                break;
            case V_RocBrasiliano:
                name = "roc_brasiliano_";
                break;
            case V_BartRoberts:
                name = "bart_roberts_";
                break;
            case V_JackRackham:
                name = "jack_rackham_";
                break;
            default:
                name = "henry_morgan_";
                break;
            }
            g_duelIntro = DUEL_INTRO_PIRATE;
            g_duelLocation = DST_ShipDeck1;
            g_duelWeapons[1] = DW_Cutlass;
        } else {
            g_duelSwordModel = rand() % 5;
            g_duelWeapons[1] = g_swordWeapons[g_duelSwordModel];
            if (pirateCaptain == -1) {
                name = "firstmate_";
            } else {
                int captain = pirateCaptain % DUEL_PIRATE_CAPTAIN_COUNT;
                if (captain < 0) {
                    captain = 0;
                } else if (captain > DUEL_PIRATE_CAPTAIN_COUNT - 1) {
                    captain = DUEL_PIRATE_CAPTAIN_COUNT - 1;
                }
                g_duelOpponentCaptain = captain;
                switch (captain) {
                case 1:
                    name = "blackbeard_";
                    break;
                case 2:
                    name = "william_kidd_";
                    break;
                case 3:
                    name = "stede_bonnet_";
                    break;
                case 4:
                    name = "lolonnais_";
                    break;
                case 5:
                    name = "bart_roberts_";
                    break;
                case 6:
                    name = "jack_rackham_";
                    break;
                case 7:
                    name = "uber_villain_";
                    break;
                default:
                    name = "henry_morgan_";
                    break;
                }
            }
        }
    } else if (level >= DUEL_VILLAIN_LEVEL && villain >= V_Mendoza) {
        switch (villain) {
        case V_Mendoza:
            name = "evil_foreigner_s04_";
            break;
        case V_Raymondo:
            name = "evil_foreigner_s03_";
            break;
        case V_Montalban:
            name = "uber_villain_";
            g_bDuelUberVillain = true;
            break;
        }
#ifdef PIRATES_DC
        DcVillainDuelModel(villain, &name);  // the evil foreigner in focus
#endif
        g_duelSwordModel = -1;
        g_duelIntro = DUEL_INTRO_PIRATE;
        g_bDuelOpponentSurrenders = true;
        if (villain == V_Montalban && victoryScene) {
            g_bDuelOpponentSurrenders = false;
        }
        g_duelWeapons[1] = DW_Cutlass;
    } else if (level >= DUEL_MILITARY_LEVEL) {
        g_duelSwordModel = rand() % 5 + DUEL_GUARD_SWORD_MODEL;
        g_duelWeapons[1] = g_swordWeapons[g_duelSwordModel];
        switch (nation) {
        case 1:
            name.Format("milit_cpt_e0%1d_", (crew & 3) + 1);
            break;
        case 2:
            name.Format("milit_cpt_f0%1d_", (crew & 3) + 1);
            break;
        case 3:
            name.Format("milit_cpt_d0%1d_", (crew & 3) + 1);
            break;
        default:
            name.Format("milit_cpt_s0%1d_", (crew & 3) + 1);
            break;
        }
    } else {
        g_duelSwordModel = rand() % 5 + DUEL_GUARD_SWORD_MODEL;
        g_duelWeapons[1] = g_swordWeapons[g_duelSwordModel];
        switch (nation) {
        case 1:
            name.Format("merch_cap_e%1d_", (crew & 3) + 1);
            break;
        case 2:
            name.Format("merch_cap_f%1d_", (crew & 3) + 1);
            break;
        case 3:
            name.Format("merch_cap_d%1d_", (crew & 3) + 1);
            break;
        default:
            name.Format("merch_cap_s%1d_", (crew & 3) + 1);
            break;
        }
    }

    switch (g_duelLocation) {
    case DST_ShipDeck1:
        name += "deck01";
        if (g_duelIntro == 0) {
            name += "_no_intro";
        }
        break;
    case DST_ShipDeck2:
        name += "deck02";
        if (g_duelIntro == 0) {
            name += "_no_intro";
        }
        break;
    case DST_ShipDeck3:
        name += "deck03";
        if (g_duelIntro == 0) {
            name += "_no_intro";
        }
        break;
    case DST_GardenFountain:
    case DST_GardenPool:
        name += "fountain";
        break;
    case DST_Tavern:
        name += "tavern";
        break;
    case DST_Ramparts:
        name += "ramparts";
        break;
    }
extension:
    if (g_bDuelUberVillain) {
        g_duelWeapons[1] = DW_Rapier;
    }
    name += ".kfm";
    return name;
}

#ifdef PIRATES_PVP
// The stage's manifest name for the duel's skins (Phase 2b task 4): the part after "_duel_" in the player's duel
// manifest, without its extension -- what LoadDuelStage's appearance override takes as its stage. Captured there
// before the override rewrites g_strBuffer, so the peer character's manifest resolves for the same stage; read by
// the opponent skin in Duel(). Career duels never set g_duelOpponentAppearance, so they never read it.
static char s_duelStageName[64];
#endif

void LoadDuelStage(int nation, SceneModelPtr* props, char* winCamera, char* loseCamera)
{
    switch (g_player.specialItems[IT_Armor]) {
    case 0:
        if (g_player.specialItems[IT_FencingShirt]) {
            strcpy(g_strBuffer, "pc_puffyshirt_duel_");
        } else {
            strcpy(g_strBuffer, "pc_duel_");
        }
        break;
    case 1:
        strcpy(g_strBuffer, "pc_leather_duel_");
        break;
    case 2:
        strcpy(g_strBuffer, "pc_armor_duel_");
        break;
    }
    switch (g_duelLocation) {
    case DST_ShipDeck2:
        strcat(g_strBuffer, "deck02.kfm");
        strcpy(winCamera, "pc_win_d2_cam.kfm");
        strcpy(loseCamera, "pc_lose_d2_cam.kfm");
        props[0] = new SceneModel(g_spActorRoot, "pc_win_d2_cutlass.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
        break;
    case DST_ShipDeck3:
        strcat(g_strBuffer, "deck03.kfm");
        strcpy(winCamera, "pc_win_d3_cam.kfm");
        strcpy(loseCamera, "pc_lose_d3_cam.kfm");
        props[2] = new SceneModel(g_spActorRoot, "pc_win_d3.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
        break;
    case DST_GardenFountain:
    case DST_GardenPool:
        strcat(g_strBuffer, "fountain01.kfm");
        strcpy(winCamera, "fountain_cam.kfm");
        strcpy(loseCamera, "fountain_cam.kfm");
        props[0] = new SceneModel(g_spActorRoot, "fountain_sword.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
        props[1] = new SceneModel(g_spActorRoot, "fountain_vase.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
        break;
    case DST_Tavern:
        strcat(g_strBuffer, "tavern01.kfm");
        strcpy(winCamera, "Tavern_camera.kfm");
        strcpy(loseCamera, "Tavern_camera.kfm");
        break;
    case DST_Ramparts:
        if (g_duelOpponentLevel < DUEL_VILLAIN_LEVEL) {
            strcat(g_strBuffer, "ramparts.kfm");
            strcpy(winCamera, "ramparts_camera.kfm");
        } else {
            strcat(g_strBuffer, "ramparts_uber_villain.kfm");
            strcpy(winCamera, "cam_uber_pc_win.kfm");
        }
        strcpy(loseCamera, "ramparts_camera.kfm");
        props[0] = new SceneModel(g_spActorRoot, "ramparts_ladder.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
        props[1] = new SceneModel(g_spActorRoot, "ramparts_torch.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
        break;
    default:
        // The crate is the career top-10 villain's arena, and the packs hold no character manifests for it, so a PvP
        // boarding duel (g_duelNetHost/g_duelNetGuest mark it) always takes the deck01 side and both machines resolve
        // the same manifests. The stage the shared DUELSTART sends still picks deck01/02/03.
        if (nation == DUEL_NATION_PIRATE && g_duelOpponentLevel >= DUEL_VILLAIN_LEVEL
            && !g_duelNetHost && !g_duelNetGuest) {
            strcat(g_strBuffer, "top10_crate.kfm");
            strcpy(winCamera, "top10_cam.kfm");
            strcpy(loseCamera, "pc_lose_cam.kfm");
            props[0] = new SceneModel(g_spActorRoot, "top10_props.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
        } else {
            strcat(g_strBuffer, "deck01.kfm");
            strcpy(winCamera, "pc_win_cam.kfm");
            strcpy(loseCamera, "pc_lose_cam.kfm");
        }
        break;
    }
#ifdef PIRATES_PVP
    // The skins' stage: taken the same way the appearance override below takes it, before that override rewrites
    // g_strBuffer into the character's own manifest.
    strcpy(s_duelStageName, "");
    const char* stageMark = strstr(g_strBuffer, "_duel_");
    if (stageMark != NULL) {
        strcpy(s_duelStageName, stageMark + strlen("_duel_"));
        char* ext = strstr(s_duelStageName, ".kfm");
        if (ext != NULL) {
            *ext = '\0';
        }
    }
#endif
#ifdef PIRATES_DC
    // A chosen appearance fights as that character (docs/features/player_model.md): the character's own duel
    // manifest for the stage where the packs hold one, else the player's duel manifest, its model overridden at
    // load. The armour stops applying: one look per character. The career and retirement replays read g_strBuffer
    // after this, so they fight as the character too.
    if (g_player.appearance != 0) {
        const char* duel = strstr(g_strBuffer, "_duel_");
        if (duel != NULL) {
            char stage[64];
            strcpy(stage, duel + strlen("_duel_"));
            char* dot = strstr(stage, ".kfm");
            if (dot != NULL) {
                *dot = '\0';
            }
            String manifest;
            if (PlayerAppearanceDuelManifest(g_player.appearance, stage, &manifest)) {
                strcpy(g_strBuffer, manifest.m_chars);
            } else {
                strcpy(g_strBuffer, "pc_duel_");
                strcat(g_strBuffer, stage);
                strcat(g_strBuffer, ".kfm");
            }
        }
    }
#endif
}

enum {
    // Round the garden fountain a deck position is a fortieth of a turn (2^32).
    DUEL_FOUNTAIN_STEP_ANGLE = 0x6666666,
    DUEL_ALL_MOVES = 0x0fffffff,    // allowedMoves without g_duelMoveMask
    // Surrendering beyond his edge of the deck, a fighter is off it and the duel is over.
    DUEL_OPPONENT_DECK_EDGE = -6,
    DUEL_PLAYER_DECK_EDGE = 4,
};

// PlayDuelIntro's parts: bit n plays the introduction's animation + n.
enum {
    DUEL_INTRO_PART_YARD_ARM = 0x1,         // the pirate: intro_yard_arm ..
    DUEL_INTRO_PART_ENEMY_WALK = 0x2,
    DUEL_INTRO_PART_ROPE_SWING = 0x4,
    DUEL_INTRO_PART_HIT_GROUND = 0x8,
    DUEL_INTRO_PARTS_BOARDING = 0xf,
    DUEL_INTRO_PARTS_PISTOLS = 0xf0,        // intro_aim_pistol .. intro_draw_sword
    DUEL_INTRO_PART_DRAW_SWORD = 0x80,
    DUEL_INTRO_PARTS_TAVERN = 0x7,          // criminal_intro_C01 .. C03, evil_foreigner_intro_EF01 .. EF03
    DUEL_INTRO_PARTS_RAMPARTS = 0x7ff,      // uber_villain_intro_s1 .. s11
    DUEL_INTRO_PARTS_LOCKET = 0x1ff,        // .. s9
    DUEL_INTRO_PARTS_LOCKET_THROWN = 0x600, // s10, s11
};

// The duel cameras' own sequences (cam_deck_0N.kfm, Tavern_camera.kfm).
enum eDuelCameraAnim {
    DCAM_TavernGroundFloor = 1160,
    DCAM_TavernUpperFloor = 1161,
    DCAM_LowerDeck = 1200,
    DCAM_UpperDeck = 1201,
    DCAM_StairsDown1 = 1205,
    DCAM_StairsDown2 = 1206,
    DCAM_StairsUp1 = 1210,
    DCAM_StairsUp2 = 1211,
    DCAM_StairsUp3 = 1212,
    DCAM_StairsDownB1 = 1215,
    DCAM_StairsDownB2 = 1216,
    DCAM_StairsUpB1 = 1220,
    DCAM_StairsUpB2 = 1221,
};

// What the input read gives in a duel (GetInput "Duel"): the keypad's keys, as KeyMap.ini's [Duel] binds them.
enum {
    DUEL_KEY_ESCAPE = 0x1b,
    DUEL_KEY_PAUSE = 'P',
    DUEL_KEY_KEYPAD = 'h',
    DUEL_KEY_PAUSE_KEY = INPUT_KEY_VIRTUAL + VK_PAUSE,
    DUEL_KEY_SLASH = INPUT_KEY_VIRTUAL + VK_END,        // numpad 1
    DUEL_KEY_DUCK = INPUT_KEY_VIRTUAL + VK_DOWN,        // 2
    DUEL_KEY_DODGE = INPUT_KEY_VIRTUAL + VK_NEXT,       // 3: no move of its own
    DUEL_KEY_THRUST = INPUT_KEY_VIRTUAL + VK_LEFT,      // 4
    DUEL_KEY_PARRY = INPUT_KEY_VIRTUAL + VK_CLEAR,      // 5
    DUEL_KEY_TAUNT = INPUT_KEY_VIRTUAL + VK_RIGHT,      // 6
    DUEL_KEY_CHOP = INPUT_KEY_VIRTUAL + VK_HOME,        // 7
    DUEL_KEY_JUMP = INPUT_KEY_VIRTUAL + VK_UP,          // 8
    DUEL_KEY_SWING = INPUT_KEY_VIRTUAL + VK_PRIOR,      // 9: no move of its own
    // The click regions on the fighters: three bands each, the player's first.
    DUEL_REGION_LOW = 0,
    DUEL_REGION_MIDDLE = 1,
    DUEL_REGION_HIGH = 2,
    DUEL_REGION_BANDS = 3,
};

// Where a fighter's sounds play: at his x, y, on the stage's floor (g_duelRaisedHeight higher while he stands raised).
static NiPoint3 GetDuelFighterSoundPosition(const DuelFighter& fighter)
{
    return NiPoint3((float)fighter.x, (float)fighter.y,
                    (float)(((fighter.flags & DFF_Raised) ? g_duelRaisedHeight : 0) + g_duelWaterLevel));
}

// A model of the stage drawn at the stage's placement (on the third deck g_duelRaisedShiftX aside), timeMs into its own
// animation. Returns the copy drawn.
#ifdef PIRATES_MODERN
static __forceinline SceneModel* DrawDuelStageModel(SceneModel* model, double timeMs)
#else
static __forceinline SceneModel* DrawDuelStageModel(SceneModel* model, int timeMs)
#endif
{
    int offset = g_duelLocation == DST_ShipDeck3 ? -g_duelRaisedShiftX : 0;
    const DuelStagePlacement& place = g_duelStagePlacements[g_duelStagePlacement];
    return DrawModelAt(model, place.x + offset, place.y, place.z + g_duelWaterLevel,
                        ANGLE_DEGREES(place.heading), 0, 0, 0, timeMs, 100);
}

// Poses the duel's camera model (its camera made current by PushSceneCamera) at the animation's time.
static __forceinline void PoseDuelCamera(SceneModel* camera, int x, int roll, int animation, int timeMs)
{
    DrawModelAt(camera, x, 0, g_duelWaterLevel, ANGLE_THREE_QUARTER_TURN, 0, roll, -1, 0, 100);
    camera->SetAnimationTime(animation, timeMs);
    camera->Animate();
    camera->m_bDrawn = false;
}

#ifdef PIRATES_MODERN
// The duel's tick: the original ran a frame every 31 ms or a little more (the wait at the end of the loop), so at 32 Hz,
// and stepped its animations by dt, 2.5 ms units, 12 a tick. The modern build runs a frame at the frame rate and scales.
static const double DUEL_TICK_MS = 31.25;
static const int DUEL_NOMINAL_DT = 12;
// The original's ceiling on dt: below 19 frames a second the duel slows down rather than step further.
static const double DUEL_MAX_TICKS = 20.0 / DUEL_NOMINAL_DT;

int g_duelLeniency = DUEL_LENIENCY_OFF;

static int GetDuelLeniency()
{
    return g_duelLeniency < DUEL_LENIENCY_OFF   ? DUEL_LENIENCY_OFF
           : g_duelLeniency > DUEL_LENIENCY_MAX ? DUEL_LENIENCY_MAX
                                                : g_duelLeniency;
}

// How far into its animation an answer to a lunge must be (lead) once the leniency is taken off it: the player's
// answer to the opponent's lunge needs half the lead on the first level and none on the second.
static int GetDuelAnswerLead(int lead, bool bPlayersAnswer)
{
    if (bPlayersAnswer) {
        switch (GetDuelLeniency()) {
        case DUEL_LENIENCY_RELAXED:
            return lead / 2;
        case DUEL_LENIENCY_VERY_RELAXED:
            return 0;
        }
    }
    return lead;
}

// Remarks (/R1:Duel): each move as it starts and each moment of contact, with the other fighter's animation time.
static const char* s_duelRemarksGroup = "Duel";
static const char* s_duelRemarksGroupId = RegisterRemarkGroup(s_duelRemarksGroup);

static bool OutputDuelRemarksF(int level, const char* format, ...)
{
    if (!g_bOutputRemarks || (level != RL_Always && g_remarkLevels == 0)) {
        return false;
    }
    va_list args;
    va_start(args, format);
    return OutputRemarksVF(s_duelRemarksGroup, level, format, args);
}

// cameraTime += (target - cameraTime) / 7, the original's step a tick, over a frame of `ticks` ticks; the fraction of
// the time is kept in *carry so that short frames still move it.
static void EaseDuelCameraTime(int* time, double* carry, int target, double ticks)
{
    double exact = *time + *carry;
    exact += (target - exact) * EaseOverFrame(1.0 / 7.0, ticks);
    *time = (int)floor(exact);
    *carry = exact - *time;
}
#endif

DuelOutcome* Duel(int stage, DuelOutcome* pOutcome, int playerCrew, int playerLevel, int opponentCrew,
                  int opponentLevel, int nation, eVillain villain, int pirateCaptain, SceneModel* tavernInterface,
                  DuelOptions* options)
{
#ifdef PIRATES_MODERN
    // Iron-man (game/Challenge.h): a window close during the duel is the original's. The replay of a loaded fight
    // takes a decided duel's result, and loses one a close cut short with all of the player's men.
    IronManScene ironManScene;
    CheatDuelScope cheatDuel;
    {
        int result;
        int crew;
        int replay = ironManScene.Replay(&result, &crew);
        if (replay != IRP_Play) {
            if (replay == IRP_Lost) {
                result = DO_Lost;
                crew = playerCrew == -1 ? -1 : 0;
                ironManScene.Result(result, crew, false);
            }
            if (result == DO_Won) {
                g_hintFlags |= 2;
            } else if (!(g_gameFlags & GF_Practice)) {
                g_gameFlags |= GF_LostDuel;
            }
            pOutcome->wonLost = (eDuelOutcome)result;
            pOutcome->playerCrew = crew;
            pOutcome->enemyCrew = opponentCrew;
            return pOutcome;
        }
        ironManScene.Started();
    }
#endif
    WaitCursor waitCursor;
    Reflection waterReflection;
    int savedObjectDetail = g_objectDetail;
    char savedText[64];
    strcpy(savedText, g_strBuffer);
    int timeOfDay = g_timeOfDay;
    NiColor savedBackground = g_backgroundColor;
    if (stage == DST_Tavern) {
        SetBackgroundColor(g_tavernBackgroundColor);
    }
    PushScreenState(g_screenId | DUEL_SCREEN_ID);
    bool playerTookStairs = false;
    bool opponentTookStairs = false;
    g_duelLocation = stage;
    g_duelOpponentNation = nation;
    g_duelWeapons[1] = DW_Longsword;
    g_duelWeapons[0] = DW_Longsword;
    g_duelWeapons[1] = rand() % 3;
    int light = DL_Noon;
    g_duelStageEvents = 0;
    UnloadLandscapeForDuel();
    if (g_duelLocation <= DST_ShipDeck3) {
        light = SetDuelTimeOfDay(timeOfDay, true);
        if (light == DL_Sunset) {
            g_pSkyDome->SetModel("skydome_lateday.nif", 0.65f);
        } else if (light == DL_Night) {
            g_pSkyDome->SetModel("skydome_night.nif", 0.65f);
        }
    }
    memset(g_duelAnimResults, 0, sizeof(g_duelAnimResults));
    g_duelCameraSpinDegrees = -1;
    g_duelOpponentLevel = opponentLevel;
    int level = opponentLevel + g_difficulty;
    if (g_duelLocation == DST_Tavern && opponentLevel == 2 && nation != -1) {
        int rank = (g_player.promotions[nation] - 1) / 2;
        if (rank < 0) {
            rank = 0;
        } else if (rank > 2) {
            rank = 2;
        }
        level += rank;
    }
    if (level != 0 && g_playerSkill == PS_Fencing) {
        level--;
    }
    g_duelIntro = 0;
    if (g_duelLocation != DST_GardenFountain && g_duelLocation != DST_GardenPool) {
        g_duelIntro = g_player.specialItems[IT_Pistols] ? DUEL_INTRO_PISTOL : 0;
    }
    NiPoint3 savedLight = SwapLightDirection(NiPoint3(0.0f, 2125.174f, -1764.164f));
    bool waterWasHidden = false;
    if (!g_pWater->m_bShown) {
        waterWasHidden = true;
        g_pWater->Show();
    }
    g_pWater->SetShipBattle(true);
    int savedWaterHeight = (int)g_pWater->m_height;
    float savedWaterTexScale = GetWaterTexScale();
    g_pWater->SetDetail(g_bIsSlowMachine ? 0 : 1);
    g_pWater->SetHeight(g_duelWaterLevel - 150);
    float waterTexScale = 2.5f;
    NiD3DShaderFactory::UpdateGlobalShaderConstant("fWaterTexScale", sizeof(waterTexScale), &waterTexScale);

    SceneModelPtr fighters[3];
    SceneModelPtr duelProps[2];
    SceneModelPtr props[3];
    SceneModelPtr unusedModel1;
    SceneModelPtr explosion;
    SceneModelPtr unusedModel2;
    SceneModelPtr crewExtra;
    SceneModelPtr groundProps[3];
    SceneModelPtr crew[3];
    SceneModelPtr enemyCrew[3];
    SceneModelPtr blackbeardFire;
    SceneModelPtr blackbeardSmoke;
    SceneModelPtr stageModel;
    SceneModelPtr railing;
    SceneModelPtr swordHit;
    // The crew counters: [0..9] the player's, [10..19] the opponent's, one model per digit.
    SceneModelPtr crewCounts[20];
    SceneModelPtr dizzy;
    SceneModelPtr smoke;
    SceneModelPtr stageEffects[DUEL_STAGE_EFFECT_COUNT];
    SceneModelPtr energyBar;
    g_pSkyDome->m_pEntity->SetPosition(0.0f, 0.0f, (float)-g_duelWaterLevel);
    g_pSkyDome->m_pEntity->Update(0.0f);

    String opponentModel;
    g_duelSwordModel = -1;
    opponentModel = GetDuelOpponentModel(nation, opponentCrew, g_duelOpponentLevel, villain, pirateCaptain,
                                         options != NULL ? options->bVictoryScene : false);
    StartDuelSounds(g_duelIntro, g_duelLocation, nation, g_bDuelUberVillain);
    char winCamera[128];
    char loseCamera[128];
    LoadDuelStage(nation, props, winCamera, loseCamera);
#ifdef PIRATES_PVP
    // The skins (Phase 2b task 4, docs/features/multiplayer.md): fighter 1 is the peer's character when the session
    // chose one and the packs hold its manifest for this stage -- then both machines simulate and draw it from the
    // same .kfm, which is what removes the anim-set mismatch the guest's validation catches against. LoadDuelStage
    // captured the stage above, before its appearance override rewrites g_strBuffer. GetDuelOpponentModel ran for
    // its side effects (the uber-villain flags LoadDuelStage reads, the weapon, the surrender); with no peer
    // character, or no manifest for the stage, the nation's default stands, as before.
    if (g_duelOpponentAppearance > 0) {
        String skin;
        if (PlayerAppearanceDuelManifest(g_duelOpponentAppearance, s_duelStageName, &skin)) {
            opponentModel = skin;
        }
    }
#endif
    fighters[1] = new SceneModel(g_spCutsceneRoot, opponentModel.m_chars, 0, 0, 0, 0, -1, 0, 0, 0, 0);
    fighters[0] = LoadCharacterModel(g_spCutsceneRoot, g_strBuffer, 0, 0, 0, 0, -1, 1, 0, 0, 0, 0);
    crewCounts[0] = new SceneModel(g_spInterfaceRoot, "Crewcount_01.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
    crewCounts[1] = new SceneModel(g_spInterfaceRoot, "Crewcount_02.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
    crewCounts[2] = new SceneModel(g_spInterfaceRoot, "Crewcount_03.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
    crewCounts[3] = new SceneModel(g_spInterfaceRoot, "Crewcount_04.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
    crewCounts[4] = new SceneModel(g_spInterfaceRoot, "Crewcount_05.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
    crewCounts[5] = new SceneModel(g_spInterfaceRoot, "Crewcount_06.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
    crewCounts[6] = new SceneModel(g_spInterfaceRoot, "Crewcount_07.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
    crewCounts[7] = new SceneModel(g_spInterfaceRoot, "Crewcount_08.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
    crewCounts[8] = new SceneModel(g_spInterfaceRoot, "Crewcount_09.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
    crewCounts[9] = new SceneModel(g_spInterfaceRoot, "Crewcount_10.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
    crewCounts[10] = crewCounts[0]->Clone(0);
    crewCounts[11] = crewCounts[1]->Clone(0);
    crewCounts[12] = crewCounts[2]->Clone(0);
    crewCounts[13] = crewCounts[3]->Clone(0);
    crewCounts[14] = crewCounts[4]->Clone(0);
    crewCounts[15] = crewCounts[5]->Clone(0);
    crewCounts[16] = crewCounts[6]->Clone(0);
    crewCounts[17] = crewCounts[7]->Clone(0);
    crewCounts[18] = crewCounts[8]->Clone(0);
    crewCounts[19] = crewCounts[9]->Clone(0);
    SceneModelPtr loseCameraModel = new SceneModel(g_spSetRoot, loseCamera, 0, 0, 0, 0, -1, 0, 0, 0, 0);
    SceneModelPtr winCameraModel = new SceneModel(g_spSetRoot, winCamera, 0, 0, 0, 0, -1, 0, 0, 0, 0);
    SceneModelPtr cameraModel;
    SceneModelPtr player = fighters[0];
    SceneModelPtr opponent = fighters[1];
    switch (g_duelLocation) {
    case DST_ShipDeck1:
        cameraModel = new SceneModel(g_spSetRoot, "cam_deck_01.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
        break;
    case DST_ShipDeck2:
        cameraModel = new SceneModel(g_spSetRoot, "cam_deck_02.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
        break;
    case DST_ShipDeck3:
        cameraModel = new SceneModel(g_spSetRoot, "cam_deck_03.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
        break;
    case DST_GardenPool:
        cameraModel = new SceneModel(g_spSetRoot, "cam_dueling_garden_v2.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
        break;
    case DST_Tavern:
        cameraModel = new SceneModel(g_spSetRoot, "Tavern_camera.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
        break;
    }
    g_duelRaisedShiftX = 250;
    g_duelRaisedHeight = 0x55;
    g_duelStairsRetreatPos = -3;
    g_duelStagePlacement = 0;
    if (g_duelLocation >= DST_ShipDeck1 && g_duelLocation <= DST_ShipDeck3) {
        switch (light) {
        case DL_Noon:
            smoke = new SceneModel(g_spSetRoot, "fx_drifting_smoke_noon.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            break;
        case DL_Sunset:
            smoke = new SceneModel(g_spSetRoot, "fx_drifting_smoke_sunset.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            break;
        case DL_Night:
            smoke = new SceneModel(g_spSetRoot, "fx_drifting_smoke_night.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            break;
        }
    }
    switch (g_duelLocation) {
    case DST_ShipDeck1:
        switch (light) {
        case DL_Noon:
            stageModel = new SceneModel(g_spSetRoot, "Ship_Deck_01.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            break;
        case DL_Sunset:
            stageModel = new SceneModel(g_spSetRoot, "Ship_Deck_01s.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            break;
        case DL_Night:
            stageModel = new SceneModel(g_spSetRoot, "Ship_Deck_01n.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            break;
        }
        stageModel->SetLightSet(1);
        break;
    case DST_ShipDeck2:
        switch (light) {
        case DL_Noon:
            stageModel = new SceneModel(g_spSetRoot, "Ship_Deck_02.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            break;
        case DL_Sunset:
            stageModel = new SceneModel(g_spSetRoot, "Ship_Deck_02s.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            break;
        case DL_Night:
            stageModel = new SceneModel(g_spSetRoot, "Ship_Deck_02n.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            break;
        }
        g_duelStairsRetreatPos = DUEL_NO_STAIRS;
        stageModel->SetLightSet(1);
        break;
    case DST_ShipDeck3:
        switch (light) {
        case DL_Noon:
            stageModel = new SceneModel(g_spSetRoot, "Ship_Deck_03.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            break;
        case DL_Sunset:
            stageModel = new SceneModel(g_spSetRoot, "Ship_Deck_03s.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            break;
        case DL_Night:
            stageModel = new SceneModel(g_spSetRoot, "Ship_Deck_03.n.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            break;
        }
        g_duelRaisedShiftX = -g_duelRaisedShiftX;
        g_duelStairsRetreatPos = -2;
        stageModel->SetLightSet(1);
        break;
    case DST_GardenFountain:
        g_pWater->Hide();
        stageModel = new SceneModel(g_spSetRoot, "dueling_garden_001.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
        g_duelStairsRetreatPos = DUEL_NO_STAIRS;
        break;
    case DST_GardenPool:
        g_pWater->Hide();
        stageModel = new SceneModel(g_spSetRoot, "dueling_garden_002.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
        g_duelWaterLevel = 0;
        g_duelStairsRetreatPos = DUEL_NO_STAIRS;
        break;
    case DST_Tavern:
        g_pWater->Hide();
        switch (g_duelOpponentNation) {
        case 0:
            stageModel = new SceneModel(g_spSetRoot, "tav_s_duel.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            break;
        case 1:
            stageModel = new SceneModel(g_spSetRoot, "tav_e_duel.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            break;
        case 2:
            stageModel = new SceneModel(g_spSetRoot, "tav_f_duel.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            break;
        default:
            stageModel = new SceneModel(g_spSetRoot, "tav_d_duel.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
            break;
        }
        railing = new SceneModel(g_spSetRoot, "tavern_railing.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
        g_spDuelTavernWindow = new SceneModel(g_spCutsceneRoot, "tavern_window.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
        g_spDuelTavernCrew = CreateCrewModel(g_duelOpponentNation, 2, options != NULL ? options->city : 0);
        g_spDuelBrokenGlass =
            new SceneModel(g_spCutsceneRoot, "broken_glass_pieces.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
        g_spRenderer->SetBackgroundColor(g_tavernBackgroundColor);
        g_screenId &= ~SCREEN_DRAW_SKY;
        g_duelRaisedShiftX = 0;
        g_duelStairsRetreatPos = 2;
        g_duelStagePlacement = 1;
        break;
    case DST_Ramparts:
        stageModel = new SceneModel(g_spSetRoot, "ramparts_01.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
        g_pWater->SetHeight(g_duelWaterLevel - 250);
        g_duelStairsRetreatPos = DUEL_NO_STAIRS;
        break;
    }

    g_strBuffer[0] = '\0';
    if (g_duelLocation <= DST_ShipDeck3 && playerCrew > 1) {
        g_textFormatter.SetText("The ships collide with a mighty crash! ");
        g_textFormatter.AppendText("As your crew rushes to attack, "
                                   "the enemy captain approaches with his sword drawn!\n");
    }
    if (g_difficulty != 0) {
        WordWrap(40, 0);
        g_textFormatter.AppendText(
            "Select your weapon...\n Longsword (Versatile)\n Rapier (Quick attack)\n Cutlass (Solid defense)\n");
        if (g_strBuffer[0] != '\0') {
            g_dialogFrameTexture = "TBB_HigherAlpha.dds";
            g_pendingScreenFlash = -1001.0f;
            int weapon = ShowMessageBox(g_hudWidth / 4, g_hudHeight / 5 | 1, "ChooseWeapon.dds", 0,
                                               (unsigned long)-1, NULL, NULL, -1, 0, 1);
            g_dialogFrameTexture = "TBB.dds";
            if (weapon < 0) {
                g_duelWeapons[0] = DW_Longsword;
            } else {
                g_duelWeapons[0] = weapon > DW_Cutlass ? DW_Cutlass : weapon;
            }
#ifdef PIRATES_PVP
            // The duel does not start until both sides have picked (decided 2026-12-28). The guest's pick goes to
            // the authority now -- the host runs fighter 1 with the weapon the guest actually drew; without it the
            // guest fought with the setup's default whatever the screen said. The host waits for the guest's pick
            // before the fight starts: the guest's fight is state-driven, so it sits in the scene until the host
            // streams, and the two begin together on the host's signal. The held box re-shows if answered before
            // the pick lands (the flee head start's pattern) -- RenderFrame pumps the session, so the poll sees the
            // pick while the box is up. The peer gone ends the wait without an outcome: the duel loop's gone-away
            // check takes it from there, as it does mid-duel; quitting ends it too, by the loop's quit check. The
            // Apprentice has no screen on either side (the guest runs the host's difficulty), so neither sends nor
            // waits, and the fight keeps its defaulted weapons.
            if (g_duelNetGuest) {
                Net_SendDuelWpn(g_duelWeapons[0]);
                // The guest's fight is state-driven -- it renders the host's DUELSTATE and runs no sim of its own
                // (the duel-sync contract, NetSession.cpp). But the loop below would still run the guest's local
                // fighter sim the moment this screen closes: when the guest picked first, the host is still on its
                // pick screen, and the guest's fighter would answer input on this side while the host had not picked
                // -- the duel "starting" without the host, the report of 2026-12-31. So the guest waits here for the
                // host's first DUELSTATE, in the same waiting box the host uses below: both sides, once picked, wait
                // on the same screen until the steel, and the two enter the duel together on the host's signal. The
                // box pumps the session (RenderFrame -> Net_SessionTick), so the state lands while it is up; the
                // finite timeout returns it now and then so the poll sees the first state and the duel starts on its
                // own. A poll does not consume (Net_GetDuelState), so the loop below still reads the state the wait
                // saw. Peer gone ends the wait without an outcome, as the host's does; quitting ends it too.
                NetDuelFighterState waitFs[DUEL_FIGHTER_COUNT];
                int waitTick = 0;
                int haveState = Net_GetDuelState(waitFs, &waitTick);
                if (!haveState) {
                    for (;;) {
                        g_textFormatter.SetText("Waiting for your opponent to choose a weapon...\n");
                        WordWrap(40, 0);
                        ShowMessageBox(g_hudWidth / 4, g_hudHeight / 2, "snap", 0, 250, NULL, NULL, -1, 0, 0);
                        haveState = Net_GetDuelState(waitFs, &waitTick);
                        if (g_bQuitting || haveState) {
                            break;
                        }
                        NetView waitView;
                        Net_GetView(&waitView);
                        if (!waitView.peerPresent) {
                            break;
                        }
                    }
                }
            }
            if (g_duelNetHost) {
                int peerWeapon = -1;
                if (!Net_GetPeerDuelWpn(&peerWeapon)) {
                    for (;;) {
                        g_textFormatter.SetText("Waiting for your opponent to choose a weapon...\n");
                        WordWrap(40, 0);
                        // The box's own loop pumps the session (each frame it calls RenderFrame, which runs
                        // Net_SessionTick), so the guest's DUELWPN lands while the box is up. A finite timeout
                        // returns the box now and then so the poll below sees the pick and the duel starts on its
                        // own -- with NO_TIMEOUT the box stays up until the player answers it and the wait never
                        // ends by itself. The re-shows draw the same held box (the flee head start's pattern).
                        ShowMessageBox(g_hudWidth / 4, g_hudHeight / 2, "snap", 0, 250, NULL, NULL, -1, 0, 0);
                        if (g_bQuitting || Net_GetPeerDuelWpn(&peerWeapon)) {
                            break;
                        }
                        NetView waitView;
                        Net_GetView(&waitView);
                        if (!waitView.peerPresent) {
                            break;
                        }
                    }
                }
                if (peerWeapon >= 0) {
                    // The guest's fighter fights with what the guest drew: the host's sim runs it with the weapon
                    // (the lunge and parry timing), and the HUD names it. The clamp is the screen's.
                    g_duelWeapons[1] = peerWeapon > DW_Cutlass ? DW_Cutlass : peerWeapon;
                }
            }
#endif
        }
    } else {
        g_duelWeapons[0] = DW_Longsword;
    }

    // The texture variants CreateCrewmanModel gave each crewman: [i][0] the player's crew[i], [i][1] enemyCrew[i],
    // [i][2] crewExtra (row 0 only).
    int crew2aVariants[3][3];
    int crew6aVariants[3][3];
    int crew6bVariants[3][3];
    if (playerCrew != -1) {
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 3; j++) {
                crew6bVariants[i][j] = 0;
                crew2aVariants[i][j] = 0;
                crew6aVariants[i][j] = 0;
            }
        }
        if (savedObjectDetail != 0) {
            crew[0] = CreateCrewmanModel(0, 0, (unsigned int)-1, &crew2aVariants[0][0], &crew6aVariants[0][0],
                                   &crew6bVariants[0][0], -1, g_spActorRoot);
            crew[1] = CreateCrewmanModel(0, 0, (unsigned int)-1, &crew2aVariants[1][0], &crew6aVariants[1][0],
                                   &crew6bVariants[1][0], -1, g_spActorRoot);
            crew[2] = CreateCrewmanModel(0, 0, (unsigned int)-1, &crew2aVariants[2][0], &crew6aVariants[2][0],
                                   &crew6bVariants[2][0], -1, g_spActorRoot);
            enemyCrew[0] = CreateCrewmanModel(0, 1, (unsigned int)-1, &crew2aVariants[0][1], &crew6aVariants[0][1],
                                        &crew6bVariants[0][1], g_duelOpponentNation, g_spActorRoot);
            enemyCrew[1] = CreateCrewmanModel(0, 1, (unsigned int)-1, &crew2aVariants[1][1], &crew6aVariants[1][1],
                                        &crew6bVariants[1][1], g_duelOpponentNation, g_spActorRoot);
            enemyCrew[2] = CreateCrewmanModel(0, 1, (unsigned int)-1, &crew2aVariants[2][1], &crew6aVariants[2][1],
                                        &crew6bVariants[2][1], g_duelOpponentNation, g_spActorRoot);
            // crew[1]'s "crew_6b" slot is harmless: a player-side crewman (index 0) never writes that variant.
            crewExtra = CreateCrewmanModel(0, 0, (unsigned int)-1, &crew2aVariants[0][2], &crew6aVariants[0][2],
                                     &crew6bVariants[1][0], -1, g_spActorRoot);
        }
    }
    energyBar = new SceneModel(g_spInterfaceRoot, "energyBar.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
    swordHit = new SceneModel(g_spActorRoot, "fx_sword_hit_thrust.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
    dizzy = new SceneModel(g_spActorRoot, "dizzy_fx_only.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
    for (int i = 0; i < DUEL_STAGE_EFFECT_COUNT; i++) {
        if (g_duelStageEffects[g_duelLocation][i].path != NULL) {
            stageEffects[i] = new SceneModel(g_spActorRoot, g_duelStageEffects[g_duelLocation][i].path, 0, 0, 0, 0,
                                             -1, 0, 0, 0, 0);
            stageEffects[i]->m_duration = -1.0f;
        } else {
            stageEffects[i] = NULL;
        }
    }
    duelProps[0] = new SceneModel(g_spActorRoot, "duel_props.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
    duelProps[1] = new SceneModel(g_spActorRoot, "duel_props.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0);
    groundProps[1] = new SceneModel(g_spActorRoot, "bucket_ground.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
    groundProps[2] = new SceneModel(g_spActorRoot, "gaff_ground.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
    explosion = new SceneModel(g_spActorRoot, "fx_explosion_on_deck.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
    explosion->GetRoot();

    if (g_duelOpponentCaptain != -1) {
        String variant;
        String texture;
        switch (g_duelOpponentCaptain) {
        case 1:
            variant = "blackbeard_var.dds";
            texture = "blackbeard_512.dds";
            break;
        case 2:
            variant = "kidd_var.dds";
            texture = "Kidd_512.dds";
            break;
        case 3:
            variant = "bonnet_var.dds";
            texture = "Bonnet_512.dds";
            break;
        case 4:
            variant = "lollonais_var.dds";
            texture = "lolonnais_512.dds";
            break;
        case 5:
            variant = "roberts_var.dds";
            texture = "Roberts.dds";
            break;
        case 6:
            variant = "rackam_var.dds";
            texture = "rackam.dds";
            break;
        case 7:
            variant = "uber_villian_var.dds";
            texture = "uber_villian.dds";
            break;
        default:
            variant = "morgan_var.dds";
            texture = "Henry_Morgan512.dds";
            break;
        }
        ReplaceTexture(fighters[1]->GetRoot(), 0, texture.m_chars, variant.m_chars);
    }
    if (g_bDuelBlackbeard) {
        blackbeardFire =
            new SceneModel(g_spActorRoot, "fx_blackbeard_fire.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
        blackbeardFire->SetLocalParticles();
        blackbeardSmoke =
            new SceneModel(g_spActorRoot, "fx_blackbeard_smoke.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
        AttachEffectToDummies(fighters[1], "fx_blackbeard_fire", blackbeardFire, 100, -1);
        AttachEffectToDummies(fighters[1], "fx_blackbeard_fire", blackbeardSmoke, 100, -1);
    }
    AttachDuelSword(fighters[1]);
    AttachDuelSword(duelProps[1]);
    AttachDuelSword(props[2]);
    if (g_bIsSlowMachine) {
        for (unsigned int i = 0; i < 2; i++) {
            DetachEnvironmentMaps(fighters[i]->GetRoot());
            RemoveTextureMap(fighters[i]->GetRoot(), 3);
            StripEnvironmentMaps(fighters[i]->GetRoot());
            fighters[i]->GetRoot()->Update(0.0f, true);
            fighters[i]->GetRoot()->UpdateEffects();
        }
    }
    if (playerCrew != -1 && savedObjectDetail != 0) {
        for (int i = 0; i < 3; i++) {
            AttachNifAtNode(crew[i], "bolt_on_right_hand", "crew_cutlass.nif", 1);
            AttachNifAtNode(enemyCrew[i], "bolt_on_right_hand", "crew_cutlass.nif", 1);
            if (g_bIsSlowMachine) {
                DetachEnvironmentMaps(crew[i]->GetRoot());
                RemoveTextureMap(crew[i]->GetRoot(), 3);
                crew[i]->GetRoot()->Update(0.0f, true);
                crew[i]->GetRoot()->UpdateEffects();
                DetachEnvironmentMaps(enemyCrew[i]->GetRoot());
                RemoveTextureMap(enemyCrew[i]->GetRoot(), 3);
                enemyCrew[i]->GetRoot()->Update(0.0f, true);
                enemyCrew[i]->GetRoot()->UpdateEffects();
            }
        }
        AttachNifAtNode(crewExtra, "bolt_on_right_hand", "crew_cutlass.nif", 1);
        for (int i = 0; i < 3; i++) {
            SceneModel* models[3] = {crew[i], enemyCrew[i], crewExtra};
            for (int j = 0; j < 3; j++) {
                if (crew2aVariants[i][j] != 0) {
                    ReplaceTexture(models[j]->GetRoot(), 0, "crew_2a.dds",
                                 crew2aVariants[i][j] == 1 ? "crew_2a_var1.dds" : "crew_2a_var2.dds");
                } else if (crew6aVariants[i][j] != 0) {
                    ReplaceTexture(models[j]->GetRoot(), 0, "crew_6a.dds", "crew_6a_var1.dds");
                } else if (crew6bVariants[i][j] != 0) {
                    ReplaceTexture(models[j]->GetRoot(), 0, "crew_6b.dds", "crew_6b_var1.dds");
                }
            }
        }
    }

    g_duelStairsAdvancePos = g_duelStairsRetreatPos;
    if (g_duelLocation == DST_Tavern) {
        if (tavernInterface == NULL) {
            tavernInterface = LoadTavernInterface(g_duelOpponentNation);
        }
        tavernInterface->SetLightSet(99);
        g_duelStairsAdvancePos = -2;
        stageModel->SetLightSet(6);
    }
    String oldTexture;
    String newTexture;
    if (g_duelOpponentNation != 3) {
        for (int i = 1; i <= 10; i++) {
            oldTexture.Format("Crewcount_%02d.dds", i);
            newTexture.Format("Crewcount_%c_%02d.dds", DcNationLetter("sefdp", g_duelOpponentNation), i);
            ReplaceTexture(crewCounts[10 + i - 1]->GetRoot(), 0, oldTexture.m_chars, newTexture.m_chars);
        }
    }
    for (int i = 1; i <= 10; i++) {
        oldTexture.Format("Crewcount_%02d.dds", i);
        newTexture.Format("Crewcount_p_%02d.dds", i);
        ReplaceTexture(crewCounts[i - 1]->GetRoot(), 0, oldTexture.m_chars, newTexture.m_chars);
    }
    PushWorldLightsOff();
    g_bUpdateEffects = 1;
    explosion->GetRoot();
    AttachStageLights(stageModel);
    if (g_duelLocation >= DST_GardenFountain && g_duelLocation <= DST_GardenPool) {
        const DuelStagePlacement& place = g_duelStagePlacements[g_duelStagePlacement];
        PlayDuelFountainSound(stageModel, place.heading, place.x, place.y, place.z);
    }
    for (int i = 0; i < DUEL_STAGE_EFFECT_COUNT; i++) {
        SceneModel* effect = stageEffects[i];
        if (effect != NULL) {
            if (g_duelStageEffects[g_duelLocation][i].anim != -1) {
                AttachEffectToDummies(stageModel, g_duelStageEffects[g_duelLocation][i].dummy, effect, 100,
                             g_duelStageEffects[g_duelLocation][i].anim);
                if (g_bTavernInterfaceLoaded) {
                    AttachEffectToDummies(tavernInterface, g_duelStageEffects[g_duelLocation][i].dummy, stageEffects[i],
                                          100, g_duelStageEffects[g_duelLocation][i].anim);
                }
            } else {
                AttachEffectToDummies(stageModel, g_duelStageEffects[g_duelLocation][i].dummy, effect, 100, -1);
                if (g_bTavernInterfaceLoaded) {
                    AttachEffectToDummies(tavernInterface, g_duelStageEffects[g_duelLocation][i].dummy, stageEffects[i],
                                          100, -1);
                }
            }
        }
    }
    if (g_duelLocation == DST_ShipDeck1 || g_duelLocation == DST_ShipDeck2 || g_duelLocation == DST_ShipDeck3) {
        const DuelStagePlacement& place = g_duelStagePlacements[g_duelStagePlacement];
        StartDuelFireSounds(stageModel, place.heading, place.x, place.y, place.z);
    } else if (g_duelLocation == DST_Tavern) {
        SetDummyEffectsState(stageModel, "fx_lantern", stageEffects[0], 0);
        if (g_bTavernInterfaceLoaded) {
            SetDummyEffectsState(tavernInterface, "fx_lantern", stageEffects[0], 0);
        }
    }
    if (g_duelLocation == DST_Tavern) {
        NiPoint3 floor;
        floor = GetNodePosition(stageModel, "cl_floor01");
        floor.z += g_duelWaterLevel;
        for (int i = 0; i < 2; i++) {
            fighters[i]->m_shadowPoint = floor;
        }
        stageModel->SetLitNode(railing->GetRoot());
    }

    if (g_duelIntro == 0) {
        PlayDuelPhaseMusic(0, 1, -1, -1);
        StartPreparedMusic();
    }
    g_crewSwordSet = g_duelWeapons[0];
    g_crewSwordIndex = g_player.specialItems[IT_Swords];
    AttachCrewSwords(fighters[0]);
    AttachCrewSwords(duelProps[0]);
    AttachCrewSwords(props[0]);
    AttachCrewSwords(props[1]);
    if (g_duelIntro != 0) {
        if (g_duelIntro == DUEL_INTRO_PIRATE || g_duelIntro == DUEL_INTRO_PISTOL) {
            SceneModelPtr introCamera;
            if (g_duelLocation == DST_Tavern) {
                introCamera =
                    new SceneModel(g_spSetRoot, "intro_cam_tavern.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            } else if (g_duelLocation == DST_ShipDeck3) {
                introCamera =
                    new SceneModel(g_spSetRoot, "intro_cam_deck03.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            } else {
                introCamera = new SceneModel(g_spSetRoot, "intro_cam.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            }
            SceneModelPtr rope = new SceneModel(g_spCutsceneRoot, "rope_swing.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            SceneModelPtr ship;
            switch (light) {
            case DL_Noon:
                ship = new SceneModel(g_spSetRoot, "ship_intro.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
                break;
            case DL_Sunset:
                ship = new SceneModel(g_spSetRoot, "ship_intro_s.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
                break;
            case DL_Night:
                ship = new SceneModel(g_spSetRoot, "ship_intro_n.nif", 0, 0, 0, 0, -1, 0, 0, 0, 0);
                break;
            }
            bool played = true;
            if (g_duelIntro == DUEL_INTRO_PIRATE) {
                // The opponent swings over from his ship on the rope: the fighters and the rope are lit by the
                // ship's lights until he lands.
                stageModel->ClearLitNode(fighters[0]->GetRoot());
                ship->SetLitNode(fighters[0]->GetRoot());
                stageModel->ClearLitNode(rope->GetRoot());
                ship->SetLitNode(rope->GetRoot());
                g_bUpdateEffects = 1;
                PreloadDuelIntro(DUEL_INTRO_PIRATE, DUEL_INTRO_PARTS_BOARDING, introCamera, fighters);
                if (g_player.specialItems[IT_Pistols]) {
                    PreloadDuelIntro(DUEL_INTRO_PIRATE, DUEL_INTRO_PARTS_PISTOLS, introCamera, fighters);
                } else {
                    PreloadDuelIntro(DUEL_INTRO_PIRATE, DUEL_INTRO_PART_DRAW_SWORD, introCamera, fighters);
                }
                WaitForBackgroundLoads();
                SetDuelShadowPoints(1, fighters, ship, crew, enemyCrew);
                ship->SetLightSet(1);
                played = PlayDuelIntro(DUEL_INTRO_PIRATE, DUEL_INTRO_PART_YARD_ARM, introCamera, ship, rope, fighters,
                                       g_duelIntro, options != NULL ? options->text0.m_chars : String().m_chars);
                if (played) {
                    SetDuelShadowPoints(1, fighters, stageModel, crew, enemyCrew);
                    ship->SetLightSet(2);
                    played = PlayDuelIntro(DUEL_INTRO_PIRATE, DUEL_INTRO_PART_ENEMY_WALK, introCamera, stageModel, NULL,
                                           fighters, -1, options != NULL ? options->text0.m_chars : String().m_chars);
                    if (played) {
                        SetDuelShadowPoints(1, fighters, ship, crew, enemyCrew);
                        ship->SetLightSet(1);
                        played = PlayDuelIntro(DUEL_INTRO_PIRATE, DUEL_INTRO_PART_ROPE_SWING, introCamera, ship, rope,
                                               fighters, -1,
                                               options != NULL ? options->text0.m_chars : String().m_chars);
                    }
                }
                SetDuelShadowPoints(1, fighters, stageModel, crew, enemyCrew);
                ship->SetLightSet(2);
                ship->ClearLitNode(fighters[0]->GetRoot());
                stageModel->SetLitNode(fighters[0]->GetRoot());
                ship->ClearLitNode(rope->GetRoot());
                stageModel->SetLitNode(rope->GetRoot());
                if (played) {
                    played = PlayDuelIntro(DUEL_INTRO_PIRATE, DUEL_INTRO_PART_HIT_GROUND, introCamera, stageModel, NULL,
                                           fighters, -1, options != NULL ? options->text0.m_chars : String().m_chars);
                }
            }
            if (played) {
                if (g_player.specialItems[IT_Pistols]) {
                    PreloadDuelIntro(DUEL_INTRO_PIRATE, DUEL_INTRO_PARTS_PISTOLS, introCamera, fighters);
                    WaitForBackgroundLoads();
                    PlayDuelIntro(DUEL_INTRO_PIRATE, DUEL_INTRO_PARTS_PISTOLS, introCamera, stageModel, NULL, fighters,
                                  g_duelIntro == DUEL_INTRO_PIRATE ? -1 : g_duelIntro,
                                  options != NULL ? options->text0.m_chars : String().m_chars);
                } else {
                    PreloadDuelIntro(DUEL_INTRO_PIRATE, DUEL_INTRO_PART_DRAW_SWORD, introCamera, fighters);
                    WaitForBackgroundLoads();
                    PlayDuelIntro(DUEL_INTRO_PIRATE, DUEL_INTRO_PART_DRAW_SWORD, introCamera, stageModel, NULL,
                                  fighters, -1, options != NULL ? options->text0.m_chars : String().m_chars);
                }
            }
        }
        if (g_duelIntro == DUEL_INTRO_CRIMINAL) {
            SceneModelPtr introCamera =
                new SceneModel(g_spSetRoot, "Tavern_camera.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            PreloadDuelIntro(DUEL_INTRO_CRIMINAL, DUEL_INTRO_PARTS_TAVERN, introCamera, fighters);
            WaitForBackgroundLoads();
            PlayDuelIntro(DUEL_INTRO_CRIMINAL, DUEL_INTRO_PARTS_TAVERN, introCamera, stageModel, tavernInterface,
                          fighters, g_duelIntro, options != NULL ? options->text0.m_chars : String().m_chars);
        }
        if (g_duelIntro == DUEL_INTRO_FOREIGNER) {
            SceneModelPtr introCamera =
                new SceneModel(g_spSetRoot, "Tavern_camera.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            PreloadDuelIntro(DUEL_INTRO_FOREIGNER, DUEL_INTRO_PARTS_TAVERN, introCamera, fighters);
            WaitForBackgroundLoads();
            PlayDuelIntro(DUEL_INTRO_FOREIGNER, DUEL_INTRO_PARTS_TAVERN, introCamera, stageModel, tavernInterface,
                          fighters, g_duelIntro, options != NULL ? options->text0.m_chars : String().m_chars);
        }
        if (g_duelIntro == DUEL_INTRO_RAMPARTS) {
            SceneModelPtr introCamera =
                new SceneModel(g_spSetRoot, "cam_uber_intro.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            SceneModelPtr locket =
                new SceneModel(g_spCutsceneRoot, "locket_uber_intro.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            SceneModelPtr thrownLocket =
                new SceneModel(g_spCutsceneRoot, "locket_thrown.kfm", 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
            PreloadDuelIntro(DUEL_INTRO_RAMPARTS, DUEL_INTRO_PARTS_RAMPARTS, introCamera, fighters);
            WaitForBackgroundLoads();
            if (PlayDuelIntro(DUEL_INTRO_RAMPARTS, DUEL_INTRO_PARTS_LOCKET, introCamera, stageModel, locket, fighters,
                              g_duelIntro, options != NULL ? options->text0.m_chars : String().m_chars)) {
                PlayDuelIntro(DUEL_INTRO_RAMPARTS, DUEL_INTRO_PARTS_LOCKET_THROWN, introCamera, stageModel,
                              thrownLocket, fighters, -1, options != NULL ? options->text0.m_chars : String().m_chars);
            }
        }
    }

    g_bUpdateEffects = 1;
    SetCameraNearFar(g_spCamera, 0.01f, 58000.0f);
    StartDuelAmbience();
    g_cameraDistance = 100;
    g_cameraOrbitDistance = 100;
    // StepTurnRate's rates for the camera's target x and heading.
#ifdef PIRATES_MODERN
    double cameraXRate = 0.0;
    double cameraHeadingRate = 0.0;
    double cameraXCarry = 0.0;      // the target x's fraction
#else
    int cameraXRate = 0;
    int cameraHeadingRate = 0;
#endif
    g_cameraAimY = 0;
    g_cameraTargetY = 0;
    g_cameraAimX = 0;
    g_cameraTargetX = 0;
    if (g_duelLocation == DST_ShipDeck3) {
        g_cameraAimX = -g_duelRaisedShiftX;
        g_cameraTargetX = -g_duelRaisedShiftX;
    }
    PlaceCamera(g_cameraTargetX + 256, -256, g_duelWaterLevel + 161, -ANGLE_EIGHTH_TURN, ANGLE_DEGREES(16), 0,
                ANGLE_EIGHTH_TURN);
    if (g_duelLocation == DST_GardenPool) {
        InitDuelWaterReflection(stageModel->GetRoot(), &waterReflection);
    }
    // Two cannon balls bursting on the deck: ms into the explosion, -1 for none.
    int explosionTimes[2];
    explosionTimes[1] = -1;
    explosionTimes[0] = -1;
    int explosionX[2];
    int explosionY[2];
    // The deck's 16 positions (1..15 used): 1 or 2 where something stands that the fighters run into; none on the
    // garden and tavern stages.
    int deckObstacles[17];
    memset(deckObstacles, 0, sizeof(deckObstacles));
    for (int i = 0; i < 4; i++) {
        deckObstacles[1 + rand() % 15] = (i & 1) ? 1 : 2;
    }
    if (g_duelLocation == DST_GardenFountain || g_duelLocation == DST_GardenPool || g_duelLocation == DST_Tavern) {
        memset(deckObstacles, 0, sizeof(deckObstacles));
    }

    memset(g_duelFighters, 0, sizeof(g_duelFighters));
    g_duelFighters[1].queuedMove = -1;
    g_duelFighters[0].queuedMove = -1;
    g_duelFighters[1].queuedAnim = -1;
    g_duelFighters[0].queuedAnim = -1;
    g_duelFighters[1].hitEffect = -1;
    g_duelFighters[0].hitEffect = -1;
    g_duelFighters[0].level = playerLevel;
    g_duelFighters[0].crew = playerCrew;
    g_duelFighters[1].level = level;
    g_duelFighters[1].crew = opponentCrew;
    unsigned int allowedMoves = g_duelMoveMask;
    if (allowedMoves == 0) {
        allowedMoves = DUEL_ALL_MOVES;
    }
    g_duelFighters[0].allowedMoves = allowedMoves;
    g_duelFighters[1].allowedMoves = allowedMoves;
    g_duelFighters[0].x = DUEL_PLAYER_X;
    g_duelFighters[1].x = DUEL_OPPONENT_X;
    g_duelFighters[0].y = 0;
    g_duelFighters[1].y = 0;
    if (g_duelLocation == DST_ShipDeck3 || g_duelLocation == DST_Tavern) {
        g_duelFighters[0].flags = g_duelFighters[0].flags | DFF_Raised;
        g_duelFighters[1].flags = g_duelFighters[1].flags | DFF_Raised;
    }
    int pistols = g_player.specialItems[IT_Pistols];
#ifdef PIRATES_DC
    // Director's Cut: the Boarding Platform carries the boarders one step further in.
    if (g_dcBoardingPlatformDuel) {
        pistols++;
    }
#endif
#ifndef PIRATES_MODERN
    int tick = 0;
#endif
    int lastCrewLossTick = 0;
    // The crews' fight: 1 the player's crew has won it, -1 lost it.
    int crewResult = 0;
    // The advantage bar, -50 (the opponent's) .. 50; shownAdvantage follows advantage.
    int advantage = 0;
    int shownAdvantage = 0;
    // How far the player has driven the opponent back: (8 - the player's deckPos) * 5, 0 .. 80 on the deck; it also
    // weighs the crews' fight.
    int front = (pistols + 4) * 10;
    if (pistols != 0) {
        g_duelFighters[0].deckPos -= pistols;
        g_duelFighters[1].deckPos -= pistols;
        g_duelFighters[0].x = DUEL_PLAYER_X - g_duelStepLength * pistols;
        g_duelFighters[1].x = DUEL_OPPONENT_X - g_duelStepLength * pistols;
    }
#ifdef PIRATES_DC
    // Director's Cut: two pistols and the Boarding Platform start the fight three steps in, one past the third deck's
    // stairs (the player's push takes the fight down them from g_duelStairsAdvancePos only), so the opponent stood
    // in the air over the stairwell on the raised deck and the stairs never came. Start below the stairs instead,
    // where that push leaves the fighters.
    if (g_duelLocation == DST_ShipDeck3 && g_duelFighters[0].deckPos < g_duelStairsAdvancePos) {
        for (int i = 0; i < DUEL_FIGHTER_COUNT; i++) {
            g_duelFighters[i].flags &= ~DFF_Raised;
            g_duelFighters[i].deckPos = g_duelStairsRetreatPos - 2;
            g_duelFighters[i].x =
                (i != 0 ? DUEL_OPPONENT_X : DUEL_PLAYER_X) + g_duelStepLength * g_duelFighters[i].deckPos;
        }
        g_cameraAimX = 0;
        g_cameraTargetX = 0;
    }
#endif
#ifdef PIRATES_MODERN
    // The ticks run so far (fractional; tick is its whole part), and the fractions carried from frame to frame: dt's
    // for the effects and the crews, the overboard fall's, the fighters' animation times', the camera's.
    double tickTime = 0.0;
    double dtCarry = 0.0;
    double fallCarry = 0.0;
    double animCarry[DUEL_FIGHTER_COUNT] = {0.0, 0.0};
    // How far past the contact and the end an animation is taken as reaching them (see the steps below).
    double animPad[DUEL_FIGHTER_COUNT] = {0.0, 0.0};
    double orbitCarry = 0.0;
    double cameraTimeCarry = 0.0;
#else
    int lastMs = 0;
#endif
    int opponentStartedAnim = 0;
    unsigned int unusedMoves = 0;
    FlushInput();
    g_clickButton = 0;
    g_mouseButtons = 0;
    SceneModelPtr fade;
    waitCursor.Restore();
    int stageLightSet = 1;
#ifdef PIRATES_MODERN
    double fadeTicks = 0.0;
#else
    int frame = 0;
#endif
    // The player's cheers at the end of a won crews' fight; at the second the duel is over.
    int cheers = 0;
    int done = 0;
    // The camera model's animation time on the decks and in the tavern, eased toward the view's; -1 to jump.
    int cameraTime = -1;
    int cameraSet = 0;          // the camera model's camera is the current one
    int cameraHeading = 0;
    // The player's crewman swinging across on a rope and the opponent's falling overboard: ms into it, -1 for none.
    int swingTime = -1;
    int swingHeading;           // degrees
    int enemyFallTime = -1;
    int enemyFallIndex = 0;
    int enemyFallX = 0;
    int enemyFallAnim = -1;
    int crewAnimTime = 0;
    for (;;) {
        g_pWater->SetDetail(g_bIsSlowMachine ? 0 : 1);
        bool noIntro = g_duelIntro == 0;
        SetCameraNearFar(g_spCamera, 0.01f, 58000.0f);
#ifdef PIRATES_MODERN
        // This frame's length in the duel's ticks, at most the original's ceiling; 0 while paused.
        double ticks = FrameTicks(DUEL_TICK_MS);
        if (ticks > DUEL_MAX_TICKS) {
            ticks = DUEL_MAX_TICKS;
        }
        // Without an introduction the scene fades in from grey over the first 70 ticks (vanilla: frames).
        fadeTicks += ticks;
        if (fadeTicks <= 70.0 && noIntro) {
            // Widescreen: the fade covers the whole screen (drawn from its top left corner below); vanilla's covers
            // the 640 x 480 HUD.
            int screenX;
            int screenY;
            int screenWidth;
            int screenHeight;
            GetHudScreenRect(&screenX, &screenY, &screenWidth, &screenHeight);
            fade = new SceneModel(g_spInterfaceRoot, NULL, 0, 0, screenWidth, screenHeight,
                                  (int)((70.0 - fadeTicks) * 255.0 / 70.0) << 24 | 0x787878, 0, 0, 0, 0, 0);
#else
        // Without an introduction the scene fades in from grey over the first 70 frames.
        if (++frame <= 70 && noIntro) {
            fade = new SceneModel(g_spInterfaceRoot, NULL, 0, 0, g_hudWidth, g_hudHeight,
                                  (70 - frame) * 255 / 70 << 24 | 0x787878, 0, 0, 0, 0, 0);
#endif
        } else {
            fade = NULL;
        }
#ifdef PIRATES_MODERN
        // Exact: the stage's and the crowd's animations (whole ms held them above 1000 frames a second).
        double nowMs = g_currentScaledInputLogTimeMs;
#else
        int nowMs = (int)(g_currentScaledInputLogTimeSecs * 1000.0f);
#endif
#ifdef PIRATES_MODERN
        // The fighters' speed below is worked out on the original's dt at its 32 Hz and scaled to the frame; the
        // effects, the crews and the rope swing step by this frame's dt (frameDt), its fraction carried. Vanilla's dt
        // had a floor of 5, so above 80 frames a second the duel ran fast.
        int dt = DUEL_NOMINAL_DT;
        dtCarry += ticks * DUEL_NOMINAL_DT;
        int frameDt = (int)dtCarry;
        dtCarry -= frameDt;
        g_timedEffects.overrideMs = frameDt * 2;  // the effects' next step is the duel's
        int tick = (int)tickTime;
#else
        int elapsedMs = GetElapsedTimeMs();
        int dt = (nowMs - lastMs) * 2 / 5;
        if (dt < 5) {
            dt = 5;
        } else if (dt > 20) {
            dt = 20;
        }
        if (nowMs == lastMs) {
            dt = 0;
        }
        g_timedEffects.overrideMs = dt * 2;  // the effects' next step is the duel's
        lastMs = nowMs;
#endif
        UpdateDuelSounds();
        if (g_duelFighters[0].level < 0) {
            g_duelFighters[0].level = 0;
        }
        if (g_duelFighters[1].level < 0) {
            g_duelFighters[1].level = 0;
        }

        // The advantage bar: advantage drifts back towards 0, the bar follows it a step every other tick.
        int barY = g_hudHeight - g_hudHeight / 12 - 32;
#ifdef PIRATES_MODERN
        // As many of the ticks' steps as the frame spans: the 16ths and the odd ones in [tickTime, tickTime + ticks).
        // (Vanilla decays the advantage every frame while paused on a 16th tick.)
        double tickEnd = tickTime + ticks;
        int decays = (int)ceil(tickEnd / 16.0) - (int)ceil(tickTime / 16.0);
        int follows = (int)ceil((tickEnd - 1.0) / 2.0) - (int)ceil((tickTime - 1.0) / 2.0);
        for (; decays > 0; decays--) {
            advantage -= Sign(advantage) * abs(advantage / 20 + 1);
        }
        for (; follows > 0; follows--) {
            shownAdvantage += Sign(advantage - shownAdvantage);
        }
#else
        if ((tick & 0xf) == 0) {
            advantage -= Sign(advantage) * abs(advantage / 20 + 1);
        }
        if (tick & 1) {
            shownAdvantage += Sign(advantage - shownAdvantage);
        }
#endif
        int clamped = advantage;
        if (clamped < (g_difficulty != 0 ? -50 : 0)) {
            clamped = g_difficulty != 0 ? -50 : 0;
        }
        if (clamped > 50) {
            clamped = 50;
        }
        advantage = clamped;
        int barWidth = g_hudWidth / 3 + 0x44;
        int barHalf = barWidth / 2;
        int texWidth = 0;
        int texHeight = 0;
        NiTexture* texture = LoadInterfaceTexture(NULL, 0, 0, &texWidth, &texHeight);
        DrawHudQuad(texture, 0, 0, texWidth, texHeight, g_hudWidth / 2 - barHalf, barY - 9, barWidth, 12, 0xffffffff,
                 0x100);
        texWidth = 0;
        texHeight = 0;
        texture = LoadInterfaceTexture(NULL, 0, 0, &texWidth, &texHeight);
        DrawHudQuad(texture, 0, 0, texWidth, texHeight, g_hudWidth / 2 - barHalf, barY - 9,
                 (50 - shownAdvantage) * barWidth / 100, 12, 0xffc00000, 0x100);
        DrawHudModelSized(energyBar, g_hudWidth / 2, barY, 0xf5, 1000);
        g_hudTextSize = 0x4b;
        g_textFormatter.SetText("Advantage");
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, barY - 32, g_hudTextSize,
                    shownAdvantage > 50 ? 0xffc00000 : 0xffffffff, HUD_ALIGN_CENTRED, -1, 0);

        // The names and weapons; with crews, the crew counters (blinking under 10).
        if (g_duelFighters[0].crew == -1) {
            int left = g_hudWidth / 2 - barHalf;
            g_hudTextSize = 100;
            int width = (int)MeasureTextScaled(NULL, savedText);
            int x = left - width / 2;
            if (x + width > g_hudWidth / 2 - 8) {
#ifdef PIRATES_BUGFIX
                // The test keeps the name 8 left of the middle; the original's correction puts it 8 across.
                x = g_hudWidth / 2 - width - 8;
#else
                x = g_hudWidth / 2 - width + 8;
#endif
            }
            int nameY = barY + 12;
            DrawHudText(NULL, savedText, x, nameY, g_hudTextSize, 0xffc00000, HUD_ALIGN_LEFT, -1, 0);
            g_strBuffer[0] = '\0';
            switch (g_duelWeapons[1]) {
            case DW_Longsword:
                g_textFormatter.SetText(" (Longsword)");
                break;
            case DW_Rapier:
                g_textFormatter.SetText(" (Rapier)");
                break;
            case DW_Cutlass:
                g_textFormatter.SetText(" (Cutlass)");
                break;
            }
            g_hudTextSize = 0x4b;
            if (g_difficulty != 0) {
                DrawHudText(NULL, g_strBuffer, left, barY + 0x22, 0x4b, 0xffc00000, HUD_ALIGN_CENTRED, -1, 0);
            }
            g_textFormatter.SetText("@PCNAME", g_playerName);
            int right = g_hudWidth / 2 + barHalf;
            x = right - (int)MeasureTextScaled(NULL, g_strBuffer) / 2;
            if (x < g_hudWidth / 2 + 8) {
                x = g_hudWidth / 2 + 8;
            }
            DrawHudText(NULL, g_strBuffer, x, nameY, g_hudTextSize, 0xffffffff, HUD_ALIGN_LEFT, -1, 0);
            g_strBuffer[0] = '\0';
            switch (g_duelWeapons[0]) {
            case DW_Longsword:
                g_textFormatter.SetText(" (Longsword)");
                break;
            case DW_Rapier:
                g_textFormatter.SetText(" (Rapier)");
                break;
            case DW_Cutlass:
                g_textFormatter.SetText(" (Cutlass)");
                break;
            }
            g_hudTextSize = 0x4b;
            if (g_difficulty != 0) {
                DrawHudText(NULL, g_strBuffer, right, barY + 0x22, 0x4b, 0xffffffff, HUD_ALIGN_CENTRED, -1, 0);
            }
        } else {
            if (g_duelFighters[0].crew >= 10 || (tick & 8)) {
                for (int i = 0;; i++) {
                    int count = (g_duelFighters[0].crew + 1) / 2;
                    if (count < 0) {
                        count = 0;
                    } else if (count > 10) {
                        count = 10;
                    }
                    if (i >= count) {
                        break;
                    }
                    DrawHudModelAt(crewCounts[i % 10], i / 10 * 44 + 0x98 + g_hudWidth / 2, g_hudHeight - 32,
                                   0x4b);
                }
                g_hudTextSize = 0x96;
                g_textFormatter.SetText("@NUM", g_duelFighters[0].crew);
                DrawHudText(NULL, g_strBuffer, g_hudWidth * 2 / 3 + 0x2c, barY + 6, g_hudTextSize,
                            0xffffffff, HUD_ALIGN_CENTRED, -1, 0);
                g_textFormatter.SetText("Pirates");
                if (g_difficulty != 0) {
                    switch (g_duelWeapons[0]) {
                    case DW_Longsword:
                        g_textFormatter.AppendText(" (Longsword)");
                        break;
                    case DW_Rapier:
                        g_textFormatter.AppendText(" (Rapier)");
                        break;
                    case DW_Cutlass:
                        g_textFormatter.AppendText(" (Cutlass)");
                        break;
                    }
                }
                g_hudTextSize = 0x4b;
                DrawHudText(NULL, g_strBuffer, g_hudWidth * 2 / 3 + 0x2c, barY + 0x22, 0x4b, 0xffffffff,
                            HUD_ALIGN_CENTRED, -1, 0);
            }
            if (g_duelFighters[1].crew >= 10 || (tick & 8)) {
                for (int i = 0;; i++) {
                    int count = (g_duelFighters[1].crew + 1) / 2;
                    if (count < 1) {
                        count = 1;
                    } else if (count > 10) {
                        count = 10;
                    }
                    if (i >= count) {
                        break;
                    }
                    DrawHudModelAt(crewCounts[10 + i % 10], g_hudWidth / 2 - i / 10 * 44 - 0x9c,
                                   g_hudHeight - 32, 0x4b);
                }
                g_hudTextSize = 0x96;
                g_textFormatter.SetText("@NUM", g_duelFighters[1].crew);
                DrawHudText(NULL, g_strBuffer, g_hudWidth / 3 - 0x30, barY + 6, g_hudTextSize,
                            0xffffffff, HUD_ALIGN_CENTRED, -1, 0);
                strcpy(g_strBuffer, savedText);
                if (g_difficulty != 0) {
                    switch (g_duelWeapons[1]) {
                    case DW_Longsword:
                        g_textFormatter.AppendText(" (Longsword)");
                        break;
                    case DW_Rapier:
                        g_textFormatter.AppendText(" (Rapier)");
                        break;
                    case DW_Cutlass:
                        g_textFormatter.AppendText(" (Cutlass)");
                        break;
                    }
                }
                g_hudTextSize = 0x4b;
                DrawHudText(NULL, g_strBuffer, g_hudWidth / 3 - 0x30, barY + 0x22, 0x4b, 0xffffffff,
                            HUD_ALIGN_CENTRED, -1, 0);
            }
        }

        // The crews fight around the duel: now and then a man falls on one side, by the crews' sizes, the front and
        // the opponent's level, and the advantage swings.
        if (!(g_gameFlags & GF_Paused) && lastCrewLossTick < tick - 100 && crewResult == 0 &&
            g_duelFighters[0].crew != -1) {
            int playerRoll = rand1((front + 100) * (10 - g_difficulty) * g_duelFighters[0].crew);
            int opponentRoll = rand1((180 - front) * g_duelFighters[1].crew * level);
            if (playerRoll > opponentRoll) {
                g_duelFighters[1].crew += -1 - rand1((g_duelFighters[0].crew + g_duelFighters[1].crew * 2) / 30 + 2);
                if (g_duelFighters[1].crew < 1) {
                    g_duelFighters[1].crew = 1;
                }
                QueuePlayOrResume2D(&g_duelCrewSounds[1], S2D_Duel_CheerPirates, -1, -1, -1, -1.0f, -1);
                advantage = clamped + 10;
                lastCrewLossTick = tick;
            } else {
                g_duelFighters[0].crew += -1 - rand1((g_duelFighters[1].crew + g_duelFighters[0].crew * 2) / 30 + 2);
                if (g_duelFighters[0].crew < 1) {
                    g_duelFighters[0].crew = 1;
                }
                QueuePlayOrResume2D(&g_duelCrewSounds[0], S2D_Duel_CheerSoldiers, -1, -1, -1, -1.0f, -1);
                advantage = clamped - (g_difficulty != 0 ? 10 : 0);
                lastCrewLossTick = tick;
            }
        }
#ifdef PIRATES_PVP
        // The guest's duel is decided by the host's DUELEND, not by its own (divergent) simulation: the local crew
        // fight never ends it here (Phase 2b task 3).
        if (!g_duelNetGuest)
#endif
        if (g_duelFighters[0].crew == 0 || front <= 0) {
            crewResult = -1;
        }
#ifdef PIRATES_PVP
        if (!g_duelNetGuest)
#endif
        if (g_duelFighters[1].crew == 0 || front >= 80) {
            crewResult = 1;
        }
        g_duelCrewFront = front * 5 / 80;
        if (g_duelCrewFront < 0) {
            g_duelCrewFront = 0;
        } else if (g_duelCrewFront > 4) {
            g_duelCrewFront = 4;
        }
        if (g_duelFighters[0].crew == 1) {
            g_duelCrewFront = 0;
        }
        if (g_duelFighters[1].crew == 1) {
            g_duelCrewFront = 4;
        }
        int deckSway = 0;
        if (g_duelLocation <= DST_ShipDeck3) {
#ifdef PIRATES_MODERN
            // On the fractional ticks, so that the deck rolls smoothly (the angle wraps as vanilla's int does).
            deckSway = SafeGetAxisAlignedDistance((int)(unsigned int)(long long)(tickTime * 0x12f684b),
                                                  ANGLE_DEGREES(5));
#else
            deckSway = SafeGetAxisAlignedDistance(tick * 0x12f684b, ANGLE_DEGREES(5));
#endif
        }

#ifdef PIRATES_PVP
        // The peer went away mid-duel -- left, crashed or was killed. RenderFrame's tick (the one funnel every loop
        // draws through) drops the quiet peer at 6 s and net_reset_peer clears it, so peerPresent falls to 0 and the
        // duel ends with it, no outcome, as the battle's "opponent has gone away" does. The battle's duel block reads
        // g_duelPeerGone and ends the battle the same way.
        if ((g_duelNetHost || g_duelNetGuest) && !g_duelPeerGone) {
            NetView pvpPresence;
            Net_GetView(&pvpPresence);
            if (!pvpPresence.peerPresent) {
                g_duelPeerGone = true;
                done = 1;
            }
        }
#endif

#ifdef PIRATES_PVP
        // The guest (Phase 2b task 3): take the host's state for this tick and check for the outcome. The guest draws
        // this state (re-applied before each fighter's draw below) and sends its own fighter's move; it runs no
        // simulation that decides the fight. netFs holds the host's state (f[0] the host's fighter, f[1] the guest's);
        // the guest's fighter 0 is the host's f[1], so it maps g_duelFighters[i] from netFs[1 - i]. netHaveState gates
        // the draws until the first DUELSTATE has arrived.
        NetDuelFighterState netFs[DUEL_FIGHTER_COUNT];
        bool netHaveState = false;
        if (g_duelNetGuest) {
            int stateTick = 0;
            netHaveState = Net_GetDuelState(netFs, &stateTick);
            if (netHaveState) {
                for (int i = 0; i < DUEL_FIGHTER_COUNT; i++) {
                    const NetDuelFighterState& hs = netFs[1 - i];
                    DuelFighter& f = g_duelFighters[i];
                    // The host picked this anim against the model it simulates this fighter with (its fighter 1 is the
                    // peer nation's default opponent, the opponents' .kfm); this machine's fighter i is drawn with its
                    // own model, and the player's and opponents' .kfm files do not carry the same sequences (the stairs
                    // retreat pair, Duel.h, is one known difference). An id this model lacks would make
                    // GetAnimationKeyTimeMs return 0 and divide by zero at the camera, so fall back to Idle, which
                    // every duel model has. The skins (Phase 2b task 4) give the two sides matching models.
                    int anim = (int)hs.anim;
                    if (fighters[i]->GetAnimationKeyTimeMs(anim, NULL) == 0) {
                        anim = DAN_Idle;
                    }
                    f.anim = anim;
                    f.animTime = hs.animTime;
                    f.move = (int)hs.move;
                    // The deck position's sign runs the other way between the two slots: a fighter 0 step towards the
                    // opponent lowers deckPos, a fighter 1's raises it (the step code at the anim ends, and the x the
                    // draw pass recomputes from it). The host's fighter 1 is this machine's fighter 0 and its fighter
                    // 0 is this machine's fighter 1, so the mapped deckPos negates -- raw, the guest's fighter would
                    // step away when it steps in. x follows from the negated deckPos as the draw pass derives it.
                    f.deckPos = -hs.deckPos;
                    f.x = f.deckPos * g_duelStepLength + (i != 0 ? DUEL_OPPONENT_X : DUEL_PLAYER_X) +
                          g_duelStepLength;
                    f.y = hs.y;
                    f.flags = (eDuelFighterFlags)hs.flags;
                    f.crew = (int)hs.crew;
                }
            }
            int wonLost = 0;
            int endPlayerCrew = 0;
            int endEnemyCrew = 0;
            if (Net_GetDuelEnd(&wonLost, &endPlayerCrew, &endEnemyCrew)) {
                // The host's duel decided: end on it, flipping the view (the guest's fighter is the host's fighter 1,
                // so its result is the negation of the host's). The crews the outcome reports come from the state
                // applied above (the guest's fighter 0 carries the host's f[1] crew).
                crewResult = -wonLost;
                done = 1;
            }
        }
#endif

        for (int i = 0; i < DUEL_FIGHTER_COUNT; i++) {
            DuelFighter& fighter = g_duelFighters[i];
            DuelFighter& other = g_duelFighters[1 - i];
            fighter.animLength = fighters[i]->GetAnimationKeyTimeMs(fighter.anim, NULL);
            if ((g_gameFlags & GF_DebugMode) && fighter.anim < DAN_StageFirst) {
                strcpy(g_strBuffer, g_duelAnims[fighter.anim].name);
                strcat(g_strBuffer, " ");
                strcat(g_strBuffer, _itoa(fighter.anim, g_duelNumberText, 10));
                strcat(g_strBuffer, " ");
                strcat(g_strBuffer, _itoa(fighter.animTime, g_duelNumberText, 10));
                strcat(g_strBuffer, "/");
                strcat(g_strBuffer, _itoa(fighter.animLength, g_duelNumberText, 10));
                if (fighter.blendAnim != DAN_Idle) {
                    strcat(g_strBuffer, " >>");
                    strcat(g_strBuffer, g_duelAnims[fighter.queuedAnim].name);
                }
                DrawHudText(NULL, g_strBuffer, (i == 0 ? 3 : 1) * g_hudWidth / 4, g_hudHeight / 3,
                            g_hudTextSize, 0xffffff80, HUD_ALIGN_CENTRED, -1, 0);
            }

            // The move asked for this frame: the opponent's from its AI, the player's from the input.
            int move = -1;
            int newAnim = -1;
            bool crewFightOver = false;
#ifdef PIRATES_PVP
            // The host-authoritative duel (Phase 2b task 3). Fighter 1 is the guest's in a net duel: on the host it
            // is driven by the guest's DUELIN (the branch below runs that move like a local request -- the host's own
            // state decides whether it starts now or waits in the queue), and on the guest it is the peer's, drawn
            // from the host's state with no local AI or input. Fighter 0 is this side's player and runs the local
            // input below in both (on the guest, to capture the move to send; on the host, as usual).
            bool netFighter = i == 1 && (g_duelNetHost || g_duelNetGuest);
            if (g_duelNetHost && i == 1) {
                int netMove = -1;
                Net_GetDuelIn(NULL, &netMove, NULL);
                move = netMove;
                if (fighter.anim == DAN_SwordClash) {
                    move = -1;
                }
                if (fighter.move == -1 && crewResult != 0 && !(fighter.flags & DFF_FightOver)) {
                    fighter.move = DS_Idle;
                }
                if (fighter.move == DS_Idle && crewResult != 0 && !(fighter.flags & DFF_FightOver)) {
                    newAnim = crewResult != 1 ? DAN_Surrender : DAN_Victory;
                    crewFightOver = true;
                } else if (move != -1) {
                    newAnim = g_duelMoveAnims[move & DUEL_MOVE_MASK][0];
                }
            }
            if (!netFighter)
#endif
            if (i != 0 && !g_duelTwoPlayers) {
                if (level == 0) {
                    level = 1;
                }
#ifdef PIRATES_MODERN
                // The AI acted on a roll of 1 in 14 / level a tick, so after (1 - p) / p ticks on average: over a
                // frame of t ticks the chance t p / (t p + 1 - p) keeps that mean wait at any frame rate (and is p at
                // 32 Hz).
                int odds = 14 / level;
                double perTick = odds > 0 ? 1.0 / odds : 1.0;
                double actChance = perTick >= 1.0 ? 1.0 : ticks * perTick / (ticks * perTick + 1.0 - perTick);
                if (fighter.blendAnim == DAN_Idle &&
                    (ChanceOverFrame(actChance, 1.0) || g_difficulty == 4 || other.anim == DAN_BlockedThrust) &&
                    tick > 0x47 / level && crewResult == 0) {
#else
                if (fighter.blendAnim == DAN_Idle &&
                    (rand1(14 / level) == 0 || g_difficulty == 4 || other.anim == DAN_BlockedThrust) &&
                    tick > 0x47 / level && crewResult == 0) {
#endif
                    switch (rand() % 4) {
                    case 0:
                        move = DS_QuickThrust;
                        break;
                    case 1:
                        move = DS_HighChop;
                        break;
                    case 2:
                        move = DS_LowSlash;
                        break;
                    default:
                        move = DS_Idle;
                        break;
                    }
                    if (shownAdvantage > 30 || ((g_gameFlags & GF_Practice) && tick < 200)) {
                        move = DS_Idle;
                    }
                    if (!(other.flags & DFF_Contact)) {
                        if (other.move == DS_Dodge || other.move == DS_Swing || other.move == DS_Parry) {
                            move = DS_Taunt;
                        }
                        if (other.move == DS_HighChop || other.move == DS_LowSlash) {
                            if (rand() % 2 != 0) {
                                move = DS_Parry;
                            } else {
                                move = other.move != DS_LowSlash ? DS_Dodge : DS_Swing;
                            }
                            if (other.animTime > other.animLength / 4) {
                                move = other.move == DS_HighChop ? DS_Duck : DS_Jump;
                            }
                        }
                        if (other.move == DS_QuickThrust) {
                            move = DS_Parry;
                        }
                        if (other.move == DS_Taunt) {
                            move = DS_QuickThrust;
                            if (rand() % 2 != 0) {
                                move = rand() % 2 != 0 ? DS_HighChop : DS_LowSlash;
                            }
                            ForgetDuelAnimResults();
                        }
                        if (other.move == DS_Idle && other.animTime < other.animLength / 4 && rand() % 3 == 0) {
                            move = DS_Taunt;
                        }
                    }
                    if (move != -1) {
                        // A move the fighter is not allowed becomes a related one.
                        newAnim = g_duelMoveAnims[move][0];
                        for (int tries = 0; !(fighter.allowedMoves & (1 << move));) {
                            if (++tries >= 100) {
                                move = DS_Idle;
                                break;
                            }
                            switch (move) {
                            case DS_Idle:
                                fighter.allowedMoves |= 1 << DS_Idle;
                                break;
                            case DS_HighChop:
                                move = rand() % 3 != 0 ? DS_LowSlash : DS_QuickThrust;
                                break;
                            case DS_Jump:
                                move = DS_Swing;
                                break;
                            case DS_Swing:
                                move = rand() % 2 != 0 ? DS_QuickThrust : DS_Jump;
                                break;
                            case DS_Parry:
                                move = rand() % 2 != 0 ? DS_Duck : DS_Jump;
                                break;
                            case DS_Dodge:
                                move = rand() % 2 != 0 ? DS_QuickThrust : DS_Duck;
                                break;
                            case DS_Duck:
                                move = DS_Dodge;
                                break;
                            case DS_LowSlash:
                                move = rand() % 3 != 0 ? DS_HighChop : DS_QuickThrust;
                                break;
                            case DS_QuickThrust:
                                move = rand() % 2 != 0 ? DS_HighChop : DS_LowSlash;
                                break;
                            case DS_Taunt:
                                move = DS_QuickThrust;
                                break;
                            }
                            newAnim = g_duelMoveAnims[move][0];
                        }
                        if (level > 6 && shownAdvantage > 0 && rand() % 3 != 0 && other.move == DS_Idle &&
                            move != g_enemySpecialMove &&
                            (move == DS_QuickThrust || move == DS_HighChop || move == DS_LowSlash)) {
                            move |= DUEL_MOVE_FEINT;
                        }
                    }
                    for (int m = 0; m < DUEL_MOVE_COUNT; m++) {
                        for (int j = 0; j < 4; j++) {
                            if (m == DS_Idle || (m > DS_HighChop && m <= DS_Duck)) {
                                g_duelAnimResults[g_duelMoveAnims[m][j]] = 0;
                            }
                        }
                    }
                    if (g_duelAnimResults[newAnim] == -1 && rand() % 3 != 0) {
                        move = DS_Idle;
                        newAnim = DAN_Idle;
                    }
                }
                if (fighter.move == DS_Idle && crewResult != 0 && !(fighter.flags & (DFF_FightOver | DFF_Contact))) {
                    newAnim = crewResult != -1 ? DAN_Surrender : DAN_Victory;
                    crewFightOver = true;
                } else if (move == DS_Dodge) {
                    // Near the deck's ends (or, at the fountain, its rim) the opponent does not step back.
                    if ((g_duelLocation == DST_GardenFountain && (fighter.deckPos <= -5 || fighter.deckPos >= 5)) ||
                        fighter.deckPos <= -DUEL_DECK_END || fighter.deckPos >= DUEL_DECK_END ||
                        abs(fighter.deckPos - g_duelStairsRetreatPos) < 2) {
                        move = DS_Duck;
                    }
                } else if (move == DS_Swing) {
                    if ((g_duelLocation == DST_GardenFountain && (fighter.deckPos <= -5 || fighter.deckPos >= 5)) ||
                        fighter.deckPos <= -DUEL_DECK_END || fighter.deckPos >= DUEL_DECK_END ||
                        abs(fighter.deckPos - g_duelStairsRetreatPos) < 2) {
                        move = DS_Jump;
                    }
                }
            } else {
                g_activeGamepadPort = g_playerGamepadPorts[i];
                int key = GetInput("Duel");
                if (i == 0) {
                    if (key >= INPUT_KEY_REGION && key <= INPUT_KEY_REGION + 8) {
                        // A click on a fighter: the band clicked picks the move, the right button the defence.
                        switch (key - INPUT_KEY_REGION) {
                        case DUEL_REGION_LOW:
                        case DUEL_REGION_BANDS + DUEL_REGION_LOW:
                            key = g_clickButton == 2 ? DUEL_KEY_DUCK : DUEL_KEY_SLASH;
                            break;
                        case DUEL_REGION_MIDDLE:
                        case DUEL_REGION_BANDS + DUEL_REGION_MIDDLE:
                            key = g_clickButton == 2 ? DUEL_KEY_PARRY : DUEL_KEY_THRUST;
                            break;
                        case DUEL_REGION_HIGH:
                        case DUEL_REGION_BANDS + DUEL_REGION_HIGH:
                            key = g_clickButton == 2 ? DUEL_KEY_JUMP : DUEL_KEY_CHOP;
                            break;
                        }
                    }
                    if (g_clickButton & 4) {
                        key = DUEL_KEY_TAUNT;
                    } else if (key >= INPUT_KEY_REGION + KEYPAD_REGION_KEY &&
                        key <= INPUT_KEY_REGION + KEYPAD_REGION_AREA) {
                        // The on-screen keypad's keys, in reading order.
                        switch (key - (INPUT_KEY_REGION + KEYPAD_REGION_KEY)) {
                        case 0:
                            key = DUEL_KEY_CHOP;
                            break;
                        case 1:
                            key = DUEL_KEY_JUMP;
                            break;
                        case 2:
                            key = DUEL_KEY_SWING;
                            break;
                        case 3:
                            key = DUEL_KEY_THRUST;
                            break;
                        case 4:
                            key = DUEL_KEY_PARRY;
                            break;
                        case 5:
                            key = DUEL_KEY_TAUNT;
                            break;
                        case 6:
                            key = DUEL_KEY_SLASH;
                            break;
                        case 7:
                            key = DUEL_KEY_DUCK;
                            break;
                        case 8:
                            key = DUEL_KEY_DODGE;
                            break;
                        }
                        g_clickButton = 0;
                    }
                }
                switch (key) {
                case DUEL_KEY_ESCAPE:
                    SetTimeOfDay(DUEL_NOON_TIME);
                    DetachStageLights(stageModel);
                    PushWorldLightsOn();
                    g_bUpdateEffects = 1;
                    g_pPauseMenu->Run(PMP_Options, false, false, true);
                    RestoreWorldLights();
                    AttachStageLights(stageModel);
                    SetTimeOfDay(g_timeOfDay);
                    if (g_bQuitting) {
                        continue;
                    }
                    break;
                case DUEL_KEY_PAUSE:
                case DUEL_KEY_PAUSE_KEY:
                    g_gameFlags ^= GF_Paused;
                    if (g_gameFlags & GF_Paused) {
                        g_audioManager.Pause(true, true);
                    } else {
                        g_audioManager.Resume(true);
                    }
                    break;
                case DUEL_KEY_KEYPAD:
                    g_bKeypadExpanded = !g_bKeypadExpanded;
                    break;
                case DUEL_KEY_PARRY:
                    if (DuelFightersFree()) {
                        move = DS_Parry;
                    }
                    break;
                case DUEL_KEY_SLASH:
                    if (DuelFightersFree()) {
                        move = DS_LowSlash;
                    }
                    break;
                case DUEL_KEY_CHOP:
                    if (DuelFightersFree()) {
                        move = DS_HighChop;
                    }
                    break;
                case DUEL_KEY_THRUST:
                    if (DuelFightersFree()) {
                        move = DS_QuickThrust;
                    }
                    break;
                case DUEL_KEY_JUMP:
                    if (DuelFightersFree()) {
                        move = DS_Jump;
                    }
                    break;
                case DUEL_KEY_TAUNT:
                    if (DuelFightersFree()) {
                        move = DS_Taunt;
                    }
                    break;
                case DUEL_KEY_DUCK:
                    if (DuelFightersFree()) {
                        move = DS_Duck;
                    }
                    break;
                case INPUT_KEY_REGION + KEYPAD_REGION_MINIMIZE:
                    g_bKeypadExpanded = 0;
                    break;
                case INPUT_KEY_REGION + KEYPAD_REGION_MINIMIZED:
                    g_bKeypadExpanded = 1;
                    break;
                }
                if (fighter.anim == DAN_SwordClash) {
                    move = -1;
                }
                if (fighter.move == -1 && crewResult != 0 && !(fighter.flags & DFF_FightOver)) {
                    fighter.move = DS_Idle;
                }
                if (fighter.move == DS_Idle && crewResult != 0 && !(fighter.flags & DFF_FightOver)) {
                    newAnim = crewResult != 1 ? DAN_Surrender : DAN_Victory;
                    crewFightOver = true;
                } else {
#ifdef PIRATES_BUGFIX
                    // Without a move (-1) the original reads 64 KB past the end of g_duelMoveAnims; the value is not
                    // used then.
                    if (move != -1) {
                        newAnim = g_duelMoveAnims[move & DUEL_MOVE_MASK][0];
                    }
#else
                    newAnim = g_duelMoveAnims[move & DUEL_MOVE_MASK][0];
#endif
                }
            }
            if (crewFightOver) {
                // The crews' fight is decided: the fighter stops and cheers or despairs.
                if (newAnim != DAN_Idle) {
                    fighter.flags = fighter.flags | DFF_FightOver;
                }
                fighter.anim = DAN_Idle;
                move = DUEL_MOVE_FIGHT_OVER;
            }

            if (i == 0) {
                g_clickRegionCount = 0;
                unsigned int hint = 0;
                int show = 0;
                if ((g_gameFlags & GF_Practice) || g_difficulty == 0) {
                    // The key that answers the opponent's lunge, early in it.
                    if (g_duelFighters[0].move != DS_QuickThrust && g_duelFighters[0].move != DS_HighChop &&
                        g_duelFighters[0].move != DS_LowSlash && g_duelFighters[1].animTime < 1000) {
                        switch (g_duelFighters[1].move) {
                        case DS_HighChop:
                            hint = KPH_Num2;
                            break;
                        case DS_LowSlash:
                            hint = KPH_Num8;
                            break;
                        case DS_QuickThrust:
                            hint = KPH_Num5;
                            break;
                        case DS_Taunt:
                            hint = KPH_Num4;
                            break;
                        }
                    }
                    if (tick & 4) {
                        hint = 0;
                    }
                    show = 1;
                }
                DrawDuelKeypad(hint, show);
            }
#ifdef PIRATES_PVP
            // The guest sends its fighter's resolved move to the host (Phase 2b task 3); the host runs it as its
            // fighter 1. Once a tick, for this side's fighter (fighter 0). The host queues it itself, so the queued
            // move is not sent. A lost packet is carried by the next (the host polls the latest, Net_GetDuelIn).
            if (g_duelNetGuest && i == 0) {
                Net_SendDuelIn(tick, move, -1);
            }
#endif
            if (move != -1 && move != fighter.move && move != fighter.queuedMove) {
                fighter.queuedMove = move;
                fighter.queuedAnim = newAnim;
            }
            // The player can break off a move early in it or late in it for the one he asked for; breaking off a lunge
            // costs advantage.
            if (i == 0 && g_duelFighters[0].blendAnim == DAN_Idle && g_duelFighters[0].queuedAnim > DAN_Idle &&
                (g_duelFighters[0].animTime < g_duelFighters[0].animLength / 2 ||
                 g_duelFighters[0].animTime > g_duelFighters[0].animLength * 4 / 5)) {
                DuelFighter& player = g_duelFighters[0];
                if ((g_difficulty != 0 || player.move == DS_Duck || player.move == DS_Jump ||
                     player.move == DS_Parry) && !(player.flags & (DFF_Landed | DFF_Missed)) &&
                    !(g_duelAnims[player.anim].flags & DAF_Prop) && player.anim != DAN_Hit &&
                    player.anim != DAN_HitHigh && player.anim != DAN_HitLow && player.anim != DAN_TauntMoveForward &&
                    player.anim != DAN_TauntMoveBackward && player.anim != DAN_ParryRetreatHigh &&
                    player.anim != DAN_ParryRetreatLow && player.anim != DAN_Taunt && player.move != DS_Swing &&
                    player.move != DS_Dodge && crewResult == 0) {
                    if ((player.anim != player.queuedAnim && player.move == DS_QuickThrust) ||
                        player.move == DS_HighChop || player.move == DS_LowSlash) {
                        advantage -= 10;
                    }
                    player.blendAnim = player.anim;
                    player.blendAnimTime = player.animTime;
                    player.move = DS_Idle;
                }
            }
            if (fighter.queuedMove == -1 && fighter.queuedAnim == -1) {
                if (i == 0) {
                    // Both idle: the swords clash, together.
                    if (g_duelFighters[0].animTime == 0 && g_duelFighters[0].move == DS_Idle &&
                        g_duelFighters[1].move == DS_Idle) {
                        g_duelFighters[0].anim = DAN_SwordClash;
                        g_duelFighters[0].animTime = 0;
                        g_duelFighters[1].anim = DAN_SwordClash;
                        g_duelFighters[1].animTime = 0;
                        g_duelFighters[0].hitEffect = 0;
                        g_duelFighters[0].flags = g_duelFighters[0].flags | DFF_Blocked;
                        if (!(g_gameFlags & GF_Paused)) {
                            QueuePlaySound3D(S3D_Duel_Klink, GetDuelFighterSoundPosition(g_duelFighters[0]), -1, -1,
                                             -1, -1, 0, -1.0f, -1);
                        }
                    }
                    if (g_duelFighters[0].move == DS_Idle && g_duelFighters[1].move == DS_Idle) {
                        g_duelFighters[1].x = g_duelFighters[0].x - 100;
                        g_duelFighters[1].deckPos = g_duelFighters[0].deckPos;
                    }
                }
            } else if (fighter.move == DS_Idle && !(g_duelAnims[fighter.anim].flags & DAF_Stairs) &&
                       !(g_duelAnims[other.anim].flags & DAF_Stairs)) {
                // The queued move starts.
                if (fighter.queuedMove & DUEL_MOVE_FEINT) {
                    fighter.flags = fighter.flags | DFF_Feint;
                } else {
                    fighter.flags = fighter.flags & ~DFF_Feint;
                }
                fighter.move = fighter.queuedMove & DUEL_MOVE_MASK;
                fighter.queuedMove = -1;
                fighter.anim = fighter.queuedAnim;
                fighter.queuedAnim = -1;
                // A parry against the lunge early in it turns into a riposte (moves 3 and 5).
#ifdef PIRATES_MODERN
                // Leniency (duel/Duel.h): the player's riposte window, the random point in the lunge's first third
                // his answer must come before, is half as long again a level.
                int riposteScale = i == 0 ? 2 + GetDuelLeniency() : 2;
                if (g_difficulty != 0 && (i == 0 || g_duelOpponentLevel > 1) && fighter.deckPos > -DUEL_DECK_END &&
                    fighter.deckPos < DUEL_DECK_END && abs(fighter.deckPos - g_duelStairsRetreatPos) > 2 &&
                    fighter.move == DS_Jump && other.move == DS_LowSlash &&
                    other.animTime < rand1(other.animLength / 3) * riposteScale / 2 &&
                    !(other.flags & (DFF_Feint | DFF_Withdrawing))) {
#else
                if (g_difficulty != 0 && (i == 0 || g_duelOpponentLevel > 1) && fighter.deckPos > -DUEL_DECK_END &&
                    fighter.deckPos < DUEL_DECK_END && abs(fighter.deckPos - g_duelStairsRetreatPos) > 2 &&
                    fighter.move == DS_Jump && other.move == DS_LowSlash &&
                    other.animTime < rand1(other.animLength / 3) && !(other.flags & (DFF_Feint | DFF_Withdrawing))) {
#endif
                    fighter.move = DS_Swing;
                    fighter.anim = DAN_RopeSwingAttack;
                    fighter.flags = fighter.flags | DFF_Riposte;
                }
#ifdef PIRATES_MODERN
                if (g_difficulty != 0 && (i == 0 || g_duelOpponentLevel > 1) && fighter.deckPos > -DUEL_DECK_END &&
                    fighter.deckPos < DUEL_DECK_END && abs(fighter.deckPos - g_duelStairsRetreatPos) > 2 &&
                    fighter.move == DS_Duck && other.move == DS_HighChop &&
                    other.animTime < rand1(other.animLength / 3) * riposteScale / 2 &&
                    !(other.flags & (DFF_Feint | DFF_Withdrawing))) {
#else
                if (g_difficulty != 0 && (i == 0 || g_duelOpponentLevel > 1) && fighter.deckPos > -DUEL_DECK_END &&
                    fighter.deckPos < DUEL_DECK_END && abs(fighter.deckPos - g_duelStairsRetreatPos) > 2 &&
                    fighter.move == DS_Duck && other.move == DS_HighChop &&
                    other.animTime < rand1(other.animLength / 3) && !(other.flags & (DFF_Feint | DFF_Withdrawing))) {
#endif
                    fighter.move = DS_Dodge;
                    fighter.anim = DAN_DodgeAttack;
                    fighter.flags = fighter.flags | DFF_Riposte;
                }
                if (i != 0) {
                    opponentStartedAnim = fighter.anim;
                }
                fighter.flags = fighter.flags & ~(DFF_Hinted | DFF_Withdrawing | DFF_Contact);
                fighter.animTime = 0;
#ifdef PIRATES_MODERN
                OutputDuelRemarksF(RL_Info,
                                   "start: tick %.2f fighter %d move %d (anim %d); other move %d at %d of %d ms",
                                   tickTime, i, fighter.move, fighter.anim, other.move, other.animTime,
                                   other.animLength);
#endif
                // The player stepping back into something on the deck stumbles over it (and it is gone).
                int obstacle = fighter.deckPos + 8;
                if (i == 0 && !(g_duelFighters[0].flags & DFF_Feint)) {
                    if (g_duelFighters[0].anim == DAN_HighChop) {
                        if (deckObstacles[obstacle] == 1) {
                            g_duelFighters[0].anim = DAN_BucketHigh;
                            deckObstacles[obstacle] = 0;
                        } else if (deckObstacles[obstacle] == 2) {
                            g_duelFighters[0].anim = DAN_GaffHigh;
                            deckObstacles[obstacle] = 0;
                        }
                    } else if (g_duelFighters[0].anim == DAN_LowSlash) {
                        if (deckObstacles[obstacle] == 1) {
                            g_duelFighters[0].anim = DAN_BucketLow;
                            deckObstacles[obstacle] = 0;
                        } else if (deckObstacles[obstacle] == 2) {
                            g_duelFighters[0].anim = DAN_GaffLow;
                            deckObstacles[obstacle] = 0;
                        }
                    }
                }
                if (fighter.anim == DAN_Surrender && fighter.deckPos >= DUEL_OPPONENT_DECK_EDGE &&
                    fighter.deckPos <= DUEL_PLAYER_DECK_EDGE) {
                    PlayDuelSound(i != 0
                                      ? g_duelOpponentSounds * DUEL_SOUND_OPPONENT_SET + DUEL_SOUND_OPPONENT_SURRENDER
                                      : S3D_Duel_PSurrender,
                                  fighters[i]);
                }
                if (fighter.anim == DAN_Taunt) {
                    PlayDuelSound(i != 0 ? g_duelOpponentSounds * DUEL_SOUND_OPPONENT_SET + DUEL_SOUND_OPPONENT_TAUNT
                                         : S3D_Duel_PTaunt,
                                  fighters[i]);
                }
                // Driven off the end of the deck: the duel is over. The guest's duel is decided by the host (Phase 2b
                // task 3), so neither end runs on it.
#ifdef PIRATES_PVP
                if (!g_duelNetGuest)
#endif
                if (i != 0) {
#ifdef PIRATES_MODERN
                    // Cheat (cheats/CheatCommands.h): `duel win` ends the duel as this does.
                    if ((fighter.anim == DAN_Surrender && fighter.deckPos < DUEL_OPPONENT_DECK_EDGE) ||
                        TakeCheatDuelWin()) {
#else
                    if (fighter.anim == DAN_Surrender && fighter.deckPos < DUEL_OPPONENT_DECK_EDGE) {
#endif
                        crewResult = 1;
#ifdef PIRATES_PVP
                        // The decision goes out before the victory scene plays inline: this path leaves the loop, so
                        // the per-tick DUELEND below cannot fire, and without this the guest sits on its last
                        // DUELSTATE -- frozen fighters -- through the whole epilogue until the end-of-duel backstop.
                        if (g_duelNetHost) {
                            Net_SendDuelEnd(crewResult, g_duelFighters[0].crew, g_duelFighters[1].crew, tick);
                        }
#endif
                        if (!(g_gameFlags & GF_Practice)) {
                            PlayDuelVictory(winCameraModel, stageModel, tavernInterface, smoke, fighters, crew, props,
                                            duelProps, options);
                        }
                        goto duelOver;
                    }
                } else if (fighter.anim == DAN_Surrender && fighter.deckPos > DUEL_PLAYER_DECK_EDGE) {
                    if (g_duelLocation == DST_Tavern) {
                        RemoveEffectFromDummies(stageModel, "fx_lantern", stageEffects[0]);
                        if (g_bTavernInterfaceLoaded) {
                            RemoveEffectFromDummies(tavernInterface, "fx_lantern", stageEffects[0]);
                        }
                    }
                    crewResult = -1;
#ifdef PIRATES_PVP
                    // As above: the decision goes out at the decision, before the defeat scene plays inline (this
                    // path leaves the loop). The GardenPool branch below continues the loop, where the per-tick send
                    // would carry it a tick later -- sending here too ends the guest's duel one tick sooner, the same
                    // trade the decouple makes.
                    if (g_duelNetHost) {
                        Net_SendDuelEnd(crewResult, g_duelFighters[0].crew, g_duelFighters[1].crew, tick);
                    }
#endif
                    if (g_duelLocation != DST_GardenPool) {
                        if (!(g_gameFlags & GF_Practice)) {
                            PlayDuelDefeat(loseCameraModel, stageModel, tavernInterface, smoke, fighters, enemyCrew,
                                           props, duelProps, options);
                        }
                        goto duelOver;
                    }
                    g_duelFighters[1].queuedMove = -1;
                    g_duelFighters[1].queuedAnim = DAN_Victory;
                    PlayDuelSound(S3D_Duel_PSurrender, fighters[0]);
                }
            }
            if (i == 0 && g_duelFighters[0].anim == DAN_SwordClash) {
                g_duelFighters[1].anim = DAN_SwordClash;
                g_duelFighters[1].move = -1;
                g_duelFighters[1].animTime = g_duelFighters[0].animTime;
            }

            int animTime = fighter.animTime;
            int anim = fighter.anim;
            fighter.animLength = fighters[i]->GetAnimationKeyTimeMs(anim, NULL);
            if (fighter.move == DS_Parry && fighter.animTime > fighter.animLength / 4 && other.move == DS_QuickThrust &&
                !(other.flags & DFF_Contact)) {
                fighter.animTime = fighter.animLength / 4;
            }
            int push = i != 0 ? 10 : -10;
            front = (8 - g_duelFighters[0].deckPos) * 5;
            // The sword's trail is on during the lunges and steps.
            if (anim == DAN_HighChop || anim == DAN_LowSlash || anim == DAN_HighChopMiss || anim == DAN_LowSlashMiss ||
                anim == DAN_StairsUpAdvance31 || anim == DAN_StairsUpAdvance41 || anim == DAN_StairsDownAdvance31 ||
                anim == DAN_StairsDownAdvance41) {
                SceneModel* model = fighters[i];
                if (model->m_pTrail != NULL && !model->m_pTrail->m_bOn) {
                    model->m_pTrail->Start();
                    g_pTrailList->Add(model->m_pTrail);
                }
            } else {
                FTrail* effect = fighters[i]->m_pTrail;
                if (effect != NULL && effect->m_bOn) {
                    if (effect->m_bOn) {
                        effect->m_bOn = false;
                    }
                }
            }
            if (fighter.flags & DFF_Feint) {
                int divisor = 12 - fighter.level;
                if (divisor < 3) {
                    divisor = 3;
                } else if (divisor > 13) {
                    divisor = 13;
                }
                if (animTime > fighter.animLength / divisor) {
                    if (i == 0 || other.move != DS_Idle) {
                        fighter.flags = fighter.flags | DFF_Withdrawing;
                    }
                    fighter.flags = fighter.flags & ~DFF_Feint;
                }
            }
            if (i != 0) {
                if (((g_gameFlags & GF_Practice) || (g_difficulty == 0 && !(g_hintFlags & 2))) &&
                    !(fighter.flags & DFF_Hinted) && animTime > fighter.animLength / 4) {
                    fighter.flags = fighter.flags | DFF_Hinted;
                }
            } else if (((g_gameFlags & GF_Practice) || (g_difficulty == 0 && !(g_hintFlags & 2))) &&
                       !(fighter.flags & DFF_Hinted) && fighter.anim == DAN_Idle && (other.flags & DFF_Evaded)) {
                if (other.animLength - other.animTime > rand1(other.animLength / 2)) {
                    rand();
                }
                fighter.flags = fighter.flags | DFF_Hinted;
            }

            // The moment of contact (the animation's "Contact" key, 50 ms after it; without one, three fifths in):
            // the move against the other fighter's.
            int stageSound = -1;
            int contact = fighters[i]->GetAnimationKeyTimeMs(fighter.anim, "Contact");
#ifdef PIRATES_MODERN
            if ((contact != 0 ? animTime >= contact + 50 + animPad[i]
                              : animTime > fighter.animLength * 3 / 5 + animPad[i]) &&
                !(fighter.flags & DFF_Contact) && crewResult == 0) {
#else
            if ((contact != 0 ? animTime >= contact + 50 : animTime > fighter.animLength * 3 / 5) &&
                !(fighter.flags & DFF_Contact) && crewResult == 0) {
#endif
                fighter.flags = fighter.flags | DFF_Contact;
                int otherAnim = other.anim;
                int otherAnimTime = other.animTime;
                int pushed = front;
#ifdef PIRATES_MODERN
                // How far into its animation the other fighter's answer to this lunge must be. Leniency
                // (duel/Duel.h): less for the player's answer to the opponent's lunge, and likewise for his block of a
                // chop or slash below.
                int answerFrom = GetDuelAnswerLead(other.animLength / 6, i != 0);
                int contactMove = fighter.move;
                int contactOtherMove = other.move;
                eDuelFighterFlags flagsBefore = fighter.flags;
#endif
                switch (fighter.move) {
                case DS_QuickThrust:
#ifdef PIRATES_MODERN
                    if ((other.move == DS_Parry || other.move == DS_Dodge || other.move == DS_Swing) &&
                        otherAnimTime > answerFrom && otherAnimTime < other.animLength * 4 / 5) {
#else
                    if ((other.move == DS_Parry || other.move == DS_Dodge || other.move == DS_Swing) &&
                        otherAnimTime > other.animLength / 6 && otherAnimTime < other.animLength * 4 / 5) {
#endif
                        goto blocked;
                    }
                    if (i != 0) {
                        // The player's armour turns the blow now and then.
                        int armour = g_player.specialItems[IT_Armor] + 1;
                        if (armour > 0 && rand() % armour != 0) {
                            QueuePlaySound3D(g_player.specialItems[IT_Armor] != 1 ? S3D_Duel_Armour : S3D_Duel_Vest,
                                             GetDuelFighterSoundPosition(fighter),
                                      -1, -1, -1, -1, 0, -1.0f, -1);
                            goto blocked;
                        }
                    }
                    if (other.move == DS_QuickThrust && !(other.flags & DFF_Contact) &&
                        other.animTime >= other.animLength / 2) {
                        // Both thrust at once: the swords clash.
                        fighter.anim = DAN_SwordClash;
                        fighter.animTime = 0;
                        fighter.move = -1;
                        other.anim = DAN_SwordClash;
                        other.animTime = 0;
                        other.move = -1;
                        other.flags = other.flags & ~(DFF_Feint | DFF_Missed | DFF_Withdrawing);
                        fighter.hitEffect = 0;
                        fighter.flags = fighter.flags | DFF_Blocked;
                        otherAnim = DAN_BlockedThrust;
                        if (!(g_gameFlags & GF_Paused)) {
                            QueuePlaySound3D(S3D_Duel_Klink, GetDuelFighterSoundPosition(fighter), -1, -1, -1, -1, 0,
                                             -1.0f, -1);
                        }
                        break;
                    }
                    other.anim = DAN_Hit;
                    other.animTime = 0;
                    other.move = -1;
                    other.blendAnim = DAN_Idle;
                    other.queuedAnim = -1;
                    other.queuedMove = -1;
                    other.hitEffect = 0;
                    other.flags = other.flags & ~(DFF_Feint | DFF_Missed | DFF_Withdrawing);
                    fighter.flags = fighter.flags | DFF_Landed;
                    front += i != 0 ? -5 : 5;
                    if (Sign(advantage) == (i == 0 ? 1 : -1)) {
                        advantage /= 2;
                    }
                    other.unused38 = 0;
                    g_duelAnimResults[opponentStartedAnim] = i != 0 ? 1 : -1;
                    break;
                blocked:
                    if (other.move == DS_Parry) {
                        fighter.anim = DAN_BlockedThrust;
                        fighter.move = -1;
                        fighter.flags = fighter.flags | DFF_Blocked;
                        fighter.hitEffect = 0;
                        if (i == 0) {
                            ForgetDuelAnimResults();
                        }
                    } else {
                        fighter.flags = fighter.flags | DFF_Evaded;
                    }
                    advantage += push;
                    break;
                case DS_HighChop:
                case DS_LowSlash:
                    if (other.move == DS_Dodge && fighter.move == DS_HighChop) {
                        fighter.flags = fighter.flags | DFF_Evaded;
                        if (fighter.move == DS_HighChop && other.animTime < other.animLength * 2 / 3 &&
                            g_difficulty != 0) {
                            other.anim = DAN_DodgeAttack;
                            other.move = DS_Dodge;
                            other.flags = other.flags & ~(DFF_Feint | DFF_Missed | DFF_Withdrawing);
                        } else {
                            advantage += push;
                        }
                    } else if (other.move == DS_Swing && fighter.move == DS_LowSlash) {
                        fighter.flags = fighter.flags | DFF_Evaded;
                        if (fighter.move == DS_LowSlash && other.animTime < other.animLength * 2 / 3 &&
                            g_difficulty == 0 && other.deckPos > -DUEL_DECK_END && other.deckPos < DUEL_DECK_END &&
                            abs(other.deckPos - g_duelStairsRetreatPos) > 2) {
                            other.anim = DAN_RopeSwingAttack;
                            other.move = DS_Swing;
                            other.flags = other.flags & ~(DFF_Feint | DFF_Missed | DFF_Withdrawing);
                        } else {
                            advantage += push;
                        }
#ifdef PIRATES_MODERN
                    } else if (((other.move == DS_Jump && fighter.move == DS_LowSlash) ||
                                (other.move == DS_Duck && fighter.move == DS_HighChop) ||
                                (g_difficulty == 0 && i != 0 && other.move == DS_Parry)) &&
                        otherAnimTime > answerFrom && otherAnimTime < other.animLength * 4 / 5) {
#else
                    } else if (((other.move == DS_Jump && fighter.move == DS_LowSlash) ||
                                (other.move == DS_Duck && fighter.move == DS_HighChop) ||
                                (g_difficulty == 0 && i != 0 && other.move == DS_Parry)) &&
                        otherAnimTime > other.animLength / 6 && otherAnimTime < other.animLength * 4 / 5) {
#endif
                        // Parried.
                        fighter.anim = fighter.move != DS_HighChop ? DAN_LowSlashMiss : DAN_HighChopMiss;
                        fighter.flags = fighter.flags | DFF_Missed;
                        advantage += push;
#ifdef PIRATES_MODERN
                    } else if (i == 1 && g_duelFighters[0].move == DS_Parry &&
                               g_duelFighters[0].animTime >
                                   GetDuelAnswerLead(rand1(g_duelFighters[0].animLength / 4), true)) {
#else
                    } else if (i == 1 && g_duelFighters[0].move == DS_Parry &&
                               g_duelFighters[0].animTime > rand1(g_duelFighters[0].animLength / 4)) {
#endif
                        // The player's block catches the opponent's lunge.
                        g_duelFighters[0].anim =
                            g_duelFighters[1].move != DS_HighChop ? DAN_ParryRetreatLow : DAN_ParryRetreatHigh;
                        g_duelFighters[0].flags = g_duelFighters[0].flags & ~(DFF_Feint | DFF_Missed | DFF_Withdrawing);
                        g_duelFighters[0].queuedMove = -1;
                        g_duelFighters[0].move = -1;
                        g_duelFighters[1].flags = g_duelFighters[1].flags | DFF_Landed;
                        g_duelFighters[1].anim =
                            g_duelFighters[1].move != DS_HighChop ? DAN_LowSlashOneSpace : DAN_HighChopOneSpace;
                        g_duelFighters[0].hitEffect = 0;
                        front -= 5;
                        g_duelFighters[0].unused38 = 0;
                        g_duelAnimResults[opponentStartedAnim] = 1;
                    } else {
                        // A hit.
                        other.anim = DAN_Hit;
                        other.animTime = 0;
                        other.move = -1;
                        other.blendAnim = DAN_Idle;
                        other.queuedAnim = -1;
                        other.queuedMove = -1;
                        other.hitEffect = 0;
                        other.flags = other.flags & ~(DFF_Feint | DFF_Missed | DFF_Withdrawing);
                        other.anim = fighter.move != DS_HighChop ? DAN_HitLow : DAN_HitHigh;
                        front += i != 0 ? -10 : 10;
                        if (Sign(advantage) == (i == 0 ? 1 : -1)) {
                            advantage /= 2;
                        }
                        fighter.flags = fighter.flags | DFF_Landed;
                        other.unused38 = 0;
                        // The player stumbling over something on the deck still lands it: a better hit.
                        if (i == 0 &&
                            (g_duelFighters[0].anim == DAN_BucketLow || g_duelFighters[0].anim == DAN_BucketHigh ||
                             g_duelFighters[0].anim == DAN_GaffHigh || g_duelFighters[0].anim == DAN_GaffLow)) {
                            advantage += 25;
                        }
                        g_duelAnimResults[opponentStartedAnim] = i != 0 ? 1 : -1;
                    }
                    if (fighter.flags & DFF_Missed) {
                        switch (fighter.anim) {
                        case DAN_HighChop:
                            fighter.anim = DAN_HighChopMiss;
                            break;
                        case DAN_LowSlash:
                            fighter.anim = DAN_LowSlashMiss;
                            break;
                        case DAN_GaffHigh:
                            fighter.anim = DAN_GaffHighMiss;
                            break;
                        case DAN_GaffLow:
                            fighter.anim = DAN_GaffLowMiss;
                            break;
                        case DAN_BucketHigh:
                            fighter.anim = DAN_BucketHighMiss;
                            break;
                        case DAN_BucketLow:
                            fighter.anim = DAN_BucketLowMiss;
                            break;
                        }
                        if (i == 0) {
                            ForgetDuelAnimResults();
                        }
                    }
                    break;
                case DS_Swing:
                case DS_Dodge:
                    // The riposte lands.
                    if (fighter.anim == DAN_DodgeAttack || fighter.anim == DAN_RopeSwingAttack) {
                        other.anim = DAN_Hit;
                        other.animTime = 0;
                        other.move = -1;
                        other.blendAnim = DAN_Idle;
                        other.queuedAnim = -1;
                        other.queuedMove = -1;
                        other.hitEffect = 0;
                        other.flags = other.flags & ~(DFF_Feint | DFF_Missed | DFF_Withdrawing);
                        fighter.flags = fighter.flags | DFF_Landed;
                        front += i != 0 ? -10 : 10;
                        g_duelAnimResults[opponentStartedAnim] = i != 0 ? 1 : -1;
                    }
                    break;
                case DS_Taunt:
                    if (other.move == DS_Dodge || other.move == DS_Swing || other.move == DS_Parry ||
                        other.move == DS_Idle || other.move == DS_Jump || other.move == DS_Duck ||
                        (other.flags & DFF_Missed)) {
                        advantage += i != 0 ? -20 : 20;
                    }
                    break;
                }
#ifdef PIRATES_MODERN
                {
                    int flagsSet = fighter.flags & ~flagsBefore;
                    OutputDuelRemarksF(
                        RL_Info, "contact: tick %.2f fighter %d move %d at %d ms; other move %d at %d of %d ms (answer "
                                 "from %d to %d): %s, front %d, advantage %d",
                        tickTime, i, contactMove, animTime, contactOtherMove, otherAnimTime, other.animLength,
                        answerFrom, other.animLength * 4 / 5,
                        (flagsSet & DFF_Landed)                   ? "LANDED"
                        : (flagsSet & DFF_Missed) == DFF_Missed   ? "PARRIED"
                        : (flagsSet & DFF_Blocked)                ? "BLOCKED"
                        : (flagsSet & DFF_Evaded)                 ? "EVADED"
                                                                  : "nothing",
                        front, advantage);
                    // The pad: a thump for a blow taken, a lighter one for a blow landed, a tick for one turned.
                    if (flagsSet & DFF_Landed) {
                        PulseGamepadRumble(i != 0 ? 0.8f : 0.45f, i != 0 ? 250 : 150);
                    } else if (i != 0 && (flagsSet & DFF_Missed)) {
                        PulseGamepadRumble(0.3f, 100);
                    }
                }
#endif
                if (front != pushed) {
                    // A fighter driven back onto the stairs (g_duelStairsAdvancePos behind the opponent,
                    // g_duelStairsRetreatPos behind the player): both play the stage's animations over them, on the
                    // decks the B forms after the first time.
                    int steps = (front - pushed) * 2 / 10;
                    if (i != 0) {
                        unusedMoves &= ~(1 << fighter.move);
                        if (fighter.deckPos == g_duelStairsRetreatPos - 1 && steps < 0) {
                            if (g_duelLocation == DST_ShipDeck1) {
                                stageModel->SetLightSet(2);
                                stageLightSet = 2;
                                if (!opponentTookStairs) {
                                    opponentTookStairs = true;
                                    g_duelFighters[0].anim = DAN_StairsDownRetreat15;
                                    g_duelFighters[1].anim = DAN_StairsDownAdvance31;
                                } else {
                                    g_duelFighters[0].anim = DAN_StairsDownRetreat15B;
                                    g_duelFighters[1].anim = DAN_StairsDownAdvance31B;
                                }
                                other.move = -1;
                                other.animTime = 0;
                                fighter.move = -1;
                                fighter.animTime = 0;
                                g_duelFighters[1].deckPos += 2;
                            }
                            if (g_duelLocation == DST_ShipDeck3) {
                                if (!opponentTookStairs) {
                                    opponentTookStairs = true;
                                    g_duelFighters[0].anim = DAN_StairsUpRetreat15;
                                    g_duelFighters[1].anim = DAN_StairsUpAdvance31;
                                } else {
                                    g_duelFighters[0].anim = DAN_StairsUpRetreat15B;
                                    g_duelFighters[1].anim = DAN_StairsUpAdvance31B;
                                }
                                other.move = -1;
                                other.animTime = 0;
                                fighter.move = -1;
                                fighter.animTime = 0;
                                g_duelFighters[1].deckPos += 2;
                            } else if (g_duelLocation == DST_Tavern && !(g_duelFighters[0].flags & DFF_Raised)) {
                                fighter.anim = DAN_TavernUpstairsNear;
                                other.anim = DAN_TavernUpstairsNear;
                                fighter.move = -1;
                                other.move = -1;
                                fighter.animTime = 0;
                                other.animTime = 0;
                                fighter.blendAnim = DAN_Idle;
                                other.blendAnim = DAN_Idle;
                                fighter.queuedMove = -1;
                                other.queuedMove = -1;
                                fighter.queuedAnim = -1;
                                other.queuedAnim = -1;
                                stageSound = S2D_Duel_TavDuelUpstairs;
                                otherAnim = fighter.anim;
                            }
                            other.move = -1;
                            other.animTime = 0;
                        }
                        if (fighter.deckPos == g_duelStairsRetreatPos - 2 && steps < -1) {
                            if (g_duelLocation == DST_ShipDeck1) {
                                stageModel->SetLightSet(2);
                                stageLightSet = 2;
                                if (!opponentTookStairs) {
                                    opponentTookStairs = true;
                                    g_duelFighters[0].anim = DAN_StairsDownRetreat25;
                                    g_duelFighters[1].anim = DAN_StairsDownAdvance41;
                                } else {
                                    g_duelFighters[0].anim = DAN_StairsDownRetreat25B;
                                    g_duelFighters[1].anim = DAN_StairsDownAdvance41B;
                                }
                                other.move = -1;
                                other.animTime = 0;
                                fighter.move = -1;
                                fighter.animTime = 0;
                                g_duelFighters[1].deckPos += 2;
                            }
                            if (g_duelLocation == DST_ShipDeck3) {
                                if (!opponentTookStairs) {
                                    opponentTookStairs = true;
                                    g_duelFighters[0].anim = DAN_StairsUpRetreat25;
                                    g_duelFighters[1].anim = DAN_StairsUpAdvance41;
                                } else {
                                    g_duelFighters[0].anim = DAN_StairsUpRetreat25B;
                                    g_duelFighters[1].anim = DAN_StairsUpAdvance41B;
                                }
                                other.move = -1;
                                other.animTime = 0;
                                fighter.move = -1;
                                fighter.animTime = 0;
                                g_duelFighters[1].deckPos += 2;
                            } else if (g_duelLocation == DST_Tavern && !(g_duelFighters[0].flags & DFF_Raised)) {
                                fighter.anim = DAN_TavernUpstairsFar;
                                other.anim = DAN_TavernUpstairsFar;
                                fighter.move = -1;
                                other.move = -1;
                                fighter.animTime = 0;
                                other.animTime = 0;
                                fighter.blendAnim = DAN_Idle;
                                other.blendAnim = DAN_Idle;
                                fighter.queuedMove = -1;
                                other.queuedMove = -1;
                                fighter.queuedAnim = -1;
                                other.queuedAnim = -1;
                                stageSound = S2D_Duel_TavDuelUpstairs;
                                otherAnim = fighter.anim;
                            }
                            other.move = -1;
                            other.animTime = 0;
                        }
                    } else {
                        if (fighter.deckPos == g_duelStairsAdvancePos && steps > 0) {
                            if (g_duelLocation == DST_ShipDeck1) {
                                stageModel->SetLightSet(2);
                                stageLightSet = 2;
                                if (!playerTookStairs) {
                                    playerTookStairs = true;
                                    g_duelFighters[0].anim = DAN_StairsUpAdvance31;
                                    g_duelFighters[1].anim = DAN_StairsUpRetreat15;
                                } else {
                                    g_duelFighters[0].anim = DAN_StairsUpAdvance31B;
                                    g_duelFighters[1].anim = DAN_StairsUpRetreat15B;
                                }
                                other.move = -1;
                                other.animTime = 0;
                                fighter.move = -1;
                                fighter.animTime = 0;
                                g_duelFighters[0].deckPos -= 2;
                            }
                            if (g_duelLocation == DST_ShipDeck3) {
                                if (!playerTookStairs) {
                                    playerTookStairs = true;
                                    g_duelFighters[0].anim = DAN_StairsDownAdvance31;
                                    g_duelFighters[1].anim = DAN_StairsDownRetreat15;
                                } else {
                                    g_duelFighters[0].anim = DAN_StairsDownAdvance31B;
                                    g_duelFighters[1].anim = DAN_StairsDownRetreat25B;
                                }
                                other.move = -1;
                                other.animTime = 0;
                                fighter.move = -1;
                                fighter.animTime = 0;
                                g_duelFighters[0].deckPos -= 2;
                            } else if (g_duelLocation == DST_Tavern && (g_duelFighters[0].flags & DFF_Raised)) {
                                if (g_duelStageEvents & DSE_RailingBroken) {
                                    fighter.anim = DAN_TavernFallsBNear;
                                    other.anim = DAN_TavernFallsBNear;
                                    stageSound = S2D_Duel_TavDuelEnemyFallsAlt;
                                } else {
                                    fighter.anim = DAN_TavernFallsANear;
                                    other.anim = DAN_TavernFallsANear;
                                    stageSound = S2D_Duel_TavDuelEnemyFalls;
                                }
                                fighter.move = -1;
                                other.move = -1;
                                fighter.animTime = 0;
                                other.animTime = 0;
                                fighter.blendAnim = DAN_Idle;
                                other.blendAnim = DAN_Idle;
                                fighter.queuedMove = -1;
                                other.queuedMove = -1;
                                fighter.queuedAnim = -1;
                                other.queuedAnim = -1;
                                otherAnim = fighter.anim;
                                g_duelStageEvents |= DSE_RailingBroken;
                            }
                            other.move = -1;
                        }
                        if (fighter.deckPos == g_duelStairsAdvancePos + 1 && steps > 1) {
                            if (g_duelLocation == DST_ShipDeck1) {
                                stageModel->SetLightSet(2);
                                stageLightSet = 2;
                                if (!playerTookStairs) {
                                    playerTookStairs = true;
                                    g_duelFighters[0].anim = DAN_StairsUpAdvance41;
                                    g_duelFighters[1].anim = DAN_StairsUpRetreat25;
                                } else {
                                    g_duelFighters[0].anim = DAN_StairsUpAdvance41B;
                                    g_duelFighters[1].anim = DAN_StairsUpRetreat25B;
                                }
                                other.move = -1;
                                other.animTime = 0;
                                fighter.move = -1;
                                fighter.animTime = 0;
                                g_duelFighters[0].deckPos -= 2;
                            }
                            if (g_duelLocation == DST_ShipDeck3) {
                                if (!playerTookStairs) {
                                    playerTookStairs = true;
                                    g_duelFighters[0].anim = DAN_StairsDownAdvance41;
                                    g_duelFighters[1].anim = DAN_StairsDownRetreat25;
                                } else {
                                    g_duelFighters[0].anim = DAN_StairsDownAdvance41B;
                                    g_duelFighters[1].anim = DAN_StairsDownRetreat15B;
                                }
                                other.move = -1;
                                other.animTime = 0;
                                fighter.move = -1;
                                fighter.animTime = 0;
                                g_duelFighters[0].deckPos -= 2;
                            } else if (g_duelLocation == DST_Tavern && (g_duelFighters[0].flags & DFF_Raised)) {
                                if (g_duelStageEvents & DSE_RailingBroken) {
                                    fighter.anim = DAN_TavernFallsBNear;
                                    other.anim = DAN_TavernFallsBNear;
                                    stageSound = S2D_Duel_TavDuelEnemyFallsAlt;
                                } else {
                                    fighter.anim = DAN_TavernFallsANear;
                                    other.anim = DAN_TavernFallsANear;
                                    stageSound = S2D_Duel_TavDuelEnemyFalls;
                                }
                                fighter.move = -1;
                                other.move = -1;
                                fighter.animTime = 0;
                                other.animTime = 0;
                                fighter.blendAnim = DAN_Idle;
                                other.blendAnim = DAN_Idle;
                                fighter.queuedMove = -1;
                                other.queuedMove = -1;
                                fighter.queuedAnim = -1;
                                other.queuedAnim = -1;
                                otherAnim = fighter.anim;
                                g_duelStageEvents |= DSE_RailingBroken;
                            }
                            other.move = -1;
                        }
                    }
                }
                if (other.anim != otherAnim && other.anim != DAN_SwordClash) {
                    // The other fighter's animation was broken off: remember it, and whether it stood raised.
                    other.blendAnim = otherAnim;
                    other.blendAnimTime = otherAnimTime;
                    switch (otherAnim) {
                    case DAN_StairsDownAdvance31:
                    case DAN_StairsDownAdvance41:
                    case DAN_StairsDownRetreat25:
                    case DAN_StairsDownRetreat15:
                    case DAN_StairsDownAdvance31B:
                    case DAN_StairsDownAdvance41B:
                    case DAN_StairsDownRetreat15B:
                    case DAN_StairsDownRetreat25B:
                    case DAN_TavernFallsANear:
                    case DAN_TavernFallsAFar:
                    case DAN_TavernFallsBNear:
                    case DAN_TavernFallsBFar:
                        other.flags = other.flags & ~DFF_Raised;
                        break;
                    case DAN_StairsUpAdvance31:
                    case DAN_StairsUpAdvance41:
                    case DAN_StairsUpRetreat15:
                    case DAN_StairsUpRetreat25:
                    case DAN_StairsUpAdvance31B:
                    case DAN_StairsUpAdvance41B:
                    case DAN_StairsUpRetreat15B:
                    case DAN_StairsUpRetreat25B:
                    case DAN_TavernUpstairsNear:
                    case DAN_TavernUpstairsFar:
                        other.flags = other.flags | DFF_Raised;
                        break;
                    }
                    // The player has driven the opponent back all the way: the duel is won. The guest's duel is
                    // decided by the host (Phase 2b task 3), so it does not end here on its own.
#ifdef PIRATES_PVP
                    if (i == 0 && front >= 80 && !g_duelNetGuest) {
#else
                    if (i == 0 && front >= 80) {
#endif
                        if (!g_bDuelOpponentSurrenders) {
                            crewResult = 1;
#ifdef PIRATES_PVP
                            // As above: the decision goes out before the victory scene plays inline (this path leaves
                            // the loop, so the per-tick DUELEND cannot fire).
                            if (g_duelNetHost) {
                                Net_SendDuelEnd(crewResult, g_duelFighters[0].crew, g_duelFighters[1].crew, tick);
                            }
#endif
                            if (!(g_gameFlags & GF_Practice)) {
                                if (g_duelIntro == DUEL_INTRO_RAMPARTS) {
                                    SceneModelPtr uberSword = new SceneModel(g_spCutsceneRoot, "uber_sword.kfm", 0, 0,
                                                                             0, 0, -1, 0, 0, 0, 0, 0);
                                    PlayDuelVictory(winCameraModel, stageModel, uberSword, smoke, fighters, crew, props,
                                                    duelProps, options);
                                } else {
                                    PlayDuelVictory(winCameraModel, stageModel, tavernInterface, smoke, fighters, crew,
                                                    props, duelProps, options);
                                }
                            }
                            goto duelOver;
                        }
                        g_duelFighters[1].flags = g_duelFighters[1].flags | DFF_FightOver;
                        g_duelFighters[0].flags = g_duelFighters[0].flags | DFF_FightOver;
                        g_duelFighters[1].anim = DAN_Surrender;
                        g_duelFighters[1].animTime = 0;
                        g_duelFighters[0].anim = DAN_Victory;
                        g_duelFighters[0].animTime = 0;
                        crewResult = 1;
                        PlayDuelSound(g_duelOpponentSounds * DUEL_SOUND_OPPONENT_SET + DUEL_SOUND_OPPONENT_SURRENDER,
                                      fighters[1]);
                    }
                }
            }
#ifdef PIRATES_MODERN
            if (animTime >= fighter.animLength + animPad[i]) {
#else
            if (animTime >= fighter.animLength) {
#endif
                if (crewResult != 0 && (fighter.flags & DFF_FightOver)) {
                    // The crews' fight is over: the winner cheers (twice, for the player, before the duel ends), the
                    // loser hangs his head.
                    if (i == 0 ? crewResult == 1 : crewResult == -1) {
                        anim = DAN_VictoryIdle;
                    } else {
                        anim = DAN_SurrenderIdle;
                    }
                    if (fighter.anim == anim) {
                        if (anim == DAN_VictoryIdle && ++cheers >= 2) {
                            if (g_bDuelOpponentSurrenders) {
                                if (crewResult == 1) {
                                    if (options != NULL && options->text1.Length() != 0) {
                                        unsigned int savedFlags = g_gameFlags;
                                        strcpy(g_strBuffer, options->text1.m_chars);
                                        g_gameFlags &= ~GF_InTownScene;
                                        options->victoryChoice = ShowMessageBox(g_hudWidth / 16, g_hudHeight / 10,
                                                                               "snap", 0, -1, NULL, NULL, -1, 0, 0);
                                        g_gameFlags = savedFlags;
                                        goto duelOver;
                                    }
                                } else if (crewResult == -1 && options != NULL && options->text2.Length() != 0) {
                                    unsigned int savedFlags = g_gameFlags;
                                    strcpy(g_strBuffer, options->text2.m_chars);
                                    g_gameFlags &= ~GF_InTownScene;
                                    options->victoryChoice = ShowMessageBox(g_hudWidth / 16, g_hudHeight / 10,
                                                                           "snap", 0, -1, NULL, NULL, -1, 0, 0);
                                    g_gameFlags = savedFlags;
                                    goto duelOver;
                                }
                            }
                            done = 1;
                        }
                    } else if (i == 0) {
                        if (crewResult == 1) {
                            PlayDuelSound(S3D_Duel_PVictory, fighters[0]);
                        }
                    } else if (crewResult == -1) {
                        PlayDuelSound(g_duelOpponentSounds * DUEL_SOUND_OPPONENT_SET + DUEL_SOUND_OPPONENT_VICTORY,
                                      fighters[i]);
                    }
                    fighter.anim = anim;
                } else {
                    // The animation is over: the steps it took move the fighter along the deck.
                    int shift = 0;
                    switch (anim) {
                    case DAN_ParryRetreatLow:
                    case DAN_Hit:
                    case DAN_ParryRetreatHigh:
                    case DAN_StairsDownRetreat15:
                    case DAN_StairsUpRetreat15:
                    case DAN_StairsUpRetreat15B:
                    case DAN_StairsDownRetreat15B:
                        shift = -g_duelStepLength;
                        break;
                    case DAN_HitLow:
                    case DAN_HitHigh:
                    case DAN_StairsDownRetreat25:
                    case DAN_StairsUpRetreat25:
                    case DAN_StairsUpRetreat25B:
                    case DAN_StairsDownRetreat25B:
                        shift = -g_duelStepLength * 2;
                        break;
                    case DAN_RopeSwingAttack:
                    case DAN_DodgeAttack:
                        shift = g_duelStepLength;
                        break;
                    }
                    fighter.x += i == 0 ? -shift : shift;
                    fighter.deckPos += i == 0 ? -(shift / g_duelStepLength) : shift / g_duelStepLength;
                    // Driven back with the last man of his crew: the crews' fight is lost. The guest's crews' fight
                    // is the host's decision (Phase 2b task 3), so it does not decide it here.
#ifdef PIRATES_PVP
                    if (shift < 0 && fighter.crew == 1 && !g_duelNetGuest) {
#else
                    if (shift < 0 && fighter.crew == 1) {
#endif
                        fighter.move = DS_Idle;
                        fighter.anim = DAN_Idle;
                        fighter.queuedMove = DS_Idle;
                        fighter.queuedAnim = DAN_Idle;
                        crewResult = i != 0 ? 1 : -1;
                        if (i == 0) {
                            g_duelFighters[1].queuedMove = DS_Idle;
                            g_duelFighters[1].queuedAnim = DAN_Idle;
                            if (crewResult != 0 && fighter.deckPos <= 4) {
                                if (other.flags & DFF_Raised) {
                                    fighter.flags = fighter.flags | DFF_Raised;
                                } else {
                                    fighter.flags = fighter.flags & ~DFF_Raised;
                                }
                            }
                        } else if (crewResult != 0 && fighter.deckPos >= -4) {
                            if (other.flags & DFF_Raised) {
                                fighter.flags = fighter.flags | DFF_Raised;
                            } else {
                                fighter.flags = fighter.flags & ~DFF_Raised;
                            }
                        }
                    }
                    int advance = 0;
                    switch (fighter.move) {
                    case DS_HighChop:
                        advance = ((fighter.anim != DAN_HighChopOneSpace) + 1) * g_duelStepLength;
                        break;
                    case DS_LowSlash:
                        advance = ((fighter.anim != DAN_LowSlashOneSpace) + 1) * g_duelStepLength;
                        break;
                    case DS_QuickThrust:
                    case DUEL_MOVE_STEP_FORWARD:
                        advance = g_duelStepLength;
                        break;
                    case DUEL_MOVE_STEP_BACK:
                        advance = -g_duelStepLength;
                        break;
                    }
                    if (!(fighter.flags & DFF_Missed)) {
                        fighter.x += i == 0 ? -advance : advance;
                        fighter.deckPos += i == 0 ? -(advance / g_duelStepLength) : advance / g_duelStepLength;
                    }
                    // The animations that end off the stage's raised part (DFF_Raised) and those that end on it.
                    switch (fighter.anim) {
                    case DAN_StairsDownAdvance31:
                    case DAN_StairsDownAdvance41:
                    case DAN_StairsDownRetreat25:
                    case DAN_StairsDownRetreat15:
                    case DAN_StairsDownAdvance31B:
                    case DAN_StairsDownAdvance41B:
                    case DAN_StairsDownRetreat15B:
                    case DAN_StairsDownRetreat25B:
                    case DAN_TavernFallsANear:
                    case DAN_TavernFallsAFar:
                    case DAN_TavernFallsBNear:
                    case DAN_TavernFallsBFar:
                        fighter.flags = fighter.flags & ~DFF_Raised;
                        if (g_duelLocation == DST_ShipDeck1) {
                            fighter.deckPos = g_duelStairsRetreatPos;
                        } else if (g_duelLocation == DST_ShipDeck3) {
                            fighter.deckPos = g_duelStairsRetreatPos - 2;
                        }
                        break;
                    case DAN_StairsUpAdvance31:
                    case DAN_StairsUpAdvance41:
                    case DAN_StairsUpRetreat15:
                    case DAN_StairsUpRetreat25:
                    case DAN_StairsUpAdvance31B:
                    case DAN_StairsUpAdvance41B:
                    case DAN_StairsUpRetreat15B:
                    case DAN_StairsUpRetreat25B:
                    case DAN_TavernUpstairsNear:
                    case DAN_TavernUpstairsFar:
                        fighter.flags = fighter.flags | DFF_Raised;
                        if (g_duelLocation == DST_ShipDeck1) {
                            fighter.deckPos = g_duelStairsRetreatPos - 2;
                        } else if (g_duelLocation == DST_ShipDeck3) {
                            fighter.deckPos = g_duelStairsRetreatPos;
                        }
                        if (i == 0 && g_duelLocation == DST_Tavern) {
                            int placement = 2 - ((g_duelFighters[0].flags & DFF_Raised) != 0);
                            if (placement != g_duelStagePlacement) {
                                cameraTime = -1;
                            }
                            g_duelStagePlacement = placement;
                        }
                        break;
                    }
                    if ((g_duelLocation == DST_ShipDeck1 &&
                         (anim == DAN_StairsUpRetreat15 || anim == DAN_StairsUpRetreat25 ||
                          anim == DAN_StairsDownRetreat15 || anim == DAN_StairsDownRetreat25)) ||
                        anim == DAN_StairsUpRetreat15B || anim == DAN_StairsUpRetreat25B ||
                        anim == DAN_StairsDownRetreat15B || anim == DAN_StairsDownRetreat25B) {
                        stageLightSet = 1;
                        stageModel->SetLightSet(1);
                    }
                    fighter.anim = DAN_Idle;
                    anim = DAN_Idle;
                    fighter.move = DS_Idle;
                }
                fighter.flags = fighter.flags & ~(DFF_Landed | DFF_Missed);
                fighter.animTime = 0;
            }

#ifdef PIRATES_PVP
            // The guest draws the host's state, not its own (divergent) simulation: re-apply it here, after the local
            // hit detection and before the draw, so the fighter is drawn as the host has it. The local sim above still
            // ran -- its moves, hits and animation steps are discarded by this -- but the guest's duel is decided by
            // the host alone (it ends on DUELEND, and its crew fight never decides locally).
            if (g_duelNetGuest && netHaveState) {
                const NetDuelFighterState& hs = netFs[1 - i];
                fighter.anim = (int)hs.anim;
                if (fighters[i]->GetAnimationKeyTimeMs(fighter.anim, NULL) == 0) {
                    fighter.anim = DAN_Idle; // the host's anim is not in this model's .kfm; same fallback as the apply
                }
                anim = fighter.anim;
                fighter.animTime = hs.animTime;
                fighter.move = (int)hs.move;
                fighter.deckPos = -hs.deckPos; // the slots' deckPos signs run opposite; same negation as the apply above
                fighter.flags = (eDuelFighterFlags)hs.flags;
                fighter.crew = (int)hs.crew;
            }
#endif
            // The fighter drawn where he stands.
            animTime = fighter.animTime;
#ifdef PIRATES_MODERN
            // Drawn at most at the animation's last millisecond: the end is taken a little past it (animPad).
            int drawTime = animTime < fighter.animLength ? animTime : fighter.animLength - 1;
#else
            int drawTime = animTime;
#endif
            fighter.x = fighter.deckPos * g_duelStepLength;
            fighter.x += (i != 0 ? DUEL_OPPONENT_X : DUEL_PLAYER_X) + g_duelStepLength;
            if (fighter.flags & DFF_Raised) {
                fighter.x -= g_duelRaisedShiftX;
            }
            if (g_duelLocation == DST_GardenFountain) {
                // Round the fountain: a deck position is a fortieth of a turn.
                int radius = g_duelFountainRadius;
                int quarter = i == 0 ? 2 : -2;
                fighter.x = SafeGetAxisAlignedDistance((fighter.deckPos + quarter) * DUEL_FOUNTAIN_STEP_ANGLE, radius);
                fighter.y = radius - SafeGetAxisAlignedDistance(
                                         (fighter.deckPos + quarter) * DUEL_FOUNTAIN_STEP_ANGLE + ANGLE_QUARTER_TURN,
                                         radius);
                int heading = i != 0 ? ANGLE_THREE_QUARTER_TURN : ANGLE_QUARTER_TURN;
                int shift = 0;
                switch (fighter.anim) {
                case DAN_ParryRetreatLow:
                case DAN_Hit:
                case DAN_ParryRetreatHigh:
                    shift = -g_duelStepLength;
                    break;
                case DAN_HitLow:
                case DAN_HitHigh:
                    shift = -g_duelStepLength * 2;
                    break;
                case DAN_RopeSwingAttack:
                case DAN_DodgeAttack:
                    shift = g_duelStepLength;
                    break;
                }
                if (shift == 0) {
                    switch (fighter.move) {
                    case DS_HighChop:
                        shift = ((fighter.anim != DAN_HighChopOneSpace) + 1) * g_duelStepLength;
                        break;
                    case DS_LowSlash:
                        shift = ((fighter.anim != DAN_LowSlashOneSpace) + 1) * g_duelStepLength;
                        break;
                    case DS_QuickThrust:
                    case DUEL_MOVE_STEP_FORWARD:
                        shift = g_duelStepLength;
                        break;
                    case DUEL_MOVE_STEP_BACK:
                        shift = -g_duelStepLength;
                        break;
                    }
                }
                if (shift > 0) {
                    heading += (i == 0 ? 1 : -1) * -0x2aaaaaa;
                } else {
                    heading += ANGLE_QUARTER_TURN / g_duelStepLength / 4 * (i != 0 ? -shift : shift);
                }
                heading += fighter.deckPos * -DUEL_FOUNTAIN_STEP_ANGLE;
                SceneModel* model = fighters[i];
                int z = ((fighter.flags & DFF_Raised) ? g_duelRaisedHeight : 0) + g_duelWaterLevel;
                if (model != NULL) {
                    model->m_bLightsScene = true;
                    DrawModelAt(model, fighter.x, fighter.y, z, heading, 0, 0, anim, drawTime, 100);
                }
                if ((g_duelAnims[anim].flags & DAF_Prop) &&
                    (fighter.move != DS_Swing || g_duelLocation != DST_GardenFountain)) {
                    DrawModelAt(duelProps[i], fighter.x, fighter.y,
                                ((fighter.flags & DFF_Raised) ? g_duelRaisedHeight : 0) + g_duelWaterLevel, heading, 0,
                                0, anim, drawTime, 100);
                }
            } else if (fighter.anim < DAN_StageFirst) {
                SceneModel* model = fighters[i];
                int z = ((fighter.flags & DFF_Raised) ? g_duelRaisedHeight : 0) + g_duelWaterLevel;
                if (model != NULL) {
                    model->m_bLightsScene = true;
                    DrawModelAt(model, fighter.x, fighter.y, z, i != 0 ? ANGLE_THREE_QUARTER_TURN : ANGLE_QUARTER_TURN,
                                0, 0, fighter.anim, drawTime, 100);
                }
                bool noProps = false;
                if ((fighter.move == DS_Swing || fighter.anim == DAN_RopeSwingAttack ||
                     fighter.anim == DAN_RopeSwing) &&
                    (g_duelLocation == DST_Tavern || g_duelLocation == DST_GardenPool ||
                     g_duelLocation == DST_Ramparts)) {
                    noProps = true;
                }
                if ((g_duelAnims[anim].flags & DAF_Prop) && !noProps) {
                    DrawModelAt(duelProps[i], fighter.x, fighter.y,
                                ((fighter.flags & DFF_Raised) ? g_duelRaisedHeight : 0) + g_duelWaterLevel,
                                i != 0 ? ANGLE_THREE_QUARTER_TURN : ANGLE_QUARTER_TURN, 0, 0, fighter.anim, drawTime,
                                100);
                }
            } else {
                // The tavern's own animations (both fighters at the stage's placement).
                const DuelStagePlacement& place = g_duelStagePlacements[g_duelStagePlacement];
                SceneModel* model = fighters[i];
                int heading = ANGLE_DEGREES(place.heading);
                if (model != NULL) {
                    model->m_bLightsScene = true;
                    DrawModelAt(model, place.x, place.y, place.z + g_duelWaterLevel, heading, 0, 0, fighter.anim,
                                 drawTime, 100);
                }
                if (stageSound != -1) {
                    QueuePlaySound2D(stageSound, -1, -1, -1, NULL, -1.0f, -1);
                }
            }
            // Dizzy: the player while the advantage is the opponent's, the opponent while it is clearly the player's.
            if (i == 0 ? shownAdvantage < 0 : shownAdvantage > 10) {
                NiPoint3 dizzyPoint;
                dizzyPoint = GetNodePosition(fighters[i], "fx_dummy_dizzy_fx");
                if (dizzyPoint != NiPoint3::ZERO) {
#ifdef PIRATES_MODERN
                    SceneModel* drawn = DrawModelAt(dizzy, 0, 0, 0, 0, 0, 0, 0, g_currentScaledInputLogTimeMs, 100);
#else
                    SceneModel* drawn = DrawModelAt(dizzy, 0, 0, 0, 0, 0, 0, 0,
                                                     (int)(g_currentScaledInputLogTimeSecs * 1000.0f), 100);
#endif
                    drawn->GetRoot()->SetTranslate(dizzyPoint);
                    int opacity = abs(shownAdvantage - 10) * 3;
                    if (opacity < 0) {
                        opacity = 0;
                    } else if (opacity > 100) {
                        opacity = 100;
                    }
                    drawn->SetOpacity(opacity, 0);
                }
            }
            if (fighter.hitEffect != -1) {
                if (!(fighter.flags & DFF_Missed)) {
                    PlayEffectAtNode(fighters[i ^ 1], "fx_dummy_sword_hit_thrust", swordHit,
                                     (int)(swordHit->m_duration * 1000.0f), 100, 100);
                }
                fighter.hitEffect = -1;
            }
            if (i == 0) {
                for (int k = 1; k < 16; k++) {
                    if (deckObstacles[k] != 0) {
                        int x = (k - 7) * g_duelStepLength + 30;
                        if (k < g_duelStairsRetreatPos + 8) {
                            x -= g_duelRaisedShiftX;
                        }
                        DrawModelAt(groundProps[deckObstacles[k]], x, g_duelFighters[0].y,
                                    (k < g_duelStairsRetreatPos + 8 ? g_duelRaisedHeight : 0) + g_duelWaterLevel,
                                    ANGLE_QUARTER_TURN, 0, 0, -1, 0, 100);
                    }
                }
            }
            // The broken-off animation fades out over the first 300 ms of the new one.
            if (fighter.blendAnim != DAN_Idle) {
                int weight = animTime / 3;
                int length = fighters[i]->GetAnimationDurationMs(fighter.blendAnim);
                if (weight < 100 && fighter.blendAnimTime + animTime < length) {
                    fighters[i]
                        ->SetAnimationTime(fighter.blendAnim, fighter.blendAnimTime + animTime)
                        ->BlendAnimation(anim, animTime, weight);
                } else {
                    fighter.blendAnim = DAN_Idle;
                }
            }
            // Where the player can click the fighter: three bands, head to feet.
            int screenX;
            int screenY;
            WorldToScreen(fighter.x, fighter.y,
                          ((fighter.flags & DFF_Raised) ? g_duelRaisedHeight : 0) + g_duelWaterLevel, &screenX,
                          &screenY);
            int bands = i != 0 ? 10 : 8;
            int bandHeight = g_hudHeight * 2 / bands;
            int bandLeft = screenX - g_hudWidth / 8;
            int region = i * 3;
            AddClickRegionSized(region, bandLeft, screenY - g_hudHeight / bands, g_hudWidth / 4, bandHeight);
            AddClickRegionSized(region + 1, bandLeft, screenY - g_hudHeight * 3 / bands, g_hudWidth / 4,
                                bandHeight);
            AddClickRegionSized(region + 2, bandLeft, screenY - g_hudHeight * 5 / bands, g_hudWidth / 4,
                                bandHeight);

            // How far the animation runs this frame: the fighter's level and the player's age and equipment, the
            // crews, the weapons and the advantage.
            int speed = dt;
            if (crewResult == 0) {
                if (i != 0) {
                    speed = level - 2;
                } else {
                    speed = playerLevel - GetAgeLevel();
                }
                speed += dt - 3;
                if (i != 0 && (g_duelFighters[0].anim == DAN_Hit || g_duelFighters[0].anim == DAN_HitHigh ||
                               g_duelFighters[0].anim == DAN_HitLow)) {
                    speed = dt - 3;
                }
                int least = speed;
                if (i == 0) {
                    speed += g_player.specialItems[IT_FencingShirt] + g_player.specialItems[IT_Swords];
                }
                if (fighter.move == DS_QuickThrust) {
                    if (speed < least) {
                        speed = least;
                    }
                    if (speed > least + 4 - g_difficulty) {
                        speed = least + 4 - g_difficulty;
                    }
                }
                if (other.move == DS_Swing || other.move == DS_Dodge) {
                    if (i != 0 && speed > dt) {
                        speed = dt;
                    }
                } else if ((other.crew == 1 && fighter.crew > 1) || fighter.move == g_enemySpecialMove) {
                    speed += speed / 3;
                }
                if (fighter.crew == 1) {
                    speed += speed / -3;
                }
                if (i == 0 && (g_duelFighters[0].move == DS_Swing || g_duelFighters[0].move == DS_Dodge) &&
                    speed < dt) {
                    speed = dt;
                }
            }
            if (g_duelTwoPlayers) {
                speed = dt;
            }
            if (g_duelCameraSpinDegrees != -1) {
                speed = 1;
            }
            if (g_gameFlags & GF_Paused) {
                speed = 0;
            }
            int current = fighter.anim;
            if (!(g_duelAnims[current].flags & DAF_Stairs) && current <= DAN_StageFirst) {
                if (current != DAN_Hit && current != DAN_HitHigh && current != DAN_HitLow &&
                    current != DAN_ParryRetreatHigh && current != DAN_ParryRetreatLow && current != DAN_Duck &&
                    current != DAN_Jump && i != 0 && (other.move != DS_Jump || fighter.move != DS_LowSlash) &&
                    (other.move != DS_Duck || fighter.move != DS_HighChop) && other.crew > 1) {
                    speed = (100 - shownAdvantage) * speed / 100;
                }
            } else {
                speed = dt * 3 / 2;
            }
            if (speed < dt * 2 / 3) {
                speed = dt * 2 / 3;
            }
            if (current > DAN_StageFirst) {
                speed = dt * 5 / 4;
            }
            if (fighter.flags & DFF_Withdrawing) {
                // Running the animation backwards to the guard.
#ifdef PIRATES_MODERN
                double back = animTime + animCarry[i] - speed * 2 * ticks;
                fighter.animTime = (int)floor(back);
                animCarry[i] = back - fighter.animTime;
#else
                fighter.animTime = animTime - speed * 2;
#endif
                if (fighter.animTime <= 0) {
                    fighter.animTime = 0;
                    fighter.move = DS_Idle;
                    fighter.anim = DAN_Idle;
                    fighter.flags = fighter.flags & ~DFF_Withdrawing;
                }
                continue;
            }
            // A parry held against the lunge slows down once it is a third in.
            if (fighter.move == DS_Duck && fighter.animTime > fighter.animLength / 3 && other.move == DS_HighChop &&
                !(other.flags & DFF_Contact)) {
                speed /= 3;
            }
            if (fighter.move == DS_Jump && fighter.animTime > fighter.animLength / 3 && other.move == DS_LowSlash &&
                !(other.flags & DFF_Contact)) {
                speed /= 3;
            }
            fighter.animTime = animTime + speed * 2;
            if ((fighter.move == DS_HighChop || fighter.move == DS_LowSlash || fighter.move == DS_QuickThrust) &&
                animTime > fighter.animLength / 3) {
                fighter.animTime += speed;
            }
            // The weapons: the rapier lunges quicker and parries slower, the cutlass the other way round.
            if ((fighter.move == DS_HighChop || fighter.move == DS_LowSlash || fighter.move == DS_QuickThrust) &&
                animTime <= fighter.animLength / 3) {
                int weapon = g_duelWeapons[i];
                if (weapon == DW_Rapier) {
                    fighter.animTime += speed;
                }
                if (weapon == DW_Cutlass) {
                    fighter.animTime -= speed / 2;
                }
            }
            if ((fighter.move == DS_Jump || fighter.move == DS_Duck || fighter.move == DS_Parry) &&
                animTime <= fighter.animLength / 3) {
                int weapon = g_duelWeapons[i];
                if (weapon == DW_Rapier) {
                    fighter.animTime -= speed / 2;
                }
                if (weapon == DW_Cutlass) {
                    fighter.animTime += speed;
                }
            }
            if (fighter.anim == DAN_Hit || fighter.anim == DAN_HitHigh || fighter.anim == DAN_HitLow) {
                fighter.animTime += speed;
            }
            if ((fighter.move == DS_Swing || fighter.move == DS_Dodge) && animTime < fighter.animLength / 2) {
                fighter.animTime += speed;
            }
            if ((i == 0 || g_duelTwoPlayers || g_difficulty == 4) &&
                (fighter.move == DS_HighChop || fighter.move == DS_LowSlash) && animTime < fighter.animLength / 3) {
                fighter.animTime += speed;
            }
            if ((i == 0 || g_duelTwoPlayers || (g_difficulty == 4 && fighter.deckPos < -2)) &&
                fighter.move == DS_QuickThrust && animTime < fighter.animLength / 4) {
                fighter.animTime += speed * 2;
            }
            if (fighter.move == DS_Swing && animTime < fighter.animLength / 4) {
                fighter.animTime += speed * 2;
            }
            if (fighter.anim == DAN_BlockedThrust && fighter.animTime > fighter.animLength - 500) {
                fighter.animTime -= speed / 2;
            }
            if (fighter.anim == DAN_TauntMoveForward || fighter.anim == DAN_TauntMoveBackward ||
                fighter.anim == DAN_Hit) {
                fighter.animTime += speed;
            }
#ifdef PIRATES_MODERN
            // The step above is a tick's at 32 Hz: scaled to the frame, its fraction carried. The contact and the end
            // were seen on the first tick past them, on average half a tick's step late; animPad keeps that lateness
            // at any frame rate (half of what this frame's step falls short of a tick's; 0 at 32 Hz).
            {
                int step = fighter.animTime - animTime;
                double exact = animTime + animCarry[i] + step * ticks;
                fighter.animTime = (int)floor(exact);
                animCarry[i] = exact - fighter.animTime;
                animPad[i] = step * (1.0 - ticks) / 2.0;
            }
            if (i == 0 && g_duelFighters[0].anim == DAN_SwordClash &&
                g_duelFighters[0].animTime % (g_duelFighters[0].animLength / 4) <= speed * 2 * ticks) {
#else
            if (i == 0 && g_duelFighters[0].anim == DAN_SwordClash &&
                g_duelFighters[0].animTime % (g_duelFighters[0].animLength / 4) <= speed * 2) {
#endif
                g_duelFighters[0].flags = g_duelFighters[0].flags | DFF_Blocked;
                g_duelFighters[0].hitEffect = 0;
            }
        }

#ifdef PIRATES_PVP
        // The host-authoritative duel (Phase 2b task 3): stream both fighters' state to the guest once a tick, now
        // the per-fighter loop above has updated them. The guest renders this and runs no simulation of its own; a
        // dropped packet holds its last state a tick longer rather than freezing (Net_GetDuelState does not consume).
        if (g_duelNetHost) {
            NetDuelFighterState fs[DUEL_FIGHTER_COUNT];
            for (int i = 0; i < DUEL_FIGHTER_COUNT; i++) {
                const DuelFighter& f = g_duelFighters[i];
                fs[i].move = (short)f.move;
                fs[i].anim = (short)f.anim;
                fs[i].animTime = f.animTime;
                fs[i].deckPos = f.deckPos;
                fs[i].x = f.x;
                fs[i].y = f.y;
                fs[i].flags = (unsigned int)f.flags;
                fs[i].crew = (short)f.crew;
            }
            Net_SendDuelState(tick, fs);
            // Once the fight is decided, end the guest's duel on it here, every tick until the duel's own end,
            // instead of holding it for the victory scene: the outcome rides the next packet and the guest resolves
            // its ship on its own machine while the host plays the surrender walk and the victory scene as its local
            // epilogue. Sent every tick so a dropped one holds the guest a tick rather than the duel; the
            // end-of-duel send stays as the backstop, and the guest's poll does not consume, so the repeats are free.
            if (crewResult != 0) {
                Net_SendDuelEnd(crewResult, g_duelFighters[0].crew, g_duelFighters[1].crew, tick);
            }
        }
#endif

        // The stage.
        if (!(g_gameFlags & GF_DebugMode)) {
            if (g_duelLocation == DST_Tavern) {
                int placement = 2 - ((g_duelFighters[0].flags & DFF_Raised) != 0);
                if (placement != g_duelStagePlacement) {
                    cameraTime = -1;
                }
                g_duelStagePlacement = placement;
                int railingAnim;
                int railingTime;
                if (g_duelFighters[0].anim == DAN_TavernFallsANear || g_duelFighters[0].anim == DAN_TavernFallsAFar) {
                    railingAnim = g_duelFighters[0].anim;
                    railingTime = g_duelFighters[0].animTime;
                } else {
                    railingAnim = (g_duelStageEvents & DSE_RailingBroken) ? DAN_TavernRailingBroken : 0;
                    railingTime = 0;
                }
                const DuelStagePlacement& place = g_duelStagePlacements[g_duelStagePlacement];
                DrawModelAt(railing, place.x, place.y, place.z + g_duelWaterLevel,
                             ANGLE_DEGREES(place.heading), 0, 0, railingAnim, railingTime, 100);
                const DuelStagePlacement& crowd = g_duelStagePlacements[g_duelStagePlacement];
                DrawModelAt(g_spDuelTavernCrew, crowd.x, crowd.y, crowd.z + g_duelWaterLevel,
                             ANGLE_DEGREES(crowd.heading), 0, 0, 0, nowMs, 100);
            }
            if (tavernInterface != NULL) {
                DrawDuelStageModel(tavernInterface, nowMs);
            }
            if (g_duelLocation > DST_ShipDeck3) {
                deckSway = 0;
            }
            SceneModel* drawnStage = DrawDuelStageModel(stageModel, nowMs);
            int shadow;
            if (g_duelLocation <= DST_ShipDeck3) {
                if (g_duelLocation == DST_ShipDeck2 || light != 2) {
                    shadow = 1;
                } else {
                    shadow = 2 - ((g_duelFighters[0].flags & DFF_Raised) != 0);
                }
            } else if (g_duelLocation == DST_Tavern) {
                shadow = stageLightSet;
            } else {
                shadow = 1;
            }
            SetDuelShadowPoints(shadow, fighters, drawnStage, crew, enemyCrew);
            if (deckSway != 0) {
                g_pWater->SetRotation(0, deckSway, 0);
            }
            if (smoke != NULL) {
                DrawModelAt(smoke, 0, 0, g_duelWaterLevel,
                             ANGLE_DEGREES(g_duelStagePlacements[g_duelStagePlacement].heading), 0, 0,
                             -1, nowMs, 100);
            }
        }

        if (savedObjectDetail != 0) {
            // Now and then a man of the player's crew swings across on a rope (on the decks), and one of the opponent's
            // goes overboard.
            if (swingTime >= 0) {
                DrawModelAt(crewExtra, 0, -15,
                             (g_duelLocation == DST_ShipDeck3 ? g_duelRaisedHeight : 0) + g_duelWaterLevel - 15,
                             ANGLE_DEGREES(swingHeading), 0, 0, DCA_SwingingA, swingTime, 100);
                if (swingTime == 0 && !(g_gameFlags & GF_Paused)) {
                    g_pDuelSwingingCrewman = crewExtra->GetRoot()->GetObjectByName("Bip01 Pelvis");
                    QueuePlaySound3DAtNode(S3D_Duel_RopeSwing, g_pDuelSwingingCrewman, -1, -1, -1, -1,
                                           &g_duelSwingSound, -1.0f, -1);
#ifdef PIRATES_MODERN
                    // Off the start, so that a frame too short to move it does not start the sound again.
                    swingTime = 1;
#endif
                }
#ifdef PIRATES_MODERN
                swingTime += frameDt;
#else
                swingTime += dt;
#endif
                if (swingTime >= (int)(crewExtra->GetAnimationKeyTime(DCA_SwingingA, NULL) * 1000.0f)) {
                    swingTime = -1;
                }
#ifdef PIRATES_MODERN
            } else if (g_duelLocation <= DST_ShipDeck3 && g_duelFighters[0].crew > 1 &&
                       (ChanceOverFrame(0.01, ticks) || (g_duelAnims[g_duelFighters[0].anim].flags & DAF_Stairs))) {
#else
            } else if (g_duelLocation <= DST_ShipDeck3 && g_duelFighters[0].crew > 1 &&
                       (rand() % 100 == 0 || (g_duelAnims[g_duelFighters[0].anim].flags & DAF_Stairs))) {
#endif
                swingTime = 0;
                swingHeading = 45 - rand() % 3 * 45;
            }
            if (enemyFallTime >= 0) {
                SceneModelPtr& faller = enemyCrew[enemyFallIndex];
                DrawModelAt(faller, enemyFallX, -100, g_duelWaterLevel,
                             DegreesToHeading(enemyFallX), 0, 0, enemyFallAnim, enemyFallTime, 100);
                if (!(g_gameFlags & GF_Paused)) {
                    if (enemyFallTime == 0 && g_duelEnemyFallStartMs == -1) {
#ifdef PIRATES_MODERN
                        g_duelEnemyFallStartMs = (int)GetElapsedTimeMs();  // whole ms: the scream 1.5 s later
#else
                        g_duelEnemyFallStartMs = GetElapsedTimeMs();
#endif
                    } else if (g_duelEnemyFallStartMs != -1 && GetElapsedTimeMs() > g_duelEnemyFallStartMs + 1500) {
                        g_duelEnemyFallStartMs = -1;
                        QueuePlaySound3D(S3D_Duel_Scream, faller->GetRoot()->GetWorldTranslate(), -1, -1, -1, -1,
                                         &g_duelEnemyFallSound, -1.0f, -1);
                    }
                    if (g_duelEnemyFallSound != NULL) {
                        g_audioManager.SetSound3DPosition(true, S3D_Duel_Scream, &g_duelEnemyFallSound,
                                                          faller->GetRoot()->GetWorldTranslate());
                    }
                }
#ifdef PIRATES_MODERN
                fallCarry += ticks * DUEL_NOMINAL_DT * 3 / 2;
                int fallStep = (int)fallCarry;
                fallCarry -= fallStep;
                enemyFallTime += fallStep;
#else
                enemyFallTime += dt * 3 / 2;
#endif
                if (enemyFallTime >= faller->GetAnimationDurationMs(enemyFallAnim)) {
                    enemyFallTime = -1;
                }
#ifdef PIRATES_MODERN
            } else if (g_duelLocation <= DST_ShipDeck3 && g_duelFighters[0].crew > 1 && ChanceOverFrame(0.01, ticks)) {
#else
            } else if (g_duelLocation <= DST_ShipDeck3 && g_duelFighters[0].crew > 1 && rand() % 100 == 0) {
#endif
                if (g_duelLocation < DST_GardenFountain && !(g_duelAnims[g_duelFighters[0].anim].flags & DAF_Stairs)) {
                    enemyFallTime = 0;
                    enemyFallIndex = rand() % 2;
                    enemyFallX = g_duelFighters[0].x;
                    enemyFallAnim = DCA_FreefallB - (rand() % 2 != 0);
                }
            }
        }
        // Cannon balls bursting on the deck.
        if (g_duelLocation < DST_GardenFountain) {
            for (int k = 0; k < 2; k++) {
                if (explosionTimes[k] >= 0) {
                    DrawModelAt(explosion, explosionX[k], explosionY[k],
                                ((g_duelFighters[0].flags & DFF_Raised) ? g_duelRaisedHeight : 0) + g_duelWaterLevel, 0,
                                0, 0, -1, explosionTimes[k], 125);
#ifdef PIRATES_MODERN
                    explosionTimes[k] += frameDt * 2;
#else
                    explosionTimes[k] += dt * 2;
#endif
                    if (explosionTimes[k] >= 1000) {
                        explosionTimes[k] = -1;
                    }
#ifdef PIRATES_MODERN
                } else if (ChanceOverFrame(0.005, ticks)) {
#else
                } else if (rand() % 200 == 0) {
#endif
                    int y = rand() % 3 != 0 ? 200 : 100;
                    explosionY[k] = y;
                    int r = rand() % 200;
                    explosionTimes[k] = 0;
                    int x = r - y / 2 - 100 + g_duelFighters[0].x;
                    explosionX[k] = x;
                    if (!(g_gameFlags & GF_Paused)) {
                        int z = ((g_duelFighters[0].flags & DFF_Raised) ? g_duelRaisedHeight : 0) + g_duelWaterLevel;
                        QueuePlaySound3D(S3D_Duel_Explo, NiPoint3((float)x, (float)y, (float)z), -1, -1, -1, -1,
                                         NULL, -1.0f, -1);
                    }
                }
            }
        }
        // The crews fighting on the decks.
        if (savedObjectDetail != 0 && g_duelFighters[0].crew != -1) {
#ifdef PIRATES_MODERN
            crewAnimTime += frameDt * 3;
#else
            crewAnimTime += dt * 3;
#endif
            if (g_duelLocation == DST_ShipDeck1) {
                DrawModelAt(crew[0], -175, 250, g_duelWaterLevel, ANGLE_QUARTER_TURN, 0, 0, DCA_BackDuelerA,
                            crewAnimTime, 100);
                DrawModelAt(enemyCrew[0], -175, 250, g_duelWaterLevel, ANGLE_QUARTER_TURN, 0, 0, DCA_FrontDuelerA,
                            crewAnimTime, 100);
                DrawModelAt(crew[1], 50, 100, g_duelWaterLevel, ANGLE_HALF_TURN, 0, 0, DCA_BackDuelerB, crewAnimTime,
                            100);
                DrawModelAt(enemyCrew[1], 50, 100, g_duelWaterLevel, ANGLE_HALF_TURN, 0, 0, DCA_FrontDuelerB,
                            crewAnimTime, 100);
                DrawModelAt(crew[2], -410, 220, g_duelRaisedHeight + g_duelWaterLevel, ANGLE_QUARTER_TURN, 0, 0,
                            DCA_BackDuelerB, crewAnimTime, 100);
                DrawModelAt(enemyCrew[2], -410, 220, g_duelRaisedHeight + g_duelWaterLevel, ANGLE_QUARTER_TURN, 0, 0,
                            DCA_FrontDuelerB, crewAnimTime, 100);
            }
            if (g_duelLocation == DST_ShipDeck2) {
                DrawModelAt(crew[0], -175, 100, g_duelWaterLevel, 0, 0, 0, DCA_BackDuelerA, crewAnimTime, 100);
                DrawModelAt(enemyCrew[0], -175, 100, g_duelWaterLevel, 0, 0, 0, DCA_FrontDuelerA, crewAnimTime, 100);
                DrawModelAt(crew[1], 0, 250, g_duelWaterLevel, ANGLE_QUARTER_TURN, 0, 0, DCA_BackDuelerB, crewAnimTime,
                            100);
                DrawModelAt(enemyCrew[1], 0, 250, g_duelWaterLevel, ANGLE_QUARTER_TURN, 0, 0, DCA_FrontDuelerB,
                            crewAnimTime, 100);
                DrawModelAt(crew[2], -150, -100, g_duelWaterLevel, ANGLE_HALF_TURN, 0, 0, DCA_BackDuelerB, crewAnimTime,
                            100);
                DrawModelAt(enemyCrew[2], -150, -100, g_duelWaterLevel, ANGLE_HALF_TURN, 0, 0, DCA_FrontDuelerB,
                            crewAnimTime, 100);
            }
            if (g_duelLocation == DST_ShipDeck3) {
                DrawModelAt(crew[0], 325, 100, g_duelRaisedHeight + g_duelWaterLevel, ANGLE_EIGHTH_TURN, 0, 0,
                            DCA_BackDuelerA, crewAnimTime, 100);
                DrawModelAt(enemyCrew[0], 325, 100, g_duelRaisedHeight + g_duelWaterLevel, ANGLE_EIGHTH_TURN, 0, 0,
                            DCA_FrontDuelerA, crewAnimTime, 100);
                DrawModelAt(crew[1], 150, 125, g_duelRaisedHeight + g_duelWaterLevel, ANGLE_HALF_TURN, 0, 0,
                            DCA_BackDuelerB, crewAnimTime, 100);
                DrawModelAt(enemyCrew[1], 150, 125, g_duelRaisedHeight + g_duelWaterLevel, ANGLE_HALF_TURN, 0, 0,
                            DCA_FrontDuelerB, crewAnimTime, 100);
                DrawModelAt(crew[2], -200, 200, g_duelWaterLevel, ANGLE_THREE_QUARTER_TURN, 0, 0, DCA_BackDuelerB,
                            crewAnimTime, 100);
                DrawModelAt(enemyCrew[2], -200, 200, g_duelWaterLevel, ANGLE_THREE_QUARTER_TURN, 0, 0, DCA_FrontDuelerB,
                            crewAnimTime, 100);
            }
        }
        if (g_duelLocation == DST_GardenFountain || g_duelLocation == DST_Ramparts) {
            for (int k = 0; k < 3; k++) {
                if (props[k] != NULL) {
                    DrawDuelStageModel(props[k], nowMs);
                }
            }
        }

        // The camera: it follows the player (his pelvis) along the deck.
        int cameraX = (g_duelFighters[1].x + g_duelFighters[0].x) / 2 + (g_duelLocation == DST_GardenFountain ? 0 : 20);
        int cameraZ = (g_duelFighters[0].flags & DFF_Raised) ? g_duelRaisedHeight : 0;
#ifdef PIRATES_MODERN
        // The distance was set this frame: it then rests at the set value + 2 (the original's one step after it),
        // which the stairs' 0x3e test below relies on.
        bool orbitSet = false;
#endif
        if (g_duelFighters[0].anim <= DAN_StageFirst && !(g_duelAnims[g_duelFighters[0].anim].flags & DAF_Stairs)) {
            if (g_cameraOrbitDistance == 0x3e) {
                g_cameraOrbitDistance = 0xa0;
                g_cameraTargetX = cameraX;
            }
            if (g_duelFighters[0].move == DS_Swing || g_duelFighters[1].move == DS_Swing) {
                g_cameraOrbitDistance = 0x78;
#ifdef PIRATES_MODERN
                orbitSet = true;
#endif
            }
        } else {
            g_cameraOrbitDistance = 0x3c;
#ifdef PIRATES_MODERN
            orbitSet = true;
#endif
            cameraX += ((g_duelFighters[0].flags & DFF_Raised) != 0 ? 1 : -1) * g_duelRaisedShiftX *
                       g_duelFighters[0].animTime / g_duelFighters[0].animLength;
            cameraZ += ((g_duelFighters[0].flags & DFF_Raised) == 0 ? 1 : -1) * g_duelRaisedHeight *
                       g_duelFighters[0].animTime / g_duelFighters[0].animLength;
        }
        if (g_duelLocation != DST_GardenPool) {
            NiAVObject* pelvis = fighters[0]->GetRoot()->GetObjectByName("Bip01 Pelvis");
            if (pelvis != NULL) {
                NiPoint3 pelvisPoint = pelvis->GetWorldTranslate();
                cameraX = (int)(pelvisPoint.x * 10.0f - g_duelStepLength * 20);
            }
        }
        if (!(g_gameFlags & GF_Paused)) {
#ifdef PIRATES_MODERN
            // The original's steps a tick, over the frame's ticks; the target x's and the distance's fractions carried.
            cameraXRate = StepTurnRateFrame(g_cameraTargetX + cameraXCarry, cameraX, cameraXRate, 1, 20, 25, ticks);
            cameraXCarry += cameraXRate * ticks;
            int cameraXStep = (int)floor(cameraXCarry);
            cameraXCarry -= cameraXStep;
            g_cameraTargetX += cameraXStep;
            if (g_cameraOrbitDistance < 0xa0) {
                if (orbitSet) {
                    g_cameraOrbitDistance += 2;
                } else {
                    orbitCarry += 2 * ticks;
                    int orbitStep = (int)orbitCarry;
                    orbitCarry -= orbitStep;
                    g_cameraOrbitDistance += orbitStep;
                    if (g_cameraOrbitDistance > 0xa0) {
                        g_cameraOrbitDistance = 0xa0;
                    }
                }
                g_cameraDistance = g_cameraOrbitDistance;
            }
#else
            cameraXRate = StepTurnRate(g_cameraTargetX, cameraX, cameraXRate, 1, 20, 25);
            g_cameraTargetX += cameraXRate;
            if (g_cameraOrbitDistance < 0xa0) {
                g_cameraOrbitDistance += 2;
                g_cameraDistance = g_cameraOrbitDistance;
            }
#endif
            int headingDegrees;
            if (g_duelFighters[0].deckPos > 4 && g_duelLocation == DST_ShipDeck1) {
                headingDegrees = 45;
            } else {
                headingDegrees = g_duelLocation == DST_GardenFountain ? 0 : -45;
            }
            int heading = ANGLE_DEGREES(headingDegrees);
#ifdef PIRATES_MODERN
            // The heading's difference wraps as the original's int subtraction does.
            int headingLeft = (int)((unsigned int)heading - (unsigned int)cameraHeading);
            cameraHeadingRate = StepTurnRateFrame(0.0, headingLeft, cameraHeadingRate, 0x91a2b, 0x5b05b0, 0, ticks);
            cameraHeading = (int)((unsigned int)cameraHeading + (unsigned int)(int)(cameraHeadingRate * ticks));
#else
            cameraHeadingRate = StepTurnRate(cameraHeading, heading, cameraHeadingRate, 0x91a2b, 0x5b05b0, 0);
            cameraHeading += cameraHeadingRate;
#endif
            if (tick == 0) {
                cameraHeading = heading;
            }
        }
        if (g_duelLocation == DST_Tavern) {
            if (g_duelFighters[0].anim > DAN_StageFirst) {
                // The tavern's own animations: the camera plays the fighter's animation (+5, +10 in its later parts).
                g_duelFighters[0].blendAnim = DAN_Idle;
                g_duelFighters[1].blendAnim = DAN_Idle;
                g_duelFighters[1].animTime = g_duelFighters[0].animTime;
                int part = 0;
                if (g_duelFighters[0].anim < DAN_TavernFallsBNear) {
                    if (g_duelFighters[0].animTime > g_duelFighters[0].animLength / 4) {
                        part = DAN_TAVERN_CAMERA_PART2;
                    }
                    if (g_duelFighters[0].animTime > g_duelFighters[0].animLength * 2 / 3) {
                        part = DAN_TAVERN_CAMERA_PART3;
                    }
                } else {
                    if (g_duelFighters[0].animTime > g_duelFighters[0].animLength / 4) {
                        part = DAN_TAVERN_CAMERA_PART2;
                    }
                    if (g_duelFighters[0].animTime > g_duelFighters[0].animLength * 4 / 5) {
                        part = DAN_TAVERN_CAMERA_PART3;
                    }
                }
                if (g_duelFighters[0].anim >= DAN_TavernUpstairsNear) {
                    part = 0;
                    if (g_duelFighters[0].animTime == 0) {
                        stageLightSet = 6;
                        stageModel->SetLightSet(6);
                    }
                } else if (part == DAN_TAVERN_CAMERA_PART2) {
                    stageLightSet = 7;
                    stageModel->SetLightSet(7);
                }
                if (!cameraSet) {
                    PushSceneCamera(cameraModel, "Camera All");
                }
                cameraSet = 1;
                int time = g_duelFighters[0].animTime;
                if (time < 0) {
                    time = 0;
                }
                if (time > g_duelFighters[0].animLength - 1) {
                    time = g_duelFighters[0].animLength - 1;
                }
                const DuelStagePlacement& place = g_duelStagePlacements[g_duelStagePlacement];
                PoseSceneCameraAt(cameraModel, part + g_duelFighters[0].anim, time, place.x, place.y,
                                  place.z + g_duelWaterLevel, ANGLE_DEGREES(place.heading), 0, 0);
                cameraTime = -1;
            } else {
                if (!cameraSet) {
                    PushSceneCamera(cameraModel, "Camera All");
                }
                int placement = g_duelStagePlacement;
                cameraSet = 1;
                int view = GetDuelViewDeckPos();
                int target;
                if (placement == 1) {
                    target = (view + 2) * 500 / 30;
                } else {
                    target = (view + 6) * 1999 / 140;
                }
                if (cameraTime == -1) {
                    cameraTime = target;
                }
                if (!(g_gameFlags & GF_Paused)) {
#ifdef PIRATES_MODERN
                    EaseDuelCameraTime(&cameraTime, &cameraTimeCarry, target, ticks);
#else
                    cameraTime += (target - cameraTime) / 7;
#endif
                }
                const DuelStagePlacement& place = g_duelStagePlacements[placement];
#ifdef PIRATES_MODERN
                // With the fraction: whole steps are 20 ms of the camera's path, which showed as jerks above 32 fps.
                double poseMs = (cameraTime + cameraTimeCarry) * 20.0;
#else
                int poseMs = cameraTime * 20;
#endif
                PoseSceneCameraAt(cameraModel, placement == 1 ? DCAM_TavernUpperFloor : DCAM_TavernGroundFloor,
                                  poseMs, place.x, place.y, place.z + g_duelWaterLevel,
                                  ANGLE_DEGREES(place.heading), 0, 0);
            }
        } else if (g_duelLocation == DST_GardenPool) {
            if (!cameraSet) {
                PushSceneCamera(cameraModel, "object1");
            }
            int time = (g_cameraTargetX - 20 + g_duelStepLength * 8) * 10000 / g_duelStepLength;
            cameraSet = 1;
            PoseDuelCamera(cameraModel, 0, 0, 0, time / 30);
        } else if (g_duelLocation == DST_ShipDeck1) {
            if (!cameraSet) {
                PushSceneCamera(cameraModel, "Camera All");
            }
            cameraSet = 1;
            int time = g_duelFighters[0].animTime;
            if (g_duelFighters[0].anim == DAN_StairsUpAdvance31 || g_duelFighters[0].anim == DAN_StairsUpAdvance41) {
                int anim = DCAM_StairsUp1;
                if (g_duelFighters[0].animTime >= 4000) {
                    anim = DCAM_StairsUp3;
                    time -= 4000;
                } else if (g_duelFighters[0].animTime >= 1770) {
                    anim = DCAM_StairsUp2;
                    time -= 1770;
                }
                PoseDuelCamera(cameraModel, 0, 0, anim, time);
                cameraTime = -1;
            } else if (g_duelFighters[0].anim == DAN_StairsDownRetreat25 ||
                g_duelFighters[0].anim == DAN_StairsDownRetreat15) {
                int anim = DCAM_StairsDown1;
                if (g_duelFighters[0].animTime >= 3300) {
                    anim = DCAM_StairsDown2;
                    time -= 3300;
                }
                PoseDuelCamera(cameraModel, 0, 0, anim, time);
                cameraTime = -1;
            } else if (g_duelFighters[0].anim == DAN_StairsUpAdvance31B ||
                g_duelFighters[0].anim == DAN_StairsUpAdvance41B) {
                int anim = DCAM_StairsUpB1;
                if (time >= 1500) {
                    anim = DCAM_StairsUpB2;
                }
                PoseDuelCamera(cameraModel, 0, 0, anim, time);
                cameraTime = -1;
            } else if (g_duelFighters[0].anim == DAN_StairsDownRetreat25B ||
                g_duelFighters[0].anim == DAN_StairsDownRetreat15B) {
                int anim = DCAM_StairsDownB1;
                if (time >= 900) {
                    anim = DCAM_StairsDownB2;
                }
                PoseDuelCamera(cameraModel, 0, 0, anim, time);
                cameraTime = -1;
            } else {
                // Along the deck with the view's position, eased in.
                int anim;
                int view;
                if (g_duelFighters[0].flags & DFF_Raised) {
                    view = GetDuelViewDeckPos() + 7;
                    anim = DCAM_UpperDeck;
                } else {
                    view = GetDuelViewDeckPos() + 3;
                    anim = DCAM_LowerDeck;
                }
                int target = view * 333;
                if (cameraTime == -1) {
                    cameraTime = target;
                }
                if (!(g_gameFlags & GF_Paused)) {
#ifdef PIRATES_MODERN
                    EaseDuelCameraTime(&cameraTime, &cameraTimeCarry, target, ticks);
#else
                    cameraTime += (target - cameraTime) / 7;
#endif
                }
                if (abs(cameraTime - target) < 10) {
                    cameraTime = target;
                }
                PoseDuelCamera(cameraModel, 0, -deckSway, anim, cameraTime);
            }
        } else if (g_duelLocation == DST_ShipDeck2) {
            if (!cameraSet) {
                PushSceneCamera(cameraModel, "Camera All");
            }
            cameraSet = 1;
            int target = (GetDuelViewDeckPos() + 7) * (cameraModel->GetAnimationDurationMs(DCAM_LowerDeck) - 1) / 14;
            if (cameraTime == -1) {
                cameraTime = target;
            }
#ifdef PIRATES_MODERN
            EaseDuelCameraTime(&cameraTime, &cameraTimeCarry, target, ticks);
#else
            cameraTime += (target - cameraTime) / 7;
#endif
            if (abs(cameraTime - target) < 20) {
                cameraTime = target;
            }
            PoseDuelCamera(cameraModel, 0, -deckSway, DCAM_LowerDeck, cameraTime);
        } else if (g_duelLocation == DST_ShipDeck3) {
            if (!cameraSet) {
                PushSceneCamera(cameraModel, "Camera All");
            }
            cameraSet = 1;
            if (g_duelFighters[0].anim == DAN_StairsDownAdvance31 ||
                g_duelFighters[0].anim == DAN_StairsDownAdvance41) {
                int anim = DCAM_StairsDown1;
                int last = -1 - (int)(cameraModel->GetAnimationKeyTime(DCAM_StairsDown2, NULL) * -1000.0f);
                int time = last - fighters[0]->GetAnimationDurationMs(g_duelFighters[0].anim) +
                           g_duelFighters[0].animTime;
                if (time > last) {
                    time = last;
                }
                if (g_duelFighters[0].animTime >= 1200) {
                    anim = DCAM_StairsDown2;
                }
                PoseDuelCamera(cameraModel, -g_duelRaisedShiftX, 0, anim, time);
                cameraTime = -1;
            } else if (g_duelFighters[0].anim == DAN_StairsUpRetreat15 ||
                g_duelFighters[0].anim == DAN_StairsUpRetreat25) {
                int anim = DCAM_StairsUp1;
                int last = -1 - (int)(cameraModel->GetAnimationKeyTime(DCAM_StairsUp2, NULL) * -1000.0f);
                int time = last - fighters[0]->GetAnimationDurationMs(g_duelFighters[0].anim) +
                           g_duelFighters[0].animTime;
                if (time > last) {
                    time = last;
                }
                if (g_duelFighters[0].animTime >= 1200) {
                    anim = DCAM_StairsUp2;
                }
                PoseDuelCamera(cameraModel, -g_duelRaisedShiftX, 0, anim, time);
                cameraTime = -1;
            } else if (g_duelFighters[0].anim == DAN_StairsDownAdvance31B ||
                g_duelFighters[0].anim == DAN_StairsDownAdvance41B) {
                PoseDuelCamera(cameraModel, -g_duelRaisedShiftX, 0, DCAM_StairsDownB1, g_duelFighters[0].animTime);
                cameraTime = -1;
            } else if (g_duelFighters[0].anim == DAN_StairsUpRetreat15B ||
                g_duelFighters[0].anim == DAN_StairsUpRetreat25B) {
                int anim = DCAM_StairsUpB1;
                int last = -1 - (int)(cameraModel->GetAnimationKeyTime(DCAM_StairsUpB2, NULL) * -1000.0f);
                int time = last - fighters[0]->GetAnimationDurationMs(g_duelFighters[0].anim) +
                           g_duelFighters[0].animTime;
                if (time > last) {
                    time = last;
                }
                if (g_duelFighters[0].animTime >= 1100) {
                    anim = DCAM_StairsUpB2;
                }
                PoseDuelCamera(cameraModel, -g_duelRaisedShiftX, 0, anim, time);
                cameraTime = -1;
            } else {
                int anim;
                int target;
                if (g_duelFighters[0].flags & DFF_Raised) {
                    anim = DCAM_UpperDeck;
                    int length = cameraModel->GetAnimationDurationMs(anim) - 1;
                    target = (GetDuelViewDeckPos() + 2) * length / 9;
                } else {
                    anim = DCAM_LowerDeck;
                    int length = cameraModel->GetAnimationDurationMs(anim) - 1;
                    target = (GetDuelViewDeckPos() + 7) * length / 4;
                }
                if (cameraTime == -1) {
                    cameraTime = target;
                }
#ifdef PIRATES_MODERN
                EaseDuelCameraTime(&cameraTime, &cameraTimeCarry, target, ticks);
#else
                cameraTime += (target - cameraTime) / 7;
#endif
                if (abs(cameraTime - target) < 20) {
                    cameraTime = target;
                }
                PoseSceneCameraAt(cameraModel, anim, cameraTime, -g_duelRaisedShiftX, 0, g_duelWaterLevel,
                                  ANGLE_THREE_QUARTER_TURN, 0, -deckSway);
            }
        } else {
            // The fountain and the ramparts: the camera orbits the fighters.
            if (cameraSet) {
                PopCamera();
                cameraSet = 0;
            }
            int pitchDegrees;
            if (g_duelLocation == DST_GardenFountain) {
                pitchDegrees = 8;
            } else {
                pitchDegrees = (g_duelLocation == DST_ShipDeck3) * 8 + 16;
            }
            OrbitCameraAlt(g_cameraTargetX, g_cameraTargetY * 10, (cameraZ + g_duelWaterLevel + 32) * 10,
                           cameraHeading, deckSway - (int)(pitchDegrees * -ANGLE_UNITS_PER_DEGREE),
                           0x9d80 / g_cameraOrbitDistance * 10, 0, ANGLE_EIGHTH_TURN);
        }
        if (g_duelCameraSpinDegrees != -1) {
            // A turn of the camera round the fighters, in degrees.
            int heading = 0xe0000000 - X87Ftol(g_duelCameraSpinDegrees * -ANGLE_UNITS_PER_DEGREE);
            g_cameraOrbitDistance = 0xa0;
            PlaceCamera(g_cameraTargetX - SafeGetAxisAlignedDistance(heading, 225),
                         g_cameraTargetY - SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, 225),
                         g_duelWaterLevel + 100, heading, ANGLE_DEGREES(16), 0, ANGLE_EIGHTH_TURN);
            if (g_duelCameraSpinDegrees >= 360) {
                g_duelCameraSpinDegrees = -1;
            } else {
                g_duelCameraSpinDegrees += g_duelCameraSpinDegrees < 10 || g_duelCameraSpinDegrees >= 350 ? 2 : 4;
            }
        }
        if (fade != NULL) {
#ifdef PIRATES_MODERN
            // Widescreen: from the screen's top left corner; vanilla draws from the HUD's.
            int screenX;
            int screenY;
            int screenWidth;
            int screenHeight;
            GetHudScreenRect(&screenX, &screenY, &screenWidth, &screenHeight);
            DrawHudModelAt(fade, screenX, screenY, 100);
#else
            DrawHudModelAt(fade, 0, 0, 100);
#endif
        }
        if (!(g_gameFlags & GF_Paused)) {
#ifdef PIRATES_MODERN
            tickTime += ticks;
#else
            tick++;
#endif
        } else {
            DrawPausedText(0xff000000);
        }
        if (g_duelLocation == DST_GardenPool) {
            RenderDuelWaterReflection(&waterReflection, g_spSceneRoot);
        }
        RenderFrame(false, 0.0f, NULL);
        // A frame a tick, 31 ms (120 in the debug mode); the modern build runs a frame at the frame rate
        // (render/FramePacing.h).
#ifndef PIRATES_MODERN
        while (GetElapsedTimeMs() < elapsedMs + ((g_gameFlags & GF_DebugMode) ? 120 : 31)) {
            Sleep(2);
        }
#endif
        if (done != 0 || g_bQuitting) {
            break;
        }
    }
duelOver:
    g_bUpdateEffects = 1;
    DetachStageLights(stageModel);
    RestoreWorldLights();
    g_pSkyDome->m_pEntity->SetPosition(0.0f, 0.0f, g_skyDomeHeight);
    g_pSkyDome->m_pEntity->Update(0.0f);
    if (g_duelLocation <= DST_ShipDeck3) {
        SetDuelShadowPoints(0, fighters, stageModel, crew, enemyCrew);
    }
    SwapLightDirection(savedLight);
    if (g_duelLocation == DST_Tavern) {
        stageModel->ClearLitNode(railing->GetRoot());
        g_spDuelTavernCrew = NULL;
        railing = NULL;
        g_spDuelTavernWindow = NULL;
        g_spDuelBrokenGlass = NULL;
    }
    stageModel->ClearLitNode(g_spCutsceneRoot);
    stageModel->ClearLitNode(g_spActorRoot);
    if (g_duelLocation >= DST_GardenFountain && g_duelLocation <= DST_GardenPool) {
        QueueStopSound3D(&g_duelFountainSound, S3D_Duel_Fountain, -1.0f);
    }
    for (int i = 0; i < DUEL_STAGE_EFFECT_COUNT; i++) {
        if (stageEffects[i] != NULL) {
            RemoveEffectFromDummies(stageModel, g_duelStageEffects[g_duelLocation][i].dummy, stageEffects[i]);
            if (g_bTavernInterfaceLoaded) {
                RemoveEffectFromDummies(tavernInterface, g_duelStageEffects[g_duelLocation][i].dummy, stageEffects[i]);
            }
            stageEffects[i] = NULL;
        }
    }
    if (g_bDuelBlackbeard) {
        g_bDuelBlackbeard = false;
        RemoveEffectFromDummies(fighters[1], "fx_blackbeard_fire", blackbeardFire);
        RemoveEffectFromDummies(fighters[1], "fx_blackbeard_fire", blackbeardSmoke);
    }
    RemoveTimedEffectsOfModel(&g_timedEffects, swordHit, NULL);
    FreeTavernInterface(tavernInterface);
    if (g_duelLocation == DST_ShipDeck1 || g_duelLocation == DST_ShipDeck2 || g_duelLocation == DST_ShipDeck3) {
        StopDuelFireSounds();
    }
    if (waterWasHidden) {
        if (g_pWater->m_bShown) {
            g_pWater->Hide();
        }
    } else if (!g_pWater->m_bShown) {
        g_pWater->Show();
    }
    g_pWater->SetHeight(savedWaterHeight);
    g_pWater->SetDetail(g_waterDetail);
    SetWaterTexScale(savedWaterTexScale);
    g_pWater->SetShipBattle(false);
    g_pWater->CreateSimpleWater(NULL);
    g_pWater->SetRotation(0, 0, 0);
    SetBackgroundColor(savedBackground);
    g_pSkyDome->SetModel("skydome006.nif", 0.65f);
    SetTimeOfDay(timeOfDay);
    PopScreenState();
    if (cameraSet) {
        PopCamera();
    }
    SetCameraNearFar(g_spCamera, 1000.0f, 100000.0f);
    int playerCrewLeft = g_duelFighters[0].crew;
    int opponentCrewLeft = g_duelFighters[1].crew;
    g_clickRegionCount = 0;
    if (crewResult == DO_Won) {
        g_hintFlags |= 2;
    } else if (!(g_gameFlags & GF_Practice) && !g_duelPeerGone) {
        // A duel the peer walked away from is not a loss.
        g_gameFlags |= GF_LostDuel;
    }
    g_enemySpecialMove = DS_None;
    g_duelIntro = 0;
    if (g_duelLocation == DST_GardenPool) {
        ReleaseDuelWaterReflection(&waterReflection);
    }
    unusedModel1 = NULL;
    explosion = NULL;
    unusedModel2 = NULL;
    stageModel = NULL;
    railing = NULL;
    energyBar = NULL;
    for (int i = 0; i < 3; i++) {
        fighters[i] = NULL;
        groundProps[i] = NULL;
        props[i] = NULL;
    }
    swordHit = NULL;
    for (int i = 0; i < 2; i++) {
        duelProps[i] = NULL;
    }
    for (int i = 0; i < 3; i++) {
        crew[i] = NULL;
        enemyCrew[i] = NULL;
    }
    for (int i = 0; i < 10; i++) {
        crewCounts[i] = NULL;
        crewCounts[i + 10] = NULL;
    }
    ReloadLandscapeAfterDuel();
    crewExtra = NULL;
    pOutcome->wonLost = (eDuelOutcome)crewResult;
    pOutcome->playerCrew = playerCrewLeft;
    pOutcome->enemyCrew = opponentCrewLeft;
#ifdef PIRATES_PVP
    // The host-authoritative duel (Phase 2b task 3): the fight is decided -- send the outcome once so the guest ends
    // its duel on it. The guest flips the view (its fighter is the host's fighter 1): its wonLost is -wonLost, its
    // own crew is enemyCrew (the host's fighter 1), its opponent's is playerCrew. Sent once; the guest polls until it
    // arrives, so a dropped packet is carried by the next duel's packets rather than hanging this one.
    if (g_duelNetHost) {
#ifdef PIRATES_MODERN
        Net_SendDuelEnd(crewResult, playerCrewLeft, opponentCrewLeft, (int)tickTime);
#else
        Net_SendDuelEnd(crewResult, playerCrewLeft, opponentCrewLeft, tick);
#endif
    }
#endif
#ifdef PIRATES_MODERN
    ironManScene.Result(crewResult, playerCrewLeft, false);
#endif
    return pOutcome;
}
