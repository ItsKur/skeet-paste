# Project map (verified 2026-11-29, Skeet-hook-source HEAD 972cbaf + uncommitted work)

| Path | Role |
|---|---|
| `Skeet-hook-source/` | The only git repo. C++ DLL source. `.clang-format`, `.editorconfig`, `.gitattributes` (LF eol) present. |
| `Skeet-hook-source/src/<area>/` | Implementation, ~944 files. Areas (by dir name): animation, anti_aim, client, config_storage, effects, engine, esp, events, hud, input, lagcomp, legit, menu, misc, movement, network, players, prediction, rage, render, resolver_runtime, script, skins, weapon. Also a few top-level files (e.g. `src/rage_config.cpp`). |
| `Skeet-hook-source/include/skeet/<area>/` | Headers, mirrors `src/` areas (~795 files). Find a header with `rg --files -g '*name*' include`. |
| `Skeet-hook-source/tests/` | 14 `*_test.cpp` port regression tests (see `build-and-test.md`). |
| `Skeet-hook-source/tools/` | `format.py` (clang-format check), `load_source_dll.py` (load/inspect DLL), `resolver_report.py` (summarise diagnostic logs; stdlib only), `requirements-loader.txt`. |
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
