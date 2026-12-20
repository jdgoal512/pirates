// The Linux build's CPU gate (src/cpu_gate.cpp is the Windows one): every other translation unit is compiled -mavx2 -mfma
// (linux/CMakeLists.txt), static initialisers included, so a CPU without them dies with SIGILL before main and before
// the crash handler. This file is compiled without them (winshim/CMakeLists.txt) and its constructor, priority 101,
// runs before the game's and the engine's (which have none). Keep it free of anything that could use them.
// Android is out: its build keeps the SSE2 baseline (android/CMakeLists.txt), so nothing there needs AVX2, and the
// warning below could not run there anyway — a constructor runs during dlopen, before the JavaVM is attached, and
// SDL_ShowSimpleMessageBox segfaults on the null one (emulator x86_64, tombstone 2026-12-20).
#if defined(__linux__) && defined(__x86_64__) && !defined(__ANDROID__)
#include <stdio.h>
#include <stdlib.h>

// pirates_linux.h (force-included) redirects snprintf to winshim code, which is built with AVX2; this file must not call it.
#undef snprintf

// SDL3's, declared here to keep SDL's headers (and their inline code) out of a file built without AVX2.
extern "C" bool SDL_ShowSimpleMessageBox(unsigned int flags, const char* title, const char* message, void* window);

// Called from main so that the linker takes this file out of the winshim archive (the check itself is the constructor).
void CpuCheckAnchor() {
}

__attribute__((constructor(101))) static void CheckCpuFeatures() {
    __builtin_cpu_init();
    const char* missing = !__builtin_cpu_supports("avx2") ? "AVX2" : !__builtin_cpu_supports("fma") ? "FMA3" : NULL;
    if (missing == NULL) {
        return;
    }
    char text[512];
    snprintf(text, sizeof(text),
             "This build of Sid Meier's Pirates! needs a CPU with AVX2 (Intel Haswell, 2013, or AMD Excavator, 2015, "
             "and later).\n\nMissing: %s",
             missing);
    fprintf(stderr, "pirates64: %s\n", text);
    SDL_ShowSimpleMessageBox(0x10u /* SDL_MESSAGEBOX_ERROR */, "Sid Meier's Pirates!", text, NULL);
    _Exit(1);
}
#endif
