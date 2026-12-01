---
name: run-tests
description: Discover, build and run this project's tests (C++ port tests, Lua script tests, C# launcher tests, clang-format check) or add a new test. Use when asked to test or verify a change.
---
# run-tests
**Read**: the "C++ port tests" section of `docs/build-and-test.md`. cmake/ninja are not on PATH here — `python tools/env-check.py` prints the paths to pass; don't guess them.
## Procedure
1. Pick the test by area: `rg -l "<symbol>" Skeet-hook-source/tests`. Map file to target via `cmake/port-tests.cmake` (`skeet_<name>_tests`).
2. Build that target only: `cmake --build build\native-core-x86 --target skeet_<name>_tests` (same cmake as build.ps1).
3. Run the exe from `build\native-core-x86`; exit 0 = pass. Redirect output to a file if long.
4. Lua scripts in `lua/` are not in the DLL build: run the offline host instead (`docs/build-and-test.md` -> Lua script tests).
5. Launcher change: `CSGO Launcher\build.ps1 -Test`. C++ style: `tools/format.py --check` (needs clang-format >=23, currently not installed).
## Adding a test
Add `tests/<x>_test.cpp` and one `skeet_port_test(...)` line in `cmake/port-tests.cmake`; reconfigure (`SKEET_BUILD_PORT_TESTS` must be ON), build, run.
## Failure patterns
- Passing a stale exe (KB-004): always rebuild the target first.
- No exe for a registered test: it was never built; build it.
- Tests link `skeet_core` statically; a core compile error blocks every test.
## Done when
Target built from current sources, exit 0, and the test exercises the changed behaviour. State which tests were NOT run.
