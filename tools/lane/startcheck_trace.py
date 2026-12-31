#!/usr/bin/env python3
"""startcheck_trace.py - the Start Check frames of a GL trace as a table, tied to the exam counters.

  startcheck_trace.py TRACE --list [--range A B]            one line per frame: its index, the `swapwords` stamp (ExamState / frame / exproc_alpha / exam_conflg /
                                                             _Noch / _Brake / isdencon of tools/lane/orig_startcheck_capture.sh, ORIGINAL traces) and the draw count
  startcheck_trace.py TRACE --es S --fr F [--nth K] [--range A B] [--verts]
                                                             the draws of the K-th (default 0) frame stamped ExamState S, frame F: texture size / token, uniform colour,
                                                             screen rectangle, uv, and with --verts the four vertex colours of every quad
  startcheck_trace.py TRACE --frame N [--range A B] [--verts]   frame N by index

ORIGINAL traces (tools/glxtrace.c, GLXTRACE_VERTS=1, GLXTRACE_WORDS=...): frames end at eglSwapBuffers; the stamp line comes just before it. The
words are read when the GL thread swaps; the logic thread is about one frame ahead (tools/lane/result_gate.c), so the stamp of a frame can be one
step later than the counters its picture was made with: compare the drawn colours (state 2 / 6 alpha) before trusting a pairing.
For port traces (DGF_GLTRACE_OUT + DGF_GLTRACE_VERTS=1) use tools/menus_b/trace_sprites.py.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "menus_b"))
import trace_sprites as ts  # noqa: E402

WORDS = {0x6dce10: "cnt", 0x6dce14: "tpat", 0x6dce18: "tpsp", 0x6dce1c: "maxb", 0x6dce20: "es", 0x6dce24: "fr", 0x6dce28: "al", 0x6dce2c: "cf",
         0x6d1a3c: "brake", 0x6d1a44: "noch", 0x6d557c: "dn", 0x6096b4: "ea", 0x6e1698: "tput", 0x6e169c: "tcnt",
         0x6ce548: "xm", 0x6ce54c: "xm4c", 0x6ce550: "xm50", 0x6ce554: "xm54", 0x6ce558: "xm58", 0x6ce55c: "xm5c"}


def frames_with_meta(recs):
    """split the orig record list into frames at eglSwapBuffers; returns [(frame records, stamp dict)]"""
    out, cur, meta = [], [], {}
    for seq, name, args in recs:
        if name == "swapwords":
            for tok in args.split():
                if "=" in tok:
                    a, v = tok.split("=")
                    try:
                        meta[WORDS.get(int(a, 16), a)] = int(v, 16) - (1 << 32 if int(v, 16) >= 1 << 31 else 0)
                    except ValueError:
                        pass
        cur.append((seq, name, args))
        if name == "eglSwapBuffers":
            out.append((cur, meta))
            cur, meta = [], {}
    return out


def draws_of(frame_recs, tex_recs):
    """the draw table of one frame: texture state comes from tex_recs (all texture uploads of the trace) + the frame's own records"""
    frames = ts.walk(tex_recs + frame_recs, "orig")
    return [d for d in frames[-2 if len(frames) > 1 else -1] if d]


def vert_colours(frame_recs):
    """the per-vertex colours of every glDrawVerts of a frame, in draw order"""
    out = []
    for seq, name, args in frame_recs:
        if name == "glDrawVerts":
            body = args.split("|", 1)[1] if "|" in args else ""
            vs = ts.parse_orig_verts(body)
            cols = []
            for v in vs:
                if 0 in v:
                    c = v[0][1]
                    cols.append(tuple(round(x * (255.0 if v[0][2] else 1.0)) for x in c))
            out.append((seq, cols))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("trace")
    ap.add_argument("--range", nargs=2, type=int)
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--es", type=int)
    ap.add_argument("--fr", type=int)
    ap.add_argument("--nth", type=int, default=0)
    ap.add_argument("--frame", type=int)
    ap.add_argument("--verts", action="store_true")
    a = ap.parse_args()
    recs = ts.load(a.trace, *(a.range or (None, None)))
    tex_recs = [r for r in recs if r[1] in ("glTexImage2D", "glGenTextures")]
    frames = frames_with_meta(recs)
    if a.list:
        for i, (fr, meta) in enumerate(frames):
            n = sum(1 for _, nm, _ in fr if nm in ("glDrawVerts", "glDrawArrays", "glDrawElements"))
            print("%4d seq %d-%d draws %3d %s" % (i, fr[0][0], fr[-1][0], n, " ".join("%s=%s" % (k, v) for k, v in meta.items())))
        return
    pick = None
    if a.frame is not None:
        pick = a.frame
    elif a.es is not None:
        hits = [i for i, (_, m) in enumerate(frames) if m.get("es") == a.es and (a.fr is None or m.get("fr") == a.fr)]
        if a.nth >= len(hits):
            sys.exit("no such frame (%d stamped frames match)" % len(hits))
        pick = hits[a.nth]
    if pick is None:
        ap.error("--list, --frame or --es")
    fr, meta = frames[pick]
    print("# frame %d seq %d-%d stamp %s" % (pick, fr[0][0], fr[-1][0], " ".join("%s=%s" % (k, v) for k, v in meta.items())))
    draws = draws_of(fr, tex_recs)
    vc = vert_colours(fr) if a.verts else []
    vcmap = {s: c for s, c in vc}
    for d in draws:
        print(ts.fmt(d))
        if a.verts and d["seq"] in vcmap:
            print("      vertex colours", vcmap[d["seq"]])


if __name__ == "__main__":
    main()
