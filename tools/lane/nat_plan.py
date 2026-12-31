#!/usr/bin/env python3
"""nat_plan.py - from a natural-drive ORIGINAL hold (tools/lane/orig_nat_census.sh) make everything the PORT run needs (tools/lane/impl_nat.sh):

    nat_plan.py RUNDIR [--out PLANDIR] [--legs N]

RUNDIR holds timeline.csv, keys.jsonl, captures.jsonl, rand.log (and gl/<tag>/ ring copies, dense/w<k>/ windows). Output in PLANDIR (default RUNDIR/plan):
  lever.txt     the lever table (nat_lever_table.py: one live segment per leg)
  plan.json     segments (L_edge, rows), captures (kind, tag, L, segment, j = L - L_edge, orig recorder frame), dense windows, the key list
  env.txt       the ENV words for impl_nat.sh: DGF_NO_AUTODECIDE=1 DGF_RAND_SHARED=<draw index at the first intro frame> DGF_KEYSCRIPT=<W entries> DGF_GLARM_J / DGF_GLRASTER_J
                (the port arms its recorder at the live-edge frames j of every capture: the ring frames j-RING..j+1 with the draws rasterised and the geometry kept, the dense windows draws swallowed)
Keys: the original's non-lever key presses after the timeline starts (the Returns of the departure intro and of the result screens) become `W<seg>.<mmm>.<gc hex>.<n>:<key>:<hold>` entries of
DGF_KEYSCRIPT (seg = the number of live edges before the key, -1 in the first intro): the key goes down when the n-th consecutive logic frame in mainMapMode mmm / GameCondition gc has finished (state, not tick: the port's result walk is not required to be as long
as the original's to receive its Return), held for the logged number of ticks. The lever keys (0 5 [ ] \\) are the lever log's business (DGF_LEVER_REPLAY) once the run is live; before it the
departure intro does not read the lever, and they are not replayed.
"""
import argparse
import csv
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import nat_lever_table as LT  # noqa: E402

LEVER_KEYS = {"0", "5", "bracketleft", "bracketright", "backslash"}
PORT_KEY = {"Return": "enter", "Down": "down", "Up": "up", "Right": "right", "Left": "left", "Escape": "esc"}


def load_timeline(path):
    rows = list(csv.DictReader(open(path, newline="")))
    return rows


