# Index (Layer 1: routing)

## Skills (`.claude/skills/<name>/SKILL.md`) — load only on match
| Skill | Use when |
|---|---|
| `resume-work` | New/reset session, "continue", unclear what is in flight; also writing a handover. |
| `issue-tracker` | "Pin this as an issue", add a finding to `#N`, mark a regression, "what do we know about X", resume an issue. |
| `debug-rootcause` | Wrong behaviour or a crash with an unknown cause — before you start guessing. |
| `build-diagnostics` | CMake/compile/link/`-Werror` failure, "Permission denied" on link, change not visible in game. |
| `run-tests` | Run/add/verify tests (C++ port tests, Lua script tests, launcher tests, format check). |
| `config-validation` | Config load/save/persist errors, "requires an existing configuration descriptor", new setting not showing/saving. |
| `investigate-regression` | Something that used to work broke; need history + prior findings first. |
| `binary-analysis` | Verify a ported function against the original binary, resolve an address, struct offset or vtable index. |
| `cpp-review` | Review C++ diffs for correctness/resource/maintainability issues. |
| `record-knowledge` | Task finished with a reusable finding; docs seem stale or contradict source. |

## Docs (Layer 2–3: open on demand)
| File | Contents |
|---|---|
| `tools.md` | **Tool registry** — what exists, how to invoke and verify it, what to do when it's missing. Read before declaring a capability unavailable. |
| `project-map.md` | Directory responsibilities, where things live, entry points. |
| `build-and-test.md` | Verified build/test/format/launcher commands and gotchas. |
| `config-formats.md` | Config registration path, storage layer, export/converter pointers. |
| `known-issues.md` | Settled gotchas (KB-nnn). Grep it, don't read it whole. |
| `weapon-audit.md` | Retained weapon-failure audit, confirmed fixes, and offline verification. |
| `decisions.md` | Short architectural/process decision records. |
| `maintenance.md` | Staleness, supersession, verification-stamp conventions; who owns which knowledge. |
| `session/ACTIVE.md` | Active-work index: one short block per in-flight task, pointing at issues/commits/docs. |

## Who owns which knowledge (don't duplicate)
| Kind | Canonical home |
|---|---|
| Open problem: symptoms, repro, findings, failed attempts, acceptance criteria | **GitHub Issues** (`gh`) |
| Settled gotcha + its fix | `known-issues.md` KB-nnn |
| What is in flight right now | `session/ACTIVE.md` (pointers only) |
| Verified commands, prerequisites | `build-and-test.md` |
| Tool availability and verification | `tools.md` |
| Architectural/process choice + why | `decisions.md` |
| Reusable procedure | a skill |
| User preference, machine path, credential | auto-memory `MEMORY.md` — never `docs/` |

In-repo docs (`Skeet-hook-source/`): `CHANGELOG.md` (user-facing), `PROTON_PORT.md` (diagnostic
logging/buybot port scope), `RESOLVER_SETTINGS.md`. `CSGO Launcher/README.md` (launcher behaviour).

Root tooling: `tools/env-check.py` (capability probe), `tools/disasm.py` (flat-dump disassembly).

Status labels used everywhere (CLAUDE.md defines them): **Planned · Investigating · In progress ·
Implemented-unverified · Verified · Blocked · Complete**. Evidence labels in docs: Verified (with
date+rev) · Expected · Historical · Hypothesis · Unresolved · Superseded.
