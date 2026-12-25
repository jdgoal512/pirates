#include "dc/DcShips.h"

#ifdef PIRATES_DC

int DcShipKind(int type)
{
    if (type == ST_Carrack) {
        return IsDcEnabled(DC_Carrack) ? DC_CARRACK_KIND : ST_TradeGalleon;
    }
    if (type == ST_Galleass) {
        return IsDcEnabled(DC_Galleass) ? DC_GALLEASS_KIND : ST_TradeGalleon;
    }
    return type % SHIP_KINDS;
}

int DcSharedShipKind(int type)
{
    return type == ST_Carrack || type == ST_Galleass ? ST_TradeGalleon : type % SHIP_KINDS;
}

int DcFrothShipKind(int type)
{
    if (type == ST_Galleass) {
        // Her hull is the barque's actor, so her froth is the barque's: the side froth model (the barque's own
        // fx_ship_sidefroth_barque.nif) and the scales read for kind 3. While her feature is off she is the
        // treasure galleon's, as DcShipKind makes her hull.
        return IsDcEnabled(DC_Galleass) ? ST_CoastalBarque : ST_TradeGalleon;
    }
    return DcSharedShipKind(type);
}

int DcShipTier(int type)
{
    if (type == ST_Carrack) {
        return 1;
    }
    if (type == ST_Galleass) {
        return 2;  // the size-8 hull's own tier, not the 28 / 9 = 3 the original's division would give
    }
    return type / SHIP_KINDS;
}

int DcKeepShipKind(int kind)
{
    if (kind == DC_CARRACK_KIND) {
        return IsDcEnabled(DC_Carrack) ? DC_CARRACK_KIND : ST_TradeGalleon;
    }
    if (kind == DC_GALLEASS_KIND) {
        return IsDcEnabled(DC_Galleass) ? DC_GALLEASS_KIND : ST_TradeGalleon;
    }
    return kind % SHIP_KINDS;
}

int DcShipKindCount()
{
    // The kinds with a model in g_shipTypeModels: the two model loops skip a slot whose kind's feature is off, so
    // the count only has to reach the highest kind that can be drawn.
    if (IsDcEnabled(DC_Galleass)) {
        return DC_SHIP_KIND_SLOTS;
    }
    return IsDcEnabled(DC_Carrack) ? DC_CARRACK_KIND + 1 : SHIP_KINDS;
}

int DcShipTypeCount()
{
    return IsDcEnabled(DC_Carrack) || IsDcEnabled(DC_Galleass) ? DC_SHIP_TYPE_SLOTS : SHIP_TYPE_COUNT;
}

// The Galleass's oars: the light-air speed they give, the wind at which they give out, and the hull damage that
// fades them. Kept low, the oars are a light-air advantage and not a faster hull; the taper keeps them from
// carrying her upwind in a fresh breeze, where the point-of-sail no-go zone stops her instead. The hull's damage
// fades the bonus linearly to nothing as she reaches the wreck point (hull damage 100, where she is stopped anyway);
// sail damage does not touch it - the oars do not care for torn canvas.
static const int s_galleassRowSpeed = 50;
static const int s_galleassRowWindMax = 16;

int DcGalleassRowSpeed(int wind, int hullDamage)
{
    if (wind >= s_galleassRowWindMax) {
        return 0;
    }
    int rowSpeed = s_galleassRowSpeed * (s_galleassRowWindMax - wind) / s_galleassRowWindMax;
    int integrity = 100 - hullDamage;  // the hull's share of its sound state; a wreck rows nothing
    if (integrity < 0) {
        integrity = 0;
    }
    return rowSpeed * integrity / 100;
}

// Twice her undamaged minimum crew: her base of 12 (size 8, a quarter more per class above the smallest, tier 2) is
// doubled by the crew requirement's x2 to 24, and the oars want double that. A flat bar, not scaled by damage or
// difficulty, so the same complement rows her on the map and in battle.
static const int s_galleassOarCrew = 48;

int DcGalleassOarCrew()
{
    return s_galleassOarCrew;
}

#endif
