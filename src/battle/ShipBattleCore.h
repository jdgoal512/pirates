#ifndef BATTLE_SHIPBATTLECORE_H
#define BATTLE_SHIPBATTLECORE_H

#include <NiPoint3.h>

#include "battle/BattleShipMotion.h"
#include "game/GameTypes.h"
#include "render/SceneModel.h"
#include "sailing/GameModels.h"

enum {
    BATTLE_SIDES = 2,                // the player's side and the enemy's
    BATTLE_MODEL_SLOTS = 2,          // the slots of a side that have models; slots 2 and 3 are never in a battle
    BLOWOUT_EFFECTS = 3,
};

// What DoShipBattleCore returns when the battle loop ends (and g_battleEndCode while it runs).
enum eBattleEndCode {
    BEC_Running = 0,      // also: an enemy ship gave up (the ship AI's -1)
    BEC_PlayAgain = 1,    // the simulator's "OK, Sail Ho!"
    BEC_Escaped = 3,      // the ship AI's -2
    BEC_Quit = -1,
};

// BattleEffect.kind
enum eBattleEffectKind {
    BEK_Explosion = 0,  // fx_ship_destruction_explosion, 40 ticks
    BEK_Impact = 1,     // fx_cannon_hit_impact0N, 50 ticks (a ram spawns this)
};

// The handle record of the sound a cannonball makes in flight.
struct CannonBallSound {
    Sound3D* sound;
    int script;  // -1 for none
    int altitude;  // the ball's highest yet, -1 at the shot; -2 once it falls (the sound fades out then)
};

// The battle's own globals.
extern int g_unusedBattleY;                   // written only (16 each frame)
extern int g_unusedBattleX;                   // written only
extern char g_bBattleCameraNear;              // halves the overview camera's distance
extern int g_unusedBattleCamera;              // written only (cleared each frame of the chase camera)
extern int g_framesSinceCannonFire;           // -500 at the start, one more each unpaused frame, 0 at a shot
extern int g_bKeepBattleModels;               // EndBattleScene keeps the models (and sets it once it has not)
extern int g_boardingCounter;                 // frames the ships have been locked together
extern int g_battleSwell;                     // the swell's tilt this frame (an angle): the ships' roll and pitch
extern int g_sidesFiring;                     // a bit per side with a cannonball in flight
extern int g_chaseCameraTurnRate;
extern int g_chaseCameraHeading;
extern int g_battleCloudY;
extern int g_battleCloudX;
extern float g_sinkingSmokeTimes[BATTLE_SIDES][BATTLE_MODEL_SLOTS];  // seconds
extern int g_bPersistentFoe;                  // the enemy flagship is SF_Persistent: its gunners hit
                                              // more often, and the easy level's extra damage is off
extern float g_lastHitSoundTime;              // seconds, scaled clock
extern float g_lastSailHitSoundTime;
extern int g_hullDamageBeforeHit[BATTLE_SIDES][BATTLE_MODEL_SLOTS];
extern CannonBallSound g_cannonBallSounds[BATTLE_SIDES][BATTLE_MODEL_SLOTS][CANNONBALLS_PER_SHIP];
extern int g_battleFrame;                     // a random start, one more each unpaused frame
extern int g_battleEndCode;                   // eBattleEndCode
extern int g_battleWindFromHeading;           // the wind of the last unpaused frame
extern char g_bChaseCameraLight;
extern int g_sinkingShipType;                 // eShipType, ST_None for none
extern int g_muzzleFlashOffset;
extern NiPoint3 g_battleSidePositions[BATTLE_SIDES];  // each side's first ship, for its sounds
extern SceneModelPtr g_cannonBallModels[BATTLE_SIDES][BATTLE_MODEL_SLOTS][CANNONBALLS_PER_SHIP];
extern SceneModelPtr g_battleSmokeModels[BATTLE_SIDES][BATTLE_MODEL_SLOTS][BURNING_SMOKE_LEVELS];
extern SceneModelPtr g_sinkingSmokeModel;
extern SceneModelPtr g_battleHullModels[BATTLE_SIDES][BATTLE_MODEL_SLOTS];  // g_shipTypeModels clones
extern SceneModelPtr g_battleDeckModels[BATTLE_SIDES][BATTLE_MODEL_SLOTS];  // g_shipBattleModels clones
extern SceneModelPtr g_blowoutModels[BLOWOUT_EFFECTS];

// The plunder scene's light by the time of day (hhmm): 0 by day, 1 in the evening, 2 at night (added to PS_SHIP or
// PS_TREASURE_FLEET, scene/PlunderScene.h, where a ship surrenders or strikes).
__forceinline int PlunderSceneLight()
{
    if (g_timeOfDay >= 1000 && g_timeOfDay < 1500) {
        return 0;
    }
    if (g_timeOfDay >= 1500 && g_timeOfDay < 2030) {
        return 1;
    }
    return 2;
}

// Runs a sea battle until it ends: forReal 0 is the simulator (Pirates!! Ship Battle Simulator), which asks for a
// difficulty, sets up a duel of two ships and offers to play again. Returns 1 when the simulator's difficulty
// question is cancelled, 0 when the battle ended in a boarding, else g_battleEndCode.
int DoShipBattleCore(int forReal);

// The PvP battle (Phase 1; net/NetSession.h). g_bPvpBattle is set by DoPvpBattle while a net battle runs: the battle
// loop then seeds its setup from g_pvpMatchSeed, drives the enemy ship (side 1) from the peer's STATE packets instead
// of the ship AI, sends its own ship's state and broadsides, and resolves the peer's broadsides against its own ship.
// Damage is owner-authoritative -- each ship's hull and crew are decided on the PC that owns it, and the peer's STATE
// carries the result back (NetSession.h's NetFireRx). The non-PvP build never sets either, so the battle runs as it
// always has.
extern int g_bPvpBattle;
extern int g_pvpMatchSeed;

#ifdef PIRATES_PVP
// Runs the PvP battle for an armed match: matchId is the id Net_CmdArmMatch (host) or Net_GetArmedId (guest) gave,
// seed seeds the setup (both sides draw the same numbers from it) and difficulty is the game's eDifficulty scale,
// 0..4. Both sides run it for the same match. Puts the session in and out of battle around DoShipBattleCore and tells
// the peer the battle is over on the way out. Returns DoShipBattleCore's result, or -1 when there is no session.
int DoPvpBattle(unsigned int matchId, int seed, int difficulty);
#endif

#endif
