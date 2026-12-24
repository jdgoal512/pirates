#ifndef RENDER_HUDPANEL_H
#define RENDER_HUDPANEL_H

// Nine-piece frames drawn from the dialog frame atlas (g_dialogFrameTexture), in interface units: the corners, the
// edges stretched between them and the stretched middle.

// The dialog frame around (x, y, width, height); width and height are rounded up to 16 and at least 32.
void DrawDialogFrame(int width, int height, int x, int y, int flags = 0);
// A HUD panel around (x, y, width, height), its pieces 1 / divisor of the dialog frame's; width and height are at
// least 32 / divisor.
void DrawHudPanel(int x, int y, int width, int height, int divisor);

#endif
