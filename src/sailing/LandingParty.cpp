#include "sailing/LandingParty.h"
#include "dc/DcWorld.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <NiPoint3.h>

#include "audio/AudioControl.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "core/Angles.h"
#include "core/MathUtil.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "duel/Duel.h"
#include "game/Challenge.h"
#include "game/CityQueries.h"
#include "game/CrewAllocation.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "land/LandBattleLoop.h"
#include "quest/MapFeatures.h"
#include "quest/Missions.h"
#include "quest/VillainQuests.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/Sky.h"
#include "sailing/SailingLoop.h"
#include "scene/CrewModels.h"
#include "scene/MaroonAndPrison.h"
#include "scene/WeddingAndLostCity.h"
#include "terrain/LandscapeConfig.h"
#include "terrain/Terrain.h"
#include "ui/MessageBox.h"

static const int s_landingPartySize = sizeof(g_landingParty.memberKind) / sizeof(g_landingParty.memberKind[0]);
static const int s_mapQuestCount = sizeof(g_mapQuests) / sizeof(g_mapQuests[0]);
static const int s_landingPartyTurn = ANGLE_DEGREES(30);  // off the flagship's heading
// Without land right ahead the first member steps back towards the flagship, up to this far.
static const int s_landingBackStep = 15625;
static const int s_landingBackStepCount = 15;
static const int s_landingBackLimit = 2000;
static const int s_sceneryShown = 100;

bool IsLandingPartyOnLand()
{
    if ((int)g_pLandscapeManager->GetGroundHeight(true, (float)(g_landingParty.xPosHi[0] / HI_PER_MED),
                                                      (float)(g_landingParty.yPosHi[0] / HI_PER_MED),
                                                      true) > 0
        && !g_pLandscapeManager->IsSurfaceTypeAt((float)(g_landingParty.xPosHi[0] / HI_PER_MED),
                                                    (float)(g_landingParty.yPosHi[0] / HI_PER_MED),
                                                    g_noLandingSurfaceTypes, true)) {
        return true;
    }
    return false;
}

bool PlaceLandingParty()
{
    int speed = g_ships[0].speed;
    int scale = g_mapViewScale;
    memset(&g_landingParty, 0, sizeof(g_landingParty));
    for (int i = 0; i < s_landingPartySize; i++) {
        g_landingParty.memberKind[i] = i == 0 ? LPK_Captain : (i % 3 == 1 ? LPK_Digger : LPK_Crewman);
        if (i == 0) {
            int ahead = scale * HI_PER_LO / 2 / 3;
            g_landingParty.xPosHi[0] = SafeGetAxisAlignedDistance(g_ships[0].heading, ahead) + g_ships[0].xPosHi;
            g_landingParty.yPosHi[0] =
                SafeGetAxisAlignedDistance(g_ships[0].heading + ANGLE_QUARTER_TURN, ahead) + g_ships[0].yPosHi;
        }
#ifdef PIRATES_MODERN
        g_landingParty.xPosHi[i] +=
            SafeGetAxisAlignedDistance(g_ships[0].heading, speed) * (int)g_worldRate * scale * 5 / 4 / 30;
        g_landingParty.yPosHi[i] +=
            SafeGetAxisAlignedDistance(g_ships[0].heading + ANGLE_QUARTER_TURN, speed) * (int)g_worldRate * scale * 5 / 4
            / 30;
#else
        g_landingParty.xPosHi[i] +=
            SafeGetAxisAlignedDistance(g_ships[0].heading, speed) * g_worldRate * scale * 5 / 4 / 30;
        g_landingParty.yPosHi[i] +=
            SafeGetAxisAlignedDistance(g_ships[0].heading + ANGLE_QUARTER_TURN, speed) * g_worldRate * scale * 5 / 4
            / 30;
#endif
        g_landingParty.groundHeight[i] = 0;
        g_landingParty.heading[i] = g_ships[0].heading + s_landingPartyTurn;
    }
    int backed;
    for (backed = 0; !IsLandingPartyOnLand() && backed < s_landingBackLimit; backed += s_landingBackStepCount) {
        g_landingParty.xPosHi[0] -= SafeGetAxisAlignedDistance(g_ships[0].heading, s_landingBackStep);
        g_landingParty.yPosHi[0] -=
            SafeGetAxisAlignedDistance(g_ships[0].heading + ANGLE_QUARTER_TURN, s_landingBackStep);
    }
#ifdef PIRATES_MODERN
    // Gameplay fix: the original fails after one step back already, so the others below never move; the fix fails
    // only when no land was found within the limit, and the others then follow the first back.
    if (backed >= (IsFixEnabled(FIX_LandingPartyBackUp) ? s_landingBackLimit : s_landingBackStepCount)) {
        return false;
    }
#else
    // One step back already fails, so the others below never move.
    if (backed >= s_landingBackStepCount) {
        return false;
    }
#endif
    for (int i = 1; i < s_landingPartySize; i++) {
        g_landingParty.xPosHi[i] -= SafeGetAxisAlignedDistance(g_ships[0].heading, backed * HI_PER_MED);
        g_landingParty.yPosHi[i] -=
            SafeGetAxisAlignedDistance(g_ships[0].heading + ANGLE_QUARTER_TURN, backed * HI_PER_MED);
    }
    return true;
}

void HideSceneryNearLandmark(int row, int column)
{
    LandScenery& scenery = g_landScenery[row][column];
    int cellX = (int)((g_landSceneryOriginX + scenery.x) * 1e-6f);
    int cellY = (int)((g_landSceneryOriginY + scenery.y) * 1e-6f);
    int nearest = INT_MAX;
    int nearestX = 0;
    int nearestY = 0;
    for (unsigned int i = 0; i < 4; i++) {
        int x = cellX + i % 2;
        int y = i / 2 + cellY;
        signed char feature = g_featureMap[x * MAP_HEIGHT + y];
        if (feature != MFE_Uncharted && feature != MFE_None) {
            int distance = GetRoundedDistance((g_landSceneryOriginX + scenery.x) * 0.001f - x * MED_PER_LO,
                                              (g_landSceneryOriginY + scenery.y) * 0.001f - y * MED_PER_LO);
            if (distance < nearest) {
                nearest = distance;
                nearestX = x;
                nearestY = y;
            }
        }
    }
    int radius;
    switch (g_featureMap[nearestX * MAP_HEIGHT + nearestY]) {
    case MFE_IncaTemple:
        radius = 1333;
        break;
    case MFE_Geyser:
    case MFE_StoneHead:
        radius = 250;
        break;
    case MFE_TotemPole:
        radius = 333;
        break;
    default:
        radius = 500;
        break;
    }
    if (nearest < radius) {
        scenery.opacity = 0;
    } else if (nearest >= radius * 2) {
        scenery.opacity = s_sceneryShown;
    } else if ((float)(nearest - radius) / radius > 0.5f) {
        scenery.opacity = s_sceneryShown;
    } else {
        scenery.opacity = 0;
    }
}

