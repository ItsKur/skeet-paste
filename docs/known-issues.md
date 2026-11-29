# Known issues / debugging knowledge base

Grep by symptom: `rg -i "<keyword>" docs/known-issues.md`. One entry ≈ 100–250 tokens. Statuses: Unverified · Investigating · Reproduced · Root cause confirmed · Resolved · Regression verified · Superseded.
Entries recovered from auto-memory carry their original date; evidence I re-checked is stamped "re-verified 2026-11-29 @972cbaf+wip". Add new entries at the bottom with the next KB number.

### KB-001 — Rebuilt DLL change not visible in game
- Component: launcher/loader. Status: **Resolved** (2026-11-25, from memory).
- Cause (confirmed then): `CSGO Launcher/loader.ini` `dll=` pointed at a stale `build\resolver-policy-make-x86` build.
- Re-verified: `loader.ini` now points at `..\Skeet-hook-source\build\native-core-x86\bin\skeet_client.dll`.
- Check first when "my change doesn't show"; game must be fully restarted to load a new DLL.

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
- Memory notes `native-aa-progress`/`native-means-cpp` cite `handoff-native-antiaim\HANDOFF.md`; that directory is absent from the project tree. Treat those details as unrecoverable from disk; rely on source + git. Don't fabricate the lost handoff content.
