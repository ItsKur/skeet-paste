# Tool registry (Layer 2)

**Read this before telling the user a capability is unavailable.** Run `python tools/env-check.py`
for the live state of this machine; the table below says what each result *means*.

States: **Installed** (on disk) · **Configured** (wired into an agent) · **Connected** (process
starts and answers) · **Verified** (produced a correct result here, with a date).

| Tool | Purpose | Invoke | State | Verify | If unavailable |
|---|---|---|---|---|---|
| `tools/env-check.py` | Capability probe for everything below | `python tools/env-check.py` | Verified 2026-12-01 | Prints a row per capability | — |
| `rg` / Glob | Symbol + file search; the default before reading | `rg -n "<sym>" Skeet-hook-source/src` | Verified 2026-12-01 | — | Nothing else is acceptable; don't read whole files |
| `build.ps1` | Build the DLL | see `build-and-test.md` | Verified 2026-11-29 | prints `...\bin\skeet_client.dll` | `build-diagnostics` skill |
| cmake / ninja | Build backend | **not on PATH**; VS 2022 BuildTools ships both — `env-check` prints the `-CMake`/`-Ninja` paths | Verified 2026-12-01 | `cmake --version` | Pass the paths env-check printed |
| LLVM-MinGW i686 | Compiler + `llvm-objdump`/`llvm-nm` | `-ToolchainRoot` from env-check; machine path lives in auto-memory, not here | Verified 2026-12-01 | `i686-w64-mingw32-clang --version` | Build is blocked; tell the user |
| `tools/format.py --check` | clang-format gate | `python Skeet-hook-source/tools/format.py --check` | **clang-format MISSING** (needs ≥23) | — | Say formatting was not checked; do not hand-format |
| `gh` | GitHub issues/PRs (authenticated as the repo owner) | `gh issue list`, `gh issue comment` | Verified 2026-12-01 | `gh auth status` | `issue-tracker` skill's offline fallback |
| `python tools/disasm.py` | Disassemble a flat memory dump at an absolute VA (capstone) | `python tools/disasm.py <dump> 0x4341DDA0 [count]` | **Verified 2026-12-01** | Re-disassembles `0x4341E3F4` as `push 6` | capstone+pefile are installed; nothing else needed |
| `capstone`, `pefile` | Disassembly / PE parsing from Python | `python -c "import capstone"` | Verified 2026-12-01 | — | `pip install capstone pefile` |
| IDA Professional 9.5 | Interactive RE (GUI) | `ida.exe` in `%IDADIR%` | Licensed, **Verified 2026-12-01** | `python tools/env-check.py --ida` | see *IDA* below |
| IDA MCP (idalib, headless) | 66 RE tools incl. Hex-Rays (`decompile`, `disasm`, `xrefs_to`, `func_query`, `make_signature_for_function`) | `mcp__ida__*` tools, registered at **local** scope | **Verified 2026-12-01** | `python tools/env-check.py --ida` | `tools/disasm.py` (flat dumps) |
| `tools/resolver_report.py` | Summarise diagnostic logs | see `build-and-test.md` | Verified 2026-12-01 | `python -B tests/resolver_report_test.py` | Logs need `SKEET_DIAGNOSTICS` set |
| `lua_host.exe` | Offline Lua script tests | see `build-and-test.md` | Verified 2026-12-01 | prints `== ... passed` | Needs a normal build first (libluajit.a) |
| Claude MCP servers | Claude Docs, Figma, Google Drive | `claude mcp list` | Connected 2026-12-01 | — | None are needed for this project |

## IDA — exact status (Verified 2026-12-01)

Licensed and working headlessly. `python tools/env-check.py --ida` opened
`build/native-core-x86/bin/skeet_client.dll` and analysed **12180 functions**; Hex-Rays produced
correct `__thiscall` x86 pseudocode with xrefs. The server is registered at **local** scope
(`~/.claude.json`, not committed — its command is a machine path and this repo is public), so the
tools appear as `mcp__ida__*` in a new session. Re-register after a machine change with:

```
claude mcp add --scope local ida -e IDADIR="C:\Program Files\IDA Professional 9.5" -e IDA_NEXUS_IDALIB_ONLY=1 -- <idalib-mcp.exe from env-check> --stdio --max-workers 1
```

A licence cannot be proved from disk — idalib only refuses at `open_database` time, so the default
`env-check` run reports `SKIP` for it and `--ida` performs the real check. (This project already
shipped a probe that looked for `*.hexlic` and called a working install broken; don't repeat it.)

### Working with it
- **Every tool call needs `database: <session_id>`** from `idb_open`; a call without it errors.
  `idb_list` enumerates open sessions, and **`idb_close` is mandatory** — an unclosed session
  leaves an idalib worker running (150-300 MB) that keeps the IDB files locked.
- `--ida` writes a `skeet_client.dll.i64` (~60 MB) next to the DLL in the gitignored build dir.
  That is the analysis cache, which is why a repeat check is fast; delete it to force a re-analysis.
- `disasm` and `decompile` take a **function**, so on an unanalysed target `define_func` first.
- Our own `skeet_client.dll` is stripped: functions come back as `sub_<addr>`, and `func_query`
  by name finds nothing. Navigate by address, export, string or signature — not by C++ name.
- **Flat dumps need `tools/disasm.py`, not IDA.** `skeet.bin` opens, and
  `IDA address = VA - 0x43310000` (verified: `get_bytes 0x10DDA0` returns the same bytes as
  `disasm.py` at `0x4341DDA0`), but IDA loads it as **64-bit** — pseudo-registers come back as
  `rbp`/`rsp`, `define_func` fails, and the decompiler is useless on it. To use IDA on the dump,
  build the IDB once in the GUI (Binary file loader, 80386, loading base 0x43310000) and open the
  saved `.i64` instead.

Hermes' own config template is at `%LOCALAPPDATA%\hermes	oolsea\ida-mcp.json`; reuse the
command and the two env vars, not its `workspaceRoot` (a Hermes cache that may vanish).
