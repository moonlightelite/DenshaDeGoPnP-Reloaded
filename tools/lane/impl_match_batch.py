#!/usr/bin/env python3
"""impl_match_batch.py CAPS.jsonl OUTDIR --tag TAG --sel L:R [--abs-start M] [--reverse] [--by-route] [--only 0,2] [--shift M] [--snapshot] [--extra "ENV=.."]
                      [--settle 60] [--bin dgf] [--game-extra "ARGS"]

The implementation frames for the captures of an original run (orig_route_multi.sh captures.jsonl), ALL in one RPi5 slot hold (one launch per
capture, tools/lane/rpi5_ab.sh): the Tokaido / Osaka route audit (local/research/route_audit_tokaido_osaka_2026-11-05.md).

  * the first leg's start (p_marker 0, leg 1) is the first live frame: DGF_SHOT_AT_RUN=1 DGF_SHOT_AT_METERS=0 DGF_SHOT_SETTLE=22 (no teleport);
  * every other capture is a teleported standstill (DGF_TELEPORT): by the chain metre abs-start + p (-p on a reverse run: the teleport negates the
    progress there), or with --by-route by the original's _RunRoutePos register (DGF_TELEPORT_ROUTE=route:dist, the walk start of that route + dist),
    which does not depend on the abs-start rounding or on the leg re-seat stop error. --shift adds decimetres to the chain (the fit of one position).
  * the HUD state of the capture (life, bonus, clock, notch, brake) is written into the HUD cells (DGF_TELEPORT_STATE) and the cloud phase is
    pinned to the capture's BgRend()::roty (DGF_SKY_ROTY) when the capture logged it; "--no-state" / "--no-roty" turn them off.
Outputs OUTDIR/c<idx>_<kind>.png (+ console logs c<idx>.console.log). abs-start is the [runstart] evAbs line of the console (3 decimals).

  --gldt   (along-route census, local/research/route_census_2026-11-11.md) also records the GL draw stream of every capture frame for draw_stream_diff.py:
           the patched recorder ~/cam_lane/gldt_cam.so is preloaded with GLDT_ARM, the game creates the arm file 4 swaps before the shot (DGF_GLDT_ARM_FILE) so the
           ring of 3 holds only the shot's frames, DGF_DRAWLABEL labels every draw; the captures are fetched to OUTDIR/gl/<name>/ (frames, geometry, shots, labels).
           Needs --tag (the lane tree). --gldt-keep N sets the ring size.
"""
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sway_from_caps as sw  # noqa: E402
import riltrain_dump as rt  # noqa: E402
import cam_snapshot as snap  # noqa: E402


