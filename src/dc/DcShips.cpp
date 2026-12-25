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

#endif
