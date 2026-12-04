# Project map (verified 2026-11-29, Skeet-hook-source HEAD 972cbaf + uncommitted work)

| Path | Role |
|---|---|
| `Skeet-hook-source/` | The only git repo. C++ DLL source. `.clang-format`, `.editorconfig`, `.gitattributes` (LF eol) present. |
| `Skeet-hook-source/src/<area>/` | Implementation, ~944 files. Areas (by dir name): animation, anti_aim, client, config_storage, effects, engine, esp, events, hud, input, lagcomp, legit, menu, misc, movement, network, players, prediction, rage, render, resolver_runtime, script, skins, weapon. Also a few top-level files (e.g. `src/rage_config.cpp`). |
| `Skeet-hook-source/include/skeet/<area>/` | Headers, mirrors `src/` areas (~795 files). Find a header with `rg --files -g '*name*' include`. |
| `Skeet-hook-source/lua/` | Lua scripts for the hook's script API (not compiled into the DLL). Copy into the game's working directory under `lua\` to load them. |
| `Skeet-hook-source/tests/lua/` | Offline tests for those scripts: `skeet_stub.lua` (script-API stand-ins), `extended_yaw_test.lua`, `extras_test.lua`, `anti_afk_test.lua`. See `build-and-test.md`. |
| `Skeet-hook-source/tests/` | 14 `*_test.cpp` port regression tests (see `build-and-test.md`). |
| `Skeet-hook-source/tools/` | `format.py` (clang-format check), `load_source_dll.py` (load/inspect DLL), `resolver_report.py` (summarise diagnostic logs; stdlib only), `lua_host.c` (offline LuaJIT host for `tests/lua`), `requirements-loader.txt`. |
| `Skeet-hook-source/cmake/` | `client-sources.cmake` (source list; new .cpp must be added), `port-tests.cmake`, `diagnostics.cmake`, `llvm-mingw-x86.cmake` (toolchain), `luajit-x86.cmake`. |
| `Skeet-hook-source/build.ps1` | Canonical build wrapper. |
| `Skeet-hook-source/build/` | Generated. Contains `native-core-x86` (primary), plus `rage-review`, `session-investigation`, `elevation-investigation` (purpose unverified). |
| `Skeet-hook-source/third_party/` | Vendored deps (built from source, no downloads). Exclude from search. |
| `CSGO Launcher/` | C# launcher (`Launcher.cs`, `GameLocator.cs`, `InjectionFlow.cs`, `Tests.cs`, `Fixture.cs`), `build.ps1 [-Test]`, `loader.ini`. `.loader-runtime/` = bundled Python + site-packages; exclude. |
| `configs/` | `kizaru.txt` (a config), `kizaru_from_neverlose.py` (converter; see `config-formats.md`). |
| `project-architecture.txt` | Generated 958 KB tree dump. Do not read; it is also stale the moment files change. |

## Entry points (verified by rg/CMake)
- DLL target `skeet_client` (SHARED) from `src/client/source_dll.cpp`; static lib `skeet_core`; link check `skeet_core_linkcheck` (forces all archive members into a link).
- `skeet_client` compiles with `-Wall -Wextra -Werror` (clang/MinGW) — any warning fails the build.
- Startup/config path: `src/client/` (`startup.cpp`, `config_initializers.cpp`, `final_menu_startup.cpp`).
- Persistence: `src/config_storage/`.
- Launcher DLL choice: `CSGO Launcher/loader.ini` key `dll=` (relative path).

Note: Lua scripting subsystem lives in `src/script/` (109 files); LuaJIT built via `cmake/luajit-x86.cmake`.

- **Verified in source (2026-11-30, `ed6627e` +wip).** Lua discovery scans the game process's working directory and its `lua` subfolder for `*.lua` files. The bundled launcher starts the game with its executable directory as the working directory. See `src/script/manager_discovery.cpp` (`discover_scripts`), `src/script/manager_files.cpp` (`NativeScriptFiles`), and the launcher working-directory assertion in `CSGO Launcher/Tests.cs`.

- **Verified offline (2026-12-03, `aaed1c0+wip`).** Put legacy Neverlose source scripts in `lua/neverlose_scripts/` under the game executable directory and enable them in the Lua menu. Place source libraries under `lua/neverlose/` following their import names. Persistence Legacy requires `lua/neverlose/pui.lua`. The adapter covers per-script `db` persistence on shutdown, common menu controls, drawing, entity queries, timing and selected events. Each script's controls are drawn in its own draggable Neverlose-style window while the menu is open (`new_window`); their skeet copies under **Lua → B** are hidden but still save with the config. `ui.get_position`/`get_size` return that window, so script decorations anchor to it. `ffi` is set on each script environment: Neverlose scripts use it without `require`, and Persistence calls `ffi.cdef` unguarded at load, so a missing global fails the load at its crash-log setup. `events` follows the NL core's Event semantics (reference: `Neverlose-Blue-cheat-reconstructed/Neverlose/src/lua_events.cpp`): `events.X(fn)` toggles, `events.X(fn, bool)` sets/unsets, `events.X()` counts, `:call(...)` runs script events and propagates errors, and `:call` is a no-op on the core's native-only names (render, createmove, aim_ack, ...). NL `events.render` maps to skeet `paint_ui` (not `paint`): scripts draw their own section bars there, and `paint` does not run in the main menu. The window has a fixed height with a per-tab scrollbar (scripts anchor bars to its bottom edge); `type()` in a script environment reports `sol.*` shim objects (groups, controls, colours) as `userdata`, which pui requires. The offline test loads the referenced PUI source against simulated game bindings and exercises its switch and list controls. `utils` is mapped in `src/script/neverlose_compat.inc`: `get_vfunc` reuses the compat global `vtable_bind`, `opcode_scan` translates IDA patterns to `client.find_signature` bytes (0xCC wildcard), and `get_netvar_offset` walks GetAllClasses (`VClient018` vtable 8) through ffi receive-table structs. `net_channel` returns nil and trace results carry no `.plane` - callers that need either degrade instead of erroring. Full Persistence startup still needs in-game verification. [CS:GO PUI source](https://github.com/rifk7s/neverlose_csgo/blob/d90296fc1e3494ef60ad0a721e5da7bb0a3bb886/libraries/sources/pui.lua)

## External engine reference

- **Historical.** The uploader describes `cstrike15_src-2019` as a 2019 CS:GO partner snapshot with some libraries and dependencies omitted. GitHub lists one import commit (`a4c7aae`, 2026-08-10). The corresponding retail build is unverified. [Snapshot repository](https://github.com/RileyKun/cstrike15_src-2019) · [Import history](https://github.com/RileyKun/cstrike15_src-2019/commits/main/)
- **Verified in headers (2026-12-01, project `ed6627e+wip`).** In `public/studio.h`, the snapshot defines `STUDIO_VERSION` as 49, `MAXSTUDIOBONES` as 256, and `MAXSTUDIOBONEBITS` as 8. Valve's public Source SDK 2013 defines the same symbols as 48, 128, and 7. [Snapshot header](https://raw.githubusercontent.com/RileyKun/cstrike15_src-2019/main/public/studio.h) · [Valve SDK header](https://raw.githubusercontent.com/ValveSoftware/source-sdk-2013/master/src/public/studio.h)
- **Unresolved.** The effective limits in the project's target binaries are unverified. Use the snapshot to locate definitions and enforcement, then verify any limit the project relies on against the exact client or server build in use.

## Root tooling (added 2026-12-01)
`tools/env-check.py` probes every capability in `docs/tools.md` and prints the machine paths to pass to `build.ps1`. `tools/disasm.py` disassembles a flat memory dump at an absolute address (capstone), the verified stand-in for headless IDA. Both are agent infrastructure, outside the DLL source tree; `Skeet-hook-source/tools/` stays for build/report scripts that ship with the source.
