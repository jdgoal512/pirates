#include "sailing/SailingRender.h"
#include "dc/DcVillains.h"

#include <NiAVObject.h>
#include <NiCamera.h>
#include <NiFrustum.h>
#include <NiMatrix3.h>
#include <NiPoint3.h>
#include <math.h>
#include <stdlib.h>

#include "audio/AudioControl.h"
#include "audio/AudioManager.h"
#include "audio/AudioScripts.h"
#include "audio/AudioSystem.h"
#include "audio/GameAudio.h"
#include "battle/BattleShipMotion.h"
#include "core/Angles.h"
#include "core/FrameTime.h"
#include "core/MathUtil.h"
#include "core/Remarks.h"
#include "core/TextFormat.h"
#include "game/CrewAllocation.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/MonthlyUpdate.h"
#include "game/ShipSpawn.h"
#include "quest/Missions.h"
#include "render/CameraOrbit.h"
#include "render/GameCamera.h"
#include "render/HudDraw.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/SceneModelSetup.h"
#include "render/Sky.h"
#include "render/Water.h"
#include "sailing/FleetAndLandmarks.h"
#include "sailing/MapCells.h"
#include "sailing/MapShips.h"
#include "sailing/GameModels.h"
#include "sailing/MapShots.h"
#include "sailing/SailingLoop.h"
#include "terrain/LandscapeConfig.h"
#include "town/TownGossip.h"
#include "ui/PadGlyphs.h"
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif
#ifdef PIRATES_PVP
#include "net/NetSession.h"
#endif

// Headings are binary angles: a full turn is 2^32, 0 is north, clockwise.
// One degree as a binary angle, for whole degrees.
static const int s_renderDegree = ANGLE_DEGREES(1);
// World text angles are in degrees; this makes them binary angles.
#define RENDER_HEADING_PER_DEGREE (4294967296.0 / 360.0)

// Ship::screenX of a ship not drawn this frame (its label is not hovered).
enum { SHIP_OFF_SCREEN = -1 };
static const int s_worldTextAlign = 12;
// The ships' labels and speech, and the HUD's lines.
static const unsigned int s_textColour = 0xff000000;
static const unsigned int s_hintColour = 0xffffffff;
static const unsigned int s_shipNearColour = 0xffffc0c0;
// The noon the overworld's light eases to (hhmm); the clock wraps at 2400.
static const int s_sailingNoon = 1200;
static const int s_clockWrap = 2400;
// The weather: three slots, the first the storm, the others fair clouds. One that drifts further than
// s_weatherReturnDistance (med units) behind the flagship comes back ahead of it.
static const int s_weatherSlots = 3;
static const int s_weatherReturnDistance = 16000;
// The town ambience's variants (g_townMusicVariant).
#ifdef PIRATES_DC
static const int s_townAmbienceCount = 18;  // Director's Cut: Venice's 15-17
#else
static const int s_townAmbienceCount = 15;
#endif

// The ships' shots at the flagship and its fleet are fired at this height.
static const int s_shipShotHeight = 20;
// A ship's label and hail show within these distances of the flagship (GetRoughDistanceBetweenShips), a persistent
// ship's further out; the nearest ship's within s_nearestShipLabelRange (g_nearestShipDistance).
static const int s_shipLabelRange = 3;
static const int s_persistentShipLabelRange = 5;
static const int s_nearestShipLabelRange = 300;
// The hostile ships fire within s_shipFireRange (g_nearestShipDistance), a fleeing trader within s_traderFireRange.
static const int s_shipFireRange = 150;
static const int s_traderFireRange = 250;
// A hail is three lines of s_hailLineFrames frames each (the ship, where it is from, where it is bound); the hail
// shout plays at its start and the answer s_hailAnswerFrame frames in, with at least s_hailGapTicks /
// s_hailAnswerGapTicks sailing frames since the last.
static const int s_hailLineFrames = 40;
#ifdef PIRATES_MODERN
// How long a hail's line lasts, in percent of the original's s_hailLineFrames ([Modern] ShipHailTime; Lock, a player,
// 2026-11-14: the lines "pop and disappear really fast"). Only the time each line is shown grows: the shouts keep
// their frames (both fall in the first line) and the gap between lines its length.
int g_shipHailPercent = SHIP_HAIL_PERCENT_DEFAULT;
#endif
static const int s_hailLines = 3;
static const int s_hailAnswerFrame = 25;
static const int s_hailGapTicks = 100;
static const int s_hailAnswerGapTicks = 125;
static const int s_daysPerWeek = 7;
// The hail counts days out of port from s_minDaysOut up to s_maxDaysOut, then weeks.
static const int s_minDaysOut = 2;
static const int s_daysOutBeforeWeeks = 14;
static const int s_maxDaysOut = 99;

// The telescope's far plane by telescope (none, the first, the better one): ashore and at sea.
static const int s_shoreTelescopeFar = 4000;
static const int s_shoreTelescopeFar1 = 6000;
static const int s_shoreTelescopeFar2 = 8000;
static const int s_seaTelescopeFar = 35000;
static const int s_seaTelescopeFar1 = 45000;
static const int s_seaTelescopeFar2 = 55000;
#ifdef PIRATES_BUGFIX
static const int s_overheadNearPlaneMin = 200;  // the overhead view's nearest near plane
#endif

#ifdef PIRATES_MODERN
int g_sailingDrawnFrames;

// The overhead view's camera distance at a zoom level, before SailingRender clamps it.
static const int s_overheadCameraNearest = 500;
static const int s_overheadCameraFarthest = 5000;

static int GetOverheadCameraDistance(int zoomLevel)
{
    int cameraDistance = g_cameraZoom * 3 / 2 * g_mapViewScale / 2 + zoomLevel * 500;
    return ((cameraDistance - 2500) / 3 + 2500) * g_mapViewScale / 4;
}

bool CanStepSeaZoom(int step)
{
    if (g_gameFlags & GF_CloseView) {
        return true;
    }
    // The step is taken when the camera can reach the next level's distance: it eases towards it (a tenth of the gap
    // a frame) and stops there, rather than running into its clamp at speed.
    int distance = GetOverheadCameraDistance(g_zoomLevel + step);
    return step < 0 ? distance >= s_overheadCameraNearest : distance <= s_overheadCameraFarthest;
}
#endif

// The overworld's frame (the sailing screen and the landing party ashore): the camera, the flagship's model, the ships'
// labels and hails and their captains' warning shots, the wind, the telescope view, the weather, the map cells, and
// the sea and town music. x, y: where the camera looks (medium units); placeCamera, when set, places the camera
// instead; updateSounds: the flagship's sounds follow its model.
#ifdef PIRATES_MODERN
// The original's rand1(odds) == 0 a tick, over the frame's ticks.
static bool OneInOverFrame(int odds, double ticks)
{
    return ChanceOverFrame(odds > 0 ? 1.0 / odds : 1.0, ticks);
}

// The camera's zoom, its zoom-level offset and the storms' drift in double (the frame's share of a tick's step is a
// fraction); the zoom is taken back from g_cameraZoom when something else has set it.
static double s_cameraZoomExact;
static double s_cameraZoomRateExact;
static double s_stormDriftCarryX;
static double s_stormDriftCarryY;
#endif

