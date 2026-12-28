# Notes

Lab notebook. Measurements and the reasoning behind them; append-only in spirit.
`LEDGER.md` holds the current state.

## 2026-11-11: first measurements of the target

Target: `Pirates!.exe`, 3,334,144 bytes, sha256 `ff63d5dc...153e`, image base 0x400000,
entry RVA 0x1F232C, linker 7.10.

### Sections

| section | VA | virtual size | raw size | non-zero tail ends at |
|---|---|---|---|---|
| `.text` | 0x001000 | 0x2C1000 (2,887,680) | 0x2C1000 | 2,885,050 |
| `.rdata` | 0x2C2000 | 0x057000 (356,352) | 0x057000 | 355,943 |
| `.data` | 0x319000 | 0x1D8000 (1,933,312) | 0x011000 (69,632) | 66,409 |
| `.rsrc` | 0x4F1000 | 0x002000 | 0x002000 | directory size 0x1B08 |
| `.modCode` | 0x4F3000 | 0x001000 | 0x001000 | all zeros, flags 0x70000020 (RWX-ish) |
| `.modData` | 0x4F4000 | 0x001000 | 0x001000 | all zeros, flags 0xC0000040 |

- 0xCC bytes in `.text`: 70,451 (upper bound on int3 padding; includes operand bytes).
- `.data` is 66 KB initialised, about 1.86 MB zero-fill.
- **The section table is not pristine linker output.** Every virtual size is exactly
  page-rounded, file alignment is 0x1000, and two empty `.modCode` / `.modData` sections
  sit at the end. Origin unknown (open question for the user: is this Adam Milazzo's
  patch-ready exe?). Contents of the original four sections have not been compared with
  an untouched retail copy.
- **No base relocation table** (data directory 5 is empty). Absolute address references
  can only be found by analysis; a ck2-style delink has no ground truth for DIR32 here.
- No export table. Imports at RVA 0x316DA8, IAT at 0x2C2000 (0x5AC bytes).

### Rich header (`tools/pirlib/rich.py`)

| product | build | objects |
|---|---|---|
| Utc1310_LTCG_CPP | 3077 | 161 |
| Utc1310_CPP | 3077 | 410 |
| Utc1310_CPP | 4035 | 121 |
| Utc1310_C | 3077 | 15 |
| Utc1310_C | 2067 | 12 |
| Utc1310_C | 2179 | 2 |
| Utc1310_C | 4035 | 1 |
| Utc13_C | 9178 | 3 |
| Masm710 | 3077 | 8 |
| Masm614 | 8444 | 6 |
| AliasObj710 | 2067 | 6 |
| Implib710 / Implib700 | various | 27 |
| Import0 | 0 | 518 |
| Cvtres710 / Linker710 | 3052 / 3077 | 1 / 1 |

- **161 `/GL` objects** compiled with cl 13.10.3077 (VC++ 2003 RTM). That is the LTCG
  tier. Presumed to be the game's own code; not yet verified which bytes they own.
- **About 570 non-LTCG compiled objects** across four compiler builds: a COFF tier of
  static libraries. Which library owns which build number is not yet established.
- Visual Studio .NET 2003 is installed on this machine at
  `C:\Program Files (x86)\Microsoft Visual Studio .NET 2003` (cl build not yet checked
  against 3077).

### Strings

- Gamebryo 10.1.0.0, statically linked: `NiMain`, `NiAnimation`, `NiCollision`, `NiDX9`
  version strings, plus the NIF and KFM file-format banners.
- D3DX (76 hits), zlib (`deflate 1.` / `inflate 1.` banners), libpng.
- PDB path only: `c:\Projects\branches\piratespcpatch\Pirates\Release\Pirates!.pdb`.
- One source path: `.\FLandscape.cpp`.
- **RTTI is effectively off.** Four type descriptors in the whole image: `type_info`,
  `exception`, `std::logic_error`, `std::length_error`. Class hierarchies cannot be
  recovered from RTTI for game or Gamebryo classes (Gamebryo carries its own `NiRTTI`
  name strings, which is a separate thing and not yet examined).

### Acquired inputs (all under `artifacts/`, sha1 checked against the archive.org metadata)

| what | archive.org item | file sha1 |
|---|---|---|
| VS .NET 2003 Professional disc 1 | `X09-46364` | `33a96c2dfe0ed5bd344f8f77de13133c5b850850` |
| VS .NET 2003 Professional disc 2 | `X09-46368` | `73cb52de769b38701df39cb55a82cb1536458857` |
| Gamebryo 1.1.2 evaluation, unpacked | `gamebryo-1.1.2-evaluation-unpack` | `166775f1e872b6b27bdb00640f6f8a667576168e` |
| Gamebryo 1.2 full source | `gamebryo-1.2-source` | `eb9eabd360f17401502c71018e011ec0f295d31b` |

- The disc dumps are Alcohol MDF images with 2448-byte sectors (2352 raw + 96 subchannel),
  Mode 1; `tools/toolchain/mdf2iso.py` cooks them to ISO for 7-Zip. The compiler is loose
  on disc 1 under `Program Files\Microsoft Visual Studio .NET 2003\Vc7\bin`; `msobj71.dll`
  (needed by `/GL` code generation) is only on disc 2 under `Common7\IDE`.
- Not fetched yet: DirectX SDK Summer 2004 / October 2004 (`dxsdk_sum2004`, `dxsdk_oct2004`
  exist on archive.org) for the static D3DX; which one matches is untested.
- Prior Pirates! projects cloned to `artifacts/prior` (GitHub, shallow): `pemfofficial/PEMF`
  @ 27a146c, `twitchplayskh/Pirates-Unbound` @ ec87727, `DENYHAX/sidmeierspirates-pvp`
  @ bc5fd73. Their addresses are for the retail 1.02 and/or Steam executables; the Steam
  build is, per the pvp project's log, a different compile of the same source, so its
  addresses do not carry over directly.

### Gamebryo: the libraries in the image are the 1.1.2 evaluation SDK's

`python tools/libmatch/match.py gamebryo_1.1.2_release artifacts/extracted/gamebryo_1.1.2_eval/SDK/Win32/Lib/VC71/ReleaseLib`

33 libs, 33,704 code sections: 10,852 found at exactly one address, 1,783 at several
(identical small functions), 9,237 absent, 11,832 too small to search for (< 16 bytes or
no 6-byte relocation-free run). 695,165 bytes of `.text` covered (24.1%); 3,329 distinct
addresses named. Largest: NiMain 266 KB, NiCollision 164 KB, NiAnimation 139 KB,
NiDX9Renderer 137 KB, NiParticle 90 KB. Libraries the game does not link (the DX8
renderer, NiOpenFlight) also score, through COMDATs they share with the ones it does, so
the per-library unique counts overstate which libraries are present.

### What the ck2 workflow keeps and loses here

ck2 reconstructs from a full private PDB; every gate there reads it. Without one:

- Kept: repo shape, pinned target, PE/Rich readers, headless Ghidra, the debugger tracer,
  the idea of holding out one function at a time behind convention adapters, structural
  audits (callees, vtable slots, literals, control flow) re-keyed by address.
- Lost: line gate, per-line callee gate, TPI type extractor, source layout from recorded
  paths, parameter locations from symbol records (LTCG custom conventions must come from
  analysis), contribution-based delink.
- The bar set by the user: same behaviour, not same bytes.

## 2026-11-11 (later): three builds, the library partition, the toolchain end to end

### Three builds of 1.0.2.0 (30927)

| | size | sha256 | link time | PDB path | who uses it |
|---|---|---|---|---|---|
| retail 1.02 | 3,325,952 | `ffb2cd92...` | 2005-07-06 | `c:\Projects\branches\piratespcpatch\...` | pvp project; Adam Milazzo's database |
| ours | 3,334,144 | `ff63d5dc...` | 2005-07-06 | same | retail 1.02 with `.text` patches and `.modCode` / `.modData` appended |
| GOG | 3,323,288 | `6e88b90e...` | 2007-02-16 | `d:\projects\archive\PiratesPC\...` | PEMF, nicolas-found42 |
| Steam | 1,189,888 | `5342209c...` | (packed) | | packed; PEMF reports the unpacked code passes its GOG byte probes, pvp reports its `.text` differs from retail 1.02 |

- Sizes, hashes and the GOG header facts are as recorded by those projects, not measured
  here: neither a clean retail exe nor the GOG / Steam exe is on this machine.
- The Steam install folder (`D:\SteamLibrary\steamapps\common\Sid Meier's Pirates!`) holds
  our patched exe (same sha256, written 2026-05-05), not Steam's. Every other file there
  dates from the install.
- GOG `.text` is 2,878,602 bytes against 2,885,050 here: a recompile, not a patch.
- Recommendation: pin the 2007 compile. It is the code on sale, a clean copy is obtainable,
  and the larger body of outside knowledge (PEMF) is keyed to it. Adam's database then
  crosses over through a function map between the two compiles, which is needed in either
  direction anyway.

### D3DX: the Summer 2004 SDK's static `d3dx9.lib` is the one in the image

`python tools/libmatch/match.py d3dx9_sum2004 artifacts/extracted/dxsdk_sum2004/x/Lib/d3dx9.lib`

7,552 code sections: 2,037 unique, 400 multi, 3,861 absent. 793,658 bytes of `.text`
(27.5%), 1,775 names. The libjpeg / libpng / zlib banners are D3DX's own copies. The
VS2003 CRT / ATL / MFC static libs account for 2,157 bytes (the CRT is the DLL).

### The partition (`tools/libmatch/coverage.py`)

Non-LTCG objects sit in link order, so the libraries are bands:

    0x001000 - 0x127700   game
    0x127700 - 0x137020   game and Gamebryo COMDATs interleaved
    0x137020 - 0x1F3000   Gamebryo
    0x1F3000 - 0x2B5000   D3DX (the CRT entry point 0x1F232C sits at the seam)
    0x2B5000 - 0x2C0000   Gamebryo again (small)

Below 0x137020: 3,006 functions, 1,205,982 bytes, of which 124 (10,650 bytes) are matched
library COMDATs. The remaining 2,882 functions, 1,195,332 bytes, are the reconstruction's
work list. Sizes: the largest is 32,911 bytes, ten are over 11,900, the median is 127.
Adam's database hand-names 247 of them and gives 1,579 a type string. Its other "user"
names are on library functions (745 on D3DX, 65 on Gamebryo), where the vendor symbol now
supersedes them (201 addresses carry both; the hand name stays as a secondary label).

### Toolchain inputs added

| what | archive.org item | sha1 |
|---|---|---|
| DirectX 9.0 SDK Summer 2004 | `dxsdk_sum2004` | `73d875b97591f48707c38ec0dbc63982ff45c661` |
| Platform SDK February 2003 (13 cabs) | `psdk-full.-1` | per file, all checked against the item metadata |

- The Platform SDK is MSI + cabs; `msiexec /a CoreSDK-x86.msi /qn TARGETDIR=...` unpacks it
  without installing. Headers and libs land under `common\`.
- Gamebryo's D3D headers need `/D_DX9`. 1.1.2 has no `NiNew`; objects are made with `new`.
- **The evaluation SDK is time-locked.** `smoke.exe` exits inside `NiInit` with a message
  box "NetImmerse Evaluation Copy: The supplied Gamebryo timelock (8469DD85B0554A49,
  Internal) has expired". The code is `NiSystem.lib`'s `timelock.obj`
  (`?NiInitTimeLock@@YAHXZ`) and `NiSystemTimelock.obj`; the string `timelock` does not
  occur in the game's image, and 39 other NiSystem sections do match it. `smoke.py`
  therefore links only, and runs with `--run`.

### Game data

`python tools/fpk/unfpk.py`: the FPK container is the Civ4 one (format in the script's
docstring; PEMF's `tools/fpk.py` was the reference). 15,116 entries, 846,972,160 bytes,
flat namespace, no name in more than one archive.

### The outside projects, read

- **PEMF** (`pemfofficial/PEMF`): a `version.dll` mod framework for the GOG build. The
  worth is `docs/GAME_API.md` (413 distinct addresses), `src/core/game.h` and
  `re/out/offsets.json`; about 1,300 distinct addresses across the tree.
- **nicolas-found42/sid-meiers-pirates** @ 3a3c634: GOG build. A Ghidra inventory of 8,181
  functions (8,099 placeholder names; the 82 others are Ghidra's own), machine-generated
  C++ candidates for 7,862 functions of which 6 are byte-identical (119 fail, the rest
  unverified), and `reconstruction/include/vtable-map.json`, 562 vtables with their slots
  and storing functions. No names, no types beyond synthetic ones. Its matching premise
  (byte-identical per function with `/O2`) does not hold for the LTCG band.
- **pvp**: the ship battle on retail 1.02, so its addresses are ours: `ShipBattle`
  0x479FA0, `ShipMove` 0x477460, `Fire` 0x477C10, the AI 0x478690, the 0x4A8-byte ship
  table at 0x8BE468, and more in `docs/DEVLOG.md` "Session 1".

## 2026-11-12: goals agreed, repinned to the GOG exe

### Decisions (user; the full text is `CLAUDE.md`, "Goals")

- Deliver the source and a game that works on a modern machine; the source wins a conflict.
- Rebuild, do not swap: no reconstructed functions hosted in the original process. The
  VC7.1 x86 matching build is the oracle; a modern x64 build is compiled alongside and
  used at the end.
- The target is the 2007 compile (GOG). Features: widescreen and alt-tab, falling out of
  the reconstruction; gameplay changes opt-in with vanilla defaults, none chosen.
- "Addresses are ours" in the entries above means the 2005 image, now called `retail05`.

### The GOG image, measured

`artifacts/target/gog/Pirates!.exe`, copied from `D:\games\Sid Meier's Pirates`:
3,323,288 bytes, sha256 `6e88b90e...47c9`, as PEMF and nicolas-found42 recorded.

- Linked 2007-02-16 22:13:27 UTC. PDB path `d:\projects\archive\PiratesPC\Pirates\Release\Pirates!.pdb`.
- Four sections, virtual sizes not rounded (`.text` 0x2BEC8A): untouched linker output.
  `.text` 0x1000, `.rdata` 0x2C0000, `.data` 0x317000, `.rsrc` 0x4EF000. Entry RVA
  0x1F09AC. No base relocations here either.
- Rich header: the same as the 2005 image entry for entry (161 `/GL` objects, 410 + 121
  C++, the same C and MASM counts) except Import0, 516 against 518.
- Library match, same commands as 2026-11-11: Gamebryo 1.1.2 10,852 unique / 1,783 multi /
  9,237 absent, 695,165 bytes; D3DX Summer 2004 2,037 / 400 / 3,861, 793,658 bytes; VC7.1
  libs 2,157 bytes. **Every count is identical to the 2005 image's.** The two compiles
  link the same library objects; what differs is the game band.
- Ghidra auto-analysis: 8,526 functions in 2.7 min; `apply_names.py` named 5,120 and
  created 1,094 more. 45,050 bytes of `.text` in no function, 76,154 padding.
- Partition: solid library code starts at RVA 0x134410 (0x137020 in the 2005 image). Below
  it 2,463 unclaimed functions, 1,152,439 bytes, and 100 matched library COMDATs (6,212
  bytes). Largest function 32,911 bytes, the same size as the 2005 image's largest; tenth
  largest 11,969; median 159.
- The function count is not comparable with the 2005 image's 2,882: that project had IDA's
  10,401 function starts applied before counting, this one has only Ghidra's discovery.
  The byte totals (1,152,439 against 1,195,332) are the better comparison, and 43 KB of
  that gap is about the size of what is in no function here. Not resolved.

### Tooling change

`config.toml` now holds `[targets]`; `PIRATES_TARGET` selects one and everything derived
from an image lives under `build/<target>/`. The 2005 project moved to `build/retail05/`
unchanged (still opens: 11,151 functions). `apply_idb.py` refuses a target without
`idb = true`.

### Build system (as2's shape)

`pirates.sln` / `pirates.vcxproj` at the root, Debug / Release x Win32 / x64, the installed
toolset by default and `/p:PiratesMatching=true` for the original one. `build.py` wraps it.
Tested with MSBuild from VS Insiders 12217.175 on `src/scaffold.cpp` (the smoke test as a
WinMain).

- **cl 13.10 and link 7.10 cannot read the response files MSBuild writes** (UTF-16 with a
  BOM): cl reports `unrecognized source file type 'ÿþ/'`, link `cannot open input file`.
  as2 does not meet this (VS2015 reads them). `tools/toolchain/vc71shim.cs`, compiled by a
  project target with the .NET Framework's csc into `build/vc71shim/{cl,link}.exe` and put
  first on the build's PATH, rewrites each `@file` as ANSI and runs the next tool of the
  same name on PATH.
- Switches the targets add that the old tools ignore with a warning: cl D4002 for
  `/diagnostics:classic /sdl- /fp:precise /Zc:inline /permissive /external:W3 /analyze-
  /errorReport:queue`; link LNK4044 for `/ERRORREPORT /MANIFEST:NO /LTCGOUT /DYNAMICBASE
  /NXCOMPAT`. `/fp:precise` being ignored matters: the floating-point model in the matching
  build is cl 13.10's default, as it should be.
- `/SAFESEH` (the targets' default) fails the link: LNK2026 on six MASM objects of the
  Summer 2004 `d3dx9.lib`. Off in matching mode. Whether the game's image has a safe
  handler table has not been looked at.
- Result: `build/msbuild/Win32/ReleaseMatching/Pirates!.exe`, 1,175,552 bytes, Rich header
  `Utc1310_LTCG_CPP 3077` x 1 and `Linker710 3077`.
- **Modern build, compile only** (`/std:c++latest /permissive-`), errors all in Gamebryo
  1.1.2 headers. Before `/Zc:twoPhase-`: over 100 (dependent base members named without
  `this->`, `NiTPointerMap.inl`, `NiTStringMap.inl`). With it, Win32: 6 (`NiDX9Renderer.inl`
  154-161 return string literals as `char*`; `NiRTTI.h`'s `NiDeclareRootRTTI` expansion in
  `NiObject.h` and `NiShader.h` returns `false` from a function returning a pointer). x64:
  18, those plus inline `__asm` in `NiD3DUtils.h`. The headers are vendor files under
  `artifacts/` and were not edited. Not tried: `/Zc:strictStrings-`, the 1.2 source's
  headers.
- Later the same day the modern configuration took as2's flag set at the user's word
  (`/arch:AVX2` + `src/cpu_gate.cpp`, `/fp:fast`, exceptions off, `/Ob3`, unity). x64 then
  reports 14 errors, in the same four Gamebryo headers (`NiD3DUtils.h` 8,
  `NiDX9Renderer.inl` 4, `NiObject.h` 1, `NiShader.h` 1).
### The function map, retail05 -> gog (`tools/map/fnmap.py`)

Each function is reduced to its instruction bytes with every image address zeroed (absolute
operands inside the image, call / jump targets outside the function, jump tables as offsets)
and the two images are paired: unique identical signatures, then votes from the references
of paired functions (which also gives a data map), then alignment in address order between
paired neighbours. 0.4 min, pure Python with capstone.

- **10,762 function pairs; 10,621 have the identical signature.** In the game band (gog RVA
  below 0x134410): 2,980 pairs, **2,944 identical (1,219,773 bytes), 36 differing (18,556
  bytes)**. The 2007 compile is the 2005 source with a handful of functions changed
  (`_WinMain@16` among them); some of the 36 may instead be the patches in our 2005 exe.
  The list: `build/map/fnmap.tsv`, rows with sim < 1.
- 11,811 data addresses mapped by votes. `tools/map/maplib.py` also translates an address
  between two voted neighbours that moved by the same amount (within 0x1000).
- Checked against outside names for the gog build: PEMF's `GAME_API.md` (5 functions that
  also carry one of Adam's names: `GetMoraleLevel` / `GetCrewHappiness`, `WrapText` /
  `WordWrap`, `AddText0` / `struct1_setF`, `AddText1` / `struct1_appendF`, `TextFormat` /
  `struct1_vsformat`) and `src/core/game.h` (10: the same plus `ShowDialogDirect` /
  `UnkShowMsgOrAskPlayer`, `PlayWorldSound` / `UnkAudio1`, `SpawnShipFn` / `SpawnShip`,
  `SpawnShipRole4Fn` / `CreateVillainShip`, `SpawnShipRole3Fn` / `CreateTreasureFleetShip`,
  and `MainLoop` / `GetRawInput`, the one pair that does not obviously say the same thing).
- Function starts. Ghidra alone leaves 45 KB of gog's `.text` in no function. Functions are
  16-aligned and separated by int3, so an aligned address after int3 **in bytes no known
  function covers** is taken as a start in both images; 1,652 starts were added to gog
  (`build/map/newstarts.gog.tsv`, `tools/ghidra/mkfuncs.py`), 285 to retail05.
  **Mistake made on the way:** without the "no known function covers" condition the rule
  split real functions (an instruction can end in 0xCC before an aligned one), including the
  33 KB `Duel`; that version was applied to the gog project, which was then rebuilt from
  scratch. A pair whose sides differ in size by more than 1.2x now drops padding-derived
  starts inside the longer side's span.
- Carried over to gog (`tools/map/xlate_idb.py` -> `build/gog/idb`, then `apply_idb.py`):
  10,208 of IDA's 10,401 functions, 31,188 of 32,275 line comments, 586 of 612 hand data
  labels. Hand-named game-band functions: 259 of 265; the six lost are `DoNothing1`,
  `DoNothing2`, `std::logic_error::heap_DTOR`, `virtualStream_base_dtor` and two
  `reserve_message` library names.
- gog after all of it: 11,260 functions in Ghidra. **Game band: 2,894 functions,
  1,196,471 bytes**, 248 with a hand name; plus 101 library COMDATs (6,243 bytes). Largest
  32,911, tenth 11,707, median 135.

### Types in the gog Ghidra project

- **Library types from the original compiler** (`tools/types/mktypes.py`,
  `import_types.py`). cl 13.10 `/Zi` on a generated translation unit that includes the
  Windows, Direct3D / D3DX, DirectInput, Gamebryo (NiSystem, NiMain, NiAnimation,
  NiCollision, NiParticle, NiDX9Renderer, NiBinaryShaderLib, NiD3DXEffectShaderLib) and Miles
  headers and holds one pointer to each of the 519 classes / structs / unions found in the
  preprocessed text. The PDB (MSF 7.00, 4.4 MB) is loaded by Ghidra on `libtypes.exe`,
  imported into the same project, and its types copied over: 1,166 structs, 263 enums, 549
  typedefs, 8,679 function types. `NiNode` 236 bytes, `NiAVObject` 180, `NiObject` 12,
  `NiDX9Renderer` 1,888, `D3DXMATRIX` 64. 473 types are declared but empty (nothing in the
  translation unit completes them).
- `tools/ghidra/demangle.py`: 5,178 of 5,185 mangled vendor names demangled and applied as
  signatures, in their class namespaces.
- **IDA's types** (`tools/idb/export_types.py`, `tools/types/import_idb_types.py`): the 460
  local types exported as structure (member offsets and sizes), not parsed from `types.h`.
  286 are library or Windows names the PDB already supplies (kept); built into `/idb`: 77
  structs (1,047 members), 29 unions, 67 enums. 2,430 typed globals placed through the data
  map, among them `g_ships` (`ship[256]`, 1,116 bytes each) and `g_shipTypes`; 2,783 not
  placed are strings IDA typed as `char[]` without a length and import slots.
- **IDA's prototypes with their argument locations**: 3,642, of which 2,105 applied to
  game functions with explicit storage per parameter (189 `__usercall` and 53 `__userpurge`
  in the game band: registers such as `al`, `eax`, `esi`, `edi`, `ebx` carry arguments).
  1,468 on library functions skipped in favour of the vendor signatures, 62 unmapped.
- Effect: `SpawnShip` decompiles to `g_ships[i].crewCount = (short)g_shipTypes[t].maxCrew -
  ...`, `ResetPlayer` to `void ResetPlayer(char bResetMissions, eResetPlayer resetType)`
  calling `HandleMissionOutcome(i, MS_Canceled)`. `tools/ghidra/decomp.py` prints a function
  with its callers and callees.
- Not done: PEMF's `game.h` structs and 83 addresses are not entered; field comments on
  struct members are imported, enum-typed 16-bit fields stay `short` as in IDA.

### The per-function gate and the first pilot

- `tools/types/mkheader.py` writes IDA's game types as C++ (`build/idb/idb_types.h`: 228
  structs, unions and enums, packed, every member at its offset, a compile-time size check
  after each) and the 212 hand-named typed globals as externs (`idb_globals.h`). cl 13.10
  compiles them; every size check holds.
- `tools/gate/tucheck.py <file.cpp>`: cl 13.10 `/O2 /Gy /MD /GR-` **without `/GL`** (a `/GL`
  object has no code until the whole program links), then each function with a claim
  (`claims.tsv`: decorated symbol, gog rva) against the original: similarity of the masked
  instruction streams, and the differences in callees, constants and named globals.
- **Pilot: `GetCrewHappiness` (gog 0x4810), `tests/pilot/crew.cpp`.** Written from the
  decompiler output in one attempt; 43 instructions, **identical** to the original's. That
  one result covers the compiler build, `/O2`, the generated headers and the gate. It is a
  leaf with no calls and a plain `__cdecl`; it says nothing yet about functions whose
  callers pass arguments in registers, which the non-`/GL` compile cannot reproduce.

### Compiler flags, measured on the game band (2,826 functions of 8 bytes or more)

| evidence | game | Gamebryo (vendor `/O2`, for scale: 3,611 functions) |
|---|---|---|
| calls `__security_check_cookie` | 0 | 0 |
| starts `push ebp; mov ebp, esp` | 29 | 11 |
| uses SSE | 0 | 0 |
| uses x87 | 611 | 581 |
| calls `__ftol2` | 805 | 46 |
| inline `fistp` | 0 | 16 |

No `/GS`, frame pointers omitted, no `/arch`, no `/QIfist`. Nothing contradicts `/O2 /MD
/GR-`. Not separated: `/G6` from `/G7`, and whether exceptions were enabled.

### Translation units: what was tried

- The CRT's initialiser table (`_initterm` call at RVA 0x1F0ACC, table 0x317000..0x31774C):
  466 entries in increasing address order, all at the end of `.text` (0x2BBEE3..0x2BDD60,
  where cl 13.10 puts dynamic initialisers), not in the game band. 22 are matched Gamebryo
  code; many of the rest register an RTTI name string. 41 call into the game band.
- Data locality: of 2,847 `.data` / `.bss` addresses the game band refers to, 2,059 are
  used within a span of 60 functions. Rank correlation between a datum's address and the
  code position that uses it: 0.20. Data is not laid out in code order.
- Cuts where no local call or data span crosses: 455, giving 456 pieces; 376 are one
  function, 48 have ten or more, the largest 237. Not a partition into 161 files.

### Exceptions in the game band

- By byte pattern (`push -1; push handler; mov eax, fs:[0]`):
  9 frame setups below RVA 0x134410 against 80 in the library bands, among about 2,570
  functions. The pattern is one prologue shape only, so 9 is a lower bound.

### The time lock

`NiSystem.obj` in the evaluation `NiSystem.lib` has a static initialiser, `dummy = NiInitTimeLock()`; the function is in
`timelock.obj`, with `NiSystemTimelock.obj` (`ReadNDLDevLock`, which reads an `ndldevlock` environment variable,
`NormalizeExpireTime`, `DialogBoxExit`) behind it. The result is stored and never read. `src/platform/EvalTimelock.cpp`
defines `int NiInitTimeLock()` in the matching build; the linker then takes neither library object (the map file has
`?NiInitTimeLock@@YAHXZ` from `EvalTimelock.obj` and no `sucExpired` or `DialogBoxExit`). `Pirates!.exe` (the placeholder)
runs and exits 0.

### Gamebryo for the modern build: 1.2.2, ported

What is on hand: the 1.1.2 evaluation SDK (binary, x86 VC7.1) and the 1.2.2 build 6 source (dated 2006-06-19; the
archive.org uploader took it from a studio's repository, without the installer). Also fetched to measure against:
the 3.2.0.661 source-only archive (archive.org `gamebryo`, 64 MB, flattened into one directory).

- **1.2.2 is complete for the game's libraries.** The nine VC7.1 projects (NiSystem, NiMain, NiAnimation, NiCollision,
  NiParticle, NiDX9Renderer, NSBShaderLib, NiBinaryShaderLib, NiD3DXEffectShaderLib) list 1,263 files; none is missing.
- **It reads the game's data.** NIF / KF versions in `unpacked/`: 10.1.0.0 x 9,652, 10.0.1.0 x 200, 4.2.2.0 x 5,
  4.2.1.0 x 2; 1.2.2's minimum is 3.3.0.11 and it has `NiOldAnimationConverter`. The 1,180 `.kfm` are "KFM File
  Version 1.0", which `NiKFMTool` loads as an old version. 3.2's minimum NIF version is 10.1.0.114: it rejects them.
- **The engine API the game uses** (direct calls from the game band to matched library functions): 212 functions,
  1,444 sites; 129 are `Class::Method` of 40 `Ni` classes. Not in 1.2.2: `NiKFMTool::GetEventCodes`,
  `GetNumTransTextKeyPairs`, `GetTransDuration`, `GetTransTextKeyPair`, `GetTransType`, `StreamFile` (1.2.2 has
  `GetTransition` returning a `Transition`, and `LoadFile`), `NiControllerManager::SetGlobalTransform`,
  `NiTimeController::FindHighestPriority`, `NiShaderFactory::SetShaderProgramFileDirectory` (1.2.2:
  `AddProgramDirectory`). About 15 call sites. In 3.2, by the same search: up to 46 functions and about 275 sites,
  4 classes with no file (`NiScreenPolygon`, `NiBltSource`, `NiRendererExtraData`, `NiDX8Renderer`), 144 of 650
  1.1.2 headers gone against 7 in 1.2.2. The search is by identifier in the class's files, so it is an upper bound.
- **The port** (`tools/gamebryo/port.py`; the patch `third_party/gamebryo-1.2.2/port.patch`, 15 files):
  - inline x87 assembly, kept for x86 and given a C++ path otherwise: `FastFloatToInt` (`_mm_cvtss_si32`, which
    rounds to nearest as `fistp` does), `NiSinCos`, the two Pentium transform routines and the CPUID code in
    `NiProcessor.cpp` (x64 reports `NI_PENTIUM_III` and keeps the C++ transforms), one weighted add in
    `NiSkinInstance_Win32.cpp`;
  - pointer arithmetic done in `unsigned int` (`NiSkinInstance_Win32.cpp`, `NiPoint3_Win32.cpp`, `NiObjectGroup.inl`,
    `NiAnimationKey.inl`), pointer hashing (`NiTMapBase.inl`, `NiTextureAccumulator.inl`), and two pointers passed
    through an `unsigned int[4]` (`NiAVObject.cpp` -> `NiCollisionData::Initialize`);
  - six pointers to member functions without `&Class::` (`NiD3DDefaultShader.cpp`), a use of a macro that no longer
    exists (`NiDX9LightManager.cpp`), `return false` from `DynamicCast` (`NiRTTI.h`), string literals returned as
    `char*` (`NiDX9Renderer.inl`).
  - `check` compiles everything with C4311 / C4312 / C4302 as errors: 0 sites, x64. **That finds explicit casts
    only.** A pointer stored through a 32-bit field without a cast is not found by it.
- **A measuring mistake on the way:** the first probe ran with `/W0`, which silences the truncation warnings even with
  `/we`, and passed relative paths that cl could not open; it reported 0 errors twice when nothing had been checked.
  The check now fails when cl fails without a parsed error.
- Compiled against d3dx9_43's headers (NuGet `Microsoft.DXSDK.D3DX` 9.29.952.8, sha1 `b4a86540...`), since that is
  the D3DX the modern build links; the Summer 2004 static D3DX has no x64 build.
- Game code in the modern build is `/permissive`: under `/permissive-` the engine's container templates fail on
  unqualified members, static members and types of dependent bases (20 errors at first, more behind them in the
  allocators); `/Zc:twoPhase-` does not cover it. `/Zc:strictStrings /Zc:rvalueCast /Zc:ternary` are put back.
- Result: `pirates64.exe` and `pirates32.exe` link against the nine libraries, d3dx9 and Miles 9.3 and run the
  placeholder (NiInit, a node, `Update`, a D3DX call, NiShutdown), exit 0. Nothing has drawn or loaded a file.

### Second pilot: `GetShipName` (gog 0x13080), `tests/pilot/shipname.cpp`

IDA: `void __usercall(signed int shipIndex@<eax>)`; it calls `string_set`, itself `__usercall` (`eax`, `ebx`), three
times. Written with two small static helpers and ordinary signatures. cl 13.10 `/O2` without `/GL` gives 95 instructions
against the original's 91, similarity 0.699: the same three inlined copies of the tail, the same registers for the
arithmetic, and every difference is at the calls (`push` / `add esp, 8` against `mov eax` / `mov ebx`) or the store
order after them. Verdict `match`.

Changes to the gate that this forced:
- constants on instructions that adjust `esp` are not compared (the clean-up after a `__cdecl` call is the convention);
- file-static helpers are not listed as unclaimed;
- globals are compared with their fixed offset (`g_ships+2e`), ours from the relocation's addend and the original's from
  the address inside the named data item. Writing `targetShip` where the original writes `nameIndex` then shows as
  `-g_ships+2e +g_ships+8` and the verdict is `open`. Before this the wrong field passed as `match`.
- `tools/types/mkheader.py` no longer emits IDA's stand-ins for Windows macro groups (`MACRO_NULL { NULL }`,
  `GENERIC_READ`): `NULL = 0` inside an enum does not survive `<stdlib.h>`. 187 types now.

What `match` does not prove: the order of operations between calls, and anything the constants, callees and field
offsets do not distinguish (a comparison the wrong way round, say). Similarity is the only signal for those.

### Bink and Miles in the modern build

**Bink.** The game imports ten functions from `binkw32.dll`: `BinkOpen`, `BinkClose`, `BinkDoFrame`, `BinkNextFrame`,
`BinkWait`, `BinkCopyToBuffer`, `BinkGetError`, `BinkSetVolume`, `BinkSetSoundSystem`, `BinkOpenDirectSound`. All ten
are in the med2 project's newer Bink header with the same shapes, so nothing changes at the call sites. Copied to
`artifacts/extracted/bink-med2` from `D:\vault\med2_upgrade_n\external\bink` (header, `binkw64.lib`, `binkw32.lib`),
`binkw64.dll` from its `bin\tools`, `binkw32.dll` from `D:\vault\Med2_upgrade\bin` (not checked that this DLL is the
build the x86 import library was made for). `pirates64.exe` / `pirates32.exe` link it and start. No movie has played.

**Miles.** The game imports 71 functions from `mss32.dll` (6.6a). 39 exist under the same name in 9.3's `mss.h`; 32
do not (signatures of the 39 not yet compared one by one):
- the whole 3D-provider API, 28 functions: `AIL_enumerate_3D_providers`, `AIL_open_3D_provider` / `close`,
  `AIL_open_3D_listener` / `close`, `AIL_allocate_3D_sample_handle` / `release`, `AIL_set_3D_sample_file`,
  `AIL_start_3D_sample` / `stop` / `resume` / `end`, `AIL_3D_sample_status` / `volume` / `playback_rate` / `offset` /
  `loop_count` and their setters, `AIL_set_3D_position` / `orientation` / `velocity_vector`,
  `AIL_set_3D_sample_distances` / `cone`, `AIL_register_3D_EOS_callback`. In 9.3 a 3D sound is an ordinary `HSAMPLE`
  (`AIL_set_sample_3D_position`, `_distances`, `_cone`, `_orientation`, `_velocity_vector`) and the listener belongs
  to the driver (`AIL_set_listener_3D_position(HDIGDRIVER, ...)`); the three `AIL_set_3D_*_factor` calls take the
  driver where 6.6 took the provider.
- stream volume and rate: `AIL_stream_volume_pan`, `AIL_set_stream_volume_pan`, `AIL_stream_playback_rate`,
  `AIL_set_stream_playback_rate`. In 9.3: `AIL_stream_sample_handle(stream)` and the sample calls.
- `AIL_get_DirectSound_info` (the game hands Miles' DirectSound object to Bink through it): gone. 9.3 has
  `AIL_platform_property`; the Bink header has `BinkOpenMiles` and `BinkOpenXAudio2`.
Decided (user, 2026-11-12): this is done with `#ifdef PIRATES_MODERN` at the call sites when the audio code is
transcribed, not with an adapter layer.

**The reference for the Miles work is med2's port**, `D:\vault\med2_upgrade_n\src\game\sound2_impl.inl` (same
`mss64.dll`, 9.3b), not the header diff above. What it shows that the header does not:
- one `HSAMPLE` pool for 2D and 3D: raise it before opening the driver (`AIL_set_preference(DIG_MIXER_CHANNELS, 96)`),
  the old 3D provider had its own pool; streams take handles from it too;
- **after `AIL_open_digital_driver`, call `AIL_set_speaker_configuration(dig, NULL, 0, 1.0f)`**: 9.3 leaves
  `falloff_power` at 0 and divides by its square root, so every 3D sound is silent (line 1056);
- a sample becomes 3D by being given a position (`AIL_set_sample_3D_position`); `AIL_set_sample_3D_distances(S, max,
  min, 1)` takes max first; the listener calls take the `HDIGDRIVER`; rolloff and doppler factors take the driver;
- streams: `AIL_stream_sample_handle(stream)` then sample calls;
- Bink: `BinkSoundUseMiles(dig)` in place of handing over a DirectSound object (`binkvideosprite.cpp:60`);
- gone with no replacement: `AIL_set_3D_provider_preference`, `AIL_set_filter_preference`,
  `AIL_set_digital_master_room_type` (room type is per driver and bus: `AIL_set_room_type`);
- 9.3 keeps advancing a sample at volume 0, so no minimum-volume floor is needed.

## 2026-11-12 (night): the game's engine is not exactly the SDK's 1.1.2

Found by the u015 worker (a virtual `AttachChild` call at vtable +0x70 where the SDK headers give +0x6c) and
checked against the image:

- `NiNode`'s vtable in the image (RVA 0x2C0BD8) has 33 slots. Slot 27 (+0x6c), between `UpdateWorldBound` and
  `AttachChild`, is the function at RVA 0xDB0A0, **which is in the game band**, not in any SDK library. The same
  function sits in 23 vtables (the node family). The SDK's `NiNode.h` has no virtual there. So the engine the game
  was linked with had at least one virtual added to the node classes, implemented in the game's own code.
- Fuzzy library match (`build/tmp/vtshift.py`): of 10,854 code sections of 24+ bytes in the nine libraries, 6,378 are
  in the image byte for byte, **95 only with bytes that are exactly 4 higher** (0x68 -> 0x6c, 0x6c -> 0x70, but also
  0x4c -> 0x50, 0x50 -> 0x54 and small values), 4,381 not found or different otherwise (unused code is in that
  number too, so it bounds nothing). The 4-byte shifts are not all at one offset, so "one added virtual at slot 27"
  does not explain all of them. Not resolved: whether it is several added virtuals, an added data member, or both.
- This is where part of the 2,148 unmatched functions inside the library bands comes from (LEDGER work queue).

What it means, as far as established:
- Firaxis built Gamebryo from source with their own changes. The evaluation SDK's libraries are close to that
  engine, not the same.
- Source transcribed against the stock 1.1.2 headers is self-consistent with the stock libraries, but a virtual
  call on a node past that slot compiles to an offset 4 lower than the original's. The gate does not flag it (a
  small constant).
- The function at 0xDB0A0 has to exist as a virtual of the node classes. The modern build can have it (the engine
  is built from our patched 1.2.2 source). The matching build links prebuilt libraries and cannot, so as it stands
  the matching build can serve as the per-function oracle but cannot become the complete, running game.
- To do: read 0xDB0A0 and its callers; list every engine class whose vtable in the image has more slots than the
  SDK's; decide what the matching build is for in the light of that.

## 2026-11-13: PIRATES_BUGFIX in OpenInputLog (u076)

`OpenInputLog` (acb00) copies the command line from the `/Si` or `/So` option onwards into a 256-byte stack buffer
with an inlined `strcpy` (the copy loop at acb20..acb28, no bound). A long command line after the option overruns the
stack. The fix bounds the copy to the buffer; the token after the option is all the function uses.

## 2026-11-13: PIRATES_BUGFIX in the ShipWake constructor (u100)

The constructor (e0d80) never stores `m_lastTime` (+0x35c): it writes +0x4, +0x358, +0x350, +0x360, +0x368 and the
points, nothing else, and the object comes from `operator new` (5a9b9, 0x36c bytes). `ShipWake::Update` (e1510)
returns at once while `time < m_lastTime`, before it stores the time, and the first call after construction passes
time 0 (5a9ff). A wake whose memory held a positive float there stays empty until the game time passes it. The fix
starts `m_lastTime` at 0.

## 2026-11-13: quest/VillainQuests (u032), bugs fixed under PIRATES_BUGFIX

- `GetClosestVillainQuestInfo` (495a0), quest with a mission but no ship: the mission city's position is taken
  from `g_cityStats` (lo units, +0 / +4) and divided by 1000 twice (`49709..4973c`, two 0x10624dd3 multiplies
  each), as the hi positions of the ship branches are. That is 0 for every city, so the distance is measured from
  the map corner. The fix uses the lo position as it is.
- `ShowVillainQuestSummary` (4a710): `mapCity` starts at -1 and is set only when the base city or the last
  location is known; `4b2c9..4b2f2` reads `g_cityStats[mapCity]` without a test, so with neither known the blinking
  X, its click region and its hover text use `g_cityStats[-1]` / `g_cityNames[-1]`. The fix skips the X and its
  region when `mapCity` is -1.

## 2026-11-13: PIRATES_BUGFIX in LoadKeyMaps (u017)

`LoadKeyMaps` (2dd40), first run (no KeyMap.ini in the user directory): the default map is read with
`ReadAssetFile("KeyMap" + language suffix + ".ini", 0)` (2dec0), which returns NULL when the language has no such
file; the write at 2dee4 reads the length word through that pointer without a test, while the `delete[]` after it
(2defd) does test it. The fix opens the user's file only when the read succeeded.

## 2026-11-13: land/LandBattleSetup (u019), bugs fixed under PIRATES_BUGFIX

- `GetDirectionOfOffset` (31910) loops while the index is below 9 (`31925 CMP EAX,9; JL`) over `g_dirToXOffset` /
  `g_dirToYOffset`, eight entries each (the image places `g_dir16ToXOffset` at 325310 and `g_dir16ToYOffset` at
  325370 right after them). The ninth pass compares against the first 16-direction offsets. The fix stops at 8.
- `PlaceLandTroops` (31ed0) tests a candidate cell's terrain (`32084 CMP byte ptr [ECX],2`, ECX
  `&g_landTerrain[x][y]`) before its range test (`320d7..320f1`); the row is the start row plus or minus (n + 2) / 4
  for n up to 1000, so the read can land up to about 250 bytes either side of the 256-byte grid. The result is then
  thrown away by the range test, so the original behaves; the fix tests the range first.

## 2026-11-13: quest/Missions (u033), bug fixed under PIRATES_BUGFIX

- `HandleMissionOutcome` (4d2e0), Mendoza beaten at sea: "The governor's daughter is held hostage in the
  forecastle. " is set (`4e2b9 CALL struct1_setF`) and then replaced by the daughter's "'Oh dear @RANK @PCNAME, ..."
  with a second `struct1_setF` (`4e2f6`), so the first sentence never shows. The tavern's copy of the same scene
  (town/Tavern.cpp, "held hostage in a back room") appends the daughter's words. The fix appends.
- Left alone: `DescribeNearbyDeliveryMission` (4c700), invasion news (`4cd84`), passes the delivery mission's
  `ship` (a ship index; MonthlyUpdate gives invasions a ship) as the `@NATIONALITY` argument. Plainly not a nation,
  but whether the ship can be -1 there (and so what the right nation is) needs SpawnDeliveryMission (u034).

## 2026-11-13: ui/MapScreen (u029, u030), bugs fixed under PIRATES_BUGFIX

- `ShowShipRouteOnMap` (44e10): the route length and the map centre read `g_cityStats[startingCity]` and
  `[destinationCity]` unconditionally (`44e8b` / `44ec4`), while the route finding beside them tests each for -1, so
  a ship with no start or destination reads `g_cityStats[-1]`. The fix measures and centres on the ship's position
  for a missing end. Same function: `strcpy` of g_strBuffer (4096) into a 2048-byte local; the fix bounds it.
- `DrawShipRouteOverlay` (44b70): reads `g_ships[shipIndex]` for the position before its own `shipIndex != -1`
  test; the fix returns after the dashes when there is no ship.
- `DrawCityPrices` (456c0): `strcpy` of g_strBuffer (4096) into a 1024-byte local (`sub esp, 0x408`); the fix sizes
  the local as g_strBuffer.
- Left alone: `DrawMapImage` (458d0) seeks to row `height - top` of the bottom-up bitmap, so the first row it copies
  is the image row above `top` (past the pixel data when top is 0); a one-pixel shift that ShowMap's origin may
  compensate. `ShowMap` keeps zoom 1 as 1, and `DrawMapImage` / `LoadMapBitmapHeader` index their bitmap table by
  zoom / 2 - 1, so a zoom of 1 would read entry -1 (the texture pointer); no caller is known to pass 1.

## 2026-11-13: sailing/MoveShip (u047, fixed by u046), bugs fixed under PIRATES_BUGFIX

- `MoveShip` (67f90), a top pirate sailing off the map: `rand() % 44` is rolled until it equals
  `GetClosestCity(flagship cell, -1, 9999, invisible | ignored | without port)`. With the all-nations mask that
  search covers cities 0..43 and returns -1 when none qualifies, and the loop then never ends (any value of 44 or
  more would hang it too). The fix keeps the original's rolls and result whenever there is a qualifying port below
  44, takes the port itself above that, and one roll of any major city when there is none.
- `MoveShip`, a small trader fleeing the flagship: the local `heading` is overwritten with the compass direction
  (0-7, GetDirectionFromVector) and then passed as ChooseSailingDirection's first argument, which converts a heading
  with `((h >> 28) + 1) >> 1 & 7` (750c0), so every flight reads as north and the "keep going this way" shortcut only
  ever applies to a ship fleeing north. The fix passes `direction << 29`.
- Left alone: the nearest-city scans over cities 0..43 that add the destination only when it is `> 44` (and the
  raider's settlement capture's `> 44`): the same `> MAJOR_CITY_COUNT` appears in ShipSpawn and CityEconomy, so it
  may be a convention about city 44 rather than a slip.
- Left alone (u046, `DrawMapCellFeatures` 65db0): the scenery placed on land cells by position (features 19..27 on
  cells whose g_featureMap is 0) is drawn for the geyser, dead trees and palm trees from fixed models, but for the
  temple, cabins, arch rock, stone head and totem pole with `g_landmarkModels[g_featureMap[cell]]`, which is model 0
  on those cells (`668dc`, `66e85`). Whether model 0 draws anything, and so whether only trees and geysers were meant
  to appear, is not known.

## 2026-11-13: render/Water (u101) and render/Wake fixes, bugs under PIRATES_BUGFIX; the added scene-object slot

- `WakeFunction::Sample` (e0a80): reads pixel `(int)(floor(x) + 1)` of row 0 with `x = (width - 1) * t`; at t = 1
  that is pixel `width`, one past the row (the next row, or past the image when it has one row). Its weight is
  `fmod(x, 1) = 0` there, so only the read is wrong. The fix clamps the index to `width - 1`.
- `ShipWake::Update` (e1510), the fold pass: both ends of the tested segment are loaded from the same vertex
  (`e2245`/`e2248` read `[EDI - 4]` and `[EDI]`, `vertices[first - 2]`, into both points). A zero-length segment
  never intersects, so the pass never moves a vertex in the original. The response to a hit moves either
  `vertices[first - 2]` or `vertices[first - 1]`, the section's two vertices, so the segment is the section from
  one to the other: the fix makes the end `vertices[first - 1]`. Visual: wakes in tight turns stop folding over.
- `Water::RenderReflection` (e3490): the saved "f4Depths" copy is allocated with `operator new[]` (133c9d) and freed
  with scalar `operator delete` (1f08d6, not 1f08dc). Harmless for a char buffer with this CRT; the fix uses
  `delete[]`.
- Left alone: `Water::SetRotation` (e45e0) puts the identity back on `m_spSimpleWater` (+0x14) at detail 0, but
  `Water::Update` turns `m_spRoot` (+8) at every detail, so the tiles stay tilted after a rotation is cleared at
  detail 0. Only the duel calls it; whether it ever clears at detail 0 is not known.
- The slot Firaxis added to the scene-object vtables is before +0x4c, not at +0x6c. e3330 calls +0x4c on a child
  with `(0.0f, false)` (two pushes): that is `UpdateDownwardPass(float, bool)`, SDK +0x48. e3e70 calls +0x64 on an
  NiGeometry with the renderer: `PurgeRendererData(NiRenderer*)`, SDK +0x60. `GetObjectByName` is at +0x40 in both.
  So the added slot is +0x44 or +0x48 (NiGeometry's +0x48 and +0x4c are both 1340b0), and db0a0 at +0x6c in NiNode
  and NiGeometry alike is most likely `NiAVObject::UpdateWorldData` (SDK +0x68, overridden by neither). AttachChild
  / DetachChild at +0x70 / +0x74 and Click at +0x70 (SDK +0x6c) agree with either reading.

## 2026-11-13: quest/DeliveryMissions (u034): g_deliveryMissions is never filled; oddities left alone

- No code in either compile adds a delivery mission. A scan of the whole image for the addresses of
  `g_deliveryMissions` (gog 85a8b0..85a96f; retail05 85c8b0.., the same 21 references) finds: ResetPlayer's memset
  to -1 (1049), the save / load (17c8), the tavern's read of `.ship` (73ea), EndShipGroupMission clearing an entry
  whose ship ended (14c83), DescribeNearbyDeliveryMission (4c716..4ce03) and OnNewMonth's resolution of entries
  without a ship (60a9a). `type` is only ever written -1 and `targetCity` never, so after a new game every entry has
  type -1 and everything that reads the table is dead code in practice (a save from elsewhere aside). Script:
  build/scratch/u034_rawscan.py. The writer was probably cut; SpawnDeliveryMission (4eb10) only fills `g_missions`.
- So the @NATIONALITY argument of DescribeNearbyDeliveryMission's invasion news (4cd84, `delivery.ship`) cannot be
  settled from the code: every other reader takes `ship` as a ship index (the function's own tail sets
  SF_UnkMissionDescribed on `g_ships[ship]`, EndShipGroupMission and OnNewMonth compare it with ship indices, and
  the -1 "no ship yet" test), which makes the argument wrong, but for an invasion nothing launches a ship, so `ship`
  may be -1 there and the right nation (the invader's) is not stored anywhere in the entry. Unreachable, and the fix
  would be invented: left alone.
- SpawnDeliveryMission's random upgrades (the delivery ship and the hunters) are `upgrades += 1 << rand() % 8`, not
  `|=` as in ShipSpawn: a bit drawn twice carries into the next one (bit 7 twice gives 0x100, no upgrade). Left
  alone: still a random set, and it could be deliberate.
- GetDirectionFromVector (db150) takes x in ESI and y in EAX (dir 2 is +x: g_dirToXOffset[2] = 1; dir 0 is +y);
  render/Sky.h's `(xPosLo, yPosLo)` order is right. sneak/SneakSupport.cpp calls it as `(dy, dx)`; not checked
  whether the sneak scene's axes are swapped against the map's.

## 2026-11-13: platform/WinMain (u094): start-up order, one bug under PIRATES_BUGFIX, oddities left alone

- **Fixed (PIRATES_BUGFIX)**: WinMain restores the Num Lock state it read at start (SetNumLock, b0560) on every way
  out (window not made: -1; InitEngine failed: 100; after the message loop) except the one at d4354: quitting during
  the logo movies (g_bQuitting after 2c000) runs ShutdownEngine and returns 0 without it.
- Left alone: LoadConfigFile, when Config.ini has no "DisableShaders", stores `!AreShadersSupported()` into 4cad10
  (the database's g_bDisableShaders2, what GetSupportedShaderVersions consults), not into g_bDisableShaders; InitEngine
  then overwrites 4cad10 with g_bDisableShaders, so the detection is lost and shaders stay on. It looks like the
  wrong variable, but AreShadersSupported runs before the renderer exists here and "fixing" it could switch shaders
  off on first runs (and WriteConfigFile would persist that): not changed.
- Left alone: FormatFileTime (d3d70) clears its static buffer even when given a buffer, and appends to whatever the
  given buffer holds (g_buildVersion is zero at start, so harmless). SetResolution and CreateGameWindow place the
  window at (width / 8, height / 8). ShutdownEngine deletes WorldLabelManager and g_pShadowManager without clearing
  them. PlayBikMovie's second argument (1.0 at every call) is not read.
- SetNumLock (b0560, u078's, not written): on Windows 9x it ORs bit 0 into VK_NUMLOCK's keyboard state for on but ANDs
  with 1 for off (keeps the toggle bit instead of clearing it): looks like a missing `~`. For whoever writes u078.
- The interface camera (InitEngine, SetResolution): GameCamera with frustum left/right = -/+0.5 and top/bottom = +/-
  (height / width) * 0.5 (non-orthographic, near 0.9 D, far 1.5 D, D = 640 at 326384), placed at (0, -D, 0) looking
  along +y. The 640-unit interface plane is therefore always fully wide and shows 640 * height / width units of its
  480 height: all of it at 4:3, 360 at 16:9 (the top and bottom 60 cut off).

## 2026-11-13: duel/Duel (u011), the initialisation: one bug under PIRATES_BUGFIX

- **Fixed (PIRATES_BUGFIX)**: Duel loads seven boarding crewmen through FUN_00481560, which writes three texture
  variants per model into three [3][3] int arrays (ESP + 0x238, 0x214, 0x2d8: row = crewman pair, column = player's,
  enemy's, extra). The seventh call (1cc2e, the extra crewman stored at ESP + 0xb8) passes 0x240 and 0x21c (row 0,
  column 2) for the first two but 0x2e4 (row 1, column 0) for the third. The texture loop at 1d410 reads the extra's
  "crew_6b" flag from 0x2e0 (row 0, column 2), which nothing writes, and crew[1]'s from 0x2e4, which the extra
  overwrote: crew[1] gets the extra's crew_6b variant and the extra never gets one. The fix passes row 0, column 2.

## 2026-11-13: land/LandBattleScene (u020), bugs fixed under PIRATES_BUGFIX, oddities left alone

- `SetUpLandBattle` (33cf0), the defenders' loop: after each AddLandUnit(1, ...) it tests
  `g_landUnits[1][placed].type == 2` through a pointer stepped by 0x14c per unit placed (`3500b CMP word ptr [ESI],2`,
  ESI from 86fea8, `35037 ADD EAX,0x14c`) with no bound. The loop runs while garrison * 20 - men placed is at least
  five figures' worth; with men per figure at its cap of 20, six-figure units (a small crew) and a garrison level
  above 100 that is more than 16 units, so the 17th read is g_landTreeModels (471368) and, when the low half of a
  pointer there is 2, the store writes 8 into it. AddLandUnit itself adds nothing past 16. The fix tests the index.
- Same loop, the walk left over blocked cells (`34f00..34f79`): terrain, then FindLandUnitAt, then `x >= 0`, then x--
  and the terrain of the new column, so a row blocked from column 10 to 0 reads `g_landTerrain[-1][y]` (a byte of
  g_landCellHeight). The fix tests the column first. The FindLandUnitAt test in the same condition is a truth test
  of its result, so only "the captain stands there" (0) stops the walk; -1 (nobody) does not. Left as it is: it
  cannot matter, the party stands in columns 1..5 and only x > 8 is used.
- Left alone: OrderLandUnit (32a60) moves `unit.x` / `unit.y` into a blocked cell before it finds it blocked and
  only clears destX, so until the next move the unit's height for the melee "high ground" edge (u022) is the rock
  cell's; and it shows a player's unit to the defenders once `gridX >= g_landTownY - 4` (`32fa8 MOV ESI,[0x72552c]`),
  a column compared with the town's row (8, so column 4); could be meant.
- Left alone: the defenders' last two units become natives (archers or scouts) two times in three in every battle,
  not only at the native village; the first unit becomes officers (scouts at the village) on difficulty above 0.
- GetLandTerrainAtCell's `% 16` of a negative cell (u019's note): no caller in u020 passes one (OrderLandUnit tests
  the cell's range first), so nothing to fix here.

## 2026-11-13: sneak/SneakAroundTown (u063); sneak map reads and one write past the map, under PIRATES_BUGFIX

- The map's row y = 0 is never carved into the outside (only y = 47, x = 0 and x = 47 are), and the street
  generator can turn cells of column 0 / 47 and row 47 into street. So the player starts on row 0, the flood
  (FloodSneakMap, 89940) stands on edge cells and reads `g_sneakMap[x][-1]` / `[-1][y]` / `[48][y]`; the player can
  walk off the map (the exit scan, 89e70, deliberately takes row -1 as outside) and its move test, slide test, climb
  test and hiding test then read the map and g_sneakPatrolCost at cells off the map, further out the further it
  walks; the guards' ahead test and random turn read the cell before their own bounds tests; the guard's line of
  sight reads up to 4 cells out. Reads only: in the original they land in the neighbouring arrays and globals, and
  every result either is rejected by a later bounds test or makes an off-map cell passable. Fix: `SneakMapAt` /
  `SneakPatrolCostAt` (SneakSupport.cpp) return outside / 0 off the map; the original's reads are in the `#else`.
  Same behaviour, no reads out of the arrays.
- A real write: knocking a guard out (89e70, the loop after `g_sneakHints |= 4`) writes `n + 100` into
  g_sneakPatrolCost for up to 4 cells each way until a building. The map's edge columns are never buildings, so a
  guard knocked out within 4 cells of x = 0 writes `g_sneakPatrolCost[-1..-3][y]`: 4c2cd8 + 4y and below, which is
  g_sneakGuardModels[27..31], g_sneakPlayerModel, the exit and camera globals and the town model pointers. A pointer
  overwritten with 101..104 crashes when drawn or deleted. Fix: the loop stops at the edge.
- Not fixed: the arresting guard's `heading` (an eDirection for guards) takes a full heading (u061's note). Nothing
  indexes the direction tables with it after that: the guard update returns early while arresting, the game ends
  within 100 updates, and the draw (8f160) reads only the player's heading and the guards' guardHeading.
- Left alone in SneakAroundTown (8c160): the test town (cityIndex -1) is changed to 0 at the start, so the "dragged
  off to prison" picture, shown only for cityIndex -1, is never shown (`8eb91` reads the argument after `8c1a2`
  stored 0 there). IntesityMod, RedGreenMod and Ambient are read from sneak.ini into uninitialised locals; a missing
  key passes garbage to SneakShadows::SetLightLevels. The townsperson models released when g_unkSneak1 is set are
  never loaded anywhere in u061-u064, and every caller passes 0.
- SneakAroundTown's `bEscapingPrison` picks jail.nif, pc_sneak_rags.kfm and the jail's torch; the decompiler
  attributed these to the third argument. The idle-animation lengths are GetAnimationDuration * 1000 inlined
  (not bc160).

## 2026-11-13: terrain/Terrain and the LandscapeManager texture switches (u104): two bugs under PIRATES_BUGFIX

- `LandscapeManager::LoadLandscapeGlobals` (e80c0): FadingEnabled and NumCausticImages are read into the same
  local (`[ESP+0x10]`, 0e8149 and 0e816d), and `m_bFadingEnabled` (+0x7a) is set from it after both
  (0e819c..0e81b3). With CausticImages present, fading follows NumCausticImages. The shipped Landscape.ini
  (Pak1) has `FadingEnabled = 0` and `NumCausticImages = 32`, so **the shipped game runs with fading on** (the
  manager's own UnkFading*RenderMode objects). The fix reads NumCausticImages into its own local; with it the
  modern build draws terrains without fading, which is what the ini asks for but not what players have seen.
  Whether to keep the fix on is for the lead / user.
- `Terrain::DetachModels` (ea360, vtable slot 7, also run by the destructor): the surf model is detached through
  the tree model's parent (0ea379: `[EBP+0xe8]` then `+0x24`), not its own; the other three models use their own.
  The surf hangs under the terrain node and the tree model under g_pUnkLitNode, so the call detaches nothing, and
  with a surf model but no tree model it dereferences NULL. The fix asks the surf model's parent.
- Left alone: `Terrain::~Terrain` (e9170) passes the three canopy map buffers themselves (`[EDI+0xcc]`,
  `[EDI+0xc8]`, `[EDI+0xd0]`) to BackgroundLoader::CopyBuffer for indices 5, 6, 7, where OnContextLoaded passes
  their addresses (in index order 0xc8, 0xcc, 0xd0); CopyBuffer then writes a fresh copy's pointer into the first
  four bytes of each old buffer (and that copy leaks) before DetachModels destroys the buffers. Intent not clear.
- Left alone: `Terrain::AttachModels` (ea0a0) formats "Error loading caustics file: %s" and returns without
  showing it (the surf and tree messages are shown); and the LM_SHADER NiIntegersExtraData is made from four
  uninitialised ints.
- Left alone: CellWidth / CellHeight swapped in LoadLandscape (u103's note): every [Terrain%d] in the shipped ini
  has both 64, and nothing in u104 tells which is meant.
- Engine slots met in u104: NiAVObject +0x48 (`UpdateDownwardPass(0.0f, false)`, AttachModels), +0x60
  (`Display(camera)`, SDK +0x5c, DrawCanopy), NiNode +0x70 / +0x74 (`AttachChild` / `DetachChild`). No call at
  +0x4c, and no class of u104 is a scene object.

## 2026-11-13: town/Governor (u005's c730 + u006): SpeakToLeader is one 14 KB function; one bug under PIRATES_BUGFIX

- `SpeakToLeader` (c730..fde5) is one function. Ghidra ended it at d3f5 and made 13 "functions" of the rest
  (d400 .. fdda, unaligned starts, reached only by jumps; fdda is the epilogue `pop edi .. add esp, 0xb0; ret`);
  fde8 is the jump table of the war list. The gate compares the claim with Ghidra's c730 only (915 of ~3300
  instructions), so its verdict and similarity for it mean nothing until the function's bounds are fixed in the
  Ghidra project (redefine c730 to end at fde5).
- Fixed: the brig sent to blockade the nearest enemy city (difficulty >= 2): `SpawnShip` returns -1 with no ship
  slot free, and da9f..dae4 write destinationCity, flags, career, maneuverability and startingCity of
  `g_ships[-1]` (and call GetCityNearShip(-1)) before `dae1 cmp ebp, -1`. The fix tests first.
- One stack slot (frame +0x14) holds the count of pleasing deeds the governor praised and later the daughter's
  gift's result (`e77d` / `f19e`); `f929` tests it to offer the nation's ultimatum / peace errand only when it is 0.
  So a player praised this visit gets no errand, whether or not the daughter came. Either one variable in the
  source or an uninitialised one sharing the slot; reproduced as one variable (`rewarded`).
- Left alone (could be deliberate): a letter of marque the player cannot pay for is set and never shown (`d503`
  skips the box); a promotion's box is skipped when the player's gold is negative (`d711`); rank 0 with favor >= 3
  is raised to 1 silently and then promoted to 2 in the same visit (`d3bf`, then the promotion branch); the estate
  box does not stop the dialog sounds; `DescribeNearbyDeliveryMission`'s text (`f768`) is overwritten unread, as in
  the mayor's (its side effect, sending out the ship, is what remains).
- Checked and not bugs: town/TownLeaders' daughter item count clamp (scoreLevel > 9 -> 9, 10 items from 8 kinds)
  is unreachable: ReceiveGiftFromDaughter's only caller is SpeakToLeader, which clamps the level to 0..5 (`e764`,
  `f186`). The pirate captain's unshown "My men have gambled away..." with no colony in reach is the same pattern
  as the mayor's, abbot's and chief's offers: every leader says nothing when he has nothing to offer.

## 2026-11-13: dance/Dance (u009) and dance/DanceSupport; two bugs under PIRATES_BUGFIX

- `Dance` (15860) is one 13.4 KB function, written whole. The gate's only differences are inlining (GetRoot's
  background-load wait, SceneModel's inline constructor, SetUnk8000, RemoveTimedEffectsOfModel = ab180's walk,
  GetAnimationKeyTimeMs = bc160, SetBackgroundColor, TurnOnWorldLights, AudioManager::Pause / Resume, the
  GetElapsedTimeMs static, GetCrewModelNation, rand1) and one call the other way round (the original calls
  PopWorldLights out of line at 81180; ours inlines BattleSetup.h's inline).
- Fixed: `PlayDanceCamera` (18dd0): when `new SceneModel` for the camera fails, the original pops a camera it never
  pushed (`PopCamera`, then again at the end) and reads the null model in the loop (`GetAnimationDuration`). Fix:
  return false (as if skipped). Out-of-memory only.
- Fixed: `Dance` creates the governor (82200) and the butler (826a0) as new 0xc0 SceneModels and never deletes them,
  while it deletes every other model it made (19 deletes at 18b2c..18c1d, none for [esp+0x100] / [esp+0xe0]); two
  models leak per dance. Fix: delete them with the others.
- Left alone (reachable only from the developer practice, bNotTrainer 0, which no caller passes): the practice writes
  the ballroom choice into `g_cityStats[choice].nation`; cancelling its first menu returns without restoring the
  background colour. Also left: `beatLength` is read uninitialised if the music has fewer than two cues; the unused
  `AssetStream` local and the discarded `rand()` / `rand() % 6`; the never-drawn HeartBright / smallheart models and
  the dead `heartPulseCounter`.
- `GetElapsedTimeMs` (input/Input.cpp, a function static) and land/LandBattle.h's `GetElapsedMs` (g_lastSystemTicksMs)
  are the same original static (4ed618 / 4ed61c) written twice; in our build they are two clocks.

## 2026-11-13: battle/ShipBattleCore (u055): DoShipBattleCore, the sea battle loop; one bug under PIRATES_BUGFIX

- Written whole (7a040..7fd1c, 24 KB) from the listing; the decompiler loses every argument passed in a register:
  FUN_004bbc10's size is in EDX at every call (hulls (type / 9 * 7 + 75) / 4, debris 30, splashes 25, ...), the
  SceneModel constructor's flags in EBX, OrbitCamera's pitch / targetY / heading in EAX / ECX / EDI, kHudPanel's
  width / height / divisor in EDX / ECX / EAX, ShowCrewOnDeck (78690)'s crew / type in ECX / EAX.
- Gate: open, sim 0.34 over 6800 instructions. The callee differences are all helpers the original inlined
  (MeasureTextScaled, GetElapsedTimeMs, GetAnimationKeyTimeMs (bc0d0 + ba7c0), SetCopperPlating (bc5c0),
  FUN_004bc950 (bf9c0), the inline SceneModel constructor (bdca0), AudioManager::Pause / Resume (985e0 / a14b0 and
  the String destructor), FUN_0045a120, rand1, Sign, GetRoughDistanceFromComponents, NiPointer::operator=) plus
  PauseMenu::Run, which menu/PauseMenu.h now gives as an inline (the original calls b21a0). Constant differences:
  0x31c71c74 / 0xe38e38c are cl folding `0x40000000 - (chain * 4 + 4) * 5 degrees`; 0x190 / 0x270f / 0x384 are on
  both sides (struct-relative operands on ours).
- Bug fixed (PIRATES_BUGFIX): each ship's panel sets "Broadside Ready" when the guns are loaded and overwrites it at
  once with "@NUM guns loaded"; the fix keeps the first.
- Left alone (read, not bugs or not clear): the effect pool (g_battleEffects) is aged inside the per-ship loop, so
  once per ship in the battle each frame (twice in a duel of two ships; its 40 / 50 tick lives are tuned to that or
  not); the muzzle light, the cannon fire and the salvo flash turn with the ship's first cannonball's heading
  (g_cannonBalls[ship * 24]), not the ball's own; a crew hit updates the crew shown on the hull model, where every
  other change of the crew goes to the deck model; the hit test walks four target slots but only slots 0 and 1 have
  models (2 and 3 are never in a battle, so the out-of-range model read is never reached); the "Cannon:@NUM
  Crew:@NUM ..." text set for each ship is never drawn; a discarded rand() on wrecks (hull 111..399, 1 in 20).
- u053's BlastOverboard splash test `type == 0 || debris.type == 1`: debris.type was set from type just before, so
  the two are the same; no bug.

## 2026-11-13: pedia/PediaText (u089), the article page; five bugs under PIRATES_BUGFIX

- The article's text has tags: `<B>` bold (drawn twice a pixel apart), `<C:name>` a colour by name (c7520's list,
  BLACK .. LPURPLE), `<L:title>` a link, `</...>` closes the last opened. They live on a stack of 10 entries
  {kind, start, String} at Pedia+0xdf0 (vtable, count at +0xe6c), emptied every frame. A tag's text is drawn when it
  closes (or at the end of the line, by every open tag from the same x); nested tags are drawn over each other.
- Fixed: `DrawArticle` (c6070) stops at `i > m_lineCount` (c6170 `JG`), so it reads `m_lines[m_lineCount]`, one past
  the lines (past the array when the count is the capacity). Fix: `>=`.
- Fixed: `DrawTaggedText` (c6e90) sets its colour local ([esp+0x18], -1) only when no tag is open on entry (c6ecb);
  a colour tag that runs onto the next line is drawn with whatever the stack held. Fix: start it at -1 (NORMAL).
- Fixed: `PushStyle` (c6950) pushes without a bound (c69a7: entry +0xdf4 + 12 * count++); an eleventh open tag
  writes past the stack. Fix: drop the tag when the stack is full.
- Fixed (u090's candidate, settled): `LayOutText` (c8aa0) never ends on a word wider than a line (542 units): it
  pushes an empty line and retries the word. Fix: a word that does not fit on an empty line is put on it anyway.
- Fixed (u090's candidate): `ReadPicture` (c8fc0) looks for the end of the picture's file name with FindOneOf
  (",\n") from the text's start, not from the '#'. Fix: from the '#'.
- Fixed (u087's candidate): `ReadArticle` (c3eb0) seeks to an uninitialised position when neither "title%" nor
  "title" is in the map. Reachable: `HasArticle` (c5c50) asks ReadArticle about every link title the text names.
  Fix: no article (empty text).
- Left alone (u090's candidate): `OpenIndex` sets m_bOpen, not m_bIndexShown; `OpenArticle` sets its own page flag,
  so m_bIndexShown was probably meant, but both are already true whenever OpenIndex runs (Run sets the index flag and
  loops while m_bOpen): a dead store, no behaviour.
- `DrawTaggedText` with no '>' after a '<' would leave the position on the same '<' and DrawArticle would loop; not
  reachable, since LayOutText stops before an unterminated tag.

## 2026-11-13: the pause menu (u079), and the menu lane's candidates

- Fixed: `PauseMenu::HandleKey` (b2810), the player's page key (F3). The case tests `[menu + 0x40]`, which is
  `m_buttons[10]` (the Files tab), where the other paths about page 3 (F11 / F12's skip at 0x4b290e / 0x4b2987) test
  `[menu + 0x24]`, `m_buttons[3]` (the player's tab). With playerEnabled set it even sets the Files tab's enabled byte
  (0x4b2873), so F3 in a menu opened with the Files tab disabled (10d30 opens it with files 0, player 1) enables the
  Files tab; with the player's page disabled and the Files tab enabled F3 still opens the player's page. Fix: the
  player's tab.
- Left alone: with the menu closed (the sailing loop, 71e00), F11 / F12 open the menu on page `playerEnabled` (the
  third stack argument, loaded into the page register at 0x4b29ac): page 1, the status page, from the sailing loop.
- Left alone: the constructor (b1740) does not initialise m_page, m_shownPage, m_open, m_pausedGame, m_pageChanged, m_tabClickTime or
  m_playerEnabled. The game's operator new (133c78) decides whether that matters; Run sets m_page before Open reads it
  except with page -1.
- Fixed (u050's candidate): `PlayIntroTavern` (6fe30) picks the starting city by trying random major cities of the
  nation until one is not CF_Invisible / CF_UnkIgnored (size and wealth stop mattering after 100 tries); with every one
  of them flagged the loop never ends. Fix: give up on the flags after 10000 tries. The inner loop (any major city of
  the nation) is left: it ends whenever the nation owns a major city; the eras' city data were not checked for a
  nation of the tavern without one.
- Left alone (u050's candidates): Escape in the name screens empties the name (Enter on an empty name restores it):
  read as intended. EnterShipName (71120) stores the name even when the game is quitting, so an Escape-emptied name
  is stored: harmless, the game is ending.

## 2026-11-13: ui/MapScreen ShowMap (u031): no bugs fixed; the two candidates settled

- `IsMapPointUnderPauseMenu` (44770) takes the screen y in ESI and x in EDI (ShowMap 4724d: `MOV ESI,EBX` with EBX
  the y, EDI the x); u029 had named them the other way. The test is y > 410 (the bottom band of the 640 x 480
  interface) or near (577, 358) r 125, (460, 396), (419, 428), (473, 350): the zoom / arrow buttons and the filters.
  Renamed in the body; codegen unchanged.
- `g_windowWidth2` / `g_windowHeight2` are 640 / 480 here (copied from g_windowWidth3 / Height3, initialised data
  32637c / 326380 = 640, 480). The event rows (`rowTaken[75]`, 12 units each) are indexed by a y that
  MapPositionToScreen allows up to h2 * 3 / 2 = 720, row 60: inside. With a taller interface height (> 600) the
  index would pass the 75 bytes and the `= 1` store could reach the return address: keep it in mind for the
  widescreen work (PIRATES_MODERN).
- DrawMapImage's zoom 1 (index -1 into the bitmap table): not reachable. ShowMap's callers pass 6, 4 / 6 (pause
  menu), 2 / 4 / 6 (city route) and 2..6 rounded up to even (ship route); the in-map zoom stays 2..6.
- DrawMapImage's first row (the row above `top`): reached on every draw, and harmless as far as the code shows:
  ShowMap clamps originY to at least 1 (and originX to at least 100), so the seek stays inside the pixels; the window
  ends one row short of 646 * zoom - 1. A fix would move the last row read one further down, which is inside the file
  only if CaribbeanMap<zoom>.bmp is 646 * zoom rows tall: not checked (the bitmaps are in the FPKs). Left alone.
- The labels' angles (maplabel.dta) are degrees: 313600 is +2^32 / 360 and 3137c8 its negative (the facts' name
  "WorldTextTilt" for 313600 is wrong); 3136d0 is 360 / 2^32. The flags beside the names are turned by the angle.
- 0x33b40000 (8.38e-8 degrees) is the rotation of every nation flag on the map, as u030 found for the route flag.

## 2026-11-13: sailing u052 (OverworldHud, ShipNavigation, LandingParty); one bug under PIRATES_BUGFIX

- ChooseSailingDirection (750c0), the preferred-direction shortcut: the bounds test of the neighbour cell is
  `nx >= 0 && ny < 462 && ny >= 0 && ny < 293` (`CMP ECX,0x1ce` with ECX the y, 0753a0; x is never tested against the
  width). A ship in the last column preferring an eastward direction reads g_landCountMap / g_mapFlags at
  462 * 293 + y, past the end of the maps. Fixed under PIRATES_BUGFIX (x against MAP_WIDTH); the search and the final
  choice test both bounds correctly.
- Left alone: PlaceLandingParty (75850) steps the first member back while the spot ahead is not land, then fails
  whenever it stepped at all (`backed >= 15`, one step is 15): the backing-up loop only moves member 0 before a
  `false`, and the later shift by `backed * 1000` is always by 0. Intent (a threshold other than one step?) not
  clear from the code.
- The HUD's north-up compass rose is turned by 1 heading unit (0x33b40000, 8.38e-8 degrees), as in the battle compass
  and the map flags: not 0.
- The HUD plays the highlight sound when g_hudHoverId changes to 8, 10..13 or 15, and the sailing loop opens pause-menu
  pages for 8, 11 and 13; nothing in the image sets those values (corrected 2026-11-13, quality pass). The only writes
  to g_hudHoverId (72568c) are -1 (u052 7420f), 50 + key from DrawKeypad (u051 7403a), 100 + quest (u052 74476) and
  200 + villain quest (u052 74630): the HUD buttons 8 to 15 are gone and their handlers are dead code.

## 2026-11-13: scene u058 (scene/TownInterior); the scene camera push under PIRATES_BUGFIX

- The scenes start with "no model: PopCamera(), else FUN_004ae5b0(model, name)" and end with PopCamera(). ae5b0
  (u077) pushes only when the model's root has a NiCamera of that name; PopCamera (ae4f0) decrements the count
  (4cabe0) with no check and takes and zeroes the slot below it. So with no model (Begin pops, End pops again) or no
  camera node (End pops what was never pushed) the stack runs below its bottom: out-of-bounds reads and writes of
  4e8f88[-1]. Fixed once as render/SceneLighting.h's PushSceneCamera (BUGFIX: push the current camera again when
  nothing was pushed) and used at the scene starts in scene/TownInterior (the tavern / study camera),
  scene/PirateCaptainEncounter (BeginPirateCaptainScene) and scene/MaroonAndPrison (island, prison, reunion, dig).
  Same pattern, not changed (their lanes in progress): menu/IntroScene (two sites), town/Governor (139), and
  town/Tavern after the captain's duel (762: there the pop may be meant to drop the duel's camera; not read).
  With the shipped assets neither case occurs (new does not fail; the kfm files have the cameras).
- The camera model used unguarded after its NULL test (both scene files, and the tavern room here): the NULL is a
  failed operator new; not a bug.
- `daughterBeauty & 3` indexing three-entry tables (CreateDaughterModel's callers: the tavern, the reunion, the
  dance): game/GameState's InitializeGameData is the only writer, `rand() % 3`; 3 cannot occur. Not a bug.
- The island's "@MONTH @NUM" text formatted each month and never shown: left alone (intent not clear).
- 325858 is the town scene's character table (21 x 0x40: name, six animation ids, a flag at +0x38, the place mask at
  +0x3c); 325854 (0x01020605) is not part of it. The tavern's shadow direction 326ae8 (g_unkSceneTriple) is three
  floats (SceneModel copies it to +0x6c at load; the tavern sets (0, 0, -1)); its struct is ints until duel/Duel.cpp
  is free to change with it.

## 2026-11-13: audio u069; the String copy constructor's body moves into core/String.h

- **The `+operator_delete +0xfffffff8` of every function that posts an `AudioCommand`** (u068 / u071's open list,
  and the game's inline posts) came from the local command's String destructor. The original calls the command's
  copy constructor (985e0) out of line to build the by-value argument of `AudioQueue::Post` and has no destructor
  for the local after it: the copy leaves the source's empty String alone, so `m_chars` is still the shared empty
  string and the free folds away. Our compile could not see that because `BasicString(const BasicString&)` was
  defined in String.cpp (the address of the local's String escapes into an unknown function). Proved in
  `build/tmp/u069/` (StrDtorTest.cpp, Pause alone, with a scratch String.h on the include path): with the body in
  the header the destructor goes, also with `__declspec(noinline)` kept on it, so the copy constructor stays out of
  line as in the original (12df0 / f3e30 still `match`). cl 13.10 without /GL does use a visible callee's body to
  know that a `const&` argument is not written. So the body is now in the class (still `noinline`); String.cpp's
  explicit instantiations still emit it. gateall: of the 37 functions whose debt line had `+operator_delete`, 31 are
  now `match` (the other 6 are open for other reasons). Two empty-string objects were never the cause (u071 had
  ruled that out).
- 9a010 / 9aa50 are the Audio3DScripts.csv and AudioSoundScapeScripts.csv loaders (audio/AudioDefines.cpp,
  `LoadAudio3DScripts` / `LoadSoundScapes`), same shape as the 2D one: 244 3D scripts of 0x58 bytes into
  g_audioSystem +0x730, 15 sound scapes of 0x5c bytes (id, min / max volume, ten {script, type}) into +0x738, names
  into the lists at +0x75c / +0x760. A sound scape slot's script is looked up with 129d60 (`AudioSystem::FindName`,
  the list index in EAX: 0..8 are the nine name lists at +0x74c in order) in the 2D list for type 1 ("2D") and the
  3D list otherwise (`(type != 1) + 3`), so a "SOUNDSCAPE" slot (type 3) is looked up among the 3D scripts. The
  shipped table has no type-3 slot.
- `AudioManager::UnloadSoundContexts` (9af70) erases a loaded context not in the keep list and starts again from the
  first: quadratic, harmless at these sizes.
- **Bug fixed under PIRATES_BUGFIX:** `AudioManager::LoadDanceCues` (a0c00) compares the .cue file's time with the
  .wav's when the .cue exists, without testing that the .wav was found: a .cue without its .wav dereferences NULL
  (+ the time's offset). The fix uses the .cue file as it is when there is no .wav.
- Settled, not bugs: `StopMusic` (a0a10) indexes the 2D scripts with the command's script unchecked: every poster
  (u044 63ad4 / 63c20, u060's 88e50 and its callers) passes a constant script id. `LoadAudioDefines` (98b50) leaks
  its tables when the type lists' header check fails: a one-time leak on a malformed data file at start-up, with
  the audio system then unusable anyway.
- The sound classes' vtables are mis-split in build/plan/classes.tsv: Sound2D's vtable starts at 313280 (its
  scalar deleting destructor 130730 is slot 5; 31328c is only where `CALL [0x71328c]` reads slot 3), Sound3D's at
  3133c8 (deleting destructor 131aa0 at slot 5; 3133d4 likewise). Both destructors restore 313268 directly: the
  common base has 6 slots, five `_purecall` (1f090c) and its deleting destructor 131a10. There is no intermediate
  class, so slots 6 and up are each class's own, and audio/Sound.h's single `Sound` with 48 shared slots is wrong
  past slot 5 unless every caller of a slot >= 6 holds the derived type (they do so far: the commands are split 2D
  / 3D).

## 2026-11-13: render/WaterSparkle (u102); the added scene-object virtual at e340e; one bug under PIRATES_BUGFIX

- **e340e (Water::MirrorReflectedScene, e3330) calls the virtual Firaxis added, not UpdateDownwardPass.** The call
  is `CALL [EDX + 0x4c]` with `(0.0f, false)` on a child object; +0x4c is the added slot 19 (docs/engine_changes.md,
  change 1), UpdateDownwardPass is +0x48 in both the image and the SDK. It now goes through
  `UpdateDownwardPassVisible` (render/EngineExtras.h), which for now calls UpdateDownwardPass: the SDK headers the
  gate and the modern build compile with lack the slot (TODO(engine) there). The gate cannot tell the two apart: our
  call is at +0x48, the original's at +0x4c, and the gate drops vtable offsets on both sides, so MirrorReflectedScene
  stays `match` either way. Behaviour differs only for app-culled children (ours updates them too). No other +0x4c
  call on a scene object in render/Wake or render/Water (their corpora); terrain/Terrain's three
  UpdateDownwardPass calls (ea1cb, ea265, ea33e) are +0x48 in the original: right as written.
- The three sparkle curves (WakeFunction, 12 bytes each, `g_sparkleFunctions` 326bc8): e4660 loads
  "SparkleAlphaFunction" into 326bc8 (ESI at e4993), "SparkleRotationFunction" into 326bd4 (e49e1),
  "SparkleScaleFunction" into 326be0 (e4a2f); Update (e55f0) samples 326bc8 with Sample into SetAlpha (e5240),
  326bd4 with Sample into SetRotationDegrees (e5440), 326be0 with SampleNearest times m_battleScale * m_scale into
  the quad's scale. One array: ShutdownWaterSparkles (e4d30) releases the three images in order.
- **Fixed:** `LoadWaterSparkleSettings` (e4660), the SparkleTextures loop: after `g_pSparkleTextures[i] =
  LoadTexture(...)` it tests the array pointer (`MOV EAX,[0x8cac80]; TEST EAX,EAX` at e4893), which is never NULL
  there, not the texture; a missing animation frame goes unreported and is drawn as no texture. The fix tests the
  texture, which shows the original's "Could not find Sparkle Texture!" box and stops reading the settings (what the
  original's error branch does). Only with SparkleTextureAnimation set; the shipped ini was not read.
- e59f0 is not a reset: it returns at once when the sparkle has a quad, so it builds the quad and the swirl once
  (`CreateGeometry`; u101 had `Reset`). `Water::Update` inlines e4f70 (`SetActive(false)`: its `m_bActive` test is
  the only one there), so it calls e59f0 directly; ours calls SetActive (Water::Update open on that).
- The swirl's preparation in e4660 uses a scene-functor family that lives in u122's range (TraverseScene 114f80,
  ParticleSystemFunctor::Visit 115270, MoveUpFunctor::Visit 115140); its inline members (MoveUpFunctor's
  constructor e6480, the composite's Visit e6260, the deleting destructors e4d00 / e64f0 / e6540) and its engine
  template instances (NiTPointerList e6290 / e6300 / e6320, NiTMap e6360 / e63c0 / e63e0) were emitted here. The
  swirl model's particle systems get m_bWorldSpace = false and move one node up (with the old parent's properties).
- 327424 (g_tavernBackgroundColor, all zero) is SetEmittance's diffuse colour as well: more evidence that it is
  NiColor::BLACK. 317780 is NiColor::WHITE (1, 1, 1, read from the image).

## 2026-11-13: land u021 (land/LandBattleDraw, 35260); three bugs under PIRATES_BUGFIX, the lane's candidates settled

- 35260 is the land battle's frame (`DrawLandBattle`), not a turn function: the plan's `land/LandBattleTurn` is
  renamed `land/LandBattleDraw` (checks/units.tsv). It calls no +0x4c scene-object virtual (no engine change 1 site).
- g_landTownX / Y (325528 / 32552c) are 15 / 8 in the image (initialised data): the town's column at the right edge
  and its row; the gate cell (13, 9) is (townX - 2, townY + 1), which agrees with g_landGateX / Y.
- **Fixed: OrderLandUnit, the party's sighting test.** `side == 0 && gridX >= g_landTownY - 4` (32fa8: `MOVSX EDX,
  [unit + 0x10]` (gridX) against `[0x72552c] - 4` (townY)). A column against the row: with 8 the defenders see every
  party unit from column 4 on (the party is placed near the left edge), where the test reads as "within four columns of
  the town" (11). The grid is square but the town is not on its diagonal, so the two do not coincide. The fix
  compares with g_landTownX. **Gameplay:** in the fixed build the defenders see the party later, unless they spot it
  themselves (HasLineOfSight); battles are likely easier. Flagged for the lead: a bug by the code, a balance change
  by its effect.
- **Fixed: OrderLandUnit, a step into rocks.** `unit.destX = unit.x = cellX` (and y) are stored before the
  GetLandTerrainAtCell test; on rocks only destX goes back to 0, gridX / Y stay, so x / y name the rock cell. x / y
  are read by UpdateLandBattleSide for the melee high-ground edge (GetGroundHeight at unit.x / y against the enemy's)
  until the unit moves again. The fix puts x / y back to the unit's cell (gridX * 1000 + g_landOriginX, as
  AddLandUnit sets them).
- **Fixed: DrawLandBattle, the keypad's eight cells.** `g_landTerrain[x][y] == LT_Blocked` (362c1) is read before the
  range tests that follow it, for neighbours off the grid (x or y -1 or 16): up to 16 bytes before the array
  (g_landCellHeight) or past it. Harmless in effect (the range test sets the same bit) but an out-of-bounds read; the
  fix tests the range first.
- Settled, left alone: `g_landSceneryX[i] == g_landTownX && g_landSceneryY[i] == g_landTownY` (35f36) compares world
  coordinates with cell numbers and is never true; corrected, it still could not be, since the town's cells are
  LT_BlockedBare and get no scenery (SetUpLandBattle) and scenery sits 71 off the cell's middle. Dead code, kept.
  The town is drawn once after the loop at ((townX + 1) * 1000 + originX, townY * 1000 + 334 + originY).
- Settled, left alone: the last two defender units turning native (SetUpLandBattle) at every town, two thirds of the
  time each, behind `placed > 3`: a deliberate mix (the hints name them "Indian ARCHERS / SCOUTS" without a nation),
  not a typo for the village test.
- Oddity, not fixed: the selected unit's block (label, panic word, move squares, targets, keypad, recentring) reads
  `g_landUnits[0][g_landSelectedUnit]`, while the moves line reads `[g_landActiveSide][...]` and is drawn only on the
  player's turn. During the defenders' turn g_landSelectedUnit indexes side 1 (SelectNextLandUnit), so the label shows
  over the party's unit of that index. A fix needs a design choice (show the defender's label, or none: a hidden
  defender's would give it away), so it is listed, not made.
- Draw (bbc80) returns the pool copy it drew (or NULL): DrawLandBattle sets the flag texture on that copy
  (`SetFlagTexture`, bc950, inlined there: the low-detail recursion and bf9c0). The flags are townflag.nif for both
  sides with the nation code (pirate for the party) and 3 - panic / 25 as the variant.
- **Fixed (u023, partly written): LandPathStepCost (39f50), the defenders' path cost.** It adds the forest cost
  (100, cavalry 170, gunmen with a target 55) where `g_featureMap[x * 0x125 + y] == 1` (39fca: `CMP byte ptr
  [ECX + ESI + 0x76ef10], 1`, ECX = x * 0x125): the world map's feature array, indexed by battle grid cells, so it
  reads the world map's first 16 x 16 cells, whatever the battle's terrain. The numbers only make sense for forest,
  and the battle's forest is g_landTerrain == LT_Forest (1), the same compared value; the fix reads g_landTerrain.
  **Gameplay:** the defenders' paths now go round forest (cavalry more so) as the costs intend; flagged for the lead
  like the sighting fix. (Value 1 in g_featureMap is MFE_UnkCity2; whether any of those cells has it was not read.)

## 2026-11-13: sneak u064 (DrawSneakTown, 8f160)

- Bug, fixed under PIRATES_BUGFIX (`SneakMapAt`, now in sneak/SneakState.h): DrawSneakTown reads map neighbours
  past the edge. GenerateSneakMap never makes the bottom row (y = 0) outside, so its block corners (x % 3 == 0) are
  buildings, and the corner's "is there a building round it" test reads (x + 1, y - 1), (x, y - 2), (x - 1, y - 2)
  and (x - 2, y - 1): for y = 0 those are cells 46 / 47 of the previous column (90653..906d6), which decides
  between a house and a courtyard there. The same for the block side's (x, y - 1) at y = 0 and the close camera's
  look along the street out of a hiding place (up to 4 cells) and round the player (one cell behind; the player can
  stand in row -1 at an exit). Off the map now reads as outside.
- Left alone: the "Mansion" label's world point is the constant (-1976, -3976, 100) (8fe95..8fea5), off the town's
  bottom-left corner while the mansion is drawn at (22000, 22000); the label shows only when that corner is in view.
  The intended point is not recoverable from the code (the tavern's is its cell corner - (1500, 500)).
- Left alone: the camera heading's StepTurnRate rate (4c2d34) is stored but never applied; the heading is set to the
  player's heading + 5/3 degree each frame. The docks' z is the column + 400. Both look deliberate or harmless.
- Not a bug (u063's candidate): the arresting guard's heading field is never read for drawing; u064 draws an
  arresting guard facing the player from its own GetHeadingFromVector and pulls it to 1150 from the player.
- The register arguments read from the asm: StepTurnRate (EAX current, ECX target), FUN_004bbc10 (size in EDX),
  DrawWorldText (ECX text, EAX colour), IsBoundVisible (EAX camera, ESI bound), NiTArray::AddFirstEmpty (EAX this),
  GetDirectionFromVector (ESI first, EAX second), SafeGetAxisAlignedDistance (ECX heading, EAX distance).

## 2026-11-13: quest u066 (quest/TreasureMaps) and 923b0; one bug under PIRATES_BUGFIX, the lane's candidates settled

- Fixed (PIRATES_BUGFIX), SpawnDeliveryMission (4eb10): the delivery ship's and each hunter's random upgrades are
  added with `+=` (`1 << rand() % 8`, maneuverability times): an upgrade drawn twice carries into the next bit, and
  bit 7 drawn twice sets bit 8, which is no upgrade (eShipUpgrades has eight). The fix ORs. Upgrades are a bit set
  everywhere else.
- Not reachable (u065's candidate): RemoveMapQuestAt (91fd0) falls back to quest 0 when no quest's X is at the
  cell. Its one caller (5cab0, the end of a landing) passes each found quest's own (xPosLo, yPosLo), so a quest
  always matches (after the first call the found quest's xPosLo is 0 and the call passes 0: the quest still matches
  itself by its yPosLo). Left as it is.
- sneak/SneakSupport.cpp (u061) passes GetDirectionFromVector its arguments swapped at all five calls: the original
  passes dx in ESI (the first parameter, x: confirmed at GiveMapPiece's 946fc and SpawnDeliveryMission, where ESI is
  the x difference) and dy in EAX, e.g. 89bed..89c41 (ESI = other.x - person.x, EAX = other.y - person.y) and
  8ac70..8ac80 (ESI = cellX - fromX, EAX = cellY - fromY); the source has (dy, dx), (cellY - fromY, cellX - fromX)
  and (-dy, -dx). In the original's build the gate cannot see this (register arguments). For the sneak lane.
- Left alone: GiveMapPiece (93440), when it starts a quest, stores flags = 7 (+ 8 above difficulty 1: the hint bits
  that hide the nearest city, the odd features, the "Search ..." line and, with 8, the even features) and overwrites
  them at once with the missing pieces. No other code sets bits 0..4, so the hiding never happens; it reads as hints
  switched off rather than a mistake. The feature loop's path between features (icons 4 / 5 drawn as 3D models at
  fractions of the last feature's position) is dead: the last position is only ever -1 or 0. The search of
  g_oldEventLog for each feature's cell has no use of its result. Four arrays of 17 smart pointers are made and
  released each round, never filled. A quest started with mode 1 or -1 has its site chosen twice (the recursive
  call with -1 chooses one, then the caller again).
- 4e6730 (s_treasureMapIcons) has 30 slots for 25 pictures (22, 23, 27..29 stay empty); the coast pieces 10..21 are
  loaded but the map draws the coast from the same files by name (FUN_004cddf0 + kHudQuad) instead. 4e67a8 is only
  ever released.

## 2026-11-13: Duel's frame loop (u011, session 3)

- Bug fixed under PIRATES_BUGFIX: the player's half of the per-fighter loop (1fcc0) reads
  `g_duelMoveAnims[move & 0xfff][0]` (323730 + (move & 0xfff) * 16) also when no move was asked for (move = -1), i.e.
  0x323730 + 0xfff0, 64 KB past the 11-row table. The value is then not used (stored only for move != -1 at 1fd69),
  so the effect is only the stray read. The fix reads the table only for a move.
- Left alone: at the contact moment the opponent's riposte 0x31 against lunge 1 needs g_difficulty != 0 (20d24), the
  riposte 0x30 against lunge 7 needs g_difficulty == 0 plus the deck check (20d93); the two ripostes at the queued
  move's start (2006b, 2011d) both need != 0. Could be a reversed test or tuning.
- 4c9df4 (GameGlobals' g_bUnkSceneLightsAttached, DuelSetup's g_bSwordsAttached) is read only by the frame render
  d0cd0: when set, the world root's effects are updated (FUN_00534350) and the byte cleared. It means "the scene's
  effects changed"; DuelSetup's duplicate name is dropped.

## 2026-11-13: terrain u105 (Terrain's canopy, flattening, shader constants), bugs under PIRATES_BUGFIX

- `ReleaseCanopyCells` (eaf80) computes the first and last canopy column and the first row of the landscape cell, but
  no last row: the row loop runs while `row <= firstRow` (`eb1a2 CMP EAX,EBP; JBE`, EBP = [ESP+0x20] = the first
  row, eb04b / eb053). `AddCanopyCells` (eaae0) counts a use of every canopy cell from the first to the last row
  (`eaf66 CMP EDI,EBP; JBE`, EBP the last row from eaeba). So the canopy cells past a landscape cell's first canopy
  row are never released: their instances are not returned to the pool and their signed byte counts only grow
  (after 127 streams of the same area a count wraps to negative, which reads as "no canopy"). The fix computes the
  last row as AddCanopyCells does.
- `UpdateCanopyHeights` (eb5b0) skips a sample when `index < 0 || width * height < index` (signed `JL`), so
  index == width * height reads one byte past canopy map 0. The fix uses `>=`. Left alone in the same function: only
  the total bounds the index, so a sample past the map's right edge reads the next row's height where
  CreateCanopyCell (eb1d0) writes zeros; its density stays 0.
- `DeleteCausticImages` (ebf70) empties `g_causticTextures[0..31]` (`ebfa4 CMP EDI,0x80`) before the `delete[]` that
  releases every element by the array's count: past the end when NumCausticImages is below 32, and through NULL
  when no caustics were loaded (the array pointer is read without a test, ebf80). The fix empties count entries
  when the array exists.
- `~Terrain` (e9170, u104's candidate): the three canopy map CopyBuffer calls pass `m_canopyMaps[1]`, `[0]`, `[2]`
  as the out pointer (the other three CopyBuffer calls pass `&buffer`). CopyBuffer (1198f0) stores the file's buffer
  pointer through it (`*param_3 = ...`), so it writes into the first bytes of the canopy map buffer itself, and
  through NULL when DetachModels has already emptied the slots. The fix passes the slots' addresses.
- Settled, left alone: `AttachModels`' LM_SHADER made from four uninitialised ints (ea0a0) is only made when the
  node has none, and LoadLandscape calls `UpdateShaderConstants` (ea9a0) for every terrain first, which makes and
  fills it; the uninitialised path is not reached. `AttachModels`' "Error loading caustics file" text is formatted
  and never shown (no message box call after it): harmless.
- `PrepareTerrains` (ed490) adds flat spots only at `MFE_TreasureTemple` cells (`ed5c2 CMP AL,0x12; JNZ`) and then
  switches on the same value for the radius (cases 0x13 / 0x16 / 0x1a / 0x1b of UseLPTextures' table, ed77c): only
  the default, 500, can be taken. Dead code, kept.
- `m_spUnkF0` and `m_unkModelE0` of Terrain: nothing in u103..u106 or u121..u124 stores a non-null value there
  (searched the corpora for `+ 0xf0]` writes); they look unused.

## 2026-11-13: battle/BattleCannon (u054): ship motion, FireCannon, the enemy's AI; two bugs under PIRATES_BUGFIX

- 77500 MoveBattleShip, 77cb0 FireCannon, 78410 CheckBattleShipsOnReef, 78690 ShowCrewOnDeck, 78730
  RunBattleShipAI, written from the listing. Register arguments the decompiler drops: PlayHelmSound (a62f0) side ECX,
  slot EAX, old / new helm EDI / ESI; PlayBroadsideSound (a6500) ship EAX; PlayCannonBallSound (a6490) shot EAX,
  record EBX, NiPointer by value on the stack; GetPointOfSailSpeed heading EAX, wind ECX; IsRichPrize (afe00) ship
  EAX (u055's surrender inlines the same test); RunBattleShipAI returns its tactic (`[ESP+0x14]`), not the duel
  outcome the decompiler shows.
- battleShip +0x14 is the turn rate (heading += turnRate / 2 each frame), not a list; +0x30 is the helm (-2..2),
  +0x34 the helm as shown. The decision table at 32582c is `signed char [3][3][3]` indexed 9 * sails + 3 * crew +
  guns from its centre, 325839, which the AI rewrites each turn (board for a pirate above difficulty 0).
- Bug fixed: RunBattleShipAI's merchant-flagship cover test reads `g_shipTypes[g_battleShips[side + 1].type].type`
  (79393, `IMUL EDX,[ESP+0x88],0x4a8`), the player's empty slot 2 (zeroed at setup, type 0), where every other term
  of the same test is the escort, `g_battleShips[side * 4 + 1]`. The test is constant in the original.
- Bug fixed (u055's candidate): a crew hit calls ShowCrewOnDeck on `g_battleHullModels` (7de23, `[EDX+0x8e669c]`);
  every other in-battle call and the crew animation (13) use `g_battleDeckModels` (only the sinking clears both).
  The fix shows the crew on the deck model.
- u055's other candidates, settled as left alone: the effect pool's ageing per ship (nothing in u054 ages or spawns
  effects at a rate that shows which was meant; tuning); the muzzle effects turning with ball 0's heading: FireCannon
  gives ball 0's slot no special role (a broadside's first ball goes to the first free slot), but DoShipBattleCore's
  salvo flash uses the same `g_cannonBalls[ship * 24].heading` as the broadside's direction, consistently; not
  clear enough to call a slip.
- Left alone: CheckBattleShipsOnReef's damage range is `(slot != 0 ? 100 : 110) - hull` where the sailing twin
  (CheckShipsOnReef) has `(i != 0 ? 10 : 0) + 100`, the reverse; the escape tests' `g_battleShips[side * 4 + 1].type
  != -1` is always true (setup zeroes the table); FireCannon reads `g_battleShips[(1 - side) * 4 - 1]` when no foe is
  in the battle (not reached while the loop runs); both sides' aim arcs use the player's gunnery skill; drifting
  astern moves with `g_windFromHeading`, not the battle's copy; the land-avoidance turn is the clear angle + 10
  degrees.

## 2026-11-13: battle/BattleSetup (u056): the battle's setup and scene; the world-lights helpers settled

- Written: 7ff00 CreateBattleShipsAndDoBattle, 80a80 BeginBattleScene, 80cd0 EndBattleScene, 80f90
  GetSinkingShipOpacity, 81100 / 81140 TurnOff / TurnOnWorldLights, 81180 RestoreWorldLights. Not written: 811d0
  SetUpStudyFloorReflection and 81280 DrawStudyFloorReflection (the study's floor reflection, scene lane).
- Begin / EndBattleScene inline SetWaterTexScale (2.5 / 1.0) and Water::SetShipBattle (the two sparkles' loop at
  g_pWater + 0x64); EndBattleScene removes the timed effects attached to each hull's "dummy_fx_ship_sinking_froth"
  inline (the loop RemoveTimedEffectsPlaying has, keyed on attachedTo). GetSinkingShipOpacity's jump table (4810d8,
  read from the image): types 0 / 5 x1.5, 1 / 4 x1.4, 3 x1.1, 7 / 8 x1.3, else none.
- The world-lights helpers: TurnOff / TurnOnWorldLights make no g_bUnkSceneLightsAttached store; RestoreWorldLights
  (81180) is the pop plus the store. Every inlined PushWorldLightsOff / PushWorldLightsOn in the tree is followed by
  the store (IntroScene, Dance, Duel, PlunderScene, MaroonAndPrison, TownInterior, PirateCaptainEncounter,
  VillainQuests, sometimes with other stores scheduled between), and some inlined pops are not (Dance at 205 / 1127 /
  1259): the pushes include the store, PopWorldLights does not. The callers' own stores after a push are now
  redundant (harmless) and go when their files are free.
- Left alone: GetSinkingShipOpacity switches on the raw ship type, so the upper tiers (9..26) get no factor although
  the factors look per hull kind; the escort (its own or the one found) is a copy of the flagship's battle ship, so it
  takes the flagship's hull and sail damage, which are written back over its own after the battle; the pirate-hunter
  reset after the player is sunk checks the escort's career when there is an escort (the original reuses one
  variable for both); the enemy's placement loop moves in 100 at a time with no bound while land is found.

## 2026-11-13: pedia/PediaScreen (u091): the index page; two bugs under PIRATES_BUGFIX

- cad00 HandleIndexInput, cb470 DrawIndex, cc0c0 ShortenToWidth, cc3c0..cca70 the arrow keys' moves between the
  index links, ccab0 RefreshSelectedLink, cd150 PediaLink::Clear, cd170 PediaPicture::Reset. The index links are
  m_links[5 ..]: the letters, then the titles column by column (280 / line height to a column).
- HandleIndexInput's escape test is after its switch (cb2da: `CMP EAX,1` / `CMP EAX,0x1b` reached only by the
  default and the cases that break), not a case of it: written so, our compile then lowers the switch as the
  original does.
- ccf60 is not a copy of string_trimEndChar: string_trimStartChar then string_trimEndChar, both inlined
  (`string_trimChar`, core/String). ccfd0 / ccda0 / cd0a0 are `operator+(const String&, char)`,
  `operator+(char, const String&)` and string_setFromChar, now in core/String with their claims in String.tsv.
- The `* -0.01` in the inlined MeasureTextScaled / GetHudTextHeight of DrawIndex and ShortenToWidth (cba41, cc370)
  is the compiler's: `a + (int)(x * 0.01)` computed as `a - (int)(x * -0.01)`; the source adds as LayOutIndex does.
- c31e0 is `SetUpNameKeyboard` (game/NameKeyboard): 4 row positions (i + 5) / 12 of the height into 4c95a0, 10
  column positions (i + 2) / 14 of the width into 4c95b0, strcpy of g_playerName's text into 4c9578 and its strlen
  into 4cac10. No instruction in the corpora reads any of them (searched every asm.txt for 8c9578..8c95d8 and
  8cac10): a name-entry keyboard whose use is gone.
- Bug fixed: RefreshSelectedLink (ccab0, OpenIndex) looks the selection's region id up in the new page's links and
  copies `m_links[i]` with i = -1 when it is not there (ccadd `OR EAX,-1`, then `[ESI+EAX*8+0x6e8]`): a String made
  from m_bRecordHistory's bytes. A selected title link whose id is past the new page's last link (a page with fewer
  titles) reaches it. The fix clears the selection.
- Bug fixed: SetUpNameKeyboard copies the whole player name into the 40-byte buffer (c3254, no bound); the name's
  limit is a width in pixels (menu/NewGame), not a length. The fix copies 39 characters.
- Left alone: the arrow keys can select a link index past m_linkCount (a short column's bottom row, the row beside
  it in a shorter column): m_links keeps the previous page's entries there, so the selection becomes a stale or
  empty link (inside the array; Enter then opens what it names). "~ No Entries ~" is centred on x 42.

## 2026-11-13: town/Governor gated whole; town/TownMenu (u007); two bugs under PIRATES_BUGFIX

- SpeakToLeader (c730) against the whole function: 3303 of our instructions against 3712. The shortfall is
  inlining: StopTownDialogSounds (a8020) is inlined at 34 of its 36 sites (three FUN_00489130 each; at four of them,
  e.g. after cfc0 and d25c, FUN_00489130 itself is inlined too: the audio-manager ready test, the remark, the 0x1f
  AudioCommand built, copied (985e0) and posted (a14b0): about 60 instructions a site), the wedding
  music's FUN_00488d90 at e04d, GetRoughDistanceBetweenCities twice. Ours has two boxes more than the original
  (37 against 35) because cl cross-jumped two identical box-and-stop tails (`e824 jmp e260`, `e872 jmp efdf`).
  Every call of the original is accounted for by name and count; nothing untranscribed.
- Bug fixed: the estate box (d85b) is the only one of the governor's 36 boxes not followed by the dialog-sound stop;
  the governor's speech started by GOVERNOR_ANIM_PAYMENT plays on into what follows.
- Settled, left alone: the unaffordable letter (d503) is an explicit `gold >= cost` guard (the offer is not made;
  the prepared text is overwritten); the promotion's `gold >= 0` (d711) is the same test with no cost and only
  differs for negative gold, which none of the gold spends in the written tree produce (not checked in unwritten
  units); rank 0 with favour >= 3 taken to rank 2 in one
  visit (d3bf) is a rule (the letter is free at that favour, the promotion box names the rank reached).
- 4c7328 is not "wedding seen": the town menu (VisitTown, 120bb) leaves the music alone after the leader's visit while
  it is set and clears it then (12245); SpeakToLeader sets it when the wedding music starts. Renamed
  g_bWeddingMusicPlaying.
- u007 is the town menu (VisitTown 10d30) with its card (ShowTownCard 10c50, the 3D backdrop tm_<n>_menu.nif and the
  nation's flag over it), the merchant / shipwright entries, DivideLoot and PushTownScreenState (12710). The
  ShowTownCard argument the menu builds is a bit mask of options not offered (1 the pirate captain at sea, 8 the
  shipwright of a CF_UnkIgnored city, 0x10 the plunder early in the game or voyage).
- Bug fixed: VisitTown's Divide the Plunder, when the player sails on (DivideLoot true), jumps back to restock the
  town (11bd7 `jmp 10f80`) past the option epilogue (12521: Water::SetDetail(saved), the landscape root attached
  again). The next menu then saves the lowered sea detail (1) as the player's and restores that on leaving.
- Audio command 0x22 / 0x23 on 4c732c are AudioSystem::PlaySoundGroup / AudioManager::StopSoundGroup (the queue's
  handlers): the town's ambience by place (9 tavern, 10 merchant, 11 shipwright, 12 a settlement's mayor).
  4e8eff (g_bUnkAudioDisabled) gates them as AudioManager::m_queueDisabled gates the members; it is probably that
  member (4e67b0 + 0x274f), not checked.
- audio/SoundStreams.h includes <mss.h>, whose YES / NO macros broke NiTexture.h in every file that included
  audio/AudioManager.h before an engine header; SoundStreams.h now undefines them.

## 2026-11-13: SceneModel (u083, render/SceneModel)

- The "inline constructor" and the one at baa30 are one constructor. baa30's body is exactly what the inlined sites
  do: refcount 0, vtable 6fd14c, m_pRoot / m_spKfm (+0x64) / m_pLowDetail (+0xbc) zeroed, ms_uiObjects++, then
  Load (bdca0: this ECX, path EAX, flags EBX, the rest on the stack). LTCG inlined it in about 58 functions and
  kept the copy at baa30 for the 21 that call it (prep/u083/functions.tsv; ten functions do both: Dance, 25ad0,
  26f50, 3ffc0, 56b20, 57190, DoShipBattleCore, 85380, 86990, SneakAroundTown). Under the gate (no /GL) one
  declaration cannot match
  both, so render/SceneModel.h keeps both forms with the same body: the inline (path, flags, parent, ...) for
  the inlined sites, the out-of-line (parent, path, ..., flags) for baa30's. Flags is 1 (SMF_BACKGROUND) at
  b9840 and most sites, 0 at the dance / intro cameras. The default constructor (bb500's `new SceneModel`, the
  static arrays) is the same minus Load.
- Flag 0x8000 of SceneModel::m_flags: Animate (bbf50) calls UpdateDownwardPass (+0x48) when it is set, otherwise
  the engine's added visible-only pass (+0x4c, docs/engine_changes.md change 1) and the shadows' nodes. Hence
  SetUnk8000 (c0870) is SetUpdateCulled: the ballroom, the intro's paper, the maroon / prison rooms set it.
- m_magic is 'FIRE' (0x46495245) after Reset and 'AXIS' (0x41584953) after Register; Unload does nothing for
  anything else (a static SceneModel never loaded).
- 326ae8 (g_unkSceneTriple, game/CityEconomy's UnkSceneTriple) is the default light direction, a NiPoint3: Reset
  copies it into +0x6c, and Duel's swapped-in value {0, 0x4504d2c9, 0xc4dc853f} is (0, 2125.2f, -1764.2f) as
  floats. Reset copies it with memcpy until the struct is retyped (duel/Duel.cpp in progress).
- The text-key effect models (g_effectModels, 326af4) count users with the reference count: LoadTextKeyEffects
  IncRefCounts a loaded one (but not the first load), RemoveTextKeyEffects removes it when the count is 2 (the map
  and the lookup) and DecRefCounts otherwise.
- PlayTextKeyEffect hands AddTimedEffect (ab380) the node's world Euler angles (ToEulerAnglesZXY, radians) cast
  to int, in the order X, Z, Y; the other callers pass binary angles (2^32 a turn). Probably a bug (the effects get
  almost no rotation); left alone until ab380 is read.

## 2026-11-13: ui/FxWidgetBase + ui/FxCheckBox (u116); the map's bitmaps and event rows (ui lane)

- The widget coordinate space. The widget manager's constructor (103ca0) makes a GameCamera at (0, -1024, 0) with
  the frustum (-0.5, 0.5, 0.375, -0.375, 921.6, 1536) and a root FxWidget "FullScreen" at SetPosition(-512, -384,
  0); FxWidget::SetPosition(x, y, z) stores the translate (x, z, -y) (107250), GetPosition / GetScreenPosition read
  it back as (x, -z, y). So a widget under the root at (x, y) is at (x, y) of a 1024 x 768 interface. The hit test
  (104310) maps the window pixel (px, py) to ((px / W - 0.5) * 1024, (1 - py / H - 0.5) * 768) with W, H the
  backbuffer's size (renderer slots +0x58 / +0x5c = GetBackbufferWidth / Height) and picks along the ray from the
  camera: resolution-independent, and stretched with the 4:3 frustum like the drawing. Not 640 x 480: those units
  are the HUD's (DrawHudText, g_windowWidth2 / Height2).
- The one place that mixes spaces: FxWidget::IsInScrollClip (107fa0), which the hit test applies to every picked
  widget inside an FxScrollableArea. It compares the pixel position with clip rect + backbuffer size / 2 + the
  content's screen position, which is in interface units centred on the origin; the two agree only at 1024 x 768.
  At other resolutions a scrollable area's hits are clipped against a shifted, unscaled rectangle. The clip rect
  itself starts as (0, W, 0, H) pixels (FxWidget's constructor); what FxScrollableArea (u128) puts there is not
  read yet, so the fix (scale px, py into interface units, or the rect out of them) waits for that unit. Left alone.
- Fixed under PIRATES_BUGFIX: FxWidget's constructor, a failed model load, tests ".dds" at `modelPath + strlen(the
  path passed) - 4` after a .kfm replaced the path with its model's (`LEA EAX,[EDI + EBP*1 - 4]`, EDI the first
  length): past the end of a shorter model path. FxWidget::SaveBinary strips the .kfm's directory with an
  overlapping strcpy (memmove in the fix). FxCheckBox's constructor (106c60) calls SetChecked(0), which compares
  with m_checked before anything set it (CreateObject's checkboxes get it from LoadBinary; the constructed ones
  compare garbage and can play m_sequence[0], also unset): m_checked = 0 first.
- Left alone: FxWidget's constructor returns before positioning, updating and attaching to the parent when the
  model fails to load (the message box is the only sign). SetGeneratedName prints guid.Data4 (an array) with %X: the
  stack address, not the bytes; the name stays unique through Data1..3. FxCheckBox::OnEvent calls the listener
  itself and then FxWidget::OnEvent, which calls it again: a checkbox with a listener reports every event twice
  (the map's filters have none). PostLinkObject ends with an empty loop over the 20 sequences (no body survives).
- CaribbeanMap2 / 4 / 6.bmp (unpacked/Pak4, Pak2): 2048 x 1290, 4096 x 2580, 6144 x 3870, 8 bits, bottom-up:
  645 * zoom rows, not 646. DrawMapImage reads 646 rows from file row `height - top` downward, i.e. image rows
  top - 1 .. top + 644. ShowMap clamps originY to 646 - 646 / zoom, so at the bottom of the map top = 646, 1940,
  3234 and the last 1, 5, 9 rows (zoom 2, 4, 6) come from before the pixel data (palette and header, or a seek to a
  negative offset). Fixed under PIRATES_BUGFIX: start at image row top, read the rows the image has, repeat its last
  row for the rest. The one-row shift alone would have pushed the read one row further out.
- ShowMap's rowTaken[75] (12-unit rows): bounded under PIRATES_BUGFIX (a text whose row is past 75 is not drawn; the
  search for a free row stops at the last one). Identical at the 480-unit interface height; matters once
  PIRATES_MODERN changes g_windowHeight2.
- u114: FxButton::CreateObject (102b10) allocates 0x290 bytes, but every constructor call (b1840 and the others)
  allocates 0x294 and stores m_enabled at +0x290: a button loaded from a .nif has no m_enabled, and the pause menu
  reading it would read past the object. Our CreateObject allocates sizeof(FxButton) (gate: open on 0x290 / 0x294).
  Probably two definitions of the class in the original. FInterface (the image's name, from the profile records
  "FInterface::Render" / "FInterface::Update") replaces the invented FxWidgetLibrary; FInterface::OnMouse asks the
  renderer for the backbuffer size and drops it (the manager's hit test asks again). None of the Fx classes
  overrides the added scene-object virtual (slot 19): all keep NiNode's 13aef0; all override slot 18 with
  FxWidget::UpdateDownwardPass (107a10).

## 2026-11-13: sailing u045 (DrawMapCells, 63cd0); PlaceLandingParty's back-up under PIRATES_BUGFIX

- 63cd0 is one function (the whole plan range 63cd0..65b40 with its two jump tables at 65b00 / 65b20): the map cells
  around the flagship, each cell's DrawMapCellFeatures, and for a city cell its models, labels, fort fire, pirate
  hunter and the town ambience SailingRender reads (a1 audible, a2 near, a3 the fade, initialised 1000 by it).
- cityLocation +8 / +0xc are 32-bit binary angles (pier, fort), not eDirection16 bytes: 63cd0 adds 0x8aaaaaaa to the
  pier heading and passes the fort heading to SafeGetAxisAlignedDistance; InitializeGameData (4220) reads the top byte
  (`movzx` of +0xb, an unsigned `>> 24`) and stores `((dir << 29) - 0x0f000001) & 0xff000000` as a dword. GameState's
  gate lost its two constant differences with the retype.
- city +0x54..+0x85 (field_54 + gap56) is short[25]: the cached ground height of the 5 x 5 building grid, indexed
  (col + 2) * 5 + row + 2; refreshed when -1, every 128 ticks (staggered by city) or under GF_UnkPaused.
- Dead code in 63cd0, left as it is: the grid skips |row| < 2 && col + 1 < 2, so its centre (0, 0), the only place
  that draws the flag there, is never reached; the "moorings" counter (esp+0x54) starts at 0 and is never counted up,
  so the harbour ship branch (model 4609c8 = g_cityModels[4][2], never loaded) never runs.
- The fort fire aims at the flagship's position two speeds ahead plus a random lead along its heading on both axes
  (the y term uses SafeGetAxisAlignedDistance(heading, ...) like the x term); a scatter, left alone.
- PlaceLandingParty (75850): the back-up loop steps member 0 back 15625 hi at a time, counting 15 per step up to 2000,
  then moves the others back by count * 1000 hi (the same distance); the test after it is `cmp ebp, 0xf; jge fail`,
  so any step back fails and the others' move is always 0. Fixed under PIRATES_BUGFIX to fail only at the limit
  (2000), which is what the loop bound and the others' move are written for.

## 2026-11-13: platform lane: Application's rest, render/TimedEffects, render/ShipShaders (u095); bugs under PIRATES_BUGFIX

- GameApp (vtable 70df44) is 0x58 bytes: +0x10 AccessibilityKeys (fcbe0 builds it in g_app's dynamic initialiser
  2bb400), +0x34 the instance mutex, +0x38 the web browser path (f40f0, read from HKCR http\shell\open\command; 2b810
  hands it to ShellExecuteA with http://www.firaxis.com), +0x3c a FileVersion (the four shorts, then the
  FileVersion string at +0x44 and the "%d.%d.%d.%d (...)" text at +0x48: g_versionText is a copy of it). ~GameApp
  (d4cb0) is Quit inlined, then the members in reverse: the two strings, the browser string, CloseHandle on the
  mutex, then the SystemParametersInfo restores, so the mutex and the keys are members with destructors.
- g_buildVersion (4c9e00, char[800]) had no definition: defined in platform/WinMain.cpp. FormatFileTime's one caller
  passes it, empty, so appending is right; not a bug.
- ab380 (AddTimedEffect without a node) forwards its arguments positionally to ab290 with the node 0: the stack
  arguments are model, x, y, z, three angles, the size, the rate, the sound; the duration is in EDX. The SceneModel
  note above (PlayTextKeyEffect) passes the size where it names a rate, and the duration last; its forwarder in
  render/TimedEffects.h keeps that order until render/SceneModel.cpp calls AddTimedEffect.
- TimedEffect +8 is a node (AnimateTimedEffects, ab440, places the effect under its world transform); the "key" the
  removal functions compare is that node. TimedEffectList is NiTPointerList<TimedEffect*> plus an override time, not
  a derived class (only the list's vtable 70bffc is stored; the object is static data: LTCG folded the constructor).
- Bugs fixed under PIRATES_BUGFIX:
  - UpdateScreenFlash (ab9e0) deletes the capture and the captured-scene quad at the end of a flash but not the white
    quad (+0x14); StartScreenFlash makes a new one over it each time. Fixed: deleted with the other.
  - BinkMovie::ShowFrame (abf10), unstretched path: GetBackBuffer's reference is not released when LockRect fails.
  - QueueTimedEffectState (ab0d0) reads stateDurationsMs[stateCount - 1], index -1 when no state is queued
    (states[2] read as a float; never -1.0f, so the fix changes nothing in practice).
- Left alone: when QueueTimedEffectState's queue is full it drops the
  first state and then writes at stateCount - 1, replacing the last queued state rather than appending (may be
  meant). UpdateTimedEffects (ab530) handles a NULL model and then writes through the NULL it placed; every caller
  passes a model.

## 2026-11-13: core/BackgroundLoader (u124): FFileBackgroundLoader and its file loaders; three bugs under PIRATES_BUGFIX

- The image names the classes in its messages: `FFileBackgroundLoader` (118450..119e10, vtable 3119f8, 0x70 bytes:
  Thread 0x34, Mutex +0x34, NiTPointerList<BackgroundContext*> queue +0x3c, factory +0x4c, NiTPointerMap<void*,
  BackgroundContext*> +0x50, NiTPointerMap<void*, void*> buffer -> allocation +0x60), `FFileLoader` (vtable 31202c,
  0x48: path, buffer, AssetStream +0xc, length +0x3c, state +0x40, handed-out flag +0x44), `FBMPLoader` (312014,
  0x54), `FTGALoader` (311ffc, 0x5c), `FNIFLoader` (311fe4, 0x50). The terrain lane's 0x70 boundary for the stream
  controller is right. The loader factory (vtable 311860, one slot, 1192d0; 4 bytes) is made by the controller's
  constructor (118104) and passed to 118450; 111ef5 and 113ee7 / 113e77 make other one-slot factories (31185c,
  311864, terrain lane). A context (0x40) is a struct without vtable: queued / loaded flags, NiTArray<FFileLoader*>,
  NiTArray<char*> of _strdup'd paths, a Mutex, the key.
- Loader slot 4 (what CopyBuffer records to free for the buffer it hands out) is a folded one-instruction body
  outside the band: 1dbd60 (`mov eax, [ecx+8]`, m_buffer) for the file / BMP / TGA loaders, 1cce30 (`[ecx+0x48]`,
  the root node) for the NIF loader. FTGALoader::OnLoaded (11a280) and ~FBMPLoader (11a650) are not functions on
  record (the corpus shows 11a280 as unreached code of 11a210); both written, 11a650 claimed.
- Bugs fixed under PIRATES_BUGFIX:
  - CopyBuffer (1198f0) tests `index <= m_loaders.size` (`cmp [edi+0x10], esi; jc`), so the index one past the
    last loader reads m_pBase[size], past the array when it is full. GetLoader (119580) tests `size > index`.
  - FFileLoader::Load (119110): a failed or throwing Read returns without ReleaseMutex on the load mutex (327060);
    the loader thread keeps owning it, and any other thread's load (GetBuffer's "Attempting load") then waits on it
    for good. The fix releases it on both error paths.
  - ~FFileLoader (11a540) frees the buffer, made with operator new[] (133c9d), with scalar operator delete (1f08d6).
- Left alone: DestroyBuffer (119a90) frees whatever the loader handed out with scalar operator delete, the char
  buffers (new[]) and the NIF loader's root node alike (no destructor runs for the node). The map holds both kinds;
  a fix needs the loader's own release, not a different delete.

## 2026-11-13: audio u130, AudioSystem (127000..129b00)

- **Layout.** The class is 4-aligned in the original: the vtable pointer at 0, the driver at +4, and a 64-bit
  counter (ADD / ADC, AllocSoundMemory 129b00) at +0x290 behind a 4-byte gap. cl gives a class with an `__int64`
  member 8-byte alignment and pads the vtable pointer to 8, which moved every member by 4; `audio/AudioSystem.h`
  packs the class to 4 (`#pragma pack(push, 4)`), the offsets are in `checks/layout/Audio.cpp`.
- **The "pools" at 8ed51c / 8ed54c / 8ed56c are globals, not members.** They lie right after g_audioSystem
  (4ecd78 + 0x7a4 ...) but the slots reach them by absolute address, never through `this`; the earlier reading that
  slot 9 uses +0x7d4 was this. 8ed53c between them is a `std::list<std::string>` (Shutdown clears it, 130090).
- **The driver at +4 is the object u076 named g_pAudioDriver (4ecd7c).** It is AudioSystem::m_driver; the movie
  code now reads it there. Its slots 7 and 8 are AIL_set_3D_rolloff_factor and AIL_set_3D_doppler_factor (12dc30,
  12dc50), which names the system's slots 8 and 22 / 23; its slots 0 / 1 open and close the 3D provider with the
  settings' +8 (m_use3D).
- **CreateSound2D / 3D / SoundData (1293c0, 129400, 129660) are one function each with 1293e0 / 129420 /
  129680**: the slot tests IsInitialised and jumps into the aligned second half. The gate sees only the first half,
  so the three stay open on the pool call and global; behaviour is the same.
- **Bugs fixed under PIRATES_BUGFIX:**
  - LoadContext (127f40) adds the context's bit to the loaded mask (`+=`). A context loaded twice would carry into
    the next bit: the mask then misses the context, ReleaseSoundData marks that context's static sounds for unloading,
    and once freed they no longer play (AcquireSoundData does not reload static data). The fix ORs the bit. Latent
    as far as the callers read so far go: PushScene / PopScene unload down to the generic context before loading,
    no scene maps to the generic context, and the career screen's extra context (0x17) differs from its scene's (21);
    so the fix changes nothing on the paths known today.
  - PlayScript2D (1281c0) and PlayScript3D (1285f0) bound the script with `script > count`; script == count reads
    the row after the table. The fix is `>=` (as u071 did for LoadDanceCues).
- **Left alone:** PlayScript2D / 3D take a sound from the pool before the bounds test and do not return it when the
  script is out of range or the sound's Init fails (a pool slot leaks; the pool grows when empty). PlaySoundFile3D
  opens the raw name and ignores FindSoundFile's result and Open's return (PlaySoundFile2D uses and checks both).
  LoadContext copies each file name into a 128-byte local nobody reads (kept: it is in the instructions).
- **The sound classes (pushback on u069's note).** u069 concluded from the destructors restoring 313268 that there is
  no class between Sound and Sound2D / Sound3D. That does not follow: an intermediate class's vtable store in a
  destructor is dead (overwritten by the base's) and cl drops it. The audio queue calls the same slots on a
  `Sound**` that holds either kind (ResumeQueuedSound), which is what a shared intermediate class gives. u133 should
  decide from the slot contents (do 313280 and 3133c8 agree on what slots 6..48 do?), not from the destructors.

## 2026-11-13: fx lane, u126 render/FEntity and core/Profiler

- **327b28 is NiGeometryGroupManager::ms_pkManager**, not a font object (u050's `g_pUnkFontSource`, ui/FFont.h).
  FMesh calls its +0x18 with (group, NiGeometryData*, 0, 0) and its +0x24 with (data, 0) returning a bool: with
  MSVC's reverse ordering of overloads those are the NiGeometryData overloads of AddObjectToGroup and
  RemoveObjectFromGroup (slots 6 and 9 of the SDK class). Its "Unk1(2, 0)" (slot 1) is CreateGroup, so a font's
  +0x64 is an NiGeometryGroup*. The renderer's initialisation makes another group the same way into 4cad5c
  (`g_pMeshGeometryGroup`, render/FEntity.h). Not changed in ui/FFont.h: its callers (menu/PauseMenu, menu/NewGame,
  platform/WinMain) are in progress.
- **31778c is copied as 16 bytes (0, 0, 0, 1)** by FEntity's constructor, so it is NiColorA::BLACK; u102's names row
  calls it NiColor::BLACK (the first 12 bytes agree, so both readings give the same values).
- **Bugs fixed under PIRATES_BUGFIX:**
  - FEntity's saved material colours (120bd0) are allocated with `operator new[]` (133c9d) and freed with scalar
    `operator delete` (1f08d6) in Init (120490) and the destructor (1203b0). Harmless with this CRT for a type
    without a destructor; the fix uses `delete[]`.
  - Profiler::Destroy (120050) deletes the profiler and leaves the pointer: the next profiled section (any
    `Profiler::Get()` after the renderer's shutdown) would use freed memory. The fix clears it.
- **Left alone:** FEntity::Init does not empty the light list (+0x54) before CollectLights, so an entity re-initialised
  with another mesh keeps raw pointers to the old clone's lights (freed when the old root goes). Nothing read so far
  reads the list; whoever does (u127's range?) decides whether it is a bug. FEntity's destructor calls ReleaseRoot,
  which dereferences the root, so an FEntity never initialised cannot be deleted; and m_pMesh is not set by the
  constructor. The renderer always loads right after constructing.

## 2026-11-13: fx lane, u115 render/FAnimation

- **Bugs fixed under PIRATES_BUGFIX:**
  - FAnimation::StopAll (105920) fetches the .kfm's event codes and then calls Stop with the loop index
    (`mov ecx, esi`), not with `codes[i]`. It stops everything only when the codes are 0..n-1 (the widgets' .kfm
    files may well be numbered so; not checked). The fix stops `codes[i]`.
  - FAnimation::ReleaseCaches (104c40, renderer shutdown) reports each .kf still in the sequence cache and then
    `delete`s it (`call [vtable]` with 1) while the cache's NiPointer and the loop's own still hold it: the loop's
    release and the cache's deletion then touch freed memory (and can free it twice). Only with leaked sequences at
    shutdown. The fix leaves the freeing to the references.
- **Left alone:** FAnimation::ReleaseCachedSequences (104fa0) calls DecRefCount on a cached sequence whose count is
  not 2, besides the release of its own reference: one reference fewer than holders for every unloading animation
  whose .kf another animation still uses. Whether a matching extra reference is taken elsewhere (LoadSequences hands
  the cache map a smart pointer by value) was not traced; a fix needs that first.
- **Calls to engine functions Gamebryo 1.2.2 lacks** (for the port), 12 sites: `NiKFMTool::GetEventCodes` (104fcb,
  1054be, 105945), `GetTransType` (106282), `GetTransDuration` (106297), `GetNumTransTextKeyPairs` (1057c4,
  1062b0), `GetTransTextKeyPair` (1057ed, 1062d1), `StreamFile` (1053fe); `NiControllerManager::SetGlobalTransform`
  (10548d); `NiTimeController::FindHighestPriority` (106b4b). checks/lanes/fx.md says what each is used for.

## 2026-11-13: scenemodel lane (u084): PlayTextKeyEffect's angles under PIRATES_BUGFIX

- **The ab380 call in PlayTextKeyEffect (b9c20) was already right** against the listing (b9ea9..b9f00) and the
  callee (ab380 forwards to ab290 with the duration in EDX): stack (model, x, y, z, angle, angle, angle, size, 100,
  -1), duration m_duration * 1000 in EDX. The `FUN_004ab380` forwarder in render/TimedEffects.h (rate / sound /
  duration order) had no callers; removed.
- **Bug, fixed under PIRATES_BUGFIX:** the three angles are `ToEulerAnglesZXY`'s radians cast to int, pushed X, Z, Y.
  The effect is drawn by FUN_004bbc10, which builds `MakeEulerRotation(H(a0), H(a1), H(a2))` with H = binary angle
  (2^32 a turn) to radians. MakeEulerRotation (dadc0, read in u097's decomp) is Gamebryo's Rz(a0) Rx(a1) Ry(a2)
  (m21 = -sin a1, m01 = cos a1 sin a0, m20 = sin a2 cos a1: the clockwise convention of NiMatrix3::Make?Rotation), the
  same product ToEulerAnglesZXY decomposes. So a radian value as a binary angle is under 1e-9 of a turn: the effects a
  text key plays at a node (mast break, ship explosion, ...) never turn with the node. The fix passes the binary
  angles in the order Z, X, Y. **This changes how those effects are oriented** in the modern build (they now take the
  node's world rotation); whether the effect assets were authored for the unrotated case is not known.

## 2026-11-13: menu lane, u081 / u082 / u080 (menu/OptionsMenu, menu/LoadSaveMenu)

- **The options page's resolutions are 4:3 only.** BuildModeList (b2df0) lists the NiDX9Renderer's adapter modes
  (its NiDX9AdapterDesc's mode list, one ModeDesc per size and format) that are D3DFMT_X8R8G8B8, at least 640 wide and
  with `height * 100 / width == 75` in unsigned integer arithmetic: 640x480, 800x600, 1024x768, 1152x864, 1280x960,
  1400x1050, 1600x1200, 1920x1440 and so on; 1280x1024 (80), 16:10 (62) and 16:9 (56) never appear. The list is made
  each time the options page opens (InitOptionsPage, b3590, from RunOptionsPage's entry) and freed when it closes,
  not once at start-up. The resolution row is a slider of count - 1 steps; the step matching g_windowWidth /
  g_windowHeight is selected (none matches a window size outside the list: the slider then stays at step 0 and the
  applied mode index keeps its old value). Letting go of the slider on another mode calls SetResolution(width,
  height) after a message box and keeps it only when "Yes" is answered within 10 seconds.
- **Bugs fixed under PIRATES_BUGFIX:**
  - RunOptionsPage (b4760) frees the mode table with scalar `operator delete` (1f08d6); BuildModeList made it with
    `operator new[]` (133c9d). Harmless for a POD array with this CRT; the fix uses `delete[]`.
  - ShowOptionRows (b3640) calls the widget's SetEnabled(false) (vtable +0x88) for every shown row that is a check
    box or IsOptionDisabled, without testing for a widget: rows 14 (3D sound driver) and 18 (sails and flags) have
    none, so the audio list without a usable 3D provider, or the main list without custom sails or flags, calls
    through NULL. The fix skips rows without a widget.
  - RunLoadGamePage (b6070) skips empty slots with `cursor <= 19 && !slots[cursor].used`: for the Cancel line (19)
    it reads the byte past the 19 slots (the start of the sprintf buffer that follows them on the stack). The cursor
    ends on Cancel either way; the fix stops at 19 without the read.
- **Left alone:** RunOptionsPage applies every row's widget (ApplyOptionRows over the whole list) once per row drawn,
  so each frame applies the list as many times as it has rows; harmless repetition. The save page lists slot 15 by
  its save name even when it is empty (the others say "Empty Slot"). The load page's confirmation box is placed at
  `g_windowHeight2 / 4 | 1` where every other box uses `/ 4 + 1`. ApplyOptionRows' resolution box has two identical
  argument computations behind a test of the pause menu's m_open (one branch in the source is likely).
- **Quit from the options page** saves the game as "quit" when the Files tab is enabled; otherwise it copies the last
  automatic save ("arrival" or "battle", by 3226f0, now commented in game/GameGlobals.h with eAutoSave) to "quit".

## 2026-11-13: the trade screen (u099 town/TradeScreen, with dfec0..e08cf from u100's range)

- **What it is:** `TradeScreen` (0xe8 bytes, the IDA database's `shopData`) is new'ed by VisitMerchant and by
  ShowCapturedLootScreen; its constructor (dcf20) opens and runs the screen and copies stock / prices back, its
  destructor (dd090) closes it. Buttons are FxWidgets (23 slots; buy 0..5, sell 6..11, keep / sink check boxes 20 /
  21), the listener is a 12-byte FxWidgetListener (vtable 70f1bc). The tooltip is an FxText (vtable 711048,
  ctor 114090 in u122's range; ui/FxText.h). Mode 2 / 3 (plunder backdrops PS_SHIP / PS_RAMPARTS) are never passed.
- **FxButton is 0x290 bytes:** the trade screen's buttons are `new(0x290)` with FxButton's vtable 7116a0; the pause
  menu's are `new(0x294)` with the same vtable and a bool at +0x290 (AddPauseMenuButton, b1840). The pause menu's is
  a subclass that adds `m_enabled` (vtables folded by the linker). ui/FxWidgets.h still gives FxButton the bool, so
  CreateTradeButton allocates 0x294.
- **Bugs fixed under PIRATES_BUGFIX:**
  - Draw (de1e0) sizes the highlight bar of rows 18 / 19 from `+0xd4 + (row - 18) * 4`: row 19 ("Take All!", width
    at +0xd0) reads "Keep her"'s width (+0xd8), which only a prize sets; the constructor never initialises +0xd4..
    +0xdc, so looting without a prize draws Take All's bar at a garbage width. Row 21 ("Sink her", +0xdc) also reads
    +0xd8. The fix uses each label's own width.
  - NextRow (e01e0): down from the cannons row in loot mode with nothing to take goes to `(prize == -1) + 20`, i.e.
    row 21 (the sink check box) when there is no prize. Enter there posts key 0x215, SetKeepPrize (e00d0), which
    dereferences the missing check box (button 20 is NULL: `[0 + 0x290]`). The up direction and the Take All row
    already go to the food row without a prize; the fix does the same.
  - IsFleetSpeedReduced (e0460): each fleet ship's crew capacity is `g_shipTypes[g_ships[prize].type].maxCrew` (the
    prize's type, [EBP + 0x54], in all four unrolled copies) while the triple hammocks test reads that ship's own
    upgrades. The fix uses the ship's own type.
- **Left alone:** the button-name table (3263d0) misses a comma after "TRADE_BUTTON_TO_TRADER_CANNON", so names from
  slot 12 on are the next slot's (names are only registered); IsFleetSpeedReduced's redistribution loop runs
  `-spare` times right after returning when spare < 0 (never runs; it would decrement `crew[nShips]`); its overflow
  `extra = crew - capacity` replaces rather than adds; DumpCargoToFit (e0700) loops forever if nothing can be given
  back while the holds are over (loot prices are 0, so not reached in practice); GetSellAllValue counts goods 2..5
  only when the luxuries' price is non-zero; the constructor awards a loot's gold from the caller's stock[0] (and
  zeroes it) but keeps it in m_stock[0], which is copied back to the caller at the end. Nothing here touches the
  monthly shop stock (the "third"): VisitMerchant applies the screen's stock deltas to the city.

## 2026-11-13: land lane, u023 land/LandBattleLoop (was LandBattleInput) and u075 land/LandBattleGrid

- **Bugs fixed under PIRATES_BUGFIX:**
  - RunLandBattle (38e30), key 'a' (advance): the case reads `g_landUnits[activeSide][selected].facing` before the
    order's `selected != -1` test (`39405`), so with no unit selected it reads `g_landUnits[0][-1]`, the 0x14c bytes
    before the array. The value is thrown away by the test; the fix leaves the case when nothing is selected.
  - LandGroundDecals::Build (a97f0): the per-cell clear of the layer's "shown" bit goes through a pointer that steps
    `0x22` bytes per column and not at all per row (`0a9a69`: `[ESP + 0x2c]`, advanced only at `0a9cd9`), i.e.
    `m_cellLayers[x][x]`, the diagonal, for every y; the set that follows uses the walking pointer (`[x][y]`). The
    diagonal cells x < 15 end with the bit clear while their squares are built and visible. SetUpLandGround turns
    every move / attack square on and off after Build, which brings the bits of the layers SetCell is used on back
    in line, so nothing visible changes. The fix clears `[x][y]`.
  - Build: MakeCellPositions / MakeCellUVs allocate with `operator new[]` (133c9d); Build frees the three arrays with
    the scalar `operator delete` (1f08d6). Harmless for these PODs with this CRT (as Water::RenderReflection); the fix
    uses `delete[]`.
- **Not bugs / left alone:** RunLandBattle returns its duelOutcome with `enemyCrew` uninitialised (copied from a stack
  slot nothing writes); both callers read only wonLost and playerCrew. The Shift key adds 0x8000000 to every key but
  'P', 'W', 'Q', '!', 'T' and to no key (0), which matches no case. The edge scrolling compares kCursorX / kCursorY
  (the interface's units) with g_windowWidth2 / g_windowHeight2 - 3 and moves the camera's y with the cursor's x (the
  battle camera looks along x). OpenLandBattleScene's music is script 0xa5 through an inlined PlayMusic.
- **Engine code in u075's range** (not transcribed): aad20 NiTexturingProperty::SetBaseFilterMode (this in EDI, mode
  in EBX); aae40 / aae80 / aaee0 the GetRTTI of NiVertexColorProperty / NiZBufferProperty / NiAlphaProperty; aae50 /
  aae90 their Type() (9, 11); aaec0 a shared scalar deleting destructor of NiObjectNET-derived classes with trivial
  destructors (19 callers); aaef0 a `return 0` virtual (NiGeometryData::GetBlockAllocationSize's slot neighbour).
- ScreenToWorld (ae900, HudDraw) takes a fifth argument in EDI, the height out (u078's reading): the land battle
  passes a local's address (the scene is picked first), the sea battle and u044 NULL.

## 2026-11-13: hud lane, u078 render/HudDraw: three bugs under PIRATES_BUGFIX

- **SetNumLock (b0560), Windows 9x branch:** turning Num Lock off does `keys[VK_NUMLOCK] &= 1` (`AND AL,1` at b05b7),
  which keeps the toggle bit it means to clear (and clears the down bit); turning on ORs 1. The fix clears bit 0.
- **SetNumLock, the SendInput branch:** the two INPUT records' `time` and `dwExtraInfo` are never written (only type,
  wVk, wScan and dwFlags are stored, b05d3..b060a); a nonzero `time` is taken as the event's timestamp. The fix zeroes
  the records first. Left alone: it sends `!on + 1` events, so switching on sends the key-down only.
- **RefreshPlayerSkin (af760):** the "ship_playercolor_*" texture is compared with PlayerColorTex (4e8fb0) and then
  replaced by PlayerFlagTex (`MOV ECX,[0x8e8fb4]` at af7a8): the colour part would get the flag. The fix sets
  PlayerColorTex. No code stores 4e8fb0 (its only references are af760 and af8c0), so the branch does not run in the
  shipped game.
- Left alone: SimplifyForSlowMachine (afd20) reads the root's texturing property without the NULL test it makes for
  the node part; the character models it is given are loaded. StripEnvironmentMaps (afb90) reads the geometry's
  texturing property without a NULL test (env-mapped geometry has one). RefreshPlayerSkin reads the sail emblems'
  decal map 0 without a NULL test. DrawHudText sets the rotation twice for a cached text with an angle.

## 2026-11-13: render/Renderer (u113): the renderer set-up, widescreen and alt-tab facts, one bug

- Fixed under PIRATES_BUGFIX: GetSupportedShaderVersions (1002f0), with no device yet, loads D3D9.dll, makes an
  IDirect3D9 with Direct3DCreate9(32), reads adapter 0's caps and frees the library without releasing the object
  (no `call [eax+8]` on that path; ChooseDeviceDesc 1009f0, which does the same, releases it on every path). The fix
  releases it before FreeLibrary. Callers before the renderer exists: AreShadersSupported from LoadConfigFile.
- The device (CreateRenderer 100080 -> NiDX9Renderer::Create, 14 arguments): back buffer width x height as given
  (Config.ini's window size, any aspect), USE_STENCIL | USE_MULTITHREADED, plus USE_FULLSCREEN when full screen;
  adapter 0 (the argument is 0 for a window, else 1 + adapter); device window = focus window = hWnd; DEVDESC_HAL_HWVERTEX
  when adapter 0 has D3DDEVCAPS_HWTRANSFORMANDLIGHT, else DEVDESC_HAL_SWVERTEX (six Intel device ids are listed but
  get software vertex processing like any other adapter without T&L); X8R8G8B8 back buffer, D24S8 depth; PRESENT_
  INTERVAL_ONE (vsync); SWAPEFFECT_DISCARD; FBMODE_LOCKABLE (InitEngine passes true); 2 back buffers; REFRESHRATE_
  DEFAULT. No mode enumeration in u113: the options screen's 4:3 filter (BuildModeList b2df0, u080) reads the
  engine's adapter mode list (renderer +0x280, NiDX9AdapterDesc). No TestCooperativeLevel / Reset in u113.
- GameCamera (ff360) gives every game camera a frustum from a field of view across the frustum's diagonal and a fixed
  4:3 aspect: SetCameraFov(fov, 4/3) (ff510) splits tan(fov / 2) by atan(3/4) into half-width 0.8 tan, half-height
  0.6 tan. 45 degrees gives 36.7 by 27.9 degrees. The eight other SetCameraFov callers pass `g_bWidescreen ? 16/9 :
  4/3`; g_bWidescreen (4cac36) is in .bss and no instruction in .text stores it (all nine references are reads), so
  the 16:9 path is dormant in the shipped game.
- No game code in u113 touches the engine's changed layouts (NiDX9Renderer past 0x604, the texture manager's flag,
  NiGeometryBufferData +0x30). It reads NiDX9Renderer::m_pkD3DDevice9 (+0x60, unchanged) through
  NiRenderer::ms_pkRenderer (327c30, not g_spRenderer 4ea08c, which u063's names row had), and
  NiDX9SourceTextureData::m_uiFormattedSize (+0x50, protected in the SDK) in ListSourceTextures; LoadNif and
  BackgroundLoadOnExit decrement a node's reference count without the delete test. Both are in render/EngineExtras.h.
  No +0x4c call in the range; the shifted scene-object slots it uses are NiNode::DetachChild (+0x74 in 100f02, 101d62,
  101ee2) and NiCamera::Click (+0x70 in 101130), called by name.

## 2026-11-13: duel lane, u011 Duel (1b1d0) complete; one bug, one candidate left

- Fixed under PIRATES_BUGFIX: Duel's HUD without crews (the names under the advantage bar) keeps the opponent's name left of the screen's
  middle with `if (x + width > w / 2 - 8) x = w / 2 - width + 8`: the test bounds the name's right edge at 8 left of
  the middle, the correction puts it 8 across, under the player's name (whose clamp is `x = w / 2 + 8`). The fix
  uses `- 8`. Cosmetic.
- Not fixed, for a decision: at contact (20ce1..20dc5) the defender's riposte turns into the hit 0x31 against lunge 1
  only with `g_difficulty != 0` (20d24) and into 0x30 against lunge 7 only with `g_difficulty == 0` (20d93), plus the
  deck checks the queued conversion (2006b) uses. The queued conversion that is the player's only way into moves 3 /
  5 needs `g_difficulty != 0` for both, so the player's riposte against lunge 7 can never turn at contact; the AI's
  (which picks 3 / 5 at any difficulty) turns against lunge 7 only at the lowest difficulty and against lunge 1 only
  above it. One of the two tests is almost certainly reversed (probably the `== 0`), but which one was meant is not
  provable from the code and either fix changes play.
- Duel's result is the crews' fight / push-back variable (1 won, -1 lost, 0 none): pOutcome->wonLost is stored from
  it at 24c2b, after the destructors (the original returns the struct by value; ours stores before them).
- Camera: the decks and the tavern pose the camera model's "Camera All" animations (0x4b0.. by the view's deck
  position, eased by a seventh a frame); the fountain and the ramparts orbit (OrbitCameraAlt) with the heading eased
  by StepTurnRate; g_duelUnk70 != -1 is a 360-degree turn round the fighters (2 or 4 degrees a frame) during which
  both fighters run at speed 1.

## 2026-11-13: screens lane, u025..u028 (the pause menu's log, fleet and career pages, GetFamePoints)

- The log page (3cde0) takes six arguments at both callers (the pause menu and ShowMap) and reads five: the sixth
  (ShowMap's fading colour) is passed and never read, here or in ShowLogbookPage (3ca20), which gets the other four
  after a 0 backdrop.
- The career page (3ffc0) replays achievements on a click: the promotion (BeginTownScene with the rank and the city's
  nation set to the clicked ones and put back after), Montalban's and the pirates' duels (FUN_00425ad0, the duel's
  win scene, with stages built as Duel builds them), the rescue, the dig, the wedding, the lost city. The pirate and
  treasure replays pick the pirate from the region under the cursor (the last hover), not from the input.
  A click on a rank region with the nation's rank below 2 plays sound 3 and leaves the page (`break` out of the page
  loop, 438f1); the regions exist only for ranks 2 and up, so it cannot happen. Left alone.
- The career page's romance loop and GetFamePoints look at the 44 major cities only; the wealth points are worked out
  again for every city in the career page (the loop over the worth sits inside the loop over the cities), with the
  same result as GetFamePoints' single pass.
- A dead loop at the career page's start (400a3..400be) computes a level from the crew's morale and drops it.
- The fleet page's keys: Enter, '.' and 'r' act on the selected ship as its three buttons do, but 'r' does not work
  on the flagship (selected < 1) although its rename button does; Down plays menu sound 5, Up the highlight sound.

## 2026-11-13: terrain u106 (terrain/TerrainShader): bugs, the packer map's key, RegisterPackingFunction

- **Fixed (PIRATES_BUGFIX), efcf0 FadingShaderCell::CreateGeometry**: the blend layers BuildLayers (ee9c0) makes with
  array new (133c9d, the same allocator the function's NiPoint3 arrays come from, which it frees with 1f08dc) are
  freed with scalar operator delete (1f08d6). Harmless with this CRT (float arrays carry no cookie); the fix uses
  delete[].
- **Fixed (PIRATES_BUGFIX), ee650 FadingFixedFunctionCell::AddQuad**: a quad collects at most five surface types over
  its four corners. A sixth falls through to the store with the type slot and the sample index left from the last
  type stored (ee7b3: EBX = [esp+0x30], EDI unchanged): at a new corner that writes this corner's weight at the old
  sample index into the old type's slot. The fix leaves the sixth type out.
- **The packer map is keyed by vertex arrays, not normals.** NiObject is 12 bytes in the SDK (compiled probe), so
  NiGeometryData's m_pkVertex is at +0x20 and m_pkNormal at +0x24; the image's PackEntry (1c7e30) passes [data+0x20]
  for SHADERPARAM_NI_POSITION and [data+0x24] for NI_NORMAL. ea8f0 (removal), efcc0 (insertion) and ef100 (lookup when
  m_eInput is POSITION) all use +0x20. u105's `g_pLandscapeByNormals` / `GetNormals()` is now
  `g_pLandscapeByVertices` / `GetVertices()`.
- **RegisterPackingFunction is in the 1.1.2 eval SDK**, header and library: `NiD3DShaderDeclaration.h` declares it and
  `Lib/VC71/ReleaseLib/NiDX9Renderer.lib` defines `?RegisterPackingFunction@NiD3DShaderDeclaration@@SAP6AIAAVPackingParameters@1@@ZW4ShaderParameterType@1@IP6AI0@Z@Z`
  (its first linker member lists it). docs/engine_changes.md change 8 says the SDK lacks it; what differs in the image
  is the InitializePackingFunctions call at its start (not checked against the SDK body). Only the m_eInput member is
  missing from both SDKs.
- Oddities left: ef100 divides a position's x by the landscape's Y scale (+0x88) and y by its X scale (+0x84);
  efcf0 reads the shader choice's _UC flag (+0x10c) before testing the choice for NULL, and would read past a base
  TerrainShaderChoice (0x10c bytes) made by ShaderCell::CreateGeometry (11cf40); in the fading path CreateTerrainShaders
  has always made the _UC one first. ee9c0 opens a new blend layer for every four types without a limit; past ten
  layers there is no TTerrain shader and the attach fails.

## 2026-11-13: u060, the game's audio calls (audio/GameAudio) and how often they are inlined

- 88840..89210 are wrappers over g_audioManager: test the audio system (virtual slot 6), remark "The audio manager has
  not been properly initialized yet" with a stray 0 vararg, then queue (the member inlined for 9, 0xb, 0x14, 0x19,
  0x1a, 0x24; called for PlaySound3D 9f930, PlayOrResume3D 9fb80, PlayMusic a0560, PlayMusicIfIdle a08b0; a direct
  post for 0x15, 0x1e..0x21, which have no member).
- 888e0's arguments: script, volume, pan on the stack with fadeIn as the fourth stack slot; unk4 in ECX, unk5 in ESI,
  the handle in EAX (DoShipBattleCore 7c212: ESI = FUN_004a6680(type), ECX = -1, pushes 0x4e, 0x50, -1, -1.0f). Its
  remark "%d, %d, %d, %d, %p, %f, %d" prints script, volume, pan, unk4, handle, fadeIn, unk5: the order taken.
- 0x1e / 0x1f vs 0x20 / 0x21: the dispatcher's cases are the same code (slot 23, Stop(true), on Sound2D 130e30 and
  Sound3D 132530 alike), but a24b0 and a29c0 pass 8c8238 / 8c822c (2D) to 890c0 / 89130 and 8c824c..8c8264 (the reef
  and other 3D sounds) to 891a0 / 89210: 2D and 3D variants.
- Inlining counts (calls.tsv and a byte scan for the post's `mov [esp+x], 0x1f`): 89130 has 225 call sites in 41
  functions and at most 9 inline copies; StopTownDialogSounds (a8020) has 8 call sites in 3 functions and is inline at
  34 of SpeakToLeader's 36; 88d90 has 14 call sites in 8 functions (inline at VisitTown's nine, PlayMusic inlined
  into those too: a0560's only callers are 88d90 and the dispatcher); 88df0 has 2. So StopTownDialogSounds,
  QueuePlayMusic, QueuePlayMusicIfIdle are inline in the header and ReleaseSound2D is not.
- game/CityQueries.cpp passed 0x3f800000 as the fade (a float parameter): ours faded over 1065353216 s; now 1.0f.

## 2026-11-13: gamesound lane, u072 (audio/AudioControl): the scene music, the sailing and sneak sounds

- a2d50 `UpdateSailingSounds(model, shipSpeed)` (two stack arguments; the decompiler's leading float10 is not one,
  game/MonthlyUpdate passed a 0.0 for it): the listener position and direction are locals set only when the model and
  g_spCamera are not NULL, then read unconditionally by the surf (GetSurfDistance), the ship wind and script 0x16.
  Fixed under PIRATES_BUGFIX (zero-initialised). Every caller seen (u041, u043, MonthlyUpdate) passes a model.
- 0x7260b8 is an int global (22000), not a constant: the ship wind's seek offset is (int)(it * speed) - 22000.
- 0x70bd54 is a table of three {index, script, unk} rows ({0, 55, 1}, {1, 56, 1}, {2, 57, 1}) posted with command
  0x17 (the music player's m_unk18 / m_unk1C) when the sneak game starts and cleared (0x18) when it ends.
- "PlayerX" / "PlayerY" in the listings (414304 / 414308) are g_ships[0].xPosHi / yPosHi.
- Command 0x29 (AudioManager::SetSound2DPitch) is posted with what is plainly a volume: 0.0 after starting the wind
  and the surf, then the surf's level (percent * 0.01) from GetSurfDistance; 0x30 (SeekSound3DWithPitch) likewise
  with the speed level 0.25..1. The slot the dispatcher calls may be the sound's volume, not its pitch (the audio
  lane's sound classes decide).
- Left alone: StartPirateHunterMusic (a3b20) places sound 0x1a at the hunter's xPosHi / yPosHi as they are, where
  every other 3D position is hi / 1000; the timers g_surfTimer, g_sneakGuardTimer, g_sneakMusicTimer add
  GetElapsedTimeMs() (ms since its first call) each frame as if it were a frame time, so they pass their limits on
  the next frame.

## 2026-11-13: scene lane, the wedding / lost city (u034's 4f150, 4fa40), u057 scene/CrewModels

- **CreateCrewModel (82a00) reads past g_bCrewModelHasPirateNation.** The table (325fd8) has 8 entries, by kind 0..7;
  the foreigner (kind 8) and the annoying captain (kind 9) index 325fe0 / 325fe1, which hold 0 in the image, so both
  are clamped to the colonial nations (there is no cpt_grd_p_tavern.kfm). Fixed under PIRATES_BUGFIX (kinds past the
  table count as having no pirate model), which keeps the image's result without depending on what follows the table.
- **DrawTownScene (84bd0) clears the wrong slot of the static character table.** When a cue's step animation has no
  length, it stores 0 to g_townSceneCharacters[ch].animations[0] (085030: `[character * 0x40 + 0x325878]`) and then
  measures animations[cue.animation] again (085036), which the store did not touch; the study's closing step two
  blocks later clears animations[cue.animation] with the same intent. The store wipes the character's step-0
  animation for the rest of the session. Fixed under PIRATES_BUGFIX (the cue's own step).
- Settled, not bugs: BeginPlunderScene's `"sefd"[specialist]` for the surrendering captain: both callers
  (battle/BattleCannon, battle/ShipBattleCore) pass the nation only when it is below NAT_Pirate. CreateMayorModel's
  `"sefd"[nation]` is reached from CreateCrewModel with the nation clamped to 0..3 (kind 5 has no pirate model).
- Left alone, oddities of the crewman tables (81560): in s_tavernTextures and s_dividePlunderTextures every second
  model's plain texture is spelt "crew_N_dds" (crew_7, crew_4, crew_6a, crew_6b, crew_3a), so those models never get
  their "_tav" textures although the archives have them (unpacked/index.tsv); systematic enough to be deliberate.
  The plunder, treasure, dig, lost-city and sneak crewmen roll a crew_3a variant that only the tavern path applies
  (crew_3a_var1.dds exists). The tavern's crew_2a variant is rand() % 4, and crew_2a_var3_tav.dds does not exist.
  CreateCrewModel's foreigner for city -1 is "myster_stran_0.kfm" (1..5 exist).
- **u084 render/SceneModelSetup, bugs fixed under PIRATES_BUGFIX:**
  - SceneModel::Load (bdca0) reads the last four characters of the path as its extension (bdcdf: `[esi+ebp-4]` after
    strlen) whatever the length: a text label (any path that is not a known extension is drawn as text, bde20) of
    under four characters reads bytes before the string. The fix sends such paths to LoadText, which is what they are.
  - SceneModel::ApplyShipOptions (bc5c0) with copper plating on and no source texture on the playercolor decal appends
    "_copper" / ".dds" to an uninitialised 260-byte buffer (bc696..bc6d9 run without the strcpy of bc645). The result
    is not used, but the strcat can run off the stack. The fix returns before it.
  - ReleaseSceneModels (bb2d0) calls Unload on the model of every load left in g_pSceneModelLoads; a load whose model
    gave it up has none (m_pModel NULL, which also passes the `<= &g_endOfStaticData` test). The fix skips it (lead's
    report from u083; not reproduced).
- **Oddities left alone (u084):** SetWarColours and SetShipNation only ever OR their flags into m_flags (both war flags,
  or several nations, can be set; ApplyLoadFlags then picks the first in its order) for a model still loading.
  Load passes its flags argument to LoadQuad as the corner alpha flags (HQF_*), so SMF_BACKGROUND on a quad halves the
  alpha of its bottom-left corner; the baa30 form defaults flags to SMF_BACKGROUND. DressPlayerModel and
  ApplyShipOptions use the source texture of a map without checking it (the models always have one). LoadAnimations
  frees GetEventCodes's array with scalar delete (1f08d6); whether NiKFMTool allocates it with new[] is not checked.

## 2026-11-13: the inline-visibility pass; three gate fixes

Details per helper in checks/lanes/inline.md.

- Moved into headers (the original inlines them at most sites): GetRoughDistanceFromComponents (12810), rand1
  (12950), Sign (12f70), GetRoughDistanceBetweenCities (5d50), GetElapsedTimeMs (2c4b0: one inline with its local
  static in game/GameGlobals.h; Input.cpp's copy, GameGlobals' GetElapsedMs with the static and guard as globals
  4ed618 / 4ed61c, and MovieAndGamepad's file-static copy were all this one function), MeasureTextScaled (aef70) and
  GetHudTextHeight (aefd0) (written from u078's asm), AudioManager::Pause / Resume (98570 / 98670) /
  PlayMusicIfIdle (a08b0), SetBackgroundColor (100920), String::GetBuffer / ReleaseBuffer (f3050 / f30a0) and
  String::Clear (12f90). About 55 functions changed verdict, none for the worse.
- String::Clear is inlined where it is called directly and called out of line from the inlined operator= (Assign) in
  the original: 66 out-of-line sites, most of them inside an inlined Assign. Plain inline Clear made cl stop inlining
  operator= at 27 callers; Assign now calls `ClearOutOfLine` (noinline, mapped to the same rva). GetBuffer has
  SetLength inlined in the original while SetLength is out of line at 92 of 98 sites: `SetLengthInline` is the body
  both use.
- Not kept: a `__forceinline` String destructor (even), `~String() { Free(); }` (about 100 worse), a `__forceinline`
  String copy assignment (7 better, 13 worse). Five functions that only the last would fix are in
  checks/known_different.tsv (inlined).
- Gate (tools/gate/tucheck.py): a CRT thunk (`_CIfmod`, `_CxxThrowException`) is keyed by its import name on our
  side too; an immediate counts on both sides unless it is itself an address (the original's side had dropped the
  constants of every instruction that addresses a global absolutely); our jump tables and index bytes are tokens
  as fnmap makes them, not disassembled; a claimed function that is inline in a header with no out-of-line copy in
  its owner's object is emitted by compiling the file again with its address taken (`<file>.keep.cpp`). Old and new
  tucheck back to back on one tree: 24 functions better, none worse, no debt item added.
- Tree totals (gateall; claims 879 -> 1519 over the same hours, most of the change is the other lanes' work): at the
  start identical 61, match 471, inlined 64, open 265; at the end identical 122, match 914, inlined 93, open 346.

## 2026-11-13: hud lane, u077 render/SceneLighting: oddities left alone

- SetTimeOfDay (add70) sets "Scene" light 0's dimmer twice (with its colours at adf56, and again at adffa where the
  clouds' light, g_pSkyDome +0x20, gets the other three colours): the clouds' light never gets the scene dimmer.
  Looks like a copy slip, but it changes the look of the clouds, so it stays as it is (no PIRATES_BUGFIX).
- SetLightShaderConstants (adc20) reads the "Fog" directional light (EDI, passed from add70) without a NULL test
  when there is an ambient light.
- UpdateFogShaderConstants (ad820) hands "f4FogColor" an uninitialised NiColorA when the scene root has no fog
  property (InitEngine always gives it one).
- PlaceCamera / PlaceCameraTenths (ad0c0 / ad3d0) share the last-placed globals (3260d4.., 4cabb0..), so a call of
  one after the other skips parts that compare equal though the units differ (tenths vs. whole).
- GetDXVersionViaDxDiag / GetDirectXVersion (ace40 / ad050) are the DirectX SDK sample's GetDXVer.cpp code.

## 2026-11-13: audio lane, u131 (SharedSoundData, AudioSystem's tail): the sound class hierarchy, two delete fixes

- **The sound classes have an intermediate class.** 313268 (6 slots: five `_purecall` and the deleting destructor
  131a10) is the root, `SoundObject`; `Sound` (slots 6..47, its vtable dropped by the compiler) sits between it and
  Sound2D (313280, 59 slots) / Sound3D (3133c8, 67 slots). Evidence: (1) the fade code 130670 (`SoundFade::Update`)
  is one function, called by Sound2D slot 13 (131690, fade at this+0x38) and Sound3D slot 13 (133100, fade at
  this+0x88), and it calls slots 7, 8, 9 and 17 through the `Sound*` at the fade's +0x1c, which is either kind: a
  type with those slots common to both must exist, and the 6-slot root does not have them. (2) The two vtables agree
  slot by slot on what the function does from 6 to 47 (sizes differ only where the 3D fields are past 0x80: slot 1
  `mov al,[ecx+0x78]` vs `[ecx+0xc4]`, slot 30 stores +0x34 vs +0x84, ...). (3) The destructors restoring 313268
  decide nothing: the Sound2D constructor in the pool (12ba00) stores only 313280, so the compiler does drop dead
  vtable stores, and an intermediate store just before the root's would be one. The shared addresses at slots 18, 31,
  32 (and 12, 57, 58 in the 1db... band) are identical-code folding, not shared members; they decide nothing either.
- **SoundData is SharedSoundData** (the image's error text "SharedSoundData object is already initialized", 12c910);
  renamed across the tree. Its +8..+0x11b is a `SoundMemory` (SetMemory copies 0x45 dwords): the 32 variants' data
  and sizes, the variant count, sound id, ref count, unload flag, load type. Slot 4 is `GetData(variant)`, not a Load:
  AudioSystem::AcquireSoundData's "offset" is a variant index.
- The driver's six callbacks are four end callbacks and Miles' allocator: 12a690 / 12a6e0 are what the driver's
  AIL_mem_use_malloc / free stubs (12f4a0 / 12f4c0) call (renamed AllocMilesMemory / FreeMilesMemory).
- Sound slot 30 is a volume scale (stores +0x34 / +0x84, multiplied into the volume at 131070), not a pitch:
  SoundGroup sets it to volume times its level. u071's `SetPitch` callers in AudioManager.cpp now call
  `SetVolumeScale`; the "pitch" in their names is to be checked by the next reader of those posters.
- PIRATES_BUGFIX: `AudioSystem::FreeNameLists` (129b50) frees each name (`new char[32]` in the loaders) with scalar
  delete; `FreeMilesMemory` (12a6e0) frees AllocMilesMemory's `operator new` block with `delete[]`. Both are
  mismatched deletes; the fixes use the matching form. Harmless with this CRT, undefined behaviour in general.

## 2026-11-13: landscape lane, u123 terrain/LandscapeStreaming (FLandscapeStreamController)

- The controller (0x180) is complete: its destructor (115680) and constructor (1180f0) address every member. Seven
  Mutexes (0xbc control mode / position, 0xc4 "require", 0xd0..0xf0 one per queue), five NiTPointerLists (cells to
  attach / to unload, landscapes whose maps loaded / to unload, attached cells), a pool NiTArray of 12-byte
  StreamedCell entries (0x148), a queue of cell contexts (0x160, under the base's mutex) and a map landscape ->
  CellLoadContext (0x170; 0x24 bytes: requested keys, key -> cell map, the BackgroundContext). Cell keys are
  column << 16 | row.
- 115640 is a second copy of the background loader's remark wrapper, with its own group pointer (3265a0; u124's is
  3265a4, both to "BackgroundLoader"): a file static in the controller's file (OutputStreamRemarksF).
- PIRATES_BUGFIX: `NewStreamedCell` (117e90) reinitialises a free pool entry and goes on scanning instead of
  returning it (asm 117eb0..117ec7: no branch out), so every call marks all free entries in use and appends a new
  one: the pool only grows. The fix returns the entry.
- PIRATES_BUGFIX: `Recalculate` (1163c0) drops a landscape's entries from the unload and loaded queues when its maps
  go, without clearing m_bInUse (Update's map unloading, which would, then finds none): the entries leak. The fix
  clears it.
- PIRATES_BUGFIX: `Update`'s slow-update report: without unloading it passes four numbers to a five-number format
  (the map pass count is missing); with unloading it measures map streaming from the end of the cell unloading
  instead of the map unloading. Remarks only.
- Left: Update releases the unload-cells mutex twice on its main path (the second ReleaseMutex fails, not owned);
  the destructor takes g_landscapeMutex and never releases it, and GetStreamController's pointer is never cleared
  (the manager is deleted once, at exit: DestroyWorldScene from WinMain); IsNearLastPosition compares the squared
  distance with RECALC_RADIUS unsquared (a tuning question).

## 2026-11-13: hud lane, PaintSkyGradient (ad8f0)

- PIRATES_BUGFIX: `PaintSkyGradient` stores every pixel as a 4-byte `unsigned int` (asm ad9a0..adad6: `MOV [ESI],ECX;
  ADD ESI,[EBP+0x48]`), keeping the fourth byte with the mask 0xffffff at 24 bits per pixel. The last pixel of
  level 0 then reads and writes one byte past it: past the allocation when the texture has one mip level. The fix
  copies `GetPixelStride()` bytes of the colour (the same bytes for every in-bounds pixel).
- Left: it tests neither the texture (SetSkyColors passes a DynamicCast result) nor the pixel data after
  LoadPixelDataFromFile; formats other than RGB are left unpainted without bumping the revision.

## 2026-11-13: lighting lane, u097 render/Sky (SkyDome, SpyGlass) and core/Angles

- `UnkSkyDome` is `SkyDome` (d94f0, 0x28): SkyBox plus its own far plane (100000), a node of clouds on the sky's root
  and a point light affecting only them. CreateClouds (d9850) clones one of domecloud1..5.nif per node, every
  10..14 degrees round z, tilted 0..-9 degrees about x, and names each node `"%5d"` of `-(rand() % 1500)`:
  MoveClouds (d9af0) reads the name back with `atof` as the cloud's speed (thousandths of a degree per unit of
  time). The name is the only place the speed is kept.
- `UnkSkyObject` is `SpyGlass` (d9bf0, 0x5c), the sailing telescope: "SpyGlass.nif" on the interface root; its
  "Stencil" part writes 1 to the stencil (alpha blend ZERO/ONE, test GREATEREQUAL 128, no depth), its "Rendered" part
  draws the 256 x 256 lens texture where the stencil is 1. Render (d9f90) draws either the world (u093's d1240,
  with g_spCamera swapped for the glass's camera and the screen id's 0xfa0 bits cleared) or a copy of a model
  (SetViewedModel daa10, used by u018's message box) into the texture.
- PIRATES_BUGFIX, `SpyGlass::RenderViewedModel` (daa70): every call news a NiPointLight (`push 0x11c`, inline
  constructor) and attaches it to the copy's root (`call [edx+0x70]` at dab62), and nothing detaches it. The message
  box (2fc70) calls SetViewedModel every frame, so Render draws the copy every frame and the copy gains a light a
  frame for as long as the message shows. The fix names the light and moves the one already there.
- PIRATES_BUGFIX, `GetAxisAlignedDistance` (953d0): the sine table has 256 entries (CreateSinTable 95390 fills
  i = 0..255 at 4c6cb0) and the interpolation reads entry index + 1, so the last 1/256 of the quarter turn reads the
  int after the table (`MOV EAX,[EAX*4 + 0x8c6cb4]`). The fix uses 65535 there (the table's step makes entry 256
  sin(1.5769) = 0.99998).
- Left alone: GetAxisAlignedDistance's second-quarter branch (heading bit 30) computes `65535 - sin + step` (one
  minus the sine, not the cosine). SafeGetAxisAlignedDistance folds the heading first, so it never gets there; the
  direct callers (u021, u022, u040, u041, u045, u052 and others) may. Changing it would change movement wherever
  they pass such headings: listed, not fixed.
- Left alone: SpyGlass starts with `m_fov = 45` though PlaceCamera compares it with a field of view in heading units
  (only a field of view of exactly 45 / 2^32 of a turn would be skipped).

## 2026-11-13: world lane, u044 / u048 / u016 (sailing/SailingRender, WorldClock, WorldLocations, GameModels)

No bug fixed under PIRATES_BUGFIX in these units; what was read and left alone:

- **SailingRender (612b0)**: "Press keypad '5' to attack @NATIONALITY @SHIPTYPE" is formatted into g_strBuffer and
  overwritten by the debug "@NUM/@NUM" (g_baseWorldRate, g_unkShipIndex1) right after, never drawn; likewise the
  "Crew:@NUM Cannon:@NUM ..." and "Wind: @NUM" / "Full Sails" texts. The ship nearest the cursor's world point is
  computed and not used. A pirate hunter's warning shot aims at a fleet ship with the x lead taken from the flagship's
  heading and speed (`g_ships[0]`, fixed addresses at 629de) and the y lead from the target's; a top pirate's shot
  puts its random y spread along sin(heading) like the x spread. The telescope's ship-mode height has a branch for
  distances under 1000 after clamping to at least 2000 (dead), and a landing-party field of view inside the ship
  branch (dead). `cameraDistance |= 1` before the speech size persists for the next ships of the frame.
  "'We're @NUM days out of @CITYNAME.'" clamps the days to 2..99 (the decompiler drops the clamp; 62600).
- The +0x4c scene-object virtual: no call site in these units. 4c9df4 (g_bUpdateEffects) is not touched by them.
- **InitializeWorld (6c8d0)**: the map feature pass skips cells with a land count of 9 (6d1f9) and then places
  treasure temples (MFE_TreasureTemple, a flat spot, an old-event-log entry) only on cells with a land count of 9
  (6d29e): that branch never runs. Fixing it would add features and shift every later rand() of the generator, so it
  is left for the lead. The place generator rejects positions where `x - y + g_windowHeight2 < g_windowWidth2 / 2`
  (6cfe8): the world depends on the window's size if g_windowWidth2 / g_windowHeight2 are not the fixed interface
  size. ProbeLand's byte is read signed (MOVSX) and its bits 0..8 counted, so bit 7 counts twice; ours casts to
  signed char to keep that. Without piratemap*.dta the maps are made from the landscape and written to assets/data
  (with a text dump whose lines end "\n\r").
- **LoadGameModels (29610)**: loads 4cdbd8 and the landmark model 4dd280 from the same fx_dolphin_splash.nif; 4cd5d8
  (g_shipDamageSmokeModel) was a second name for g_burningSmokeModels[1] (now a TODO(handoff) macro). sailing/Dolphins.h
  declares 4dd280 as g_dolphinSplashModel, which is g_landmarkModels[12]: two objects for one address in the modern
  build until merged.

## 2026-11-13: trade lane, u096 town/Shipwright (+ d5910..d65ff of u095)

Fixed under PIRATES_BUGFIX (none changes play; the first is the only one a player can see):

- **Run, the repair (d7be8 / d7c04)**: after setting the shown ship's hull and sail damage to 0, the fleet model is
  given `g_ships[8]`'s hull and sail damage (fixed addresses 8165fa / 8165f8: the first ship outside the fleet, most
  likely a loop index left at FLEET_SIZE). The ship shown is cloned again from that model, so after a repair it shows
  another ship's damage until the screen is reopened. The fix gives it the repaired ship's (0).
- **SelectShip (d85b1)**: before touching the previous ship's button `m_buttons[3 + ship]` it tests `m_buttons[ship]`
  (+0x30 against +0x3c), an action button's slot. Not reachable as written (the ship buttons are all made by
  UpdateButtons before any SelectShip), fixed to test the slot it uses.
- **UpdateButtons (d87ef)**: a button made again (a ship button whose slot's ship changed) is `delete`d through its
  smart pointer (vtable slot 0 with 1) while the manager's root still holds it as a child, then the pointer is
  released (decrementing the freed object's count). The sale path clears the ship buttons first (FxWidget::Detach), so
  the path does not run in practice; the fix detaches it the same way.

Left alone, read:

- The exit button (button 11) is placed with what GetShipwrightButtonPlace left in UpdateButtons' x / y / scale for
  button 10, scaled by 1.6 a second time: off the right edge of the screen. The exit used is the message box's
  Continue button (click region 11). Ours keeps the three variables outside the loop, which makes that defined.
- The listener's Enter compares the previous active button with `ship + button - 3` (d5a09) where Leave compares
  `ship` with `button - 3`; probably meant `ship + 3`. Only reached when an Enter comes without the Leave before it.
- An upgrade needs more gold than the price (`>`), a repair as much (`>=`). The repair highlight quad starts 30
  units above its text; the sale and upgrade quads do not. Button names use the raw ship type (every type from 8 is
  "buttonTreasureGalleon:<slot>"), the models type % 9.
- scene/PlunderScene.cpp (scene lane, in progress): `UnkSceneTriple` is three floats now (game/CityEconomy.h), and
  PLUNDER_SHADOW_X / Y / Z are `int`s holding float bit patterns (0x44a6e000 ...), so the aggregate initialiser
  converts the integers (1.15e9 ...) instead of 1335.0f, -591.0f, -4044.0f. The shipwright writes its light as floats.

## 2026-11-13: fonts lane, u117 ui/FFont (FFont, FFontText)

The font is a texture of glyphs plus a .fnt: count n, n UTF-16 characters, the texture width and height and the line
height it was made at, n + 1 glyphs of 0x18 bytes (u, v, width, width in u, baseline, overhang; the last glyph is the
space). The .fnt is made from the image (cff30, under g_bCreateFNT) by ReadGlyphs 109970: glyphs are runs of columns
between all-magenta (0x00ff00ff) columns, rows of glyphs between all-magenta rows; a yellow (0x00ffff00) pixel in a
glyph's column gives its baseline, a magenta pixel with green 1..0x7f its overhang. A text (FFontText, 0x44) is one
NiTriShape of quads in the plane y = 0 (x right, z up), built in texture pixels: one texel per unit. Text colours by
`<COLOR:r,g,b,a>` (0..255 each) and `<REVERTCOLOR>`. `g_pUnkFontSource` (327b28) is NiGeometryGroupManager::
ms_pkManager: a loaded font's +0x64 is CreateGroup(DYNAMIC) and every text's data is added to it.

Fixed under PIRATES_BUGFIX:

- **~FFont (108223)**: m_path is made with `new char[]` (108670 / 108360, 133c9d) and freed with scalar `operator
  delete` (1f08d6); the fix uses `delete[]`.
- **BuildFontText (1091d1)**: an appended text (FFontText::Append, the widget text's per-character add) starts after
  the previous text's trailing spaces, each `m_glyphs[32].width + spacing` wide: index 32 is the 33rd character of the
  font's list, not the space (the space is the last glyph, m_glyphs[count]), a code-as-index slip. The fix uses the
  space's glyph. The character lists the game makes its fonts with (CreateFontFiles cff30, strings 30e6e8 /
  30e5e0) start at '!', so m_glyphs[32] is 'A': each trailing space counts as an 'A' wide.
- **ParseMarkup (10a1c2)**: the digits of each `<COLOR:` number are copied into a 16-byte stack buffer without a
  bound; a number of 16 or more digits overruns it. The fix stops storing at 15 digits (the tag length still counts
  them all, as the original does).

Left alone: ~FFont clears m_pkGeometryGroup without destroying the group; BuildFontText with no alignment flag starts
at position.x inside a shape that is then moved to position (the text lands at 2x; every caller passes a flag);
MeasureText / BuildFontText dereference a NULL glyph if the font lacks both the character and '?'; ReadGlyphs builds
the "Not all rows are same size" message and shows it nowhere.

## 2026-11-13: ui lane, u018 ui/MessageBox (and u039, the plan's battle/BattleReset)

PIRATES_BUGFIX in ShowMessageBox (30190):

- The box copies g_strBuffer (4096 bytes) with an unbounded strcpy into a 1024-byte stack buffer to restore it on
  closing (the copy at [esp + 0x2f0]; the next local is at +0x6f0), and each frame into a second one (from +0x6f0, at
  most 0x7c4 bytes up to the saved registers) around the scene callback. A text over 1023 characters overruns the
  first. The fix makes both buffers sizeof(g_strBuffer).
- The text's lines go into a 64-pointer array (`rep stosd` of 63 dwords after the first, at [esp + 0xf0]) with no
  bound; a 65th line writes past it. The fix stops at 64 lines.

Left alone, read:

- A box's option list ends at the text's last '\n' once an option has been seen: a last option line without a
  trailing '\n' is not split off (the "last character" case only applies while no option has been seen).
- town/TownMenu.cpp passes UpdateLeaderScene (874e0, which takes the animation as its argument) as the box's scene
  callback, which the box calls with no argument: the animation is whatever the stack holds. DrawLeaderScene (the
  same with g_leaderSceneAnimation) looks like the intended callback. The town lane's call; the cast that keeps it
  compiling is marked in that file's call only by the type name (MessageBoxSceneFn).
- CreateSpecialItemModel / CreatePortraitModel load an uninitialised path for an index outside their switch (no
  caller passes one). SetMessagePicture's villain portraits for 30..39 and 40.. overlap (20 + i, 15 + i: 50..59 and
  55..).
- DrawContinueButton's hover box is centred on (x, y) while the button is drawn with its corner there.

u039 (sailing/MapShips, MapShots, Dolphins), left alone:

- GetShipModel returns &g_shotModels[0] (the round shot's model) when all 20 slots are held this frame.
- UpdateMapShots: a shot that hit a ship and lands on open water draws the splash at frame * 50 ms (the flight
  included) where every other effect uses the time since landing; its end is tested against the impact model's
  length. Shots are tested against g_ships[0..3] only; `rand1(5 - difficulty) <= index` damages the later fleet ships
  more often than the flagship.

## 2026-11-13: sealife lane, u067 sailing/SeaLife, u135 (engine), the static initialisers

- u067 is the dolphins and gulls (parrot.kfm) that UpdateSeaLife (96410, from the sailing loop) spawns from the
  Ini.ini settings (MaxDolphinz / DolphinzFreq / DolphinzStartAt, MaxGullz / GullzFreq / GullzEndAt): a class
  hierarchy without RTTI (vtables 30ab18 base, 30ab28 dolphin, 30ab38 gull: deleting destructor, Start, Update, and a
  slot called before removal that nothing overrides) kept in a singly linked list with an empty head node (g_seaLife,
  4cab4c / 4cab50, made by the initialiser 2bab70). It is not sailing/Dolphins (5a160, three records, its own model
  copies): the game has two dolphin systems.
- **PIRATES_BUGFIX, SeaDolphin::Start (96770)**: nothing sets m_splashStartMs (+0x58) before Update reads it
  (`if (m_splashStartMs != 0)` with sinceSplash = now - it): the object comes from operator new uninitialised, so a new
  dolphin draws fx_dolphin_splash.nif at an uninitialised position for as long as the garbage gives a time at or below
  1690 ms (until the clock passes it, when it is above now) or resets it at once (fresh heap memory is often 0, then
  nothing happens). The constructor and Start write every other field
  Update reads before its first use. The fix sets it to 0 in Start.
- Left alone: SeaLifeList::Remove (963a0) reads the node after the last when the creature is not in the list (it
  always is); DestroyWorldScene's ReleaseSeaLife frees the nodes but neither the creatures nor the models, and leaves
  the list without its head (only at exit); the gull's m_heading is written and never read; SDS_LeapSlow (21) leaves
  the dolphin where it is for its 2.85 s.
- 97ca0 (NiPoint3::operator+) and 97cf0 (NiPoint3::Cross) are engine copies placed in u067's range, called from the
  engine (17c1f0, 183390, 185b70). 97420 is a lone `ret` that the linker folded for the base class's empty virtuals
  and some 30 engine functions.
- u135 (133b70..13539a) is not game code: MSS_auto_cleanup from mss.lib (133b70: `atexit(AIL_shutdown)`; mss.h's
  AIL_startup macro calls it), NiAVObject members that the libmatch did not pair because of the added scene-object
  slot (Update, AttachParent, CullShow, UpdateDownwardPass, UpdateSelectedDownwardPass, UpdateRigidDownwardPass,
  UpdateProperties, UpdateEffects, the deleting destructor) and two pointer-list deleting destructors. Names rows in
  checks/names/u135.tsv; render/EngineTail.h is gone.
- checks/static_init.tsv: the CRT initialiser table read entry by entry. The finding for the modern build: most
  SceneModel globals were arrays in the original (SceneModel[46] at 4cba18, [68] at 4d1058, [66] at 4d4358, [32] at
  4dc980, ...), each constructed by one loop; our headers declare slices of them as separate globals. g_landmarkModels
  has 32 elements, not 31, and sailing/Dolphins' g_dolphinSplashModel (4dd280) is its element 12.
- (u133) PIRATES_BUGFIX: `AudioError` (12ff60) formats its message and then passes the result to `AudioReport` as
  the format string; a '%' in the text (file names are among the arguments) would be taken as a conversion. The fix
  passes it as "%s". `MusicPlayer::SetVolume` (12fd80) returns at once for a volume of 0 or below, before its clamp
  (whose `< 0` branch is therefore dead): left as is (could be meant as "0 = leave the music as it is").

## 2026-11-13: screens lane, u038 ui/RetirementScreen (57190) and the career page's loose ends

- **The career page tests the last loaded sound context, not the audio scene.** 3ffc0 reads `[8e8ee0 - 4]` with
  `8e8edc` as the begin: with AudioManager at 8e67b0, the queue (0x2718 bytes) at +4, the mutex (8 bytes) at 8e8ecc
  and the driver name at 8e8ed4, that vector is m_loadedContexts (8e8ed8: begin 8e8edc, end 8e8ee0); m_scenes is
  8e8ee8 (begin 8e8eec, end 8e8ef0, the vector the inlined PushScene / PopScene use, push_back with ESI = 8e8ee8). So
  the test is `m_loadedContexts.back() == SC_Sailing` (3): at sea the page stops the sailing sounds, plays its own
  music and starts the sailing sounds again; the eAudioScene values (sailing 2, duels 3 + location) were right.
  `AudioManager::GetScene` became `GetLastLoadedContext`.
- **Fixed (PIRATES_BUGFIX), career page 3ffc0, pirate and treasure replays**: the pirate is found by matching the
  listed index against `lastHover - 9` (or `- 18`), the region under the cursor in this frame, not the click's region.
  When the two differ the wrong pirate's duel or dig plays; with no region under the cursor (-1) the search runs off
  the list and reads `g_topPirates[10]` / `g_topPirateNames[10]`, one past the arrays. The fix takes the input's
  region. Changes play only in that edge case.
- **Fixed (PIRATES_BUGFIX), fleet page 3e550, the 'r' key**: it is turned into the selected ship's rename click only
  for `selected >= 1`, the test of the Enter and '.' keys (make flagship, abandon, which the flagship has no buttons
  for); the flagship has a rename button and region. The fix lets 'r' rename the flagship. Changes play (a key works
  that did not).
- The log page's sixth argument: no stack argument past the fifth is read in 3cde0 or in ShowLogbookPage (3ca20, whose
  highest argument read is its fifth). ShowMap's fade colour is dead in the original.
- **The retirement screen (57190)**: SortTopPirates, the world lights on, screen 0x400; the record (ComputeChampionRecord,
  44 bytes) and g_marriageCityIndex (the first of the 44 cities with CF_MarriedDaughter); the menu fonts reloaded
  (LoadMenuFonts inlined); each frame the music idle-queued (script 7), the account (FormatRetirementText, wrapped at
  72), the 19 professions with the one retired to in the title font, the nations' ranks (insignia, or xMark for no rank
  or a letter of marque), Montalban, relatives, lost cities, pirates defeated and treasures found (three to a row, the
  regions by pirate, not by place in the list as on the career page), the wife (only when married), the fame points on
  famepointsframe.dds and an Exit button (button_continueExit.kfm, its animation 7 while hovered). Clicks replay the
  scenes as the career page does; the promotion replay keeps the current rank (the career page sets the one clicked)
  and swaps the audio scenes: an inlined PopScene, PushScene(AS_Mansion) out of line, then an inlined PopScene and
  PushScene(AS_Carib) (written PopScene(AS_Carib) first: the inlined pops fold the scene's context test, so the popped
  scene is not visible). Exit (region 32) and Escape play menu sound 3 and leave; then AddChampion(record,
  g_playerName), FreeMenuFonts, the lights and screen popped, the music stopped.
- Read and left: the select sound's test `input != -1 && input > 0x200 && input != ' '` has a dead third term; the
  promotion replay on a nation without a rank plays sound 3 and stays (the career page leaves the page there).

### 2026-11-13: sailing lane (u051 PlayCareer, u041 MoveLandingParty, u040)

- (u051) 71e00 is `PlayCareer(int quickStart)`: the career's start (start city, the 20-row table of starting ship /
  crew / cannons / gold by nation + era * 4, war with Spain, warm-up ticks) and then the sailing screen's frame loop
  until g_bQuitting; the main menu (2b810) calls it with 1 for the quick start and before a load, 0 after the
  new-career menus. A frame lasts at least 31 ms (GetElapsedTimeMs; Sleep(2) steps). GetInput was inline in the
  original here (and at ~20 other sites, out of line at 9): its body is now in input/Input.h. LeaveSailingScreen is
  __forceinline in sailing/SailingLoop.h (inline in PlayCareer, MoveLandingParty, CityQueries; cl 13.10 would not
  inline a plain `inline` into a function as large as MoveLandingParty).
- (u051) PIRATES_BUGFIX: the attack prompt ('a' / numpad 5) lists the ships in view near the flagship in a local
  int[32] without a bound (ships 8..255 can qualify); the fix stops at 32. Does not change play below 32 ships.
- (u040) PIRATES_BUGFIX: UpdateCrewAndCargoAllocation's capacity pass replaces the overflow carried from earlier ships
  with the current ship's (`overflow = crew - capacity`) instead of adding to it, so those men vanish (g_player.crew
  is then summed from the ships). Fixed to add. Changes play slightly: a fleet with more than one over-capacity ship
  (crew requirement above capacity, from heavy damage) keeps its men.
- (u040) PIRATES_BUGFIX (portability): ReturnToMapAtCity (5c070) walks 24 directions as g_dirToXOffset[0..23],
  relying on g_dir16ToXOffset following the 8-entry table in memory (and the Y tables likewise). The fix reads the
  16-direction tables explicitly; same result where the layout holds.
- Left alone: MoveLandingParty's step back for a party that has just landed loops while the ground is at or below
  the sea and the surface is one of g_unkLandingSurfaceTypes (not IsLandingPartyOnLand's test); the "turn about"
  answer of the shore prompt runs the whole step again (tail recursion in ours, a jump in the original);
  PlayCareer calls rand() once and drops the result before the start-city roll; UpdateCrewAndCargoAllocation calls
  rand() and drops the result before its second "Insufficient Crew" notice; g_unkHudClickAction / g_unkHudClickShip
  (map click actions 1 and 4) have no writer in the game.

## 2026-11-13: audit of the game-side sound calls' arguments (town lane, after u060's scripted reorder)

Every source call of QueuePlaySound2D, QueuePlayOrResume2D, QueuePlayMusic, QueuePlayMusicIfIdle, QueueStopMusic,
QueueSetMusicVolume, QueueStopSound2D / 3D (223 calls in 41 files) compared with the original's call in the same
function: `build/u060/audit_audio.py` pairs them by order and resolves each argument backwards from the call
(output `build/u060/audit_all.txt`); `build/u060/cmdsites.py <fn> <type> 0 0 --fields` decodes the inlined music
commands (AudioCommand fields: +8 script, +0xc unk7, +0x10 volume, +0x14 pan, +0x18 unk4, +0x1c unk5, +0x20 unk9,
+0x28 fade, +0x38 unk8; derived from 88d90 -> a0560's prologue and stores). Callee layouts from the prologues:
888e0 is handle EAX, unk4 ECX, unk5 ESI, stack (script, volume, pan, fadeIn); the others are all-stack in their
declared order. Result: the script's reorder of UnkPlaySound1 is right at every site (every non-default handle,
volume and unk5 checked); the two fixes it made are right (the cannonball stop passes &record.sound / record.script:
7d903 pushes 4c7408 + 12i and [4c740c + 12i]; CityQueries' QueueStopMusic(41, 1.0f): 5fa05 pushes 0x3f800000 to a
float). Two transcription errors found, neither the script's: town/TownMenu.cpp VisitTown's arrival music had unk5
and unk7 swapped (10f21 stores unk5 = 1, unk7 = 0), duel/DuelIntro.cpp ResumeDuelMusic's fade was 1.0f (a6d9b and
SceneSounds' copy push 0). Order-pairing differences in the output (ApproachTown, ChooseSignupOptions, OptionsMenu,
PlayMenuSound) are branch layout, read and right. Calls the facts table misses (Ghidra's second chunks: PauseMenu
b1350, DoShipBattle 5e984's 0x55) were read by hand.

## 2026-11-13: town/TownScene, the leader's scene (86990..87850)

- The trade screen and VisitMerchant pass UpdateLeaderScene (874e0) to the message box as **onFrame** (ff9a pushes
  0 for drawScene, 0x4874e0 for onFrame), so its argument is the highlighted option: -1 idle, 0 / 1 the trade
  animations. The leaders' boxes pass DrawLeaderScene (ae00, no argument) as drawScene. TownMenu.cpp had it in the
  drawScene slot; fixed.
- 87200 takes bBackdropOnly in AL and the time in ECX; its second branch is OrbitCamera inlined (heading 0xe0000000,
  pitch 10 degrees; the merchant's 30, as a call). Its EAX (PlaceCamera's) is what 874e0 / ae00 return: no result.
- 325fdd (0) and 325fde (1) are data bools never written: the mayor's nation is clamped to 0..3, the merchant's to
  0..4 ("sefdp"). The person's model and the player's (4caae8 / 4caaec) and the backdrop texture (4e66ec) share their
  addresses with the plunder scene's statics; the two scenes never overlap, so ours keeps separate file statics.
- Left alone: a merchant scene reads g_cityStats[cityIndex] without the -1 test the flags have; the village and
  mission music for animations 101 and 60 needs the merchant flag, under which those animations cannot be asked for
  (merchant requests other than 0 / 1 are dropped): dead conditions.

## 2026-11-13: fx lane, u120 render/FTrail and u129 render/AnimTagHandler

- **The anim tag handler is dead code in the shipped game.** g_pAnimTagHandler (4cad1c) has eight reads (FAnimation,
  each behind `!= NULL`) and no write: a scan of every section for the address finds only those eight, and no vtable
  holds 124b10 / 124d90 / 124de0 or anything else of the class. FAnimTagHandler is an interface (slot 0
  HandleTag(animation, sequence, sequence time, String tag) with the String built in place on the stack and passed by
  value, slot 1 NewCache, slot 2 DeleteCache) with no implementation linked in. So it understands no tags; the text
  keys the game acts on are read by SceneModel::PlayTextKeyEffect (b9c20) and the timed effects. Nothing in u129
  touches the angles PlayTextKeyEffect passes (the 2026-11-13 scenemodel entry stays as it is).
- **FAnimation::ReleaseCachedSequences' extra DecRefCount (104fa0) is unreachable.** Traced: LoadSequences puts the
  .kf's sequence in ms_pSequences and gives each FAnimation a Clone (COPY_EXACT) of it, never the cached object, and
  AddSequences hands the manager the clones. So a cached sequence is held by the cache alone (count 1); the GetAt in
  ReleaseCachedSequences makes it 2, the first animation to unload that .kfm removes it (the others keep playing their
  clones, and the next load of that .kf reads the file again), and the `else DecRefCount()` branch never runs. Left
  as it is; it would be an over-release only if something else held a cached sequence.
- **FTrail** (the sword trail, was SwordTrail; 0x60): an NiTriStrips with no strip arrays (0 strips, NULL lengths and
  lists) whose triangle count Update sets directly to 2 per segment, while each segment has 12 vertices (6 bottom /
  top pairs, Catmull-Rom smoothed) and SetData is given 12 per segment. So the triangle count covers one sixth of the
  vertices handed over; what is drawn depends on how the renderer draws a strips object without strips (not read:
  NiDX9Renderer's strips path, and possibly the added NiGeometryBufferData start index). The vertex arrays are
  allocated as m_maxVertices elements of 12 vertices each (12 times what NiTriStrips is told), harmless. The texturing
  property's apply mode is 3 (APPLY_HILIGHT in the 1.1.2 enum, a PS2 mode). Not changed.
- **Bug fixed under PIRATES_BUGFIX:** FTrail's per-pair ages (110a60) are allocated with `operator new[]` (133c9d) and
  freed with scalar `operator delete` (1f08d6) in the destructor and SetLifetime (ReleaseGeometry, inline in both).
  Harmless with this CRT for float; the fix uses `delete[]`.
- **FInterfaceAccumulator** (u129's 124540..124aa0, the interface's sorter): g_interfaceClipRect is a RECT (left, top,
  right, bottom); RegisterObject keeps a copy per object collected, and FinishAccumulating draws each object with
  D3DRS_SCISSORTESTENABLE on and that rectangle as the scissor rectangle (off when right is 0), then turns the
  scissor test off. The widgets set the rectangle (its units not read here); relevant to widescreen. Its Sort override
  (slot 16, 124770) is not a function in the Ghidra project (Ghidra put it at the end of FinishAccumulating's
  listing), so the gate cannot compare it.

## 2026-11-13: lighting lane, u118 render/FShadowManager and the advanced lighting (u066's tail)

- The shadow manager's class name is the image's: its Render keeps a profile record named "FShadowManager::Render"
  (string at 311684). The shadows are stencil volumes: each SceneModelShadow draws its volume into the stencil
  buffer (10d3e0, u119's range), then one screen polygon (four corners at depth 0.01) with stencil LESSEQUAL 1,
  alpha blending, no depth test or write and a material of the shadow colour darkens what they marked. A volume is
  rebuilt when the camera changed, the geometry is skinned, or any axis of the geometry's world rotation has turned
  by a degree or more since the volume was built (HasTurned, 10b980: column dot products against cos(1 degree)).
- The renderer's virtual calls here, identified by the image's NiDX9Renderer vtable (2c7430): +0x40 slot 16
  1c0d30 SetRenderTarget, +0x74 slot 29 1c26c0 SetBackgroundColor(const NiColor&) (cl puts the NiColorA overload,
  declared second, first), +0xbc slot 47 1c6be0 BeginPaint, +0xc0 slot 48 1c1090 EndPaint, +0xc4 slot 49 1c6c70
  SetCameraData. The SDK's slots: the renderer did not gain any. The accumulator's +0x34 / +0x38 (on the renderer's
  m_spAccum, +0xc) are StartAccumulating / FinishAccumulating.
- `BlurRenderedTexture` (10bc90, name ours): a rendered texture copied with IDirect3DDevice9::StretchRect (+0x88)
  into one 2^n times smaller and back, linear filtering both ways. It reaches the render target's surface
  (NiDX9RenderTarget::m_pkRenderTarget, +0xc, protected in the SDK) through render/EngineExtras.h.
- The texture manager's "white texture" flag (engine change 6) is not set anywhere in this code: the shadow pass
  draws untextured geometry through the stencil and the material colour, and nothing here writes
  NiDX9TextureManager +0x10, NiDX9Renderer past 0x604 or NiGeometryBufferData +0x30.
- The advanced lighting (g_bEnableAdvLighting): RenderFrame makes it on first use (inline constructor, then Init
  95510) and calls RenderWorldGlow (955d0) when the screen id is negative, else RenderReflectiveGlow (95850) while
  any scene model with cotton sails has put its geometry list in m_pReflectiveLists. RenderWorldGlow draws the world
  (d1240) into a 512 x 512 texture with the shadow colour (0, 0, 0, ShadowDarkness), blurs it, darkens the screen by
  a black quad at DarkAmount and adds the texture at AddAmount. It sets DrawWorldBlur (95a10) as the second
  texture's draw function but never renders the second texture, so 95a10 never runs.
- PIRATES_BUGFIX, `AdvancedLighting::DrawWorldBlur` (95a10): three quads are made (offset +1 and -1 at alpha 0x40,
  in place at 0x80) but the second quad is drawn through the first one's register (`MOV ECX,EDI` before CullShow at
  95bfa) and the third quad's set-up and draw go through the second's and the first's (95c57..95c8c), so the first
  is drawn three times and the third is never made additive or drawn. Its twin DrawReflectiveBlur (95dc0) does the
  same with offsets 2 and sets up and draws each quad. No visible change: the function never runs (above).
- PIRATES_BUGFIX, `QuadMeshBuilder::Create` (10c1d0): for a builder of type 2 (neither list nor strips) it stores
  and returns a pointer it never set (the default case returns the stack slot of the uvSets argument,
  `MOV EAX,[ESP+0x3c]` at 10c481). The fix returns NULL. Whether any type-2 builder reaches Create is not known
  (u125 / u126 make them); the arrays it allocated first leak either way (left).

## 2026-11-13: scenemodel lane (u085): ship model parts, bugs under PIRATES_BUGFIX

- **SceneModel +0x4c is m_bHullShader** (was m_bUnk4c): ShowHullDamage (c03c0) attaches the ship hull shader
  (g_shaderChoices[SHADER_CHOICE_SHIP_HULL], AttachHullShader c0120) to the hull geometry again after swapping the
  "ship_hull_damage%03d.dds" decal when it is set; SetHullShader (bcd00, was SetUnk4c) clears it for ship type 0 and the
  trade screen's prize. +0x8c is m_pSails (was m_pReflective): SortParts (bf130) collects the "sail*" geometry there;
  with cotton sails it goes to the advanced lighting.
- **Flags:** 0x2 is ResetParticles (c0a40: NiParticleSystemController::m_bReset, +0x88, on every controller under the
  object), 0x4000 SetLocalParticles (c0940 / c08b0: NiParticleSystem::m_bWorldSpace, +0xcc, false), 0x20000 the clones'
  own geometry data (CopyGeometryData c0680). Offsets from compiling the SDK headers (build/tmp/u085/p*.cpp).
- **PlayEffectAtNode (c0b10), fixed under PIRATES_BUGFIX:** the angles given to AddTimedEffect are ToEulerAnglesZXY's
  radians cast to int, in the order Z, X, Y (pushes read at c0b7c..c0bc8: ftol of Y, X, Z, then the position z, y, x).
  The order is the one MakeEulerRotation wants (see the u084 entry on PlayTextKeyEffect, which pushed X, Z, Y); the
  values are under 1e-9 of a turn. The fix passes binary angles (RadiansToHeading, now in render/SceneModel.h for both).
  **Changes looks:** the duel's sword-hit sparks (fx_dummy_sword_hit_thrust) and the duel win scenes' effects now take
  the node's world rotation. The two effect paths agree with the fix.
- **MergeParts (bf070), fixed:** the loop takes RemoveAtAndFill(i) and then advances i, so the part moved into slot i is
  skipped: half of each other list stays where it was. The battle merges a sinking hull's lists into list 0. Nothing in
  the tree reads m_parts yet, so what the lists change on screen is not known (flag: may change looks).
- **SortParts (bf130), fixed:** a "L:<digit>" of 4..9 in a geometry's UserPropBuffer indexes past m_parts[4] (into
  m_pAnimations and on); the fix puts it in the default list 1. Whether any asset has one is not known.
- **MatchName (bf440), fixed:** with a '*' the suffix is compared from name + strlen(name) - strlen(suffix), before the
  start of a name shorter than the suffix (a read out of bounds).
- Left alone: SetLightSet compares strncmp(.., "setNN", 5), so set numbers of 100 and more match by their first two
  digits; AttachHullShader calls _stricmp(name, "hull:0") and drops the result; the "saill*" sail pattern (sic).

## 2026-11-13: u092 (the interface textures, PiratesTextFormatter, BenchmarkSystem) and the study floor reflection

- **The game's text formatter is a subclass** (`PiratesTextFormatter`, core/TextFormat.h; no class name in the image):
  `g_struct1` (4e9f58) is built by the static initialiser 2bb360, which runs TextFormatter's constructor (f5780,
  vtable 70db70) and then stores vtable 70db80. 70db80 has four slots, the base's four overridden: ce080
  (GetLanguageCode: "_" + the base's code upper-cased, "_ENU" for Canadian English: the language file suffix every
  caller wanted, which is why it was taken for a separate GetLanguageFileSuffix), ce3d0 (OnTextFormatted), ce640
  (GetStringTableName: none for US English), ce5c0 (SelectDefaultLanguage). ce670, called by the atexit thunk 2bf060,
  is ~TextFormatter (base vtable, Reset, the strings and arrays): TextFormatter has no virtual destructor.
- **Talk Like a Pirate Day:** ce5c0 sets 4cac15 (`g_bTalkLikeAPirateDay`, the database's g_bUnkFencingSword) on
  19 September when the language is one of the English numbers 6..11, and clears g_bCanadian. ce3d0 then swaps 32
  words and phrases for pirate ones (s_plainWords 4e9ed8 -> s_pirateWords 4e9e58, whole words, string_findWord) in
  every formatted text, and puts "Shiver me timbers! " / "Arrr! " / "Avast! " / "Ahoy! " (by a hash of the text, three
  texts in seven) before the first word of texts of 32 characters or more whose first word starts within 10. In
  Canadian English (not on that day) texts over 20 characters get ", eh?" after their last word when it ends past
  index 10. Duel reads the flag for the fencing instructor's sword.
- **render/InterfaceTexture** (cd340..cddf0): LoadInterfaceTexture (cddf0) is the interface's texture by name.
  Left alone: DecodePcx's bounds of the opaque pixels (4c95e0..4c95ec) are written and never read, and are computed
  from per-row arrays it allocates without initialising (only row 0 is zeroed), with the last opaque column taken as
  x + 254 (the run counter is 255 after `while (run--)`); dead output, no effect. CreatePcxTexture ignores LoadPcx's
  result: a missing or malformed .pcx would reuse the last image's size and its freed pixels (use after free, double
  delete[]); every .pcx the game loads is in the archives (shiplog.pcx is not, but PauseMenu's only use of it passes
  backdrop 2, which never loads the image). DecodePcx also assumes runs and lines that end on the width (bytesPerLine
  is not read) and trusts the run counts. CreateTgaTexture copies the path into a 256-byte buffer unchecked (game
  paths only). CreateSnapshotTexture leaks its RenderTexture when the render texture cannot be made (it returns
  empty.dds then).
- **BenchmarkSystem (ce730):** pixel shaders below 1.0: g_bIsSlowMachine, water and object detail 0. Otherwise it
  loads the four governors' studies (ts_f/e/s/d_gov.nif) and ground.nif, gives the studies the TownSneakZPass shader,
  precaches them, sets the town sneak's eight-light shader constants, shows "Performing profile...", then times 16
  frames that each add one more of 16 copies (a 4 x 4 grid at a tenth of their size, drawn with the TownSneakZPass
  and TownSneakEightLight passes and the shadow manager) and 16 more frames of two passes each from a low slanting
  view; it shows the time and, when it is over 5000 ms, sets g_bIsSlowMachine, water detail 1 and object detail 0.
  It passes 1.0471976 (pi / 3) to SetCameraFov, which takes degrees: about one degree from 10000 units up, which
  does frame the 4 x 4 grid (about 140 x 100 units), so it is left alone.
- **Crew tavern textures, fixed under PIRATES_BUGFIX (changes looks):** in s_tavernTextures (325dc0) and
  s_dividePlunderTextures (325e60) the image spells every second model's plain texture "crew_N_dds" (crew_7, crew_4,
  crew_6a, crew_6b, crew_3a; checked in the image's bytes with build/prep/u099/dumpdata.py). The models' .nif files
  name "crew_7.dds" etc. (tavern_crew_7.kfm -> crew_7.nif), and crew_N_tav.dds exist in the archives, so half the
  tavern and plunder-division crewmen never get their tavern-lit textures. The fix spells ".dds"
  (CREW_SECOND_TEXTURE in scene/CrewModels.cpp): those crewmen will look tavern-lit like the others.

## 2026-11-13: terrain u121 (FLandscape, its shadow map, the shadow projector, FPropertyOverrideAccumulator)

- **FLandscape::LoadFileData (112330), fixed under PIRATES_BUGFIX:** after reading the four maps it takes the
  landscape's width and height from the last map's NiPixelData without a test, so a blend map that does not load
  (the function shows a message box and goes on to return 13) dereferences NULL first. The fix reads the sizes only
  when the pixels are there. Reached only with direct loading (InitLandscape's `direct`), which the shipped
  LoadLandscape does not use.
- **LandscapeShadowMap::CreateCellTexture (113880), fixed under PIRATES_BUGFIX:** the cell's first pixel column is
  `(cellWidth * resolution - 1) * resolution * column` (rows the same): the instructions multiply the cell's size in
  pixels by the resolution again (1138c7..1138ed). Cells start (cellWidth - 1) samples apart, `resolution` pixels each
  (the map is width * resolution pixels wide, 113d90), so the fix is `(cellWidth - 1) * resolution * column`. With
  resolution 1 both agree; Landscape.ini ships ShadowResolution 4 with ShadowMaps 0, so the shadow maps are off and
  nothing changes in the shipped game; switched on, the original reads the wrong pixels and, for cells far enough
  out, copies a negative length.
- Not bugs, left: InterpolateHeight (113010) reads one sample past the map only at the exact far corner (x == W,
  y == -H): no clamp of the next column; LoadFileData's message box has the text and the caption swapped ("Error
  loading file!" as the text); UnloadMaps does not clear m_heights / m_normals / m_blendMap after DestroyBuffer
  (OnContextLoaded sets them again before use).
- **u103's note on LoadLandscapeTexture was wrong:** it does not return when the slot is filled; it always loads
  the file and replaces the slot's base texture (only an empty slot gets its property, name and map first). So in
  LoadTerrainTextures the last terrain's texture for an id wins, not the first.
- **The +0x60 map is the blend map, one dword per sample** (GetTerrainCode reads it as the terrain code, the cells'
  GetSampleBlend as the weights); +0x58 is the terrain map, read only with direct loading (the background loader is
  given files 0 height, 1 normal, 2 blend, 4 shadow; no 3).
- The landscape's +0xa1 is not "streamed" but its opposite: with it set InitLandscape reads the maps now
  (LoadFileData), SetShadowMap loads the shadow map now, LoadCell attaches the cell itself, and the maps are freed
  with delete[] instead of DestroyBuffer. Renamed m_bDirect.
- (u086) **SetOpacity (c2200), fixed:** the opacity is percent * 0.01 and then clamped to 0..100 (0x42c80000 at
  c2249), so a percentage over 100 gives a material alpha over 1 and keeps the root's alpha property; the fix clamps at
  1.0 (the alpha property is then taken off). Only callers passing more than 100 see a difference.
- (u086) **ShowBoundingBox (c1480), fixed:** when the root's collision object has no NiBoxBV the function goes on with
  the SceneModel pointer as the box (EBP = the argument at c14d7) and draws lines from its fields; the fix returns. Its
  only caller (SetCollisionBox) sets a box just before, so the original path is not reached.
- (u086) SceneModel +ac / +b0 / +b4 are the projected-texture function's (c1ac0, not written): placed flag and the x / y
  it was placed at; SetOpacity owns only +a8.

## 2026-11-13: landscape lane, unit 2 (the terrain cells, terrain/FLandscapeCells)

Bugs fixed under PIRATES_BUGFIX:
- 118a40 `GetSampleBlend` and 118b90 `GetSampleTypes`: the loop over the five surface type bytes tests the next
  byte after counting the fifth (asm 118ae8 / 118c05: the byte at count + 1 is read before the bound test), one byte
  past the caller's 5-byte array. Harmless in effect (the count check ends the loop), but a read out of bounds.
- 11be10 `FixedFunctionCell::RemoveFromBatches`: the inner loop over a batch reads and clears the entry at the
  child's index (EDI) instead of its own counter (ECX): a geometry is only removed when it sits at the same index, and
  the read goes past the batch when the node has more children.
- 11d720 / 11da20 `ShaderCell::AddToBatches` / `RemoveFromBatches`: once the key (the geometry's shader map count)
  is in g_pCellGeometryByType, both loop back to the same lookup with nothing changed (11d93c / 11d975 jump to
  11d858; 11dbc1 / 11dba9 to 11db1a): a hang. The fix leaves the geometry out (add) or stops after the one batch
  (remove). Both are reached only for a landscape with m_bUnkA2, which LandscapeManager never sets.
- 11cf40 `ShaderCell::CreateGeometry` frees the new[]-made layers with scalar delete (as u106's efcf0).
- 118c90 `GetSampleType` gives GetSampleTypes the landscape's coordinates where it takes the cell's; reached only
  without a terrain map, which its one caller (CreateLayers) excludes.
- 11ba60 `FixedFunctionCell::AddQuad`: the sixth-type store, as u106's ee650.

Left alone: 11a830 constructs a temporary LandscapeSurfaceTypeMap (`LandscapeSurfaceTypeMap();` in the body, a
Java-style "call" of the other constructor) and destroys it at once; the table being built is empty anyway.

Found for u126 (not written yet): 11f580 clears 64 of its 256 uint type counters (`REP STOSD` of 0x40 dwords), so
types from 0x40 up start from stack garbage when the blend-texture cell picks a quadrant's dominant type.

Engine: no write to NiGeometryBufferData +0x30 in the cells' Build: they make their geometry with
QuadMeshBuilder::Create (NiTriShape / NiTriStrips constructors) and touch only the model data's colours. No
scene-object class, no slot 19 override.

## 2026-11-13: the modern build, first measurement (build lane)

The tree had never been through the modern compiler. Measured per file, no unity (tools/modern/scan.py; details and
the error classes in checks/lanes/build.md): Win32 86 of 163 files compile, x64 6. Nearly all of it is two shared
lines: audio/AudioDriver.h's `H3DSAMPLE` (Miles 9.3 has no 3D providers or 3D sample type: 68 Win32 files fail on
that alone) and, on x64 only, game/GameTypes.h's size check of `stringp` (holds a String). With the three Miles 6.6
types masked, 154 of 163 Win32 files compile and link to 536 unresolved symbols (324 data, 201 functions of which
161 sit in the 9 files that do not compile, 11 engine).

- The engine's headers were on IncludePath, so the game's /W4 applied to them (about 5,000 warnings a platform);
  they are on ExternalIncludePath now, with external warnings off.
- game/GameGlobals.cpp is generated (tools/modern/gen_globals.py) from the header and the gog image: initial values
  are the image's bytes at the global's address. The CRC table's dynamic initialiser (2bb8c0) constructs
  g_assetNameCrc with EAX = 0xedb88320 (the reflected CRC-32 polynomial) and registers its destructor with atexit.
- Eight GameGlobals.h names share an address with another (g_pCamera / g_spCamera and five more g_p / g_sp pairs,
  g_pFlagModel / g_cityFlagModel). In the matching analysis that was harmless; in the modern build each name is its
  own object, so the generator leaves them undefined until each pair is one name.
- x64 pointer truncation is rare in the transcribed code (two casts); the save structures (playerData, ship, city)
  hold no pointers and pass their size checks on x64.

Later the same night (lead's decisions, checks/lanes/build.md):
- The raw / smart-pointer twins are one variable each, the smart-pointer one (g_spCamera, g_spSceneRoot for the old
  g_pUnkWaterArg at 4e9fe8, g_spBattleModelParent, ...); no site assigned through a raw name. g_pFlagModel and
  g_cityFlagModel (46097c) are g_cityFlagModel. g_unkSailingSoundState and g_prevTownMusicVariant (4c81fc, both in
  the names tables) are g_prevTownMusicVariant: AudioControl's reset of it to -1 sits beside g_townMusicVariant = -1.
- g_remarkWriter (3264d4) holds 4f8bc0 in the image, OutputRemarkToDebugger: defined so in core/Remarks.cpp.
- g_duelAnims (322aa8) is 100 rows of 0x21 bytes (name[32], flags); row 100 at 32378c is other data. The generator
  takes the count from ROW_COUNTS; arrays the headers leave unbounded are otherwise sized up to the next labelled
  address, which was right for the eight others (g_battleButtons: {7, 1142, 772}, {-1}).
- The globals generator now covers every header's externs; sizes come from the modern x86 compiler (a probe object),
  so struct tables (ShipType, CityStats, LandUnitType, DuelStageEffect with its string pointers, LandFormationSlot)
  get their image values field by field.
- Duplicate file-scope constants were all constants, not globals: same-directory ones (scene SCREEN_ID_LOW_MASK /
  MODEL_WHITE / QUARTER_TURN, town s_tavernMinRecruits, sailing s_hudHoverQuest / s_hudHoverVillain) moved to a
  header so the unity build compiles; the cross-directory pairs (s_topPirateCount 10 vs 9, s_montalbanGold 5000 vs
  100000, s_landingPartySize, s_mapQuestCount, s_hiPerMed) are separate static constants and do not collide.

## 2026-11-13: lighting lane, the shadow volumes (u119's 10d070..10edf3, SceneModelShadow)

- How the shadows work: SceneModelShadow::Render (10d3e0) turns the world light direction (+0x14) into the
  geometry's model space (`m_direction * worldRotate`, +0x20). A dirty shadow sorts the triangles: normal . light
  < 0 goes to the cap, the others toggle their three edges in a list (10dec0), which leaves the silhouette. The volume
  (10d9c0) is the cap plus one triangle per silhouette edge to a single far point (the first edge's first vertex +
  light * 1e9), a NiTriShapeDynamicData reused while it is large enough, bound radius 1e9. It is drawn twice: CCW
  with stencil INCREMENT, CW with DECREMENT (z-pass); FShadowManager's screen polygon then darkens stencil >= 1.
- Bug fixed under PIRATES_BUGFIX: the destructor (10d2f0) frees the face normals / indices and the deformed
  vertices / normals, all new[]'d, with the scalar delete (BuildFaceNormals / BuildStripFaces do the same with their
  temporary arrays). Harmless with MSVC (the element types have trivial destructors); no visible change.
- Bug fixed under PIRATES_BUGFIX: the silhouette's vertex indices are read as signed shorts (BuildVolume's
  `movsx`), so a geometry with more than 32767 vertices would index before its vertex array. No visible change for
  the shipped models (none that large is known).
- Left alone: the constructor reads the skin instance through the node cast to NiTriBasedGeom without a NULL check
  (SceneModel::AddShadows passes any NiGeometry: a particle system flagged CastShadow would crash); only the first
  strip of a NiTriStrips casts a shadow (BuildStripFaces reads GetStripLengths()[0]); a skinned NiTriStrips would
  run FindStripSilhouette with no faces built (m_faceCount is never set); m_edgeCount is not initialised before the
  first build. All need geometry the shipped models apparently do not have.
- +0x04 (2.0 from the constructor, 0.5 from SceneModel::AddShadows) has no reader in the shadow code, the shadow
  manager or the scene models: m_unused04.
- render/SneakLighting (u098), written the same day. Left alone: AttachSneakShader compares "plane" over 4 characters
  (so anything named "plan..." is skipped, like the glows); RenderLitPass fetches a building's root once more after
  SetModelLights and drops it (a no-op once the model is loaded; not transcribed); AddStaticModel without shaders reads
  the root's texturing property even when the root is NULL; SneakShadows +0x04 (9e6, 3000 squared) is written by the
  constructor and not read in u098 (SetModelLights adds 3000 to the radius and squares it itself).

## 2026-11-13: audio lane u132 (audio/AudioDriver, the SharedSoundData members)

- **The unit is two things:** 12c980..12d4a0 are SharedSoundData's slots 2..12 with MakeSoundFileName,
  CountSoundVariants and LoadSoundVariants (into audio/SharedSoundData.cpp); 12d4b0..12f570 is the Miles driver
  (vtable 313068, 53 slots; base 313150, slots 3..52 pure except 39) in the new audio/AudioDriver.cpp / .h, which
  replaces audio/SoundStreams.h. Five driver slots are not functions in the Ghidra project (12dc10, 12de50, 12e9d0,
  12ec90, 12f340); read with capstone.
- **133c9d is `operator new[]`** (a `jmp` to operator new at 133c78), not scalar new. u131's PIRATES_BUGFIX in
  FreeMilesMemory (12a6e0) was wrong: AllocMilesMemory (12a690) allocates with new[] and delete[] is the matching
  form. AllocMilesMemory is now `new unsigned char[]` and the fix is gone.
- **PIRATES_BUGFIX, Enumerate3DProviders (12d5e0):** the "opened" flag of provider i is stored at
  g_3DProviderUsable[count] after the count was incremented (12d66d), i.e. at i + 1; the readers (b3614, b52c4) read
  [i]. So the options page judged each provider by the one before it, provider 0 always unusable, and the tail clear
  (memset from [count]) erases the last one's flag; a 64th provider writes its flag into g_3DProviders[0]. Changes
  what the options page offers.
- **PIRATES_BUGFIX, AudioDriver::GetSample / GetSample3D** (inlined in every voice slot): `index <= count`, one past
  the array. Latent (voice indexes come from AllocVoice, always < count).
- **PIRATES_BUGFIX, FreeStreams / Free3DStreams (12f060 / 12f0b0):** arrays from new[] freed with scalar delete.
- **PIRATES_BUGFIX, SharedSoundData::LoadSoundVariants (12cf90):** with a negative variant it reads every
  "name-NNN.ext" there is into the 32-entry SoundMemory arrays, unbounded; the fix stops at SOUND_VARIANT_COUNT.
  Not fixed (same kind, data-dependent): Init's streamed path writes size[variant] with a random variant below
  CountSoundVariants, also unbounded.
- **Behaviour worth knowing (not changed):** every 3D position goes to Miles with z = 0 (`push 0` for Z and a dead
  store of z into the argument slot, 12d730 / 12d750 / 12e92d): sounds are placed on the plane of the listener's
  x / y while the listener gets its real z. SetPosition3D also hands 2D samples and streams' samples to
  AIL_set_3D_position as 3D objects (6.6's m3d.cpp reads an H3D from them). The 3D-stream voice type is dead
  (CountVoices never sets m_stream3DCount); its Open passes the HPROVIDER as an HDIGDRIVER. FreeStreams does not
  close open streams. Play registers the end callback after starting the voice. SetCone's outer volume is passed
  raw (F32 in 6.6) while the angles are converted from int; nothing calls SetCone. Slot 12 (listener velocity) and
  the five 3D getters call no Miles function.
- MSS 6.6a's mss.h made `AIL_startup()` call `MSS_auto_cleanup()` (133b70: atexit of an AIL_shutdown thunk); 6.6g's
  header has that commented out and neither 6.6g's nor 9.3's lib has the function, so AudioDriver::Init registers
  the atexit itself.
- s_soundFileName (4ca640) is 128 bytes (g_3DProviderUsable follows at 4ca6c0); Init copies FindSoundFile's result
  (up to 256) into it unchecked. g_soundFilePath (4ca540) is 256 bytes, not MAX_PATH.
- The menu's g_known3DSoundProviders (4e8fc4) is an array of five `String`, built by the static initialiser 2badd0:
  "DirectSound3D Hardware Support", "Dolby Surround", "Creative Labs EAX (TM)", "Miles Fast 2D Positional Audio", "".
  menu/OptionsMenu.h declares it `const char*[5]` (same size, wrong type); left for the menu lane.

## 2026-11-13: the frame render (u093, render/FrameRender)

The frame's pass order and engine dependencies are in checks/lanes/framerender.md. Evidence for what changed:

- **Bug, fixed under PIRATES_BUGFIX: SwitchNearestLights (d0650) overruns its table.** The table is a 0x200-byte
  stack array of {int, NiLight*} (64 entries, `sub esp, 0x210`, `lea edi, [esp + 0x20]`, `add edi, 8` per light) and
  the loop over the scene root's effect list has no bound: a 65th light writes past it into the caller's frame. The
  fix stops collecting at 64 (the sneaking town, its only user, has far fewer lights).
- **Bug, fixed under PIRATES_BUGFIX: DrawSceneModelLayer (d0ab0) uses a model the lookup did not find.** The model is
  the out-parameter of the inlined NiTPointerMap::GetAt of g_sceneModelsByRoot (726ba4); on a miss it keeps the
  previous child's model, and on the first child it is EDI as loaded from `[esp + 0x14]`, the child count. The fix
  skips a child that is not a listed model's root.
- **Bug, fixed under PIRATES_BUGFIX: ParseColorText (d02e0) scans for its commas with no end test** (`inc esi; cmp
  byte ptr [esi], 0x2c; jnz` twice): a value with fewer than two commas reads and then writes a 0 past its end. The
  fix stops at the end; a missing part reads 0 (atof of an empty string).
- **Engine addition: a static filter-mapping setter at 1bf9e0** (one of docs/engine_changes.md's unread "related"
  functions): `mov eax, [esp+4]; lea ecx, [eax*12 + 0x728d08]` and three dword stores from the stack, i.e.
  `ms_akD3DFilterMapping[mode] = settings` with the FilterSettings by value. GetD3DFilterMode (1bf9b0) reads the same
  table. Only caller: d05f0 (SetTrilinearFiltering, from LoadConfigFile). render/EngineExtras.h's SetD3DFilterMode.
- d0cd0's first byte (4cab6d), which makes the frame only Sleep(20), is BinkMovie::ShowFrame's "frames left" flag,
  now `g_bMovieHasMoreFrames` (platform/MovieAndGamepad.h); 4cac44 (g_unkMessageBoxAnchor) is a pending screen-flash
  duration: the frame takes a value above 0 as its second argument and zeroes it.
- The game's texture accumulator (vtable 30dfa0, d1240 builds it with NiTextureAccumulator's constructor and its own
  vtable store) overrides only RegisterObject (slot 15, dae80): NiTextureAccumulator::InsertObject with the hash key
  base texture + decal 0 texture * sizeof(NiTexture) (`imul eax, eax, 0x38`) and without the base class's alpha test
  (14b840 sends blended geometry to the back-to-front list; dae80 never does).

## 2026-11-13: engine lane: what port.patch now gives the game, and 1.2.2 loads every shipped NIF / KF / KFM

checks/lanes/engine.md has the detail; the facts worth finding by grep:
- **1.2.2's NiStream loads all 11,039 shipped model files** (1,249 .nif, 8,610 .kf, 1,180 .kfm; x64 and x86; test
  tests/engine/nifload.py): every block parses to exactly the end of its file, so Firaxis's engine wrote no extra
  field in any block. Versions: 10.1.0.0 9,652, 10.0.1.0 200, 4.2.2.0 5, 4.2.1.0 2. The .kf files load into 1.2.2's
  interpolator NiControllerSequence through its old-animation conversion.
- **The game needs NiOldParticle** (NiParticleSystemController and its modifiers: 26 effect NIFs; the image links
  1.1.2's NiOldParticle.lib). tools/gamebryo/port.py now builds it; `props` lists it.
- **The shipped .kfm files are trivial**: all "Version 1.0" ASCII, DEFAULTPATHS 1 with NULL paths, no transitions,
  no layer groups. The KFM transition queries (GetTransType etc.) always answer "no transition".
- **No shipped NiTriStripsData has more than one strip** (5,638), and the game builds its own with 0 or 1: engine
  change 7 (the start index) cannot change what is drawn. The trail and the wake (0 strips) draw non-indexed on both
  engines.
- **Change 3's hook is dead**: its only call is on the renderer's default shader, always NiD3DDefaultShader (empty
  body). Not ported. Changes 5 (white texture, caps) and 6 (texture manager flag) are dormant; not ported.
- **The game's animation code is written to 1.1.2's controller model** (sequences as arrays of NiTimeControllers
  with priorities; FAnimation::GetSequenceTime / SetSequencePhase, SceneModelAnimation's constructor). 1.2.2's
  sequences hold interpolators and controllers have no priority, so `FindHighestPriority`, `GetPriority`,
  `GetManagerUpdate`, `GetCount` / `GetControllerAt` / `GetObjectNameAt(i)` are a game-side PIRATES_MODERN port, not
  engine additions. The KFM members, `SetGlobalTransform`, `SetCumulativeAnimations`, `Blend` / `StopBlend`
  (1.2.2's BlendFromPose, by its own header's word) are in the patch.
- EngineExtras.h's `DropReferenceKeepObject` reached the count at offset 4: wrong on x64 (8). The engine member
  replaces it under PIRATES_MODERN.
- The first sample run of the load test reported 9 link-phase access violations that never recurred (four more
  sample runs, two full runs): unexplained; the files are listed in engine.md.

## 2026-11-13: audio lane u133 / u134 (MusicPlayer::Play, Sound2D, Sound3D, SoundScapeInstance)

- **Sound2D and Sound3D share slots 6..46 only.** From slot 47 the tables differ (Sound2D 47 is SetPan, Sound3D 47 its
  volume update). 44..46 take the class's own params / settings struct through `void*` (Sound2D's GetSettings
  copies 13 dwords at +0x24, Sound3D's 0x21). `Sound`'s slots are now pure (it has no vtable in the image).
- **Bug fixed (PIRATES_BUGFIX), Sound3DLess (1337b0):** the comparator the 3D voice stealer sorts with calls
  `GetPosition` on a NULL listener: `XOR EBP,EBP; CALL [g_audioSystem vtable + 0x38]` (GetListener, result
  dropped); `MOV EDX,[EBP]; XOR ECX,ECX; CALL [EDX+0x20]`. Any time the 3D voices run out (Sound3D::Open ->
  StealVoice3D, 12a1b0 calls it directly at 12a201) this dereferences address 0. The fix uses the listener
  GetListener returns (it makes one on first use).
- **Bug fixed (PIRATES_BUGFIX), Sound3D::Init (131f90):** it tests `m_soundDefines[soundId].compressed` (refusing
  MP3 defines for 3D) with no range check, and PlaySoundFile3D gives its sound id -2: a read 0x98 bytes before the
  table, whose garbage byte can refuse the sound (which then leaks from the pool). The fix reads the define through
  GetSoundDefine and treats "no define" as not compressed.
- Settled, not a bug: MusicPlayer::SetVolume ignoring volumes <= 0. The options screen's music slider sets the
  VC_Music channel (OptionsMenu ApplyVolumeSlider), which the sounds' mix volume multiplies in; SetVolume is reached
  only by Play's same-track branch and command SetMusicVolume (the sailing town ambience).
- Gate: FadeIn 131730 (Sound2D), GetPitch 1332a0, GetCone 1335c0 and AddFlags 133770 (Sound3D) are functions of
  their own (vtable slots) that the Ghidra facts merged into the function before; the gate reports "no function at
  rva" for their claims until the facts have those starts.

## 2026-11-13: scenemodel lane, the projected texture (c1ac0) and the sword trails' list

- **SceneModel::DrawProjected (c1ac0)**: the land battle's ground marks (the movement arrow "XLandBattleArrow.dds",
  size 45; the fire targets "lb_target.dds", 45 or 60). Takes a free copy with its own geometry (GetFreeInstance(1)),
  Attach(100); returns at once (marked drawn) when the copy is already at (x, y) unless the flag in AL. The
  "ProjectedPlane" NiTriStrips of Projected.nif gets 81 vertices from the table at 326248 (81 signed (column + 1,
  row) byte pairs, a 9 x 9 grid in strip order), each at the terrain's height (FLandscape::GetHeight at the sample,
  less m_waterLevel * the terrain's ZScale) around the heightmap sample at or below (x, y) (truncation by __ftol2
  of (x / m_worldDivisorX - xPos) / m_scaleX); bound centre 0, radius 6 rows. The root goes to that sample * the
  world divisors, z 30. The base map's texture transform (made with translate 0, rotate 0, scale 1, centre 0.5,
  MAX_TRANSFORM when there is none): centre 0.5 +/- (w * 0.125 * 0.5) / w (always 1/16; NaN if a texture fails to
  load, w is then 0), translate 0.2 * (x - root x) / m_scaleX (and y), rotate heading * 2pi / 2^32 (double
  constant 3136a8), scale 2.35 - size * 0.01 * 1.35 clamped to [1, 2.35]; UpdateProperties on the strips. Only the
  vertices are rewritten when the root's x or y changes.
- **Bug fixed (PIRATES_BUGFIX)**: FindTerrainAt's -1 (no terrain holds (x, y)) indexes m_terrains / m_configs at -1.
  The fix draws nothing there (and clears m_bProjected). The land battle's marks are on the battle's terrain, so
  no visible change is expected.
- **The sword trails' list** (was UnkNodeList, now TrailList in render/FTrail.h; g_pTrailList 4c97cc): an
  NiTArray<FTrail*> (10, growth 10; vtable 311994, deleting destructor 114060) and an NiNode the frame draws
  (SCREEN_DRAW_NODE_LIST). Add (c2f00) removes the trail first, appends it (NiTArray::Add inlined: SetSize f5670 /
  SetAt f5720) and attaches its geometry; Remove (c3000) detaches the geometry (NiNode slot at +0x74, past the
  added virtual) and RemoveAtAndFill's the trail after a search up to the allocated size; Update (113fe0, once a
  frame) runs FTrail::Update on each of the effective size and takes off a faded one, releasing its geometry. A
  trail moved into the removed slot is updated one frame late (harmless: Update works from its own last time).
  FTrail::Start (c2f70) switches a trail on (the duel, before Add).
- **SceneModel +0xb8** is written only by Reset (-1): every other `[reg + 0xb8]` read in the corpora is on an NiNode
  (its child array), a terrain, the stream controller or a stack slot. Named m_unusedB8.
- **SMF_NO_SORTER (0x40000)**: LoadCharacterModel (af680) sets it for a model loading in the background instead of
  calling SetNoSorterAll(root, true) at once; ApplyLoadFlags (bae36) does that call once the root is in.

## 2026-11-13: the audio port (AudioDriver under PIRATES_MODERN, Miles 9.3)

Handoff, the call-by-call list and the by-ear checklist: `checks/lanes/audioport.md`. Facts it rests on, from the
6.6g source (`milessrc/src`) and the 9.3b SDK source (`D:\vault\milesss-v9.3b\win\sdk\src\sdk`, used for 9.3's
side only):

- **The default 3D provider shares the digital driver's voices.** "Miles Fast 2D Positional Audio" (mssbase.cpp,
  the first of the game's preferred list, and what an empty Config.ini `3DAudioDriver` gets) takes an HSAMPLE of
  the primary digital driver for each 3D sample (`AIL_allocate_sample_handle(dig)`, mssbase.cpp 914; `dig =
  AIL_primary_digital_driver`, 1909), and forwards start / stop / resume / end / status / offset / loop count to
  it. So with 6.6's default pool (DIG_MIXER_CHANNELS 64) CountVoices gets 64 3D, 0 2D, 10 streams: 32 3D, 22 2D.
  9.3's default pool is also 64 and its 3D voices are HSAMPLEs of the same driver, so the modern build gets the
  same counts without `AIL_set_preference` (the original sets no preference). med2 raised the pool because its
  old provider had a pool of its own; Pirates!'s default did not. A hardware provider (EAX, DS3D) had its own
  pool (64 3D, 54 2D); the modern build has nothing to choose there.
- **Fast 2D's 3D model against 9.3's.** Same falloff (`min / (min + rolloff * (d - min))`, mssbase.cpp 317;
  9.3 SS_default_falloff_function_callback), same max-distance mute on by default (`mute_at_max = 1`; 9.3
  DIG_3D_MUTE_AT_MAX YES), same default distances (200 / 1), same `pow(volume, 10/6)` volume curve, same doppler
  inputs (distance factor used only there). Different: Fast 2D splits the level left / right linearly by
  `acos(dot(up x face, dir)) / pi` and takes 3 dB off behind the listener; 9.3 pans by speaker positions with
  constant power. Fast 2D registers no cone function: cones did nothing in 6.6. Its 3D sample file is mono PCM
  .wav only (M3D_set_3D_sample_data), and setting it resets distances, volume, orientation and velocity but keeps
  the position.
- **2D handles given to AIL_set_3D_position** (SetSamplePosition3D, SetStreamPosition3D and the stream helpers):
  6.6g's AIL_API_set_3D_position reads the handle as an `H3D` descriptor (m3d.cpp 1046): `actual` is the
  sample's "HSAM" tag, `owner` its HDIGDRIVER used as a provider index into RIB's provider list. Not a 3D object,
  so it gets no position (or the read faults; 6.6a not checked). In 9.3 `AIL_set_sample_3D_position` on an
  HSAMPLE turns it into a 3D sound (m3d.cpp 637, `is_3D = TRUE` until the next init), which would make 2D
  sounds and streamed 3D sounds positional. The modern build makes no call for them.
- **End callbacks keep their meaning in 9.3.** AIL_register_EOS_callback: called when the mixer finds the sample
  done (wavefile.cpp 11235 / 12464) and from AIL_end_sample on the caller's thread (7831), as in 6.6 (6.6's
  provider registered its 3D callback as the HSAMPLE's EOS, mssbase.cpp 585). Stream callback: called from the
  background service timer once the last buffer has played (mssstrm.cpp 221). Both under Miles's mutex. No
  polling is needed.
- **AIL_set_redist_directory in 9.3** is relative to the Miles DLL's directory unless absolute (rib.cpp 2152), and
  that directory is searched too; the modern build gets 9.3's plugins in `miles\` next to the exe.
- **9.3's AIL_shutdown is guarded** (`AIL_didaninit`, mssdbg.c 344), so the original's atexit shutdown after the
  driver's own is harmless.

## 2026-11-13: engineport lane: the 1.1.2 controller model on 1.2.2 (checks/lanes/engineport.md)

- **1.1.2's controller time and 1.2.2's sequence time are the same quantity.** Image: `NiControllerSequence::
  PerformAnimation` (0x16ff00) sets the offset to -time on the first update and calls each highest-priority,
  manager-updated controller's Update(offset + time); `NiTimeController::ComputeScaledTime` (0x1528d0) stores that
  input as m_fLastTime and accumulates (delta * frequency) into m_fWeightedLastTime, scaled = weighted + phase.
  1.2.2's `NiControllerSequence::Update` / `ComputeScaledTime` do the same with one frequency, phase and last time per
  sequence; Deactivate's offset update is the same formula in both (0x16e810). So FAnimation's per-controller
  SetFrequency / SetPhase map onto the sequence's, and GetSequenceTime (1.1.2's inline GetLastTime written out) onto
  `GetLastTime()`. Only the stale-time case differs (every controller outranked).
- **GetSequenceTime is unreachable now**: Activate calls it only when FAnimation::Load's second argument is set, and
  both callers (FxWidgetBase) pass 0.
- **1.2.2 keeps the old .kf's controllers.** Its loader of pre-10.1.0.104 sequences (`LinkObject` / `PostLinkObject`
  -> `AddNameControllerPair` -> `ConvertOldNameControllerPair`) makes one interpolator slot per controller interpolator
  and stores the controller in the slot; `GetControllerAt` returns it until `StoreTargets` binds the sequence to a
  manager. SceneModelAnimation never binds its sequences, so it can keep driving the controllers itself. The loader
  also overwrites every controller's cycle type, frequency and phase with the first controller's (REVERSE -> LOOP);
  SceneModelAnimation's m_cycleType (the last controller's in 1.1.2) can differ for a .kf that mixes cycle types.
  Not measured.
- **1.1.2's Blend(time, ratio, first)** (image: NiAlphaController 0x181c80 read in full: save the target's value
  when first, force, Update(time), value = ratio * new + (1 - ratio) * saved, bump the material's revision;
  NiKeyframeController 0x1802d0: the same per transform part, only for parts with keys, rotation by Slerp after
  negating the saved quaternion when the dot product is negative, |scale|). Base 0x152750 calls one virtual and
  discards it; NiVisController's and NiPSysEmitterCtlr's slot is a bare `ret 0xc` (0x1b0030). Slot 24 of the
  controller vtables (0x2c4cb8, 0x2c4e00). Ported as an engine member (engineport.md).
- **Controller classes in the 8,610 shipped .kf** (header block-type tables, build/tmp/engineport/kftypes.py):
  NiKeyframeController, NiVisController, NiAlphaController, NiMaterialColorController, NiTextureTransformController,
  NiLightColorController, NiPSysEmitterCtlr and five NiPSysEmitter*Ctlr float controllers; all single-interpolator in
  1.2.2.
- **D3D9 linked statically in the modern build** (user via the lead): the engine's `IsD3D9Create` and the game's two
  LoadLibrary sites (Renderer.cpp) call `Direct3DCreate9` from d3d9.lib, so DXVK's d3d9.dll beside the exe is bound
  by the loader before anything could load the system one.

## 2026-11-13: landscape lane, the blend-texture cell (u126's 11f090..11ffcf) and u122

- **Render modes 1 and 3 are never used by the game**: LandscapeManager::LoadLandscape passes only LRM_FixedFunction or
  LRM_Shader to InitLandscape (its only caller). Mode 3 (113e60, vtable 311864 -> 113e90) makes the BlendTextureCell
  (vtable 312970, 0x88); mode 1 (113ed0, vtable 31185c -> 113f00) the cell of vtable 312d20 (1252c0, 0x64, u129).
  FLandscape +0x10 (m_meshType, was m_unk10) is the eQuadMeshType those cells build (LandscapeManager passes 1,
  strips); the 312d20 cell switches on it too, with 2 = FTerrainTriShape.
- **Fixed under PIRATES_BUGFIX** (all on the unused mode 3 path):
  - BlendTextureCell::GetDominantType (11f580): `memset(counts, 0, 256)` over `unsigned int counts[256]` clears 64
    counts (REP STOSD, ECX 0x40); the surface types are characters ('A'.. are past 64), so their counts start from
    stack garbage.
  - The TerrainAlpha01..15 table (4ca4f8) holds raw NiSourceTexture pointers with no reference: the texture dies with
    the last shader map using it (a cell unloaded) and later cells attach a freed texture. The fix takes a reference.
  - The cell's layer records (0x10) and their builders (0x38, with QuadMeshBuilder's arrays) are never freed: the
    destructor only empties the array (inline NiTArray::SetSize(0)).
- **Fixed under PIRATES_BUGFIX, gameplay-visible**: DistanceToSegment2D (114da0, LandscapeManager's surf-line
  distance e85c0). Its projection is `(p.x - s.x) * (e.x - s.x) + (p.y - s.x) * s.y * e.y` (asm 114e25..114e49:
  FLD [+0x20] s.y, FMUL [+0x28] e.y, times (p.y - s.x)), not divided by the length squared and compared with 0 and
  1 as a fraction; and a segment shorter than 0.005 returns 0 for every point. The fix projects properly and measures
  to a zero-length segment's start. The original's distances are mostly to the nearer end point.
- **Left alone**: IntersectSegments2D (114ae0)'s nearly-parallel branch tests a1.x / (b1.x - b0.x) against
  a1.y / (b1.y - b0.y) (not a parameter along b), and when a0 passes it writes *hit = a0 and returns false (a1 returns
  true). Wake (e1510) only uses true results. BlendLayerBuilder::Create (11fd80) calls CreateColors(false) and never
  fills the colours its vertex colour property reads.
- The blend-texture and fixed-function cells' vtables share five bodies (11b0d0, 11bd20, 11be10, 11b780, 11fba0):
  written once as FLandscapeCell::SetLayerShadows / AddLayerToBatches / RemoveLayersFromBatches / FillHeightVertices /
  FillNormalsFromMap, the two classes' overrides call them. The blend cell does not derive from FixedFunctionCell:
  its destructor goes straight from vtable 312970 to 311fbc.
- **FTerrainTriShape** (vtable 312d70, NiTriShape-derived, 0xd4, ctor 126e60): does **not** override slot 19 (it holds
  1340b0 as NiTriShape does). It overrides slot 1 (GetRTTI, 126ff0) and slot 28 (126f70, RenderImmediate; the SDK's
  slot 27, one further for the added virtual). **126f70 writes NiGeometryBufferData +0x30**: before
  NiTriShape::RenderImmediate it clamps the current level (+0xce) below the level count (+0xcd), sets the data's
  triangle count (NiTriShapeData +0x3c) from the level's entry and `m_spModelData->m_pkBuffData + 0x30` to the
  level's first dword, the index of its first triangle (126e60 fills the 12-byte levels: {start, vertices, triangles},
  level 0 {0, n*n, 2(n-1)^2}, each next one on a grid of (sqrt(previous vertices) - 1) / 2 + 1 starting after the
  previous level's triangles * 3 indices). So the added dword is the base index into a shared index buffer, the
  setter engine change 7 was missing. Not transcribed yet.
- Engine access: NiParticleSystem::FindMinBeginKeyTimeRecursive is protected in the SDK and 1.2.2; the game calls it
  (ParticleSystemFunctor 115270). render/EngineExtras.h's NiParticleSystemAccess reaches it.
- Tree fixes: render/Renderer.cpp's DestroyRenderer released a duplicate global (g_spUnkEntityModel, game/GameGlobals.cpp)
  instead of the selection cursor's model (4ea52c, now g_spSelectionCursor in render/FEntity), and called a stub
  singleton for 4ca53c, which is the Profiler (core/Profiler.h).

## 2026-11-13: the logic oracle, first behaviour test against the original (checks/lanes/oracle.md)

- **Two processes compared by data.** `tools/oracle/dump.py` runs the GOG exe under a ctypes debugger
  (`tools/oracle/dbg.py`, WOW64 contexts, int3 breakpoints, no GUI), skips the movies and the inactive-window wait by
  force-returning, jumps from the main menu (2b825) to the new-game InitializeWorld call (2bdca), and dumps the
  regions of `tools/oracle/regions.py` before and after. `tests/logic/` builds the transcribed InitializeWorld
  headless (x86, `/FORCE:UNRESOLVED`, generated variable definitions, 8 stubs) and runs it from the original's entry
  state. `tests/logic/run.py worldgen`: three seeds in 19 s from clean. README there.
- **Random state**: msvcr71's rand state is per thread (`_tiddata + 0x14`). Pinned by writing the seed at the game
  thread's first rand after the entry (break at rand + 5, EAX = _tiddata) and replacing the k-th srand argument
  with seed + k + 1 (InitializeWorld reseeds from timeGetTime twice, in MarkRandomSettlement / MarkRandomMission).
  Our side links msvcr71's LCG with the same rule. The state after the scenario agrees (same number of draws:
  ~165,000 per world).
- **Result**: 24 of 28 regions identical for seeds 1-3, including every place's position, kind, nation, size and
  name. The rest is one transcription error: InitializeWorld's era / coast / shore loops run over CITY_COUNT, the
  original's over the 44 major cities (bound 8610e8); with MAJOR_CITY_COUNT all 28 match (patch in
  tests/logic/patches/, src/ not changed).
- **Found on the way** (lane file has the evidence): TextFormatter::LoadTokens leaves TextVariable::values
  uninitialised (the original zeroes it, f58fe); the AssetIndex constructor's first and third arguments reach Mount's
  two ScanArchives calls swapped (d4b00 -> fc0b0), so InitEngine's index also scans the drive root (2.1 M entries);
  g_emptysStr needs its characters right after it (EmptyChars is &g_emptysStr + 1); g_remarkWriter has no definition.

## 2026-11-13 (later): oracle fixes in src/, the monthly scenario, the standing check (checks/lanes/oracle.md)

- **Fixed** (each against the listing): InitializeWorld's three city loops over MAJOR_CITY_COUNT; TextVariable's
  constructor zeroes `values` (f58fe); AssetIndex's constructor parameters are (sourceDir, virtualRoot, dir, ...):
  the original forwards its 1st argument to Mount's unguarded ScanArchives (the source) and its 3rd to the guarded
  one (the copy destination), Mount and the callers were right; the shared empty string is one object,
  `g_emptyStringBlock` in core/String.cpp (header + terminator), and g_emptysStr / g_emptyStr are gone.
- **Monthly scenario**: the debugger calls OnNewMonth (60480) on the game thread from the career's start state
  (PlayCareer after the warm-up, 72474), 24 times, the clock advanced a month before each; ShowMessageBox forced to 0.
  Our side loads the same start state. 20 seeds x 24 months identical in all 27 compared regions and the random
  state; a .data diff around every month shows nothing written outside them. A deliberate mutation is caught.
- **Standing check**: `python tests/logic/run.py --all --seeds 20`: all identical (worldgen and monthly), about
  140 s. Struct layouts now come from GameTypes.h (tools/oracle/layouts.py), rvas from tools/oracle/symbols.py,
  renames through tests/logic/sync_names.py; operator new poisons by default.
- **Evening**: monthly variants (repairs, desertion, starving: start-state edits written into the original's memory)
  20 x 24 months identical; the tests now load the original's whole .data image (610 plain-data globals) before the
  regions. Land battle stepped from the debugger (StartLandTurn / SetUpLandBattle called on the game thread, the
  troop placement screen answered Escape, 600 frames of RunLandBattle's frame with scripted orders and clock, ground
  heights and animation lengths recorded and replayed): two fixes in src/ (RunLandUnitAI aims at the target's last
  seen place, 33445; GetAxisAlignedDistance's read past g_sinTable is the audio delay histogram's first count in the
  original, now 0: open question for sound-on play), 18 of 20 seeds identical; 13 and 15 localised to the firing
  cycle, not fixed (checks/lanes/oracle.md). OrderLandUnit reads Ctrl from the live keyboard: pinned on both sides.
- **Night**: land battle seeds 13 / 15 were the harness (the stubbed land sounds skip a ground-height query the
  replay must see); fire orders (DrawLandBattle called in the original, its writes and random draws replayed),
  concede and rout scripts to the end of the battle, all 20 / 20. Save round trip: our SaveGame of the original's
  career state is byte-identical to the original's own save (with and without a fleet and deliveries, 20 seeds each)
  and our LoadSavedGame restores the original's file exactly. The original's single-instance check is stubbed (it
  would front the user's running pirates64.exe). checks/lanes/oracle.md.
- **Desktop**: the original never shows on or touches the user's desktop: windowed device (checked at CreateDevice),
  windows off-screen and never activated, no display-mode / Num Lock / focus / cursor calls. A desktop of its own is
  not an option: Direct3D 9 cannot create a device there ("Unable to initialize DirectX").

## 2026-11-13: gap sweep (checks/lanes/gaps.md)

- `tools/plan/gaps.py` lists the game band's functions that are neither claimed nor identified; 206 at the start,
  29 left (all the terrain follow-on worker's). `checks/extra_functions.tsv` adds 13 function starts Ghidra had run
  into their neighbours (fnmap.Image reads it); `checks/names/gaps.tsv` identifies the engine / library / compiler
  code of the band.
- PIRATES_BUGFIX in ShowGamepadReconnectScreen (f0560, platform/Gamepad.cpp): the screen starts each player as
  "connected = missing, done = not connected" (0f05a2..0f05d4: SETNZ into the missing flag, SETZ into the done
  flag), so the player whose pad was pulled counts as answered at once and the other is told to reconnect; the fix
  starts missing = not connected, done = false. Player 2's reconnect message formats g_playerGamepadPorts[0]
  (0f09d0: `MOV EDX, [0x8caba8]`); the fix passes [1]. Unreachable on the PC (no pad removal is ever reported).
- The screen-state stack (3268f0) and the world-lights stack (326810) are static objects of a stack class with a
  virtual destructor (vtables 30c160 / 308c68), not plain arrays; the source keeps the globals (same behaviour).

## 2026-11-13: the original's bug fixes in three classes; gameplay fixes switchable per fix

User decisions (docs/features/DECISIONS.md, STYLE.md "Bugs in the original"): invisible fixes and fixes to what is
seen or heard stay always-on `PIRATES_BUGFIX`; fixes that change play are on by default with one `Config.ini` key
each (`[Fixes]` group, `eGameplayFix` / `IsFixEnabled` in game/GameGlobals.h, keys and load / write in
platform/WinMain.cpp under PIRATES_MODERN; a missing key is written back at load so the file lists them all).

- Moved from PIRATES_BUGFIX to IsFixEnabled (gameplay): LandBattleSighting (OrderLandUnit's column vs the town's
  row), LandBattleRockStep (OrderLandUnit's x / y left in the rock cell: the melee high-ground edge),
  DefenderPathCost (LandPathStepCost), MerchantEscort (RunBattleShipAI), FleeingTraderHeading (MoveShip),
  ShipUpgradeRoll (SpawnDeliveryMission, carrier and hunters), CrewOverflow (UpdateCrewAndCargoAllocation),
  FleetSpeedCapacity (IsFleetSpeedReduced), ClosestVillainQuest (GetClosestVillainQuestInfo), SurfDistance
  (DistanceToSegment2D), LandingPartyBackUp (PlaceLandingParty).
- New, gameplay: TreasureTemples (InitializeWorld lets land-count-9 cells through the feature pass's skip, so the
  temple branch can run; the landmark branch needs 4 or less and is unchanged, but the temples' rand() calls shift
  the rest of the generator); AxisDistance (GetAxisAlignedDistance folds a second-quarter angle to 0x3fffffff - a,
  as SafeGetAxisAlignedDistance folds the heading, instead of the original's 65535 - sin(a)).
- New, always on (sound): the three timers in audio/AudioControl.cpp (g_surfTimer, g_sneakGuardTimer,
  g_sneakMusicTimer) add the time since their own last update (a per-timer stamp set when the sounds start) instead
  of GetElapsedTimeMs. g_sneakGuardSteps feeds only AreGuardsNear, which feeds only the sneak music state.
- Kept always on though they touch numbers: GetAxisAlignedDistance's last-step read past the sine table (the
  original's value there is whatever int follows the table, which the modern build does not reproduce anyway);
  MoveShip's top-pirate port roll (the fix keeps the original's rolls and result wherever the original ends);
  ChooseSailingDirection's x bound (only past the map's east edge); GetDirectionOfOffset's ninth pass (it matches
  only the offset (0, 2), which no caller passes).
- SurfDistance: DistanceToSegment2D's only caller is LandscapeManager::GetSurfDistance, whose only caller is the
  surf sound's volume (UpdateSailingSounds). By its effect it is a sound fix; it is a gameplay fix because the user
  listed it so.

## 2026-11-13: landscape lane unit 4: render mode 1 (VertexChannelCell, FTerrainTriShape), FxText, terrain quality

Render mode 1 (u129 1252c0..126ff0, u122 113ed0 / 113f00) is written in terrain/FLandscapeCells as
`VertexChannelCell` / `LRM_VertexChannels`: a shader cell that puts the surface weights in the vertex colour (four)
and in texture coordinate sets 1.. (two each), the shader map of each weight being its surface type's texture; the
shader is "%s%dB%s%d" from two strings (4cad34 / 4cad38) that nothing in the image writes, so the name would print
"(null)". Whole cells share their texture coordinates and index lists through a cache by size (4ca4f4). With the
landscape's mesh type 2 the geometry is `FTerrainTriShape` (the image's RTTI name): one index list holding levels of
detail 1, 2, 4.. samples apart (counted into 4cad78 by FillIndices, read by CreateGeometry), whose RenderImmediate
sets the triangle count and NiGeometryBufferData +0x30 (engine change 7) to the level's; the level (+0xce) is only
ever clamped, never set, so it is always 0 and its start index 0.

**Reachability**: none of it runs in the shipped game. FLandscape::InitLandscape's only caller is
LandscapeManager::LoadLandscape (e6ac0), which sets each terrain's render mode itself (0 or 2) before the call and
passes mesh type 1 (strips); mode 1's CreateCell (113f00) is reached only through its vtable (31185c), made by
GetVertexChannelRenderMode (113ed0), which only InitLandscape's case 1 calls. FTerrainTriShape needs mesh type 2.
So the engine-change-7 start index has no writer that runs: render/EngineExtras.h's SetGeometryStartIndex does
nothing under PIRATES_MODERN (1.2.2 draws from index 0, the only value ever written).

Fixed under PIRATES_BUGFIX (all in unreachable code, no visible change): DestroyVertexChannelCellGlobals (1254f0)
frees each cache entry's arrays but not the entry; CreateGeometry (125590) frees the new[]'d weight layers with
scalar delete; FillVertices (125bf0) scales y by m_scaleX (125c7c `fmul [ecx+0x34]`; FillHeightVertices uses
m_scaleY); FTerrainTriShape has no destructor (vtable 312d70 slot 0 is NiTriShape's 151930), so every shape leaks
its level table.

Left alone: FTerrainTriShape's level table is allocated 16 times larger than needed (byte 3265e0 = 16, no other
reader); FillIndices' height-based diagonals (FLandscape +0xa6, now m_bDiagonalsByHeight) are never switched on.
FxText::LoadBinary (1147a0) reads a font path of the stored length into a 512-byte stack buffer without a bound
(the game's own .nif data only). FxText::SetBackground with FTF_MIDDLE makes the pane two line heights tall (from
+h to -h).

## 2026-11-13: packaging: Miles 9.3's plugin search, D3DX's compiler, DXVK 3.x (checks/lanes/packaging.md)

- **Miles 9.3 plugin search** (milesss-v9.3b rib.cpp 2124..2191, wavefile.cpp 4053): `*.mix`, `*.asi`, `*.flt` by
  one FindFirstFile each (no recursion) in the Miles DLL's directory, then in the redist directory, which a relative
  path puts under the DLL's directory (`IS_X86` is defined on Win64 too: rrCore.h defines `__RADX86__` with
  `__RADX64__`); AIL_set_redist_directory appends the separator. So the original's 6.6 plugins in the game folder's
  `Miles\win32` are never scanned by our mss64.dll; ours went to `miles9\` anyway, because `miles` is that same
  folder (case-insensitive) and an uninstall should be "delete miles9\".
- **D3DX9_43 loads `d3dcompiler_43.dll` by name** (string in the x64 DLL, not an import) to compile HLSL, i.e. the
  game's .fx effects. Not part of Windows: shipped, and the vcxproj copies it.
- **DXVK 3.x needs a Vulkan 1.4 driver** (DXVK wiki, Driver-support); 2.x needed 1.3. DXVK's d3d9.dll does not import
  vulkan-1.dll (loads it at run time), so without Vulkan `Direct3DCreate9` fails and the game shows its own message
  rather than a loader error.
- **The original's start-up writes** (platform/Application.cpp): RegisterSaveFileAssociation writes
  HKCR\.pirates_savegame and HKCR\pirates_savegame\shell\open\command = `<GetModuleFileName> /FXSLOAD="%1"`, and only
  when the exe's version resource has major < 1: never for the original (1.0.2.0), every start for ours (no version
  resource). CreateShortcut writes `Saves.lnk`, `Config.lnk`, `KeyMap.lnk` into the current directory (the game
  folder, not the Start menu), only when absent. Both are off in the modern build unless Config.ini asks.
- **d3d9x64.dll** (user: rename DXVK so the original keeps working): x64 imports Direct3D 9 from `d3d9x64.dll` through
  an import library made from `third_party/d3d9x64/d3d9x64.def`. Only `Direct3DCreate9` is called (game and
  `NiDX9Renderer.lib`); no engine library or `d3dx9.lib` has `/DEFAULTLIB:d3d9`. DXVK 3.1.1 keys nothing on its own
  file name. Side effect: **D3DCompiler_43 loads `d3d9.dll` by name** (GetModuleHandle, else LoadLibrary) for
  `Direct3DShaderValidatorCreate9` when validating compiled shaders, so the system d3d9 can join DXVK in the process;
  D3DX9_43 only looks for an already loaded `d3d9.dll` (DebugSetMute). Details: checks/lanes/packaging.md.

## 2026-11-13: alt-tab and window modes (checks/lanes/alttab.md)

- **NiDX9Renderer 1.2.2's Recreate re-creates every NiRenderedTexture itself** (`m_kRenderedTextures`,
  NiDX9Renderer.cpp 823..933) and calls the reset notifications before and after `Reset`. Every render target the
  game makes is an NiRenderedTexture, so the Bink frame surface (BinkMovie, D3DPOOL_DEFAULT) was the only game-owned
  object a Reset could fail on; it now goes through `AddResetNotificationFunc`. The movie loop never calls into the
  engine except for subtitles, so ShowFrame triggers LostDeviceRestore itself (a ClearBuffer).
- **LostDeviceRestore is protected** in 1.2.2; ClearBuffer, SwapBuffers, BeginFrame are the public ways to reach it.
- **WM_ACTIVATE alone** (the original) pauses the game when its own message box takes activation and, on a restore
  from the taskbar, arrives with the minimised flag set; the modern build follows WM_ACTIVATEAPP plus WM_SIZE.
- **Mouse coordinates** are window pixels throughout the game (Input.cpp FilterInputMessage divides by
  g_windowWidth); a borderless window larger than the back buffer is handled by scaling the message's lParam once,
  in PiratesApp::HandleMessage, before anything reads it.

## 2026-11-13: x64 reaches the main menu (build lane)

pirates64.exe runs from WinMain to the main menu's frame loop (checks/lanes/build.md has the crash table). Findings
that are facts about the original:
- **NiFile's create callback is the game's from the start.** NiFile::GetFile (fcad0) is `jmp [326594]` and 326594
  holds fcaa0 (AssetFile::Create) in the image; AssetMissing (fca80, 0 when the file exists) is called directly by
  the engine at 539ee6, 54b30c, 561ec7, 5c8932 (constant-folded NiFile::Access). Every engine load goes through the
  asset index. docs/engine_changes.md 9.
- **g_mainThreadId (4e8fdc) = GetCurrentThreadId()**, by the static initialiser 2baf40; nothing else writes it.
- The image's __xc initialiser table is 466 entries at 317004..31774c (tools/modern/initializers.py).
- Gamebryo 1.2.2's NiTPointerAllocator<unsigned int> pools hold 4-byte elements; on x64 the lists' NiPointer
  elements are 8: port.patch moves the pools to size_t (same type on x86).

## 2026-11-13: widescreen (checks/lanes/widescreen.md)

The design's 12 groups are in, under PIRATES_MODERN (render/Widescreen.h is the one helper). Facts found on the way:
- **The HUD text's size does not depend on the window** (DrawHudText's raster size and node scale cancel), as the
  design said; the height measurements (GetHudTextHeight and its copies) mix W with 480 / H and are what is off.
- **FxScrollableArea is never made**, so g_interfaceClipRect stays 0 and the widgets never set a scissor rectangle:
  nothing in the scissor path depends on the screen's shape.
- **The snapshot textures ("SNAP", "SNAPALL", "SNAPWITHMENUS") are rendered**, not copied: DrawScene into a 1024 x
  1024 target with the current cameras, so a wide frustum is squeezed into the square and comes out right when drawn
  across the whole screen. "SHOT" copies the back buffer (TakeScreenShot), also the whole screen.
- **The mouse reaches FilterInputMessage in back-buffer pixels** (the alt-tab lane's ScaleMouseToBackBuffer);
  the widescreen remap is applied on top, in FilterInputMessage and in FInterface::OnMouse after ScreenToClient.
- Bars beside paintings and past an authored set's cap are a device Clear with rectangles after DrawScene, not HUD
  quads: HUD quads drawn every frame would pile up in RenderFrame's keep-HUD frames.

## 2026-11-13: three bugs of the original fixed (career page, artifact odds, sneak sounds); a quest rename

- **"(Married)" never shows on the career page** (always on, ui/CareerScreen.cpp, both the page and its hover).
  ShowCareerScreen (3ffc0) tests `GF_Married && g_cities[best].field_0 & 8` (asm: `test byte ptr [edi+85bf70], 8` at
  41852 and `[ebx+85bf70]` at 4212b, stride 0x94). A capstone sweep of .text for every operand at g_cities + i*0x94
  (field 0) finds only those two reads plus InitializeGameData (4220, the zeroing `mov edi, 85bf70`) and
  LoadOrSaveGameCore (14a0, `push 85bf70`): nothing sets the bit. The proposal (town/Governor.cpp) sets
  `GF_Married` and `g_cityStats[city].flags |= CF_MarriedDaughter` (also 8), and RetirementScreen finds the wife by
  that flag: the career page read the same bit from the wrong array. The page's daughter is the best romance (beauty
  + hearts), and "(Married)" is drawn under her, so the fix tests her city's CF_MarriedDaughter: the label shows
  when the best romance is the wife. City::romanceFlags stays (it is saved), unused by the fix.
- **The Indian artifact's monthly odds go to the English cities** (gameplay fix `ArtifactVillages`,
  game/MonthlyUpdate.cpp OnNewMonth). The original (60480) loops CityRecords: `type == 1` takes
  `12 / (specialItems[10] + 1) + difficulty`, `type == 6` the same with item 11, the rest `difficulty + 6`; that is
  the rand1 odds of clearing CF_Cooldown. Type 1 is CT_EnglishCity, the village is 5. Item 10 is the shrunken head /
  shaman stick (MessageBox: shrunken_head.nif), which the pedia says "will impress the native chiefs", paired with
  item 11 (golden cross / relic) for the Jesuits, type 6. CF_Cooldown is set by TownLeaders (the leaderless
  places' one-time offers) and by Missions when a relic, seedlings or immigrants are lost (the seedlings start from
  an Indian village). In the original a village clears it at 1 in (6 + difficulty) a month whatever the player
  carries. With the fix, as the Jesuit missions do: 1 in (12 + d) without an artifact (slower than vanilla), 1 in
  (6 + d) with specialItems[10] = 1, 1 in (4 + d) with 2; the second roll, 1 in (4 + d), is unchanged. English
  cities go from 1 in (12 / (n + 1) + d) to the default 1 in (6 + d). Not checked: whether an English city ever
  carries CF_Cooldown at all. rand1 is called the same number of times either way.
  The oracle builds without PIRATES_MODERN, so it runs the original branch.
- **Five sneak keys play the neighbouring row's sound** (always on, audio/SoundNames.cpp PlaySoundByName, 9b080).
  The original's ids: SNEAK_FOOT_WALK_GUARD 0xbc, SNEAK_FOOT_RUN_GUARD 0xbd, SNEAK_BONK_GRUNT 0xb9,
  SNEAK_GUARD_FALL 0xba, SNEAK_GUARD_FALL_FACE 0xbb. Pak7 audio3dscripts.csv (id = row - 1, LoadAudio3DScripts
  numbers by row): 185 Town_GuardFall, 186 Town_GuardFallFace, 187 Town_SneakWalkGuard, 188 Town_SneakRunGuard,
  189 Town_BonkGrunt. So the walk played the run, the run the grunt, the grunt the fall, the fall the face-down
  fall, the face-down fall the guard's walk: the code's numbering is an older table order (BonkGrunt after
  BonkSwoosh). The other thirteen keys match their rows. Each now plays the script of its own name (all five
  unambiguous).
- Rename (no behaviour): quest/Missions' RemoveExcessGoodsFoodAndCannon is RemoveExcessLuxuriesFoodAndCannon and
  `s_<villain>Goods` are `s_<villain>Luxuries` (the CargoStock swap; checks/rename/fixes-quest.tsv).

## 2026-11-13: globals audit (tools/modern/audit_globals.py, checks/globals_audit.tsv)

Every data symbol of every source, compiled for x86 by the modern compiler (/Od), against the gog image's bytes at
its address; checked differences in checks/globals_audit.tsv. The image's .data holds objects already constructed
(vtables, String's empty-buffer pointer, NiTArray grow-bys): VC7.1 with LTCG made inline constructors static data.
- g_duelAnims (322aa8): 97 rows, not 100 (rows 97..99 were g_duelMoveAnims' bytes); names written as strings and
  flags as DAF_* by the generator (FIELD_FLAGS).
- g_shipWakePitchRange: already 22000 (generated); nothing left to fix.
- g_dolphinSplashModel (4dd280) is g_landmarkModels[LANDMARK_MODEL_DOLPHIN_SPLASH]: ours was a second model that
  nothing loaded, so the dolphins' splash drew an empty model. Dolphins draws the landmark slot.
- g_topPiratePortraits (4d4658) is g_questIcons[QI_FirstTopPirate]: ours was never loaded, so the top-ten page drew
  no portraits. ShowTopTenPirates draws the quest icons.
- g_pWheelScrollbar (4e9d18) is g_pedia.m_spScrollbar (+0xd30, layout-checked): ours was never set, so the mouse
  wheel did not scroll a pedia article. PauseMenuListener reads the member.
- g_bPassingTime (4e8eff) is g_audioManager.m_queueDisabled (+0x274f; noted before as "merge when convenient"):
  PassTime set a separate char, so sounds were still queued while time passed. PassTime and the three readers use
  the member.
- g_duelTimeStep (3268ec) is g_timedEffects.overrideMs (+0x10; Duel's store `mov [7268ec], eax` at 41e979): ours
  stored a separate int, so the duel's effects did not take the duel's time step. Duel writes the member.
- g_lightDirection (-1, 2, -2), g_sandColor, g_sandWetColor: defined without their image values (an engine value
  class); the generator writes constructor arguments for NiPoint2/3, NiColor(A) (VALUE_CLASSES).
- g_sparkleFunctions: m_scale 1.0 in each of the three (zero in ours until Load).
- OptionsMenu's s_displayModeCount, s_appliedDisplayMode, s_chosenDisplayMode: -1 in the image (0 in ours; when the
  window's size is none of the modes the original keeps -1).
- LogScreen's s_logScroll: -1. FLandscapeCells' g_bCloneCellTextures: 1.
- gen_globals.py read "// added" in a header comment as rva 0xadded (a hex word); an rva now needs a digit.

## 2026-11-13: game/GameTypes.h without pack(1); MapQuest's landmark arrays

- The header was the IDA export's `#pragma pack(push, 1)` with every alignment gap spelled out (`_pad_XX`). Removed
  both: every struct's sizeof and member offsets are the same under default packing (cl 13.10 offset table before
  and after, build/tmp_layout/). No struct in it is packed in the original. game/SaveGame.h's OldPlayerData is byte
  arrays and needs no pack either. audio/AudioSystem.h keeps pack(4) (vtable pointer padding, see audio u130 above).
- **Transcription error (layout only, no behaviour change):** MapQuest's `unused08` / `unused48` were the rest of
  `landmarkXPosLo` / `landmarkYPosLo`, int[15] each. ChooseMapQuestSite stores its n-th landmark through an index
  (91c83: `(quest*82 + n + 1) * 4 + g_mapQuests`); the game places one, so only [0] is ever read.
- The other unused ranges, by an absolute and a register-relative scan of every listing (build/prep/*/asm.txt): no
  instruction addresses PlayerData +0..2, +0x62..0xa3, +0xc8..0xd7, Ship +0x98..0x45b, DeliveryMission +6..0xb,
  SneakTownsperson +0xc..0x1b; renamed `reservedNN`. MapQuest +0x118..0x147 is zeroed by ChooseMapQuestSite and
  never read (`unused118`).

## 2026-11-13: x64 to sailing (build lane)

- FNIFLoader::Load (11a340) gives the loaded scene back with `dec dword ptr [eax+4]` (51a3c7), not a release:
  the scene survives with no owner until the caller's smart pointer takes it. Our DecRefCount deleted it.
- The original's static initialisers also call TlsAlloc() for g_threadSlot (2bb840), set g_cursorX / g_cursorY
  to half the interface size (2ba770, 2ba780), fill g_known3DSoundProviders with "DirectSound3D Hardware Support",
  "Dolby Surround", "Creative Labs EAX (TM)", "Miles Fast 2D Positional Audio" and "" (2badd0), make
  g_dialogFrameTexture "TBB.dds" (2baa50), and register 20 remark groups (RegisterRemarkGroup, the result
  stored and never read).
- Gamebryo 1.2.2 converts a 10.1 .kf's controlled blocks to interpolators; the particle emitter controllers with
  NiPSysEmitterCtlrData come out of it with neither controller nor interpolator (fx_candle_flame's lighting_dim).
  The modern build leaves those slots out; the effects do not animate until the engine port converts them.
- Sound2D's construction (inlined in SoundPool<Sound2D>::Grow, 12ba00) clears m_hasParams (+0x78) with the rest;
  ours did not, and a pooled sound from reused memory refused SetParams (seen loading a save, crash 11).
  **Wrong; corrected in the next entry.**

## 2026-11-13: the 10.1 particle emitter controllers on 1.2.2 (no engine gap; a double-emission bug in the port)

- 1.2.2 converts NiPSysEmitterCtlr + NiPSysEmitterCtlrData itself (`NiPSysEmitterCtlr::LinkObject`, file version
  < 10.1.0.104): birth-rate keys into a NiFloatInterpolator, emitter-active keys into a NiBoolInterpolator. The 10.1
  active keys are NiVisKeys (time + bool, no key-type field: the image's NiPSysEmitterCtlrData::LoadBinary 0x1b81f0
  reads them with NiVisKey::LoadBinary); 1.2.2 reads the same bytes as STEPKEY NiBoolKeys. The image's
  NiPSysEmitterCtlr::Update (0x1b0510) walks NiVisKey::GenInterp step keys the same way 1.2.2's walks the bool keys
  (first update only records the time; start / stop key pairs; birth rate at the midpoint).
- Measured (tests/engine/nifload.cpp `--bind`, `--emit`, `--drive`; x64 and x86 the same): all 9,859 .nif / .kf, 525,599
  interpolator controllers, none left without an interpolator; 1,073 emitter controllers in 68 files (52 .nif, 16 .kf),
  all with both interpolators, keys identical to their data block's, 21 samples each equal to the raw keys.
- What crashed in the intro tavern (build.md rows 7, 8) were **empty slots**: 1.2.2's old-pair conversion
  (`NiControllerSequence::PostLinkObject` -> `ConvertOldNameControllerPair`) adds one slot per interpolator of a
  controller, the arrays are sized to the pairs, so a sequence with emitter controllers (two interpolators) runs out
  and `ReallocateArrays` grows it by 12. 37 empty slots in the 16 .kf; the emitter in two adjacent slots (179).
- The skip in SceneModelAnimation kept the emitter twice. Sequences with a NiPSysModifierCtlr are cloned per instance
  (the copy constructor clones each entry), so each emitter had two clones, both emitting: twice the birth rate
  (`--drive` over fx_candle_flame.nif + lighting_bright: "P SS flame02" 18.5/s x 1.633 s = 30 particles kept once,
  60 kept twice; extinguish_from_dim 11 / 22). Fixed in render/SceneModel.cpp (PIRATES_MODERN): a slot whose
  controller is the previous slot's is skipped; the ID-tag fallback for a NULL name is gone (no non-empty slot lacks
  an interpolator). No engine change; port.patch untouched.
- Not done (flagged): sizing the old-pair arrays to the interpolator count in the engine would remove the empty slots,
  but the game code would still need the one-entry-per-controller rule, so it buys nothing now.

## 2026-11-13: constructor audit (checks/constructors.tsv)

Why: Sound2D (m_hasParams), TextVariable (values) and TlsSlot (TlsAlloc) each crashed the x64 build the same way:
the original's constructor is inlined into its callers (LTCG), so the gate had no original constructor to compare,
and ours left a member the original stores as heap garbage. Every constructed class of src/ was compared store by
store with the original's construction (standalone constructor, or each operator_new(size) site and the inlined
stores after it, pool Grow functions, array loops, the 225 game static initialisers 2ba110..2bbee3).
231 class rows + 225 initialiser rows: 7 fixed (2 of them the same fix seen twice), 2 original bugs (1 new, 1 already
in), 33 not found (never constructed: plain const tables, zeroed POD globals, our own PIRATES_MODERN types, dead
globals); the rest the same.

Fixed (transcription):
- LogScreenEntry (ui/LogScreen.cpp) had no constructor. ShowLogScreen (3cde0) builds its 1000 entries in an
  open-coded loop (3ce34..3ce5a): text empty, +4 importance 0, +8 eventIndex -1, +0xc height 0, +0x10 width 0. The draw
  loop reads every entry up to g_logEventCount, also the filtered-out ones (height into the running y, importance for
  the fame icon, eventIndex into g_eventLog): stack garbage there scrambles a filtered log page and can index
  g_eventLog out of range. The original's own quirk stays: a hidden entry's eventIndex -1 reads g_eventLog[-1].
- DuelTestMenu (19370) stores 0 at DuelOptions +0x18 (city, 193af); ours left it as stack bytes, and Duel passes it to
  CreateCrewModel for the tavern stage. Set at the site (duel/DuelSetup.cpp); the other callers set city themselves.
- s_pirateWords[31] (core/TextFormat.cpp): the initialiser 2baf80 builds it from 70de18, "hoist the yardarms, swab the
  decks, and batten down the hatches! It's time fer some plunderin'! Yarrr"; ours stopped at "hatches!".
- g_attachedSceneModels (render/SceneModel.cpp): the initialiser 2bae80 allocates 0x1fc bytes of buckets, 127 (also
  stored at 326adc); ours had the engine's default 37, so UpdateSceneModels visited attached models in another order.
- g_wakeFunctions (render/Wake.cpp): the initialiser 2bb660 stores {NULL, 1.0f, 0.0f} into both entries (4ea04c,
  4ea058); ours had m_scale 0. Load overwrites both before use; fidelity only. checks/globals_audit.tsv row added
  (the image's slots are .bss).

Original bug (PIRATES_BUGFIX, class 1):
- DuelOptions::pirateEnding (+0x20, duel/Duel.h): no caller stores it except the duel-test menu and the career /
  retirement replays, and PlayDuelVictory reads it first (outside 0..3 becomes -1, a random ending; a stack value of
  0..3 forces that pirate ending). Initialised to -1, what the check turns almost any garbage into. Shows only off
  the replays and debug menu (Montalban's duels skip the path; Mendoza and Raymondo surrender).
- Already in: ShipWake::m_lastTime (e0d80 never stores +0x35c; Update reads it first).

Left alone (both sides leave it unset and every reader writes first, traced): IniFile::m_current, FileStream
m_mode / m_length, AudioDriver::m_listener, SharedSoundData::m_stream, FEntity::m_pMesh, FAnimation m_time /
m_freeRunning, SceneModelAnimation::m_cycleType (copy constructor ba190), AdvancedLighting's three amounts (only the
ini sets them; the shipped ini has all three), SneakShadows' light levels, PauseMenu m_page / m_shownPage / m_open,
DuelOptions bribeItem / victoryChoice, LandscapeManager::m_bForceStreaming (read unset, no effect).

Met on the way, not changed:
- The original constructs dead globals we do not have (an asset-file object at 326b14, a FileStream at 3267d4, Strings
  at 326b9c / 326c04 / 326c08 / 326c10, smart pointers 4dc318 / 4dc31c, 256 x 0x28 std::string records at 4ea530) and
  registers four remark groups we do not (7264d0, 726568, 72660c "FileIO"; 7265a8 "Landscape"): later groups get other
  indexes, which only shifts the command line's per-index remark levels.
- SoundPool has no destructor in ours; the original's atexit runs Free() and frees the vectors (exit-time leak only).
- checks/static_init.tsv mislabels: 271 is g_cityNames (not g_cursorY), 359 s_plainWords (not g_textFormatter), 386
  g_wakeFunctions (not g_spSparkleBaseTexture), 303's destructor is g_blowoutModels'; 248..251 and 267..270 are the
  game's NameRecord arrays, not engine statics.
- Gate: TextFormat, DuelSetup, SceneModel, Wake, LogScreen compared with HEAD's copies: no verdict changed.

## 2026-11-13: the first real run's render faults (checks/lanes/render.md, render fix lane)

The user's first run of pirates64.exe (2560 x 1440, WorldDetail 5, WaterDetail 3, AdvancedLighting 1) showed islands
without ground, red / black canopies, dense white sparkle, and ghosts in town scenes. Reproduced headless with his
settings at 1280 x 720; each cause was found on the running game and checked against the image:
- **NSB shaders without their programs** (engine): 1.2.2's `ResolveShaderFileName` first accepts the file name as
  given if `NiFile::Access` finds it. The game's `AssetFile::Accessible` finds files by bare name, so D3DX got
  `"VSShipHull_11.vsh"` without a directory and failed. The image's 1c8860 always puts the program directory in front.
  Every NSB pass (terrain, canopy, sparkle, hull, town sneak) drew on the fixed-function pipe. Fixed in port.patch;
  engine_changes.md 12.
- **Terrain fading turned off by a "bugfix"**: LoadLandscapeGlobals (e80c0) reads NumCausticImages into the same
  variable as FadingEnabled, so with the shipped ini (FadingEnabled 0, 32 caustic images) fading is always on.
  The PIRATES_BUGFIX that separated the two selected ShaderRenderMode, a path the original never runs: LoadLandscape
  (e6ac0) calls CreateTerrainShaders (eee00: the four UBYTE4 packers, the TTerrain shaders) only for the fading
  modes, so the cells' positions went out unpacked. Restored to the original; kept with a comment, since it is not a
  bug the player can see.
- **Glow ghosts** (PIRATES_MODERN, widescreen): AdvancedLighting's quads covered the 4:3 interface, while the render
  texture holds the whole Hor+ screen. Now they cover GetHudScreenRect.
- Not reproduced: the dithering (the back buffer is X8R8G8B8) and the shipwright's horizon streaks.
- The keypad labels over the icons look the same at 960 x 720 (4:3, where the widescreen helpers return vanilla's
  values), and DrawKeypad's y + 15 / y + 23 at size 50 match 73b70. So the overlap is the original's layout, not a
  widescreen change.

Second round, driven by the render oracle (tools/render_oracle, draw-by-draw D3D9 diffs against the original):
- **Fog and sky colours**: SetSkyColors's parameters were named the wrong way round. The original (ae0d0) takes the
  fog and background colour from the second argument (the "Fog" light), paints the lower dome cylinder from the first
  (top) to the second (bottom) and the upper one all first. Ours used the "Sky" light for the fog. TimeOfDay.nif
  evaluated by the engine (`tests/engine/nifload --tod`) gives exactly the two colours the oracle saw. Fixed by naming.
- **The player's clothes**: DressPlayerModel had shader maps 1 and 2 swapped. bcd90 puts the gloss in map 1 and the
  outfit in map 2 (EnvironmentMapNSF: 1 GlossTex, 2 BaseTex).
- **Stage-0 POINT filtering**: the state-cache desync, engine_changes.md 14. The original renders sailing and the land
  battle POINT by the same accident; the choice is the user's.
- **Projected stage flags**: engine_changes.md 13.
- **The scene fade is not broken**: ScreenFlash (TimedEffects) is a time-based 1 s cross-fade identical to ab9e0,
  aafd0 and d0cd0. Measured under cdb at wall clock, it ends on time. The oracle's per-frame alpha differs only
  because our frames are shorter.
- **Identified by hashing DDS level 0**: the oracle's #52978609 = fx_fireswirl_01.dds, #6730e0f8 = cloud_bw.dds
  (sky dome clouds; their layout is drawn with rand() in SkyDome::CreateClouds), #6a7290c0 = newfontwithbuttons_150.dds.
- **Sparkle shader pair** (TWaterSparkle_11): created when a sparkle first activates. Each sparkle seeds its random
  numbers from its own address, so the moment differs from run to run in the original too.
- **Shipwright light direction**: TimeOfDay.nif's Scene light at 13:00 is ours exactly and at about 08:00-08:30 the
  original's. That is a different clock between the two runs, not a light set-up difference. Why the clocks differ is open.

## 2026-11-13: the render oracle (tools/render_oracle): the original's Direct3D 9 stream against ours

apitrace 14.0 (pinned, `fetch_apitrace.py`) traces both sides: the original from a scratch copy whose folder holds the
32-bit wrapper as `d3d9.dll`, launched by dump.py's guarded `Run` (no harness change was needed: its d3d9 hooks see the
wrapper's and the system's Direct3DCreate9 and both CreateDevice calls are already windowed); ours from a copied run
folder with the 64-bit wrapper as `d3d9x64.dll` (system d3d9, or DXVK through `APITRACE_FORCE_MODULE_PATH`). Views are
driven without input: the original's main-menu action table is patched (0x7253c0) and execution jumps to the menu's
switch; our `/mode=`; the start town's card is answered by the debugger on both sides (ShowTownCard forced). Same seed
and random pins as the logic oracle; same detail settings as the user's. `diff.py` aligns the draws per render target
and diffs every state; `verts.py` rebuilds screen-space geometry from the traced buffers; `snapshot.py` replays a
trace to a PNG with d3dretrace --headless under the same off-screen guards. README in the directory.

First findings (1024 x 768; ours = build\msbuild\x64\Release of 05:10 unless noted):
- **Before the shader-path fix** (devbuild of 04:07): every assembled NSB program missing (ours created 3 + 3
  shaders, the original 16 + 12); the terrain cells went out with their UBYTE4 declaration on the fixed-function pipe.
  The render lane had fixed it meanwhile (port.patch, ResolveShaderFileName); with the fix the sailing view matches
  draw for draw (271 draws, 0 unmatched through DXVK), bytecode identical, 15 + 11 shaders created: one assembled pair
  (vs 45a01e73, ps 53c7c076: two scrolling textures times vertex colour, with fog) is never created on our side.
- **Fog / sky / sun**: FOGCOLOR and the matching shader constants are 0xFF75B1D9 in the original and 0xFF677AB9 in ours
  (sailing), 0xFF9D9B92 against 0xFF6D7AA8 at the shipwright (also the clear colour); the sky dome's 4x4 textures are
  re-uploaded with different texels; the directional light differs at the shipwright. Load-time texture contents are
  byte-identical, so it is the time-of-day / weather computation (or its clock), not the renderer.
- **Stage-0 filtering**: in the tavern and at the shipwright almost every draw samples stage 0 with POINT on our side,
  LINEAR in the original (stages 1..3 agree). The HUD sheet's MIPFILTER is NONE on ours, LINEAR in the original.
- **Texture slots**: the tavern's multi-textured characters bind stage 1 and stages 2..3 the other way round (same
  stage ops): ours modulates by the second map and adds the base map (the player's clothes look metallic).
- **Ghosts in town scenes**: the scene-transition overlay (the 1024 x 1024 screen copy drawn over the new scene) fades
  204 -> 0 in about 140 frames in the original, 236 -> 32 over 245 frames in ours (linear, from a higher start). The
  AdvancedLighting glow quad covers the whole screen at 16:9 too and uses the same camera as the scene.
- **Shipwright backdrop**: ours draws seven far billboards (a 512 x 512 DXT5 atlas, texture coordinates outside the
  0..1 cell under WRAP) the original does not draw there.
- **Formats** are the same on both sides: X8R8G8B8 back buffer, D24S8, no multisampling, the 512 x 512 R5G6B5
  reflection target in the original too (16-bit reflections are original behaviour), DXT1/3/5 textures.
- The sailing keypad is identical to 0.1 px at 4:3 (glyph height 17, line step 12.8).

### Later the same day: the game clock pinned, thirteen views

- **Corrections**: the transition fade above is NOT a difference: it is time-based, and our frames were shorter in
  the harness (the render lane measured 1.0 s on both against the wall clock). The fog / sky / clear colour and the
  shipwright's light direction were time-of-day drift for the same reason. Both disappear with the clock pinned.
- **The clock pin** (capture.py, default): the exe's own QueryPerformanceCounter import is pointed at a stub that
  returns a counter the debugger advances by 1/30 s at every RenderFrame, on both sides. Frame N after a view's entry
  is the same game time on both (checked with the screen flash: elapsed 0, 1/30, 2/30 ..., held 31 frames on each).
  Developer screens (no InitializeWorld) arm the random pins at the view's entry: the land battle's map and troops are
  then identical on both sides.
- **Views**: sailing_town, open_sea, townmenu, tavern, shipwright, governor, merchant, mainmenu, landbattle,
  shipbattle, duel, dance, sneak (README). Not reached: the pause menu's map page.
- **Stage-0 filtering** (filters.py): ours is LINEAR everywhere (after the render lane's fix for the town interiors);
  the original is POINT in the sailing view straight after the quick start, the land battle, the ship battle, the
  duel, the dance and the sneak, LINEAR in town interiors and in open_sea (sailing after a town visit). Path-dependent
  in the same scene: the render lane identified a state-cache desync. PNG pairs and 2x crops (sailing also at
  1600 x 1200) are in build/render_oracle/traces/ for the user's choice.
- **Open after the rerun** (README table): the sneak's black linear fog missing on our side (the original's town is
  nearly black, ours fully lit); sampler CLAMP in the original vs WRAP in ours in the land battle, dance, duel and
  sneak; the dance's stage 1 projected texture coordinates; the governor's stage 0 / 1 arguments (DIFFUSE / TEXTURE ->
  CURRENT) and one character missing from its two render-target passes; the far billboards of atlas #6730e0f8; the
  tavern crowd's 512 x 512 texture variants; the interface MIPFILTER; one assembled shader pair never created; the
  open_sea ship position after leaving the town (logic). Ship battle and merchant match apart from filtering.
- **Vertex data** (vbdiff.py): terrain cells, canopy, water and the tavern's characters are byte-identical except the
  terrain blend weights, one LSB apart in a few vertices (rounding in the packer).

### Overnight: warm-up, both clocks, the particle draw count

- **Warm-up views** (`<view>_warm`): quick start, the town card -> tavern, ChooseTavernPerson -> TC_Leave, the card ->
  sail away, 150 sailing frames, the career quit to the main menu (g_bQuitting + g_bAudioDuringQuit), the menu's
  box answered with the view's developer action (the action table patched on both sides). The original's D3DX
  start-up leftovers (POINT, CLAMP, stage-1 PROJECTED, black table fog) are gone after it: sneak_warm, landbattle_warm,
  dance_warm match ours in filtering, addressing, transform flags and fog; with the 08:05 build sneak_warm matches
  draw for draw (410 / 410).
- **timeGetTime pinned too** (+1 ms a call, +33 ms a RenderFrame) besides QPC: the town-scene cue animations run on it
  (the governor's "missing character" was the player still walking in).
- **The pause-menu pages** (map, status, fleet, log, treasure maps) by answering GetRawInput with the page's key after
  the sailing warm-up. The original side needed the pause menu's initialisation that the jump to the menu switch
  skips (2b900: m_open 0, m_shownPage = m_page = 1, [0x85a11c] = 100): without it, PauseMenu::Run faults at b21f2.
- **World-state drift, cause 1: the harness's entry path.** The original side jumps from LoadGameModels into the
  menu switch, so its input-log clock is in the never-run state at PlayCareer; ours ran the real menu first (0.466 s
  on the clock), so the reef sprays (time = g_currentScaledInputLogTimeMs, DrawMapCellFeatures) emitted on their
  first update: 95 extra rand() draws at RenderFrame 2 (found with `--trace-rand` / `--particles`; diagnosis by the
  render lane). Fixed in capture.py: the clock (and g_shipWakeAges, the input log's history) reset on both sides at
  the career's start and at the gate of views outside a career; gatediff.py compares every named global of both
  sides at the gate. After it, sailing_town matches for 300 frames (rand state, ship, wind, storms every frame) and
  open_sea's ship for 300 frames.
- **Cause 2: Gamebryo 1.1.2 vs 1.2.2 draws per particle.** Both engines draw particles from the game thread's CRT
  rand(); with identical emit times and counts (tavern frame 2: 35 EmitParticles calls, 22 particles) the original
  draws 158 values, ours 146 (frame 3: 126 / 120). Scenes with emitters therefore part in the rand stream (tavern from
  frame 3, duel from 2: the duel brawl's casualties differ, crews at frame 200 O 50/43, U 50/45). Matching needs
  1.1.2's draw sequence in the port (the original's emitter code around 5af976 and the box emitter).
- **PIRATES_BUGFIX in the picture**: the ship battle's "Broadside Ready" (the original overwrites it with "N guns
  loaded"); listed as known differences h / i with the sine table.
- Firaxis' engine has one member more in NiObject than the 1.1.2 SDK: NiObjectNET name at +0xc, NiAVObject parent at
  +0x24 (GetObjectByName 133ec0, SetParent 133d50).
- Tools: texname.py (texture hash -> unpacked/ file), camera.py, `--trace-rand N`, `--particles N`, `--no-resync`,
  `<side>_ship.tsv` / `_state.tsv` (wind, storms, sail trim, duel crews, the CRT rand state per frame).

## 2026-11-13: strict gate (tools/gate/strict.py, checks/strict_findings.tsv)

tucheck.py decides on callees, constants >= 0x100 and globals, as sets. It leaves out string literals, float
constants and vtables, does not let immediates below 0x100 decide, and compares no order, so a wrong texture name,
scale or swapped argument rates `match`. `tools/gate/strict.py` compiles the same way (own directory, build/strict),
takes the same claims and original-side reader, and compares per function: strings by contents (narrow and UTF-16;
the original's: .rdata operands, including `and eax, offset "x"` from `c ? "x" : NULL`); floats by value (x87 / SSE
operands, 4- and 8-byte .rdata loads, fld1 / fldz, float bit patterns moved as immediates or through a register);
value immediates below 0x100 (pushed, stored outside the frame, compared, or left in a register at a call); the calls
with their constant arguments (argument stack followed along forward jumps and merged where paths meet; our arity
from undname, the original's from `ret N` / `add esp`; LTCG register arguments as `r:`), paired per callee by the
constants they share; vtables, by name or by the original table whose slots our vtable's slots resolve to.
Filters, each from a case found: c / -c / 1/c, c folded with 2 or from two one-sided constants, k x c of an unrolled
loop, float rounding, 0.0 materialised differently, the 2^32 unsigned fix-up (medium), short literals stored as
immediates, a byte loop end (`add esi, 0x3c; cmp esi, 0x78`), `x < 16` against `x <= 15`, loop counters, NiPointer
releases (`(*vtbl[0])(1)`), values explained by a helper one side inlined (the original's body, or ours for a helper
inline in a header), a dead base-vtable store, an empty subclass's ICF-folded vtable.

Validation: no high or medium row on any tucheck-identical function. Three errors planted in a copy of
render/Water.cpp ("fBumpOffset" misspelt, -50 -> -60, SetCameraNearFar's 10 and 100000 swapped) are all reported
high; tucheck rates the three functions `match`. A planted wrong default (the old DuelSetup.cpp) is reported medium
("our constant against another in a register"). On the files the logic oracle proves (MonthlyUpdate, LandBattle*,
WorldLocations: 53 functions) the tool reports 0 high and 7 medium, all small-immediate artefacts of tail merging
and LTCG registers in open functions. Tree: 2478 functions, about 200 with a high or medium row (102 high).

Real error found: **SceneModel flags.** The constructor (gog baa30) and Load (bdca0) take the flags in EBX. At 26
call sites the original clears EBX (synchronous load) where ours took the constructor's default `SMF_BACKGROUND`:
BlastOverboard (5), DoShipBattleCore's boarding fade (2 branches), Dance (8), PlayDanceCamera (2),
LoadTavernInterface (4), Pedia::ReadPicture (2), NewSneakModel (every sneak-town piece). Fixed with an explicit 0.
All 684 original calls were classified against ours (build/tmp_strict/smflags.py, smsource.py, smcompare2.py); the
rest agree. Everything else reported in render / terrain was compiler freedom or a tool fault (table in
checks/strict_findings.tsv).

Still invisible: arguments passed in registers are compared as a set (a swapped register pair, as SetSkyColors had,
is not seen); argument attribution is heuristic (cdecl calls with merged clean-up, nested calls, indirect calls of
unknown arity); data the code reads (tables, initialisers of our own globals and constants defined in other files)
is not compared; control flow and which branch a constant sits on are not compared; the resolver merges overloads by
short name (all SceneModel constructors are baa30 to it); compiler-folded expressions can hide a wrong factor of 2
(reported low).

Second round (same day). The strict gate's own faults found while triaging, fixed in the tool: literals holding the
font's glyph bytes (\x01 is the coin: "@NUM \x01") or only "\n" were not recognised on the original's side; an address
taken as an immediate was scanned back into the preceding data; a plain-`ret` callee took the caller's earlier pushes;
calls with distinct texts or one argument moved by LTCG were paired the wrong way round (calls now pair by shared
strings first; a pool of a callee's constants equal over all its calls, or one 0 / -1 in another place, is low);
registers that a loop writes no longer carry the constant they held on the way in. Remaining high rows: 39, all
triaged in checks/strict_findings.tsv (no real error among them).

**Parameter order (tools/gate/paramflow.py, kind `params`)**, the blind spot SetSkyColors went through. For each claimed
function each parameter is followed through registers and stack slots from the entry, and its uses are collected
(fields read / written through it, constants it is compared with, globals it is stored to, the callees and argument
positions it is passed to, returned). Ours: the decorated signature's parameters; the original: its stack slots and
the registers it reads before writing them. Each of our parameters is matched to the original source with the most
uses in common (only clear matches; two parameters used alike are no evidence). Reported: two parameters of one type
matched to the original's slots in the other order, or (when the original keeps all of them on the stack) one matched
to another position; high when a field, comparison, global or return supports it, medium when only argument positions
do; low when the callers' constants say the same reordering (declaration and callers moved together, harmless).
Register arguments at call sites are now compared by position: the callers vote which original register holds which
of our parameter slots (equal constants in at least 80 % of at least three calls; results/strict/_regvotes.tsv,
learnt by one `--all` run and used by the next), and a constant we pass in a slot against another constant in its
register is high. Validation: the pre-fix SetSkyColors (359b923) is reported (our parameter 0 used as the original's
1, NiColor*), the fixed one is not; a swapped SafeGetAxisAlignedDistance(2000, 123 deg) planted in a copy of
SneakDraw.cpp is reported (parameter 0 is in ecx: 123 deg there). Over the tree: 10 params rows, 3 of them consistent
reorders (low), the rest checked against the decompiled originals: no swap (LTCG register parameters shifting the
slots, parameters passed straight on to one callee).
Still invisible: a swap between two non-constant arguments at a call site when the callee body is right (the callers'
sources, locals or fields, are not compared), and a callee whose parameters are only passed on.

## 2026-11-13: render lane, third round: the D3DX leftovers proven, Map's default filter (checks/lanes/render.md)

Pinned-clock oracle reruns closed the ship card (the card turns with time; same rig at the same frame, draws level-0
equal) and the shipwright clock (time-of-day drift from unequal frame times). Not render faults:
- Main menu text batch 42 -> 84 triangles: the version line; our FileVersion carries the build id
  (tools/modern/stamp_version.ps1). Keeping it is the user's call.
- Tavern crowd 256x256 -> 512x512: the PIRATES_BUGFIX CREW_SECOND_TEXTURE (the original's "crew_N_dds" misspelling
  keeps the tavern-lit textures off). The strip-count rows are diff.py pairing skinned characters wrongly once the
  textures differ. Identified by hashing unpacked DDS level 0 (build/tmp_render/ddshash.py).
- Fire / glow / swirl quads present on one side only: random emission. Over 40 frames both sides draw the same systems
  (build/tmp_render/particles.py: fire_03b 10 per frame, fire_03c 5, smoke 2) at the same rates.
- **Every "original only" sampler / stage / fog state in dance, land battle, sneak, sailing is a D3DX state-block
  leftover** (engine_changes.md 14). In the original's dumps the CLAMP + POINT sets for samplers 0..3, stage 1
  TEXTURETRANSFORMFLAGS = PROJECTED and FOGENABLE = TRUE appear only inside D3DX's BeginStateBlock recordings
  (calls ~5830..6030). IDirect3DStateBlock9::Apply (~6068..6073) leaves them on the device while the engine's cache
  holds WRAP / LINEAR / DISABLE / FALSE. Proof: `PIRATES_D3DX_RESYNC=0` (read by platform/HeadlessScript under
  /headlesstest only) sets NiD3DRenderState::ms_bResyncAfterD3DX = false. Captures
  (build/tmp_render/cap_resync.py: own run folder, sides ours_dxvk_resync0 / _resync1) diffed against the original:
  with the switch off, dance, land battle, sailing_town, tavern and governor show **no** address / filter-mag-min /
  texture-transform / fog differences; with it on, they are the engine's requested values.
- **Engine difference found on the way, ported**: the image's NiTexturingProperty::Map::Map() (0x1426D0) defaults to
  FILTER_NEAREST; 1.2.2's to FILTER_BILERP. Every Map made by SetBaseTexture on a property without one (the
  screen-transition quad, SetQuadTexture) sampled bilinear in ours. With the switch off this was the last difference:
  the original's transition quad asks POINT, which happens to resync its cache (tavern, governor LINEAR afterwards).
  port.patch, NiTexturingProperty.cpp.
- The governor's stage-3 PROJECTED is NOT a leftover: the engine sets it explicitly (original call 343631), and
  Firaxis's non-resetting DisableStage / ApplyTextureTransform keep it. engine_changes 13 stays right with the switch
  on and off (no stage-3 difference in either capture).
- Stage-argument rows (stage 1 ALPHAARG1 TEXTURE <-> CURRENT, stage 0 COLORARG2 / ALPHAARG2 DIFFUSE <-> CURRENT,
  governor and tavern, both directions): inert. Stage 1 is COLOROP / ALPHAOP DISABLE on those draws (checked in the
  governor dump), and on stage 0 D3DTA_CURRENT is the diffuse colour by definition. They are the previous draw's values
  left in the cache, so they follow draw order. Suggested diff.py filter: drop args of disabled stages and treat
  stage-0 CURRENT as DIFFUSE.
- Still open: MIPFILTER LINEAR -> NONE on ~40 draws per view, independent of the switch (interface sheet
  #6a7290c0, particle textures, the crew textures).
- The governor's player "missing" in the oracle's frame is timing. Town-scene cues run on GetElapsedTimeMs
  (timeGetTime, not pinned by the oracle), and his cue (pc_govm_pc_enter_ec1000.kf) walks him in. Ours is 3.57 s into
  it at frame 120; live shots show him arriving and standing at the right edge (build/tmp_render/gov_c.png).

## 2026-11-13: bugfix audit (checks/bugfix_audit.tsv)

Every `PIRATES_BUGFIX` block and `IsFixEnabled` site in src/ was checked against the original (decomp.py, the asm
where one operand decided it) and against every reader of the value it changes: does the fixed value send a reader
down a path the original never takes (the LandscapeConfig failure)? 228 rows: 209 keep, 8 wrong rows (7 fixes: 6 changed, 1
a user decision), 7 risky rows (4 fixes), 4 rows listing the PIRATES_MODERN blocks looked at. No `PIRATES_MODERN` block outside the 14 gameplay fixes changes game logic.

Wrong, reverted to the original's code (one-line comment at each site says why the oddity stays):
- `FAnimation::StopAll` (105920): the original calls Stop(i), which never stops event codes 7 (highlight) and 9
  (dimmed) of the button_*.kfm files. The fleet page calls StopAll and then Play(7) every frame while a row is hovered
  and relies on 7 surviving (Play returns early for an active sequence); the fix restarted the highlight every frame.
- `PlayTextKeyEffect` (b9c20) and `PlayEffectAtNode` (c0b10), the effect angle: the shipped game only ever showed
  these effects unrotated, and their dummies carry big rotations (fx_dummy_dust_impact_right 180 deg, up -> -X; muzzle
  flash 90; dummy_fx_window_break 180; fx_dummy_sword_hit_thrust 120). With the fix ~930 dust-impact keys spray
  sideways. RadiansToHeading (SceneModel.h) is gone with them. Supersedes the "turn with the node" lines ~2236-2238.
- `ShipWake::Update` (e1510), the fold: the original's segment runs from a vertex to itself
  (FUN_00514ae0(f5,f25,f5,f25,...)), so the fold code never ran in the shipped game; the fix switched it on.
- `Duel` (Duel.cpp, the extra crewman's crew_6b slot): not a bug. CreateCrewmanModel (81560) never writes the 6b slot
  for a player-side crewman (index 0: the 6b pointer is replaced by the 6a one), so the fix changed nothing.
  Corrects the entry at ~698-701.

Wrong, corrected:
- `UpdateSneakPlayerAndGuards` (SneakSupport.cpp, the knock-out patrol-cost marking) was class 1 but changed play.
  Past the left / right edge the original writes outside the map (real); past the top / bottom edge it writes the
  neighbouring column's cells, inside the arrays ([x-1][47..44] for y = -1), and those costs steer the guards'
  flood fill. The IsInSneakMap test dropped those too. The fix now bounds only the flat index x*48+y to 0..2303.

Wrong but a user decision, left for the user:
- `FIX_AxisDistance` does nothing. All 25 direct calls of GetAxisAlignedDistance (953d0) in the original fold the
  heading into the first quarter first (TEST ECX,0x40000000 / 0x7fffffff - h) or pass a first-quarter constant
  (36c30, 5c270, 5d2b0, 63cd0, 75850, 8c160, 612b0, 35260, 84bd0, 87200, 8f160, 93440, d9040); ours do the same. On:
  monthly, worldgen and save identical. The entry at ~1904 assumed a direct caller could reach the branch; none does.
  Its changelog bullet ("bends some movement off course") is untrue.

Risky (kept, listed for the user):
- `FIX_TreasureTemples` (a user decision): the original makes 0 temples in 20 worldgen seeds, the fix 8-20 per world.
  It runs code the original never ran: temple.nif drawing and its label, the landing party's 333 radius, treasure maps
  using temples, DescribeMapFeature's temple case. The temple's flat spot is added only at generation
  (AddFeature(true, ...)) and LandscapeConfig skips temples when it rebuilds features, so it may be gone after a
  load. Test: a temple in game, before and after save / load.
- `NewStreamedCell` (117e90) and the two m_bInUse clears in Recalculate (1163c0): the original never reuses a pool
  entry (it leaks 12 bytes per streamed cell); the fix reuses free ones, but the streaming thread allocates under
  m_attachMutex while the main thread frees under other mutexes: a race the original cannot have. Alternative:
  restore the original, the leak is a few hundred KB.
- `SpyGlass::RenderViewedModel` (daa70): the original adds a white point light to the cached model every frame a
  picture box is up, so what players saw is a model lit to the light limit (flat, bright). The fix's one light makes it
  darker than shipped. Test: a render-oracle capture of a message box with a picture.

Kept, but notes:
- The GetAxisAlignedDistance out-of-bounds read (Angles.cpp, class 1) does change a stored value: the int past
  g_sinTable is the AudioQueue delay histogram's bucket 0 (0x8c70b0); monthly.desertion / repairs / starving show
  g_ships[21].yPosHi 800-1600 hi units off at one phase, random state equal. Kept as class 1: an off switch could not
  reproduce the original's value either. **Superseded later the same day**: see "2026-11-13: the sine table's
  last step" below.
- RemoveShipFromFleet's wake (GameState.cpp) is class 2, not 1 (what is drawn only).
- Inert on the shipped data (fix kept, changelog bullet removed): the advanced-lighting blur layers (DrawWorldBlur
  never runs: m_pBlur goes through DrawReflectiveBlur), the HUD player colour texture (PlayerColorTex, 4e8fb0, is only
  ever NULL), the pedia colour and picture-name fixes (no shipped article changes; the carried colour is white
  already). The 3D-driver list fix in Enumerate3DProviders sits in the #else of PIRATES_MODERN, so no build compiles
  it: bullet removed.
- The tavern crowd binding 512x512 DXT1 where the original binds 256x256 (render oracle known differences) is at
  least partly the intended CrewModels `_tav` texture fix.
- NOTES ~1742 ("left alone": StartPirateHunterMusic and the three timers) is superseded: all four are fixed.

Tested in the logic oracle (existing dumps only): the land battle's class 1 blocks on, 80 runs identical; each land
gameplay fix on alone, first difference the intended one with the random state equal; the game / sailing / quest
class 1 / 2 blocks on, monthly and worldgen 20 seeds each and save 10 seeds identical except the intended wake ages
and the Angles position above; ArtifactVillages, CrewOverflow, FleeingTraderHeading on: identical (their paths are
not reached, rand() consumption equal). Scripts: build/tmp_bugfix/G4a/fixon.py, G4b/mkpatch.py.

## 2026-11-13: render lane, fourth round: sneak shadows / sidewalk, mip filters, the particle rand() divergence

None of the four items was a render fault; no game, engine or port.patch change came out of this round.
- **Sneak "missing" shadow volumes and bump-mapped sidewalk.** Ours drew both (42 volume pairs + the darkening fan
  against the original's 51; 54 of the 58 sidewalk strips). The 36 original-only draws (4 sidewalk strips + 8 light
  passes, 9 volume pairs, 6 window-glow Displays) were all one row of town cells beyond the top edge of the screen
  (sidewalks at NDC y 1.15..1.51, volume origins at y >= 8261). DrawSneakCells draws cells within 8 of
  lookY / 1000, and lookY = player.y + SafeGetAxisAlignedDistance(heading + quarter, 1000). With the player at
  (16000, 0) heading 0 (cdb probe), the original's GetAxisAlignedDistance(0x3fffffff, 1000) gives 1000 (next = 0 past
  the table, the product wraps), the old PIRATES_BUGFIX gave 999. So the original's look cell is 1 and ours was 0,
  and the camera target was 2 units off. Closed by 67139f7 (Angles: the original's path); sneak_warm then matched
  410 / 410. Shadow volumes are drawn in ours wherever the original draws them (sneak, duel; land battle and sailing
  have only the fan). The duel_warm's 3 missing pairs belong to background objects at other positions (game state,
  the known "background fighters" row). Normal-mapped (BINORMAL / TANGENT) draws exist only in the sneak.
- **MIPFILTER LINEAR -> NONE** (sneak, sailing, land battle, tavern, ship battle, duel, governor, main menu warm
  views, matched draws): every texture involved has one level on both sides (interface sheets, fx sprites, the tavern
  set's own textures, window glow), so it is inert (README known c). Mechanism: 1.2.2's
  NiD3DTextureStage::ModifyFilterMode sets D3DTEXF_NONE for a texture without mipmaps, while the original leaves the
  requested LINEAR. Exceptions: none apart from alignment mispairs (the textures differ) and a 4x4 blank sail emblem
  (1 level vs 3). Script: build/tmp_render/mip_pairs.py.
- **The particle rand() divergence (open_sea etc.) is the oracle harness, not the engine.** The original's particle
  code calls the same msvcr71 rand() as the game (NiUnitRandom 1a8990, NiPSysBoxEmitter 1ba270, EmitParticles
  1af900, AddNewParticle 1a9060, all through IAT 0x6c0304; the duel frame has 9037 calls, most from emitters). In
  sailing_town frame 2 ours emitted from the reef sprays (reef_anim_*.nif's SuperSpray01..04, old-style controllers)
  because their time argument (g_currentScaledInputLogTimeMs, DrawMapCellFeatures) was 0.466 s against the
  original's 0. The original side skips the main menu, so its clock is in the never-run state at PlayCareer; ours
  runs menu.txt through the real menu first. Resetting ours' clock at the gate (build/tmp_render/cap_clock.py:
  scaled secs / ms 0, previous 0, g_bInitializeQpCounter 1) gives 15 rand() calls at frame 2, all game code, as the
  original. The fix belongs in capture.py. In real play both games' clocks at career start depend on the menu time.
- The sneak_warm clear colour (black vs 0c0c59): the original spends 53 frames between the warm-up's quit and the
  sneak in a screen with the 512x512 world-glow pass and black clears; ours 13 frames without it. A difference in the
  quit / main-menu path before it is a render one (build/tmp_render/clears.py). Open.
- Harness hazard: capture.py's cleanup kills pirates64 under `<OURS_DIR>*`, so sibling run folders named
  RenderOracleOurs_<x> are killed by the oracle worker's runs; private runs use build/render_oracle/ProbeOursRender.

## 2026-11-13: the sine table's last step; the modern build's float model in game logic (logic oracle)

- `GetAxisAlignedDistance` (core/Angles.cpp) past the table: the original reads the int after g_sinTable (the audio
  queue's delay histogram bucket 0, 0 before any sound). (0 - 65535) * fraction wraps in 32 bits every 65537
  fraction units: across the last table step (the last 0.35 degrees before a cardinal heading, after the fold) the
  result is a sawtooth of 64 teeth, +/-0.8% (992 .. 1007 for a length of 1000; 31749 .. 32247 for 32000), and
  exactly the length at the step's end (a cardinal heading). The former PIRATES_BUGFIX (next = 65535) gave a smooth
  999. Decision A (lead, provisional for the user, docs/features/DECISIONS.md): every build reads 0 there, the products
  wrap through MulWrap (unsigned, defined). Checked against the original's arithmetic and its own table for every
  fraction of the step, both quarter branches, lengths 1000 / 2000 / 32000 / 70000 / -1000, on x86 /fp:precise and
  x64 /fp:fast /arch:AVX2 (build/tmp/anglestest/run.py). Once sounds have played the original's bucket grows and its
  values drift with it: not reproduced.
- `CreateSinTable` under /fp:fast computed g_sinTable[255] = 65534 (the original's 65535): sin(255 * pi/510) comes out
  a hair under 1 and truncates. Every distance near a cardinal heading moved by about 1 per 1000. Now inside
  `#pragma float_control(precise, on, push)`; all 256 entries equal the original's on x64 modern flags. The logic tests
  used to load the table from the original's image, which hid it; they compute it themselves now.
- With that, the logic oracle finds no other float-model or 64-bit drift: every scenario (worldgen, monthly + 3,
  landbattle + 3, save + 1, sailing x 5 scripts x 3000 frames) is identical to the original built x64 /fp:fast
  /arch:AVX2 /GL, and sailing also with PIRATES_BUGFIX and PIRATES_MODERN (fixes off). CreateSinTable is the only table
  the game's own code builds from floating point (grep of sin / cos / sqrt / atan / pow / exp / log in src/ outside
  render/ and scene/). The other float -> int sites in logic: LandBattleSetup (sqrt, covered by landbattle),
  VillainQuests (sqrt, RoundHalfTowardZero), LandingParty (int)sqrt; sqrt is correctly rounded on x87 and SSE alike.
  atan2 -> int in SailingRender (the shore telescope's look heading, from the cursor) and SeaLife (a drawing angle) may
  differ by one unit between x87 fpatan and the CRT: neither is stored game state.
- /fp:precise for game code would cost nothing measurable in the sailing logic (about 16 us a frame either way).
- `FIX_AxisDistance` changes nothing in 3000 sailing frames x 5 scripts (and the audit found monthly / worldgen /
  save unchanged): confirmed inert. Of the 14 gameplay fixes only ShipUpgradeRoll changes sailing state in 3000
  frames (first at frame 208 .. 1032 by script).
- Not done: a whole .data / .bss diff of the modern game's own start-up state against the original's (the tests
  link only the logic's files, not the game's initialisation).

## 2026-11-13: particle emitters draw rand() as 1.1.2 does (engine port; docs/engine_changes.md 16)

- **Cause of the tavern / duel / open_sea rand() divergence: 1.2.2's dead-at-birth skip.** 1.2.2's
  `NiPSysEmitter::EmitParticles` draws the life span first and, when the particle's age already exceeds it, skips the
  particle (1 draw instead of 7 for a box emitter, 9 with a random-axis rotation modifier). Firaxis's 1.1.2 (0x1AF900)
  adds the particle, draws speed, declination, planar angle, life span in that order, and lets the age-death
  modifier remove it at the next update. 68 of 940 shipped emitters can do it (fx_candle_flame's glows: 0.067 +- 0.5 s).
- Checked against the oracle's tavern log without a new run: with 7 draws per particle (9 for the lanterns' PCloud)
  the logged emit counts give 158 draws at frame 2 and 126 at frame 3, the original's numbers exactly; ours had 146 /
  120 (2 and 1 dead-born particles x 6).
- Every rand reference in the image's engine band read against 1.2.2 (build/tmp_engine/randsites.py): box emitter draw
  order is y, x, z (old controller too); sphere, cylinder, rotation, spawn (both systems) draw the same; gravity
  turbulence the same for the shipped data (1.1.2 also runs without a gravity object, and its spherical branches use the
  particle's unitised direction: ported, unreached). NiUnitRandom / NiSymmetricRandom now multiply by the image's
  constants. Not compared: turbulence-field and mesh emitters (no shipped NIF uses them; survey of the 82 particle NIFs
  in build/tmp_engine/survey.py). No game code calls the engine's random helpers.
- Test: `nifload --rand <nif> [kf] [frames=M] [seed=N]` replaces the CRT rand() with a counting copy and logs draws per
  frame and per EmitParticles call: every tavern emitter now 7 per particle, the lanterns 9, x64 and x86 the same end
  state. port.patch regenerated; x64 and x86 libs rebuilt. Open: the end-to-end oracle rerun (tavern, duel, open_sea).

## 2026-11-13: the original's game thread runs the x87 at 24-bit precision (duel rand divergence at frame 272)

- After the particle port the duel's rand stream parted at RenderFrame 272: one ember (fx_fire02_tall's embers05,
  life span 0.566666663) was removed one frame earlier in ours, because the fire models' time (a timed effect's age,
  render/TimedEffects.cpp) was already 2.7e-5 s ahead. Rule-level reading found the particle code identical (gravity
  loops over m_usActive, modifier order, update controller last, age-death, removal, resolve: NOTES above).
- **Cause: precision control, not /fp:fast.** Direct3D sets the x87 to 24-bit precision at CreateDevice (no
  D3DCREATE_FPU_PRESERVE; the oracle read fpcw 0x7F on the game thread). Every *double* operation in the original
  after that is rounded to a float's mantissa: GetElapsedSeconds (aaf00: FILD / FILD / FDIVP) and UpdateInputLogTime
  (aafd0: now - previous, scale * elapsed, current + elapsed, current * 1000.0 before __ftol2). So the original's frame
  time jitters around 1/30 s by the rounding of the absolute time (dt alternates e.g. 0.0333335 / 0.0333325) where
  ours is a constant double 1/30, and every timed effect's age (age += dt * rate * 1000) drifts apart.
- Proof (build/tmp_engine/fp/): forward2.py finds one history (input clock frame 269 = oracle frame 270, both fires
  created at frame 1, start ages 4910 / 9950 ms) that reproduces BOTH sides' logged fire times at 270..273 bit for
  bit, each with its own arithmetic. clocktest.cpp, compiled with the game's flags (/O2 /arch:AVX2 /fp:fast, the age
  step contracted to vfmadd213ss), reproduces ours' logged times without the fix and the original's with it (4 of 4,
  both fires). The FMA in the age step makes no difference here (dt * 1000 rounds the same either way).
- Fix (game code): `X87Single(double)` in core/MathUtil.h (rounds through float with SSE intrinsics, which /fp:fast
  cannot drop; identity in the matching build), applied to GetElapsedSeconds, UpdateInputLogTime and
  ResetInputLogTime's ms. Not yet confirmed by the oracle.
- Wider: every other double operation in the game code, and every float expression promoted to double by a double
  literal (`(int)(secs * 1000.0f)` on a double, `x * 0.5`), ran at 24-bit precision in the original; ours runs real
  doubles. The ~90 uses of the double clock (dance / duel intro timing, music start, ship battle wreck / sink timers)
  are the obvious ones. /fp:precise does not address this; it removes FMA contraction and reassociation (compiler
  19.51: /fp:precise with /arch:AVX2 does not contract), which is the other half of matching x87-at-24-bit float code.
- pirates.vcxproj: `PiratesFpModel` (default Fast) sets the game code's FloatingPointModel; private builds in
  build/devbuild_fp/{fast,precise} (both with the clock fix).

## 2026-11-13: a wake's first point is 0 / 0 (the /fp:precise build's crash in WakeFunction::Sample)

- `ShipWake::Update` (e1510): for the newest point `along = distanceAlong / (headDistance + m_totalLength)`
  (e1ad3..e1ae1); on a wake's first point (first update, or after ClearPoints) all three are 0, so along is NaN in
  the original too. Its clamps (`test ah,5; jp` for `< 0`, `test ah,41h; jnz` for `> 1`) are false for NaN and leave
  it; `Sample(1 - along * age)` gets NaN. Same transcription in ours; not a slip.
- `WakeFunction::Sample` (e0a80) converts with `__ftol2` (1f0ddc): `fistp qword` then the low dword, so NaN gives 0
  (low half of 0x8000000000000000), not 0x80000000: the original reads pixel 0 twice and returns NaN. The point's two
  vertices, and the inactive ones copied from them, are NaN at alpha 0 (nothing drawn) until the next point is laid.
- Ours: /fp:precise kept the NaN and indexed with x64's 32-bit `cvttss2si` (0x80000000): access violation.
  /fp:fast compiled `along < 0` as `!(along >= 0)` (jae after vcomiss), true for NaN: along 0, t 1, spread
  `m_offset` (m_scale is 0 there), finite vertices at alpha 0. Not visible either way; the strip's bound was finite
  where the original's is NaN.
- Fix (both models, no BUGFIX: the original's behaviour): `X87Ftol` (__ftol2's conversion, `cvttsd2si r64`) in
  Sample and SampleNearest; `IsNanUnderFastMath` (bit test) guards along's clamp so /fp:fast keeps the NaN. Both are
  plain `(int)` / `false` in the matching build (tucheck verdicts and similarities unchanged). build/tmp_wake: an
  extract built /fp:fast and /fp:precise gives along = spread = ffc00000 on the first point in both (old code: AV
  under precise, along 0 / finite under fast) and the same values as before on the following points.
- Wider: every `(int)` of a float in the game code is x64's 32-bit conversion, not __ftol2's; they differ for NaN and
  |x| >= 2^31 (the original wraps modulo 2^32 up to 2^63). Not audited.
- Audited since (2026-12-14): the degrees-to-binary-angle conversions (`X87Ftol` / `DegreesToHeading`; ranges per site in
  the commit that added them). Still not audited: every other float-to-int conversion.

## 2026-11-13: user decisions on fixes (after the bug-fix audit; docs/features/DECISIONS.md has his words)

- **`SineTableEnd`** (new gameplay fix, on by default; core/Angles.cpp GetAxisAlignedDistance). With it on, the last
  table step (index 255) interpolates from g_sinTable[255] (65535) to 65536, one in the scale the products use
  (`>> 16`), over the fractions 0 .. 0x3fffff: the step's last fraction is the cardinal heading, because every caller
  folds 0x40000000 to 0x7fffffff - h = 0x3fffffff. The table's own scale (sin * 65535) would put sin(90) at 65535 and
  give a flat 999 for 1000 at the cardinal (the old B); 65536 keeps the cardinal exact as the original is there. The
  sine is kept in 32-bit fixed point (65535 + f / 0x3fffff cannot be held in 16 bits: the cardinal would floor to
  999), products in 64 bits, and the original's three length ranges (`>> 8` / `>> 16` of long lengths) so the step
  joins its neighbour for any length. Off, and in the matching build and the tests (neither macro): decision A
  unchanged. build/tmp_decisions/angles/run.py (every fraction of the step, both quarter branches, lengths 1000,
  2000, 32000, 70000, -1000, plus a sweep of the whole half turn): fix off identical to HEAD's Angles.cpp for all
  42.6M values on x86 plain and x64 modern, and to the original's arithmetic in the step; fix on identical outside the
  step, monotonic in it, first and last values equal to the original's (999 -> 1000; 31999 -> 32000), within one of
  floor(length * sine) computed exactly (exact in the first quarter; off by one at 64 fractions in the never-taken
  second-quarter branch for 70000 and -1000, the 32-bit sine's truncation). Logic oracle, our side only against the existing dumps (seed 1, x64
  /fp:fast + BUGFIX + MODERN): fixes off, all five sailing scripts identical for 3000 frames; ORACLE_FIXES=13
  (SineTableEnd alone, build/tmp_decisions/angles/fixon.ps1, side `ours-SineTableEnd`): the first difference is a
  ship position 33..38 hi units off with the random state equal, at frame 1 (left: AI ship 82; cardinal: the
  flagship), 3 (calm: ship 17), 5 (right) and 42 (sails). So AI ships do pass through the band in ordinary sailing.
  Gate: GetAxisAlignedDistance stays `open` (+0x100, checks/known_different.tsv); its similarity moved 0.416 -> 0.153
  against the committed results/gate/Angles.tsv, which predates 67139f7 (MulWrap, next 0): the non-MODERN source is
  token-for-token HEAD's.
- **`AxisDistance` dropped** (enum, `s_fixOptions` row, site, changelog bullet, audit row 122 -> removed). Indices
  after it shift: ArtifactVillages 13 -> 12, SineTableEnd is 13 (`ORACLE_FIXES`; build/tmp/perfix.ps1's name list
  updated; the old `ours-fix<N>` folders under build/oracle/sailing* are by the old numbering). Config.ini: IniFile
  loads every key and Save writes them all, LoadFixOptions reads only the table's keys, so a stale `AxisDistance = 1`
  is kept in the file and never read; a file without `SineTableEnd` gets the group written back with it = 1.
  tools/render_oracle/capture.py's OUR_FIXES (the keys set to 0 for the render oracle's runs) still names
  AxisDistance and lacks SineTableEnd: the render oracle's worker owns that file; until it is updated, our side runs
  with SineTableEnd on there.
- **`TreasureTemples`** ("Yes on by default"), read end to end with the fix on. The audit's hazard (flat spot only at
  generation, gone after a load) does not exist: PrepareTerrains (ed490, LandscapeConfig.cpp:864, run by
  PrepareSailing after every load: SailingLoop.cpp:357 / 635, LoadSaveMenu.cpp:345) deletes the flat spots and re-adds
  one per city past the majors and one per `MFE_TreasureTemple` cell of g_featureMap (radius 500, height
  g_heightMap), the values generation's `AddFeature(true, ...)` uses; Terrain::AttachModels -> FlattenSpots applies
  the list as terrains stream in. The skip in UseLPTextures (LandscapeConfig.cpp:757) builds the landing party's
  restorable m_features, not flat spots. So temples are handled as the minor places are. Saved state: g_featureMap,
  g_heightMap, g_mapFlags, g_oldEventLog, g_landCountMap (SaveGame.cpp:168-181); nothing else derives from a temple.
  Drawing (FleetAndLandmarks.cpp:403: temple.nif and "@TREASURE @TEMPLE" from DescribeMapFeature's name seed), the
  landing party (IsNearLandmark 333, HideSceneryNearLandmark 500), treasure maps (ChooseMapQuestSite,
  DescribeMapFeature's MFI_Temple) and the log record (kind 0, flags rand() % 16; its one reader, TreasureMaps.cpp:494,
  discards the result) follow the named landmarks' paths. As for named landmarks, a temple chosen as treasure-map
  scenery is cleared by RemoveMapQuestAt once the treasure is found.
  Found and fixed (WorldLocations.cpp InitializeWorld, under PIRATES_MODERN, reachable only with the fix on): the
  "open" test looks at the 8 neighbours, not the cell, and 13 city cells are all land (counted in the original's 20
  worldgen dumps), so seed 1 put a temple on city 24 and seed 2 on city 9 (the temple took MFE_City until
  RefreshMapQuestFeatures). The temple now also needs `g_featureMap[cell] <= 0`. The original's named landmarks land
  on a city cell now and then (5 in 20 dumps): left alone.
  Checked headless (build/tmp_decisions/temples: real LandscapeConfig AddFeature / PrepareTerrains on a manager with
  no terrains, real SaveGame / LoadSavedGame, the worldgen "before" dumps, seeds 1-20): fix on, 8-20 temples a world,
  all on land-count-9 cells with height >= 0, none on or next to a city (nearest 2 cells), each with its log record and
  one generation spot; PrepareTerrains rebuilds the identical temple spots; SaveGame, every saved region cleared,
  LoadSavedGame: 35 / 35 regions identical, the same spots rebuilt; landmark log 64-77 of 256; every label resolves
  through Text.INI. Fix off: 0 temples, 81 generation spots, the original's random state; `run.py worldgen --seeds 20
  --build modern` all identical (existing dumps). Assets: unpacked/Pak7/temple.nif and its 13 textures,
  treasure_map_icon_temple.dds (Pak3), text.ini [TREASURE] (20) and [TEMPLE] (7); other languages not checked.
  Not fixed: a second new career in one session keeps the first world's flat spots (InitializeWorld appends; the
  original does it with every minor place too: a separate class 2 candidate, DeleteFlatSpots at a new world's start).
  Harness: the worldgen test ignores ORACLE_FIXES (only OracleLoadState applies it; worldgen.cpp does not call it).
- **Spyglass picture light** (one light, not one more per frame): kept, always on, no setting for now. **Version line
  with the build id**: kept. **`SurfDistance`**: stays a toggle.
- **Terrain streaming's cell pool** ("no races and no memory leaks"). The original's NewStreamedCell (117e90, no lock,
  callers 116880 RequestCells and 117b80 LoadNextCells) never reuses an entry: its scan marks each free entry in use
  and still allocates a new one, so the pool grows by 12 bytes per streamed cell and the scan gets longer. Who touches
  the pool: the streaming thread (Run, always under g_landscapeMutex) allocates in LoadNextCells (context mutex, then
  m_attachMutex) and RequestCells (m_attachMutex), and gives back in Recalculate's map unloading (unloadMaps,
  unloadCells, loadedCells; BUGFIX only). The main thread gives back in Update (cells to unload: loadedCells +
  unloadCells; the maps' cells: loadedCells + unloadMaps; failed attaches: m_attachMutex), UnloadAllCells (loadedCells
  only), RefreshLandscape (g_landscapeMutex, loadedCells, unloadCells, context) and the destructor (all locks).
  Update's unload give-backs and UnloadAllCells hold neither g_landscapeMutex nor m_attachMutex, so with the old
  BUGFIX's reuse they raced NewStreamedCell's scan: m_bInUse written on one thread and read on the other, the entry
  re-handed while the giver might still read it. Now (PIRATES_BUGFIX) one innermost lock, an SRWLOCK file static
  (s_cellPoolLock): NewStreamedCell's whole body and every give-back (FreeStreamedCell, eight sites, each after the
  giver's last use of the entry) take it, and nothing else is taken while it is held, so it adds no edge to the
  existing lock order (no inversion possible; the existing orders are the original's and untouched). Each entry is in
  exactly one queue at a time and is given back when it leaves the last, so nothing is lost or given back twice. The
  original's code is the #else, unchanged. Stress test build/tmp_decisions/streaming/pool_stress.cpp: an extract of
  the pool and every site with the same mutexes and orders, two threads, 3M streaming passes (4.48M entries handed out
  and given back, pool = peak in flight = 1,231) and 2M under /fsanitize=address (no report; ASan does not detect
  races, the lock argument does); assertions on double use, double free, fields overwritten while owned, and loss. The
  original's variant ends with one pool entry per cell ever streamed (297,689 for 200k passes). Application Verifier
  not tried. Gate verdicts unchanged (results/gate/LandscapeStreaming.tsv byte-identical).

## 2026-11-13: flat spots on a second new career (user: "That's not something we should replicate")

- **Where they live**: LandscapeManager::m_flatSpots (NiTPointerList at +0xb0). Added by InitializeWorld(false)
  (6c8d0: two inlined AddTail sites, operator_new(0x10); one per generated place 47..CITY_COUNT-1 at the cell centre,
  height 5, radius 500, and one per treasure temple, reached only with `TreasureTemples` on) and by PrepareTerrains
  (ed490). Cleared only by DeleteFlatSpots (e8500), whose callers are the destructor (e6770) and PrepareTerrains;
  6c8d0 has no operator_delete callee at all. PrepareTerrains runs only from PrepareSailing (71b40), which runs only
  after a load (SailingLoop.cpp PlayCareer's command-line save and Load, LoadSaveMenu). The main menu (2b810),
  StartNewCareer (71ab0) and PlayCareer (71e00) clear nothing.
- **Sequences**: first career: empty list + generation's 81 spots. Load: cleared, rebuilt as 84 (places from
  MAJOR_CITY_COUNT, so the three fixed places 44..46 too, at the cell corner xPosLo * 1000, not the centre) plus the
  temples. Second New Career / Quick Start in the same process: InitializeWorld appends to whatever the previous
  career left (its 81 generated spots, or the 84 of its last load), so all of the previous world's spots carry over,
  every kind. FlattenSpots applies the whole list to each terrain as it streams in (Terrain::AttachModels), and the
  levelled heights are what GetGroundHeight returns: land battle cell heights and height edges (LandBattleScene 672,
  LandBattleCombat 331 / 529), landing-party ground. So a stale spot can change play near it, not only the look.
- **Fix** (PIRATES_BUGFIX, always on by the user's decision; WorldLocations.cpp InitializeWorld): DeleteFlatSpots()
  before anything is generated, the clear PrepareTerrains does. With an empty list it does nothing and calls no
  rand(). tests/logic/stubs_worldgen.cpp got a no-op DeleteFlatSpots for the BUGFIX build.
- **Proof** (build/tmp_flatspots: flatspots.cpp, build_flatspots.py, run.py; the real LandscapeConfig.cpp on a
  manager with no terrains, the worldgen "before" dumps): world A, then the "in" regions of B's dump and world B in
  the same process, against B in a fresh process; pairs 1/2, 3/4, 5/6, 7/8, 2/1. Without the fix: 162 spots instead of
  81 (165 with a PrepareTerrains between the worlds), of which 49..56 at places world B does not have (84 after a
  load: every rebuilt spot is at a cell corner). With it: B after A identical to B fresh (the spot list, every worldgen
  out region, the strings of the name regions, the random state); fresh runs identical with and without the fix.
  `run.py worldgen --seeds 20`, plain and x64 fast BUGFIX MODERN: all identical. Gate: results/gate/WorldLocations.tsv
  byte-identical; scan.py x64 clean.
- **Other world state across new careers** (same harness): none of the 21 worldgen out regions carries over
  (InitializeWorld rewrites them all; PlayCareer's InitializeGameData resets g_cities etc. after it). Not fixed,
  reported: (1) terrains still resident keep heightmaps flattened by the old spots (FlattenSpots writes m_heights in
  place; nothing restores them short of a reload from disk), and a new career does not flatten resident terrains with
  its own spots either; the same holds after a load. Whether any terrain stays resident across the main menu was not
  checked. (2) A load rebuilds the places' spots half a cell off generation's and adds three for places 44..46: a
  new career's ground differs from the same career after a save and load. (3) InitializeWorld clones the flag models
  again every call without releasing the previous clones (a leak per career).

## 2026-11-13: the players' freezes: the dance (fixed), the barmaid (not reproduced), a hang watchdog

- **Dance: reproduced and fixed.** Dance counts beats from `g_musicPositionMs - g_musicStartMs`, and nothing in src/
  wrote g_musicPositionMs: 8ed510 is `g_audioSystem.m_startPosition` (+0x798), which Sound2D::Update (130810)
  writes from AIL_stream/sample_ms_position. In ours that was two objects. cdb under `/mode=dance`: g_musicPositionMs
  was 0 for the whole dance while m_startPosition ran to 78357 ms. So no beat ever came, the dancers stood idle
  forever and the dance never ended. The 3 s busy-wait at its start (`while (... g_musicPositionMs <= g_musicStartMs)`)
  also always ran its full 3 s without drawing. Fix: Dance reads m_startPosition; g_musicPositionMs removed.
  Proven headless (1280x720, real clock): the beats run, the dancers dance, the music ends, the outro camera plays,
  and the dance returns to "Another dance?". The earlier "/mode=dance ran 100-280 s without a crash" and the render
  oracle's 200 dance frames (intro only) could not see it. The audit missed it (globals_audit: g_audioSystem's size
  measured 0x764, the image's extent is 0x7a4 up to g_soundDataPool): a second name for a member past our measured
  end is not flagged. Side find, not looked into: the "Another dance?" box's daughter.pcx has a block of garbage
  pixels on her face (PCX decode?).
- **Barmaid: not reproduced.** build/run64_freeze (barmaidloop.txt: quick start, ShowTownCard forced to the tavern,
  ChooseTavernPerson forced to the barmaid with g_talkedToInTavern cleared each time, Enter / clicks): 58 barmaid
  conversations at 1280x720, user detail settings, real clock. Every rumour kind seen came back: the quiet line, the
  ship-route map (closes on Enter), the villain summary. Frames never stopped (worst 2.9 s per 120 frames, while a
  scene loads). **The villain summary (her top-pirate rumour; 1/3 of visits also show the nearest villain's) closes
  only on Escape or a click on the sword at its bottom right, never on Enter**: the original's loop (4a710) tests
  only 0x1b and region 0x202, so this is faithful. A player who presses Enter sees a still screen that answers
  nothing. That is the one candidate found. The click on the sword does close it at 16:9 (the click region and the
  drawing agree).
- Not covered headless: focus (/headlesstest forces m_bActive), DXVK on other GPUs, exclusive fullscreen, WASD.
- Checked, harmless: since 151a0c1 the absolute clock is rounded to float each frame (X87Single). At a high frame
  rate after hours of play (1000 fps past 2^14 s = 4.5 h) a frame's difference is 0 or one ulp (2 ms), so the frame
  times jitter but still average out right. The clock does not stop.
- **Hang watchdog** (platform/CrashHandler.cpp, PIRATES_MODERN; RenderFrame calls NoteFrameForHangWatchdog after
  SwapBuffers). After 10 s without a frame while the window is in front (always under /headlesstest), a
  below-normal thread writes pirates64_hang_<time>.txt (every thread's symbolised stack: each thread is suspended
  only to copy its context and stack, then walked from the copy) and .dmp beside the exe (or %TEMP%). Once per hang,
  at most 3 a run. The game is never stopped. In headless runs it also prints "pirates64: no frame for N ms, hang
  report ..." to the debugger. Tested by spinning the main thread from cdb (build/run64_freeze2/hang.txt).
- 2026-11-13, pcx: the dark dots on the daughter's face in the dance box are the original's own (render oracle,
  build/tmp_freeze/pcx/cap_pcx.py: its replayed frame shows them). DecodePcx gives index 0xFF alpha 0 and DrawHudQuad
  alpha-tests it away; in five of the seven shipped pictures 255 is a bright colour inside the subject, never a key
  region (where255.py). Fixed under PIRATES_BUGFIX (every index opaque); composites before / after over grey:
  build/tmp_freeze/pcx/*_before.png / *_after.png. Our decoder equals Pillow on all seven (ours.py).

## 2026-11-13: alias audit (tools/modern/audit_aliases.py, checks/alias_audit.tsv)

The bug class: one original variable, two names in our source, each used by different functions (the dance's
g_musicPositionMs). Why yesterday's globals audit missed that one: it measures every object with the MODERN x86
compiler, and VC14's std::vector is 12 bytes where VC7.1's is 16. Our AudioSystem is 0x764 there and 0x79c under cl
13.10, which agrees with the layout check (m_startPosition at 0x798). So 4ed510 lay "past" the object. (The previous
entry's 0x7a4 is only the gap to g_soundDataPool. +0x79c is never accessed, and +0x7a0 is a remark-group id that the
static initialiser 2bbe60 writes and nothing reads. No member is missing.)

The new tool compiles every source with cl 13.10. It takes each data symbol's size from sizeof under that compiler
(1293 of 1311 symbols; the other 18 are local statics, sized by their gap). It then reports every symbol that
starts at or inside another's extent, names the member / element at that offset (resolved by the 13.10 compiler: types
and offsets read back through error messages), and lists the original functions that reach the address.
Result: 27 overlaps.

- **g_bReleaseBuild (326b74) is g_app.m_version.major (+0x3c).** Ours was a separate short that nothing set, so the
  version line under the copyright notice on the pauseMenuBG screens (ShowMessageBox, 30ea0) always read "Beta
  Version 1.0.2.0". The original tests `major >= 1` (`cmp word [726b74], 1; jae`), the same test OptionsMenu
  already made on the member. Fixed: MessageBox reads the member; the extern and the definition are gone.
  Yesterday's audit had g_app as "label-inside" for g_bAppActive and did not see that a source defined a second
  name inside it. The gate could not see it either: it resolves both names to 326b74.
- The other 26 were already judged yesterday (globals_audit.tsv) and are now rows of checks/alias_audit.tsv, plus
  6 automatic ones:
  - FX_INTERFACE_WIDTH / HEIGHT: a const in a header, one copy per source (6 pairs).
  - Read-only copies with equal values: g_duelMoveAnims row 10 = g_duelStagePlacements[0]; TownScene's
    s_merchantModelFormat and s_bLeaderScenePirate* = CrewModels' tables.
  - Our buffers longer than the original's (separate variables in both): g_duelNumberText, g_soundFilePath.
  - Storage the original shares between the plunder and leader scenes (never active at once).
  - g_battleButtonModels: in the original 4d1058 is one 68-model array (static initialiser 2ba4d0) that the game
    names in parts; the only battle button is drawn by its own branch, so the 28 slots are never read.
- Extents (build/tmp_alias/extents.tsv): the original's absolute accesses past the end of one of our symbols, before
  the next label. All of them are static initialisers' stores (unnamed remark-group ids, engine RTTI objects),
  local-static guard words, or the overlaps above. No class object of ours is shorter than the original's use of it.
- Orphans (--orphans): .data the original names absolutely and we have no symbol for. Gamebryo's statics,
  local-static guard words, one string, and 327060, which is BackgroundLoader's s_fileLoadMutex (FFileLoader::Load
  119110 locks it; a separate mutex, not an alias). Its names row (u124) holds the modern decorated name, while cl
  13.10 emits a file static as `_s_x`; the tool now also looks a static up by its identifier.
- The unmapped symbols (598): `$S` guards, VC7.1's iostream statics, and read-only constants the original has as
  immediates. None are mutable game state apart from s_fileLoadMutex.
- The gate's `-X +Y` globals (--gate, results/gate/*.tsv, 12 hours old): 24 rows after removing same-object pairs and
  loop end pointers. Every one is inlining (the callee's globals counted in one side only) or a stale row; none is
  a function of ours on a different variable than its original.
- Verified: audit_aliases exits 0. audit_globals has no new problems (its 17 unmapped are other workers' new
  PIRATES_MODERN symbols). buildcheck ui/MessageBox.h: 39 files, 0 fail. scan x64 of MessageBox.cpp and
  GameGlobals.cpp: both compile. tucheck MessageBox.cpp: verdicts unchanged. The logic tests (worldgen, monthly,
  landbattle, save 1..3; sailing 1; existing dumps, the original not run): all identical.
- 2026-11-13, barmaid on the real path (build/run64_freeze*/realflow*.txt, realbp.txt; the town card forced to the
  tavern, everything else by mouse and Enter, ControlScheme = 1): she is selected by a click on her in the 3D scene
  at 16:9 (1920x1080), 16:10 (1920x1200), 21:9 (2560x1080, a window larger than the screen, so the client-to-back-buffer
  mouse scaling is exercised), 4:3 (1440x1080) and 2560x1440: 57 selections, 0 misses. The scene is Hor+ at the
  interface's height, so her picture and the HUD fifths line up at any aspect. The villain summary's sword closed it
  12 of 12 times (16:9, 16:10, 21:9). Enter (WASD on) advanced every box and closed every ship-route map. Not
  testable headless: real activation (/headlesstest forces m_bActive; a hidden desktop fails CreateDevice) and
  borderless (/headlesstest forces windowed).

## 2026-11-13: scene coverage, the hang watchdog's false positives (movies, loads) and its 20 MB dumps

- Found by the menus coverage worker on a headless new career with SkipIntro=0 / SkipMovie=0: every Bink movie
  longer than 10 s (PiratesOpening1.bik and PiratesOpening2.bik run about 100 s each) wrote pirates64_hang_*.txt and
  a 20 MB .dmp, two per new career, in 0.1.1. The watchdog's "alive" was "RenderFrame swapped", and PlayBikMovie's
  loop presents through the device itself. The stacks showed the frame thread in PlayBikMovie's Sleep.
- Now (platform/CrashHandler.cpp, PIRATES_MODERN throughout): progress is a frame (RenderFrame), a movie frame
  (BinkMovie::ShowFrame) or WaitForKey's poll (a still picture waiting for the player, unbounded by design). Work
  that legitimately draws nothing for a while says so: WaitCursor (game/ShipSpawn.h; shown = busy, Restore / the
  destructor end it) covers the original's own loading marks (InitializeWorld, PlayCareer's warm-up, PrepareSailing,
  save and load, the scene set-ups, the model loads, the battles' set-ups), and WinMain marks the benchmark (the first
  start, shaders on a cold cache) and CreateWorldScene. While busy the threshold is 60 s instead of 10 s. Nothing is
  reported before 30 frames (the device, the start-up). Loops that pump messages and draw nothing are not counted as
  progress on purpose (a stuck modal loop that only reads input is a hang to the player too).
- The hang dump is MiniDumpNormal + thread info + unloaded modules (stacks only: the data segments, the world maps
  being globals, were most of the 20 MB). At most 5 hang reports are kept beside the exe: older .txt / .dmp are
  deleted before a new one is written.
- Looked at and left: the dance's 3 s wait before it starts (under 10 s), device loss and alt-tab (the watchdog only
  counts while the window is in front), the benchmark's offscreen draws (now busy).
- Verified: build/tmp_scenes/menus/watchdog/ (spin: the freeze worker's forced spin at RenderFrame #600 still
  reports; movies: four headless new careers with the movies on, no report; sneak: /mode=sneak, no report).

## 2026-11-13: the quit deadlock (the game does not close after a quit at sea)

- Found by the sea play-through worker's hang watchdog: WM_CLOSE while a message box was up at sea (the fame hint, the
  post-battle news), 2 of 2; the process never ended and kept the single-instance mutex. Stacks
  (build/tmp_quit/pirates64_hang_20261113_170552.txt): the main thread in DestroyWorldScene -> ~LandscapeManager ->
  StopLandscapeStreaming, in WaitForSingleObject on g_landscapeMutex (the main thread is no game Thread: Current() is
  NULL, a plain wait); the stream thread in FLandscapeStreamController::Run -> LoadNextCells (inlined), in Pause's
  30 ms wait.
- **The cycle**: the stream thread holds g_landscapeMutex for a whole pass (Run takes it with Lock(0); also
  m_requireMutex during a full pass). LoadNextCells, for a cell of a landscape whose maps are not taken in yet, loops
  "release the context mutex, LoadNextContext, 30 ms on its own stop event, retake the context mutex" until
  FLandscape::m_bLoaded, which only OnContextLoaded sets, called from the foreground's Update (its m_mapsLoaded
  pass). StopLandscapeStreaming takes g_landscapeMutex first and only then sets the stop flag and runs Update. So the
  foreground waits for the mutex, the thread waits for the foreground's Update. Nothing sets the thread's stop event
  but the thread's own Exit. While a box is up nothing calls UpdateStreaming, so any cell request of a landscape not
  yet loaded at that moment (the post-battle box comes right after the jump back to sea) parks the thread in that loop,
  and a quit from there always hangs.
- **The original has it** (an original bug, transcription right): StopLandscapeStreaming ee510 (lock 0x72705c, then
  +0x1c = 1, Exit if current, +0xcd = 0, Update(NULL), release), Run 116c70 and LoadNextCells 117b80 (the wait at
  117c85..117d73 re-reads +0xa0 of the landscape each pass, no stop test; only the thread's own stop event ends it)
  are ours instruction for instruction. ~LandscapeManager e6770 calls ee510 right after DeleteFeatures and
  DeleteFlatSpots; its only caller is DestroyWorldScene 294c0, run once at the end of WinMain. Yesterday's pool lock
  (s_cellPoolLock) is innermost and not involved; the watchdog changes no order.
- **In play**: no freeze. While a box is up the thread sits in the loop holding g_landscapeMutex until the next
  UpdateStreaming after the box. The foreground's takers of g_landscapeMutex that do not pump Update
  (GetStreamController, AddLandscape, LoadLandscapeGlobals' paging radii, StopLandscapeStreaming, the controller's
  destructor) run only in CreateWorldScene and at exit; RefreshLandscape (load, PrepareSailing) spins Update(NULL)
  while it waits, which takes the maps in itself. Same in the original.
- **Fix** (PIRATES_BUGFIX, LandscapeStreaming.cpp; the original's code is the #else): StopLandscapeStreaming asks the
  thread to stop (s_pStreamController->RequestStop, without the mutex: GetStreamController takes it) before
  waiting for g_landscapeMutex; LoadNextCells' maps wait, once a stop is asked for, puts the key back on m_requested,
  releases the context mutex and returns false (LoadCell not called: nothing half-made; the cell context stays for the
  destructor to free as before), so Run releases m_requireMutex and g_landscapeMutex and leaves its loop. After its
  Update, StopLandscapeStreaming waits for the thread handle (when the thread was started: m_resumed, or m_exited once
  Exit cleared it), so no pass can run while ~LandscapeManager shuts the terrains down (that window exists in the
  original: a pass whose stop test came before the flag). Lock order relied on: g_landscapeMutex -> m_requireMutex
  -> FFileBackgroundLoader::m_mutex / a context's mutex -> m_attachMutex -> s_cellPoolLock (the original's, unchanged);
  the foreground takes g_landscapeMutex holding none of them and waits for the thread holding nothing; the thread ends
  only from Run's loop test, holding nothing (its stop event is still set only by itself).
- **The other threads at exit**: the audio thread (AudioManager::Shutdown drains the queue, then StopAndWait; the
  thread's only lock, m_contextMutex, is short on both sides), FileCopyJob (StopAndWait sets the flag first, its loop
  tests it), the file loads' s_fileLoadMutex (held only for a read, no wait on another thread inside), the WatchDog
  (Config.ini) thread, the hang watchdog, the crash reporter and the headless script thread (detached loops on Sleep /
  their own events; ExitProcess ends them): none waits on the main thread holding something it needs. Every quit (main
  menu Quit, the pause menu, WM_CLOSE in any mode) ends g_app.Run and reaches DestroyWorldScene once; quit to the main
  menu and a new career do not destroy the world scene.
- **Proof**: build/tmp_quit/model.cpp (two threads, the same order; the thread made to be in the wait before the
  quit): original order 5 / 5 rounds hung, fixed 500 / 500 returned. The game, headless (build/run64_quit: setup.ps1,
  runone.ps1; /FXSLOAD= a sailing save of the sea worker's): forced state, forced_after.cdb (at the 60th
  DrawMapCells: LandscapeManager::m_bActive = false, so no more UpdateStreaming, as under a box, and the stream
  position moved to x 188000, a landscape not loaded; WM_CLOSE 3 s later): the exe without the fix (the sea worker's
  of 16:00) hung 5 / 5 with the reported stacks; with the fix 20 / 20 ended with exit code 0, each through the new
  stop in the maps wait and the thread join (breakpoints on both lines), about 0.3 s after the WM_CLOSE. Random WM_CLOSE
  while turning (a held key; 9.3-25.7 s after start, so some during the load) on the fixed exe, no debugger
  (stress.ps1, two folders in parallel): 125 / 125 ended with exit code 0, at most 2.1 s after the quit (median
  0.44 s), no hang report (2 more were skipped: another worker's original game was running). The random runs show no
  regression but cannot tell whether a request was pending at the quit; the forced runs are the proof for that state.
  Gate: tucheck verdicts unchanged (results/gate/LandscapeStreaming.tsv identical); scan.py x64 compiles.

## 2026-11-13: scene coverage, town area (no bugs found)

Played through to the end, headless (build/run64_town, scripts run*.txt / bp_*.txt), states set with cdb at the
scene's entry and read back afterwards: governor (first visit, promotion and estate, amnesty 2000, paid letter 250,
mission offer, fencing master), the daughter (introduction, ball, the dance with no input -> score 9 and the
terpsichory box, with matching keys -> 166, level-3 gift, romance 0 -> 1; jewelry, fiance challenge, fiance duel
lost), the dance trainer (/mode=dance, the only place "Another dance?" exists), tavern (bartender, recruits,
traveler map / news / items / family news, the annoying captain duel lost and won), merchant (each good, Sell All),
shipwright (repair, seven upgrades, selling one ship of two), Divide the Plunder (advance, new voyage), Check Status,
and the village / mission / settlement / pirate-haven menus (VisitTown's index replaced at the first call, so these
menus ran at the player's own position). Rows in checks/scene_coverage.tsv (area town).
- **The dance's beat advances** after 6fe27e8: music position 0.4 -> 91.8 s, a step per bar, the dance ends on the
  clock past the last cue; a 4/4 trainer dance (157 cues) as well.
- daughter.pcx's dotted holes in the trainer boxes are the original's too and are gone after e28b837 (reshot).
- Harness, not bugs: the headless cursor sits at the window centre and pre-selects the tavern person, the trade row
  and the shipwright button under it (the original's HandleTavernMenuInput, rva 68f0, does the same); click the
  tavern slots (x 160 / 288 / 416 / 544, y 240 at 640 x 480). Keys in the first second after a box opens can be
  lost. Two cdb breakpoints on one address replace each other (one run stopped dead under cdb that way).
- Not reached: plain "Talk to the Captain" at a haven, the fiance duel won, Grape Shot bought.

## 2026-11-13: the render oracle's close (what it established, what it cannot compare, how to rerun)

The render oracle (tools/render_oracle, README there) is stopped here for release 0.1.2. It captured the original
and ours under debuggers, both clocks pinned and the entry state equalised, and compared the Direct3D 9 streams and
the game thread's CRT rand state per frame. It found the shader, filtering, sky-colour, particle and clock bugs
(entries above).
- **What matches** (Release of 13:24, each side run twice; build/render_oracle/randcheck.txt):
  - sailing_town and open_sea: identical for 300 frames, each side reproducing itself for all 300;
  - duel: identical for its 514 frames, crews included; it parts at 515, on the exit path back to our menu;
  - sneak, dance, shipbattle, landbattle: identical for 200 (in a run before the sparkle pin, both sides reproducing);
  - tavern: identical for 264 (one of our runs had a sparkle swirl at 265, before the pin).
  - governor, shipwright, townmenu and merchant were limited by the swirl and were not rerun with the pin.
- **The original is not deterministic on its own**, from three sources, all pinned by the harness on both sides:
  - The water sparkles: WaterSparkle seeds its generator with its own address (`m_seed = this`; the original's
    Water constructor, e24b0, does the same). A swirl ("PCloud", 203 CRT rand calls a frame) appears at a
    heap-dependent moment. When that falls in the sail-in before a town, the missions, the event log and the wind
    at the town differ between two runs of the original.
  - Background loads: SMF_BACKGROUND models are attached by NiStream's thread whenever the load ends.
  - Real input: GetAsyncKeyState is global, so the user's keys reach any run.
  Ours reproduces all three as the original does: they are not bugs to fix, and only a determinism option would
  change them.
- **Harness fixes the same day**:
  - Our rand / srand pins were not limited to the game thread, so a loader's rand could take the seed. That caused
    the old "175 calls, no callers" results.
  - The guard reuses dump.py's other_games (the user's game: outside build\, or in build\msbuild\x64\Release). It
    asks again for a path that can't be read yet, so other workers' runs no longer stop the original's.
- **What it cannot compare**:
  - Texture contents uploaded at run time beyond level 0.
  - DXVK's own rendering (the replayer is 32-bit, on the system D3D9).
  - Anything time-dependent per frame without the pinned clocks.
  - Draw pairing of look-alike skinned characters, which is heuristic.
  - The original's x87 runs at 24-bit precision after CreateDevice, which ours reproduces only for the game clock
    (X87Single).
- **Rerun**: `python tools/render_oracle/randcheck.py <view>[:frames] ... [--exe-dir DIR]` for the rand table (run
  serially; it copies the exe, never runs it in place). `capture.py <side> <view>` plus `diff.py <view>` for the
  draw streams. The pins' switches are in the README.

## 2026-11-13: scene coverage, land area (no bugs fixed)

Played through headless (`build\run64_land`, rows in `checks/scene_coverage.tsv` under `land`): sneak into a hostile
town to the mansion; sneak caught -> prison -> sentence served; land battle won -> sack -> new governor (the town
changes nation); land battle lost -> prison -> window escape; treasure map bought from the traveler -> dig scene ->
gold; the TreasureTemples temple seen from sea and from a landing party; lost relative found; lost city scene;
divide plunder -> retire -> retirement screen -> champ.ion -> main menu. No crash, no hang, no game-code bug found.
- The temple label "Lookout Marsh" is right: `@TEMPLE` is the text.ini table Coast/Bay/Beach/Cove/Marsh/Creek/Landing.
- Faithful oddities, not bugs: "The broken defenders scatter and run!" is set and never shown (the original too,
  RVA 38e30); the champions file writes the name list count x count times (the original, RVA 25b0); the mansion door
  test needs y in 19251..19499 (SneakCell rounds).
- Unconfirmed: the retirement screen's PIRATES_MODERN Enter-to-leave (DismissKeys) ignored a scripted Enter;
  Escape works. DismissKeys takes only WM_CHAR '\r' and the harness posts WM_CHAR only for '0'..'Z', so it may be the
  harness; check with a real keyboard.
- Harness lessons: town-card Down keys were not deterministic across runs (hover from the real mouse?); the tavern
  people are picked reliably with `click 320 240` (the traveler); the traveler's offer is a rand1 test, forced with
  `r edx=1` at `VisitTavern+0x3dc4` (build-specific).
- Not reached: Montalban hideout battle and duel, the wedding, attack from the sea, villages / mission / haven on
  foot, Raymondo / Mendoza, sneak to the tavern, bribe paid.
## 2026-11-13: scene coverage, sea leftovers (sea2)

- No bugs found, no src/ edits. Rows in checks/scene_coverage.tsv (area sea2); evidence under build/tmp_scenes/sea2/.
- Quit deadlock recheck: with the LandscapeStreaming.cpp fix, WM_CLOSE with the after-battle "News of your victory" box up
  and the pause menu's Quit Game both exit by themselves (the sea worker's two hangs no longer reproduce).
- Escort encounter covered: anger raised so SpawnCareerShip adds escorts; attacking the escort redirects the battle to the
  escorted ship with the escort in slot 5 (DoShipBattle / CreateBattleShipsAndDoBattle), capture works.
- Pirate-hunter dispatch above Apprentice fires (MapCells, SpawnShip, career PirateHunter, map label) but the meeting and
  battle were not reached. A docked top pirate's ship is never offered (IsShipApproachable excludes SF_Docked): it must be
  undocked by the player coming within 16 of it (MoveShip), which explains the sea worker's failed attempt.
- Not reached (scripts prepared in build/run64_sea2): top pirate's real ship, prison "I'll stay", loading the battle
  autosave, menus s6 / s8, city click on the pause map.

## 2026-11-13: Enter closes leave-only screens (the barmaid's "freeze")

- User: "Enter should close appropriate dialogs yes." Inventory from the code: `checks/dismiss_keys.tsv` (every modal
  wait, what leaves it in the original, changed or left and why). Rule: a screen whose only action is to leave it
  also takes the message boxes' accept keys; a screen where Enter already does something is left alone.
- The message boxes accept Enter ('\r', main or numpad), Space and VK_CLEAR (numpad 5, Num Lock forced off). They
  FlushInput when they open, but do not filter auto-repeat: in the original a held Enter runs through box after box.
- Changed (`PIRATES_MODERN`, each site maps an accepted key to its own Escape right after the read, so the rest is the
  original's code): villain summary (4a710), treasure map piece received and the treasure maps page (GiveMapPiece
  93440), status (43a00), log (3cde0), player (3ffc0), top ten (53a20), Hall of Champions (54af0), retirement (57190).
  Already taking Enter: message boxes, ShowMap (pause and standalone), cutscenes, the any-key pictures. Left:
  fleet, pedia, options, files, menus, name entry, tavern choice, merchant, shipwright, land placement (Enter acts);
  ShowLogbookPage (unreachable: its one caller passes x < 0).
- `DismissKeys` (input/Input.h): the first read after the screen's first frame arms it (GetTickCount); then a key
  counts if it is '\r', ' ' or V+VK_CLEAR, its WM_KEYDOWN was not an auto-repeat (lParam bit 30) and its message time
  is not before the arming; a gamepad input counts if it is A (raw) or '\r' (the Menu map's A). FilterInputMessage
  records the last WM_KEYDOWN's GetMessageTime and repeat bit; GetRawInput whether its input came from a pad. Same
  set in both control schemes (the WASD map's [Menu] is empty).
- Harness: HeadlessScript `repeat <key> <ms>` (auto-repeat WM_KEYDOWNs, bit 30 set, every 33 ms) and the key name
  `clear` (VK_CLEAR).
- Verified headless (build/devbuild_enter, build/run64_enter; logs and shots in build/tmp_enter/run2, pages3):
  barmaid forced in cdb, her rumour forced to a forged villain quest (bp.txt), WASD on, 1280x720: Enter, Escape, the
  sword click, numpad 5 and Space each closed the summary; Enter held on her box (its auto-repeat closes the box and
  runs on 5 s into the summary) left the summary up until a fresh press; the Enter that closed her box never closed
  the summary. Pause pages from the town menu's Check Status, numpad scheme: status stayed up under 2 s of held Enter
  and closed on a fresh one; top ten, log and player page closed on Enter; log on Escape. Not tested separately: a
  fresh Enter posted while the summary is loading (rejected by the message-time test by construction).
- Retirement screen ignoring a scripted Enter (land worker, no log kept): same path as the Hall of Champions; the
  expected cause is an Enter queued before the screen's first frame (it loads a portrait, nine rank models and the
  fonts first), rejected by design. Not reproduced here.
- tucheck: all nine files' results/gate tables byte-identical before / after. scan x64: 9 of 9 compile.

## 2026-11-13: flat spots: loaded terrains read again (user: "Flat spots: yes reload")

Follow-up of "flat spots on a second new career" (its open item 1).
- **Where the levelling lives**: Terrain::FlattenSpots writes the terrain's own heightmap (FLandscape::m_heights, the
  buffer the background loader read from the _H.bmp; cells are built from it) in place. It runs from AttachModels,
  i.e. once when the terrain's maps are taken in (Update -> OnContextLoaded), and from PrepareTerrains on every
  loaded terrain. Only UnloadMaps gives the buffer back, and its only caller (original 112870 <- 115cb0) is Update's
  map unloading, which the streaming thread queues when a terrain leaves the UnstreamMap radius (50000) of the stream
  position, plus the destructor at exit. UnloadAllCells (duel only) and RefreshLandscape (texture switches) drop
  cells, not maps. The quit to the main menu, the menu, StartNewCareer and PlayCareer unload nothing.
- **Measured in the game** (build/run64_terrain, cdb; 58 terrains): at the first main menu none is loaded. Quick
  Start career seed 1 at its 150th sailing frame: 15 loaded; at career 2's InitializeWorld entry the same 15; at
  career 2's 150th frame (seed 2, starting nearby) all 15 still loaded, plus 2. So after "career A, quit, new career
  B", every terrain within 50000 of A's last stream position is still loaded with A's spots and without B's (B's are
  only applied to terrains taken in later); the ones B sails away from are dropped and come back correct. Heightmaps
  of B after A against B in a fresh process, original behaviour: 2627 samples differ on 6 of the 17 terrains (A's
  levelling at 7 of A's spot centres, B's missing at 5 of B's).
- **Loads already drop them, by accident**: PrepareSailing passes `GF_InLandingParty != 0` as PrepareTerrains'
  atFlagship, so at sea PrepareTerrains streams around `g_landingParty.xPosHi[0], yPosHi[0]` unscaled (hi units: 1000
  times too far; the flagship branch divides by 1000); the original's ed490 does the same (decomp line 113). Every
  terrain leaves range and is unloaded by that UpdateStreaming (cdb: a data breakpoint on m_bLoaded, stack
  Update <- UpdateStreaming <- PrepareSailing), and comes back from disk with the new list. In-career quick load (L at
  sea, seed 3 career) against the same save loaded in a fresh process: identical heightmaps, also in the original.
  Only a load into a landing party (atFlagship true: the flagship's position) keeps the terrains near the ship,
  levelled by the old list plus the new one. The odd stream position itself is left as it is (a reload behind the
  load; reported, not asked about).
- **Fix** (PIRATES_BUGFIX, always on): LandscapeManager::UnloadTerrains (LandscapeConfig.cpp): nothing when no
  terrain is loaded (m_bLoaded is written only by the main thread); else g_landscapeMutex taken as RefreshLandscape
  takes it (Update(NULL) while the thread holds it waiting for maps), Update(far away: UnloadLandscapeForDuel's
  -200000) to drain what the last pass left (unloads, maps to take in, cells to attach) and to move the stream
  position out of every terrain's range, then for each terrain RefreshLandscape (cells, cell context; the mutex is
  taken again inside, a Win32 mutex is recursive) and UnloadMaps. Called by InitializeWorld before DeleteFlatSpots
  (before ProbeLand too, which reads heightmaps when piratemap*.dta are missing), and by PrepareTerrains when a list
  is replaced (m_flatSpots not empty: not after InitializeWorld(true) of a main-menu load, whose list is empty). The
  next UpdateStreaming moves the position back; terrains then stream in from disk with the current list. Lock order
  is the existing one (g_landscapeMutex, then the controller's); nothing in LandscapeStreaming.cpp changed (the quit
  deadlock fix there is untouched). No rand() (none in terrain/). Cost: freeing buffers behind the career start's /
  the load's wait cursor; the reload is the streaming that follows anyway (AB run 19.5 s before, 20.0 s after).
- **Proof** (build/run64_terrain: setup.ps1, run.ps1 <AB|B|AL|L|S> <before|after>, compare.py; before =
  build/devbuild_quit, after = build/devbuild_terrain; every box answered 0 by cdb with the menu's first choice
  patched to Quick Start, town cards answered "sail away", rand seeded by a debugger-made srand call at
  InitializeWorld's entry (it rolls places before its own clock srand calls) and every srand inside pinned; the
  heightmaps of all loaded terrains written with .writemem at the 150th sailing frame). Fixed: B after A = B fresh,
  17 terrains, 0 samples differ; B fresh identical before and after (a no-op for the first career); in-career load =
  fresh load (14 terrains) before and after; fresh load identical before and after. Seeds are deterministic (two
  fresh B runs byte-identical).
- **Flag clones** (open item 3): InitializeWorld now deletes each previous g_flagModelClones entry before cloning
  (PIRATES_BUGFIX; nothing reads the array; SceneModel's destructor unregisters it, as the land battle's deletes of
  its clones). build/tmp_flatspots/flatspots.cpp clears the stub clones between its two worlds.
- **Left as it is** (user did not ask): a load rebuilds the places' spots at the cell corner and adds 44..46.
- Checks: tucheck LandscapeConfig / WorldLocations results/gate byte-identical; scan x64 2 / 2; worldgen 20 seeds
  x64 fast BUGFIX identical (stubs_worldgen.cpp: UnloadTerrains no-op). `--build modern` worldgen fails before this
  change: WaitCursor's NoteBusyForHangWatchdog (4068432) is unresolved in the test and crashes at InitializeWorld+0x6e
  (needs a stub in tests/logic; not done here).

## 2026-11-13: screen fades: white, missing, blocky; frame captures at the back buffer's size; scene fades

The user's report from playing 0.1.1 at 2560x1440: no fades between the town card and the tavern / shipwright, the
fades that show are "weirdly white", text sometimes looks nearest-filtered.
- **White: a transcription error.** UpdateScreenFlash (ab9e0) gives the capture's quad alpha << 24 | 0xffffff and the
  plain quad alpha << 24 (`shl esi, 0x18; mov ecx, esi; or ecx, 0xffffff` for +0x10, `mov ecx, esi` for +0x14):
  black. Ours gave both the white. Oracle: the original's governor frame draws the plain quad col 90000000, ours
  drew b2ffffff (now a1000000 / a1ffffff, card_gov). Fixed in render/TimedEffects.cpp, not under a switch.
- **Missing card -> tavern / shipwright / merchant fades: the original has none.** Captured with the card really shown
  (build/tmp_fade/capture_fade.py: the card's box gets a 1.5 s timeout, then its return value is set; views
  card_tavern / card_wright / card_gov / card_merchant; snapshots build/tmp_fade/orig_*): a hard cut, no flash
  started (the original's stores to g_pendingScreenFlash in VisitTown are 1.0 / 2.0 / 1.0, as ours). The oracle's own
  tavern / shipwright views answer the card on its first call, so their flash was the sea -> card one. Cross-fades in
  the original's towns: sea -> card (1 s, VisitTown), card -> governor (2 s; 1 s for a village chief / abbot),
  a village's or mission's trade both ways (EndLeaderScene / g_leaderSceneFlash, 1 s), the message boxes armed with a
  negative value (0.5 s when dismissed: tavern traveller, governor, daughter, plunder, ...), DuelIntro (2 s),
  treasure maps (2 s), the duel's -1001 (a flash every frame). User: "Add them anyway yes" (below).
- **Blocky text during fades**: the 1024 x 1024 capture drawn POINT (the original's default map filter, engine change
  15) over 2560 x 1440: 2.5x nearest magnification of the captured HUD. Outside fades ours draws every DXT texture
  LINEAR (card_tavern at 2560x1440, DXVK: 0 POINT draws but the flash quad; the original is POINT on everything until
  the D3DX leftovers are resynced, then LINEAR on text).
- **Frame captures at the back buffer's size** (user: "Yes that could be fixed"), PIRATES_MODERN: the screen flash's
  capture and the SNAP pictures (message boxes, the villain-quest snapshot, ShowSnapPicture) are made at the back
  buffer's size (GetFrameCaptureSize, render/FShadowManager); engine change 17 lets NiRenderedTexture take that size
  (port.patch NiRenderedTexture.cpp, NiDX9Renderer.cpp: CAPS_POW2_TEXT only when the device asks for powers of two;
  libs rebuilt x64 / x86). A SNAP picture is copied into the corner of a power-of-two source texture (the engine
  replaces other source sizes) and shown 1:1 by its width / height; the copy goes row by row (width * 4 bytes, not the
  pitch). The flash quad samples LINEAR under PIRATES_MODERN. Not resized on purpose: the 512 x 512 advanced-lighting
  glow and the 512 x 512 reflection (not compared with the original at 1024 x 768). "SHOT" (unused by the game) is
  left at 1024.
- **Scene fades** (PIRATES_MODERN, `[Modern] SceneFades`, default 1): 1 s cross-fades card -> tavern / merchant /
  shipwright and back. One capture per fade, no work on other frames: going in, the original's governor path (pending
  flash + one polled card frame: StartScreenFlash draws it); coming out, CaptureSceneFade draws the scene's last frame
  once more into the capture before the scene is torn down (FrameRender's DrawLastFrame: ClearHudNodes holds the last
  frame's HUD, world text and backdrops by reference until the next frame's are cleared). Calls: Tavern.cpp (TC_Leave,
  not after a lost duel), Shipwright::Run's exit, VisitMerchant (not a village's or mission's trader). Steps aside when
  an original flash runs or is pending (g_pendingScreenFlash > 0, g_leaderSceneFlash). Not faded: Check Status (the
  pause menu ends flashes, PauseMenu.cpp), Divide the Plunder (own armed flash), the governor's way back (the
  farewell box is armed), the tavern close-ups (camera moves in one scene). Counted with cdb (RenderTexture::Render on
  the flash's capture, a write breakpoint on g_sceneFadeCaptures): card -> shipwright -> card = sea -> card's capture,
  the entry's, the exit's; nothing per frame.
- Proof (build/tmp_fade, run folder build/run64_fade, go.ps1: card answered by cdb after 2.5 s): gov1440_before.png
  (0.1.1: white wash), gov1440_exact.png (after), tavrt_once.png / wrightrt_once.png (scene fades, 2560x1440),
  final_* folders (SceneFades 0, 1280x720, 1024x768); textcrop.png (captured text as sharp as live). Oracle,
  clock pinned, card -> governor: 61 flash frames of 2.0 s on both sides.
- Open (widescreen lane): a capture is DrawScene without DrawAspectBars, so the card fades out with sea beside it
  where the live card has black bars (the original's sea -> card and the entry fades alike). (Since done:
  DrawSceneWithAspectBars / DrawLastFrameAspectBars.)

## 2026-11-13 (later): scene fades at odd window sizes, the merchant's lost backdrop, 0.25 s

The user plays in a resizable window (about 1527 x 1046); the fades had been tried at 16:9 and 4:3 only.
- **Card text far down in the card -> tavern fade**: ShowMessageBox puts a box at the bottom of the screen when
  GF_InTownScene is set, its y is below g_hudHeight / 5 and even (a scene's caption box). VisitTown's tavern case sets
  GF_InTownScene before FadeIntoTownScene's polled card, whose y is g_hudHeight / 24: even at 1527 x 1046, odd at
  2560 x 1440, hence "depends on the window". FadeIntoTownScene clears the flag around the polled card. The polled
  card also opens with the highlight the player left (g_lastMessageBoxHighlight, ShowTownCard's modern parameter);
  it opened with none.
- **Merchant -> card: flat blue instead of the backdrop**: the merchant's painting is an HQF_BACKDROP quad, the
  backdrop root's only child. ClearHudNodes detaches it, and NiTArray::RemoveAt drops the array's size when its last
  slot empties, so the root's array count is 0; SwapLastFrameHud only put back children below the count. It now puts
  them back with SetAt (which grows) and takes them off with DetachChildAt. World text had the same hole (its last
  child).
- **0.25 s fades vanished behind a load**: the frame after a scene fade's capture comes after the scene is built or
  torn down (0.3 s and more), and its dt ended the fade before it was drawn (with 1 s the first third was eaten). The
  first update of a scene fade's flash adds no time (ArmSceneFade / CaptureSceneFade, TimedEffects.cpp).
- **The capture was a pixel off and resampled; widgets showed through**: vanilla draws the flash as two HUD quads of
  whole interface units; on a screen that is not 4:3 that rectangle is not the screen's (GetHudScreenRect rounds the
  margins up: at 1527 x 1046 the quad is 1529 px wide), so the faded frame sat a pixel off, bilinear; and the
  FxWidgets (the trade screen's buttons) are drawn after the HUD, so they popped in over the fading card at full
  strength. Under PIRATES_MODERN every screen flash (the original's too) is drawn by DrawScreenFlashOverlay after the
  aspect bars, straight with Direct3D (state block saved and applied): the black, then the capture texel for pixel
  (POINT when the capture is screen-sized), the same alpha as vanilla's quads. MakeScreenFlashCapture makes no quads.
- SCENE_FADE_SECONDS 0.25 (user: "These fades are *way* too slow ... Make them really quick").
- Proof (build/tmp_fade/w3; run folder build/run64_fade; run1.ps1 / batch.ps1, ana.py, exitchk.py): with the fade
  held at full strength by cdb (duration written to 1000 s), the frame after the switch against the last live frame:
  card -> tavern at 1527 x 1046 mean 0.49 (live-to-live 0.44, the card's clouds move), dy 0 (was dy 1 and 3.7 with
  the HUD quads); tavern -> card mean 0.02. Normal speed: the first frame after the switch equals the last live one
  (step 0.00), then about 12 steps of 4..20 over 0.25 s.

## 2026-11-13 (later): WASD keypad faces without digits, labels in the digits' look

The user: ship "clean" keypad faces and draw the bound keys where the digits were, "aesthetic like the originals"
(DECISIONS, "WASD keypad faces without digits"). Replaces the same day's outlined label.
- **Which file loads**: the faces are loaded as `keypad_*.tga` (sailing/GameModels.cpp); the asset lookup is by
  lower-case file name, so the `.tga` entries (Pak1-4) are the ones read. The `.dds` of the same names (Pak3/4/6/8)
  are an older layout (smaller icons, other digit places) that nothing loads; the per-key `keypad_<name>_normal.dds`
  icons are an older coin design. Neither is usable as a donor.
- **The digits**: the same serif digits, bevelled gold (opaque pixels average (215, 168, 17)), with a black drop
  shadow: alpha = 0.67 x gaussian(digit alpha, 1.6 px) moved (2, 3) px (fits clean instances to 2/255 rms); the
  dance face's shadow is darker and wider (x1.55, 2.3 px, (2.25, 3.5)). The faces were not all made with the digits
  at the same sub-pixel place: nav, shipbattles, duel, landbattle_c and most of landparty have them exactly where a
  clean instance has them (to 6 levels on the opaque core); dance, landbattle_a/b (identical to each other but for
  the 5) and three landparty keys are off by a fraction of a pixel.
- **tools/assets/clean_keypad.py** (reads unpacked/, writes dist/pirates64_assets/*_wasd.tga with the originals'
  header and footer; asserts no pixel outside the digits' areas changed). Exact faces: the digit layer (the clean
  instance's body over the fitted shadow) is undone exactly ("over" inverted) wherever it is less than 70 % opaque;
  only the core strokes are lost. Others: the shadow undone by the per-instance fitted model, the grown digit lost.
  Lost pixels: mirror-image donors (HAND: the arrows from their opposite arrows, the dance's hands from the other
  hand, the hourglass from its own other half; direct copies for whole areas, colour-matched, without the donor's
  drop shadow where it would fall the wrong way; Poisson-blended for thin strokes) or a two-layer Laplace fill
  (icon over its soft shadow, the outline kept sharp). A first version filled everything by inpainting and the user
  found the covered icons "mangled"; the sheets for judging are build/keypad_compare_1/2[_highlight].png (original
  row, clean row, 3x) and build/keypad_compare_cases.png (6x, every digit-over-icon key).
- **Shipping**: `pirates64_assets\` beside the exe (tools/package/manifest.toml; the readme's uninstall list gets the
  folder), not under Assets\ (the original exe indexes Assets\ by file name). Loaded by relative path (a path with a
  folder is opened on disk first; the exe's folder is the current directory), only the files that exist, beside the
  originals; DrawKeypad picks per frame by g_controlScheme, so the options toggle needs nothing more. A missing file
  falls back to the original face (labels over the digits).
- **Labels** (DrawKeypadKeyLabel): centred on each key's digit centre (measured on the faces), HUD text size 60 (its
  capitals cover the digits exactly: shot over the original faces), gold 0xffe0b41c, shadow = three black copies at
  alpha 0x38 at (+1,+1), (+1,+2), (+2,+2) units; wider than 14 units -> smaller, down to size 36 ("Space").
- Headless: build/run64_keypad (shoot.ps1 -Scheme, -NoFaces; batch.ps1 for every mode and size; kpcrop.py). The
  m_duel script (2 s steps) stopped at the difficulty menu in both runs with the faces present and worked in both
  without; the s_* scripts double the steps and work. Cause not looked into (loading eight 256 KB TGAs should not
  take seconds).
- **Labels, second version** (the user on the text labels: "first [the original digits] reads gold (3d letters,
  shiny) second [ours] reads mustard with a shadow"): pictures. No font of the game's is the digits' face: Capt Kidd
  (the menus' gold font) is rough pirate lettering in a paler, grainy gold, the HUD font a humanist small-cap serif,
  the per-key coin icons' blank_NN digits grey (build/keypad_digits_vs_captkidd.png). Of the open serifs fetched (Google
  Fonts) and the serifs installed with Windows overlaid on the painted 1-9 (build/keypad_font_overlay.png; mean IoU of
  the 50 % masks, which favours bold weights: Crimson Text Bold 0.73, Calisto MT Bold 0.72, Palatino Bold 0.70,
  Crimson SemiBold 0.69; Goudy Old Style 0.50), baked side by side (build/keypad_label_font_candidates.png), Crimson
  Text SemiBold looks closest (the Bolds are heavier than the painted strokes). tools/assets/keypad_labels.py renders it at the figures' height and colours each pixel from
  the painted digits' opaque pixels nearest in (outline slope x, y; depth from the edge; height in the glyph): the
  bevel and highlights come along. The generated 1-9 beside the painted ones: build/keypad_labels_digits.png. One TGA
  per label and scale (1, 2, 4 x the face pixel; 147 files in pirates64_assets\labels\), each a SceneModel quad
  drawn centred on the digit's centre at 62.5 % / scale; the scale is the smallest at least the screen's pixels per
  face pixel (1024 x 768: 1; 1527 x 1046 and 2560 x 1440: 2), as the HUD quads are bilinear without mipmaps.
  Labels with no picture keep the text.

## 2026-11-13: fonts lane, sharp text (docs/features/fonts.md)

- **The main font's texture**: newfontwithbuttons_150.dds is 512 x 512 DXT5 with one level (no mipmaps); LoadTexture
  loads a .dds with prefs COMPRESSED / mipmaps NO. Every glyph is white with a black drop shadow (fitted: 0.75 px
  right, 1.5 px down, Gaussian 1.0 px, opacity 0.55) and a slight shade darkest at the upper left edges. A texel is
  `g_windowHeight / 768 * size / 100` screen pixels (DrawHudText: size * interface width / 1024 / 100 units, a 4:3
  interface 640 x 480 in GetInterfacePixelHeight pixels).
- **The .fnt** (main font): 186 characters, made for 512 x 512, line height 34. ß is listed twice in the text fonts'
  character list (after '\\' and after \x9f); the map keeps the second, and the first glyph record is the debug heap's
  fill (0xcdcdcdcd as floats), never written and never drawn. The space's v / uWidth / baseline are the same fill
  (unused: a space makes no quad).
- **What the layout reads of the texture**: only m_textureWidth / m_textureHeight, in BuildFontText (a glyph's
  width and the line height as texture fractions); u, v are stored as fractions. MeasureText, WrapText,
  MeasureTextHeight, FFontText::Append, UpdateGeometry's bound, the HUD's text cache and every m_lineHeight reader
  (MessageBox, Pedia) never see the texture. So a texture k times the size with every glyph at k times its place
  needs no other .fnt: LoadSharperFontTexture (PIRATES_MODERN) loads `pirates64_assets\fonts\<fnt name>_hd.dds`
  (TRUE_COLOR_32, mipmaps YES, so Gamebryo keeps the file's mip chain: NiDevImageConverter::ConvertPixelData
  generates levels only for a one-level source) and the font keeps the .fnt's 512 x 512 as its texture size.
  Checked at run time (cdb, both runs): g_pDefaultFont->m_textureWidth / Height 512 x 512, m_lineHeight 34.
- **The fonts the game loads**: NewFontWithButtons_150 (WinMain), capt kidd 30pt / 48pt and piratesHand (PauseMenu
  g_fonts, TradeScreen, HallOfFame), signupfont_48pt (NewGame, HallOfFame credits). newfont18_gold and
  piratesxmenufontgold3 are in the packs and never loaded.
- **Headless above the desktop**: build/run64_font (shoot.ps1 / all.ps1, srand forced to 4242 by cdb so the career
  is the same in both runs: St. Kitts, the same governor text). Shots before (texture file renamed away) and after at
  1024 x 768, 1527 x 1046, 2560 x 1440 and 3840 x 2160 (see below); compare.py registers each differing text region
  of the after shot against the before shot by phase correlation: static screens within 0.11 px (<= 1440p) and
  0.53 px (2160p), same line breaks. 3840 x 2160 can be shot headless (the hidden window is larger than the desktop).
  The menus script's key timing is flaky on a first run at 2160p (the Enter for Options can be missed; rerun).
- **The Captain Kidd demo TTF** (artifacts/fonts/captain_kidd, the user's): A-Z, and a-z as small capitals.
  B-Z match the Capt Kidd 48pt capitals outline for outline (tools/assets/font_ttf_compare.py, IoU 0.73-0.86 with
  the atlas's shadow in its alpha); A (a different swash), R (straight leg) and Q (shorter tail) differ. The Capt
  Kidd atlas's lowercase and the main font's look like one design.

## 2026-11-14: Texture Filtering (anisotropic world textures), 0.2.0

- **The original's Trilinear Filtering switch never took effect.** LoadConfigFile calls SetTrilinearFiltering (d05f0,
  which writes FILTER_TRILERP's mip filter through the engine's static at 1bf9e0), and only afterwards does InitEngine
  make the renderer, whose InitializeDeviceCaps (1c0930) fills the whole filter table again (`_DAT_00728d28 = 2`:
  TRILERP's mip filter LINEAR). Our WinMain has the same order, so TrilinearFiltering = 0 was dead in both exes. The
  vanilla path keeps it as it is.
- **Modern build** (PIRATES_MODERN; engine_changes.md 18): `[Modern] TextureFiltering` = 0 bilinear, 1 trilinear, 2 / 4
  / 8 / 16 anisotropic (render/Renderer.h eTextureFiltering; anything else reads as 16; missing = 16 whatever
  TrilinearFiltering says; TrilinearFiltering is still written, 0 for bilinear only). Applied after CreateRenderer and
  at once from Options > Video Settings "Texture Filtering" (a list in a message box like Display Mode, levels above
  the device's MaxAnisotropy left out), which replaces the check box. Bilinear = FILTER_TRILERP with a POINT mip
  filter (our choice; the original's dead code would have set NONE). Anisotropy: DrawScene brackets the sky .. trails
  with Begin / EndWorldTextureFiltering; the engine upgrades LINEAR minification of mipmapped 2D source textures.
- **What is upgraded** (one run's sampler log, temporary engine diagnostic since removed): terrain (grassbeach, forest,
  rock, rockforest, beachrocky: stages 0-3 of the terrain shaders), the sea (ocean1/2/3, ocean deep, tm_water,
  caustics, water_spaarkle, foam, reef), ships (hull, sails, emblems, masts, shrouds), towns (town base, nav_*),
  canopy, palms, flags, sky dome, clouds, storm. Not: the town card's painted backdrop, sparkle / splash
  particles (no mipmaps); no render target or cube map reached ApplyTexture in the
  world scope.
- **Headless A/B on one frozen frame** (build/run64_aniso: cdb flips g_textureFiltering 16 <-> 1 after each shot; a
  z* shot sets g_inputLogTimeScale 0 and GF_Paused; a16 == c16 to the pixel where nothing animates on unscaled
  time): town card (sea and flag change, the painted town and all text identical), sailing (far sea, ships), duel deck
  (planks, rug), land battle (far grass), tavern (floor). Static screens (main menu, duel stage / time lists, sneak
  difficulty, options) identical. HUD over the world: glyph cores identical (tavern text 29 of 4216 core pixels by 1,
  edges blend with the changed background); the keypad's differences follow the world seen through it. Scene fade
  card -> tavern with the clock frozen: the capture equals the live card outside the menu highlight, at 16x and 1.
  Fonts: main menu, card text identical between TextureFiltering 0 and 16 (sharp atlases on FILTER_TRILERP_ALWAYS).
- **Water**: at 16x the far sea keeps its small whitecaps where trilinear blurs them. Shimmer measure (8 frames 100 ms
  apart, far sea): high-frequency detail +50 % and its frame-to-frame change +47 %, the same ratio, i.e. the detail
  moves with the waves; no extra flicker measured. The user's eye decides.
- Frame time at sea, 2560 x 1440, headless: UpdateInputLogTime calls in 10 s 18 824 (16x) vs 18 709 (trilinear).
- Seen on the way, not ours: /mode=shipbattle under /headlesstest draws no frame the harness can shoot and corrupts the
  heap at shutdown (ReleaseSceneModels, also with the pre-change build); the Win32 modern link fails on
  `/HIGHENTROPYVA:NO` (pirates.vcxproj AdditionalOptions, x64-only switch).

## 2026-11-15: population and garrison overflow, save extension, ChallengePack.exe

- CityStats::populationLevel is a byte (200 people a level): the immigrant ship (+10, Missions and MonthlyUpdate's
  shipless delivery) and the medicine man (+4) wrap it at 256 to almost none. garrisonLevel is a signed char: troops
  (+10) and payroll (+5) past 127 wrap negative, and the monthly drift (CityEconomy) clamps that to 0. Fixes:
  FIX_PopulationOverflow (modern field unsigned short, to 65535) and FIX_GarrisonOverflow (stops at 127), through
  AddCityPopulation / AddCityGarrison (game/GameGlobals.h). Readers that grow with population and break past 255:
  the fort's distance (MapCells, the fort stood in the sea) and the tavern's recruits (CityEconomy), both clamped to
  255 in the modern build; the price curve, populationRatio and prosperity already clamp.
- CityStats::unused0F is not free: g_defaultCityStats holds 0, 1, 2 there. So no high byte there.
- Saves stay loadable by the original: the modern build writes the city table in the original's 32-byte layout
  (population saturated at 255) and an extension after the original's data ("P64X", chunks of tag / size / bytes to a
  zero tag; chunk 1 = the population levels). The original never reads past its data, and saving creates the file
  anew (FileStream::Open, CREATE_ALWAYS), so a save it rewrites has no stale extension. Saves read through the
  buffered stream, which returns short at the end of the file. A chunk's population is taken only where the byte
  agrees with it.
- **Our retail05 exe is the Challenge Pack's clean exe.** ChallengePack.exe (repo root, .NET) embeds
  `Pirates!.exe.gz`, 3,334,144 bytes, sha256 `ff63d5dc...`: byte-identical to Pirates!.exe at the repo root. That
  answers the section-table question above (page-rounded sizes, empty `.modCode` / `.modData`): it is Adam Milazzo's
  ExePatch output, the "clean, unencrypted executable" his pack patches. The pack's mods are file-offset byte patches
  of that image (MainForm.cs, `Chunk(address, bytes)`), decompiled with ilspycmd into build/challengepack/.

## 2026-11-15 (later): the Challenge Pack's mods rebuilt as settings ([Challenge], game/Challenge.h)

- Decoded from ChallengePack.exe's byte patches (build/challengepack/: decompiled source, analysis/all_mods.txt,
  minor_relations_spec.md, cannonball_spec.md). The code caves sit in 0x4ab6c4.. of the 2005 image: the orphaned body
  of a disc check (FUN_004ab6c0 is a no-CD stub); not in the GOG build or our tree.
- Rebuilt from intent, not transliterated: Aging (AgingRate presets; below 100 from the clock, not whole years),
  TenaciousTopPirates (no BT_Strike tactic and no strike when closed on; pirates never give up when boarded, so the
  duel is the way), CrewHappiness (pay per man per month at sea against (difficulty + 4), patience 66 months + 6 per
  instrument, 4 honeymoon months; keeps the original's cook; balance near Adam's), Indian / Jesuit / pirate-haven
  relations and DisguisesOnFoot (Adam's thresholds and texts; his merchant drawScene bug and first-match grudge
  helper not reproduced), ShotSpeed (1/3/5/10: one step function, distance-based jitter and arc, swept segment test
  against the hull box, no penetration bonus, AI lead scales by itself), IronMan (per career, extension chunk 2,
  rolling "ironman" save on arrival and quit, close at a sailing save point = save and quit).
- Bugfixes split out as gameplay fixes: DivideLootMorale (morale set when the division is agreed, once), RutterDetail
  (the Pedia's Dutch rutter shows "some" hidden settlements, the Spanish "many"; vanilla's both show all).
- Pirate favour is earned: +1 at the nearest haven per non-pirate warship (maneuverability > 2) sunk or taken
  (CityQueries), so the haven captain's raid threshold of 8 is reachable.
- Open (user): Iron-man holes (quit in a battle or town reloads the last arrival save; retirement can be undone by
  reloading; one slot shared by all Iron-man careers; a close during a sailing message box quits without saving);
  Minor Relations design gaps (pirate favour never recovers; the haven tavern is untouched; refusals do not use the
  leader's cooldown). None of it has been run in the game.

## 2026-11-15 (night): the cheat console (cheats/Console, cheats/CheatCommands; [Cheats] Enabled)

- One command layer (cheats/CheatCommands.cpp's table: name, argument help, handler); the console and the headless
  harness's `cmd <line>` action (platform/HeadlessScript) are its two front ends. Names come from the game's own
  text (g_textFormatter's @NATIONALITY, @ITEM, @PROP1 / @PROP2, @SPEC, @SPECIALSKILL, @DIFFICULTY, @SHIPTYPE,
  @NATIONALITY @RANK; g_cityNames, g_topPirateNames, g_evilNames), matched case- and punctuation-blind on a unique
  start of the name, then of any later word. g_strBuffer is kept across a command (the screens' text is in it).
- The console is modal: GetRawInput runs it after its pump (so every screen pauses the same way), its frames are
  FrameRender's overlay frames over the HUD the screen had in hand (the main menu draws, then reads input) or else
  ClearHudNodes' held last frame; the scaled clock stands (UpdateInputLogTime(true)). Keys are taken in
  FilterInputMessage; the key is VK_OEM_3 or scan code 0x29, whatever the layout.
- Where the commands may run: the career's sailing loop is on (g_bIronManSailing, set for every career) for the
  world commands; "at sea" (teleport, spawn, storm) is a read of the "Sail" input type (only the sailing loop's own
  read uses it; the start-of-career town menu runs inside the loop, so the loop flag alone let teleport run there);
  a sea battle is g_bBattleActive with g_battleEndCode BEC_Running; a duel is CheatDuelScope in Duel.
- Flag sites (PIRATES_MODERN, rand() consumption unchanged): invulnerable at ShipBattleCore's hit gate (side != 0),
  BattleCannon's reef, FleetAndLandmarks' reef, MoveShip's storm, MapShots' fort shots; noreload after FireCannon sets
  reloadTimeLeft; speed on the flagship's target speed in MoveShip (the fleet follows it); immortal on
  LandBattleCombat's kill test for the defenders' side (units can still rout); dance auto at the judging (pressed =
  step), perfect on the flourish window; duel win on the opponent's driven-off test.
- Left out: wind (direction is eased each frame towards the difficulty's wander, strength is derived from storm 0:
  needs a per-frame override), relatives complete / reset, lostcity complete, toppirate revive (each is a chain of
  scenes, log entries and map pieces in the game; partial writes would desync it).
- Headless (build/run64/cheats_career.txt, new career): every command ran without a crash; the world commands, the
  name matching, the town-menu refusal of teleport / spawn and the console's drawing (screenshot) were checked. The
  script never left the start town's menu, so teleport, spawn and storm at sea ran only in an earlier run whose
  at-sea test was still the loop flag (no crash). Sea battle, duel, dance and land-battle cheats were not run.

## 2026-11-19: the dance (a transcription bug, the music clock, three gameplay fixes); the pad's triggers and presses

- **Transcription bug, fixed:** in `Dance` the bar's beat-1 / beat-2 bookkeeping (flourish taken up, the heart, the
  streak, the player's key cleared) ran every frame of the beat; the original runs it only on the frame the beat
  advances (gog 15860: `musicMs < nextBeatMs` jumps to 0x173ce past it). So a flourish gave a heart per frame (about
  50 at the dance's 100 fps) and the key was cleared every frame of beat 2, which in 3/4 is the last beat: no press
  ahead of the downbeat survived. The gate scored the function the same before and after (0.373, 3597/3803): it
  compares instructions, callees and constants, not which block a jump skips. Three reviews of the rest of `Dance`,
  `PlayDanceCamera`, `LoadDanceCues`, the beat clock and the pad map against the asm found nothing else.
- Data: every step animation is 2.000 s (3/4) or 2.700 s (4/4) (Player_Character*.kf text keys), so `timeMs` is the
  bar on that length. The 12 tracks' cue spacing is 356 to 536 ms. Flourish windows in music ms: after the downbeat
  146-161 (Apprentice, 3/4) down to 63-90 (Swashbuckler); before it 73-80 down to 11-15. The music position is
  read by the audio thread every ~31 ms and is the mixed position: 6.6 mixes ~95 ms ahead, ours 6 x 11.6 ms (12 in 1.2.3 only, reverted: it did not fix the crackles).
- Modern: the dance reads `GetReportedPositionNowMs` (audio/AudioSystem.h), the last position plus the time since
  it was read, held after 50 ms. Gameplay fixes: `FIX_DanceHeardBeat` (judge at `AIL_digital_latency` +
  `[Modern] DanceAudioOffset` later), `FIX_DanceLateFlourish` (the late window wants `nextStep`, not the ending
  step: only a repeated step could flourish there), `FIX_DanceSymmetricFlourish` (the late window as wide as the
  early one).
- **Original bug, fixed under PIRATES_BUGFIX:** with `AudioSystem = 0` the dance loads no cues (LoadDanceCues
  returns at the script bound: no 2D scripts without sound), `beatMs == nextBeatMs == -1`, and the per-dancer
  `timeMs` divides by zero (Dance.cpp, the `nextBeatMs - beatMs` divisor). Found by a headless smoke run (the render
  oracle's config turns audio off); **the original crashes the same way**: `capture.py original dance --frames 2000`
  (AudioSystem 0) ends 237 frames in with c0000094 at 41748e, inside the per-dancer timing block. With nothing to
  match, the fix (user, 2026-11-19: "either fix it like the original if you can, or if not, fallback to the
  steady-beat fix") gives a dance with no cues steady cues on the game's clock (`CueList::MakeSteady`: 180 x 500 ms
  in 3/4, 210 x 430 ms in 4/4, about the shipped tracks' median beat and length) and skips the 3 s wait for music.
  Headless with sound off: the dance runs and returns to "Another dance?"; with sound on, unchanged.
- Pad (modern): the triggers hold until below 15/255 after passing 30 (a half-pulled trigger was a press per
  flicker: a second turn in the dance, which spoiled the flourish). `GetGamepadKey` gives out each press of a poll
  once before polling again (input/Input.cpp `TakeGamepadKey`): the original's re-poll on the second read moved
  `g_gamepadPrevTimeMs` past the poll's other presses, so of two buttons pressed together one was lost.
- The dance's turn labels on the Controls page are right: the .kfm names event 3 `rotate_to_the_left` (RT, numpad 3 /
  7) and 4 `rotate_to_the_right` (LT, numpad 1 / 9); Firaxis's gamepad.ini says "Turn Left / Rotate Right" for LT.

## 2026-12-07: the dance freeze after hours of play (Miles 9.3 stream ends), the daughter's head snap (old .kf blends)

- **Freeze (user: only after hours of play).** Miles 9.3 never calls a streamed file's end callback: it is armed
  (`docallback`) only when an empty read past the end lands in `load_buffer_into_Miles`, and `doread` with nothing
  left starts no read (milesss-v9.3b `mssstrm.cpp`). Only preloaded (small) streams get it, through the sample's EOS
  broker. 6.6 called it for both. A non-looping streamed sound that played out was never Stop(true)-ed, never
  destroyed, and kept one of the 10 stream slots (`MAX_DRIVER_STREAMS`): each dance leaked two (the tuning sting 72
  and the outro 80, PrepareMusic / PlayStreamed2D); every cutscene sting left to play out leaked one. With the slots
  gone the dance's music cannot open, `m_startPosition` keeps the last sting's end position (shared by every
  reportStart sound), the 3 s wait passes on it, a few beats fire, then no beat ever comes. Reproduced headless with
  the slots capped at 3. Fixed (PIRATES_MODERN, AudioDriver::Update on the audio thread): a busy stream whose
  `AIL_stream_status` is `SMP_DONE` is reported once (per-slot `endReported`, reset on open / play / restart); 9.3
  gives SMP_STOPPED while paused (`playcontrol & 8`) or before the start (0), and an endlessly looping stream never
  reaches DONE. The callback is not registered in the modern build, so a preloaded stream is not reported twice.
  Verified (build/run64_verify): four dances in one process end at 0/10 slots (before 2 -> 4 -> 6 -> 8), one end per
  sting / track, none during the pad's pause menu; the second dance with 3 slots plays through. Side effect: music
  that ends on its own now ends (MusicPlayer moves on), as in the original.
- **Head snap.** 1.2.2 loads a pre-10.1.0.104 .kf channel with one key, or all-equal LIN / STEP keys, as a pose with
  no keys (NiTransformController::LinkObject -> NiTransformInterpolator::Collapse). Our port of 1.1.2's
  NiKeyframeController::Blend (image 0x1802d0) blended only channels with keys, so a collapsed channel came in at full
  weight: the beautiful daughters' head-nod hint (`daug_*_Bip01 Head_head_nod.kf`, Dance.cpp's BlendAnimation on
  difficulties below 3; ~63 degrees from the step pose) snapped in and out each bar. Fixed in port.patch: a channel
  with a pose (`GetChannelPosed`) blends too. Never-keyed channels hold no pose (over all 9,859 .nif / .kf: 513,271
  converted transform controllers, none never-keyed-but-posed, no shared NiTransformData), so the test is exactly
  1.1.2's key test. Measured: the head's per-frame turn at the nod's start went from median 46.5 to 1.7 degrees. Also
  smooths the plain daughters' anticipate cue and the duel transitions' collapsed pelvis / finger channels. Left: on
  the dance's last beat DANCE_PAST_LAST_CUE drops the nod at weight ~98 (a jump with or without the fix; the original
  not compared there).
- The rest of the old-format conversion was audited against 1.1.2 (build/tmp_conv): cycle type / frequency / phase
  unchanged in every sequence (closes the "not measured" item above, ~2620); float / colour blends ignore keys in both;
  accumulation is never reached by the game's Blend. Latent, not triggered by shipped data:
  NiOldAnimationConverter::ConvertRollController's `while (pkCtlr)` never advances.

## 2026-12-07 (later): the frame-rate uncap, variable frame time (modern build; the 1.0 feature)

User, the same day: "Uncap FPS will be our 1.0"; interpolation over the old ~32 Hz logic rejected ("I don't like 31ms
of extra input latency"); "vsync should be a toggle"; "fix up the clock resolution / overflow / float imprecision";
no seed compatibility wanted ("we can call random more or less or call different randoms"), small gameplay changes
fine, massive ones not; "I'm fine with per-site ifdef". Decided: ships, dolphins and the duel AI keep their
per-second behaviour at the old ~32 fps; no separate particle RNG; vanilla's own frame-rate dependencies are fixed.

Design: the game draws in immediate mode (a SceneModel not drawn in a frame is detached) and its logic and drawing
are one pass, so the scenes take a variable frame time with one update a frame, not a fixed faster tick. Each scene
names its nominal tick (the frame its loop waited for: 30, 31 or 31.25 ms, 10 ms for the dance) and converts its
per-frame logic by kind, under per-site `#ifdef PIRATES_MODERN` with the original in `#else`:

- per-tick steps scaled by `FrameTicks(nominalMs)` (core/FrameTime.h), the fraction carried in a double;
- per-tick odds through `ChanceOverFrame` (1 - (1 - p)^ticks);
- per-tick eases through `EaseOverFrame`; StepTurnRate's accelerating turns through `StepTurnRateFrame`
  (render/CameraOrbit.h);
- discrete per-tick processes (countdowns, every-Nth-tick tests, staggers) run once for each whole tick the frame
  crossed;
- the busy-waits and the `Sleep(5)` / `Sleep(10)` after RenderFrame removed; frames are paced at the present.

Phase 0 (15fd527, 3c96974):

- The clock: `GetElapsedTimeMs` on QPC from the start of the process (was timeGetTime, whose resolution is the
  system timer's unless something raises it);
  `UpdateInputLogTime` keeps the scaled clock in a double without `X87Single` (the original rounded it to 24 bits and
  restored it from the save, so it grew over the whole career and lost precision after hours of play), the frame
  clamped to 0.2 s; a loaded save no longer rewinds it (every clock stamp is transient).
- render/FramePacing: `[Modern] VSync` (default 1) and `FrameRateLimit` (0 = unlimited; 30 .. 240 offered, 10 .. 1000
  accepted), in Video Settings too. The limiter waits on a high-resolution waitable timer to within 1 ms, then spins;
  a frame more than a period late restarts the schedule. Engine change 19 (docs/engine_changes.md): Gamebryo forced
  every windowed device to D3DPRESENT_INTERVAL_IMMEDIATE, so a window never had vsync; and the presentation interval
  can now be changed at run time (`SetPresentationInterval`, a Recreate).

The seven scenes were converted in parallel worktrees and merged in this order: dance (2d2475e, 2862c28), sneak
(ada4eed), towns/cutscenes/map (cdc460a), land battle (448fcd5), sailing (0e33090), sea battle (a4ebcc8, bc3c103),
duel (ff71962); then the sail trim on ticks (82aaedd). Each scene's notes follow. Each was measured headless at
FrameRateLimit 30, 60, 144 and 0; the per-second rates held at every one.

Left as they are: the scenes' carry helpers differ in kind (sea battle `StepWithCarry` in place, sneak
`SneakStepsOverFrame` returning the steps, land `RoundFrameShare` rounding at random), so they are not merged into
core/FrameTime.h. The world map's `g_shipWakeAges` counts drawn frames but only as liveness (0 every frame a ship is
drawn), not as a clock.


## 2026-12-07: the dance on the frame's time (uncap)

- Branch worktree-agent-a82f6a6f581dd1338: 2d2475e, 2862c28. Scope src/dance/Dance.cpp, DanceSupport.cpp.
- Already on the clock (unchanged): the beats (music position), the dancers' timeMs, the spectators' disapproval,
  their idle, the intro / outro camera (DanceSupport's PlayDanceCamera), lagMs (the frame's time past the last cue).
- **Nominal tick 10 ms** (`DANCE_NOMINAL_TICK_MS`): the loop's busy-wait capped it at 100 frames a second, and our
  build's borderless window had no vertical sync (port's IMMEDIATE, engine change 19), so 100 is how it ran for players
  of ours and of the original on a fast machine. On it, with the fraction kept in doubles: the camera's x / y follow
  and heading turn (StepTurnRateFrame; the heading's left turn is the original's wrapped int difference, the move
  whole units with the fraction carried), the zoom (5 in a tick, 10 out: 500 / 1000 a second).
- **The keypad's blink** turned over every frame (and so flickered at the frame rate): now every frame up to 100 a
  second and no faster (a turn when a nominal tick has gone by, the remainder kept but below one tick). A plain count of
  nominal ticks aliased it below 100 frames a second (9.9 changes a second at 30 instead of every cued frame).
- **The daughter's reaction** (head_happy / head_sad .kf, start 0.0 / end 1.3 s in every variant) was advanced 25 ms a
  frame: real time at 40 frames a second, 2.5 times too fast at 100 (0.52 s), 1.5 times at 60 (0.87 s). Now in real
  time: 1.3 s at any rate (`REACTION_MS_PER_FRAME_MS`). Gameplay: a delighted daughter forgives a missed step on
  difficulty 1 and up while her reaction plays (Dance.cpp's `reaction == DAUGHTER_ANIM_DELIGHTED && g_difficulty != 0`),
  so that window is 1.3 s, from 0.52 s at our 100 frames a second. It comes only when the flourish streak passes its
  goal, which rises by one each time. Chosen as the animation's authored speed (the 25 ms step reads as a 40 fps
  estimate); the 10 ms nominal instead would keep 0.52 s: one constant.
- The spectators' disapproval clock kept the int of each frame's ms: now with the fraction (4 % slow at 240 frames a
  second before).
- No 10 ms busy-wait and no Sleep(5) in the dance camera (Sleep could take the system timer's 15.6 ms): frames are paced
  by VSync and FrameRateLimit. The 3 s wait for the music is unchanged. heartPulseCounter (written, never read) left.
- Measured headless (/mode=dance, trainer, no steps; temporary per-frame log, removed): FrameRateLimit 30 / 60 / 144 /
  0 with VSync 0 gave 30.0 / 58.9 / 143.6 / 443 frames a second; reaction 1.24-1.30 s at every rate; zoom 492-501 a
  second at 30-144 (523-535 unlimited, the int's rounding at 1.8 ms frames); the camera's peak speed within its cap
  (1500 a second at zoom 4000) plus int rounding. Beats per minute differ by the run's random track only.

## 2026-12-07: frame time, the sneak (modern build)

Branch worktree-agent-abf4e8019eedf1654, commit d5db4ad (on main 3c96974). src/sneak/* only; render/SneakLighting.cpp
steps nothing per frame (static lights, fog times set once) and the sneak's sounds were already on the clock
(audio/AudioControl.cpp, PIRATES_BUGFIX).

- **Nominal update**: SNEAK_TICK_MS = 31 (sneak/SneakState.h). The original waits until *more than* 30 ms have
  passed, sleeping 2 ms at a time. The frame's share is FrameTicks(SNEAK_TICK_MS). The update reads the last frame's
  time, because RenderFrame runs after it. SneakAroundTown's wait is gone under PIRATES_MODERN.
- **The clock**: g_sneakFrame = the number of updates by the clock (a double from s_sneakFirstFrame, plus FrameTicks
  each frame). The hints, the guards' street stamps (`> g_sneakFrame - 10` for a knocked-out guard coming to), the
  partner search's start index and the frame-100 gate for moving far guards all read it unchanged. It stands still
  while paused; the original counted on through the pause.
- **Steps with the fraction carried**: SneakStepsOverFrame (sneak/SneakState.h; floor, carry in [0, 1)). It is used
  for:
  - the animation times: townspeople +50, player +20/25/40/60, guards +speed*4;
  - g_sneakIdleTime (+30, +10);
  - the townspeople's walk;
  - the exit marker's fade (+-4);
  - the stalk swing (+50, in the draw);
  - the camera's point (rate*2) and distance.

  Steps along a heading (the player's stride 16/32/21, the guards' speed) use SneakStepOverFrame: SafeGetAxisAligned at
  16384, scaled, with an x and a y carry per actor. Otherwise a few units per frame would round to an axis. The carry
  is dropped on the blocked axis when the player slides along a wall. The carries live in static arrays, because the
  SneakActor / SneakTownsperson size checks pin the structs.
- **Counters by whole updates** (CountDownOverFrame, clamped at 0): player/guard waitTime, guard alertTime,
  g_sneakSpottedTime, the alert's decay (g_sneakAlert--), g_sneakCaughtTime (+= whole updates).
- **Turn rates**:
  - The player's acceleration and decay scale with the frame. The top rate is the original's effective one, 11 x 0.5
    deg = 5.5 deg an update (`rate < max` then `+= accel` overshoots 5). The decay stops at 0.
  - Guards and the camera use StepTurnRateFrame. A guard's turn is from the wrapped int difference and is clamped so
    it does not pass the heading it wants.
  - The angle units are fine enough that angle fractions are not carried.
- **Odds**: the townspeople's chat start (`rand() % 10 == 0` an update) goes through ChanceOverFrame(0.1). The rolls at
  the end of an animation, at a cell's middle or on a choice of direction are per event and stay.
- **Schedules**:
  - The exit search ran every 16 updates. It now runs when g_sneakFrame passes a multiple of 16 since the last update.
  - Moving a far guard nearer, retried every update in the original, is tried only on frames that complete an update.
  - The torch flicker keeps `!(g_sneakFrame & 3)` (the same share of the time), but not while paused. There the frame
    count stands still, and the steps would random-walk at the frame rate, since the update that clears g_sneakCrowd
    does not run.
- **Sampled tests left as they are**:
  - Sight down the street, the arrest and the knock-out (500 radius) test cells and ranges against steps of at most
    ~200 units a frame (the 0.2 s clamp), so a finer step cannot skip them.
  - A step blocked by a wall now stops within a unit of the cell edge rather than up to a stride (16-32) short.
- **Untouched (cosmetic)**: drawMode's per-frame ramp, and g_sneakCameraHeadingRate (worked out, never applied).

Measured headless (build/run64_sneak in the worktree: run.ps1, walk.txt, ana.py; srand forced to 4242, a breakpoint on
DrawSneakTown sampling the state; VSync 0):

| limit | fps | updates/s | guard u/s | player walk u/s | player top turn deg/s |
|---|---|---|---|---|---|
| 30 | 29.8 | 32.2 | 228 | 516 | 174 |
| 60 | 59.6 | 32.3 | 228 | 517 | 165 |
| 144 | 143 | 32.2 | 228 | 517 | 162 |
| 0 | 182 (capped by the breakpoint) | 32.2 | 228 | 518 | 164 |

Expected values: walking 16 x 32.26 = 516. The top turn is 5.5 deg x 32.26 = 177; the measured maximum depends on how
long the stick was held. A guard steps 7-9 units a frame at 30 fps and 1-2 at 144, every frame.

Player-visible changes (for the changelog):
- The town sneak runs at the frame rate; the player, guards, townspeople, camera and exit marker move smoothly above
  30 fps at the original's speeds.
- Input latency: the sneak no longer waits out a 30 ms frame of its own.
- Paused: the hint timer and the torch flicker hold still (the original kept counting them through the pause).

## 2026-12-07: the uncap, towns, cutscenes and the map screen (branch worktree-agent-a7abee45aeded91af, 75cde4b)

- **Town scene, walking mode** (`DrawTownScene`'s cue path, `scene/TownInterior.cpp`): steps on `FrameTicks(TOWN_FRAME_MS)` (30 ms, the tick it was made for). The camera's four values ease through `StepTurnRateFrame` (acceleration 1, max 3 / 3 / 3 / 5 a tick) in doubles, rounded back into the int cues, stopping at the target instead of overshooting in a long frame; a cue value changed from outside (heading wrap, reset) is taken up as it is. The walk's stride (2 units a tick) and the animation time (30 ms a tick) carry their fractions per slot; the idle fidget is `ChanceOverFrame(1/30, ticks)`, the same odds a second as at 33 fps; a fidget started on a frame that adds less than 1 ms starts at 1 ms, so it is not lost.
- **That path is close to dead in play.** In our source, `g_bTownSceneAnimating` is written only by `PlayTownSceneAnimation` (set to 1, never cleared), and every tavern and governor entrance calls it before its first draw. With a diagnostic in the walking path, a quickstart into the tavern never ran it. The conversion is kept because it is cheap and correct, but it was not exercised at runtime. Whether the original ever clears the flag has not been checked against the binary.
- **The animated town scenes** (`DrawTownSceneCharacters`, every tavern / governor / daughter scene in practice) were already clock-driven (`GetElapsedTimeMs() - cue.startMs`). Only the 30 ms busy-wait at its end went (in both paths).
- **Cutscenes and screens paced by Sleep after RenderFrame**: the sleeps are gone under `PIRATES_MODERN` (the limiter / vsync pace at the present). These are MaroonAndPrison (×4, the ship's drift was already `g_elapsedScaledInputLogTimeSecs`-based), WeddingAndLostCity (×2), IntroScene (×2), RetirementScreen, VillainQuests' summary, MessageBox (`Sleep(10)`, timeouts already on `GetElapsedTimeMs`) and ControlsPage (`Sleep(10)`). Left alone, being not frame pacing: the governor's 500 ms route-map pause, the treasure map's 50 ms input poll, the inactive main menu's poll, and the ship-name key poll in NewGame.
- **Map screen**: the screen edges scrolled a step a frame (vanilla, and still ours), so at 144 fps they ran about 5× the original's speed. They now scroll a step (`s_mapScrollStep / zoom`) every `s_mapKeyScrollMsPerStep` (40 ms) with a carry, as the held keys already did, with a frame counting for at most 100 ms. The on-screen arrow buttons stay one step a press.
- **Measured** (headless, quickstart to the tavern, 1280×720, VSync 0) **[Corrected 2026-12-09: `/mode=quickstart` replaces only the first main-menu choice made (`HeadlessMainMenuAction`, `src/platform/HeadlessScript.cpp`), so it does not skip the menu: the script must first make a menu selection, and menus open with the hidden cursor on the last item, so it needs `key down` before Enter.]**: `DrawTownSceneCharacters` frames per 2 s were 60 / 120 / 288 / ~2080–2440 at FrameRateLimit 30 / 60 / 144 / 0. The limiter is exact, and uncapped runs at about 1150 fps with no stall. Scene timing is unchanged by construction, the scenes reading the clock. The map's edge rate is arithmetic, not measured (25 steps a second at any rate).
- **No changes needed** in src/town (Shipwright, TradeScreen, TownMenu), src/menu (MainMenu), the other src/ui screens, or src/quest outside VillainQuests: their `+=` are layout or event-driven.

Changelog:
- The town scenes, cutscenes, message boxes and the controls page no longer sleep or spin out each frame; they run at the frame-rate limit (or uncapped) with their animations on the clock
- The map screen's edge scrolling goes at the same speed at any frame rate (it was a step a frame, so a fast machine scrolled several times faster)

## 2026-12-07: the land battle on the frame's time (uncap)

- Branch worktree-agent-a64af019b95e36043: 8f1f037. Scope src/land/ (LandBattle.h, LandBattleLoop, LandBattleCombat,
  LandBattleDraw, LandBattleScene, LandBattleSetup).
- Already on the clock (unchanged): the fight's resolve time and the volley's (`g_landCombatResolveTime`,
  GetElapsedTimeMs), the mouse's edge scroll (`g_landTimeStep` ms, wall time, `s_landScrollMs` a cell).
- **Nominal tick 30 ms** (`LAND_TICK_MS`): the loop's wait. `g_landTicks` (double) is `g_landFrame` with its fraction;
  `g_landFrameTicks` is the whole ticks of this frame, the fraction carried (`StepLandFrameTicks`, called once a frame
  by the battle's loop and the troop placement screen's). The wait is gone: frames are paced by VSync / FrameRateLimit.
- Counters kept in whole ticks, now advanced by `g_landFrameTicks`: `g_landBattleOutcome` (every unit's and the
  gate's and the last-standing increments; the 1000 at which the battle ends), `g_landMessageTimer` (clamped at
  LAND_NO_MESSAGE), a fallen figure's `figureFadeOut`, `g_landFrame` (the blinks, `& 4`).
- Odds a tick by ChanceOverFrame: the routed defenders' figures starting to fade (1/10), a standing figure out of place
  setting off (1/6, then a whole tick's step), the reload's random restart (1/16), the selected unit's fidget (1/50), a
  hidden defender's figures fading out / in (1/2, in the draw).
- **March**: the step is the original's a tick, with LAND_TICK_MS in the slope's term where the original had the last
  frame's ms. Figures stop within that step of their place, as before (with a frame's share as the threshold, figures
  a few units out of place would walk instead of fire); a frame moves step * ticks (rounded at random by the fraction,
  `RoundFrameShare`, file-static in LandBattleCombat.cpp), no further than the place.
- **Animation clocks**: frame ms (scaled game time, clamped 0.2 s) in a double, the per-frame `f * 3` terms (they set
  the figures' paces apart) times ticks, then RoundFrameShare. The original used the last frame's wall ms, unclamped.
- **Firing cycle**: `figureReload` now holds the cycle's ms (the original counted ticks and read them as 30 ms each),
  saturating at SHRT_MAX; OrderLandUnit's start offsets (rand1(reload * 10), rand() % 20) are times LAND_TICK_MS.
  `cycle == 0` still clears the fired flag (only 0 after a reset or a 0 offset, as before).
- **Camera**: its speed towards the aim (acceleration 10, max 400 a tick) and the zoom (30 / 300) by StepTurnRateFrame,
  kept in doubles (`s_landCamera*Exact`), the moves' fractions of a world unit carried; a frame goes no further than
  the aim. `g_landCameraSpeed` is the speed rounded up, so the unit hint (speed 0) waits for the camera to stop.
- The flag's wave time is (g_landTicks + i * 3) * 30: smooth at any rate.
- Vanilla frame-rate dependencies gone with it: the troop placement screen had no wait, so its camera glide, the hint
  countdown and the hidden defenders' fade ran per drawn frame; the step's slope term and the animations followed the
  measured frame time; the fades and the hint went on while paused (they stop now).
- **Per second against the original**: the original's frame was 30 ms plus Sleep(2)'s granularity (no
  timeBeginPeriod: 15.6 ms), so about 31.25 ms, the "about 32 fps". With LAND_TICK_MS 30 the tick-counted logic
  (march, odds, outcome count, firing cycle, camera) runs 4 % faster a second than the original at 32 fps (the same as
  it at 33.3). The animations were already on real time. One constant if 31.25 is wanted.
- Measured headless (/mode=landbattle, placement then Up / Home / PageUp orders every 3.5 s, 64 s a run; temporary
  file probe every 5 s, removed; run folder build/run64_land in the worktree, run.ps1 = tools/modern/run64.ps1 with
  its own folder and `-Extra` config lines; the land.txt script needs `down`+`enter` at the main menu, `up`+`enter`
  in placement, and the unarrowed cursor keys, not numpad): FrameRateLimit 30 / 60 / 144 / 0 with VSync 0 gave
  30.0 / 60.0 / 144 / 920-1320 frames a second; g_landFrame 33.2-33.4 ticks a second at all four; leaders' march
  1323-1481 / 1182-1492 / 1305-1398 / 1478-1559 world units per moving second (mixed unit types and random fields:
  scenario noise, no trend with the rate). No crash. Not exercised: the zoom (camera stayed at 20000), a battle's end.
- Changelog: "Land battles run at any frame rate (no more 32 fps cap): marching, firing, the camera and the
  animations keep their speed a second." / "Troop placement's camera no longer glides faster at high refresh rates."
  / "Hidden defenders' fade and the hint timer no longer run while paused."

## 2026-12-07: frame-rate uncap, sailing (branch worktree-agent-a428812f4f1d41ebe, 0ba8c30)

The world map at sea runs on the frame's time in the modern build; the loop's FRAME_MS wait is gone.

**Mechanism** (sailing/SailingLoop.h, all under PIRATES_MODERN). The nominal tick is `SAILING_TICK_MS` = 31 (FRAME_MS,
the loop's wait). BeginSailingFrame at the top of PlayCareer's frame takes `FrameTicks(31)` (0 while GF_Paused), adds it
to a fractional tick clock and counts the whole ticks crossed; EndSailingFrame (before GetInput) adds them to
g_sailingFrameCount (no longer ++ at the frame's end). Accessors: `SailingFrameTicks()` (motion, easing, odds),
`SailingTicksCrossed()` (what the original did once a tick), `SailingTickDue(period, phase)` (its
`(g_sailingFrameCount + phase) % period == 0` tests), `SailingTickClock()` (animation phases, count + fraction).
Outside Begin..End, and under GF_PassingTime, they answer one tick: PassTime, the deserter's and governor's trader's
MoveShip loops, the warm-up, the town's and the sea battle's calls run as before. GetSailTrimTime (also the sea
battle's) is unchanged; DrawMapShip calls it once per crossed tick.

**g_worldRate is a double in the modern build** (GameGlobals): the rate a sailing tick. Eased over the frame
(`EaseOverFrame(1/16)` plus a step of 1 a tick, no overshoot); the ClampedFrameMs 33 ms floor and frame scaling are
gone. Hard rates (landing party / spyglass 100 / 50, port 150, landing 100, PassTime 500) set it as before. The
close-view / shore cap: the original capped at 200 before each frame's easing, so it held at
200 + (rate - 200) / 16 + 1 (225 at rate 599); that value is the cap now, at any frame rate.

**Game clock**: AdvanceWorldTime adds `crossed * (int)(g_worldRate / 100)` game ticks (the original's integer division
per tick: none under the spyglass's 50, as before); the new month is the crossing of a multiple of TICKS_PER_MONTH
inside the loop. Ships' waitTicks step by the same amount per crossed tick, so **the raider's `waitTicks == 1` test
behaves as at 32 fps**: a raid ends only when the steps land on 1, which at steady world rates 200-599 (steps 2-5 from
500 or the in-view cap 300) is never; raiders bombard on. A fix (end the raid when the wait runs out) is a FIX_
candidate, not taken here (gameplay; needs a s_fixOptions entry).

**Per site**:
- Over the frame's ticks: ship position (`g_worldRate * ticks`), heading (rate a tick * min(worldRate, 200/500) /90,
  linear in dt; the original's grew with dt twice), turn-rate ease (`EaseOverFrame(33/25/16 or /4)`), coast turn,
  dolphins (Dolphins.cpp: ms with carry, turn and swim on the tick's world rate), sea life (blends via EaseOverFrame,
  steps * ticks, heading eased in fractions of a degree instead of whole degrees), landing party walk / turn / follow,
  member animation (carry), storms' drift (double carry of the vector), camera zoom (StepTurnRateFrame on a double
  shadow of g_cameraZoom), zoom-level offset, close-view camera heading (StepTurnRateFrame), smoothed heading, wind ease.
- Per crossed tick: ship speed ease, storm sail damage (flagship and AI), map fights (`StepMapFight`, extracted
  __forceinline), sinking +10, war canoe goods (`BringWarCanoeGoods`), sight range ±5, sail trim, shore cooldown, the
  loop's countdowns (top pirate, pending message, attack prompt, bombard, colours), dig progress up and down, time of
  day toward noon, hail frames (their yells on crossing frames only), transient message life.
- SailingTickDue: straggler reset (8), AI rescan (8, by ship), reef checks (8 fleet / 16 AI: reef damage per second
  unchanged), landmark heights (32), town heights (128), wind random walk (16).
- ChanceOverFrame: trader warning shots, pirate hunter / top pirate / villain shots, fort shots, dolphin spawn (150) and
  leap (8000 ms / 32 per tick), sea-life spawns, dolphin leaps (50, 100), gull home (20), jitter (50), swoop (50).
- Map shots (MapShots.cpp, a modern UpdateMapShots): flight from a double progress (drawn where the ball is), effect ms
  from it, hit tests on the frames that cross one of the shot's ticks, i.e. at the original's sample points (a swept
  test would raise the hit rate over the original's point sampling).
- Fades: DrawMapShip's step `frameMs / 10` carries its fraction per ship; the arrival fade starts at a tick's 3. Both
  were 0 under 10 ms frames: arriving ships never faded and never left.
- Pad trigger zoom (input/Input.cpp): a level each SAILING_TICK_MS on the real clock (was a level per drawn frame).
- HUD tooltip delay: 15 * 31 ms of real time (runs while paused, as the frames did).
- Animation phases (ship bob, wreck rocking, geyser, town flags, harbour): SailingTickClock.

**Measured** (build/run64_sailing in the worktree: run.ps1 -Limit N, measure.txt; quick start, teleport 300 100, cdb
prints globals at each `where`; srand forced to 12345 for the seeded pair). Straight 6 s, then hold left 3 s + 3 s:

| limit | drawn fps | sailing ticks/s | game ticks/s | cells/s per speed | turn 3 s, 3 s |
|---|---|---|---|---|---|
| 30 (seeded) | 30.2 | 32.5 | 162.5 | 0.01794 | -211°, -270° |
| unlimited (seeded) | 533 | 32.3 | 161.7 | 0.01785 | -202°, -270° |
| 60 | 60.2 | 32.3 | 161.7 | 0.01783 | - |
| 144 | 144.2 | 32.5 | 162.5 | 0.01789 | - |

162 game ticks/s = 9,720 a minute = 1.62 months (about 49 days) a real minute at every rate. The first turn window
includes the turn's ramp (the turn-rate ease differs slightly from the original's integer steps).
Not measured: shots / events a minute (a spawned pirate hunter fired none in 30 s; the FireMapShot breakpoint may not
bind if it is inlined), the landing party, map fights.

**Not done / out of scope**:
- render/FrameRender.cpp: wake ages count drawn frames (`g_shipWakeAges[i]++`), so an unrefreshed wake is deleted
  after s_wakeMaxAge drawn frames, sooner at high rates; only matters for wakes not refreshed (left as is).
- DrawMapShip's broadside smoke picks `rand() % 1000` a drawn frame (flickers faster at high rates; visual).
- The debug route counters (/8 a frame) and the MapShips model cache (in ticks) are unchanged.
- g_sailingRenderFrame is still counted but nothing reads it now.
- town/TownMenu.cpp compares g_sailingFrameCount with tick thresholds: unchanged meaning (still sailing ticks).
- The matching build was not gate-compiled in the worktree (tools/gate/tucheck.py needs the main tree's toolchain);
  the original code is unchanged except two __forceinline extractions in MoveShip.cpp (StepMapFight,
  BringWarCanoeGoods) and the original UpdateMapShots now sitting under #else.

**Changelog (player-visible)**:
- At sea the frame rate is no longer held at about 32: the ships, the sea life, the camera and the shots move every
  drawn frame, at the same speed a second as before.
- Ships arriving in port fade out at any frame rate (above 100 fps they never faded and stayed in the harbour).
- The pad's triggers zoom at the same speed at any frame rate.
- Dolphins turn smoothly onto their heading (they stopped up to 10 degrees short).

## 2026-12-07: frame time, the sea battle (modern build)

Branch worktree-agent-a1c1d13896ae1970a, commits 2cdaed3 and 3b8c6a0 (the hit test, below) on main 3c96974.
src/battle/* only.

- **Nominal tick**: BATTLE_TICK_MS = 31 (battle/BattleShipMotion.h), the original's FRAME_MS wait. g_battleTicks =
  FrameTicks(BATTLE_TICK_MS), taken at the top of DoShipBattleCore's frame (the last frame's time; RenderFrame runs
  after the update). The wait (FRAME_MS, 100 ms with GF_DebugMode) is gone under PIRATES_MODERN; the frame limiter
  paces the frames. GF_DebugMode's 100 ms frame no longer slows the game, it only lowers the frame rate.
- **The frame count**: g_battleFrame stays an int and moves on at the top of the frame by the whole ticks of a double
  carry (StepWithCarry); g_battleWholeTicks is how many. g_framesSinceCannonFire (the escape range) moves on by the
  same at the end of the frame. The frame's ticks are the frame numbers g_battleFrame passed through, so the
  every-N-frames tests count the multiples of N in [frame - whole, frame): the reef checks (every 8 frames for the
  player's ships, 16 for the enemy's; CheckBattleShipsOnReef) and the wind's wander (every 32). Time of day stays
  g_battleFrame / 4. The swell and the camera's bob read g_battleFrame plus the carry (WrapToInt, smooth).
- **Fractional steps, carried** (StepWithCarry / StepDownWithCarry, battle/BattleShipMotion.h; carries in
  g_battleShipCarry by battle ship index, g_debrisCarry by debris slot, statics for the rest; BattleShip's layout is
  untouched):
  - MoveBattleShip: turnRate eases (EaseOverFrame 1/16, or 1/40 with the sails shot away), heading += rate/2 (+rate/3
    copper; +rate going astern) per tick, speed eases at 1/(16 * handling) plus the creep of a point a tick (never past
    the target), the move speed * 10/8 (3/8 while boarding) per tick; the land test is on the step's end as before.
  - the ball's flight: progress is a double per ball (s_ballClocks; the ball's int is its floor and is taken again when
    the two part: a new shot, a hit); the ball moves a step a tick while the progress is above 2, so the landing frame
    still flies its part; the arc reads the fractional progress; the sinking ball's drift and the impact's downwind
    drift per tick. The splash sound plays once, in the frame the progress passes 0 (the original's paused-at-0 -> -1
    step is dropped).
  - the debris in the air: rise * t - 5t^2 + 5t (the original's tick sums: rise added, then gravity 10), the rise
    -10 a tick, x/y velocity * 10, the spins, the animation +20 a tick.
  - the cloud (20 a tick), the wind's veer (1/32 a tick, EaseOverFrame), the chase camera (StepTurnRateFrame on the
    int difference, which wraps like the original's), helmShown (a step a tick, not past), the burning wreck's hull
    +10 a tick, the AI's sail spread (a point a tick), the effects' ages (still once per ship in the battle, as the
    original's pool loop), the boarding counter (the first touching frame makes it 1 as before, so a touch still
    latches it; then by ticks), the boarding fade from the fractional count.
  - counted down so 0 comes when the time is up, not up to a tick early: reloadTimeLeft and the player's
    sailChangeLeft (StepDownWithCarry; the carry is cleared where FireCannon and the sail keys set them).
  - wreckTimeMs / sinkTimeMs: the frame's ms with the fraction carried (they were cut to whole ms each frame: at 4 ms
    frames that loses up to a fifth of the time).
- **Per-tick odds** (ChanceOverFrame): the reef's hull point (1 in 20/(size-2)) and a crewman off a burning wreck (1
  in 6).
- **On the whole ticks** (the original's discrete process run as many times as the frame passed nominal ticks): the
  original-speed ball's hit test (for each progress the ball's clock passed into this frame, in the window 0..19: the
  original's roll, 1 in progress/2, then ModelsCollide where the ball is drawn), the broadside's stagger (rand() % left > left/3 breaks, else the next gun), the debris in the water (the sinking rise
  *3/4 cut to whole units until it turns, then +1 a tick: a continuous decay never reaches 0 and the crewmen would not
  float up), the wake's history (shifted by the whole ticks, the samples between filled in along the line, the newest
  following the ship every frame).
- **The hit test is neither swept nor continuous** for the original-speed ball (the plan said to sweep it with
  GetFastBallHullEntry). The original's test is a point sample at the ball's tick positions, a step (10 scene units)
  apart, behind a per-frame roll that always passes from progress 3 down. Swept, or tested every frame with the roll
  taken over the frame's ticks (2cdaed3), the ball is caught crossing a narrow hull that the tick positions step over:
  measured, the enemy hit the simulator's sloop at close range (under 3000 hundreds) 12 times in 12 at 144 fps and
  unlimited, against 10 in 26 at 30 fps. A box sweep would also change the geometry (the fast shot's box with its
  4-unit reach instead of NiCollision against the hull). So 3b8c6a0 tests once a nominal tick, as the original does,
  with the ball where it is drawn in the frame its progress ticks over (within a frame's move of the tick position).
  The fast shot (g_battleShotSpeed > 1) keeps its sweep, from where the ball was at the start of the frame.
- **The HUD label** (DrawBattleButtons): 15 frames of hover became 15 * 31 ms on the real clock (it shows while paused
  too, as before).
- Paused: everything that ran on ticks stands still, as the original's paused frames did, with these differences:
  the broadside's stagger fired on through a pause in the original, and the chase camera kept turning; both stop now.

Measured headless (build/run64_battle in the worktree, /mode=shipbattle, the simulator's sloop against the AI, 640 x
480, VSync 0; script: the helm hard over 4 s alternately, then six broadsides asked for 2.5 s apart, 16 cycles):

| run | fps | ticks/s | turn, deg/s per 1000 (speed+300), median / max | distance/s / speed | shots/min P / E | hits/shots P, E | battle |
|---|---|---|---|---|---|---|---|
| 2cdaed3, active, 30 | 30 | 32.26 | 21.1 / 43.5 | 40.36 | 30.1 / 6.8 | 12/123, 2/28 | 246 s, player slips away |
| 2cdaed3, active, 60 | 60 | 32.26 | 21.1 / 43.6 | 40.36 | 33.4 / 25.6 | 14/82, 7/63 | 147 s, player slips away |
| 2cdaed3, active, 144 | 144 | 32.27 | 23.6 / 46.2 | 40.41 | 32.8 / 20.9 | 5/22, 7/14 | 40 s, boarded |
| 2cdaed3, active, unlimited | 715 | 32.25 | 18.7 / 46.5 | 40.43 | 28.8 / 30.0 | 2/24, 18/25 | 50 s, boarded |
| 2cdaed3, passive, 30 | 30 | 32.27 | - | 40.40 | - / 38.5 | -, 14/51 | 79 s |
| 2cdaed3, passive, unlimited | 771 | 32.25 | - | 40.42 | - / 13.3 | -, 1/8 | 36 s |
| 3b8c6a0, passive, unlimited | 688 | 32.27 | - | 39.91 | - / 22.8 | -, 6/19 | 50 s |
| 3b8c6a0, passive, 144 | 144 | 32.25 | - | 40.41 | - / 14.1 | -, 8/16 | 68 s |

- Nominal: 1000/31 = 32.26 ticks/s; a ship covers speed * 10/8 a tick, 40.32 * speed a second. Both hold at every
  rate (the last log row of each battle, which spans the ending's message box, is left out).
- Turn: the turn per tick is proportional to (speed + 300), so the turning seconds are divided by it. The medians
  match; the max is about 6 % higher at 144 and unlimited, from 11 to 13 turning seconds against 63 at 30 fps. Speed
  changes within the second the turn is averaged over could account for that. Not shown to be a dependency; a
  controlled run (the same helm from the same state) would settle it.
- Shots and hits a minute follow how the battle went (the AI's tactic, the range, the endings), not the frame rate.
  The broadside's reload and stagger are on the ticks. The one dependency the numbers showed: the enemy's hits on the
  sloop at close range (under 3000 hundreds), 12/12 at 144 and unlimited against 10/26 at 30 with 2cdaed3. That is
  fixed in 3b8c6a0 (see the hit test above): 6/10 at 144 and 5/13 unlimited.
- Battle length: in these runs it is set by the ending (slipping away at range against a boarding), which follows
  the course of the fight. The clocks it depends on, the escape range's g_framesSinceCannonFire and the time of day
  from g_battleFrame, run on the ticks.

Out of scope, for the sailing worker:
- GetSailTrimTime (sailing/FleetAndLandmarks.cpp) eases the sail trim by offset/16 a call; the battle calls it each
  frame for each ship, so the sails' trim catches up faster at higher frame rates (visual only). When it takes the
  frame's ticks, the battle's call site (ShipBattleCore.cpp, the ship draw) needs them passed: g_battleTicks.
- input/Input.cpp: the pad's triggers zoom a level a drawn frame (g_sailingRenderFrame); in the battle at 144 fps the
  trigger zoom runs ~4.5x faster.
- DrawShipWake keeps its `frame` parameter (the texture phase, frame % 15, on the whole ticks: a 32 Hz step, visual).

Player-visible changelog items:
- Sea battles run at the frame rate you choose instead of 32 frames a second, with the same speeds, turns, reloads,
  hit chances and battle length as before.
- The wrecked ship's dismasting and sinking animations no longer run slow (each frame's time was cut to whole
  milliseconds: about 1.5 % at 30 fps, up to a fifth at high frame rates).
- The broadside's remaining guns and the chase camera no longer go on while the game is paused.

## 2026-12-07: the duel on frame time (uncap, duel worker)

Branch `worktree-agent-aeaa12ff9b6935250`, commit 0a1e07d (on 3c96974). Scope src/duel/Duel.cpp and DuelIntro.cpp;
DuelSetup.cpp has nothing per frame. Everything under `#ifdef PIRATES_MODERN`, the original in `#else`.

The duel's tick is 31.25 ms (32 Hz): the original waited 31 ms a frame plus Sleep(2) granularity, and its dt
((nowMs - lastMs) * 2 / 5, 2.5 ms units) came out at 12. `ticks = FrameTicks(31.25)`, capped at 20 / 12 (the
original's dt ceiling: below 19 fps the duel slows down rather than step further). Vanilla's dt floor of 5 is gone
(harmless behind its own 31 ms wait, but uncapped it would run the duel fast above 80 fps); so is the wait (frame pacing is render/FramePacing's).

- **Fighters' speed.** The speed formula runs unchanged on dt = 12 (so the per-tick terms of level, age, shirt and
  swords, the clamps and the 11 integer divisions are the original's at 32 Hz exactly), the summed step is then
  scaled by `ticks` with the fraction carried per fighter (`animCarry`). Linear in dt, so no fixed-point rewrite of
  the formula was needed. Withdrawing (backwards) the same. The sword clash's "a quarter crossed this step" test uses
  the scaled step.
- **Contact and animation end.** Checked once a frame on the frame-start time, so the original saw both on the
  first tick past them: on average half a tick's step late (10-30 ms of animation time). At high frame rates that
  lateness disappears, which would shorten every move and move every contact earlier relative to the opponent's
  animation. `animPad = step * (1 - ticks) / 2` is added to both thresholds: 0 at 32 Hz, half a nominal step at
  very high rates, negative below 32 Hz; the mean lateness is the original's at any rate. Drawn times are clamped to
  `animLength - 1` (`drawTime`) since the time can now run a little past the end before it is seen.
- **AI.** The roll `rand1(14 / level) == 0` a tick is a geometric wait with mean (1 - p) / p ticks. A plain hazard
  (ChanceOverFrame(p, ticks)) would make that 1 / -ln(1 - p) at high rates, about half a tick longer (p = 1/2: 1.0
  -> 1.44 ticks). Used instead: chance `t p / (t p + 1 - p)` over a frame of t ticks, which is p at 32 Hz and keeps
  the mean wait in seconds at any rate. No explicit minimum reaction delay: the brief assumed the AI could not react
  sooner than a tick, but the opponent is processed after the player in the same frame, so the original already
  reacted to a new player move in that frame (with chance p). Deterministic paths (difficulty 4, BlockedThrust)
  decide every frame as before; the 1-in-4 "idle" pick there is retried each frame, so on the hardest level the AI's
  mean extra wait drops from 1/3 tick (10 ms) to about one frame.
- **Gameplay counters.** `tick` is the whole part of a fractional `tickTime` (advanced by `ticks`, not while
  paused). Advantage decay (every 16th tick) and the bar's follow (odd ticks) count the ticks the frame spans, so
  they happen as often a second at any rate (and no longer every frame while paused on a 16th tick, a vanilla bug).
  Crew loss (`lastCrewLossTick < tick - 100`), AI start (`tick > 0x47 / level`), practice idle (`tick < 200`),
  blinks (`tick & 8`, `tick & 4`) and the first-tick camera snap work unchanged on the whole ticks.
- **Cosmetic.** Rope swing and overboard (1 in 100 a tick) and cannon bursts (1 in 200, twice) are ChanceOverFrame;
  the rope swing, bursts, crews' animation and the effects' override step on `frameDt` (dt with its fraction carried),
  the overboard fall on its own carry (dt * 3 / 2); the rope swing's sound start is guarded against frames too short
  to move its time. Deck sway is on the fractional `tickTime` (smooth). The fade-in counts 70 ticks.
- **Camera.** Target x and heading through StepTurnRateFrame (x's fraction carried; the heading's difference wrapped
  as the original's int subtraction), the orbit distance's +2 a tick carried, except on frames where the code set it
  (swing 0x78, stairs 0x3c): there it still rests at set + 2, which the stairs' `== 0x3e` test relies on. The
  camera-time eases (/7 a tick, four sites) through EaseOverFrame with a fraction carry (EaseDuelCameraTime).
  The victory spin (g_duelCameraSpinDegrees) is never started by anything; left alone.
- **DuelIntro.** The cutscenes already took their time from the scaled clock; their Sleep(5) is gone in the modern
  build. The victory message box's background (DrawDuelVictoryBackground) added the truncated whole ms of each frame
  (lost up to 1 ms a frame, 13 % at 144 fps); it now carries the fraction.

### Measurements

Headless (/mode=duel, deck 1, noon, the same scripted random player keys every 250-900 ms, seeds 1 and 2), with
temporary logging (not committed): every animation change and contact per fighter, every AI decision. Builds: the
pre-change duel ("old", its 31 ms wait makes it 32 fps whatever the limit) and this one at FrameRateLimit 32, 60,
144 and 0 (603-684 fps), VSync 0. Ten runs of 170 s; the duels lasted 20-87 s (the random player often loses).

- Whole-duel rates are dominated by how each duel goes (after the first random event the runs diverge): old@32
  alone gave 78.7 and 52.7 contacts a minute on the two seeds. Seed 1: old32 78.7, new32 79.8, new60 60.4, new144
  58.8, new0 74.5 contacts/min; player hit share 0.20 / 0.19 / 0.08 / 0.16 / 0.17, opponent's 0.35 / 0.33 / 0.53 /
  0.32 / 0.41. No trend with the frame rate (unlimited is closest to the baseline); not usable beyond "no
  blow-up".
- Animation timing, pooled per configuration (old32 / new32 / new60 / new144 / new0, natural ends into Idle): player
  taunt 849 / 843 / 853 / 856 / 856 ms; player hit-high 535 / 531 / 516 / 514 / 507; player hit 425 / 424 / 417 /
  391 / 383. The hits' downward trend is the crews, not the frame rate: the player's speed gets +1/3 once the
  opponent's crew is down to one man, which the 144 / unlimited runs reached (the logged hit step was 51 at 32 fps,
  68 at 144). Checked hit by hit against the original's rule (a hit lasts ceil(length / step) ticks): observed minus
  original is +30 ms at 32 fps and +14 ms at 144 fps, of which one frame (31 / 7 ms) is the logging's (an end is
  seen at the next frame's top); so within about 7 ms at 144 fps.
- Contact moments (ms into the animation when the contact flag is first seen), player: parry 462 / 417 / 415 / 423 /
  424, duck 368 / 350 / 318 / 373 / 394, taunt 526 / 531 / 516 / 520 / 520: no trend.
- AI reaction (player attack start to the AI's next defensive decision, < 2 s): median 31 ms at 32 fps (one frame),
  44-99 ms in the high-rate runs with n 4-16; too few to separate from noise.

Not verified: the matching (cl 13.10) compile of the two files (tools/gate/tucheck.py does not run from a worktree:
the toolchain under artifacts/ is the main tree's); the `#else` branches are the original lines verbatim, and the one
shared change is `drawTime` (= animTime in vanilla) in five draw calls.

### Changelog (player-visible)

- Duels run at your frame rate: smooth animation and camera above 32 fps, same pace, same opponent.
- Fixed: pausing a duel on the wrong frame drained the advantage bar while paused.
- The duel's ending scene behind its message box no longer runs slow at high frame rates.

## 2026-12-07 (evening): the uncap's play-test fixes, the frame-rate sweeps, the audio queue (41f89c2..08b7bd5)

After the scene workers (above), from the user's play-test at 144 / 180 Hz and VSync off, an audit of the helpers, and
a sweep of `++` / `+=` / per-frame rolls across src/. Each is under PIRATES_MODERN; the commits have the detail.

- **Drawn-frame steps put on the clock**: the shallow-water caustics (41f89c2, a texture every two ~31 ms frames:
  the user's "foam flicker"), the water sparkles' odds and frames (e9330ad), the clouds' turn (7f7c856), the shadow
  direction's ease (f0fc962), the shipwright's fleet scroll (96d0bb5; the original's loop has no wait, so vanilla too
  ran it at the present's rate), the sail trim (407fd08, GetSailTrimTimeOverFrame), the chain and grape shot's tumble
  (e81db05), the sneak's torch step (f3086e4), the plunder's gold count (8b1fd49, vanilla's loop unpaced as well), the
  pirate captain's fidget odds (3ac1830, ChanceOverFrame on 60 Hz), the dolphins' turn and the rocking (ddc08f5), the
  pad's map cursor (6993542: 7 units a read, read once a frame and once a pumped message), the credits (5c95a0b), the
  map's route dashes (9f45615), the sail and flag picker's repeat (f1573b9), the interface widgets' clock summed in
  double (4e46451).
- **Enemy ships choppy** (the user: "your ship is fine, enemy ship isnt"): ships, balls and debris were placed in
  whole scene units, crossed only every second to fifth frame at 144 fps; now DrawModelAtF / PlaceCameraF with float
  positions, and the camera placed in the same frame as the ships (e92310a). MoveShip's turn-rate ease cut to whole
  units stalled ~55 from its goal at 144 fps; the fraction is carried (b6114bc). The smoke, froth and wakes follow to
  the fraction (ffbb9d9).
- **g_elapsedScaledInputLogTimeMs** was truncated each frame (lost up to 1 ms a frame, 13% at 144 fps): carried
  (d029525), then made exact by the entry below.
- **Audio queue** (1968e14, f02a0e0): the original's 100-command ring, drained every 30 ms by the audio thread,
  filled within a round at a few hundred frames a second and Post waited for it to empty (stalls up to 30 ms). A ring
  of 2048 only moved the stall to a higher frame rate; now a locked vector the thread swaps out and carries out outside
  the lock, with an event that wakes it once 32 commands wait. Post never waits.
- **Governor's curtain flicker** (08b7bd5; the user: brightness flicker on the study's curtains, first arrival at the
  starter port, until any video setting changed). Not the glow: a per-frame probe of RenderFrame's glow inputs
  (screen state, keep-HUD, HUD children, anchoring, glow depth and texture) was identical between a flickering and a
  clean run, and the frames were ~1.1 ms. The study's floor reflection moved the set and actors between roots with
  Update(0.0f, true), which put every controller at time 0; SceneModel::Draw puts them back only when its time differs
  from the last frame's, so frames sharing a millisecond showed the study at time 0 (the window light's texture
  transform on the curtains). Now Update(0.0f, false) (transforms only), and the same in the dance's two ballroom
  reflections. Why a settings change stopped it was not established; the cause is gone either way.
- **WASD at sea**: no turning was build/run64 missing KeyMap_WASD.ini (copied from dist/), not code. Whether WASD
  should fall back to built-in defaults when the file is missing is not decided.

## 2026-12-07 (night): no whole milliseconds in the modern build's clocks

Decided with the user (through the lead): instead of hunting millisecond-granularity bugs one pattern at a time, the
modern build's clocks lose their integer type and the compiler lists what used them. After 08b7bd5 (the study's floor
reflection reset its controllers to time 0 and SceneModel::Draw skipped the update for a repeated millisecond).

- **Clocks** (67595d3): g_currentScaledInputLogTimeMs, g_elapsedScaledInputLogTimeMs, g_sceneTimeMs and
  GetElapsedTimeMs() are doubles under PIRATES_MODERN (exact ms: the double clock times 1000, QPC for the wall
  clock). The elapsed one's carry is gone (it is exact).
- **SceneModel** (ada2a90): Draw, DrawModelAt(F), DrawInterfaceModelAt, SetAnimationTime, BlendAnimation and
  PoseSceneCamera(At) take double ms; m_time is a double, wrapped to the animation's length in double and only then
  narrowed to the engine's float. A float of the clock's seconds steps by more than 1 ms after 2.3 hours and by 4 ms
  after 9, so the clock-driven animations (flags, froth, smoke) changed at most 256 times a second after 9 hours of
  play, 128 after 18. Draw still skips the update when the time equals the last one: with exact times that happens
  only for a held time (paused, a still pose), which is what the original skipped at its 30 ms frames, so a root
  reset by an Update(0.0f, true) elsewhere shows time 0 only where the original did (the interface root's per-frame
  Update(0.0f, true) in RenderFrame is one such reset; it was not changed).
- **Enumeration**: C4244 made an error for one compile only (TreatSpecificWarningsAsErrors in a local copy of
  pirates.vcxproj, not committed: the tree has 173 other C4244s in faithful shared code, int to short and the like),
  diffed against the baseline's 173; 80 new sites. Plus what the compiler cannot see: explicit casts of the clocks,
  `(int)(g_currentScaledInputLogTimeSecs * 1000.0f)` derivations (about 40), and printf formats (one: the headless
  nav log passed a double to %u).
- **Resolved as exact**: every animation time from the clock (the flags' /2 and /3 at sea, in battle, in the
  marooning, the shipwright and the options' picker; the hanging skeleton; smoke trails, burning smoke, the storm;
  sea life's stamps (SeaLifeMs); the battle's dismasting and sinking with their carried fraction; the cutscene loops
  of the dance, the duel intro and endings, the marooning, the prison and its rat, the wedding and the lost city
  (`timeMs = clock - start`); the tavern and study cues (TownSceneCue::startMs); the leader scenes
  (g_sceneAnimationTimeMs); the plunder; the pirate captain's room; the intro tavern; the Pedia's models; the continue
  button; the town card; the duel's stage, crowd, dizzy stars and victory scene (its carry gone)). The rumble ramp's
  start, the battle button label's hover, the pad cursor and the pad zoom are on the double too.
- **Kept whole ms, as commented casts** (wall-clock intervals where a millisecond is far below what matters): the
  audio timers' steps (truncated stamps of a monotonic clock telescope), the subtitles, the key / pad / nav / chord
  repeats, the picker's repeat, the trade screen's repeat, the map's dashes and key scroll, the credits' scroll, the
  name cursor's blink, the boxes' timeouts, the land fights' deadlines, the crew cheer and the duel scream delays,
  srand seeds, the SceneModel stamps nothing reads, the sailing debug line. The villain map's blink, the deck crew's
  stepped animation and the caustics' frame index are integers on purpose and stay.
- **Land battle**: g_landTimeStep (the edge scroll, 2 units a ms) is now the whole ms between frame-end stamps; it
  was the whole ms from a frame's top to its end, which in practice telescoped too (the gap between frames is
  microseconds), so this is a type change, not a visible fix.
- **Matching build**: unchanged. Every change is under PIRATES_MODERN except two typedefs (SeaLifeMs in
  sailing/SeaLife.h, SceneMs in scene/MaroonAndPrison.cpp) that are `int` there; a comparison of what the matching
  build's preprocessor keeps of all 49 files, before and after, differs only by those aliases.
- **Frame counters**: g_sailingRenderFrame is g_sailingDrawnFrames (drawn frames, not for timing; nothing reads it).
  g_gameFrameCount (the original's, the FPS readout's) keeps its name, with the comment. The scene ticks
  (g_sailingFrameCount, g_battleFrame, g_landFrame, g_sneakFrame) are clock-driven after the uncap.
- **Left as they are** (whole ms with the fraction carried, so no time is lost; the pose is held across frames
  sharing a millisecond, above 1000 frames a second only): the dance's dancers (their time is the music's, Miles's
  whole ms) and spectators, the dolphins' animation and splash ms, the study cues' walking steps (cue.timeMs), the
  sea battle's sail trim (StepWithCarry), the sneak's actors (SneakStepsOverFrame). Each is a field to widen.
- Smoke runs headless at VSync 0 / FrameRateLimit 0 (build/run64 in the branch's worktree, under cdb): duel, dance,
  sneak, land battle, quick start (the governor), sea battle, Pedia; each ran and quit cleanly, no fault, and the
  shots 300 ms apart differ (still moving) except the sneak's, which stood at a message box.

## 2026-12-07 (late night): the last whole-ms animation fields, and a guard on narrowings

Follows "no whole milliseconds in the modern build's clocks". The five fields it left with a carried fraction are
doubles under PIRATES_MODERN, their carries gone; the matching build keeps the ints (what its preprocessor keeps of
the 13 files differs only by comments and one blank line at an `#ifdef` boundary).

- **Dance**: Dancer::timeMs, the reaction's and the spectators' times. The dancers follow the music's position, so
  `musicMs` is a double too, and GetReportedPositionNowMs returns the last position Miles reported plus the time
  since, on a 10 us QueryPerformanceCounter clock (it was whole ms): Miles's position itself stays whole ms, but it
  is read every ~31 ms and the run-on between reads is now exact. The beat pulse, the cue's blend weight and the
  beat hint take explicit casts; the debug line passes `(int)` to @NUM.
- **Dolphins**: Dolphin::animationMs and splashMs. `_check_size_Dolphin` is `#ifndef PIRATES_MODERN`. g_dolphins is
  not saved. The i ms a tick that keep a group's dolphins apart are i * ticks (were i * crossed ticks).
- **Sea battle sail trim**: BattleShip::sailTrimTimeMs, through a double GetSailTrimTimeOverFrame overload (fmod;
  no random rounding). `_check_size_BattleShip` is `#ifndef PIRATES_MODERN`; g_battleShips is not saved. **Not
  done: the ships at sea** (Ship::sailTrimTimeMs, a short, in g_ships, which is saved): their trim keeps the whole-ms
  version that rounds a frame's share up or down at random, so above 1000 frames a second it moves in random 1 ms
  steps. Widening it needs a modern side array beside the saved field.
- **Tavern and study cues**: TownSceneCue::timeMs (no size check). The camera's slot uses timeMs as its height step
  (never stepped, only cleared); it is cast to int where it is read.
- **Sneak**: SneakActor::animationTime, SneakTownsperson::animationTime and g_sneakIdleTime (the idle loop's wrap is
  fmod). Both size checks are `#ifndef PIRATES_MODERN`; no sneak state is saved. SneakStepsOverFrame stays for the
  positions, the camera, the stalk swing and the exit marker's fade (whole units, not ms).

**tools/modern/c4244.py**: the permanent form of the one-off enumeration above. Release|x64 compiled (PreBuildEvent
and ClCompile, no link) through a temporary copy of pirates.vcxproj with C4244 in TreatSpecificWarningsAsErrors,
into build/c4244 (the CL environment variable does not reach cl through MSBuild). As an error, a file with a site
leaves no object, so it is recompiled and listed on every run while clean files compile only when they change; a
run after a small edit takes seconds. Sites are keyed by file, warning text and source line text (whitespace
collapsed), with a count, so line shifts do not matter (tested: a line inserted at the top of ShipBattleCore.cpp,
which has 13 sites, changed nothing; an injected `short = double` was reported with its line). Baseline
`checks/c4244_baseline.tsv`, beside the other lists the tools compare against (globals_audit.tsv, alias_audit.tsv):
173 sites, 123 keys, the same 173 as the one-off enumeration, all in faithful shared code. The widening above added
none and removed none. A compile error other than C4244 fails the run (the list would be incomplete).

Smoke, headless at VSync 0 / FrameRateLimit 0 (build/run64 in the branch's worktree, under cdb, 1280x720): duel, dance,
sneak, sea battle, quick start each ran and quit cleanly, no fault, about 65,000 to 73,000 frames a second. The shots
300 ms apart differ (the dancers mid-step with the music playing, the sea battle's sails trimmed, the governor's study)
except the sneak's, which stands at the "You leave town" box at that point of the script; a second sneak run with shots
earlier in the scene differs (the guards and townspeople in motion). Not checked by eye: the dolphins (the smoke does
not sail), and that the poses now change on every frame above 1000 frames a second (that is what the types give; no
per-frame capture was made).


## 2026-12-12: PR #6 merged (macOS on Metal), issue #7's vanilla bugs

**PR #6** (scottso, macOS renders through `macos/d3d9metal`, DXVK / MoltenVK / the Vulkan loader leave the Mac build).
Reviewed here: the shared changes only (`src/`, `linux/`, `build.py`, the docs); the renderer itself is the Mac
maintainer's and was not reviewed. Every `src/` change is under `PIRATES_MACOS`; the Linux changes are the winshim's
`RealNanosecondsNow` for waits and timers (same clock as before off a seeded run) and an `__APPLE__`-only weak clock
hook in `linux/bink`. Checked on Windows after the merge: `build.py --dev -p x64` links, and a 90 s headless run under
cdb (`run64.ps1 -GameArgs /script=newgame.txt`) had no fault. Not checked: anything on macOS or Linux. Decided with the
user: the CLAUDE.md rule now says shared code checks caps and falls back, and the Mac catches up (d3d9metal has no
multisampling, which the AA work, pirates64 #3, will meet first); the `/seed=` harness stays Mac-only in `src/`.

**Issue #7** (Tamamo-no-Bae, found porting the Director's Cut mod), checked against our source:

1. `SpawnDeliveryMissionsNearPlayer` (game/MonthlyUpdate): `citiesPerNation[NAT_Pirate + 1]` indexed by
   `g_cityStats[i].nation`, so an Indian (5) or Jesuit (6) major town wrote past it (in the original exe, onto the
   return address: their report of a crash about 20 s after loading). The later read `citiesPerNation[city.nation]`
   also read [-1] for a `NAT_None` town, and that town's nation then went to `PickNationAtWarWith`. Vanilla gives
   those owners no major town. Class 1, `PIRATES_BUGFIX`: sized `NATION_SLOTS`, the read guarded after the `rand1`
   (the draws unchanged). Whether a major town can be `NAT_None` at that point was not checked.
2. `PickNationAtWarWith` (quest/DeliveryMissions) draws until it finds a nation at war with the owner: an owner at
   war with none of 0..4 hangs. Class 1: checked before drawing, `NAT_Pirate` when there is none, so the draws are the
   original's whenever an enemy exists. `NAT_Pirate` means "no attack" in MonthlyUpdate (it acts on nations below
   4) and a pirate escort in the two TownLeaders calls; our choice, the original has no answer.
3. `SpeakToAbbot` (town/TownLeaders): two paths showed no box after the visit's cooldown was set: the abbot's
   errand not finished (`escortOrAttackMission != 0`) and the refugees' offer with no colony in reach. Class 2,
   `PIRATES_BUGFIX`: the abbot's existing "Back so soon?" line (user: no new lines). Possibly worse than reported,
   not confirmed: `Missions.cpp`'s mission end sets the field to -1 for any city but the mission's own, which would
   leave that abbot silent for good.
4. The career screen's Letter of Marque row shows no bounty when that nation is hostile (`CareerScreen.cpp`, the
   map icon is where the bounty text goes). Confirmed; left as it is (user: no change).
   Item 2 of the issue (the artifact's town type) is `FIX_ArtifactVillages` already.

**Corrections and a dropped experiment (2026-12-12, measured on the Metal build)**:

- The 2026-11-13 "no mipmaps" for the ship player-colour / damage / upgrade maps is wrong. ship_playercolor_* and
  ship_hull_damage000 are 4 x 4 flat colours; ship_hull_damage020 (256 x 64), ship_sail_damage020 and
  ship_sail_scorch020 (256 x 256) have full 9-level chains, as do the main ship textures and the emblems. The
  textures without mipmaps are the particle sprites (explosion / splinter / smoke, 32 to 128 px), the 64 x 64
  hullDamage_level* / sailDamage_level* UI icons, 02_sparkle* and ship_shadow.dds.
- `ShadowProjector` is never constructed in the shipped game: it exists only through the clone of a model that
  already has one (src/render/SceneModel.cpp, ~952). `BlurRenderedTexture` is used only by the AdvancedLighting glow.
- Anisotropic filtering on the ocean D3DX effect's samplers (`NiD3DXEffectStateManager::SetSamplerState`) makes a dark
  speckle at low camera angles on Metal. The cause is the `WavesDUDV` bump sampler (sampler 0); leaving it out gives
  no visible gain from the rest, so the experiment was dropped.
  Corrected 2026-12-17: the "no visible gain" held for the reflection target only; on the colour map (samplers 2 and 3) it does gain (see the 2026-12-17 entry below).

## 2026-12-13: Profiler constructor read an unset m_enabled

`Profiler::Profiler` calls `SetEnabled(false)`, which tests `m_enabled != enabled` before the constructor has stored
anything (the original does the same, 11ffd0). With heap garbage the result is the same either way: nonzero stores
false, zero is equal and stays false; nothing else happens in `SetEnabled`. It is undefined to the compiler, though:
an LTO experiment (macOS, ThinLTO) inlined the constructor into `Profiler::Get`, treated the read as undefined and
removed the `new Profiler` branch, so `Get` returned NULL and `Profiler::Begin` crashed on the first battle frame
(from `FShadowManager::Render`). It works today only because the constructor is in another translation unit. Class 1,
`PIRATES_BUGFIX`: `m_enabled = false` before the call. The matching build and the gate see the original's code.

## 2026-12-14: PR #14's settings changes on every platform

User: "ye all platforms" / "max water detail is a good change" / "I like the benchmark change its smart". The water
default 3, no benchmark timing verdict, a saved `IsSlowMachine` 1 dropped and the 1024 spyglass lens are `PIRATES_MODERN`
(DXVK compiles its pipelines on first use like Metal, so the cold-cache argument holds on Windows too); the
`WriteConfigFile` group fix is `PIRATES_BUGFIX` (an original bug: a Config.ini without `[User Settings]` saves
nothing). The shim's folder-picker change stays macOS-only, where the picker is.

## 2026-12-14: sea life on by default (modern build)

Gulls and dolphins (SeaLife.cpp) are not new content: the original has the code (checks/claims/SeaLife.tsv) and the
models (parrot.kfm in Pak5, dolphin.kfm in Pak4, fx_dolphin_splash.nif in Pak6) and ships them off, the ini limits
defaulting to 0. They are on in the modern build: `MaxGullz` 3, `GullzFreq` 300, `GullzEndAt` 2, `MaxDolphinz` 3,
`DolphinzFreq` 600, `DolphinzStartAt` 3 (the original's are 0, so neither ever appears), and a switch `FIX_SeaLife`
(`[Fixes] SeaLife`, Options, Gameplay Fixes, "Gulls and dolphins at sea"), on by default; off, nothing spawns,
dolphins dive and gulls fly home at once. It is class 3 because the spawn odds and the creatures' updates draw from
`rand()`. The keys are not written by the game, so a Config.ini holds them only when hand-edited; `IniFile::GetInt`
leaves the global as it is when a key is missing, so the default stands and a hand-set value (0 included) wins.
Headless sailing near St. Eustatius, 400 s of game time: a dolphin out at sea 44% of the time (at most 3), a gull
near land 33% (at most 2); the models load in under 1 ms. Sizes (the user picked them from screenshots at the default
camera, 1280 x 720): a gull is drawn at 450% (it is a speck at 150%: 4 px wide, against 8 at 300% and 12 at 450%,
where it reads as a parrot and covers neither mast nor sails), and every dolphin at 250% (`DOLPHIN_MODERN_SIZE`,
Dolphins.h): the escorts (SeaLife.cpp, fixed) and the map's (Dolphins.cpp, with the fix on; with it off they are
drawn at the original's 150 with the splash at 250). A dolphin is about 9 to 14 px long at 150% and 18 to 29 at 300%,
by distance, and 23 to 24 px at 250%. The map's splash scales with the body (250 x 250 / 150 = 417); the escorts'
splash follows their size. 150 and 225 were judged too small and 600 too big (the map pair overlaps, an escort
touches the rigging). `PIRATES_BUGFIX`, `SeaDolphin::Start`: m_position was uninitialised until the creature's first
Update, and the dolphins listed before it read it in the same frame (the separation force), and the creature's own
first Update (SDS_Surface steers from it) reads it too; it is set to where Update puts it. With the fix on, the spawn
rolls and the creatures' updates draw from the `rand()` the rest of sailing uses, so seeded runs at sea differ from
older baselines unless `[Fixes] SeaLife = 0`. Left alone: two creatures of one kind at exactly one spot would make a
NaN separation force (`Unitize` returns 0, 100 / 0 times a zero vector); it did not happen with `GullzFreq = 0` and
`DolphinzFreq = 0` (6 creatures, 70 s, no NaN: a gull moves between frames' spawns, and the dolphins' offsets are
random), so no guard; the gull's start (`xPosLo * 1000.0f`) and its home (`MED_PER_LO`) are the same 1000; the model
pointer is deleted with the last creature and not cleared, but the constructor sets it when the count is 0;
ReleaseSeaLife runs only at exit, so leaving and re-entering sailing keeps the creatures (they resume, a dolphin past
its lifetime dives).

## 2026-12-16: a mod's old NIF crashed the modern build (pre-4.1 pointer flags read as 8 bytes)

Report: the Linux build segfaults loading a mod that ships its own FPK; `NiStream::LoadObject` -> `ReadEntry` ->
`FileStream::Read` -> memcpy. LoadObject (a type name before every block) runs only for NIF versions below 5.0.0.1.
- **NIFs before 4.1.0.0 store the writer's 32-bit pointer where later ones store a NiBool** (particle sizes: before
  4.1.0.7), and 1.2.2 reads it into a pointer member: 8 bytes on x64, 4 in the file. The stream is then out of step, and
  LoadRTTIString reads a garbage length into a fixed stack buffer with only an assert for a check. Every x64
  build had it, not only Linux; x86 and the original do not.
- Fixed in port.patch: `NiStreamLoadPointerFlag` (NiStream.inl) at the 11 sites (NiAVObject, NiDynamicEffect,
  NiGeometryData, NiParticlesData, NiScreenPolygon, NiTexturingProperty). `NiBinaryStreamLoad` now has a static_assert
  against pointer types, so there are no others in the ten libraries.
- The shipped assets never reach it: their oldest NIF is 4.2.1.0. Test: the 1.1.2 SDK's floor.nif (3.3.0.13), and the
  same file stamped 4.0.0.2, failed at block 2 before and parse to the end now; all 11,039 shipped files still load.
- Not verified with the mod itself (we do not have the file). LoadRTTIString now checks the length (port.patch): a
  damaged NIF fails to load ("cannot find create function") instead of overrunning the stack buffer.

## 2026-12-17: the dance's glitch on the beat (Miles 9.3's stream position), the tavern duel's camera, the snap's hang

- **Dance, the scene jumping on the beat (user, 1.2.4): reproduced and fixed.** Miles 9.3's `AIL_stream_position` is
  `buf[tail].pos + bufstart[tail]` over a ring of 8 chunks (`mssstrm.cpp`). `start_IOs_if_we_can` refills a chunk as
  soon as its pos == len, and `doread` sets its `bufstart` to the new data's place, one ring on; the mixer moves `tail`
  off it only at the next mix. A read in between is one ring ahead: 8 x 12288 bytes at 88200 a second = 1.115 s
  (measured: 1.110 to 1.122), for one read of the audio thread (~30 ms), when a chunk ends where a mix does. 6.6 has two
  buffers, holds its streaming off for the read (`noback`), keeps the start of what was handed to the mixer
  (`loadedbufstart`) and goes to the other buffer when one is used up. The dance ran 2-3 beats ahead, then held every
  dancer at the step's start until the music caught up. Read from the source and matched by the numbers, not traced in
  a debugger. Fix (PIRATES_MODERN): `CheckReportedPosition` (audio/Sound.cpp) does
  not believe a streamed position over 200 ms ahead of the clock until the reads have said so for 250 ms.
- **A second one, one frame long**: GetReportedPositionNowMs's estimate between reads steps back a few ms at the next
  read; over a beat just started that made `musicMs < beatMs`, time 0 for every dancer for a frame. Dance now holds
  the position instead of following a step back of under 100 ms.
- Measured headless (/mode=dance, `dance auto`, 1280x720, uncapped, every frame's back buffer recorded at 160x90;
  build/hang_20261217/probe_patch.py, dance_run.ps1, spikes.py, probe_scan.py): before, 50 jumps over 500 ms in 71 s
  and 7 one-frame zero poses; after both, 0 and 0 in 84 s (a different track). Other readers of a stream's position
  (MusicPlayer's keepPosition, AudioDriver::GetPosition) can still get the wrong read.
- **Tavern duel camera**: posed at `cameraTime * 20` with a whole cameraTime, so in 20 ms steps of its path; now with
  EaseDuelCameraTime's fraction. Not measured.
- **Hang (dump: build/hang_20261217)**: ShowSnapPicture waits on the game clock; losing the focus sets GF_Paused, which
  stops it, and the loop read no messages. Now it calls GetRawInput and leaves when quitting (PIRATES_BUGFIX; the
  original has the same loop). Not reproduced in a run.
- **Miles fixed too (user, same day; the guard in Sound.cpp stays)**: `loadedbufstart` is back in our x64 build of 9.3
  (`D:\vault\milesss-v9.3b`, mssstrm.cpp and mss.h; at the end of the struct), set when a chunk is handed to the sample,
  and read by the position and by the seek's search. Same track through both DLLs for 70 s, read every ms
  (build/hang_20261217/miles_pos.py): 14 jumps before, 0 after. The Win32 build's DLL is RAD's and still has it.

## 2026-12-17: antialiasing (pirates64 #3)

- **MSAA**: the engine's own `FBMODE_MULTISAMPLES_n` at creation and a new `NiDX9Renderer::SetMultisampling` (port.patch)
  for the options row. Only the back buffer and its depth; render targets stay single-sample. A multisampled back buffer
  is not lockable, so `TakeScreenShot` (the screenshot key, "SHOT") and the headless shots resolve it first.
- **Supersampling**: DXVK's `d3d9.forceSampleRateShading` through DXVK_CONFIG, set before Direct3D is made, so from the
  next start; `d3d9.samplerLodBias` -0.5 / -1 / -1.5 with it, since derivatives stay per pixel. Chosen over a bigger
  render target: staggered samples, the HUD needs nothing. Not on Win32. The Mac has no DXVK: it has its own, next.
- **Mac supersampling (Mac port)**: libd3d9metal's `PIRATES_D3D9METAL_SSAA=1` (per-sample fragment shading in the
  multisampled pass, LOD bias -0.5 / -1 / -1.5 at 2x / 4x / 8x, alpha to coverage off). `ApplySupersampling` sets it
  before the renderer is made unless the player already set it. The row offers Supersampling 2x and 4x (the GPU has no 8x,
  `IsAntialiasingSupported`; `CreateRenderer` lowers a Config.ini's 8 to what the device has, on the Mac only). 2x to 4x applies live (the
  selector is worked out on each Reset), only supersampling on or off needs a start. Costs about 1.9 ms a frame at 1440p, 4x, on an M4 Max (MSAA 4x 1.1 ms).
- **Tried and dropped**: alpha to coverage (ATOC) for alpha-tested unblended draws: no difference seen on foliage or
  rigging.
- The Mac's `PIRATES_D3D9METAL_MSAA=4` at start-up is gone (linux/winshim/main.cpp), so the setting rules there too.
- Looked at on Windows at 1280x720: ship battle (4x, 8x, supersampling 4x), land battle, ship duel, dance, intro movies,
  the options row switching live, the screenshot key. Not checked: 2x, full screen, resolution change, frame rate, Linux,
  macOS.

## 2026-12-17: landing near towns, Barbados (FIX_BarbadosLanding)

- `CheckIfOffTheMap` (60f50), original's bug: on land the eastern limit is x 437300 (0x6ac34, the sea's south-eastern
  notch), at sea 451200. Barbados is at x 442000, so a party landed there was clamped into the water west of the island,
  with "You have strayed too far", again and again. The fix uses the sea's edge on land too, the notch kept. Run
  headless: landed on the east point, walked to the town, got the approach menu.
- A shore within 2000 med (two map cells) of a visible town always enters its port (`MoveShip`, GetClosestCityMed 2000),
  so there is no landing party there. Measured over the loaded terrain (shore samples every 100 med, only those over 2000
  from any town): **none at St. Eustatius and Cartagena, one sample of 72 at Santa Catalina** (town-relative
  -1700, -600), 11 of 65 at Nevis, 18 at St. Martin, 22 at Tortuga, 28 at Montserrat, 35 at Curacao; Barbados 47 of
  98, the east coast and the north tip (y grows north). By sea such a town gives the attack choice only when hostile:
  nation favour + town favour < difficulty - 4, or the town's anger >= (town favour + rank - difficulty + 5) * 50.
  Bombarding adds 5 anger a shot and takes a town favour one time in three; 18 shots did it at Santa Catalina at no
  rank. Attack is greyed below 7 men for every 20 soldiers.
- FIX_SmallIslandLanding: at those three (Santa Catalina, St. Eustatius, Cartagena) the shore asks "Sail into port / Form a
  landing party / Sail away" (user: "just always ask"). The party lands ahead of the flagship, or, where the port is
  reached over open water, on the first land towards the town. Within 1000 med of the town it walks straight in
  (MapCells), which brings up the approach menu with the attack. Run headless: landing at all three, the walk back
  aboard and an attack at Santa Catalina up to the troop placement.

## 2026-12-17: anisotropic filtering on the ocean's colour map (engine change 18, effect path)

Corrects the 2026-12-12 note ("no visible gain from the rest", engine_changes.md 18 and macos_port.md "Tried and dropped"):
that was measured with the bump map included and the speckle in the way. With stage 0 (the wave bump map) left out and
the reflection target left out, ANISOTROPIC on the water colour map (stages 2 and 3 of `OceanWaterEMBM_ps11.fx`, 256 x 256,
9 levels) finishes the ripple detail on the mid and far sea. The user chose this variant ("xc") out of five (bump only, bump
+ colour, colour only, colour + reflection, all).
- Rule (NiD3DWorldAnisotropy.h, called from `NiD3DXEffectShader` after BeginPass + CommitChanges with the samplers the effect
  set MINFILTER LINEAR on, `NiD3DXEffectStateManager::m_uiLinearMinStages`): MIPFILTER not NONE, a bound 2D texture with
  more than one level that is not a render target / depth stencil / dynamic, and the next stage has no BUMPENVMAT00..11 and
  no BUMPENVMAP(LUMINANCE) COLOROP. The last test is what leaves the bump map out; it reads the effect's own stage states,
  so it needs no file, stage number or texture name. The reflection target is a one-level render target. Limits: it assumes the bump source is the
  stage right before (true of all three shipped effects), and it reads the cache, which can hold the ocean's BUMPENVMAT after a sea draw, so the dance
  effect's stage 0 may be left out depending on history (only ever excludes more; the dance scene was byte-identical before/after).
- Check (Mac, `PIRATES_AFX_LOG`-style temporary log of the sampler state per draw, not kept): ocean pixel shader d4ad6e24...:
  stage 0 min 2 (LINEAR), stage 1 min 2, stages 2 and 3 min 3 (ANISOTROPIC) with MAXANISOTROPY 16; the same pixel shader never
  has ANISOTROPIC on 0 or 1. The pass sets LINEAR again every time, so nothing leaks into the next draw.
- Headless, seed 1, same scene before (origin/main) and after, TextureFiltering 16, MSAA 4x. Most runs repeat byte-identically, but shots with islands or other ships in view (seamap a0/a1, sea v0) vary by a few hundred pixels (up to 99 levels, at the shipwreck rocks) between runs of the same build, origin/main included: the few pixels over 24 levels below are that noise, not the filtering.
  Sea at 1280x720 (four views, the low ship camera among them, "Change View"): 62 to 82 % of pixels change, almost all by 1 to 8
  levels; pixels changing by more than 24 levels: 0.000 % (v1..v3), 0.010 % in the first view (islands in it); darker by more than 24: 0.004 %
  at most. 2560x1440: 40 to 55 % change, more than 24 levels 0.000 %. Ship battle (seed 1) 720p / 1440p: 38 to 83 % change, more than 24 levels 0.000 %.
  Detail (mean absolute Laplacian of the upper 330 px band of a sea view): 1.6 / 1.9 before, 3.3 / 4.0 after at 720p (x2.1); 1.8 / 2.0 -> 3.7 / 4.1
  at 1440p (x2.05); the ship battle's band (ship and far sea) 4.3 / 4.5 -> 4.5 / 4.6 (x1.03) at 720p and x1.1 at 1440p. No dark speckle in any crop.
  Eight shots 100 ms apart: mean frame-to-frame change of the lower sea 2.51 -> 3.13 (720p sea, x1.25, detail x2.1), 3.19 -> 3.38 (1440p, x1.06),
  ship battle 2.69 -> 2.94 (x1.09) and 3.10 -> 3.31 (x1.07); with supersampling 1440p sea 3.28 -> 3.27 and ship 3.07 -> 3.12: the extra change per frame is
  the finer ripples moving, less than the detail gained.
  With TextureFiltering 1 (trilinear): byte-identical to before in every sea and ship shot (one first shot differs in 0.03 % of the pixels, a sea creature's frame).
  Supersampling (PIRATES_D3D9METAL_SSAA=1, Antialiasing 4) at 1440p: more than 24 levels 0.000 %, 21 to 30 % of pixels change by a little.
  HUD and text: the front-end menus (21 shots), the town and shipwright cards (4) and the pause menu's pages F1 to F8 are byte-identical before and after.
  The sea behind the translucent sea HUD changes with the sea, as it should.
- Cost (PIRATES_D3D9METAL_FRAMETIME, 1440p, M4 Max, the sea / ship windows): GPU median 1.22 -> 1.19 ms and p95 2.90 -> 2.64 (sea), 1.26 -> 1.29 and 1.71 -> 2.01 (ship);
  with supersampling 2.63 -> 2.77 (sea) and 1.97 -> 2.03 (ship). Present-to-present 8.4 ms both: no measurable cost.
- Test: linux/d3dx/test/d3dx_test.cpp `--device` runs NiD3DWorldAnisotropy.h on a DXVK device with the real ocean effect (the header is the one the engine
  compiles). It covers the header rules only; the scope gating, `UpgradeEffectStages`' early return and mask merge, `SetWorldAnisotropy(0)`'s restore and the
  state manager's call order are covered by the headless checks (TextureFiltering 1, HUD, menus byte-identical). port.py `diff` now writes files the patch adds (it skipped them) and orders the patch by path, so it is the same on every file system.
- The sea scenes' scripts are for 1280x720: at 2560x1440 `quickstart` ran the governor's mansion before the sea (extra Enters, +20 s needed).

## 2026-12-22: the tablet's tavern freeze — g_featureMap is `char`, and arm's char is unsigned

- The freeze: on the SM-P613 (com.pirates.ultimate, [DirectorsCut] on), entering a tavern and clicking the
  Mysterious Traveler hangs the game; the last frame logged is the tavern's load frame (688 ms, 61 draws) and
  nothing renders after. The click runs `GiveMapPiece(MQ_BuriedTreasure, ..., MAP_PIECE_START, false)`
  (Tavern.cpp:1269) before any draw, so the hang produces no frames. simpleperf on the frozen process (game
  thread R, wchan 0): ChooseMapQuestSite 53.4 %, tlsdesc 29.6 %, PiratesRand 12.1 % — a rand-driven spin in
  ChooseMapQuestSite (MapFeatures.cpp:91), the tlsdesc and rand shares fitting the X-placement loop's two
  rand() calls per try.
- The world: /proc/<pid>/mem reads via run-as (same uid, no root) show g_featureMap = 135,241 ×
  MFE_Uncharted + 125 × MFE_City, no MFE_NamedLandmark and no MFE_TreasureTemple; g_landCountMap and
  g_heightMap are healthy. All three saves (arrival/slot1/battle, 1,028,291 bytes each) carry the same
  landmark-less featureMap (found by fingerprint: the 125 city cells). The world was saved without landmarks;
  nothing wiped them afterwards.
- The cause is `char` signedness, not worldgen. g_featureMap was declared `char` (GameGlobals.h); on aarch64
  `char` is unsigned, so MFE_Uncharted (-1) reads as 255. InitializeWorld's "open" test (WorldLocations.cpp:653,
  `g_featureMap[neighbour] > 0`) then sees a feature on every uncharted cell, every cell is closed, and the
  landmark and temple passes place nothing — cities are placed by land count and height, not by the feature
  test, which is why the world has 125 cities and no landmarks. The same unsignedness breaks every ordered or
  -1 comparison of a feature value on arm: ChooseMapQuestSite's X placement (MapFeatures.cpp:131 — on arm this
  is the loop that spins: every cell reads > 0, no X is ever placed, and the landmark scan below it is never
  reached), its landmark scan (:166), the scenery rules (:227-240), DescribeMapFeature (:313), the landing
  party's texture pass (LandscapeConfig.cpp:756-757, :933), the landing party's anchor choice (LandingParty.cpp:
  132-133, :180-181, where `feature != MFE_Uncharted` never matches), the two switches on the cell's feature
  (LandingParty.cpp:144, :215), the Uncharted-to-None transition (FleetAndLandmarks.cpp:661) and the temple
  fix's own-cell guard (WorldLocations.cpp:689). x86 — every platform the dumps and the headless worldgen runs
  ("landmark log 64-77 of 256", the original's 20 worldgen dumps) were taken on — has signed char, so none of
  this showed until Android. The sibling arrays were already explicit about it: g_landCountMap and g_landDirsMap
  are `signed char` ("read as signed"), g_mapFlags `unsigned char` (bitwise only).
- The fix, two parts. (1) g_featureMap is `signed char` (declaration and definition), with the nine bare-`char`
  locals and references that copy its values (MapFeatures.cpp ×5, LandscapeConfig.cpp ×2, LandingParty.cpp ×2):
  a no-op on x86, where char was signed, so the matching build and every dump above are untouched, and arm gets
  x86's semantics. Simulating the generation pass on the frozen world's own maps (signed, as x86 runs it):
  1,012 open coast cells qualify, 48-73 landmarks per phase (seed % 17, phase = rand() % 100) — the pass is
  sound; only the platform's char was not. (2) RepairMissingLandmarks (WorldLocations.cpp, PIRATES_BUGFIX) for
  worlds already saved without landmarks: the generation pass's landmark test on the world's maps (region, open,
  land count 1-4, height 0, seed % 17; the same landmarkKinds log), no temples (they level the ground via
  AddFeature, and the original's worlds had none); a no-op when the world has any landmark or temple. Called
  from LoadSavedGame after LoadOrSaveGameCore — every full load goes through it (LoadSaveMenu.cpp:640,
  SailingLoop.cpp:467, :859) — and from the top of ChooseMapQuestSite, before the savedFeatures snapshot, so
  the repaired landmarks are in it and the restore keeps them. The tablet career's saves are repaired on load
  and the landmarks persist at the next save; a new career generates them as x86 always did.
- Not verified against the original binary on this machine: the Ghidra project is at a Windows path (D:\vault),
  so the house-rule decomp.py comparison of ChooseMapQuestSite / InitializeWorld is pending. Both are unchanged
  since "Transcription complete" (git), and the fix restores the x86 semantics every dump above was taken under.

## 2026-12-22 (device): the fix verified on the SM-P613; two new barmaid-report bugs

- Verification of the signed-char + repair fix (commit cbbdf360), all on the tablet: the tavern no longer
  freezes (the traveler sells, the buried-treasure map is handed over and works at another port); landmarks
  are visible at sea; the /FXSLOAD="slot1" load (the cmdline hook, PiratesActivity.getArguments) dumps
  g_featureMap at 59 MFE_NamedLandmark + 125 MFE_City + 0 temples (was 0 landmarks) -- 59 inside the
  predicted 48-73/phase, and the count itself proves the signedness fix is in the shipped binary (under
  unsigned char every uncharted cell reads 255 > 0, every cell closed, the repair could place 0). The save
  is not yet persisted: the landmarks live in the loaded world until the career is saved once.
- Bug 1 (user-reported, twice): the barmaid's rich-ship rumour (BARMAID_RUMOUR_RICH_SHIP, Tavern.cpp:1111)
  shows the ship's picture as a black circle; the ship was a Dutch merchantman. The picture is
  SetMessagePicture(DcShipKind(type) + PIC_SHIP_CLASS) (Tavern.cpp:1147) -> the ship-type model cloned into
  the message box, drawn through the spyglass (MessageBox.cpp:374-377, RenderViewedModel, Sky.cpp:379).
  Candidate: the SpyGlass lighting deviation listed "risky, kept" above (the original piles a white point
  light on the model every frame it is drawn, flat and bright; our one kept light is darker than shipped --
  its test, a render-oracle capture of a message box with a picture, was never run). The user's second
  screenshot (11:03) is inconclusive from pixels (a dark frame with an orange/tan mass and text rows); the
  scene it shows is unconfirmed. To confirm: reproduce the rumour and capture the message box, or check the
  model/texture state in the spyglass draw.
- Bug 2 (user-reported, three taverns): the ship-route map (ShowShipRouteOnMap, MapScreen.cpp:391, drawn by
  DrawMapImage) shows white splotches -- a different pattern each time, and a third tavern rendered clean.
  Intermittent and position/pattern-varying is not a missing asset (those are consistent). The map is a PAL8
  NiSourceTexture rebuilt in place: on every zoom/pan change the rows are re-read from CaribbeanMap{2,4,6}.bmp
  (in the FPKs; no loose copies on the device or in the install) into the pixel buffer, the palette is
  swapped (s_mapBitmaps[level].palette), MarkAsChanged re-uploads (MapScreen.cpp:648-717). Ruled out: the
  data (the map loads; the FPKs are the pushed ones) and uninitialized VRAM (the d3d9gles zero-fill,
  gl_backend.cpp:706-731, is in this build, and unwritten texels would read transparent black, not white).
  Notable: android/ has no PAL8/P8/SetPalette handling at all (gl_backend.cpp and d3dx_min), so the PAL8 ->
  GPU conversion is entirely engine-side; the splotch mechanism (short/first-fill read leaving stale or
  uninitialised rows vs a re-upload/palette race on the render thread) needs the engine's source-texture
  upload path traced before a fix is chosen. The landscape shadow map (FLandscape.cpp:810) is the other PAL8
  user -- worth checking whether it splotches too.
- Update (13:01 repro): the sea telescope is black too (screenshot, /tmp/opencode/spyglass_1301.jpg) -- and a
  translucent gray square sits around the black circle. The sea path never clones a model (it renders the world
  with the lens camera, Sky.cpp:242-258), so the model/lighting hypothesis is dead for it: the bug is in the
  shared lens render-target path. The lens RT is NiRenderedTexture default prefs -> TEX_RGB888 -> D3DFMT_X8R8G8B8
  (NiDX9RenderedTextureData.cpp:180-197), which on d3d9gles is Swizzle::AlphaOne: sampled through an alpha-one
  sample shadow (the frame stats' "shadow 1.0" per spyglass frame is that fill). The gray square says the lens
  quad's region outside the stencil circle is not transparent, or the stencil mask quad (Sky.cpp:287-315, blend
  src ZERO / dst ONE, alpha test GEQUAL 128) is leaking colour -- neither happens on the original.
- Probe added (not yet run on device): /lensdbg (PIRATES_LENSDBG) -- at each 60th sample of a 1024x1024 render
  target the backend reads its storage and its sample shadow back and logs mean RGB / non-black share; the frame
  stats gained "off N" (draws per frame into a non-back-buffer target); a re-attached draw FBO that is not
  complete logs once; and with /d3ddump set the probed frame's back buffer is written for offline analysis. The
  three outcomes: storage black + good shadow = the draws never filled the RT; good storage + black shadow = the
  blit; both black = the attachment or the draws.
- Probe run (device, 15:10): the lens RT storage is fully drawn (mean rgb ~95/156/194, 100% non-black; the dump
  shows sky, sea, a landmass) but its sample shadow is all zero -- not one nonzero byte in 4 MB. Good storage +
  black shadow: the fill blit is the broken leg, as predicted.
- Root cause (gl_backend.cpp): Draw runs sampler prep -- EnsureSampleShadow, which for a dirty X8R8G8B8 target runs
  the fill via BlitFullscreen -- before it sets the draw's own blend state (gl_backend.cpp:2067-2080 vs
  2372-2382). BlitFullscreen forces cull, depth, stencil and the colour masks but not blending. The spyglass
  stencil mask quad (Sky.cpp:295-298, blend src ZERO / dst ONE) is drawn right before the lens quad and leaves
  GL_BLEND on with factors that make every fragment's result dst: the fill rasterizes (no GL error, statShadows
  ticks) but contributes nothing, so shadowTex stays zero and the lens samples black. Both spyglasses -- the
  message box's ship picture and the sea telescope -- share the lens path, so both go black; the barmaid's
  lighting hypothesis (bug 1 above) is superseded. Fix: glDisable(GL_BLEND) in BlitFullscreen -- a texel copy never
  blends -- covering the shadow fill, StretchRect/CopyTexture and Present; the MSAA resolve is unaffected
  (glBlitFramebuffer bypasses fragment state). Alpha test needs no state fix: it lives in the FFP shader key, not
  GL state (gl_backend.h:260).
- The gray square did not reproduce. The probe's six back-buffer dumps (two spyglass-ups) show the clean black disc
  on ordinary sky/sea with no square region around it, and a per-pixel pass over the 13:01 screenshot finds no
  square either: the disc bbox corners are sea, and the dark ring hugging the disc (to ~1.35x its radius, fading)
  is circular -- the lens frame's rim, plus JPEG halos. The 13:01 "translucent gray square" note was most likely a
  misread of that rim. If the square is still seen after the blend fix, re-capture with the probe build and re-run
  the dump analysis (/tmp/opencode/dump_square.py, gray_scan.py, fine_grid.py).
- Gray square, NIF ground truth (2026-12-23). Parsed retail `spyglass.nif` (Pak3 off 18398720, len 2430,
  version 10.1.0.0) with a full sequential object-body walker (/tmp/opencode/nifparse2.py; validates by landing
  exactly on the final byte). The model has THREE parts, not the two NOTES above documents: `Stencil` (circle mask,
  SpyGlassStencil.dds), `Rendered` (lens, texture set at runtime by CreateTexture), and `Plane01`/"Editable Mesh"
  (compass, spyglass_01.dds) which CreateModel (Sky.cpp:266-317) never touches. All three are the same 256x256
  quad (verts +-128, bound radius 181), so the compass is NOT geometrically wider than the lens. Per-part state
  from the NIF: Stencil alpha blend SRCALPHA/INVSRCALPHA + test GREATER ref 0; Rendered identical; **compass alpha
  blend SRCALPHA/INVSRCALPHA but alpha-test OFF (flags 0xed vs 0x32ed, only TEST_ENABLE 0x200 cleared) and its
  NiStencilProperty enable=0** -- so at runtime the compass draws with stencil disabled and no alpha test, relying
  purely on its texture alpha. spyglass_01.dds is DXT3: 60.75% alpha-0, but **24.34% at alpha=85 (33% opaque) whose
  RGB is 84% pure black** -- a large translucent-black region. NiD3DRenderState::ApplyStencil (NiD3DRenderState.cpp:
  364) confirms enable=0 -> D3DRS_STENCILENABLE FALSE. So the compass SHOULD draw a ~33%-darkening (gray-blue over
  sea) square region around the lens, unclipped to the lens circle -- matching the user's "gray/blue square ~10%
  wider than the lens, follows the lens, only at sea." BUT: 13 back-buffer dumps (sea_lens_back_*, hold_*) show NO
  such darkening (ring just outside the lens is 1.0-1.14x the far background, never ~0.67x). The compass hypothesis
  fits the user's description yet contradicts every dump -- so either the dumps miss the compass draw, the compass
  draw is state/frame dependent, or the square is something else. Next: runtime probe logging whether Plane01 draws
  and its blend/stencil state, rather than more offline pixel mining (already exhausted).

## 2026-12-24: the wind does not move on Apprentice — the formula's difficulty multiplier, not a bug

- Report: sailing on the tablet, the HUD's `Wind: @NUM` and the compass wind-arrow never moved. User then recalled
  the career was Apprentice difficulty; resolved as faithful behaviour, no fix.
- The wind easing (`SailingRender.cpp:516-529`, mirrored in the battle loop `ShipBattleCore.cpp:2328-2340`) aims
  `g_windFromHeading` at `(g_windOffset * g_difficulty + 0x15555540) * 3`. `0x15555540 * 3 = 0x3FFFFFC0`, the
  quarter-turn minus 64 units; `g_windFromHeading` starts at exactly `0x40000000` (`GameGlobals.cpp:290`). The
  offset wanders (spring-damped random walk, every 16 ticks) and resets to 0 on every port entry
  (`FleetAndLandmarks.cpp:763-764`), so each sail-away drifts from 90 degrees.
- `g_difficulty` (`GameTypes.h:635-642`: Apprentice 0 .. Swashbuckler 4) multiplies the offset, so **Apprentice
  zeroes the wander**: the wind settles at `0x3FFFFFC0` within seconds and holds `Wind: 90` forever. Simulating the
  exact integer math (C truncating division, 32-bit wrap) for one game-hour at 30 fps: Apprentice spread 0;
  Journeyman 64-115 degrees (first 5-degree deviation ~12 s in); Adventurer 48-139; Rogue 17-162; Swashbuckler
  2-359. (`/tmp/opencode/wind_sim.py`.)
- Fidelity: the formula is a static reconstruction from `612b0` (SailingRender) and `7a040` (DoShipBattleCore),
  both tied in `checks/claims/`. The 300-frame `sailing_town` differential match (2026-11-13 night, above) compared
  wind every frame against the original with `g_difficulty = 1` (`tools/oracle/regions.py:169,230` pin it), so the
  expression is runtime-validated at Journeyman; the Apprentice pinning is the same expression at 0. If the
  disassembly multiplies by `g_difficulty` as reconstructed, the original pins Apprentice's wind identically --
  easy-mode design, not drift. The corroborating Windows decompiles (`tools/ghidra/decomp.py 612b0`, `7a040`) are
  optional now.

## 2026-12-24: the 4:3 back buffer stretched over the 5:3 window (the shipwright's panel-over-wood, shelved)

- The tablet renders at the back buffer's 4:3 while the window shows 5:3. The device's Config.ini is
  `WindowWidth=800`, `WindowHeight=600`, `FullScreen=1` -> an 800x600 back buffer; the SDL window is the screen's
  full 2000x1200 (5:3). The installed APK is the bounds-probe build (md5 `5702c51f6c03cfbc7ae072bc846dca82`;
  `files/cmdline` carries `/zcleardbg`).
- `g_windowWidth` / `g_windowHeight` are the back buffer's, not the window's: they come from Config.ini's
  WindowWidth / WindowHeight (WinMain.cpp:457-458; the comment at WinMain.cpp:102-104 says the same for the
  macOS borderless window).
- `IsStandardAspectScreen()` (Widescreen.cpp:21-23) tests `g_windowWidth * 3 == g_windowHeight * 4`, so 800x600
  reads as exactly 4:3 and `GetInterfaceFrustum` (Widescreen.cpp:54-65) takes the exact-4:3 branch (half-width
  0.5, half-height 0.375). The widescreen fit -- the pillarbox branch described at WinMain.cpp:1396-1401, "on a
  wider screen the plane is fitted to the height and centred" -- never fires: the game never sees the window's
  5:3 shape. The HUD is laid out over the whole back buffer too (GetInterfacePixelWidth / Height return the
  window's dimensions at 4:3, Widescreen.cpp:32-44; ScreenFractionToHud maps 1:1, :79-82).
- `Present` (gl_backend.cpp:2854-2928) blits the whole back buffer over the whole window: `glViewport(0, 0,
  pixelWidth, pixelHeight)` (:2910) plus `BlitFullscreen` with the full rectangle (:2922-2923) -- 800x600 onto
  2000x1200, x2.5 across and x2.0 down, anisotropic, no letterbox. Everything drawn at 4:3 arrives stretched.
- The shipwright's panel-over-wood symptom (the panel's bottom edge shows wood; e49465b3's message names it) was
  investigated alongside this mismatch and shelved by the user. The layering attempt `ce5d58f0` ("shipwright:
  draw the frame and selection bar over the ship preview") was reverted by `861e9104` and stays reverted: the
  user's decision stands, do not reintroduce it.
- Unresolved probe-vs-screenshot contradiction: the bounds probe (7c29d7a6) measured the panel's blue body at RT
  y 72->562; a clean x2.0 blit puts that at device y 144->1124, but the screenshot shows the blue ending at
  ~932-952. Neither the blit math nor the window size explains the gap.
- `/d3ddump` (gl_backend.cpp:2869-2873) only dumps frames <=3/10/30/100/300 -- the shipwright screen is never
  captured, so the back buffer at that moment cannot be inspected with this tool.

## 2026-12-25: the Galleass, ship type 28 (DC_Galleass)

- Venice's warship: `{8, 9, 1, 280, 36, 90, -128, 500, 1600, 2220, 0, 6, 796, 100, 100, 100, 100}` - a
  galleon's hull under oars. Size 8 (the Sol's), handling 9 (the widest turn of any warship: the War
  Galleon's 7, the Sol's 8; the map's turn divisor clamps handling to 6, MoveShip.cpp:683), role 1
  (SR_Warship - ShipType::type is the role, so the Venetian name lists' warship group picks itself up in
  DcShipName), the War Galleon's collision box copied exactly, 36 guns between the War Galleon's 32 and
  the Sol's 48, cargo 90 (the War Galleon's): oars carry victuals, not trade.
- Hull kind 10 (DC_GALLEASS_KIND) in DcShips: its own speed row (a carrack-like no-go zone upwind, a
  frigate's top 7 in a narrow band 146-191 degrees off the wind - oars move her only where the wind
  fails her), and its own model slot in g_shipTypeModels: the treasure galleon's actor
  (treasure_galleon.kfm), as her pedia picture and battle overlay's. DcSharedShipKind gives her the
  treasure galleon's battle overlay, froth, icons and crew tables (kind 8), as the Carrack does.
- Tier 2 explicit in DcShipTier, not the 28 / 9 = 3 the original's division would give: the crew
  requirement baseline 24 (the Sol's), the battle model size 22% (the Sol's peer, ShipBattleCore's
  ShipModelSize), the shipwright's fleet scale 120 - all verified; the tier-3 fallthrough (24%) is the
  carrack bug the DC comments flag, not repeated. The crew-requirement special case (oars want more
  hands than sail) is deferred by the user; at requirement ~24 her 280 capacity is soft.
- DcShipKindCount reaches the highest kind whose feature is on, and the two model loops (GameModels,
  WorldLocations) skip a slot whose m_pRoot is NULL - so DC_Carrack off with DC_Galleass on leaves kind
  9 empty without a crash. The kind helpers fall back to ST_TradeGalleon while a feature is off, as the
  Carrack's do, so a ship from a save still draws.
- Invasion ships split (DcInvasionShip): Spain keeps the War Galleon; Venice's invasion becomes the
  galleass when DC_Galleass is on - the minimal reachable-spawn path (SpawnDeliveryMission's real world
  ship, interceptable and capturable, Venetian-named through DcShipName's role). DcVenetianShipType
  stays the carrack (merchant routes only, ShipSpawn.cpp:420); raiders stay frigates;
  g_nationWarshipTypes is clamped below NAT_Pirate, so Venice never reaches it.
- **Txtv.INI's [SHIPTYPE] has 28 entries (0-27, ending Carrack) and TTK_LIST (TextFormat.cpp:437-438)
  indexes the value list unbounded** - type 28 would read past the end on every @SHIPTYPE display
  (fleet status, HUD, shipwright, trade prize, governor). The fix ships as custom/txtv.ini - the pack's
  file with `Value = Galleass` appended (29 entries) - through the asset index's custom/ mount, which
  wins over Pak9 ("last mounted first", AssetIndex.cpp). It is generated from unpacked/Pak9/txtv.ini
  and deliberately not committed: the [SHIPTYPE] list is Firaxis's data. A build without it (a public
  repo build, the Windows Pak9 pipeline) reads OOB on galleass displays; the optional TTK_LIST bounds
  guard would make that safe (a wrong name) instead of garbage. The same risk already stands for the
  Carrack against a vanilla Text.INI (27 entries), unfixed.

## 2026-12-25: the Carrack rebalanced - guns 32 -> 20, handling 4 -> 7, crew 140 -> 100, cargo 125 -> 110 (DC)

- The Carrack's row came in with the Director's Cut mod's exe patch ("the 28th row of the moved
  table", GameGlobals.cpp), not from vanilla - its 32 guns and handling 4 were the mod's own
  choices, not Firaxis numbers (an earlier note here had the guns backwards). At 32 guns a size-6
  merchant carried warship-grade armament, and at handling 4 she out-turned the Brig of War beside
  her - reading as "a better brig that is somehow also a merchant."
- Guns to 20 (the Trade Galleon's): unambiguously a merchant, and the pedia's "guns enough only
  for a merchant's quarrel" finally matches. Handling to 7: map turning clamps handling at 6
  (MoveShip.cpp:681-684), so her map turn now matches the brig's, and only her battle turn
  (divisor 8 vs the brig's 7) and acceleration give up the sprightliness - a heavy merchant rather
  than a nimble one. The pedia's Turning Radius moves Tight -> Wide (handling 7 reads Wide in the
  base pedia: Frigate, Fast/War Galleon), and its "turns tighter than the great galleons" still
  holds in battle (the galleons' divisor is 13).
- What is hers she keeps: top speed 8 (PoS kind 9, untouched by handling) - the only fast merchant.
  Size is not touched; raising `size` to leave the bracket is economic only (price n*75, min crew
  n*2, upgrade/repair cost, the trade-screen crew minimum, the shipwright's slot layout) and would
  desync her from the hull's model and collision box.
- Cargo to 110, a little under the West Indiaman's 120: at 125 she was the most capacious size-6
  hold, the last merchant-monopoly stat on her; at 110 she sits between the Large Fluyt's 100 and
  the West Indiaman's 120 - a modestly held merchant, not the hold king. Cargo is the hold's
  capacity (what a voyage can carry, so trade income scales with it) and the delivery mission's
  food load (DeliveryMissions.cpp:97); price is size x 75, untouched.
- Crew to 100, the West Indiaman's number: at 140 she carried the largest crew of any size-6
  merchant - above the Brigantine's 125, warship-grade on a trader's hull, the last such stat on
  her - and at 100 she matches the West Indiaman and sits below the Brigantine, the lightly-crewed
  prize she now reads as: easiest to take and weakest to board, as a merchant should be. The role
  stays SR_Merchant (role is a separate lever - battle AI, DcShipName pools, pedia Classification);
  only the number moves. maxCrew touches the battle crew cap (BattleSetup.cpp:87-97, x1.5 with
  Triple Hammocks), the fleet capacity (CrewAllocation.cpp:61), the shipwright's crew loss on a
  swap (Shipwright.cpp:459,744), the AI spawn crew (ShipSpawn.cpp:450) and the prize capacity
  (TradeScreen.cpp:1253) - not price (size x 75), the run minimum (TradeScreen.cpp:1274, still 7),
  cargo, speed or guns.

## 2026-12-25: the Galleass's oars - a light-air row speed behind a fuller-complement bar (DC)

- The oars, the deferred half of her design: the note above (the Galleass) left the crew-requirement special case
  to the user and read the PoS no-go zone as "oars move her only where the wind fails her". This is that other
  half - a light-air speed added on top of the sails', fading as the wind freshens, so the oars move her exactly
  where the wind fails her and nowhere the sails do not. Model: additive, `150 * max(0, 16 - wind) / 16`, faded by
  the hull's integrity `* max(0, 100 - hullDamage) / 100`, at both wind-blend sites - the map's MoveShip.cpp:824
  and the battle's BattleCannon.cpp:232 - each placed after the sails'-damage reduction (torn sails do not stop the
  oars) and before the wreck checks (a wrecked hull still stops them).
  The two tuning numbers live in DcShips.cpp (s_galleassRowSpeed 150, s_galleassRowWindMax 16) behind
  DcGalleassRowSpeed, one source for both sites. The map recomputes the wind at its site (CalculateWindSpeed; the
  position is unchanged until the move below) and keys on the flagship's type - the fleet sails on the flagship's
  type, as the handling special-case does; the battle keys on the ship and reads g_windSpeed.
- Numbers: a fresh-wind downwind run goes 700 -> ~750, still under the carrack's 800; the calmest battle wind (4)
  gives +112; at wind >= 16 the oars give nothing. The taper is what keeps them honest upwind: they never carry her
  into the PoS -1 no-go zone in a fresh breeze, where she is stopped instead, and directly upwind in battle she
  stays stuck at any wind (the -100 outweighs the +150 they could add at a calm). The hull's damage fades the bonus
  linearly to nothing at the wreck point (hull damage 100, where she is stopped anyway) - a wounded hull rows weaker;
  sail damage leaves it untouched, the oars not caring for torn canvas.
- The crew bar un-defers the special case: the oars are hers only at twice her undamaged minimum crew -
  DcGalleassOarCrew, a flat 48 (her base of 12, doubled by the crew requirement's x2 to 24, doubled again for the
  oars), not scaled by damage or difficulty, so one complement rows her on the map and in battle alike. Below 48
  she is all sail. The half-speed-below-minimum is the existing GF_ShortOfCrew (MoveShip.cpp:772, flagship-only,
  map-only) and is untouched; battle has no crew speed penalty, so there the gate simply withholds the oars. The
  map gate keys on the flagship's crewCount, so the whole fleet rows exactly when the flagship's oar crews are
  manned; the battle gate on each ship's own. Auto-allocation dumps all spare crew on the flagship
  (CrewAllocation.cpp:112), so a solo galleass rows automatically once the player carries 48+ crew - the oars are
  "surplus crew rows her", no new screen.
- A fuste, a smaller oared ship, is the planned follow-on; DcGalleassOarCrew is galleass-named and would gain a
  sibling, or generalize, when that lands.

## 2026-12-25: the Galleass takes the barque's actor (DC)

- She drew the treasure galleon - no actor of her own, the slot loading treasure_galleon.kfm. The barque's it is
  now: the game's own triple-masted lateen-rigged hull (barque.kfm, barque-lowend.kfm, and barque-battle.kfm for
  the battle deck), the hull behind the coastal barque, barque and ocean barque. A Mediterranean warship in lateen
  canvas reads closer to the Lepanto-era galleasses than the square-rigged treasure galleon did, and referencing
  the game's own asset keeps the public repo free of third-party models - the hookedonpirates barque that started
  this (Lokis's ship_barque) turned out to be a .dds retexture with no .kfm, and a model derived from one would be
  a derivative work anyway. The tartane was considered and dropped: single masted, the pinnace, war-canoe and
  mail-runner hull.
- The change is the slot's load and nothing else. DcShipKind keys the map's draws (SailingRender.cpp, MapShips.cpp's
  GetShipModel), the shipwright's fleet models, the prize, villain and marooner models, the message-box picture and
  the battle's hull model - all clones of the slot - so she is a barque in every one of them. Her scale is keyed on
  her tier, not the model's native size (the map's DcShipTier + 6, battle's ShipModelSize), so she keeps her
  size-8 presence.
- The battle deck model follows her hull: ShipBattleCore.cpp clones g_shipBattleModels by DcSharedShipKind, which
  was the treasure galleon's; the Galleass now takes ST_CoastalBarque's, hull and battle deck paired as a vanilla
  kind pairs them. The deck model carries the D_Crew_ nodes the crew figures land on and the SHA_GunsFore/GunsAft
  broadside animations, so both land on her deck. The Carrack keeps the treasure galleon's overlay, unchanged.
- What stays the treasure galleon's, on purpose: the froth and its scales, the fleet-screen icon, the explosion
  size (her size-8 presence), the deck-crew cap, the prize-screen pose and the shipwright's button - all read
  DcSharedShipKind, and every gameplay table (PoS, speed row, collision, tier, oars, crew bar) keys on her kind or
  type, untouched. Her pedia picture is unchanged for now.

## 2026-12-25: the PvP net foundation (port of DENYHAX's mod, branch `pvp`)

- The foundation of battle-only PvP, ported natively from DENYHAX's sidmeierspirates-pvp (MIT; attribution in
  every file header; the extraction notes are docs/prior/pvp_notes.md). Ours-to-ours only, not wire-compatible
  with the mod. Scope settled with the user: the session - host/join, handshake, STATUS/ping, LEAVE, LAN
  discovery - and nothing that touches the GPU. The battle and duel chunks come after; the wire format for them
  is already in NetProto.h so they need no format revision. Branch `pvp` off `ultimate` at f8cef0c7; committed
  106b73af, compile-checked on the Android build only.
- What disappears in the port: the mod's whole hook machinery (signature resolver, Steam shim, IAT/inline hooks,
  the version.dll proxy) - we own every function, so there is nothing to hook. Its net_thread on its own thread
  behind a CRITICAL_SECTION, with the menu's commands queued between the threads, becomes one Net_SessionTick on
  the game thread: no locks, no command queue, the Net_Cmd* calls act at once. Its timings are kept (JOIN every
  500 ms with a 10 s timeout, STATUS every 250 ms, peer-lost after 6 s, discovery every 1 s with a 3.5 s expiry,
  LEAVE sent three times, port 27960).
- What is dropped on purpose, each noted in the code: the STUN public-IP probe (LAN-first; a public match is a
  later decision), pvp.ini persistence (settings live where the game's settings live, undecided), the
  window-title updates (no title churn), the text_sha compatibility hash (replaced by NET_PROTO_VERSION 1; a
  mismatch is refused with REJ_VERSION - ours is ours-to-ours, there is nothing to interoperate with), and the
  SIO_UDP_CONNRESET ioctl (these sockets are never connect()ed, so it cannot fire there). The mod passed socket
  error codes to its events; ours name the port instead.
- The wire format is complete now: all sixteen packet types as packed structs in NetProto.h, sizes pinned by
  static_asserts - in NetSession.cpp, not the header, because the header is included by builds that never compile
  the net code and cl 13.10 has no static_assert. The plain C types (unsigned char/short/int) follow the tree's
  habit of no <stdint.h> anywhere in src/. NetSession handles handshake/STATUS/LEAVE/discovery and ignores the
  battle packets in its switch default; the STATE/FIRE/BOARD/DUEL* structs mirror the mod's fields.
- Platform split, settled by reading the tree rather than guessing: _WIN32 is MSVC-only (the non-Windows builds
  define WIN32/_WINDOWS/PIRATES_LINUX/PIRATES_ANDROID/PIRATES_MACOS but not _WIN32; precedent WinMain.cpp:1918).
  NetSock.cpp is `#if defined(_WIN32)`: Windows takes winsock2.h, then ws2tcpip.h, then windows.h - the one safe
  order, windows.h first would pull the old winsock.h - and POSIX takes sys/socket.h and friends directly. No
  winshim socket layer is needed: the Android force-include chain (pirates_android.h -> pirates_linux.h -> Wine's
  winbase.h) never pulls Wine's winsock.h, so the two worlds' declarations never meet in one translation unit.
  NetSocket is a pointer-sized integer (fits Winsock's SOCKET and a POSIX int on x86 and x64; invalid is all-ones
  on both); the sockets are never connect()ed, and a zeroed handle is a valid socket number on POSIX, so every
  entry point goes through net_ensure_init() rather than relying on zero-initialisation.
- The subsystem gates on PIRATES_PVP, as the Director's Cut gates on PIRATES_DC: whole files after their own
  header include, so the matching build (cl 13.10) and the gate - which never define it - compile them to empty
  translation units. The modern configs define it (pirates.vcxproj's modern PreprocessorDefinitions,
  linux/common.cmake for Linux/Android/macOS), and ws2_32.lib joins the modern link line only; the matching
  config needs no socket library because it links no socket symbols. Nothing calls the session yet, so it is
  dormant everywhere it builds; the menu chunk is the first caller.
- Compile status: the Android build (the only full build on this machine) passes with the POSIX branch - the two
  net objects carry the real symbols, and the unity TU (NetSession.cpp + NetSock.cpp, one directory each) has no
  static-name collisions. The Windows branch is not compile-verifiable here (no MSVC, no mingw); it rests on
  careful reading - the winsock2 include order, the int* vs socklen_t* recvfrom lengths per branch, the u_long
  for ioctlsocket, and (int) casts where sizeof meets an int parameter (the tree's own precedent,
  DcVillains.cpp:332). The first Windows build is the real test of that branch.
- Later chunks, in order, each its own commit: the PvP menu (host/join/discovery list, the NetView copy-out,
  Net_SessionInit/Shutdown at game init/exit), the battle chunk (the puppet ship's STATE at 20 Hz, FIRE for the
  effects, the host's armed match in STATUS), the boarding verdict, the duel lockstep (the DUEL* packets and
  s_duelOn from the duel setting), and ABORT for when the two ships get too far apart.

## 2026-12-26: the first callers - the session lifecycle and the PvP menu (branch `pvp`)

- The session is no longer dormant. The lifecycle: Net_SessionInit() after LoadConfigFile in WinMain (Winsock up
  before the first host or join pays for it), Net_SessionShutdown() at the top of ShutdownEngine - which covers
  both exit paths, the normal one and the early g_bQuitting one - and Net_SessionTick() at the top of
  RenderFrame. RenderFrame is the one funnel every loop draws through (the menu, the overworld, the pause screens,
  battle, every message box), so one call drives the session everywhere, and the session's timings - the 500 ms
  join retries, the 250 ms STATUS, the 6 s peer loss, the 1 s discovery broadcasts - ride the frame clock the way
  the mod's 5 ms net_thread did.
- The menu: "Play PvP" in the main menu, after "Load A Game" so the command-line load stays choice 1. Every piece
  of it gates on PIRATES_PVP like the rest of the subsystem - the text line, the s_mainMenuActions entry, the
  switch case. src/menu/PvpMenu.cpp/.h is the lobby: a ShowMessageBox over pauseMenuBG, rebuilt from Net_GetView
  each pass, with one option set per session mode - idle offers host/join/back; hosting shows the port and the
  LAN addresses with cancel/back; joining shows the address with cancel/back; connected shows the peer's name,
  flag, address, ping and where they are, with leave/back. The join sub-screen lists what LAN discovery has found
  as options, then "Enter Address Manually", then back.
- The discovery list is a snapshot: found[] expires 3.5 s after the last announce, and ShowMessageBox's text is
  set once per pass, so the list shows what was found when the screen opened - back out and in again to refresh.
  Joining a stale address just times out after 10 s with "No answer from ...", which is clear enough.
- The address field follows menu/NewGame.cpp's EnterShipName (the picture behind, the dialog frame, the cursor's
  blink, the wait-for-a-key loop - GetRawInput does not block): it takes letters, digits, dots and colons, and
  shrinks to fit as it grows the way EnterPlayerName's name does. NamePicker stays away - its grid has no cells
  for the dots and colons an address needs - under a TextEntryScope, so the on-screen keyboard runs where there
  is one (the tablet types addresses through it) and typed keys do not make the pad the device in use. Escape
  cancels; an empty Enter beeps and stays open, as the signup sheet's does.
- Network strings go in only as %s arguments, never as a format: a peer's name could hold a '%', and
  g_textFormatter.SetText and snprintf both take formats. The lobby's text is built with snprintf into a local
  buffer and handed to SetText as "%s".
- Identity syncs at the door: Net_CmdSetName from g_playerName (the config's MyName; the session keeps "Captain"
  when it is empty), Net_CmdSetFlag from g_player.allegiance - the wire's flags are the four seafaring nations,
  0..4, so Indian, Jesuit, Venice and none sail under the pirate flag - and Net_CmdSetCharacterId from
  g_player.appearance; NewGame.cpp syncs the character as the signup sheet cycles it, and this catches a loaded
  career's too. Net_SetWhere(NET_WHERE_PVP_MENU) while the screen is open and NET_WHERE_MENU when it closes;
  discovery on while open, off when it closes - discOn only drives our own broadcasts, so a host left running
  still answers joins.
- The session outlives the screen: back while hosting or connected leaves it running (STATUS keeps flowing, the
  peer sees us "at the main menu"), and re-entering the lobby finds it; leave ends it. The battle chunk will set
  NET_WHERE_BATTLE and the STATUS inBattle flag from the battle's own state.
- Compile status: the Android build passes both ways - with PIRATES_PVP (the lobby and its callers) and without
  it (PvpMenu.cpp an empty translation unit, the menu's eighth line gone; checked by dropping the define from
  linux/common.cmake for one build and reverting it). That also settles the foundation entry's flagged-unverified
  half: the gate holds in both directions now. The Windows branch of the menu code rests on the same reading
  argument as the foundation's - no MSVC on this machine.
- Next, the battle chunk, in the foundation entry's order. Two things it needs that the session does not have
  yet: a host-side arm-match command (nothing sets s_net.armed - STATUS echoes it to the guest, but no code
  starts a match), and the guest acting on a new armed.id. Then the puppet ship: the peer's STATE at 20 Hz read
  into the battle's ship record, FIRE for the effects, ABORT when the ships get too far apart or a side leaves.
- One correction to docs/features/multiplayer.md, flagged rather than edited: its Phase 1 task 3 says player
  position sync is "already in STATUS packet" - it is not. NetPktStatus carries no position; overworld flagship
  presence, the top pirates list and the rumors all wait on a position sync the wire format does not have yet,
  and those are Phase 3's own work. The menu chunk is what Phase 1's battle PvP hangs on, and it is in.

## 2026-12-26: the session's battle plumbing - armed matches and STATE/FIRE/ABORT (branch `pvp`)

- The session now carries the battle chunk's packets, so the chunk itself is pure battle logic. The host arms a
  match - Net_CmdArmMatch(seed, difficulty): an id from the session's counter (0 skipped, the wire's 0 means none),
  the seed and the game's eDifficulty (0..4, not the mod's three), and the host's mirror flag - and STATUS goes out
  at once rather than on the 250 ms tick, the guest waiting to start. The guest polls Net_GetArmedId and acts on a
  new id; the peer going
  clears the armed match (net_reset_peer), as it clears the battle's receive side with it.
- The damage model, settled here because the mod never mapped it (its hit resolution is one of the two things its
  notes say were never resolved, docs/prior/pvp_notes.md:35): **owner-authoritative**. Each side owns its own
  flagship: it sends that ship's state at 20 Hz (Net_SendState, throttled inside the session), hull, sail, crew,
  guns, loaded and shot included, and the peer's puppet snaps its damage fields to whatever arrives. The shooter's
  cannonball simulation against the puppet is effects only - muzzle flashes, impacts on the puppet - and never
  writes the puppet's damage. The victim's side resolves the incoming fire: FIRE packets (Net_SendFire, one per
  broadside, carrying the firing ship's state at the shot; Net_ReadPeerFires copies the unread ones out oldest
  first from a 16-deep ring) tell the victim's battle that a broadside was started and from where, and the victim's
  own cannonball physics resolves the hits against its own ship. So a ship's hull is decided on exactly one machine
  - the one that owns it - and the two sides can never disagree about it; the mod's per-PC broadside spread
  divergence (docs/prior/pvp_notes.md:42) stops mattering, because each side only ever simulates the broadsides
  fired *at* it, with its own spread, and the shooter sees the result in the owner's next STATE.
- What that costs, said plainly: the shooter does not see its own hits land until the victim's STATE arrives
  (~50 ms plus the ping), and a shot the shooter's simulation shows as a miss can land anyway (the victim's spread
  differs) - the standard state-sync trade, and the one the mod's design implies anyway once its puppet pose comes
  from the network. STATE carries the wind too: the two battles' wind random walks diverge, and the puppet's drift
  between states is read against the sender's wind.
- ABORT is one packet either way (Net_SendAbort; Net_GetPeerAbort is one-shot, reading clears) for the calls the
  mod's hook_AIDecide made - the ships too far apart, the peer leaving mid-battle. The battle chunk ends the battle
  on it with the mod's message; the session never ends a battle by itself, it only reports. inBattleMatch gates the
  three packets both ways - a packet for another match is dropped - and STATUS carries it as the inBattle flag and
  the battleMatch id, so the lobby and the peer's screen can see a battle under way.
- Both gate configurations compile (with and without PIRATES_PVP); the chunk that drives this API - the seeded
  battle setup, the puppet, the FIRE effects, the call-offs - is the next commit.

## 2026-12-26: the battle chunk and the menu's start - seeded setup, the puppet, FIRE/ABORT (branch `pvp`)

- The battle itself is in. DoPvpBattle(matchId, seed, difficulty) (battle/ShipBattleCore.cpp) runs
  DoShipBattleCore(0) under the armed match: it sets g_bPvpBattle and g_pvpMatchSeed, puts the session in
  battle (Net_CmdSetInBattle, NET_WHERE_BATTLE), and on the way out sends the ABORT, takes this side out of
  battle, disarms (host only, a no-op on the guest) and returns to NET_WHERE_PVP_MENU. The menu's host path
  (PvpMenu.cpp): Start Battle on the connected lobby asks the simulator's own three-option difficulty question
  (Argh! / Aaargh!! / Aaaaaaaaaargh!, 0..2), arms the match with a seed from the clock, and runs it. The guest's
  connected lobby spins on the armed match instead: the box times out every 250 ms - a STATUS's period, and
  ShowMessageBox ticks the session through RenderFrame - so the loop can check between draws, and it runs
  DoPvpBattle when Net_GetArmedId shows an id it has not played yet (the guest's armed copy is overwritten by
  every STATUS, so it tracks the last id it acted on). DoPvpBattle disarms on the way out, so the match is
  spent and the next arm is a new id for both sides.
- The setup is seeded and identical on both sides: srand(g_pvpMatchSeed) after BeginBattleScene - which reseeds
  for its own models - and before the battle's first draw, so the enemy type roll, the nation, the crew and the
  extra-crew draw are the same numbers on both PCs. The puppet's cosmetic fields are overwritten after those
  draws, keeping the rand stream in step: Phase 1 mirrors the enemy to the player's sloop, under the peer's flag
  (the enemy's real ship type and the peer's nation need a pre-battle handshake - a later chunk). What the
  gameplay draws after the setup diverges, and the STATE packets settle it.
- The puppet (side 1) is driven by the peer's STATE, not the ship AI: RunBattleShipAI is skipped for it,
  MoveBattleShip dead-reckons it from the peer's last state (helm, turn, speed), and the frame's puppet-apply
  closes the drift - position and heading lerp a quarter of the gap a frame, snapping past 50000 units (a rejoin,
  or the two coming apart) - while the damage fields (hull, sail, crew, guns, loaded, shot) snap straight to what
  the peer's PC owns. The puppet's local hull step-up and the difficulty speed scaling are skipped for it, and its
  hull and sails show the damage the STATE carries. The wind rides the STATE too but is not applied to the puppet
  tonight: the two battles' wind random walks diverge, and the 20 Hz snap corrects the drift (a later chunk reads
  the puppet's drift against the sender's wind properly).
- The damage model runs as the plumbing entry settled it: the player's own shots are effects only against the
  puppet - the hit block's damage switch is skipped for side 0 under g_bPvpBattle, so the shooter's cannonballs
  flash and impact but never write the puppet's hull - and FireCannon sends the player's started broadsides
  (firstShot) as FIRE packets. The peer's broadsides arrive as FIRE packets; the battle spawns them from the
  puppet (FireCannon(1, 0, -1, -1), which auto-targets this side's ship) and resolves the hits against it, so the
  victim decides its own damage and its STATE carries the result home. A ship's hull is decided on exactly one
  machine - the one that owns it.
- The battle ends on the peer's ABORT (the mod's message), on the peer's state going stale past 4 s (they froze
  or went away without leaving; the session would drop them at 6 s, which would leave the battle hanging over a
  puppet stuck where it was), or on a sinking. No play-again question and no boarding melee in PvP: the ships
  collide and part (the boarding counter never starts, so the capture and its own play-again dialog are
  unreachable), BEC_PlayAgain is never set, and the battle's loop runs once. Both gate configurations compile.
- Where the branches stand: `ultimate` @ 5a118805 (the Director's Cut's Galleass oars back to 150) and `pvp` @
  7aaab8d0 diverged at 581af39e; the merge is the user's call and was not made overnight. The Windows branch of
  the net and menu code is not compile-verifiable here (no MSVC on this machine); the first Windows build is the
  real test, as with the menu chunk.
- To test: two instances on one machine - host one, join the other to 127.0.0.1:27960 (LAN discovery finds it on
  the same subnet, or the address is typed by hand). Cross-subnet - Windows and the tablet on different subnets -
  needs the address typed by hand, because discovery is a same-subnet broadcast; on the tablet that runs through
  the on-screen keyboard (TextEntryScope), which is the pad-only gap, and a WireGuard route between the two is
  the plan for it.
- Later chunks, flagged here so they are not lost: the enemy's real ship type and the peer's nation (a
  pre-battle handshake; Phase 1 mirrors the sloop); the winner's victory screen on the peer - today the ABORT's
  "opponent has left" stands in for it, and which message a side sees, the sinking's or the ABORT's, is a race on
  the wire; the salvo size - one FIRE packet per broadside, so the victim spawns one cannonball per incoming
  broadside, and salvos land small but symmetric; and the narrow race where the guest's session drops between the
  host's arm and the guest's spin, leaving the host's puppet stateless - its battle would hang, and the 4 s stale
  check does not cover "no state ever".

## 2026-12-26: the Windows test - the lobby's text fix, two net bugs, Escape in a net battle (branch `pvp`)

- The lobby text, corrected: the entry above says the lobby's built text was "handed to SetText as \"%s\"". It was
  not, and SetText could not have done that: g_textFormatter.SetText is the game's own formatter, not printf - its
  format uses @ tokens, and a coincidental "%s" came out literally on screen, which the first headless Windows run
  showed. RunPvpMenu now copies the built text straight into g_strBuffer (strncpy plus the terminator) and measures
  it with MeasureTextScaled. The peer-name rule still holds for snprintf; nothing peer-supplied reaches a format
  string.
- Arm/disarm while connected: Net_CmdArmMatch and Net_CmdDisarmMatch were checking for NET_MODE_HOSTING, but the
  menu calls them once the guest is connected (NET_MODE_CONNECTED, peer present). The box now also refreshes while
  waiting: hosting, joining, a connected guest waiting for the arm, and the join list while it is empty each spin
  with a 250 ms timeout (the status period) so the loop can see a login, the ping or a new armed id; the connected
  host's box freezes once ping reads so its highlight persists. All the lobby boxes pass defaultOption -1.
- The packet receive timeout, a real bug the Windows run exposed: Net_SessionTick took t = Net_NowMs() at the top,
  then packet handling stamped s_net.lastRecv = Net_NowMs() later in the same tick. Whenever the clock ticked
  between the two reads, the unsigned t - lastRecv wrapped to ~4 billion and the next check declared "Lost the
  connection" - on the first run it dropped both sides right after the JOIN/WELCOME, and the guest's 500 ms join
  retry reconnected at the 6 s mark. The test is now the signed difference, (int)(t - s_net.lastRecv) > 6000, the
  same wrap-safe style Net_GetPeerState uses.
- Escape in a PvP battle no longer opens the System Options pause menu: that menu blocks the battle loop, so this
  side stops sending STATE and the peer's 4 s stale check calls the match off, and its Abandon/Quit Game entries
  return past DoPvpBattle's ABORT and disarm. Escape in a net battle now sets BEC_Quit and leaves through
  DoPvpBattle - ABORT to the peer, disarm, back to the PvP lobby. Single-player is unchanged.
- A rematch in the same session read the previous battle's STATE: Net_CmdSetInBattle(non-zero) now clears the
  battle receive side (peerStateAt, the fire ring, peerAbortMatch, the 20 Hz state throttle). Without that the
  first frame of battle 2 had an age of 4-7 s and both sides got "Your opponent has gone away." at once.
- The Windows test itself: `python build.py --dev -p x64` on .16, two instances in build\pvp\{host,guest}
  launched detached via WMI (/headlesstest /script=host.txt|guest.txt, 6 s stagger). Walked the whole loop:
  host Host A Game (hosting box refreshes, reports both LAN addresses) -> guest Play PvP -> Join A Game (LAN
  discovery lists Incognito) -> pick host -> connected (ping 0-1 ms, host box freezes) -> host Start Battle ->
  Argh! -> arm id 1 seed 33062 -> both sides enter the same seeded battle (Pirate Sloop 12 guns, crew 83 vs
  Spanish Sloop, the mirror sloop under the peer's flag) -> state at 20 Hz with puppet ages 2-53 ms and the puppet
  tracking the peer's ship -> host fires twice (FIRE seq 1-4) and guest spawns incoming broadsides on each
  (rxFIRE 1-4) -> host Escape leaves battle 1 (ABORT, disarm id 1, lobby), guest gets "Your opponent has left the
  battle.", Enter returns to lobby -> host starts battle 2 (arm id 2 seed 76558), guest's lobby sees the new id
  and enters on its own -> both sync from frame one, both fire (host tx seq 5-6/rx guest seq 1-2, guest rx seq
  5-6/tx seq 1-2), and the battle kept syncing for another ~3 minutes after the script ended. Build output
  pirates64.exe + pdb copied to both run dirs; the exe is not in the repo.
- Flagged for the user, not changed in the repo: .16 runs headless in session 0 with no logged-in display, so
  stock d3d9 cannot create a device; the two test run dirs carry DXVK 3.2.1 plus dxvk.conf with
  d3d9.enumerateByDisplays = False (test-only). The retail game on .16 would hit the same wall with no logged-in
  display. A key pressed near a 250 ms spin timeout can be lost because ShowMessageBox calls FlushInput on entry
  and exit - the test scripts avoid keys while the box spins; holding the highlight across spins would be a later
  menu fix. The guest keeps LAN discovery broadcasting while connected and in battle (four DISCOVERs a second reach
  the host); harmless noise, but Net_CmdSetDiscovery(false) on joining would stop it. The victory/winner screen is
  still the ABORT's "opponent has left" on the peer, as the previous entry flagged; Escape exercises that path.
- Both gate configurations still compile the same way; the Windows DIAG logging used for this run is local-only
  and uncommitted (src/core/Remarks.cpp, CityEconomy.cpp, MainMenu.cpp, PvpMenu.cpp, NetSession.cpp,
  ShipBattleCore.cpp, BattleCannon.cpp, HeadlessScript.cpp, WinMain.cpp).

## 2026-12-26: Phase 2's first chunk - the character created in the PvP lobby (branch `pvp`)

- The lobby's idle screen gains Create Character (option 2: Host / Join / Create Character / Back). The name is
  typed like the signup sheet's - prefilled with the session's name, letters, digits and spaces, the empty Enter
  beeping and staying - and then a cycler picks the character (Left/Right, the signup sheet's pool,
  game/PlayerAppearance.h) and the nation (Up/Down, the wire's five flags). Enter accepts, Backspace retypes the
  name, Escape backs out without touching what the session sends. The accept writes the session's identity - the
  name, flag and characterId JOIN/WELCOME and STATUS already carry - and PvpSyncIdentity prefers it over the
  career's and the config's. The peer's connected box now shows their Character line beside Flag and Player; the
  battle's enemy nation follows the flag as it always did. The pick lives as long as the process: nothing saves it
  yet, and the career keeps its own ship, skills and save - this is who the session says the player is.
- PvpEnterAddress generalised to PvpEnterText (prompt, the address's dots and colons or a name's spaces, a
  prefill): the address field is the one caller's old shape. The cycler's box is drawn by hand over the menu's
  picture - ShowMessageBox cannot see the arrow keys - sized to its widest line and shrinking to fit, the address
  field's way; the lobby's box itself is untouched.
- The Windows test (run6b, two instances on .16 as before): the host created Blackbeard/English (DIAG
  `PvpMenu created name=Incognito character=1 flag=1`), hosted; the guest typed onto its prefilled name, created
  Bart Roberts/Pirate (`character=2 flag=4`), joined from the LAN list. The host's box read
  `Player: Incognitoxx / Character: Bart Roberts / Flag: Pirate`, the guest's `Player: Incognito /
  Character: Blackbeard / Flag: English`, ping 0 ms, STATUS steady. The clean copy (no DIAG) builds on .16 with
  zero errors; the file is PIRATES_PVP-only, so the without-the-define gate is unchanged.
- A test-harness quirk the run exposed, flagged not fixed: a script's character key types twice on Windows.
  HeadlessScript posts WM_CHAR itself and the game's message loop's TranslateMessage makes one from the
  WM_KEYDOWN too, so `key x` arrived as "xx" (the guest's name shows it). Linux/macOS post the pair in one step
  for the same reason (the SDL host runs no TranslateMessage). Either branch could stop posting the character and
  let the other side make it; that is HeadlessScript's business, not the menu's.
- What Phase 2 still owes, per docs/features/multiplayer.md: the per-player refactor of g_player (the big one),
  the created identity's persistence, and the remote character actually drawn - the duel's opponent and the
  overworld's flagship rider, which land with the boarding duel and Phase 3. The wire already carries everything
  this chunk sends.

## 2026-12-26: Phase 2's second chunk - the host's character roster (branch `pvp`)

- The host is the save authority for the characters on it (docs/features/multiplayer.md): a roster in
  PvpRoster.ini beside the saves - never a career save, so joining never touches the client's own single-player
  data - holds the saved characters, keyed by the device token in PvpDevice.ini. The token is 16 hex digits, made
  on first run from a local xorshift seeded by the clock and the tick count - deliberately not rand(): the token
  is made lazily, possibly mid-game, and the game's RNG must not move under it. It is a LAN bearer token, not a
  credential (the user's own caveat when this was designed): anyone holding the file plays the character.
- The wire (NET_PROTO_VERSION 2, a mismatch refused with REJ_VERSION): JOIN carries the token, the flag and
  `created`; WELCOME carries the assigned identity back. A token that matches a slot loads it as itself - the
  host's save is the authority - unless the joiner made its character this session (`created`), when the joiner's
  identity takes the slot; a token with no slot is made from what the joiner brought. The guest applies the
  assignment over what it sent, and the lobby syncs its copy of the identity from the view; the host's view of the
  peer is the assigned identity too, since STATUS carries no character id and JOIN is the only place it could be
  set. The roster's list and empty-slot selection is the follow-up chunk - a first-time joiner auto-creates its
  slot from JOIN until then.
- The unity build bit twice here, both found by the .16 build and both fixed. NetRoster.cpp's ini chain pulls
  game/GameTypes.h and its <windows.h> in, and the unity build merges it into the net translation unit ahead of
  NetSession.cpp - so winsock's BSD-compat macros (WinSock2.h's `s_net = S_un.S_un_b.s_b1`, plus s_host/s_impno/
  s_lh) reached the session's `s_net` variable before it compiled and clobbered it. The earlier TU only worked
  because NetSession.cpp compiled before anything pulled winsock in; winsock2.h itself defines the macros, so
  include order was never the fix - NetSession.cpp now undefs them, and NetRoster.cpp takes winsock2.h before any
  windows.h so the old winsock.h does not collide with NetSock.cpp's winsock2.h further down the TU. And
  IniFile::PutInt/SetInt take `const int*`, not values.
- The Windows test (run7, two phases on .16, My Games\{host,guest} fresh): phase 1 - the guest created Bart
  Roberts/Pirate (`Incognitoxx`), joined; the host's DIAG read `roster slot=0 ... created=1`, PvpRoster.ini was
  written (Count=1, Token0=b568d7ad3b0f8535, Name0=Incognitoxx, Character0=2, Flag0=4) and the guest's
  PvpDevice.ini carried the same token; the host's box read `Player: Incognitoxx / Character: Bart Roberts /
  Flag: Pirate`. Phase 2 - both restarted; the host hosted directly (no creation) and the guest joined directly
  (no creation); the host's DIAG read `got JOIN name=Incognito` then `roster slot=0 name=Incognitoxx char=2
  flag=4 created=0` - the saved slot kept - and the guest's read `welcome assigned` and `PvpMenu identity
  assigned name=Incognitoxx char=2 flag=4`; the host's box again showed the saved character. A returning player
  is loaded as themselves, which is what the previous entry's "the created identity's persistence" owed.
- A harness quirk the first phase-2 attempt exposed: the lobby has no initial highlight, so the first `down` is
  option 0 (Host A Game) - one down tried to host on the port the host already held and never reached Join; Join
  takes two downs (that attempt sat in the lobby the whole run). Same family as the previous entry's highlight
  notes.
- The clean copy (no DIAG) builds on .16 with zero errors; the .16 DIAG edits were restored after. The Windows
  DIAG logging stays local-only and uncommitted on both machines (the same nine files as the previous entry).
- What Phase 2 still owes: the roster's list/selection screen (the follow-up chunk), the per-player refactor of
  g_player (the big one), the host's own created identity persisting (the roster keys joiners; the host's
  character is still process-scoped - it never sends a JOIN, so it never makes a PvpDevice.ini), and the remote
  character actually drawn - the duel's opponent and the overworld's flagship rider. The deferred pre-battle
  handshake (the peer's real ship type and nation) is still deferred.

## 2026-12-26: Phase 2's third chunk - the roster's list and selection (branch `pvp`)

- The guest-side half of the roster (docs/features/multiplayer.md): when a joiner's device token matches no slot
  and it made no character this session, the host offers its roster instead of auto-creating, and the joiner
  picks - a saved character to take over, a new one while a slot is free, or back. The trigger is token-miss +
  created=0 only; a token that hit, or a joiner that created a character, is still assigned without being asked.
- Wire version 3: PKT_ROSTER (host->guest: the count, the free count, and 8 x 27-byte entries - name, character
  id, flag, and a runtime-only inUse that is never true at a join) and PKT_CHOOSE (guest->host: the slot, -1 to
  make a new character from the identity the joiner kept in JOIN). NET_ROSTER_MAX moves to NetProto.h so both
  sides share it; NetRosterEntry/NetPktRoster/NetPktChoose carry static_asserts (27/240/20 bytes) and the
  600-byte receive buffer still fits the ROSTER.
- A take-over plays the slot's identity but does not re-key the slot - the slot stays under its original token, so
  this is per-session play, not ownership theft; a returning player's device still loads it. Making a new
  character is the exception: Net_RosterAssign re-keys the pending joiner's token onto the new slot, so the next
  join with that token loads it. The host's view of the peer (peerName/peerCharacterId/peerFlag) is set from the
  assigned identity - the same thing WELCOME carries - through a net_welcome helper the auto-assign and
  pick-resolve paths share, so the host's lobby shows the player as the character it plays; the slot's in-use
  bookkeeping stays with the caller.
- Reliability rides the join's own shape. While the guest browses (chooseSlot still -2), its 500 ms JOIN re-send
  keeps going out, which re-offers the roster, keeps the host's wait alive, and resets joinStarted so browsing
  never trips the join's own timeout. Once a slot is picked, CHOOSE retransmits about every 500 ms with its own
  10 s deadline, and the host, which has heard nothing for 15 s, drops the pending joiner (net_reset_peer) and
  goes back to waiting. Back or Cancel on the pick sends LEAVE - net_do_leave now covers the JOINING+selecting
  state - so the host's wait ends at once instead of running out the deadline.
- The host counts the pending joiner as its peer: a host awaiting a choice treats the joiner's keepalive JOIN as
  from the peer (fromPeer), so it refreshes the wait rather than resetting the peer, and it hears the CHOOSE.
  Without this every keepalive JOIN reset the pending selection and the CHOOSE never arrived.
- run8 -> run9: the pick's box must not spin while the player browses. ShowMessageBox rebuilds its text on every
  spin iteration, and the rebuild takes the highlight away - a 250 ms spin cycle orphaned the down and landed the
  enter on a box with nothing selected (run8: the enter came back MBR_CANCELLED, the handler read it as Back, and
  the joiner left with LEAVE). The join list already avoids this by staying put once the games are found; the
  pick does the same now - it spins only while waiting on the host (before the roster arrives, and after the pick
  while the answer is on its way) and stays put while the player chooses. A spin=1 pass line during CHOOSE looked
  like a contradiction until it read as what it was: a state=LOBBY pass from before the roster arrived - the
  first spin, which is correct.
- Verified in run9 on .16: a guest with a fresh device token (PvpDevice.ini deleted) joins a host holding one
  saved character (slot 0: Incognitoxx/Bart Roberts/Pirate). The host's DIAG read `got JOIN fromPeer=0` ->
  `offered roster`, then the keepalive JOINs as `fromPeer=1` (refresh, not reset), then `choose slot=0 chosen=0
  name=Incognitoxx char=2 flag=4`, then `peer connected`. The guest's box showed the pick (Incognitoxx (Bart
  Roberts, Pirate) / New Character / Back), its down+enter landed on the stationary box, and after the WELCOME
  both lobbies agreed: the guest saw "You joined Incognito's game", the host saw "Incognitoxx joined your game /
  Bart Roberts / Pirate", with the ping flowing and Start Battle offered. The clean copy (no DIAG) builds on .16
  with zero errors.
- Phase 2 still owes: the per-player refactor of g_player (the big one), the remote character actually drawn (the
  duel's opponent and the overworld's flagship rider), and the deferred pre-battle handshake (the peer's real ship
  type and nation). The host's own created identity still does not persist - the roster keys joiners, and the
  host's character is process-scoped (it never sends a JOIN, so it never makes a PvpDevice.ini); run9's guest box
  showed the host's default identity until it creates one.

## 2026-12-26: the Galleass's downwind band eased - the heavy warships' top, no frigate pace (DC)

- The Galleass's 146-191 degree band (PoS columns 7-9) came in at a frigate's 7, the one sail stat she shared
  with the Sol's row. The user, playing her, asked whether she should sit more with the brig line downwind and
  have a profile of her own. Yes: columns 7-9 eased 7 -> 6 (GameGlobals.cpp), so her top is now the heavy
  warships' 6 everywhere and her only sail edge over the War Galleon's row is the 56-degree column (3 against
  its 2). What the ease removes is the overshoot: at a calm downwind she was 700 sail + 150 oars = 850, the
  fastest hull on the map (the Carrack's 800 top); she is now 750, and a fresh-wind downwind run goes ~650
  rather than ~750. The oars' side is untouched (s_galleassRowSpeed 150, DcGalleassRowSpeed): the battle's
  calmest wind (4) still adds +112 to whatever the sails give, so her speed in light air is the oars', and
  under sail she is what she reads as - the widest-turning, slowest-accelerating hull of the warships, a gun
  platform (36) and a crew (280) that rows where the wind fails her. The history in her own pedia ("too slow
  to keep the line of battle") finally matches how she sails.
- Her pedia entry follows: the "runs with the frigate's own pace" clause is gone ("downwind she is no faster
  than the great galleons"), regenerated through tools/assets/mkopedidc.py and pushed to the test install's
  custom\. The stat block (Speed: Medium, Turning Radius: Wide) is unchanged and still reads true: Medium's
  peers (the brig line) are 600 broad, exactly her top now; Wide's warship peers run handling 7-8, her 9 the
  heaviest of any warship, and the Large Fluyt (9) is the Wide precedent.

## 2026-12-26: the Galleass's row turned lateen - the only rig-accurate ship on the table (DC)

- With the table's other rows left as they are, the Galleass's row took the lateen shape the user asked to try:
  { -1,-1, 2,4,5,6,6,5,5,5 } (GameGlobals.cpp). She points higher than the eased square-shaped row - the 34 and
  56 degree columns go 1,3 -> 2,4, the lateen point - and runs the weaker for it, the 146-191 band going 6 -> 5.
  Her peak stays 6 on the beam, the same place the barque's peaks, and she draws the barque's hull, so her curve
  is the barque's shape scaled for a size-8 battery: a Mediterranean lateen rig's trade, strong through the beat
  and beam, weakest on the run. What she gives up downwind: in fresh breeze on the run she is ~550 with the
  small oar bonus, the slowest heavy warship there - defensible as the lateen weakness and the battery's role,
  and the user chose it with that cost in front of him. Upwind she gains only in the 34-79 band in moderate
  wind; directly upwind the no-go zone stops her regardless, and in light air the oars already dominate, so her
  "rows where the wind fails her" identity is untouched. She is the only rig-accurate hull on the table - the
  other rows model role and hull family, not rig (the square frigate beats the lateen barque downwind, 7 against
  5) - a lone exception, tried at the user's request. Her pedia needed no change: "directly upwind she is
  stopped" and "downwind she is no faster than the great galleons" both still read true at 5 against their 6.

## 2026-12-26: the Galleass's oars toned to 100 - the light-air advantage, not a sprint (DC)

- s_galleassRowSpeed 150 -> 100 (DcShips.cpp). The user, playing her after the lateen row, found she does
  especially well in the angles others do poorly in and becomes unstoppable once she gets control of the
  positioning; the map's wind scaling is half of why (MoveShip.cpp's handling formula cuts her sail speed in
  light air while the oars' bonus is a fixed additive). At 150 the oars were loud in that gap: +112 at the
  battle's calmest wind (4), +150 in a dead calm, which put a dead-calm run at 750 and a light-air beam reach
  well past her station. At 100: +75 at battle wind 4, +50 at wind 8, and a dead-calm run of 500 + 100 = 600,
  exactly the brig line's top and never past it. She still moves where the wind fails her - the identity - but
  the oars are an advantage and not a sprint. The taper (s_galleassRowWindMax 16) and the hull-damage fade are
  untouched. Her pedia quotes no numbers and needed no change. Against the barque whose hull she draws, her row
  is now the barque's exactly except the 56 and 79 degree columns (4,5 against its 3,4); if she still reads as
  dominant on position, the next dial is the 79 column down to the barque's 4, to be judged after feeling 100.

## 2026-12-26: the Galleass's oars settled at 125 - the tack floor (DC)

- s_galleassRowSpeed 100 -> 125 (DcShips.cpp), between the 150 that read as too much and the 100 that read as
  underwhelming. The user's sharpest observation drove it: the moment the oars matter most is turning over into
  the wind. In battle the oars are added after the turn's speed penalty and the damage scaling (BattleCannon.cpp),
  so they are a floor exactly when the turn has bled her; on the map her handling 9 is the slowest acceleration of
  any warship (MoveShip.cpp's change/handling/6), so she is the last hull to recover a maneuver's speed - the oars
  are her recovery. And through the no-go the sail term is negative (-100): at 150 the oars' +112 made the tack a
  punch-through, at 100 the +75 left her net-negative and stalling in the no-go to restart from the slowest
  acceleration afloat. A too-weak oar value does not just slow her in light air, it makes her headline maneuver
  feel broken. At 125: +94 at the battle's calmest wind, +125 dead calm, the dead-calm beam reach (339) ties the
  pinnace's (343) without beating it - the one dominance 150 had - and directly upwind in a dead calm she makes
  +25, a quarter knot, stopped for any honest reading of her pedia's "directly upwind she is stopped, oars or no
  oars" (at 150 that was +50, half a knot of headway into the wind, the one place the prose went false). The
  practical deltas between the three values are small in absolute terms - 50 * (16 - wind)/16, at most half a
  knot, nothing in a fresh breeze - but they concentrate exactly where she lives: the turns, the no-go, the
  light air.

## 2026-12-26: the Galleass's oars back to 150 - the tack wants them (DC)

- s_galleassRowSpeed 125 -> 150 (DcShips.cpp), after feeling 100 and 125 on the tablet. The user's verdict: the
  moment the oars earn their place is turning over into the wind, and that wants the full 150. The reasoning held
  up through the tuning - the oars are added after the turn's speed penalty and the damage scaling, so they are a
  floor exactly when a turn has bled her, and through the no-go the sail term is negative (-100) so the oars are
  what carries her through the tack instead of stalling her to restart from the slowest acceleration afloat. At
  125 the tack still punched but read soft; at 150 it reads right. The costs are known and accepted: a dead-calm
  beam reach (364) edges the pinnace's (343) by a fifth of a knot, and directly upwind in a dead calm the oars'
  +150 against the sail's -100 leaves her making half a knot of headway into the wind - the one place her pedia's
  "directly upwind she is stopped, oars or no oars" is no longer literally true, a quarter knot at the battle's
  calmest wind (4), where the oars give +112 against the -100. Half a knot is stopped for any honest reading, but
  the prose now overstates the stop by that much; flagged to the user, who may soften "is stopped" to "all but
  stopped" or leave it. The lateen row and everything else are unchanged.
