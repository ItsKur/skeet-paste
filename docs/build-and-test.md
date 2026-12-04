# Build & test (verified 2026-11-29 unless marked)

## Prerequisites
CMake ≥3.21, Ninja, Python ≥3.9, LLVM-MinGW with i686 tools. `build.ps1` needs `-ToolchainRoot` or env `SKEET_LLVM_MINGW_ROOT`. Dependencies are vendored; no downloads.
On this machine cmake/ninja are not on PATH. **Verified 2026-12-01**: VS 2022 BuildTools ships *both*, at `Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe` and `...\CMake\Ninja\ninja.exe`. Don't guess these paths or the toolchain root — run `python tools/env-check.py`, which prints the exact `-CMake`/`-Ninja`/`-ToolchainRoot` values (registry: `docs/tools.md`).
PowerShell script execution is disabled by policy: run `powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 ...`.

## Build
```
cd Skeet-hook-source
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -ToolchainRoot <llvm-mingw> [-CMake <cmake.exe>] [-Ninja <ninja.exe>] [-Targets skeet_client|skeet_core|skeet_core_linkcheck] [-Jobs 2]
```
- Default build dir `build\native-core-x86`, Release, one incremental dir: never clean it between patches. Prints `...\bin\skeet_client.dll` on success.
- Output is long: redirect to a file, then `rg -n "error|undefined reference|Permission denied|FAILED" <file>`.
- CMakePresets.json defines `native-core-x86` configure preset + `source-dll-x86` build preset (alternative to build.ps1; build.ps1 is what past sessions used).

## C++ port tests
- Enabled by CMake option `SKEET_BUILD_PORT_TESTS` (`cmake/port-tests.cmake`); it is ON in the `native-core-x86` cache.
- Each test is a standalone exe `build\native-core-x86\skeet_<name>_tests.exe`, exit code 0 = pass. **Verified**: `skeet_resolver_policy_tests.exe` (0.5 s) and `skeet_menu_persistence_tests.exe` pass when run directly from that directory.
- Registered tests (15, from `port-tests.cmake`): buybot, resolver_diagnostics, resolver_log, diagnostic_path, resolver_observation, scanning_geometry, resolver_policy, resolver_menu, jitter_feedback, menu_persistence, persist_trigger, render_scratch, anti_aim_menu, rage_record_hold, restriction_probe. Exe name = `skeet_<name>_tests` (`skeet_buybot_tests` is built from two source files).
- Build one: `cmake --build build\native-core-x86 --target skeet_<name>_tests`. **Verified 2026-12-01, `ed6627e+wip`**: that incremental rebuild of `skeet_resolver_policy_tests` succeeded with the VS cmake from env-check (re-globs, relinks, seconds) and the exe exited 0. Run all: `ctest --test-dir build\native-core-x86 --output-on-failure` (ctest not run this session — Expected).
- **Stale-exe warning (Verified 2026-11-29)**: exes in the build dir can predate sources. `skeet_anti_aim_config_tests.exe` exists but is not in `port-tests.cmake` (orphan); exes for scanning_geometry, jitter_feedback, render_scratch were absent (never built in that dir). Rebuild the target before trusting a pass.
- Test sources `tests/*_test.cpp` use asserts (`-UNDEBUG` is applied for MinGW so asserts stay active).

## Lua script tests (Verified 2026-12-01, `ed6627e`+wip)

Run `lua_host.exe tests/lua/neverlose_compat_test.lua` from the DLL source directory for the embedded Neverlose adapter test (utils, events/cmd/aim translation, overrides, script window click; verified 2026-12-03, `aaed1c0+wip`).

`lua_host.exe tests/lua/neverlose_api_test.lua` covers the wider NL API surface: colour methods, rounded/alpha/font rendering, msgpack, `files.get_crc32`, ragebot binds through `ui.find` and `ui.get_binds`, `group:value`/`hotkey`, entity prop writes and the offline `network` failure path (verified 2026-12-04, `aaed1c0+wip`). The corpus harness stubs `wininet`, so `network.*` never leaves the machine during tests.
Pass the directory containing `neverlose/pui.lua` as a second argument to exercise that library against the adapter.
Reference library corpus: `python tools/neverlose_corpus.py Neverlose-Blue-cheat-reconstructed/runtime/libraries/open_source --expect Skeet-hook-source/tests/lua/neverlose_corpus_expected.txt` loads each of the 122 libraries through the adapter (`tests/lua/neverlose_corpus_test.lua`, one `lua_host` per library, permissive host stubs) and fires each host event it registers once. Libraries that need game interfaces or signature scans are listed as expected failures; any other failure exits 1 (verified 2026-12-04: 89/122 load, no unexpected failures).

The scripts in `lua/` are not part of the DLL build; they are loaded at runtime by `src/script/`. Test them offline against the hook's own pinned interpreter:

1. Build the host once (needs `build/native-core-x86/luajit-x86/src/libluajit.a`, produced by a normal build): compile `tools/lua_host.c` with the LLVM-MinGW `i686-w64-mingw32-clang`, `-I build/native-core-x86/luajit-x86/src`, linking `libluajit.a`. The four `skeet_lua_*` guard symbols are stubbed in that file; without them the link fails on undefined symbols.
2. From the DLL source directory, one command per suite: `lua_host.exe tests/lua/<name>_test.lua tests/lua lua/<script>.lua` — `extended_yaw_test`/`extended_yaw`, `extras_test`/`persistence_extras`, `anti_afk_test`/`anti_afk`. Each prints a `== ... passed` line; any failure is an assert.

