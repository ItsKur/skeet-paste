# Selected Proton feature port

Source: `ItsKur/skeet-source-proton`, commit `e1ad8c8e2d346ecfac8af8b11a539c042006576b`.
Windows baseline: `makavtoJJ1/Skeet-hook-source`, commit `972cbaf4312a6cd0fb3f359adb8db446a76c6748`.

## Scope

- Opt-in asynchronous diagnostic logging: bounded queue, rotating main log,
  separate shot-event mirror, write/drop/rotation counters and shutdown drain.
- Observational shot publication, command remapping, event matching and feedback
  logging. Existing shot-result and jitter console logs remain in place.
- Buybot primary/secondary/utility selectors, bounded retries,
  inventory acknowledgements, unavailable-item cancellation and per-map blocked-item memory.
- Persist and restore the menu hotkey mode as well as its key. Reuse the Windows
  branch's existing dedicated size records and resize-release callback; do not
  replace them with the Proton branch's older layout-slot encoding.

Not ported: Proton resolver learning, movement fitting, extrapolation, prediction,
fire-on-send behavior, animation changes, new ESP area overlays, animation-layer
probes, LuaJIT changes, Linux rendering/loader
fallbacks, or changes to grenade launch/throw behavior. The Windows baseline's
prediction and tracing fixes remain authoritative.

## Logging

Logging is off by default. Set `SKEET_DIAGNOSTICS=1` in the game process environment
before starting the game for filtered diagnostics, or `SKEET_DIAG_VERBOSE=1` for
unfiltered diagnostics. Setting a variable in a separate loader process after the
game has started does not change the game's environment.

Files are relative to the game's working directory:

- `skeet-resolver.log`, with `.1` through `.5` retained.
- `skeet-resolver-shots.log`, with `.1` through `.3` retained.

`extrap_ticks=-1` means this snapshot has no forecast-tick metadata. The baseline's
existing prediction-use console logs remain authoritative; the port does not infer
forecast use from a shot record or replace that prediction bookkeeping.

The main segment threshold is 8 MiB; the shot mirror threshold is 64 MiB. Writes
are batched, so a segment can exceed its threshold by a batch. `HEALTH` records
report lost/overwritten lines and failed writes; a missing event is not proof of a
gameplay outcome. Files contain player indices and command/shot data; review them
before sharing.

Run `python tools/resolver_report.py <game-directory>` to summarize retained shot
logs. The report tool also supports Proton-specific trace stages; unavailable
stages are not synthesized by this observational Windows port.

## Buybot

In **Miscellaneous**, enable **Buybot** and choose weapons/utility. Options are
persisted through the ordinary configuration registry. The original **Rebuy fix**
remains a separate option. Purchases go strictly top down (primary, secondary,
then gear), one per tick. An unaffordable item holds the rest back for 4 s after
funds last grew (servers that pay late), then is skipped. With cancellation
enabled a weapon unacknowledged after three affordable requests is dropped.
Remembered blocked items are forgotten when leaving the map.

## Build and tests

Use the existing `build.ps1` with LLVM-MinGW x86, CMake and Ninja. The build has a
source-local Clang 21 evaluator workaround for an unchanged skins translation unit.
When launching the LuaJIT build from Git Bash, use a Windows-only subprocess PATH
so its Windows `type` recipe is not sent to `sh`. The toolchain used for verification
is under the agent scratch cache; set your own persistent `SKEET_LLVM_MINGW_ROOT`
for future builds. To enable the
additional native fixtures, configure the same build directory with
`-DSKEET_BUILD_PORT_TESTS=ON`, build it, then run:

```
ctest --test-dir build/native-core-x86 --output-on-failure
```

Fixtures run in isolated subdirectories of the build tree; they do not inject a
DLL or require a running game. The full client build retains the whole-archive
link check. Native build/test success does not establish in-game behavior or
Linux execution.
