---
name: resume-work
description: Resume or hand off in-flight work in this project. Use at session start when the user says continue/resume/"where were we", after context reset, when switching agents, or when asked to write a handoff.
---
# resume-work
**Read**: `docs/session/HANDOFF.md` (<500 tokens). Do not reread old transcripts.
## Resume
1. Read HANDOFF. Compare its `Verified at` rev with `git -C Skeet-hook-source rev-parse --short HEAD` and the dirty count `git -C Skeet-hook-source status --short | wc -l`. If different, check "Changes made" with `git diff --stat` before trusting it.
2. Open only the files listed under "Relevant files" (line ranges via `rg -n`).
3. Do the "Next step". If blocked, say so in one line.
## Write a handoff (end of session, or before long/risky work)
Overwrite `docs/session/HANDOFF.md` using its existing headings. Facts only; link to docs/KB ids rather than explaining. Move anything permanent through `record-knowledge`; delete finished items.
## Failure patterns
- HANDOFF references a file that no longer exists: mark it stale, don't invent content (see KB-005).
- HANDOFF grows past ~500 tokens: summarise, don't append.
