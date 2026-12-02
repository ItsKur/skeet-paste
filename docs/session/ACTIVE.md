# Active work index

One block per in-flight task, ≲6 lines. Delete a block once its final state is recorded in its
issue, a KB entry or a commit — this file never grows. Details live behind the references, not here.
Update after a verified milestone, before ending a session, and on a real blocker.

Block format: `## <id> — <title>` then `Status` · `Last verified` · `Next` · `Blocker` · `Refs`.
Status words come from CLAUDE.md. Revs are `git rev-parse --short HEAD` (+`wip` if dirty).

---

## Anti-aim — silent-suppression audit
- Status: Implemented-unverified
- Last verified: 2026-12-02, `02048d8+wip` — six fixes in `src/anti_aim/` and `src/menu/anti_aim_menu.cpp`
  (Add yaw side, Range+Rotate divisor, LC breaker tick unit, Delay tick exploit gate, freestanding
  body yaw visibility, Override global inherits Global). `skeet_anti_aim_builder_tests` pass with two
  new cases; `skeet_client.dll` links.
- Next: live HvH — confirm Add yaw moves the yaw with Body yaw Off, Range+Rotate reaches range_min,
  LC breaker fires on a rifle, and Delay tick holds the switch without Double tap.
- Blocker: none. clang-format not on PATH this session, so style is unchecked.
- Refs: KB-010

## AWP — Late-session shot rejections
- Status: Implemented-unverified
- Last verified: 2026-12-01, `02048d8+wip`, session `1733324462236575`. Commands `83883`–`83887` checked chest only on record `70939`. Command `83888` selected stomach on that record at 71.9%. An offline regression reproduces the missing fallback and passes after the fix. The launcher DLL rebuilt as `741b4321`.
- Next: check same-command fallback and game fire feedback in the next routine capture. The archived vote for the discarded stomach point is unavailable.
- Refs: KB-006, `docs/weapon-audit.md`, `tools/resolver_report.py` with `--weapon-audit --command 83887` or `--weapon-audit --command 83888`.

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
- Status: Investigating. Receive-clock, attempt matching, record retention, miss attribution, learning lifetime and shot-record anchor changes are Implemented-unverified (2026-12-02, `0867712+wip`).
- Superseded: the earlier single-cause explanation overlooked an independent impact-counter gate. See KB-006 and the corrected issue comment.
- Latest checked: session `1784492222421880`, build `3d834980` matches the launcher build ID. Six shots yielded one confirmed hit, three obstruction classifications and two death outcomes. The offline report now shows three `RESOLVER_NO_LEARN` rows, all mode `0` and non-extrapolated. No learning update was logged. Pending-attempt and extrapolated-record behavior remain unverified.
- Offline replay verified: command `5850` had two recorded impacts after remap to `5858` and was classified as obstruction. The fixed `--last 1` filter now includes this session in both command reports. See `docs/build-and-test.md#archived-shot-reports`.
- Duplicate simulation records: isolated change `0867712` covers candidate selection and the lookup that converts a chosen tick back to a record.
- Refs: KB-006, commit `ed6627e`, issue #3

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
