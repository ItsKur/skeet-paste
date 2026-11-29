---
name: config-validation
description: Investigate config/settings problems - a new setting not saving/loading, "requires an existing configuration descriptor", a menu control not binding, preset/export parsing, config conversion.
---
# config-validation
**Read**: `docs/config-formats.md`; `rg -i "descriptor|config|persist" docs/known-issues.md`.
## Procedure
1. Find the setting's hash/name: `rg -n "<name or 0xHASH>" Skeet-hook-source/src Skeet-hook-source/include`.
2. Confirm it is registered in a *running* initializer (`src/client/config_initializers.cpp` / `global_config_initializers.cpp`), not only in `src/rage/settings.cpp` (dead, KB-002).
3. Confirm menu binding happens after registration (`src/menu/bound_menu_controls.cpp`, `descriptor`).
4. Persistence: read the relevant part of `src/config_storage/settings_persistence.cpp`; reproduce with a round-trip test modelled on `tests/menu_persistence_test.cpp` / `tests/persist_triggers_test.cpp`.
5. Converter/export problems: `configs/kizaru_from_neverlose.py` and the format notes in config-formats.md.
## Failure patterns
Descriptor throw at injection; duplicate hash (`rg -c "<hash>"`); `.cpp` missing from `cmake/client-sources.cmake`; old config values ignored by design.
## Verify
A test or load-save-load result. Record a new root cause via `record-knowledge`.
