#!/usr/bin/env python3
"""nat_pair.py - the per-tick words of a natural-drive PORT run (`[nat]` lines of DGF_NAT_TRACE=1, DGF_LEVER_REPLAY) against the ORIGINAL's timeline.csv (tools/lane/orig_nat_census.sh).

    nat_pair.py --orig TIMELINE.csv --impl CONSOLE.log [--live-mmm 2] [--csv OUT.csv] [--tol key=value,...]

Both runs are paired by LIVE SEGMENT and row: a segment is a maximal run of mainMapMode == 2 rows (a leg's live part), the row index inside it is the tick (the lever log is applied row by row,
src/gamelogic/lever_replay.h). For every paired tick the words are compared: clock (secs, tcnt), RunDist, speed (km/h), notch, brake, _RunRoutePos (route id, dist), DistStop, comp_addviewcant.
Output: per segment the number of paired ticks, the first tick each word leaves its tolerance, max / mean abs differences, the clock offset histogram; with --csv one row per paired tick.
The first tick a word diverges and the size of the divergence are findings (a word that tracks to the end needs no pin; one that does not is where the harness must pin the phase).
"""
import argparse
import csv
import re
import sys
from collections import Counter

KV = re.compile(r"(\w+)=(\S+)")
TOL = {"run": 0.01, "spd": 0.05, "ds": 0.01, "rrd": 0.01, "comp": 1e-4}


def load_orig(path, live_mmm):
    segs = []
    cur = None
    for r in csv.DictReader(open(path, newline="")):
        try:
            mmm = int(r["mmm"])
        except (KeyError, ValueError):
            continue
        if mmm != live_mmm:
            cur = None
            continue
        if cur is None:
            cur = []
            segs.append(cur)
        cur.append(r)
    return segs


REQ = ("seg", "j", "mmm", "clk", "tcnt", "run", "spd", "notch", "brake", "rr", "ds", "comp")


def load_impl(path, live_mmm):
    """Live segments of the port run keyed by the row j the line carries (a line another thread's output cut in half is dropped, the pairing does not shift): list of {j: line dict}."""
    segs = {}
    last = None   # the [nat3] line (speed limits / ATS / condition words) follows the [nat] line of the same tick: it is merged into it (a line another thread's output cut in half is dropped)
    for ln in open(path, errors="replace"):
        if "[nat3] " in ln:
            e = dict(KV.findall(ln))
            if last is not None and e.get("j") == last.get("j"):
                last["_n3"] = e
            continue
        if "[nat] " not in ln:
            continue
        d = dict(KV.findall(ln))
        last = d
        if not all(k in d for k in REQ):
            continue
        try:
            mmm = int(d["mmm"])
            sg = int(d["seg"])
            j = int(d["j"])
        except ValueError:
            continue
        if mmm != live_mmm or sg < 0:
            continue
        segs.setdefault(sg, {})[j] = d
    return [segs[k] for k in sorted(segs)]


def enumerate_sway():
    """(index in the port's `sw=` list, timeline column, tolerance): osc1 amp / out / phase, osc3, osc2 in the order of the registers"""
    return [(0, "amp1", 1e-6), (1, "out1", 1e-6), (2, "ph1", 0.5), (3, "amp3", 1e-6), (4, "out3", 1e-6), (5, "ph3", 0.5), (6, "amp2", 1e-6), (7, "out2", 1e-6), (8, "ph2", 0.5)]


