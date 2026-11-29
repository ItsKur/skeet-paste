# skeet-paste

C++ source for a Windows x86 client DLL (CMake + LLVM-MinGW), plus a C# launcher.

- `Skeet-hook-source/` - DLL source and tests. Build: `build.ps1` (see `docs/build-and-test.md`).
- `CSGO Launcher/` - launcher (`build.ps1 -Test` runs its tests).
- `configs/` - config converter script.
- `docs/`, `CLAUDE.md`, `.claude/skills/` - project notes and agent instructions (start at `docs/INDEX.md`).

Local-only files (`loader.ini`, personal configs, build output) are git-ignored.
