#!/usr/bin/env python3
"""startcheck_trace_cmp.py - the Start Check art of a GL trace as numbers: the exam sprites of every frame of an ORIGINAL trace
(tools/lane/orig_startcheck_capture.sh, GLXTRACE_VERTS=1) or of a PORT trace (DGF_GLTRACE_OUT + DGF_GLTRACE_VERTS=1), tied to the exam counters.

  startcheck_trace_cmp.py orig TRACE [--range A B]          one line per frame with exam art: stamp (ExamState / frame / alpha), then per exam sprite
                                                              the canvas x of its left edge and the colour alpha as a fade-in index
  startcheck_trace_cmp.py port TRACE [--console LOG]        the same for a port trace; --console (a DGF_EXAM_DBG=2 console) names each frame's
                                                              state / frame / pulse by swap number

The exam sprites are told apart by their rectangles (the ellipse 905.4 x 466.4 screen px, the controller pictures, the caption 233.2 x 30.9 and the arrows),
because the port's trace does not name its textures. The 600 x 420 menu canvas is drawn at 720 / 420 = 1.7143 and centred (x offset 125.714). A sprite's
colour alpha is (colour table alpha) * frame * 0.05 / 128 in state 2: `index` below inverts that to the frame index k that painted it, and `n` is the number
of 0.8 slowdown steps the group's slide-in has made (offset = 600 * 0.8^n canvas units from the settled position).

Findings that the numbers settled (2026-10-28): in the ORIGINAL's GL frames n = k + 1 (the slide-in is one step ahead of the fade); see
docs/START_CHECK_CONTROLLER_TYPES_RE.md.
"""
import argparse
import math
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "menus_b"))
sys.path.insert(0, HERE)
import trace_sprites as ts  # noqa: E402
import startcheck_trace as st  # noqa: E402

SCALE = 720.0 / 420.0
XOFF = 125.7143


def canvas_x(px):
    return (px - XOFF) / SCALE


def exam_draws(draws):
    """the draws of the exam illustration of a frame: [(kind, canvas x, canvas y, w, h, alpha 0..1)].
    The two cross lines (boxes) come first; every textured draw after them up to the black pillar boxes is an exam sprite, in the order of the
    sprite pool (ellipse / controller / caption / arrows ... whatever the type has): kind `art<i>_<w>x<h>` (screen size in px)."""
    out = []
    after = False
    for d in draws:
        r = d["rect"]
        w, h = r[2] - r[0], r[3] - r[1]
        uv = d["uv"]
        if abs(uv[2] - uv[0] - 1.0) < 0.01 and abs(uv[3] - uv[1] - 419.0) < 0.01:
            # ORIGINAL: the cross lines are entryFastBox1 boxes whose uv are the canvas box (299,0)-(300,419) / (0,219)-(599,221)
            out.append(("cross_v", uv[0], uv[1], 1.0, 419.0, d["color"][3]))
            continue
        if abs(uv[3] - uv[1] - 2.0) < 0.01 and abs(uv[2] - uv[0] - 599.0) < 0.01:
            out.append(("cross_h", uv[0], uv[1], 599.0, 2.0, d["color"][3]))
            after = True
            continue
        if abs(w - 1.7) < 0.2 and abs(h - 718.3) < 1.0:
            out.append(("cross_v", canvas_x(r[0]), r[1] / SCALE, w / SCALE, h / SCALE, d["color"][3]))    # PORT: the same box as screen pixels
            continue
        if abs(h - 3.4) < 0.3 and abs(w - 1026.9) < 1.0:
            out.append(("cross_h", canvas_x(r[0]), r[1] / SCALE, w / SCALE, h / SCALE, d["color"][3]))
            after = True
            continue
        if not after:
            continue
        if d["color"][0] + d["color"][1] + d["color"][2] < 0.01:
            after = False       # the black pillar boxes end the list
            continue
        out.append(("art%d_%.0fx%.0f" % (sum(1 for o in out if o[0].startswith("art")), w, h), canvas_x(r[0]), r[1] / SCALE, w / SCALE, h / SCALE, d["color"][3]))
    return out


def alpha_index(alpha, A):
    a = int(round(alpha * 128.0)) if A else 0
    return [k for k in range(0, 21) if int(float(A) * k * 0.05000000074505806) == a]


def slide_steps(offset):
    if offset <= 0.01:
        return None
    n = round(math.log(offset / 600.0) / math.log(0.8))
    return n if abs(600 * 0.8 ** n - offset) < 0.2 else None


# ---- port trace: the colour uniform is location 2, the vertices come from glBufferVerts before each glDrawArrays, frames end at eglSwapBuffers
def port_frames(path):
    mvp = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]
    color = (1.0, 1.0, 1.0, 1.0)
    pend = None
    frames, cur = [], []
    for line in open(path, errors="replace"):
        if line.startswith("#"):
            continue
        p = line.split(None, 2)
        if len(p) < 2 or not p[0].isdigit():
            continue
        name, args = p[1], (p[2].rstrip("\n") if len(p) > 2 else "")
        if name == "glUniform4f":
            t = args.split()
            if ts.hx(t[0]) == 2:
                color = tuple(ts.f32(x) for x in t[1:5])
        elif name == "glUniformMatrix4fv":
            t = args.split()
            vals = [ts.f32(x) for x in t[3:19]]
            if len(vals) == 16:
                mvp = vals
        elif name == "glBufferVerts":
            pend = ts.parse_impl_verts(args)
        elif name == "glDrawArrays" and pend:
            d = ts.make_draw(int(p[0]), 0, {}, color, mvp, pend, "impl")
            if d:
                cur.append(d)
        elif name == "eglSwapBuffers":
            frames.append(cur)
            cur = []
    return frames


