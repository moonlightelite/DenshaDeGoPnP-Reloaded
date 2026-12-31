#!/usr/bin/env python3
"""gldt_align.py - align the draws of an ORIGINAL capture with the draws of an IMPLEMENTATION capture of the same
frame and write the aligned tables.

    gldt_align.py --orig DIR [--of N] --impl DIR [--if N] --orig-png ORIG.png --impl-png IMPL.png --out OUTDIR

How the alignment works: both captures are rasterised into id buffers (tools/gldt_idbuf.py: draw index per
pixel, honouring the recorded depth state). The region a draw OWNS (its visible pixels) is the unit of
comparison, so draws of different structure (the original's 2,000 DrawElements batches against thousands of
small DrawArrays) are compared by what they put on screen:
  * for every original draw: visible pixels, bbox, the mean absolute colour error of the two screenshots inside
    its region, and the implementation draws that own the same pixels (top 4 with their share);
  * for every implementation draw: the same, against the original;
  * verdicts: `ok` (the same texture class owns >= 60% of the region), `other-class` (something else draws
    there), `missing` (the implementation shows a different draw class or nothing) and for the
    implementation `extra` (draws owning pixels that the original gives to a different class).
Texture class = (kind, unit-0 texture size) because the implementation uploads decoded RGB where the original
uploads ETC1, so the content tokens never match but the atlas sizes do.

Outputs in OUTDIR: orig_draws.csv, impl_draws.csv, aligned.json, orig_idbuf.png, impl_idbuf.png, summary.md
"""
import argparse
import csv
import json
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gldt_idbuf as IB  # noqa: E402
import gldt_report as R  # noqa: E402
import gldt_state_diff as SD  # noqa: E402


def tex_class(cap, d, first):
    """(class, texture family). The family is coarse on purpose: the implementation uploads decoded RGB planes
    with reduced heights (4096x2584, 4096x4080, 4096x344 ...) where the original uploads ETC1 atlases of its own
    sizes, so exact sizes never match. atlas = width >= 1024, small = a tile/strip, sprite = 2D texture."""
    k = SD.classify(cap, d, first)
    t0 = next((t for t in d["tex"] if t["u"] == 0), None)
    if k in ("hud-flat", "sky") or t0 is None:
        return (k, "")
    if k == "hud-tex":
        return (k, "sprite")
    return (k, "atlas" if t0["w"] >= 1024 else "small")


def tex_size(cap, d):
    t0 = next((t for t in d["tex"] if t["u"] == 0), None)
    return "%dx%d" % (t0["w"], t0["h"]) if t0 else ""


def region_stats(ids, n, a_img, b_img):
    m = ids == n
    px = int(m.sum())
    if px == 0:
        return None
    ys, xs = np.nonzero(m)
    mae = float(np.abs(a_img[m].astype(np.int32) - b_img[m].astype(np.int32)).mean()) if a_img is not None and b_img is not None else None
    mo = a_img[m].mean(axis=0) if a_img is not None else None
    mi = b_img[m].mean(axis=0) if b_img is not None else None
    return {"px": px, "bbox": [int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1], "mae": mae,
            "mean_orig": [round(float(x), 1) for x in mo] if mo is not None else None,
            "mean_impl": [round(float(x), 1) for x in mi] if mi is not None else None}


