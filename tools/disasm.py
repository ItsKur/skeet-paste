#!/usr/bin/env python3
"""Disassemble a flat memory dump (no PE headers) at an absolute address.

Fallback for when headless IDA is unavailable (see docs/tools.md). Needs capstone.
Usage: python tools/disasm.py <dump> <hex-addr> [count] [--base 0x43310000]
"""
import argparse
import capstone


def main() -> int:
    p = argparse.ArgumentParser()
    p.add_argument("dump")
    p.add_argument("addr", help="absolute virtual address, e.g. 0x4341DDA0")
    p.add_argument("count", nargs="?", type=int, default=40, help="instructions")
    p.add_argument("--base", default="0x43310000", help="image base of the dump")
    p.add_argument("--bytes", type=int, default=0, help="raw bytes to read (default count*8)")
    a = p.parse_args()

    base, addr = int(a.base, 16), int(a.addr, 16)
    off = addr - base
    with open(a.dump, "rb") as f:
        f.seek(off)
        data = f.read(a.bytes or a.count * 8)
    if not data:
        print(f"no data at offset {off:#x} (dump smaller than addr-base?)")
        return 1

    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    for n, i in enumerate(md.disasm(data, addr)):
        if n >= a.count:
            break
        print(f"{i.address:08X}  {i.bytes.hex():<16} {i.mnemonic} {i.op_str}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
