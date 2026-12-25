#include "audio/SceneSounds.h"

#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

#include <NiCamera.h>
#include <NiNode.h>

#include "audio/AudioControl.h"
#include "audio/AudioManager.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "battle/BattleShipMotion.h"
#include "core/Angles.h"
#include "core/MathUtil.h"
#include "duel/Duel.h"
#include "game/GameGlobals.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/Water.h"

enum {
    HULL_FIRE_DAMAGE = 25,
    HULL_FIRE_STARTED = 26,
    CREW_CHEER_DELAY_MS = 500,
    DEBRIS_SOUND_SLOTS = DEBRIS_COUNT,
    DUEL_FIRE_DUMMY_LIMIT = 100,
    DUEL_FRONT_SWING = 4,          // g_duelFighters[0].deckPos this far either way changes the music
    DAUGHTER_SIGH_SCORE = 5,
    // PlayDuelPhaseMusic's firstAnim values whose endings have music variants of their own (duel/DuelIntro).
    DUEL_LOST_RESCUED_ANIM = 200,          // lost on the first deck with a fleet: another ship picks the player up
    DUEL_WON_RAMPARTS_VETERAN_ANIM = 0x26d,  // won on the ramparts against an opponent of level 5 or more
    DUEL_WON_PIRATE_ANIM = 0x5e7,          // won against a top pirate (the ending's kind picks the variant)
    DUEL_MUSIC_CUE_COUNT = 3,
};

#define HULL_HIT_WINDOW_SECS 3.0f
#define CREW_REACTION_COOLDOWN_SECS 5.0f

static const MusicCue s_duelMusicCues[DUEL_MUSIC_CUE_COUNT] = {
    { S2D_Duel_Music, SND_DuelMusic, true },
    { S2D_Duel_MusicGood, SND_DuelMusicGood, true },
    { S2D_Duel_MusicBad, SND_DuelMusicBad, true },
};
static const MusicCue s_bossDuelMusicCues[DUEL_MUSIC_CUE_COUNT] = {
    { S2D_Duel_BossDuelMusicNeutral, SND_BossDuelMusicNeutral, true },
    { S2D_Duel_BossDuelMusicGood, SND_BossDuelMusicGood, true },
    { S2D_Duel_BossDuelMusicBad, SND_BossDuelMusicBad, true },
};

// A stage placement's heading (degrees) as the radians the stage is turned by: through the binary angle.
static __forceinline float StageHeadingToRadians(int degrees)
{
    // DegreesToHeading: -90 wraps to 0xc0000000 (a plain unsigned cast of a negative gives 0 on arm64).
    unsigned int angle = (unsigned int)DegreesToHeading(degrees);
    return (float)(angle * (6.283185307179586 / 4294967296.0));
}

// Where a point of a stage model placed at (x, y, z) is in the scene: the third deck stands g_duelRaisedShiftX aside.
static __forceinline NiPoint3 PlaceStagePoint(const NiPoint3& turned, int x, int y, int z)
{
    int offset = g_duelLocation == DST_ShipDeck3 ? -g_duelRaisedShiftX : 0;
    return NiPoint3((float)(x + offset) + turned.x, (float)y + turned.y, (float)(z + g_duelWaterLevel) + turned.z);
}

