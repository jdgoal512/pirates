#ifndef BATTLE_BATTLECANNON_H
#define BATTLE_BATTLECANNON_H

#include "game/GameTypes.h"

class SceneModel;

// What an enemy captain does this frame (RunBattleShipAI).
enum eBattleTactic {
    BT_Fire = 0,    // bring the broadside to bear
    BT_Board = 1,   // close with the foe (also: close the range when it is too long to fire)
    BT_Flee = 2,
    BT_Strike = 3,  // strike the colours
    BT_Escort = 4,  // an escort keeping between the foe and its flagship
};

// How the captain's ship compares with the foe's flagship in one respect (RunBattleShipAI): sails and guns better or
// worse by half again, crew (times its quality) by twice.
enum eBattleOdds {
    BO_Worse = -1,
    BO_Even = 0,
    BO_Better = 1,
    BATTLE_ODDS_LEVELS = 3,
};

// The tactic (eBattleTactic) by the odds in sails, crew and guns, each indexed from BO_Worse. With the guns worse:
// strike if the crew and sails are worse too, flee if only the crew is, else board. With the guns even: fire, but
// board with the better crew and sails not worse. With the guns better: fire, but board when better in all three.
// RunBattleShipAI sets the all-even entry each turn: board for a pirate above the lowest difficulty, else fire.
extern signed char g_battleTactics[BATTLE_ODDS_LEVELS][BATTLE_ODDS_LEVELS][BATTLE_ODDS_LEVELS];

__forceinline signed char& BattleTactic(int sails, int crew, int guns)
{
    return g_battleTactics[sails - BO_Worse][crew - BO_Worse][guns - BO_Worse];
}

// Moves battle ship (side, slot) a frame: the helm from the input for the player's side (or when playerSteered), the
// turn, the speed from the wind and the damage, the position unless it would run aground; a reef in its cell holes
// the hull now and then.
void MoveBattleShip(int side, int slot, bool playerSteered);
// Fires one gun of the ship's broadside from (x, y), or from the ship's position for (-1, -1), at the foe nearest the
// broadside, led for its speed; starts a broadside (and the reload) when none is under way. Does not fire through a
// ship of its own side. Returns -1.
int FireCannon(int side, int slot, int x, int y);
// A reef in map cell (xLo, yLo) during a battle: the player's ships near it are holed, the enemy's turn away.
void CheckBattleShipsOnReef(int xLo, int yLo);
// Shows as many of the model's "D_Crew_" crewmen as a quarter of the crew, up to a number by hull kind; none at the
// lowest object detail.
void ShowCrewOnDeck(SceneModel* model, int crewCount, int shipType);
// The enemy ship (side, slot)'s turn: picks a tactic (returned, eBattleTactic), a shot, a course and the sails, fires
// when it bears, strikes or slips away, and rams the player (a sword fight) with an escort. -1 when the battle is over
// (the player lost the fight, or quit), -2 when the rammed ship carries a villain's quest.
int RunBattleShipAI(int side, int slot);
// The range a PvP battle slips away past (the battle loop ends the battle past it): the original's player-escape
// threshold in battle units -- the escape hundreds less the time since a shot and the dusk bonus, the wider while
// balls fly. The battle loop's shipDistance (the same flagship-to-flagship rough distance as the AI's range)
// compares against it.
int PvpEscapeRange();

#endif
