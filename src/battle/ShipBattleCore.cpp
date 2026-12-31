#include "battle/ShipBattleCore.h"

#include <NiAVObject.h>
#include <NiNode.h>
#include <NiPoint3.h>
#include <stdlib.h>
#include <string.h>

#include "audio/AudioManager.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "audio/SceneSounds.h"
#include "battle/BattleCannon.h"
#include "battle/BattleSetup.h"
#include "battle/BattleShipMotion.h"
#include "cheats/CheatCommands.h"
#include "core/Angles.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "duel/Duel.h"
#include "game/Challenge.h"
#include "game/CrewAllocation.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#include "net/NetProto.h"
#ifdef PIRATES_PVP
#include "net/NetSession.h"
#endif
#include "platform/MovieAndGamepad.h"
#include "platform/WinMain.h"
#include "quest/VillainQuests.h"
#include "render/CameraOrbit.h"
#include "render/FrameRender.h"
#include "render/GameCamera.h"
#include "render/HudDraw.h"
#include "render/HudPanel.h"
#include "render/InterfaceTexture.h"
#include "render/ModelCollision.h"
#include "render/ModelParts.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/SceneModelSetup.h"
#include "render/Sky.h"
#include "render/TimedEffects.h"
#include "render/Wake.h"
#include "render/Water.h"
#include "render/Widescreen.h"
#include "sailing/FleetAndLandmarks.h"
#include "sailing/GameModels.h"
#include "sailing/MapCells.h"
#include "sailing/MapShips.h"
#include "scene/PlunderScene.h"
#include "terrain/LandscapeConfig.h"
#include "ui/MapScreen.h"
#include "ui/MessageBox.h"
#include "ui/PadGlyphs.h"
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
#include "platform/SdlHost.h"
#endif
#ifdef PIRATES_MODERN
#include "core/FrameTime.h"
#include "ui/PadLegend.h"

#ifdef PIRATES_DC
#define BATTLE_UPGRADE_BITS SHIP_UPGRADE_BITS  // Director's Cut: with the Boarding Platform
#else
#define BATTLE_UPGRADE_BITS 8
#endif
#endif
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif

// The simulator's battle is fought off this city.
static const int s_simulatorCity = C_PortRoyale;

// The battle's inputs (GetInput("Battle")): keys, the commands the gamepad buttons are turned into, the buttons.
enum {
    BIN_PrevShot = 0x0d,
    BIN_Escape = 0x1b,
    BIN_Fire = 0x20,
    BIN_ZoomIn = 0x2b,
    BIN_ZoomOut = 0x2d,
    BIN_Sails = 0x2f,
    BIN_ZoomInAlt = 0x3d,
    BIN_Pause = 0x50,
    BIN_PrevShotAlt = 0x51,
    BIN_ChainShot = 0x63,
    BIN_GrapeShot = 0x67,
    BIN_Keypad = 0x68,
    BIN_NextShot = 0x71,
    BIN_RoundShot = 0x72,
    BIN_View = 0x76,
    BIN_CmdFire = 0x10c,
    BIN_CmdPause = 0x113,
    BIN_CmdView = 0x121,
    BIN_CmdRoundShot = 0x122,
    BIN_CmdGrapeShot = 0x123,
    BIN_CmdChainShot = 0x124,
    BIN_CmdSteerLeft = 0x125,   // the keypad's navLeft and navRight: no command in the battle
    BIN_CmdFullSails = 0x126,
    BIN_CmdSteerRight = 0x127,
    BIN_CmdBattleSails = 0x128,
    BIN_PadFirst = 0x2c8,
    BIN_PadKeypadOff = 0x2d2,
    BIN_PadKeypadOn = 0x2d3,
    BIN_PadLast = 0x2d4,
};

// selectedShotType 3 has no cannons to fire.
static const int s_noShot = 3;
// The boarding: frames of the ships locked together before the crews meet, and the fade to black over them.
static const int s_boardingFrames = 30;
static const int s_boardingFadeFrames = 27;
// Hull damage at which a ship burns, is wrecked, burns down and has sunk.
static const int s_burningDamage = 25;
static const int s_wakeDamageLimit = 200;
static const int s_sunkDamage = 2000;
// Hull damage past which a hit blows out the hull's side.
static const int s_blowoutDamage = 75;
// A cannonball can hit a ship while its progress is below this (and not below 0).
static const int s_ballHitWindow = 20;
// The effect pool's lives, in ticks (eBattleEffectKind).
static const int s_explosionTicks = 40;
static const int s_impactTicks = 50;
// The ships board when they touch within this range (battle units).
static const int s_boardingRange = 200000;
// The load bar reads "Out of range" when the nearest enemy is this much beyond the shot's range.
static const int s_outOfRangeMargin = 50000;
// g_nearestEnemyRange before the enemy's ships are measured.
static const int s_noEnemyRange = 999999;
// Gold picked up with a barrel.
static const int s_barrelGold = 50;
// Each frame takes at least this long with GF_DebugMode.
static const int s_debugFrameMs = 100;

// The PvP battle (ShipBattleCore.h): DoPvpBattle sets these while a net battle runs; the non-PvP build never does,
// so every check below falls to the battle's usual course.
int g_bPvpBattle = 0;
int g_pvpMatchSeed = 0;
// This side's net battle holds the duel's authority (DoPvpBattle sets it -- the lower-slot duelist, so the host in
// a host-vs-guest battle, the lower-slot guest in a guest-against-guest one). The boarding keys off it: the
// authority's boarding counter runs and forces the duel, the other side's does not -- it breaks out on the DUELSTART
// instead.
static int s_bPvpBattleHost = 0;
// The battle counterpart's slot when s_bPvpBattleHost was cached (DoPvpBattle sets it, the way out clears it): the
// net layer's STATUS self-heal can correct the counterpart after that cache -- Net_CmdSetInBattle's last resort is
// the first peer, the host -- and the boarding gate re-derives the authority off this when it moves.
static int s_bPvpBattlePeerSlot = -1;
// The match this side's net battle runs (DoPvpBattle sets it, clears on the way out): the gone-away check compares
// the counterpart's battle match against it -- a counterpart the STATUS says is in a different battle has left this
// one (a contested defender picked another attacker's match, or a both-attack pair split), and the battle calls
// itself off rather than hang over a puppet that will never move.
static unsigned int s_pvpBattleMatch = 0;

#ifdef PIRATES_PVP
// The duel start the guest has acted on (its battle loop's poll): a new match id forces the duel, as a new armed id
// starts a battle (PvpMenu's lastArmed). And the setup the DUELSTART carried, for the poll to hand the duel block.
static unsigned int s_pvpDuelSeenId = 0;
static NetDuelArgs s_pvpDuelStartArgs;

// The pursuer's head start after a peer's call-off (docs/features/multiplayer.md, the overworld attack's follow-up
// 2): the "fled" box is re-shown if answered before this many ms have passed since the ABORT was seen, so the
// fleeing side gets a real head start on the overworld map before the pursuer can re-arm and re-engage. Local only
// (no packets, no desync surface); tunable. The "gone away" box gets no hold -- a peer that crashed or timed out
// has nobody to give a head start to.
static const unsigned int s_pvpFleeHeadStartMs = 3000;

// The combat slice: what the duel reads from g_player beyond the handshake's appearance/name/nation (docs/features/
// multiplayer.md Phase 2b task 1, Option A -- a narrow live slice). The battle code owns g_player, so it fills the
// slice and hands it to the session (Net_SendDuelReq for the guest's, Net_CmdStartDuel carries the host's); the
// session never touches g_player, as it never touches the battle's ships. The guest sends its slice once it is in the
// battle, so the host holds it ready for the duel the boarding forces.
static void pvp_fill_duel_slice(NetDuelSlice* s)
{
    memset(s, 0, sizeof *s);
    s->pistols = (unsigned char)g_player.specialItems[IT_Pistols];
    s->armour = (unsigned char)g_player.specialItems[IT_Armor];
    s->fencingShirt = (unsigned char)g_player.specialItems[IT_FencingShirt];
    s->swords = (unsigned char)g_player.specialItems[IT_Swords];
    s->fencingSkill = (g_playerSkill == PS_Fencing) ? 1 : 0;
    int nation = g_player.allegiance;
    s->rank = (nation >= NAT_Spanish && nation <= NAT_Dutch) ? (unsigned char)g_player.promotions[nation] : 0;
    // The duel's crew and level ride the duel args (the host sets them from the battle and the handshake), not the
    // slice; the slice's level stays 0.
    s->level = 0;
    s->appearance = (unsigned char)g_player.appearance;
}
#endif

// What a cannonball's hit does (hitEffects).
enum eHitEffect {
    HIT_None = -1,
    HIT_Sails = 0,
    HIT_Crew = 1,
    HIT_Cannon = 2,
    HIT_Hull = 3,
};

// The size in percent the ship's models are drawn at: larger by tier.
static __forceinline int ShipModelSize(int shipType)
{
#ifdef PIRATES_DC
    // Director's Cut: the Carrack at tier 1, as on the map (the 2004 patch left these battle sites at 27 / 9 = 3).
    return (DcShipTier(shipType) * 7 + 75) / 4;
#else
    return (shipType / SHIP_KINDS * 7 + 75) / 4;
#endif
}

static __forceinline void RumblePad(float from, float to, unsigned int durationMs)
{
    GamepadRumbleRamp& ramp = g_rumbleRamps[0];
    ramp.fromLeft = from;
    ramp.fromRight = from;
    ramp.toLeft = to;
    ramp.toRight = to;
    ramp.durationMs = durationMs;
    ramp.startMs = g_currentScaledInputLogTimeMs;
    ramp.active = true;
}

static __forceinline void SelectShot(int shotType, int sound)
{
    g_battleShips[0].selectedShotType = shotType;
    QueuePlaySound2D(sound, -1, -1, -1, NULL, -1.0f, -1);
}

#ifdef PIRATES_MODERN
int g_battleShotSpeed = SHOT_SPEED_ORIGINAL;
double g_battleTicks;
int g_battleWholeTicks;
BattleShipCarry g_battleShipCarry[BATTLE_SIDES * BATTLE_SIDE_SLOTS];

// The fractions of the frame's steps on the battle's own whole-unit clocks and positions (as g_battleShipCarry).
static double s_battleFrameCarry;
static double s_boardingCarry;
static double s_chaseCameraCarry;
static double s_cloudCarryX;
static double s_cloudCarryY;
static double s_windCarry;

// The point the frame's camera was placed on (s_cameraAnchor, eCameraAnchor) and where it was: the camera is placed
// before the ships move, and the frame is drawn after, so the camera is moved on with the point before the frame is
// drawn (FollowCameraAnchor). The original placed it a step behind the ships it follows; at its fixed step that was
// the same offset every frame, but on the frame's time it is a frame's time behind, a little more on a long frame
// and less on a short one, and the ships shook against it.
enum eCameraAnchor {
    CA_None,
    CA_Player,
    CA_Enemy,
    CA_Midpoint,
};
static int s_cameraAnchor;
static double s_cameraAnchorX;
static double s_cameraAnchorY;

static void GetCameraAnchor(int anchor, double* x, double* y)
{
    const BattleShip& player = g_battleShips[0];
    const BattleShip& enemy = g_battleShips[BATTLE_SIDE_SLOTS];
    if (anchor == CA_Player) {
        *x = SceneXF(player.xPos);
        *y = SceneYF(player.yPos);
    } else if (anchor == CA_Enemy) {
        *x = SceneXF(enemy.xPos);
        *y = SceneYF(enemy.yPos);
    } else {
        *x = SceneXF((enemy.xPos + player.xPos) / 2);
        *y = SceneYF((enemy.yPos + player.yPos) / 2);
    }
}

static void SetCameraAnchor(int anchor)
{
    s_cameraAnchor = anchor;
    GetCameraAnchor(anchor, &s_cameraAnchorX, &s_cameraAnchorY);
}

// The overview's camera: on the midpoint to the fraction of a unit, as the ships are drawn, and at the distance without
// the whole units of the ships' distance / 600 (each a 4-unit step of the camera, several a second).
static void PlaceOverviewCamera()
{
    const BattleShip& player = g_battleShips[0];
    const BattleShip& enemy = g_battleShips[BATTLE_SIDE_SLOTS];
    double distance = GetRoughDistanceFromComponents(enemy.xPos - player.xPos, enemy.yPos - player.yPos) / 600.0 + 100;
    if (distance < 500) {
        distance = 500;
    } else if (distance > 10000) {
        distance = 10000;
    }
    if (g_battleShips[BATTLE_SIDE_SLOTS + 1].flags & BSF_InBattle) {
        distance += 100;
    }
    distance *= 4;
    if (g_bBattleCameraNear) {
        distance /= 2;
    }
    distance += g_zoomLevel * 50;
    OrbitCameraF(SceneXF((enemy.xPos + player.xPos) / 2), SceneYF((enemy.yPos + player.yPos) / 2), 0.0f, 0,
                 ANGLE_DEGREES(30), (float)distance, 0, GameplayFov(ANGLE_DEGREES(35)));
}

static void FollowCameraAnchor()
{
    if (s_cameraAnchor == CA_Midpoint && !g_bFreeCamera) {
        // Placed again: its distance follows the ships too.
        PlaceOverviewCamera();
        s_cameraAnchor = CA_None;
        return;
    }
    if (s_cameraAnchor == CA_None || g_bFreeCamera) {
        return;
    }
    double x;
    double y;
    GetCameraAnchor(s_cameraAnchor, &x, &y);
    g_spCamera->SetTranslate(g_spCamera->GetTranslate()
                             + NiPoint3((float)(x - s_cameraAnchorX), (float)(y - s_cameraAnchorY), 0.0f));
    g_placedCameraX = -1000000;
    s_cameraAnchor = CA_None;
}
static double s_effectAgeCarry[BATTLE_EFFECT_COUNT];

// A cannonball on the frame's time: its progress (CannonBall.progress, fractional: the ball's is its floor) and the
// fractions of its moves. progress is taken again from the ball's when they part: a new shot, or a hit, which sets it.
// The chain and grape shot's tumble and the grape's shadow are rolled once a nominal tick (the original rolled them
// each drawn frame, at its ~32 a second) and held between: rolledProgress is the ball's progress they were rolled at.
struct BallClock {
    double progress;
    double carryX;
    double carryY;
    int rolledProgress;
    int spinX;
    int spinY;
    int shadowSize;
};
static const int s_ballNotRolled = INT_MIN;
static BallClock s_ballClocks[BATTLE_SIDES * BATTLE_SIDE_SLOTS * CANNONBALLS_PER_SHIP];

// The fast shot (g_battleShotSpeed above 1). How far the ball reaches around its path when tested against a hull
// (scene units); a choice, not the ball model's measured size.
static const float s_fastBallReach = 4.0f;

// The fast ball's altitude at a progress, before chain shot's doubling: the original's arc over the same distance.
// The original's peak is 50 per frame of its flight, so the height comes from the frames the original would fly
// (FireCannon gives the fast ball the original's moving frames in its own steps, and the two that do not move).
static int GetFastBallArc(const CannonBall& ball, double progress)
{
    int originalFrames = (ball.maxProgress - 2) * g_battleShotSpeed + 2;
    return SafeGetAxisAlignedDistance(WrapToInt((int)(0x80000000u / (unsigned int)ball.maxProgress) * progress),
                                      originalFrames * 100) / 2;
}

// Where a ball at (x, y) and altitude is drawn (scene units).
static NiPoint3 GetFastBallScenePoint(int x, int y, int altitude, int waterZ)
{
    return NiPoint3(x / 400.0f + g_battleOriginXPosMed, y / 400.0f + g_battleOriginYPosMed,
                    (float)((altitude / 100 + waterZ) * 10 / 4));
}

// Where the ball's path from 'from' to 'to' (scene units) first enters the ship's collision box, the one
// SetCollisionBox gives its hull, grown by the ball's reach: the fraction of the path, or -1 when it misses. Unlike
// ModelsCollide, which looks at the ball where it is drawn, this catches a ball that crosses the hull between two
// frames. The box is turned with the ship's heading as its hull is drawn; the swell's pitch and roll and the heel (a
// few degrees) are left out. The box stands where the hull is drawn: the low detail hull, which has no animations,
// is drawn lower the more it is damaged.
static float GetFastBallHullEntry(const BattleShip& ship, SceneModel* hull, const NiPoint3& from, const NiPoint3& to,
                                  int waterZ)
{
    const ShipType& type = g_shipTypes[ship.type];
    float scale = ShipModelSize(ship.type) * 0.01f;
    NiMatrix3 rotation = MakeEulerRotation(HeadingToRadians(ship.heading - ANGLE_HALF_TURN), 0.0f, 0.0f);
    int hullZ = waterZ;
    if (hull->GetAnimationKeyTimeMs(SHA_SailTrim, NULL) == 0) {
        hullZ -= (type.size - 1) * ship.hullDamage / 50;
    }
    NiPoint3 origin((float)SceneX(ship.xPos), (float)SceneY(ship.yPos), (float)hullZ);
    const float centre[3] = {(float)type.collisionCentreX, (float)type.collisionCentreY,
                             (float)type.collisionCentreZ};
    const int extents[3] = {type.collisionExtentX, type.collisionExtentY, type.collisionExtentZ};
    // In the hull's own space, axis by axis (slabs): the part of the path inside all three.
    float enter = 0.0f;
    float leave = 1.0f;
    for (int axis = 0; axis < 3; axis++) {
        NiPoint3 column;
        rotation.GetCol(axis, column);
        float half = extents[axis] * 0.5f + s_fastBallReach / scale;
        float a = column.Dot(from - origin) / scale - centre[axis];
        float b = column.Dot(to - origin) / scale - centre[axis];
        float d = b - a;
        if (d == 0.0f) {
            if (a < -half || a > half) {
                return -1.0f;
            }
            continue;
        }
        float t0 = (-half - a) / d;
        float t1 = (half - a) / d;
        if (t0 > t1) {
            float t = t0;
            t0 = t1;
            t1 = t;
        }
        if (t0 > enter) {
            enter = t0;
        }
        if (t1 < leave) {
            leave = t1;
        }
        if (enter > leave) {
            return -1.0f;
        }
    }
    return enter;
}
#endif

int DoShipBattleCore(int forReal)
{
    g_cameraAimX = 16000;
    g_cameraAimY = 16000;
    g_cameraTargetY = 16000;
    g_cameraDistance = 128;
    g_cameraOrbitDistance = 128;
    g_bBattleActive = 1;
    g_cameraTargetX = 17000;
    HCURSOR waitCursor = g_hWaitCursor;
    if (waitCursor == NULL) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        waitCursor = SdlLoadCursor(IDC_WAIT);
#else
        waitCursor = LoadCursorA(NULL, IDC_WAIT);
#endif
    }
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    HCURSOR oldCursor = SdlGetCursor();
    SdlSetCursor(waitCursor);
#else
    HCURSOR oldCursor = GetCursor();
    SetCursor(waitCursor);
#endif
    g_bRealShipBattle = forReal;
#ifdef PIRATES_PVP
    // The ship battle takes this side out of the overworld for its duration, so the attack gates
    // (sailing/SailingLoop.cpp's pvp_peer_in_attack_range and the prompt list) skip a peer that is already
    // fighting -- the same exclusion an ashore peer gets (NET_WHERE_ASHORE). DoPvpBattle sets this for its own
    // battle; this covers the AI (BattleSetup.cpp) and menu-test (MainMenu.cpp) callers, which otherwise left
    // `where` stale at NET_WHERE_OVERWORLD and let a busy peer be attacked into a ghost battle. Saved and
    // restored at the two exits, per NetSession.h's battle-chunk note.
    int savedWhere = Net_GetWhere();
    Net_SetWhere(NET_WHERE_BATTLE);
#endif
    if (!forReal) {
        g_windFromHeading = ANGLE_QUARTER_TURN;
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        SdlSetCursor(oldCursor);
#else
        SetCursor(oldCursor);
#endif
        // The PvP battle: no title, no controls tutorial and no difficulty question -- the armed match carries the
        // difficulty (DoPvpBattle set g_difficulty) and both players are at the wheel already.
#ifdef PIRATES_PVP
        if (!g_bPvpBattle) {
#endif
        g_textFormatter.SetText("Pirates!! Console Ship Battle");
        g_hudTextSize = 150;
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, g_hudHeight / 2, g_hudTextSize, -1,
                    HUD_ALIGN_CENTRED, -1, 0);
        int y = g_hudHeight / 2 + 32;
#ifdef PIRATES_MODERN
        // With the pad, its controls (input/Input.cpp's battle map).
        g_textFormatter.SetText(ChoosePrompt("Use L/R arrows to steer ship.", "Use <LS> to steer ship."));
#else
        g_textFormatter.SetText("Use L/R arrows to steer ship.");
#endif
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, y, g_hudTextSize, -1, HUD_ALIGN_CENTRED, -1, 0);
        y += 16;
#ifdef PIRATES_MODERN
        g_textFormatter.SetText(ChoosePrompt("Use U/D arrows for full/battle sails.", "Use <Y> for full/battle sails."));
#else
        g_textFormatter.SetText("Use U/D arrows for full/battle sails.");
#endif
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, y, g_hudTextSize, -1, HUD_ALIGN_CENTRED, -1, 0);
        y += 16;
#ifdef PIRATES_MODERN
        g_textFormatter.SetText(ChoosePrompt("Press 'space' to fire cannon.", "Press <A> to fire cannon."));
#else
        g_textFormatter.SetText("Press 'space' to fire cannon.");
