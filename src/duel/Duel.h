#ifndef DUEL_DUEL_H
#define DUEL_DUEL_H

#include <NiColor.h>

#include "audio/AudioScripts.h"
#include "core/String.h"
#include "game/GameTypes.h"
#include "render/FrameRender.h"

class NiAVObject;
class SceneModel;
class Sound2D;
class Sound3D;
template <class T> class NiPointer;

enum {
    DUEL_FIGHTER_COUNT = 2,
    // Duel's level arguments at or above these pick a military captain (rather than a merchant) and a villain.
    DUEL_MILITARY_LEVEL = 3,
    DUEL_VILLAIN_LEVEL = 5,
    // The nation argument for a pirate opponent.
    DUEL_NATION_PIRATE = 4,
    DUEL_SWORD_MODEL_COUNT = 11,
    // The duel's first sword model of a nation's guard: nation + this; any guard or captain: this + rand() % 5.
    DUEL_GUARD_SWORD_MODEL = 5,
    DUEL_INSTRUCTOR_SWORD_MODEL = 10,
    DUEL_PIRATE_CAPTAIN_COUNT = 8,
};

// DuelFighter::flags.
enum eDuelFighterFlags {
    DFF_Contact = 0x1,          // the move's moment of contact has passed
    DFF_Withdrawing = 0x2,      // a feint pulled back: the animation runs backwards to the guard
    DFF_FightOver = 0x4,        // the crews' fight (or the duel) is decided: he cheers or despairs
    DFF_Blocked = 0x8,          // his blow met the other's sword
    DFF_Evaded = 0x10,          // his blow was dodged or swung away from
    DFF_Missed = DFF_Blocked | DFF_Evaded,
    DFF_Raised = 0x20,          // he stands on the stage's raised part (the upper deck, the tavern's upper floor)
    DFF_Riposte = 0x80,         // his parry turned into a riposte; never read
    // Set a quarter into the opponent's move, or when the player could answer an evaded blow, in practice or on the
    // easiest level before the first duel won; nothing reads it.
    DFF_Hinted = 0x100,
    DFF_Landed = 0x200,         // his blow landed
    DFF_Feint = 0x1000,         // the move started with DUEL_MOVE_FEINT
};
DEFINE_FLAG_OPERATORS(eDuelFighterFlags)

// Fighter 0 is the player (or the host in a two-player duel), fighter 1 the opponent.
struct DuelFighter {
    int move;                   // eDuelingSkill, or DUEL_MOVE_*; -1 for none
    int anim;                   // eDuelAnim
    int animTime;
    int x;                      // world position; the third coordinate is computed
    int y;
    int unused14;
    // Along the deck in steps of g_duelStepLength, growing towards the player's end (he loses past 4, the opponent
    // past -6); the two fighters' are the same when idle.
    int deckPos;
    int unused1C;
    int queuedMove;             // the move asked for while another runs; -1: none
    int queuedAnim;             // its first animation (g_duelMoveAnims[queuedMove][0]); -1: none
    int animLength;             // ms, of anim
    int blendAnimTime;          // the time blendAnim was broken off at
    int blendAnim;              // the animation broken off, blended out under anim; 0: none
    // 0: a blow landed on him or his sword met the other's, and the sword-hit effect is due; -1: none.
    int hitEffect;
    int unused38;               // zeroed when a blow lands on him, never read
    int level;                  // kept >= 0; higher is quicker
    int crew;
    eDuelFighterFlags flags;
    unsigned int allowedMoves;  // bit per move
};
typedef char _check_size_DuelFighter[sizeof(DuelFighter) == 0x4C ? 1 : -1];

