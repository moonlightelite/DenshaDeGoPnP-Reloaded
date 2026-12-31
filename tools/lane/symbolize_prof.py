#!/usr/bin/env python3
"""Resolve `module+0xOFFSET` entries of a sigprof.c dump against `nm -C -n --defined-only` output of the game binary.

  symbolize_prof.py impl_X_prof.txt impl_X_syms.txt [--base 0x8000] [--top 25]

The game binary is a non-PIE ARM executable: dladdr() reports the ELF header address (0x8000) as the module base,
so the printed offset + 0x8000 is the virtual address that `nm` lists. Entries of other modules (libgallium, libLLVM,
libc, ...) are printed as they are (their offsets can be resolved with addr2line against the module on the RPi5).
"""
import argparse
import bisect
import re
import sys


def load_syms(path):
    addrs, names = [], []
    for line in open(path, errors="replace"):
        parts = line.rstrip("\n").split(" ", 2)
        if len(parts) < 3:
            continue
        try:
            a = int(parts[0], 16)
        except ValueError:
            continue
        addrs.append(a)
        names.append(parts[2])
    return addrs, names


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("prof")
    ap.add_argument("syms")
    ap.add_argument("--base", default="0x8000")
    ap.add_argument("--top", type=int, default=25)
    args = ap.parse_args()
    base = int(args.base, 16)
    addrs, names = load_syms(args.syms)
    order = sorted(range(len(addrs)), key=lambda i: addrs[i])
    addrs = [addrs[i] for i in order]
    names = [names[i] for i in order]
    pat = re.compile(r"^(\s*\d+\s+[\d.]+%\s+)(dgfimpl\S*?)\+0x([0-9a-f]+)\s*$")
    for line in open(args.prof, errors="replace"):
        m = pat.match(line)
        if m:
            va = base + int(m.group(3), 16)
            i = bisect.bisect_right(addrs, va) - 1
            sym = names[i] if i >= 0 else "?"
            line = "%s%s+0x%x\n" % (m.group(1), sym[:110], va - addrs[i] if i >= 0 else 0)
        sys.stdout.write(line)


if __name__ == "__main__":
    main()