def post_reset_keys(keys, first_sys):
    """Keys of the run after the map was loaded: _SysCount restarts at the map load, the menu keys before it carry the old count. The last decrease of sys_pre marks the reset."""
    start = 0
    for i in range(1, len(keys)):
        a, b = keys[i - 1].get("sys_pre"), keys[i].get("sys_pre")
        if a is not None and b is not None and b < a:
            start = i
    return [k for k in keys[start:] if k.get("sys_pre") is not None and k["sys_pre"] >= first_sys]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("rundir")
    ap.add_argument("--out", default=None)
    ap.add_argument("--ring", type=int, default=9, help="port ring frames recorded before each capture frame (the original ring has 8)")
    ap.add_argument("--port-trace", default=None, help="the console log of a sim-only port run of this hold (DGF_NAT_TRACE): gives the sequence frames of the live edges for DGF_RENDER_EDGE_F and the loop count to end the run at")
    ap.add_argument("--warm", type=int, default=150, help="DGF_RENDER_SKIP_UNARMED warm-up frames (0 = no render skipping)")
    a = ap.parse_args()
    run = a.rundir
    out = a.out or os.path.join(run, "plan")
    os.makedirs(out, exist_ok=True)
    rows = load_timeline(os.path.join(run, "timeline.csv"))
    by_sys = {}
    for r in rows:
        by_sys[int(r["sys"])] = r
    first_sys = int(rows[0]["sys"])
    # segments of live rows, L_edge per segment
    segs, gaps = LT.segments(os.path.join(run, "timeline.csv"))
    seg_edges = [s[0][0] for s in segs]
    seg_last = [s[-1][0] for s in segs]
    LT_args = type("A", (), {})
    lever_path = os.path.join(out, "lever.txt")
    LT.write_table(lever_path, os.path.join(run, "timeline.csv"), segs, "# lever table of %s\n" % run)
    plan = {"run": run, "segments": [{"edge_L": seg_edges[k], "last_L": seg_last[k], "rows": len(segs[k])} for k in range(len(segs))], "gap_ticks": gaps, "captures": [], "dense": [], "keys": []}

    def seg_of(L):
        k = -1
        for i, e in enumerate(seg_edges):
            if e <= L:
                k = i
        return k

    # ring captures
    arm_j, raster_j = [], []
    cap_path = os.path.join(run, "captures.jsonl")
    if os.path.exists(cap_path):
        for ln in open(cap_path):
            r = json.loads(ln)
            g = r.get("gate")
            if not g or not r.get("gl"):
                continue
            L = int(g["frame"])
            k = seg_of(L)
            if k < 0:
                continue
            j = L - seg_edges[k]
            tag = os.path.basename(r["gl"]["dir"].rstrip("/"))
            plan["captures"].append({"idx": r["idx"], "kind": r["kind"], "tag": tag, "L": L, "swapno": int(g["swapno"]), "seg": k, "j": j, "leg": r.get("leg"), "p_marker": r.get("p_marker"), "speed": g["snapshot"].get("speed")})
            lo = max(j - a.ring, 0)
            arm_j.append("%d:%d-%d" % (k, lo, j + 1))
            # the draws of the armed frames are rasterised (shot) and keep their geometry: the raster window is wider than the arm window by 2 frames on each side, because the recorder applies a
            # file toggled after sim frame n to a frame that is one or two pictures away (the sequence audit's pitfalls: the GL thread draws a frame after the sim toggled the file)
            raster_j.append("%d:%d-%d" % (k, max(lo - 2, 0), j + 3))
    # dense windows
    dd = os.path.join(run, "dense")
    if os.path.isdir(dd):
        for w in sorted(os.listdir(dd)):
            ip = os.path.join(dd, w, "index.json")
            sp = os.path.join(dd, w, "start_stop.json")
            if os.path.exists(sp):
                # the longest contiguous run of recorder frames in the window directory is the window: the mover also carries a few frames of the preceding ring (the leg-start ring is still in the
                # recorder's directory when the window opens), and when it crashed (holds N1 / T44) there is no index.json and the run is shorter than planned
                nums = sorted(int(m.group(1)) for m in (re.match(r"fr_(\d+)\.jsonl(\.gz)?$", f) for f in os.listdir(os.path.join(dd, w))) if m)
                best, cur = (0, 0), None
                for n_ in nums:
                    if cur is not None and n_ == cur[1] + 1:
                        cur = (cur[0], n_)
                    else:
                        cur = (n_, n_)
                    if cur[1] - cur[0] > best[1] - best[0]:
                        best = cur
                if best[1] - best[0] >= 30:
                    L0 = best[0] - 1                       # recorder frame N is logic frame N - 1
                    k = seg_of(L0)
                    j0 = L0 - seg_edges[k]
                    cnt = best[1] - best[0] + 1
                    plan["dense"].append({"w": w, "seg": k, "L0": L0, "j0": j0, "n": cnt, "moved": cnt, "first_frame": best[0], "partial": not os.path.exists(ip)})
                    arm_j.append("%d:%d-%d" % (k, max(j0 - 1, 0), j0 + cnt))
    # ALIGNMENT of the two runs' ticks: the departure intro's first mode change (startMapFunc sMode 0 -> 1) is at the port's sequence frame f = 62 (the port's intro is tick-exact with the original's,
    # local/research/sequence_audit_2026-11-11.md section 2), so the original row L has the port's sequence frame f = L - L_sm1 + 62 (Yamanote 01 hold N1: L_sm1 = 2606, f = L - 2544). The timeline
    # may start a few ticks into the intro: first_off = the port frames before the first row.
    L_sm1 = None
    for r in rows:
        if r["sMode"] == "1" and r["mmm"] == "1":
            L_sm1 = int(r["L"]); sys_sm1 = int(r["sys"])
            break
    f_off = (L_sm1 - 62) if L_sm1 is not None else None          # original L = f + f_off
    first_off = (int(rows[0]["L"]) - f_off - 1) if f_off is not None else 0   # the port's frames before the timeline's first row
    plan["f_off"] = f_off
    # the rand stream position the port needs (DGF_RAND_SHARED=<n>: the stream is at draw n when sequence frame 2 draws): rand.log has `R <n> <rv> <sys> ...` per draw; the draw of port frame 2 is the one
    # stamped with the original's sys of that tick (sys = L - 1907 style offset: sys of row L is in the timeline), n = its index (Yamanote 01 hold N1: sys 639, index 53; the sequence audit's hold had 52)
    rand_n = None
    rp = os.path.join(run, "rand.log")
    if os.path.exists(rp) and f_off is not None:
        sys_of_L = {int(r["L"]): int(r["sys"]) for r in rows[:5]}
        L2 = 2 + f_off
        sys_f2 = sys_of_L.get(L2)
        if sys_f2 is None:   # f = 2 is before the first timeline row: extrapolate (sys advances by one per logic frame)
            sys_f2 = int(rows[0]["sys"]) - (int(rows[0]["L"]) - L2)
        for ln in open(rp, errors="replace"):
            p = ln.split()
            if len(p) >= 4 and p[0] == "R":
                try:
                    if int(p[3]) == sys_f2:
                        rand_n = int(p[1])
                        break
                except ValueError:
                    pass
        plan["rand_sys_f2"] = sys_f2
    first_run_L = int(rows[0]["L"])
    # keys
    keys = [json.loads(l) for l in open(os.path.join(run, "keys.jsonl"))]
    keys = post_reset_keys(keys, first_sys)
    # state runs: (mmm, gc) consecutive-frame counters per row
    run_start = {}
    run_first_L = {}
    run_first_L_by_L = {}
    row_index = {}
    prev = None
    start_L = None
    for r in rows:
        kk = (r["mmm"], r["gc"])
        if kk != prev:
            start_L = int(r["L"])
            prev = kk
        run_start[int(r["sys"])] = (int(r["mmm"]), r["gc"], int(r["L"]) - start_L + 1)
        run_first_L[int(r["sys"])] = start_L
        run_first_L_by_L[int(r["L"])] = start_L
        row_index[int(r["L"])] = len(row_index)
    w_entries = []
    for k in keys:
        if k["key"] in LEVER_KEYS:
            continue
        sp, so = k["sys_pre"], k.get("sys_post") or k["sys_pre"] + 3
        st = run_start.get(sp)
        if st is None:
            continue
        mmm, gc, n = st
        hold = max(so - sp, 2)
        pk = PORT_KEY.get(k["key"])
        if pk is None:
            continue
        Lk = int(by_sys[sp]["L"])
        # WHEN the key goes down in the port: the original's key-down time is only known to the xdotool latency (a few ticks after sys_pre), so the press is placed by its EFFECT. If the state
        # words (mmm, gc, sMode, sDoor) change within 12 rows after the pre-read, the key is the cause of the change at row L_e: the port (a key pressed at the end of a frame acts in the
        # NEXT frame) presses it after the frame L_e - 1, i.e. the (L_e - 1)-th row of the run. A key without an effect keeps its pre-read row + 2.
        j0 = row_index[Lk]
        eff = None
        for d in range(1, 13):
            if j0 + d >= len(rows):
                break
            ra, rb = rows[j0 + d - 1], rows[j0 + d]
            if (ra["mmm"], ra["gc"], ra["sMode"], ra["sDoor"]) != (rb["mmm"], rb["gc"], rb["sMode"], rb["sDoor"]):
                eff = j0 + d
                break
        if eff is not None:
            Lp = int(rows[eff - 1]["L"])                       # the last frame before the effect
            runL0 = run_first_L_by_L[Lp]
            npress = Lp - runL0 + 1
            lag_note = "effect at L %d" % int(rows[eff]["L"])
            mmm_p, gc_p = rows[eff - 1]["mmm"], rows[eff - 1]["gc"]
            first_run = (runL0 == first_run_L)
        else:
            npress = n + 2
            lag_note = "no effect within 12 rows"
            mmm_p, gc_p = mmm, gc
            first_run = (first_run_L == run_first_L[sp])
        w_entries.append("W%d.%d.%s.%d:%s:%d" % (seg_of(Lk), int(mmm_p), gc_p, npress + (first_off if first_run else 0), pk, hold))
        plan["keys"].append({"key": k["key"], "sys_pre": sp, "sys_post": so, "mmm": mmm, "gc": gc, "n": n, "placed": lag_note})
    plan["rand_draws_before_first_row"] = rand_n
    env = []
    env.append("DGF_NO_AUTODECIDE=1")
    # the original draws the roll rocking (comp_addviewcant) and the dwell sway of the cab; the fixed-step lane draws neither by default (host policy, native_ports.h cabRollDrawnFor): switch both on, and the
    # one draw of the frame that leaves the start mode (game_loop.h departureFrameTimeCtl) so that the rand stream stays aligned with the original's
    env.append("DGF_CAB_ROLL=1 DGF_CAB_SWAY=1 DGF_START_EXIT_VIEW=1 DGF_COMP_REPLAY=1 DGF_SWAY_REPLAY=1 DGF_ROTY_REPLAY=1 DGF_LIFE_PIN=1")   # LIFE_PIN: the driver's life keeper restores inside the logic frame (src/gamelogic/lever_replay.h)
    if rand_n is not None:
        env.append("DGF_RAND_SHARED=%d" % rand_n)
    if w_entries:
        env.append("DGF_KEYSCRIPT=%s" % ",".join(w_entries))
    if a.port_trace and a.warm > 0:
        edge_f, last_f = {}, 0
        want = {}
        for c_ in plan["captures"]:
            want[(c_["seg"], c_["j"] + 3)] = True
        for w_ in plan["dense"]:                                   # the end of every dense window counts too (a window can end after the last ring)
            want[(w_["seg"], w_["j0"] + w_["moved"] + 3)] = True
        import re as _re
        for ln in open(a.port_trace, errors="replace"):
            m = _re.match(r"\[nat\] f=(\d+) swap=\d+ seg=(-?\d+) j=(\d+) ", ln)
            if not m:
                continue
            f_, sg_, j_ = int(m.group(1)), int(m.group(2)), int(m.group(3))
            if sg_ >= 0 and j_ == 1:
                edge_f.setdefault(sg_, f_)
            if (sg_, j_) in want:
                last_f = max(last_f, f_)
        env.append("DGF_RENDER_SKIP_UNARMED=%d" % a.warm)
        if edge_f:
            env.append("DGF_RENDER_EDGE_F=%s" % ",".join(str(edge_f[k]) for k in sorted(edge_f)))
        if last_f:
            env.append("DGF_EXIT_AFTER=%d" % (last_f + 700))
        plan["port_edges_f"] = edge_f
        plan["port_last_capture_f"] = last_f
    if arm_j:
        env.append("DGF_GLARM_J=%s" % ",".join(arm_j))
    if raster_j:
        env.append("DGF_GLRASTER_J=%s" % ",".join(raster_j))
    open(os.path.join(out, "env.txt"), "w").write(" ".join(env) + "\n")
    json.dump(plan, open(os.path.join(out, "plan.json"), "w"), indent=1)
    print("segments %d (L gaps filled: %d), captures with a ring %d, dense windows %d, keys replayed %d, rand draws before the first row %s" % (
        len(segs), gaps, len(plan["captures"]), len(plan["dense"]), len(w_entries), rand_n))
    print("ENV: " + " ".join(env)[:600])


if __name__ == "__main__":
    main()
