# Build & test (verified 2026-11-29 unless marked)

## Prerequisites
CMake ≥3.21, Ninja, Python ≥3.9, LLVM-MinGW with i686 tools. `build.ps1` needs `-ToolchainRoot` or env `SKEET_LLVM_MINGW_ROOT`. Dependencies are vendored; no downloads.
On this machine cmake/ninja are not on PATH (VS 2022 BuildTools ships cmake.exe, ctest.exe); the toolchain path is machine-specific — see auto-memory `build-and-launch-setup`.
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
- Registered tests (13, from `port-tests.cmake`): buybot, resolver_diagnostics, resolver_log, diagnostic_path, resolver_observation, scanning_geometry, resolver_policy, resolver_menu, jitter_feedback, menu_persistence, persist_trigger, render_scratch, anti_aim_builder. Exe name = `skeet_<name>_tests` (`skeet_buybot_tests` is built from two source files).
- Build one: `cmake --build build\native-core-x86 --target skeet_<name>_tests`. Run all: `ctest --test-dir build\native-core-x86 --output-on-failure` (ctest not run this session — Expected).
- **Stale-exe warning (Verified 2026-11-29)**: exes in the build dir can predate sources. `skeet_anti_aim_config_tests.exe` exists but is not in `port-tests.cmake` (orphan); exes for scanning_geometry, jitter_feedback, render_scratch were absent (never built in that dir). Rebuild the target before trusting a pass.
- Test sources `tests/*_test.cpp` use asserts (`-UNDEBUG` is applied for MinGW so asserts stay active).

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
