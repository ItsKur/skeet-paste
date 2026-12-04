# Repository Guidelines

This project is entirely community-driven and has no Valve involvement. It targets legacy CS:GO (Counter-Strike: Global Offensive) for private hack-versus-hack (HvH) sessions where Valve Anti-Cheat (VAC) is disabled and every player explicitly opts in to HvH play.

## Project structure

`Skeet-hook-source/` builds the Windows x86 C++ DLL. Keep implementations in `src/<area>/` and matching headers in `include/skeet/<area>/`. Runtime Lua scripts live in `lua/`, with offline tests in `tests/lua/`. The C# launcher, its PNG assets, and its test fixture live in `CSGO Launcher/`. Use `configs/` for configuration conversion and root-level `tools/` for repository utilities.

## Build and local development

From the repository root, run `python tools/env-check.py` to locate CMake, Ninja, and the i686 LLVM-MinGW toolchain. Set `SKEET_LLVM_MINGW_ROOT` to the reported toolchain directory. Build the DLL in PowerShell:

```powershell
cd Skeet-hook-source
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
```

Pass `-CMake` and `-Ninja` with the reported executable paths if those tools are outside PATH. Reuse the incremental `build/native-core-x86/` directory. For a local run, check the `dll=` setting in `CSGO Launcher/loader.ini` before starting `CSGOLauncher.exe`.

## Coding style

Follow the C++20 rules in `Skeet-hook-source/.clang-format`: use four spaces, attached braces, and a 100-column limit. Preserve include order. Match nearby snake_case filenames such as `menu_persistence_test.cpp`. Run `python tools/format.py --check` from the DLL source directory.

## Testing

C++ regression tests use assertions. Name them `tests/<name>_test.cpp` and register them in `cmake/port-tests.cmake`. Rebuild the affected target before running it. For example, from `Skeet-hook-source/` with port tests enabled:

```powershell
cmake --build build/native-core-x86 --target skeet_menu_persistence_tests
ctest --test-dir build/native-core-x86 -R '^skeet_menu_persistence_tests$' --output-on-failure
```

For launcher changes, run `powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -Test` from `CSGO Launcher/`.

## Commits and pull requests

Use short imperative commit subjects such as "Revise README with new project details." Follow the PR template in `.github/`: explain what changed and why, link the issue, and report build, test, and relevant in-game results. Identify untested behavior. Keep personal paths, usernames, and configs out of the diff.

## Agent workflow

Read `CLAUDE.md`, then `docs/INDEX.md`, and load the skill matching the task. When resuming work, consult `docs/session/ACTIVE.md` and its linked issues.