def console_map(path):
    """swap -> (state, frame, pulse) of a DGF_EXAM_DBG=2 console"""
    m = {}
    for line in open(path, errors="replace"):
        i = line.find("[exam] swap=")
        if i < 0:
            continue
        g = re.search(r"swap=(\d+) state=(\d+) frame=(\d+) pulse=(\d+)", line[i:])
        if g:
            m[int(g.group(1))] = tuple(int(x) for x in g.groups()[1:])
    return m


def describe(items, A_by_kind):
    parts = []
    for kind, cx, cy, w, h, a in items:
        k = alpha_index(a, A_by_kind.get(kind, 128)) if not kind.startswith("art") else ""
        parts.append("%s x=%.2f y=%.2f a=%.3f k=%s" % (kind, cx, cy, a, k))
    return " | ".join(parts)


def signature(items):
    """kind -> (canvas x, canvas y, alpha) of a frame's exam sprites"""
    return {k: (cx, cy, al) for k, cx, cy, w, h, al in items}


def sig_diff(a, b, tol_pos=0.02, tol_a=0.004):
    """differences between two signatures: [] when every sprite of both sides is at the same place with the same alpha"""
    out = []
    for k in sorted(set(a) | set(b)):
        if k not in a or k not in b:
            out.append("%s only in %s" % (k, "orig" if k in a else "port"))
            continue
        (ax, ay, aa), (bx, by, ba) = a[k], b[k]
        if abs(ax - bx) > tol_pos or abs(ay - by) > tol_pos or abs(aa - ba) > tol_a:
            out.append("%s orig (%.2f,%.2f a=%.3f) port (%.2f,%.2f a=%.3f)" % (k, ax, ay, aa, bx, by, ba))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("flavour", choices=("orig", "port", "cmp"))
    ap.add_argument("trace", help="the trace (cmp: the ORIGINAL's; --port-trace is the port's)")
    ap.add_argument("--port-trace", help="cmp: the port trace to match every exam frame of the original against")
    ap.add_argument("--range", nargs=2, type=int)
    ap.add_argument("--console")
    a = ap.parse_args()
    # colour table alpha of the sprites (exam_menu_data kColor): the ellipse index 1 -> 64, the controller 5 -> 128, caption / arrows 128 / 128
    A = {"cross_v": 128, "cross_h": 128, "ellipse": 64, "ctrl2": 128, "caption": 128, "arrow_curved": 128, "arrow_straight": 128}
    if a.flavour == "cmp":
        recs = ts.load(a.trace, *(a.range or (None, None)))
        tex_recs = [r for r in recs if r[1] in ("glTexImage2D", "glGenTextures")]
        pf = [signature(exam_draws(f)) for f in port_frames(a.port_trace)]
        cm = console_map(a.console) if a.console else {}
        same = diff = 0
        for i, (fr, meta) in enumerate(st.frames_with_meta(recs)):
            items = exam_draws(st.draws_of(fr, tex_recs))
            if not items:
                continue
            sig = signature(items)
            best = min(((len(sig_diff(sig, p)), j) for j, p in enumerate(pf) if p), default=(99, -1))
            if best[0] == 0:
                same += 1
                print("frame %3d es=%s fr=%s al=%s: IDENTICAL to port frame %d %s" % (i, meta.get("es"), meta.get("fr"), meta.get("al"), best[1], cm.get(best[1] + 1, "")))
            else:
                diff += 1
                print("frame %3d es=%s fr=%s al=%s: closest port frame %d %s: %s" % (i, meta.get("es"), meta.get("fr"), meta.get("al"), best[1], cm.get(best[1] + 1, ""),
                                                                          "; ".join(sig_diff(sig, pf[best[1]]))))
        print("%d original exam frames identical to some port frame, %d not" % (same, diff))
    elif a.flavour == "orig":
        recs = ts.load(a.trace, *(a.range or (None, None)))
        tex_recs = [r for r in recs if r[1] in ("glTexImage2D", "glGenTextures")]
        for i, (fr, meta) in enumerate(st.frames_with_meta(recs)):
            items = exam_draws(st.draws_of(fr, tex_recs))
            if items:
                print("frame %3d es=%s fr=%s al=%s: %s" % (i, meta.get("es"), meta.get("fr"), meta.get("al"), describe(items, A)))
    else:
        cm = console_map(a.console) if a.console else {}
        for i, fr in enumerate(port_frames(a.trace)):
            items = exam_draws(fr)
            if items:
                print("frame %3d %s: %s" % (i, cm.get(i + 1, ""), describe(items, A)))


if __name__ == "__main__":
    main()