def fl(x):
    try:
        return float(x)
    except (TypeError, ValueError):
        return float("nan")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--orig", required=True)
    ap.add_argument("--impl", required=True)
    ap.add_argument("--live-mmm", type=int, default=2)
    ap.add_argument("--train-lag", type=int, default=0,
                    help="compare the original's row j of the other trains' registers with the port's line j - LAG (default 0: the same index). The census of 2026-11-12 used 1 on the assumption that the gate's "
                         "snapshot precedes procRilTrain; BeginProcess (ALMaterialImp::BeginProcess 0x2a6d78) runs after ALL update steps of the frame, so the rows are the end-of-frame state, and the 1 "
                         "only hid the port's other trains moving one frame too early after a spawn (the missing __readwait frame, fixed by Train::readDone). Use 1 to reproduce the old tables.")
    ap.add_argument("--csv", default=None)
    ap.add_argument("--tol", default="")
    a = ap.parse_args()
    tol = dict(TOL)
    for kv in a.tol.split(","):
        if "=" in kv:
            k, v = kv.split("=", 1)
            tol[k] = float(v)
    os_ = load_orig(a.orig, a.live_mmm)
    is_ = load_impl(a.impl, a.live_mmm)
    print("segments: original %d, port %d" % (len(os_), len(is_)))
    out = open(a.csv, "w", newline="") if a.csv else None
    w = csv.writer(out) if out else None
    if w:
        w.writerow(["seg", "j", "L", "f", "swap", "clk_o", "tcnt_o", "clk_i", "tcnt_i", "run_o", "run_i", "spd_o", "spd_i", "notch_o", "notch_i", "brake_o", "brake_i", "rrid_o", "rrid_i", "rrd_o", "rrd_i", "ds_o", "ds_i", "comp_o", "comp_i"])
    for k in range(min(len(os_), len(is_))):
        o, i = os_[k], is_[k]
        n = len(o)
        first = {}
        mx = {}
        sm = {}
        bad = {}   # the number of ticks a word is beyond its tolerance
        clk_off = Counter()
        npair = 0
        for j in range(n):
            ri = i.get(j)
            if ri is None:
                continue
            ro = o[j]
            try:
                int(ri["notch"]); int(ri["brake"]); int(ri["clk"]); int(ri["tcnt"]); int(ri["rr"].split(",")[0]); float(ri["rr"].split(",")[1]); float(ri["run"])
            except (ValueError, IndexError):
                continue   # a line another thread's output cut in half
            npair += 1
            co = int(ro["secs"]) * 60 + int(ro["tcnt"])
            ci = int(ri["clk"]) * 60 + int(ri["tcnt"])
            clk_off[ci - co] += 1
            pairs = {
                "clk": (co, ci, 0.5),
                "run": (fl(ro["rundist"]), fl(ri["run"]), tol["run"]),
                "spd": (fl(ro["speed"]), fl(ri["spd"]), tol["spd"]),
                "notch": (int(ro["notch"]), int(ri["notch"]), 0.5),
                "brake": (int(ro["brake"]), int(ri["brake"]), 0.5),
                "rrid": (int(ro["rrp_id"]), int(ri["rr"].split(",")[0]), 0.5),
                "rrd": (fl(ro["rrp_d"]), fl(ri["rr"].split(",")[1]), tol["rrd"]),
                "ds": (fl(ro["diststop"]), fl(ri["ds"]), tol["ds"]),
                "comp": (fl(ro["acomp"]), fl(ri["comp"]), tol["comp"]),
                "life": (fl(ro["life"]), fl(ri["life"]) if "life" in ri else float("nan"), 0.5),
                "acnt": (fl(ro["acnt"]), fl(ri["acnt"]) if "acnt" in ri else float("nan"), 0.5),
                "aval": (fl(ro["aval"]), fl(ri["aval"]) if "aval" in ri else float("nan"), tol["comp"]),
            }
            # the ATS words (atsTmp, atsHit, atsChk, atsCTm, atsFrm: 0x6d2de0 family) against the port's `ats=` list
            if "ats" in ri:
                try:
                    av = [float(x) for x in ri["ats"].split(",")]
                except ValueError:
                    av = []
                if len(av) == 5:
                    for idx, key in enumerate(("atstmp", "atshit", "atschk", "atsctm", "atsfrm")):
                        pairs["a_" + key] = (fl(ro[key]), av[idx], 0.5)
            # the speed-limit / ATS / condition words of the [nat3] line (DGF_NAT_TRACE): lim0..2, comlim, comlimn, speedlim, comatc, sigchk, atstop, gc (the port's [nat] gc), stn is the chain id of the active station
            n3d = ri.get("_n3")
            if n3d is not None:
                try:
                    lm = [float(x) for x in n3d["lim"].split(",")]
                    for idx, key in enumerate(("lim0", "lim1", "lim2")):
                        pairs["n_" + key] = (fl(ro[key]), lm[idx], 0.01)
                    pairs["n_comlim"] = (fl(ro["comlim"]), float(n3d["comlim"]), 0.01)
                    pairs["n_comlimn"] = (fl(ro["comlimn"]), float(n3d["comlimn"]), 0.01)
                    pairs["n_speedlim"] = (fl(ro["speedlim"]), float(n3d["speedlim"]), 0.5)
                    pairs["n_comatc"] = (fl(ro["comatc"]), float(n3d["comatc"]), 0.01)
                    pairs["n_sigchk"] = (fl(ro["sigchk"]), float(n3d["sigchk"]), 0.5)
                    pairs["n_atstop"] = (fl(ro["atstop"]), float(n3d["atstop"]), 0.5)
                    pairs["n_gc"] = (float(int(ro["gc"], 16)), float(int(ri["gc"], 16)), 0.5)   # both hex words
                except (KeyError, ValueError, IndexError):
                    pass
            # the cab sway oscillators (trainsway 0x6d55a8..0x6d55c8: amp / out / phase of osc1, osc3, osc2) against the port's `sw=` list (DGF_NAT_TRACE)
            if "sw" in ri:
                try:
                    sv = [float(x) for x in ri["sw"].split(",")]
                except ValueError:
                    sv = []
                if len(sv) == 9:
                    for idx, key, tl_ in enumerate_sway():
                        pairs["sw_" + key] = (fl(ro[key]), sv[idx], tl_)
            # the other trains: the original's riltrain slot records (t1_* / t2_*) against the port's `tN=used,entry,moveMode,speed,posB,cum,routeId,routeDist`
            # the gate's snapshot (BeginProcess, ALMaterialImp::BeginProcess 0x2a6d78: once per frame after all update steps) holds the other trains as the end of sim frame j left them, the same as the
            # port's line j; --train-lag N compares with the port's line j - N (the census of 2026-11-12 used 1, which only hid the port's other trains moving one frame early after a spawn)
            rprev = i.get(j - a.train_lag)   # the first paired ticks have no earlier port line when the lag is > 0: the other trains are not compared there
            for sl in (("t1", "t2") if rprev is not None else ()):
                tv = rprev.get(sl, "").split(",")
                if len(tv) == 8:
                    try:
                        used_i = float(tv[0])
                        used_o = 1.0 if int(ro[sl + "_rs"]) != 0 else 0.0   # run state 0 = the record is free (a stale record keeps its old route / cum words)
                        pairs[sl + "_used"] = (used_o, used_i, 0.5)
                        if used_i and used_o:
                            pairs[sl + "_spd"] = (fl(ro[sl + "_speed"]), float(tv[3]), 0.05)
                            pairs[sl + "_pb"] = (fl(ro[sl + "_pb"]), float(tv[4]), 1e-4)
                            pairs[sl + "_cum"] = (fl(ro[sl + "_cum"]), float(tv[5]), 0.02)
                            pairs[sl + "_rid"] = (float(ro[sl + "_rid"]), float(tv[6]), 0.5)
                            pairs[sl + "_rd"] = (fl(ro[sl + "_rd"]), float(tv[7]), 0.02)
                    except (ValueError, KeyError):
                        pass
            for key, (vo, vi, t) in pairs.items():
                dlt = abs(vo - vi)
                if dlt != dlt:
                    continue
                mx[key] = max(mx.get(key, 0.0), dlt)
                sm[key] = sm.get(key, 0.0) + dlt
                if dlt > t:
                    bad[key] = bad.get(key, 0) + 1
                    if key not in first:
                        first[key] = (j, vo, vi)
            if w:
                w.writerow([k, j, ro.get("L"), ri.get("f"), ri.get("swap"), ro["secs"], ro["tcnt"], ri["clk"], ri["tcnt"], ro["rundist"], ri["run"], ro["speed"], ri["spd"], ro["notch"], ri["notch"],
                            ro["brake"], ri["brake"], ro["rrp_id"], ri["rr"].split(",")[0], ro["rrp_d"], ri["rr"].split(",")[1], ro["diststop"], ri["ds"], ro["acomp"], ri["comp"]])
        print("segment %d: original %d rows, port %d rows, paired %d" % (k, len(o), len(i), npair))
        print("  clock offset (port - original, ticks): %s" % ", ".join("%+d x%d" % (kk, vv) for kk, vv in sorted(clk_off.items())[:6]))
        for key in ("clk", "notch", "brake", "run", "spd", "ds", "rrid", "rrd", "comp", "life", "acnt", "aval", "a_atstmp", "a_atshit", "a_atschk", "a_atsctm", "a_atsfrm", "n_lim0", "n_lim1", "n_lim2", "n_comlim", "n_comlimn", "n_speedlim", "n_comatc", "n_sigchk", "n_atstop", "n_gc", "sw_amp1", "sw_out1", "sw_ph1", "sw_amp3", "sw_out3", "sw_ph3", "sw_amp2", "sw_out2", "sw_ph2", "t1_used", "t1_spd", "t1_pb", "t1_cum", "t1_rid", "t1_rd", "t2_used", "t2_spd", "t2_pb", "t2_cum", "t2_rid", "t2_rd"):
            if key in mx:
                f = first.get(key)
                print("  %-5s max |d| %.6g  mean %.6g  %s" % (key, mx[key], sm[key] / max(npair, 1), ("first beyond tolerance at tick %d (original %.6g, port %.6g), %d ticks beyond" % (f + (bad.get(key, 0),))) if f else "tracks to the end"))
    if out:
        out.close()


if __name__ == "__main__":
    main()
