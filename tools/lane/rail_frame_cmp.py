#!/usr/bin/env python3
"""rail_frame_cmp.py IMPL_RUN_DIR CAPTURE_IDX ORIG_RUN_DIR [--radius M] [--label TXT] [--list N] [--keep DIR]

One rail row of the along-route census: the port's rail instance dump of a census capture (impl_match_batch.py --extra "DGF_RAIL_DUMP={RD}/rail.bin:last", fetched to
IMPL_RUN_DIR/gl/c<idx>/rail.bin, with the console log IMPL_RUN_DIR/c<idx>.console.log for the active area pack) against the original's GL frame of the same capture (ORIG_RUN_DIR/captures.jsonl: gate
swap number and the gl ring directory).  The full-run hypothesis table of tools/lane/rail_lab.cpp (built on the RPi5, ~/rcl_lab/rail_lab, run over ssh against the pack the console names) is
cached under --keep; tools/lane/rail_hyp_diff.py prints the record / tier differences.
"""
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, ".."))
import rail_bits as RB  # noqa: E402
import rail_hyp_diff as HD  # noqa: E402
import gldt_report as R  # noqa: E402

RPI = os.environ.get("RPI", "<user>@<lan-host-1>")
DATA = "$HOME/dgf_orig_run/Data"


def last_pack(console):
    last = None
    for line in open(console, errors="replace"):
        m = re.search(r"Area pack active: \S*[/\\]mapdata[/\\]([^/\\]+)[/\\](areapac\d+\.dat)", line)
        if m:
            last = (m.group(1), m.group(2))
    return last


def main():
    a = [x for x in sys.argv[1:] if not x.startswith("--")]
    impl, idx, orig = a[0], int(a[1]), a[2]
    opt = {}
    for k in ("--radius", "--label", "--list", "--keep"):
        if k in sys.argv:
            opt[k] = sys.argv[sys.argv.index(k) + 1]
            a = [x for x in a if x != opt[k]]
    radius = float(opt.get("--radius", "260"))
    keep = opt.get("--keep", "/code/lane_wt/rcl/hyp")
    os.makedirs(keep, exist_ok=True)
    name = "c%03d" % idx
    dump = os.path.join(impl, "gl", name, "rail.bin")
    if not os.path.exists(dump):
        dump = os.path.join(impl, name + "_d", "rail.bin")   # the Windows lane (win_tko.sh fetches <OUT>/<NAME>_d/)
    objs = RB.parse_dump(dump)
    bv = objs[0]["bv"]
    cl = os.path.join(impl, name + ".console.log")
    if not os.path.exists(cl):
        cl = os.path.join(impl, name + ".console.txt")
    pk = last_pack(cl)
    cap = None
    for line in open(os.path.join(orig, "captures.jsonl")):
        r = json.loads(line)
        if r["idx"] == idx:
            cap = r
    if cap is None:
        raise SystemExit("no capture %d" % idx)
    gdir = os.path.join(orig, "gl", os.path.basename(cap["gl"]["dir"]))
    frame = cap["gate"]["swapno"]
    hyp = os.path.join(keep, "hyp_%s_%s_%s_%.3f_%.3f_%.3f_%d.bin" % (os.path.basename(os.path.abspath(impl)), name, pk[1], bv[0], bv[1], bv[2], radius))
    if not os.path.exists(hyp):
        remote = "$HOME/rcl_lab/h_%d.bin" % os.getpid()
        cmd = "~/rcl_lab/rail_lab %s %s %s %.6f %.6f %.6f %.1f %s" % (DATA, pk[0], pk[1], bv[0], bv[1], bv[2], radius, remote)
        subprocess.run(["ssh", RPI, cmd], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        subprocess.run(["scp", "-q", "%s:%s" % (RPI, remote), hyp], check=True)
        subprocess.run(["ssh", RPI, "rm -f %s" % remote], check=False)
    H = HD.load_hyp(hyp)
    ocap = R.load(gdir, frame)
    rows = HD.analyse(H, ocap, objs)
    HD.summarise(rows, "%s %s idx %d (%s %s, orig frame %d, BV %.2f %.2f %.2f, %d instances)" % (opt.get("--label", ""), os.path.basename(os.path.abspath(impl)), idx, pk[0], pk[1], frame, bv[0], bv[1], bv[2], len(objs)),
                int(opt.get("--list", "30")))


if __name__ == "__main__":
    main()
