#!/bin/bash
# Builds the Android game: SDL3 for the ABI, then the game + engine + winshim (objects until d3d9gles links).
#   ./android/build.sh [ninja args...]        (default: all targets of the configured ABI)
# Environment:
#   NDK            NDK root (default: $ANDROID_NDK_HOME, else ~/android-toolchain/sdk/ndk/<latest>)
#   ABI            arm64-v8a (default) | x86_64
#   API            android platform (default 24, the Rust port's minSdk; GLES 3.0 floor)
#   SDL3_SRC       SDL3 3.4.20 source tree (default: ~/android-toolchain/SDL3-3.4.20, else downloaded)
#   WINE_INCLUDE   Wine's Windows SDK headers (default: auto-detected, else ~/android-toolchain/wine-headers)
#   BUILD_DIR      build output (default: build/android/<ABI>)
set -e
ROOT="$(dirname "$(dirname "$(readlink -f "$0")")")"
cd "$ROOT"

: "${NDK:=${ANDROID_NDK_HOME:-}}"
if [ -z "$NDK" ]; then
  NDK="$(echo -n "$(ls -d "$HOME"/android-toolchain/sdk/ndk/* 2>/dev/null | sort -V | tail -1)")"
fi
[ -d "$NDK/build/cmake" ] || { echo "no NDK found (set NDK or ANDROID_NDK_HOME)"; exit 1; }

ABI="${ABI:-arm64-v8a}"
# android-30 is the floor: SDL3's Android audio backends (AAudio and OpenSL, both compiled in unconditionally)
# need libaaudio.so, whose NDK stubs start at API 30.
API="${API:-android-30}"
B="${BUILD_DIR:-build/android/$ABI}"
DEPS="$ROOT/android/deps/$ABI"
TOOLCHAIN="$NDK/build/cmake/android.toolchain.cmake"

# SDL3 3.4.20 (the version third_party/SDL3 pins for Windows), built static for the ABI.
if [ ! -f "$DEPS/lib/libSDL3.a" ]; then
  SRC="${SDL3_SRC:-$HOME/android-toolchain/SDL3-3.4.20}"
  if [ ! -f "$SRC/CMakeLists.txt" ]; then
    echo "SDL3 source not found at $SRC (set SDL3_SRC); downloading..."
    mkdir -p "$HOME/android-toolchain"
    curl -sL --retry 3 -o "$HOME/android-toolchain/SDL3-3.4.20.tar.gz" \
      "https://github.com/libsdl-org/SDL/releases/download/release-3.4.20/SDL3-3.4.20.tar.gz"
    tar xzf "$HOME/android-toolchain/SDL3-3.4.20.tar.gz" -C "$HOME/android-toolchain"
    SRC="$HOME/android-toolchain/SDL3-3.4.20"
  fi
  cmake -S "$SRC" -B "$ROOT/android/build/sdl3-$ABI" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" -DANDROID_ABI="$ABI" -DANDROID_PLATFORM="$API" \
    -DCMAKE_BUILD_TYPE=Release -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_INSTALL=ON >/dev/null
  cmake --build "$ROOT/android/build/sdl3-$ABI"
  cmake --install "$ROOT/android/build/sdl3-$ABI" --prefix "$DEPS"
fi

# FFmpeg 7.1.1 (the Bink demuxer + the bink/binkaudio decoders + swscale/swresample), static, for linux/bink.
if [ ! -f "$DEPS/lib/libavcodec.a" ]; then
  "$ROOT/android/build_ffmpeg.sh" "$ABI"
fi

# Wine's Windows SDK headers.
if [ -z "$WINE_INCLUDE" ]; then
  for cand in /usr/include/wine/wine/windows \
              "$HOME"/android-toolchain/wine-headers/extracted/usr/include/wine/wine/windows; do
    [ -f "$cand/windows.h" ] && WINE_INCLUDE="$cand" && break
  done
fi
[ -f "$WINE_INCLUDE/windows.h" ] || { echo "Wine headers not found (set WINE_INCLUDE)"; exit 1; }

# The engine's Linux + aarch64 patches on top of the gamebryo working copy (NiImageConverter's `return false`
# in pointer functions and friends; NiD3DUtils' NEON FastFloatToInt). enginepatch.py apply is not idempotent,
# so this first checks (reversed) whether it is already in, like enginepatch.py apply-mac does.
if ! git apply --whitespace=nowarn -p2 --directory build/gamebryo/src --reverse --check linux/gamebryo-linux.patch 2>/dev/null; then
  python3 linux/tools/enginepatch.py apply
  python3 linux/tools/enginepatch.py apply-mac
fi

# The case-corrected header symlinks (linux/tools/casefix.py), shared with the linux build.
[ -d "$ROOT/build/casefix" ] || python3 linux/tools/casefix.py

cmake -S android -B "$B" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" -DANDROID_ABI="$ABI" -DANDROID_PLATFORM="$API" \
  -DWINE_INCLUDE="$WINE_INCLUDE" -DDEPS="$DEPS" \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON >/dev/null

ninja -C "$B" "$@"