# Phase 0 – Foundation (install, 2.6 fix, 4GB, hook DLL, engine probe) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A pass-through 32-bit `ddraw.dll` (g2hook) that runs on the 2.6 fix exe with the 4GB flag, installs build-pinned read-only engine hooks, and logs proof that we can reach the *full* scene (all vobs, all lights, camera, sky/time, models) — the data source for every later phase.

**Architecture:** g2hook replaces GOG's `system/ddraw.dll` and forwards every DirectDraw export to the GOG wrapper (renamed `ddraw_gog.dll`), so the game still renders exactly as before. On load it identifies the exe by PE header checksum and, only for 2.6 fix, installs inline jmp hooks (prologue bytes verified first) that sample engine structures and write `gothic_d3d12.log`. Python tools handle exe identification, the 4GB flag and address verification. Phase 1 (separate plan, written from this probe's log) replaces the forwarding with the real D3D7 implementation and the 64-bit renderer.

**Tech Stack:** C++17, MSVC (VS 18 `vcvarsall x86`, Windows SDK 10.0.26100.0), Win32; Python 3 stdlib (`unittest`, `struct`, `zipfile`); batch scripts. Git repo in `gothic_d3d12/`.

**Spec:** `docs/2026-12-08-gothic2-d3d12-renderer-design.md` (§4 constraints, §6.1 hooks, §6.4 4GB patch, §7 phase 0).

## Global Constraints

