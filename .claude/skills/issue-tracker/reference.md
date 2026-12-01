# issue-tracker reference

Read when writing an issue comment or choosing labels. Not needed to read an issue.

## Label taxonomy (small on purpose)
Pre-existing GitHub defaults stay. Add only these, and only one of each group:

- **kind**: `bug` · `enhancement` · `investigation` (no fix yet, gathering evidence) · `tech-debt`
- **state**: `needs-repro` · `in-progress` · `blocked` · `unverified-fix` (shipped, not confirmed in game)
- **flag**: `regression` (worked before — pair with `investigate-regression`) · `wontfix` · `duplicate`

Create a missing one with `gh label create <name> --description "<why>"`. Resist adding more:
component and priority live in the title and the newest comment.

## Comment template
Omit any heading with nothing new under it. Target ≲200 words.

```
**Status**: investigating | in progress | implemented-unverified | verified | blocked
**Milestone** (verified <rev>): what now demonstrably works, and the command/test that shows it.

**Confirmed**
- <fact> — evidence: `<command or tests/x_test.cpp>`

**Hypothesis**
- <claim> — would be settled by: <the check>

**Tried and rejected**
- <approach> — why it failed (keeps the next agent from repeating it)

**Next step**: one concrete action.
**Blocker**: <what, and what would unblock it> (omit if none)
**Refs**: `src/rage/firing.cpp:gate_shot`, KB-006, <rev>
```

Get the rev with `git rev-parse --short HEAD` (append `+wip` when `git status --short` is non-empty).

## First-time setup of an issue from an investigation
Body gets: what happened, expected vs actual, repro conditions (menu path + values, ping, map),
affected component, acceptance criteria ("closed when: …"). Everything discovered later is a comment.

## When gh is unavailable
Write the comment text to the scratchpad, give the user the `gh issue comment N --body-file <path>`
command, and record the pending publish in `docs/session/ACTIVE.md`. Do not silently drop the finding.