#ifdef PIRATES_PVP
// The peer's name over their flagship -- the great pirates' identifier, applied to a player's ship (Phase 4 task
// 4's draw half: the name is the career save's character name, riding STATUS). Drawn whenever the peer's hull
// draws -- WorldToScreen culls the off-screen, as the ships' labels do -- in the ships' labels' own style, size
// and tilt, so a peer's ship reads like a great pirate's. The moored peer in port gets its name too. With the
// mesh (Phase 4's game layer) every named peer in the session draws its label.
static void DrawPeerNameLabel(int cameraDistance)
{
    NetView v;
    Net_GetView(&v);
    int labelCloseView = g_gameFlags & GF_CloseView;
    g_hudTextSize = 50;
    g_hudTextSize = (labelCloseView ? 600 : 1200) * g_hudTextSize * g_mapViewScale / (cameraDistance + 500);
    int tilt = ANGLE_DEGREES(labelCloseView ? -90 : -70);
    for (int pi = 0; pi < v.nPeers; pi++) {
        const NetPeerView* p = &v.peers[pi];
        if ((p->where != NET_WHERE_OVERWORLD && p->where != NET_WHERE_ASHORE && p->where != NET_WHERE_BATTLE) ||
            p->name[0] == 0) {
            continue;
        }
        int screenX;
        int screenY;
        if (!WorldToScreen(p->xPosHi / HI_PER_MED, p->yPosHi / HI_PER_MED, 30, &screenX, &screenY)) {
            continue; // off-screen, as the hull is
        }
        DrawWorldText(p->name, s_textColour, p->xPosHi / HI_PER_MED,
                      p->yPosHi / HI_PER_MED - (g_worldTextHeading != 0 ? 0 : 500), 625, 0, tilt,
                      g_worldTextHeading, 500, s_worldTextAlign, NULL);
    }
}
#endif

void SailingRender(int x, int y, void (*placeCamera)(), bool updateSounds)
{
#ifdef PIRATES_MODERN
    g_sailingDrawnFrames++;
    double ticks = SailingFrameTicks();
    int crossed = SailingTicksCrossed();
#endif
#ifdef PIRATES_MODERN
    // The point the camera follows to the fraction of a Med unit when it is the flagship's (the landing party's is
    // drawn in whole units and followed in them): the ships are drawn so (DrawModelAtF), and a ship moves less than a
    // unit a frame at high frame rates, so in whole units the world stepped against the flagship on some frames.
    const double toRadians = 6.283185307179586 / 4294967296.0;
    bool followsFlagship = x == g_ships[0].xPosHi / HI_PER_MED && y == g_ships[0].yPosHi / HI_PER_MED;
    double exactX = followsFlagship ? g_ships[0].xPosHi / (double)HI_PER_MED : x;
    double exactY = followsFlagship ? g_ships[0].yPosHi / (double)HI_PER_MED : y;
#endif
    if (!(g_gameFlags & GF_CloseView)) {
        int heading = g_ships[0].heading;
        x += SafeGetAxisAlignedDistance(heading, 500);
        y += SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, 500) - 500;
#ifdef PIRATES_MODERN
        exactX += 500 * sin((double)heading * toRadians);
        exactY += 500 * sin((double)(int)(heading + ANGLE_QUARTER_TURN) * toRadians) - 500;
#endif
    }
    NiAVObjectPtr unusedObjects[8];
    CheckIfOffTheMap(x, y, false, true, false);
    int halfDivisor = (g_mapViewScale + 1) / 2;
    g_pLandscapeManager->m_unused10 = (float)halfDivisor * g_pLandscapeManager->m_unused10Default;
    g_pLandscapeManager->UpdateStreaming(x, y);
#ifdef PIRATES_MODERN
    // The step a tick toward noon, for each tick the frame crosses.
    if (!g_bHoldTimeOfDay && g_worldTimeOfDay != s_sailingNoon && crossed != 0) {
        for (int tick = crossed; tick > 0 && g_worldTimeOfDay != s_sailingNoon; tick--) {
            g_worldTimeOfDay = ((g_worldTimeOfDay & 3) + 4 + g_worldTimeOfDay) % s_clockWrap;
        }
        SetTimeOfDay(g_worldTimeOfDay);
    }
#else
    if (!g_bHoldTimeOfDay && g_worldTimeOfDay != s_sailingNoon) {
        g_worldTimeOfDay = ((g_worldTimeOfDay & 3) + 4 + g_worldTimeOfDay) % s_clockWrap;
        SetTimeOfDay(g_worldTimeOfDay);
    }
#endif
    unsigned int gameFlags = g_gameFlags;
    g_sailingFrameMarker = 16;
    g_unusedSailingReset = 16;
#ifdef PIRATES_MODERN
    g_smoothedFlagshipHeading += (int)((g_ships[0].heading - g_smoothedFlagshipHeading) * EaseOverFrame(1.0 / 8, ticks));
#else
    g_smoothedFlagshipHeading += (g_ships[0].heading - g_smoothedFlagshipHeading) / 8;
#endif
    g_cameraAimX = x;
    g_cameraTargetX = x;
    g_cameraAimY = y;
    g_cameraTargetY = y;

    // The camera.
    int closeView = gameFlags & GF_CloseView;
    int zoomTarget = g_cameraZoomTarget * 2 / 3;
    int zoomMin = closeView ? 70 : 20;
    int zoomMax = closeView ? 300 : 250;
    if (zoomTarget < zoomMin) {
        zoomTarget = zoomMin;
    }
    if (zoomTarget > zoomMax) {
        zoomTarget = zoomMax;
    }
#ifdef PIRATES_MODERN
    // The original's step a tick over the frame's ticks (render/CameraOrbit.h's StepTurnRateFrame).
    if ((int)s_cameraZoomExact != g_cameraZoom) {
        s_cameraZoomExact = g_cameraZoom;
    }
    if ((int)s_cameraZoomRateExact != g_cameraZoomRate) {
        s_cameraZoomRateExact = g_cameraZoomRate;
    }
    s_cameraZoomRateExact = StepTurnRateFrame(s_cameraZoomExact, zoomTarget * 8, s_cameraZoomRateExact,
                                              g_cameraZoomAcceleration, 70, 0, ticks);
    g_cameraZoomRate = (int)s_cameraZoomRateExact;
    if (!(gameFlags & GF_Paused)) {
        s_cameraZoomExact += s_cameraZoomRateExact * ticks;
        g_cameraZoom = (int)s_cameraZoomExact;
    }
    int zoom = g_cameraZoom;
#else
    int zoom = g_cameraZoom;
    g_cameraZoomRate = StepTurnRate(zoom, zoomTarget * 8, g_cameraZoomRate, g_cameraZoomAcceleration, 70, 0);
    if (!(gameFlags & GF_Paused)) {
        zoom += g_cameraZoomRate;
        g_cameraZoom = zoom;
    }
#endif
    if (zoom < 100) {
        zoom = 100;
        g_cameraZoom = 100;
    }
#ifdef PIRATES_MODERN
    static double s_zoomLevelOffsetExact = g_zoomLevel * 500;
    s_zoomLevelOffsetExact += (g_zoomLevel * 500 - s_zoomLevelOffsetExact) * EaseOverFrame(1.0 / 10, ticks);
    int s_zoomLevelOffset = (int)s_zoomLevelOffsetExact;
#else
    static int s_zoomLevelOffset = g_zoomLevel * 500;
    s_zoomLevelOffset += (g_zoomLevel * 500 - s_zoomLevelOffset) / 10;
