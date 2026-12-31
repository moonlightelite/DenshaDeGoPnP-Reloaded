#!/usr/bin/env python3
"""gldt_report.py - load a tools/gldraw_trace.c capture (fr_N.jsonl + geo_N.bin) and print per-draw tables.

Library use (tools/gldt_align.py):
    cap = load("DIR", frame=None)        # frame None = the newest fr_N.jsonl
    cap.draws  list of draw dicts        cap.tex  {id: texture dict}      cap.progs  {id: prog dict}
    cap.verts(d, role)  decoded vertices (n, dim) float32 of the draw's vertex range for an attribute role
    cap.indices(d)      the draw's vertex indices (DrawArrays: first..first+count-1)
    cap.screen_tris(d)  (T,3,2) screen-space triangles in pixels (top-left origin), near-plane clipped
    cap.bbox(d)         [x0,y0,x1,y1] of the clipped triangles (clip_to_view=True: intersected with the viewport)

CLI:   gldt_report.py DIR [--frame N] [--summary] [--draws] [--csv OUT.csv]
"""
import argparse
import collections
import glob
import json
import os
import struct
import sys

import numpy as np

PROG_KIND = {}


class Cap:
    def __init__(self, d, frame=None):
        self.dir = d
        files = glob.glob(os.path.join(d, "fr_*.jsonl"))
        if not files:
            raise SystemExit("no fr_*.jsonl in %s" % d)
        nums = sorted(int(os.path.basename(f)[3:-6]) for f in files)
        self.frame = frame if frame is not None else nums[-1]
        self.frames_available = nums
        path = os.path.join(d, "fr_%d.jsonl" % self.frame)
        self.draws, self.clears = [], []
        self.tex, self.progs = {}, {}
        with open(path) as f:
            for line in f:
                r = json.loads(line)
                k = r["k"]
                if k == "draw":
                    self.draws.append(r)
                elif k == "clear":
                    r["_before"] = len(self.draws)
                    self.clears.append(r)
                elif k == "tex":
                    self.tex[r["id"]] = r
                elif k == "prog":
                    self.progs[r["id"]] = r
        gp = os.path.join(d, "geo_%d.bin" % self.frame)
        self.geo = np.memmap(gp, dtype=np.uint8, mode="r") if os.path.exists(gp) and os.path.getsize(gp) else None
        self.shaders = {}
        for sp in glob.glob(os.path.join(d, "shaders", "*.glsl")):
            self.shaders[os.path.basename(sp)[:-5]] = open(sp, errors="replace").read()

    # ---- geometry access
    def _floats(self, off, n):
        return np.frombuffer(self.geo[off:off + 4 * n].tobytes(), dtype="<f4")

    def attr(self, d, role):
        for a in d["att"]:
            if a.get("en") and a.get("role") == role and a.get("geo"):
                return a
        return None

    def verts(self, d, role):
        a = self.attr(d, role)
        if a is None or self.geo is None:
            return None
        g = a["geo"]
        return self._floats(g["off"], g["n"] * g["dim"]).reshape(g["n"], g["dim"])

    def indices(self, d):
        if "geoidx" in d and self.geo is not None:
            gi = d["geoidx"]
            return np.frombuffer(self.geo[gi["off"]:gi["off"] + 4 * gi["n"]].tobytes(), dtype="<u4")
        if d["call"] == "DrawArrays":
            return np.arange(d["first"], d["first"] + d["count"], dtype=np.uint32)
        return None

    def uniform(self, d, *names):
        u = d.get("uni", {})
        for n in names:
            for k, v in u.items():
                if k.lower() == n.lower():
                    return v.get("v"), v
        return None, None

    def mvp(self, d):
        """The model-view-projection matrix as a 4x4 numpy array (row i, col j) or None."""
        for k, v in d.get("uni", {}).items():
            if k.lower() in ("umvpmatrix", "umvp", "mvp", "umatrix"):
                val = v.get("v")
                if val and len(val) == 16:
                    m = np.array(val, dtype=np.float64).reshape(4, 4)   # column-major: m[c][r]
                    return m.T if not v.get("tr") else m
        return None

    def clipspace(self, d):
        """Clip-space coordinates (n,4) of the vertex range of the draw (or None) plus the first vertex index."""
        pos = self.verts(d, "pos")
        if pos is None:
            return None
        m = self.mvp(d)
        n = pos.shape[0]
        p = np.zeros((n, 4), dtype=np.float64)
        p[:, 3] = 1.0
        k = min(pos.shape[1], 4)
        p[:, :k] = pos[:, :k]
        if m is not None:
            c = p @ m.T
            zo, _ = self.uniform(d, "uZOffset")
            if zo:
                c[:, 2] += zo[0]
        else:
            res, _ = self.uniform(d, "uResolution")
            if not res:
                return None
            # pixel coordinates (top-left origin) of the 2D flat program: map to clip space of a viewport of res
            c = np.zeros((n, 4))
            c[:, 0] = p[:, 0] / res[0] * 2.0 - 1.0
            c[:, 1] = 1.0 - p[:, 1] / res[1] * 2.0
            c[:, 3] = 1.0
        v0 = next((a["geo"]["v0"] for a in d["att"] if a.get("geo") and a.get("role") == "pos"), 0)
        return c, v0

    def triangles(self, d):
        """Vertex-index triples (T,3) of the draw in the draw's own vertex numbering."""
        idx = self.indices(d)
        if idx is None:
            return None
        idx = idx.astype(np.int64)
        mode = d["mode"]
        if mode == 4:
            t = idx[: len(idx) // 3 * 3].reshape(-1, 3)
        elif mode == 5 and len(idx) >= 3:
            t = np.stack([idx[:-2], idx[1:-1], idx[2:]], axis=1)
        elif mode == 6 and len(idx) >= 3:
            t = np.stack([np.full(len(idx) - 2, idx[0]), idx[1:-1], idx[2:]], axis=1)
        else:
            return None
        return t

    def screen_tris(self, d):
        """Screen-space triangles (T,3,2) in pixels (top-left origin) after near-plane clipping, or None."""
        cs = self.clipspace(d)
        tr = self.triangles(d)
        if cs is None or tr is None:
            return None
        c, v0 = cs
        tr = tr - v0
        ok = (tr >= 0).all(axis=1) & (tr < len(c)).all(axis=1)
        tr = tr[ok]
        if len(tr) == 0:
            return None
        vp = d.get("vp") or [0, 0, 1280, 720]
        H = vp[3] if vp[3] else 720
        tc = c[tr]                                   # (T,3,4)
        inside = (tc[:, :, 2] + tc[:, :, 3]) > 1e-9  # z + w > 0
        full = inside.all(axis=1)
        polys = []

        def to_screen(P):
            w = P[..., 3:4]
            ndc = P[..., :2] / w
            x = vp[0] + (ndc[..., 0] * 0.5 + 0.5) * vp[2]
            y = H - (vp[1] + (ndc[..., 1] * 0.5 + 0.5) * vp[3])
            return np.stack([x, y], axis=-1)

        out = []
        if full.any():
            out.append(to_screen(tc[full]))
        part = np.where(~full & inside.any(axis=1))[0]
        for i in part:
            poly = [tc[i, 0], tc[i, 1], tc[i, 2]]
            res = []
            for a_, b_ in zip(poly, poly[1:] + poly[:1]):
                da = a_[2] + a_[3]
                db = b_[2] + b_[3]
                if da > 1e-9:
                    res.append(a_)
                if (da > 1e-9) != (db > 1e-9):
                    t_ = da / (da - db)
                    res.append(a_ + (b_ - a_) * t_)
            for k in range(1, len(res) - 1):
                polys.append(np.stack([res[0], res[k], res[k + 1]]))
        if polys:
            out.append(to_screen(np.stack(polys)))
        if not out:
            return None
        return np.concatenate(out, axis=0)

    def bbox(self, d, clip_to_view=False):
        t = self.screen_tris(d)
        if t is None or len(t) == 0:
            return None
        xy = t.reshape(-1, 2)
        xy = xy[np.isfinite(xy).all(axis=1)]
        if len(xy) == 0:
            return None
        bb = [float(xy[:, 0].min()), float(xy[:, 1].min()), float(xy[:, 0].max()), float(xy[:, 1].max())]
        if clip_to_view:
            vp = d.get("vp") or [0, 0, 1280, 720]
            bb = [max(bb[0], 0), max(bb[1], 0), min(bb[2], vp[2]), min(bb[3], vp[3])]
            if bb[2] <= bb[0] or bb[3] <= bb[1]:
                return None
        return bb


def load(d, frame=None):
    return Cap(d, frame)


# ---------------------------------------------------------------- classification helpers
def shader_text(cap, h):
    return cap.shaders.get(h, "")


def prog_label(cap, d):
    """A short readable program label from the uniform/attribute set of the program."""
    p = cap.progs.get(d["prog"], {})
    names = {u["name"].lower() for u in p.get("uniforms", []) if u.get("loc", -1) >= 0}
    if "umvpmatrix" in names or "umvp" in names:
        m = cap.mvp(d)
        ortho = m is not None and abs(m[3, 3] - 1.0) < 1e-6 and abs(m[3, 0]) < 1e-9 and abs(m[3, 1]) < 1e-9 and abs(m[3, 2]) < 1e-9
        textured = "utex" in names or "s_texture" in names
        if ortho:
            return "sprite2d" if textured else "flat2d-mvp"
        if "ualpharef" in names:
            return "world"
        if textured:
            return "tex3d"
        return "flat3d"
    if "uresolution" in names:
        return "flat2d"
    if "s_texture" in names:
        return "sprite"
    return "prog%d" % d["prog"]


def tex_desc(t):
    if not t:
        return "none"
    return "%dx%d%s/%x" % (t["w"], t["h"], "C" if t.get("cmp") else "", t.get("ifmt", 0))


def state_key(d):
    e = d["en"]
    return "B%d[%x,%x/%x] D%d/%d%s C%d[%x] S%d" % (e["blend"], d["blend"][0], d["blend"][1], d["blend"][4], e["depth"], d["depth"][1],
                                                    "" if d["depth"][0] == 0x201 else "f%x" % d["depth"][0], e["cull"], d["cull"][0], e["stencil"])


def draw_row(cap, d):
    """One flat dict per draw (CSV/JSON friendly) with the fields the alignment and the notes need."""
    e = d["en"]
    ts = {t["u"]: t for t in d["tex"]}

    def tdesc(u):
        t = ts.get(u)
        if not t:
            return ""
        return "%d:%dx%d:%s:min%x/mag%x:wrap%x/%x" % (t["id"], t["w"], t["h"], "cmp%x" % t["ifmt"] if t.get("cmp") else "fmt%x" % t["fmt"],
                                                       t["min"], t["mag"], t["ws"], t["wt"])

    def uv(*names):
        v, _ = cap.uniform(d, *names)
        return ",".join("%.5g" % x for x in v) if v else ""

    bb = cap.bbox(d, clip_to_view=True)
    nv = d["count"]
    ntri = (nv // 3) if d["mode"] == 4 else (max(nv - 2, 0) if d["mode"] in (5, 6) else 0)
    return {"idx": d["fd"], "call": d["call"], "mode": d["mode"], "count": d["count"], "tris": ntri,
            "prog": d["prog"], "kind": prog_label(cap, d), "vs": d.get("vs", ""), "fs": d.get("fs", ""),
            "tex0": tdesc(0), "tex1": tdesc(1), "tex2": tdesc(2), "tex3": tdesc(3),
            "blend": e["blend"], "bsrc": d["blend"][0], "bdst": d["blend"][1], "bsrca": d["blend"][2], "bdsta": d["blend"][3], "beq": d["blend"][4],
            "depth": e["depth"], "dmask": d["depth"][1], "dfunc": d["depth"][0], "cull": e["cull"], "cullmode": d["cull"][0],
            "scissor": e["scissor"], "stencil": e["stencil"], "cmask": "".join(str(x) for x in d["cmask"]),
            "uColor": uv("uColor"), "uAlphaRef": uv("uAlphaRef"), "uZOffset": uv("uZOffset"), "uTexMat": uv("uTextureMatrix"),
            "uTexTrans": uv("uTextureTrans"), "uUVOffset": uv("uUVOffset"), "uMaskAlpha": uv("uMaskAlpha"), "uFadeOut": uv("uFadeOut"),
            "vp": ",".join(str(x) for x in d.get("vp", [])), "fbo": d.get("fbo", 0),
            "bbox": ",".join("%d" % round(x) for x in bb) if bb else "", "vmin": d.get("vmin", ""), "vmax": d.get("vmax", ""), "ihash": d.get("ihash", d.get("itok", ""))}


def write_csv(cap, path):
    import csv
    rows = [draw_row(cap, d) for d in cap.draws]
    if not rows:
        return
    with open(path, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
        w.writeheader()
        w.writerows(rows)


def summary(cap):
    print("frame %d: %d draws, %d clears" % (cap.frame, len(cap.draws), len(cap.clears)))
    c = collections.Counter()
    for d in cap.draws:
        c[(d["call"], prog_label(cap, d), state_key(d))] += 1
    for k, n in c.most_common():
        print("  %6d  %-12s %-8s %s" % (n, k[0], k[1], k[2]))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dir")
    ap.add_argument("--frame", type=int, default=None)
    ap.add_argument("--summary", action="store_true")
    ap.add_argument("--draws", action="store_true")
    ap.add_argument("--runs", action="store_true", help="run-length view: consecutive draws with the same program/state/textures")
    ap.add_argument("--tables", action="store_true", help="print the program and texture tables")
    ap.add_argument("--uv", action="store_true", help="per unit-0 texture: wrap mode, draws, UV range and the share of draws with UVs outside [0,1]")
    ap.add_argument("--limit", type=int, default=400)
    ap.add_argument("--csv", default=None, help="write one row per draw to this CSV file")
    a = ap.parse_args()
    cap = load(a.dir, a.frame)
    summary(cap)
    if a.uv:
        import collections as _c
        per = _c.OrderedDict()
        for d in cap.draws:
            t0 = next((t for t in d["tex"] if t["u"] == 0), None)
            uvv = cap.verts(d, "uv")
            if t0 is None or uvv is None or len(uvv) == 0:
                continue
            idx = cap.indices(d)
            if idx is not None and "geoidx" in d:
                v0 = next((x["geo"]["v0"] for x in d["att"] if x.get("geo") and x.get("role") == "uv"), 0)
                sel = idx.astype(np.int64) - v0
                sel = sel[(sel >= 0) & (sel < len(uvv))]
                uvv = uvv[sel] if len(sel) else uvv
            e = per.setdefault(t0["id"], {"t": t0, "n": 0, "out": 0, "mn": [1e30, 1e30], "mx": [-1e30, -1e30]})
            e["n"] += 1
            lo, hi = uvv[:, :2].min(axis=0), uvv[:, :2].max(axis=0)
            e["mn"] = [min(e["mn"][0], float(lo[0])), min(e["mn"][1], float(lo[1]))]
            e["mx"] = [max(e["mx"][0], float(hi[0])), max(e["mx"][1], float(hi[1]))]
            if lo.min() < -1e-4 or hi.max() > 1.0001:
                e["out"] += 1
        for tid, e in per.items():
            t = e["t"]
            print("tex %d %dx%d wrap=%x/%x min=%x: %d draws, %d with UV outside [0,1]; uv range u[%.3f,%.3f] v[%.3f,%.3f]" % (
                tid, t["w"], t["h"], t["ws"], t["wt"], t["min"], e["n"], e["out"], e["mn"][0], e["mx"][0], e["mn"][1], e["mx"][1]))
    if a.csv:
        write_csv(cap, a.csv)
        print("wrote", a.csv)
    if a.tables:
        for k, v in sorted(cap.progs.items()):
            print("prog %d vs=%s fs=%s uniforms=%s attribs=%s" % (k, v["vs"], v["fs"], [u["name"] for u in v["uniforms"] if u.get("loc", -1) >= 0],
                                                                  [(x["name"], x["loc"]) for x in v["attribs"]]))
        for k, v in sorted(cap.tex.items()):
            print("tex %d %dx%d ifmt=%x fmt=%x type=%x cmp=%d lv=%d min=%x mag=%x wrap=%x/%x tok=%s" % (k, v["w"], v["h"], v["ifmt"], v["fmt"], v["type"], v["cmp"], v["lv"],
                                                                                                       v["min"], v["mag"], v["ws"], v["wt"], v["tok"]))
    if a.runs:
        runs = []
        for d in cap.draws:
            key = (prog_label(cap, d), state_key(d), tuple((t["u"], t["id"]) for t in d["tex"]))
            if runs and runs[-1][0] == key:
                runs[-1][1] += 1
                runs[-1][2] += d["count"]
            else:
                runs.append([key, 1, d["count"], d["fd"]])
        print("%d runs" % len(runs))
        for r in runs[:a.limit]:
            print("%5d  %5d x %-8s %-32s tex=%s verts=%d" % (r[3], r[1], r[0][0], r[0][1], r[0][2], r[2]))
    if a.draws:
        for d in cap.draws[:a.limit]:
            bb = cap.bbox(d, clip_to_view=True)
            ts = ",".join("u%d:%s" % (t["u"], tex_desc(t)) for t in d["tex"])
            print("%4d %-12s m%d n%-6d p%-3d %-8s %s | %s | bbox=%s" % (d["fd"], d["call"], d["mode"], d["count"], d["prog"], prog_label(cap, d), state_key(d), ts,
                                                                       [round(x) for x in bb] if bb else None))


if __name__ == "__main__":
    main()
