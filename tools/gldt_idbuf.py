#!/usr/bin/env python3
"""gldt_idbuf.py - software id buffer of a tools/gldraw_trace.c capture.

Rasterises the recorded triangles of every draw in draw order into an id buffer (draw index per pixel)
with a z buffer that follows the recorded depth state (test enable, function, mask). No textures: a
discarded (alpha-tested) texel still owns its pixel here, so foliage and fences look solid. The result
answers "which draw owns which pixel" and gives every draw its visible pixel count and visible bbox.

    gldt_idbuf.py DIR [--frame N] [--ref REF.png] [--out OVERLAY.png] [--top 40] [--w 1280 --h 720]
                  [--csv VISIBLE.csv] [--only 3,4,5] [--call DrawElements]
"""
import argparse
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gldt_report as R  # noqa: E402


def depth_pass(func, new, old):
    # GL_NEVER 0x200, LESS 0x201, EQUAL 0x202, LEQUAL 0x203, GREATER 0x204, NOTEQUAL 0x205, GEQUAL 0x206, ALWAYS 0x207
    if func == 0x201:
        return new < old
    if func == 0x203:
        return new <= old
    if func == 0x202:
        return new == old
    if func == 0x204:
        return new > old
    if func == 0x205:
        return new != old
    if func == 0x206:
        return new >= old
    if func == 0x207:
        return np.ones_like(new, dtype=bool)
    return np.zeros_like(new, dtype=bool)


def tri_z(cap, d):
    """Screen triangles (T,3,2) and their ndc z (T,3) after near clipping (z interpolated linearly in screen space)."""
    cs = cap.clipspace(d)
    tr = cap.triangles(d)
    if cs is None or tr is None:
        return None, None
    c, v0 = cs
    tr = tr - v0
    ok = (tr >= 0).all(axis=1) & (tr < len(c)).all(axis=1)
    tr = tr[ok]
    if len(tr) == 0:
        return None, None
    vp = d.get("vp") or [0, 0, 1280, 720]
    H = vp[3] if vp[3] else 720
    tc = c[tr]
    inside = (tc[:, :, 2] + tc[:, :, 3]) > 1e-9
    full = inside.all(axis=1)

    def conv(P):
        w = P[..., 3]
        ndc = P[..., :3] / w[..., None]
        x = vp[0] + (ndc[..., 0] * 0.5 + 0.5) * vp[2]
        y = H - (vp[1] + (ndc[..., 1] * 0.5 + 0.5) * vp[3])
        return np.stack([x, y], axis=-1), ndc[..., 2]

    xs, zs = [], []
    if full.any():
        a, b = conv(tc[full])
        xs.append(a)
        zs.append(b)
    polys = []
    for i in np.where(~full & inside.any(axis=1))[0]:
        poly = [tc[i, 0], tc[i, 1], tc[i, 2]]
        res = []
        for p0, p1 in zip(poly, poly[1:] + poly[:1]):
            d0, d1 = p0[2] + p0[3], p1[2] + p1[3]
            if d0 > 1e-9:
                res.append(p0)
            if (d0 > 1e-9) != (d1 > 1e-9):
                res.append(p0 + (p1 - p0) * (d0 / (d0 - d1)))
        for k in range(1, len(res) - 1):
            polys.append(np.stack([res[0], res[k], res[k + 1]]))
    if polys:
        a, b = conv(np.stack(polys))
        xs.append(a)
        zs.append(b)
    if not xs:
        return None, None
    return np.concatenate(xs), np.concatenate(zs)


