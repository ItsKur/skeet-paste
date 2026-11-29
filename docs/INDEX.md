# Index (Layer 1: routing)

## Skills (`.claude/skills/<name>/SKILL.md`) — load only on match
| Skill | Use when |
|---|---|
| `resume-work` | New/reset session, "continue", unclear what is in flight; also writing a handoff. |
| `build-diagnostics` | CMake/compile/link/`-Werror` failure, "Permission denied" on link, change not visible in game. |
| `run-tests` | Run/add/verify tests (C++ port tests, launcher tests, format check). |
| `config-validation` | Config load/save/persist errors, "requires an existing configuration descriptor", new setting not showing/saving. |
| `investigate-regression` | Something that used to work broke; need history + prior findings first. |
| `cpp-review` | Review C++ diffs for correctness/resource/maintainability issues. |
| `record-knowledge` | Task finished with a reusable finding; docs seem stale or contradict source. |

## Docs (Layer 3: open on demand)
| File | Contents |
|---|---|
| `project-map.md` | Directory responsibilities, where things live, entry points. |
| `build-and-test.md` | Verified build/test/format/launcher commands and gotchas. |
| `config-formats.md` | Config registration path, storage layer, export/converter pointers. |
| `known-issues.md` | Debug knowledge base (KB-nnn entries, statuses). Grep it, don't read it whole. |
| `decisions.md` | Short architectural/process decision records. |
| `maintenance.md` | Staleness, supersession, verification-stamp conventions. |
| `session/HANDOFF.md` | Active work state (overwrite in place). |

In-repo docs (`Skeet-hook-source/`): `CHANGELOG.md` (user-facing), `PROTON_PORT.md` (diagnostic logging/buybot port scope), `RESOLVER_SETTINGS.md`. `CSGO Launcher/README.md` (launcher behaviour).

Status labels used everywhere: **Verified** (checked, with date/rev) · Expected · Historical · Hypothesis · Unresolved · Superseded.
