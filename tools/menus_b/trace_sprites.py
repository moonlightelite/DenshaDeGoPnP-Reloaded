#!/usr/bin/env python3
"""trace_sprites.py - turn the menu/sprite draws of a GL trace into a draw table.

Two trace flavours are understood:
  orig  tools/glxtrace.c with GLXTRACE_VERTS=1: `glDrawVerts` lines (client-side vertex data).
  impl  DGF_GLTRACE_OUT + DGF_GLTRACE_VERTS=1: `glBufferVerts` lines before each `glDrawArrays`.
For every textured quad it prints the bound texture (size, token), the uniform colour, the
screen-space rectangle (after the bound MVP, in pixels of a 1280x720 frame) and the uv rectangle.

  trace_sprites.py TRACE [--range A B] [--flavour orig|impl] [--frame N]
  trace_sprites.py TRACE --compare OTHER [--range ..] [--range2 ..]   (match draws by texture size)

Frames are separated by eglSwapBuffers (orig) / glClear (impl). --frame N picks the Nth complete frame
inside the range (default: the last complete one).
"""
import argparse
import re
import struct
import sys


def hx(s):
    return int(s, 16) if s.startswith("0x") else int(s)


def f32(s):
    return struct.unpack("<f", struct.pack("<I", int(s, 16)))[0]


VERT_RE = re.compile(r"v(\d+):((?: a\d+=[a-z]\d+n?\[[^\]]*\])+|\[[^\]]*\])")


def parse_orig_verts(text):
    """`| v0: a0=b4n[r,g,b,a] a1=f2[u,v] a2=f3[x,y,z]; v1: ...` -> list of dicts."""
    out = []
    for part in text.split(";"):
        part = part.strip()
        if not part.startswith("v"):
            continue
        v = {}
        for m in re.finditer(r"a(\d+)=([a-z])(\d+)(n?)\[([^\]]*)\]", part):
            vals = [float(x) for x in m.group(5).split(",") if x != ""]
            v[int(m.group(1))] = (m.group(2), vals, m.group(4) == "n")
        out.append(v)
    return out


def parse_impl_verts(rest):
    out = []
    for m in re.finditer(r"v(\d+):\[([^|\]]*)\|([^\]]*)\]", rest):
        pos = [float(x) for x in m.group(2).split(",")]
        uv = [float(x) for x in m.group(3).split(",")]
        out.append({"pos": pos, "uv": uv})
    return out


def load(path, a=None, b=None):
    recs = []
    with open(path, errors="replace") as f:
        for line in f:
            if line.startswith("#"):
                continue
            p = line.split(None, 2)
            if len(p) < 2 or not p[0].isdigit():
                continue
            seq = int(p[0])
            if a is not None and (seq < a or seq > b):
                # texture uploads outside the window still define the table
                if p[1] not in ("glTexImage2D", "glGenTextures"):
                    continue
            recs.append((seq, p[1], p[2].rstrip("\n") if len(p) > 2 else ""))
    return recs


def walk(recs, flavour):
    bound = 0
    tex = {}          # name -> (w, h, token)
    color = (1.0, 1.0, 1.0, 1.0)
    mvp = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]
    pend_verts = None
    have_verts = any(n == "glDrawVerts" for _, n, _ in recs)
    frames = [[]]
    for seq, name, args in recs:
        if name == "glBindTexture":
            t = args.split()
            bound = hx(t[1])
        elif name == "glTexImage2D":
            t = args.split()
            if hx(t[1]) == 0:
                owner = bound
                if len(t) > 9 and t[9].startswith("@"):
                    owner = hx(t[9][1:])      # tracer builds with the bound-name tag
                tex[owner] = (hx(t[3]), hx(t[4]), t[8] if len(t) > 8 else "")
        elif name == "glUniform4f":
            t = args.split()
            loc = hx(t[0])
            if loc == 1 or (flavour == "impl" and loc == 5):   # the port's sprite shader keeps the colour at uniform 5
                color = tuple(f32(x) for x in t[1:5])
        elif name == "glUniform4fv":
            # glUniform4fv(loc, count, v...): the title draws use count 1, so the colour is v[0..3]
            t = args.split()
            if hx(t[0]) == 1:
                color = tuple(f32(x) for x in t[2:6])
        elif name == "glUniformMatrix4fv":
            t = args.split()
            if hx(t[0]) == 0 or flavour == "impl":
                vals = [f32(x) for x in t[3:19]]
                if len(vals) == 16:
                    mvp = vals
        elif name == "glBufferVerts":
            pend_verts = parse_impl_verts(args)
        elif name == "glDrawVerts" and flavour == "orig":
            body = args.split("|", 1)[1] if "|" in args else ""
            vs = parse_orig_verts(body)
            frames[-1].append(make_draw(seq, bound, tex, color, mvp, vs, "orig"))
        elif name == "glDrawArrays" and flavour == "impl" and pend_verts:
            frames[-1].append(make_draw(seq, bound, tex, color, mvp, pend_verts, "impl"))
        elif name == "glDrawArrays" and flavour == "orig" and not have_verts:
            # trace without vertex dumps: keep the state only (inventory mode)
            frames[-1].append({"seq": seq, "tex": tex.get(bound, (0, 0, "?")), "tname": bound,
                               "color": color, "rect": (0.0, 0.0, 0.0, 0.0),
                               "uv": (0.0, 0.0, 0.0, 0.0), "n": 0, "vcol": None,
                               "mvp": tuple(mvp)})
        elif name in ("eglSwapBuffers",) and flavour == "orig":
            frames.append([])
        elif name == "glClear" and flavour == "impl":
            if frames[-1]:
                frames.append([])
    return frames


