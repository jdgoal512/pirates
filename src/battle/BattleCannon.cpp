#include "battle/BattleCannon.h"

#include <stdlib.h>
#include <string.h>

#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "audio/SceneSounds.h"
#include "battle/BattleSetup.h"
#include "battle/BattleShipMotion.h"
#include "battle/ShipBattleCore.h"
#include "cheats/CheatCommands.h"
#include "core/Angles.h"
#ifdef PIRATES_MODERN
#include "core/FrameTime.h"
#endif
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "duel/Duel.h"
#include "game/Challenge.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "net/NetProto.h"
#ifdef PIRATES_PVP
#include "net/NetSession.h"
#endif
#include "quest/VillainQuests.h"
#include "render/HudDraw.h"
#include "render/SceneGraph.h"
#include "render/SceneModel.h"
#include "render/Sky.h"
#include "sailing/GameModels.h"
#include "scene/PlunderScene.h"
#include "ui/MessageBox.h"
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif

// How far ahead (battle units) the enemy looks for land.
static const int s_landLookahead = 300000;

// The joystick's axis (0 .. 0xffff, centred at 0x8000) puts the helm half over past these, hard over past these.
static const DWORD s_joyHalfLeft = 0x6000;
static const DWORD s_joyHardLeft = 0x3000;
static const DWORD s_joyHalfRight = 0xa000;
static const DWORD s_joyHardRight = 0xd000;

// The time of day (hhmm) the escape ranges are measured from: noon.
static const int s_noon = 1200;
// The gunners' reload rate in percent: the player's, with a gunner aboard; the enemy's base (less by difficulty).
static const int s_playerReloadRate = 100;
static const int s_gunnerReloadRate = 75;
static const int s_enemyReloadBase = 55;
// The enemy's sail spread in percent, under full sails and under battle sails.
static const int s_fullSailSpread = 100;
static const int s_battleSailSpread = 50;
// A captured ship is kept while the fleet has fewer ships than this.
static const int s_fleetCaptureLimit = 6;

// RunBattleShipAI's ranges, in battle units (in hundreds of them where the code divides first).
static const int s_fleeMinRange = 4000;                // a faster foe closer than this is fought, not fled
static const int s_fireMaxRangeHundreds = 6000;        // farther, a ship that would fire closes the range instead
static const int s_strikeRangeHundreds = 1500;         // a fleeing or striking flagship this close gives up
static const int s_escortedEscapeHundreds = 10000;     // a flagship with an escort slips away beyond this, less
                                                       // the time since a shot
static const int s_playerEscapeHundreds = 5000;        // the player slips away beyond this, less the same
static const int s_playerEscapeFiringHundreds = 5500;  // (beyond this while balls fly)
static const int s_screenMinRange = 200000;            // a merchant flagship keeps its escort between it and the foe
static const int s_screenMaxRange = 800000;            // beyond the first, and within the second or while reloading,
static const int s_screenLead = 100000;                // steering for the point this much beyond its escort
static const int s_screenMaxDistance = 1000000;
static const int s_ramRange = 50000;                   // an escort this close crashes alongside
static const int s_threatRange = 400000;               // an escort cuts off a foe this close to its flagship
static const int s_keepClearRange = 200000;            // and keeps this far from its own flagship

static __forceinline int HelmToward(int heading, int currentHeading)
{
    int helm = (heading - currentHeading) / ANGLE_DEGREES(5);
    if (helm < -2) {
        helm = -2;
    } else if (helm > 2) {
        helm = 2;
    }
    return helm;
}

// Late in the day a ship slips away at a shorter range (up to 1000, in hundreds of battle units).
static __forceinline int DuskEscapeBonus()
{
    int bonus = abs(s_noon - g_worldTimeOfDay) - 500;
    if (bonus < 0) {
        bonus = 0;
    } else if (bonus > 1000) {
        bonus = 1000;
    }
    return bonus;
}

// The range a PvP battle slips away past (2026-12-28): the original's player-escape threshold -- the escape
// hundreds (the wider firing hundreds while balls fly), less the time since a shot and the dusk bonus, in battle
// units (the original compares range/100 against the hundreds times two). The battle loop's shipDistance is the
// AI's range -- the same flagship-to-flagship rough distance -- so it compares against this directly.
int PvpEscapeRange()
{
    int hundreds = g_sidesFiring == 0 ? s_playerEscapeHundreds : s_playerEscapeFiringHundreds;
    return (hundreds - g_framesSinceCannonFire - DuskEscapeBonus()) * 200;
}

static __forceinline bool IsLandAhead(const BattleShip& ship, int heading)
{
    int x = SafeGetAxisAlignedDistance(heading, s_landLookahead) + ship.xPos;
    int y = SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, s_landLookahead) + ship.yPos;
    return IsLandAt(SceneX(x), SceneY(y));
}

// How badly the target lies for the broadside: its distance times the five-degree steps it is off the beam.
static __forceinline int BroadsideScore(const BattleShip& ship, const BattleShip& target)
{
    int dy = target.yPos - ship.yPos;
    int dx = target.xPos - ship.xPos;
    int distance = GetRoughDistanceFromComponents(dx, dy);
    int offBeam = abs(abs(GetHeadingFromVector(dx, dy) - ship.heading) - ANGLE_QUARTER_TURN);
    return (offBeam / ANGLE_DEGREES(5) + 1) * (distance / 100);
}