bool IsNearLandmark(int xPosHi, int yPosHi, int* headingFromLandmark)
{
    int cellX = xPosHi / HI_PER_LO;
    int cellY = yPosHi / HI_PER_LO;
    int nearestX = 0;
    int nearestY = 0;
    int nearest = INT_MAX;
    for (unsigned int i = 0; i < 4; i++) {
        int y = i / 2 + cellY;
        int x = i % 2 + cellX;
        signed char feature = g_featureMap[x * MAP_HEIGHT + y];
        if (feature != MFE_Uncharted && feature != MFE_None) {
            int distance = GetRoundedDistance(xPosHi / HI_PER_MED - x * MED_PER_LO,
                                              yPosHi / HI_PER_MED - y * MED_PER_LO);
            if (distance < nearest) {
                nearest = distance;
                nearestX = x;
                nearestY = y;
            }
        }
    }
    int radius = 0;
    if (g_featureMap[nearestX * MAP_HEIGHT + nearestY] == MFE_TreasureX) {
        for (int quest = 0; quest < s_mapQuestCount; quest++) {
            if (g_mapQuests[quest].xPosLo == nearestX && g_mapQuests[quest].yPosLo == nearestY) {
                if (!(g_mapQuests[quest].flags & MQF_Found)) {
                    radius = 0;
                } else {
                    switch (quest) {
                    case MQ_BuriedTreasure:
                    case MQ_LostRelative:
                    case MQ_LostCity:
                        radius = 200;
                        break;
                    case MQ_MontalbansHideout:
                        radius = 750;
                        break;
                    default:
                        radius = 1000;
                        break;
                    }
                }
            }
        }
    } else {
        switch (g_featureMap[nearestX * MAP_HEIGHT + nearestY]) {
        case MFE_TreasureX:
            radius = 1000;
            break;
        case MFE_TreasureTemple:
            radius = 333;
            break;
        case MFE_IncaTemple:
            radius = 425;
            break;
        case MFE_DesertedCabin1:
        case MFE_DesertedCabin2:
        case MFE_PalmTrees:
        case MFE_TotemPole:
            radius = 250;
            break;
        case MFE_ArchRock:
            radius = 408;
            break;
        case MFE_StoneHead:
            radius = 166;
            break;
        default:
            radius = 200;
            break;
        }
    }
    *headingFromLandmark = GetHeadingFromVector(xPosHi / HI_PER_MED - nearestX * MED_PER_LO,
                                                yPosHi / HI_PER_MED - nearestY * MED_PER_LO);
    return nearest <= radius;
}

// The scenery grid: 41 x 41 places 300000 hi units apart, centred on its origin; it moves with the party once the
// party is more than one place from the origin.
static const int s_sceneryGridSize = sizeof(g_landScenery) / sizeof(g_landScenery[0]);
static const int s_sceneryGridLast = s_sceneryGridSize - 1;
static const int s_sceneryGridCentre = s_sceneryGridSize / 2;
static const int s_sceneryPlaceSpacing = 300000;
// A place gets a piece of scenery where the ground within 100 units of it is above the sea and no more than 300
// uneven, as often as the canopy is dense there, and then one time in two.
static const int s_sceneryKinds = 10;
static const int s_sceneryMinSize = 85;
static const int s_scenerySizes = 30;
static const int s_sceneryDegree = ANGLE_DEGREES(1);

void UpdateLandScenery()
{
    float dx = g_landingParty.xPosHi[0] - g_landSceneryOriginX;
    if ((int)dx >= -s_sceneryPlaceSpacing && (int)dx <= s_sceneryPlaceSpacing) {
        if ((int)(g_landingParty.yPosHi[0] - g_landSceneryOriginY) >= -s_sceneryPlaceSpacing
            && (int)(g_landingParty.yPosHi[0] - g_landSceneryOriginY) <= s_sceneryPlaceSpacing) {
            return;
        }
    }
    float x = (float)g_landingParty.xPosHi[0];
    float y = (float)g_landingParty.yPosHi[0];
    float dy = y - g_landSceneryOriginY;
    int shiftX = (int)(dx * (1.0f / s_sceneryPlaceSpacing));
    int shiftY = (int)(dy * (1.0f / s_sceneryPlaceSpacing));
    // The places that stay keep their scenery, moved to the new origin; the others (fresh) get new scenery. Each
    // axis is walked away from the move, so that no place is overwritten before it is read.
    unsigned char fresh[s_sceneryGridSize][s_sceneryGridSize];
    memset(fresh, 1, sizeof(fresh));
    for (int i = shiftX >= 0 ? 0 : s_sceneryGridLast; shiftX < 0 ? i >= 0 : i < s_sceneryGridSize;
         i += shiftX >= 0 ? 1 : -1) {
        int toI = i - shiftX;
        if (toI < 0 || toI > s_sceneryGridLast) {
            continue;
        }
        for (int j = shiftY >= 0 ? 0 : s_sceneryGridLast; shiftY < 0 ? j >= 0 : j < s_sceneryGridSize;
             j += shiftY >= 0 ? 1 : -1) {
            int toJ = j - shiftY;
            if (toJ < 0 || toJ > s_sceneryGridLast) {
                continue;
            }
            fresh[toI][toJ] = 0;
            LandScenery& from = g_landScenery[i][j];
            LandScenery& to = g_landScenery[toI][toJ];
            if (from.x == NiPoint3::ZERO.x && from.y == NiPoint3::ZERO.y && from.z == NiPoint3::ZERO.z) {
                to.x = NiPoint3::ZERO.x;
                to.y = NiPoint3::ZERO.y;
                to.z = NiPoint3::ZERO.z;
                to.heading = 0;
            } else {
                to.x = from.x - dx;
                to.y = from.y - dy;
                to.z = from.z;
                to.heading = from.heading;
                to.size = from.size;
                to.kind = from.kind;
                to.opacity = from.opacity;
            }
        }
    }

    g_landSceneryOriginX = x;
    g_landSceneryOriginY = y;
    for (int i = 0, offsetX = -s_sceneryGridCentre * s_sceneryPlaceSpacing; i < s_sceneryGridSize;
         i++, offsetX += s_sceneryPlaceSpacing) {
        for (int j = 0, offsetY = -s_sceneryGridCentre * s_sceneryPlaceSpacing;
             offsetY < (s_sceneryGridCentre + 1) * s_sceneryPlaceSpacing;
             j++, offsetY += s_sceneryPlaceSpacing) {
            if (!fresh[i][j]) {
                continue;
            }
            float placeX = (g_landSceneryOriginX + offsetX) * 0.001f;
            float placeY = (offsetY + g_landSceneryOriginY) * 0.001f;
            float height = g_pLandscapeManager->GetGroundHeight(true, placeX, placeY, true);
            float heightA = g_pLandscapeManager->GetGroundHeight(true, placeX + 100.0f,
                                                                    placeY + 100.0f, true);
            float heightB = g_pLandscapeManager->GetGroundHeight(true, placeX - 100.0f,
                                                                    placeY + 100.0f, true);
            float heightC = g_pLandscapeManager->GetGroundHeight(true, placeX + 100.0f,
                                                                    placeY - 100.0f, true);
            float heightD = g_pLandscapeManager->GetGroundHeight(true, placeX - 100.0f,
                                                                    placeY - 100.0f, true);
            LandScenery& scenery = g_landScenery[i][j];
            scenery.x = NiPoint3::ZERO.x;
            scenery.y = NiPoint3::ZERO.y;
            scenery.z = NiPoint3::ZERO.z;
            float lowest = height;
            if (heightA < lowest) {
                lowest = heightA;
            }
            if (heightB < lowest) {
                lowest = heightB;
            }
            if (heightC < lowest) {
                lowest = heightC;
            }
            if (heightD < lowest) {
                lowest = heightD;
            }
            float highest = height;
            if (highest < heightA) {
                highest = heightA;
            }
            if (highest < heightB) {
                highest = heightB;
            }
            if (highest < heightC) {
                highest = heightC;
            }
            if (highest < heightD) {
                highest = heightD;
            }
            if (highest - lowest > 300.0f || lowest <= 0.0f) {
                continue;
            }
            float density = g_pLandscapeManager->GetCanopyDensityAt(placeX, placeY);
            if ((float)(rand() % 255) * (1.0f / 255.0f) < density && rand() % 2 != 0) {
                scenery.x = (float)(i - s_sceneryGridCentre) * s_sceneryPlaceSpacing;
                scenery.y = (float)(j - s_sceneryGridCentre) * s_sceneryPlaceSpacing;
                scenery.z = lowest + 50.0f;
                scenery.heading = rand() % 360 * s_sceneryDegree;
                scenery.size = (char)(rand() % s_scenerySizes + s_sceneryMinSize);
                scenery.kind = (char)(rand() % s_sceneryKinds);
                HideSceneryNearLandmark(i, j);
            }
        }
    }
}

