// Force-included into every translation unit of the Linux build (linux/CMakeLists.txt): the Microsoft compiler's
// keywords and C runtime names that the game and the engine use, in terms of clang's and glibc's.
#pragma once

#define __forceinline inline __attribute__((always_inline))
#define __noop(...) ((void)0)
#define _alloca __builtin_alloca
#define __debugbreak() __builtin_trap()
// (arm64: the code that tests these is x86-64's; see macos/compat/pirates_macos.h and the aarch64 half of
// linux/compat/pirates_android.h)
#if !defined(PIRATES_MACOS) && !defined(PIRATES_ANDROID_ARM)
#define _M_X64 100
#define _M_AMD64 100
#endif
#define __assume(x) __builtin_assume(x)

#ifdef __cplusplus
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <string>
// These two use std::rand (libstdc++'s <stdlib.h> wrapper says `using std::rand;`, <algorithm>'s shuffle calls it): they
// must come before pirates_crt.h's rand macros, or those expand to std::PiratesRand.
#include <stdlib.h>
#include <algorithm>
#else
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include <wchar.h>
#include <wctype.h>
#endif
#include <strings.h>
#include <sys/stat.h>
#include <alloca.h>

// Windows' calling conventions do not exist here: everything, the COM interfaces of DXVK included, is the
// platform's own. Wine's <windef.h> would make them ms_abi, so it is included first and overruled.
#define NOMINMAX
#include <windef.h>
#undef __stdcall
#undef __cdecl
#undef __fastcall
#undef __thiscall
#define __stdcall
#define __cdecl
#define __fastcall
#define __thiscall

#include "pirates_crt.h"

#ifdef __cplusplus
// <windows.h>'s min and max are macros there; as macros they break libstdc++'s headers, so they are functions here
// (mixed argument types allowed, as the macros allow them).
#include <type_traits>
template <class A, class B> constexpr std::common_type_t<A, B> min(const A& a, const B& b) { return b < a ? b : a; }
template <class A, class B> constexpr std::common_type_t<A, B> max(const A& a, const B& b) { return a < b ? b : a; }
#define __min(a, b) (((a) < (b)) ? (a) : (b))
#define __max(a, b) (((a) > (b)) ? (a) : (b))
#else
#define min(a, b) (((a) < (b)) ? (a) : (b))
#define max(a, b) (((a) > (b)) ? (a) : (b))
#define __min min
#define __max max
#endif