void StartShipBattleSounds() {
    g_battleSoundTime = (float)g_currentScaledInputLogTimeSecs;
    g_debrisThrownCount = 0;
    g_bSailsLuffing = false;
    g_bSailsWereLuffing = false;
    g_unusedBattleSoundFlagB9 = 0;
    g_unusedBattleSoundFlagB8 = 0;
    g_crewCheerTimeMs = -1;
    for (int i = 0; i < BATTLE_SIDES; i++) {
        g_hullHitCounts[i].start = -1.0f;
        g_hullHitCounts[i].cooldown = -1.0f;
        g_hullHitCounts[i].count = 0;
    }
    const BattleShip& enemy = g_battleShips[BATTLE_SIDE_SLOTS];
    g_bHunterBattle = g_ships[enemy.shipIndex].career == CAR_PirateHunter || enemy.maneuverability > 2;
    for (int side = 0; side < BATTLE_SIDES; side++) {
        for (int slot = 0; slot < BATTLE_MODEL_SLOTS; slot++) {
            g_hullDamageBeforeHit[side][slot] = -1;
            ForgetSound3D(&g_battleFireSounds[side][slot]);
            for (int i = 0; i < CANNONBALLS_PER_SHIP; i++) {
                ForgetSound3D(&g_cannonBallSounds[side][slot][i].sound);
                g_cannonBallSounds[side][slot][i].script = -1;
            }
            Sleep(AUDIO_QUEUE_POLL_MS);
        }
    }
    for (int i = 0; i < DEBRIS_SOUND_SLOTS; i++) {
        ForgetSound3D(&g_debris[i].screamSound);
    }
    QueueStopAllMusic(0.0f);
    g_lastSailHitSoundTime = g_lastHitSoundTime = (float)g_currentScaledInputLogTimeSecs;
    ForgetSound3D(&g_unusedBattleSound3D);
    ForgetSound3D(&g_helmSound);
    ForgetSound2D(&g_unusedBattleSound2D);
    ForgetSound3D(&g_battleWakeSound);
    ForgetSound3D(&g_windAgainstSound);
    ForgetSound3D(&g_crewReactionSound);
    g_audioManager.PushScene(AS_ShipBattle);
    g_audioManager.QueueDopplerFactor(1.5f);
    g_audioManager.QueueSetDistanceFactor(0.001f);
    if (g_bHunterBattle) {
        QueuePlayMusic(S2D_ShipBattle_SBattleHunterIntro, false, 1.0f, false, -1, -1, -1, NULL, -1);
    } else {
        QueuePlayMusic(S2D_ShipBattle_SBattleIntro, false, 1.0f, false, -1, -1, -1, NULL, -1);
    }
    QueuePlaySound3D(S3D_ShipBattle_Wake, NiPoint3(0.0f, 0.0f, 0.0f), -1, -1, -1, -1, &g_battleWakeSound, -1.0f, -1);
    g_audioManager.SetSound3DVolumeScale(true, S3D_ShipBattle_Wake, &g_battleWakeSound, 0.0f);
}

void StopShipBattleSounds() {
    for (int side = 0; side < BATTLE_SIDES; side++) {
        for (int slot = 0; slot < BATTLE_MODEL_SLOTS; slot++) {
            Sound3D** fire = &g_battleFireSounds[side][slot];
            if (*fire != NULL && g_hullDamageBeforeHit[side][slot] >= HULL_FIRE_DAMAGE) {
                QueueStopSound3D(fire, S3D_ShipBattle_Fire, -1.0f);
                ReleaseSound3D(fire);
            }
            for (int i = 0; i < CANNONBALLS_PER_SHIP; i++) {
                CannonBallSound& ball = g_cannonBallSounds[side][slot][i];
                QueueStopSound3D(&ball.sound, ball.script, -1.0f);
                ReleaseSound3D(&ball.sound);
                ball.script = -1;
            }
            while (g_audioManager.m_queue.Pending() != 0) {
                Sleep(1);
            }
        }
    }
    for (int i = 0; i < DEBRIS_SOUND_SLOTS; i++) {
        ReleaseSound3D(&g_debris[i].screamSound);
    }
    QueueStopSound2D(&g_unusedBattleSound2D, -1, -1.0f);
    ReleaseSound3D(&g_unusedBattleSound3D);
    ReleaseSound3D(&g_helmSound);
    ReleaseSound2D(&g_unusedBattleSound2D);
    ReleaseSound3D(&g_battleWakeSound);
    ReleaseSound3D(&g_windAgainstSound);
    ReleaseSound3D(&g_crewReactionSound);
    g_audioManager.QueueClearMusicCues();
    g_audioManager.QueueStopAllMusic(0.0f);
    g_audioManager.AttachListener(true, NULL);
    g_audioManager.QueueDopplerFactor(0.0f);
    g_audioManager.QueueSetDistanceFactor(1.0f);
    g_audioManager.PopScene(AS_ShipBattle);
}