// The scenery's detail: one step per 60 med units of distance, the last for everything farther (and in the
// original's reading, everything hidden, which the opacity then turns to 0).
static const int s_sceneryDetailStep = 60;
static const int s_sceneryDetailNearRange = 300000;
static const int s_sceneryLastDetail = 19;
#define SCENERY_SIZE_SCALE 0.3f
// The leader turns 2.5 degrees a frame at full input.
#define LANDING_PARTY_TURN_RATE (4294967296.0f / 144)
// Its step on level ground; uphill 13332 / (rise + 2).
static const int s_landingPartyLevelStep = 6666;
static const int s_landingPartyClimbStep = 13332;
// The members follow in a wedge behind the leader: 333333 / (member + 6) back, every other one to either side, 15
// degrees further out per member nearer the leader, the third and fourth of each four half as far again.
static const int s_followSpacing = 333333;
static const int s_followWedgeAngle = ANGLE_DEGREES(15);
static const int s_followFullSpeedDistance = 65000;
static const int s_cellCentreRange = 250;        // med units
static const int s_atShipRange = 333333;
// The treasure-map site: the digging takes this many frames; afterwards the party is moved back from the hole.
static const int s_digFrames = 500;
static const int s_digStepBack = 500000;
static const int s_digMinCrew = 5;
static const int s_treasureGoldPerRank = 1000;
static const int s_lostCityGold = 50000;
static const int s_lostCityGoldRange = 1000;
static const int s_montalbanGold = 100000;
// The land battle at Montalban's hideout is fought for this city slot.
#ifdef PIRATES_DC
#define s_hideoutCity DcHideoutCity()  // Director's Cut: 46 with Bermuda in slot 44
#else
static const int s_hideoutCity = C_FloridaChannel;
#endif
static const int s_hideoutGarrisonPerDifficulty = 5;
// The members' size in percent before the 6 / 9 every one is drawn at: the captain's, the others'.
static const int s_captainSize = 100;
static const int s_memberSize = 95;
// Ashore the storm's ranges are the sea's (MoveShip) at the map view's scale of 4.
static const int s_landStormRadius = 6000;
static const int s_landStormCoreRange = 8000;
static const float s_landStormNearRange = 7500.0f;

// The digging party has found Montalban's hideout: the land battle against his mercenaries and, won, the duel with
// him. True when MoveLandingParty is to return at once (the duel lost: the party is back aboard).
static __forceinline bool FightAtMontalbansHideout(MapQuest& hideout)
{
#ifdef PIRATES_MODERN
    // Iron-man: the career's save notes the hideout's fight and its battle and duel (game/Challenge.h), so that
    // loading it replays the fight: as decided, or lost if a close cut it short.
    IronManFightGuard ironManFight(IMF_Hideout, 0);
#endif
    g_textFormatter.SetText("You have tracked the evil Marquis Montalban to his fortified "
                            "hideout. An army of indian mercenaries blocks your path!\n");
    WordWrap(32, 0);
    ShowMessageBox(g_hudWidth / 4, g_hudHeight / 4 + 1, "snap", 0, MESSAGE_BOX_NO_TIMEOUT, NULL, NULL, -1, false,
                   false);
    g_cityStats[s_hideoutCity].garrisonLevel = (char)((g_difficulty + 1) * s_hideoutGarrisonPerDifficulty);
    EndLandingParty(true);
    LeaveSailingScreen(false);
    DuelOutcome battle = RunLandBattle(s_hideoutCity);
    g_player.crew = battle.playerCrew;
    if (battle.wonLost == DO_Won) {
        DuelOptions options;
        g_textFormatter.SetText("'You are a master tactician, sir. Truly I have done your "
                                "family a terrible injustice. ");
        g_textFormatter.AppendText("I give you 100,000 gold pieces which are rightfully yours. ");
        g_textFormatter.AppendText("Among my crew are eight specialists of extraordinary skill, "
                                   "henceforth they will serve you. ");
        g_textFormatter.AppendText("I myself will serve as your cabin steward.'\n");
        WordWrapToThreeLines(40);
        options.text1 = g_strBuffer;
        g_textFormatter.SetText("You reach the safety of the jungle and rendezvous with the "
                                "remainder of your crew - the Marquis' taunts still ringing in "
                                "your ears. ");
        g_textFormatter.AppendText("'I will return', you vow as you cast off from the shore.\n");
        WordWrapToThreeLines(40);
        options.text2 = g_strBuffer;
        g_textFormatter.SetText("Marquis Montalban");
        DuelOutcome duel;
        DuelOutcome result = *Duel(DST_Ramparts, &duel, -1, 4, -1, 5, NAT_Spanish, V_Montalban, -1, NULL, &options);
        g_framesToSkip = 2;
        ReturnToSailingScreen(false);
        StartLandingParty(false);
        if (result.wonLost != DO_Won) {
            EndLandingParty(true);
            return true;
        }
        hideout.flags |= MQF_Found;
        g_gameFlags |= GF_DefeatedMontalban;
        g_player.specialists = 0xff;
        AddLogEvent(LE_PlayerDefeatedMontalban, -1, 0, 0);
        for (int m = 1; m < (int)(sizeof(g_missions) / sizeof(g_missions[0])); m++) {
            if (g_missions[m].basicType == BMT_VillainRoaming && g_missions[m].detailedType == MT_DefeatMontalban) {
                if (m > 0) {
                    HandleMissionOutcome(m, MS_ShipArrived);
                }
                break;
            }
        }
        g_player.stock[GT_Gold] += s_montalbanGold;
        g_topPirates[0].goldPlundered += s_montalbanGold;
    } else {
        ReturnToSailingScreen(false);
    }
    return false;
}

