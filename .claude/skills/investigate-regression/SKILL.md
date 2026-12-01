---
name: investigate-regression
description: Something that used to work is broken, or a previously seen failure may be recurring. Use before debugging; gathers prior findings and scoped git history cheaply.
---
# investigate-regression
## Procedure
1. Prior knowledge: `rg -i "<symptom words>" docs/known-issues.md docs/decisions.md`. If a KB entry matches, run its check first. Auto-memory index is already loaded.
2. Scope history to the suspect area, not the whole log:
   `git log --oneline -15 -- <path>`; `git log -S"<symbol>" --oneline -- Skeet-hook-source/src Skeet-hook-source/include`.
   Uncommitted work: `git diff --stat -- <path> 2>$null` (large WIP exists; CRLF warnings are noise).
3. Narrow: find the last good state (commit or build dir), then `git diff <rev> -- <file>` for that file only.
4. Reproduce with the smallest test or build target (`run-tests` / `build-diagnostics`) before theorising.
5. Record the outcome via `record-knowledge` (Reproduced, Root cause confirmed, Resolved; include the evidence command).
## Rules
Hypotheses stay labelled Hypothesis. Don't read whole files or whole logs. Untracked WIP files have no git history.
