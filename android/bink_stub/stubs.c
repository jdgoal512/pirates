// The Bink stand-in of the Android build: every call fails cleanly or does nothing, so the game's movie code
// (src/platform/MovieAndGamepad.cpp) logs BinkGetError's message and carries on without movies. The real one
// is linux/bink (bink.h on FFmpeg); until FFmpeg gets an Android build this keeps the link complete.
#include "bink.h"

static char s_error[] = "Bink is not built for Android (no FFmpeg)";

HBINK BinkOpen(const char* name, U32 flags) {
    (void)name;
    (void)flags;
    return NULL;
}

void BinkClose(HBINK bnk) {
    (void)bnk;
}

char* BinkGetError(void) {
    return s_error;
}

S32 BinkWait(HBINK bnk) {
    (void)bnk;
    return 0;
}

S32 BinkDoFrame(HBINK bnk) {
    (void)bnk;
    return 0;
}

S32 BinkCopyToBuffer(HBINK bnk, void* dest, S32 destpitch, U32 destheight, U32 destx, U32 desty, U32 flags) {
    (void)bnk;
    (void)dest;
    (void)destpitch;
    (void)destheight;
    (void)destx;
    (void)desty;
    (void)flags;
    return 1;  // nothing copied
}

void BinkNextFrame(HBINK bnk) {
    (void)bnk;
}

void BinkSetVolume(HBINK bnk, U32 trackid, S32 volume) {
    (void)bnk;
    (void)trackid;
    (void)volume;
}

S32 BinkSetSoundSystem(BINKSNDSYSOPEN open, uintptr_t param) {
    (void)open;
    (void)param;
    return 0;
}

BINKSNDOPEN BinkOpenMiles(uintptr_t param) {
    (void)param;
    return NULL;
}

BINKSNDOPEN BinkOpenDirectSound(uintptr_t param) {
    (void)param;
    return NULL;
}