// The digging is over: the party steps back from the hole.
static __forceinline void StepBackFromDigging()
{
    g_gameFlags &= ~GF_Digging;
    g_digProgress = 0;
    g_bLandingPartyOnSite = 0;
    for (int j = 0; j < s_landingPartySize; j++) {
        g_landingParty.xPosHi[j] -= SafeGetAxisAlignedDistance(g_landingParty.heading[0], s_digStepBack);
        g_landingParty.yPosHi[j] -=
            SafeGetAxisAlignedDistance(g_landingParty.heading[0] + ANGLE_QUARTER_TURN, s_digStepBack);
    }
}

#ifdef PIRATES_MODERN
void ReplayIronManHideoutFight()
{
    // MoveLandingParty's step at the dug-up hideout, from the fight on; the party's members are not animated.
    if (!FightAtMontalbansHideout(g_mapQuests[MQ_MontalbansHideout])) {
        StepBackFromDigging();
    }
}
#endif

#ifdef PIRATES_MODERN
// The fraction of each member's animation step carried to the next frame.
static double s_memberAnimationCarry[s_landingPartySize];
#endif

void MoveLandingParty()
{
#ifdef PIRATES_MODERN
    // The party walks and turns its steps a tick over the frame's ticks, and digs a tick for each tick it crosses.
    double ticks = SailingFrameTicks();
    int crossed = SailingTicksCrossed();
    int walk = (int)(g_landingPartyStep * ticks);
#endif
    UpdateLandScenery();
    for (int row = 0; row < s_sceneryGridSize; row++) {
        for (int column = 0; column < s_sceneryGridSize; column++) {
            LandScenery& scenery = g_landScenery[row][column];
            if (scenery.x == NiPoint3::ZERO.x && scenery.y == NiPoint3::ZERO.y && scenery.z == NiPoint3::ZERO.z) {
                continue;
            }
            int dx = (int)(g_landingParty.xPosHi[0] - (g_landSceneryOriginX + scenery.x)) / HI_PER_MED;
            int dy = (int)(g_landingParty.yPosHi[0] - (g_landSceneryOriginY + scenery.y)) / HI_PER_MED;
            int distance = (int)sqrt((double)(dx * dx + dy * dy));
            unsigned char opacity = (unsigned char)scenery.opacity;
            int detail;
            if (opacity == s_sceneryShown && distance < s_sceneryDetailNearRange) {
                detail = distance / s_sceneryDetailStep;
            } else {
                detail = s_sceneryLastDetail;
            }
            if (g_bHideSceneryNearLandmarks) {
                detail = RoundHalfTowardZero(opacity * detail * 0.01f);
            }
            if (detail < 0) {
                continue;
            }
            if (detail > s_sceneryLastDetail) {
                detail = s_sceneryLastDetail;
            } else if (detail == 0) {
                continue;
            }
            g_landSceneryModels[(unsigned char)scenery.kind % s_sceneryKinds][detail]->Draw(
                (int)(g_landSceneryOriginX + scenery.x) / HI_PER_MED,
                (int)(g_landSceneryOriginY + scenery.y) / HI_PER_MED, (int)scenery.z,
                MakeEulerRotation(HeadingToRadians(scenery.heading), 0.0f, 0.0f),
                (int)((unsigned char)scenery.size * SCENERY_SIZE_SCALE), -1, 0);
        }
    }

    g_landingPartyMoveFlags &= ~(LPM_Moved | LPM_AtShip);
    for (int i = 0; i < s_landingPartySize; i++) {
        if (g_landingParty.memberKind[i] == LPK_None || i >= g_player.crew) {
            continue;
        }
        if (!(g_gameFlags & GF_Paused)) {
            if (i == 0) {
                g_flagshipStormDistance =
                    GetRoughDistanceFromComponents(g_stormXMed[0] - g_landingParty.xPosHi[0] / HI_PER_MED,
                                                   g_stormYMed[0] - g_landingParty.yPosHi[0] / HI_PER_MED)
                    * 4 / 3;
                g_flagshipStormLevel = STORM_Clear;
                if (g_flagshipStormDistance < s_landStormRadius) {
                    g_flagshipStormLevel = STORM_Inside;
                    if (g_flagshipStormDistance < s_landStormCoreRange / (g_player.specialItems[IT_Barometer] * 2 + 3)) {
                        g_flagshipStormLevel = STORM_Core;
                    }
                } else if ((float)g_flagshipStormDistance < s_landStormNearRange) {
                    g_flagshipStormLevel = STORM_Near;
                }
#ifdef PIRATES_MODERN
                g_landingParty.heading[0] += (int)(GetInputAxis(INPUT_AXIS_X, "Sail") * LANDING_PARTY_TURN_RATE * ticks);
#else
                g_landingParty.heading[0] += (int)(GetInputAxis(INPUT_AXIS_X, "Sail") * LANDING_PARTY_TURN_RATE);
#endif
                g_landingParty.animation[0] = LPA_Stand;
                if ((GetInputAxis(INPUT_AXIS_Y, "Sail") > 0.0f || g_landingParty.destXPosHi[0] != 0)
                    && !(g_gameFlags & GF_Digging)) {
                    g_bLandingPartyJustLanded = 0;
                    int fromLandmark;
#ifdef PIRATES_MODERN
                    if (IsNearLandmark(g_landingParty.xPosHi[0], g_landingParty.yPosHi[0], &fromLandmark)) {
                        g_landingParty.xPosHi[0] -= SafeGetAxisAlignedDistance(-fromLandmark, walk);
                        g_landingParty.yPosHi[0] -= SafeGetAxisAlignedDistance(ANGLE_QUARTER_TURN - fromLandmark, walk);
                    }
                    g_landingParty.xPosHi[0] += SafeGetAxisAlignedDistance(g_landingParty.heading[0], walk);
                    g_landingParty.yPosHi[0] +=
                        SafeGetAxisAlignedDistance(g_landingParty.heading[0] + ANGLE_QUARTER_TURN, walk);
                    if (IsNearLandmark(g_landingParty.xPosHi[0], g_landingParty.yPosHi[0], &fromLandmark)) {
                        g_landingParty.xPosHi[0] -= SafeGetAxisAlignedDistance(g_landingParty.heading[0], walk);
                        g_landingParty.yPosHi[0] -=
                            SafeGetAxisAlignedDistance(g_landingParty.heading[0] + ANGLE_QUARTER_TURN, walk);
                    }
#else
                    if (IsNearLandmark(g_landingParty.xPosHi[0], g_landingParty.yPosHi[0], &fromLandmark)) {
                        g_landingParty.xPosHi[0] -= SafeGetAxisAlignedDistance(-fromLandmark, g_landingPartyStep);
                        g_landingParty.yPosHi[0] -=
                            SafeGetAxisAlignedDistance(ANGLE_QUARTER_TURN - fromLandmark, g_landingPartyStep);
                    }
                    g_landingParty.xPosHi[0] +=
                        SafeGetAxisAlignedDistance(g_landingParty.heading[0], g_landingPartyStep);
                    g_landingParty.yPosHi[0] +=
                        SafeGetAxisAlignedDistance(g_landingParty.heading[0] + ANGLE_QUARTER_TURN,
                                                   g_landingPartyStep);
                    if (IsNearLandmark(g_landingParty.xPosHi[0], g_landingParty.yPosHi[0], &fromLandmark)) {
                        g_landingParty.xPosHi[0] -=
                            SafeGetAxisAlignedDistance(g_landingParty.heading[0], g_landingPartyStep);
                        g_landingParty.yPosHi[0] -= SafeGetAxisAlignedDistance(
                            g_landingParty.heading[0] + ANGLE_QUARTER_TURN, g_landingPartyStep);
                    }
#endif
                    g_landingParty.animation[0] = LPA_Walk;
                    int height = (int)g_pLandscapeManager->GetGroundHeight(
                        true, (float)(g_landingParty.xPosHi[0] / HI_PER_MED),
                        (float)(g_landingParty.yPosHi[0] / HI_PER_MED), true);
                    int step;
                    if (height > g_landingParty.groundHeight[0]) {
                        step = s_landingPartyClimbStep / (height - g_landingParty.groundHeight[0] + 2);
                    } else {
                        step = s_landingPartyLevelStep;
                    }
                    g_landingPartyStep = step * 12 / 9;
                    g_landingPartyMoveFlags |= LPM_Moved;
                    int toDestination =
                        GetRoughDistanceFromComponents(g_landingParty.xPosHi[0] - g_landingParty.destXPosHi[0],
                                                       g_landingParty.yPosHi[0] - g_landingParty.destYPosHi[0]);
                    if (g_landingPartyDestDistance != -1 && g_landingPartyDestDistance < toDestination) {
                        g_landingPartyDestDistance = -1;
                        g_landingParty.destXPosHi[0] = 0;
                    } else {
                        g_landingPartyDestDistance = toDestination;
                    }
                }
                if (GetInputAxis(INPUT_AXIS_X, "Sail") != 0.0f) {
                    g_landingParty.destXPosHi[0] = 0;
                }
                g_landExpedition_xPosLo = (g_landingParty.xPosHi[0] / HI_PER_MED + MED_PER_LO / 2)
                                          / MED_PER_LO;
                g_landExpedition_yPosLo = (g_landingParty.yPosHi[0] / HI_PER_MED + MED_PER_LO / 2)
                                          / MED_PER_LO;
                if (GetRoughDistanceFromComponents(
                        g_landExpedition_xPosLo * MED_PER_LO - g_landingParty.xPosHi[0] / HI_PER_MED,
                        g_landExpedition_yPosLo * MED_PER_LO - g_landingParty.yPosHi[0] / HI_PER_MED)
                    < s_cellCentreRange) {
                    g_bLandingPartyOnSite = 1;
                }
                if (GetRoughDistanceFromComponents(g_landingParty.xPosHi[0] - g_ships[0].xPosHi,
                                                   g_landingParty.yPosHi[0] - g_ships[0].yPosHi)
                        < s_atShipRange
                    && !g_bLandingPartyJustLanded) {
                    g_landingPartyMoveFlags |= LPM_AtShip;
                    g_landingParty.destXPosHi[0] = 0;
                }
            } else {
                int spacing = s_followSpacing / (i + 6);
                int angle = (8 - i) * s_followWedgeAngle;
                if (i & 1) {
                    angle = -angle;
                }
                if (i & 2) {
                    spacing += spacing / 2;
                }
                int heading = g_landingParty.heading[0] + angle;
                int x = g_landingParty.xPosHi[0] - SafeGetAxisAlignedDistance(heading, spacing);
                int y = g_landingParty.yPosHi[0]
                        - SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, spacing);
                if (g_landingPartyMoveFlags & LPM_AtShip) {
                    x = g_ships[0].xPosHi;
                    y = g_ships[0].yPosHi;
                } else if ((g_gameFlags & GF_Digging) && g_landingParty.memberKind[i] == LPK_Digger) {
                    x = g_landExpedition_xPosLo * HI_PER_LO - SafeGetAxisAlignedDistance(heading, spacing);
                    y = g_landExpedition_yPosLo * HI_PER_LO
                        - SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, spacing);
                }
                if (g_landingParty.xPosHi[i] == 0) {
                    g_landingParty.xPosHi[i] = x;
                    g_landingParty.yPosHi[i] = y;
                } else {
                    int dx = x - g_landingParty.xPosHi[i];
                    int dy = y - g_landingParty.yPosHi[i];
                    int distance = GetRoughDistanceFromComponents(dx, dy);
                    int toTarget = GetHeadingFromVector(dx, dy);
                    int keep = g_landingParty.animation[i] != LPA_Stand ? g_landingPartyStep
                                                                         : (i + 8) * g_landingPartyStep;
                    if (distance > keep && (g_landingPartyMoveFlags & LPM_MovedBefore)
                        && (!(g_gameFlags & GF_Digging) || g_digProgress < s_digFrames - 1)) {
                        float pace = distance > s_followFullSpeedDistance
                                         ? 1.0f
                                         : distance * (1.0f / s_followFullSpeedDistance);
#ifdef PIRATES_MODERN
                        int step = (int)(g_landingPartyStep * pace * ticks);
#else
                        int step = (int)(g_landingPartyStep * pace);
#endif
                        g_landingParty.heading[i] = toTarget;
                        g_landingParty.xPosHi[i] += SafeGetAxisAlignedDistance(toTarget, step);
                        g_landingParty.yPosHi[i] +=
                            SafeGetAxisAlignedDistance(toTarget + ANGLE_QUARTER_TURN, step);
                        g_landingParty.animation[i] = (g_landingParty.memberKind[i] != LPK_Digger) + LPA_FollowWalk;
                        g_landingPartyMoveFlags |= LPM_Moved;
                    } else if (!(g_gameFlags & GF_Digging)
                               || (g_landingParty.memberKind[i] != LPK_Digger && g_player.crew >= s_digMinCrew)) {
                        g_landingParty.animation[i] = LPA_FollowStand;
                        if (g_landingParty.destXPosHi[i] == 0) {
                            g_landingParty.heading[i] = g_landingParty.heading[0];
                        }
                        if (g_digProgress > s_digFrames) {
                            g_landingParty.animation[i] = LPA_Idle + i % 4;
                        }
                    } else {
                        if (g_landingParty.animation[i] != LPA_Dig && g_digProgress < s_digFrames) {
                            g_landingParty.animationTime[i] = 0;
                        }
#ifdef PIRATES_MODERN
                        int dugBefore = g_digProgress;
                        g_digProgress += crossed;
                        g_landingParty.animation[i] = LPA_Dig;
                        if (dugBefore < s_digFrames && g_digProgress >= s_digFrames) {
#else
                        g_digProgress++;
                        g_landingParty.animation[i] = LPA_Dig;
                        if (g_digProgress == s_digFrames) {
#endif
                            MapQuest& treasure = g_mapQuests[MQ_BuriedTreasure];
                            if (treasure.xPosLo == g_landExpedition_xPosLo && treasure.yPosLo == g_landExpedition_yPosLo
                                && !(treasure.flags & MQF_Found)) {
                                treasure.flags |= MQF_Found;
                                int gold = (11 - treasure.topPirate) * s_treasureGoldPerRank;
                                g_textFormatter.SetText(
                                    "A few hours of digging uncovers @TOP10's buried treasure worth @NUM gold "
                                    "pieces!\n",
                                    g_topPirateNames[treasure.topPirate], gold);
                                WordWrapToThreeLines(44);
                                PlayTreasureDigScene();
                                g_player.stock[GT_Gold] += gold;
                                g_topPirates[0].goldPlundered += gold;
                                g_topPirates[0].treasuresFound++;
                                AddLogEvent(LE_PlayerFoundTreasure, treasure.topPirate, gold, 0);
                                g_topPirates[treasure.topPirate].flags =
                                    g_topPirates[treasure.topPirate].flags | TPF_PlayerGotTreasure;
                            }
                            MapQuest& relative = g_mapQuests[MQ_LostRelative];
                            if (relative.xPosLo == g_landExpedition_xPosLo && relative.yPosLo == g_landExpedition_yPosLo
                                && !(relative.flags & MQF_Found)) {
                                relative.flags |= MQF_Found;
                                g_textFormatter.SetText("You have rescued your long lost @RELATIVE! ",
                                                  (int)g_player.nRelativesFound);
                                PlayFoundPersonAnimationAndUpdateState(g_player.nRelativesFound, -1, true);
                                g_framesToSkip = 1;
                            }
                            MapQuest& lostCity = g_mapQuests[MQ_LostCity];
                            if (lostCity.xPosLo == g_landExpedition_xPosLo && lostCity.yPosLo == g_landExpedition_yPosLo
                                && !(lostCity.flags & MQF_Found)) {
                                lostCity.flags |= MQF_Found;
                                int gold = rand() % s_lostCityGoldRange + s_lostCityGold;
                                g_player.stock[GT_Gold] += gold;
                                g_topPirates[0].goldPlundered += gold;
                                g_topPirates[0].treasuresFound++;
                                g_textFormatter.SetText("A thorough search of the legendary lost city of the @LOSTCITY "
                                                  "reveals treasure worth over 50,000 gold pieces!\n",
                                                  (int)g_player.nLostCitiesFound);
                                WordWrapToThreeLines(32);
                                PlayLostCityScene(NULL);
                                AddLogEvent(LE_PlayerFoundLostCity, g_player.nLostCitiesFound++, 0, 0);
                            }
                            MapQuest& hideout = g_mapQuests[MQ_MontalbansHideout];
                            if (hideout.xPosLo == g_landExpedition_xPosLo && hideout.yPosLo == g_landExpedition_yPosLo
                                && !(hideout.flags & MQF_Found)) {
                                if (FightAtMontalbansHideout(hideout)) {
                                    return;
                                }
                            }
                        }
                        if (g_digProgress >= s_digFrames) {
                            g_landingParty.animation[i] = LPA_Idle + i % 4;
                            StepBackFromDigging();
                        }
                    }
                }
            }
#ifdef PIRATES_MODERN
            s_memberAnimationCarry[i] += (g_landingParty.animation[i] == LPA_Dig ? i * 4 + 20 : i * 4 + 60) * ticks;
            int animationStep = (int)s_memberAnimationCarry[i];
            s_memberAnimationCarry[i] -= animationStep;
            g_landingParty.animationTime[i] += animationStep;
#else
            g_landingParty.animationTime[i] += g_landingParty.animation[i] == LPA_Dig ? i * 4 + 20 : i * 4 + 60;
#endif
        }
        int height = (int)g_pLandscapeManager->GetGroundHeight(
            true, (float)(g_landingParty.xPosHi[i] / HI_PER_MED),
            (float)(g_landingParty.yPosHi[i] / HI_PER_MED), true);
        g_landingParty.groundHeight[i] = height;
        if (height == 0) {
            height = -10;
        }
        int kind = g_landingParty.memberKind[i];
        int size = (kind != LPK_Captain ? s_memberSize : s_captainSize) * 6 / 9;
        g_landingPartyModels[kind]->Draw(
            g_landingParty.xPosHi[i] / HI_PER_MED, g_landingParty.yPosHi[i] / HI_PER_MED, height,
            MakeEulerRotation(HeadingToRadians(g_landingParty.heading[i] - ANGLE_HALF_TURN), 0.0f, 0.0f), size,
            g_landingParty.animation[i], g_landingParty.animationTime[i]);
        if (i == 0) {
            UpdateSailingSounds(g_landingPartyModels[g_landingParty.memberKind[0]], -1);
        }
    }

    if (g_landingParty.groundHeight[0] <= 0) {
        if (g_bLandingPartyJustLanded) {
            int backed = 0;
            int height = (int)g_pLandscapeManager->GetGroundHeight(
                true, (float)(g_landingParty.xPosHi[0] / HI_PER_MED),
                (float)(g_landingParty.yPosHi[0] / HI_PER_MED), true);
            while (height <= 0
                   && g_pLandscapeManager->IsSurfaceTypeAt((float)(g_landingParty.xPosHi[0] / HI_PER_MED),
                                                              (float)(g_landingParty.yPosHi[0] / HI_PER_MED),
                                                              g_noLandingSurfaceTypes, true)
                   && backed < s_landingBackLimit) {
                g_landingParty.xPosHi[0] -= SafeGetAxisAlignedDistance(g_ships[0].heading, s_landingBackStep);
                g_landingParty.yPosHi[0] -=
                    SafeGetAxisAlignedDistance(g_ships[0].heading + ANGLE_QUARTER_TURN, s_landingBackStep);
                backed += s_landingBackStepCount;
                height = (int)g_pLandscapeManager->GetGroundHeight(
                    true, (float)(g_landingParty.xPosHi[0] / HI_PER_MED),
                    (float)(g_landingParty.yPosHi[0] / HI_PER_MED), true);
            }
            for (int i = 1; i < s_landingPartySize; i++) {
                g_landingParty.xPosHi[i] -=
                    SafeGetAxisAlignedDistance(g_ships[0].heading, backed * HI_PER_MED);
                g_landingParty.yPosHi[i] -=
                    SafeGetAxisAlignedDistance(g_ships[0].heading + ANGLE_QUARTER_TURN, backed * HI_PER_MED);
            }
            if (g_bLandingPartyJustLanded) {
                goto done;
            }
        }
        if (g_pLandscapeManager->IsSurfaceTypeAt((float)(g_landingParty.xPosHi[0] / HI_PER_MED),
                                                    (float)(g_landingParty.yPosHi[0] / HI_PER_MED),
                                                    g_noLandingSurfaceTypes, true)) {
            for (int i = 0; i < s_landingPartySize; i++) {
                g_landingParty.animation[i] = LPA_Stand;
            }
            UpdateSailingSounds(g_landingPartyModels[g_landingParty.memberKind[0]], -1);
            g_textFormatter.SetText("What shall we do captain?\n Return to the ship.\n Turn about and head inland.\n");
            if (ShowMessageBox(g_hudWidth / 4, g_hudHeight / 6 + 1, "snap", 0, MESSAGE_BOX_NO_TIMEOUT, NULL,
                                      NULL, -1, false, false)
                == 0) {
                EndLandingParty(true);
                return;
            }
            for (int i = 0; i < s_landingPartySize; i++) {
                g_landingParty.heading[i] += ANGLE_HALF_TURN;
                g_landingParty.destXPosHi[i] = g_landingParty.xPosHi[i];
                g_landingParty.destYPosHi[i] = g_landingParty.yPosHi[i];
            }
            MoveLandingParty();
            return;
        }
    }