void UpdateShipBattleSounds(int speed, SceneModel* playerHull) {
    NiPoint3 position = g_battleSidePositions[0];
    if (g_spCamera != NULL) {
        if (g_gameFlags & GF_CloseView) {
            NiPoint3 forward = position - g_spCamera->GetTranslate();
            forward.Unitize();
            NiPoint3 up(0.0f, 0.0f, 1.0f);
            g_audioManager.QueueListenerPosition(position);
            g_audioManager.SetListenerTransform(true, forward, -up);
        } else {
            // Above the player's ship, facing across the camera's view.
            NiPoint3 down(0.0f, 0.0f, -1.0f);
            NiPoint3 axis;
            g_spCamera->GetRotate().GetCol(2, axis);
            NiPoint3 forward = axis.Cross(down);
            g_audioManager.QueueListenerPosition(NiPoint3(position.x, position.y, 200.0f));
            g_audioManager.SetListenerTransform(true, forward, down);
        }
    }
    UpdateHullHitCounts();
    for (int i = 0; i < DEBRIS_SOUND_SLOTS; i++) {
        BattleDebris& debris = g_debris[i];
        if (debris.screamSound != NULL) {
            NiPoint3 at((float)SceneX(debris.x), (float)SceneY(debris.y),
                        (float)((debris.height / 100 - 2) * 10) * 0.25f);
            g_audioManager.SetSound3DPosition(true, S3D_ShipBattle_Scream, &debris.screamSound, at);
        }
    }
    if (speed != -1) {
        float level = speed * 0.001f;
        if (level < 0.0f) {
            level = 0.0f;
        } else if (level > 1.0f) {
            level = 1.0f;
        }
        int offset = -11025 - (int)(level * -44100.0f);
        g_audioManager.SetSound3DPitchShiftAndScale(true, S3D_ShipBattle_Wake, &g_battleWakeSound, offset, level);
        g_audioManager.SetSound3DPosition(true, S3D_ShipBattle_Wake, &g_battleWakeSound, position);
    }
    if (g_bSailsLuffing) {
        if (!g_bSailsWereLuffing) {
            QueuePlaySound3D(S3D_ShipBattle_WindAgainst, position, -1, -1, -1, -1, &g_windAgainstSound, 0.5f, -1);
        } else {
            g_audioManager.SetSound3DPosition(true, S3D_ShipBattle_WindAgainst, &g_windAgainstSound, position);
        }
    } else if (g_bSailsWereLuffing) {
        QueueStopSound3D(&g_windAgainstSound, S3D_ShipBattle_WindAgainst, -1.0f);
    }
    g_bSailsWereLuffing = g_bSailsLuffing;
    // A cannonball past the top of its arc fades out (its record's altitude is -2 from then on).
    for (int side = 0; side < BATTLE_SIDES; side++) {
        for (int slot = 0; slot < BATTLE_MODEL_SLOTS; slot++) {
            for (int i = 0; i < CANNONBALLS_PER_SHIP; i++) {
                CannonBallSound& sound = g_cannonBallSounds[side][slot][i];
                if (sound.script == -1) {
                    continue;
                }
                int altitude = g_cannonBalls[(side * BATTLE_SIDE_SLOTS + slot) * CANNONBALLS_PER_SHIP + i].altitude;
                if (altitude <= 0 || altitude == 1000) {
                    continue;
                }
                if (altitude < sound.altitude) {
                    g_audioManager.FadeOutSound3D(true, sound.script, &sound.sound, 3.0f);
                    sound.altitude = -2;
                } else if (sound.altitude != -2) {
                    sound.altitude = altitude;
                }
            }
        }
    }
    if (g_crewCheerTimeMs != -1 && g_crewCheerTimeMs + CREW_CHEER_DELAY_MS < (int)GetElapsedTimeMs()) {
        g_crewCheerTimeMs = -1;
        QueuePlaySound3D(S3D_ShipBattle_CrewCheer, playerHull->GetRoot()->GetWorldTranslate(), -1, -1, -1, -1,
                         &g_crewReactionSound, -1.0f, -1);
    }
}

void PlayHullHitSounds(SceneModel* hitHull, SceneModel* playerHull, int side, int slot) {
    if (g_battleShips[side * BATTLE_SIDE_SLOTS + slot].hullDamage >= HULL_FIRE_DAMAGE
        && g_hullDamageBeforeHit[side][slot] < HULL_FIRE_DAMAGE) {
        g_hullDamageBeforeHit[side][slot] = HULL_FIRE_STARTED;
        QueuePlayOrResume3DAtModel(&g_battleFireSounds[side][slot], S3D_ShipBattle_Fire, hitHull, -1, -1, -1, -1,
                                   1.0f, -1);
    }
    HullHitCount& hits = g_hullHitCounts[side];
    if (hits.count == 0) {
        hits.start = (float)g_currentScaledInputLogTimeSecs;
    }
    hits.count++;
    if (g_hullHitCounts[0].cooldown == -1.0f && g_currentScaledInputLogTimeSecs <= hits.start + HULL_HIT_WINDOW_SECS
        && hits.count > 2) {
        int script = side != 0 ? S3D_ShipBattle_CrewCheer : S3D_ShipBattle_CrewUpset;
        if (script == S3D_ShipBattle_CrewCheer) {
#ifdef PIRATES_MODERN
            // Whole ms: the cheer follows the hits by CREW_CHEER_DELAY_MS of wall-clock time.
            g_crewCheerTimeMs = (int)GetElapsedTimeMs();
#else
            g_crewCheerTimeMs = GetElapsedTimeMs();
#endif
            g_hullHitCounts[0].cooldown = CREW_REACTION_COOLDOWN_SECS;
            return;
        }
        QueuePlaySound3D(script, playerHull->GetRoot()->GetWorldTranslate(), -1, -1, -1, -1, &g_crewReactionSound,
                         -1.0f, -1);
        g_hullHitCounts[0].cooldown = CREW_REACTION_COOLDOWN_SECS;
    }
}

