# SDD ledger — plan: docs/plans/2026-12-08-phase0-foundation.md
Setup: branch phase0 (no worktree). Ruling: branch instead of worktree — install scripts use ../system relative to gothic_d3d12, a worktree elsewhere would break them — cost if wrong: none, git history identical.
Pre-flight:
- T1 exeinfo.pe_header_offsets -> T3 laa consumes: consistent.
- T4 G2HookInit calls EngineProbeInstall (stub) -> T6 replaces: consistent.
- T5 g2_prologues.h names (<name>_prologue) -> T6 consumes; 6 functions in both: consistent.
- T5 test_hook_* uses RemoveAllHooks; T4 HookCount() used in T4 test before T5 exists. Ruling: T4 creates hook.h with HookCount() returning 0 stub; T5 fills it — cost: none.
- T2 is a user action and T3 step5/T5 step3/T6 real-exe tests need the 2.6 fix exe. Ruling: implement T3-T6 against synthetic data first, skip real-exe tests until the user installs 2.6 fix — cost: real-exe verification deferred until then.
Task 1: Ruling: test command is 'python -I tests/test_tools.py -v' (isolated mode can't import the tests package via -m) — cost: none
Task 1: complete (commits 48b5129..9c801f1, tests: python -I tests/test_tools.py → OK)
Task 2: Ruling: deferred — user installs 2.6 fix; asked at the end with the test session — cost: real-exe checks wait
Task 3: Ruling: test_pe_checksum_matches_header compares with MapFileAndCheckSum's computed value — GOG 2.7 header checksum 0x8AE133 is stale (real 0x8A46DC); identification still keys on the header value — cost: none
Task 3: Ruling: step 5 (apply LAA to the real exe) deferred until 2.6 fix is installed; install.bat applies it — cost: none
Task 3: complete (commits 9c801f1..6da0d0a, tests: python -I tests/test_tools.py → OK (skipped=1))
Task 4: Ruling: forward exactly GOG's 14 exports (DllCanUnloadNow etc. dropped: GOG has none; game imports only DirectDrawCreateEx/EnumerateExA); missing exports fall back to system ddraw.dll per export (same ABI) instead of returning errors — cost: none
Task 4: Ruling: init logic split into g2hook_init.cpp (G2HookInitWithChecksum) so tests can call it without DllMain; test hook for checksum = that function — cost: none
Task 4: Ruling: EngineProbe default 1 when the ini key is missing (Phase 0 purpose) — cost: probe runs if ini deleted; it is read-only
Task 4: complete (commits 6da0d0a..851eb80, tests: powershell -NoProfile -Command '& .\run_tests.bat; exit $LASTEXITCODE' → ALL PASSED)
Task 5: Ruling: src/g2_prologues.h committed as placeholder (G2_PROLOGUES_PLACEHOLDER) until 2.6 fix is installed; probe installs no hooks with it — cost: none, regenerated before the in-game session
Task 5: Ruling: added synthetic tests (prologue decoder, synthetic PE, mid-function rejection) because the plan's only verifier test needs the 2.6 exe — cost: none
Task 5: Ruling: test exe linked /INCREMENTAL:NO so &HookTarget is the function, not an ILT jmp thunk — cost: none
Task 5: complete (commits 851eb80..921fa61, tests: powershell -NoProfile -Command '& .\run_tests.bat; exit $LASTEXITCODE' → ALL PASSED)
Task 6: Ruling: vob classes identified by parsing vtable[0] (zCObject::_GetClassDef = mov eax,imm32; ret) instead of vtable grouping — still read-only, gives class names directly; if the slot is not that shape the histogram shows 0 classes and the log says so — cost: one probe session
Task 6: Ruling: offset 0x3C is the embedded trafoObjToWorld matrix (pos offsets 0x48/0x58/0x68 sit inside it), renamed Vob_TrafoObjToWorld; camera fwd = column 2 — cost: wrong fwd only in the log
Task 6: Ruling: fault counting is per sample (max 1 per item per sample), disable after 3 — cost: a transient bad vob during loading could disable vob sampling for the session (logged)
Task 6: Ruling: per-vob read moved to ReadVob() (C2712: __try not allowed with C++ objects) — cost: none
Task 6: complete (commits 921fa61..030cc8d, tests: powershell -NoProfile -Command '& .\run_tests.bat; exit $LASTEXITCODE' → ALL PASSED)
Task 7: step 1 verified (install/uninstall refuse while a Gothic2.exe runs; install on 2.7 refuses, hashes unchanged). Ruling: install.bat also regenerates g2_prologues.h and rebuilds before installing, and refuses on non-2.6 exes — cost: none
Task 7: PAUSED at step 2 — needs the user to install Gothic2_fix-2.6.0.0-rev2 (Task 2), then install + in-game session (steps 2-5).
Task 7: Ruling: laa.py failed under python -I (script dir not on sys.path) — added sys.path insert + CliTests.test_tools_run_isolated — none. Installed: g2_26fix_4gb 0x008A3EA9, 6 prologues verified.
Task 7: session1 log -> docs/logs/phase0-session1.log. PASS: 6/6 hooks, full scene 23.6k vobs vs ~790 within 50m, 3404 lights w/ pos/colour/range, camera/sky time/player plausible, AdvanceAnis ~2500/interval.
Task 7: FINDING 1: vob set is global; game renders/disposes small extra worlds (inventory/item views) -> dispose of 1C410BA0 wiped main world's set (vobs=0 thereafter). Needs per-world tracking.
Task 7: FINDING 2: sampling stalls avg 422 ms / max 891 ms every 300 frames (per-read VirtualQuery over 23k vobs).
Task 7: FINDING 3: sky day counter always 0.00 (offset/type wrong); light Info&0x20 true for all 3404 (not an enable flag).
Task 7: NOT COVERED: no save load / level change in session1 -> LoadWorld reload path unverified; needs session2.
Task 7: Ruling: NPC dialogue missing after 2.6 downgrade — GOG 2.7 renamed OU lib to Ou.dat/.lsc, 2.6 exe reads OU.BIN/.CSL (same ZenGin archive format) — install.bat copies them — if wrong, dialogue stays silent (user reports).
Task 7: user confirmed NPC dialogue restored after OU copy.
Task 7: fixed FINDING 1 — test_vob_sets_are_per_world RED(sabotage)->GREEN; sampled world = largest set.
Task 7: fixed FINDING 2 — test_sampling_queries_memory_map_rarely RED(120003 queries/469ms)->GREEN(~10 queries); 16-entry region cache reset per sample.
Task 7: Ruling: FINDING 3 — removed Sky_DayCounter and Light_MaskEnabled rather than guess new offsets — Phase 1 needs time-of-day only (MasterTime works) — cost if wrong: day count/light toggles found later.
Task 7: reinstalled; awaiting session2 (save load + level change + inventory).
Task 7: session2 -> docs/logs/phase0-session2.log. VERIFIED: level vob set (23.6k) survives inventory/menu worlds (worlds=2-3, level unchanged); save load = DisposeWorld+LoadWorld(mode 2,1) on reused world 05A59D68 rebuilt 23602 vobs. Sampling avg 31.6 ms / max 47 ms (was 422/891).
Task 7: Ruling: level change (ChangeLevel) not exercised in either session; save load exercises the same Dispose+LoadWorld path — accept; verify ChangeLevel during Phase 1 bring-up — cost if wrong: Phase 1 scene goes stale after a level change until fixed.
Task 7: Ruling: residual ~32 ms hitch every 300 frames is the diagnostic full scan; set EngineProbe=0 in the installed ini for play; Phase 1 tracks the scene incrementally, no full scans per frame — cost if wrong: none for play.
Task 7: OPEN: game ended ~2-4 s after last sample (t=378 s), during alt-tab/ESC-menu (rendering menu world 1F110D50, ~25 fps background). Last sample block completed. No WER record for Gothic2.exe. Cause unattributed (vanilla D3D7 alt-tab vs our DLL); repro with EngineProbe=0 pending.
Ruling: XP x5 (user request) changes game logic, a spec non-goal — user asked explicitly; done as a separate script-file patch (tools/xp_patch.py, backup GOTHIC.DAT.orig-backup), not part of the renderer install — cost if wrong: GOG verify restores GOTHIC.DAT and the multiplier silently returns to 1 (rerun 'xp_patch.py set 5'). Note: tool written before its tests; tests added after and shown to fail by sabotage.
Ruling: classic weapons (user request) — source auronen/Gothic-2-vanilla-localization@f54697a, trusted because the NotR sibling repo matches all 558 GOG weapon constants; constants shared with expansion weapons are reverted too (user: "shared ones keep the shared values ... consistent"); Wolf's Blade's NotR-only constants set to its original values; 9 crossbows back to dexterity requirement — cost if wrong: a weapon's stats differ from vanilla; script_patch.py apply without --classic-weapons undoes it.
Final: fixed Important 1 (v27 backup could hold the 2.6 exe) — test_v27_backup_only_from_the_27_exe RED→GREEN, python suite OK
Final: fixed Important 2 (null export jump) — test_missing_exports_fail_cleanly RED(missing impl)→GREEN, suite ALL PASSED. Note: stack balance of ret N is exercised but not asserted (no /RTCs).
Final: fixed Important 3 (partial hook sets) — test_hook_set_is_all_or_nothing RED→GREEN, suite ALL PASSED
Final: fixed Important 4 (cross-thread container access) — test_vob_bookkeeping_only_on_main_thread RED→GREEN, suite ALL PASSED. Ruling: main thread = the thread of the first ddraw call (EngineProbeInstall) — if wrong, all bookkeeping is ignored and the log says "vob bookkeeping called on thread"; visible at once.
Final: added exit diagnostics (reviewer recommendation) — vectored handler logs first 8 serious exceptions, DLL detach logs exit kind; test_crash_log_records_access_violation RED→GREEN.
Final: minor (deferred): CameraPose counts a null connected vob as a fault (menu/cutscenes) — 3 such samples disable camera sampling
Final: minor (deferred): Readable() accepts PAGE_EXECUTE (non-readable) pages; __try covers it
Final: minor (deferred): verify_addresses.va_to_offset uses max(vsize,rsize) and does not require an executable section
Final: minor (deferred): laa.py writes the exe in place (not tmp+replace)
Final: minor (deferred): install.bat applies LAA/OU copies before verify_addresses; a failure leaves the tracked g2_prologues.h modified
Final: minor (deferred): README mentions saves zips no script makes
Final: minor (deferred): test_world_cleared_on_dispose ends in CHECK(true); raw-argument logging done only for LoadWorld
Final: minor (deferred): InitOnce would deadlock if a future GOG ddraw_gog.dll called back into ddraw.dll exports during init
Final: minor (deferred): build.bat hard-codes VS 18 Professional
Final: Ruling: reviewer's "declined to judge" — uninstall leaves the exe (plan over spec §6.4): the 2.6 exe is needed by everything we install, restoring 2.7 is a separate deliberate step printed by uninstall — cost: user must copy one file to go back.
Final: Ruling: checksum collisions / other patchers, bad_alloc through engine frames, GOG ddraw updates, non-atomic hook patching — accepted as out of scope for Phase 0 (guarded reads; single-thread init) — cost: a mismatched exe would pass checksum pinning but still fail prologue checks.