done:
    if (g_landingPartyMoveFlags & LPM_Moved) {
        g_landingPartyMoveFlags |= LPM_MovedBefore;
    } else {
        g_landingPartyMoveFlags &= ~LPM_MovedBefore;
    }
    if ((g_landingPartyMoveFlags & (LPM_Moved | LPM_AtShip)) == LPM_AtShip) {
        EndLandingParty(true);
    }
}

// Back at a city: the rings out from the harbour in which open water is looked for, and its directions (the eight
// of g_dirToXOffset, then the sixteen of g_dir16ToXOffset, which follows it).
static const int s_returnRingStep = 1000;
static const int s_returnDirections = 24;

static __forceinline int ReturnDirectionX(int direction)
{
#ifdef PIRATES_BUGFIX
    // The original indexes g_dirToXOffset past its eight entries and relies on g_dir16ToXOffset following it.
    return direction < DIR_COUNT ? g_dirToXOffset[direction] : g_dir16ToXOffset[direction - DIR_COUNT];
#else
    return g_dirToXOffset[direction];
#endif
}

static __forceinline int ReturnDirectionY(int direction)
{
#ifdef PIRATES_BUGFIX
    return direction < DIR_COUNT ? g_dirToYOffset[direction] : g_dir16ToYOffset[direction - DIR_COUNT];
#else
    return g_dirToYOffset[direction];
#endif
}