#endif
    int cameraDistance = zoom * 3 / 2 * g_mapViewScale / 2 + s_zoomLevelOffset;
#ifdef PIRATES_MODERN
    // The same without the whole units of the zoom's eases: as the camera eases in and out it otherwise moved a unit or
    // so on some frames and none on others, against the ships drawn to the fraction (DrawModelAtF).
    double cameraDistanceExact = (s_cameraZoomExact < 100 ? 100 : s_cameraZoomExact) * 3 / 2 * g_mapViewScale / 2
                                 + s_zoomLevelOffsetExact;
#endif
    if (placeCamera != NULL) {
        placeCamera();
    } else if (!closeView) {
        int distance = ((cameraDistance - 2500) / 3 + 2500) * g_mapViewScale / 4;
        cameraDistance = distance;
        if (distance > 5000) {
            distance = 5000;
            cameraDistance = distance;
        } else if (distance < 500) {
            distance = 500;
            cameraDistance = distance;
        }
#ifdef PIRATES_BUGFIX
        // The near plane follows the zoom level in, and past level -12 (the keyboard's nearest is -13, the pad's -18)
        // it reached 0 and went behind the camera: the depth buffer lost its precision and the sea flickered in
        // colours. It stops at s_overheadNearPlaneMin, well short of the camera's nearest distance.
        int nearPlane = g_zoomLevel * 80 + 1000;
        if (nearPlane < s_overheadNearPlaneMin) {
            nearPlane = s_overheadNearPlaneMin;
        }
        SetCameraNearFar(g_spCamera, (float)nearPlane, (float)(g_zoomLevel * 80 + 75000));
#else
        SetCameraNearFar(g_spCamera, (float)(g_zoomLevel * 80 + 1000), (float)(g_zoomLevel * 80 + 75000));
#endif
#ifdef PIRATES_MODERN
        double distanceExact = ((cameraDistanceExact - 2500) / 3 + 2500) * g_mapViewScale / 4;
        if (distanceExact > 5000) {
            distanceExact = 5000;
        } else if (distanceExact < 500) {
            distanceExact = 500;
        }
        PlaceCameraF((float)exactX, (float)(exactY - distanceExact * 128 / 40), (float)(distanceExact * 80 / 40), 0,
                     ANGLE_DEGREES(30), 0, GameplayFov(ANGLE_DEGREES(50)));
#else
        PlaceCamera(g_cameraTargetX, g_cameraTargetY - distance * 128 / 40, distance * 80 / 40, 0, ANGLE_DEGREES(30), 0,
                     ANGLE_DEGREES(50));
#endif
        g_worldTextHeading = 0;
    } else {
        int inLandingParty = g_gameFlags & GF_InLandingParty;
        int heading = g_ships[0].heading;
        if (inLandingParty) {
            g_cameraTargetX = g_landingParty.xPosHi[0] / HI_PER_MED;
            g_cameraTargetY = g_landingParty.yPosHi[0] / HI_PER_MED;
            heading = g_landingParty.heading[0];
        }
#ifdef PIRATES_MODERN
        // Over the frame's ticks; the heading's difference wrapped as the original's int one.
        double turnRate = StepTurnRateFrame(0.0, (double)(int)(heading - g_sailingCameraHeading), g_cameraTurnRate,
                                            ANGLE_DEGREES(0.25), ANGLE_DEGREES(5), 0, ticks);
        g_cameraTurnRate = (int)turnRate;
        g_sailingCameraHeading += (int)(turnRate * ticks);
#else
        g_cameraTurnRate =
            StepTurnRate(g_sailingCameraHeading, heading, g_cameraTurnRate, ANGLE_DEGREES(0.25), ANGLE_DEGREES(5), 0);
        g_sailingCameraHeading += g_cameraTurnRate;
#endif
        g_worldTextHeading = g_sailingCameraHeading;
        if (inLandingParty) {
            SetCameraNearFar(g_spCamera, 500.0f, (float)((g_landingParty.groundHeight[0] * 5 + 12500) * 2));
            int cameraHeading = g_sailingCameraHeading;
            int behindY = g_landingParty.yPosHi[0] / HI_PER_MED
                          - SafeGetAxisAlignedDistance(cameraHeading + ANGLE_QUARTER_TURN, 400);
            int behindX = g_landingParty.xPosHi[0] / HI_PER_MED - SafeGetAxisAlignedDistance(cameraHeading, 400);
            g_pLandscapeManager->GetGroundHeight(true, (float)behindX, (float)behindY, true);
            int orbitDistance = (g_gameFlags & GF_Digging) ? 1000 : 6000 / (g_difficulty + 2);
            int targetZ = ((g_gameFlags & GF_Digging) ? 250 : 750 / (g_difficulty + 2))
                          + g_landingParty.groundHeight[0];
            OrbitCamera(g_cameraTargetX, g_cameraTargetY, targetZ, g_sailingCameraHeading,
                        ANGLE_DEGREES(35) - g_landingParty.groundHeight[0] * 150000, orbitDistance, 0,
                        ANGLE_DEGREES(40));
        } else {
            cameraDistance /= 3;
            SetCameraNearFar(g_spCamera, 500.0f, 30000.0f);
#ifdef PIRATES_MODERN
            cameraDistanceExact /= 3;
            OrbitCameraF((float)exactX, (float)exactY, (float)((cameraDistanceExact + 5000) / 8),
                         g_sailingCameraHeading, ANGLE_DEGREES(20) - (int)(cameraDistanceExact * 19884),
                         (float)((cameraDistanceExact + 8000) * 32 / 50), 0, ANGLE_DEGREES(40));
#else
            OrbitCamera(g_cameraTargetX, g_cameraTargetY, (cameraDistance + 5000) / 8, g_sailingCameraHeading,
                        ANGLE_DEGREES(20) - cameraDistance * 19884, (cameraDistance + 8000) * 32 / 50, 0,
                        ANGLE_DEGREES(40));
#endif
        }
    }

    // The flagship: rocking on the swell, heeled by the wind.
    int heading = g_ships[0].heading;
    g_sailingFrameMarker = 16;
    g_unusedSailingReset = 16;
    int windAngle = g_defaultWindFromHeading - heading;
    int windOffBow = abs(windAngle);
    g_nearestTownDistance = 1000;
    if (windOffBow > ANGLE_QUARTER_TURN) {
        windAngle = (ANGLE_HALF_TURN - windOffBow) * Sign(windAngle);
    }
    int windHeel = windAngle / 80 * g_windSpeed;
#ifdef PIRATES_MODERN
    int bob = SafeGetAxisAlignedDistance((int)(long long)(SailingTickClock() * ANGLE_DEGREES(6)), ANGLE_DEGREES(7));
#else
    int bob = SafeGetAxisAlignedDistance(g_sailingFrameCount * ANGLE_DEGREES(6), ANGLE_DEGREES(7));
#endif
    int pitch = SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, bob);
    int roll = SafeGetAxisAlignedDistance(heading, bob * 4 / g_shipTypes[g_ships[0].type].size);
    if (g_gameFlags & GF_InLandingParty) {
        roll /= 10;
        pitch /= 10;
    }
    int seaLevel = (int)g_pWater->m_height;
#ifdef PIRATES_DC
    int kind = DcShipKind(g_ships[0].type);  // the Carrack's own model (2004: helper C9)
#else
    int kind = g_ships[0].type % SHIP_KINDS;
