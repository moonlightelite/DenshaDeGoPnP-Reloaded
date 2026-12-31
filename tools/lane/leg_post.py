#!/usr/bin/env python3
"""leg_post.py RUN_DIR [STOP_PREFIX] - condense a leg-end capture of the ORIGINAL (tools/lane/orig_leg_capture.sh / orig_leg_end.py).

Reads RUN_DIR/timeline.csv[.gz] (one row per logic frame of the gate: L, t_us, ev, then every word of stop_gate.c WORDS + tools/lane/leg_words.h),
RUN_DIR/audio.log (sound / announcement calls per logic frame), RUN_DIR/shots.jsonl and RUN_DIR/timeline.log, and prints

  * the phases of the last stop's chain: run-length encoding of the key words (mmm, srmode, proc, endmanage, es_state, menuinfo, subp, resultput, mgid) with the first
    and last logic frame L, the frames since the judged edge (ev), the length in logic frames and in presented (row) frames, and the counters inside;
  * the counters of the ending (staffn, ei_*, tn0..tn6) and of the result screen (rescnt) at the phase starts;
  * the sound calls with the logic frame and ev they happened at (PcmPlay / BgmPlay / Voice / Se..., OpenAL source calls) between mmm 4 and the end;
  * the shots (tag, ev, label words).

Rows are logic frames the gate saw (BeginProcess hook): with the engine's catch-up steps (gate mode DRIVE / FAST) a row can stand for several update steps - the word
counters (staffn, rescnt, srframe, tcnt) show it; the EXACT gate mode (sync1) makes every row one update step.
"""
import csv
import gzip
import io
import json
import os
import sys


def open_text(path):
    if path.endswith(".gz"):
        return io.TextIOWrapper(gzip.open(path, "rb"), encoding="utf-8", errors="replace")
    return open(path, encoding="utf-8", errors="replace")


def find(run, name):
    for n in (name, name + ".gz"):
        p = os.path.join(run, n)
        if os.path.exists(p):
            return p
    return None


KEY = ["mmm", "srmode", "proc", "endmanage", "es_state", "menuinfo", "subp", "resultput", "mgid"]


def main():
    run = sys.argv[1]
    tp = find(run, "timeline.csv")
    if not tp:
        print("no timeline.csv in", run)
        return 2
    rows = list(csv.DictReader(open_text(tp)))
    print("%d timeline rows" % len(rows))

    def iv(r, k, default=0):
        try:
            return int(r.get(k, default), 16) if k in ("mgid", "gc", "gcbk") else int(float(r.get(k, default)))
        except (TypeError, ValueError):
            return default

    # the judged edges: rising edge of gcbk & 0x100
    edges = []
    prev = 0
    for i, r in enumerate(rows):
        cur = 1 if (iv(r, "gcbk") & 0x100) else 0
        if cur and not prev:
            edges.append(i)
        prev = cur
    print("judged edges (row index, L, ev):", [(i, rows[i]["L"], rows[i]["ev"]) for i in edges])
    if not edges:
        return 0
    last = edges[-1]
    print("\n== phases of the last stop's chain (from the judged row %d, L %s) ==" % (last, rows[last]["L"]))
    start = last
    cur_key = None
    seg0 = None
    segs = []
    for i in range(start, len(rows)):
        k = tuple(iv(rows[i], w, -1) for w in KEY)
        if k != cur_key:
            if cur_key is not None:
                segs.append((seg0, i - 1, cur_key))
            cur_key, seg0 = k, i
    segs.append((seg0, len(rows) - 1, cur_key))
    print("%6s %6s %7s %7s  %s   %s" % ("row0", "row1", "L0", "ev0", "rows", " ".join("%s" % w for w in KEY)))
    for a, b, k in segs:
        r0, r1 = rows[a], rows[b]
        extra = []
        for w in ("srframe", "staffn", "rescnt", "gs_frame", "fow_frame"):
            if r0.get(w) is not None and (iv(r0, w) != 0 or iv(r1, w) != 0):
                extra.append("%s %d..%d" % (w, iv(r0, w), iv(r1, w)))
        print("%6d %6d %7s %7s  %5d   %s   %s" % (a, b, r0["L"], r0["ev"], b - a + 1, " ".join("%3d" % x for x in k), "; ".join(extra)))
    print("\n== ending words at the first row of the EndingTask / MenuTask ==")
    for i in range(start, len(rows)):
        r = rows[i]
        if iv(r, "proc") == 4:
            print("EndingTask first row %d L %s ev %s: " % (i, r["L"], r["ev"]) + " ".join("%s=%s" % (w, r.get(w)) for w in
                  ("endmode", "endmanage", "staffn", "staffend", "es_state", "ei_dia", "ei_train", "ei_first", "ei_route", "ei_cnt", "tn0", "tn1", "tn2", "tn3", "tn4", "tn5", "tn6")))
            break
    for i in range(start, len(rows)):
        r = rows[i]
        if iv(r, "proc") == 3:
            print("MenuTask first row %d L %s ev %s: " % (i, r["L"], r["ev"]) + " ".join("%s=%s" % (w, r.get(w)) for w in
                  ("menuinfo", "mi64", "mi6c", "subp", "mgid", "tn0", "tn1", "tn2", "tn3", "tn4", "tn5", "tn6")))
            break
    ap = os.path.join(run, "audio.log")
    if os.path.exists(ap):
        print("\n== audio calls after the last judged edge (logic frame L, ev, name, args) ==")
        L0 = int(rows[last]["L"])
        n = 0
        for line in open(ap, errors="replace"):
            p = line.split()
            if len(p) < 5 or p[0] not in ("A", "AL"):
                continue
            try:
                L = int(p[1])
            except ValueError:
                continue
            if L < L0:
                continue
            ev = p[3]
            name = p[4]
            if name.startswith("alSource") and name in ("alSourcei", "alSourcef", "alSourceQueueBuffers", "alBufferData"):
                continue
            print("  L %d %s %s %s" % (L, ev, name, " ".join(p[5:9])))
            n += 1
            if n > 400:
                print("  ...")
                break
    sp = os.path.join(run, "shots.jsonl")
    if os.path.exists(sp):
        print("\n== shots ==")
        for line in open(sp):
            try:
                d = json.loads(line)
            except ValueError:
                continue
            lab = d.get("label", {})
            print("  %-16s ev %-6s mode %-6s %s" % (d.get("tag"), d.get("ev_n", "-"), d.get("mode"), " ".join("%s=%s" % (k, v) for k, v in lab.items() if v)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