void MoveBattleShip(int side, int slot, bool playerSteered)
{
    g_activeGamepadPort = g_playerGamepadPorts[side];
    SceneModel* hull = g_battleHullModels[side][slot];
    BattleShip& ship = g_battleShips[side * BATTLE_SIDE_SLOTS + slot];
    hull->SetCottonSails(ship.upgrades >> 1 & 1);

    if (side == 0 || playerSteered) {
        int helm = ship.helm;
        ship.helm = (int)(GetInputAxis(INPUT_AXIS_X, "Battle") * 2);
        if (ship.helm != 0) {
            ship.steerHeading = 0;
        }
        if (ship.steerHeading != 0) {
            ship.helm = HelmToward(ship.steerHeading, ship.heading);
            if (ship.helm == 0) {
                ship.steerHeading = 0;
            }
        }
        PlayHelmSound(side, slot, helm, ship.helm);
        // The WinMM joystick, read only with g_joystickEnabled, which nothing sets. The modern build drops it: its pads
        // steer through GetInputAxis (the left stick), and an XInput pad is also WinMM's joystick 1.
#ifndef PIRATES_MODERN
        if (g_joystickEnabled != 0) {
            JOYINFOEX joystick = {sizeof(JOYINFOEX), JOY_RETURNALL};
            joyGetPosEx(JOYSTICKID1, &joystick);
            if (joystick.dwRpos < s_joyHalfLeft) {
                ship.helm = -1;
            }
            if (joystick.dwRpos < s_joyHardLeft) {
                ship.helm = -2;
            }
            if (joystick.dwRpos > s_joyHalfRight) {
                ship.helm = 1;
            }
            if (joystick.dwRpos > s_joyHardRight) {
                ship.helm = 2;
            }
            if (joystick.dwXpos < s_joyHalfLeft) {
                ship.helm = -1;
            }
            if (joystick.dwXpos < s_joyHardLeft) {
                ship.helm = -2;
            }
            if (joystick.dwXpos > s_joyHalfRight) {
                ship.helm = 1;
            }
            if (joystick.dwXpos > s_joyHardRight) {
                ship.helm = 2;
            }
        }
#endif
    }

    // The turn: the helm's rate (slower for a ship that turns heavily), eased in; drifting astern the ship falls off
    // the wind.
    ship.flags = ship.flags & ~BSF_Astern;
    int handling = g_shipTypes[ship.type].handling;
    int turnDivisor = handling + 1;
    if (turnDivisor < 4) {
        turnDivisor = 4;
    } else if (turnDivisor > 99) {
        turnDivisor = 99;
    }
    int turn = (ship.speed + 300) / turnDivisor * (ship.helm * ANGLE_DEGREES(5) / 10 / 100);
    if (ship.speed < 0) {
        turn = g_battleWindFromHeading - ship.heading > 0 ? -ANGLE_DEGREES(10) / 16 : ANGLE_DEGREES(10) / 16;
        ship.flags = ship.flags | BSF_Astern;
    } else if (!(ship.flags & BSF_FullSails) && ship.sailDamage < 100) {
        turn += (100 - ship.sailDamage) * turn / 200;
    }
#ifdef PIRATES_MODERN
    // The rate eases in, and the heading turns by it, over the frame's ticks.
    double ticks = g_battleTicks;
    BattleShipCarry& carry = g_battleShipCarry[side * BATTLE_SIDE_SLOTS + slot];
    double rateBefore = ship.turnRate + carry.turnRate;
    StepWithCarry(ship.turnRate, carry.turnRate,
                  (turn - rateBefore) * EaseOverFrame(1.0 / ((ship.sailDamage >= 100 ? 5 : 2) * 8), ticks));
    int turnRate = ship.turnRate;
    double rate = ship.turnRate + carry.turnRate;
    double turned = rate / 2 * ticks;
    if (ship.upgrades & SU_CopperPlating) {
        turned += rate / 3 * ticks;
    }
    StepWithCarry(ship.heading, carry.heading, turned);
#else
    int turnRate = ship.turnRate + (turn - ship.turnRate) / (ship.sailDamage >= 100 ? 5 : 2) / 8;
    ship.turnRate = turnRate;
    ship.heading += turnRate / 2;
    if (ship.upgrades & SU_CopperPlating) {
        ship.heading += turnRate / 3;
    }
#endif

    // The speed: the point of sail, the wind (more for a handy ship), less in a turn and with damage.
    int speed = GetPointOfSailSpeed(ship.heading, g_battleWindFromHeading, (eShipType)ship.type);
    if (speed >= 0) {
#ifdef PIRATES_DC
        // The original reads the handling of the type's low-tier row (type % 9); the Carrack and the Galleass their
        // own rows (2004: ROW).
        int kind = ship.type == ST_Carrack || ship.type == ST_Galleass ? ship.type : ship.type % SHIP_KINDS;
#else
        int kind = ship.type % SHIP_KINDS;
#endif
        speed = (g_windSpeed * speed / 12 * g_shipTypes[kind].handling + (14 - g_shipTypes[kind].handling) * speed) /
                14;
    }
    speed += abs(turnRate) * speed * -2 / ANGLE_DEGREES(5);
    if (speed < 0 && ship.helm != 0) {
#ifdef PIRATES_MODERN
        StepWithCarry(ship.heading, carry.heading, rate * ticks);
#else
        ship.heading += turnRate;
#endif
    }
    if (ship.speed > 0 && speed > 0) {
        speed = (133 - ship.hullDamage / 3 - ship.sailDamage) * speed / 133;
    }
#ifdef PIRATES_DC
    // The Galleass's oars: the light-air speed, tapered by the wind and faded by the hull's damage toward the wreck
    // point below; the sails' damage does not touch them. A wrecked hull is stopped below. The oars are hers only
    // with the fuller complement - twice her minimum crew.
    if (ship.type == ST_Galleass && ship.crewCount >= DcGalleassOarCrew()) {
        speed += DcGalleassRowSpeed(g_windSpeed, ship.hullDamage);
    }
#endif
    if (ship.hullDamage >= WRECK_DAMAGE) {
        speed /= 2;
    }
    if (speed < 0 && ship.helm == 0) {
        speed *= 3;
    }
    if (ship.flags & BSF_FullSails) {
        speed += speed / 2;
    }
    if (ship.upgrades & SU_CottonSails) {
        speed += speed / 4;
    }
    // The enemy's speed is tuned by the difficulty; the PvP puppet's is the peer's own ship's (its STATE carries it),
    // so it is not tuned here.
    if (side != 0 && !g_bPvpBattle) {
        if (speed > 300 && g_difficulty < DIF_Adventurer) {
            speed = (g_difficulty + 3) * (speed - 300) / 5 + 300;
        }
        if (speed > 0 && g_difficulty > DIF_Adventurer) {
            speed = (g_difficulty * 2 + 5) * speed / 10;
        }
    }
    if (ship.hullDamage >= WRECK_DAMAGE) {
        speed = 0;
    }
    speed += speed / 4;
#ifdef PIRATES_MODERN
    // The speed eases towards the new one and creeps the last of the way, a point a tick, over the frame's ticks;
    // never past it.
    {
        double gap = speed - (ship.speed + carry.speed);
        double change = gap * EaseOverFrame(1.0 / (handling * 16), ticks) + (gap > 0.0 ? ticks : gap < 0.0 ? -ticks : 0.0);
        if (gap > 0.0 ? change > gap : change < gap) {
            change = gap;
        }
        StepWithCarry(ship.speed, carry.speed, change);
    }
#else
    ship.speed += (speed - ship.speed) / handling / 16 + Sign(speed - ship.speed);
#endif

    // The move, slower while the ships are locked together; ahead only where there is no land, astern downwind.
#ifdef PIRATES_MODERN
    double step = (g_boardingCounter != 0 ? 3 : 10) / 8.0 * ticks;
    if (ship.speed > 0) {
        int x = ship.xPos;
        int y = ship.yPos;
        double carryX = carry.xPos;
        double carryY = carry.yPos;
        StepWithCarry(x, carryX, SafeGetAxisAlignedDistance(ship.heading, ship.speed) * step);
        StepWithCarry(y, carryY, SafeGetAxisAlignedDistance(ship.heading + ANGLE_QUARTER_TURN, ship.speed) * step);
        if (!IsLandAt(SceneX(x), SceneY(y))) {
            ship.xPos = x;
            ship.yPos = y;
            carry.xPos = carryX;
            carry.yPos = carryY;
        }
    } else {
        int wind = g_windFromHeading;
        StepWithCarry(ship.xPos, carry.xPos, SafeGetAxisAlignedDistance(wind, ship.speed) * step);
        StepWithCarry(ship.yPos, carry.yPos, SafeGetAxisAlignedDistance(wind + ANGLE_QUARTER_TURN, ship.speed) * step);
    }
#else
    int step = g_boardingCounter != 0 ? 3 : 10;
    if (ship.speed > 0) {
        int x = SafeGetAxisAlignedDistance(ship.heading, ship.speed) * step / 8 + ship.xPos;
        int y = SafeGetAxisAlignedDistance(ship.heading + ANGLE_QUARTER_TURN, ship.speed) * step / 8 + ship.yPos;
        if (!IsLandAt(SceneX(x), SceneY(y))) {
            ship.xPos = x;
            ship.yPos = y;
        }
    } else {
        int wind = g_windFromHeading;
        ship.xPos += SafeGetAxisAlignedDistance(wind, ship.speed) * step / 8;
        ship.yPos += SafeGetAxisAlignedDistance(wind + ANGLE_QUARTER_TURN, ship.speed) * step / 8;
    }
#endif

    // On a reef: now and then (more often for a big ship) a point of hull damage, up to 90 (60 for the enemy).
    int x = SceneX(ship.xPos);
    int y = SceneY(ship.yPos);
    int cellX = (x + 500) / 1000;
    int cellY = (y + 500) / 1000;
#ifdef PIRATES_BUGFIX
    // A ship sailed off the edge of the map reads outside the table: there is no reef there.
    if (cellX < 0 || cellY < 0 || cellX >= MAP_WIDTH || cellY >= MAP_HEIGHT
        || !(g_mapFlags[cellX * MAP_HEIGHT + cellY] & MF_Reef)) {
        return;
    }
#else
    if (!(g_mapFlags[cellX * MAP_HEIGHT + cellY] & MF_Reef)) {
        return;
    }
#endif
    if (GetRoughDistanceFromComponents(x - cellX * 1000, (y - cellY * 1000) * 4) >= 1000) {
        return;
    }
    int chance = 20 / (g_shipTypes[ship.type].size - 2);
#ifdef PIRATES_MODERN
    // One in `chance` a nominal tick.
    if (chance > 0 && !ChanceOverFrame(1.0 / chance, ticks)) {
        return;
    }
#else
    if (chance > 0 && rand() % chance != 0) {
        return;
    }
#endif
    if (ship.hullDamage < (side != 0 ? 60 : 90)) {
        ship.hullDamage++;
        if (side == 0 && ship.hullDamage % 20 == 1) {
            QueuePlaySound2D(S2D_ShipBattle_Crash, -1, -1, -1, NULL, -1.0f, -1);
            g_battleShips[slot].turnRate += rand() % 2 != 0 ? ANGLE_DEGREES(5) / 4 : -(ANGLE_DEGREES(5) / 4);
        }
    }
}

