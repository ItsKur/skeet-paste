---
name: binary-analysis
description: Inspect the original skeet binary, client.dll or the built DLL - verify a ported function, resolve an address, check a struct offset or a vtable index, or cross-check a third-party RE claim.
---
# binary-analysis
This project reconstructs a known x86 binary, so disassembly is ordinary evidence here, not an
exotic step. Authorised: private opt-in sessions, the user owns the dump (CLAUDE.md).

## Pick the right tool for the target
| Target | Tool |
|---|---|
| A real PE — `skeet_client.dll`, `client.dll` | **IDA MCP** (`mcp__ida__*`), full analysis + Hex-Rays |
| `skeet.bin` (flat memory dump, base `0x43310000`) | **`python tools/disasm.py`** — IDA misloads it as 64-bit |

Both verified 2026-12-01; details and caveats in `docs/tools.md` → *IDA*. If the `mcp__ida__*`
tools are absent from this session, the server is registered at local scope and appears in new
sessions — say so and use `tools/disasm.py`; do not claim RE is impossible.

## Procedure
1. Find the port first: `rg -n "0x4341DDA0|Complete4341DDA0" Skeet-hook-source/src Skeet-hook-source/include`.
   Ported functions are named after their original address, so the address *is* the search key.
2. **PE target, via IDA**: `idb_open` with the path, then pass `database: <session_id>` on **every**
   later call. Then `decompile` or `disasm` on the address, `xrefs_to` for callers,
   `func_query`/`imports` to inventory. `make_signature_for_function` when you need a pattern that
   survives a rebuild.
   Our DLL is stripped — functions are `sub_<addr>` and name filters find nothing, so navigate by
   address, export, string or signature.
3. **Flat dump**: `python tools/disasm.py <dump> 0x4341DDA0 60` (`--base`, `--bytes` as needed).
   Redirect long output to the scratchpad. `IDA address = VA − 0x43310000` if you ever cross-check.
4. Compare instruction-by-instruction against the C++ port for the branch in question — stack slot
   writes, ring indices, flag tests. Quote the address and the instruction, not a paraphrase.
5. Record the conclusion as a KB entry or an issue comment, with the exact address.

## Verified examples (2026-12-01)
- `tools/disasm.py` shows `push 6` at `0x4341E3F4` immediately before `mov [esp+0x3C], edx`, which
  disproves the osk4rrv dump's branch-7 claim that `[esp+0x38]` is never written. Our port is right.
  Cross-check third-party RE; never adopt it.
- IDA headless analysed `skeet_client.dll`: 12180 functions, Hex-Rays returns correct `__thiscall`
  x86 pseudocode with an xref list per function.

## Failure modes
- Calling an IDA tool without `database: <session_id>` — every call needs it.
- **Not calling `idb_close`**: the idalib worker survives, keeps the unpacked `.id0`/`.id1`/`.nam`
  files locked ("Device or resource busy") and holds 150-300 MB each. Close every session you open.
- `disasm`/`decompile` on an address with no function: `define_func` first (it fails on the flat
  dump because of the bitness problem — use `tools/disasm.py` there).
- Treating `skeet.bin` as a PE: `llvm-objdump` reports `coff-<unknown arch>` and no sections.
- Trusting a leaked RE comment over the bytes. The bytes win.
- Treating the dump as runnable. It is read-only input to a disassembler.

## Escalate
Answering needs a properly based 32-bit IDB of the flat dump: that is a one-time GUI setup
(`docs/tools.md`), so say which specific question needs it.