// The swords the player picks from before a duel ("Select your weapon...").
enum eDuelWeapon {
    DW_Longsword = 0,   // versatile
    DW_Rapier = 1,      // quick attack: lunges quicker, parries slower
    DW_Cutlass = 2,     // solid defence: the other way round
};
extern int g_duelWeapons[DUEL_FIGHTER_COUNT];   // eDuelWeapon
extern DuelFighter g_duelFighters[DUEL_FIGHTER_COUNT];
extern unsigned int g_duelMoveMask;     // both fighters' allowedMoves; 0: all moves
extern bool g_duelTwoPlayers;           // debug: fighter 1 is driven by input like fighter 0
#ifdef PIRATES_PVP
// The host-authoritative sword duel (Phase 2b task 3), set by the battle's pvpDuel block around the Duel() call.
// The host runs both fighters and streams their state (net/NetSession's DUELSTATE); fighter 1's move comes from the
// guest's input (DUELIN) instead of the AI or a gamepad. The guest runs no simulation: it applies the host's state
// to g_duelFighters and renders it, sending its own fighter's resolved move (DUELIN) and ending on the host's
// outcome (DUELEND). Exactly one is set; both clear when the duel ends.
extern bool g_duelNetHost;
extern bool g_duelNetGuest;
// The peer's chosen character (ePlayerAppearance) for the duel's skins (Phase 2b task 4), set by the battle's
// pvpDuel block around the Duel() call: fighter 1 fights as it when the packs hold its manifest for the stage, so
// both machines simulate and draw it from the same .kfm -- which is what removes the anim-set mismatch the guest
// validates against. 0 (the default, and every career duel) leaves the opponent's model selection untouched.
extern int g_duelOpponentAppearance;
// The peer went away mid-duel (left, crashed or was killed): Duel() sets it when its peer check fires, and the
// battle's duel block reads it to end the battle as its "opponent has gone away" does -- no outcome applied. The
// battle clears it around the Duel() call, as the flags above.
extern bool g_duelPeerGone;
#endif
#ifdef PIRATES_MODERN
// Config.ini's [Modern] DuelLeniency (0..DUEL_LENIENCY_MAX; 0, the default, is the original's duel): more time to
// answer the opponent's lunge, for a player whose picture arrives late (a TV, Bluetooth). When the opponent's lunge
// reaches its contact the player's answer (jump, duck, parry, dodge, swing) must be a sixth into its animation to
// count (116 ms of the parry's 699, 140 ms of play at the usual speed): the first level halves that, the second
// drops it (any answer under way counts). The block of a chop or slash (the parry further in than a random point of
// its first quarter) gets the same, and the riposte's window (the answer before a random point of the lunge's first
// third) is half as long again a level. The fighters' speeds, the opponent's choices and what a blow does are the
// original's. Options-page label "Duel timing": "Original", "Relaxed", "Very relaxed".
enum {
    DUEL_LENIENCY_OFF = 0,
    DUEL_LENIENCY_RELAXED = 1,
    DUEL_LENIENCY_VERY_RELAXED = 2,
    DUEL_LENIENCY_MAX = DUEL_LENIENCY_VERY_RELAXED,
};
extern int g_duelLeniency;
#endif

// The duel's stages, in the duel-test menu's order ("Select Stage...").
enum eDuelStage {
    DST_ShipDeck1 = 0,
    DST_ShipDeck2 = 1,
    DST_ShipDeck3 = 2,
    DST_GardenFountain = 3,
    DST_GardenPool = 4,
    DST_Tavern = 5,
    DST_Ramparts = 6,
};

// What a caller hands Duel besides its arguments: text0 over the introduction, text1 / text2 after a duel won / lost.
struct DuelOptions {
    DuelOptions() : villain(0), bVictoryScene(false) {
#ifdef PIRATES_BUGFIX
        // the original leaves this as the stack's bytes at every caller but the duel-test menu's three deck times and
        // the career / retirement replays, and PlayDuelVictory reads it before writing it (anything outside 0..3
        // becomes -1, a random ending): -1 here
        pirateEnding = -1;
#endif
    }

    String text0;
    String text1;
    String text2;
    int villain;     // the villain's eMissionType (MT_DefeatRaymondo .. MT_DefeatMontalban, MT_ApprehendCriminal)
    int bribeItem;
    int victoryChoice;
    int city;
    // Montalban at sea: winning plays the duel's victory scene (PlayDuelVictory), as an ordinary duel does, instead
    // of the villain's defeat on deck that the other villains get (GetDuelOpponentModel).
    bool bVictoryScene;
    // A pirate captain's ending when the duel is won (0, 2 or 3; PlayDuelVictory), -1 or out of range to pick one at
    // random. The career page replays a duel with the ending recorded; the duel-test menu ties them to its stage times.
    int pirateEnding;
};
typedef char _check_size_DuelOptions[sizeof(void*) != 4 || sizeof(DuelOptions) == 0x24 ? 1 : -1];