void ReturnToMapAtCity(int cityIndex)
{
    if (g_gameFlags & GF_InLandingParty) {
        g_pLandscapeManager->m_framesSinceStreaming = 10;
        g_pLandscapeManager->m_bForceStreaming = true;
        g_pLandscapeManager->UpdateStreaming(g_landingParty.xPosHi[0], g_landingParty.yPosHi[0]);
        StartLandingParty(true);
    } else {
        int distance = 0;
        for (;;) {
            distance += s_returnRingStep;
            for (int turn = 0; turn < s_returnDirections; turn++) {
                int launch = g_cities[cityIndex].shipLaunchDirection;
                int direction = (launch + turn) % s_returnDirections;
#ifdef PIRATES_DC
                // Bermuda: the first ring is the shallows inside the town's model.
                if (cityIndex == DC_BERMUDA && DcHasBermuda() && distance < 2 * s_returnRingStep) {
                    break;
                }
#endif
                int x = ReturnDirectionX(direction) * distance + g_cityStats[cityIndex].xPosLo * MED_PER_LO;
                int y = ReturnDirectionY(direction) * distance + g_cityStats[cityIndex].yPosLo * MED_PER_LO;
                if ((int)g_pLandscapeManager->GetGroundHeight(true, (float)x, (float)y, true) <= 0
                    && !g_pLandscapeManager->IsSurfaceTypeAt((float)x, (float)y, g_noSailSurfaceTypes, false)) {
                    for (int i = 0; i < g_player.nShips; i++) {
                        g_ships[i].xPosHi = x * HI_PER_MED;
                        g_ships[i].yPosHi = y * HI_PER_MED;
                        g_ships[i].heading = DirectionToHeading(launch) + 5;
                    }
                    g_pLandscapeManager->m_framesSinceStreaming = 10;
                    g_pLandscapeManager->m_bForceStreaming = true;
                    g_pLandscapeManager->UpdateStreaming(g_ships[0].xPosHi / HI_PER_MED,
                                                            g_ships[0].yPosHi / HI_PER_MED);
                    goto placed;
                }
            }
        }
    }
placed:
    g_departureCity = cityIndex;
    g_playerXPosLo = g_cityStats[cityIndex].xPosLo;
    g_playerYPosLo = g_cityStats[cityIndex].yPosLo;
    ResetStormPositions();
}

