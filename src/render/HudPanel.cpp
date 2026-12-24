#include "render/HudPanel.h"

#include "core/String.h"
#include "game/GameGlobals.h"
#include "render/HudDraw.h"

// The atlas: corners and edges 16 units, the right and bottom ones 31, at 0, 16 and 32.
enum {
    FRAME_PIECE = 16,
    FRAME_FAR_PIECE = 31,
};
static const unsigned int s_opaque = 0xffffffff;

void DrawDialogFrame(int width, int height, int x, int y, int flags) {
    if (width < 2 * FRAME_PIECE) {
        width = 2 * FRAME_PIECE;
    }
    if (height < 2 * FRAME_PIECE) {
        height = 2 * FRAME_PIECE;
    }
    int innerX = x + FRAME_PIECE;
    int innerY = y + FRAME_PIECE;
    int innerWidth = ((width + FRAME_PIECE - 1) & ~(FRAME_PIECE - 1)) - 2 * FRAME_PIECE;
    int innerHeight = ((height + FRAME_PIECE - 1) & ~(FRAME_PIECE - 1)) - 2 * FRAME_PIECE;
    const char* atlas = g_dialogFrameTexture.m_chars;
    DrawHudImage(atlas, 0, 0, FRAME_PIECE, FRAME_PIECE, x, y, FRAME_PIECE, FRAME_PIECE, s_opaque, flags);
    DrawHudImage(atlas, 16, 0, FRAME_PIECE, FRAME_PIECE, innerX, y, innerWidth, FRAME_PIECE, s_opaque, flags);
    int right = innerX + innerWidth;
    DrawHudImage(atlas, 32, 0, FRAME_FAR_PIECE, FRAME_PIECE, right, y, FRAME_FAR_PIECE, FRAME_PIECE, s_opaque, flags);
    DrawHudImage(atlas, 0, 16, FRAME_PIECE, FRAME_PIECE, x, innerY, FRAME_PIECE, innerHeight, s_opaque, flags);
    DrawHudImage(atlas, 16, 16, FRAME_PIECE, FRAME_PIECE, innerX, innerY, innerWidth, innerHeight, s_opaque, flags);
    DrawHudImage(atlas, 32, 16, FRAME_FAR_PIECE, FRAME_PIECE, right, innerY, FRAME_FAR_PIECE, innerHeight,
                 s_opaque, flags);
    int bottom = innerHeight + innerY;
    DrawHudImage(atlas, 0, 32, FRAME_PIECE, FRAME_FAR_PIECE, x, bottom, FRAME_PIECE, FRAME_FAR_PIECE, s_opaque, flags);
    DrawHudImage(atlas, 16, 32, FRAME_PIECE, FRAME_FAR_PIECE, innerX, bottom, innerWidth, FRAME_FAR_PIECE,
                 s_opaque, flags);
    DrawHudImage(atlas, 32, 32, FRAME_FAR_PIECE, FRAME_FAR_PIECE, right, bottom, FRAME_FAR_PIECE, FRAME_FAR_PIECE,
                 s_opaque, flags);
}

void DrawHudPanel(int x, int y, int width, int height, int divisor) {
    int minSize = 2 * FRAME_PIECE / divisor;
    if (width < minSize) {
        width = minSize;
    }
    if (height < minSize) {
        height = minSize;
    }
    int corner = FRAME_PIECE / divisor;
    int innerWidth = ((corner - 1 + width) & ~(corner - 1)) - minSize;
    int innerHeight = ((corner - 1 + height) & ~(corner - 1)) - minSize;
    int innerX = x + corner;
    int innerY = y + corner;
    int left = innerX - corner;
    int top = innerY - corner;
    const char* atlas = g_dialogFrameTexture.m_chars;
    DrawHudImage(atlas, 0, 0, FRAME_PIECE, FRAME_PIECE, left, top, corner, corner, s_opaque, 0);
    DrawHudImage(atlas, 16, 0, FRAME_PIECE, FRAME_PIECE, innerX, top, innerWidth, corner, s_opaque, 0);
    int farSize = minSize - 1;
    int right = innerX + innerWidth;
    DrawHudImage(atlas, 32, 0, FRAME_FAR_PIECE, FRAME_PIECE, right, top, farSize, corner, s_opaque, 0);
    DrawHudImage(atlas, 0, 16, FRAME_PIECE, FRAME_PIECE, left, innerY, corner, innerHeight, s_opaque, 0);
    DrawHudImage(atlas, 16, 16, FRAME_PIECE, FRAME_PIECE, innerX, innerY, innerWidth, innerHeight, s_opaque, 0);
    DrawHudImage(atlas, 32, 16, FRAME_FAR_PIECE, FRAME_PIECE, right, innerY, farSize, innerHeight, s_opaque, 0);
    int bottom = innerHeight + innerY;
    DrawHudImage(atlas, 0, 32, FRAME_PIECE, FRAME_FAR_PIECE, left, bottom, corner, farSize, s_opaque, 0);
    DrawHudImage(atlas, 16, 32, FRAME_PIECE, FRAME_FAR_PIECE, innerX, bottom, innerWidth, farSize, s_opaque, 0);
    DrawHudImage(atlas, 32, 32, FRAME_FAR_PIECE, FRAME_FAR_PIECE, right, bottom, farSize, farSize, s_opaque, 0);
}
