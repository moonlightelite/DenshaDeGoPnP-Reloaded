#!/usr/bin/env python3
"""result_post.py - turn a fetched run directory of orig_result_capture2.sh into the evidence set.

    scp -r <user>@<lan-host-1>:result_runs/rsB /scratch/rsB
    python3 -I tools/lane/result_post.py /scratch/rsB $HOME/agent_data/result_orig/B [--seed B]

Writes into DEST (PNG shots are copied, nothing is deleted from SRC):
  <tag>.png                 the shots listed in shots.jsonl (exact copies)
  manifest.json             one entry per shot: file, tag, label{rp,cnt} (DRAW-TIME state of the picture), post{rp,cnt} (counters read right after
                            the swap, one step ahead), resultput, cnt, flag, awards[5] (stations*1000, score, no-damage, condition, total),
                            secret, stations, credits, creditput{state,alpha,fade,stagger,disp}, titput{state,cnt}, explmsg{...},
                            menuinfo/subproc/sp_*, mmm, loadcnt, topneeds[7], rows[5] (sprite-move x,y,target,done and attach base),
                            stable (two counter reads while stopped agree), swapno, t_game_us (monotonic microseconds since the first swap), t_wall
  contact_NN.png            contact sheets (thumbnails labelled with the draw-time state)
  stamps.log, timeline.log  copies (the per-swap counter stamps and the driver's wall-clock timeline)
  timing.json               fps / phase durations derived from stamps.log (stops excluded)
"""
import argparse
import glob
import json
import os
import re
import shutil
import statistics
import sys

from PIL import Image, ImageDraw, ImageFont


# initGameResult 0x1fc758: stations*1000, score, +20000 when topneeds[6]==0, +5000 when topneeds[5]==0, total = the sum.
# (the lead's brief said B total = 1,259,567: that sum leaves out the 11,000 of the station row; the game computes 1,270,567)
SEED_PARAMS = {"Z": None, "A": (5, 123456, 1, 1), "B": (11, 1234567, 0, 0), "C": (30, 4321, 0, 1), "D": (1, 99999, 1, 0)}


def expected_awards(seed):
    p = SEED_PARAMS.get(seed)
    if not p:
        return None
    st, sc, a5, a6 = p
    nd = 20000 if a6 == 0 else 0
    cd = 5000 if a5 == 0 else 0
    return [st * 1000, sc, nd, cd, st * 1000 + sc + nd + cd]


def load_shots(src):
    recs = {}
    with open(os.path.join(src, "shots.jsonl")) as f:
        for line in f:
            line = line.strip()
            if line:
                r = json.loads(line)
                recs[r["tag"]] = r          # a later duplicate (retry) wins
    return list(recs.values())


def entry(r):
    c = r["c"]
    st = r.get("stop", {})
    return {
        "file": r["file"], "tag": r["tag"], "mode": r.get("mode"), "seed": r.get("seed"),
        "label": r.get("label"), "post": r.get("post"),
        "resultput": c["rp"], "cnt": c["cnt"], "flag": c["flag"],
        "awards": [c["aw_st"], c["aw_score"], c["aw_nodmg"], c["aw_cond"], c["aw_total"]],
        "secret": c["secret"], "stations": c["stations"], "credits": c["credits"],
        "creditput": {"state": c["creditput"], "alpha": c["cr_alpha"], "fade": c["cr_fade"], "stagger": c["cr_stagger"], "disp": c["cr_disp"]},
        "titput": {"state": c["titput"], "cnt": c["tit_cnt"]},
        "explmsg": {"state": c["explmsg"], "w4c": c["ex_4c"], "w50": c["ex_50"], "w54": c["ex_54"], "w58": c["ex_58"], "w5c": c["ex_5c"]},
        "menuinfo": c["menuinfo"], "subproc": c["subproc"], "sp_fade": c["sp_fade"], "sp_6c": c["sp_6c"], "sp_70": c["sp_70"],
        "mmm": c["mmm"], "loadcnt": c["loadcnt"], "gc": c["gc"],
        "topneeds": [c["top0"], c["top1"], c["top2"], c["top3"], c["top4"], c["top5"], c["top6"]],
        "gameover": {k[3:]: c[k] for k in c if k.startswith("go_")},
        "rows": r.get("rows"), "stable": r.get("stable"),
        "swapno": st.get("swapno"), "frame": st.get("frame"), "t_game_us": st.get("t_us"), "t_logic_us": st.get("t_logic_us"), "pre_n": st.get("pre_n"),
        "post_n": st.get("post_n"), "skip": st.get("skip"), "lag": st.get("lag"), "snapshot": r.get("snapshot"), "live": {"rp": r.get("c_live", {}).get("rp"), "cnt": r.get("c_live", {}).get("cnt")},
        "t_wall": r.get("t_wall"), "scrot_s": r.get("scrot_s"), "gl": r.get("gl"),
    }


