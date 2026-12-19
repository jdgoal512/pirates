// Force-included into every translation unit of the Android build (android/CMakeLists.txt) in place of
// linux/compat/pirates_linux.h, which it includes after what Bionic's headers need first. The build defines
// PIRATES_LINUX alongside PIRATES_ANDROID: the game's non-Windows branches (SdlHost input, the menu layouts,
// the ELF symbols) are Android's too; PIRATES_ANDROID marks what is only Android's (app-private storage,
// the back button, touch). With PIRATES_ANDROID_ARM defined (the aarch64 build only), pirates_linux.h leaves
// out _M_X64 / _M_AMD64 (arm64 is not x86-64; the x86_64 build, for the emulator, keeps them).
#pragma once

#if defined(__aarch64__)
#define PIRATES_ANDROID_ARM 1
#endif

// Wine's <winsock.h> poisons select, timeval and fd_set, so the POSIX headers that declare them come before
// <windef.h> (they are unusable after <windows.h>; nothing uses them).
#ifdef __cplusplus
#include <cstdlib>
// The NDK's libc++ <cwchar>/<cwctype> #undef wcslen, wcscpy, iswdigit and the other wide functions the game's
// 16-bit wchar_t needs redirected (pirates_crt.h defines them as macros); if they were first included after
// that, the macros would vanish and the game would call Bionic's 32-bit wide functions on its 16-bit strings.
#include <cwchar>
#include <cwctype>
#endif
#include <unistd.h>
#include <sys/select.h>
#include <sys/time.h>
#include <sys/types.h>
// Bionic's htons family are function-like macros on some API levels, which break Wine's <winsock.h>
// declarations. ( undef of a non-macro is a no-op, so this is safe everywhere. )
#undef htons
#undef htonl
#undef ntohs
#undef ntohl

#include "pirates_linux.h"

#if defined(__cplusplus)
// The Windows types' sizes, in Wine's headers on LP64 (both Android ABIs are): if anything drifts, it fails
// here and not at run time.
#include <winbase.h>
static_assert(sizeof(WORD) == 2, "WORD");
static_assert(sizeof(DWORD) == 4, "DWORD");
static_assert(sizeof(LONG) == 4, "LONG");
static_assert(sizeof(ULONG) == 4, "ULONG");
static_assert(sizeof(BOOL) == 4, "BOOL");
static_assert(sizeof(WCHAR) == 2, "WCHAR");
static_assert(sizeof(HANDLE) == 8, "HANDLE");
static_assert(sizeof(LARGE_INTEGER) == 8, "LARGE_INTEGER");
static_assert(sizeof(FILETIME) == 16, "FILETIME");
static_assert(sizeof(SYSTEMTIME) == 16, "SYSTEMTIME");
static_assert(sizeof(RECT) == 16, "RECT");
static_assert(sizeof(POINT) == 8, "POINT");
static_assert(sizeof(wchar_t) == 2, "wchar_t is 16-bit (-fshort-wchar)");
#endif