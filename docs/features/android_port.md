# Android port (design)

Status: design agreed 2026-12-19; implementation starting. This is the fourth platform after Windows
(x64, DXVK), Linux (x86-64, native DXVK -> Vulkan) and macOS (arm64, `libd3d9metal`). The tree it builds
is the `ultimate` branch: upstream Pirates64 + the Director's Cut mod (`PIRATES_DC`, `src/dc/`,
Config.ini `[DirectorsCut]` switches).

## Why port the C++ game instead of upgrading the Rust recomp

The repo history had two lineages: this reconstruction, and `pirates-android-port` (eendor), a static
recompilation of the x86 exe into Rust with its own runtime (GLES 3.0, AAudio, MJV movies). The Rust port
runs on phones today but its game code is machine-generated: the ~50 bug fixes, the widescreen work, the
gamepad package and the Director's Cut cannot be ported into it economically, and it has no widescreen and
(no) analog gamepad support. Porting this tree carries all of it for free; the Rust port's runtime remains
the reference for what works on Android hardware.

## What reuses the Linux recipe, what is new

`linux/` already proves the shape: same `src/` + engine, `winshim` (Win32 on SDL3/POSIX), `miles` (Miles
calls on an SDL3 audio stream), `bink` (Bink on FFmpeg), `d3dx` (Wine's D3DX9 + vkd3d-shader), Wine's
Windows headers, and a platform seam (`platform/SdlHost.*`) that translates SDL events into the game's
WM_/VK_ vocabulary. SDL3 has an official Android backend (window, input incl. gamepads, audio via AAudio/OpenSL),
so most of `linux/` ports as-is:

| piece | Android story |
|---|---|
| `src/` game code | portable C++; drop `-mavx2 -mfma` (ARM gets NEON); `src/cpu_gate.cpp` is Windows-only, not in this build |
| Gamebryo 1.2.2 (`third_party/gamebryo-1.2.2/source`) | portable, builds from source on every platform already |
| `linux/winshim` | POSIX + SDL3; `/proc/self/exe` exists on Android; app-private storage via SDL_AndroidGetInternalStoragePath / Java env |
| `linux/miles` | SDL3 audio stream -> AAudio backend; portable |
| `linux/bink` | FFmpeg for aarch64-linux-android (prebuilt or built here); or offline-convert movies like the Rust port |
| `linux/d3dx` | Wine's D3DX9 is C; vkd3d-shader is C; both compile for Android (verify) |
| Wine Windows headers | header-only; vendored or fetched at build time |
| SDL3 | vendored at `third_party/SDL3`; build with the NDK toolchain |
| **Direct3D 9** | **the one new piece** — see below |
| packaging | NativeActivity APK (no Gradle needed: aapt2 + zipalign + apksigner, as `pirates-android-port` does), or Gradle if preferred later |
| game data | the install's `Assets/` (+ DC's `Pak9.FPK`, town music, governor voices) — bundled per-ABI or downloaded like the Rust port's verified mirror |

## Direct3D 9 on Android: `d3d9gles`

DXVK is x86-only and does not run on Android; there is no d3d9.dll to swap. The macOS port is the
precedent: `macos/d3d9metal` is the project's own Direct3D 9 implementation covering only the subset the
game uses (no cube/volume textures, shader model 1.1), with `sm1_translate` — pure C++, no Metal headers —
turning the game's SM1 vertex/pixel byte code into shader source at runtime (cached).

`android/d3d9gles` mirrors that architecture on OpenGL ES 3.0 (the API the Rust port proved on-device,
Mali-G76; GLES 3.0 is the floor the Rust port targets, API 24+):

- `sm1_translate` gains a GLSL ES 3.0 output dialect (or a backend-dialect parameter); the DXBC front end
  and SM1 semantics are unchanged.
- A fixed-function path (the `fixedfunc.metal` equivalent) in GLSL.
- Device/draw/resources/state layers following `d3d9metal`'s structure: the game's D3D9 call surface is
  already inventoried there (`device_methods.inc`, `device_stubs.inc`).
- EGL on the Android native window (via SDL3's window, or ANativeWindow directly if SDL's GL context
  management interferes).
- Vulkan backend later, if performance demands it; the state-tracking layer is backend-agnostic.

Known-good reference implementations to crib from: `macos/d3d9metal` (architecture, SM1 semantics, the
caps/fallback discipline) and `pirates-android-port/crates/pirates_runtime/src/{shims/draw,gpu}` (what a
minimal D3D9-on-GLES subset needs on real Android hardware, incl. the zero-normal unlit fallback for the
black-NPC bug).

## Input

SDL3's Android backend delivers touch (as mouse + on-screen keyboard via the platform ime), gamepads
(Xbox/PS/Switch/generic, `gamecontrollerdb.txt`) and the back button. `SdlHost` already translates SDL
events into WM_/VK_ for Linux; the Android build reuses it, plus:

- the game's existing gamepad package (nine Firaxis pad maps made real, per-scene maps, rumble, on-screen
  name picker) works unchanged above the seam;
- touch: the Rust port's enlarged keypad overlay is worth mirroring for sailing/battles/duels/dancing;
- back gesture -> Escape (the Rust port does this; SDL3 has no direct equivalent, needs the Java
  KEYCODE_BACK via the activity, or SDL's Android back button = `SDL_KBDKEYCODE_AC_BACK`... verify).

## Milestones

1. **Toolchain + first compiles** — DONE 2026-12-19: `android/` CMake project through the NDK r27c
   toolchain; SDL3 3.4.20 built static per ABI (`android/build.sh`); the engine (both gamebryo patches
   applied), `winshim` and all 194 game sources compile to objects for arm64-v8a, x86_64 next.
   (`src/cpu_gate.cpp` is Windows-only and not in this build; aarch64 gets NEON, x86_64 Android its
   SSE2 baseline.)
2. **d3d9gles**: sm1_translate GLSL dialect + fixed-function + device/draw subset; boot to menu on the
   emulator.
3. **Audio + movies**: miles on SDL/AAudio, bink on FFmpeg-for-Android (or converted movies).
4. **Packaging + data**: APK (NativeActivity), game data bundle/download with hashes; DC assets
   (`Pak9.FPK` et al) included.
5. **Play-through + fixes**: the Rust port "has not been played through to the end"; same for this.
   Performance work after correctness (the Rust port was CPU-limited at 20-30 fps before its speed work).

## Open questions

- Bundle vs download game data (~1.4 GB with DC assets; Play policy pushes download, sideloading allows
  bundle; the Rust port's hashed-manifest download flow is proven and reusable).
- Gradle vs raw build-tools packaging (raw is proven by the Rust port and scriptable here; Gradle buys
  Play Store signing/split machinery later).
- Whether `d3dx` (Wine's D3DX9) is needed at all on Android or the engine's shader path can be trimmed
  (the macOS build still uses vkd3d-shader, so presumably yes).
- FFmpeg-for-Android: prebuilt binaries vs build script (linux/bink links static FFmpeg libs).