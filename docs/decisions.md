# Decisions (short ADRs)

| ID | Date | Decision | Why / Evidence |
|---|---|---|---|
| D-001 | 2026-11-29 | Layered context: `CLAUDE.md` (bootstrap) → `docs/INDEX.md` → skills → reference docs → source. | Cut per-session context; see CLAUDE.md. |
| D-002 | 2026-11-29 | Search exclusions via root `.ignore` (ripgrep), not deletion or settings deny-rules. | Reversible; `rg --no-ignore` overrides. Build/third_party/runtime caches remain untouched. |
| D-003 | 2026-11-29 | Skills + docs live at project root (`.claude/skills`, `docs/`), outside the `Skeet-hook-source` git repo. | Root is not a git repo; repo history stays untouched. Revisit if root becomes a repo. |
| D-004 | 2026-11-29 | Tests are run as standalone exes (exit code) after building the specific target. | `port-tests.cmake`; stale exes are a known trap (KB-004). |
| D-005 | historical (2026-11-25) | Keep one incremental build dir; never clean between patches. | Comment in `build.ps1`. |
| D-006 | historical (2026-11-26) | Auto-memory holds user preferences/feedback; `docs/` holds verifiable technical facts. Don't duplicate. | Avoids two sources of truth. |
