# The minimal D3DX of the Android build: Wine's matrix and vector math (math.c — the five functions the game's
# camera calls and the matrix work the engine's SCM code does), the pixel-format helpers they and the engine
# share (d3dx_helpers.c), the port layer under them (d3dx_port.c: debug log, file I/O through winshim,
# wine_dbg_sprintf) and the interface GUIDs (guids.c). The rest of Wine's d3dx — shader compilation, effects,
# texture loading from files — the game never reaches on Android (see stubs.c), and the full d3dx (linux/d3dx)
# would need the bison/flex asm parser and a vkd3d-shader build for Android, which android/build.sh does not do.
add_library(d3dx STATIC
  ${ROOT}/linux/d3dx/wine/d3dx9_36/math.c
  ${ROOT}/linux/d3dx/wine/d3dx9_36/d3dx_helpers.c
  ${ROOT}/linux/d3dx/port/d3dx_port.c
  ${ROOT}/linux/d3dx/port/guids.c
  stubs.c)
# win_compat turns -ffast-math on for the game. Wine's code is written for IEEE semantics; a per-source option
# lands after the usage requirements on the command line (a target option would not), as in linux/d3dx.
set_source_files_properties(${ROOT}/linux/d3dx/wine/d3dx9_36/math.c
    ${ROOT}/linux/d3dx/wine/d3dx9_36/d3dx_helpers.c
  PROPERTIES COMPILE_OPTIONS "-fno-fast-math")
set_target_properties(d3dx PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
# Private include directories come before win_compat's: wine/include has this build's wine/debug.h and the
# list/rbtree headers that the Wine SDK package does not ship where "wine/..." finds them (as in linux/d3dx).
target_include_directories(d3dx BEFORE PRIVATE
  ${ROOT}/linux/d3dx/wine/include
  ${ROOT}/linux/d3dx/wine/d3dx9_36
  ${ROOT}/linux/d3dx/port)
# The d3dx9_43 flavour of Wine's shared d3dx9 source.
target_compile_definitions(d3dx PRIVATE D3DX_SDK_VERSION=43 __WINESRC__ _GNU_SOURCE)
target_compile_options(d3dx PRIVATE "SHELL:-include ${ROOT}/linux/d3dx/port/d3dx_port.h" -w)
target_link_libraries(d3dx PRIVATE win_compat)
target_link_libraries(d3dx INTERFACE m)