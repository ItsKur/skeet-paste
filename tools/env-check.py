#!/usr/bin/env python3
"""Environment capability check. Run before claiming a tool is unavailable.

    python tools/env-check.py [--ida]

Prints one row per capability: OK / MISSING / BROKEN plus where it was found.
No machine paths are hardcoded; everything is probed from PATH, env vars or $HOME.
Registry of what each row means: docs/tools.md
"""
import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

HOME = Path.home()
ROOT = Path(__file__).resolve().parent.parent


def row(name, state, detail=""):
    print(f"{state:<8} {name:<22} {detail}")


def which(*names):
    for n in names:
        p = shutil.which(n)
        if p:
            return p
    return None


def first_glob(base, pattern):
    try:
        return next(iter(sorted(base.glob(pattern))), None)
    except OSError:
        return None


def check_path_tool(label, *names, hint=""):
    p = which(*names)
    row(label, "OK" if p else "MISSING", p or hint)
    return p


def check_vs_tool(label, exe, flag):
    """cmake/ninja are not on PATH here; VS 2022 BuildTools ships both."""
    p = which(exe)
    if p:
        return row(label, "OK", p)
    vs = Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")) / "Microsoft Visual Studio"
    found = first_glob(vs, f"*/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/**/{exe}.exe")
    row(label, "OK" if found else "MISSING",
        f"not on PATH; pass {flag} {found}" if found else f"install, or pass {flag} to build.ps1")


def check_toolchain():
    env = os.environ.get("SKEET_LLVM_MINGW_ROOT")
    cand = Path(env) if env else None
    if not (cand and cand.is_dir()):
        cand = first_glob(HOME / "AppData/Local", "hermes/cache/scratch/skeet-toolchain/llvm-mingw-*")
    if not (cand and cand.is_dir()):
        cand = first_glob(HOME, "llvm-mingw-*")
    if cand and (cand / "bin" / "i686-w64-mingw32-clang.exe").exists():
        row("LLVM-MinGW (i686)", "OK", f"-ToolchainRoot {cand}")
        return cand
    row("LLVM-MinGW (i686)", "MISSING", "set SKEET_LLVM_MINGW_ROOT or pass -ToolchainRoot")
    return None


def mcp_registered(name):
    """Local-scope MCP servers live in ~/.claude.json under this project path."""
    import json
    try:
        cfg = json.loads((HOME / ".claude.json").read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return False
    for key, proj in (cfg.get("projects") or {}).items():
        if Path(key) == ROOT and name in (proj.get("mcpServers") or {}):
            return True
    return False


def check_ida(functional=False):
    idadir = Path(os.environ.get("IDADIR", r"C:\Program Files\IDA Professional 9.5"))
    if not idadir.is_dir():
        row("IDA Professional", "MISSING", "not installed")
        return
    row("IDA Professional", "OK", str(idadir))

    mcp = first_glob(HOME / "AppData/Local", "hermes/tools/ida-python/ida-mcp/Scripts/idalib-mcp.exe")
    if not mcp:
        row("IDA MCP (idalib)", "MISSING", "not installed; see docs/tools.md")
        return
    reg = mcp_registered("ida")
    row("IDA MCP (idalib)", "OK" if reg else "BROKEN",
        "registered (local scope), tools are mcp__ida__*" if reg
        else f"installed but not registered: claude mcp add --scope local ida ... {mcp}")

    # A licence cannot be proved from disk - idalib only refuses at open_database time.
    if not functional:
        row("IDA licence", "SKIP", "re-run with --ida to open a database and prove it")
        return
    venv_py = mcp.parent / "python.exe"
    target = ROOT / "Skeet-hook-source/build/native-core-x86/bin/skeet_client.dll"
    if not (venv_py.exists() and target.exists()):
        row("IDA licence", "SKIP", f"need {venv_py.name} and a built skeet_client.dll")
        return
    r = subprocess.run(
        [str(venv_py), "-c",
         "import idapro,ida_funcs,sys;rc=idapro.open_database(sys.argv[1],True);"
         "print(rc,ida_funcs.get_func_qty());idapro.close_database()", str(target)],
        capture_output=True, text=True, timeout=900,
        env={**os.environ, "IDADIR": str(idadir), "IDA_NEXUS_IDALIB_ONLY": "1"})
    out = (r.stdout or "").strip().split()
    ok = r.returncode == 0 and len(out) == 2 and out[0] == "0" and int(out[1]) > 0
    row("IDA licence", "OK" if ok else "BROKEN",
        f"headless analysis works ({out[1]} functions)" if ok
        else ((r.stdout + r.stderr).strip().splitlines() or ["open_database failed"])[0][:110])


def check_python_mod(label, mod):
    r = subprocess.run([sys.executable, "-I", "-c", f"import {mod}"], capture_output=True)
    row(label, "OK" if r.returncode == 0 else "MISSING",
        sys.executable if r.returncode == 0 else f"pip install {mod}")


def check_gh_auth():
    if not which("gh"):
        return row("gh auth", "MISSING", "GitHub CLI not installed")
    r = subprocess.run(["gh", "auth", "status"], capture_output=True, text=True)
    row("gh auth", "OK" if r.returncode == 0 else "BROKEN",
        "logged in" if r.returncode == 0 else "run: gh auth login")


def check_loader_ini():
    ini = ROOT / "CSGO Launcher" / "loader.ini"
    if not ini.exists():
        return row("loader.ini dll=", "MISSING", str(ini))
    for line in ini.read_text(errors="replace").splitlines():
        if line.strip().lower().startswith("dll"):
            target = line.split("=", 1)[-1].strip()
            resolved = (ini.parent / target).resolve()
            row("loader.ini dll=", "OK" if resolved.exists() else "BROKEN",
                target if resolved.exists() else f"{target} does not exist (KB-001)")
            return
    row("loader.ini dll=", "BROKEN", "no dll= key")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--ida", action="store_true",
                    help="also open a database headlessly to prove the IDA licence (slow)")
    args = ap.parse_args()
    print(f"env-check  root={ROOT}\n")
    check_path_tool("git", "git")
    check_path_tool("ripgrep", "rg")
    check_path_tool("python", "python", "python3")
    check_path_tool("node", "node")
    check_vs_tool("cmake", "cmake", "-CMake")
    check_vs_tool("ninja", "ninja", "-Ninja")
    check_toolchain()
    check_path_tool("clang-format", "clang-format", hint="needed by tools/format.py --check (>=23)")
    check_path_tool("csc / dotnet", "csc", "dotnet", hint="launcher build.ps1 locates .NET Framework csc itself")
    check_path_tool("gh", "gh")
    check_gh_auth()
    check_python_mod("capstone", "capstone")
    check_python_mod("pefile", "pefile")
    check_ida(args.ida)
    check_loader_ini()
    print("\nMISSING/BROKEN -> docs/tools.md says whether it blocks you and what to do.")


if __name__ == "__main__":
    main()