- Paths: project `C:\Games\GOG Galaxy\Games\Gothic 2 Gold\gothic_d3d12\`; game dir `..\system\`. Installed files: `system\ddraw.dll` (ours), `system\ddraw_gog.dll` (GOG's, renamed), `system\gothic_d3d12.ini`, `system\gothic_d3d12.log` (overwritten per launch).
- Log/ini paths are resolved from the DLL's own module directory, never the current directory.
- Target exe = 2.6 fix: header checksum `0x008A3E89`, or `0x008A3EA9` with the 4GB flag. Any other checksum: no hooks, forwarding only, log `g2hook: unsupported exe checksum 0x........ - pass-through`.
- Backups, made once, never overwritten: `system\Gothic2.exe.v27-backup`, `system\ddraw.dll.gog-backup`, `gothic_d3d12\backups\saves-YYYYMMDD-HHMMSS.zip`.
- Install/uninstall refuse while `Gothic2.exe` runs: `tasklist /FI "IMAGENAME eq Gothic2.exe" | %SystemRoot%\System32\find.exe /I "Gothic2.exe"` (Git's `find` shadows the Windows one).
- Probe is strictly read-only: every engine read is inside `__try/__except`, and pointers are checked with `Readable(p, n)` (VirtualQuery committed, not guard/noaccess). A probe fault logs once and disables that probe item; it never crashes the game.
- Engine addresses come from `reference/GothicMemoryLocations2_6_fix.h` (GD3D11, GPL-3.0): copy **values only** into our own `src/g2_addresses.h`; never copy code.
- Never send input to or focus the game window. The user launches and plays; we read the log afterwards.
- Every ini key added must later appear in the F10 menu (Phase 2); Phase 0 keys: `[Debug] EngineProbe=1`, `[Debug] ProbeEveryFrames=300`.

## Review Focus

1. **GOG Galaxy "verify/repair" restores the 2.7 exe or GOG ddraw.dll** → g2hook must detect the unsupported checksum and pass through cleanly (game still starts); `install.bat` re-checks and tells the user to re-apply 2.6 fix. Test in Task 4 (`test_unsupported_checksum_passthrough`).
2. **Level change, loading a save, new game, returning to main menu** → the probe must not read a world that was disposed: hook `zCWorld::DisposeWorld` and clear the cached world pointer. Test in Task 6 (`test_world_cleared_on_dispose`, simulated).
3. **Game started from GOG Galaxy vs. the desktop shortcut vs. Explorer** (different working directories) → log and ini still land in `system\`. Test in Task 4 (`test_paths_from_module_dir`).
4. **Bad pointer in an engine structure** (half-built vob during load) → probe item disables itself, game keeps running. Test in Task 6 (`test_probe_survives_bad_pointer`).
5. **Running install while the game is open / installing twice** → refuses; second install does not overwrite backups. Test in Task 7 (manual script check, steps listed).

---

### Task 1: Exe identification and backups

**Files:**
- Create: `tools/exeinfo.py`, `tools/backup.py`, `tests/test_tools.py`

**Interfaces:**
- Produces: `exeinfo.identify(path: str) -> dict` with keys `checksum:int`, `timestamp:int`, `laa:bool`, `build:str` where build ∈ `"g2_26fix"` (0x008A3E89), `"g2_26fix_4gb"` (0x008A3EA9), `"g2_27_gog"` (0x008AE133), `"unknown"`. CLI: `python -I tools/exeinfo.py <exe>` prints `build=<b> checksum=0x%08X timestamp=0x%08X laa=<0|1>`.
- Produces: `exeinfo.pe_header_offsets(data: bytes) -> tuple[int,int]` returning (offset of Characteristics, offset of CheckSum) — reused by Task 3.
- Produces: `backup.backup_once(src: str, dst: str) -> bool` (copies only if dst missing; returns True if copied) and `backup.zip_saves(saves_dir: str, out_dir: str) -> str` (zip path; timestamped name `saves-YYYYMMDD-HHMMSS.zip`).

- [ ] **Step 1: Write failing tests** in `tests/test_tools.py` (`unittest`), building a minimal synthetic PE in memory (MZ, e_lfanew=0x80, "PE\0\0", i386 file header, PE32 optional header with CheckSum field):
  - `test_identify_known_checksums`: checksum 0x008A3E89 → `g2_26fix`; 0x008A3EA9 → `g2_26fix_4gb`; 0x008AE133 → `g2_27_gog`; 0x12345678 → `unknown`.
  - `test_identify_laa_flag`: Characteristics 0x010E → `laa False`; 0x012E → `laa True`.
  - `test_identify_real_exe`: if `../system/Gothic2.exe.v27-backup` exists, its build is `g2_27_gog` (skip otherwise).
  - `test_backup_once_does_not_overwrite`: second call returns False and dst bytes unchanged.
  - `test_zip_saves_contains_all_files`: temp dir with `savegame1/SAVEDAT.SAV` → zip lists it.
- [ ] **Step 2: Run** `python -I -m unittest tests.test_tools -v` → FAIL (module not found).
- [ ] **Step 3: Implement** `tools/exeinfo.py` and `tools/backup.py` (stdlib only).
- [ ] **Step 4: Run** the same command → all PASS.
- [ ] **Step 5: Make the real backups** (game closed): `Gothic2.exe` → `system\Gothic2.exe.v27-backup`, `ddraw.dll` → `system\ddraw.dll.gog-backup`, `saves\` → `backups\saves-*.zip`. Verify `exeinfo.py system\Gothic2.exe.v27-backup` prints `build=g2_27_gog checksum=0x008AE133`.
- [ ] **Step 6: Commit** `git add tools tests .gitignore reference docs && git commit -m "Phase 0: exe identification and backups"`.

### Task 2: Switch the game to 2.6 fix (user action, verified)

**Files:** none (verification only)

- [ ] **Step 1:** Ask the user to install **Gothic2_fix-2.6.0.0-rev2** (English) into the game folder themselves. We do not download or run third-party installers. Give them the backups' locations first.
- [ ] **Step 2: Verify** `python -I tools/exeinfo.py ..\system\Gothic2.exe` prints `build=g2_26fix checksum=0x008A3E89`. If not, stop and report the printed checksum to the user.
- [ ] **Step 3:** Ask the user to start the game once (GOG renderer still in place), load their latest save, and report whether it loads. If 2.7 saves fail, tell them; restoring is `copy Gothic2.exe.v27-backup Gothic2.exe`. Record the answer in the project memory.

### Task 3: 4GB (Large Address Aware) patch

**Files:**
- Create: `tools/laa.py`; Modify: `tests/test_tools.py`

**Interfaces:**
- Consumes: `exeinfo.pe_header_offsets`.
- Produces: `laa.pe_checksum(data: bytes, checksum_offset: int) -> int` (standard Windows PE checksum: 16-bit one's-complement word sum skipping the CheckSum field, folded, plus file length — same result as `MapFileAndCheckSum`); `laa.set_laa(path: str, enable: bool) -> int` (sets/clears 0x0020 in Characteristics, rewrites CheckSum with `pe_checksum`, returns new checksum). CLI: `python -I tools/laa.py on|off|status <exe>`.

- [ ] **Step 1: Write failing tests:**
  - `test_pe_checksum_matches_header`: for `../system/Gothic2.exe.v27-backup` (skip if missing), `pe_checksum(data, off) == 0x008AE133`.
  - `test_laa_roundtrip_synthetic`: set on → flag set and checksum field == recomputed; set off → bytes identical to the original.
  - `test_laa_on_26fix_gives_known_checksum`: if `../system/Gothic2.exe` identifies as `g2_26fix`, patch a *temp copy*; new checksum == `0x008A3EA9` (the community 4GB checksum) and `identify` → `g2_26fix_4gb`.
- [ ] **Step 2: Run** `python -I -m unittest tests.test_tools -v` → the 3 new tests FAIL.
- [ ] **Step 3: Implement** `tools/laa.py`.
- [ ] **Step 4: Run** → PASS.
- [ ] **Step 5: Apply to the real exe** (game closed): `python -I tools/laa.py on ..\system\Gothic2.exe`, then `exeinfo.py` prints `build=g2_26fix_4gb laa=1`.
- [ ] **Step 6: Commit** `git commit -am "Phase 0: 4GB patch tool"` (add new files).

### Task 4: g2hook pass-through ddraw.dll with build pinning

**Files:**
- Create: `src/g2hook.cpp` (DllMain, init, exports), `src/common.h`/`src/common.cpp` (Log, ini, module dir), `src/build_id.h`/`src/build_id.cpp`, `ddraw.def`, `build.bat`, `tests/test_g2hook.cpp`, `build_test.bat`

**Interfaces:**
- Produces (`common.h`): `void Log(const char* fmt, ...)` (prefixed `[ms]`, flushed per line, file `<moduledir>\gothic_d3d12.log` truncated at first call); `int IniInt(const char* section, const char* key, int def)` reading `<moduledir>\gothic_d3d12.ini`; `const wchar_t* ModuleDir()`.
- Produces (`build_id.h`): `enum class ExeBuild { Unknown, G2_26Fix, G2_26Fix4GB }`; `ExeBuild IdentifyLoadedExe()` (reads the *mapped* exe's `IMAGE_NT_HEADERS::OptionalHeader.CheckSum` via `GetModuleHandleW(nullptr)`); `ExeBuild IdentifyChecksum(uint32_t)` (pure, testable).
- Produces (exports, via `ddraw.def`): `DirectDrawCreate`, `DirectDrawCreateEx`, `DirectDrawCreateClipper`, `DirectDrawEnumerateA/W`, `DirectDrawEnumerateExA/W`, `DllCanUnloadNow`, `DllGetClassObject`, `AcquireDDThreadLock`, `ReleaseDDThreadLock`, `D3DParseUnknownCommand`, `CompleteCreateSysmemSurface`, `GetDDSurfaceLocal`, `GetSurfaceFromDC`, `DDInternalLock`, `DDInternalUnlock`, `DSoundHelp`, `RegisterSpecialCase` — each forwards to the same-named export of `<moduledir>\ddraw_gog.dll` (loaded lazily with `LoadLibraryW` full path; if a symbol is missing, return `DDERR_GENERIC` / `E_FAIL` and log once).
- Produces: `void G2HookInit()` called once from the first forwarded export (not DllMain — avoid loader lock), which logs `g2hook: exe checksum 0x%08X build <name>` and, if supported and `[Debug] EngineProbe=1`, calls `EngineProbeInstall()` (Task 6; a no-op stub until then).

- [ ] **Step 1: Write failing tests** in `tests/test_g2hook.cpp` (a console exe; `CHECK(expr)` macro, exit code = failures):
  - `test_identify_checksum`: 0x008A3E89 → G2_26Fix; 0x008A3EA9 → G2_26Fix4GB; 0x008AE133 → Unknown.
  - `test_unsupported_checksum_passthrough`: `G2HookInitForTest(0x008AE133)` installs no hooks (`HookCount() == 0`) and logs the pass-through line.
  - `test_paths_from_module_dir`: after `SetCurrentDirectoryW(L"C:\\Windows")`, `ModuleDir()` still equals the test exe's dir and `Log` creates `gothic_d3d12.log` there.
  - `test_forwarding_resolves_all_exports`: with a copy of `ddraw.dll.gog-backup` as `ddraw_gog.dll` next to the test exe, `LoadLibrary` our built `ddraw.dll` and resolve each export; calling `DirectDrawEnumerateA` with a counting callback returns `DD_OK` and ≥1 device.
- [ ] **Step 2: Run** `build_test.bat && build\test_g2hook.exe` → FAIL (does not compile).
- [ ] **Step 3: Implement** the files above; `build.bat` mirrors `C:\Games\Drakan\d3d12wrapper\build.bat` (vcvarsall x86 10.0.26100.0, `/O2 /MT /EHsc /std:c++17 /LD`, `/DEF:ddraw.def /MACHINE:X86 /LARGEADDRESSAWARE /MAP`) and with `install`: refuse if game running → `backup_once` GOG `ddraw.dll` to `ddraw.dll.gog-backup` → copy it to `ddraw_gog.dll` → copy ours to `ddraw.dll` → create `gothic_d3d12.ini` with defaults only if missing → run `exeinfo.py` and warn if not 2.6 fix.
- [ ] **Step 4: Run** tests → PASS.
- [ ] **Step 5: Commit.**

### Task 5: Inline hook library and verified address table

**Files:**
- Create: `src/hook.h`/`src/hook.cpp`, `src/g2_addresses.h`, `tools/verify_addresses.py`, `src/g2_prologues.h` (generated); Modify: `tests/test_g2hook.cpp`, `tests/test_tools.py`

**Interfaces:**
- Produces (`hook.h`): `bool InstallJmpHook(uintptr_t target, void* detour, const uint8_t* expectedPrologue, size_t len, void** trampoline)` — compares `len` bytes at target to `expectedPrologue` (abort + log on mismatch), builds trampoline = copied prologue + `jmp target+len` in `VirtualAlloc(PAGE_EXECUTE_READWRITE)`, writes `jmp detour` (+ NOP fill) with `VirtualProtect`, `FlushInstructionCache`. Requires `len >= 5` and no relative branches inside the prologue (verify_addresses.py rejects E8/E9/7x/0F8x/EB in the chosen bytes). `int HookCount()`. `void RemoveAllHooks()` (restores bytes; called from `DLL_PROCESS_DETACH` only if the game is exiting normally).
- Produces (`g2_addresses.h`): `namespace g2 { constexpr uintptr_t ... }` — values copied from the reference header: `zCWorld_Render 0x00621700`, `zCWorld_LoadWorld 0x006270D0`, `zCWorld_DisposeWorld 0x00623D30`, `zCWorld_VobAddedToWorld 0x00624830`, `zCWorld_VobRemovedFromWorld 0x00624970`, `zCModel_AdvanceAnis 0x0057CA90`; variables `Var_ActiveCam 0x008D7F94`, `Var_Player 0x00AB2684`, `OBJ_ActiveSkyController 0x0099AC8C`; offsets `World_GlobalVobTree 0x24`, `World_BspTree 0x1AC`, `World_SkyControllerOutdoor 0xE4`, `Vob_WorldPosX/Y/Z 0x48/0x58/0x68`, `Vob_Type 0xB0`, `Vob_Flags 0x104`, `Vob_HomeWorld 0xB8`, `Light_Color 0x140`, `Light_Range 0x144`, `Light_Info 0x164` (mask 0x20 enabled), `Cam_FovH 0x918`, `Cam_FovV 0x91C`, `Cam_Near 0x900`, `Cam_Far 0x8FC`, `Sky_MasterTime 0x80`, `Sky_DayCounter 0x534`, `Sky_WeatherType 0x30`, `Model_HomeVob 0x60`, `Model_NodeList 0x70`, `BspTree_SectorList 0x40`, `ClassDef_zCVobLight 0x009A3810`, `ClassDef_oCNpc 0x00AB1E20`, `ClassDef_oCItem 0x00AB1168`.
- Produces: `python -I tools/verify_addresses.py <exe> <g2_addresses.h> <out g2_prologues.h>` — for each function address: maps VA→file offset, checks the preceding byte is `CC`, `90` or `C3`/`C2 xx xx` (function boundary), picks the shortest whole-instruction prologue ≥5 bytes using a small x86 length table for common prologue opcodes (`55`, `8B EC`, `83 EC ib`, `81 EC id`, `6A ib`, `68 id`, `64 A1 id`, `53/56/57`, `8B 44 24 ib`, `8B 4C 24 ib`, `51`), and writes `constexpr uint8_t <name>_prologue[N] = {...}`. Unknown opcode in the first bytes → error naming the function. Exit code ≠ 0 on any failure.

- [ ] **Step 1: Write failing tests:**
  - C++ `test_hook_local_function`: hook a `__declspec(noinline)` test function whose prologue bytes are read at runtime; detour increments a counter and calls the trampoline; result unchanged, counter == 1; `RemoveAllHooks()` restores the original bytes.
  - C++ `test_hook_rejects_mismatched_prologue`: wrong expected bytes → returns false, target bytes unchanged.
  - Python `test_verify_addresses_on_26fix`: if the installed exe is 2.6 fix (either checksum), running the tool exits 0 and the generated header contains all 6 function names.
- [ ] **Step 2: Run** both test suites → FAIL.
- [ ] **Step 3: Implement**; run `verify_addresses.py` on the installed exe and commit the generated `src/g2_prologues.h`. If any address fails the boundary check, stop and report it — do not guess replacements.
- [ ] **Step 4: Run** → PASS.
- [ ] **Step 5: Commit.**

### Task 6: Engine probe (full-scene reachability)

**Files:**
- Create: `src/engine_probe.cpp`/`src/engine_probe.h`; Modify: `src/g2hook.cpp`, `tests/test_g2hook.cpp`, `build.bat`

**Interfaces:**
- Consumes: `InstallJmpHook`, `g2::*`, `*_prologue`, `Log`, `IniInt`.
- Produces: `void EngineProbeInstall()`; `struct ProbeStats { uint32_t frames, worldLoads, worldDisposes, vobAdds, vobRemoves, advanceAnisCalls; }` and `const ProbeStats& GetProbeStats()` (Phase 1 reuses the hook points).
- Calling conventions (thiscall hooks via `__fastcall(this, edx_unused, args...)` detours): `zCWorld::Render(zCCamera&)`, `zCWorld::LoadWorld(const zSTRING&, int mode)`, `zCWorld::DisposeWorld()`, `zCWorld::VobAddedToWorld(zCVob*)`, `zCWorld::VobRemovedFromWorld(zCVob*)`, `zCModel::AdvanceAnis()`. Each detour updates stats, then calls the trampoline with the same arguments. Verify each signature against the reference header comments and the call sites before relying on argument values; log the raw argument once per hook.
- Behaviour: maintain `std::unordered_set<void*> g_vobs` from add/remove hooks (cleared on DisposeWorld — that is the authoritative "all vobs in the world" set, independent of camera culling). Every `ProbeEveryFrames` frames (frame = zCWorld::Render call), log one block:
  - `probe frame N world=%p vobs=<g_vobs.size()> addedTotal removedTotal`
  - vob histogram: group vobs by vtable pointer (first dword), print the top 10 vtables with counts; Phase 1 maps vtables to class names. No engine calls are made.
  - `lights total=<n> enabled=<n>`, then the 5 nearest to the camera: pos, colour (BGRA bytes), range, static flag
  - `camera pos=(x,y,z) fwd=(x,y,z) fovH fovV near far` (from `Var_ActiveCam`, its connected vob's world matrix at `+0x3C` pointer → 4x4)
  - `sky time=<masterTime> day=<dayCounter> weather=<type>`
  - `models animated this interval=<advanceAnisCalls delta>`; `vobs within 50 m of camera=<n>` vs `vobs drawn by engine` (not available yet → omit) — the point is: total ≫ visible.
  - `player pos=(x,y,z)` from `Var_Player`.
- Every vob pointer read uses `Readable()` + `__try`; failure counts are logged per item: `probe: <item> faults=<n> (disabled)` after 3 faults.

- [ ] **Step 1: Write failing tests** (simulated engine structures in the test exe; the probe exposes `ProbeOnVobAdded/Removed/Dispose/SampleForTest` entry points used by both detours and tests):
  - `test_vob_set_tracks_add_remove`: add 3 fake vobs, remove 1 → `VobCount()==2`.
  - `test_world_cleared_on_dispose`: after `ProbeOnDispose()`, `VobCount()==0` and the next sample does not dereference the old world (fake world memory is freed with `VirtualFree` before the sample; must not crash).
  - `test_probe_survives_bad_pointer`: a fake vob pointing into a `PAGE_NOACCESS` page → sample completes, logs `faults=` and disables that item after 3 samples.
  - `test_light_fields_decode`: a fake zCVobLight with colour 0xFF8040C0 at +0x140, range 1500.0f at +0x144, info 0x20 → decoded as enabled, range 1500, rgb (0x80,0x40,0xC0) per the BGRA layout.
- [ ] **Step 2: Run** → FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** → PASS.
- [ ] **Step 5: Commit.**

### Task 7: Install, uninstall and first in-game probe session

**Files:**
- Create: `install.bat`, `uninstall.bat`, `README.md` (short: what is installed, how to remove)

**Interfaces:**
- `install.bat` = `build.bat install` + `tools\laa.py status` check (re-applies LAA if the exe is plain 2.6 fix; warns and stops if it is 2.7/unknown).
- `uninstall.bat`: refuses if the game is running; restores `ddraw.dll.gog-backup` → `ddraw.dll`, deletes `ddraw_gog.dll`; leaves the exe as is and prints how to restore `Gothic2.exe.v27-backup` if wanted.

- [ ] **Step 1: Script checks (Review Focus 5):** with a dummy process named `Gothic2.exe` running (copy of `notepad.exe` launched from scratchpad), `install.bat` prints "Gothic2.exe is running - close it first." and exits 1; run `install.bat` twice with the game closed → `ddraw.dll.gog-backup` hash unchanged after the second run (compare `certutil -hashfile` output).
- [ ] **Step 2: Install** (game closed). Run `build\test_g2hook.exe` once more against the installed files → 0 failures.
- [ ] **Step 3: User session:** ask the user to start the game, load a save outdoors (e.g. Khorinis), walk for ~1 minute, change level or load another save once, then quit. Do not launch it ourselves.
- [ ] **Step 4: Read `system\gothic_d3d12.log`** before anything relaunches. Acceptance:
  - `build g2_26fix_4gb`, 6 hooks installed, no prologue mismatch.
  - Vob total in the thousands for Khorinis, and much larger than the count near the camera (proves full-scene access).
  - Lights listed with plausible colours/ranges; camera position tracks the player; sky time advances.
  - After the level change/load: a DisposeWorld line, vob set rebuilt, no faults beyond disabled items.
  - Game behaved normally (ask the user).
- [ ] **Step 5:** Save the log as `docs/logs/phase0-session1.log`, update the project memory with the results, commit, and write the Phase 1 plan from these findings.
