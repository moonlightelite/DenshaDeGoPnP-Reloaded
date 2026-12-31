#!/usr/bin/env python3
"""impl_match_batch.py CAPS.jsonl OUTDIR --tag LANETAG [--sel 0:1] [--offset 1237.05] [--prog-base 1301.0] [--only i,j,k] [--bin dgf] [--extra "ENV WORDS"]

Like impl_match_caps.py (one implementation frame per capture of an original run, the capture's HUD state written in, the same teleport recipe) but ALL captures go through ONE
rpi5_ab.sh call: a single run-slot hold with the configurations back to back, instead of one slot wait per capture (on a loaded lane every wait is minutes).
Writes OUTDIR/<idx>_<kind>.png. --bin names another binary of the lane build tree (e.g. dgf_base), --extra adds env words to every configuration."""
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    a = sys.argv[1:]
    caps, out = a[0], a[1]
    opt = {}
    for k in ("--tag", "--sel", "--offset", "--prog-base", "--only", "--bin", "--extra", "--frame"):
        if k in a:
            opt[k] = a[a.index(k) + 1]
    tag = opt["--tag"]
    sel = opt.get("--sel", "0:1")
    off = float(opt.get("--offset", "1237.05"))
    pbase = float(opt.get("--prog-base", "1301.0"))
    only = set(int(x) for x in opt["--only"].split(",")) if "--only" in opt else None
    binname = opt.get("--bin", "dgf")
    os.makedirs(out, exist_ok=True)
    cfg = []
    names = {}
    for line in open(caps):
        r = json.loads(line)
        if only is not None and r["idx"] not in only:
            continue
        p = r["p_marker"]
        s = r["pre"]
        state = "life=%d,bonus=%d,chain=0,secs=%d,notch=%d,brake=%d" % (s["life"], s["bonus"], s["secs"], min(s["notch"], 5), min(s["brake"], 9))
        words = "DGF_TELEPORT_STATE=" + state
        if s.get("roty") is not None and s["roty"] == s["roty"]:
            words += " DGF_SKY_ROTY=%r" % float(s["roty"])
        if opt.get("--extra"):
            words += " " + opt["--extra"]
        if p > 0:
            chain = p + off
            mark = chain - pbase - 1.5
            words = "DGF_TELEPORT=%.2f DGF_SHOT_AT_METERS=%.2f DGF_SHOT_SETTLE=60 %s" % (chain, mark, words)
        name = "c%03d" % r["idx"]
        names[name] = "%03d_%s" % (r["idx"], r["kind"])
        cfg += [name, words]
    env = dict(os.environ, GAME_ARGS="-autostart=%s -undead -debugdata" % sel, TIMEOUT_S=os.environ.get("TIMEOUT_S", "1800"))
    cmd = [os.path.join(HERE, "rpi5_ab.sh"), tag, out, opt.get("--frame", "150"), binname] + cfg
    sys.stderr.write("running %d configurations in one hold\n" % (len(cfg) // 2))
    subprocess.run(cmd, env=env, check=False)
    from PIL import Image
    for name, dst in names.items():
        src = os.path.join(out, name + ".ppm")
        if os.path.exists(src):
            Image.open(src).save(os.path.join(out, dst + ".png"))
            os.remove(src)
            print("%s -> %s.png" % (name, dst))
        else:
            print("%s: no capture" % name)


if __name__ == "__main__":
    main()
