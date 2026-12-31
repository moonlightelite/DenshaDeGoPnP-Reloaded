#!/usr/bin/env python3
"""impl_match_caps.py CAPS.jsonl OUTDIR [--lane mac|rpi5] [--sel 0:1] [--offset 1237.05] [--prog-base 1301.0] [--fits fit_offsets.txt] [--only i,j,k] [--manifest M.tsv] [--tag LANETAG (default rta)]

For every capture of an original run (orig_route_multi.sh captures.jsonl) take the matching implementation frame: the same marker position (teleport,
tools/lane/impl_route_shots.sh; leg starts and the first position need no special case), the HUD state of the capture written into the cells the HUD
reads (DGF_TELEPORT_STATE: life, bonus, clock secs, notch, brake) and, when the capture logged BgRend()::roty, the cloud phase pinned (DGF_SKY_ROTY).
A per-position chain offset found by fit_position.py (fit_offsets.txt: "P offset ...") is added when present. Writes OUTDIR/<idx>.png and, with
--manifest, the pair list for category_report.py (original png, impl png).
"""
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    a = sys.argv[1:]
    caps, out = a[0], a[1]
    opt = {}
    for k in ("--lane", "--sel", "--offset", "--prog-base", "--fits", "--only", "--manifest", "--masks", "--tag"):
        if k in a:
            opt[k] = a[a.index(k) + 1]
    lane = opt.get("--lane", "mac")
    sel = opt.get("--sel", "0:1")
    base = float(opt.get("--offset", "1237.05"))
    fits = {}
    if "--fits" in opt and os.path.exists(opt["--fits"]):
        for l in open(opt["--fits"]):
            f = l.split()
            fits[round(float(f[0]), 2)] = float(f[1])
    only = set(int(x) for x in opt["--only"].split(",")) if "--only" in opt else None
    os.makedirs(out, exist_ok=True)
    caps_dir = os.path.dirname(os.path.abspath(caps))
    manifest = []
    for line in open(caps):
        r = json.loads(line)
        if only is not None and r["idx"] not in only:
            continue
        p = r["p_marker"]
        s = r["pre"]
        off = fits.get(round(p, 2), 0.0)
        # A capture of a MOVING original (kind freeze, speed > 0.5 km/h) is matched by position only: the teleported port stands, so its lever cells
        # are held at N / B9 (the capture's notch 5 would accelerate the port through the 60 settle swaps and move it off the marker).
        moving = s.get("speed", 0.0) > 0.5
        state = "life=%d,bonus=%d,chain=0,secs=%d,notch=%d,brake=%d" % (
            s["life"], s["bonus"], s["secs"], 0 if moving else min(s["notch"], 5), 9 if moving else min(s["brake"], 9))
        extra = "DGF_TELEPORT_STATE=" + state
        if os.environ.get("MATCH_EXTRA"):   # more env words for every capture, e.g. "DGF_TAIKOU_RUN=0" (no other trains: a teleport does not reproduce their phase)
            extra += " " + os.environ["MATCH_EXTRA"]
        if s.get("roty") is not None and s["roty"] == s["roty"]:
            extra += " DGF_SKY_ROTY=%r" % float(s["roty"])
        env = dict(os.environ, EXTRA=extra, LANE=lane, OFFSET=str(base + off))
        if "--prog-base" in opt:
            env["PROG_BASE"] = opt["--prog-base"]
        d = os.path.join(out, "tmp_%03d" % r["idx"])
        pos = "%.3f" % (p if p > 0 else 0)
        subprocess.run([os.path.join(HERE, "impl_route_shots.sh"), opt.get("--tag", "rta"), d, sel, pos], env=env, capture_output=True, check=False)
        pngs = [f for f in os.listdir(d) if f.endswith(".png")] if os.path.isdir(d) else []
        if not pngs:
            print("idx %d p %.3f: no capture" % (r["idx"], p))
            continue
        dst = os.path.join(out, "%03d_%s.png" % (r["idx"], r["kind"]))
        os.replace(os.path.join(d, pngs[0]), dst)
        for f in os.listdir(d):   # keep the console log (teleport / leg-sync lines, HUD debug values) next to the frame
            if f.endswith(".console.log"):
                os.replace(os.path.join(d, f), dst[:-4] + ".console.log")
        for f in os.listdir(d):
            os.remove(os.path.join(d, f))
        os.rmdir(d)
        print("idx %d p %.3f offset %+.2f -> %s" % (r["idx"], p, off, dst))
        manifest.append((r["idx"], r["kind"], os.path.join(caps_dir, r["file"]), dst))
    if "--manifest" in opt:
        with open(opt["--manifest"], "w") as f:
            for idx, kind, o, i in manifest:
                mp = os.path.join(opt.get("--masks", ""), "mask_%d.json" % idx) if "--masks" in opt else "-"
                f.write("\t".join(["%03d_%s" % (idx, kind), o, i, mp if mp != "-" and os.path.exists(mp) else "-"]) + "\n")


if __name__ == "__main__":
    main()
