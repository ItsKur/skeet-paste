# Active work index

One block per in-flight task, ≲6 lines. Delete a block once its final state is recorded in its
issue, a KB entry or a commit — this file never grows. Details live behind the references, not here.
Update after a verified milestone, before ending a session, and on a real blocker.

Block format: `## <id> — <title>` then `Status` · `Last verified` · `Next` · `Blocker` · `Refs`.
Status words come from CLAUDE.md. Revs are `git rev-parse --short HEAD` (+`wip` if dirty).

---

## #1 — Players in the air are not shot at
- Status: Implemented-unverified
- Last verified: `ed6627e+wip` — airborne rollback guard added; `skeet_rage_record_hold_tests` and
  the resolver/diagnostic/scan suites pass. Policy only; the engine-bound firing path is untested.
- Next: live session, then correlate `AIRBORNE_ROLLBACK` with `AIRBORNE_ROLLBACK_SHOT` /
  `AIRBORNE_ROLLBACK_CANCEL` via `python tools/resolver_report.py "<game dir>" --last 1 --trace`.
- Blocker: needs the game running; the newest capture predates this DLL.
- Refs: KB-006, `src/lagcomp/`, `docs/build-and-test.md#archived-shot-reports`

## #2 — Min damage not respected at times
- Status: Implemented-unverified
- Last verified: `ed6627e+wip` — Min Damage Override uses ordinary timing when weapon and record
  qualify; pistols without a body preference try safe+regular head before body. Suites pass.
- Next: reproduce the Five-SeveN case (KB-006 command `74897`) in a live session.
- Refs: KB-006, issue #2

## #3 — Defensive AA is effectively unhittable
- Status: Implemented-unverified
- Last verified: `ed6627e` commit message — defensive snap yaw under edge yaw fixed, defensive
  triggers and global edge/freestanding added.
- Next: in-game check against a defensive-AA peer.
- Refs: KB-006, commit `ed6627e`

## Lua trial port (D-007) — extended yaw + persistence extras
- Status: Implemented-unverified
- Last verified: `ed6627e+wip` — `lua/extended_yaw.lua`, `lua/persistence_extras.lua`; both offline
  suites pass under the pinned LuaJIT (`docs/build-and-test.md#lua-script-tests`).
- Next: load both in game from the menu's script list and use the Lua tab; the unknowns that only
  the game can settle are listed in KB-008.
- Refs: D-007, KB-008, `lua/extended_yaw.lua` header

## Agent infrastructure overhaul
- Status: Complete (2026-12-01, `ed6627e+wip`)
- Last verified: skills discoverable; `env-check`, `disasm.py` and the build+test loop verified;
  IDA licensed and registered (`env-check --ida`: 12180 functions, Hex-Rays ready).
- Next: none. Pending user decision only: whether to migrate KB-006 findings into public issues
  #1/#2/#3 (declined 2026-12-01).
- Refs: D-008..D-013, `docs/tools.md`