void UpdateHullHitCounts() {
    double now = g_currentScaledInputLogTimeSecs;
    float elapsed = (float)(now - g_battleSoundTime);
    if (g_hullHitCounts[0].cooldown != -1.0f) {
        if (g_hullHitCounts[0].cooldown > 0.0f) {
            g_hullHitCounts[0].cooldown -= elapsed;
        } else {
            g_hullHitCounts[0].cooldown = -1.0f;
        }
    }
    if (g_hullHitCounts[0].start != -1.0f && g_hullHitCounts[0].start + HULL_HIT_WINDOW_SECS < now) {
        g_hullHitCounts[0].count = 0;
        g_hullHitCounts[0].start = -1.0f;
    }
    if (g_hullHitCounts[1].start != -1.0f && g_hullHitCounts[1].start + HULL_HIT_WINDOW_SECS < now) {
        g_hullHitCounts[1].count = 0;
        g_hullHitCounts[1].start = -1.0f;
    }
    g_battleSoundTime = (float)now;
}

// Where a battle ship's sounds are: at the water.
static __forceinline NiPoint3 GetBattleShipSoundPosition(const BattleShip& ship)
{
    return NiPoint3((float)SceneX(ship.xPos), (float)SceneY(ship.yPos), (float)(int)g_pWater->m_height);
}

void PlayHelmSound(int side, int slot, int oldHelm, int newHelm) {
    NiPoint3 position = GetBattleShipSoundPosition(g_battleShips[side * BATTLE_SIDE_SLOTS + slot]);
    if (newHelm > 0) {
        if (oldHelm < 0) {
            QueuePlaySound3D(S3D_ShipBattle_Creak, position, 20, -200, -1, -1, &g_helmSound, -1.0f, -1);
        } else if (oldHelm == 0) {
            QueuePlayOrResume3D(&g_helmSound, S3D_ShipBattle_Creak, position, -1, -1, -1, -1, -1.0f, -1);
        }
    } else if (newHelm < 0) {
        if (oldHelm > 0) {
            QueuePlaySound3D(S3D_ShipBattle_Creak, position, 20, -200, -1, -1, &g_helmSound, -1.0f, -1);
        } else if (oldHelm == 0) {
            QueuePlayOrResume3D(&g_helmSound, S3D_ShipBattle_Creak, position, -1, -1, -1, -1, -1.0f, -1);
        }
    }
}

void PlayCannonBallSound(int shotType, CannonBallSound* sound, NiPointer<SceneModel> ball) {
    int script;
    switch (shotType) {
    case SHT_Round:
        script = S3D_ShipBattle_CannonTrail;
        break;
    case SHT_Chain:
        script = S3D_ShipBattle_ChainShotTrail;
        break;
    case SHT_Grape:
        script = S3D_ShipBattle_GrapeShotTrail;
        break;
    default:
        return;
    }
    QueuePlayOrResume3DAtModel(&sound->sound, script, ball, -1, -1, -1, -1, 1.0f, -1);
    sound->script = script;
    sound->altitude = -1;
}

