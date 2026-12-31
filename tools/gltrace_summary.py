#!/usr/bin/env python3
"""Summarise a dgf GL command trace (tools/glxtrace.c canonical format).

Usage:
  gltrace_summary.py TRACE                    per-frame draw summary + texture table
  gltrace_summary.py TRACE --compare OTHER    texture-token sets and draw counts diffed

A frame is the run of calls between two glClear calls that include
GL_COLOR_BUFFER_BIT. A draw record holds the program, the textures bound on
units 0..7 (as size + upload token), and the blend/depth/cull enables at the
time of the draw. Textures are identified by their upload token (size@hash),
so the same bytes uploaded by the original and the implementation match.

Why this matters: a texture drawn at 1x1 or with an unknown token is a
stand-in or a missing upload, and that is what the "missing geometry and
textures" symptom looks like at the GL level.
"""
import argparse
import collections

GL_TEXTURE_2D = 0x0DE1
GL_ACTIVE_TEXTURE_BASE = 0x84C0
GL_COLOR_BUFFER_BIT = 0x4000
GL_BLEND = 0x0BE2
GL_DEPTH_TEST = 0x0B71
GL_CULL_FACE = 0x0B44


def hx(s):
    return int(s, 16) if s.startswith("0x") else int(s)


def parse(path):
    recs = []
    with open(path) as f:
        for line in f:
            if not line.strip() or line.startswith("#"):
                continue
            parts = line.split()
            if len(parts) < 2 or not parts[0].isdigit():
                continue  # partial last line of a trace still being written
            recs.append((int(parts[0]), parts[1], parts[2:]))
    return recs


def walk(recs):
    unit = 0
    bound = {}          # (unit, target) -> texture name
    tex = {}            # texture name -> dict(w, h, token, seq)
    prog = 0
    blend = depth = cull = False
    frames = []
    cur = {"frame": 0, "draws": []}

    def tex_desc(name):
        t = tex.get(name)
        if not t:
            return "unknown"
        return "%dx%d %s" % (t["w"], t["h"], t["token"])

    for seq, name, a in recs:
        if name == "glActiveTexture":
            unit = hx(a[0]) - GL_ACTIVE_TEXTURE_BASE
        elif name == "glBindTexture":
            bound[(unit, hx(a[0]))] = hx(a[1])
        elif name == "glTexImage2D":
            n = bound.get((unit, GL_TEXTURE_2D), 0)
            tex[n] = {"w": hx(a[3]), "h": hx(a[4]), "token": a[8], "seq": seq}
        elif name == "glTexSubImage2D":
            n = bound.get((unit, GL_TEXTURE_2D), 0)
            if n in tex:
                tex[n]["token"] = a[8] + "+sub"
        elif name == "glCompressedTexImage2D":
            n = bound.get((unit, GL_TEXTURE_2D), 0)
            tex[n] = {"w": hx(a[3]), "h": hx(a[4]), "token": a[-1] + "+cmp", "seq": seq}
        elif name == "glUseProgram":
            prog = hx(a[0])
        elif name == "glEnable":
            c = hx(a[0])
            blend = blend or c == GL_BLEND
            depth = depth or c == GL_DEPTH_TEST
            cull = cull or c == GL_CULL_FACE
        elif name == "glDisable":
            c = hx(a[0])
            if c == GL_BLEND:
                blend = False
            elif c == GL_DEPTH_TEST:
                depth = False
            elif c == GL_CULL_FACE:
                cull = False
        elif name == "glClear":
            if hx(a[0]) & GL_COLOR_BUFFER_BIT and cur["draws"]:
                frames.append(cur)
                cur = {"frame": len(frames), "draws": []}
        elif name in ("glDrawArrays", "glDrawElements"):
            if name == "glDrawArrays":
                mode, count = hx(a[0]), hx(a[2])
            else:
                mode, count = hx(a[0]), hx(a[1])
            texs = []
            for u in range(8):
                n = bound.get((u, GL_TEXTURE_2D), 0)
                if n:
                    texs.append((u, tex_desc(n)))
            cur["draws"].append({
                "seq": seq, "call": name, "mode": mode, "count": count,
                "prog": prog, "texs": tuple(texs),
                "blend": blend, "depth": depth, "cull": cull,
            })
    if cur["draws"]:
        frames.append(cur)
    return frames, tex


def draw_key(d):
    t0 = next((desc for u, desc in d["texs"] if u == 0), "none")
    return (d["prog"], t0, d["mode"], d["count"])


def report(path, frames, tex):
    draws = [d for f in frames for d in f["draws"]]
    print("trace: %s" % path)
    print("frames (color-cleared): %d   draws: %d   textures uploaded: %d" % (
        len(frames), len(draws), len(tex)))
    per_tex = collections.Counter()
    for d in draws:
        for u, desc in d["texs"]:
            if u == 0:
                per_tex[desc] += 1
    print("\ndraws per unit-0 texture (size token):")
    for desc, n in per_tex.most_common(40):
        print("  %6d  %s" % (n, desc))
    small = [desc for desc in per_tex if desc.startswith(("1x1 ", "2x2 ", "4x4 "))]
    if small:
        print("\nstand-in sized textures drawn (<=4x4): %d kinds" % len(small))
    unknown = per_tex.get("none", 0) + sum(n for d, n in per_tex.items() if d.startswith("unknown"))
    print("draws with no or unknown unit-0 texture: %d" % unknown)
    return draws


def compare(path_a, path_b):
    fa, ta = walk(parse(path_a))
    fb, tb = walk(parse(path_b))
    def used(frames):
        c = collections.Counter()
        for f in frames:
            for d in f["draws"]:
                for u, desc in d["texs"]:
                    if u == 0:
                        c[desc] += 1
        return c
    ua, ub = used(fa), used(fb)
    only_a = [(ua[k], k) for k in ua if k not in ub]
    only_b = [(ub[k], k) for k in ub if k not in ua]
    both = [k for k in ua if k in ub]
    print("unit-0 textures: A=%d B=%d shared=%d" % (len(ua), len(ub), len(both)))
    print("draws: A=%d B=%d" % (sum(ua.values()), sum(ub.values())))
    print("\nonly in A (original), by draws:")
    for n, k in sorted(only_a, reverse=True)[:30]:
        print("  %6d  %s" % (n, k))
    print("\nonly in B (implementation), by draws:")
    for n, k in sorted(only_b, reverse=True)[:30]:
        print("  %6d  %s" % (n, k))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("trace")
    ap.add_argument("--compare", metavar="OTHER")
    ap.add_argument("--frames", metavar="A:B",
                    help="restrict the report to color-clear frames A..B-1 (0-based)")
    args = ap.parse_args()
    if args.compare:
        compare(args.trace, args.compare)
        return
    frames, tex = walk(parse(args.trace))
    if args.frames:
        a, b = (int(v) for v in args.frames.split(":"))
        frames = frames[a:b]
    report(args.trace, frames, tex)


if __name__ == "__main__":
    main()
