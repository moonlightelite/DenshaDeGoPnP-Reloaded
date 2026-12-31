#!/usr/bin/env python3
"""gldt_uniforms.py DIR [--frame N] - distribution of the uniform values per program label and state class.

For every (program label, state key) class: the number of draws and the distinct values of every
uniform except the matrices (matrices: the number of distinct values only)."""
import argparse
import collections
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gldt_report as R  # noqa: E402


def fmt(v):
    if v is None:
        return "None"
    return "[" + ",".join(("%.4g" % x) if isinstance(x, float) else str(x) for x in v) + "]"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dir")
    ap.add_argument("--frame", type=int, default=None)
    a = ap.parse_args()
    cap = R.load(a.dir, a.frame)
    groups = collections.OrderedDict()
    for d in cap.draws:
        k = (R.prog_label(cap, d), R.state_key(d), d["call"])
        groups.setdefault(k, []).append(d)
    for k, ds in groups.items():
        print("== %s %s %s: %d draws" % (k[0], k[2], k[1], len(ds)))
        names = collections.OrderedDict()
        for d in ds:
            for n in d.get("uni", {}):
                names.setdefault(n, collections.Counter())
        for d in ds:
            for n in names:
                v = d.get("uni", {}).get(n, {}).get("v")
                if v is not None and len(v) > 4:
                    names[n]["<%d floats>" % len(v) if len(set(map(str, v))) > 1 else "<const>"] += 1
                    names[n][("mat", tuple(round(x, 6) for x in v))] += 0
                else:
                    names[n][fmt(v)] += 1
        for n, c in names.items():
            items = [(kk, vv) for kk, vv in c.items() if vv > 0 and not (isinstance(kk, tuple) and kk[0] == "mat")]
            mats = len([1 for kk in c if isinstance(kk, tuple)])
            items.sort(key=lambda kv: -kv[1])
            txt = ", ".join("%s x%d" % (kk, vv) for kk, vv in items[:6])
            if len(items) > 6:
                txt += ", ... (%d distinct)" % len(items)
            if mats:
                txt += "  [%d distinct matrices]" % mats
            print("    %-14s %s" % (n, txt))


if __name__ == "__main__":
    main()