// The opponent's memory, by animation: 1 where his animation last paid off (his blow landed, the player's parry was
// driven back), -1 where the player punished it. He avoids a move whose first animation is -1 two times in three.
enum { DUEL_ANIM_RESULT_COUNT = 90 };
extern int g_duelAnimResults[DUEL_ANIM_RESULT_COUNT];
// The opponent's introduction (an animation of his .kfm); 0 for none, when the deck stages load the "_no_intro"
// model. 1 from the duel-test menu's "Select Character".
extern int g_duelIntro;
extern int g_duelOpponentLevel;         // Duel's opponent level argument, before the difficulty is added
extern int g_duelOpponentNation;        // Duel's nation argument; DUEL_NATION_PIRATE for a pirate
extern bool g_bDuelUberVillain;         // the opponent is Montalban's model ("uber_villain_")
extern bool g_bDuelBlackbeard;
extern int g_duelOpponentCaptain;       // the pirate captain's model (0 Henry Morgan .. 7), -1 for none
// The fencing instructor and the top villains: driven back all the way the opponent surrenders, and the duel ends with
// DuelOptions::text1 (won) or text2 (lost) in a message box instead of the victory scene.
extern bool g_bDuelOpponentSurrenders;
extern short g_swordWeapons[DUEL_SWORD_MODEL_COUNT];  // the weapon (g_duelWeapons) of each of g_swordModels

enum {
    // Or'ed into g_screenId while the duel runs.
    DUEL_SCREEN_ID = SCREEN_WORLD_GLOW | SCREEN_DRAW_SKY | SCREEN_DRAW_TERRAIN | SCREEN_DRAW_WATER |
                     SCREEN_DRAW_SHADOWS,
    // g_duelIntro when the player owns pistols (and the stage is not the garden).
    DUEL_INTRO_PISTOL = 0x130,
};

enum {
    // g_duelIntro's introductions: the pirate's swing aboard (DUEL_INTRO_PIRATE) and the pistol shots before a duel
    // (DUEL_INTRO_PISTOL) share their animations; the quest criminal's and the evil foreigner's in the tavern; the
    // ramparts villain's locket.
    DUEL_INTRO_PIRATE = 300,
    DUEL_INTRO_CRIMINAL = 0x82,
    DUEL_INTRO_FOREIGNER = 0x87,
    DUEL_INTRO_RAMPARTS = 0x259,
};

// What has happened on the stage during this duel.
enum eDuelStageEvents {
    DSE_RailingBroken = 0x1,    // the tavern's opponent has fallen over the railing once
};
extern int g_duelStageEvents;           // eDuelStageEvents; 0 at the start of a duel
// A turn of the camera round the fighters, in degrees (the fighters crawl meanwhile); -1 for none. Duel only resets
// and steps it: nothing in the game starts one.
extern int g_duelCameraSpinDegrees;
extern int g_duelWaterLevel;            // the duel sets the water 150 below it
// A deck position's length: a fighter stands at deckPos * this + DUEL_PLAYER_X (the player) or DUEL_OPPONENT_X (the
// opponent), plus one length.
extern int g_duelStepLength;
enum {
    DUEL_PLAYER_X = 30,
    DUEL_OPPONENT_X = -70,
    DUEL_DECK_END = 7,          // deckPos and the view stay within -DUEL_DECK_END .. DUEL_DECK_END
};
extern int g_duelFountainRadius;        // the fighters' circle round the garden fountain
// The stage's raised part (DFF_Raised: the upper deck, the tavern's upper floor): how much higher, and how far along
// x (250, -250 on the third deck, 0 in the tavern).
extern int g_duelRaisedHeight;
extern int g_duelRaisedShiftX;
// The deck positions of the stairs: where the opponent's push takes the fight over them (the tavern's stairs up), and
// where the player's push does (the same on the decks; the tavern's railing the opponent falls over). Off the deck
// (DUEL_NO_STAIRS) on the second deck, in the garden and on the ramparts.
extern int g_duelStairsRetreatPos;
extern int g_duelStairsAdvancePos;
enum { DUEL_NO_STAIRS = -16 };
// Index into g_duelStagePlacements: in the tavern 1, or 2 while the player is off the raised part (DFF_Raised);
// else 0.
extern int g_duelStagePlacement;

// Where a stage model is put (PlaceSceneModel): heading in degrees.
struct DuelStagePlacement {
    int x;
    int y;
    int z;
    int heading;
};
// [1] and [2]: the tavern's, off and on the table (Duel switches between them as the player gets up or down).
extern DuelStagePlacement g_duelStagePlacements[3];

// The fires, torches and lanterns of each stage: a model hung at each of the stage's "<dummy>_NN" nodes, played as
// anim (-1: its own).
struct DuelStageEffect {
    const char* path;   // NULL: none
    const char* dummy;
    int anim;
};
enum { DUEL_STAGE_COUNT = 7, DUEL_STAGE_EFFECT_COUNT = 5 };
extern DuelStageEffect g_duelStageEffects[DUEL_STAGE_COUNT][DUEL_STAGE_EFFECT_COUNT];

