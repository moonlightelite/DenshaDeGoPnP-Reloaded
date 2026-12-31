#!/usr/bin/env python3
"""trace_diff.py — first-divergence comparator for the canonical GL command
stream (docs/GFX_EXECUTION_PLAN.md §1A, "GL call-trace equality").

Reads two `dgf-gltrace v1` traces (one line per GL call:
`<seq> <fn> <args...>`, `#` lines are headers) and reports the FIRST line where
they differ, with ±N context, plus per-op counts. Two traces are equal iff every
line (after the header) is byte-identical.

Usage:
    trace_diff.py <a.trace> <b.trace> [--context N] [--summary] [--max-show K]

Exit codes:
    0  identical
    1  divergent (first divergence printed)
    2  usage / read error

This is the "source of truth" comparator: run the original and the
implementation on the same pinned input (each via tools/glxtrace.c,
`LD_PRELOAD=glxtrace.so GLXTRACE_OUT=…`), then diff the two traces here.
"""
import argparse
import sys
from collections import Counter


def load(path):
    lines = []
    with open(path, "r") as f:
        for raw in f:
            line = raw.rstrip("\n")
            if not line or line.startswith("#"):
                continue
            lines.append(line)
    return lines


def op_of(line):
    # "<seq> <fn> <args...>" -> fn (second whitespace token)
    parts = line.split(" ", 2)
    return parts[1] if len(parts) >= 2 else line


def seq_of(line):
    parts = line.split(" ", 1)
    return parts[0]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("a")
    ap.add_argument("b")
    ap.add_argument("--context", type=int, default=3,
                    help="context lines around the divergence (default 3)")
    ap.add_argument("--summary", action="store_true",
                    help="print per-op counts for both traces")
    ap.add_argument("--max-show", type=int, default=20,
                    help="max lines to show in the context window (default 20)")
    args = ap.parse_args()

    try:
        A = load(args.a)
        B = load(args.b)
    except OSError as e:
        print(f"error: {e}", file=sys.stderr)
        return 2

    ca = Counter(op_of(x) for x in A)
    cb = Counter(op_of(x) for x in B)
    if args.summary:
        print(f"# per-op counts ({args.a}: {len(A)} calls, {args.b}: {len(B)} calls)")
        all_ops = sorted(set(ca) | set(cb))
        for op in all_ops:
            marker = "" if ca.get(op, 0) == cb.get(op, 0) else "  <-- differs"
            print(f"#   {op:32s} a={ca.get(op,0):8d}  b={cb.get(op,0):8d}{marker}")
        print()

    n = min(len(A), len(B))
    first = next((i for i in range(n) if A[i] != B[i]), None)

    if first is None and len(A) == len(B):
        print(f"IDENTICAL: {len(A)} GL calls match line-for-line")
        return 0

    if first is None:
        # one is a strict prefix of the other
        longer = "a" if len(A) > len(B) else "b"
        extra = abs(len(A) - len(B))
        print(f"LENGTH MISMATCH: first {n} calls match; trace {longer} has "
              f"{extra} extra call(s) at seq {n + 1}..{n + extra}")
        base = max(0, n - args.context)
        for i in range(base, (len(A) if longer == "a" else len(B))):
            la = A[i] if i < len(A) else "<missing>"
            lb = B[i] if i < len(B) else "<missing>"
            mark = " " if la == lb else "!"
            print(f"  {mark} {la}   ||   {lb}")
        return 1

    lo = max(0, first - args.context)
    hi = min(max(len(A), len(B)), first + args.context + 1)
    if hi - lo > args.max_show:
        hi = lo + args.max_show
    print(f"DIVERGENCE at line {first + 1} (seq {seq_of(A[first])} vs "
          f"{seq_of(B[first])}):")
    print(f"#   a: {args.a}  ({len(A)} calls)")
    print(f"#   b: {args.b}  ({len(B)} calls)")
    for i in range(lo, hi):
        la = A[i] if i < len(A) else "<missing>"
        lb = B[i] if i < len(B) else "<missing>"
        mark = "!" if (i == first or la != lb) else " "
        if i == first:
            print(f"  {mark} {la}")
            print(f"  {mark} {lb}   <-- first difference")
        else:
            print(f"  {mark} {la}   ||   {lb}")
    if args.summary:
        # show only the ops whose counts differ, as a quick pointer
        diffs = [op for op in sorted(set(ca) | set(cb)) if ca.get(op, 0) != cb.get(op, 0)]
        if diffs:
            print("# op-count differences (point to the divergent region):")
            for op in diffs:
                print(f"#   {op:32s} a={ca.get(op,0)}  b={cb.get(op,0)}")
    return 1


if __name__ == "__main__":
    sys.exit(main())
