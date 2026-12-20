# Android port (design)

Status: design agreed 2026-12-19; the d3d9gles backend is written, links for arm64-v8a and x86_64
(2026-12-20), and the game now RUNS on a phone — the main menu, town and sea scenes render and audio
plays (2026-12-20, arm64-v8a on a Samsung SM-P613 / Android 14, ~19-21 fps). The SM1 shader path is
on-device (53 shaders precompiled to bytecode, all requests matched, 0 compile failures) and the
color-corruption bug (textures created on the game's loader threads got no GL name) is fixed by deferred
GPU materialization. Residual: the ocean renders green for a few seconds after the first departure
(uninitialized texture contents being sampled, Adreno-specific) — reproduced headlessly, under
investigation. Intro movies wait on Bink (M4). This is the fourth platform after Windows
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
| `linux/bink` | FFmpeg for Android, built per ABI by `android/build_ffmpeg.sh` (static, Bink demuxer + bink/binkaudio decoders + swscale/swresample) |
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

Following `docs/features/macos_port.md`'s Metal backend (M0-M7), which is the same job on a different
API — its measured facts carry over: the game uses about 60 device methods, only vs/ps 1.1 shaders (38
`.vsh`, 17 `.psh`), 2D textures only, D24S8/D16 depth, three light types, no cube/volume/MSAA in the
base path, and its fixed-function feature census (table fog linear/exp, vertex blend 1-3 weights,
texgen reflection vector, COLORVERTEX, alpha test, SELECTARG1/2 + MODULATE + ADD combiners).

1. **Toolchain + first compiles** — DONE 2026-12-19: `android/` CMake project through the NDK r27c
   toolchain; SDL3 3.4.20 built static per ABI (`android/build.sh`); the engine (both gamebryo patches
   applied), `winshim` and all 194 game sources compile to objects for arm64-v8a and x86_64.
   (`src/cpu_gate.cpp` is Windows-only and not in this build; aarch64 gets NEON, x86_64 Android its
   SSE2 baseline.)
2. **d3d9gles M0-M1 (menu)**: entry (`Direct3DCreate9` export), EGL surface on the SDL window, device
   and resource stubs with the unimplemented-call census (the macOS pattern), `Clear` + present, then
   the 2D fixed-function menu path (XYZRHW, `DrawPrimitiveUP`, texture formats, VB/IB with DISCARD
   renames). Exit: the main menu and intro movies render.
   The backend is WRITTEN 2026-12-20 (`android/d3d9gles/`, ~2000-line `gl_backend.cpp` plus the device,
   resources, FF state, formats, PSO cache and vertex layout; the SM1 translator is compiled from
   `macos/d3d9metal/`), the SDL window carries the ES context (`SDL_WINDOW_OPENGL`, context owned by
   SDL), and the executable links for both ABIs: everything static but the system libraries (SDL3 static
   from `android/deps/`, GLESv3, OpenSLES, aaudio, android, log; android-30 is the floor — libaaudio's
   NDK stubs start there), `-Wl,--no-dependent-libraries` for the engine's MSVC-style
   `#pragma comment(lib, "D3DX9.lib")`. The link needed one Android stand-in of a linux/ library,
   `android/d3dx_min` (Wine's math.c + d3dx_helpers.c + port layer + GUIDs + the precompiled SM1 shader
   bytecode below, plus stubs for the .fx effect and texture-from-file D3DX calls); bink is the real
   `linux/bink` over the static FFmpeg `android/build_ffmpeg.sh` builds (2026-12-20, M4: FFmpeg 7.1.1,
   the Bink demuxer + the bink/binkaudio_rdft/binkaudio_dct decoders + swscale/swresample, static,
   `-fvisibility=hidden` so aarch64's adrp-into-table relocations are valid inside libpirates64.so;
   the `android/bink_stub` stand-in is gone). The APK harness (android/apk/) got it
   running on the phone (2026-12-20): the menu renders and audio plays, after fixing a start-up crash
   (g_mainThreadId's static initializer ran on the loader thread, so the SceneModel loading guards never
   matched and ResetParticles walked a half-built model) and the FF uber-shader's ESSL 3.00 compile
   errors. The intro movies play through `linux/bink` (picture to an X8R8G8B8 offscreen surface —
   d3d9gles has no YUY2, the game's fallback — and StretchRect to the backbuffer; sound through the
   miles mixer); device verification pending. The 3D scenes and the SM1 shader path are M2-M3.
   Device testing has two file switches in the game folder (`getFilesDir()`): `cmdline` (whitespace-
   separated argv for the native SDL_main — how `/headlesstest /script=... /mode=...` runs are launched,
   read by `PiratesActivity.getArguments()`; absent = normal play) and the winshim's `trace` / `dbg`
   marker files (draw trace, pixel-stage overrides).
3. **d3d9gles M2-M3 (scenes + shaders)**: 3D fixed function (lights, fog, texgen, combiners, alpha
   test, blend, depth/stencil) and the SM1 translator's GLSL ES 3.0 dialect (sm1_translate gains the
   dialect; validated on the host with glslang against the game's own `Assets/Shaders/FX` byte code,
   numerically on device). Exit: town, land battle and sea render.
   The translator half is DONE 2026-12-19 (6056193d): `Sm1Dialect::GlslEs300` shares the DXBC front end
   and all semantics with the MSL dialect (whose output is byte-identical to before, translator version
   still 5); `linux/tests/sm1glslcheck` validates on the host with the tree's Wine assembler +
   glslangValidator -- 539 checks, 0 failed, covering all 56 shaders the game ships (53 DX9 files, the
   terrain ones through `g++ -E -P` as the engine does, plus the `.fx` inline asm blocks; the `.fx` HLSL
   entries need vkd3d-shader and stay device-side). The device half is DONE 2026-12-20: the ~53 SM1
   shaders the game requests are precompiled to bytecode on the host (`android/tools/sm1asm`, Wine's
   assembler) and shipped as `android/d3dx_min/sm1_bytecode.c`, served through
   `D3DXAssembleShaderFromFileA` keyed by case-insensitive basename — on device every ASM request matches
   the table (25-27 shaders per scene, 0 compile failures, including all 8 ocean water shaders). The
   three `.fx` HLSL effects (ocean EMBM, dance reflection) fail cleanly by design and stay deferred
   (vkd3d-shader work). What remains: on-device numeric agreement and the green-ocean bug (uninitialized
   texture contents sampled during the first sea view's texture-streaming window; reproduced headlessly).
4. **Audio + movies**: miles is the real `linux/miles` (pure C/C++ — dr_wav, dr_mp3, hrtf — no SSE
   intrinsics), on SDL3's Android audio (OpenSLES + AAudio, both linked). Bink is the real `linux/bink`
   over FFmpeg 7.1.1, built per ABI by `android/build_ffmpeg.sh` (DONE 2026-12-20, M4: static, the Bink
   demuxer + bink/binkaudio_rdft/binkaudio_dct + swscale/swresample only, `-fvisibility=hidden` so
   aarch64's `.S` adrp-into-table relocations are valid inside libpirates64.so; x86_64 without x86 asm,
   no yasm on the build machines). The picture path needs nothing new: the game's YUY2 surface ask fails
   cleanly (d3d9gles has no YUY2) and falls back to X8R8G8B8, `BinkCopyToBuffer` writes the locked
   offscreen surface, `StretchRect` puts it on the backbuffer; the sound is a miles voice. Device
   verification pending (the movies live in the install's `Assets/Bink/`, on the tablet).
5. **Packaging + data**: APK (NativeActivity, aapt2 + zipalign + apksigner), game data bundle or
   hashed download; DC assets (`Pak9.FPK` et al) included.
6. **Play-through + performance**: a full game on a phone; the Rust port's on-device notes are the
   reference (it was CPU-limited at 20-30 fps before its speed work).

## Open questions

- Bundle vs download game data (~1.4 GB with DC assets; Play policy pushes download, sideloading allows
  bundle; the Rust port's hashed-manifest download flow is proven and reusable).
- Gradle vs raw build-tools packaging (raw is proven by the Rust port and scriptable here; Gradle buys
  Play Store signing/split machinery later).
- Whether `d3dx` (Wine's D3DX9) is needed at all on Android or the engine's shader path can be trimmed
   — ANSWERED 2026-12-20: its math and format helpers are reached (five matrix functions from the
   game's camera, the SCM code's matrix work), and its `D3DXAssembleShaderFromFileA` is reached too — the
   engine compiles the NSB shader sources at runtime — so `android/d3dx_min` links Wine's `math.c` +
   `d3dx_helpers.c` + the port layer + `sm1_bytecode.c` (the game's SM1 shaders precompiled to bytecode on
   the host, served by basename) and stubs the `.fx` effect and texture-from-file calls (the three HLSL
   effects fail cleanly; vkd3d-shader is the follow-up if they are ever needed). The full Wine d3dx
   (bison/flex parsers + a vkd3d-shader Android build) stays a follow-up only if a path ever needs it.
- FFmpeg-for-Android: prebuilt binaries vs build script (linux/bink links static FFmpeg libs).
   — ANSWERED 2026-12-20: build script (`android/build_ffmpeg.sh`), FFmpeg 7.1.1 (the version the macOS
   build carries, avcodec 61), configured down to the Bink demuxer + the bink/binkaudio decoders +
   swscale/swresample + the file protocol, static and `-fvisibility=hidden`, installed per ABI under
   `android/deps/<ABI>`; `build.sh` runs it when the libs are missing. Prebuilts would mean trusting
   someone else's flags; the script is ~90 lines and reproducible.