// The fighters' animations, by animation id: the name the debug display (GF_DebugMode) shows, and flags.
struct DuelAnimInfo {
    char name[32];
    unsigned char flags;    // DAF_*
};
enum eDuelAnimFlags {
    DAF_Prop = 0x1,     // also played on the fighter's duel_props.kfm (the rope, gaff, bucket); not broken off
    DAF_Stairs = 0x2,   // over the stairs: no queued move starts while either fighter is in it
};
// The animations of the duel's fighters: the sequence ids (EVENTCODE) of their .kfm files, named after the
// sequences. The duel's own run below DAN_StageFirst; from it up the stage's scenes, played by the fighters and the
// camera together.
enum eDuelAnim {
    DAN_Idle = 0,
    DAN_ParryRetreatLow = 2,
    DAN_Parry = 3,
    DAN_Dodge = 4,
    DAN_Hit = 6,
    DAN_BlockedThrust = 7,
    DAN_ParryRetreatHigh = 8,
    DAN_LowSlashOneSpace = 9,
    DAN_HighChopOneSpace = 10,
    DAN_Duck = 12,
    DAN_Jump = 13,
    DAN_RopeSwing = 17,
    DAN_HighChop = 18,
    DAN_HighChopMiss = 19,
    DAN_Thrust = 20,
    DAN_LowSlash = 21,
    DAN_LowSlashMiss = 22,
    DAN_SwordClash = 24,
    DAN_HitLow = 25,
    DAN_HitHigh = 26,
    DAN_GaffHigh = 28,
    DAN_GaffLow = 29,
    DAN_BucketHigh = 34,
    DAN_BucketLow = 35,
    DAN_GaffLowMiss = 36,
    DAN_GaffHighMiss = 37,
    DAN_BucketHighMiss = 38,
    DAN_BucketLowMiss = 39,
    // Over the stairs: the opponent advancing (and the player retreating) down, the player advancing up; the B forms
    // the second time and after.
    DAN_StairsDownAdvance31 = 40,
    DAN_StairsDownAdvance41 = 41,
    DAN_StairsDownRetreat25 = 42,
    DAN_StairsDownRetreat15 = 43,
    DAN_StairsUpAdvance31 = 44,
    DAN_StairsUpAdvance41 = 45,
    DAN_StairsUpRetreat15 = 46,
    DAN_StairsUpRetreat25 = 47,
    DAN_RopeSwingAttack = 48,
    DAN_DodgeAttack = 49,
    DAN_StairsUpAdvance31B = 66,
    DAN_StairsUpAdvance41B = 67,
    DAN_StairsUpRetreat15B = 68,
    DAN_StairsUpRetreat25B = 69,
    DAN_TauntMoveForward = 70,
    DAN_TauntMoveBackward = 71,
    DAN_Taunt = 75,
    DAN_StairsDownAdvance31B = 80,
    DAN_StairsDownAdvance41B = 81,
    // So in the player's .kfm and the debug names; the opponents' .kfm files have these two the other way round
    // (Duel's third deck pairs them so).
    DAN_StairsDownRetreat15B = 82,
    DAN_StairsDownRetreat25B = 83,
    DAN_Surrender = 90,
    DAN_SurrenderIdle = 91,
    DAN_TavernVictoryIdle = 94,
    DAN_Victory = 95,
    DAN_VictoryIdle = 96,
    DAN_StageFirst = 1000,
    // The tavern: the opponent falling over the railing (A the first time, B after), near or far from the camera;
    // the camera's own sequences are these + DAN_TAVERN_CAMERA_PART2 / PART3.
    DAN_TavernFallsANear = 1100,
    DAN_TavernFallsAFar = 1101,
    DAN_TavernFallsBNear = 1102,
    DAN_TavernFallsBFar = 1103,
    DAN_TavernRailingBroken = 1104,     // the railing model's
    DAN_TavernUpstairsNear = 1130,
    DAN_TavernUpstairsFar = 1131,
};
enum {
    DAN_TAVERN_CAMERA_PART2 = 5,
    DAN_TAVERN_CAMERA_PART3 = 10,
};
// The crewmen's animations (duel_crew_*.kfm): cheering a won duel, the opponent's crew round a lost one (nine
// each), the crews fighting on deck, falling overboard, swinging across on a rope.
enum eDuelCrewAnim {
    DCA_WinCelebrate1 = 421,
    DCA_LosePov1 = 521,
    DCA_LosePov9 = 529,
    DCA_LoseSurrounded1 = 531,
    DCA_LoseSurrounded9 = 539,
    DCA_BackDuelerA = 601,
    DCA_FrontDuelerA = 602,
    DCA_BackDuelerB = 603,
    DCA_FrontDuelerB = 604,
    DCA_FreefallA = 609,
    DCA_FreefallB = 610,
    DCA_SwingingA = 611,
};
extern DuelAnimInfo g_duelAnims[];
// The duel's moves besides the dueling skills (eDuelingSkill, DS_Idle .. DS_Taunt).
enum {
    DUEL_MOVE_FIGHT_OVER = 10,      // the crews' fight is decided (DFF_FightOver)
    // A step forward / back; nothing starts these.
    DUEL_MOVE_STEP_FORWARD = 11,
    DUEL_MOVE_STEP_BACK = 12,
};
// The animations of each move (DS_Idle .. DUEL_MOVE_FIGHT_OVER): [0] the one it starts with.
enum { DUEL_MOVE_COUNT = DUEL_MOVE_FIGHT_OVER + 1 };
extern int g_duelMoveAnims[DUEL_MOVE_COUNT][4];
enum {
    // Or'ed into the opponent's lunge (DS_HighChop, DS_LowSlash, DS_QuickThrust) at levels above 6, sometimes: a
    // feint (DFF_Feint), pulled back when the player answers it.
    DUEL_MOVE_FEINT = 0x1000,
    DUEL_MOVE_MASK = 0xfff,
};