#endif
    SceneModel* model;
    if (g_shipTypes[g_ships[0].type].fullModel < 0) {
#ifdef PIRATES_MODERN
        // The trim eased over the frame's share of a tick (sailing/FleetAndLandmarks.cpp's ships do the same).
        g_ships[0].sailTrimTimeMs = (short)GetSailTrimTimeOverFrame(0, kind, g_windFromHeading, heading,
                                                                    g_ships[0].sailTrimTimeMs, SailingFrameTicks());
#else
        g_ships[0].sailTrimTimeMs = (short)GetSailTrimTime(0, kind, g_windFromHeading, heading,
                                                           g_ships[0].sailTrimTimeMs);
#endif
        model = GetShipModel(g_ships[0].type, 0, 1);
#ifdef PIRATES_DC
        int size = (DcShipTier(g_ships[0].type) + 6) * g_mapViewScale * 5  // Carrack tier 1
#else
        int size = (g_ships[0].type / SHIP_KINDS + 6) * g_mapViewScale * 5
#endif
                   / ((g_gameFlags & (GF_HalfScale | GF_InLandingParty)) == GF_HalfScale ? 4 : 2);
#ifdef PIRATES_MODERN
        DrawModelAtF(model, (float)(g_ships[0].xPosHi / (double)HI_PER_MED),
                     (float)(g_ships[0].yPosHi / (double)HI_PER_MED), (float)seaLevel,
                     g_ships[0].heading + ANGLE_HALF_TURN, roll, pitch - g_ships[0].turnRate * 8 - windHeel, -1,
                     g_currentScaledInputLogTimeMs, size);
#else
        DrawModelAt(model, g_ships[0].xPosHi / HI_PER_MED, g_ships[0].yPosHi / HI_PER_MED, seaLevel,
                    g_ships[0].heading + ANGLE_HALF_TURN,
                    roll, pitch - g_ships[0].turnRate * 8 - windHeel, -1, g_currentScaledInputLogTimeMs, size);
#endif
        model->SetAnimationTime(SHA_SailTrim, g_ships[0].sailTrimTimeMs);
        model->SetOpacity(100, 0);
        model->SetSailSpread((g_player.gameFlags & PGF_FullSails) ? 100 : 50);
        if (updateSounds) {
            UpdateSailingSounds(model, g_ships[0].speed);
            StopFarLandmarkSounds(g_ships);
        }
        model->SetPennant(100);
        model->SetShipNation(g_nationCodes[NAT_Pirate], false, true);
        RefreshPlayerSkin(model);
        model->SetZRotation(g_windFromHeading - g_ships[0].heading - ANGLE_HALF_TURN);
        if (g_shipTypes[g_ships[0].type].fullModel < 0) {
#ifdef PIRATES_DC
            model->SetHullShader(DcSharedShipKind(g_ships[0].type) != 0);
#else
            model->SetHullShader(g_ships[0].type % SHIP_KINDS != 0);
#endif
            int sailDamage = g_ships[0].sailDamage;
            if (sailDamage < 0) {
                sailDamage = 0;
            } else if (sailDamage > s_sinkingHull) {
                sailDamage = s_sinkingHull;
            }
            model->SetSailDamage(sailDamage);
            int hullDamage = g_ships[0].hullDamage;
            if (hullDamage < 0) {
                hullDamage = 0;
            } else if (hullDamage > s_sinkingHull) {
                hullDamage = s_sinkingHull;
            }
            model->SetHullDamage(hullDamage);
            model->SetCottonSails((unsigned char)((unsigned char)g_ships[0].upgrades >> 1 & 1));
            model->SetCopperPlating((unsigned char)g_ships[0].upgrades & SU_CopperPlating);
        }
        if (g_ships[0].hullDamage >= s_damageSmokeHull) {
            int hullSize = g_shipTypes[g_ships[0].type].size;
#ifdef PIRATES_MODERN
            DrawModelAtF(&g_burningSmokeModels[BURNING_SMOKE_MEDIUM], (float)(g_ships[0].xPosHi / (double)HI_PER_MED),
                         (float)(g_ships[0].yPosHi / (double)HI_PER_MED), (float)((hullSize * 10 - 10) / 50),
                         g_ships[0].heading + ANGLE_HALF_TURN, ANGLE_DEGREES(20), 0, -1,
                         g_currentScaledInputLogTimeMs, hullSize * 8 + 20);
#else
            DrawModelAt(&g_burningSmokeModels[BURNING_SMOKE_MEDIUM], g_ships[0].xPosHi / HI_PER_MED,
                        g_ships[0].yPosHi / HI_PER_MED,
                        (hullSize * 10 - 10) / 50, g_ships[0].heading + ANGLE_HALF_TURN, ANGLE_DEGREES(20), 0, -1,
                        (int)(g_currentScaledInputLogTimeSecs * 1000.0f), hullSize * 8 + 20);
#endif
        }
    } else {
#ifdef PIRATES_DC
        int size = (DcShipTier(g_ships[0].type) + 6) * g_mapViewScale * 5 / 2;
#else
        int size = (g_ships[0].type / SHIP_KINDS + 6) * g_mapViewScale * 5 / 2;
#endif
#ifdef PIRATES_MODERN
        model = DrawModelAtF(&g_shipTypeModels[kind], (float)(g_ships[0].xPosHi / (double)HI_PER_MED),
                             (float)(g_ships[0].yPosHi / (double)HI_PER_MED), (float)seaLevel,
                             heading + ANGLE_HALF_TURN,
                             roll, pitch - g_ships[0].turnRate * 8 - windHeel, -1, 0, size);
#else
        model = DrawModelAt(&g_shipTypeModels[kind], g_ships[0].xPosHi / HI_PER_MED, g_ships[0].yPosHi / HI_PER_MED,
                            seaLevel,
                            heading + ANGLE_HALF_TURN, roll, pitch - g_ships[0].turnRate * 8 - windHeel, -1, 0,
                            size);
#endif
        model->SetOpacity(100, 0);
    }
#ifdef PIRATES_MODERN
    UpdateShipWake(model, 1, 0, SailingGameTickClock());
#else
    UpdateShipWake(model, 1, 0, g_elapsedGameTicks);
#endif
#ifdef PIRATES_PVP
    DrawPeerFlagship();
    DrawPeerNameLabel(cameraDistance);
#endif
    if (g_ships[0].sailDamage + g_ships[0].hullDamage != 0) {
        g_textFormatter.SetText("Crew:@NUM Cannon:@NUM Damage:@NUM/@NUM%", g_player.crew, g_player.stock[GT_Cannons],
                          (int)g_ships[0].hullDamage, (int)g_ships[0].sailDamage);
    } else {
        g_textFormatter.SetText("Crew:@NUM Cannon:@NUM", g_player.crew, g_player.stock[GT_Cannons]);
    }
    if (!(g_gameFlags & GF_Paused)) {
        g_routeSearches -= g_routeSearches / 8;
        g_sailDirectionCalls -= g_sailDirectionCalls / 8;
    }
    if (g_gameFlags & GF_DebugMode) {
        int shipCount = 0;
        for (Ship* s = &g_ships[FLEET_SIZE]; s < &g_ships[SHIP_COUNT]; s++) {
            if (s->type != ST_None) {
                shipCount++;
            }
        }
        g_textFormatter.SetText("nF:@NUM nVisible:@NUM SMcalls:@NUM SMcalled:@NUM", shipCount, g_shipsInView,
                                g_routeSearches,
                          g_sailDirectionCalls);
        g_hudTextSize = 75;
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, 24, 75,
                    g_nearestShipDistance < s_shipFireRange ? s_shipNearColour : s_textColour, HUD_ALIGN_CENTRED,
                    -1, 0);
    } else {
        g_textFormatter.SetText("Wind: @NUM", g_windFromHeading / s_renderDegree);
        g_textFormatter.SetText((g_player.gameFlags & PGF_FullSails) ? "Full Sails" : "Battle Sails");
    }

    // The wind eases toward the wind offset; every 16 ticks the offset wanders.
