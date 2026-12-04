# Known issues / debugging knowledge base

Grep by symptom: `rg -i "<keyword>" docs/known-issues.md`. One entry ≈ 100–250 tokens. Statuses: Unverified · Investigating · Reproduced · Root cause confirmed · Resolved · Regression verified · Superseded.
Entries recovered from auto-memory carry their original date; evidence I re-checked is stamped "re-verified 2026-11-29 @972cbaf+wip". Add new entries at the bottom with the next KB number.

### KB-001 — Rebuilt DLL change not visible in game
- Component: launcher/loader. Status: **Resolved** (2026-11-25, from memory).
- Cause (confirmed then): `CSGO Launcher/loader.ini` `dll=` pointed at a stale `build\resolver-policy-make-x86` build.
- Re-verified: `loader.ini` now points at `..\Skeet-hook-source\build\native-core-x86\bin\skeet_client.dll`.
- Check first when "my change doesn't show"; game must be fully restarted to load a new DLL.
- Verified 2026-11-30, ed6627e+wip. The launcher log recorded a null reference before the DLL load attempt. InjectionFlow.FindGame could dereference a missing MainModule during process startup. It now keeps polling while MainModule is unavailable. Launch failures log the exception stack. Rebuilt the launcher and passed all 27 fixture checks. Live startup retry pending.

### KB-002 — Injection fails: "Menu requires an existing configuration descriptor"
- Component: config registration. Status: **Resolved** (2026-11-27, from memory); cause re-verified.
- Cause: settings descriptors registered only in `src/rage/settings.cpp` `rage::initialize_global_settings`, which has no call site (`rg` 2026-11-29; only a comment in `config_initializers.cpp:32` mentions it). Real startup registration is `src/client/config_initializers.cpp`.
- Throw sites: `src/menu/bound_menu_controls.cpp:11`, `src/rage_config.cpp:10`.
- Fix pattern: register the hash in an initializer that actually runs. See `config-formats.md`.
- Uncertain: whether `rage::initialize_settings` (non-global) is also dead — not checked.

### KB-003 — Link error "Permission denied" on skeet_client.dll
- Component: build. Status: **Root cause confirmed** (from memory): the injected DLL is locked while CS:GO runs.
- Fix: close the game, rebuild. Not a toolchain problem; don't clean the build dir.

### KB-004 — Orphan/stale test executables in build dir
- Component: tests. Status: **Reproduced** 2026-11-29.
- `build\native-core-x86\skeet_anti_aim_config_tests.exe` has no entry in `cmake/port-tests.cmake`; three registered tests (scanning_geometry, jitter_feedback, render_scratch) had no exe. Other exes date back to 11-23..11-28, so a pass may not reflect current sources.
- Mitigation: build the specific target before running. Open: why those three weren't built (not investigated).

### KB-005 — Auto-memory points at a handoff file that does not exist
- Component: documentation. Status: **Superseded/stale** 2026-11-29.
- Memory notes `native-aa-progress`/`native-means-cpp` cite `handoff-native-antiaim\HANDOFF.md`; that directory is absent from the project tree. The live handover file is now `docs/session/ACTIVE.md` (`docs/session/HANDOFF.md` was removed 2026-12-01, D-011). Treat those details as unrecoverable from disk; rely on source + git. Don't fabricate the lost handoff content.

### KB-006 � Rage: no shot at charging/fakelag-peeking targets, body shots lost with unresolved head, defensive AA
- Status per issue (2026-11-29): #1/#4 **patch implemented, behavior unverified in game**; #3 **likely cause source-confirmed, patch implemented, unverified in game**; #2 **unresolved** (one runtime branch open).
- Test status: port tests 14/14 pass (`skeet_rage_record_hold_tests` is new). They cover pure policy only (allowances, lag-comp window, body fallback selection); NOT the engine-bound pipeline, so nothing about in-game firing is tested.

