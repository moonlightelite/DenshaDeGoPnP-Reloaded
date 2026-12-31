#!/usr/bin/env python3
"""mseq_report.py - one markdown report of a menu-sequence hold against the port run: per segment the best shift, the per-stop totals and the issue list.

    mseq_report.py ORIG_RUN PORT_DIR --b0 SWAP [--shifts=-3:2] [--prefixes a,b] [--out REPORT.md] [--top 12]

For every segment prefix of the original's snap/ (`tt_`, `tc_`, ...): the shift that minimises tools/lane/dsd2d_series.py's score, one summary line (stops, records of both sides, matched, exact), and the issue list of
tools/lane/mseq_detail.py at that shift (the non-exact records grouped by class / texture / signature with the ticks they occur at).
"""
import argparse
import collections
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    return r.stdout + (("\n[stderr] " + r.stderr.strip().splitlines()[-1]) if r.returncode and r.stderr.strip() else "")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("orig")
    ap.add_argument("port")
    ap.add_argument("--b0", type=int, required=True)
    ap.add_argument("--shifts", default="-3:2")
    ap.add_argument("--prefixes", default="")
    ap.add_argument("--out", default=None)
    ap.add_argument("--top", type=int, default=12)
    ap.add_argument("--hud-only", action="store_true", help="2D draws only (the route select page: the original's capture has no vertex data for the 3D draws: GLDT_GEOMAX)")
    ap.add_argument("--fixed-shift", type=int, default=None, help="use this shift for every segment instead of searching (hud-only runs)")
    a = ap.parse_args()
    snap = os.path.join(a.orig, "snap")
    segs = collections.OrderedDict()
    for d in sorted(os.listdir(snap), key=lambda n: (int(re.search(r"_(\d+)$", n).group(1)) if re.search(r"_(\d+)$", n) else 0)):
        m = re.match(r"(.+_)(\d+)$", d)
        if m and os.listdir(os.path.join(snap, d)):
            segs.setdefault(m.group(1), []).append(int(m.group(2)))
    want = [p if p.endswith("_") else p + "_" for p in a.prefixes.split(",") if p]
    out = []
    for pre, evs in segs.items():
        if want and pre not in want:
            continue
        if a.hud_only:     # dsd2d_series has no 2D-only mode: take the fixed shift and let mseq_detail print the totals
            shift = a.fixed_shift if a.fixed_shift is not None else 0
            out.append("### %s (%d stops, ev %d .. %d): shift %+d (hud-only, fixed)" % (pre, len(evs), min(evs), max(evs), shift))
            out.append("```")
            out.append(run([sys.executable, os.path.join(HERE, "mseq_detail.py"), a.orig, a.port, "--b0", str(a.b0), "--shift", str(shift), "--prefixes", pre, "--top", str(a.top), "--hud-only"]).rstrip())
            out.append("```")
            print(out[-4], flush=True)
            print(out[-2].splitlines()[0] if out[-2].splitlines() else "", flush=True)   # the segment's totals line of mseq_detail
            continue
        txt = run([sys.executable, os.path.join(HERE, "dsd2d_series.py"), "--orig-root", snap, "--prefix", pre, "--impl", a.port, "--base", str(a.b0), "--shifts=" + a.shifts,
                   "--classes", os.path.join(HERE, "dsd2d_classes_menu.txt")])
        m = re.search(r"### series \S+: original stops vs implementation swap \d+ \+ n ([+-]\d+)", txt)
        if not m:
            out.append("### %s (%d stops, ev %d .. %d): no shift pairs all frames (%s)" % (pre, len(evs), min(evs), max(evs), txt.strip().splitlines()[-1] if txt.strip() else "no output"))
            continue
        shift = int(m.group(1))
        tot = re.search(r"\| \*\*all\*\* \| (\d+) \| (\d+) \| (\d+) \| (\d+) \| (\d+) \| (\d+) \| (\d+) \| (\d+) \| (\d+) \| (\d+) \|", txt)
        head = "### %s (%d stops, ev %d .. %d): shift %+d" % (pre, len(evs), min(evs), max(evs), shift)
        if tot:
            g = [int(x) for x in tot.groups()]
            head += "; records orig %d port %d matched %d exact %d near %d off %d orig-only %d port-only %d" % (g[0], g[1], g[2], g[3], g[4], g[5], g[8], g[9])
        out.append(head)
        out.append("```")
        out.append(run([sys.executable, os.path.join(HERE, "mseq_detail.py"), a.orig, a.port, "--b0", str(a.b0), "--shift", str(shift), "--prefixes", pre, "--top", str(a.top)]).rstrip())
        out.append("```")
        print(head)
        sys.stdout.flush()
    text = "\n".join(out) + "\n"
    if a.out:
        with open(a.out, "w") as f:
            f.write(text)
    else:
        print(text)


if __name__ == "__main__":
    main()