// The scenery's models: a kind's first is loaded, the others are its clones, each drawn at 5% more opacity per
// detail step.
static const int s_sceneryDetails = sizeof(g_landSceneryModels[0]) / sizeof(g_landSceneryModels[0][0]);
static const int s_sceneryDetailOpacityStep = 5;
static const int s_landingFlagshipBackStep = 60000;
static const int s_landingWorldRate = 100;
static const int s_landFogPercent = 40;
static const int s_seaCameraZoom = 300;

void StartLandingParty(bool placeParty)
{
    g_landingPartyModels[LPK_None] = NULL;
    g_landingPartyModels[LPK_Captain] = NULL;
    g_landingPartyModels[LPK_Digger] = NULL;
    memset(g_landSceneryModels, 0, sizeof(g_landSceneryModels));
    g_landingPartyModels[LPK_Crewman] = NULL;
    if (g_lastSailingEventFrame < g_sailingFrameCount) {
        g_lastSailingEventFrame = g_sailingFrameCount;
    }
    PushScreenState(g_screenId | SCREEN_DRAW_SHADOWS);
    g_framesToSkip = 10;
    g_bLandingPartyJustLanded = 1;
    g_pLandscapeManager->UseLPTextures();
    for (int i = 0; i < g_pLandscapeManager->m_terrainCount; i++) {
        g_pLandscapeManager->m_terrains[i].SetCanopyHidden(true);
    }
    g_landingPartyModels[LPK_Captain] =
        LoadCharacterModel(g_spActorRoot, "MainCharTest.kfm", 0, 0, 0, 0, (unsigned int)-1, 0, 0, 0, 0, 0);
    for (int kind = 0; kind < s_sceneryKinds; kind++) {
        for (int detail = 0; detail < s_sceneryDetails; detail++) {
            if (detail == 0) {
                String name;
                name.Format("lp_tree_%02d.nif", kind + 1);
                SceneModel* model = new SceneModel;
                model->Load(name.m_chars, 0, g_spActorRoot, 0, 0, 0, 0, (unsigned int)-1, 0, 0, 0, 0);
                g_landSceneryModels[kind][0] = model;
            } else {
                g_landSceneryModels[kind][detail] = g_landSceneryModels[kind][0]->Clone(true);
            }
            g_landSceneryModels[kind][detail]->SetOpacity(detail * s_sceneryDetailOpacityStep, 0);
        }
    }
    g_landSceneryOriginX = (float)g_ships[0].xPosHi;
    g_landSceneryOriginY = (float)g_ships[0].yPosHi;
    for (int i = 0, offsetX = -s_sceneryGridCentre * s_sceneryPlaceSpacing; offsetX < (s_sceneryGridCentre + 1) *
         s_sceneryPlaceSpacing; i++, offsetX += s_sceneryPlaceSpacing) {
        for (int j = 0, offsetY = -s_sceneryGridCentre * s_sceneryPlaceSpacing;
             offsetY < (s_sceneryGridCentre + 1) * s_sceneryPlaceSpacing; j++, offsetY += s_sceneryPlaceSpacing) {
            float placeX = (offsetX + g_landSceneryOriginX) * 0.001f;
            float placeY = (offsetY + g_landSceneryOriginY) * 0.001f;
            float height = g_pLandscapeManager->GetGroundHeight(true, placeX, placeY, true);
            float heightA = g_pLandscapeManager->GetGroundHeight(true, placeX + 100.0f, placeY + 100.0f, true);
            float heightB = g_pLandscapeManager->GetGroundHeight(true, placeX - 100.0f, placeY + 100.0f, true);
            float heightC = g_pLandscapeManager->GetGroundHeight(true, placeX + 100.0f, placeY - 100.0f, true);
            float heightD = g_pLandscapeManager->GetGroundHeight(true, placeX - 100.0f, placeY - 100.0f, true);
            LandScenery& scenery = g_landScenery[i][j];
            scenery.x = NiPoint3::ZERO.x;
            scenery.y = NiPoint3::ZERO.y;
            scenery.z = NiPoint3::ZERO.z;
            float lowest = height;
            if (heightA < lowest) {
                lowest = heightA;
            }
            if (heightB < lowest) {
                lowest = heightB;
            }
            if (heightC < lowest) {
                lowest = heightC;
            }
            if (heightD < lowest) {
                lowest = heightD;
            }
            float highest = height;
            if (highest < heightA) {
                highest = heightA;
            }
            if (highest < heightB) {
                highest = heightB;
            }
            if (highest < heightC) {
                highest = heightC;
            }
            if (highest < heightD) {
                highest = heightD;
            }
            if (highest - lowest > 300.0f || lowest <= 0.0f) {
                continue;
            }
            float density = g_pLandscapeManager->GetCanopyDensityAt(placeX, placeY);
            if ((float)(rand() % 255) * (1.0f / 255.0f) < density && rand() % 2 != 0) {
                scenery.x = (float)(i - s_sceneryGridCentre) * s_sceneryPlaceSpacing;
                scenery.y = (float)(j - s_sceneryGridCentre) * s_sceneryPlaceSpacing;
                scenery.z = lowest + 50.0f;
                scenery.heading = rand() % 360 * s_sceneryDegree;
                scenery.size = (char)(rand() % s_scenerySizes + s_sceneryMinSize);
                scenery.kind = (char)(rand() % s_sceneryKinds);
                HideSceneryNearLandmark(i, j);
            }
        }
    }
    g_landingPartyModels[LPK_Digger] = CreateCrewmanModel(CREWMAN_LANDING_PARTY, 1, (unsigned int)-1, NULL, NULL,
                                                          NULL, -1, g_spActorRoot);
    g_landingPartyModels[LPK_Crewman] = CreateCrewmanModel(CREWMAN_LANDING_PARTY, 1, (unsigned int)-1, NULL, NULL,
                                                           NULL, -1, g_spActorRoot);
    g_pLandscapeManager->m_bUnused79 = false;
    if (placeParty) {
        int heading = g_ships[0].heading;
        int x = g_ships[0].xPosHi;
        memset(&g_landingParty, 0, sizeof(g_landingParty));
        for (int i = 0; i < s_landingPartySize; i++) {
            g_landingParty.memberKind[i] = i == 0 ? LPK_Captain : (i % 3 == 1 ? LPK_Digger : LPK_Crewman);
            if (i == 0) {
                int ahead = g_mapViewScale * HI_PER_LO / 2 / 3;
                g_landingParty.xPosHi[0] = SafeGetAxisAlignedDistance(heading, ahead) + x;
                g_landingParty.yPosHi[0] =
                    SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, ahead) + g_ships[0].yPosHi;
            }
            g_landingParty.groundHeight[i] = 0;
            g_landingParty.heading[i] = heading + s_landingPartyTurn;
        }
    }
    if (!(g_gameFlags & GF_CloseView)) {
        g_sailingCameraHeading = 0;
    }
    g_gameFlags |= GF_CloseView | GF_InLandingParty;
    g_worldRate = s_landingWorldRate;
    g_landingPartyDestDistance = -1;
    SetFogDepthPercent((g_gameFlags & GF_InLandingParty) ? 0 : s_landFogPercent);
    g_ships[0].xPosHi -= SafeGetAxisAlignedDistance(g_ships[0].heading, s_landingFlagshipBackStep);
    g_ships[0].yPosHi -=
        SafeGetAxisAlignedDistance(g_ships[0].heading + ANGLE_QUARTER_TURN, s_landingFlagshipBackStep);
    QueuePlaySound2D(S2D_Sailing_Disembark, -1, -1, -1, &g_disembarkSound, -1.0f, -1);
    StartLandSounds(false);
}

