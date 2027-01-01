# Sid Meier's Pirates! (2004), rebuilt

> **This fork** (the `ultimate` branch) adds four things on top of
> [upstream](https://github.com/Pannoniae/pirates):
>
> - **Director's Cut** — ports the [Sid Meier's Pirates: Director's Cut](https://github.com/Tamamo-no-Bae/Pirates-DirectorsCut)
>   mod onto Pirates64: Venice as an eighth nation, Bermuda, Pirates/Indians/Jesuits as full powers, restored cut
>   content (land-battle artillery, the Boarding Platform, waterfalls, world events). All mod code is under
>   `#ifdef PIRATES_DC` (new code in `src/dc/`), each feature switchable in Config.ini `[DirectorsCut]`. It needs
>   the mod's asset files (Pak9.FPK, town music, governor voice) in `Assets\`; the
>   [releases](https://github.com/Tamamo-no-Bae/pirates/releases) carry a ready build with them. The pedia's
>   updated entries are ours, not the mod's: `tools/assets/opedidc_enu.master.txt` is the master, and
>   `python tools/assets/mkopedidc.py` builds the game's copy — put the result in the game's `custom\` folder
>   (it overrides the packs' pedia through the asset index; `src/pedia/PediaIndex.cpp`).
> - **Android** — a fourth platform (after Windows x64, Linux and macOS): the same source on a Direct3D 9 →
>   OpenGL ES 3 backend (`android/d3d9gles`), built with the NDK. Design, milestones and build recipe:
>   [`android/README.md`](android/README.md) and `docs/features/android_port.md`.
> - **Multiplayer (PvP)** — LAN ship battles between our own characters, ported from
>   [DENYHAX's sidmeierspirates-pvp](https://github.com/DENYHAX/sidmeierspirates-pvp) (MIT) and extended:
>   "Host Local Multiplayer" / "Join Local Multiplayer" on the main menu, each side loading its own career save
>   into its own world, and the overworld attack pulling the peer's flagship into a seeded ship battle — which
>   runs on to boarding and a sword duel, or ends a draw when one side sails away. All net code is under
>   `#ifdef PIRATES_PVP` (`src/net/`); design, wire protocol and phase status:
>   [`docs/features/multiplayer.md`](docs/features/multiplayer.md).
> - **Custom playable characters** — the appearance pool grows past the player's own rig: the named duel
>   villains, the French guard, the first mate, the bartender, the mysterious traveller, the barmaid and the
>   governors' daughters.
>
> Everything below is the upstream README.

> Note from Pan: apologies for the deluge of slop here, this was a "hands-off" (or in other words, quite vibecoded)
> project. I've always loved playing Pirates! but the lack of widescreen and clunky controls always drove me mad.
> Not to speak about the part where I alt-tab and the game crashes randomly, making it a game of twisted Russian
> Roulette of whether my last battle would get lost and get to reload at the latest arrival ;)
>
> The good news is that Claude doesn't get tired staring at Assembly, so here we fucking go!

The 2004 Firaxis remake of Sid Meier's Pirates!, decompiled function by function into C++ and rebuilt as a native
64-bit Windows game. The reconstruction plays the same as the original; on top of it come the things the original
gets wrong on a modern PC, each one kept identifiable as a change:

- **Widescreen at any aspect ratio**, ultrawide included, with the mouse landing where you click, and modern
  resolutions in the options (the original offers 4:3 only).
- **Instant alt-tab**: Direct3D 9 runs on Vulkan through [DXVK](https://github.com/doitsujin/dxvk).
- **WASD controls** as an alternative to the number pad, and **controllers** (Xbox, PlayStation, Switch Pro and most
  others) with on-screen button prompts.
- **Fixes for the original's bugs.** Fixes that change how the game plays are on by default and can each be turned
  off in Options, "Gameplay Fixes...".
- **Challenge settings**, off by default: Adam Milazzo's Challenge Pack, rebuilt in the game's code.
- Anisotropic filtering, multi-monitor, a resizable window, Steam presence, crash and freeze reports.

`changelog.txt` lists every difference from the original, newest first.

## Playing it

Download `Pirates64.7z` from [Releases](https://github.com/Pannoniae/pirates64/releases) and unpack it into your
Pirates! folder (the one with `Pirates!.exe` and `Assets`), then run `pirates64.exe`. The original exe beside it
keeps working, your saves load in both, and nothing of the game's own files is replaced.

You need:

- **The game.** The GOG, Steam or retail CD version. Its data (`Assets/`) is not in this repository.
- **A graphics card and driver with Vulkan 1.4**, for DXVK. There is no fallback to Windows' Direct3D 9.

The `README.txt` in the archive covers settings, controls, saves and what to send when it crashes.

## Building it

Needs Visual Studio 2022 or newer with the C++ desktop workload, Python 3.11 or newer, and Git on the `PATH`.
Everything else is in the repository: the engine's source, the libraries and their DLLs.

    python build.py --dev               # Release x64 -> build/msbuild/x64/Release/pirates64.exe
    python build.py --dev --debug       # Debug
    python build.py --dev -p Win32      # 32-bit
    python build.py -b                  # build Release x64 and pack release/Pirates64.7z (needs 7-Zip)

The first build also builds the engine (Gamebryo 1.2.2, from `third_party/gamebryo-1.2.2/source` with our
`port.patch`), which takes a few minutes; later builds reuse it.

To run or debug what you built, the game needs its data beside the exe. Copy `pirates.user.props.example` to
`pirates.user.props` and set `PiratesAssetsDir` to a folder holding a **copy** of your install's `Assets` and `custom`
(the build links them in; the game writes its settings beside them, so not your real install), and `PiratesGameDir`
for the debugger's working directory.

## How it was made

The target is the GOG `Pirates!.exe` (v1.0.2.0, compiled 2007-02-16, MSVC 7.1 with link-time code generation, no
PDB). Its code is half statically linked libraries, Gamebryo 1.1.2 and D3DX, matched byte for byte and named; the
other half, the game's own 2,895 functions, is the reconstruction.

Each function in `src/` is tied to its original by a row in `checks/claims/`. The gate (`tools/gate/`) compiles each
source file with the game's own compiler, Visual C++ .NET 2003, and compares every function with the original,
instruction by instruction. `python tools/gate/progress.py` gives the current count. The gate is a way to find
mistakes, not the goal: the goal is that the game behaves the same.

The game shipped against a modified Gamebryo 1.1.2, which exists only as 32-bit libraries. The 64-bit build uses
Gamebryo 1.2.2 built from source instead, with Firaxis's changes ported into it (`docs/engine_changes.md`).

| path | what |
|---|---|
| `src/` | the game, by subsystem (`STYLE.md` says how it is written) |
| `checks/` | which original function each source function is, and the known exceptions |
| `tools/` | the analysis (scripted Ghidra, the function map between compiles, the library matcher), the gate, the asset tools, the packager |
| `third_party/` | Gamebryo 1.2.2 (source), D3DX 9, Miles 9.3, Bink, SDL3, DXVK, Steamworks |
| `docs/` | the feature designs (`docs/features/`), the engine changes, what earlier Pirates! projects established (`docs/prior/`) |
| `results/` | the gate's verdicts |
| `NOTES.md`, `LEDGER.md` | the lab notebook, and the state of things |

The analysis tooling and the matching build (the gate's compiler and the original libraries) read inputs that are
not in the repository: the game's exe, the VS .NET 2003 discs, the 2003 Platform SDK, the DirectX Summer 2004 SDK
and the Gamebryo 1.1.2 SDK, all under `artifacts/` (paths in `config.toml`). You only need them to work on the
reconstruction itself, not to build or play the game.

## Thanks

To **Adam Milazzo** ([adammil.net](http://www.adammil.net)). His annotated IDA database of the game
(`pirates.idb`) is where this reconstruction started, and many of the names in `src/` are his. The Challenge
settings (Iron-man careers, slower aging, top pirates who never surrender, a crew that wants paying, the minor-nation
relations, useful disguises and artifacts, realistic cannonball speed) are his Challenge Pack: the ideas and the
design are his.

To the other Pirates! projects whose findings are collected in `docs/prior/`: nicolas-found42's
sid-meiers-pirates, pemfofficial's PEMF, DENYHAX's sidmeierspirates-pvp and twitchplayskh's Pirates-Unbound.

Sid Meier's Pirates! belongs to Firaxis Games and 2K. This is a fan project, not affiliated with them. The
middleware belongs to its makers: Gamebryo (Gamebase), Miles and Bink (RAD Game Tools), D3DX (Microsoft), DXVK and
SDL (zlib licence), Steamworks (Valve).