int FireCannon(int side, int slot, int x, int y)
{
    g_framesSinceCannonFire = 0;

    // The target: the foe that lies best for the broadside, one that is not a wreck if there is one.
    int target = -1;
    int best = INT_MAX;
    for (int candidate = 0; candidate < BATTLE_SIDE_SLOTS; candidate++) {
        const BattleShip& foe = g_battleShips[(1 - side) * BATTLE_SIDE_SLOTS + candidate];
        if ((foe.flags & BSF_InBattle) && foe.hullDamage < WRECK_DAMAGE) {
            int score = BroadsideScore(g_battleShips[side * BATTLE_SIDE_SLOTS + slot], foe);
            if (score < best) {
                target = candidate;
                best = score;
            }
        }
    }
    if (target == -1) {
        for (int candidate = 0; candidate < BATTLE_SIDE_SLOTS; candidate++) {
            const BattleShip& foe = g_battleShips[(1 - side) * BATTLE_SIDE_SLOTS + candidate];
            if (foe.flags & BSF_InBattle) {
                int score = BroadsideScore(g_battleShips[side * BATTLE_SIDE_SLOTS + slot], foe);
                if (score < best) {
                    target = candidate;
                    best = score;
                }
            }
        }
    }

    // Aim ahead of the target by its speed over the shot's flight.
    int index = side * BATTLE_SIDE_SLOTS + slot;
    BattleShip& ship = g_battleShips[index];
    const BattleShip& foe = g_battleShips[(1 - side) * BATTLE_SIDE_SLOTS + target];
    int foeX = foe.xPos;
    int foeY = foe.yPos;
    int dy = foeY - ship.yPos;
    int dx = foeX - ship.xPos;
    int lead = GetRoughDistanceFromComponents(dx, dy) * foe.speed / GetShotStep(ship.selectedShotType) / 8;
    int foeHeading = foe.heading;
    foeX += SafeGetAxisAlignedDistance(foeHeading, lead * 5);
    foeY += SafeGetAxisAlignedDistance(foeHeading + ANGLE_QUARTER_TURN, lead * 5);
    int leadY = SafeGetAxisAlignedDistance(foeHeading + ANGLE_QUARTER_TURN, lead * 10) + dy;
    int leadX = SafeGetAxisAlignedDistance(foeHeading, lead * 10) + dx;
    int aim = GetHeadingFromVector(leadX, leadY);

    // Never through a ship of the same side.
    const BattleShip& partner = g_battleShips[side * BATTLE_SIDE_SLOTS + (slot ^ 1)];
    if ((partner.flags & BSF_InBattle) &&
        abs(GetHeadingFromVector(partner.xPos - ship.xPos, partner.yPos - ship.yPos) - aim) < ANGLE_DEGREES(30)) {
        return -1;
    }
    // The guns are only aimed within so many five-degree steps of the beam (more for gunnery, fewer by difficulty).
    const signed char aimArcs[6] = {8, 5, 3, 2, 2, 2};
    if (abs(ANGLE_QUARTER_TURN - abs(ship.heading - aim)) >
        aimArcs[(g_playerSkill != PS_Gunnery) + g_difficulty] * ANGLE_DEGREES(5)) {
        aim = -1;
    }
    int bearing = GetHeadingFromVector(dx, dy);
    int range = GetRoughDistanceFromComponents(foeX - ship.xPos, foeY - ship.yPos);
    bearing -= ship.heading;
    bool firstShot = false;
    PlayBroadsideSound(&ship);

    int i;
    for (i = 0; g_cannonBalls[index * CANNONBALLS_PER_SHIP + i].xPos != 0;) {
        if (++i >= CANNONBALLS_PER_SHIP) {
            return -1;
        }
    }
    CannonBall& ball = g_cannonBalls[index * CANNONBALLS_PER_SHIP + i];
    if (ship.shotsRemainingInSalvo <= 0) {
        // A new broadside, from the side the target is on; the reload starts with it.
        firstShot = true;
        ship.shotsRemainingInSalvo = ship.cannonsLoaded / 2 - 1;
        ball.heading = Sign(bearing) * ANGLE_QUARTER_TURN + ship.heading;
        int reloadRate;
        if (side == 0) {
            reloadRate = (g_player.specialists & SP_Gunner) ? s_gunnerReloadRate : s_playerReloadRate;
        } else {
            reloadRate = (s_enemyReloadBase - g_difficulty * g_difficulty) * 2;
        }
        int crew = ship.crewCount;
        if (crew < 0) {
            crew = 0;
        }
        if (crew > ship.cannons * 4) {
            crew = ship.cannons * 4;
        }
        ship.reloadTimeLeft = ship.reloadTime = reloadRate * ship.cannons * 8 / (crew + 2);
#ifdef PIRATES_MODERN
        g_battleShipCarry[index].reloadTimeLeft = 0.0;
        // Cheat (cheats/CheatCommands.h): the player's guns are loaded again at once.
        if (side == 0 && g_bCheatNoReload) {
            ship.reloadTimeLeft = 0;
        }
#endif
    } else {
        // The rest of the broadside spreads, less with a sound hull and a good crew, less again with bronze cannon.
        ball.heading = Sign(bearing) * ANGLE_QUARTER_TURN + ship.heading;
        int steadiness = (150 - ship.hullDamage) * ship.maneuverability;
        int spread = (rand() % 11 - 5) * ANGLE_DEGREES(5) / (steadiness / 5 + 1);
        ball.heading += spread * ((ship.upgrades & SU_BronzeCannon) ? 10 : 20);
    }
    // Aimed at the target: always for the player, for the enemy by its crew and the difficulty.
    if ((side == 0 || rand() % 10 < ship.maneuverability - 2 + g_difficulty * 2) && aim != -1) {
        ball.heading = (rand() % 11 - 5) * ANGLE_DEGREES(5) / ((ship.upgrades & SU_BronzeCannon) ? 10 : 5) + aim;
    }
    if (x == -1) {
        ball.xPos = ship.xPos;
        ball.yPos = ship.yPos;
    } else {
        ball.xPos = x;
        ball.yPos = y;
    }

    // The flight: as long as the range, at least one unit and at most the shot's reach.
    int shotType = ship.selectedShotType;
    int maxRange = GetShotRange(ship, shotType) * SHOT_RANGE_UNIT;
    ball.altitude = 1000;
    if (range < SHOT_RANGE_UNIT) {
        range = SHOT_RANGE_UNIT;
    }
    if (range > maxRange) {
        range = maxRange;
    }
#ifdef PIRATES_MODERN
    if (g_battleShotSpeed > 1) {
        // The fast shot flies the original's distance, its spread included, in fewer frames. The original's ball
        // moves on all but two of its frames (the first and the landing), so it carries (frames - 2) steps; the fast
        // ball is given that distance in its own steps, and the two frames that do not move. Its flight is a whole
        // arc: none of the original's under-water start from the spread.
        int baseStep = GetBaseShotStep(shotType);
        int step = GetShotStep(shotType);
        int flight = range + (5 - rand() % 11 - 2) * baseStep;
        ball.maxProgress = ball.progress = (flight + step / 2) / step + 2;
        ball.hitState = -1;
    } else
#endif
    {
        ball.maxProgress = ball.progress = range / GetShotStep(shotType);
        ball.hitState = -1;
        ball.progress += 5 - rand() % 11;
    }
    ball.firedFromX = ball.xPos;
    ball.shotType = ship.selectedShotType;
    ball.firedFromY = ball.yPos;
    g_cannonBallModels[side][slot][i] = g_shotModels[ship.selectedShotType].Clone(0);
    if (firstShot) {
        PlayCannonBallSound(ship.selectedShotType, &g_cannonBallSounds[side][slot][i], g_cannonBallModels[side][slot][i]);
    }
#ifdef PIRATES_PVP
    // The PvP battle: a broadside the player started goes out as a FIRE packet. The peer's side spawns it from the
    // puppet at the player's ship and resolves the hits against it -- the damage is the victim's to decide
    // (NetSession.h). The peer's own packets come back the same way; this side's shots never write the puppet.
    if (g_bPvpBattle && side == 0 && firstShot) {
        static unsigned int s_pvpFireSeq = 0;
        NetShipState st;
        memset(&st, 0, sizeof st);
        st.x = ship.xPos;
        st.y = ship.yPos;
        st.heading = (unsigned int)ship.heading;
        st.speed = ship.speed;
        st.turn = ship.turnRate;
        st.rudder = ship.helm;
        st.tgthead = ship.steerHeading;
        st.guns = ship.cannons;
        st.crew = ship.crewCount;
        st.hull = ship.hullDamage;
        st.sail = ship.sailDamage;
        st.loaded = ship.cannonsLoaded;
        st.shot = ship.selectedShotType;
        st.flags = ship.flags;
        st.type = ship.type;
        Net_SendFire(++s_pvpFireSeq, &st);
    }
#endif
    return -1;
}

