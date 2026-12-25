#include "sailing/MapShips.h"

#include <NiPoint3.h>

#include "battle/BattleShipMotion.h"
#include "core/Angles.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "render/ModelParts.h"
#include "render/SceneModel.h"
#include "render/Wake.h"
#include "sailing/GameModels.h"
#ifdef PIRATES_DC
#include "dc/DcShips.h"
#endif

// g_shipWakeAges: a wake this old fades.
static const short s_wakeFadingAge = 100;

bool FliesCaptainsFlag(int shipIndex)
{
    if (shipIndex < FLEET_SIZE) {
        return false;
    }
    const Ship& s = g_ships[shipIndex];
    if ((s.flags & SF_HasVillain)
        || ((s.flags & SF_HasTopPirate) && s.stock.topPirate.topPirateOwner > 0
            && s.stock.topPirate.topPirateOwner <= TOP_PIRATE_COUNT - 1)) {
        return true;
    }
    return false;
}

bool DrawMapBowFroth(SceneModel* model, int shipIndex)
{
    NiPoint3 froth;
    froth = GetNodePosition(model, "Dummy_bowfroth");
    float scale = model->GetRoot()->GetScale() * 1.5f;  // half as large again as the battle's
    if (froth == NiPoint3::ZERO) {
        return false;
    }
    if (shipIndex == 0 && (g_gameFlags & GF_InLandingParty)) {
        return false;
    }
    const Ship& s = g_ships[shipIndex];
#ifdef PIRATES_MODERN
    // At the node's position to the fraction of a unit, as the ship is drawn (DrawModelAtF): cut to whole units the
    // froth stepped against the hull at high frame rates.
#ifdef PIRATES_DC
    // Director's Cut: the Carrack has the treasure galleon's froth (2004: helpers C8); the Galleass the barque's,
    // her hull being the barque's (DcFrothShipKind).
    int kind = DcFrothShipKind(s.type);
    DrawModelAtF(&g_bowFrothModel, froth.x, froth.y, (float)(int)froth.z, s.heading - ANGLE_HALF_TURN, 0, 0, -1,
                 g_currentScaledInputLogTimeMs, (int)(scale * g_bowFrothScales[kind] * 100.0f));
#else
    DrawModelAtF(&g_bowFrothModel, froth.x, froth.y, (float)(int)froth.z, s.heading - ANGLE_HALF_TURN, 0, 0, -1,
                 g_currentScaledInputLogTimeMs, (int)(scale * g_bowFrothScales[s.type % SHIP_KINDS] * 100.0f));
    int kind = s.type % SHIP_KINDS;
#endif
    DrawModelAtF(&g_sideFrothModels[kind], froth.x, froth.y, (float)(int)(froth.z - g_sideFrothDepths[kind]),
                 s.heading - ANGLE_HALF_TURN, 0, 0, -1, g_currentScaledInputLogTimeMs,
                 (int)(scale * g_sideFrothScales[kind] * 100.0f));
#else
    int y = (int)froth.y;
    int x = (int)froth.x;
#ifdef PIRATES_DC
    // the Carrack's the treasure galleon's froth (2004: helpers C8), the Galleass's the barque's
    int kind = DcFrothShipKind(s.type);
    DrawModelAt(&g_bowFrothModel, x, y, (int)froth.z, s.heading - ANGLE_HALF_TURN, 0, 0, -1,
                g_currentScaledInputLogTimeMs, (int)(scale * g_bowFrothScales[kind] * 100.0f));
#else
    DrawModelAt(&g_bowFrothModel, x, y, (int)froth.z, s.heading - ANGLE_HALF_TURN, 0, 0, -1,
                g_currentScaledInputLogTimeMs, (int)(scale * g_bowFrothScales[s.type % SHIP_KINDS] * 100.0f));
    int kind = s.type % SHIP_KINDS;
#endif
    DrawModelAt(&g_sideFrothModels[kind], x, y, (int)(froth.z - g_sideFrothDepths[kind]), s.heading - ANGLE_HALF_TURN,
                0, 0, -1, g_currentScaledInputLogTimeMs, (int)(scale * g_sideFrothScales[kind] * 100.0f));
#endif
    return true;
}

