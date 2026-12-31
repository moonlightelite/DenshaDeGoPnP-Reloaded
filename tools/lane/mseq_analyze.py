#!/usr/bin/env python3
"""mseq_analyze.py - the per-segment tick series of a menu-sequence hold (tools/lane/orig_gldt_menuseq.sh) against the port run of the same scenario (tools/lane/impl_gldt_menu.sh).

    mseq_analyze.py ORIG_RUN IMPL_DIR --b0 SWAP [--shifts -3:2] [--prefixes tt,tc,..] [--md OUT.md] [--classes FILE] [--shift S]

Every snapshot tag of the original is `<segment>_<ev>` (ev = logic frames since the arming edge); the port frame of stop ev is B0 + ev + shift, B0 = the port swap of the arming edge
(`[ttsw]` line with the first tm=8). The shift (the display lag of the two pipelines) is searched per segment prefix over --shifts by tools/lane/dsd2d_series.py's score and the table of
that segment printed (one row per stop, the per-class totals).  --summary prints one line per segment (records, matched, exact, orig-only, port-only at the best shift).
"""
import argparse
import collections
import glob
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("orig")
    ap.add_argument("impl")
    ap.add_argument("--b0", type=int, required=True)
    ap.add_argument("--shifts", default="-3:2")
    ap.add_argument("--prefixes", default="")
    ap.add_argument("--md", default=None)
    ap.add_argument("--classes", default=os.path.join(HERE, "dsd2d_classes_menu.txt"))
    ap.add_argument("--shift", type=int, default=None)
    a = ap.parse_args()
    snap = os.path.join(a.orig, "snap")
    segs = collections.OrderedDict()
    for d in sorted(os.listdir(snap), key=lambda n: (int(re.search(r"_(\d+)$", n).group(1)) if re.search(r"_(\d+)$", n) else 0)):
        m = re.match(r"(.+_)(\d+)$", d)
        if m:
            segs.setdefault(m.group(1), []).append(int(m.group(2)))
    want = [p if p.endswith("_") else p + "_" for p in a.prefixes.split(",") if p]
    for pre, evs in segs.items():
        if want and pre not in want:
            continue
        cmd = [sys.executable, os.path.join(HERE, "dsd2d_series.py"), "--orig-root", snap, "--prefix", pre, "--impl", a.impl, "--base", str(a.b0), "--classes", a.classes]
        if a.shift is not None:
            cmd += ["--shift", str(a.shift)]
        else:
            cmd += ["--shifts=" + a.shifts]
        if a.md:
            cmd += ["--md", a.md]
        print("== segment %s (%d stops, ev %d .. %d)" % (pre, len(evs), min(evs), max(evs)))
        sys.stdout.flush()
        r = subprocess.run(cmd, capture_output=True, text=True)
        out = r.stdout
        # print only the best-shift line and the per-class totals
        for ln in out.splitlines():
            if ln.startswith("shift ") or ln.startswith("### series") or ln.startswith("| **all**") or ln.startswith("| class") or (ln.startswith("| ") and "---" not in ln and re.match(r"\| [a-z0-9 /()x.\-]+ \|", ln) and not re.match(r"\| \d+ \|", ln)):
                print(ln)
        if r.returncode:
            print(r.stderr.strip().splitlines()[-1] if r.stderr.strip() else "failed")


if __name__ == "__main__":
    main()