void PlayBroadsideSound(BattleShip* ship) {
    NiPoint3 position = GetBattleShipSoundPosition(*ship);
    int pairs = ship->cannonsLoaded / 2;
    bool bronze = (ship->upgrades & SU_BronzeCannon) != 0;
    bool finePowder = (ship->upgrades & SU_FinePowder) != 0;
    int shot;
    int powder = -1;
    if (pairs >= 10) {
        shot = bronze ? S3D_ShipBattle_BronzeShotMany : S3D_ShipBattle_CannonShotMany;
        powder = S3D_ShipBattle_PowderShotMany;
    } else if (pairs > 5) {
        shot = bronze ? S3D_ShipBattle_BronzeShot6 : S3D_ShipBattle_CannonShot6;
        powder = S3D_ShipBattle_PowderShot3to6;
    } else if (pairs > 2) {
        shot = bronze ? S3D_ShipBattle_BronzeShot3 : S3D_ShipBattle_CannonShot3;
        powder = S3D_ShipBattle_PowderShot3to6;
    } else if (ship->cannonsLoaded != 0) {
        shot = bronze ? S3D_ShipBattle_BronzeShot : S3D_ShipBattle_CannonShot;
        powder = S3D_ShipBattle_PowderShot;
    } else {
        shot = -1;
    }
    if (shot != -1) {
        QueuePlaySound3D(shot, position, -1, -1, -1, -1, NULL, -1.0f, -1);
    }
    if (finePowder && powder != -1) {
        QueuePlaySound3D(powder, position, -1, -1, -1, -1, NULL, -1.0f, -1);
    }
}

int GetShipSoundVariant(int shipType) {
    switch (shipType) {
    case ST_Merchantman:
    case ST_LargeMerchantman:
    case ST_WestIndiaman:
        return 5;
    case ST_Frigate:
    case ST_LargeFrigate:
    case ST_EastIndiaman:
        return 4;
    case ST_FastGalleon:
    case ST_WarGalleon:
    case ST_ShipOfTheLine:
#ifdef PIRATES_DC
    case ST_Galleass:  // Director's Cut: the galleon's sounds, a warship of the galleon's line
#endif
        return 2;
    case ST_TradeGalleon:
    case ST_RoyalGalleon:
    case ST_FlagGalleon:
    case ST_TreasureGalleon:
#ifdef PIRATES_DC
    case ST_Carrack:  // Director's Cut: the treasure galleon's sounds (the 2004 patch left the default, 0)
#endif
        return 8;
    case ST_WarCanoe:
    case ST_Pinnace:
    case ST_MailRunner:
        return 7;
    case ST_Sloop:
    case ST_SloopOfWar:
    case ST_RoyalSloop:
        return 6;
    case ST_Brigantine:
    case ST_Brig:
    case ST_BrigOfWar:
        return 1;
    case ST_Fluyt:
    case ST_LargeFluyt:
    case ST_OceanBarque:
        return 3;
    default:
        return 0;
    }
}

void StartDuelSounds(int intro, int location, int nation, bool uberVillain) {
    g_bMusicPlaying = false;
    g_bMusic2Playing = false;
    g_bDuelMusicPending = true;
    g_bDuelPirateMusic = intro == DUEL_INTRO_PIRATE || intro == DUEL_INTRO_RAMPARTS;
    g_duelMusicScript = g_bDuelPirateMusic ? S2D_Duel_BossDuelMusicNeutral : S2D_Duel_Music;
    PickDuelMusicVariant();
    if (uberVillain) {
        g_duelOpponentSounds = SC_DuelUber - SC_DuelCapt1;
    } else if (nation == DUEL_NATION_PIRATE) {
        g_duelOpponentSounds = SC_DuelPir1 - SC_DuelCapt1 + rand() % 2;
    } else {
        g_duelOpponentSounds = rand() % (SC_DuelCapt4 - SC_DuelCapt1 + 1);
    }
    ForgetSound2D(&g_unusedDuelSound);
    ForgetSound3D(&g_duelEnemyFallSound);
    ForgetSound3D(&g_duelSwingSound);
    ForgetSound2D(&g_duelMusic);
    ForgetSound2D(&g_duelCrewSounds[1]);
    ForgetSound2D(&g_duelCrewSounds[0]);
    ForgetSound3D(&g_duelFountainSound);
    g_duelEnemyFallStartMs = -1;
    QueueStopAllMusic(0.0f);
    g_audioManager.QueueDopplerFactor(0.0f);
    g_audioManager.QueueSetDistanceFactor(1.0f);
    g_audioManager.PushScene(AS_DuelDeck0 + location);
    g_audioManager.QueueMusicCues(g_bDuelPirateMusic ? s_bossDuelMusicCues : s_duelMusicCues, DUEL_MUSIC_CUE_COUNT);
    g_bDuelEndMusicPrepared = false;
}

