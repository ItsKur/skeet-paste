# Agent instructions

Portable entry point for non-Claude agents (Codex, Hermes, …). **`CLAUDE.md` is the canonical
bootstrap** — read it first, then `docs/INDEX.md`. Nothing here is Claude-specific; there is one set
of project knowledge and this file only tells you how to reach it.

Skills are plain Markdown at `.claude/skills/<name>/SKILL.md`, listed with their trigger conditions
in `docs/INDEX.md`. Claude Code loads one automatically when the task matches its `description`;
every other agent must `cat` the file itself when the trigger applies — the content is identical and
needs no Claude features. Some skills keep extra detail in a sibling file (e.g.
`.claude/skills/issue-tracker/reference.md`); read it only when the SKILL.md says to.

Resuming or handing over: `docs/session/ACTIVE.md`, plus the referenced GitHub issues. A handover is
written for an agent that will not repeat the investigation — decisions, source locations, open
questions and acceptance criteria, not reasoning.

Shell differences are the only real compatibility gap: commands in `docs/` are PowerShell
(`powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 ...`) because script execution
is disabled by policy on this machine. POSIX-shell agents must keep that wrapper. Python helpers
(`tools/env-check.py`, `tools/disasm.py`) run the same from any shell.