def render(cap, W=1280, H=720, only=None, call=None):
    ids = np.full((H, W), -1, dtype=np.int32)
    zb = np.full((H, W), np.inf, dtype=np.float32)
    for n, d in enumerate(cap.draws):
        if only is not None and n not in only:
            continue
        if call and d["call"] != call:
            continue
        T, Z = tri_z(cap, d)
        if T is None:
            continue
        test = bool(d["en"]["depth"])
        func = d["depth"][0]
        wr = bool(d["depth"][1]) and test
        for tri, z in zip(T, Z):
            if not np.isfinite(tri).all():
                continue
            x0 = max(int(np.floor(tri[:, 0].min())), 0)
            x1 = min(int(np.ceil(tri[:, 0].max())), W)
            y0 = max(int(np.floor(tri[:, 1].min())), 0)
            y1 = min(int(np.ceil(tri[:, 1].max())), H)
            if x1 <= x0 or y1 <= y0:
                continue
            (ax, ay), (bx, by), (cx, cy) = tri
            den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
            if abs(den) < 1e-12:
                continue
            xs = np.arange(x0, x1) + 0.5
            ys = np.arange(y0, y1) + 0.5
            X, Y = np.meshgrid(xs, ys)
            l0 = ((by - cy) * (X - cx) + (cx - bx) * (Y - cy)) / den
            l1 = ((cy - ay) * (X - cx) + (ax - cx) * (Y - cy)) / den
            l2 = 1.0 - l0 - l1
            m = (l0 >= -1e-6) & (l1 >= -1e-6) & (l2 >= -1e-6)
            if not m.any():
                continue
            zz = (l0 * z[0] + l1 * z[1] + l2 * z[2]).astype(np.float32)
            sub_z = zb[y0:y1, x0:x1]
            if test:
                m &= depth_pass(func, zz, sub_z)
            if not m.any():
                continue
            ids[y0:y1, x0:x1][m] = n
            if wr:
                sub_z[m] = zz[m]
    return ids, zb


def visible_stats(ids, ndraws):
    cnt = np.bincount(ids[ids >= 0].ravel(), minlength=ndraws)
    out = {}
    for n in np.nonzero(cnt)[0]:
        ys, xs = np.nonzero(ids == n)
        out[int(n)] = {"px": int(cnt[n]), "bbox": [int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1]}
    return out


def palette(n):
    rng = np.random.RandomState(12345)
    return rng.randint(40, 255, size=(max(n, 1), 3)).astype(np.uint8)


def overlay(ids, ref_path, out_path, top=40, alpha=0.55, labels=True, draws=None):
    from PIL import Image, ImageDraw
    H, W = ids.shape
    base = Image.open(ref_path).convert("RGB").resize((W, H)) if ref_path and os.path.exists(ref_path) else Image.new("RGB", (W, H), (0, 0, 0))
    b = np.asarray(base).astype(np.float32)
    pal = palette(int(ids.max()) + 1)
    col = np.zeros((H, W, 3), dtype=np.float32)
    m = ids >= 0
    col[m] = pal[ids[m]]
    out = b.copy()
    out[m] = b[m] * (1 - alpha) + col[m] * alpha
    im = Image.fromarray(out.astype(np.uint8))
    if labels:
        dr = ImageDraw.Draw(im)
        cnt = np.bincount(ids[m].ravel())
        for n in np.argsort(-cnt)[:top]:
            if cnt[n] < 400:
                break
            ys, xs = np.nonzero(ids == n)
            cx, cy = int(np.median(xs)), int(np.median(ys))
            txt = str(draws[n]["fd"] if draws else n)
            dr.rectangle([cx - 2, cy - 2, cx + 7 * len(txt) + 2, cy + 11], fill=(0, 0, 0))
            dr.text((cx, cy), txt, fill=(255, 255, 0))
    im.save(out_path)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dir")
    ap.add_argument("--frame", type=int, default=None)
    ap.add_argument("--ref", default=None)
    ap.add_argument("--out", default=None)
    ap.add_argument("--csv", default=None)
    ap.add_argument("--top", type=int, default=40)
    ap.add_argument("--w", type=int, default=1280)
    ap.add_argument("--h", type=int, default=720)
    ap.add_argument("--call", default=None)
    a = ap.parse_args()
    cap = R.load(a.dir, a.frame)
    ids, _ = render(cap, a.w, a.h, call=a.call)
    st = visible_stats(ids, len(cap.draws))
    tot = ids.size
    covered = int((ids >= 0).sum())
    print("frame %d: %d draws, %d visible, %.1f%% of the pixels covered" % (cap.frame, len(cap.draws), len(st), 100.0 * covered / tot))
    if a.csv:
        import csv
        with open(a.csv, "w", newline="") as f:
            w = csv.writer(f)
            w.writerow(["idx", "visible_px", "vx0", "vy0", "vx1", "vy1"])
            for n in sorted(st):
                w.writerow([cap.draws[n]["fd"], st[n]["px"]] + st[n]["bbox"])
    if a.out:
        overlay(ids, a.ref, a.out, a.top, draws=cap.draws)
        print("wrote", a.out)


if __name__ == "__main__":
    main()