void StopDuelSounds(int location) {
    ReleaseSound2D(&g_unusedDuelSound);
    ReleaseSound3D(&g_duelEnemyFallSound);
    ReleaseSound3D(&g_duelSwingSound);
    ReleaseSound2D(&g_duelCrewSounds[1]);
    ReleaseSound2D(&g_duelCrewSounds[0]);
    if (!g_bDuelEndMusicPrepared) {
        QueueStopAllMusic(1.0f);
    }
    g_duelOpponentSounds = -1;
    g_audioManager.StopSoundGroup(true, &g_duelAmbience, -1.0f);
    g_audioManager.QueueClearMusicCues();
    g_audioManager.PopScene(AS_DuelDeck0 + location);
}

void PlayDuelPhaseMusic(int intro, int phase, int firstAnim, int ending) {
    switch (phase) {
    case DMP_Start:
        if (g_duelSoundStage == DST_Ramparts) {
            g_audioManager.QueueSoundGroup(SCAPE_Rampart, -1, &g_duelAmbience, -1.0f);
        }
        if (intro == DUEL_INTRO_PIRATE) {
            if (g_player.specialItems[IT_Pistols] == 2) {
                PrepareMusic(S2D_Duel_DuelSpIntroSfx, S2D_Duel_SpDuelIntroMusic, 2, 1);
            } else if (g_player.specialItems[IT_Pistols] == 1) {
                PrepareMusic(S2D_Duel_DuelSpIntroSfx, S2D_Duel_SpDuelIntroMusic, 1, 1);
            } else {
                PrepareMusic(S2D_Duel_DuelSpIntroSfx, S2D_Duel_SpDuelIntroMusic, 0, 0);
            }
        } else if (intro == DUEL_INTRO_PISTOL) {
            if (g_player.specialItems[IT_Pistols] == 2) {
                PrepareMusic(S2D_Duel_DuelIntroSfx, S2D_Duel_IntroMusic, 1, g_duelMusicVariant);
            } else {
                PrepareMusic(S2D_Duel_DuelIntroSfx, S2D_Duel_IntroMusic, 0, g_duelMusicVariant);
            }
        } else if (intro == DUEL_INTRO_CRIMINAL) {
            PrepareMusic(S2D_Duel_DuelIntroSfx, S2D_Duel_IntroMusic, 2, g_duelMusicVariant);
        } else if (intro == DUEL_INTRO_FOREIGNER) {
            PrepareMusic(S2D_Duel_DuelIntroSfx, S2D_Duel_IntroMusic, 3, g_duelMusicVariant);
        } else if (intro == DUEL_INTRO_RAMPARTS) {
            PrepareMusic(S2D_Duel_DuelSpIntroSfx, S2D_Duel_SpDuelIntroMusic, 3, 2);
        } else {
            QueuePlayMusic(S2D_Duel_IntroMusic, false, 0.0f, false, -1, -1, -1, NULL, g_duelMusicVariant);
        }
        g_duelMusicPhase = phase;
        break;
    case DMP_Won: {
        int variant = g_duelSoundStage;
        int variant2 = g_duelSoundStage;
        if (g_duelSoundStage <= DST_ShipDeck3) {
            g_audioManager.StopSoundGroup(true, &g_duelAmbience, -1.0f);
        }
        if (firstAnim == DUEL_WON_RAMPARTS_VETERAN_ANIM) {
            variant = 10;
            variant2 = 9;
        } else if (firstAnim == DUEL_WON_PIRATE_ANIM) {
            if (ending == 0) {
                variant = 7;
                variant2 = 7;
            } else {
                variant2 = 8;
                variant = ending == 2 ? 8 : 9;
            }
        }
        PrepareMusic(S2D_Duel_OutroAmbWin, S2D_Duel_OutroMusicWin, variant, variant2);
        g_bDuelEndMusicPrepared = true;
        g_duelMusicPhase = phase;
        break;
    }
    case DMP_Lost: {
        int variant = g_duelSoundStage;
        int variant2 = g_duelSoundStage;
        if (g_duelSoundStage <= DST_ShipDeck3) {
            g_audioManager.StopSoundGroup(true, &g_duelAmbience, -1.0f);
        }
        if (firstAnim == DUEL_LOST_RESCUED_ANIM) {
            variant = 7;
            variant2 = 7;
        }
        PrepareMusic(S2D_Duel_OutroAmbLose, S2D_Duel_OutroMusicLose, variant, variant2);
        g_bDuelEndMusicPrepared = true;
        g_duelMusicPhase = phase;
        break;
    }
    }
}