// The opponent's voice: the first of these sets of 3D sound scripts (Duel_Capt1Hit ...), DUEL_SOUND_OPPONENT_SET
// apart; his set is g_duelOpponentSounds.
enum {
    DUEL_SOUND_OPPONENT_HIT = S3D_Duel_Capt1Hit,
    DUEL_SOUND_OPPONENT_SURRENDER = S3D_Duel_Capt1Surr,
    DUEL_SOUND_OPPONENT_TAUNT = S3D_Duel_Capt1Taunt,
    DUEL_SOUND_OPPONENT_VICTORY = S3D_Duel_Capt1Vict,
    DUEL_SOUND_OPPONENT_SET = 5,
};
// Duel's front (how far the player has driven the opponent) in fifths, 0..4; 0 / 4 while the player's / the
// opponent's crew is down to one man.
extern int g_duelCrewFront;
// The crews' cheers when a man falls in their fight: [1] the player's pirates, [0] the opponent's men.
extern Sound2D* g_duelCrewSounds[DUEL_FIGHTER_COUNT];
extern char g_duelNumberText[20];      // _itoa's buffer for the debug display

// The crewmen around a duel on deck: the player's man swinging across on a rope (his pelvis node, the rope's sound),
// and the opponent's falling overboard (when he started, GetElapsedTimeMs, -1 for none; his scream).
extern NiAVObject* g_pDuelSwingingCrewman;
extern Sound3D* g_duelSwingSound;
extern int g_duelEnemyFallStartMs;
extern Sound3D* g_duelEnemyFallSound;
// The garden stages' sound (script 100), stopped at the end of the duel.
extern Sound3D* g_duelFountainSound;

// The tavern stage's window, crowd and the glass of the broken window.
extern NiPointer<SceneModel> g_spDuelTavernWindow;
extern NiPointer<SceneModel> g_spDuelTavernCrew;
extern NiPointer<SceneModel> g_spDuelBrokenGlass;

// How far along the deck the view stands: fighter 0's deckPos, moved by up to two by either fighter's lunge,
// within -7..7.
int GetDuelViewDeckPos();
// The opponent's model file ("<character>_<stage>.kfm"); also picks his sword (g_duelSwordModel), his weapon and his
// introduction (g_duelIntro). The stage is g_duelLocation, which a top pirate's duel resets to the first deck.
String GetDuelOpponentModel(int nation, int crew, int level, int villain, int pirateCaptain,
                            bool victoryScene);
// Appends the stage to the player's duel model name in g_strBuffer and writes the win and lose camera files; loads
// the stage's animated props into props[0..2].
void LoadDuelStage(int nation, NiPointer<SceneModel>* props, char* winCamera, char* loseCamera);
// The sword fight. A crew of -1 is a duel without crews fighting around it; tavernInterface is the tavern stage's
// interior when the caller has it loaded (Duel loads one when it is NULL).
DuelOutcome* Duel(int stage, DuelOutcome* pOutcome, int playerCrew, int playerLevel, int opponentCrew,
                  int opponentLevel, int nation, eVillain villain, int pirateCaptain, SceneModel* tavernInterface,
                  DuelOptions* options);

#endif