#ifdef PIRATES_MODERN
void UpdateShipWake(SceneModel* model, bool keep, int shipIndex, double timeMs)
#else
void UpdateShipWake(SceneModel* model, bool keep, int shipIndex, int timeMs)
#endif
{
    if (model != NULL) {
        model->Animate();
        DrawMapBowFroth(model, shipIndex);
    }
#ifdef PIRATES_MODERN
    float time = (float)(timeMs * 0.001);
#else
    float time = timeMs * 0.001f;
#endif
    if (model == NULL) {
        return;
    }
    if (shipIndex == 0 && (g_gameFlags & GF_InLandingParty)) {
        return;
    }
    if (g_shipWakes[shipIndex] != NULL) {
        g_shipWakes[shipIndex]->Update(model->GetRoot(), time, keep);
    } else {
        if (!keep) {
            g_shipWakeAges[shipIndex] = s_wakeFadingAge;
            return;
        }
        g_shipWakes[shipIndex] = new ShipWake(model->GetRoot(), model->GetRoot()->GetScale());
        g_shipWakes[shipIndex]->Update(model->GetRoot(), 0.0f, true);
    }
    g_shipWakeAges[shipIndex] = 0;
}

SceneModel* GetShipModel(int shipType, int shipIndex, bool assign)
{
#ifdef PIRATES_DC
    int kind = DcShipKind(shipType);  // the Carrack's own model (2004: helper C9)
#else
    int kind = shipType % SHIP_KINDS;
#endif
    int slot;
    if (!assign) {
        for (slot = 0; slot < SHIP_MODEL_SLOTS; slot++) {
            if (g_shipModelKinds[slot] == kind
                && (g_shipModelOwners[slot] == shipIndex || g_shipModelLastOwners[slot] == shipIndex)) {
                return g_shipModels[slot];
            }
        }
        return NULL;
    }
    for (slot = 0; slot < SHIP_MODEL_SLOTS; slot++) {
        if (g_shipModelKinds[slot] == kind && g_shipModelOwners[slot] == SHIP_MODEL_NONE
            && g_shipModelLastOwners[slot] == shipIndex) {
            g_shipModelOwners[slot] = shipIndex;
            g_shipModelUsedTicks[slot] = g_sailingFrameCount;
            return g_shipModels[slot];
        }
    }
    int now = g_sailingFrameCount;
    for (slot = 0; slot < SHIP_MODEL_SLOTS; slot++) {
        if (g_shipModelKinds[slot] == kind && g_shipModelOwners[slot] == SHIP_MODEL_NONE
            && (g_shipModelLastOwners[slot] == SHIP_MODEL_NONE
                || g_shipModelUsedTicks[slot] < now - SHIP_MODEL_HOLD_TICKS)) {
            g_shipModelUsedTicks[slot] = now;
            g_shipModelOwners[slot] = shipIndex;
            return g_shipModels[slot];
        }
    }
    for (slot = 0; slot < SHIP_MODEL_SLOTS; slot++) {
        if (g_shipModelKinds[slot] == SHIP_MODEL_NONE) {
            goto clone;
        }
    }
    {
        slot = SHIP_MODEL_NONE;
        int oldest = now;
        for (int i = 0; i < SHIP_MODEL_SLOTS; i++) {
            if (g_shipModelOwners[i] == SHIP_MODEL_NONE && g_shipModelUsedTicks[i] < oldest) {
                slot = i;
                oldest = g_shipModelUsedTicks[i];
            }
        }
        if (slot == SHIP_MODEL_NONE) {
            return &g_shotModels[0];
        }
        if (g_shipModels[slot] != NULL) {
            delete g_shipModels[slot];
        }
    }
clone:
    SceneModel* model = g_shipTypeModels[kind].Clone(false);
    g_shipModelKinds[slot] = kind;
    g_shipModels[slot] = model;
    g_shipModelOwners[slot] = shipIndex;
    g_shipModelUsedTicks[slot] = g_sailingFrameCount;
    return model;
}

void ReleaseShipModels()
{
    for (int slot = 0; slot < SHIP_MODEL_SLOTS; slot++) {
        if (g_shipModelKinds[slot] != SHIP_MODEL_NONE && g_shipModels[slot] != NULL) {
            delete g_shipModels[slot];
        }
    }
    memset(g_shipModelKinds, SHIP_MODEL_NONE, sizeof(g_shipModelKinds));
    memset(g_shipModelOwners, SHIP_MODEL_NONE, sizeof(g_shipModelOwners));
    memset(g_shipModels, 0, sizeof(g_shipModels));
    NextShipModelFrame();
}