void CheckBattleShipsOnReef(int xLo, int yLo)
{
    for (int side = 0; side < BATTLE_SIDES; side++) {
        for (int slot = 0; slot < BATTLE_SIDE_SLOTS; slot++) {
            BattleShip& ship = g_battleShips[side * BATTLE_SIDE_SLOTS + slot];
            if (!(ship.flags & BSF_InBattle)) {
                continue;
            }
            int x = SceneX(ship.xPos);
            int y = SceneY(ship.yPos);
            // The player's ships are checked every 8th frame, the enemy's every 16th.
#ifdef PIRATES_MODERN
            // On the nominal ticks: checked when one of the frame's whole ticks (the frame numbers g_battleFrame
            // passed through) is one of them.
            {
                int shift = side != 0 ? 4 : 3;
                int first = g_battleFrame - g_battleWholeTicks + slot + side;
                int last = g_battleFrame - 1 + slot + side;
                if (g_battleWholeTicks <= 0 || (last >> shift) == ((first - 1) >> shift)) {
                    continue;
                }
            }
#else
            if (((g_battleFrame + slot + side) & (side != 0 ? 15 : 7)) != 0) {
                continue;
            }
#endif
            int reefX = xLo * 1000;
            int reefY = yLo * 1000;
            if (GetRoughDistanceFromComponents(x - reefX, (y - reefY) * (side == 0 ? 4 : 2)) >= (side != 0 ? 1000 : 500)) {
                continue;
            }
            if (side == 0) {
                int damage = rand1((slot != 0 ? 100 : 110) - ship.hullDamage);
                NiPoint3 position((float)x, (float)y, 0.0f);
#ifdef PIRATES_MODERN
                // Cheat (cheats/CheatCommands.h): the reef does not hole the player's ships.
                if (!g_bCheatInvulnerable) {
                    ship.hullDamage += damage / (10 - g_shipTypes[ship.type].size) / 2;
                }
#else
                ship.hullDamage += damage / (10 - g_shipTypes[ship.type].size) / 2;
#endif
                QueuePlayOrResume3D(&g_reefSound, S3D_ShipBattle_ReefHit, position, -1, -1, -1, -1, -1.0f, -1);
                if (slot == 0) {
                    g_battleShips[0].speed -= g_battleShips[0].speed / 4;
                }
                SpawnBattleEffect(ship.xPos, ship.yPos, 0, 0, 0, 0, BEK_Impact);
            } else {
                int heading = ship.heading;
                int turn = GetHeadingFromVector(reefX - x, reefY - y) - heading;
                if (abs(turn) < ANGLE_DEGREES(60)) {
                    ship.steerHeading = turn > 0 ? heading - ANGLE_DEGREES(45) : heading + ANGLE_DEGREES(45);
                }
            }
        }
    }
}

