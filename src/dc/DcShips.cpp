#include "dc/DcShips.h"

#ifdef PIRATES_DC

int DcShipKind(int type)
{
    if (type == ST_Carrack) {
        return IsDcEnabled(DC_Carrack) ? DC_CARRACK_KIND : ST_TradeGalleon;
    }
    return type % SHIP_KINDS;
}

int DcSharedShipKind(int type)
{
    return type == ST_Carrack ? ST_TradeGalleon : type % SHIP_KINDS;
}

int DcShipTier(int type)
{
    return type == ST_Carrack ? 1 : type / SHIP_KINDS;
}

int DcKeepShipKind(int kind)
{
    if (kind == DC_CARRACK_KIND) {
        return IsDcEnabled(DC_Carrack) ? DC_CARRACK_KIND : ST_TradeGalleon;
    }
    return kind % SHIP_KINDS;
}

int DcShipKindCount()
{
    return IsDcEnabled(DC_Carrack) ? DC_SHIP_KIND_SLOTS : SHIP_KINDS;
}

int DcShipTypeCount()
{
    return IsDcEnabled(DC_Carrack) ? DC_SHIP_TYPE_SLOTS : SHIP_TYPE_COUNT;
}

#endif
