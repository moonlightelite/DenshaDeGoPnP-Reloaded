#!/usr/bin/env python3
"""intro_timeline.py - per-frame start-of-run timeline of the ORIGINAL (frame_probe.c log) and of the implementation (DGF_START_TRACE).

  intro_timeline.py orig fp.log [--first N] [--only-changes]      the original's table (one row per game frame, see below)
  intro_timeline.py impl console.log [--only-changes]              the implementation's [start] lines as the same table
  intro_timeline.py diff ORIG_fp.log IMPL_console.log              the two timelines side by side, aligned on the first frame of startMapFunc

The original's game frame: the probe logs an event 'Y' at every call of the game's frame yield (ALYield_) and 'S' at every
eglSwapBuffers. GameTask 0x1e718c yields once per frame from ttDelayTask (0x198e1c) at the end of the frame, so the Y events whose
caller (ra) is inside ttDelayTask and whose fiber stack (sp) is the game fiber's are the frame boundaries; a Y line shows the words
as they stand AFTER that frame's logic. Without Y events (older logs) the S events are used and every swap is taken for a frame.

Frame 1 = the first frame of startMapFunc (mainMapMode == 1), i.e. the first frame startMapFunc(0) runs; the implementation's
[start] f=1 is the same frame.
"""
import re
import sys
from collections import Counter

KV = re.compile(r"(\w+)=(\S+)")
COLS = ["mmm", "sMode", "sCnt", "sWait", "sDoor", "dFade", "dCnt", "stInt", "stMode", "maxDisp", "mapCnt", "openCnt", "dispEnd", "routeCnt",
        "pcmFlag", "rt0", "rt1", "rt2", "secs", "tcnt", "tmode", "sSave", "key", "speed"]


def parse_orig(path):
    rows = []
    for line in open(path):
        parts = line.split()
        if len(parts) < 4 or parts[0] not in ("S", "Y"):
            continue
        d = dict(KV.findall(line))
        d["kind"] = parts[0]
        d["ev"] = int(parts[1])
        d["swap"] = int(parts[2])
        d["ms"] = float(parts[3])
        rows.append(d)
    return rows


def game_frames(rows):
    """The rows that stand for one game frame each."""
    ys = [r for r in rows if r["kind"] == "Y"]
    if ys:
        # the game fiber: the (ra, sp) pair that yields most often while mainMapMode >= 1 (the other fibers yield too)
        c = Counter((r.get("ra"), r.get("sp")) for r in ys if int(r.get("mmm", "-1")) >= 1)
        if c:
            key, _ = c.most_common(1)[0]
            return [r for r in ys if (r.get("ra"), r.get("sp")) == key], "Y %s" % (key,)
    # S events only (the yield hook of frame_probe.c crashes the game, so logs are S-only): every swap is a game frame unless the game state did not move
    # between two swaps (the render thread presented the same frame twice): consecutive swaps with the same counters are one frame.
    out, prev = [], None
    for r in rows:
        if r["kind"] != "S":
            continue
        key = tuple(r.get(c) for c in COLS if c not in ("key",)) + (r.get("fMode"), r.get("mfLen"), r.get("rt0"), r.get("tkread"))
        if key != prev:
            out.append(r)
        prev = key
    return out, "S (swaps, consecutive duplicates collapsed)"


def parse_impl(path):
    rows = []
    for line in open(path, errors="replace"):
        if "[start]" not in line:
            continue
        d = dict(KV.findall(line))
        d["clk"] = d.get("clk", "0")
        d["secs"] = d["clk"]
        d["kind"] = "I"
        rows.append(d)
    return rows


def first_start(rows):
    """Frame 1 = the first frame startMapFunc(0) ran: the first row of mainMapMode 1 whose morimori_wait is >= 1 (the init frame before it, where
    mainMapMode just became 1 and the counter is 0, is not a frame of the machine)."""
    for i, r in enumerate(rows):
        if int(r.get("mmm", "-1")) == 1 and int(r.get("sWait", "0")) >= 1:
            return i
    for i, r in enumerate(rows):
        if int(r.get("mmm", "-1")) == 1:
            return i
    return None


def show(rows, first=0, only_changes=False, limit=None):
    hdr = "%5s " % "f" + " ".join("%7s" % c for c in COLS)
    print(hdr)
    last = None
    n = 0
    for i, r in enumerate(rows):
        vals = tuple(r.get(c, "") for c in COLS)
        if only_changes and vals == last:
            continue
        last = vals
        print("%5d " % (i + 1 - first) + " ".join("%7s" % v for v in vals))
        n += 1
        if limit and n >= limit:
            break


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    mode = argv[1]
    only = "--only-changes" in argv
    if mode == "orig":
        rows = parse_orig(argv[2])
        fr, how = game_frames(rows)
        i0 = first_start(fr)
        print("# frames from %s; first startMapFunc frame at index %s" % (how, i0))
        show(fr[i0:] if i0 is not None else fr, 0, only)
    elif mode == "impl":
        rows = parse_impl(argv[2])
        show(rows, 0, only)
    elif mode == "diff":
        o, _ = game_frames(parse_orig(argv[2]))
        i0 = first_start(o)
        o = o[i0:] if i0 is not None else o
        im = parse_impl(argv[3])
        print("%5s | %s | %s" % ("f", "orig: " + " ".join(COLS[:14]), "impl"))
        for k in range(max(len(o), len(im))):
            a = o[k] if k < len(o) else {}
            b = im[k] if k < len(im) else {}
            fa = tuple(a.get(c, "") for c in COLS[:14])
            fb = tuple(b.get(c, "") for c in COLS[:14])
            if fa != fb or "--all" in argv:
                print("%5d | %s | %s" % (k + 1, " ".join(map(str, fa)), " ".join(map(str, fb))))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
