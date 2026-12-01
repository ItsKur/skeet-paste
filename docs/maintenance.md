# Keeping docs trustworthy

1. **Authority order**: current source & reproducible output > `docs/` > auto-memory > old conversation claims.
2. **Stamp** verified facts with date + rev: `git rev-parse --short HEAD` (one repo, at the root) (note "+wip" if `git status --short` is non-empty). Unstamped = unverified.
3. **Label** every claim: Verified / Expected / Historical / Hypothesis / Unresolved / Superseded. Never promote a hypothesis to fact without a command or test that shows it.
4. **Update, don't append**: edit the existing entry; on replacement mark the old one `Superseded by KB-nnn` and keep a one-liner. Merge duplicates.
5. **Reference, don't copy**: cite `path:symbol`, not code blocks. Docs list file names; line numbers go stale (use symbols where possible).
6. **Stale-reference check** (cheap, run when touching docs):
   `rg -o "\`[A-Za-z0-9_./\\-]+\.(cpp|hpp|cmake|py|ps1|md|ini)\`" docs .claude -N | sort -u` then confirm each exists (`Test-Path`/`rg --files`). Paths in docs are relative to the stated root.
7. **Contradiction found** (doc vs source): fix the doc now, add/modify a KB entry only if the mistake could be repeated.
8. **Ownership**: each kind of knowledge has exactly one home - see the table in `docs/INDEX.md`. Open problems go to GitHub Issues, not to a doc.
9. **Budget**: bootstrap ≲1k tokens, each skill ≲800, `session/ACTIVE.md` block ≲6 lines, KB entry ≲300. Split or trim before exceeding.
10. **No machine paths/credentials** in `docs/` or skills; machine specifics belong in auto-memory.
