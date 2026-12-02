# Weapon failure audit

Complete for the retained captures and offline verification at `02048d8+wip`. The x86 DLL at the path configured in `CSGO Launcher/loader.ini` was rebuilt with source ID `96de58b6073b250e2a52355ca04407a587c4be3f9e3e09632a4da6b7a3bf36b8`.

## What the archive shows

`Skeet-hook-source/tools/resolver_report.py --weapon-audit` processed 28 segments and 19 sessions from the legacy game directory and the workspace's `elevation-investigation`, `rage-refactor-baseline`, and `session-investigation` captures. The report matched 56,764 original-command observations. Only 237 carry a reliable weapon ID. Another 41,761 diagnostic rows lack a reliable original-command link. Four sessions retain a build hash. The remaining sessions retain shot rows without a build ID.

| Command | Weapon | Decision or outcome | Retained evidence |
| --- | --- | --- | --- |
| 83866 | Unknown | Damage below minimum | 33 traces, 17 zero damage and 16 below minimum. The highest was 55 against a minimum of 100. |
| 83887 | AWP (9) | Final hitchance rejection | Chest damage was 111 against a minimum of 100. Final evaluation had 16 successful votes in 38 trials, with 45 required out of 64. The 22 failures exhausted the failure budget of 20. The subsequent zero in the rejection summary reflects the early stop. |
| 83888 | AWP (9) | Published without matched game feedback | Client `FIRE` for shot 26, aimed at the stomach for 103 damage and 71.9% estimated hitchance. It timed out at 500 ms with zero impacts. The death classification and incoming hurt event leave its server outcome unknown. |

These commands belong to epoch 3, session `1733324462236575`, build `4e089c5c`. The longest known-weapon rejection runs in the retained data were 16 commands for SSG 08 (40), 11 for AWP (9), 10 for Five-SeveN (3), and eight for Tec-9 (30). All four were final hitchance runs. Their session totals were 98, 52, 25, and 13 final hitchance rejections, respectively. The longest unknown-weapon rejection run spans commands 71800–73329 in the same session. Weapon changes inside that run are unobservable. One zero-damage run lasted 699 commands, from 34864 to 35562. Those spans are consecutive observations, with epoch changes and command gaps ending a run.

Of 1,242 commands with a retained `FIRE`, 1,057 had matched game feedback, including cases where only the fire or impact was established. The other 185 lacked a matched game event. A client commit or publication does not establish delivery. A health delta, death classification, shared packet marker, or unmatched receipt does not establish the shot outcome. For a positive remap example, session `1778744253292954` retains shot 0 on original command 9315, the remap to 9323, and a matched `HIT` on 9323. The 83888 window retains neither a remap nor a rollback cancellation for shot 26. Its timeout cannot isolate packet delivery, event matching, or game-side timing.

## Ranked findings and fixes

1. **Shared point ranking dropped admitted alternatives.** In the AWP capture, commands 83883–83887 evaluated only chest on record 70939. Command 83888 used stomach on that same record. The working tree already contained the cross-hitgroup fallback fix in `select_rage_points`. The audit kept it and tightened the port test so a rejected chest must fall back to an admitted stomach point at exactly the damage and hitchance floors. The archive cannot tell whether the discarded point would have passed on the same command.
2. **Shared resolver body widening could bypass safe-only masks.** A resolver body scan could add regular chest and stomach to forced-safe settings, including when record policy removed all safe geometry. `widen_resolver_body_hitboxes` now preserves a safe-only or empty mask and keeps already-safe-only groups out of the regular mask. This affects every class that uses the shared resolver body scan. The fixture reproduced the violation before the fix. The archive lacks a reliable count of commands affected by it.
3. **Legacy safe shotgun checks used per-pellet damage against a shot-level minimum.** The safe geometry check in `scan_candidate` and the legacy safe final sample in `evaluate_final_hitchance_sample` now account for the whole volley, consistent with scan admission and the legacy regular branch. The fixture uses four pellets with 25.9 raw damage each. The final check accepts exactly 100 damage and rejects 101 after per-pellet truncation. The full-seed path already traces individual pellets. Retained rows lack a reliable weapon link for quantifying this defect in game. Legacy sampling still uses a representative ray for the volley.

## Paths reviewed

| Path | Source review and offline boundary |
| --- | --- |
| Shared settings and repair | `prepare_rage_scan_template` chooses override damage and clears delay-shot. Target preparation resolves the per-target threshold. Scan, refinement, and final selection use that threshold, with equality admitted. Buffered repair rebuilds candidates through the shared scan and final selection, checks weapon ID and entity address, and keeps the pending shot's original command and ID. Historical logs do not reconstruct hotkey state for every repair. |
| Snipers | `prepare_firing_branch` and `evaluate_firing_readiness` use predicted attack time. `finish_post_firing_movement` handles auto-scope, including the SSG 08 ground and speed branch. The retained sniper runs above reached final hitchance. Scope transition state is incomplete in the archive. |
| Pistols | `select_target_points` tries safe and regular head followed by body when there is no body preference. The automatic countdown does not force pistol body preference. `evaluate_fire_state` has a distinct queued-burst check for Glock and FAMAS. Five-SeveN and Tec-9 have linked final rejection runs. |
| Rifles and SMGs | The shared readiness path checks weapon switches, ammunition, player and weapon cooldown, and repeat-fire eligibility. `prepare_rage_command` also checks reload state. The archive cannot reliably attribute decisions to individual rifles or SMGs. |
| Shotguns | Reviewed legacy estimated damage and patterned spread in the scan, final selection, and buffered correction, plus full-seed per-pellet traces. Synthetic tests cover the confirmed legacy safe threshold defect. Pellet agreement with the game is unobservable in the retained captures. |
| Revolver | Reviewed secondary readiness, cocking and postponed primary fire, the attack-button-only commit gate, and the buffered repair exclusion. The archive supplies no reliably identified Revolver failure. |
| Zeus | Reviewed the 105 default damage floor, override precedence, body preference, range and damage scaling, and history path exclusion. The archive supplies no reliably identified Zeus failure. |
| Remap and cancellation | `process_feedback_command_phase4` retains the original command while updating the effective command. Rollback cancellation clears attack in both buffered copies and retires the matching pending shot. Feedback reconciliation uses original command and shot ID. The archive supplies insufficient evidence to attribute unmatched publications to either path. |

## Reproduction and verification

From the repository root, pass the legacy game log directory and any retained snapshot directories to `python -B Skeet-hook-source/tools/resolver_report.py <directories> --weapon-audit`. Add `--command 83866`, `--command 83887`, or `--command 83888` to see the linked diagnostic rows. The per-weapon tables count decisions once per original command. Scan trace counts cover rejected records with retained counters. Final point counts cover linked raw or rejection diagnostics, with a paired raw and rejection row counted once. Missing evidence limits both counts.

All nine Python report tests and all 15 x86 C++ port targets passed. Before the fixes, `skeet_scanning_geometry_tests` failed on the safe-only mask and `skeet_resolver_observation_tests` failed at the shotgun damage floor. The launcher-configured DLL linked after both fixes. Verification used saved logs and synthetic fixtures. Live reload, scope, delivery, and game event behavior remain unverified, and the capture files and saved settings were read-only throughout.