def overlaps(ids_a, ids_b, n, top=4):
    m = ids_a == n
    other = ids_b[m]
    other = other[other >= 0]
    if len(other) == 0:
        return []
    cnt = np.bincount(other)
    order = np.argsort(-cnt)[:top]
    tot = int(m.sum())
    return [(int(o), int(cnt[o]), round(float(cnt[o]) / tot, 3)) for o in order if cnt[o] > 0]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--orig", required=True)
    ap.add_argument("--of", type=int, default=None)
    ap.add_argument("--impl", required=True)
    ap.add_argument("--if", dest="iff", type=int, default=None)
    ap.add_argument("--orig-png", required=True)
    ap.add_argument("--impl-png", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--min-px", type=int, default=1)
    a = ap.parse_args()
    from PIL import Image
    os.makedirs(a.out, exist_ok=True)
    co = R.load(a.orig, a.of)
    ci = R.load(a.impl, a.iff)
    W, H = 1280, 720
    oimg = np.asarray(Image.open(a.orig_png).convert("RGB").resize((W, H)))
    iimg = np.asarray(Image.open(a.impl_png).convert("RGB").resize((W, H)))
    ids_o, _ = IB.render(co, W, H)
    ids_i, _ = IB.render(ci, W, H)
    np.save(os.path.join(a.out, "orig_ids.npy"), ids_o.astype(np.int32))
    np.save(os.path.join(a.out, "impl_ids.npy"), ids_i.astype(np.int32))
    IB.overlay(ids_o, a.orig_png, os.path.join(a.out, "orig_idbuf.png"), top=60, draws=co.draws)
    IB.overlay(ids_i, a.impl_png, os.path.join(a.out, "impl_idbuf.png"), top=60, draws=ci.draws)
    cls_o = [tex_class(co, d, i == 0) for i, d in enumerate(co.draws)]
    cls_i = [tex_class(ci, d, i == 0) for i, d in enumerate(ci.draws)]

    rows_o, rows_i = [], []
    for n, d in enumerate(co.draws):
        st = region_stats(ids_o, n, oimg, iimg)
        row = R.draw_row(co, d)
        row.update({"class": cls_o[n][0], "texclass": cls_o[n][1], "texsize": tex_size(co, d), "visible_px": st["px"] if st else 0,
                    "vbbox": ",".join(map(str, st["bbox"])) if st else "", "mae": ("%.1f" % st["mae"]) if st and st["mae"] is not None else "",
                    "mean_orig": st["mean_orig"] if st else "", "mean_impl": st["mean_impl"] if st else ""})
        ov = overlaps(ids_o, ids_i, n) if st else []
        same = sum(px for (o, px, sh) in ov if cls_i[o] == cls_o[n])
        row["impl_overlap"] = ";".join("%d:%s/%s:%d:%.2f" % (ci.draws[o]["fd"], cls_i[o][0], cls_i[o][1], px, sh) for (o, px, sh) in ov)
        share = same / st["px"] if st else 0.0
        row["same_class_share"] = "%.2f" % share
        if not st:
            row["verdict"] = "hidden"
        elif share >= 0.6:
            row["verdict"] = "ok"
        elif ov and ov[0][1] / st["px"] > 0.5:
            row["verdict"] = "other-class"
        else:
            row["verdict"] = "missing"
        rows_o.append(row)
    for n, d in enumerate(ci.draws):
        st = region_stats(ids_i, n, oimg, iimg)
        row = R.draw_row(ci, d)
        row.update({"class": cls_i[n][0], "texclass": cls_i[n][1], "texsize": tex_size(ci, d), "visible_px": st["px"] if st else 0,
                    "vbbox": ",".join(map(str, st["bbox"])) if st else "", "mae": ("%.1f" % st["mae"]) if st and st["mae"] is not None else ""})
        ov = overlaps(ids_i, ids_o, n) if st else []
        same = sum(px for (o, px, sh) in ov if cls_o[o] == cls_i[n])
        row["orig_overlap"] = ";".join("%d:%s/%s:%d:%.2f" % (co.draws[o]["fd"], cls_o[o][0], cls_o[o][1], px, sh) for (o, px, sh) in ov)
        row["same_class_share"] = "%.2f" % (same / st["px"] if st else 0.0)
        row["verdict"] = "hidden" if not st else ("ok" if st and same / st["px"] >= 0.6 else "extra")
        rows_i.append(row)

    def write(rows, name):
        with open(os.path.join(a.out, name), "w", newline="") as f:
            w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
            w.writeheader()
            w.writerows(rows)

    write(rows_o, "orig_draws.csv")
    write(rows_i, "impl_draws.csv")
    with open(os.path.join(a.out, "aligned.json"), "w") as f:
        json.dump({"orig_frame": co.frame, "impl_frame": ci.frame, "orig": rows_o, "impl": rows_i}, f)

    # summary
    out = []
    out.append("orig frame %d (%d draws, %d visible), impl frame %d (%d draws, %d visible)\n" % (
        co.frame, len(co.draws), sum(1 for r in rows_o if r["visible_px"]), ci.frame, len(ci.draws), sum(1 for r in rows_i if r["visible_px"])))
    tot_px = W * H
    for side, rows in (("original", rows_o), ("implementation", rows_i)):
        cnt, px = {}, {}
        for r in rows:
            if not r["visible_px"]:
                continue
            k = (r["class"], r["verdict"])
            cnt[k] = cnt.get(k, 0) + 1
            px[k] = px.get(k, 0) + r["visible_px"]
        out.append("**%s** (visible draws, share of the frame):\n" % side)
        out.append("| class | verdict | draws | pixels | share of frame |")
        out.append("|---|---|---:|---:|---:|")
        for k in sorted(cnt, key=lambda k: -px[k]):
            out.append("| %s | %s | %d | %d | %.1f%% |" % (k[0], k[1], cnt[k], px[k], 100.0 * px[k] / tot_px))
        out.append("")
    # visible pixels per unit-0 texture size: the plane atlases keep their sizes on both sides (4096x2584 = D1 ...)
    out.append("**visible pixels by unit-0 texture size (share of the frame; draws)**\n")
    out.append("| texture size | original | implementation |")
    out.append("|---|---:|---:|")
    agg = {"o": {}, "i": {}}
    for side, rows in (("o", rows_o), ("i", rows_i)):
        for r in rows:
            if not r["visible_px"]:
                continue
            k = r["texsize"] or "(untextured)"
            e = agg[side].setdefault(k, [0, 0])
            e[0] += r["visible_px"]
            e[1] += 1
    for k in sorted(set(agg["o"]) | set(agg["i"]), key=lambda k: -(agg["o"].get(k, [0, 0])[0] + agg["i"].get(k, [0, 0])[0])):
        o = agg["o"].get(k, [0, 0])
        i = agg["i"].get(k, [0, 0])
        out.append("| %s | %.1f%% (%d) | %.1f%% (%d) |" % (k, 100.0 * o[0] / tot_px, o[1], 100.0 * i[0] / tot_px, i[1]))
    out.append("")
    # the largest original draws one by one: the table the area agents read
    out.append("**largest original draws (by visible pixels)**\n")
    out.append("| draw | call | class/family | tex0 | state | uColor | uAlphaRef | visible px (share) | MAE | implementation draws on the same pixels (idx:class/family:px:share) | verdict |")
    out.append("|---:|---|---|---|---|---|---|---:|---:|---|---|")
    for r in sorted((r for r in rows_o if r["visible_px"]), key=lambda r: -r["visible_px"])[:60]:
        st = "B%s(%x,%x) D%s/%s C%s" % (r["blend"], r["bsrc"], r["bdst"], r["depth"], r["dmask"], r["cull"])
        out.append("| %s | %s %s | %s/%s | %s | %s | %s | %s | %d (%.1f%%) | %s | %s | %s |" % (
            r["idx"], r["call"], r["count"], r["class"], r["texclass"], r["tex0"].split(":")[0] + ":" + r["texsize"], st, r["uColor"], r["uAlphaRef"],
            r["visible_px"], 100.0 * r["visible_px"] / tot_px, r["mae"], r["impl_overlap"], r["verdict"]))
    out.append("")
    open(os.path.join(a.out, "summary.md"), "w").write("\n".join(out) + "\n")
    print("\n".join(out))


if __name__ == "__main__":
    main()