def to_px(mvp, x, y):
    ndc_x = mvp[0] * x + mvp[4] * y + mvp[12]
    ndc_y = mvp[1] * x + mvp[5] * y + mvp[13]
    return (ndc_x + 1.0) * 640.0, (1.0 - ndc_y) * 360.0


def make_draw(seq, bound, tex, color, mvp, verts, flavour):
    xs, ys, us, vs_, cols = [], [], [], [], []
    for v in verts:
        if flavour == "orig":
            if 2 not in v or 1 not in v:
                continue
            pos = v[2][1]
            uv = v[1][1]
            if 0 in v:
                c = v[0][1]
                cols.append([x / 255.0 for x in c] if v[0][2] else c)
        else:
            pos = v["pos"]
            uv = v["uv"]
        px, py = to_px(mvp, pos[0], pos[1])
        xs.append(px); ys.append(py); us.append(uv[0]); vs_.append(uv[1])
    if not xs:
        return None
    d = {
        "seq": seq, "tex": tex.get(bound, (0, 0, "?")), "tname": bound,
        "color": color, "rect": (min(xs), min(ys), max(xs), max(ys)),
        "uv": (min(us), min(vs_), max(us), max(vs_)), "n": len(xs),
        "vcol": tuple(cols[0]) if cols else None,
    }
    return d


def fmt(d):
    w, h, tok = d["tex"]
    r = d["rect"]
    vc = d["vcol"]
    return ("#%d tex=%dx%d %s col=(%.3f,%.3f,%.3f,%.3f)%s rect=(%.1f,%.1f)-(%.1f,%.1f) %.1fx%.1f uv=(%.4f,%.4f)-(%.4f,%.4f)" % (
        d["seq"], w, h, tok[-8:], d["color"][0], d["color"][1], d["color"][2], d["color"][3],
        (" vcol=(%.2f,%.2f,%.2f,%.2f)" % vc) if vc else "",
        r[0], r[1], r[2], r[3], r[2] - r[0], r[3] - r[1], d["uv"][0], d["uv"][1], d["uv"][2], d["uv"][3]))


def pick_frame(frames, n):
    full = [f for f in frames if f]
    if not full:
        return []
    if n is None:
        return [d for d in full[-2 if len(full) > 1 else -1] if d]
    return [d for d in full[min(n, len(full) - 1)] if d]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("trace")
    ap.add_argument("--range", nargs=2, type=int)
    ap.add_argument("--flavour", choices=("orig", "impl"))
    ap.add_argument("--frame", type=int)
    ap.add_argument("--compare")
    ap.add_argument("--range2", nargs=2, type=int)
    ap.add_argument("--flavour2", choices=("orig", "impl"))
    a = ap.parse_args()

    def run(path, rng, flav, fr):
        recs = load(path, *(rng or (None, None)))
        if flav is None:
            flav = "impl" if any(n == "glBufferVerts" for _, n, _ in recs[:5000] + recs[-5000:]) else "orig"
        frames = walk(recs, flav)
        return flav, pick_frame(frames, fr)

    fl, draws = run(a.trace, a.range, a.flavour, a.frame)
    print("# %s (%s): %d draws" % (a.trace, fl, len(draws)))
    if not a.compare:
        for d in draws:
            print(fmt(d))
        return
    fl2, draws2 = run(a.compare, a.range2, a.flavour2, None)
    print("# %s (%s): %d draws" % (a.compare, fl2, len(draws2)))
    used = set()
    for d in draws:
        best = None
        for j, e in enumerate(draws2):
            if j in used or e["tex"][:2] != d["tex"][:2]:
                continue
            dist = abs(e["rect"][0] - d["rect"][0]) + abs(e["rect"][1] - d["rect"][1])
            if best is None or dist < best[0]:
                best = (dist, j)
        if best is None:
            print("A-only  ", fmt(d))
        else:
            used.add(best[1])
            e = draws2[best[1]]
            print("A      ", fmt(d))
            print("B  d=%5.1f" % best[0], fmt(e))
    for j, e in enumerate(draws2):
        if j not in used:
            print("B-only  ", fmt(e))


if __name__ == "__main__":
    main()
