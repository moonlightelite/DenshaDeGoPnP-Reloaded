#!/usr/bin/env python3
"""over_pairs_by_frame.py ORIGRUN PORT_CONSOLE --out PAIRS.json [--off 2] [--check PAIRS0.json]

Pair the game-over overlay / Continue-prompt stops of tools/lane/orig_gldt_seq.sh (tags go_<n>, pr_<n>) with the port's `[gmover]` lines (DGF_GAMEOVER_DBG=1) BY THE TICK, not by the state tuple: the
overlay's tick of a stop is its logic frame minus the logic frame of go_0 (stops.jsonl `frame`), the port's `loop=` counter of a [gmover] line is that tick + --off (the first overlay row of both machines
agree at off = 1: original timeline row ev 439 = go5c 1, port loop 440). The tuple walk of seq_pause_pair.py pairs the SAME row for every stop of a static stretch (the Continue prompt waits for a key with
unchanging words), which is useless for a per-tick record comparison there. --check PAIRS0.json (the tuple walk's output) reports the stops where the two pairings disagree.
Output: {tag: port swap} (the swap of the [gmover] line).
"""
import argparse
import json
import re
import sys

RX = re.compile(r"\[gmover\] swap=(-?\d+) loop=(-?\d+) ")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("orig")
    ap.add_argument("console")
    ap.add_argument("--out", required=True)
    ap.add_argument("--off", type=int, default=1)
    ap.add_argument("--check", default=None)
    a = ap.parse_args()
    stops = [json.loads(l) for l in open(a.orig.rstrip("/") + "/stops.jsonl")]
    go0 = next(int(r["frame"]) for r in stops if r["tag"] == "go_0")
    port = {}
    for ln in open(a.console, errors="replace"):
        m = RX.search(ln)
        if m:
            port[int(m.group(2))] = int(m.group(1))
    out, miss = {}, []
    for r in stops:
        if not (r["tag"].startswith("go_") or r["tag"].startswith("pr_")):
            continue
        loop = int(r["frame"]) - go0 + a.off
        if loop in port:
            out[r["tag"]] = port[loop]
        else:
            miss.append(r["tag"])
    json.dump(out, open(a.out, "w"))
    print("paired %d stops, %d without a [gmover] row (the port left the overlay or has not reached the tick): %s" % (len(out), len(miss), " ".join(miss[:8])))
    if a.check:
        ref = json.load(open(a.check))
        bad = [(t, ref[t], out[t]) for t in out if t in ref and ref[t] != out[t]]
        print("tuple walk vs tick pairing: %d of %d common tags differ%s" % (len(bad), len([t for t in out if t in ref]), (": " + " ".join("%s %d/%d" % b for b in bad[:12])) if bad else ""))


if __name__ == "__main__":
    main()