#endif
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, y, g_hudTextSize, -1, HUD_ALIGN_CENTRED, -1, 0);
        y += 16;
        g_textFormatter.SetText("Wind is steady from the East.");
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, y, g_hudTextSize, -1, HUD_ALIGN_CENTRED, -1, 0);
        y += 16;
        g_textFormatter.SetText("(right to left)");
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, y, g_hudTextSize, -1, HUD_ALIGN_CENTRED, -1, 0);
#ifdef PIRATES_MODERN
        {
            // Any key goes on (the keyboard's too); the legend names the pad's A.
            PadLegendScope legend("<A> Continue");
            RenderFrame(false, 0.0f, NULL);
            WaitForKey((unsigned int)-1);
        }
#else
        RenderFrame(false, 0.0f, NULL);
        WaitForKey((unsigned int)-1);
#endif
        g_textFormatter.SetText(
            "Pirates!! Ship Battle Simulator.\nSelect Difficulty...\n Argh!\n Aaargh!!\n Aaaaaaaaaargh!\n");
        g_difficulty = DIF_Apprentice;
        g_difficulty = ShowMessageBox(g_hudWidth / 4, g_hudHeight / 2, "outrun.pcx", 0, (unsigned long)-1,
                                             NULL, NULL, -1, 0, 0);
        if (g_difficulty == -1) {
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
            SdlSetCursor(oldCursor);
#else
            SetCursor(oldCursor);
#endif
#ifdef PIRATES_PVP
            Net_SetWhere(savedWhere);
#endif
            return 1;
        }
#ifdef PIRATES_PVP
        }
