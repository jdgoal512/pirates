// Stand-in for winshim's PiratesFopen() (linux/winshim/crt.cpp, declared in
// linux/compat/pirates_crt.h): the real d3dx library links win_compat for it, and this test does
// not. Nothing the test links reaches it -- d3dx_port_read_file()/d3dx_port_write_file(), its only
// users in d3dx_port.c, belong to D3DCompile-from-file (compiler.c, which needs vkd3d-shader and
// this test does not compile). Returning NULL makes those two fail cleanly if ever reached.
#include <stdio.h>

FILE* PiratesFopen(const char* path, const char* mode) {
    (void)path;
    (void)mode;
    return NULL;
}