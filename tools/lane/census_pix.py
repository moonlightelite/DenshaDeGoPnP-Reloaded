#!/usr/bin/env python3
"""census_pix.py - along-route PIXEL census for originals recorded WITHOUT a GL ring (the route audits' scrots: standstill captures at leg starts and mid-leg stops).

    census_pix.py run MANIFEST.json OUTDIR [--names oki_names.tsv] [--only a,b]
    census_pix.py table OUTDIR [--md OUT.md]

MANIFEST item: {"name", "line", "pos", "kind", "orig_png": ".../cap_007_mid_p3000.png",
                "impl": {"dir": ".../gl/c007", "frame": null, "labels": ".../labels.txt"}}      # impl = tools/lane/impl_match_batch.py --gldt capture of the same registers
The original has no draw stream, so the comparison is by PIXELS and the attribution is by the PORT: the port's recorded frame is rasterised into an id buffer
(tools/lane/draw_stream_diff.py), every pixel gets the port's object label (`oki`, `rail`, `wire-strip`, `taikou-train`, `car-body`, `signal-post`, `sky`, `ground-fill`, ...) and for
`oki` the family of the model entry (census_diff.family); the error image |orig - port| (mean over channels) outside the masks (the sky of tools/lane/route_audit.py: the cloud phase
follows the clock, the clock / chain HUD blocks, the cab HUD boxes, the port's own HUD rectangles) is split into blobs (> 12/255, >= 60 px) and summed per label / family. A blob where the port
drew no scene pixel is 'port: nothing' (geometry the port lacks, or the ground below the horizon). The top blobs are written as crops (original | port | 3 x difference).
"""
import argparse
import collections
import json
import os
import re
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, ".."))
import census_diff as CD  # noqa: E402

W, H = 1280, 720
# HUD pieces of the ORIGINAL that the route audit boxes do not cover (the up / down direction icon of the moving frames: its blob was 9682 px at Tokaido 44 p701)
EXTRA_HUD = {"dir_icon": (915, 535, 1045, 705)}


def port_ids(ci, labels_path):
    import draw_stream_diff as D
    import dsd_tris as T
    B = T.extract(ci)
    su = D.sky_end(ci)
    cache = {}
    klass = np.empty(len(B.draw), dtype=object)
    for i in range(len(B.draw)):
        di = int(B.draw[i])
        if di not in cache:
            cache[di] = D.draw_class(ci, ci.draws[di], di == 0, str(B.tkey[i]), di, su)
        klass[i] = cache[di]
    B.klass = klass
    ids, _ = D.rasterize_ids(B, ci)
    labs = None
    if labels_path and os.path.exists(labels_path):
        labs, _ = D.load_labels(labels_path, ci.frame, len(ci.draws))
    return B, ids, labs