void UpdateDuelSounds() {
    if (g_duelMusic != NULL) {
        g_bDuelMusicPending = false;
    } else if (g_bDuelMusicPending) {
        QueuePlayMusicIfIdle(g_bDuelPirateMusic ? S2D_Duel_BossDuelMusicNeutral : S2D_Duel_Music, true, 0.0f, false,
                             -1, -1, -1, &g_duelMusic, g_duelMusicVariant);
    }
    UpdateDuelMusic();
    if (g_spCamera != NULL) {
        NiPoint3 position;
        NiMatrix3 rotation;
        FindCameraTransform(g_spCamera, &position, &rotation);
        NiPoint3 forward;
        NiPoint3 up;
        rotation.GetCol(0, forward);
        rotation.GetCol(1, up);
        g_audioManager.QueueListenerPosition(position);
        g_audioManager.SetListenerTransform(true, forward, -up);
    }
}

void PlayDuelSound(int script, NiPointer<SceneModel> model) {
    if (model != NULL) {
        QueuePlaySound3DAtModel(script, model, -1, -1, -1, -1, NULL, -1.0f, -1);
    }
}

void StartDuelAmbience() {
    switch (g_duelLocation) {
    case DST_ShipDeck1:
    case DST_ShipDeck2:
    case DST_ShipDeck3:
        g_audioManager.QueueSoundGroup(SCAPE_Duel_Ship, -1, &g_duelAmbience, -1.0f);
        break;
    case DST_GardenFountain:
    case DST_GardenPool:
        g_audioManager.QueueSoundGroup(SCAPE_Duel_Courtyard, -1, &g_duelAmbience, -1.0f);
        break;
    case DST_Tavern:
        g_audioManager.QueueSoundGroup(SCAPE_Duel_Tavern, -1, &g_duelAmbience, -1.0f);
        break;
    }
}

void StartDuelFireSounds(SceneModel* stage, int heading, int x, int y, int z) {
    g_duelFireSoundCount = 0;
    int script = g_duelLocation == DST_ShipDeck2 ? S3D_Duel_FireVariant : S3D_Duel_Fire;
    if (stage == NULL) {
        return;
    }
    char name[64];
    int count;
    for (count = 1; count < DUEL_FIRE_DUMMY_LIMIT; count++) {
        sprintf(name, "dummy_%s_%02d", "fx_fire_floor", count);
        if (stage->GetRoot()->GetObjectByName(name) == NULL) {
            break;
        }
    }
    g_duelFireSoundCount = count - 1;
    g_duelFireSounds = new Sound3D*[g_duelFireSoundCount];
    NiMatrix3 rotation;
    rotation.MakeZRotation(StageHeadingToRadians(heading));
    for (int i = 0; i < g_duelFireSoundCount; i++) {
        sprintf(name, "dummy_%s_%02d", "fx_fire_floor", i + 1);
        NiPoint3 turned = rotation * stage->GetRoot()->GetObjectByName(name)->GetWorldTranslate();
        NiPoint3 position = PlaceStagePoint(turned, x, y, z);
        ForgetSound3D(&g_duelFireSounds[i]);
        QueuePlaySound3D(script, position, -1, -1, -1, -1, &g_duelFireSounds[i], 2.0f, -1);
    }
}

void StopDuelFireSounds() {
    int script = g_duelLocation == DST_ShipDeck2 ? S3D_Duel_FireVariant : S3D_Duel_Fire;
    for (int i = 0; i < g_duelFireSoundCount; i++) {
        QueueStopSound3D(&g_duelFireSounds[i], script, -1.0f);
        ReleaseSound3D(&g_duelFireSounds[i]);
    }
    while (g_audioManager.m_queue.Pending() != 0) {
        Sleep(AUDIO_QUEUE_POLL_MS);
    }
    if (g_duelFireSounds != NULL) {
        delete[] g_duelFireSounds;
        g_duelFireSounds = NULL;
    }
}

void PickDuelMusicVariant() {
    switch (g_duelLocation) {
    case DST_ShipDeck1:
        g_duelSoundStage = DST_ShipDeck1;
        break;
    case DST_ShipDeck2:
        g_duelSoundStage = DST_ShipDeck2;
        break;
    case DST_ShipDeck3:
        g_duelSoundStage = DST_ShipDeck3;
        break;
    case DST_GardenFountain:
        g_duelSoundStage = DST_GardenFountain;
        break;
    case DST_GardenPool:
        g_duelSoundStage = DST_GardenPool;
        break;
    case DST_Tavern:
        g_duelSoundStage = DST_Tavern;
        break;
    case DST_Ramparts:
        g_duelSoundStage = DST_Ramparts;
        break;
    }
    if (g_bDuelPirateMusic) {
        g_duelMusicVariant = RandomBelow(&g_audioRandomSeed, 2);
    } else {
        g_duelMusicVariant = RandomBelow(&g_audioRandomSeed, 4);
    }
}

