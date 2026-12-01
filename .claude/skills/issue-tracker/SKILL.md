---
name: issue-tracker
description: Track bugs/investigations in GitHub Issues. Use for "pin this as an issue", "add that to issue #N", "mark this a regression", "what do we know about X", "resume work on that issue", or before filing/closing anything.
---
# issue-tracker
GitHub Issues are canonical for **open** problems: symptoms, repro, findings, failed attempts,
acceptance criteria. `docs/known-issues.md` is only for **settled, reusable gotchas** (KB-nnn).
Never keep the same investigation in both; put a `#N` pointer in the KB entry instead.

`ItsKur/skeet-paste` is **public**. Never post machine paths, usernames, game accounts, config
dumps or log excerpts with paths. Offer before publishing anything the user did not ask you to post.

## Phrase → action
| User says | Do |
|---|---|
| "pin this" / "make an issue" | search first (below), then create *or* comment on the match |
| "add that to the issue" / "#12 maybe related" | `gh issue comment` — never rewrite the body |
| "mark this a regression" | add label `regression`, comment with the last-good rev |
| "what do we know about X" | search + `gh issue view <n> --comments`; report confirmed vs hypothesis separately |
| "resume work on #N" | `gh issue view N` for the body, `gh issue view N --comments` for the thread (empty output = no comments, not an error), then the newest `Next step` |
| "close it" / "that's fixed" | only with verification evidence; comment the evidence, then close |

## Before creating anything
```
gh issue list --state all --search "<2-3 symptom words>"
rg -i "<symptom>" docs/known-issues.md
```
A match exists → comment on it. Do **not** open a second issue for the same symptom.

## Writing
- **Body** = problem statement only, ≲150 words, from `.github/ISSUE_TEMPLATE/`. Written once.
- **Comments** = everything that accumulates. One comment per real milestone, never per tool call.
  Use the exact structure in `reference.md` (read it before your first comment of a session).
- Label every claim **Confirmed** (with the command/test that shows it) or **Hypothesis**.
- Status label is the single source of progress: see `reference.md` for the taxonomy.
- Reference `path:symbol`, commit shorthands and KB ids. Never paste code or full logs.

## Done when
The issue states the current status, the newest verified milestone, the next action, and any
blocker — and `docs/session/ACTIVE.md` has a one-line pointer to it (`resume-work` skill).

## Failure modes
- Opening a duplicate because you searched the title only — search symptom words.
- Rewriting the body on every update: churn, no history. Comment.
- Closing on "it builds". A green build is not functional verification (see CLAUDE.md).
- Posting a progress comment with no new fact. Say it in chat instead.
