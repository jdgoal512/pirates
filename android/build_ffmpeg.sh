#!/bin/bash
# Builds FFmpeg — the Bink demuxer, the bink/binkaudio_rdft/binkaudio_dct decoders, swscale and swresample, and
# nothing else — statically for an Android ABI, installed under android/deps/<ABI> (include/ + lib/), the layout
# linux/common.cmake expects from FFMPEG_PREFIX. The component list mirrors third_party/macos-arm64/ffmpeg's
# configure line, on the same 7.1.x (avcodec 61) the macOS build carries.
#   ./android/build_ffmpeg.sh [arm64-v8a|x86_64|all]     (default: all)
# Environment:
#   NDK          NDK root (default: $ANDROID_NDK_HOME, else ~/android-toolchain/sdk/ndk/<latest>)
#   FFMPEG_SRC   FFmpeg source tree (default: ~/android-toolchain/ffmpeg-7.1.1, else downloaded)
#   API          android platform (default: android-30, the game's floor)
set -e
ROOT="$(dirname "$(dirname "$(readlink -f "$0")")")"

: "${NDK:=${ANDROID_NDK_HOME:-}}"
if [ -z "$NDK" ]; then
  NDK="$(echo -n "$(ls -d "$HOME"/android-toolchain/sdk/ndk/* 2>/dev/null | sort -V | tail -1)")"
fi
[ -d "$NDK/build/cmake" ] || { echo "no NDK found (set NDK or ANDROID_NDK_HOME)"; exit 1; }

ABI="${1:-all}"
API="${API:-android-30}"
VER=7.1.1
SRC="${FFMPEG_SRC:-$HOME/android-toolchain/ffmpeg-$VER}"
if [ ! -f "$SRC/configure" ]; then
  echo "FFmpeg source not found at $SRC (set FFMPEG_SRC); downloading..."
  mkdir -p "$HOME/android-toolchain"
  if command -v curl >/dev/null 2>&1; then
    curl -sL --retry 3 -o "$HOME/android-toolchain/ffmpeg-$VER.tar.xz" \
      "https://ffmpeg.org/releases/ffmpeg-$VER.tar.xz"
  else
    wget -q -O "$HOME/android-toolchain/ffmpeg-$VER.tar.xz" \
      "https://ffmpeg.org/releases/ffmpeg-$VER.tar.xz"
  fi
  tar xJf "$HOME/android-toolchain/ffmpeg-$VER.tar.xz" -C "$HOME/android-toolchain"
  SRC="$HOME/android-toolchain/ffmpeg-$VER"
fi

TC="$NDK/toolchains/llvm/prebuilt/linux-x86_64"

build_one() {
  local abi="$1" arch triple
  case "$abi" in
    arm64-v8a) arch=aarch64; triple=aarch64-linux-android ;;
    x86_64)    arch=x86;    triple=x86_64-linux-android ;;
    *) echo "unknown ABI: $abi (want arm64-v8a, x86_64 or all)"; exit 1 ;;
  esac
  local deps="$ROOT/android/deps/$abi"
  if [ -f "$deps/lib/libavcodec.a" ]; then
    echo "$abi: FFmpeg already built ($deps/lib/libavcodec.a)"
    return 0
  fi
  local api="${API#android-}"
  local cc="$TC/bin/${triple}${api}-clang"
  [ -x "$cc" ] || { echo "no clang for $abi at $cc"; exit 1; }
  # x86's assembly needs yasm/nasm, which the build machines do not carry; the C paths decode the same.
  # (aarch64 keeps NEON — it is the baseline ISA there and FFmpeg's code assumes it.)
  local archflags=()
  [ "$arch" = x86 ] && archflags+=(--disable-x86asm)
  local b="$ROOT/android/build/ffmpeg-$abi"
  rm -rf "$b"
  mkdir -p "$b"
  # -fvisibility=hidden: libpirates64.so links these statics without FFmpeg's version script, so FFmpeg's
  # internal symbols would stay interposable; aarch64's .S files load tables with adrp+add, which lld rejects
  # against a preemptible symbol ("recompile with -fPIC"). Hidden keeps them resolvable for the static link
  # (nothing needs FFmpeg's symbols at runtime) and makes the adrp relocations valid.
  ( cd "$b" && "$SRC/configure" \
      --target-os=android --enable-cross-compile --arch="$arch" \
      --cc="$cc" --cxx="${cc}++" \
      --ar="$TC/bin/llvm-ar" --ranlib="$TC/bin/llvm-ranlib" \
      --nm="$TC/bin/llvm-nm" --strip="$TC/bin/llvm-strip" \
      --prefix="$deps" \
      --disable-everything --disable-programs --disable-doc --disable-network \
      --disable-autodetect --disable-avdevice --disable-avfilter \
      --enable-demuxer=bink --enable-protocol=file \
      --enable-decoder=bink,binkaudio_rdft,binkaudio_dct \
      --enable-swscale --enable-swresample \
      --enable-static --disable-shared --enable-pic \
      --extra-cflags="-fvisibility=hidden" \
      "${archflags[@]}" \
    > configure.log 2>&1 || { echo "$abi: configure failed (tail of $b/configure.log):"; tail -20 "$b/configure.log"; exit 1; }
    make -j"$(nproc)" > build.log 2>&1 || { echo "$abi: build failed (tail of $b/build.log):"; tail -20 "$b/build.log"; exit 1; }
    make install > install.log 2>&1 )
  # The five static libs linux/common.cmake links, in its order; make install also leaves lib/pkgconfig (harmless).
  for lib in avformat avcodec swscale swresample avutil; do
    [ -f "$deps/lib/lib$lib.a" ] || { echo "$abi: lib$lib.a missing after install"; exit 1; }
  done
  echo "$abi: FFmpeg built ($deps/lib/libavcodec.a)"
}

if [ "$ABI" = "all" ]; then
  build_one arm64-v8a
  build_one x86_64
else
  build_one "$ABI"
fi