`tests/lua/skeet_stub.lua` holds the script-API stand-ins and re-declares the `setup_command` struct from `src/script/compat.cpp` — keep the two in step. The extended-yaw test builds a fake `CInput`, a `VClient018` vtable and a `bf_write` frame, so the hook install, the packet take-over and the uninstall all run for real; the guard stubs mean the host does **not** reproduce the in-process ffi address restrictions.

Verified in source (2026-12-02): `setup_command` does **not** fire while the local player is a spectator. `command_player_restricted` (`src/client/command_orchestrator.cpp:41`) returns true for `MOVETYPE_OBSERVER` (10), so the pipeline takes the restricted-player path and returns before phase 2. Spectator-time script features must hang off `pre_render` instead, and write angles with `client.camera_angles(pitch, yaw)`, which is a setter when given arguments (`src/script/client_queries.cpp:107`). `lua/anti_afk.lua` is the worked example.

Verified behaviour of LuaJIT's ffi here: assigning a Lua boolean to a `uint32_t:1` bitfield works (`true`→1), and reading one yields a number, so command buttons compare against `1`, not `true`.

## Archived shot reports

From the DLL source directory, run `python tools/resolver_report.py "<game dir>" --command <original command number>` to see matching decision and feedback events across retained log segments. Rows with a remapped command keep their original shot identity. A health change alone leaves a shot unconfirmed.

**Verified offline** 2026-12-02, `0867712+wip`. With `--last`, the command report and weapon audit use the last appearance of each session in the retained segments, ordered by file modification time. Preserve modification times when copying segments. Numeric session IDs mix the clock and process ID and can rank older sessions ahead of newer ones. In session `1784492222421880`, both `--command 5850 --last 1` variants now recover the remap to 5858 and the obstruction classification. The audit also shows two recorded impacts.

**Verified** 2026-12-01, `ed6627e+wip`. The summary treats archived `MISS reason=unconfirmed` rows as unconfirmed and lets a later `HIT` resolve the shot. In session `1812043338907006`, `--last 1 --trace` reports 44 hits, two classified misses, 54 unconfirmed outcomes, and 21 death outcomes across 121 shots. The displayed hit rate uses the 46 aim-relevant outcomes. `python -B tests/resolver_report_test.py` covers the legacy log format. The capture's `HEALTH` build ID differs from the ID embedded in the current `native-core-x86` DLL and recorded in `resolver-source-id.txt`.

The same report groups consecutive no-fire observations by session, reset epoch, target and reported reason or status. A missing command ends the measured span. **Verified** against the archive at `ed6627e+wip` on 2026-11-30. Target 27 had 29 consecutive empty batches and five rejected batches before shot 6 on command 134932. The log records a hurt event for 143 damage. The statuses alone do not establish when the weapon was ready.

**Historical capture**, 2026-12-01, `ed6627e+wip`. In session `1783627423144004`, epoch 3, command `31707` had an empty batch after all 26 traces for slot 4 returned zero damage. The first failed trace recorded a penetration failure. The old `EVENT_GATE kind=hurt` row lacked the participants and damage. That capture cannot correlate the incoming hit with the scan.

**Verified offline**, 2026-12-01, `ed6627e+wip`. The shot mirror now retains `LOCAL_DAMAGE_TAKEN` with attacker slot, damage and the last outgoing command at event receipt, including when no shot is pending. `RAGE_SCAN_REJECT` includes the scan command, recorded and live target origins, and the first failed point and obstruction. `resolver_report.py --command` shows these fields. The received event's command is a correlation point. The shot may have occurred earlier. Live capture is pending.

**Verified** 2026-12-01, `ed6627e+wip`. The report retains the evidence source for unconfirmed shots. In session `1783627423144004`, 19 of 41 unconfirmed outcomes lacked a matched impact. The other 22 recorded an observed impact, multiple impacts, or ambiguous events. `RAGE_SHOT_POINT` records the aimed hitgroup, weapon and active policy flags for newly committed shots. The game hurt event separately reports where a hit landed.

**Verified** 2026-11-30, `ed6627e+wip`. `python tests/resolver_report_test.py` covers reordered, missing and conflicting evidence, reused IDs, and duplicate events in rotated or mirrored logs. The tested archive contained 955 shots across 16 sessions. It lacked the forecast-horizon events needed to establish first-qualified-command timing.

## Formatting

`python tools/format.py --check` needs clang-format ≥23; clang-format was NOT on PATH (2026-11-29), so formatting checks can't run until it's installed.

## Launcher tests (Expected, not run this session)
`cd "CSGO Launcher"; powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -Test` — compiles with .NET Framework csc (`/warnaserror+`), builds a harmless `csgo.exe` fixture in a scratch dir, never starts a real game.

## Gotchas
- DLL locked while the game runs → link "Permission denied". Close the game first.
- Change not visible in game → check `CSGO Launcher/loader.ini` `dll=` target and fully restart the game (KB-001).
- Diagnostic logs only written when env `SKEET_DIAGNOSTICS` or `SKEET_DIAG_VERBOSE` is set; summarise with `tools/resolver_report.py`.
- New `.cpp` files must be added to `cmake/client-sources.cmake` (list-driven build; Expected, confirm by `rg -n <file> cmake`).
- Git sees CRLF→LF warnings on touched files because `.gitattributes` enforces LF; harmless noise, filter with `2>$null`.