#ifdef PIRATES_MODERN
    g_windFromHeading += (int)(((g_windOffset * g_difficulty + 0x15555540) * 3 - g_windFromHeading)
                               * EaseOverFrame(1.0 / 32, ticks));
    if (SailingTickDue(16, 0) && !(g_gameFlags & GF_Paused)) {
#else
    g_windFromHeading += ((g_windOffset * g_difficulty + 0x15555540) * 3 - g_windFromHeading) / 32;
    if (!(g_sailingFrameCount & 15) && !(g_gameFlags & GF_Paused)) {
#endif
        g_windOffset += g_windOffsetChangeRate * 0x2d82d;
        int change = rand() % 11;
        g_windOffsetChangeRate = -(g_windOffset / s_renderDegree / 4) - g_windOffsetChangeRate / 16
                                 + g_windOffsetChangeRate - 5 + change;
    }

    // The ships near the flagship or under the cursor: their labels, hails and warning shots.
#ifdef PIRATES_MODERN
    const int hailLineFrames = s_hailLineFrames * g_shipHailPercent / 100;
#else
    const int hailLineFrames = s_hailLineFrames;
#endif
    for (int i = FLEET_SIZE; i < SHIP_COUNT; i++) {
        Ship& s = g_ships[i];
        bool hovered = false;
        if (s.screenX != SHIP_OFF_SCREEN) {
            if (GetRoughDistanceFromComponents(s.screenX - g_cursorX, s.screenY - g_cursorY) < g_hudWidth / 16) {
                hovered = true;
            }
        }
        short type = s.type;
        s.screenX = SHIP_OFF_SCREEN;
        if (type == ST_None || (s.flags & SF_Docked)) {
            continue;
        }
        if (!((g_nearestShipDistance < s_nearestShipLabelRange && i == g_nearestShip)
              || GetRoughDistanceBetweenShips(0, i)
                     < ((s.flags & SF_Persistent) ? s_persistentShipLabelRange : s_shipLabelRange)
              || hovered)) {
            s.hailFrame = -1;
            continue;
        }
        if (s.hullDamage >= s_sinkingHull) {
            continue;
        }
        int screenX;
        int screenY;
        g_strBuffer[0] = '\0';
        if (!WorldToScreen(s.xPosHi / HI_PER_MED, s.yPosHi / HI_PER_MED, 30, &screenX, &screenY)) {
            continue;
        }
        if (g_lastSailingEventFrame < g_sailingFrameCount) {
            g_lastSailingEventFrame = g_sailingFrameCount;
        }
        s.screenY = (short)screenY;
        s.screenX = (short)screenX;
        g_hudTextSize = 50;
        if (s.flags & SF_HasTopPirate) {
            g_textFormatter.AppendText(" (@TOP10!)", g_topPirateNames[s.stock.topPirate.topPirateOwner]);
        } else {
            switch (s.career) {
                case CAR_PirateHunter:
                    g_textFormatter.SetText("@NATIONALITY pirate-hunter", (int)s.nation);
                    break;
                case CAR_Privateer:
                    g_textFormatter.SetText("@NATIONALITY privateer", (int)s.nation);
                    break;
                case CAR_Raider:
                    g_textFormatter.SetText("@NATIONALITY raider", (int)s.nation);
                    break;
                case CAR_Smuggler:
                    g_textFormatter.SetText("@NATIONALITY smuggler", (int)s.nation);
                    break;
            }
        }
        short missionIndex = s.missionIndex;
        if (s.flags & SF_HasVillain) {
            if (missionIndex <= 0) {
#ifdef PIRATES_DC
                g_textFormatter.SetText(IsDcEnabled(DC_VillainPools) ? "Evil Foreigner!" : "Evil Spaniard!");
#else
                g_textFormatter.SetText("Evil Spaniard!");
#endif
            } else {
                int questIndex = g_missions[missionIndex].villainQuestIndex;
                if (questIndex > 0) {
                    int villain = g_villainQuests[questIndex].villain;
                    if (villain >= V_Mendoza) {
#ifdef PIRATES_DC
                        g_textFormatter.SetText("@EVILNAME", DcEvilName(villain, missionIndex));  // this ship's own
#else
                        g_textFormatter.SetText("@EVILNAME", g_evilNames[villain - V_Mendoza]);
#endif
                    } else if (villain >= V_Chatterly) {
                        g_textFormatter.SetText("Mr. @NPCNAME", g_criminalNames[villain - V_Chatterly]);
                    } else {
                        g_textFormatter.SetText("@TOP10", g_topPirateNames[villain]);
                    }
                }
            }
            s.hailFrame = -1;
        } else if (missionIndex > 0) {
            g_strBuffer[0] = '\0';
            AppendShipMissionDescription(missionIndex);
            s.flags = s.flags & ~SF_MissionUnseen;
        }
        if (g_gameFlags & GF_DebugMode) {
            g_textFormatter.AppendText("@NUM @NUM", i, (int)s.fade);
        }
        if (abs(s.fade) < 50 || (g_gameFlags & GF_DebugMode)) {
            int labelCloseView = g_gameFlags & GF_CloseView;
            g_hudTextSize = (labelCloseView ? 600 : 1200) * g_hudTextSize * g_mapViewScale
                                    / (cameraDistance + 500);
            int tilt = ANGLE_DEGREES(labelCloseView ? -90 : -70);
            DrawWorldText(g_strBuffer, s_textColour, s.xPosHi / HI_PER_MED,
                          s.yPosHi / HI_PER_MED - (g_worldTextHeading != 0 ? 0 : 500),
                          625, 0, tilt, g_worldTextHeading, 500, s_worldTextAlign, NULL);
        }
        g_strBuffer[0] = '\0';
        if (s.flags & SF_FollowingPlayer) {
            continue;
        }
        short port = (s.flags & SF_ReturningHome) ? s.startingCity : s.destinationCity;
        g_strBuffer[0] = '\0';
        if (g_player.favorWithNations[s.nation] < g_nearestShipDistance / -10 && s.maneuverability < 3) {
            g_textFormatter.SetText("Stay clear you scurvy Pirate!");
            if (s.flags & SF_Plundered) {
                g_textFormatter.SetText("No valuables on board.");
            }
#ifdef PIRATES_MODERN
            if (OneInOverFrame(2000 / (s.cannon + 5), ticks) && !(s.flags & SF_Plundered)
#else
            if (rand1(2000 / (s.cannon + 5)) == 0 && !(s.flags & SF_Plundered)
#endif
                && g_nearestShipDistance < s_traderFireRange) {
                FireMapShot(s_shipShotHeight, s.xPosHi / HI_PER_MED, s.yPosHi / HI_PER_MED,
                            g_ships[0].xPosHi / HI_PER_MED,
                            g_ships[0].yPosHi / HI_PER_MED, s.heading | 1, MSF_None, MAP_SHOT_NO_CITY, true);
            }
        }
        if ((GetRoughDistanceBetweenShips(0, i) <= s_shipLabelRange && g_nearestShip == i) || hovered) {
            int days = (g_elapsedGameTicks - s.createdTime) * s_daysPerMonth / TICKS_PER_MONTH;
            if (hovered && s.hailFrame >= s_hailLines * hailLineFrames) {
                s.hailFrame = 1;
            }
            switch (s.hailFrame / hailLineFrames) {
                case 0:
                    GetShipName(i);
                    g_textFormatter.SetText("@NATIONALITY @SHIPTYPE '@SHIPNAME'", (int)s.nation, (int)s.type,
                                            g_sTmpShipName);
#ifdef PIRATES_MODERN
                    // The hail's frames are ticks: its sounds on the frame that crosses into theirs.
                    if (crossed != 0 && s.hailFrame == 0 && g_sailingFrameCount > g_lastHailTick + s_hailGapTicks
#else
                    if (s.hailFrame == 0 && g_sailingFrameCount > g_lastHailTick + s_hailGapTicks
#endif
                        && !(s.flags & SF_FollowingPlayer)) {
                        QueuePlaySound3D(S3D_Sailing_Yell1, NiPoint3(g_ships[0].xPosHi * 0.001f,
                                                                     g_ships[0].yPosHi * 0.001f, 0.0f), -1, -1, -1,
                                  -1, NULL, -1.0f, -1);
                        if (g_lastSailingEventFrame < g_sailingFrameCount) {
                            g_lastSailingEventFrame = g_sailingFrameCount;
                        }
                    }
#ifdef PIRATES_MODERN
                    if (crossed != 0 && s.hailFrame == s_hailAnswerFrame
                        && g_sailingFrameCount > g_lastHailTick + s_hailAnswerGapTicks
#else
                    if (s.hailFrame == s_hailAnswerFrame && g_sailingFrameCount > g_lastHailTick + s_hailAnswerGapTicks
#endif
                        && !(s.flags & SF_FollowingPlayer)) {
                        g_lastHailTick = g_sailingFrameCount;
                        QueuePlaySound3D(g_player.favorWithNations[s.nation] < 0 ? S3D_Sailing_YellNegative
                                                                                 : S3D_Sailing_Yell2,
                                  NiPoint3(s.xPosHi * 0.001f, s.yPosHi * 0.001f,
                                           0.0f), -1, -1, -1, -1, NULL, -1.0f, -1);
                    }
                    break;
                case 1:
                    if (days < s_daysOutBeforeWeeks) {
                        if (days < s_minDaysOut) {
                            days = s_minDaysOut;
                        } else if (days > s_maxDaysOut) {
                            days = s_maxDaysOut;
                        }
                        g_textFormatter.SetText("'We're @NUM days out of @CITYNAME.'", days,
                                                g_cityNames[s.startingCity]);
                    } else {
                        g_textFormatter.SetText("'We're @NUM weeks out of @CITYNAME.'", days / s_daysPerWeek,
                                                g_cityNames[s.startingCity]);
                    }
                    break;
                case 2:
                    if (!(s.flags & SF_ReturningHome) && g_cityStats[s.startingCity].nation == s.nation) {
                        g_textFormatter.SetText("'We're bound for @CITYNAME.' (@NATIONALITY @LOCTYPE)",
                                                g_cityNames[port],
                                          (int)g_cityStats[(s.flags & SF_ReturningHome) ? s.startingCity
                                                                                                  : s.destinationCity]
                                              .nation,
                                          g_cityStats[port].type);
                    } else {
                        g_textFormatter.SetText("'We're returning to @CITYNAME.' (@NATIONALITY @LOCTYPE)",
                                                g_cityNames[port],
                                          (int)g_cityStats[(s.flags & SF_ReturningHome) ? s.startingCity
                                                                                                  : s.destinationCity]
                                              .nation,
                                          g_cityStats[port].type);
                    }
                    break;
            }
            if (s.hailFrame % hailLineFrames > hailLineFrames - (s_hailLineFrames - s_hailAnswerFrame - 1)) {
                g_strBuffer[0] = '\0';
                if (g_player.favorWithNations[s.nation] * 2 < g_nearestShipDistance / -10) {
                    g_textFormatter.SetText("Stay clear you scurvy Pirate!");
                }
            }
#ifdef PIRATES_MODERN
            s.hailFrame += crossed;
#else
            s.hailFrame++;
#endif
        }
        // A pirate hunter fires at a ship of the player's fleet, aiming ahead of it.
        if (s.career == CAR_PirateHunter) {
            g_textFormatter.SetText("Stand and fight you yellow-bellied Pirate!");
#ifdef PIRATES_MODERN
            if (OneInOverFrame(g_nearestShipDistance * 40 / 250 + 10, ticks) && g_nearestShipDistance < s_shipFireRange) {
#else
            if (rand1(g_nearestShipDistance * 40 / 250 + 10) == 0 && g_nearestShipDistance < s_shipFireRange) {
#endif
                int target;
                do {
                    target = rand() % FLEET_SIZE;
                } while (g_ships[target].type == ST_None);
                int spread = rand1(2000 / (g_difficulty + 1));
                int across = g_ships[target].heading + ANGLE_QUARTER_TURN;
                int spreadY = SafeGetAxisAlignedDistance(across, spread);
                int leadY = SafeGetAxisAlignedDistance(across, g_ships[target].speed * 2);
                int spreadX = rand1(2000 / (g_difficulty + 1));
                int aimY = g_ships[target].yPosHi / HI_PER_MED + leadY + spreadY;
                int aimX = SafeGetAxisAlignedDistance(g_ships[0].heading, g_ships[0].speed * 2)
                           + SafeGetAxisAlignedDistance(g_ships[target].heading,
                                                        spreadX) + g_ships[target].xPosHi / HI_PER_MED;
                FireMapShot(s_shipShotHeight, s.xPosHi / HI_PER_MED, s.yPosHi / HI_PER_MED, aimX, aimY,
                            MAP_SHOT_ANY_HEADING,
                            MSF_None,
                            MAP_SHOT_NO_CITY, true);
            }
        }
        if (s.flags & SF_HasTopPirate) {
            if (!(s.hailFrame / hailLineFrames & 1)) {
                g_textFormatter.SetText("Fear the dread pirate @TOP10!",
                                        g_topPirateNames[s.stock.topPirate.topPirateOwner]);
            } else {
                g_textFormatter.SetText("Argggh matey, avast ye lubbers!");
            }
            if (g_topPirates[s.stock.topPirate.topPirateOwner].flags & TPF_PlayerGotTreasure) {
                g_textFormatter.SetText("You're a no-good treasure stealer!");
            }
#ifdef PIRATES_MODERN
            if (OneInOverFrame(g_nearestShipDistance * 120 / 250 + 20, ticks) && g_nearestShipDistance < s_shipFireRange) {
#else
            if (rand1(g_nearestShipDistance * 120 / 250 + 20) == 0 && g_nearestShipDistance < s_shipFireRange) {
#endif
                int spreadY = rand1(1000 / (g_difficulty + 1));
                int flagshipHeading = g_ships[0].heading;
                int leadY = SafeGetAxisAlignedDistance(flagshipHeading + ANGLE_QUARTER_TURN, g_ships[0].speed * 2);
                int spreadX = rand1(1000 / (g_difficulty + 1));
                int aimY =
                    g_ships[0].yPosHi / HI_PER_MED + SafeGetAxisAlignedDistance(flagshipHeading, spreadY) + leadY;
                int aimX = SafeGetAxisAlignedDistance(flagshipHeading, g_ships[0].speed * 2)
                           + SafeGetAxisAlignedDistance(flagshipHeading, spreadX) + g_ships[0].xPosHi / HI_PER_MED;
                FireMapShot(s_shipShotHeight, s.xPosHi / HI_PER_MED, s.yPosHi / HI_PER_MED, aimX, aimY, s.heading | 1,
                            MSF_None,
                            MAP_SHOT_NO_CITY, true);
            }
        }
        if (s.flags & SF_HasVillain) {
            g_textFormatter.SetText("EVIL!");
#ifdef PIRATES_MODERN
            if (OneInOverFrame(g_nearestShipDistance * 120 / 250 + 20, ticks) && g_nearestShipDistance < s_shipFireRange) {
#else
            if (rand1(g_nearestShipDistance * 120 / 250 + 20) == 0 && g_nearestShipDistance < s_shipFireRange) {
#endif
                int aimY = g_ships[0].yPosHi / HI_PER_MED
                           + SafeGetAxisAlignedDistance(g_ships[0].heading + ANGLE_QUARTER_TURN, rand() % 2000);
                int aimX =
                    SafeGetAxisAlignedDistance(g_ships[0].heading, rand() % 2000) + g_ships[0].xPosHi / HI_PER_MED;
                FireMapShot(s_shipShotHeight, s.xPosHi / HI_PER_MED, s.yPosHi / HI_PER_MED, aimX, aimY, s.heading | 1,
                            MSF_None,
                            MAP_SHOT_NO_CITY, true);
            }
        }
        if (g_strBuffer[0] != '\0') {
            int speechCloseView = g_gameFlags & GF_CloseView;
            g_hudTextSize = 50;
            if (!speechCloseView) {
                cameraDistance |= 1;
                g_hudTextSize = g_mapViewScale * 75000 / (cameraDistance + 1000);
            }
            if (g_gameFlags & GF_HalfScale) {
                g_hudTextSize /= 2;
            }
            int size = s.hailFrame * 30 + 200;
            if (size < 0) {
                size = 0;
            } else if (size > 500) {
                size = 500;
            }
            if (s.flags & SF_HasVillain) {
                size = 500;
            }
            int tilt = ANGLE_DEGREES(speechCloseView ? -90 : -70);
            DrawWorldText(g_strBuffer, s_textColour, s.xPosHi / HI_PER_MED, s.yPosHi / HI_PER_MED - 500, 500, 0, tilt,
                          g_worldTextHeading, size, s_worldTextAlign, NULL);
        }
        g_hudTextSize = 100;
    }

    // The ship nearest the point under the cursor (not used).
    int cursorX;
    int cursorY;
    if (ScreenToWorld(g_cursorX, g_cursorY, &cursorX, &cursorY)) {
        int nearest = MAP_WIDTH * MED_PER_LO;
        for (Ship* s = &g_ships[0]; s < &g_ships[SHIP_COUNT]; s++) {
            if (s->type != ST_None) {
                int distance = GetRoughDistanceFromComponents(cursorX - s->xPosHi / HI_PER_MED,
                                                              cursorY - s->yPosHi / HI_PER_MED);
                if (distance < nearest) {
                    nearest = distance;
                }
            }
        }
    }

    // The telescope: the spyglass at the cursor shows the world toward the point under it.
    if (g_gameFlags & GF_Spyglass) {
        int fromX;
        int fromY;
        int height;
        int lookHeading;
        int lookPitch;
        int fov;
        if (g_gameFlags & GF_InLandingParty) {
            int lookX;
            int lookY;
            if (!ScreenToWorld(g_cursorX, g_cursorY, &lookX, &lookY)) {
                goto telescopeDone;
            }
            fromX = g_landingParty.xPosHi[0] / HI_PER_MED;
            fromY = g_landingParty.yPosHi[0] / HI_PER_MED;
            int fromBottom = g_hudHeight * 5 / 6 - g_cursorY;
            int fromCentre = g_cursorX - g_hudWidth / 2;
            lookHeading = g_landingParty.heading[0]
                          - X87Ftol(atan2((double)fromCentre, (double)fromBottom) * 57.29577951308232
                                    * -RENDER_HEADING_PER_DEGREE);
            int distance = GetRoughDistanceFromComponents(lookX - fromX, lookY - fromY);
            int farPlane;
            if (g_player.specialItems[IT_Telescope] == 1) {
                farPlane = s_shoreTelescopeFar1;
            } else if (g_player.specialItems[IT_Telescope] == 2) {
                farPlane = s_shoreTelescopeFar2;
            } else {
                farPlane = s_shoreTelescopeFar;
            }
            if (distance < 125) {
                distance = 125;
            } else if (distance > 4000) {
                distance = 4000;
            }
            int lowZ = g_landingParty.groundHeight[0] + 40;
            int highZ = g_landingParty.groundHeight[0] + 500;
            float t = (distance - 125) * (1.0f / 3875.0f);
            height = (int)((highZ - lowZ) * t + lowZ);
            lookPitch = (int)(t * (float)(8 * RENDER_HEADING_PER_DEGREE) + (float)(2 * RENDER_HEADING_PER_DEGREE));
            SetCameraNearFar(g_pSpyGlass->m_spCamera, 125.0f, (float)farPlane);
            fov = ANGLE_DEGREES(25);
        } else {
            int lookX;
            int lookY;
            if (!ScreenToWorld(g_cursorX, g_cursorY, &lookX, &lookY)) {
                goto telescopeDone;
            }
            fromX = g_ships[0].xPosHi / HI_PER_MED;
            fromY = g_ships[0].yPosHi / HI_PER_MED;
            int dx = lookX - fromX;
            int dy = lookY - fromY;
            lookHeading = GetHeadingFromVector(dx, dy);
            int distance = GetRoughDistanceFromComponents(dx, dy);
            if (distance > 10000) {
                distance = 10000;
                height = 333;
            } else if (distance < 2000) {
                distance = 2000;
                height = 333;
            } else if (distance >= 1000) {
                height = 333;
            } else {
                height = (int)(500.0f - distance * 0.167f);
            }
            int farPlane;
            if (g_player.specialItems[IT_Telescope] == 1) {
                farPlane = s_seaTelescopeFar1;
            } else if (g_player.specialItems[IT_Telescope] == 2) {
                farPlane = s_seaTelescopeFar2;
            } else {
                farPlane = s_seaTelescopeFar;
            }
            SetCameraNearFar(g_pSpyGlass->m_spCamera, 1000.0f, (float)farPlane);
            fov = ((g_gameFlags & GF_InLandingParty) ? 50000 : 100000) / (distance + 1500) * s_renderDegree;
            lookPitch = (unsigned int)s_renderDegree / (unsigned int)(distance + 1000) * 10000;
        }
        g_pSpyGlass->PlaceCamera(fromX, fromY, height, lookHeading, lookPitch, 0, fov);
        g_pSpyGlass->Show(g_cursorX, g_cursorY, 50, 10);
    }
telescopeDone:

    g_elapsedYears = g_elapsedGameTicks / TICKS_PER_YEAR;
    if (g_transientMessageLife != 0) {
#ifdef PIRATES_MODERN
        g_transientMessageLife = g_transientMessageLife > crossed ? g_transientMessageLife - crossed : 0;
#else
        g_transientMessageLife--;
#endif
    } else {
        if (g_nearestShip != -1) {
            Ship& nearest = g_ships[g_nearestShip];
            if (nearest.type != ST_None && (nearest.flags & SF_InView) && !(nearest.flags & SF_Plundered)
                && g_nearestShipDistance < s_shipFireRange && !(g_gameFlags & GF_InLandingParty)
                && !(g_hintFlags & HF_CapturedShip)) {
#ifdef PIRATES_MODERN
                // With the pad, its button for the attack (input/Input.cpp's sailing map: X).
                g_textFormatter.SetText(ChoosePrompt("Press keypad '5' to attack @NATIONALITY @SHIPTYPE",
                                                     "Press <X> to attack @NATIONALITY @SHIPTYPE"),
                                        (int)nearest.nation, (int)nearest.type);
#else
                g_textFormatter.SetText("Press keypad '5' to attack @NATIONALITY @SHIPTYPE", (int)nearest.nation,
                                  (int)nearest.type);
#endif
                g_hudTextSize = 75;
            }
        }
        if ((g_gameFlags & GF_InLandingParty) && g_digProgress == 0) {
#ifdef PIRATES_MODERN
            // With the pad, its button for it (input/Input.cpp's sailing map in a landing party: Y).
            g_textFormatter.SetText(ChoosePrompt("Press 'r' to return to ship.", "Press <Y> to return to ship."));
#else
            g_textFormatter.SetText("Press 'r' to return to ship.");
#endif
            g_hudTextSize = 75;
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, 8, 75, s_hintColour, HUD_ALIGN_CENTRED, -1, 0);
        }
    }
    g_textFormatter.SetText("@NUM/@NUM", g_baseWorldRate, g_nearestShip);
    if (g_gameFlags & GF_DebugMode) {
        g_hudTextSize = 75;
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, 40, 75, s_textColour, HUD_ALIGN_CENTRED, -1, 0);
    }

    // The weather: the storm (slot 0) and the fair clouds drift with the wind; one that has drifted far behind the
    // flagship comes back ahead of it.
    int waterScale = g_mapViewScale * 50 / 2;
    if (g_pWater->m_scale != waterScale) {
        g_pWater->m_scale = waterScale;
        g_pWater->m_center = NiPoint3(-1.0f, -1.0f, -1.0f);
    }
#ifdef PIRATES_MODERN
    // The weather's drift a tick (a sixteenth of the world rate, med units) over the frame's ticks, its fraction carried.
    int driftX = 0;
    int driftY = 0;
    if (!(g_gameFlags & GF_Paused)) {
        double drift = g_worldRate * ticks / 16;
        s_stormDriftCarryX += SafeGetAxisAlignedDistance(g_windFromHeading, 65536) / 65536.0 * drift;
        s_stormDriftCarryY += SafeGetAxisAlignedDistance(g_windFromHeading + ANGLE_QUARTER_TURN, 65536) / 65536.0 * drift;
        driftX = (int)s_stormDriftCarryX;
        driftY = (int)s_stormDriftCarryY;
        s_stormDriftCarryX -= driftX;
        s_stormDriftCarryY -= driftY;
    }
#endif
    for (int slot = 0; slot < s_weatherSlots; slot++) {
        int playerY = g_playerYPosLo;
        if (g_bReseedStorm && slot == 0) {
            g_stormXMed[0] = (g_playerXPosLo + 8) * MED_PER_LO;
            g_stormYMed[0] = playerY * MED_PER_LO;
            g_bReseedStorm = 0;
        }
#ifdef PIRATES_MODERN
        g_stormXMed[slot] -= driftX;
        g_stormYMed[slot] -= driftY;
#else
        if (!(g_gameFlags & GF_Paused)) {
            int drift = g_worldRate / 16;
            g_stormXMed[slot] -= SafeGetAxisAlignedDistance(g_windFromHeading, drift);
            g_stormYMed[slot] -= SafeGetAxisAlignedDistance(g_windFromHeading + ANGLE_QUARTER_TURN, drift);
        }
#endif
        bool storm = slot == 0;
        if (g_stormXMed[slot] < g_playerXPosLo * MED_PER_LO
            && GetRoughDistanceFromComponents(g_stormXMed[slot] - g_playerXPosLo * MED_PER_LO,
                                              g_stormYMed[slot] - playerY * MED_PER_LO) > s_weatherReturnDistance) {
            g_stormXMed[slot] = (g_mapViewScale * 12 / 3 - rand() % 3 + g_playerXPosLo) * MED_PER_LO;
            int offset = rand() % 21;
            g_stormYMed[slot] =
                (offset + SafeGetAxisAlignedDistance(g_ships[0].heading + ANGLE_QUARTER_TURN, 12) - 10 + g_playerYPosLo)
                * MED_PER_LO;
            if (storm) {
                QueuePlaySound2D(S2D_Sailing_RumbleAmb, -1, -1, -1, &g_rumbleSound, -1.0f, -1);
            }
        }
        if (storm) {
#ifdef PIRATES_MODERN
            double timeMs = g_currentScaledInputLogTimeMs;  // exact: the storm's animation
#else
            int timeMs = (int)(g_currentScaledInputLogTimeSecs * 1000.0f);
#endif
            g_stormModel.Draw(g_stormXMed[0], g_stormYMed[0], 300, MakeEulerRotation(0.0f, 0.0f, 0.0f),
                              g_mapViewScale * 80, 0, timeMs);
            float scale = g_stormModel.GetRoot()->GetScale();
            g_stormRadius = scale * g_stormModel.GetRoot()->GetWorldBound().GetRadius() * 0.5f;
        } else {
            g_cloudModel.Draw(g_stormXMed[slot], g_stormYMed[slot], 500, MakeEulerRotation(0.0f, 0.0f, 0.0f),
                              g_mapViewScale * 250, -1, 0);
        }
    }

    // The map cells, and the music: the sea's once after the sounds restarted, a town's ambience while it is audible.
    bool townAudible = false;
    bool townNear = false;
    int townFade = 1000;
    DrawMapCells(&townAudible, &townNear, &townFade, false);
    if (g_bSeaMusicPending) {
        QueuePlayMusic(S2D_Sailing_Galleons, false, 1.0f, false, -1, -1, -1, NULL, -1);
        g_bSeaMusicPending = 0;
    }
    if (townAudible) {
        if (g_townMusicVariant != g_prevTownMusicVariant) {
            QueueStopMusic(S2D_Sailing_TownMusic, 1.0f);
        }
        int ambience = g_townMusicVariant;
        if (ambience >= 0 && ambience < s_townAmbienceCount) {
            QueuePlayMusicIfIdle(S2D_Sailing_TownMusic, true, 0.0f, false, -1, -1, -1, &g_townAmbienceMusic, ambience);
            QueueSetMusicVolume(&g_townAmbienceMusic, S2D_Sailing_TownMusic, 1);
        }
    } else {
        QueueStopMusic(S2D_Sailing_TownMusic, 1.0f);
    }
    g_prevTownMusicVariant = g_townMusicVariant;
    if (townNear) {
        QueueSetMusicVolume(&g_townAmbienceMusic, S2D_Sailing_TownMusic, 100 - townFade);
    }
}
