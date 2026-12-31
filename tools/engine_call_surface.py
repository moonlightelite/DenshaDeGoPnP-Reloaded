#!/usr/bin/env python3
"""Map the game→engine call surface of the dgf ELF.

For every DEFINED game-family function in .text, collect the non-game
(engine) functions it calls — the Aqualead/Lua/PS2-SDK/codec/CRT layers the
clean-room does not carry as code but must substitute behavior for
(FEASIBILITY_REIMPLEMENTATION.md §4.4/§5.4). Emits:

  - per-family summary: edges count + distinct game callers, and
  - a JSON artifact with the full caller→callee edge list.

Family classification is the same universe as tools/coverage/coverage.py
("game" = the target family; everything else is excluded-as-engine), so the
two harnesses cannot disagree.

Usage:
  python3 tools/engine_call_surface.py [path/to/dgf] [--json out.json]
"""
import argparse
import collections
import json
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "coverage"))
import coverage as covmod  # family_of, parse_elf


def load_funcs(elf):
    """key -> (addr, size, demangled) for .text FUNCs. Unnamed functions are
    kept (address-keyed): edge resolution must not depend on naming."""
    funcs = {}
    for s in covmod.parse_elf(elf):
        if s.get("sec") != ".text" or s.get("type") != "FUNC":
            continue
        start, size = s.get("addr"), s.get("size", 0)
        if start is None or size <= 0:
            continue
        raw = s.get("raw", "")
        key = raw if raw else "<%08x>" % start
        funcs[key] = (start, size, s.get("name", raw))
    return funcs


def disassemble(elf):
    return subprocess.run(
        ["arm-linux-gnueabihf-objdump", "-d", elf],
        capture_output=True, text=True, check=True).stdout


def scan_calls(dis, funcs):
    """key -> list of callee keys. Callee labels come straight from objdump
    (its own nearest-symbol resolution), de-offsetted; address fallback when
    the label carries a +offset (e.g. <foo+0x10>)."""
    va2sym = {start: key for key, (start, _, _) in funcs.items()}
    calls = collections.defaultdict(list)

    func_re = re.compile(r"^([0-9a-f]+) <([^>]+)>:")
    # ARM/Thumb bl/blx: the instruction field may be 4+4 hex (Thumb-2).
    insn_re = re.compile(
        r"^\s*([0-9a-f]+):\s+[0-9a-f ]+\s+(blx?)(\.\w+)?\s+"
        r"([0-9a-f]+)\s+<([^>]+)>")

    cur = None
    for line in dis.splitlines():
        m = func_re.match(line)
        if m:
            cur = m.group(2) if m.group(2) in funcs else None
            continue
        if cur is None:
            continue
        m = insn_re.match(line)
        if not m:
            continue
        label = m.group(5)
        if label.endswith("@plt") or label.startswith("__gnu") or \
           (label.startswith("<") and "+" in label):
            # Import stubs and off-symbol targets resolve by address only
            # (never into a family we can classify).
            tname = va2sym.get(int(m.group(4), 16))
        else:
            tname = label if label in funcs else va2sym.get(int(m.group(4), 16))
        if tname is not None and tname != cur:
            calls[cur].append(tname)
    return calls


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("elf")
    ap.add_argument("--json", default=None)
    args = ap.parse_args()

    print("== game->engine call surface: %s ==" % args.elf)
    funcs = load_funcs(args.elf)
    fam = {key: covmod.family_of(dem) for key, (_, _, dem) in funcs.items()}
    calls = scan_calls(disassemble(args.elf), funcs)

    edges = []
    for caller, callees in calls.items():
        if fam.get(caller) != "game":
            continue
        for callee in set(callees):
            if fam.get(callee) != "game":
                edges.append((caller, callee))

    print("defined .text funcs: %d; game->engine edges: %d"
          % (len(funcs), len(edges)))

    by_fam = collections.defaultdict(set)   # family -> game callers
    fam_edges = collections.Counter()       # family -> edge count
    for c, d in edges:
        by_fam[fam[d]].add(c)
        fam_edges[fam[d]] += 1

    print("\n%-14s %8s %8s" % ("engine family", "edges", "distinct game funcs"))
    for k in sorted(by_fam, key=lambda k: -len(by_fam[k])):
        print("%-14s %8d %8d" % (k, fam_edges[k], len(by_fam[k])))

    dist = collections.defaultdict(set)     # engine callee -> game callers
    for c, d in edges:
        dist[d].add(c)
    print("\nMost-referenced engine callees (distinct game callers):")
    for d, cs in sorted(dist.items(), key=lambda kv: -len(kv[1]))[:45]:
        print("  %-58s %5d callers" % (d[:58], len(cs)))

    if args.json:
        out = {
            "edges": [[c, d, fam[d]] for c, d in edges],
            "family_summary": {
                k: {"game_callers": len(v), "edges": fam_edges[k]}
                for k, v in by_fam.items()
            },
            "callees": {d: sorted(cs) for d, cs in dist.items()},
        }
        with open(args.json, "w") as f:
            json.dump(out, f, indent=1, sort_keys=True)
        print("\nwrote %s" % args.json)


if __name__ == "__main__":
    main()
