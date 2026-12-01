# Project bootstrap (Layer 0)

Windows x86 C++ project. **The repo root is the git repo** (`ItsKur/skeet-paste`, **public**) and
contains everything: `Skeet-hook-source/` is the DLL source (CMake + LLVM-MinGW, target
`skeet_client`), `CSGO Launcher/` a C# .NET Framework launcher, `configs/` a config converter.
Plain `git` from the root — there is no nested repo.
Target is legacy CS:GO in private, opt-in HvH sessions. No VAC or Valve support; every participant
opts in. Gameplay feature work (including anti-aim) is in scope alongside build, tests, config,
docs, correctness and reverse-engineering of the binary we reconstruct.

## Read first, selectively
1. `docs/INDEX.md` = skill registry + doc index. Read it, then load only what the task needs.
2. Resuming, or unclear what is in flight: `docs/session/ACTIVE.md` (one block per task; short).
3. Before investigating a failure: `rg -i "<symptom>" docs/known-issues.md`, then
   `gh issue list --state all --search "<symptom words>"`. Open problems live in GitHub Issues.
4. Before saying a tool or capability is unavailable: `docs/tools.md`, or `python tools/env-check.py`.
5. Preferences/decisions from past sessions live in the auto-memory `MEMORY.md` (already loaded).

## Finish the task you were given
The requested objective is the deliverable. These are **not** completion:
adding logging, writing docs, producing a plan, making unrelated improvements, or stopping at
"found the problem" while the tools to go further are available.
Diagnostics and docs are legitimate *steps* toward the objective, never substitutes for it.

Before concluding something cannot be done: name the specific obstacle · check `docs/tools.md`,
`docs/known-issues.md` and the issue history · try one genuine alternative · finish every part that
does not depend on the obstacle · then state the one unresolved requirement. Difficulty and
uncertainty are not reasons to stop.

When genuinely blocked, report: objective · what is done · what is not · the exact reason · the
evidence · what was tried · what access or information would unblock it · the next useful action.
Name which kind it is: environment limit / missing prerequisite / architectural problem /
unresolved technical uncertainty / failed implementation. Never present partial work as complete
and never quietly narrow the acceptance criteria.

## Status vocabulary (use these words, everywhere)
`Planned` · `Investigating` · `In progress` · `Implemented-unverified` · `Verified` · `Blocked` ·
`Complete`. **A successful build is not functional correctness.** Untested code is
*Implemented-unverified*. `Complete` needs: objective met, change made, verification run,
regressions considered, limits disclosed, `ACTIVE.md`/issue updated. Always say what was NOT tested.

## Token rules
- Search symbols/filenames (`rg -n`, Glob) before reading; read line ranges, not whole files.
- `.ignore` hides build/, third_party/, .loader-runtime/, caches. Override with `rg --no-ignore -g <path>`.
- NEVER read `project-architecture.txt` (958 KB generated tree). Use Glob/`rg --files`.
- Redirect verbose output (builds, logs) to the scratchpad; show `rg`/tail excerpts.
- Don't rerun a passing command unless inputs changed. No subagents for what one `rg` answers.
- Reference `path:symbol`, issue `#N`, `KB-nnn` and revs instead of copying their contents.
- Say the approach in 2-3 lines before substantial or hard-to-reverse work; then just do it.
  Don't ask permission for routine, reversible steps.

## Hard constraints
- Source and reproducible evidence beat docs. Docs disagree with source → fix the doc (`docs/maintenance.md`).
- Don't change app behaviour during infra/doc tasks. Don't delete build dirs (incremental by design).
- Never commit machine paths, credentials or usernames into `docs/`, `.claude/skills/` or GitHub
  issues — the repo is public. Machine specifics go in auto-memory.
- After a meaningful task, apply `record-knowledge` (update an existing doc before creating a new one).
