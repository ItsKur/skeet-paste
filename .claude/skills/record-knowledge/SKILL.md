---
name: record-knowledge
description: Persist verified findings after a task, or repair docs. Use when a task revealed a non-obvious build/config/test fact, a confirmed root cause or a wrong doc claim, or when docs/skills look stale or contradictory.
---
# record-knowledge
**Read**: `docs/maintenance.md` (short). Only record what is worth keeping; skip trivia.
## Where it goes (update existing first; `rg` for duplicates)
| Finding | Destination |
|---|---|
| Open problem: symptom, findings, attempts | the GitHub issue (`issue-tracker` skill) - **not** a doc |
| Settled, reusable gotcha + its fix | `docs/known-issues.md` (new KB-nnn, or update an existing status) |
| Command / prerequisite / gotcha | `docs/build-and-test.md` |
| Tool location, availability, how to verify it | `docs/tools.md` |
| Config / registration fact | `docs/config-formats.md` |
| Design or process choice | `docs/decisions.md` |
| Directory / entry-point change | `docs/project-map.md` |
| User preference or feedback | auto-memory (not docs) |
| Repeatable workflow with no home | update a skill; create a new one only if distinct and recurring |
## Entry rules
Include symptom, component, rev (`git rev-parse --short HEAD`, +wip if dirty), cause (if confirmed), evidence command, status, remaining uncertainty. <=300 tokens. No code blocks, no machine paths.
## Decay check
If the task contradicted a doc, fix it and mark the old claim Superseded. If you changed a path/command a skill cites, update the skill. Touch `docs/INDEX.md` only when adding or removing a file or skill. Update the task's block in `docs/session/ACTIVE.md`.
