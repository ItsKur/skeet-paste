# Active work index

One block per in-flight task, ≲6 lines. Delete a block once its final state is recorded in its
issue, a KB entry or a commit — this file never grows. Details live behind the references, not here.
Update after a verified milestone, before ending a session, and on a real blocker.

Block format: `## <id> — <title>` then `Status` · `Last verified` · `Next` · `Blocker` · `Refs`.
Status words come from CLAUDE.md. Revs are `git rev-parse --short HEAD` (+`wip` if dirty).

---

## Native Defensive flick

- Status: Verified offline, 2026-12-04, `aaed1c0+wip`.
- AA → Other → Defensive flick defaults to off and saves with the config. It applies the reference's default angles during existing defensive windows when regular anti-aim can run and Lua supplies no hidden-angle override.
- The x86 DLL links and the hidden-angle, anti-aim menu, and menu persistence tests pass. In-game behavior still needs verification.

## Native Air lag
- Status: Implemented-unverified in game, 2026-12-04, `aaed1c0+wip`.
- Last verified: x86 DLL links and `skeet_anti_aim_menu_tests` and `skeet_menu_persistence_tests` pass.
- **AA → Fake lag → Air lag** uses the active choke limit while airborne and respects the Fake lag hotkey and forced-send rules. The checkbox is off by default and persists with the config.
- Refs: `src/network/command_owner.cpp`, `src/menu/anti_aim_fakelag_menu.cpp`, `skeet_anti_aim_menu_tests`.

## Neverlose Lua compatibility
- Status: Verified offline.
- Last verified: 2026-12-03, `aaed1c0+wip`. The x86 DLL links. The offline Persistence startup probe passed database initialization at line 23014 and imported the real PUI source. The probe ended at the clipboard module's native FFI initialization.
- Script windows: each NL script now draws its own draggable window on `paint_ui` (`new_window` in `src/script/neverlose_compat.inc`); its skeet `Lua / B` controls stay hidden but still save. Implemented-unverified in game; offline click test passes.
- 2026-12-04: `events` reworked to the NL core's Event semantics (callable toggle/count, `:call`, native-only skip list). Offline test passes, DLL links.
- 2026-12-04: reference library corpus gaps closed (render gradient/blur/shadow/poly/images, entity.get_entities + player methods, globals, common, ui.localize/get_binds, math/table extensions, chainable new_class). Corpus 89/122, rest offline-limited; DLL links.
- 2026-12-04: `ui.find("Aimbot","Anti Aim",...)` Angles/Fake Lag/Misc controls now write through to the stock skeet AA tab (were inert "detached" stubs). The offline test passes and the code compiles. The DLL link has not run yet because the game held the DLL. The body-yaw inverter side has not been checked in game.
- 2026-12-04: API surface widened (rounded rects, fonts, alpha modifier, 3D circles, msgpack, WinINet `network`, ragebot binds + `ui.get_binds`, `rage.exploit:get`/`inverter` from skeet state, entity writes, `group:value/hotkey/listable/texture`). `neverlose_api_test.lua` passes, corpus 89/122, DLL links. Nothing checked in game.
- 2026-12-04: Persistence nav bar fixed offline. `ui.get_style("Selection")` returned nil, so the bar errored on hover before reading clicks. All NL style slots now resolve from the window palette, whose accent follows skeet Menu color. `ui.get_icon`/`<name>` draw ~35 generic SVG glyphs (keyword-mapped FA names). An offline probe clicks slot 3, the tab switches and the page content changes. Compiles; the DLL link was blocked by the running game.
- 2026-12-04: no click-through for NL script windows (`client.block_mouse` + input dispatch filter, KB entry in known-issues). Icons are real Font Awesome Free 6.7.2 glyphs (139 + 41 Pro aliases, inline in the adapter); unknown names fall back to generic shapes. Contact sheet rendered correctly in Edge; DLL builds; CTest 10/10. Not yet checked in game.
- Next: verify Persistence startup and native-dependent features in game. Check the script window draws above the menu and clicks do not leak into an overlapping skeet menu.
- Refs: `docs/project-map.md`, `Skeet-hook-source/tests/lua/neverlose_compat_test.lua`

## Anti-aim ? Restore upstream stock
- Status: Verified offline.
- Last verified: 2026-12-03, `aaed1c0+wip`. Anti-aim menu and runtime match upstream `972cbaf`. The x86 DLL links and `skeet_anti_aim_menu_tests` and `skeet_menu_persistence_tests` pass.
- Next: live HvH verification of stock angles and Lua writes to global controls.
- Refs: KB-010

## Ragebot point ranking and damage
- Status: Verified offline, 2026-12-04 at `aaed1c0+wip`. DLL links; 9/9 CTest suites pass (buybot suite still has the old `rage::diagnostic_stop` compile error).
- handoff.md review: (1) hitbox traversal now skips missing indices so short custom models still reach legs; (2) the discarded `players.get` in `normal_chance` was removed, since every consumer allocates its own slot; (3) generation window ⊆ history window ⊆ server ±0.2 s, left unchanged and pinned by a test; (4) same-command alternate fallback moved into `evaluate_with_alternates`. It runs only when firing is ready (`0x400`).
- NL reducer (`fc_candidate_result`) ranking agrees with `rage_point_priority`: body pref, then shots-to-kill, then safe, then hitchance, then damage. Nothing was ported.
- Next: live capture. Check same-command fallback (primary fails final, alternate fires on that command), plus scan ranking and safe shotgun.
- Refs: KB-011, handoff.md, `docs/weapon-audit.md`, `Skeet-hook-source/tests/rage_targeting_test.cpp`, `tests/rage_history_test.cpp`.

## NL hidden (defensive) angles, Lua-driven
- Status: Implemented-unverified (offline Verified), 2026-12-04, `aaed1c0+wip`. The DLL links. `skeet_anti_aim_hidden_tests`, the NL compat test and the other Lua suites pass.
- Reverse-engineered from the original NL core (release `v1.1.6-neverlose` embedded image, base `0x412A0000`; consumer at `0x414E5855`). Angles are written only while local tickbase + 2 < the highest networked tickbase, i.e. in ticks enemies can't backtrack. Yaw = final yaw minus the hidden offset; pitch is replaced. IN_USE is skipped. Not ported: NL's default 7-step yaw cycle (0/45/90/180/-135/-90/-45). Inputs are Lua only, per the user: `rage.antiaim:override_hidden_yaw_offset/override_hidden_pitch` (NL compat) or `cmd.hidden_yaw/override_hidden_yaw` (skeet `setup_command`).
- Code: `src/anti_aim/hidden_angles.cpp`; tickbase max in `network/incoming_update.cpp`; applied after AA phase 4 in `client/command_owner_dispatch.cpp`, before the phase 5 shift batch copies the command.
- Next: live test with an NL script plus Double tap Defensive. Confirm the window opens after a shift and that the angles reach the batch.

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
- Status: Verified offline, 2026-12-03, `aaed1c0+wip`. The launcher DLL built. The resolver detection and both rage CTest suites passed. Fixtures cover sustained detection, low-delta yaw selection on rollback, exact poses, duplicate captures and rollback recovery.
- Historical resolver feedback and diagnostic findings in issue #3 predate the upstream revert at `aaed1c0`.
- Next: measure hit consistency against pitch-only, yaw-only and combined flicks during a live HvH session.
- Refs: KB-006, `Skeet-hook-source/tests/lagcomp_resolver_detection_test.cpp`, commit `ed6627e`, issue #3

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