void EndLandingParty(bool turnAbout)
{
    PopScreenState();
    g_pLandscapeManager->RestoreNavTextures();
    for (int i = 0; i < g_pLandscapeManager->m_terrainCount; i++) {
        g_pLandscapeManager->m_terrains[i].SetCanopyHidden(false);
    }
    g_pLandscapeManager->m_bUnused79 = true;
    for (int kind = LPK_Captain; kind < LANDING_PARTY_KIND_COUNT; kind++) {
        if (g_landingPartyModels[kind] != NULL) {
            delete g_landingPartyModels[kind];
            g_landingPartyModels[kind] = NULL;
        }
    }
    g_gameFlags &= ~(GF_CloseView | GF_InLandingParty);
    if (turnAbout) {
        g_ships[0].heading -= ANGLE_HALF_TURN;
        g_ships[0].targetHeading = g_ships[0].heading;
    }
    g_cameraZoom = s_seaCameraZoom;
    for (int quest = 0; quest < s_mapQuestCount; quest++) {
        if (g_mapQuests[quest].flags & MQF_Found) {
            RemoveMapQuestAt(g_mapQuests[quest].xPosLo, g_mapQuests[quest].yPosLo);
        }
    }
    for (int kind = 0; kind < s_sceneryKinds; kind++) {
        for (int detail = 0; detail < s_sceneryDetails; detail++) {
            if (g_landSceneryModels[kind][detail] != NULL) {
                delete g_landSceneryModels[kind][detail];
                g_landSceneryModels[kind][detail] = NULL;
            }
        }
    }
    g_framesToSkip = 5;
    SetFogDepthPercent((g_gameFlags & GF_InLandingParty) ? 0 : s_landFogPercent);
    StartSeaSounds(false);
}
