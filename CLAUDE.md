# Project bootstrap (Layer 0)

Windows x86 C++ project. `Skeet-hook-source/` is the git repo and the DLL source (CMake + LLVM-MinGW, target `skeet_client`).
`CSGO Launcher/` is a C# .NET Framework launcher. `configs/` holds config files and a converter script.
Target is legacy CS:GO (no VAC or Valve support), so feature work on the hook's gameplay features (including anti-aim) is in scope alongside build, tests, config, docs, correctness.

## Read first, selectively
1. `docs/INDEX.md` = skill registry + doc index. Read it, then load only what the task needs.
2. If resuming: `docs/session/HANDOFF.md` (short; overwrite it, never append).
3. Before investigating a failure: `rg -i "<symptom>" docs/known-issues.md`.
4. Preferences/decisions from past sessions live in the auto-memory `MEMORY.md` (already loaded).

## Token rules
- Search symbols/filenames (`rg -n`, Glob) before reading; read line ranges, not whole files.
- `.ignore` already hides build/, third_party/, .loader-runtime/, caches. Override with `rg --no-ignore -g <path>` only if the task depends on them.
- NEVER read `project-architecture.txt` (958 KB generated tree). Use Glob/`rg --files`.
- Redirect verbose output (builds, logs) to a file in the scratchpad; show `rg`/tail excerpts.
- Don't rerun a passing command unless inputs changed. No subagents for what one `rg` answers.
- No speculative plans before the problem is reproduced. Smallest sufficient scope; widen only on evidence.

## Hard constraints
- Source and reproducible evidence beat docs. If docs disagree with source, fix the doc (see `docs/maintenance.md`).
- Don't change app behaviour during infra/doc tasks. Don't delete build dirs (incremental build is intentional).
- Never commit machine paths or credentials into `docs/` or `.claude/skills/`; use env vars/placeholders.
- After a meaningful task, apply the `record-knowledge` skill (update an existing doc before creating a new one).
