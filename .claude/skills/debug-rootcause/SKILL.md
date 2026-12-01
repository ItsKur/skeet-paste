---
name: debug-rootcause
description: Find the root cause of a defect, crash or wrong in-game behaviour (not a build error, not a known regression). Use when something is broken, the cause is unknown, and you are about to start guessing.
---
# debug-rootcause
Build error → `build-diagnostics`. Used to work → `investigate-regression` first. Config/settings →
`config-validation`. This skill is for "it does the wrong thing and nobody knows why".

## Prerequisites
A symptom you can state in one sentence, and the rev (`git rev-parse --short HEAD`, `+wip` if dirty).

## Procedure
1. **Check prior art, 30 s**: `rg -i "<symptom words>" docs/known-issues.md`, then
   `gh issue list --state all --search "<symptom words>"`. Resume an existing record if one matches.
2. **State the claim to be falsified** in one line, with the observable that would disprove it.
   One hypothesis at a time. Written down, labelled Hypothesis.
3. **Locate the decision point** — the function that chose the wrong outcome:
   `rg -n "<menu label or setting name>" Skeet-hook-source/src` → the owning subsystem →
   `rg -n "<symbol>"` for its callers. Read line ranges, not files. `docs/project-map.md` has the map.
4. **Get evidence**, cheapest first:
   - Existing diagnostic logs: run with `SKEET_DIAGNOSTICS=1`, summarise via
     `python tools/resolver_report.py "<game dir>" --command <n>` (`docs/build-and-test.md`).
   - A port test that pins the suspected logic (`run-tests` → *Adding a test*). This is the only
     evidence that survives the session; prefer it for anything pure.
   - New logging **only** when the existing logs cannot answer the question, and only as a step
     toward the fix — never as the deliverable.
5. **Confirm, then fix the cause once** in the shared code. Grep every caller before editing.
6. **Verify**: the test or log line that was wrong is now right. A green build is not verification.
7. Record: `issue-tracker` comment (open problem) or `record-knowledge` → KB entry (settled gotcha).

## Hard rules
- Never report a cause you have not falsifiably checked. Hypothesis stays labelled Hypothesis.
- Adding diagnostics, writing docs, or filing the finding is **not** completing the fix. If the fix
  itself is out of reach, say exactly which requirement is unresolved (CLAUDE.md → Blocked).
- Don't widen scope. One symptom, one cause, one fix.

## Crashes and runtime errors
Injection crash → first suspect the config descriptor path (KB-002, `config-validation`).
Otherwise: the DLL is x86 MinGW, so a faulting address means little without the map. Get
`build/native-core-x86/bin/skeet_client.dll` + the crash address, use `binary-analysis` to locate
the function, and check the usual x86 suspects — uninitialised member, fixed-array overrun, a view
over a freed buffer, an exception crossing a game callback (`cpp-review` step 2 lists them).

## Escalate
After two falsified hypotheses with no narrowing, stop and report: symptom, both hypotheses and
how each was killed, the narrowest reproduction you have, and the one observation you cannot make.
