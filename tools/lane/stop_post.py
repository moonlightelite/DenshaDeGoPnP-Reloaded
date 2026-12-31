#!/usr/bin/env python3
"""stop_post.py - post-process a station-stop capture run (tools/lane/orig_stop_capture.sh) fetched from the RPi5.

    python3 -I tools/lane/stop_post.py RUN_DIR [DEST_DIR]

RUN_DIR holds shots.jsonl, <tag>.png, timeline.csv, audio.log, stamps.log, probe.csv, drive.log, timeline.log (+ gl/<tag>/ for GL runs).
Writes into DEST_DIR (default RUN_DIR/post):
  manifest.json      one entry per shot, ordered by logic frame: tag, ev (logic frames since the judged frame), srmode/srframe, gs state/frame, mmm, gcbk, fow
  segments.txt       the mode timeline from timeline.csv: every run of identical (mmm, srmode, fow_mode, gs_state) with its first logic frame, ev, length
  audio_by_ev.txt    audio.log lines with the ev (frames since the judged frame) of the logic frame they were issued in
  sheet_NN.png       contact sheets of the shots (label under every thumbnail)
"""
import csv
import json
import os
import sys

RUN = sys.argv[1]
DEST = sys.argv[2] if len(sys.argv) > 2 else os.path.join(RUN, "post")
os.makedirs(DEST, exist_ok=True)


def load_csv(path):
    rows = []
    with open(path) as f:
        for r in csv.DictReader(f):
            rows.append(r)
    return rows


def main():
    shots = []
    sp = os.path.join(RUN, "shots.jsonl")
    if os.path.exists(sp):
        shots = [json.loads(ln) for ln in open(sp)]
    shots.sort(key=lambda r: (r.get("frame") if r.get("frame") is not None else 0))
    man = []
    for r in shots:
        s = r.get("snapshot", {})
        man.append({"tag": r["tag"], "file": r["file"], "frame": r.get("frame"), "swapno": r.get("swapno"), "ev": r.get("ev_n"), "lag": r.get("lag"),
                    "srmode": s.get("srmode"), "srframe": s.get("srframe"), "gs_state": s.get("gs_state"), "gs_frame": s.get("gs_frame"), "mmm": s.get("mmm"),
                    "gcbk": "%x" % (s.get("gcbk", 0) & 0xffffffff), "fow": [s.get("fow_mode"), s.get("fow_frame")], "pf": [s.get("pf_mode"), s.get("pf_work")],
                    "life": s.get("life"), "bonus": s.get("bonus"), "stable": r.get("stable"), "gl": (r.get("gl") or {}).get("frame")})
    json.dump(man, open(os.path.join(DEST, "manifest.json"), "w"), indent=1)

    ev_of = {}
    tlp = os.path.join(RUN, "timeline.csv")
    if os.path.exists(tlp):
        rows = load_csv(tlp)
        keyf = ("mmm", "srmode", "fow_mode", "gs_state", "sMode")
        out = ["# first L, ev, length (logic frames), mmm srmode fow_mode gs_state sMode  | sr frame range, gs frame range, gcbk, tcmode"]
        cur = None
        for r in rows:
            L = int(r["L"])
            ev_of[L] = int(r["ev"])
            k = tuple(r[x] for x in keyf)
            if cur is None or cur["k"] != k:
                if cur:
                    out.append(fmt_seg(cur))
                cur = {"k": k, "L0": L, "ev0": int(r["ev"]), "n": 0, "sr": [r["srframe"], r["srframe"]], "gs": [r["gs_frame"], r["gs_frame"]], "gcbk": r["gcbk"], "tc": r["tcmode"]}
            cur["n"] += 1
            cur["sr"][1] = r["srframe"]
            cur["gs"][1] = r["gs_frame"]
        if cur:
            out.append(fmt_seg(cur))
        open(os.path.join(DEST, "segments.txt"), "w").write("\n".join(out) + "\n")

    ap = os.path.join(RUN, "audio.log")
    if os.path.exists(ap):
        out = []
        for ln in open(ap):
            p = ln.split()
            if len(p) < 4:
                continue
            try:
                L = int(p[1])
            except ValueError:
                continue
            ev = ev_of.get(L)
            out.append(("%6s" % ("-" if ev is None else ev)) + "  " + ln.strip())
        open(os.path.join(DEST, "audio_by_ev.txt"), "w").write("\n".join(out) + "\n")

    gl = os.path.join(RUN, "gl")
    if os.path.isdir(gl):
        import gzip
        import shutil
        import subprocess
        for tag in sorted(os.listdir(gl)):
            td = os.path.join(gl, tag)
            if not os.path.isdir(td):
                continue
            for nm in os.listdir(td):
                if nm.endswith(".gz"):
                    with gzip.open(os.path.join(td, nm), "rb") as fi, open(os.path.join(td, nm[:-3]), "wb") as fo:
                        shutil.copyfileobj(fi, fo)
                    os.remove(os.path.join(td, nm))
        subprocess.run([sys.executable, "-I", os.path.join(os.path.dirname(os.path.abspath(__file__)), "stop_gl_tables.py"), RUN, os.path.join(DEST, "gl")], check=False)
    try:
        from PIL import Image, ImageDraw
    except Exception:
        return
    TW, TH, COLS, ROWS = 320, 180, 4, 4
    page = 0
    for i0 in range(0, len(man), COLS * ROWS):
        chunk = man[i0:i0 + COLS * ROWS]
        sheet = Image.new("RGB", (COLS * TW, ROWS * (TH + 14)), (20, 20, 20))
        d = ImageDraw.Draw(sheet)
        for j, m in enumerate(chunk):
            try:
                im = Image.open(os.path.join(RUN, m["file"])).convert("RGB").resize((TW, TH))
            except Exception:
                continue
            x, y = (j % COLS) * TW, (j // COLS) * (TH + 14)
            sheet.paste(im, (x, y + 14))
            d.text((x + 2, y + 1), "%s ev%s sr%s/%s gs%s/%s" % (m["tag"], m["ev"], m["srmode"], m["srframe"], m["gs_state"], m["gs_frame"]), fill=(255, 255, 0))
        sheet.save(os.path.join(DEST, "sheet_%02d.png" % page))
        page += 1


def fmt_seg(c):
    return "L=%d ev=%d n=%d  %s  | sr %s..%s gs %s..%s gcbk=%s tc=%s" % (c["L0"], c["ev0"], c["n"], " ".join(c["k"]), c["sr"][0], c["sr"][1], c["gs"][0], c["gs"][1], c["gcbk"], c["tc"])


if __name__ == "__main__":
    main()