**Source-confirmed**
- Issue #3 (2026-12-02, `02048d8+wip`): the former impact range check could independently discard a raw attempt counter above two. The working tree compares normalized sides in `rage/shot_feedback.cpp`. Status: Implemented-unverified.
- `record_freshness_allowance` = last observed choke step+1 (floor 2). A target with no prior choke that suddenly stops sending gets 2 ticks. Past that: `extrapolated_tick` (rage/record_candidates.cpp) returned -1, `capture_extrapolated_record` fallback failed, `single_target.cpp` returned no ticks -> no candidate.
- Held records are not caught by the `firing_readiness.cpp` forecast gate: it applies only to points flagged 0x30 (extrapolated 0x10 / alternative-modeled 0x20 via `prepare_target_record_policy`); an un-extrapolated held record carries neither. `near_tick` is Valve's lag-comp window test (`|correct-(tickcount-targettick)|>0.2`, source-sdk-2013 `player_lagcompensation.cpp` StartLagCompensation) and only gates the not-yet-ready-weapon branch, never a ready weapon.
- Server: outside the window the client tick is replaced by `now-correct`, and BacktrackPlayer takes the first record with simtime <= target time, so a target whose newest record is older than that is shot at its newest record. Applicability to CS:GO is by SDK-2013 analogy; CS:GO's own server code was not available.
- With the experimental "validate records" option ON, `record_time_valid` still rejects records outside the 0.2s window (held records included) by design; the patch does not relax it.
- Body fallback: `select_rage_points` built the body alternate (candidate flag 8) only when `prefer_body`. A head primary failing the final hitchance (unresolved head) was then dropped together with the already-admitted body point (`select_target_for_shot` fallback needs flag 8).

**Implemented**
- `held_record_allowance` (budget-bounded) for un-extrapolated newest records; forecasts beyond one choke cycle hold the newest record (`lagcomp/extrapolated_record.cpp`); same allowance in `record_candidates.cpp` and `single_target.cpp`.
- `select_target_points` always keeps the best chest/stomach point as fallback. It is tried only after the head fails the real final damage/hitchance evaluation.
- Defensive: change-triggered `DEFENSIVE_TRACE` diagnostic in `track_behaviour` (SKEET_DIAGNOSTICS).

**First-qualified-command refactor**
- Verified in source and offline fixtures, 2026-12-01, ed6627e+wip. Acquisition keeps the bounded forecast and newest eligible held pose on the same command. Final selection tries body and record alternatives before moving down the ranked targets. Record validation remains configurable.
- The configured damage threshold is shared by scan and commit. Refined points and buffered repairs are traced again. A queued shot keeps its original command and ID when its geometry is repaired.
- The resolver waits for shot evidence and learns from a miss only when the observed ray supports a pose-dependent explanation. HOLD logs summarize consecutive commands with the same reason.
- 2026-12-01, `02048d8+wip`. Session `1733324462236575` commands `83883` through `83887` tested chest only. Command `83888` selected stomach on the same record. `select_rage_points` dropped admitted points from other groups when a regular body point won. It now retains a different-hitgroup point when an alternate slot is available and the current alternatives cover only the primary group. `skeet_rage_record_hold_tests` fails for regular and safe chest primaries before the fix and passes after. The scan log lacks the discarded points, so same-command stomach hitchance remains unverified in game.
- Unresolved in-game. The existing archive cannot establish qualifying ticks or provide the before/after scan-time and hit comparison.

