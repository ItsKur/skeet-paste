---
name: resume-work
description: Resume or hand off in-flight work in this project. Use at session start when the user says continue/resume/"where were we", after context reset, when switching agents, or when asked to write a handoff.
---
# resume-work
**Read**: `docs/session/ACTIVE.md` (one block per task). Do not reread old transcripts.
## Resume
1. Read ACTIVE.md. Compare each block's `Last verified` rev with `git rev-parse --short HEAD` and the dirty count `git status --short | wc -l`. If they differ, check `git diff --stat` before trusting that block.
2. Open only what the block's `Refs` name (line ranges via `rg -n`). For an issue ref, `gh issue view N --comments`.
3. Do the `Next` step. If its `Blocker` still holds, say so in one line and pick another block.
## Write a handover (end of session, before long/risky work, on a real blocker)
Edit the task's block in `docs/session/ACTIVE.md` in place, keeping its format (Status / Last verified / Next / Blocker / Refs). Facts only; reference issue `#N`, `KB-nnn`, `path:symbol` and revs instead of explaining. An open problem's detail belongs in its GitHub issue (`issue-tracker`), a settled fact in a doc (`record-knowledge`). Delete the block when the task is done.
## Failure patterns
- A block references a file that no longer exists: mark it stale, don't invent content (KB-005).
- A block past ~6 lines, or a narrative of what you did: compress to the next action and its refs.
- Finished work left in the index: delete the block once its final state is recorded elsewhere.
