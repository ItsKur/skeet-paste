"""Load every Neverlose library in a directory through the Lua adapter, one lua_host process each.

usage: python tools/neverlose_corpus.py <libraries dir> [--expect <failures file>]

Libraries are copied under a temp `neverlose/` folder so `require("neverlose/x")` resolves.
Prints each FAIL/LOG line and a summary. With --expect, exits 1 when a library fails that the
file (one name per line, '#' comments) does not list as a known environment-limited failure.
"""
import argparse
import pathlib
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
SOURCE = ROOT / "Skeet-hook-source"
HOST = SOURCE / "build" / "native-core-x86" / "lua_host.exe"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("libraries", type=pathlib.Path)
    parser.add_argument("--expect", type=pathlib.Path)
    args = parser.parse_args()
    expected = set()
    if args.expect:
        for line in args.expect.read_text(encoding="utf-8").splitlines():
            line = line.split("#", 1)[0].strip()
            if line:
                expected.add(line)
    failed = []
    with tempfile.TemporaryDirectory() as temp:
        folder = pathlib.Path(temp) / "neverlose"
        shutil.copytree(args.libraries, folder)
        libraries = sorted(folder.glob("*.lua"))
        for library in libraries:
            try:
                run = subprocess.run([str(HOST), "tests/lua/neverlose_corpus_test.lua", str(library)],
                                     cwd=SOURCE, capture_output=True, text=True, errors="replace",
                                     timeout=30)
                output = run.stdout + run.stderr
            except subprocess.TimeoutExpired:
                output = f"FAIL {library.stem}: timed out"
            lines = output.strip().splitlines()
            if not any(line.startswith("OK ") for line in lines):
                failed.append(library.stem)
                if not any(line.startswith("FAIL ") for line in lines):
                    lines.insert(0, f"FAIL {library.stem}: host exited {run.returncode}")
            for line in lines:
                if line.startswith(("FAIL ", "LOG ")) or library.stem in failed:
                    print(line[:400])
    unexpected = [name for name in failed if name not in expected]
    print(f"== {len(libraries) - len(failed)}/{len(libraries)} loaded; unexpected failures: "
          f"{', '.join(unexpected) or 'none'}")
    return 1 if args.expect and unexpected else 0


if __name__ == "__main__":
    sys.exit(main())