**Defensive AA (issue #4)**
- Historical cause: the angle override required a tick-base drop greater than three or a local simulation-time rollback. An armed profile could stay idle or apply briefly. Phase 4 also returned when all regular angle modes were Off.
- Verified in source, 2026-11-30, ed6627e+wip. tick_shift_owner_phase1 publishes the current mode for phase 4. command_owner_phase4 applies eligible defensive angles as soon as Double Tap and the selected triggers allow it. An empty mask passes. On peek follows active Quick peek assist, including its hotkey. Defensive angles can run with regular angles Off. Air-crouching Default inherits In-air before Global. Since 2026-12-01, an active defensive snap requests the tick-base shift (`0x80000`) itself and no longer needs an LC breaker condition. The LBY breaker pauses while Double Tap recharges. Saved config IDs are unchanged.
- In-game verification pending for toggle transitions and airborne profiles. Feature request draft: Investigate defensive flick once a reference or precise expected behavior is available.

**Captured poses during defensive flicks (issue #3)**

- Verified offline, 2026-12-03, `aaed1c0+wip`. A historical request can resolve to a different captured tick. Rage acquisition uses that capture's tick when it is inside the rewind window. Exact endpoint requests preserve the capture's primary and alternate hitbox matrices. Candidate collection and lookup skip same-tick captures and stop at a recorded discontinuity.
- Stock replay holds the previous angles across missing ticks when the capture matches the start of the replay and the observed change reaches 45 degrees of pitch or 60 degrees of yaw. Rage acquisition bypasses buffered history while an observed simulation rollback leaves the live tick behind the newest capture.
- `skeet_rage_history_tests` covers capture selection, rewind tick mismatch, pitch and yaw changes, yaw wraparound, and rollback recovery. In-game hit rate remains unresolved.

**Airborne defensive AA and stale shot records (historical)**

- Verified live, 2026-12-01, `ed6627e+wip`. Session `1812043338907006`, epoch 3, target 7. All 11 unconfirmed shots had nonzero recorded vertical velocity. Commands `195833` and `195849` reused simulation tick `111629` and identical origin at ages 20 and 36, both at 100% estimated hitchance. Replay with `python tools/resolver_report.py "<game dir>" --command 195849` from `Skeet-hook-source`.
- Verified in source. `simulation_tick_span` clamps negative deltas to zero. `prepare_history_capture` requires a new tick above the ring head for insertion. `target_history_is_usable` can accept that ring before checking live simulation time. A rollback can therefore leave the previous pose eligible.
- Implemented in `ed6627e+wip`. Detect backward airborne simulation ticks before time restoration, retire the old ring, and wait for an advancing raw-simulation update. Acquisition and final selection reject pre-boundary receives. The first recovery pose must pass record timing and geometry validation. Buffered commands referencing the old timeline lose their attack bit before send and their pending shot is retired.
- `AIRBORNE_ROLLBACK`, `AIRBORNE_ROLLBACK_SHOT`, and `AIRBORNE_ROLLBACK_CANCEL` retain raw, selected, and committed timing in shot diagnostics. Verified offline. The DLL and four targeted regression suites built and passed. In-game rollback and recovery validation is pending.

**Uphill rays crossing hitgroups**

- Verified live, 2026-12-01, `ed6627e+wip`. Session `1783627423144004`, epoch 2, target 6. `RAGE_POINT_GROUP` sequences `171581`, `171589`, and `171597` show head rays entering chest first while chest was enabled. The retained head alternatives failed final hitchance on commands `51395` through `51398`. Shot `51400` fired uphill after selecting an alternate body point.
- Source verified. `scan_candidate` discarded any first intersection whose group differed from the aim-point descriptor. It now tests the actual group against its regular or safe mask and uses the first hit for damage and hitbox identity. Refined points also check the actual mask. Verified offline with the uphill geometry fixture, record-hold, resolver observation, and diagnostic transport tests. The rebuilt DLL is at the configured launcher path. Live verification is pending.

**Pistol hitgroup selection and On Shot Anti-Aim timing**

- Verified live, 2026-12-01, `ed6627e+wip` (loaded build `e230184e`). Session `1783627423144004`, epoch 3. Five-SeveN command `74897` had primary ready, 109 estimated head damage at minimum 7, and 100% final hitchance at minimum 60%. On Shot Anti-Aim mode 2 suppressed readiness. The old capture lacks the minimum-damage override flag. Three nearby shots (`74875`, `74886`, `74898`) timed out without a matched impact.
- Source verified. With the override active, a ready weapon can use ordinary command timing during the on-shot hold if the record is valid at that tick. Pistol scans without a body preference try both safe and regular heads before body. The automatic body countdown no longer applies to pistols. `RAGE_NOFIRE` records readiness and override state. The shot mirror records the committed hitgroup in `RAGE_SHOT_POINT`. Live validation is pending.

**Unresolved hypotheses**
- 2026-11-30, `ed6627e+wip`: source-confirmed missing regular fallback when a safe primary wins with prefer-safe OFF (safe points receive a priority bonus regardless of that preference). `select_target_points` now retains that fallback; forced-safe scans still contain no regular points. `skeet_rage_record_hold_tests` reproduced two failures before the patch and passes after; full core link check and DLL link pass. In-game validation pending. Existing logs contain a settled Scout rejection at minimum 7 (`seq=294086`, inaccuracy 0.003001, damage 22). `FINAL_HC_RAW` reports 11 hits/19 votes before rejection at 77%, despite the summary reporting zero. That encounter is not proven to be caused by the fallback bug; earlier high-inaccuracy samples are not its explanation.
- Delay shot (`firing_readiness.cpp`): re-arms only with choke 0 and `last_delay_marker+1 != marker`; it cannot fire twice in a row, but repeats when the following tick's shot fails on its own. Not shown to be the blocker.
- Peek-profile logging (`SKEET_RAGE_PROFILE`) records which gate held each tick (`no_point`/`final_reject`/`delay_or_retained`/`not_ready`); `RAGE_NOFIRE` (SKEET_DIAGNOSTICS) records record flags and branch state per no-fire command. Together they capture the unresolved rage decisions.

### KB-009 — Buybot: shared loadout slots refuse weapon aliases (Five-SeveN)
- Status: **Verified in game by the user**, 2026-12-02. Offline tests and the DLL link passed at `02048d8+wip`.
- Symptom: the Buybot bought everything except the "Tec-9 / Five-SeveN / CZ" secondary.
- Evidence, game binaries (not docs): `scripts/items/items_game.txt` gives `weapon_fiveseven`,
  `weapon_tec9` and `weapon_cz75a` all `item_sub_position "secondary3"` with
  `item_shares_equip_slot "1"`. `buy <alias>` on a shared slot only succeeds for the item
  actually equipped in that loadout slot, so `buy fiveseven` is refused whenever the CZ75 is
  the equipped secondary3 (and vice versa). The same applies to Deagle/R8, M4A4/M4A1-S,
  MP7/MP5-SD, XM1014/Sawed-Off, Galil/FAMAS and the default pistols.
  `fiveseven`, `cz75a`, `revolver` and `mp5sd` are not even present as strings in `server.dll`;
  its alias table uses the 1.6 name `fn57`.
- Fix: the buybot now buys by **loadout position**, `buy <pos> <pos>`, which is the mechanism
  skeet's own Rebuy fix already used (`src/misc/rebuy_fix.cpp` numeric buy). Positions come from
  the server.dll table that pairs each alias with its slot: SECONDARY0..4 = 2..6,
  SMG0..4 = 8..12, RIFLE0..5 = 14..19, HEAVY0..4 = 20..24, GRENADE0..4 = 26..30,
  EQUIPMENT0..4 = 32..36. A position buys whatever the player has equipped there, so no alias,
  no per-team alias and no fallback alias is needed.
- Also changed: the whole wishlist goes out as one command batch per tick instead of one item
  per 0.25 s, and a held knife is restored with a trailing `slot3;` so purchases do not take the
  hands. `skeet_buybot_tests` (policy, adapter ABI, menu) pass; DLL links.
- The user confirmed the buybot changes work in game. The report did not specify individual purchase scenarios.

### KB-007 - HvH.gg Essentials restrictions and manual probes
- Status: **Source verified in full; server bypass unresolved**, updated 2026-12-02. External revision `e63b2a5e77606281e72f47c8c3c9faabec37b84e`; local `ed6627e+wip`.
- Evidence: [plugin source](https://github.com/HvH-gg/CSGO-Essentials/blob/e63b2a5e77606281e72f47c8c3c9faabec37b84e/addons/sourcemod/scripting/hvhgg_csgo_essentials.sp), `OnPlayerRunCmd`/`OnPlayerRunCmdPost`: living-player roll forced zero; fake-duck restriction only clears bullrush; no explicit finite-angle check. No confirmed live-player bypass. SDK-2013 validation is comparative evidence only.
- Selector: first in Miscellaneous, hash `0x9A020101`, defaults Off. Roll control, NaN pitch/yaw, standalone duck cycle. User reported original probes ineffective; old strip-only mode never initiated crouching. Replacement holds/releases duck for 0.5 s, caps choke at min(budget,14), pauses in air/jump/attack/use. Angle probes run after phase8.
- Logging starts on selection/config reload: `skeet-restriction-tests.log` in game working directory, or existing diagnostic log. `RESTRICTION_SELECT`, `RESTRICTION_TEST`, `RESTRICTION_FINAL` include test names, immediate status changes, periodic samples, skip reasons, before/after angles, raw/saved angle bits, NaN flags, checksum, choke/send and observed local duck. Final capture is not server acceptance.
- Validation: DLL/all-source link check built; restriction-probe and buybot/menu tests pass, including log cadence/transitions, command isolation, duck cycle and config round trips. Menu fixture logs verified on disk. In-game fix validation pending; no cvar detection.
- Per-restriction verdict from the full plugin source (read verbatim 2026-12-02, same external rev). Four of the five are airtight against anything a client can put in a usercmd; only fake duck has a design gap, and it is off by default:
  - `hvh_restrict_untrusted_angles` (default 1): **saturating clamps, not wraps** - pitch `>89 -> 89`, yaw `>180 -> 180`, roll `>90 -> 90`. A yaw outside +/-180 therefore collapses to exactly +/-180, which is a loud tell rather than a wrap. Harmless for us: `normalize_movement_angle` (`src/movement/steering_math.cpp:74`) wraps, and `src/anti_aim/angles.cpp:12` uses `std::remainder(v, 360)`, so our yaw is always in range and never meets the clamp. NaN is false for both `>` and `<`, so NaN pitch/yaw passes all three clamps untouched - that is why `nan_pitch`/`nan_yaw` exist, and why they must run after phase 8 (our own normalizer maps NaN to 0).
  - `hvh_restrict_body_lean` (default 1): `if (angles[2] != 0.0) angles[2] = 0.0;`. NaN `!= 0.0` is **true**, so NaN roll is zeroed too - a `nan_roll` probe would be pointless. `OnPlayerRunCmdPost` copies `v_angle[2]` through unchanged, so the pre-hook is the only roll kill, and there is no client-side write path to `v_angle`. **Airtight.**
  - `hvh_restrict_extended_angles` (default 1): `OnPlayerRunCmdPost` only (credited to `r4klatif/extended-angle-fix`); writes `v_angle` <- (`m_angEyeAngles[0]`, `m_angEyeAngles[1]`, previous `v_angle[2]`). Moot locally - extended yaw was dropped 2026-11-26.
  - `hvh_restrict_fake_duck` **defaults to `0`**, i.e. off unless the operator enables it, and when on it only clears `IN_BULLRUSH`. A negative `duck_without_bullrush` result therefore proves nothing until the cvar is known to be `1`.
  - `hvh_restrict_ax` (default 1): the `// ax fix` branch forces Prop_Data `m_bLagCompensation` back to 1 on every live cmd, so any clear is re-set each tick. The source never defines "AX", and the property is server-side with no client write path. **Airtight** through the cmd path.
- Every branch sits behind `if(!IsPlayerAlive(client)) return Plugin_Continue;` - nothing is restricted while dead. For a live player `OnPlayerRunCmd` returns `Plugin_Changed` unconditionally, so SourceMod writes back every out-param each tick whether or not a clamp fired.
- **Cvar detection needs no code**: all five are `FCVAR_NOTIFY | FCVAR_REPLICATED`, so the live values are readable straight from the client console (`hvh_restrict_fake_duck`, `hvh_restrict_body_lean`, ...). Read them before running a probe; in-hook auto-detection is still unimplemented.
### KB-008 — Lua trial port: what only the game can settle
- Component: `lua/extended_yaw.lua`, `lua/persistence_extras.lua` (D-007). Status: **Implemented-unverified**, 2026-12-01, `ed6627e+wip`. Tracked in `docs/session/ACTIVE.md`.
- Offline suites pass under the pinned LuaJIT, so install/take-over/uninstall all execute for real; the host stubs the in-process ffi address restrictions, so it proves nothing about the live hook.
- **Hypothesis** — the `buf-48`/`buf-44` stack offsets and the `VClient018` index-24 slot come from a third-party RE of this same client build. A differing build fails the range checks (backups 0..7, new 1..62) and the hook falls through without extending: inert, not a crash. Settle with `binary-analysis`.
- **Unresolved** — whether CS:GO writes CLC_Move `num_new_commands` after the serialise loop. If before, raising the stack local does nothing and the tail is dropped silently.
- **Unresolved** — the `client.dll` `WriteUsercmd` signature match; whether the tail desyncs beyond the 60° body limit; whether pose parameter 12 is the landing one on this build; ladder speed and LBY-breaker interval feel.
- To try: copy `lua/*.lua` into the game working directory under `lua\`, enable them in the menu script list, use the Lua tab.

### KB-010 — Anti-aim settings that silently did nothing
- **Superseded** (2026-12-03, `aaed1c0+wip`). The entire AA menu and runtime were restored
  to upstream `972cbaf`. The notes below describe the former native extensions.
- Fixed port/logic bugs: `angles.cpp` "Add yaw" read `AngleExtrasRuntime::side`, written only inside
  the body-yaw block, so it added 0 whenever Body yaw was Off — it now takes the side from the yaw
  modifier's own sign (parity breaks a tie); the struct and its global are gone.
  `extras_modifier` case 6 (Range + Rotate) divided the phase by 5 instead of 4, so `range_min` was
  unreachable (stock `apply_yaw_jitter` case 6 uses 4; pinned by `anti_aim_builder_test`).
  `command_owner.cpp` LC breaker "Can't shoot" computed `ticks(next_attack - sim - 1.0f)` —
  one *second* (≈64 ticks) inside the time→tick conversion instead of one tick, so it only ever
  fired for AWP/SSG. Now `ticks(next_attack - sim) - 1`.
- `restrict_switch` returned true immediately on `exploit < 0`, so "Delay tick" was inert without
  Double tap / On shot AA. The exploit gate is removed; the parameter went with it.
- Menu: "Freestanding body yaw" is hidden unless Yaw base = At targets, because
  `body_freestanding.cpp:solve_covered_body` returns false on `yaw_mode_2c != 1` and only the
  shot-command animation solve is left. Ticking "Override global" on a state that was never
  configured now inherits Global instead of leaving every mode Off (`AntiAimMenu::override_changed`;
  it skips a state whose pitch/yaw/body cell is already set).
- Deliberately unchanged: `active_exploit` maps tick-shift mode 3 (Fake peek) to -1, so defensive
  anti-aim and the LC breaker stay off during Fake peek — confirmed intended 2026-12-02.
  Per-condition cells (stock numbers *and* the modifier/body extras) are still only read when
  Override global is set; that is the "configure the state, then activate it" workflow, and making
  the extras condition-local would let their zero defaults override Global with no Default sentinel.
- Not verified: no in-game test. Angles changed, so Add yaw, Range+Rotate, LC breaker and Delay tick
  all need a live HvH check. `skeet_anti_aim_builder_tests` pass; `skeet_client.dll` links clean.

### KB-011 - Embedded rage reference image

- Verified statically on 2026-12-03 at `aaed1c0+wip`. In the supplied `gamesense.dll`,
  PE resource `BINARY` / 102 / 1049 starts at RVA `0x5FCA08`. Its length is
  `0x2FC000` and its SHA-256 is
  `d259472fd84e47d00975666b205fbacb68bb196303e1edd998655abf42c2802c`.
  Extract with pefile's `get_data(rva, size)` and disassemble as flat x86 at `0x43310000`.
- At `0x4341E3F4`, `push 6` precedes the remainder store at `0x4341E3F6`,
  matching the existing record-preparation anchor.
- `0x434803E5` through `0x434804E2` matches the descriptor identities in
  `Skeet-hook-source/src/rage/owner_settings.cpp`. Minimum damage, override damage,
  and multipoint scale have immediate defaults of 10, 10, and 90.
- `0x43402E76` onward allocates two `0x1800` spread planes and stores their pointers
  at `0x43478C60` and `0x43478C64`. The first loop loads `0x100` iterations.
  See `Skeet-hook-source/src/rage/spread_storage.cpp`.
- `0x433604A7` stores the 32-sample estimate on the candidate. The ranker at
  `0x433604B6` reads the temporary point's chance initialized to 1.0 at
  `0x4335F7F8`. Point selection then overwrites the candidate. `scan_candidate`
  now uses the estimate for ranking and leaves the firing threshold to the
  final hitchance check.
- The alternate branches at `0x4336077F` and `0x433607F9` depend on the body and
  safe preferences. `select_rage_points` keeps those alternates and fills an
  available slot with a different hitgroup when needed. See the AWP trace in
  `docs/weapon-audit.md` and `skeet_rage_targeting_tests`.

### KB-012 — Neverlose script: `bad argument #3 to 'constructor' (invalid argument)`
- Symptom: a Neverlose script (e.g. Persistence Legacy) fails at `[string "compat"]:177` in `group:add`.
- Cause: native `ui.new_*` (`UiModule::parse_target`, `0x4341E5EF`) rejects a name of 124+ bytes
  (`"Lua".."B"..name` must fit a 128-byte key). The adapter passed `group path / label`, which
  deep groups or colour-coded labels overflow.
- Fix: `control_name` in `src/script/neverlose_compat.inc` falls back to the bare label, then
  truncates at a UTF-8 boundary. Covered by `tests/lua/neverlose_compat_test.lua`.
  Status: **Implemented-unverified** in game, 2026-12-03.
- Next failure, `compat:67 attempt to perform arithmetic on local 'value'`: pui's `update` calls
  `list:set(list[#list])` (nil when emptied, else an entry name). `item:set` for lists now maps a
  name to its index and ignores nil.
- Next, `compat:197 bad argument #4 to 'constructor' (function expected)`: Neverlose allows
  `group:button(label)` with no callback; the adapter now passes a no-op to `ui.new_button`.

## Neverlose script bar/decoration ignores clicks
- Symptom: a Neverlose script's own menu bar (e.g. the Persistence bottom nav) draws, but clicking it does nothing.
- Cause: the script reads a `ui.get_style` slot the adapter did not know ("Selection"), got nil, and errored inside its pcall'd render loop on hover, before its click check ran.
- Fix: `ui.get_style` in `src/script/neverlose_compat.inc` answers every slot and falls back to the text colour. Covered by `tests/lua/neverlose_api_test.lua`. Verified offline 2026-12-04; not yet in game.

## Clicks on a Neverlose script window reach the skeet menu / game
- Fix (2026-12-04): host extension `client.block_mouse(x, y, w, h)` (`src/script/client_queries.cpp`) registers a rect for ~150 ms; `input::Runtime::dispatch` (`src/input/dispatch.cpp`) keeps presses and wheel inside a live rect from skeet windows and the game, and masks the held button on later move messages (skeet derives presses from them). Lua `key_state` still sees the click. The NL script window registers itself, its popups and a 90 px band below it (script bars). Verified offline (Lua tests, CTest); not yet in game.
