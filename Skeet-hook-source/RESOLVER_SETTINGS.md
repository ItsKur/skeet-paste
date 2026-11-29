# Resolver settings

The per-setting resolver controls were removed from the menu. Enable
**RAGE → Other → Anti-aim correction** to run the resolver with the fixed
profile `resolver_runtime::fixed_profile` (`include/skeet/resolver_runtime/policy.hpp`):
Hybrid mode, bruteforce after 2 resolver misses, adaptive AA classification,
playback + pose formula, multi-offset side trace, weighted ensemble, session
learning, adaptive disagreement weights, recency-weighted brute sequence,
damage-weighted feedback, lethal body aim, logs and display off. Saved
resolver values in old configs still load but are ignored. The sections below
describe what each part of the profile does.
Movement states are inferred internally, including an estimated slowwalk state.

Auto prefers valid movement or formula evidence before combining other signals.
Hybrid combines available signals, Formula uses pose evidence, and Bruteforce
chooses among the existing center/left/right animation hypotheses. Missing or
conflicting evidence retains the original selection. Minimum signal support is
not a prediction of hit chance. Formula coefficients and trace-side heuristics
are experimental and need captured-session validation.

Automatic bruteforce defaults to two verified resolver-attributed misses.
Spread, obstruction, prediction errors, cancellations, missing geometry/impact
evidence, and duplicate outcomes do not advance it. Shots retain their firing
settings and source-record decision; player replacement and history resets
invalidate old feedback. A successful hit resets the consecutive miss count.

Learning defaults to **Persistent** for the new modes. **Off** and **Session**
are also available. Persistent data uses validated Steam identities, not player
slots; bots remain session-only. A versioned, checksummed `resolver.db` lives
beside the existing preset container. A background worker handles reads and
atomic replacement. Entries expire after 30 days; storage retains at most
1,024 players and 32 signatures per player. Invalid/incompatible data or I/O
failures leave session operation available. Legacy does not use learned data.

Lethal body aim compares accepted chest/stomach damage with target health.
The separate HP threshold is inclusive. Body scanning retains existing safe
point requirements, and explicit force-body settings continue to apply.

Compact logs report shot decisions and results in the console. Detailed logs
also emit policy evidence to the existing resolver diagnostic transport.
The display dropdown adds console stats, AA-change messages, or both.
Disagreement learning defaults to observation; adaptive weighting is opt-in.

Build the Windows x86 client and the `skeet_resolver_policy_tests` and
`skeet_resolver_menu_tests` CMake targets. These cover policy decisions,
feedback isolation, identity resets, persistence, and real menu controls.
Live accuracy improvement is not established by these regression tests.