#endif
        g_pWater->Show();
        g_cameraTargetX = (g_cityStats[s_simulatorCity].xPosLo + 1) * 1000;
        g_cameraTargetY = (g_cityStats[s_simulatorCity].yPosLo - 4) * 1000;
        g_cameraDistance = 128;
        g_cameraOrbitDistance = 128;
        g_battleShips[0].nation = NAT_Pirate;
        g_unusedBattleY = g_cameraTargetY;
        g_unusedBattleX = g_cameraTargetX;
        g_battleOriginYPosMed = g_cameraTargetY;
        g_battleOriginXPosMed = g_cameraTargetX;
    }

    int result;
    for (;;) {
        SceneModelPtr spBoardingFade;
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        SdlSetCursor(waitCursor);
#else
        SetCursor(waitCursor);
#endif
        g_crewRescued = 0;
        g_boardingCounter = 0;
        BeginBattleScene();
        g_battleEndCode = BEC_Running;
#ifdef PIRATES_PVP
        // The PvP battle's setup draws its numbers from the armed match's seed, on both sides -- after the scene's
        // loads (which reseed for their own models), before the battle's first draw. The two sides then set up the
        // same battle; what the gameplay draws after this diverges, and the STATE packets settle it (NetSession.h).
        if (g_bPvpBattle) {
            srand((unsigned int)g_pvpMatchSeed);
        }
#endif
        g_battleFrame = rand() % 1600;
        g_framesSinceCannonFire = -500;
        g_battleCloudY = g_cameraTargetY;
        g_battleCloudX = g_cameraTargetX;
        int startHeading = (rand() % 91 * ANGLE_DEGREES(5) + 0x60000019) / 5;
        memset(g_cannonBalls, 0, sizeof(g_cannonBalls));
#ifdef PIRATES_MODERN
        g_battleShotSpeed = g_shotSpeedMultiplier;
        g_battleTicks = 0.0;
        g_battleWholeTicks = 0;
        memset(g_battleShipCarry, 0, sizeof(g_battleShipCarry));
        memset(g_debrisCarry, 0, sizeof(g_debrisCarry));
        memset(s_effectAgeCarry, 0, sizeof(s_effectAgeCarry));
        memset(s_ballClocks, 0, sizeof(s_ballClocks));
        s_battleFrameCarry = 0.0;
        s_boardingCarry = 0.0;
        s_chaseCameraCarry = 0.0;
        s_cloudCarryX = 0.0;
        s_cloudCarryY = 0.0;
        s_windCarry = 0.0;
#endif
        memset(g_debris, 0, sizeof(g_debris));
        memset(g_battleEffects, 0, sizeof(g_battleEffects));
        if (!forReal) {
            BattleShip& player = g_battleShips[0];
            BattleShip& enemy = g_battleShips[BATTLE_SIDE_SLOTS];
            memset(g_battleShips, 0, sizeof(g_battleShips));
            player.upgrades = player.upgrades | (SU_ChainShot | SU_GrapeShot);
            player.flags = player.flags | BSF_InBattle;
            player.type = ST_Sloop;
            player.xPos = 0;
            player.yPos = 0;
            player.heading = startHeading;
            player.speed = 300;
            player.turnRate = 0;
            player.cannonsLoaded = 12;
            player.cannons = 12;
            player.hullDamage = 0;
            player.sailDamage = 0;
            player.maneuverability = 4;
            player.crewCount = 42;
            player.crewCount += rand() % 42;
            player.yPos *= 100;
            enemy.maneuverability = 2;
            player.xPos *= 100;
            g_cameraAimX = player.xPos / 100;
            g_cameraAimY = player.yPos / 100;
            g_cameraTargetY = g_cameraAimY;
            g_cameraTargetX = g_cameraAimX;
            enemy.nation = (eNation)(rand() % 4);
            int crew;
            switch (rand() % 5) {
                case 0:
                    enemy.type = ST_Fluyt;
                    enemy.cannonsLoaded = 8;
                    enemy.cannons = 8;
                    enemy.maneuverability = 1;
                    crew = 32;
                    break;
                case 1:
                    enemy.type = ST_WarCanoe;
                    enemy.cannonsLoaded = 8;
                    enemy.cannons = 8;
                    enemy.maneuverability = 2;
                    crew = 48;
                    break;
                case 2:
                    enemy.type = ST_Brig;
                    enemy.cannonsLoaded = 12;
                    enemy.cannons = 12;
                    enemy.maneuverability = 3;
                    crew = 64;
                    break;
                case 3:
                case 4:
                    enemy.type = ST_FastGalleon;
                    enemy.cannonsLoaded = 16;
                    enemy.cannons = 16;
                    enemy.maneuverability = 4;
                    crew = 96;
                    break;
                default:
                    crew = enemy.crewCount;
                    break;
            }
            enemy.xPos = SafeGetAxisAlignedDistance(startHeading, 6000);
            enemy.yPos = SafeGetAxisAlignedDistance(startHeading + ANGLE_QUARTER_TURN, 6000);
            enemy.flags = enemy.flags | BSF_InBattle;
            crew = (g_difficulty + 2) * crew / 3;
            enemy.heading = startHeading - ANGLE_HALF_TURN;
            enemy.speed = 200;
            enemy.turnRate = 0;
            enemy.sailDamage = 0;
            enemy.hullDamage = 0;
            enemy.crewCount = crew;
            int extraCrew = rand1(crew);
            enemy.xPos *= 100;
            enemy.crewCount += extraCrew;
            enemy.yPos *= 100;
            enemy.cannons += g_difficulty * 2;
#ifdef PIRATES_PVP
            // The PvP battle: the enemy is the peer's ship. The mirror below (the sloop, 12 guns, maneuver 4) is
            // the fallback; the counterpart's real ship type overwrites it from its STATUS shipType (item 7 -- the
            // nation flows the same way, below). The guns and the maneuverability stay the mirror's: the peer's
            // STATE carries its real guns (the reload logic ramps the loaded count toward them), and its turn
            // rides the STATE's turn -- the puppet is pulled to them absolutely. The seeded numbers above still
            // drew (both sides' setups stay in step); the peer's STATE carries its ship's real state from the
            // first packet on, puppet and all.
            if (g_bPvpBattle) {
                enemy.type = ST_Sloop;
                enemy.cannons = 12;
                enemy.cannonsLoaded = 12;
                enemy.maneuverability = 4;
                NetView v;
                Net_GetView(&v);
                if (v.mode == NET_MODE_CONNECTED) {
                    // The battle's counterpart (Net_CmdSetInBattle worked it out before the setup runs): with the
                    // mesh (Phase 4's game layer) the enemy's identity is the counterpart peer's, not the first
                    // peer's.
                    int peerSlot = Net_GetBattlePeerSlot();
                    const NetPeerView* cp = NULL;
                    for (int i = 0; i < v.nPeers; i++) {
                        if (v.peers[i].slot == peerSlot) {
                            cp = &v.peers[i];
                            break;
                        }
                    }
                    int flag = cp != NULL ? cp->flag : v.peerFlag;
                    enemy.nation = (eNation)(flag < 0 ? 0 : (flag > 4 ? 4 : flag));
                    // The enemy's ship type is the counterpart's real ship (item 7): STATUS carries it -- the
                    // overworld's draw takes the peer's flagship from the same field. Each side's enemy is the
                    // other's flagship, so the two setups agree without a handshake; the overwrite consumes no
                    // rand, so both sides' seeded streams stay in step. An out-of-range type -- a peer whose feed
                    // lacks the field, or a DC ship a feature-off build cannot draw (the bound DcShipTypeCount
                    // gives, as the overworld's draw does) -- keeps the sloop mirror above. The guns and the
                    // maneuverability stay the mirror's: the peer's STATE carries its real guns (the reload logic
                    // ramps the loaded count toward them) and its turn, and the puppet is pulled to them
                    // absolutely.
                    int ptype = cp != NULL ? cp->shipType : v.peerShipType;
#ifdef PIRATES_DC
                    if (ptype > ST_None && ptype < DcShipTypeCount()) {
                        enemy.type = ptype;
                    }
#else
                    if (ptype > ST_None && ptype < SHIP_TYPE_COUNT) {
                        enemy.type = ptype;
                    }
#endif
                    // The placement is role-based, not machine-based: the lower slot's ship always takes the drawn
                    // player spot ((0,0), startHeading) and the higher slot's the drawn enemy spot (the 6000
                    // offset, the opposite heading), on both machines -- the seed makes both draw the same spots.
                    // The peer's STATE carries its ship's position in its own frame, where its ship starts at
                    // (0,0), and the puppet is pulled to that position absolutely (the shared frame both sides'
                    // cannon sims resolve in, which is what makes the shooter's aim and the victim's FireCannon
                    // agree). Drawn machine-symmetrically, the higher slot's puppet would start at the 6000 offset
                    // and be pulled to (0,0) -- straight on top of the local player, the battle-start overlap.
                    // With the two ships' spots swapped on the higher slot's machine, each side's puppet starts
                    // where its state says the peer's ship is. (Host-against-guest -- the session's first shape --
                    // is slot 0 against slot 1: the guest swaps, as it always did.)
                    bool swap = peerSlot >= 0 ? v.mySlot > peerSlot : !v.isHost;
                    if (swap) {
                        int px = player.xPos;
                        int py = player.yPos;
                        player.xPos = enemy.xPos;
                        player.yPos = enemy.yPos;
                        enemy.xPos = px;
                        enemy.yPos = py;
                        int ph = player.heading;
                        player.heading = enemy.heading;
                        enemy.heading = ph;
                        g_cameraAimX = player.xPos / 100;
                        g_cameraAimY = player.yPos / 100;
                        g_cameraTargetX = g_cameraAimX;
                        g_cameraTargetY = g_cameraAimY;
                    }
                }
                // This side's own ship is its own flagship, as a real battle's is (battle/BattleSetup.cpp's player
                // setup): the type, the guns from the stock, the crew and the carried hull and sail damage, the
                // upgrades and the sail state -- full sails only as the overworld has them. The seeded draws above
                // still ran, so both sides' streams stay in step; the peer's STATE carries the puppet's real state
                // from the first packet on. The enemy is the counterpart's real ship (item 7, built above): each
                // side's player is its own flagship and its enemy the other's -- the two ships are peers in arms,
                // not a flagship against a mirror.
                {
                    const Ship& flagship = g_ships[0];
                    player.type = flagship.type;
                    int cannons = g_player.stock[GT_Cannons];
                    if (cannons < 0) {
                        cannons = 0;
                    }
                    if (cannons > g_shipTypes[player.type].maxCannons) {
                        cannons = g_shipTypes[player.type].maxCannons;
                    }
                    player.cannons = cannons;
                    player.cannonsLoaded = cannons;
                    int maxCrew = g_shipTypes[player.type].maxCrew;
                    if (flagship.upgrades & SU_TripleHammocks) {
                        maxCrew = maxCrew * 3 / 2;
                    }
                    int crew = flagship.crewCount;
                    if (crew < 0) {
                        crew = 0;
                    }
                    if (crew > maxCrew) {
                        crew = maxCrew;
                    }
                    g_ships[0].crewCount = (short)crew;
                    player.crewCount = crew;
                    player.hullDamage = flagship.hullDamage;
                    player.sailDamage = flagship.sailDamage;
                    player.upgrades = (eShipUpgrades)flagship.upgrades;
                    player.maneuverability = flagship.maneuverability;
                    if (g_player.gameFlags & PGF_FullSails) {
                        player.flags = player.flags | BSF_FullSails;
                    }
                }
            }
#endif
        }

        for (int side = 0; side < BATTLE_SIDES; side++) {
            for (int slot = 0; slot < BATTLE_MODEL_SLOTS; slot++) {
                BattleShip& ship = g_battleShips[side * BATTLE_SIDE_SLOTS + slot];
                if (ship.flags & BSF_InBattle) {
                    for (int i = 0; i < WAKE_LENGTH; i++) {
                        ship.wakeHeading[i] = ship.heading;
                        ship.wakeX[i] =
                            (SafeGetAxisAlignedDistance(ship.heading, ship.speed * 10 / 8) + ship.xPos) / 100 / 4 +
                            g_battleOriginXPosMed;
                        ship.wakeY[i] =
                            (SafeGetAxisAlignedDistance(ship.heading + ANGLE_QUARTER_TURN, ship.speed * 10 / 8) +
                             ship.yPos) / 100 / 4 + g_battleOriginYPosMed;
                    }
                    if (side != 0) {
                        ship.sailChangeLeft = 100;
                    }
                }
            }
        }
        g_sinkingSmokeModel = new SceneModel("fx_burning_smoke_sinking.nif", 0, g_spActorRoot, 0, 0, 0, 0,
                                             0xffffffff, 0, 0, 0, 0);
        g_sinkingSmokeModel->m_duration = -1.0f;
        for (int side = 0; side < BATTLE_SIDES; side++) {
            for (int slot = 0; slot < BATTLE_MODEL_SLOTS; slot++) {
                BattleShip& ship = g_battleShips[side * BATTLE_SIDE_SLOTS + slot];
                g_battleSmokeModels[side][slot][0] = g_burningSmokeModels[0].Clone(0);
                g_battleSmokeModels[side][slot][1] = g_burningSmokeModels[1].Clone(0);
                g_battleSmokeModels[side][slot][2] = g_burningSmokeModels[2].Clone(0);
                g_sinkingSmokeTimes[side][slot] = 3.3333f;
                if (ship.flags & BSF_InBattle) {
#ifdef PIRATES_DC
                    // Director's Cut: the Carrack's own hull, the treasure galleon's battle overlay (2004: C9, C8);
                    // the Galleass wears the barque's battle deck, hull and deck paired as a vanilla kind pairs them.
                    g_battleHullModels[side][slot] = g_shipTypeModels[DcShipKind(ship.type)].Clone(0);
                    int deckKind = ship.type == ST_Galleass ? ST_CoastalBarque : DcSharedShipKind(ship.type);
                    g_battleDeckModels[side][slot] = g_shipBattleModels[deckKind].Clone(0);
#else
                    g_battleHullModels[side][slot] = g_shipTypeModels[ship.type % SHIP_KINDS].Clone(0);
                    g_battleDeckModels[side][slot] = g_shipBattleModels[ship.type % SHIP_KINDS].Clone(0);
#endif
                    g_battleDeckModels[side][slot]->SetShipNation(side != 0 ? g_nationCodes[ship.nation] : "pir", false,
                                 false);
                    ShowCrewOnDeck(g_battleDeckModels[side][slot], ship.crewCount, ship.type);
                    g_battleHullModels[side][slot]->SetPennant(side == 0 || ship.maneuverability > 3 ? 100 : 0);
                    g_battleHullModels[side][slot]->SetSailDamage(ship.sailDamage);
#ifdef PIRATES_DC
                    g_battleHullModels[side][slot]->SetHullShader(DcSharedShipKind(ship.type) != 0);
#else
                    g_battleHullModels[side][slot]->SetHullShader(ship.type % SHIP_KINDS != 0);
#endif
                    g_battleHullModels[side][slot]->SetHullDamage(ship.hullDamage);
                    const char* nationCode = side != 0 ? g_nationCodes[ship.nation] : "pir";
                    int targetIndex = side != 0 ? g_battleEnemyShip : 0;
                    g_battleHullModels[side][slot]->SetShipNation(nationCode, FliesCaptainsFlag(targetIndex),
                                 targetIndex < FLEET_SIZE);
                    if (ship.upgrades & SU_CopperPlating) {
                        g_battleHullModels[side][slot]->SetCopperPlating(1);
                    }
                    if (side != 0) {
                        const struct Ship& captain = g_ships[ship.shipIndex];
                        g_strBuffer[0] = '\0';
                        if (captain.flags & SF_HasTopPirate) {
                            switch (captain.stock.topPirate.topPirateOwner) {
                                case 1:
                                    strcpy(g_strBuffer, "henrymorgan");
                                    break;
                                case 2:
                                    strcpy(g_strBuffer, "blackbeard");
                                    break;
                                case 3:
                                    strcpy(g_strBuffer, "williamkidd");
                                    break;
                                case 4:
                                    strcpy(g_strBuffer, "jeanlafitte");
                                    break;
                                case 5:
                                    strcpy(g_strBuffer, "stedebonnet");
                                    break;
                                case 6:
                                    strcpy(g_strBuffer, "l'ollonnais");
                                    break;
                                case 7:
                                    strcpy(g_strBuffer, "rocbrasiliano");
                                    break;
                                case 8:
                                    strcpy(g_strBuffer, "bartroberts");
                                    break;
                                case 9:
                                    strcpy(g_strBuffer, "jackrackham");
                                    break;
                            }
                        }
                        if (captain.flags & SF_HasVillain) {
                            strcpy(g_strBuffer, "ubervillain");
                        }
                        if (g_strBuffer[0] != '\0') {
                            g_battleHullModels[side][slot]->SetFlagTexture(g_strBuffer, -1);
                        }
                    } else {
                        RefreshPlayerSkin(g_battleHullModels[side][slot]);
                    }
                    const ShipType& hullType = g_shipTypes[ship.type];
                    NiPoint3 centre((float)hullType.collisionCentreX, (float)hullType.collisionCentreY,
                                    (float)hullType.collisionCentreZ);
                    NiPoint3 extents((float)hullType.collisionExtentX, (float)hullType.collisionExtentY,
                                     (float)hullType.collisionExtentZ);
                    SetCollisionBox(g_battleHullModels[side][slot], 0, 1, &extents, &centre);
                }
            }
        }
        if (!(g_battleShips[0].flags & BSF_FullSails)) {
            g_battleHullModels[0][0]->SetSailSpread(50);
        }
        g_bKeepBattleModels = 0;
        g_sinkingShipType = ST_None;
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
        SdlSetCursor(oldCursor);
#else
        SetCursor(oldCursor);
#endif
        g_shipBattleOutcome = SBO_Undecided;
        g_unusedBattleX = -1;

        for (;;) {
#ifdef PIRATES_MODERN
            // The frame in nominal ticks (the last frame's time); the frame count moves on by the whole ones here, not
            // at the end, so that this frame's ticks are the frame numbers it passed through.
            g_battleTicks = FrameTicks(BATTLE_TICK_MS);
            {
                int frameBefore = g_battleFrame;
                StepWithCarry(g_battleFrame, s_battleFrameCarry, g_battleTicks);
                g_battleWholeTicks = g_battleFrame - frameBefore;
            }
            // The frame count with its fraction, for what moves with it on the screen (the swell, the camera's bob).
            double battleClock = g_battleFrame + s_battleFrameCarry;
#else
            int frameStart = GetElapsedTimeMs();
#endif
            g_unusedBattleX = 16;
            g_unusedBattleY = 16;
            g_clickRegionCount = 0;
            DrawBattleButtons();
            int shipDistance = GetRoughDistanceFromComponents(g_battleShips[BATTLE_SIDE_SLOTS].xPos - g_battleShips[0].xPos,
                                                              g_battleShips[BATTLE_SIDE_SLOTS].yPos - g_battleShips[0].yPos);
            g_cameraOrbitDistance = shipDistance / 600 + 100;
            if (g_cameraOrbitDistance < 500) {
                g_cameraOrbitDistance = 500;
            } else if (g_cameraOrbitDistance > 10000) {
                g_cameraOrbitDistance = 10000;
            }
            if (g_battleShips[BATTLE_SIDE_SLOTS + 1].flags & BSF_InBattle) {
                g_cameraOrbitDistance += 100;
            }

            // The camera.
#ifdef PIRATES_MODERN
            s_cameraAnchor = CA_None;
#endif
            if (g_boardingCounter != 0) {
                SetCameraNearFar(g_spCamera, 50.0f, 100000.0f);
#ifdef PIRATES_MODERN
                int alpha = (int)((g_boardingCounter + s_boardingCarry) * 255 / s_boardingFadeFrames);
#else
                int alpha = g_boardingCounter * 255 / s_boardingFadeFrames;
#endif
                if (alpha >= 255) {
                    alpha = 255;
                }
                g_hudModelCount += 100;
#ifdef PIRATES_MODERN
                // Widescreen: the fade covers the whole screen; vanilla's covers the 640 x 480 HUD.
                int screenX;
                int screenY;
                int screenWidth;
                int screenHeight;
                GetHudScreenRect(&screenX, &screenY, &screenWidth, &screenHeight);
                spBoardingFade = new SceneModel(g_spInterfaceRoot, NULL, 0, 0, screenWidth, screenHeight,
                                                alpha << 24, 0, 0, 0, 0, 0);
                if (spBoardingFade != NULL) {
                    DrawHudModel(spBoardingFade, (int)(screenX + spBoardingFade->m_width * 0.5f),
                              (int)(screenY + spBoardingFade->m_height * 0.5f), 100.0f, 0.0f);
                }
#else
                spBoardingFade = new SceneModel(g_spInterfaceRoot, NULL, 0, 0, g_hudWidth, g_hudHeight,
                                                alpha << 24, 0, 0, 0, 0, 0);
                if (spBoardingFade != NULL) {
                    DrawHudModel(spBoardingFade, (int)(spBoardingFade->m_width * 0.5f),
                              (int)(spBoardingFade->m_height * 0.5f), 100.0f, 0.0f);
                }
#endif
                g_hudModelCount -= 100;
#ifdef PIRATES_MODERN
                OrbitCameraF(SceneXF(g_battleShips[0].xPos), SceneYF(g_battleShips[0].yPos), 50.0f,
                             g_battleShips[0].heading,
                             SafeGetAxisAlignedDistance(WrapToInt(battleClock * ANGLE_DEGREES(5)), ANGLE_DEGREES(5)) / 2
                                 + ANGLE_DEGREES(10),
                             500.0f, 0, GameplayFov(ANGLE_DEGREES(50)));
                SetCameraAnchor(CA_Player);
#else
                OrbitCamera(SceneX(g_battleShips[0].xPos), SceneY(g_battleShips[0].yPos), 50, g_battleShips[0].heading,
                            SafeGetAxisAlignedDistance(g_battleFrame * ANGLE_DEGREES(5), ANGLE_DEGREES(5)) / 2 +
                                ANGLE_DEGREES(10),
                            500, 0, ANGLE_DEGREES(50));
#endif
            } else {
                spBoardingFade = NULL;
                if (g_gameFlags & GF_CloseUpCamera) {
                    SetCameraNearFar(g_spCamera, 100.0f, 10000.0f);
#ifdef PIRATES_MODERN
                    int pitch = SafeGetAxisAlignedDistance(WrapToInt(battleClock * ANGLE_DEGREES(5)), ANGLE_DEGREES(5)) / 2 +
                                ANGLE_DEGREES(10);
#else
                    int pitch =
                        SafeGetAxisAlignedDistance(g_battleFrame * ANGLE_DEGREES(5), ANGLE_DEGREES(5)) / 2 + ANGLE_DEGREES(10);
#endif
                    int heading = GetHeadingFromVector(g_battleShips[BATTLE_SIDE_SLOTS].xPos - g_battleShips[0].xPos,
                                                       g_battleShips[BATTLE_SIDE_SLOTS].yPos - g_battleShips[0].yPos);
#ifdef PIRATES_MODERN
                    OrbitCameraF(SceneXF(g_battleShips[BATTLE_SIDE_SLOTS].xPos),
                                 SceneYF(g_battleShips[BATTLE_SIDE_SLOTS].yPos), 20.0f,
                                 heading + ANGLE_HALF_TURN + ANGLE_DEGREES(30), pitch, 600.0f, 0,
                                 GameplayFov(ANGLE_DEGREES(70)));
                    SetCameraAnchor(CA_Enemy);
#else
                    OrbitCamera(SceneX(g_battleShips[BATTLE_SIDE_SLOTS].xPos),
                                SceneY(g_battleShips[BATTLE_SIDE_SLOTS].yPos), 20, heading + ANGLE_HALF_TURN + ANGLE_DEGREES(30), pitch, 600, 0,
                                ANGLE_DEGREES(70));
#endif
                } else if (g_gameFlags & GF_CloseView) {
                    SetCameraNearFar(g_spCamera, 250.0f, 25000.0f);
                    int toEnemy = GetHeadingFromVector(g_battleShips[BATTLE_SIDE_SLOTS].xPos - g_battleShips[0].xPos,
                                                       g_battleShips[BATTLE_SIDE_SLOTS].yPos - g_battleShips[0].yPos);
                    int off = toEnemy - g_battleShips[0].heading;
                    int target;
                    if (abs(off) < ANGLE_DEGREES(60)) {
                        target = (g_battleShips[0].heading - toEnemy) / 2 + toEnemy;
                    } else {
                        target = toEnemy - Sign(off) * ANGLE_DEGREES(30);
                    }
#ifdef PIRATES_MODERN
                    // Over the frame's ticks; the turn left is taken as the int difference, which wraps as the
                    // original's does.
                    g_chaseCameraTurnRate = (int)StepTurnRateFrame(0.0, (double)(target - g_chaseCameraHeading),
                                                                   g_chaseCameraTurnRate, ANGLE_DEGREES(0.25),
                                                                   ANGLE_DEGREES(5), 0.0, g_battleTicks);
                    StepWithCarry(g_chaseCameraHeading, s_chaseCameraCarry, g_chaseCameraTurnRate * g_battleTicks);
#else
                    g_chaseCameraTurnRate = StepTurnRate(g_chaseCameraHeading, target, g_chaseCameraTurnRate, ANGLE_DEGREES(0.25),
                                                         ANGLE_DEGREES(5), 0);
                    g_chaseCameraHeading += g_chaseCameraTurnRate;
#endif
                    if (g_bChaseCameraLight) {
                        int distance = g_zoomLevel * 35 + 900;
#ifdef PIRATES_MODERN
                        // Behind the ship to the fraction of a unit (SceneXF), d * sin(heading) as
                        // SafeGetAxisAlignedDistance's.
                        const double toRadians = 6.283185307179586 / 4294967296.0;
                        PlaceCameraF((float)(SceneXF(g_battleShips[0].xPos) -
                                             distance * sin((double)g_chaseCameraHeading * toRadians)),
                                     (float)(SceneYF(g_battleShips[0].yPos) -
                                             distance * sin((double)(int)(g_chaseCameraHeading + ANGLE_QUARTER_TURN) *
                                                            toRadians)),
                                     (float)((g_zoomLevel * 3 + 75) * 4), g_chaseCameraHeading,
                                     (int)((g_zoomLevel / 5 + 10) * ANGLE_UNITS_PER_DEGREE), 0,
                                     GameplayFov(ANGLE_DEGREES(70)));
                        SetCameraAnchor(CA_Player);
#else
                        PlaceCamera(SceneX(g_battleShips[0].xPos) -
                                         SafeGetAxisAlignedDistance(g_chaseCameraHeading, distance),
                                     SceneY(g_battleShips[0].yPos) -
                                         SafeGetAxisAlignedDistance(g_chaseCameraHeading + ANGLE_QUARTER_TURN, distance),
                                     (g_zoomLevel * 3 + 75) * 4, g_chaseCameraHeading,
                                     (int)((g_zoomLevel / 5 + 10) * ANGLE_UNITS_PER_DEGREE), 0, ANGLE_DEGREES(70));
#endif
                    }
                    g_unusedBattleCamera = 0;
                } else {
                    SetCameraNearFar(g_spCamera, 10.0f, 100000.0f);
                    g_cameraAimX = (g_battleShips[BATTLE_SIDE_SLOTS].xPos + g_battleShips[0].xPos) / 2 / 100;
                    g_cameraAimY = (g_battleShips[BATTLE_SIDE_SLOTS].yPos + g_battleShips[0].yPos) / 2 / 100;
                    g_cameraTargetX = g_cameraAimX / 4 + g_battleOriginXPosMed;
                    g_cameraTargetY = g_cameraAimY / 4 + g_battleOriginYPosMed;
                    int distance = g_cameraOrbitDistance * 4;
                    if (g_bBattleCameraNear) {
                        distance /= 2;
                    }
                    g_cameraOrbitDistance = distance + g_zoomLevel * 50;
#ifdef PIRATES_MODERN
                    PlaceOverviewCamera();
                    SetCameraAnchor(CA_Midpoint);
#else
                    OrbitCamera(g_cameraTargetX, g_cameraTargetY, 0, 0, ANGLE_DEGREES(30), g_cameraOrbitDistance, 0,
                                ANGLE_DEGREES(35));
#endif
                }
            }

            // The cloud drifts with the wind; one that is too far from the player is put upwind of the camera.
            if (!(g_gameFlags & GF_Paused)) {
#ifdef PIRATES_MODERN
                StepWithCarry(g_battleCloudX, s_cloudCarryX,
                              -SafeGetAxisAlignedDistance(g_battleWindFromHeading, 20) * g_battleTicks);
                StepWithCarry(g_battleCloudY, s_cloudCarryY,
                              SafeGetAxisAlignedDistance(g_battleWindFromHeading + ANGLE_QUARTER_TURN, 20) * g_battleTicks);
#else
                g_battleCloudX -= SafeGetAxisAlignedDistance(g_battleWindFromHeading, 20);
                g_battleCloudY += SafeGetAxisAlignedDistance(g_battleWindFromHeading + ANGLE_QUARTER_TURN, 20);
#endif
            }
            DrawModelAt(&g_cloudModel, g_battleCloudX, g_battleCloudY, 100, 0, 0, 0, -1, 0, 1000);
            if (g_pWater->m_scale != 50) {
                g_pWater->m_scale = 50;
                g_pWater->m_center = NiPoint3(-1.0f, -1.0f, -1.0f);
            }
            g_pLandscapeManager->m_unused10 = g_pLandscapeManager->m_unused10Default;
            g_pLandscapeManager->UpdateStreaming(g_battleOriginXPosMed, g_battleOriginYPosMed);
            if (GetRoughDistanceFromComponents(g_battleCloudX - g_battleShips[0].xPos / 100,
                                               g_battleCloudY - g_battleShips[0].yPos / 100) > 8000) {
                g_battleCloudX = SafeGetAxisAlignedDistance(g_battleWindFromHeading, 4000) + g_cameraTargetX;
                g_battleCloudY = SafeGetAxisAlignedDistance(g_battleWindFromHeading + ANGLE_QUARTER_TURN, 4000) +
                                 g_cameraTargetY;
            }

            g_sidesFiring = 0;
            // The PvP battle: the peer's ship state for this frame, and its age in ms (-1 for none yet -- also what
            // the non-PvP battle has, and what a puppet with no state yet keeps). The loop drives the puppet (side
            // 1) from it rather than from the ship AI.
            NetShipState pvpPeerState;
            memset(&pvpPeerState, 0, sizeof pvpPeerState);
            int pvpPeerAge = -1;
#ifdef PIRATES_PVP
            if (g_bPvpBattle) {
                pvpPeerAge = Net_GetPeerState(&pvpPeerState);
            }
#endif
            for (int side = 0; side < BATTLE_SIDES; side++) {
                if (side != 0) {
                    g_nearestEnemyRange = s_noEnemyRange;
                }
                for (int slot = 0; slot < BATTLE_SIDE_SLOTS; slot++) {
                    int index = side * BATTLE_SIDE_SLOTS + slot;
                    BattleShip& ship = g_battleShips[index];
                    if (!(ship.flags & BSF_InBattle)) {
                        continue;
                    }
                    g_textFormatter.SetText("Cannon:@NUM Crew:@NUM Damage sail:@NUM% / hull:@NUM%", ship.cannons,
                                      ship.crewCount, ship.sailDamage, ship.hullDamage);
                    // The PvP battle's puppet is the peer's ship: the peer steers and fires it through its packets,
                    // so the ship AI does not run for it (its state is applied after MoveBattleShip below).
                    if (side != 0 && !g_bPvpBattle) {
                        int turn = RunBattleShipAI(side, slot);
                        if (turn == -1) {
                            g_battleEndCode = BEC_Running;
                            goto leave;
                        }
                        if (turn == -2) {
                            g_battleEndCode = BEC_Escaped;
                            goto leave;
                        }
                    }

                    // The ship's panel: name, flag, guns / crew / speed and the upgrades, the player's at the left.
#ifdef PIRATES_MODERN
                    // HUD anchoring: each side's panel at its top corner of the view, the load bar at the bottom left.
                    // Vanilla lays them out in the 640 x 480 space.
                    HudAnchorScope panelAnchor(HUD_ANCHOR_TOP | (side != 0 ? HUD_ANCHOR_RIGHT : HUD_ANCHOR_LEFT));
#endif
                    int top = slot != 0 ? 60 : 0;
                    int centreX = g_hudWidth / 4 + (side != 0 ? g_hudWidth / 2 : 0);
                    if (side != 0) {
                        g_textFormatter.SetText("@NATIONALITY @SHIPTYPE", ship.nation, ship.type);
                    } else {
                        g_textFormatter.SetText("Pirate @SHIPTYPE '@SHIPNAME'", ship.type, g_playerShipNames[0]);
                    }
                    g_hudTextSize = 100;
                    int titleWidth = (int)MeasureTextScaled(NULL, g_strBuffer);
                    while (titleWidth > g_hudWidth / 2 - 48) {
                        g_hudTextSize -= 5;
                        titleWidth = (int)MeasureTextScaled(NULL, g_strBuffer);
                    }
                    DrawHudText(NULL, g_strBuffer, centreX, top + 4, g_hudTextSize, -1, HUD_ALIGN_CENTRED, -1, 0);
                    DrawHudModel(&g_nationFlagIcons[side != 0 ? ship.nation : NAT_Pirate], centreX - titleWidth / 2 - 14,
                              top + 16, 62.0f, 0.0f);
                    g_textFormatter.SetText("@NUM guns, @NUM crew, @NUM knots", ship.cannons, ship.crewCount,
                                      (ship.speed + 50) / 100);
                    g_hudTextSize = 66;
                    DrawHudText(NULL, g_strBuffer, g_hudWidth / 4 + (side != 0 ? g_hudWidth / 2 : 0), top + 28,
                                66, -1, HUD_ALIGN_CENTRED, -1, 0);
                    int upgrades = -1;
                    for (int bit = 0; bit < BATTLE_UPGRADE_BITS; bit++) {
                        if (ship.upgrades & (1 << bit)) {
                            upgrades++;
                        }
                    }
                    if (upgrades == -1) {
                        g_textFormatter.SetText("No Upgrades");
                        g_hudTextSize = 51;
                        int width = (int)MeasureTextScaled(NULL, g_strBuffer);
                        DrawHudPanel(g_hudWidth / 4 - (width + 12) / 2 + (side != 0 ? g_hudWidth / 2 : 0) - 4,
                                  top + 47, width + 12, 6, 2);
                        DrawHudText(NULL, g_strBuffer, g_hudWidth / 4 + (side != 0 ? g_hudWidth / 2 : 0),
                                    top + 49, 51, -1, HUD_ALIGN_CENTRED, -1, 0);
                    } else {
                        int half = side != 0 ? g_hudWidth / 2 : 0;
                        DrawHudPanel(g_hudWidth / 4 - (upgrades + 3) * 16 / 2 + half, top + 47, (upgrades + 3) * 16, 6,
                                  2);
                        int iconX = 0;
                        for (int bit = 0; bit < BATTLE_UPGRADE_BITS; bit++) {
                            if (ship.upgrades & (1 << bit)) {
                                DrawHudModel(&g_upgradeIconModels[bit],
                                          iconX + (g_hudWidth / 4 - upgrades * 16 / 2) +
                                              (side != 0 ? g_hudWidth / 2 : 0),
                                          top + 56, 50.0f, 0.0f);
                                iconX += 16;
                            }
                        }
                    }
                    if (ship.reloadTimeLeft == 0) {
                        g_textFormatter.SetText("Broadside Ready");
                        ship.cannonsLoaded = ship.cannons;
                    } else {
                        int reloaded = ship.reloadTime - ship.reloadTimeLeft;
                        ship.cannonsLoaded = ship.cannons * reloaded * reloaded / ship.reloadTime / ship.reloadTime;
                    }
#ifdef PIRATES_BUGFIX
                    // The original overwrites "Broadside Ready" at once, so the player never sees it.
                    if (ship.reloadTimeLeft != 0) {
                        g_textFormatter.SetText("@NUM guns loaded", ship.cannonsLoaded);
                    }
#else
                    g_textFormatter.SetText("@NUM guns loaded", ship.cannonsLoaded);
#endif
#ifdef PIRATES_MODERN
                    panelAnchor.Anchor(HUD_ANCHOR_LEFT | HUD_ANCHOR_BOTTOM);
#endif
                    if (side == 0) {
                        BattleShip& own = g_battleShips[slot];
                        int bottom = g_hudHeight - 20;
                        if (own.cannons != 0) {
                            int loadedWidth = own.cannonsLoaded * 112 / own.cannons;
                            int barHeight = 0;
                            int barWidth = 0;
                            NiTexture* bar = LoadInterfaceTexture(NULL, 0, 0, &barWidth, &barHeight);
                            DrawHudQuad(bar, 0, 0, barWidth, barHeight, 14, bottom - 7, loadedWidth, 15, 0xffc00000, 0x100);
                        }
                        DrawHudModel(&g_loadBarModel, 70, bottom, 54.0f, 0.0f);
                        g_hudTextSize = 67;
                        if (GetShotRange(own, own.selectedShotType) * SHOT_RANGE_UNIT + s_outOfRangeMargin <
                            g_nearestEnemyRange) {
                            if (g_textFormatter.m_language < LANGUAGE_ENGLISH_US || g_textFormatter.m_language > LANGUAGE_ENGLISH_LAST) {
                                g_textFormatter.SetText("Out of range");
                            } else {
                                g_textFormatter.SetText("Out of @SHOT range", own.selectedShotType);
                            }
                            g_hudTextSize = 50;
                            DrawHudText(NULL, g_strBuffer, 70, bottom - 6, 50, -1, HUD_ALIGN_CENTRED, -1, 0);
                        } else {
                            DrawHudText(NULL, g_strBuffer, 70, bottom - 8, 67, -1, HUD_ALIGN_CENTRED, -1, 0);
                        }
                    }
#ifdef PIRATES_MODERN
                    panelAnchor.Anchor(HUD_ANCHOR_NONE);
#endif
                    if (!(g_gameFlags & GF_Paused)) {
                        MoveBattleShip(side, slot, false);
                    }

                    // The PvP battle's puppet: pull it towards the peer's ship state. MoveBattleShip above
                    // dead-reckoned it from the peer's last state (the helm, the turn and the speed are the peer's);
                    // this closes the drift the two battles' wind and integration leave, and snaps the damage the
                    // peer's PC owns -- its hull, sails and crew are the peer's to decide, and this is how they get
                    // home (NetSession.h's owner-authoritative model).
                    if (pvpPeerAge >= 0 && side != 0 && slot == 0) {
                        int dx = pvpPeerState.x - ship.xPos;
                        int dy = pvpPeerState.y - ship.yPos;
                        if (abs(dx) > 50000 || abs(dy) > 50000) {
                            ship.xPos = pvpPeerState.x;  // a jump: snap to it (a rejoin, or the two came apart)
                            ship.yPos = pvpPeerState.y;
                        } else {
                            ship.xPos += dx / 4;
                            ship.yPos += dy / 4;
                        }
                        int dHeading = (int)((unsigned int)pvpPeerState.heading - (unsigned int)ship.heading);
                        ship.heading += dHeading / 4;  // the shortest arc, a quarter of the gap a frame
                        ship.speed = pvpPeerState.speed;
                        ship.turnRate = pvpPeerState.turn;
                        ship.helm = pvpPeerState.rudder;
                        ship.steerHeading = pvpPeerState.tgthead;
                        ship.hullDamage = pvpPeerState.hull;
                        ship.sailDamage = pvpPeerState.sail;
                        ship.crewCount = pvpPeerState.crew;
                        ship.cannons = pvpPeerState.guns;
                        ship.selectedShotType = pvpPeerState.shot;
                        // The puppet's hull and sails show the damage the peer's STATE carries.
                        if (g_battleHullModels[side][slot] != NULL) {
                            int hull = ship.hullDamage < 0 ? 0 : (ship.hullDamage > 100 ? 100 : ship.hullDamage);
                            g_battleHullModels[side][slot]->SetHullDamage(hull);
                            int sail = ship.sailDamage < 0 ? 0 : (ship.sailDamage > 100 ? 100 : ship.sailDamage);
                            g_battleHullModels[side][slot]->SetSailDamage(sail);
                        }
                        // The PvP battle has no ship AI -- RunBattleShipAI is the only other writer of
                        // g_nearestEnemyRange and it does not run for the puppet -- so the HUD's "out of range"
                        // line would read the reset's s_noEnemyRange forever. Measure the range the AI's would
                        // be: own flagship to the peer's ship, its formula; the HUD reads it next frame, as it
                        // reads the AI's.
                        if (g_battleShips[0].flags & BSF_InBattle) {
                            g_nearestEnemyRange = GetRoughDistanceFromComponents(ship.xPos - g_battleShips[0].xPos,
                                                                                 ship.yPos - g_battleShips[0].yPos);
                        }
                    }

                    // The ship heels with the wind on the beam and rides the swell.
                    int beam = ANGLE_QUARTER_TURN - ship.heading;
                    if (abs(beam) > ANGLE_QUARTER_TURN) {
                        beam = (ANGLE_HALF_TURN - abs(beam)) * Sign(beam);
                    }
                    int hullSize = g_shipTypes[ship.type].size;
                    int heel = beam / 20 / hullSize * g_windSpeed;
#ifdef PIRATES_MODERN
                    g_battleSwell =
                        SafeGetAxisAlignedDistance(WrapToInt(battleClock * ANGLE_DEGREES(2.5)), ANGLE_DEGREES(5));
#else
                    g_battleSwell = SafeGetAxisAlignedDistance(g_battleFrame * ANGLE_DEGREES(2.5), ANGLE_DEGREES(5));
#endif
                    int roll = SafeGetAxisAlignedDistance(ship.heading + ANGLE_QUARTER_TURN, g_battleSwell);
                    int pitch = SafeGetAxisAlignedDistance(ship.heading, g_battleSwell * 4 / hullSize);
                    int modelIndex = side * BATTLE_MODEL_SLOTS + slot;
                    SceneModelPtr& hull = g_battleHullModels[side][slot];
                    // The sail trim's length, 0 for a model without animations (the low detail one); the rudder
                    // is timed by it too.
                    int trimLength = hull->GetAnimationKeyTimeMs(SHA_SailTrim, NULL);
                    SceneModel* wakeModel;
                    if (trimLength == 0) {
                        int waterZ = (int)g_pWater->m_height;
                        if (ship.hullDamage > WRECK_DAMAGE) {
                            roll += (((ship.type & 1) ? ANGLE_HALF_TURN : 0) + ANGLE_QUARTER_TURN) / 1500 *
                                    (ship.hullDamage - 100);
                        }
                        SceneModel* placedHull = hull;
                        int z = waterZ - (g_shipTypes[ship.type].size - 1) * ship.hullDamage / 50;
#ifdef PIRATES_MODERN
                        // To the fraction of a scene unit (SceneXF), as the cameras that follow the ships.
                        placedHull = DrawModelAtF(placedHull, SceneXF(ship.xPos), SceneYF(ship.yPos), (float)z,
                                                  ship.heading - ANGLE_HALF_TURN, pitch,
                                                  roll - ship.turnRate * 8 - heel, -1, 0, ShipModelSize(ship.type));
                        DrawModelAtF(g_battleDeckModels[side][slot], SceneXF(ship.xPos), SceneYF(ship.yPos),
                                     (float)(waterZ - (g_shipTypes[ship.type].size - 1) * ship.hullDamage / 50),
                                     ship.heading - ANGLE_HALF_TURN, pitch, roll - ship.turnRate * 8 - heel, -1, 0,
                                     ShipModelSize(ship.type));
#else
                        placedHull = DrawModelAt(placedHull, SceneX(ship.xPos), SceneY(ship.yPos), z,
                                                  ship.heading - ANGLE_HALF_TURN, pitch, roll - ship.turnRate * 8 - heel, -1,
                                                  0, ShipModelSize(ship.type));
                        DrawModelAt(g_battleDeckModels[side][slot], SceneX(ship.xPos), SceneY(ship.yPos),
                                     waterZ - (g_shipTypes[ship.type].size - 1) * ship.hullDamage / 50,
                                     ship.heading - ANGLE_HALF_TURN, pitch, roll - ship.turnRate * 8 - heel, -1, 0,
                                     ShipModelSize(ship.type));
#endif
                        if (slot == 0) {
                            const BattleShip& first = g_battleShips[side * BATTLE_SIDE_SLOTS];
                            g_battleSidePositions[side] =
                                NiPoint3((float)SceneX(first.xPos), (float)SceneY(first.yPos),
                                         (float)(waterZ - (g_shipTypes[first.type].size - 1) * first.hullDamage / 50));
                        }
                        wakeModel = placedHull;
                    } else {
#ifdef PIRATES_MODERN
                        // The trim eased over the frame's share of a tick, every frame.
#ifdef PIRATES_DC
                        // The original passes the raw type (taken % 9 inside); the Carrack's kind is 9 (2004: the
                        // type converted to its kind first, 27 -> 9).
                        ship.sailTrimTimeMs = GetSailTrimTimeOverFrame(side, DcShipKind(ship.type),
                                                                       g_battleWindFromHeading, ship.heading,
                                                                       ship.sailTrimTimeMs, g_battleTicks);
#else
                        ship.sailTrimTimeMs = GetSailTrimTimeOverFrame(side, (eShipType)ship.type,
                                                                       g_battleWindFromHeading, ship.heading,
                                                                       ship.sailTrimTimeMs, g_battleTicks);
#endif
#else
#ifdef PIRATES_DC
                        ship.sailTrimTimeMs = GetSailTrimTime(side, DcShipKind(ship.type), g_battleWindFromHeading,
                                                      ship.heading, ship.sailTrimTimeMs);
#else
                        ship.sailTrimTimeMs = GetSailTrimTime(side, (eShipType)ship.type, g_battleWindFromHeading,
                                                      ship.heading, ship.sailTrimTimeMs);
#endif
#endif
                        int waterZ = (int)g_pWater->m_height;
                        if (ship.hullDamage > 110 && rand() % 20 == 0 && ship.hullDamage < 400) {
                            rand();
                        }
#ifdef PIRATES_MODERN
                        // To the fraction of a scene unit (SceneXF), as the cameras that follow the ships.
                        DrawModelAtF(hull, SceneXF(ship.xPos), SceneYF(ship.yPos), (float)waterZ,
                                     ship.heading - ANGLE_HALF_TURN, pitch, roll - ship.turnRate * 8 - heel, -1,
                                     g_currentScaledInputLogTimeMs, ShipModelSize(ship.type));
                        SceneModel* placedDeck =
                            DrawModelAtF(g_battleDeckModels[side][slot], SceneXF(ship.xPos), SceneYF(ship.yPos),
                                         (float)waterZ, ship.heading - ANGLE_HALF_TURN, pitch,
                                         roll - ship.turnRate * 8 - heel, -1, 0, ShipModelSize(ship.type));
#else
                        DrawModelAt(hull, SceneX(ship.xPos), SceneY(ship.yPos), waterZ, ship.heading - ANGLE_HALF_TURN,
                                     pitch, roll - ship.turnRate * 8 - heel, -1, g_currentScaledInputLogTimeMs,
                                     ShipModelSize(ship.type));
                        SceneModel* placedDeck =
                            DrawModelAt(g_battleDeckModels[side][slot], SceneX(ship.xPos), SceneY(ship.yPos), waterZ,
                                         ship.heading - ANGLE_HALF_TURN, pitch, roll - ship.turnRate * 8 - heel, -1, 0,
                                         ShipModelSize(ship.type));
#endif
                        unsigned int crewLength = placedDeck->GetAnimationKeyTimeMs(SHA_DeckCrew, NULL);
                        unsigned int crewStep = crewLength / 12;
                        if (crewLength != 0) {
                            placedDeck->SetAnimationTime(
                                SHA_DeckCrew, (unsigned int)g_currentScaledInputLogTimeMs % crewLength / crewStep * crewStep);
                        }
                        if (slot == 0) {
                            g_battleSidePositions[side] =
                                NiPoint3((float)SceneX(g_battleShips[side * BATTLE_SIDE_SLOTS].xPos),
                                         (float)SceneY(g_battleShips[side * BATTLE_SIDE_SLOTS].yPos), (float)waterZ);
                        }
                        if (!(g_gameFlags & GF_Paused)) {
#ifdef PIRATES_MODERN
                            // A step a nominal tick, not past the helm.
                            double gap = ship.helm * 16 - (ship.helmShown + g_battleShipCarry[index].helmShown);
                            double change = gap > g_battleTicks ? g_battleTicks : gap < -g_battleTicks ? -g_battleTicks : gap;
                            StepWithCarry(ship.helmShown, g_battleShipCarry[index].helmShown, change);
#else
                            ship.helmShown += Sign(ship.helm * 16 - ship.helmShown);
#endif
                        }
                        int listTime;
                        if (ship.helmShown < 0) {
                            listTime = trimLength / 2 - trimLength * ship.helmShown / 8 / 16;
                        } else {
                            listTime = trimLength * ship.helmShown / 8 / 16;
                        }
                        hull->SetAnimationTime(SHA_Rudder, listTime);
                        hull->SetAnimationTime(SHA_SailTrim, ship.sailTrimTimeMs);
                        placedDeck->SetAnimationTime(SHA_SailTrim, ship.sailTrimTimeMs);
#ifdef PIRATES_MODERN
                        // The flags at exact times: whole ms stepped them above 1000 frames a second.
                        hull->SetAnimationTime(SHA_MainFlag, g_currentScaledInputLogTimeMs / 2);
                        hull->SetAnimationTime(SHA_AftFlag, g_currentScaledInputLogTimeMs / 3);
#else
                        hull->SetAnimationTime(SHA_MainFlag, (unsigned int)g_currentScaledInputLogTimeMs / 2);
                        hull->SetAnimationTime(SHA_AftFlag, (unsigned int)g_currentScaledInputLogTimeMs / 3);
#endif
                        hull->SetZRotation(g_windFromHeading - ship.heading - ANGLE_HALF_TURN);
                        hull->TurnSailsWithMainSail();

                        // The guns run out as they are loaded.
                        int gunLength = g_battleDeckModels[side][slot]->GetAnimationKeyTimeMs(SHA_GunsFore, NULL);
                        int gunTime;
                        if (ship.cannons == 0) {
                            g_battleDeckModels[side][slot]->SetAnimationTime(SHA_GunsFore, 0);
                            gunTime = 0;
                        } else {
                            if (ship.reloadTimeLeft == 0) {
                                gunTime = gunLength - 1;
                            } else {
                                int reloaded = ship.reloadTime - ship.reloadTimeLeft;
                                int runOut = gunLength * 11 / 10 * reloaded * reloaded / ship.reloadTime / ship.reloadTime - 1;
                                if (runOut < gunLength / 10) {
                                    gunTime = gunLength - runOut * 10;
                                } else {
                                    gunTime = runOut - gunLength / 10;
                                }
                            }
                            g_battleDeckModels[side][slot]->SetAnimationTime(SHA_GunsFore, gunTime);
                        }
                        g_battleDeckModels[side][slot]->SetAnimationTime(SHA_GunsAft, gunTime);

                        // Wrecked, then sinking.
                        g_gameFlags &= ~GF_CloseUpCamera;
                        if (ship.sailDamage >= WRECK_DAMAGE || ship.hullDamage >= WRECK_DAMAGE) {
                            if (ship.wreckTimeMs == 0) {
                                QueuePlaySound2D(S2D_ShipBattle_ShipDismast, 80, -1, -1, NULL, -1.0f, GetShipSoundVariant(ship.type));
                                hull->SetSailSpread(100);
                            }
#ifdef PIRATES_MODERN
                            // With the carried fraction: whole ms held the pose above 1000 frames a second.
                            hull->SetAnimationTime(SHA_Dismasted,
                                                   ship.wreckTimeMs + g_battleShipCarry[index].wreckTimeMs);
                            placedDeck->SetAnimationTime(SHA_Dismasted,
                                                         ship.wreckTimeMs + g_battleShipCarry[index].wreckTimeMs);
#else
                            hull->SetAnimationTime(SHA_Dismasted, ship.wreckTimeMs);
                            placedDeck->SetAnimationTime(SHA_Dismasted, ship.wreckTimeMs);
#endif
                            int wreckLength = hull->GetAnimationKeyTimeMs(SHA_Dismasted, NULL);
#ifdef PIRATES_MODERN
                            // The frame's time whole, not cut to the ms each frame.
                            StepWithCarry(ship.wreckTimeMs, g_battleShipCarry[index].wreckTimeMs,
                                          g_elapsedScaledInputLogTimeSecs * 1000.0);
#else
                            ship.wreckTimeMs += (int)(g_elapsedScaledInputLogTimeSecs * 1000.0f);
#endif
                            if (ship.wreckTimeMs < wreckLength - 1) {
                                if (ship.hullDamage > WRECK_DAMAGE) {
                                    ship.hullDamage = WRECK_DAMAGE;
                                }
                            } else {
                                ship.wreckTimeMs = wreckLength - 1;
                                if (ship.hullDamage >= WRECK_DAMAGE) {
                                    if (ship.sinkTimeMs == 0) {
                                        if (g_gameFlags & GF_Paused) {
                                            ship.sinkTimeMs = 1;
                                        }
                                        ShowCrewOnDeck(hull, 0, ship.type);
                                        ShowCrewOnDeck(placedDeck, 0, ship.type);
                                        ReplaceTexture(hull->GetRoot(), 0, "ship_lantern_light*", "transparent.tga");
                                        AttachEffectToNode(hull, "dummy_fx_ship_sinking_froth", &g_sinkingFrothModel,
                                                     (int)(g_sinkingFrothModel.GetAnimationDuration(-1) * 1000.0f),
                                                     (int)(ShipModelSize(ship.type) *
#ifdef PIRATES_DC
                                                           g_bowFrothScales[DcFrothShipKind(ship.type)]),
#else
                                                           g_bowFrothScales[ship.type % SHIP_KINDS]),
#endif
                                                     100);
                                        QueuePlaySound2D(S2D_ShipBattle_ShipDestroy, 80, -1, -1, NULL, -1.0f, GetShipSoundVariant(ship.type));
                                    }
                                    ship.flags = ship.flags | BSF_Sinking;
                                    g_sinkingShipType = ship.type;
                                    int frothTime = hull->GetAnimationKeyTimeMs(
                                        SHA_Destruction, "playeffect,fx_ship_sinking_froth,dummy_fx_ship_sinking_froth");
                                    int sunk = ship.sinkTimeMs - frothTime;
                                    int opacity = GetSinkingShipOpacity(g_sinkingShipType, sunk < 0 ? 0 : sunk);
                                    g_battleDeckModels[side][slot]->SetOpacity(opacity, 0);
                                    hull->SetOpacity(opacity, 0);
#ifdef PIRATES_MODERN
                                    double sinkMs = ship.sinkTimeMs + g_battleShipCarry[index].sinkTimeMs;
                                    hull->SetAnimationTime(SHA_Destruction, sinkMs);
                                    hull->MergeParts(0);
                                    placedDeck->SetAnimationTime(SHA_Destruction, sinkMs);
#else
                                    hull->SetAnimationTime(SHA_Destruction, ship.sinkTimeMs);
                                    hull->MergeParts(0);
                                    placedDeck->SetAnimationTime(SHA_Destruction, ship.sinkTimeMs);
#endif
                                    int sinkLength = hull->GetAnimationKeyTimeMs(SHA_Destruction, NULL);
#ifdef PIRATES_MODERN
                                    StepWithCarry(ship.sinkTimeMs, g_battleShipCarry[index].sinkTimeMs,
                                                  g_elapsedScaledInputLogTimeSecs * 1000.0);
#else
                                    ship.sinkTimeMs += (int)(g_elapsedScaledInputLogTimeSecs * 1000.0f);
#endif
                                    if (ship.sinkTimeMs >= sinkLength) {
                                        ship.sinkTimeMs = sinkLength - 1;
                                        ship.hullDamage = 9999;
                                    }
                                }
                            }
                        }
                        wakeModel = placedDeck;
                    }
                    if (ship.hullDamage < s_wakeDamageLimit) {
                        DrawShipWake(wakeModel, side, slot, g_battleFrame);
                    }

                    // Smoke: from the fire once the hull is burning, then the sinking ship's.
                    if (ship.hullDamage >= s_burningDamage || (g_boardingCounter != 0 && side != 0)) {
                        if (!(ship.flags & BSF_Sinking)) {
                            if (!(g_gameFlags & GF_Paused) && ship.hullDamage < WRECK_DAMAGE) {
#ifdef PIRATES_MODERN
                                ship.burnFrames = (short)(ship.burnFrames + g_battleWholeTicks);
#else
                                ship.burnFrames++;
#endif
                            }
                            int size = g_shipTypes[ship.type].size;
                            int offset = size * 1000 / 40;
                            int smokeX = SafeGetAxisAlignedDistance(ship.heading, offset) + ship.xPos / 100;
                            int smokeY = SafeGetAxisAlignedDistance(ship.heading + ANGLE_QUARTER_TURN, offset) +
                                         ship.yPos / 100;
                            int level = ship.hullDamage / 25 - 1;
                            if (level < 0) {
                                level = 0;
                            } else if (level > BURNING_SMOKE_LEVELS - 1) {
                                level = BURNING_SMOKE_LEVELS - 1;
                            }
                            DrawModelAt(g_battleSmokeModels[side][slot][level], smokeX / 4 + g_battleOriginXPosMed,
                                         smokeY / 4 + g_battleOriginYPosMed, size * 2 - (size - 1) * ship.hullDamage / 50,
                                         ship.heading + ANGLE_HALF_TURN, ANGLE_DEGREES(20), 0, -1,
                                         g_currentScaledInputLogTimeMs, ShipModelSize(ship.type));
                        } else {
                            int size = g_shipTypes[ship.type].size;
                            int offset = size * 1000 / 40;
                            DrawModelAt(g_sinkingSmokeModel,
                                         (SafeGetAxisAlignedDistance(ship.heading, offset) + ship.xPos / 100) / 4 +
                                             g_battleOriginXPosMed,
                                         (SafeGetAxisAlignedDistance(ship.heading + ANGLE_QUARTER_TURN, offset) +
                                          ship.yPos / 100) / 4 + g_battleOriginYPosMed,
                                         size * 2 - (size - 1) * ship.hullDamage / 50, ship.heading + ANGLE_HALF_TURN,
                                         ANGLE_DEGREES(20), 0, -1, (int)(g_sinkingSmokeTimes[side][slot] * 1000.0f),
                                         ShipModelSize(ship.type));
                            g_sinkingSmokeTimes[side][slot] += g_elapsedScaledInputLogTimeSecs;
                        }
                    }

                    // A wreck burns down: crewmen jump overboard; past s_sunkDamage it is gone.
                    if (ship.hullDamage >= WRECK_DAMAGE) {
                        if (!(g_gameFlags & GF_Paused)) {
#ifdef PIRATES_MODERN
                            // 10 a nominal tick, and a crewman one tick in 6. The PvP puppet's hull is the peer's
                            // to step (its STATE carries it home); the rest step their own.
                            if (!(ship.flags & BSF_Sinking) && !(g_bPvpBattle && side != 0)) {
                                StepWithCarry(ship.hullDamage, g_battleShipCarry[index].hullDamage, 10 * g_battleTicks);
                            }
                            if (ship.crewCount != 0 && ChanceOverFrame(1.0 / 6, g_battleTicks) && ship.hullDamage < 500) {
#else
                            if (!(ship.flags & BSF_Sinking) && !(g_bPvpBattle && side != 0)) {
                                ship.hullDamage += 10;
                            }
                            if (ship.crewCount != 0 && rand() % 6 == 0 && ship.hullDamage < 500) {
#endif
                                BlastOverboard(side, ship.xPos, ship.yPos, 1000, 1, 1);
                                ship.crewCount--;
                                ShowCrewOnDeck(g_battleDeckModels[side][slot], ship.crewCount, ship.type);
                            }
                        }
                        if (ship.hullDamage > s_sunkDamage) {
                            ship.flags = ship.flags & ~BSF_InBattle;
                            if (slot == 0) {
                                if (side != 0) {
                                    g_textFormatter.SetText("The enemy ship sinks beneath the waves.\n");
                                    g_shipBattleOutcome = SBO_SunkShip;
                                } else {
                                    g_textFormatter.SetText(g_player.nShips == 1
                                                          ? "Your ship sinks beneath the waves and\nyou are washed up "
                                                            "on a deserted island.\n"
                                                          : "Your ship sinks beneath the waves,\nyou are pulled from "
                                                            "the water\nby your comrades.\n");
                                    g_shipBattleOutcome = SBO_PlayerShipSunk;
                                }
                                int answer = 0;
                                // The PvP battle has no "play again": it ends, and the ABORT DoPvpBattle sends on
                                // the way out ends the peer's side with it.
                                if (!g_bRealShipBattle && !g_bPvpBattle) {
                                    g_textFormatter.AppendText("Play again?\n Arghh, No.\n OK, Sail Ho!\n");
                                    answer = ShowMessageBox(0xae, 0x134, "sinking.pcx", 0, (unsigned long)-1, NULL,
                                                                   NULL, -1, 0, 0);
                                    g_boardingCounter = 0;
                                }
                                g_battleEndCode = answer == 1 ? BEC_PlayAgain : BEC_Quit;
                            }
                        }
                    }

                    // The effect pool.
                    for (int i = 0; i < BATTLE_EFFECT_COUNT; i++) {
                        BattleEffect& effect = g_battleEffects[i];
                        if (effect.x == 0) {
                            continue;
                        }
#ifdef PIRATES_MODERN
                        // The age in nominal ticks; it is drawn with its fraction. (As in the original, the pool ages
                        // once for each ship in the battle.)
                        int effectTimeMs = (int)((effect.age + s_effectAgeCarry[i]) * 50);
                        bool effectAges = !(g_gameFlags & GF_Paused);
                        if (effectAges) {
                            StepWithCarry(effect.age, s_effectAgeCarry[i], g_battleTicks);
                        }
#endif
                        if (effect.kind == BEK_Explosion) {
#ifdef PIRATES_MODERN
                            DrawModelAt(&g_shipExplosionModel, SceneX(effect.x), SceneY(effect.y), effect.z,
                                         effect.angleX, effect.angleY, effect.angleZ, -1, effectTimeMs,
                                         (i % CANNON_EFFECT_VARIANTS + 3) * 10 / 4 * 10);
                            if (effectAges && effect.age > s_explosionTicks) {
                                effect.x = 0;
                            }
#else
                            DrawModelAt(&g_shipExplosionModel, SceneX(effect.x), SceneY(effect.y), effect.z,
                                         effect.angleX, effect.angleY, effect.angleZ, -1, effect.age * 50,
                                         (i % CANNON_EFFECT_VARIANTS + 3) * 10 / 4 * 10);
                            if (!(g_gameFlags & GF_Paused) && ++effect.age > s_explosionTicks) {
                                effect.x = 0;
                            }
#endif
                        } else {
                            SceneModel* impact = &g_cannonHitImpactModels[i % CANNON_EFFECT_VARIANTS];
                            if (impact != NULL) {
                                impact->m_bLightsScene = true;
#ifdef PIRATES_MODERN
                                DrawModelAt(impact, SceneX(effect.x), SceneY(effect.y), effect.z, effect.angleX,
                                             effect.angleY, effect.angleZ, -1, effectTimeMs, 12);
#else
                                DrawModelAt(impact, SceneX(effect.x), SceneY(effect.y), effect.z, effect.angleX,
                                             effect.angleY, effect.angleZ, -1, effect.age * 50, 12);
#endif
                            }
#ifdef PIRATES_MODERN
                            if (effectAges && effect.age > s_impactTicks) {
#else
                            if (!(g_gameFlags & GF_Paused) && ++effect.age > s_impactTicks) {
#endif
                                effect.x = 0;
                            }
                        }
                    }
                    if (ship.shotsRemainingInSalvo > 0 || g_boardingCounter != 0) {
#ifdef PIRATES_MODERN
                        DrawModelAtF(&g_smokeExplosionModel, SceneXF(ship.xPos), SceneYF(ship.yPos), 10,
                                     ship.heading - ANGLE_HALF_TURN, 0, 0, -1, 0, g_shipTypes[ship.type].size * 5 / 4);
#else
                        DrawModelAt(&g_smokeExplosionModel, SceneX(ship.xPos), SceneY(ship.yPos), 10,
                                     ship.heading - ANGLE_HALF_TURN, 0, 0, -1, 0, g_shipTypes[ship.type].size * 5 / 4);
#endif
                    }

                    // The ship's cannonballs: the muzzle flash, the flight, the splash or the hit.
                    int muzzleLights = 0;
                    for (int i = 0; i < CANNONBALLS_PER_SHIP; i++) {
                        CannonBall& ball = g_cannonBalls[index * CANNONBALLS_PER_SHIP + i];
                        if (ball.xPos == 0) {
                            continue;
                        }
#ifdef PIRATES_MODERN
                        BallClock& clock = s_ballClocks[index * CANNONBALLS_PER_SHIP + i];
                        if ((int)floor(clock.progress) != ball.progress) {
                            clock.progress = ball.progress;
                            clock.carryX = 0.0;
                            clock.carryY = 0.0;
                            clock.rolledProgress = s_ballNotRolled;
                        }
#endif
                        g_sidesFiring |= 1 << side;
                        int variant = i % CANNON_EFFECT_VARIANTS;
                        SceneModel* ballModel = g_cannonBallModels[side][slot][i];
                        int fireTicks = (int)(g_cannonFireModels[variant].GetAnimationDuration(-1) * -1000.0f) / -100;
                        if (ball.progress > ball.maxProgress - fireTicks) {
#ifdef PIRATES_MODERN
                            // The flash's time with the fraction of the frame.
                            int sinceFired = ball.maxProgress - ball.progress;
                            double sinceFiredTicks = ball.maxProgress - clock.progress;
                            int lightTimeMs = (int)(sinceFiredTicks * 25);
                            int fireTimeMs = (int)(sinceFiredTicks * 60);
#else
                            int sinceFired = ball.maxProgress - ball.progress;
                            int lightTimeMs = sinceFired * 25;
                            int fireTimeMs = sinceFired * 60;
#endif
                            int muzzleX = SafeGetAxisAlignedDistance(ball.heading, 12500) + ball.firedFromX * 8 / 8;
                            int muzzleY =
                                SafeGetAxisAlignedDistance(ball.heading + ANGLE_QUARTER_TURN, 12500) + ball.firedFromY * 8 / 8;
                            int waterZ = (int)g_pWater->m_height;
                            if (sinceFired > 0 && muzzleLights < 2) {
                                g_cannonLightModel.m_bLightsScene = true;
                                DrawModelAt(&g_cannonLightModel, SceneX(muzzleX), SceneY(muzzleY), waterZ + 15,
                                             g_cannonBalls[index * CANNONBALLS_PER_SHIP].heading,
                                             ANGLE_QUARTER_TURN -
                                                 ((ball.shotType == SHT_Chain) * 4 + 4) * ANGLE_DEGREES(5),
                                             0, -1, lightTimeMs, 1);
                                muzzleLights++;
                            }
                            DrawModelAt(&g_cannonFireModels[variant], SceneX(muzzleX), SceneY(muzzleY), waterZ + 15,
                                         g_cannonBalls[index * CANNONBALLS_PER_SHIP].heading, 0, 0, -1, fireTimeMs,
                                         ShipModelSize(ship.type));
                        }
                        bool paused = (g_gameFlags & GF_Paused) != 0;
#ifdef PIRATES_MODERN
                        // The progress counts down the frame's ticks. The ball flies a step a tick while its progress is
                        // above 2 (the original's moves on its frames down to 2), so the frame that lands it still
                        // flies the part of it before.
                        double fromProgress = clock.progress;
                        int fromX = ball.xPos;
                        int fromY = ball.yPos;
                        double flown = 0.0;
                        if (!paused) {
                            clock.progress -= g_battleTicks;
                            ball.progress = (int)floor(clock.progress);
                            flown = fromProgress - 2.0;
                            if (flown < 0.0) {
                                flown = 0.0;
                            } else if (flown > g_battleTicks) {
                                flown = g_battleTicks;
                            }
                            if (flown > 0.0) {
                                StepWithCarry(ball.xPos, clock.carryX,
                                              SafeGetAxisAlignedDistance(ball.heading, GetShotStep(ball.shotType)) * flown);
                                StepWithCarry(ball.yPos, clock.carryY,
                                              SafeGetAxisAlignedDistance(ball.heading + ANGLE_QUARTER_TURN,
                                                                         GetShotStep(ball.shotType)) *
                                                  flown);
                            }
                        }
#else
                        if (!paused) {
                            ball.progress--;
                        }
#endif
                        if (ball.progress > 1) {
#ifdef PIRATES_MODERN
                            // (Moved with the progress, above.)
#else
                            if (!paused) {
                                ball.xPos += SafeGetAxisAlignedDistance(ball.heading, GetShotStep(ball.shotType));
                                ball.yPos += SafeGetAxisAlignedDistance(ball.heading + ANGLE_QUARTER_TURN,
                                                                        GetShotStep(ball.shotType));
                            }
#endif
                            int waterZ = (int)g_pWater->m_height;
#ifdef PIRATES_MODERN
                            // On the fractional progress.
                            if (g_battleShotSpeed > 1) {
                                ball.altitude = GetFastBallArc(ball, clock.progress);
                            } else {
                                ball.altitude = SafeGetAxisAlignedDistance(
                                                    WrapToInt((int)(0x80000000u / (unsigned int)ball.maxProgress) *
                                                              clock.progress),
                                                    ball.maxProgress * 100) / 2;
                            }
#else
                            {
                                ball.altitude =
                                    SafeGetAxisAlignedDistance((int)(0x80000000u / (unsigned int)ball.maxProgress) *
                                                                   ball.progress,
                                                               ball.maxProgress * 100) / 2;
                            }
#endif
                            int sizeDivisor = (g_gameFlags & GF_CloseView | 0x80) >> 6;
#ifdef PIRATES_MODERN
                            // Once a nominal tick, on the frame the ball's progress ticks over; held on the frames
                            // between (rolled every drawn frame, the shot tumbled and the shadow flickered faster the
                            // higher the frame rate).
                            if (!paused && clock.rolledProgress != ball.progress) {
                                clock.rolledProgress = ball.progress;
                                if (ball.shotType == SHT_Chain) {
                                    clock.spinY = rand() % 72 * ANGLE_DEGREES(5);
                                    clock.spinX = rand() % 72 * ANGLE_DEGREES(5);
                                } else {
                                    clock.spinY = 0;
                                    clock.spinX = rand() % 72 * ball.shotType * ANGLE_DEGREES(5);
                                }
                                if (ball.shotType != SHT_Round) {
                                    clock.shadowSize = rand() % 15 + 4;
                                }
                            }
#endif
                            if (ball.shotType == SHT_Chain) {
                                ball.altitude *= 2;
#ifdef PIRATES_MODERN
                                int spinY = paused ? 0 : clock.spinY;
                                int spinX = paused ? 0 : clock.spinX;
#else
                                int spinY = paused ? 0 : rand() % 72 * ANGLE_DEGREES(5);
                                int spinX = (g_gameFlags & GF_Paused) ? 0 : rand() % 72 * ANGLE_DEGREES(5);
#endif
#ifdef PIRATES_MODERN
                                DrawModelAtF(ballModel, SceneXF(ball.xPos), SceneYF(ball.yPos),
                                             (ball.altitude / 100 + waterZ) * 10 / 4, spinX, spinY, 0, -1, 0,
                                             (ball.shotType != SHT_Round ? 10000 : 6000) / 4 / sizeDivisor);
#else
                                DrawModelAt(ballModel, SceneX(ball.xPos), SceneY(ball.yPos),
                                             (ball.altitude / 100 + waterZ) * 10 / 4, spinX, spinY, 0, -1, 0,
                                             (ball.shotType != SHT_Round ? 10000 : 6000) / 4 / sizeDivisor);
#endif
                            } else {
#ifdef PIRATES_MODERN
                                int spinX = paused ? 0 : clock.spinX;
#else
                                int spinX = paused ? 0 : rand() % 72 * ball.shotType * ANGLE_DEGREES(5);
#endif
#ifdef PIRATES_MODERN
                                DrawModelAtF(ballModel, SceneXF(ball.xPos), SceneYF(ball.yPos),
                                             (ball.altitude / 100 + waterZ) * 10 / 4, spinX, 0, 0, -1, 0,
                                             (ball.shotType != SHT_Round ? 8000 : 5000) / 4 / sizeDivisor);
#else
                                DrawModelAt(ballModel, SceneX(ball.xPos), SceneY(ball.yPos),
                                             (ball.altitude / 100 + waterZ) * 10 / 4, spinX, 0, 0, -1, 0,
                                             (ball.shotType != SHT_Round ? 8000 : 5000) / 4 / sizeDivisor);
#endif
                            }
#ifdef PIRATES_MODERN
                            DrawModelAtF(&g_smokeTrailModel, SceneXF(ball.xPos), SceneYF(ball.yPos),
                                         (ball.altitude / 100 + waterZ) * 10 / 4, 0, 0, 0, -1,
                                         g_currentScaledInputLogTimeMs, (ball.shotType != SHT_Round ? 1000 : 500) / 4);
#else
                            DrawModelAt(&g_smokeTrailModel, SceneX(ball.xPos), SceneY(ball.yPos),
                                         (ball.altitude / 100 + waterZ) * 10 / 4, 0, 0, 0, -1,
                                         (int)(g_currentScaledInputLogTimeSecs * 1000.0f),
                                         (ball.shotType != SHT_Round ? 1000 : 500) / 4);
#endif
                            int shadowSize;
                            if (ball.shotType == SHT_Round) {
                                shadowSize = 16;
                            } else if (g_gameFlags & GF_Paused) {
                                shadowSize = 4;
                            } else {
#ifdef PIRATES_MODERN
                                shadowSize = clock.shadowSize;
#else
                                shadowSize = rand() % 15 + 4;
#endif
                            }
#ifdef PIRATES_MODERN
                            DrawModelAtF(&g_cannonBallShadowModel, SceneXF(ball.xPos), SceneYF(ball.yPos),
                                         (float)(waterZ + 10), 0, 0, 0, -1, 0, shadowSize);
#else
                            DrawModelAt(&g_cannonBallShadowModel, SceneX(ball.xPos), SceneY(ball.yPos), waterZ + 10, 0,
                                         0, 0, -1, 0, shadowSize);
#endif
                        } else {
                            if (ball.progress <= -53) {
                                ball.xPos = 0;
                                continue;
                            }
                            int landed = 1 - ball.progress;
#ifdef PIRATES_MODERN
                            // The ticks since it landed with their fraction, for the effects' times.
                            double landedTicks = 1.0 - clock.progress;
                            if (landedTicks < 0.0) {
                                landedTicks = 0.0;
                            }
#endif
                            if (ball.hitState == -1) {
                                // In the water: the splash, the ball sinking and fading.
#ifdef PIRATES_MODERN
                                int splashTime = (int)(landedTicks * 32);
#else
                                int splashTime = landed * 32;
#endif
                                if (splashTime <=
                                    (int)(g_cannonBallSplashModels[variant].GetAnimationDuration(-1) * 1000.0f)) {
                                    DrawModelAt(&g_cannonBallSplashModels[variant], SceneX(ball.xPos), SceneY(ball.yPos),
                                                 10, 0, 0, 0, -1, splashTime, 25);
                                }
                                if (!(g_gameFlags & GF_Paused)) {
                                    // At the original's speed whatever the battle's: the sinking ball's drift.
                                    int slowing = landed / 2 + 1;
#ifdef PIRATES_MODERN
                                    StepWithCarry(ball.xPos, clock.carryX,
                                                  SafeGetAxisAlignedDistance(ball.heading,
                                                                             GetBaseShotStep(ball.shotType) / slowing) *
                                                      g_battleTicks);
                                    StepWithCarry(ball.yPos, clock.carryY,
                                                  SafeGetAxisAlignedDistance(ball.heading + ANGLE_QUARTER_TURN,
                                                                             GetBaseShotStep(ball.shotType) / slowing) *
                                                      g_battleTicks);
#else
                                    ball.xPos += SafeGetAxisAlignedDistance(
                                        ball.heading, GetBaseShotStep(ball.shotType) / slowing);
                                    ball.yPos += SafeGetAxisAlignedDistance(
                                        ball.heading + ANGLE_QUARTER_TURN,
                                        GetBaseShotStep(ball.shotType) / slowing);
#endif
                                }
#ifdef PIRATES_MODERN
                                DrawModelAtF(ballModel, SceneXF(ball.xPos), SceneYF(ball.yPos),
                                             (int)floor(clock.progress * 2 + 4), 0, 0, 0, -1, 0,
                                             1250 / ((g_gameFlags & GF_CloseView | 0x80) >> 6));
                                int fade = (int)(-clock.progress * 2);
#else
                                DrawModelAt(ballModel, SceneX(ball.xPos), SceneY(ball.yPos), ball.progress * 2 + 4, 0,
                                             0, 0, -1, 0, 1250 / ((g_gameFlags & GF_CloseView | 0x80) >> 6));
                                int fade = -ball.progress * 2;
#endif
                                if (fade < 0) {
                                    fade = 0;
                                } else if (fade > 80) {
                                    fade = 80;
                                }
                                ballModel->SetOpacity(80 - fade, 0);
#ifdef PIRATES_MODERN
                                // The splash once, in the frame the progress passes 0 (the original's, at 0, steps
                                // past it when paused there).
                                if (!paused && (int)floor(fromProgress) > 0 && ball.progress <= 0) {
#else
                                if (ball.progress == 0) {
                                    if (g_gameFlags & GF_Paused) {
                                        ball.progress = -1;
                                    }
#endif
                                    CannonBallSound& sound = g_cannonBallSounds[side][slot][i];
                                    QueueStopSound3D(&sound.sound, sound.script, -1.0f);
                                    sound.script = -1;
                                    QueuePlaySound3D(S3D_ShipBattle_WaterCannonHit,
                                              NiPoint3((float)SceneX(ball.xPos), (float)SceneY(ball.yPos), 25.0f), -1, -1,
                                              -1, -1, 0, -1.0f, -1);
                                }
                            } else if (i & 1) {
                                // A hit: the flash on the ship.
                                const BattleShip& hit = g_battleShips[(1 - side) * BATTLE_SIDE_SLOTS + ball.hitState];
#ifdef PIRATES_MODERN
                                DrawModelAt(&g_cannonFlashModel, SceneX(ball.xPos), SceneY(ball.yPos),
                                             ball.altitude / 100 / 4 + 50, 0, 0, 0, -1, (int)(landedTicks * 99),
                                             g_shipTypes[hit.type].size * 40 / 4);
#else
                                DrawModelAt(&g_cannonFlashModel, SceneX(ball.xPos), SceneY(ball.yPos),
                                             ball.altitude / 100 / 4 + 50, 0, 0, 0, -1, landed * 99,
                                             g_shipTypes[hit.type].size * 40 / 4);
#endif
                                if (landed > 5) {
                                    ball.xPos = 0;
                                }
                            } else {
                                // A hit: the impact, drifting downwind.
                                if (!paused) {
#ifdef PIRATES_MODERN
                                    StepWithCarry(ball.xPos, clock.carryX,
                                                  -SafeGetAxisAlignedDistance(g_battleWindFromHeading,
                                                                              GetBaseShotStep(ball.shotType) / 2) *
                                                      g_battleTicks);
                                    StepWithCarry(ball.yPos, clock.carryY,
                                                  -SafeGetAxisAlignedDistance(g_battleWindFromHeading + ANGLE_QUARTER_TURN,
                                                                              GetBaseShotStep(ball.shotType) / 2) *
                                                      g_battleTicks);
#else
                                    ball.xPos -= SafeGetAxisAlignedDistance(g_battleWindFromHeading,
                                                                            GetBaseShotStep(ball.shotType) / 2);
                                    ball.yPos -= SafeGetAxisAlignedDistance(g_battleWindFromHeading + ANGLE_QUARTER_TURN,
                                                                            GetBaseShotStep(ball.shotType) / 2);
#endif
                                }
                                int hitType = g_battleShips[(1 - side) * BATTLE_SIDE_SLOTS + ball.hitState].type;
#ifdef PIRATES_DC
                                int size = ((DcShipTier(hitType) + 3) * (g_shipTypes[hitType].size + 3) + 50) / 4;
#else
                                int size = ((hitType / SHIP_KINDS + 3) * (g_shipTypes[hitType].size + 3) + 50) / 4;
#endif
                                SceneModel* impact = &g_cannonHitImpactModels[variant];
                                if (impact != NULL) {
                                    impact->m_bLightsScene = true;
#ifdef PIRATES_MODERN
                                    DrawModelAt(impact, SceneX(ball.xPos), SceneY(ball.yPos),
                                                 (ball.altitude / 100 + 150) / 4, ball.heading + ANGLE_QUARTER_TURN,
                                                 ANGLE_QUARTER_TURN, 0, -1, (int)(landedTicks * 50), size);
#else
                                    DrawModelAt(impact, SceneX(ball.xPos), SceneY(ball.yPos),
                                                 (ball.altitude / 100 + 150) / 4, ball.heading + ANGLE_QUARTER_TURN,
                                                 ANGLE_QUARTER_TURN, 0, -1, landed * 50, size);
#endif
                                }
                                if (landed > 50) {
                                    ball.xPos = 0;
                                }
                            }
                        }

                        // Low enough to hit the other side's ships.
#ifdef PIRATES_MODERN
                        // The fast shot hits along the whole flight: its path this frame is tested against each of
                        // the other side's hulls, and the first it enters is hit, where it entered.
                        int fastTarget = -1;
                        if (g_battleShotSpeed > 1 && !paused && flown > 0.0) {
                            int fromAltitude =
                                GetFastBallArc(ball, fromProgress) * (ball.shotType == SHT_Chain ? 2 : 1);
                            int waterZ = (int)g_pWater->m_height;
                            NiPoint3 from = GetFastBallScenePoint(fromX, fromY, fromAltitude, waterZ);
                            NiPoint3 to = GetFastBallScenePoint(ball.xPos, ball.yPos, ball.altitude, waterZ);
                            float first = 2.0f;
                            for (int target = 0; target < BATTLE_SIDE_SLOTS; target++) {
                                const BattleShip& candidate = g_battleShips[(1 - side) * BATTLE_SIDE_SLOTS + target];
                                if (!(candidate.flags & BSF_InBattle)) {
                                    continue;
                                }
                                float entry = GetFastBallHullEntry(candidate, g_battleHullModels[1 - side][target], from,
                                                                   to, waterZ);
                                if (entry >= 0.0f && entry < first) {
                                    first = entry;
                                    fastTarget = target;
                                }
                            }
                            if (fastTarget != -1) {
                                ball.xPos = fromX + (int)((ball.xPos - fromX) * first);
                                ball.yPos = fromY + (int)((ball.yPos - fromY) * first);
                                ball.altitude = fromAltitude + (int)((ball.altitude - fromAltitude) * first);
                            }
                        }
                        // The original's ball is tested once a nominal tick, as the original tests it once a frame: for
                        // each progress the frame passed into, its roll (1 in progress / 2) and then the ball where it
                        // is drawn. Tested every frame instead, the ball would be caught crossing a narrow hull that
                        // the original's tick positions (a step, 10 scene units, apart) step over, and from progress 3
                        // down, where the roll always passes, it hits more the higher the frame rate.
                        bool hits[BATTLE_SIDE_SLOTS] = {false, false, false, false};
                        bool anyHit = false;
                        if (g_battleShotSpeed > 1) {
                            if (fastTarget != -1) {
                                hits[fastTarget] = true;
                                anyHit = true;
                            }
                        } else if (!paused) {
                            for (int progress = (int)floor(fromProgress) - 1; progress >= ball.progress && !anyHit;
                                 progress--) {
                                if (progress >= s_ballHitWindow || progress < 0) {
                                    continue;
                                }
                                int chance = progress / 2;
                                for (int target = 0; target < BATTLE_SIDE_SLOTS; target++) {
                                    if (!(g_battleShips[(1 - side) * BATTLE_SIDE_SLOTS + target].flags & BSF_InBattle)) {
                                        continue;
                                    }
                                    if (chance > 0 && rand() % chance != 0) {
                                        continue;
                                    }
                                    if (!ModelsCollide(g_cannonBallModels[side][slot][i],
                                                       g_battleHullModels[1 - side][target])) {
                                        continue;
                                    }
                                    hits[target] = true;
                                    anyHit = true;
                                }
                            }
                        }
                        if (anyHit) {
#else
                        if (!(g_gameFlags & GF_Paused) && ball.progress < s_ballHitWindow && ball.progress >= 0) {
#endif
                            // What a hit does (eHitEffect), by shot type: one of five at random.
                            signed char hitEffects[3][5] = {
                                {HIT_Sails, HIT_Crew, HIT_Cannon, HIT_Cannon, HIT_Hull},
                                {HIT_None, HIT_Sails, HIT_Sails, HIT_Sails, HIT_Crew},
                                {HIT_None, HIT_Crew, HIT_Crew, HIT_Crew, HIT_Sails},
                            };
                            for (int target = 0; target < BATTLE_SIDE_SLOTS; target++) {
                                BattleShip& hitShip = g_battleShips[(1 - side) * BATTLE_SIDE_SLOTS + target];
                                BattleShip& enemy = g_battleShips[BATTLE_SIDE_SLOTS + target];
                                if (!(hitShip.flags & BSF_InBattle)) {
                                    continue;
                                }
#ifdef PIRATES_MODERN
                                if (!hits[target]) {
                                    continue;
                                }
#else
                                {
                                    int chance = ball.progress / 2;
                                    if (chance > 0 && rand() % chance != 0) {
                                        continue;
                                    }
                                    if (!ModelsCollide(g_cannonBallModels[side][slot][i],
                                                       g_battleHullModels[1 - side][target])) {
                                        continue;
                                    }
                                }
#endif
                                bool hitSound = true;
#ifdef PIRATES_MODERN
                                // Cheat (cheats/CheatCommands.h): the player's ships are not hit. The difficulty
                                // clause is single-player's accessibility mechanic; a PvP battle skips it for the
                                // peer's shots -- both players are at the wheel and the match's difficulty is the
                                // one they armed at, and at Adventurer with no captured flag the clause made a
                                // peer's broadsides deal nothing. Its rand() % 4 short-circuits away in PvP, so
                                // this machine's stream shifts from here on: owner-authoritative damage owes no
                                // mid-battle parity (the seeded setup's parity is spent before combat, and the
                                // shooter's sim is effects-only -- the victim's decision is what STATE carries).
                                if ((side == 0 || g_bPvpBattle ||
                                     (rand() % 4 <= g_bPersistentFoe + g_difficulty &&
                                      ((g_hintFlags & HF_CapturedShip) || g_difficulty > DIF_Adventurer))) &&
                                    g_boardingCounter == 0 && !(side != 0 && g_bCheatInvulnerable)) {
#else
                                // The difficulty clause is single-player's accessibility mechanic; a PvP battle
                                // skips it for the peer's shots (the PIRATES_MODERN variant above documents it).
                                if ((side == 0 || g_bPvpBattle ||
                                     (rand() % 4 <= g_bPersistentFoe + g_difficulty &&
                                      ((g_hintFlags & HF_CapturedShip) || g_difficulty > DIF_Adventurer))) &&
                                    g_boardingCounter == 0) {
#endif
                                    // The PvP battle: the player's own shots are effects only against the enemy
                                    // puppet -- its damage is the peer's to decide, and its STATE carries it back.
                                    // (The peer's shots arrive as FIRE packets and are spawned from the puppet at
                                    // this side's ship, to be resolved against it: the victim decides its own damage.)
                                    if (!g_bPvpBattle || side != 0)
                                    switch (hitEffects[ball.shotType][rand() % 5]) {
                                        case HIT_Sails: {
                                            int sailHit = ((hitShip.flags & BSF_FullSails) ? 100 : 50) /
                                                          g_shipTypes[hitShip.type].size;
                                            hitShip.sailDamage += rand1(sailHit) + 1;
                                            if (side == 0 && g_difficulty == DIF_Apprentice && g_bPersistentFoe == 0) {
                                                enemy.sailDamage = hitShip.sailDamage + 5;
                                            }
                                            int sail = hitShip.sailDamage;
                                            if (sail < 0) {
                                                sail = 0;
                                            } else if (sail > 100) {
                                                sail = 100;
                                            }
                                            hitShip.sailDamage = sail;
                                            if (sail < 0) {
                                                sail = 0;
                                            } else if (sail > 100) {
                                                sail = 100;
                                            }
                                            g_battleHullModels[1 - side][target]->SetSailDamage(sail);
                                            if (g_currentScaledInputLogTimeSecs > g_lastSailHitSoundTime) {
                                                QueuePlaySound3D(S3D_ShipBattle_SailTear, g_battleSidePositions[1 - side], -1, -1, -1, -1,
                                                          0, -1.0f, -1);
                                                g_lastSailHitSoundTime = (float)g_currentScaledInputLogTimeSecs;
                                            }
                                            hitSound = false;
                                            if (side != 0) {
                                                RumblePad(0.5f, 0.1f, 1000);
                                            }
                                            break;
                                        }
                                        case HIT_Crew: {
                                            int crewHit;
                                            if (hitShip.upgrades & SU_IronScantlings) {
                                                crewHit = hitShip.crewCount / 24 + 2;
                                            } else {
                                                crewHit = hitShip.crewCount / 16 + 3;
                                            }
                                            hitShip.crewCount -= rand1(crewHit);
                                            hitShip.crewCount--;
                                            if (hitShip.crewCount < 1) {
                                                hitShip.crewCount = 1;
                                            } else if (hitShip.crewCount != 0 && rand() % 3 == 0) {
                                                BlastOverboard(1 - side, ball.xPos, ball.yPos, 2000, 0, 0);
                                            }
#ifdef PIRATES_BUGFIX
                                            // The original updates the hull model's crew; every other crew change
                                            // (and the crew animation) is on the deck model.
                                            ShowCrewOnDeck(g_battleDeckModels[1 - side][target], hitShip.crewCount,
                                                           hitShip.type);
#else
                                            ShowCrewOnDeck(g_battleHullModels[1 - side][target], hitShip.crewCount,
                                                           hitShip.type);
#endif
                                            break;
                                        }
                                        case HIT_Cannon:
                                            if (g_difficulty != DIF_Apprentice || side == 0) {
                                                if (hitShip.cannons != 0) {
                                                    hitShip.cannons--;
                                                    if (hitShip.cannons < 0) {
                                                        hitShip.cannons = 0;
                                                    }
                                                    if (hitShip.cannons != 0 && rand() % 2 != 0) {
                                                        BlastOverboard(DBT_CannonBarrel, ball.xPos, ball.yPos, 2000, 0, 0);
                                                    }
                                                }
                                                if (side == 0) {
                                                    break;
                                                }
                                            }
                                            RumblePad(1.0f, 1.0f, 500);
                                            break;
                                        case HIT_Hull: {
                                            g_hullDamageBeforeHit[1 - side][target] = hitShip.hullDamage;
                                            int hullHit = (hitShip.upgrades & SU_IronScantlings) ? 100 : 150;
                                            hitShip.hullDamage += rand1(hullHit) / g_shipTypes[hitShip.type].size + 1;
                                            if (side == 0 && g_difficulty == DIF_Apprentice && g_bPersistentFoe == 0) {
                                                enemy.hullDamage = hitShip.hullDamage + 3;
                                            }
                                            if (hitShip.hullDamage > s_blowoutDamage) {
                                                SceneModel* blowout = g_blowoutModels[rand() % BLOWOUT_EFFECTS];
                                                TimedEffect* effect = AddTimedEffect(
                                                    &g_timedEffects, blowout, 0, SceneX(ball.xPos), SceneY(ball.yPos), 20,
                                                    ball.heading + ANGLE_QUARTER_TURN, 0, 0, ShipModelSize(hitShip.type),
                                                    (int)(blowout->GetAnimationDuration(-1) * 1000.0f), 100, -1);
                                                effect->ageMs = 0.5f;
                                            }
                                            if (side == 0 && enemy.hullDamage >= 100) {
                                                int mission = g_ships[enemy.shipIndex].missionIndex;
                                                if (mission > 0 && g_missions[mission].basicType == BMT_VillainRoaming) {
                                                    enemy.hullDamage = 99;
                                                }
                                            }
                                            SceneModel* hitHull = g_battleHullModels[1 - side][target];
#ifdef PIRATES_DC
                                            hitHull->SetHullShader(DcSharedShipKind(hitShip.type) != 0);
#else
                                            hitHull->SetHullShader(hitShip.type % SHIP_KINDS != 0);
#endif
                                            int damage = hitShip.hullDamage;
                                            if (damage < 0) {
                                                damage = 0;
                                            } else if (damage > 100) {
                                                damage = 100;
                                            }
                                            hitHull->SetHullDamage(damage);
                                            if (rand() % 2 != 0) {
                                                BlastOverboard(DBT_Barrel, ball.xPos, ball.yPos, 2000, 0, 0);
                                            }
                                            if (side != 0) {
                                                RumblePad(0.8f, 0.2f, 2000);
                                            }
                                            break;
                                        }
                                    }
                                }
                                PlayHullHitSounds(g_battleHullModels[1 - side][target], g_battleHullModels[0][0], 1 - side,
                                             target);
                                if (hitSound && g_currentScaledInputLogTimeSecs > g_lastHitSoundTime) {
                                    QueuePlaySound3D((hitShip.upgrades & SU_IronScantlings) ? S3D_ShipBattle_ShipHitScantlings : S3D_ShipBattle_ShipCannonHit,
                                              g_cannonBallModels[side][slot][i]->GetRoot()->GetWorldTranslate(), -1, -1,
                                              -1, -1, 0, -1.0f, -1);
                                    g_lastHitSoundTime = (float)g_currentScaledInputLogTimeSecs;
                                }
                                ball.progress = 0;
                                ball.hitState = target;
                                CannonBallSound& sound = g_cannonBallSounds[side][slot][i];
                                QueueStopSound3D(&sound.sound, sound.script, -1.0f);
                                sound.script = -1;
                            }
                        }
                    }

                    // Sails being changed; guns being reloaded.
                    if (ship.hullDamage < WRECK_DAMAGE) {
                        if (ship.sailDamage < 100 && side == 0 && g_battleShips[slot].sailChangeLeft != 0) {
                            BattleShip& own = g_battleShips[slot];
                            if (!(g_gameFlags & GF_Paused)) {
#ifdef PIRATES_MODERN
                                StepDownWithCarry(own.sailChangeLeft, g_battleShipCarry[slot].sailChangeLeft,
                                                  g_battleTicks);
                                if (own.sailChangeLeft < 0) {
                                    own.sailChangeLeft = 0;
                                }
#else
                                own.sailChangeLeft--;
#endif
                            }
                            int spread;
                            if (own.flags & BSF_FullSails) {
                                spread = own.sailChangeLeft * 50 / own.sailChangeLength + 50;
                            } else {
                                spread = 100 - own.sailChangeLeft * 50 / own.sailChangeLength;
                            }
                            g_battleHullModels[0][slot]->SetSailSpread(spread);
                            if (own.sailChangeLeft == 0) {
                                own.flags = own.flags ^ BSF_FullSails;
                            }
                        } else {
                            if (ship.reloadTimeLeft != 0) {
                                if (!(g_gameFlags & GF_Paused)) {
#ifdef PIRATES_MODERN
                                    StepDownWithCarry(ship.reloadTimeLeft, g_battleShipCarry[index].reloadTimeLeft,
                                                      g_battleTicks);
                                    if (ship.reloadTimeLeft < 0) {
                                        ship.reloadTimeLeft = 0;
                                    }
#else
                                    ship.reloadTimeLeft--;
#endif
                                }
                                if (ship.reloadTimeLeft == 0 && side == 0) {
                                    QueuePlaySound2D(S2D_ShipBattle_CannonReload, -1, -1, -1, NULL, -1.0f, -1);
                                    RumblePad(1.0f, 1.0f, 200);
                                }
                            }
                            if (ship.sailDamage < 100 && side != 0) {
                                hull->SetSailSpread(ship.sailChangeLeft);
                            }
                        }
                    }

                    // The broadside fires a gun at a time, from along the ship's length.
#ifdef PIRATES_MODERN
                    // The stagger is rolled once a nominal tick, as the original rolls it once a frame: on each of the
                    // frame's whole ticks.
                    for (int tick = 0; tick < g_battleWholeTicks; tick++)
#endif
                    while (ship.shotsRemainingInSalvo > 0) {
                        if (rand() % ship.shotsRemainingInSalvo > ship.shotsRemainingInSalvo / 3) {
                            break;
                        }
                        ship.shotsRemainingInSalvo--;
                        int broadside = g_cannonBalls[index * CANNONBALLS_PER_SHIP].heading;
                        int gunX = ship.xPos / 100;
                        int gunY = ship.yPos / 100;
                        int along = (rand() % 11 - 5) * g_shipTypes[ship.type].size * 10;
                        gunX += SafeGetAxisAlignedDistance(ship.heading, along);
                        gunY += SafeGetAxisAlignedDistance(ship.heading + ANGLE_QUARTER_TURN, along);
                        FireCannon(side, slot, gunX * 100, gunY * 100);
                        int reach = (g_muzzleFlashOffset + g_shipTypes[ship.type].size * 2) * 10;
                        DrawModelAt(&g_cannonFlashModel,
                                     (SafeGetAxisAlignedDistance(broadside, reach) + gunX) / 4 + g_battleOriginXPosMed,
                                     (SafeGetAxisAlignedDistance(broadside + ANGLE_QUARTER_TURN, reach) + gunY) / 4 +
                                         g_battleOriginYPosMed,
                                     20, g_cannonBalls[index * CANNONBALLS_PER_SHIP].heading - ANGLE_HALF_TURN,
                                     ANGLE_QUARTER_TURN, 0, -1, 100, 70);
                    }
                }
            }

#ifdef PIRATES_PVP
            // The duel authority re-derives off the battle's counterpart when the net layer corrects it: the
            // resolution at battle start can guess (Net_CmdSetInBattle's last resort is the first peer, the host),
            // and the STATUS self-heal fixes the counterpart after DoPvpBattle cached s_bPvpBattleHost -- without
            // this the guess sticks and neither side counts the boarding. It runs before the counter every frame,
            // so the duel phase below reads the corrected authority too (the re-derive stops at the boarding's
            // goto, and the duel's authority is fixed when the boarding fires -- no mid-duel flip).
            if (g_bPvpBattle) {
                int pvpPeerSlot = Net_GetBattlePeerSlot();
                if (pvpPeerSlot != s_bPvpBattlePeerSlot) {
                    s_bPvpBattlePeerSlot = pvpPeerSlot;
                    s_bPvpBattleHost = Net_IsDuelAuthority();
                }
            }
#endif

            // Boarding: the ships touch with both crews alive; after s_boardingFrames the crews fight it out.
            {
                bool touching = ModelsCollide(g_battleHullModels[0][0], g_battleHullModels[1][0]);
                BattleShip& player = g_battleShips[0];
                BattleShip& enemy = g_battleShips[BATTLE_SIDE_SLOTS];
                if (((shipDistance < s_boardingRange && touching && enemy.crewCount != 0 && player.crewCount != 0) ||
                     g_boardingCounter != 0) &&
                    enemy.hullDamage < WRECK_DAMAGE && player.hullDamage < WRECK_DAMAGE) {
                    // The counter runs for the original's battle and the duel authority's net battle; the other
                    // side's does not (its ships collide and part, and it breaks out on the DUELSTART instead -- see
                    // below).
                    if (!(g_gameFlags & GF_Paused) && (!g_bPvpBattle || s_bPvpBattleHost)) {
#ifdef PIRATES_MODERN
                        // The first frame of the touch makes it 1 (it holds the ships together from then on, as the
                        // original's); then a nominal tick a tick.
                        if (g_boardingCounter == 0) {
                            g_boardingCounter = 1;
                            s_boardingCarry = 0.0;
                        } else {
                            StepWithCarry(g_boardingCounter, s_boardingCarry, g_battleTicks);
                        }
#else
                        g_boardingCounter++;
#endif
                    }
                    if (g_boardingCounter > s_boardingFrames) {
                        QueuePlaySound2D(S2D_ShipBattle_Crash, -1, -1, -1, NULL, -1.0f, -1);
                        g_textFormatter.SetText("The ships collide with a mighty crash!\n");
#ifdef PIRATES_PVP
                        if (g_bPvpBattle) {
                            // The duel the boarding forces (Phase 2b): the authority calls it here -- DUELSTART goes
                            // out with the duel's setup and the duel block below fights it out. No surrender, no
                            // melee, no message box: the outcome is the duel's. (Only the authority's counter runs,
                            // so only it reaches this; the other side breaks out on the DUELSTART from its poll.)
                            goto pvpDuel;
                        }
#endif
                        if (g_bRealShipBattle) {
                            if (rand1(player.crewCount * player.maneuverability) >
                                    (g_difficulty / 2 + 4) * enemy.crewCount * enemy.maneuverability &&
                                enemy.nation != NAT_Pirate) {
                                goto surrender;
                            }
                        }
                        if (enemy.nation > NAT_Pirate) {
                            goto surrender;
                        }
                        if (!g_bRealShipBattle) {
                            g_textFormatter.AppendText("@NUM Pirates vs. @NUM @NATIONALITY crewmen.\n", player.crewCount,
                                                 enemy.crewCount, enemy.nation);
                            if (player.crewCount * player.maneuverability > enemy.crewCount * enemy.maneuverability) {
                                g_textFormatter.AppendText("After a desperate melee the enemy\nship is taken. ");
                                g_shipBattleOutcome = SBO_PlayerCapturedShip;
                                QueuePlaySound2D(S2D_ShipBattle_Cheer, -1, -1, -1, NULL, -1.0f, -1);
                            } else {
                                g_textFormatter.AppendText("After a desperate melee you are\ncaptured and thrown in prison.\n");
                                g_shipBattleOutcome = SBO_MaroonedOrImprisoned;
                            }
                            g_textFormatter.AppendText("Play again?\n Arghh, No.\n OK, Sail Ho!\n");
                            g_battleEndCode = ShowMessageBox(0x11c, 0x13a, "snap", 0, (unsigned long)-1, NULL, NULL,
                                                                    -1, 0, 0) != 1
                                                  ? BEC_Quit
                                                  : BEC_PlayAgain;
                        } else {
                            goto melee;
                        }
                    }
                } else {
                    g_boardingCounter = 0;
#ifdef PIRATES_MODERN
                    s_boardingCarry = 0.0;
#endif
                }
            }

#ifdef PIRATES_PVP
            // Sailing away ends a PvP battle (2026-12-28): the original's player slip-away -- the range past which
            // "your ship slips away into the gathering dusk" -- which RunBattleShipAI never runs for a net battle,
            // is the battle loop's own now. Either side past the range ends it for both, a draw (no capture, no
            // plunder); the peer's side ends on this side's abort as any flee does. The range is the original's:
            // the escape hundreds less the time since a shot and the dusk bonus, the wider while balls fly -- so it
            // shrinks the longer a side goes without firing, and the side breaking off slips away first. The
            // boarding counter holds the ships together, so a battle that reached it is past slipping away.
            if (g_bPvpBattle && g_boardingCounter == 0 && !(g_gameFlags & GF_Paused) &&
                g_shipBattleOutcome == SBO_Undecided && shipDistance > PvpEscapeRange()) {
                g_textFormatter.SetText("As the range increases your ship slips away into the gathering dusk.\n");
                WordWrap(32, 0);
                g_shipBattleOutcome = SBO_Draw;
                g_battleEndCode = BEC_Quit;
            }
#endif

            // The debris pool: things thrown overboard fly, fall into the water, float; crewmen and barrels near the
            // player's ship are picked up.
            for (int i = 0; i < DEBRIS_COUNT; i++) {
                BattleDebris& debris = g_debris[i];
                if (debris.x == 0) {
                    continue;
                }
                if (!(g_gameFlags & GF_Paused)) {
#ifdef PIRATES_MODERN
                    // In the air, over the frame's ticks: the original's steps summed (each tick the rise is added,
                    // then gravity takes 10 from it), the moves and spins likewise.
                    BattleDebrisCarry& carry = g_debrisCarry[i];
                    double ticks = g_battleTicks;
                    if (debris.height > 0) {
                        double rise = debris.velocity[2] + carry.rise;
                        StepWithCarry(debris.height, carry.height, rise * ticks - 5 * ticks * ticks + 5 * ticks);
                        StepWithCarry(debris.velocity[2], carry.rise, -10 * ticks);
                        if (debris.height <= 0) {
                            debris.rotation[1] = 0;
                            debris.rotation[0] = 0;
                            debris.height = -2;
                            carry.height = 0.0;
                        } else {
                            StepWithCarry(debris.x, carry.x, debris.velocity[0] * 10 * ticks);
                            StepWithCarry(debris.y, carry.y, debris.velocity[1] * 10 * ticks);
                            if (debris.type != DBT_PlayerCrewman && debris.type != DBT_EnemyCrewman) {
                                StepWithCarry(debris.rotation[1], carry.rotation[1], debris.spin[1] * ticks);
                                StepWithCarry(debris.rotation[0], carry.rotation[0], debris.spin[0] * ticks);
                            }
                            StepWithCarry(debris.rotation[2], carry.rotation[2], debris.spin[2] / 2 * ticks);
                        }
                    }
                    // In the water, a nominal tick at a time (the sinking slows by a quarter a tick, cut to whole
                    // units, until it turns and floats up): on the frame's whole ticks; the splash is drawn each frame.
                    if (debris.height < 0) {
                        for (int tick = 0; tick < g_battleWholeTicks && debris.height < 0 && debris.x != 0; tick++) {
                            if (debris.velocity[2] < 0) {
                                debris.velocity[2] = debris.velocity[2] * 3 / 4;
                            } else {
                                debris.velocity[2]++;
                            }
                            if (debris.type == DBT_CannonBarrel || debris.type == DBT_CannonTruck) {
                                debris.velocity[2] = -150;
                                if (debris.height < -4000) {
                                    debris.x = 0;
                                }
                            }
                            debris.height += debris.velocity[2];
                            if (debris.height >= 0) {
                                debris.height = 0;
                            }
                            if (debris.ticksInWater == 0) {
                                QueuePlaySound3D(S3D_ShipBattle_WaterHit,
                                          NiPoint3((float)SceneX(debris.x), (float)SceneY(debris.y), 10.0f), -1, -1,
                                          -1, -1, 0, -1.0f, -1);
                            }
                            if (debris.ticksInWater < 53) {
                                debris.ticksInWater++;
                            }
                        }
                    }
                    if (debris.height < 0 && debris.ticksInWater > 0 && debris.ticksInWater < 53) {
                        int splashTime = (int)((debris.ticksInWater + s_battleFrameCarry) * 32);
                        if (splashTime <=
                            (int)(g_cannonBallSplashModels[i % CANNON_EFFECT_VARIANTS].GetAnimationDuration(-1) * 1000.0f)) {
                            DrawModelAt(&g_cannonBallSplashModels[i % CANNON_EFFECT_VARIANTS], SceneX(debris.x),
                                         SceneY(debris.y), 10, 0, 0, 0, -1, splashTime, 25);
                        }
                    }
#else
                    if (debris.height > 0) {
                        debris.height += debris.velocity[2];
                        debris.velocity[2] -= 10;
                        if (debris.height <= 0) {
                            debris.rotation[1] = 0;
                            debris.rotation[0] = 0;
                            debris.height = -2;
                        } else {
                            debris.x += debris.velocity[0] * 10;
                            debris.y += debris.velocity[1] * 10;
                            if (debris.type != DBT_PlayerCrewman && debris.type != DBT_EnemyCrewman) {
                                debris.rotation[1] += debris.spin[1];
                                debris.rotation[0] += debris.spin[0];
                            }
                            debris.rotation[2] += debris.spin[2] / 2;
                        }
                    }
                    if (debris.height < 0) {
                        if (debris.velocity[2] < 0) {
                            debris.velocity[2] = debris.velocity[2] * 3 / 4;
                        } else {
                            debris.velocity[2]++;
                        }
                        if (debris.type == DBT_CannonBarrel || debris.type == DBT_CannonTruck) {
                            debris.velocity[2] = -150;
                            if (debris.height < -4000) {
                                debris.x = 0;
                            }
                        }
                        debris.height += debris.velocity[2];
                        if (debris.height >= 0) {
                            debris.height = 0;
                        }
                        if (debris.ticksInWater == 0) {
                            QueuePlaySound3D(S3D_ShipBattle_WaterHit,
                                      NiPoint3((float)SceneX(debris.x), (float)SceneY(debris.y), 10.0f), -1, -1, -1, -1,
                                      0, -1.0f, -1);
                        }
                        if (++debris.ticksInWater < 53) {
                            int splashTime = debris.ticksInWater * 32;
                            if (splashTime <=
                                (int)(g_cannonBallSplashModels[i % CANNON_EFFECT_VARIANTS].GetAnimationDuration(-1) * 1000.0f)) {
                                DrawModelAt(&g_cannonBallSplashModels[i % CANNON_EFFECT_VARIANTS], SceneX(debris.x), SceneY(debris.y), 10,
                                             0, 0, 0, -1, splashTime, 25);
                            }
                        }
                    }
#endif
                    if (debris.height == 0) {
                        debris.rotation[1] = 0;
                        debris.rotation[0] = 0;
                        if (GetRoughDistanceFromComponents(debris.x - g_battleShips[0].xPos,
                                                           debris.y - g_battleShips[0].yPos) / 100 < 200) {
                            if (debris.type == DBT_PlayerCrewman || debris.type == DBT_EnemyCrewman) {
                                QueuePlaySound3D(S3D_ShipBattle_SaveHuman,
                                          NiPoint3((float)SceneX(debris.x), (float)SceneY(debris.y), 10.0f), -1, -1, -1,
                                          -1, 0, -1.0f, -1);
                                g_battleShips[0].crewCount++;
                                g_crewRescued++;
                                debris.x = 0;
                                ShowCrewOnDeck(g_battleDeckModels[0][0], g_battleShips[0].crewCount,
                                               g_battleShips[0].type);
                            }
                            if (debris.type == DBT_Barrel) {
                                QueuePlaySound3D(S3D_ShipBattle_BarrelPickup,
                                          NiPoint3((float)SceneX(debris.x), (float)SceneY(debris.y), 10.0f), -1, -1, -1,
                                          -1, 0, -1.0f, -1);
                                g_player.stock[GT_Gold] += s_barrelGold;
                                debris.x = 0;
                            }
                        }
                    }
                    int animation = debris.height == 0 ? (i & 1) + DBA_FloatingOnPlank : DBA_Flying;
                    int length = g_debrisModels[i]->GetAnimationKeyTimeMs(animation, NULL);
#ifdef PIRATES_MODERN
                    StepWithCarry(debris.animationTimeMs, carry.animationTimeMs, 20 * ticks);
#else
                    debris.animationTimeMs += 20;
#endif
                    if (length != 0) {
                        debris.animationTimeMs %= length;
                    } else {
                        debris.animationTimeMs = 0;
                    }
                }
                int animation = debris.height == 0 ? (i & 1) + DBA_FloatingOnPlank : DBA_Flying;
                if (debris.type == DBT_CannonBarrel && debris.height < 0) {
                    g_debrisModels[i]->SetOpacity(debris.height * 80 / 3500 + 80, 0);
                }
                int heightScale = 10;
                if ((debris.type == DBT_PlayerCrewman || debris.type == DBT_EnemyCrewman) && debris.height > 0) {
                    heightScale = 5;
                }
#ifdef PIRATES_MODERN
                DrawModelAtF(g_debrisModels[i], SceneXF(debris.x), SceneYF(debris.y),
                             (debris.height / 100 * heightScale - 20) / 4, debris.rotation[2], debris.rotation[1],
                             debris.rotation[0], animation, debris.animationTimeMs, 30);
#else
                DrawModelAt(g_debrisModels[i], SceneX(debris.x), SceneY(debris.y),
                             (debris.height / 100 * heightScale - 20) / 4, debris.rotation[2], debris.rotation[1],
                             debris.rotation[0], animation, debris.animationTimeMs, 30);
#endif
                if (debris.height > 10) {
#ifdef PIRATES_MODERN
                    DrawModelAtF(&g_cannonBallShadowModel, SceneXF(debris.x), SceneYF(debris.y), 10.0f, 0, 0, 0, -1,
                                 0, 12);
#else
                    DrawModelAt(&g_cannonBallShadowModel, SceneX(debris.x), SceneY(debris.y), 10, 0, 0, 0, -1, 0, 12);
#endif
                }
            }

            // The wind veers towards its offset (wider at higher difficulty), the offset wanders.
            if (!(g_gameFlags & GF_Paused)) {
#ifdef PIRATES_MODERN
                // A 32nd of the way a nominal tick, over the frame's ticks; the wander once each 32 of them, when the
                // frame passed a frame number the original's would have wandered on.
                StepWithCarry(g_windFromHeading, s_windCarry,
                              (double)((g_windOffset * g_difficulty + 0x15555540) * 3 - g_windFromHeading) *
                                  EaseOverFrame(1.0 / 32, g_battleTicks));
                int wanders = ((g_battleFrame - 1) >> 5) - ((g_battleFrame - g_battleWholeTicks - 1) >> 5);
                for (int wander = 0; wander < wanders; wander++) {
#else
                g_windFromHeading += ((g_windOffset * g_difficulty + 0x15555540) * 3 - g_windFromHeading) / 32;
                if ((g_battleFrame & 31) == 0) {
#endif
                    g_windOffset += g_windOffsetChangeRate * 0x2d82d;
                    int change = rand() % 11;
                    g_windOffsetChangeRate = -(g_windOffsetChangeRate / 16) - g_windOffset / ANGLE_DEGREES(1) / 4 +
                                             g_windOffsetChangeRate + change - 5;
                    if (rand() % 4 == 0) {
                        g_windSpeed = rand() % 3 - 1 + g_windSpeed;
                        if (g_windSpeed < 4) {
                            g_windSpeed = 4;
                        } else if (g_windSpeed > 20) {
                            g_windSpeed = 20;
                        }
                    }
                }
                g_battleWindFromHeading = g_windFromHeading;
            }

            // Input.
            int key;
            do {
                g_activeGamepadPort = g_playerGamepadPorts[0];
                key = GetInput("Battle");
                if (key >= BIN_PadFirst && key <= BIN_PadLast) {
                    switch (key) {
                        case BIN_PadFirst:
                            key = BIN_CmdChainShot;
                            break;
                        case BIN_PadFirst + 1:
                            key = BIN_CmdFullSails;
                            break;
                        case BIN_PadFirst + 2:
                            key = BIN_CmdView;
                            break;
                        case BIN_PadFirst + 3:
                            key = BIN_CmdSteerLeft;
                            break;
                        case BIN_PadFirst + 4:
                            key = BIN_CmdFire;
                            break;
                        case BIN_PadFirst + 5:
                            key = BIN_CmdSteerRight;
                            break;
                        case BIN_PadFirst + 6:
                            key = BIN_CmdGrapeShot;
                            break;
                        case BIN_PadFirst + 7:
                            key = BIN_CmdBattleSails;
                            break;
                        case BIN_PadFirst + 8:
                            key = BIN_CmdRoundShot;
                            break;
                    }
                    g_clickButton = CB_None;
                } else {
                    if (g_clickButton == CB_Left) {
                        if (g_hoveredBattleButton != -1) {
                            if (g_hoveredBattleButton == BB_Sails) {
                                key = (g_battleShips[0].flags & BSF_FullSails) ? BIN_CmdBattleSails : BIN_CmdFullSails;
                            }
                            goto dispatch;
                        }
                        int worldX;
                        int worldY;
                        if (ScreenToWorld(g_clickX, g_clickY, &worldX, &worldY)) {
                            g_battleShips[0].steerHeading =
                                GetHeadingFromVector(worldX - g_battleShips[0].xPos / 100 / 4 - g_battleOriginXPosMed,
                                                     worldY - g_battleShips[0].yPos / 100 / 4 - g_battleOriginYPosMed);
                        }
                    }
                    if (g_clickButton == CB_Right) {
                        key = BIN_Fire;
                        goto keys;
                    }
                }
            dispatch:
                if (key == BIN_Sails) {
                    key = (g_battleShips[0].flags & BSF_FullSails) ? BIN_CmdBattleSails : BIN_CmdFullSails;
                }
            keys:
                switch (key) {
                    case BIN_PrevShot:
                    case BIN_PrevShotAlt:
                        if (!(g_gameFlags & GF_Paused)) {
                            int shot = g_battleShips[0].selectedShotType;
                            int upgrades = g_battleShips[0].upgrades;
                            if (shot == SHT_Round && (upgrades & SU_GrapeShot)) {
                                SelectShot(SHT_Grape, S2D_ShipBattle_SwitchGrape);
                            } else if (shot == SHT_Round && (upgrades & SU_ChainShot)) {
                                SelectShot(SHT_Chain, S2D_ShipBattle_SwitchChain);
                            } else if (shot == SHT_Grape && (upgrades & SU_ChainShot)) {
                                SelectShot(SHT_Chain, S2D_ShipBattle_SwitchChain);
                            } else if (shot == SHT_Grape || shot == SHT_Chain) {
                                SelectShot(SHT_Round, S2D_ShipBattle_SwitchRound);
                            }
                        }
                        break;
                    case BIN_NextShot:
                        if (!(g_gameFlags & GF_Paused)) {
                            int shot = g_battleShips[0].selectedShotType;
                            int upgrades = g_battleShips[0].upgrades;
                            if (shot == SHT_Round && (upgrades & SU_ChainShot)) {
                                SelectShot(SHT_Chain, S2D_ShipBattle_SwitchChain);
                            } else if (shot == SHT_Round && (upgrades & SU_GrapeShot)) {
                                SelectShot(SHT_Grape, S2D_ShipBattle_SwitchGrape);
                            } else if (shot == SHT_Chain && (upgrades & SU_GrapeShot)) {
                                SelectShot(SHT_Grape, S2D_ShipBattle_SwitchGrape);
                            } else if (shot == SHT_Chain || shot == SHT_Grape) {
                                SelectShot(SHT_Round, S2D_ShipBattle_SwitchRound);
                            }
                        }
                        break;
                    case BIN_Escape:
#ifdef PIRATES_PVP
                        // No pause menu in a net battle: it freezes this side's STATE (the peer's puppet goes stale and
                        // their side calls the match off), and its quit paths return past DoPvpBattle's ABORT and
                        // disarm. Escape leaves the match instead, which is what the peer's ABORT does here.
                        if (g_bPvpBattle) {
                            g_battleEndCode = BEC_Quit;
                            break;
                        }
#endif
                        g_pPauseMenu->Run(PMP_Options, false, false, true);
                        for (int side = 0; side < BATTLE_SIDES; side++) {
                            for (int slot = 0; slot < BATTLE_MODEL_SLOTS; slot++) {
                                if (g_battleDeckModels[side][slot] != NULL) {
                                    const BattleShip& ship = g_battleShips[side * BATTLE_SIDE_SLOTS + slot];
                                    ShowCrewOnDeck(g_battleDeckModels[side][slot], ship.crewCount, ship.type);
                                }
                            }
                        }
                        break;
                    case BIN_Fire:
                    case BIN_CmdFire:
                        if (!(g_gameFlags & GF_Paused) && g_battleShips[0].cannonsLoaded != 0 &&
                            g_battleShips[0].hullDamage < WRECK_DAMAGE && g_battleShips[0].selectedShotType != s_noShot) {
                            FireCannon(0, 0, -1, -1);
                            RumblePad(1.0f, 0.4f, 600);
                        }
                        break;
                    case BIN_ZoomIn:
                    case BIN_ZoomInAlt:
                        g_zoomLevel--;
                        if (g_zoomLevel < -13) {
                            g_zoomLevel = -13;
                        }
                        break;
                    case BIN_ZoomOut:
                        g_zoomLevel++;
                        if (g_zoomLevel > 10) {
                            g_zoomLevel = 10;
                        }
                        break;
                    case BIN_Pause:
                    case BIN_CmdPause:
                        g_gameFlags ^= GF_Paused;
                        if (g_gameFlags & GF_Paused) {
                            g_audioManager.Pause(true, true);
                        } else {
                            g_audioManager.Resume(true);
                        }
                        break;
                    case BIN_ChainShot:
                    case BIN_CmdChainShot:
                        if (!(g_gameFlags & GF_Paused) && (g_battleShips[0].upgrades & SU_ChainShot) &&
                            g_battleShips[0].selectedShotType != SHT_Chain) {
                            SelectShot(SHT_Chain, S2D_ShipBattle_SwitchChain);
                        }
                        break;
                    case BIN_GrapeShot:
                    case BIN_CmdGrapeShot:
                        if (!(g_gameFlags & GF_Paused) && (g_battleShips[0].upgrades & SU_GrapeShot) &&
                            g_battleShips[0].selectedShotType != SHT_Grape) {
                            SelectShot(SHT_Grape, S2D_ShipBattle_SwitchGrape);
                        }
                        break;
                    case BIN_Keypad:
                        g_bKeypadExpanded = !g_bKeypadExpanded;
                        break;
                    case BIN_RoundShot:
                    case BIN_CmdRoundShot:
                        if (!(g_gameFlags & GF_Paused) && g_battleShips[0].selectedShotType != SHT_Round) {
                            SelectShot(SHT_Round, S2D_ShipBattle_SwitchRound);
                        }
                        break;
                    case BIN_View:
                    case BIN_CmdView:
                        if (!(g_gameFlags & GF_Paused) && g_boardingCounter == 0) {
                            g_gameFlags ^= GF_CloseView;
                            g_chaseCameraHeading = g_battleShips[0].heading;
                            g_boardingCounter = 0;
                            g_zoomLevel = 0;
                            g_chaseCameraTurnRate = 0;
                            if (g_gameFlags & GF_CloseView) {
                                SetCameraNearFar(g_spCamera, 250.0f, 25000.0f);
                            } else {
                                SetCameraNearFar(g_spCamera, 1000.0f, 100000.0f);
                            }
                        }
                        break;
                    case BIN_CmdFullSails:
                        if (!(g_gameFlags & GF_Paused) && !(g_battleShips[0].flags & BSF_FullSails) &&
                            g_battleShips[0].sailChangeLeft == 0) {
                            QueuePlaySound3D(S3D_ShipBattle_SailUp,
                                      NiPoint3((float)SceneX(g_battleShips[0].xPos), (float)SceneY(g_battleShips[0].yPos),
                                               (float)(int)g_pWater->m_height),
                                      -1, -1, -1, -1, 0, -1.0f, -1);
                            g_battleShips[0].sailChangeLeft =
                                (short)(g_shipTypes[g_battleShips[0].type].size * 1000 / (g_battleShips[0].crewCount + 1));
                            g_battleShips[0].sailChangeLength = g_battleShips[0].sailChangeLeft;
#ifdef PIRATES_MODERN
                            g_battleShipCarry[0].sailChangeLeft = 0.0;
#endif
                        }
                        break;
                    case BIN_CmdBattleSails:
                        if (!(g_gameFlags & GF_Paused) && (g_battleShips[0].flags & BSF_FullSails) &&
                            g_battleShips[0].sailChangeLeft == 0) {
                            QueuePlaySound3D(S3D_ShipBattle_SailDown,
                                      NiPoint3((float)SceneX(g_battleShips[0].xPos), (float)SceneY(g_battleShips[0].yPos),
                                               (float)(int)g_pWater->m_height),
                                      -1, -1, -1, -1, 0, -1.0f, -1);
                            g_battleShips[0].sailChangeLeft =
                                (short)(g_shipTypes[g_battleShips[0].type].size * 250 / (g_battleShips[0].crewCount + 1));
                            g_battleShips[0].sailChangeLength = g_battleShips[0].sailChangeLeft;
#ifdef PIRATES_MODERN
                            g_battleShipCarry[0].sailChangeLeft = 0.0;
#endif
                        }
                        break;
                    case BIN_PadKeypadOff:
                        g_bKeypadExpanded = 0;
                        break;
                    case BIN_PadKeypadOn:
                        g_bKeypadExpanded = 1;
                        break;
                }
            } while (key != 0 && g_battleEndCode == BEC_Running);

#ifdef PIRATES_PVP
            // The PvP battle's net, once a frame. The peer's broadsides are spawned from the puppet at this side's
            // ship and resolved against it -- the damage is this side's to decide (NetSession.h). The peer's
            // call-off ends the battle. And this side's ship's state goes out, for the peer's puppet.
            if (g_bPvpBattle && g_battleEndCode == BEC_Running) {
                // The duel the boarding forces (Phase 2b): the host's DUELSTART carries the duel's setup; the guest
                // acts on a new match id (as it does on a new armed id) and breaks out to fight it out on deck.
                NetDuelArgs duelArgs;
                unsigned int duelStartId = Net_GetDuelStart(&duelArgs);
                if (duelStartId != 0 && duelStartId != s_pvpDuelSeenId) {
                    s_pvpDuelSeenId = duelStartId;
                    s_pvpDuelStartArgs = duelArgs;
                    goto pvpDuel;
                }
                NetFireRx pvpFires[NET_FIRE_RX];
                int nFires = Net_ReadPeerFires(pvpFires, NET_FIRE_RX);
                BattleShip& puppet = g_battleShips[BATTLE_SIDE_SLOTS];
                for (int i = 0; i < nFires; i++) {
                    if ((puppet.flags & BSF_InBattle) && puppet.hullDamage < WRECK_DAMAGE) {
                        // Size the incoming salvo by the shooter's real loaded count -- the FIRE packet carries it
                        // (NetFireRx.ship.loaded) -- not the puppet's locally simulated one: this side decides the
                        // hits, so the salvo resolved here is the one the shooter started. The two machines' reload
                        // sims drift by about a latency's worth of ramp, so a mid-reload broadside would otherwise
                        // come out a shot or two off on this screen.
                        puppet.cannonsLoaded = pvpFires[i].ship.loaded;
                        FireCannon(1, 0, -1, -1);
                    }
                }
                // The peer is gone: left, crashed or was killed. The session drops a quiet peer at 6 s and clears it
                // (net_reset_peer), so the counterpart leaves the view's peers[] -- that also catches a peer that
                // left before any STATE arrived, which would otherwise hold pvpPeerAge at -1 (the staleness check
                // below excludes it). With the mesh (Phase 4's game layer) the check is the battle's counterpart
                // (Net_GetBattlePeerSlot), not the first peer.
                NetView pvpPresence;
                Net_GetView(&pvpPresence);
                int pvpSlot = Net_GetBattlePeerSlot();
                const NetPeerView* pvpCp = NULL;
                for (int i = 0; i < pvpPresence.nPeers; i++) {
                    if (pvpPresence.peers[i].slot == pvpSlot) {
                        pvpCp = &pvpPresence.peers[i];
                        break;
                    }
                }
                if (Net_GetPeerAbort() != 0) {
                    // The peer's call-off is a flee (Escape is the only way out of a net battle), so the box is the
                    // pursuer's head start: held for a minimum s_pvpFleeHeadStartMs -- re-shown if answered before
                    // then -- and the battle only ends after it, so the fleeing side gets a real head start on the
                    // overworld map before the pursuer can re-arm and re-engage.
                    unsigned int fledAt = GetElapsedTimeMs();
                    do {
                        g_textFormatter.SetText("Your opponent has fled.\n");
                        WordWrap(32, 0);
                        ShowMessageBox(g_hudWidth / 4, g_hudHeight / 2, "snap", 0, (unsigned long)-1, NULL, NULL, -1,
                                       0, 0);
                    } while (GetElapsedTimeMs() - fledAt < s_pvpFleeHeadStartMs);
                    g_battleEndCode = BEC_Quit;
                }
                // The counterpart has left this battle: gone (above), or the STATUS says it is in a different one --
                // a contested defender picked another attacker's match, or a both-attack pair split -- so this
                // battle calls itself off rather than hang over a puppet that will never move. And the peer's state
                // has gone stale -- they froze, crashed or went away without leaving (the session would drop the
                // quiet peer at 6 s, but that leaves this battle hanging over a puppet stuck where it was). Call it
                // off, as the ABORT does. -1 (no state yet) does not count: the battle has only just started and the
                // first STATE is on its way.
                else if (pvpCp == NULL
                         || (pvpCp->inBattle && pvpCp->battleMatch != 0 && pvpCp->battleMatch != s_pvpBattleMatch)
                         || pvpPeerAge > 4000) {
                    g_textFormatter.SetText("Your opponent has gone away.\n");
                    WordWrap(32, 0);
                    ShowMessageBox(g_hudWidth / 4, g_hudHeight / 2, "snap", 0, (unsigned long)-1, NULL, NULL, -1, 0,
                                   0);
                    g_battleEndCode = BEC_Quit;
                }
                NetShipState own;
                memset(&own, 0, sizeof own);
                BattleShip& player = g_battleShips[0];
                own.x = player.xPos;
                own.y = player.yPos;
                own.heading = (unsigned int)player.heading;
                own.speed = player.speed;
                own.turn = player.turnRate;
                own.rudder = player.helm;
                own.tgthead = player.steerHeading;
                own.guns = player.cannons;
                own.crew = player.crewCount;
                own.hull = player.hullDamage;
                own.sail = player.sailDamage;
                own.loaded = player.cannonsLoaded;
                own.shot = player.selectedShotType;
                own.flags = player.flags;
                own.type = player.type;
                Net_SendState(&own, g_windSpeed, (unsigned int)g_windFromHeading,
                              (unsigned int)g_battleWindFromHeading);
            }
#endif

            // The frame: the player's ship's sounds, the sea, the present; at most a frame each 31 ms (100 with
            // GF_DebugMode).
            UpdateShipBattleSounds(g_battleShips[0].speed, g_battleHullModels[0][0]);
            if (g_gameFlags & GF_Paused) {
                DrawPausedText(0xff000000);
            }
            {
                bool townAudible;
                bool townNear;
                int townFade;
                DrawMapCells(&townAudible, &townNear, &townFade, true);
            }
            if (g_shipBattleOutcome == SBO_Undecided) {
#ifdef PIRATES_MODERN
                FollowCameraAnchor();
#endif
                RenderFrame(false, 0.0f, NULL);
            }
#ifdef PIRATES_MODERN
            // No wait: the battle runs on the frame's time, paced by the frame limiter (render/FramePacing.h). The frame
            // count moved on at the top; the time since a shot moves on by the same whole ticks.
            g_framesSinceCannonFire += g_battleWholeTicks;
#else
            while ((int)(GetElapsedTimeMs() - frameStart) < ((g_gameFlags & GF_DebugMode) ? s_debugFrameMs : FRAME_MS)) {
                Sleep(2);
            }
            if (!(g_gameFlags & GF_Paused)) {
                g_battleFrame++;
                g_framesSinceCannonFire++;
            }
#endif
            g_worldTimeOfDay = (g_battleFrame / 4 + 1200) % 2400;
            SetTimeOfDay(g_worldTimeOfDay);
            if (g_battleEndCode == BEC_PlayAgain && (!g_bRealShipBattle || g_shipBattleOutcome == SBO_Undecided)) {
                break;
            }
            if (key == BIN_Escape || g_battleEndCode == BEC_Quit ||
                (g_bRealShipBattle && g_shipBattleOutcome != SBO_Undecided) || g_bQuitting) {
                goto leave;
            }
        }

        // The simulator's "play again": the same battle set up afresh.
        g_pWater->SetHeight(0);
        EndBattleScene();
        continue;

    leave:
        if (g_bRealShipBattle && g_shipBattleOutcome == SBO_SunkShip && g_ships[g_battleEnemyShip].crewCount >= 10) {
            StopShipBattleSounds();
            g_textFormatter.SetText("You manage to rescue @NUM seamen from the water. Would you like to add them to your "
                              "crew?\n Welcome aboard lads.\n We've got enough men.\n",
                              g_ships[g_battleEnemyShip].crewCount / (6 - GetCrewHappiness()) + 5);
            WordWrap(32, 0);
        }
        EndBattleScene();
        g_sinkingShipType = ST_None;
        g_clickRegionCount = 0;
        g_pWater->SetHeight(0);
        g_spSceneRoot->Update(0.0f, true);
        result = g_battleEndCode;
        break;

    surrender:
        // The enemy gives up without a fight: the plunder.
        {
            g_textFormatter.AppendText("The demoralized crew quickly surrenders. ");
            int shipIndex = g_battleShips[BATTLE_SIDE_SLOTS].shipIndex;
            const Ship& prize = g_ships[shipIndex];
            switch (prize.stock.normal.gold / 500) {
                case 0:
                    g_textFormatter.AppendText("A modest pile of gold and plunder are yours for the taking!\n");
                    break;
                case 1:
                    g_textFormatter.AppendText("A healthy haul of gold and plunder are yours for the taking!\n");
                    break;
                default:
                    g_textFormatter.AppendText("A king's ransom in gold and plunder are yours for the taking!\n");
                    break;
            }
            WordWrap(40, 0);
            if (prize.nation < NAT_Pirate) {
                BeginPlunderScene(IsRichPrize(shipIndex) + PS_SURRENDER, g_battleShips[BATTLE_SIDE_SLOTS].nation, false);
            } else {
                int scene;
                if (IsRichPrize(shipIndex)) {
                    scene = PS_TREASURE_FLEET + PlunderSceneLight();
                } else {
                    scene = PS_SHIP + PlunderSceneLight();
                }
                BeginPlunderScene(scene, -1, false);
            }
            g_pendingScreenFlash = -0.5f;
            ShowMessageBox(g_hudWidth / 16, g_hudHeight / 16, g_emptyText, 0, (unsigned long)-1,
                                  DrawPlunderScene, NULL, -1, 0, 0);
            EndPlunderScene();
            g_shipBattleOutcome = SBO_EnemySurrendered;
            EndBattleScene();
            result = 0;
            break;
        }

#ifdef PIRATES_PVP
    pvpDuel:
        // The boarding duel (Phase 2b): the duel the boarding forces, fought out on deck as the real ship battle's
        // melee does -- EndBattleScene, then the duel, then the outcome maps to the battle's. The authority reaches
        // this block from its boarding trigger (DUELSTART goes out with the duel's setup); the non-authority from its
        // battle loop's poll (the setup came with the DUELSTART). The authoritative sync below (PKT_DUELIN /
        // PKT_DUELSTATE) makes the authority run the duel and the non-authority render it.
        {
            EndBattleScene();
            NetDuelArgs args;
            if (s_bPvpBattleHost) {
                // The authority's: its own slice from g_player, the non-authority's from its DUELREQ; the crews and
                // levels from the battle's ships (the non-authority's, its own ship's as this sim sees it). The stage:
                // the second deck, the one ship stage with no stairs (DUEL_NO_STAIRS). The melee's deck1/deck3
                // rotation is out: the non-authority maps the authority's fighter deckPos with the sign flipped (its
                // avatar is fighter 0 there), which lands the stairs' retreat position at its negative on the
                // non-authority -- a fighter backing up walks straight into the stairs instead of the retreat
                // transition (NOTES 2026-12-28's flagged edge).
                memset(&args, 0, sizeof args);
                args.seed = (unsigned int)g_pvpMatchSeed;
                args.stage = DST_ShipDeck2;
                args.hostCrew = g_battleShips[0].crewCount;
                args.hostLvl = g_battleShips[0].maneuverability;
                args.guestCrew = g_battleShips[BATTLE_SIDE_SLOTS].crewCount;
                args.guestLvl = g_battleShips[BATTLE_SIDE_SLOTS].maneuverability + 1;
                args.hostNat = g_player.allegiance;
                args.guestNat = g_battleShips[BATTLE_SIDE_SLOTS].nation;
                pvp_fill_duel_slice(&args.host);
                if (!Net_GetPeerDuelSlice(&args.guest)) {
                    // The non-authority's slice never arrived (its battle had barely started): it fights without its
                    // items.
                    memset(&args.guest, 0, sizeof args.guest);
                }
                Net_CmdStartDuel(&args);
            } else {
                args = s_pvpDuelStartArgs;  // the authority's setup, from the DUELSTART the poll took
            }
            // This side's fighter is the duel's fighter 0 (the engine reads this side's g_player for it); the peer's
            // is fighter 1. The skins (Phase 2b task 4): fighter 0 fights as this side's session character
            // (g_player.appearance, which the duel's appearance override reads) and fighter 1 as the peer's
            // (g_duelOpponentAppearance, which the duel swaps into the opponent model's path) -- both machines then
            // draw each fighter from the same .kfm. No character on either side (0) leaves both as before: the
            // player model and the nation's default opponent.
            // The duel sync (Phase 2b task 3): the authority runs both fighters and streams their state, the
            // non-authority renders the authority's and sends its own input. The flags tell Duel() which side of
            // that it is.
            NetView pvpView;
            Net_GetView(&pvpView);
            // The duel's opponent is the battle's counterpart (Net_GetBattlePeerSlot): with the mesh (Phase 4's
            // game layer) its identity -- the model and the label -- is the counterpart's, not the first peer's.
            int duelSlot = Net_GetBattlePeerSlot();
            const NetPeerView* duelCp = NULL;
            for (int i = 0; i < pvpView.nPeers; i++) {
                if (pvpView.peers[i].slot == duelSlot) {
                    duelCp = &pvpView.peers[i];
                    break;
                }
            }
            g_player.appearance = (char)pvpView.myCharacterId;
            g_duelOpponentAppearance = duelCp != NULL ? duelCp->characterId : pvpView.peerCharacterId;
            g_duelNetHost = s_bPvpBattleHost != 0;
            g_duelNetGuest = s_bPvpBattleHost == 0;
            // The label over the opposing duelist: the duel's HUD names fighter 1 from g_strBuffer as it stands when
            // Duel() opens (savedText). The career melee leaves "<villain>'s crew" or a nation's name there before
            // calling in; PVP would leave the battle's last message, so set the peer's name here as the career does.
            strcpy(g_strBuffer, duelCp != NULL ? duelCp->name : pvpView.peerName);
            strcat(g_strBuffer, "'s crew");
            DuelOutcome outcome;
            const DuelOutcome* fought =
                Duel(args.stage, &outcome, s_bPvpBattleHost ? args.hostCrew : args.guestCrew,
                     s_bPvpBattleHost ? args.hostLvl : args.guestLvl,
                     s_bPvpBattleHost ? args.guestCrew : args.hostCrew,
                     s_bPvpBattleHost ? args.guestLvl : args.hostLvl,
                     s_bPvpBattleHost ? args.guestNat : args.hostNat, (eVillain)-1, g_battleEnemyShip, NULL, NULL);
            bool peerGone = g_duelPeerGone;
            g_duelNetHost = false;
            g_duelNetGuest = false;
            g_duelOpponentAppearance = 0;
            g_duelPeerGone = false;
            if (peerGone) {
                // The peer went away mid-duel: end the battle as its loop's "opponent has gone away" does -- no
                // outcome applied, back to the lobby.
                g_textFormatter.SetText("Your opponent has gone away.\n");
                WordWrap(32, 0);
                ShowMessageBox(g_hudWidth / 4, g_hudHeight / 2, "snap", 0, (unsigned long)-1, NULL, NULL, -1, 0, 0);
                g_battleEndCode = BEC_Quit;
                result = BEC_Quit;
                break;
            }
            g_battleShips[0].crewCount = fought->playerCrew;
            g_battleShips[BATTLE_SIDE_SLOTS].crewCount = fought->enemyCrew;
            if (fought->wonLost == DO_Won) {
                g_shipBattleOutcome = SBO_PlayerCapturedShip;
            } else if (g_player.nShips > 1 && g_battleShips[0].crewCount > 1) {
                g_shipBattleOutcome = SBO_PlayerShipSunk;
            } else {
                g_shipBattleOutcome = SBO_MaroonedOrImprisoned;
            }
            result = 0;
            break;
        }
#endif

    melee:
        // The crews fight it out: a duel on deck, or the captive villain's ship is simply taken.
        {
            EndBattleScene();
            switch (g_battleShips[BATTLE_SIDE_SLOTS].nation) {
                case NAT_Spanish:
                    g_textFormatter.SetText("Spaniards");
                    break;
                case NAT_English:
                    g_textFormatter.SetText("Englishmen");
                    break;
                case NAT_French:
                    g_textFormatter.SetText("Frenchmen");
                    break;
                case NAT_Dutch:
                    g_textFormatter.SetText("Dutchmen");
                    break;
                case NAT_Pirate:
                    g_textFormatter.SetText("Buccaneers");
                    break;
                case NAT_Indian:
                    g_textFormatter.SetText("Indians");
                    break;
            }
            int villain = -1;
            const Ship& enemyShip = g_ships[g_battleShips[BATTLE_SIDE_SLOTS].shipIndex];
            if (enemyShip.flags & SF_HasTopPirate) {
                villain = enemyShip.stock.topPirate.topPirateOwner;
                int quest = g_topPirates[villain].villainQuestIndex;
                if (quest > 0) {
                    g_enemySpecialMove = (eDuelingSkill)g_villainQuests[quest].specialMove;
                    if (g_villainQuests[quest].villain >= V_Mendoza) {
                        g_textFormatter.SetText("@EVILNAME's crew", g_evilNames[g_villainQuests[quest].villain - V_Mendoza]);
                    } else if (g_villainQuests[quest].villain >= V_Chatterly) {
                        g_textFormatter.SetText("Mr. @NPCNAME's crew",
                                          g_criminalNames[g_villainQuests[quest].villain - V_Chatterly]);
                    } else {
                        g_textFormatter.SetText("@TOP10's crew", g_topPirateNames[villain]);
                    }
                }
            } else if (enemyShip.missionIndex > 0 && g_missions[enemyShip.missionIndex].villainQuestIndex > 0) {
                g_shipBattleOutcome = SBO_PlayerCapturedShip;
                result = 0;
                break;
            }
            int stage = 0;
            if (g_player.nShips > 1 && villain == -1) {
                stage = rand() % 2 + 1;
            }
            DuelOutcome outcome;
#ifdef PIRATES_DC
            g_dcBoardingPlatformDuel = IsDcEnabled(DC_BoardingPlatform) && (g_ships[0].upgrades & (1 << DC_UPGRADE_BOARDING_PLATFORM));
#endif
            const DuelOutcome* fought =
#ifdef PIRATES_DC
                Duel(stage, &outcome, g_battleShips[0].crewCount, g_battleShips[0].maneuverability,
                     DcBoardingEnemyCrew(g_battleShips[BATTLE_SIDE_SLOTS].crewCount), g_battleShips[BATTLE_SIDE_SLOTS].maneuverability + 1,
                     g_battleShips[BATTLE_SIDE_SLOTS].nation, (eVillain)villain, g_battleEnemyShip, NULL, NULL);
#else
                Duel(stage, &outcome, g_battleShips[0].crewCount, g_battleShips[0].maneuverability,
                     g_battleShips[BATTLE_SIDE_SLOTS].crewCount, g_battleShips[BATTLE_SIDE_SLOTS].maneuverability + 1,
                     g_battleShips[BATTLE_SIDE_SLOTS].nation, (eVillain)villain, g_battleEnemyShip, NULL, NULL);
#endif
            g_battleShips[0].crewCount = fought->playerCrew;
            g_battleShips[BATTLE_SIDE_SLOTS].crewCount = fought->enemyCrew;
#ifdef PIRATES_DC
            g_dcBoardingPlatformDuel = false;
#endif
            if (fought->wonLost == DO_Won) {
                g_shipBattleOutcome = SBO_PlayerCapturedShip;
            } else if (g_player.nShips > 1 && g_battleShips[0].crewCount > 1) {
                g_shipBattleOutcome = SBO_PlayerShipSunk;
            } else {
                g_shipBattleOutcome = SBO_MaroonedOrImprisoned;
            }
            result = 0;
            break;
        }
    }
#if defined(PIRATES_LINUX) || defined(PIRATES_MACOS)
    SdlSetCursor(oldCursor);
#else
    SetCursor(oldCursor);
#endif
#ifdef PIRATES_PVP
    Net_SetWhere(savedWhere);
#endif
    return result;
}

#ifdef PIRATES_PVP
int DoPvpBattle(unsigned int matchId, int seed, int difficulty)
{
    NetView v;
    Net_GetView(&v);
    if (matchId == 0 || v.mode != NET_MODE_CONNECTED) {
        return -1;  // no session, or no match to run: nothing to do
    }
    // The match carries the difficulty (the simulator's question is skipped); the setup seeds from the match's seed.
    // The world keeps its own difficulty across the battle: save it here and restore on the way out, so a PvP battle
    // runs at the match's difficulty but never changes either side's world value. The lobby and the overworld attack
    // both arm at the arming side's world difficulty, so that side's restore is a no-op and the other side's world
    // returns to its own.
    int savedDifficulty = g_difficulty;
    g_difficulty = difficulty < 0 ? 0 : (difficulty > 4 ? 4 : difficulty);
    g_pvpMatchSeed = seed;
    g_bPvpBattle = 1;
    s_pvpBattleMatch = matchId; // the gone-away check compares the counterpart's battle match against it
    Net_CmdSetInBattle(matchId);
    // The duel's authority: the lower-slot duelist (Net_IsDuelAuthority), worked out here -- after the battle's
    // counterpart is known, which is what the predicate reads (Net_CmdSetInBattle sets it). Not v.isHost: a
    // guest-against-guest battle hands the duel to the lower-slot guest, while a host-vs-guest battle keeps it with
    // the host (slot 0 is always lowest), so nothing changes for the pairing this was built on. It is a battle-scoped
    // role: cleared on the way out, and the authority is a plain peer again the next battle.
    s_bPvpBattleHost = Net_IsDuelAuthority();
    s_bPvpBattlePeerSlot = Net_GetBattlePeerSlot();
    // This side has fought this match: the poll (this side's overworld poll, or the guest's lobby spin) filters it
    // out of the peer's armed id, so a poll after the battle does not re-enter the spent match while the peer's
    // disarming STATUS is still in flight.
    Net_NoteFoughtMatch(matchId);
    // The non-authority's combat slice for the duel the boarding forces: it goes out now, so the authority holds it
    // ready (the call is a no-op on the authority). A duel start still pending from a past battle is stale here --
    // mark it seen, so the poll only acts on this battle's.
    NetDuelSlice slice;
    pvp_fill_duel_slice(&slice);
    Net_SendDuelReq(matchId, &slice);
    s_pvpDuelSeenId = Net_GetDuelStart(NULL);
    Net_SetWhere(NET_WHERE_BATTLE);
    int result = DoShipBattleCore(0);
    // The battle is over. Tell the peer -- it ends its side with the same message -- and take this side out of the
    // battle. The STATE/FIRE/ABORT packets are gated on the match id, so the abort goes before it is cleared. The
    // disarm clears this side's armed match (the side that armed; a no-op on the side that was pulled in): the match
    // is spent, and the peer's poll waits for a new id.
    Net_SendAbort();
    Net_CmdSetInBattle(0);
    Net_CmdDisarmMatch();
    // Back to the lobby's where; an overworld battle's sailing loop puts this side back to NET_WHERE_OVERWORLD on
    // its next frame (the presence feed), so the peer stops seeing this side as sitting in the menu.
    Net_SetWhere(NET_WHERE_PVP_MENU);
    g_bPvpBattle = 0;
    s_bPvpBattleHost = 0;
    s_bPvpBattlePeerSlot = -1;
    s_pvpBattleMatch = 0;
    g_pvpMatchSeed = 0;
    g_difficulty = savedDifficulty;  // the world returns to its own difficulty (a battle never changes it)
    return result;
}
#endif