void ShowCrewOnDeck(SceneModel* model, int crewCount, int shipType)
{
    int most;
#ifdef PIRATES_DC
    switch (DcSharedShipKind(shipType)) {  // the Carrack's deck crew is the treasure galleon's (2004: helper C8)
#else
    switch (shipType % SHIP_KINDS) {
#endif
        case SC_VerySmall:
            most = 8;
            break;
        case SC_Sloop:
            most = 12;
            break;
        case SC_WarGalleon:
        case SC_TradeGalleon:
            most = 40;
            break;
        default:
            most = 31;
            break;
    }
    if (g_objectDetail == 0) {
        crewCount = 0;
    }
    int shown = crewCount / 4;
    if (shown < 0) {
        shown = 0;
    }
    if (shown > most) {
        shown = most;
    }
    ShowNumberedNodes(model->GetRoot(), "D_Crew_", sizeof("D_Crew_") - 1, 1, shown);
}

#ifdef PIRATES_MODERN
// A top pirate's ship with the Challenge Pack's tenacious top pirates on ([Challenge] TenaciousTopPirates): it never
// strikes its colours. Pirates never give up when boarded either, so the player has to win the duel.
static bool IsTenaciousTopPirate(const BattleShip& ship)
{
    return g_bTenaciousTopPirates && g_bRealShipBattle && (g_ships[ship.shipIndex].flags & SF_HasTopPirate) != 0;
}
#endif

int RunBattleShipAI(int side, int slot)
{
    if (g_difficulty != DIF_Apprentice && g_battleShips[side * BATTLE_SIDE_SLOTS + slot].nation == NAT_Pirate) {
        BattleTactic(BO_Even, BO_Even, BO_Even) = BT_Board;
    } else {
        BattleTactic(BO_Even, BO_Even, BO_Even) = BT_Fire;
    }
    int index = side * BATTLE_SIDE_SLOTS + slot;
    BattleShip& ship = g_battleShips[index];
    BattleShip& foe = g_battleShips[(1 - side) * BATTLE_SIDE_SLOTS];

    // How the ship compares with the foe's flagship (eBattleOdds).
    int foeSails = 100 - foe.sailDamage;
    int ownSails = 100 - ship.sailDamage;
    int sails = BO_Even;
    if (ownSails * 3 < foeSails * 2) {
        sails = BO_Worse;
    }
    if (foeSails * 3 < ownSails * 2) {
        sails = BO_Better;
    }
    int ownCrew = ship.maneuverability * ship.crewCount;
    int foeCrew = foe.maneuverability * foe.crewCount;
    int crew = BO_Even;
    if (ownCrew > foeCrew * 2) {
        crew = BO_Better;
    }
    if (foeCrew > ownCrew * 2) {
        crew = BO_Worse;
    }
    if (ship.nation == NAT_Pirate) {
        crew = BO_Better;
    }
    if (ship.nation >= NAT_Indian) {
        crew = BO_Worse;
    }
    // Only the guns there are crew to serve count.
    int ownGuns = ship.cannons;
    if (ownGuns < 0) {
        ownGuns = 0;
    }
    if (ownGuns > ship.crewCount / 2) {
        ownGuns = ship.crewCount / 2;
    }
    int foeGuns = foe.cannons;
    if (foeGuns < 0) {
        foeGuns = 0;
    }
    if (foeGuns > foe.crewCount / 2) {
        foeGuns = foe.crewCount / 2;
    }
    int guns = BO_Even;
    if (ownGuns * 2 > foeGuns * 3) {
        guns = BO_Better;
    }
    if (foeGuns * 2 > ownGuns * 3) {
        guns = BO_Worse;
    }

    int tactic = BattleTactic(sails, crew, guns);
    if (tactic == BT_Strike && ship.nation == NAT_Pirate) {
        tactic = BT_Fire;
    }
    if (tactic == BT_Fire && ship.cannons == 0) {
        tactic = BT_Flee;
    }
    int range = GetRoughDistanceFromComponents(foe.xPos - ship.xPos, foe.yPos - ship.yPos);
    // Outgunned and outmanned but too slow to get away: fight.
    if (guns == BO_Worse && crew == BO_Worse && sails == BO_Even && ship.speed < foe.speed && ship.cannons != 0) {
        tactic = BT_Fire;
    }
    if (ship.sailDamage >= WRECK_DAMAGE) {
        tactic = BT_Strike;
    }
    ship.selectedShotType = SHT_Round;
    if (g_gameFlags & GF_DebugMode) {
        switch (tactic) {
            case BT_Fire:
                g_textFormatter.AppendText(" Fire");
                ship.selectedShotType = foe.hullDamage <= foe.sailDamage;
                break;
            case BT_Board:
                g_textFormatter.AppendText(" Board");
                ship.selectedShotType = SHT_Grape;
                break;
            case BT_Flee:
                g_textFormatter.AppendText(" Flee");
                ship.selectedShotType = SHT_Chain;
                break;
            case BT_Strike:
                g_textFormatter.AppendText(" Strike");
                ship.selectedShotType = SHT_Grape;
                break;
            case BT_Escort:
                g_textFormatter.AppendText(" Escort");
                ship.selectedShotType = SHT_Chain;
                break;
        }
        g_textFormatter.AppendText("@NUM", ship.helm);
    }

    // Where the foe will be when the shot gets there, and whether the broadside bears on it.
    int lead = foe.speed * range / GetShotStep(ship.selectedShotType) / 8 * 10;
    int foeHeading = foe.heading;
    int leadY = SafeGetAxisAlignedDistance(foeHeading + ANGLE_QUARTER_TURN, lead) + (foe.yPos - ship.yPos);
    int leadX = SafeGetAxisAlignedDistance(foeHeading, lead) + (foe.xPos - ship.xPos);
    int aim = GetHeadingFromVector(leadX, leadY);
    int course = ship.heading;
    int turn = aim - ship.heading;
    int offBeam = abs(ANGLE_QUARTER_TURN - abs(turn));
    bool abeam = offBeam <= ANGLE_DEGREES(20);
    bool fire = false;
    if (ship.reloadTimeLeft == 0 && g_cannonBalls[index * CANNONBALLS_PER_SHIP].xPos == 0 && ship.cannons != 0 &&
        ship.crewCount != 0 && offBeam < ANGLE_DEGREES(30) / (ship.maneuverability + 1) &&
        ship.hullDamage < WRECK_DAMAGE) {
        fire = true;
    }
    ship.flags = ship.flags | BSF_FullSails;

    // Only the flagship flees or strikes, and not from a faster foe that is close.
    if (tactic == BT_Flee && range < s_fleeMinRange && foe.speed > ship.speed) {
        tactic = BT_Fire;
    } else if ((tactic == BT_Flee || tactic == BT_Strike) && slot != 0) {
        tactic = BT_Fire;
    }
    if (ship.crewCount == 0) {
        tactic = BT_Strike;
    } else if (tactic == BT_Fire && ship.hullDamage < foe.hullDamage &&
               range > (foe.cannons + 4) * GetShotRange(ship, SHT_Round) * SHOT_RANGE_UNIT / (ship.cannons + 4) &&
               !abeam) {
        tactic = BT_Board;
    }
    // An escort that is a warship fights.
    if (slot != 0 && tactic != BT_Board && g_shipTypes[ship.type].type != SR_Merchant) {
        tactic = BT_Fire;
    }
#ifdef PIRATES_MODERN
    // A tenacious top pirate whose sails are wrecked fights on with what guns he has (without any, he runs) instead of
    // hoisting the surrender flag; boarding and the duel are the only way to take him.
    bool tenacious = IsTenaciousTopPirate(ship);
    if (tenacious && tactic == BT_Strike) {
        tactic = ship.cannons != 0 ? BT_Fire : BT_Flee;
    }
#endif
    switch (tactic) {
        case BT_Fire: {
            // Round shot at the hull, chain shot at the sails, whichever is less damaged, more or less.
            int hullRoll = rand1(foe.hullDamage + 10);
            int sailRoll = rand1(foe.sailDamage + 10);
            ship.selectedShotType = hullRoll <= sailRoll;
            break;
        }
        case BT_Board:
            ship.selectedShotType = SHT_Grape;
            break;
        case BT_Flee:
        case BT_Escort:
            ship.selectedShotType = SHT_Chain;
            break;
        case BT_Strike:
            ship.selectedShotType = SHT_Round;
            g_battleHullModels[side][slot]->SetFlagTexture("surrender", -1);
            fire = false;
            break;
    }
    if (ship.selectedShotType == SHT_Chain && foe.sailDamage >= WRECK_DAMAGE) {
        ship.selectedShotType = SHT_Grape;
    }
    if (range > GetShotRange(ship, ship.selectedShotType) * SHOT_RANGE_UNIT) {
        ship.selectedShotType = SHT_Round;
    }
    if (ship.selectedShotType == SHT_Grape && !(ship.upgrades & SU_GrapeShot)) {
        ship.selectedShotType = SHT_Chain;
    }
    if (ship.selectedShotType == SHT_Chain && !(ship.upgrades & SU_ChainShot)) {
        ship.selectedShotType = SHT_Round;
    }
    if (range < g_nearestEnemyRange) {
        g_nearestEnemyRange = range;
    }

    if (tactic == BT_Fire || tactic == BT_Strike) {
        // Put the foe abeam; becalmed, the other way if this way is into the wind.
        course = turn > 0 ? aim - ANGLE_QUARTER_TURN : aim + ANGLE_QUARTER_TURN;
        int speed = ship.speed;
        if (speed < 100 &&
            (GetPointOfSailSpeed(course, g_battleWindFromHeading, (eShipType)ship.type) <= 0 ||
             (speed < 100 && abs(turn) > ANGLE_QUARTER_TURN &&
              GetPointOfSailSpeed((course - ship.heading) / 2 + ship.heading, g_battleWindFromHeading,
                                  (eShipType)ship.type) <= 0))) {
            course -= ANGLE_HALF_TURN;
        }
        if (range / 100 > s_fireMaxRangeHundreds) {
            // Close the range: board, or flee with the worse sails.
            tactic = (sails < BO_Even) + BT_Board;
        } else {
            ship.flags = ship.flags & ~BSF_FullSails;
        }
    }
    if (tactic == BT_Fire) {
        // Reloading while the foe's balls fly, with the better broadside and the wind behind: run at it.
        if ((g_sidesFiring & 1) && ship.cannons > foe.cannons && ship.reloadTimeLeft > 30 && ship.sailDamage < 50 &&
            abs(g_battleWindFromHeading - aim) < ANGLE_DEGREES(45)) {
            course = aim;
        }
    } else if (tactic == BT_Board) {
        course = aim;
    } else if ((tactic == BT_Flee || tactic == BT_Strike) && g_sidesFiring == 0) {
        int wind = g_battleWindFromHeading;
        course = aim - ANGLE_HALF_TURN;
        // A bigger ship than the foe runs across the wind rather than before it.
        if (abs(wind - course) < ANGLE_QUARTER_TURN && g_shipTypes[ship.type].size > g_shipTypes[foe.type].size) {
            course = Sign(course - wind) * ANGLE_QUARTER_TURN + wind;
        }
        int rangeHundreds = range / 100;
        if (slot == 0) {
#ifdef PIRATES_MODERN
            // A tenacious top pirate on the run does not strike when the player closes in.
            if (!tenacious && rangeHundreds < s_strikeRangeHundreds && ship.hullDamage < WRECK_DAMAGE) {
#else
            if (rangeHundreds < s_strikeRangeHundreds && ship.hullDamage < WRECK_DAMAGE) {
#endif
                QueuePlaySound2D(S2D_ShipBattle_Cheer, -1, -1, -1, NULL, -1.0f, -1);
                g_textFormatter.SetText("As your ship approaches, the enemy strikes her colors. ");
                int shipIndex = ship.shipIndex;
                switch (g_ships[shipIndex].stock.normal.gold / 500) {
                    case 0:
                        g_textFormatter.AppendText("A shiny stack of gold and plunder are yours for the taking!\n");
                        break;
                    case 1:
                        g_textFormatter.AppendText("A pretty pile of gold and plunder are yours for the taking!\n");
                        break;
                    default:
                        g_textFormatter.AppendText("A wealth in gold and plunder are yours for the taking!\n");
                        break;
                }
                WordWrap(32, 0);
                int answer;
                if (!g_bRealShipBattle) {
                    g_textFormatter.AppendText("Play again?\n Arghh, No.\n OK, Sail Ho!\n");
                    answer = ShowMessageBox(178, 54, "plunder.pcx", 0, (unsigned long)-1, NULL, NULL, -1, 0, 0);
                } else {
                    if (g_ships[shipIndex].nation < NAT_Pirate) {
                        BeginPlunderScene(IsRichPrize(shipIndex) + PS_SURRENDER, ship.nation, false);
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
                    answer = ShowMessageBox(g_hudWidth / 16, g_hudHeight / 16, g_emptyText, 0,
                                                   (unsigned long)-1, DrawPlunderScene, NULL, -1, 0, 0);
                    EndPlunderScene();
                }
                g_shipBattleOutcome = SBO_EnemySurrendered;
                g_battleEndCode = answer == 1 ? BEC_PlayAgain : BEC_Quit;
            }
            // Battle ships are zeroed before a battle, so slot 1's type is never ST_None: the escorted range always
            // applies.
            int escapeRange = (g_battleShips[side * BATTLE_SIDE_SLOTS + 1].type != ST_None ? s_escortedEscapeHundreds
                                                                                            : 0) -
                              (g_framesSinceCannonFire + DuskEscapeBonus()) * 2;
            if (ship.hullDamage < WRECK_DAMAGE && rangeHundreds > escapeRange) {
                g_textFormatter.SetText("As the range increases the enemy ship slips away into the gathering dusk.\n");
                WordWrap(32, 0);
                if (!g_bRealShipBattle) {
                    g_textFormatter.AppendText("Play again?\n Arghh, No.\n OK, Sail Ho!\n");
                }
                g_battleEndCode = ShowMessageBox(g_hudWidth / 4, g_hudHeight / 8 + 1, "snap", 0,
                                                        (unsigned long)-1, NULL, NULL, -1, 0, 0) == 1
                                      ? BEC_PlayAgain
                                      : BEC_Quit;
                g_shipBattleOutcome = SBO_Draw;
            }
        }
    }

    // The player slips away when the range has grown long enough, the longer the more recently a gun was fired.
    if (g_shipBattleOutcome != SBO_Draw && ship.hullDamage < WRECK_DAMAGE && slot == 0 &&
        range / 100 > (s_playerEscapeHundreds - g_framesSinceCannonFire - DuskEscapeBonus()) * 2 &&
        (g_sidesFiring == 0 ||
         range / 100 > (s_playerEscapeFiringHundreds - g_framesSinceCannonFire - DuskEscapeBonus()) * 2)) {
        g_textFormatter.SetText("As the range increases your ship slips away into the gathering dusk.\n");
        WordWrap(32, 0);
        if (!g_bRealShipBattle) {
            g_textFormatter.AppendText("Play again?\n Arghh, No.\n OK, Sail Ho!\n");
        }
        g_battleEndCode = ShowMessageBox(g_hudWidth / 4, g_hudHeight / 8 + 1, "snap", 0,
                                                (unsigned long)-1, NULL, NULL, -1, 0, 0) == 1
                              ? BEC_PlayAgain
                              : BEC_Quit;
        g_shipBattleOutcome = SBO_Draw;
    }

    if (slot == 0) {
        // A merchant flagship with a warship escort keeps the escort between itself and the foe.
        const BattleShip& escort = g_battleShips[side * BATTLE_SIDE_SLOTS + 1];
        if ((escort.flags & BSF_InBattle) && range > s_screenMinRange && ship.nation == escort.nation &&
            (range < s_screenMaxRange || ship.reloadTimeLeft != 0) &&
            g_shipTypes[ship.type].type == SR_Merchant &&
#ifdef PIRATES_MODERN
            // Gameplay fix: the original reads the escort's type at side + 1, the player's empty slot 2 (always type
            // 0), so the escort never covers; the fix reads the escort's.
            g_shipTypes[(IsFixEnabled(FIX_MerchantEscort) ? escort : g_battleShips[side + 1]).type].type !=
                SR_Merchant) {
#else
            g_shipTypes[g_battleShips[side + 1].type].type != SR_Merchant) {
#endif
            int fromFoe = GetHeadingFromVector(foe.xPos - escort.xPos, foe.yPos - escort.yPos);
            int distance = range + s_screenLead;
            if (distance < 0) {
                distance = 0;
            } else if (distance > s_screenMaxDistance) {
                distance = s_screenMaxDistance;
            }
            int awayX = ship.xPos - SafeGetAxisAlignedDistance(fromFoe, distance);
            int awayY = ship.yPos - SafeGetAxisAlignedDistance(fromFoe + ANGLE_QUARTER_TURN, distance);
            course = GetHeadingFromVector(SafeGetAxisAlignedDistance(ship.heading, s_screenLead) + awayX - ship.xPos,
                                          SafeGetAxisAlignedDistance(ship.heading + ANGLE_QUARTER_TURN, s_screenLead) +
                                              awayY - ship.yPos);
            if (abs(course - ship.heading) < ANGLE_DEGREES(30)) {
                ship.flags = ship.flags | BSF_FullSails;
            } else {
                ship.flags = ship.flags & ~BSF_FullSails;
            }
        }
    } else if (g_shipTypes[ship.type].type != SR_Merchant ||
               (range < s_ramRange && ship.hullDamage < WRECK_DAMAGE)) {
        // An escort: cuts the foe off while it comes for the flagship, else keeps between them while reloading; it
        // keeps clear of the flagship, and rams the foe when it gets close.
        const BattleShip& flagship = g_battleShips[side * BATTLE_SIDE_SLOTS];
        int foeX = foe.xPos;
        int foeY = foe.yPos;
        int threat = GetRoughDistanceFromComponents(foeX - flagship.xPos, foeY - flagship.yPos);
        if ((threat < s_threatRange || threat < range) && ship.nation == flagship.nation &&
            (flagship.flags & BSF_InBattle)) {
            int half = range / 2;
            int y = SafeGetAxisAlignedDistance(foe.heading + ANGLE_QUARTER_TURN, half) + (foeY - ship.yPos);
            course = GetHeadingFromVector(SafeGetAxisAlignedDistance(foe.heading, half) + (foeX - ship.xPos), y);
            if (abs(course - ship.heading) < ANGLE_DEGREES(30)) {
                ship.flags = ship.flags | BSF_FullSails;
            } else {
                ship.flags = ship.flags & ~BSF_FullSails;
            }
        } else if (tactic != BT_Board && ship.reloadTimeLeft != 0) {
            course = GetHeadingFromVector((foeX + flagship.xPos) / 2 - ship.xPos, (flagship.yPos + foeY) / 2 - ship.yPos);
            tactic = BT_Escort;
            ship.flags = ship.flags & ~BSF_FullSails;
        }
        if (flagship.flags & BSF_InBattle) {
            int dx = flagship.xPos - ship.xPos;
            int dy = flagship.yPos - ship.yPos;
            if (GetRoughDistanceFromComponents(dx, dy) < s_keepClearRange) {
                int heading = ship.heading;
                int bearing = GetHeadingFromVector(dx, dy) - heading;
                if (abs(bearing) < ANGLE_DEGREES(45)) {
                    course = heading + (bearing >= 0 ? -ANGLE_DEGREES(45) : ANGLE_DEGREES(45));
                }
            }
        }

        if (range < s_ramRange && ship.hullDamage < WRECK_DAMAGE && foe.hullDamage < WRECK_DAMAGE) {
            QueuePlaySound2D(S2D_ShipBattle_Crash, -1, -1, -1, NULL, -1.0f, -1);
            if (ship.nation == g_battleShips[side * BATTLE_SIDE_SLOTS + 1 - slot].nation) {
                g_textFormatter.SetText("The enemy escort ship crashes alongside.\nYou grab your sword to repel boarders!\n");
            } else {
                g_textFormatter.SetText("The enemy warship crashes alongside.\nYou grab your sword to repel boarders!\n");
            }
            if (ship.nation > NAT_Pirate) {
                g_textFormatter.SetText("The enemy vessel is crushed in a violent collision!\n");
            }
            ShowMessageBox(g_hudWidth / 4, g_hudHeight / 16 + 1, "snap", 0, (unsigned long)-1, NULL, NULL,
                                  -1, 0, 0);
            if (ship.nation > NAT_Pirate) {
                ship.hullDamage = WRECK_DAMAGE + 1;
            } else {
                // The crews fight it out.
                g_bKeepBattleModels = 1;
                EndBattleScene();
                g_bKeepBattleModels = 0;
                switch (ship.nation) {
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
                const struct Ship& rammer = g_ships[ship.shipIndex];
                if (rammer.flags & SF_HasTopPirate) {
                    villain = rammer.stock.topPirate.topPirateOwner;
                    int quest = g_topPirates[villain].villainQuestIndex;
                    if (quest > 0) {
                        g_enemySpecialMove = (eDuelingSkill)g_villainQuests[quest].specialMove;
                        int questVillain = g_villainQuests[quest].villain;
                        if (questVillain >= V_Mendoza) {
                            g_textFormatter.SetText("@EVILNAME's crew", g_evilNames[questVillain - V_Mendoza]);
                        } else if (questVillain >= V_Chatterly) {
                            g_textFormatter.SetText("Mr. @NPCNAME's crew", g_criminalNames[questVillain - V_Chatterly]);
                        } else {
                            g_textFormatter.SetText("@TOP10's crew", g_topPirateNames[villain]);
                        }
                    }
                } else if (rammer.missionIndex > 0 && g_missions[rammer.missionIndex].villainQuestIndex > 0) {
                    return -2;
                }
                int stage = 0;
                if (g_player.nShips > 1) {
                    stage = rand() % 2 + 1;
                }
                DuelOutcome outcome;
#ifdef PIRATES_DC
                g_dcBoardingPlatformDuel = IsDcEnabled(DC_BoardingPlatform) && (g_ships[0].upgrades & (1 << DC_UPGRADE_BOARDING_PLATFORM));
#endif
                const DuelOutcome* fought =
#ifdef PIRATES_DC
                    Duel(stage, &outcome, g_battleShips[0].crewCount, g_battleShips[0].maneuverability, DcBoardingEnemyCrew(ship.crewCount),
                         ship.maneuverability + 1, ship.nation, (eVillain)villain, g_battleEnemyShip, NULL, NULL);
#else
                    Duel(stage, &outcome, g_battleShips[0].crewCount, g_battleShips[0].maneuverability, ship.crewCount,
                         ship.maneuverability + 1, ship.nation, (eVillain)villain, g_battleEnemyShip, NULL, NULL);
#endif
                int result = fought->wonLost;
#ifdef PIRATES_DC
                g_dcBoardingPlatformDuel = false;
#endif
                int playerCrew = fought->playerCrew;
                int enemyCrew = fought->enemyCrew;
                if (g_bQuitting) {
                    return -1;
                }
                g_battleShips[0].crewCount = playerCrew;
                ship.crewCount = enemyCrew;
                if (result == DO_Lost) {
                    if (g_player.nShips > 1 && playerCrew > 1) {
                        g_shipBattleOutcome = SBO_PlayerShipSunk;
                    } else {
                        g_shipBattleOutcome = SBO_MaroonedOrImprisoned;
                    }
                    EndBattleScene();
                    return -1;
                }

                // Won: the ship is taken (kept if the fleet has room) and its cargo divided.
                bool kept = false;
                if (g_player.nShips < s_fleetCaptureLimit) {
                    kept = CaptureShip(ship.shipIndex);
                }
                int fleetSize = g_player.nShips;
                int prices[GOOD_TYPE_COUNT] = {0, 0, 0, 0, 0, 0, 0};
                int stock[GOOD_TYPE_COUNT];
                const struct Ship& prize = g_ships[ship.shipIndex];
                const short* cargo = &prize.stock.normal.gold;
                for (int i = 0; i < GOOD_TYPE_COUNT; i++) {
                    stock[i] = cargo[i];
                }
                stock[GT_Cannons] = prize.cannon;
                ShowCapturedLootScreen(1, stock, prices, g_hudHeight / 8, -1, fleetSize - 1, kept);
                const struct Ship& taken = g_ships[ship.shipIndex];
                if (taken.flags & SF_HasTopPirate) {
                    int topPirate = taken.stock.topPirate.topPirateOwner;
                    g_topPirates[topPirate].goldPlundered = 0;
                    AddLogEvent(LE_PlayerDefeatedTopPirate, topPirate, 0, 0);
                    ShowDefeatedTopPirateAnimation(topPirate);
                    if (g_topPirates[topPirate].flags & TPF_HasVillainQuest) {
                        g_villainQuests[g_topPirates[topPirate].villainQuestIndex].type = 0;
                    }
                }
                if (g_player.nShips == fleetSize) {
                    ship.flags = ship.flags & ~BSF_InBattle;
                } else {
                    ship.hullDamage = WRECK_DAMAGE + 1;
                }
                EndShipGroupMission(ship.shipIndex, MS_ShipDestroyed);
                BeginBattleScene();
            }
        }
    }

    // Bear away from the wind until the ship makes way (unless the broadside already bears at speed).
    int sailSpeed = GetPointOfSailSpeed(course, g_battleWindFromHeading, (eShipType)ship.type);
    while (sailSpeed <= 100) {
        if ((tactic == BT_Fire || tactic == BT_Board) && ship.speed >= 200 && abeam) {
            break;
        }
        if (course == g_battleWindFromHeading) {
            break;
        }
        course += Sign(course - g_battleWindFromHeading) * ANGLE_DEGREES(30);
        sailSpeed = GetPointOfSailSpeed(course, g_battleWindFromHeading, (eShipType)ship.type);
    }
    // Land ahead: the nearest clear heading either side that is not too close to the wind.
    bool avoidingLand = false;
    if (IsLandAhead(ship, course + ANGLE_DEGREES(10)) || IsLandAhead(ship, course - ANGLE_DEGREES(10))) {
        int change = 0;
        for (int angle = ANGLE_DEGREES(10); angle <= ANGLE_DEGREES(120); angle += ANGLE_DEGREES(10)) {
            if (abs(course + angle - g_battleWindFromHeading) > ANGLE_DEGREES(45) &&
                !IsLandAhead(ship, course + angle)) {
                change = angle + ANGLE_DEGREES(10);
            }
            if (abs(course - angle - g_battleWindFromHeading) > ANGLE_DEGREES(45) &&
                !IsLandAhead(ship, course - angle)) {
                change = -angle - ANGLE_DEGREES(10);
            }
            if (change != 0) {
                break;
            }
        }
        avoidingLand = true;
        course += change;
    }

    // The helm: towards the course; a big ship, or one with torn sails, under full sails wears round rather than tack.
    int windSide = Sign(ship.heading - g_battleWindFromHeading);
    if (windSide != Sign(course - g_battleWindFromHeading) && (ship.flags & BSF_FullSails) &&
        (g_shipTypes[ship.type].size >= 8 || ship.sailDamage >= 50) &&
        !(tactic == BT_Fire && ship.speed >= 200 && abeam)) {
        ship.helm = windSide > 0 ? 2 : -2;
    } else {
        ship.helm = HelmToward(course, ship.heading);
    }
    if (avoidingLand) {
        ship.helm *= 2;
    }
    if (ship.crewCount == 0) {
        ship.helm = 0;
    }
#ifdef PIRATES_MODERN
    // A point of spread a nominal tick.
    BattleShipCarry& carry = g_battleShipCarry[index];
    if (ship.flags & BSF_FullSails) {
        if (ship.sailChangeLeft < s_fullSailSpread) {
            StepWithCarry(ship.sailChangeLeft, carry.sailChangeLeft, g_battleTicks);
            if (ship.sailChangeLeft > s_fullSailSpread) {
                ship.sailChangeLeft = s_fullSailSpread;
            }
        }
    } else if (ship.sailChangeLeft > s_battleSailSpread) {
        StepWithCarry(ship.sailChangeLeft, carry.sailChangeLeft, -g_battleTicks);
        if (ship.sailChangeLeft < s_battleSailSpread) {
            ship.sailChangeLeft = s_battleSailSpread;
        }
    }
#else
    if (ship.flags & BSF_FullSails) {
        if (ship.sailChangeLeft < s_fullSailSpread) {
            ship.sailChangeLeft++;
        }
    } else if (ship.sailChangeLeft > s_battleSailSpread) {
        ship.sailChangeLeft--;
    }
#endif
    if (fire) {
        FireCannon(side, slot, -1, -1);
    }
    return tactic;
}
