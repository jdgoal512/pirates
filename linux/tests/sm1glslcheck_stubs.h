// Declares PiratesFopen() for d3dx_port.c, force-included into it by tests/CMakeLists.txt.
// The real d3dx library force-includes linux/compat/pirates_crt.h (via winshim) for this; this
// test links neither, and the stand-in is in sm1glslcheck_stubs.c.
#ifndef SM1GLSLCHECK_STUBS_H
#define SM1GLSLCHECK_STUBS_H

#include <stdio.h>

FILE* PiratesFopen(const char* path, const char* mode);

#endif