def main():
    a = sys.argv[1:]
    caps, out = a[0], a[1]
    opt = {}
    for k in ("--lane", "--exe", "--tag", "--sel", "--abs-start", "--only", "--shift", "--extra", "--settle", "--bin", "--game-extra", "--gap", "--gldt-keep"):
        if k in a:
            opt[k] = a[a.index(k) + 1]
    reverse = "--reverse" in a
    by_route = "--by-route" in a
    tag = opt.get("--tag", "")
    sel = opt["--sel"]
    absstart = float(opt.get("--abs-start", "0"))
    shift = float(opt.get("--shift", "0"))
    settle = opt.get("--settle", "60")
    gap = float(opt.get("--gap", "10"))
    only = set(int(x) for x in opt["--only"].split(",")) if "--only" in opt else None
    os.makedirs(out, exist_ok=True)
    gldt = "--gldt" in a
    rpi = os.environ.get("RPI", "<user>@<lan-host-1>")
    # one remote root per batch (tag + the output directory + this process): concurrent batches of the same lane tag deleted each other's captures when the root was only census_<tag>
    gl_root = "$HOME/impl_lane/out/census_%s_%s_%d" % (tag, os.path.basename(os.path.abspath(out)).replace(".", "_"), os.getpid())
    cfg = []
    names = []
    for line in open(caps):
        r = json.loads(line)
        if only is not None and r["idx"] not in only:
            continue
        # --snapshot: the registers of the PRESENTED frame (the frame gate's snapshot of tools/lane/orig_cam_sync.sh), not the live memory read after the stop
        use_snap = "--snapshot" in a and r.get("gate")
        if use_snap:
            r = snap.apply(r)
        p = r["p_marker"]
        s = r["pre"]
        name = "c%03d" % r["idx"]
        env = []
        moving = False
        # the first leg start (the standing start): p_marker 0, or a legstart capture whose own runDist register reads 0 (the night start of the census ring logged p_marker 95321720: the marker sum was read garbled)
        if (p <= 0.0 or (r.get("kind") in ("legstart", "legs") and s.get("runDist", 1.0) == 0.0)) and r.get("leg", 1) == 1:
            env.append("DGF_SHOT_AT_RUN=1 DGF_SHOT_AT_METERS=0 DGF_SHOT_SETTLE=22")
        else:
            moving = s.get("speed", 0.0) > 1.0 and "--no-moving" not in a
            if by_route and s.get("runRoute") is not None:
                chain = 1.0
                env.append("DGF_TELEPORT=1 DGF_TELEPORT_ROUTE=%d:%.4f" % (s["runRoute"], s["runRouteDist"] + shift))
            else:
                chain = absstart + (-p if reverse else p) + shift
                env.append("DGF_TELEPORT=%.3f" % chain)
            if moving:
                # a moving original capture (FREEZE): the cab lands 50 m behind, runs at the capture's speed and the sim stops at the capture's position
                env.append("DGF_TELEPORT_BACK=50 DGF_SHOT_FREEZE=1 DGF_SHOT_AT_METERS=%.2f DGF_SHOT_SETTLE=%s" % (p - 6.0, settle))
            else:
                env.append("DGF_SHOT_AT_METERS=%.2f DGF_SHOT_SETTLE=%s" % (p - gap, settle))
            if "--no-state" not in a:
                # standstill: notch 0, brake 9 (the original's notch / brake at a moving capture would make the cab run on during the settle swaps)
                env.append("DGF_TELEPORT_STATE=life=%d,bonus=%d,chain=0,secs=%d,notch=0,brake=%s%s" % (
                    s["life"], s["bonus"], s["secs"], "0" if moving else "9", (",speed=%.3f" % s["speed"]) if moving else ""))
        if "--no-trains" not in a and moving and rt.pins(r):
            env.append("DGF_TRAIN_PIN=" + rt.pins(r))
        if "--no-sway" not in a and "sway" in r:
            sx, sy, _ = sw.sway_xy(r)
            env.append("DGF_SWAY_PIN=%.5f,%.5f" % (sx, sy))
        if "--no-roty" not in a and s.get("roty") is not None and s["roty"] == s["roty"]:
            env.append("DGF_SKY_ROTY=%r" % float(s["roty"]))
        if use_snap and "--no-comp" not in a:
            env += snap.extra_env(r)
        rd = "%s/%s" % (gl_root, name)
        if "--extra" in opt:
            # {RD} = this capture's remote gl directory (fetched with the capture), e.g. --extra "DGF_RAIL_DUMP={RD}/rail.bin:last"; {NAME} = the capture name (c<idx>), e.g. on the Windows lane
            # --extra "DGF_RAIL_DUMP=%RCL_OUT%\\{NAME}_d\\rail.bin:last" (WIN_RUNNER=win_rcl.sh fetches <OUT>/<NAME>_d/)
            env.append(opt["--extra"].replace("{RD}", rd).replace("{NAME}", name))
        if gldt:
            env.append("LD_PRELOAD=$HOME/cam_lane/gldt_cam.so GLDT_OUT=%s GLDT_ARM=%s.arm DGF_GLDT_ARM_FILE=%s.arm GLDT_KEEP=%s GLDT_SHOT=1 GLDT_GEO=1 "
                       "GLDT_MINDRAWS=50 DGF_DRAWLABEL=%s/labels.txt" % (rd, rd, rd, opt.get("--gldt-keep", "3"), rd))
        cfg += [name, " ".join(env)]
        names.append((name, r["kind"], r["idx"]))
    if opt.get("--lane", "rpi5") == "win":
        # the Windows PC (tools/lane/win_tko.sh, my own exe pushed as --exe NAME.exe): one launch per capture, same words as rpi5_ab.sh sets
        exe = opt["--exe"]
        base = "DGF_SKIP_WARNING=1 DGF_FIXED_DT_MS=100 DGF_WIDTH=1280 DGF_HEIGHT=720 DGF_NO_AUDIO=1 DGF_PAD2BTN=1 DGF_SHOT_AT_FRAME=150"
        for k in range(0, len(cfg), 2):
            name, ew = cfg[k], cfg[k + 1]
            # WIN_RUNNER=win_cam.sh switches to the moving-frame audit's private runner (task cam_run, directory cam, variable CAM_OUT); win_rcl.sh = the rail LOD / model cull audit's (task rcl_run, directory rcl, RCL_OUT)
            runner = os.environ.get("WIN_RUNNER", "win_tko.sh")
            outvar = {"win_cam.sh": "CAM_OUT", "win_rcl.sh": "RCL_OUT"}.get(runner, "TKO_OUT")
            subprocess.run([os.path.join(HERE, runner), name, exe, "%s DGF_SHOT=%%%s%%\\%s.ppm %s" % (base, outvar, name, ew),
                            "-autostart=%s -undead -debugdata %s" % (sel, opt.get("--game-extra", "")), out, os.environ.get("TIMEOUT_S", "400")],
                           check=False)
    else:
        env = dict(os.environ, GAME_ARGS="-autostart=%s -undead -debugdata %s" % (sel, opt.get("--game-extra", "")), TIMEOUT_S=os.environ.get("TIMEOUT_S", "900"))
        if gldt:
            subprocess.run(["ssh", rpi, "rm -rf %s; mkdir -p %s" % (gl_root, " ".join("%s/%s" % (gl_root, n) for n, _, _ in names))], check=False)
        subprocess.run([os.path.join(HERE, "rpi5_ab.sh"), tag, out, "150", opt.get("--bin", "dgf")] + cfg, env=env, check=False)
        if gldt:
            for n, _, _ in names:
                dst = os.path.join(out, "gl", n)
                os.makedirs(dst, exist_ok=True)
                subprocess.run("ssh %s 'cd %s/%s && tar cf - --exclude=./tex .' | tar xf - -C %s" % (rpi, gl_root, n, dst), shell=True, check=False)
            subprocess.run(["ssh", rpi, "rm -rf %s" % gl_root], check=False)
    try:
        from PIL import Image
        for n, kind, idx in names:
            f = os.path.join(out, n + ".ppm")
            if os.path.exists(f):
                Image.open(f).save(os.path.join(out, "%s_%s.png" % (n, kind)))
                os.remove(f)
    except ImportError:
        pass


if __name__ == "__main__":
    main()