def run_item(it, outdir, names):
    import draw_stream_diff as D
    import gldt_report as R
    import route_audit as RA
    idir = it["impl"]["dir"]
    iff = it["impl"].get("frame") or CD.newest_frame(idir)
    ci = R.load(idir, iff)
    B, ids, labs = port_ids(ci, it["impl"].get("labels") or os.path.join(idir, "labels.txt"))
    ipng = os.path.join(idir, "shot_%d.ppm" % iff)
    o = np.asarray(Image.open(it["orig_png"]).convert("RGB").resize((W, H))).astype(np.int32)
    p = np.asarray(Image.open(ipng).convert("RGB").resize((W, H))).astype(np.int32)
    err = np.abs(o - p).mean(axis=2)
    # masks: the sky (cloud phase), the clock / chain block, the cab HUD boxes, the port's own HUD rectangles
    mask = RA.sky_mask(o)
    x0, y0, x1, y1 = RA.PHASE_HUD["chain_clock"]
    mask[y0:y1, x0:x1] = True
    for (x0, y0, x1, y1) in list(RA.HUD_BOXES.values()) + [EXTRA_HUD["dir_icon"]]:
        mask[y0:y1, x0:x1] = True
    for i in np.where(np.char.startswith(B.klass.astype(str), "hud"))[0]:
        a0, a1 = int(np.floor(B.sx[i].min())), int(np.ceil(B.sx[i].max()))
        b0, b1 = int(np.floor(B.sy[i].min())), int(np.ceil(B.sy[i].max()))
        if (a1 - a0) * (b1 - b0) > 0.5 * W * H:
            continue
        mask[max(b0, 0):max(min(b1, H), 0), max(a0, 0):max(min(a1, W), 0)] = True
    keep = ~mask
    # port label per pixel (the label of the draw that owns the pixel in the port's id buffer), oki family from the label's archive id
    lab_img = np.full((H, W), "port: nothing", dtype=object)
    fam_img = np.full((H, W), "", dtype=object)
    if labs is not None:
        piece_lab = np.array([labs[int(d)] if int(d) < len(labs) else "" for d in B.draw], dtype=object)
        sb = ids >= 0
        full = piece_lab[ids[sb]]
        lab_img[sb] = [str(l).split(" ")[0] if l else "(hud)" for l in full]
        fam_img[sb] = [CD.fam_of(str(l), names) if str(l).startswith("oki") else "" for l in full]
    else:
        sb = ids >= 0
        lab_img[sb] = "scene"
    bad = (err > 12) & keep
    row = {"name": it["name"], "line": it.get("line", ""), "pos": it.get("pos", ""), "kind": it.get("kind", ""), "order": it.get("order", 0),
           "mae_masked": float(err[keep].mean()), "mae_full": float(err.mean()), "keep_px": int(keep.sum()), "px_gt12": int(bad.sum()), "impl_frame": iff}
    # PLACEMENT GATE: a row only counts when the port stands where the original stood. (1) the port drew a scene (a loading frame has no plane / masked triangles);
    # (2) most textured 96 px patches of the scene have their best integer shift (|dx|, |dy| <= 4) at (0, 0) (tools/lane/route_audit.py shift_grid: a position error of a few cm or a
    # 1.25 m sleeper alias moves the near rail and ballast and would put "rail" on top of every ranking); (3) when both consoles know it, the stop distance of the port's teleport line
    # (`leg sync ... distStop`) equals the original's register within 1.5 m.
    row["scene_tris"] = int(np.isin(B.klass, ("plane", "masked")).sum())
    row["ground_fill_px"] = int((lab_img == "ground-fill").sum())
    grid = RA.shift_grid(o, p, keep)
    g0 = sum(1 for (_, _, _, best) in grid if best is not None and best[1] == 0 and best[2] == 0)
    row["grid_patches"] = len(grid)
    row["grid_zero"] = g0
    row["grid_ratio"] = (g0 / len(grid)) if grid else None
    row["orig_distStop"] = it.get("orig_distStop")
    row["port_distStop"] = None
    con = it.get("port_console")
    if con and os.path.exists(con):
        for line in open(con, errors="replace"):
            m = re.search(r"leg sync:.*?distStop ([0-9.]+)", line)
            if m:
                row["port_distStop"] = float(m.group(1))
    dsd = (abs(row["port_distStop"] - row["orig_distStop"]) if (row["port_distStop"] is not None and row["orig_distStop"] is not None) else None)
    row["distStop_diff"] = dsd
    reasons = []
    if row["scene_tris"] == 0:
        reasons.append("no scene (loading frame)")
    if row["grid_ratio"] is not None and len(grid) >= 4 and row["grid_ratio"] < 0.5:
        reasons.append("patch shifts: only %.0f%% at (0,0)" % (100 * row["grid_ratio"]))
    if dsd is not None and dsd > 1.5:
        reasons.append("distStop differs by %.1f m" % dsd)
    row["placed"] = not reasons
    row["not_placed_reason"] = "; ".join(reasons)
    # error pixels per port label / family
    bl = collections.Counter(lab_img[bad].tolist())
    row["by_label"] = dict(bl)
    bf = collections.Counter(fam_img[bad & (fam_img != "")].tolist())
    row["by_family"] = dict(bf.most_common(12))
    esum = collections.defaultdict(float)
    for k in bl:
        esum[k] = float(err[bad & (lab_img == k)].sum())
    row["err_sum_by_label"] = dict(esum)
    blobs = []
    crops = os.path.join(outdir, "crops")
    os.makedirs(crops, exist_ok=True)
    for k, (px, x0, y0, x1, y1) in enumerate(D.clusters(bad, min_px=60)[:6]):
        reg = bad[y0:y1, x0:x1]
        lb = collections.Counter(lab_img[y0:y1, x0:x1][reg].tolist()).most_common(2)
        fm = collections.Counter(fam_img[y0:y1, x0:x1][reg & (fam_img[y0:y1, x0:x1] != "")].tolist()).most_common(2)
        blobs.append({"px": int(px), "bbox": [x0, y0, x1, y1], "mean": float(err[y0:y1, x0:x1][reg].mean()), "label": lb, "family": fm})
        if k < 3:
            pad = 12
            a0, b0, a1, b1 = max(x0 - pad, 0), max(y0 - pad, 0), min(x1 + pad, W), min(y1 + pad, H)
            sc = max(1, min(3, 420 // max(a1 - a0, 1)))
            tiles = [Image.fromarray(o[b0:b1, a0:a1].astype("uint8")), Image.fromarray(p[b0:b1, a0:a1].astype("uint8")),
                     Image.fromarray(np.clip(np.abs(o - p)[b0:b1, a0:a1] * 3, 0, 255).astype("uint8"))]
            tiles = [t.resize((t.width * sc, t.height * sc), Image.NEAREST) for t in tiles]
            sheet = Image.new("RGB", (sum(t.width for t in tiles), tiles[0].height))
            xo = 0
            for t in tiles:
                sheet.paste(t, (xo, 0))
                xo += t.width
            sheet.save(os.path.join(crops, "%s_b%d.png" % (it["name"], k)))
    row["blobs"] = blobs
    with open(os.path.join(outdir, it["name"] + ".json"), "w") as f:
        json.dump(row, f)
    return row


def cmd_run(a):
    items = json.load(open(a.manifest))
    os.makedirs(a.outdir, exist_ok=True)
    names = CD.load_names(a.names)
    only = set(a.only.split(",")) if a.only else None
    for it in items:
        if only and it["name"] not in only:
            continue
        try:
            r = run_item(it, a.outdir, names)
            print("%-26s masked MAE %.2f, %d px > 12, top: %s" % (it["name"], r["mae_masked"], r["px_gt12"], "; ".join("%d px %s %s" % (b["px"], b["label"][0][0], (b["family"] or [("", 0)])[0][0]) for b in r["blobs"][:2])), flush=True)
        except Exception as ex:
            import traceback
            traceback.print_exc()
            print("%-26s FAILED %r" % (it["name"], ex), flush=True)


def cmd_table(a):
    rows = [json.load(open(os.path.join(a.outdir, f))) for f in sorted(os.listdir(a.outdir)) if f.endswith(".json")]
    rows.sort(key=lambda r: (r["line"], r.get("order", 0), r["name"]))
    L = []
    P = L.append
    P("# Along-route pixel census (originals without a GL ring)\n")
    P("masked MAE = mean |orig - port| over the pixels outside the sky / clock / cab HUD / port HUD masks; `px > 12` = masked pixels whose channel-mean error exceeds 12/255; "
      "the label / family columns attribute those pixels to the PORT object that owns the pixel (`port: nothing` = the port drew no scene pixel there).\n")
    P("## 1. positions\n")
    P("Rows that fail the placement gate (no scene / patch shifts / stop distance) are listed but NOT counted in sections 2 and 3.\n")
    P("| position | line | kind | placed | grid (0,0) | distStop o / p | ground-fill px | masked MAE | px > 12 | share of unmasked | top label (px) | top oki family (px) | biggest blob (px, bbox, label, family) |")
    P("|---|---|---|---|---:|---|---:|---:|---:|---:|---|---|---|")
    for r in rows:
        bl = sorted(r["by_label"].items(), key=lambda kv: -kv[1])[:2]
        bf = sorted(r["by_family"].items(), key=lambda kv: -kv[1])[:1]
        b = r["blobs"][0] if r["blobs"] else None
        ds = "%s / %s" % ("%.1f" % r["orig_distStop"] if r.get("orig_distStop") is not None else "-", "%.1f" % r["port_distStop"] if r.get("port_distStop") is not None else "-")
        gr = "%d / %d" % (r.get("grid_zero", 0), r.get("grid_patches", 0))
        P("| %s | %s | %s | %s | %s | %s | %d | %.2f | %d | %.2f%% | %s | %s | %s |" % (
            r["name"], r["line"], r["kind"], "yes" if r.get("placed", True) else "NO: " + r.get("not_placed_reason", ""), gr, ds, r.get("ground_fill_px", 0),
            r["mae_masked"], r["px_gt12"], 100.0 * r["px_gt12"] / max(r["keep_px"], 1), ", ".join("%s %d" % kv for kv in bl), ", ".join("%s %d" % kv for kv in bf),
            ("%d, %s, %s, %s" % (b["px"], ",".join(map(str, b["bbox"])), b["label"][0][0], (b["family"] or [("", 0)])[0][0])) if b else ""))
    P("")
    rows = [r for r in rows if r.get("placed", True)]
    P("## 2. error pixels by port label, all positions (descending)\n")
    tot = collections.Counter()
    tes = collections.defaultdict(float)
    for r in rows:
        for k, v in r["by_label"].items():
            tot[k] += v
        for k, v in r["err_sum_by_label"].items():
            tes[k] += v
    P("| port label | px > 12 | summed error (px x levels) | positions with > 200 px |")
    P("|---|---:|---:|---:|")
    for k, v in tot.most_common():
        P("| %s | %d | %.0f | %d |" % (k, v, tes[k], sum(1 for r in rows if r["by_label"].get(k, 0) > 200)))
    P("")
    P("## 3. error pixels by oki model family, all positions (descending)\n")
    ft = collections.Counter()
    fpos = collections.defaultdict(list)
    for r in rows:
        for k, v in r["by_family"].items():
            ft[k] += v
            fpos[k].append("%s:%d" % (r["name"], v))
    P("| family | px > 12 | positions (top 4) |")
    P("|---|---:|---|")
    for k, v in ft.most_common(25):
        P("| %s | %d | %s |" % (k, v, ", ".join(sorted(fpos[k], key=lambda s: -int(s.split(":")[1]))[:4])))
    P("")
    txt = "\n".join(L)
    if a.md:
        open(a.md, "w").write(txt + "\n")
    print(txt)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run")
    r.add_argument("manifest")
    r.add_argument("outdir")
    r.add_argument("--names", default=None)
    r.add_argument("--only", default=None)
    r.set_defaults(fn=cmd_run)
    t = sub.add_parser("table")
    t.add_argument("outdir")
    t.add_argument("--md", default=None)
    t.set_defaults(fn=cmd_table)
    a = ap.parse_args()
    a.fn(a)


if __name__ == "__main__":
    main()
