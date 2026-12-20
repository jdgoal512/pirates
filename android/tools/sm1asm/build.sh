#!/bin/bash
# Builds the host SM1 shader precompiler: the game's ~50 SM1 assembly shaders (.vsh/.psh under
# Assets/Shaders/FX/DX9) assembled to D3D bytecode with Wine's own d3dcompiler_43 assembler, so
# android/d3dx_min can serve them from D3DXAssembleShaderFromFileA on Android (no bison/flex/vkd3d
# on the device). Only the asm assembler is compiled -- asmparser.c, bytecodewriter.c, utils.c and
# the bison/flex-generated parser/lexer -- not compiler.c (the vkd3d wrapper); an empty
# vkd3d_shader.h stub satisfies d3dcompiler_private.h's include.
#
#   ./build.sh [shader_dir] [out_dir]
#     shader_dir  sources to precompile (default: pulled from the device, or a local checkout)
#     out_dir     receives sm1_bytecode.c/.h (copy those into android/d3dx_min/)
#
# Needs: gcc, bison 3, flex. bison/flex fall back to ~/android-toolchain/buildtools/ex/usr/bin
# (the Android SDK's build-tools extraction, as linux/tests does), with BISON_PKGDATADIR set for it.
set -e
SRC="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$SRC/../../.." && pwd)"
D3DX="$ROOT/linux/d3dx"
BUILD="$SRC/build"
GEN="$BUILD/gen"
OBJ="$BUILD/obj"

# bison 3 / flex: PATH first, else the SDK build-tools extraction. A bison 2.x on PATH fails on
# Wine's asmshader.y (macos/CMakeLists.txt says the same), so prefer the SDK extraction over it.
BISON="$(command -v bison || true)"
FLEX="$(command -v flex || true)"
BT="$HOME/android-toolchain/buildtools/ex/usr"
if [ -n "$BISON" ]; then
  bv="$("$BISON" --version 2>/dev/null | head -1 | grep -oE '[0-9]+' | head -1)"
  [ "${bv:-0}" -ge 3 ] || BISON=""
fi
if [ -z "$BISON" ] && [ -x "$BT/bin/bison" ]; then BISON="$BT/bin/bison"; fi
if [ -z "$FLEX" ] && [ -x "$BT/bin/flex" ]; then FLEX="$BT/bin/flex"; fi
[ -n "$BISON" ] || { echo "bison 3 not found (install it or use $BT/bin/bison)"; exit 1; }
[ -n "$FLEX" ] || { echo "flex not found (install it or use $BT/bin/flex)"; exit 1; }
# A distro bison carries its data dir as a compiled-in absolute path; the SDK-extracted one needs
# BISON_PKGDATADIR pointed at its share dir (see linux/tests/CMakeLists.txt for the same wrinkle).
if [ "$BISON" = "$BT/bin/bison" ] && [ -d "$BT/share/bison" ]; then
  export BISON_PKGDATADIR="$BT/share/bison"
fi

# Wine's Windows SDK headers (same auto-detect as android/build.sh).
if [ -z "$WINE_INCLUDE" ]; then
  for cand in /usr/include/wine/wine/windows \
              "$HOME"/android-toolchain/wine-headers/extracted/usr/include/wine/wine/windows; do
    [ -f "$cand/windows.h" ] && WINE_INCLUDE="$cand" && break
  done
fi
[ -f "$WINE_INCLUDE/windows.h" ] || { echo "Wine headers not found (set WINE_INCLUDE)"; exit 1; }

mkdir -p "$GEN" "$OBJ"

# The asmshader_ prefix comes from the .y and .l files themselves (same as linux/d3dx/CMakeLists.txt).
"$BISON" -o "$GEN/asmshader.tab.c" --defines="$GEN/asmshader.tab.h" "$D3DX/wine/d3dcompiler_43/asmshader.y"
"$FLEX" -o "$GEN/asmshader.yy.c" "$D3DX/wine/d3dcompiler_43/asmshader.l"

FLAGS="-I $D3DX/wine/include -I $D3DX/wine/d3dcompiler_43 -I $GEN -I $SRC/inc -I $WINE_INCLUDE \
-D__WINESRC__ -D_GNU_SOURCE -DD3D_COMPILER_VERSION=43 -DD3DX_SDK_VERSION=43 \
-DWIN32 -D_WINDOWS -D_DX9 -DWINE_UNICODE_NATIVE -D__vectorcall= \
-fshort-wchar -fno-strict-aliasing -fwrapv -w -O2"

# The assembler itself (Wine, unmodified), then the tool: debug stubs, mini preprocessor, driver.
for f in "$D3DX/wine/d3dcompiler_43/asmparser.c" \
         "$D3DX/wine/d3dcompiler_43/bytecodewriter.c" \
         "$D3DX/wine/d3dcompiler_43/utils.c" \
         "$GEN/asmshader.tab.c" "$GEN/asmshader.yy.c" \
         "$SRC/stubs.c" "$SRC/pp.c" "$SRC/main.c"; do
  o="$OBJ/$(basename "${f%.c}").o"
  # shellcheck disable=SC2086
  gcc -c -o "$o" "$f" $FLAGS
done

gcc -o "$BUILD/sm1asm" "$OBJ"/*.o -lm
echo "built $BUILD/sm1asm"

if [ $# -ge 1 ]; then
  OUT="${2:-$SRC/out}"
  "$BUILD/sm1asm" "$1" "$OUT"
  echo "bytecode table written to $OUT/sm1_bytecode.c/.h -- copy into android/d3dx_min/"
fi