def entry_yes(r):
    """Generic entry for the retry (Yes) sequence: all snapshot words of the frame that is on screen."""
    st = r.get("stop", {})
    return {"file": r["file"], "tag": r["tag"], "mode": r.get("mode"), "ev_n": st.get("ev_n"), "frame": st.get("frame"), "swapno": st.get("swapno"),
            "t_game_us": st.get("t_us"), "t_logic_us": st.get("t_logic_us"), "lag": st.get("lag"), "skip": st.get("skip"), "stable": r.get("stable"),
            "words": r["c"], "live": {k: r.get("c_live", {}).get(k) for k in ("mmm", "gc", "fo_mode", "fo_frame", "go_mainSt")},
            "t_wall": r.get("t_wall"), "scrot_s": r.get("scrot_s")}


def order_key(e):
    if "words" in e:
        return (e.get("ev_n") if e.get("ev_n") is not None else 10 ** 9, e["tag"])
    t = e["tag"]
    m = re.match(r"(pre_|s2_c|s4_c|post_)(\d+)", t)
    rank = {"pre_": 0, "s2_c": 1, "s4_c": 2, "post_": 3}.get(m.group(1), 4) if m else 5
    return (rank, int(m.group(2)) if m else 0, t)


def contact(dest, entries, per_page=20, cols=5, tw=256, th=144):
    try:
        font = ImageFont.load_default()
    except Exception:
        font = None
    pages = [entries[i:i + per_page] for i in range(0, len(entries), per_page)]
    names = []
    for pi, page in enumerate(pages):
        rows = (len(page) + cols - 1) // cols
        sheet = Image.new("RGB", (cols * tw, rows * (th + 14)), (24, 24, 24))
        d = ImageDraw.Draw(sheet)
        for i, e in enumerate(page):
            x, y = (i % cols) * tw, (i // cols) * (th + 14)
            try:
                im = Image.open(os.path.join(dest, e["file"])).convert("RGB").resize((tw, th), Image.LANCZOS)
                sheet.paste(im, (x, y + 14))
            except Exception as ex:
                d.text((x + 4, y + 20), "missing: %s" % ex, fill=(255, 80, 80), font=font)
            lab = e.get("label") or {}
            if "words" in e:
                w = e["words"]
                d.text((x + 3, y + 2), "%s ev%s mmm%s fo%s/%s gc%s" % (e["tag"], e.get("ev_n"), w.get("mmm"), w.get("fo_mode"), w.get("fo_frame"), hex(w.get("gc") or 0)),
                       fill=(255, 255, 255), font=font)
            else:
                d.text((x + 3, y + 2), "%s  [%s,%s] sw%s" % (e["tag"], lab.get("rp"), lab.get("cnt"), e.get("swapno")), fill=(255, 255, 255), font=font)
        n = "contact_%02d.png" % (pi + 1)
        sheet.save(os.path.join(dest, n))
        names.append(n)
    return names


def parse_stamps(path):
    """stamps.log of result_gate.c: 'L' lines = logic frames (snapshot at the end of the frame), 'D' lines = presented frames."""
    L, D, stops, resumes, misses, notes = {}, {}, [], [], [], []
    if not os.path.exists(path):
        return L, D, stops, resumes, misses, notes
    keys = ["t", "frame", "rp", "cnt", "flag", "top0", "loadcnt", "mmm", "dr_rp", "dr_cnt", "pre_n", "post_n", "skip", "lead"]
    for ln in open(path):
        ln = ln.rstrip("\n")
        if ln.startswith("L "):
            p = ln.split()
            if len(p) >= 15:
                r = dict(zip(keys, map(int, p[1:15])))
                L[r["frame"]] = r
        elif ln.startswith("D "):
            p = ln.split()
            if len(p) >= 5:
                D[int(p[4])] = {"t": int(p[1]), "lag": int(p[3]), "swap": int(p[2])}
        elif ln.startswith("# stop"):
            m = re.match(r"# stop (\d+) (\S+) at frame (\d+) t_us=(\d+)", ln)
            if m:
                stops.append((int(m.group(1)), m.group(2), int(m.group(3)), int(m.group(4))))
        elif ln.startswith("# resume"):
            m = re.match(r"# resume (\d+) t_us=(\d+)", ln)
            if m:
                resumes.append((int(m.group(1)), int(m.group(2))))
        elif ln.startswith("# miss"):
            misses.append(ln)
        elif ln.startswith("#"):
            notes.append(ln)
    return L, D, stops, resumes, misses, notes


def stats(dts):
    if not dts:
        return None
    dts = sorted(dts)
    mean = statistics.mean(dts)
    return {"n": len(dts), "median_ms": round(statistics.median(dts) / 1000, 2), "mean_ms": round(mean / 1000, 2),
            "p5_ms": round(dts[len(dts) // 20] / 1000, 2), "p95_ms": round(dts[-1 - len(dts) // 20] / 1000, 2),
            "fps_mean": round(1e6 / mean, 2), "fps_median": round(1e6 / statistics.median(dts), 2)}


def timing(src):
    L, D, stops, resumes, misses, notes = parse_stamps(os.path.join(src, "stamps.log"))
    out = {"logic_frames_logged": len(L), "presented_logged": len(D), "stops": len(stops), "misses": misses, "notes": notes[:12]}
    if not L:
        return out
    rs = dict(resumes)
    stop_iv = [(t, rs.get(seq, t)) for seq, tag, fr, t in stops]
    # a stop blocks the draw thread (SIGSTOP stops everything); the logic thread keeps running until the ring is full, so every interval
    # that touches a stop or the 3 frames after it is excluded from the rates
    def touches(a, b):
        return any(not (e + 150000 <= a or s >= b) for s, e in stop_iv)

    def clean(series, rows_ok):
        fr = sorted(series)
        dts = []
        for f0, f1 in zip(fr, fr[1:]):
            if f1 != f0 + 1 or not (rows_ok(f0) and rows_ok(f1)):
                continue
            a, b = series[f0]["t"], series[f1]["t"]
            if not touches(a, b):
                dts.append(b - a)
        return dts

    def rp_of(f):
        return L[f]["rp"] if f in L else None

    for name, rp in (("state2", 2), ("state4", 4)):
        out["present_" + name] = stats(clean(D, lambda f, rp=rp: rp_of(f) == rp))
        out["logic_" + name] = stats(clean(L, lambda f, rp=rp: L[f]["rp"] == rp))
    out["present_idle"] = stats(clean(D, lambda f: rp_of(f) == 0 and L.get(f, {}).get("top0") == 0))
    out["logic_idle"] = stats(clean(L, lambda f: L[f]["rp"] == 0 and L[f]["top0"] == 0))
    lags = [d["lag"] for f, d in D.items() if rp_of(f) in (2, 4)]
    if lags:
        out["lag_logic_ahead_of_present"] = {"min": min(lags), "max": max(lags), "mean": round(statistics.mean(lags), 2)}
    frames = sorted(L)

    def span(pred):
        sel = [f for f in frames if pred(L[f])]
        if len(sel) < 2:
            return None
        a, b = L[sel[0]]["t"], L[sel[-1]]["t"]
        st = sum(max(0, min(b, e) - max(a, s)) for s, e in stop_iv)
        return {"first_frame": sel[0], "last_frame": sel[-1], "frames": sel[-1] - sel[0] + 1, "wall_s": round((b - a) / 1e6, 3),
                "stopped_s": round(st / 1e6, 3), "active_s": round((b - a - st) / 1e6, 3)}

    out["phases_logic_time"] = {"pre_top0_to_screen": span(lambda r: r["top0"] == 1 and r["rp"] == 0 and r["pre_n"] >= 0),
                                "state2": span(lambda r: r["rp"] == 2), "state4": span(lambda r: r["rp"] == 4),
                                "after_screen_until_end": span(lambda r: r["post_n"] >= 0)}
    out["frames_with_cnt_jump"] = [(f, L[f]["rp"], L[f]["cnt"], L[f]["skip"]) for f in frames if L[f]["skip"]][:40]
    out["first_state2_frames"] = [L[f] for f in frames if L[f]["rp"] == 2][:4]
    out["last_frames_before_screen"] = [L[f] for f in frames if L[f]["rp"] == 0 and L[f]["top0"] == 1][-4:]
    lc = [(f, L[f]["loadcnt"]) for f in frames if L[f]["top0"] == 1 and L[f]["rp"] == 0]
    out["loadcnt_before_screen"] = {"first": lc[:3], "last": lc[-3:], "n_nonzero": sum(1 for _, v in lc if v), "n": len(lc)}
    after = []
    for seq, tag, fr, t in stops:
        if fr + 2 in D and fr + 1 in D and seq in rs:
            after.append({"tag": tag, "frame": fr, "dt_to_next_present_ms": round((D[fr + 1]["t"] - rs[seq]) / 1000, 2),
                          "dt_next_next_ms": round((D[fr + 2]["t"] - D[fr + 1]["t"]) / 1000, 2),
                          "logic_cnt_steps_next3": [L[f]["cnt"] - L[f - 1]["cnt"] for f in (fr + 1, fr + 2, fr + 3) if f in L and f - 1 in L and L[f]["rp"] == L[f - 1]["rp"]]})
    out["after_stop"] = after[:60]
    out["stopped_total_s"] = round(sum(e - s for s, e in stop_iv) / 1e6, 2)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("src")
    ap.add_argument("dest")
    ap.add_argument("--seed", default=None)
    ap.add_argument("--kind", default="result", choices=["result", "yes"])
    a = ap.parse_args()
    os.makedirs(a.dest, exist_ok=True)
    recs = load_shots(a.src)
    entries = []
    for r in recs:
        p = os.path.join(a.src, r["file"])
        if not os.path.exists(p):
            print("missing png", p, file=sys.stderr)
            continue
        shutil.copyfile(p, os.path.join(a.dest, r["file"]))
        entries.append(entry_yes(r) if a.kind == "yes" else entry(r))
    entries.sort(key=order_key)
    meta = {}
    mp = os.path.join(a.src, "meta.json")
    if os.path.exists(mp):
        meta = json.load(open(mp))
        shutil.copyfile(mp, os.path.join(a.dest, "meta.json"))
    seed = (a.seed or meta.get("seed") or (entries[0]["seed"] if entries else "Z")).upper()
    # acceptance: the awards read at every result-screen shot must be the ones the seed implies (a mismatch means the seed landed
    # before endMapFunc's write or the race was lost: re-run that seed)
    exp = expected_awards(seed)
    bad = []
    if a.kind == "yes":
        exp = None
    if exp:
        for e in entries:
            if e["resultput"] in (2, 4) and e["awards"] != exp:
                bad.append((e["tag"], e["awards"]))
    elif seed == "Z" and a.kind != "yes":
        for e in entries:
            if e["resultput"] in (2, 4) and e["awards"] != [0, 0, 0, 0, 0]:
                bad.append((e["tag"], e["awards"]))
    if meta.get("top0_cleared"):
        print("NOTE: a stale menu_topneeds[0]=%s was cleared by the driver before the decision" % meta.get("top0_before"))
    for e in entries:
        if e.get("skip"):
            print("NOTE: shot %s taken on a swap with a counter step of %+d (label unreliable)" % (e["tag"], e["skip"] + 1))
    if bad:
        print("SEED ACCEPTANCE FAILED for seed %s, expected awards %s:" % (seed, exp), file=sys.stderr)
        for b in bad[:10]:
            print("   ", b, file=sys.stderr)
    with open(os.path.join(a.dest, "manifest.json"), "w") as f:
        json.dump(entries, f, indent=1, sort_keys=True)
    names = contact(a.dest, entries)
    for nm in ("stamps.log", "timeline.log", "run.log", "plan.txt", "exit.txt", "q1.txt", "sys.log"):
        p = os.path.join(a.src, nm)
        if os.path.exists(p):
            shutil.copyfile(p, os.path.join(a.dest, nm))
    t = timing(a.src)
    with open(os.path.join(a.dest, "timing.json"), "w") as f:
        json.dump(t, f, indent=1)
    unst = [e["tag"] for e in entries if not e["stable"]]
    print("%d shots, %d contact sheets, unstable: %s" % (len(entries), len(names), unst))
    if bad:
        sys.exit(3)
    tot = sum(os.path.getsize(os.path.join(a.dest, e["file"])) for e in entries)
    print("png bytes: %.1f MB" % (tot / 1e6))


if __name__ == "__main__":
    main()