void UpdateDuelMusic() {
    if (g_bDuelMusicPending || g_duelMusicPhase == DMP_Lost || g_duelMusicPhase == DMP_Won) {
        return;
    }
    int neutral;
    int good;
    int bad;
    if (g_bDuelPirateMusic) {
        neutral = S2D_Duel_BossDuelMusicNeutral;
        good = S2D_Duel_BossDuelMusicGood;
        bad = S2D_Duel_BossDuelMusicBad;
    } else {
        neutral = S2D_Duel_Music;
        good = S2D_Duel_MusicGood;
        bad = S2D_Duel_MusicBad;
    }
    int front = g_duelFighters[0].deckPos;
#ifdef PIRATES_BUGFIX
    // Each test skips the music already playing; the original compares with the other one, so the music of a side
    // is asked for again every frame it plays.
    if (front >= DUEL_FRONT_SWING && g_duelMusicScript != bad) {
#else
    if (front >= DUEL_FRONT_SWING && g_duelMusicScript != good) {
#endif
        QueuePlayMusic(bad, true, 2.0f, true, -1, -1, -1, &g_duelMusic, g_duelMusicVariant);
        g_duelMusicScript = bad;
        return;
    }
#ifdef PIRATES_BUGFIX
    if (front <= -DUEL_FRONT_SWING && g_duelMusicScript != good) {
#else
    if (front <= -DUEL_FRONT_SWING && g_duelMusicScript != bad) {
#endif
        QueuePlayMusic(good, true, 2.0f, true, -1, -1, -1, &g_duelMusic, g_duelMusicVariant);
        g_duelMusicScript = good;
        return;
    }
    if (g_duelMusicScript != neutral && front < DUEL_FRONT_SWING && front > -DUEL_FRONT_SWING) {
        QueuePlayMusic(neutral, true, 2.0f, true, -1, -1, -1, &g_duelMusic, g_duelMusicVariant);
        g_duelMusicScript = neutral;
    }
}

void PlayDuelFountainSound(SceneModel* stage, int heading, int x, int y, int z) {
    NiMatrix3 rotation = MakeEulerRotation(StageHeadingToRadians(heading), 0.0f, 0.0f);
    stage->GetRoot()->Update(0.0f, true);
    NiAVObject* dummy = stage->GetRoot()->GetObjectByName("dummy_audio_01");
    if (dummy == NULL) {
        return;
    }
    NiPoint3 turned = rotation * dummy->GetWorldTranslate();
    QueuePlaySound3D(S3D_Duel_Fountain, PlaceStagePoint(turned, x, y, z), -1, -1, -1, -1, &g_duelFountainSound,
                     2.0f, -1);
}

void StartDanceSounds() {
    ForgetSound2D(&g_unusedDanceSound50);
    ForgetSound2D(&g_daughterVoice);
    ForgetSound2D(&g_danceMusicSound);
    ForgetSound2D(&g_unusedDanceSound44);
    g_audioManager.PushScene(AS_Dance);
}

void StopDanceSounds() {
    ReleaseSound2D(&g_unusedDanceSound50);
    ReleaseSound2D(&g_daughterVoice);
    ReleaseSound2D(&g_danceMusicSound);
    ReleaseSound2D(&g_unusedDanceSound44);
    g_audioManager.QueueStopAllMusic(1.0f);
    g_audioManager.PopScene(AS_Dance);
    g_audioManager.m_cues.Free();
}

void PlayDaughterMissSound(int score, int beauty) {
    if (score < DAUGHTER_SIGH_SCORE) {
        return;
    }
    // One of the three sighs from S2D_Dance_FemaleNeg1 up: the seed scaled by -3 (the original's sign).
    g_audioRandomSeed = g_audioRandomSeed * 214013 + 2531011;
    int pick = (int)(g_audioRandomSeed * (-3.0 / 4294967296.0));
    QueuePlayOrResume2D(&g_daughterVoice, S2D_Dance_FemaleNeg1 - pick, -1, -1, -1, -1.0f, beauty);
}
