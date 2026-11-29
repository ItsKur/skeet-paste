---
name: build-diagnostics
description: Diagnose build failures of Skeet-hook-source (CMake configure, clang -Werror compile, link, "Permission denied", missing definitions) or "my change isn't showing in game".
---
# build-diagnostics
**Read**: `docs/build-and-test.md`, then `rg -i "link|permission|build" docs/known-issues.md`.
## Procedure
1. Build with `build.ps1` (command in build-and-test.md), output redirected to a scratchpad file. Never clean the build dir.
2. Classify: `rg -n "error:|undefined reference|multiple definition|Permission denied|CMake Error|FAILED" <log> | head -30`
   - `Permission denied` on `skeet_client.dll`: game is running (KB-003). Close it.
   - `-Werror` / `[-W...]`: `skeet_client` builds with `-Wall -Wextra -Werror`; fix the warning, don't relax flags.
   - `undefined reference` / link-check failure: file missing from `cmake/client-sources.cmake`, or declaration without definition (`skeet_core_linkcheck` force-links every archive member).
   - `CMake Error`: toolchain path / `SKEET_LLVM_MINGW_ROOT`, or cmake/ninja not on PATH (pass `-CMake` / `-Ninja`).
   - Script won't run: use `-ExecutionPolicy Bypass`.
3. Build the narrowest target (`-Targets skeet_core` for compile-only checks).
4. "Not in game": check `CSGO Launcher/loader.ini` `dll=`, then fully restart the game (KB-001).
## Verify
Build exits 0 and prints `...\bin\skeet_client.dll`; for logic changes also run the relevant test (`run-tests`).
## Escalate
Same error after one targeted fix: read only the failing source range, not the whole log. Unknown toolchain failure: report the first error line to the user.
