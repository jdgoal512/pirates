# The Android build

The fourth platform of the modern game (after Windows x64, Linux and macOS): the same `src/`, the same
Gamebryo 1.2.2, the Director's Cut mod included (`PIRATES_DC`). Design and milestones:
`docs/features/android_port.md`.

## State

Milestones 1-3 — **done** (2026-12-19/20): the tree builds through the NDK for `arm64-v8a` and
`x86_64` — the engine, `winshim`, `miles`, the real `linux/bink` over FFmpeg, `android/d3dx_min`, and
`android/d3d9gles` (Direct3D 9 on OpenGL ES 3.0), linked into `libpirates64.so`; the APK harness
(`android/apk/`) runs it on the phone (menu renders, audio plays, sea/town/battle scenes draw). The
green-ocean bug is root-caused (uninitialized `glTexStorage2D` contents sampled during the first sea
view's texture streaming; Adreno garbage is greenish) with the zero-fill fix staged, pending device
verification. M4 (Bink movies) is done on the build side 2026-12-20; device playback pending (the
movies live in the install's `Assets/Bink/`). Design and milestones: `docs/features/android_port.md`.

## Building

Needs: the NDK (r27 tested), CMake 3.19+, Ninja, Python 3, and Wine's Windows SDK headers (the same ones
the Linux build takes from `/usr/include/wine/wine/windows`; on Ubuntu, `apt-get download libwine-dev`
and `dpkg-deb -x` it, no root needed). SDL3 3.4.20 source is downloaded automatically if not present.

    ./android/build.sh                    # arm64-v8a (phones); objects only for now
    ABI=x86_64 ./android/build.sh        # the emulator ABI (KVM)
    ./android/build.sh ninja -v          # extra args go to ninja

Output: `build/android/<ABI>/`. The script builds SDL3 and FFmpeg (7.1.1, the Bink demuxer + decoders +
swscale/swresample, static) into `android/deps/<ABI>/` if not there already (FFmpeg via
`android/build_ffmpeg.sh`, which downloads the source if missing), applies the
engine patches (`linux/tools/enginepatch.py apply` + `apply-mac`, idempotently), generates the
case-corrected header symlinks (`build/casefix/`) if missing, and configures with the NDK toolchain
(`-DANDROID_PLATFORM=android-30`, the GLES 3.0 floor the Rust port validated on-device; libaaudio's
NDK stubs start there).

## What is shared with the Linux build

`linux/common.cmake` builds the engine libraries and the game for both; the Android `win_compat` is the
Linux one minus `-mavx2 -mfma` (x86-64's), plus `PIRATES_ANDROID` next to `PIRATES_LINUX` — the game's
non-Windows branches are Android's too (see `linux/compat/pirates_android.h`). `winshim`, `miles` (SDL3
audio -> AAudio/OpenSL on Android), `bink` (FFmpeg; its CMake skips `bink_test`, `pthread` and
`atomic` on Android) and `d3dx` (Wine's D3DX9 + vkd3d-shader) are the Linux libraries, modified only
where Android needs a branch.

## What is new here

- `d3d9gles/` (milestone 2): the project's Direct3D 9 on OpenGL ES 3.0, mirroring `macos/d3d9metal`'s
  architecture — `sm1_translate` (pure C++) gains a GLSL ES output dialect for the game's SM1 shaders,
  plus the fixed-function path and the device/draw subset the game uses.
- Packaging (milestone 4): a NativeActivity APK (no Gradle: aapt2 + zipalign + apksigner, as
  `pirates-android-port` does), game data bundled or downloaded with hashes.

## Testing

- `ABI=x86_64` + the KVM Android emulator runs the game natively on this kind of machine.
- Real phones: `arm64-v8a`. The Rust port's on-device notes (Mali-G76, GLES 3.0, API 24+) are the
  reference for what works.