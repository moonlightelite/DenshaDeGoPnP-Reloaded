#!/usr/bin/env python3
"""census_diff.py - along-route draw-stream census: draw_stream_diff.py over MANY frame pairs, one JSON row each, and the census tables.

    census_diff.py run MANIFEST.json OUTDIR [--names oki_names.tsv] [--only name,name]
    census_diff.py table OUTDIR [--md OUT.md] [--sort pos|name]

MANIFEST.json is a list of items
    {"name": "y01_p450", "line": "Yamanote 01", "pos": "p450 (leg 1)", "kind": "freeze|legstart|start|stop", "speed": 43.5,
     "orig": {"dir": ".../fz0", "frame": 4553},                       # a tools/gldraw_trace.c capture of the ORIGINAL (frame = the gate's swapno)
     "impl": {"dir": ".../gl/c001", "frame": null, "labels": ".../labels.txt"}}   # the implementation's capture (frame null = the newest recorded one)
Each item runs `draw_stream_diff.run` (the report goes to OUTDIR/<name>.md) and writes OUTDIR/<name>.json with the census row: per DRAW CLASS
(plane / masked / masked-dead / sky / sky2d / prop / flat3d / hud-tex / hud-flat, `+add` = additive keys) the triangles of both sides, matched / exact / near / off,
original-only and implementation-only triangles and the VISIBLE pixels they own; per implementation LABEL (DGF_DRAWLABEL: oki / rail / wire-strip / taikou-train /
car-body / sky / ...) the implementation triangles, matched, implementation-only and visible pixels; per oki model FAMILY (name stem via --names) the same; the
original-only triangles by (class, texture key); the biggest unmatched blobs; the pixel error by owner class when both shots exist.
`table` renders every OUTDIR/*.json into the census markdown tables (the order of the manifest).
"""
import argparse
import collections
import contextlib
import io
import json
import os
import re
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, ".."))


def newest_frame(d):
    best = None
    for f in os.listdir(d):
        m = re.match(r"fr_(\d+)\.jsonl$", f)
        if m and os.path.exists(os.path.join(d, "geo_%s.bin" % m.group(1))):
            n = int(m.group(1))
            best = n if best is None or n > best else best
    return best


def load_names(path):
    names = {}
    if path and os.path.exists(path):
        for line in open(path):
            p = line.rstrip("\n").split("\t")
            if len(p) >= 2 and p[0].lstrip("-").isdigit():
                names[int(p[0])] = p[1]
    return names


def family(name):
    """Family of an oki model entry: the archive name without its extension, digit runs turned into '#', trailing '_#' groups dropped
    ('R14_st07hm80_0.ams' -> 'r#_st#hm#', 'bl_hu_st07_01_0.ams' -> 'bl_hu_st#', 'homnoy01a_0.ams' -> 'homnoy#a', 'r14_bo_00_0081_0.ams' -> 'r#_bo')."""
    b = os.path.splitext(os.path.basename(name))[0].lower()
    b = re.sub(r"\d+", "#", b)
    b = re.sub(r"(_#)+$", "", b)
    return b or name


def ensure_plain(d, n):
    """The frame-gated originals are copied gzip -1'd ($OUT/gl/<tag>/fr_N.jsonl.gz ...): gunzip (keep) the three files of frame n."""
    import subprocess
    for stem in ("fr_%d.jsonl", "geo_%d.bin", "shot_%d.ppm"):
        f = os.path.join(d, stem % n)
        if not os.path.exists(f) and os.path.exists(f + ".gz"):
            subprocess.run(["gunzip", "-kf", f + ".gz"], check=False)


def fam_of(label, names):
    """Family of an oki label `oki mi=<pdb index> pl=<plane> id=<archive entry id>`: the name stem of the archive entry (names TSV from tools/lane/oki_names.cpp), else mi<index>."""
    m = re.search(r" id=([0-9a-f]+)", label)
    if m and int(m.group(1), 16) in names:
        return family(names[int(m.group(1), 16)])
    m = re.match(r"oki mi=(-?\d+)", label)
    return "mi%s" % m.group(1) if m else "?"


def run_item(it, outdir, names):
    import draw_stream_diff as D
    import dsd_tris as T  # noqa: F401
    od, of = it["orig"]["dir"], it["orig"]["frame"]
    ensure_plain(od, of)
    idir = it["impl"]["dir"]
    iff = it["impl"].get("frame") or newest_frame(idir)
    labels = it["impl"].get("labels") or os.path.join(idir, "labels.txt")
    opng = os.path.join(od, "shot_%d.ppm" % of)
    ipng = os.path.join(idir, "shot_%d.ppm" % iff)
    ns = argparse.Namespace(orig=od, of=of, impl=idir, iff=iff, orig_png=opng if os.path.exists(opng) else None, impl_png=ipng if os.path.exists(ipng) else None,
                            out=None, md=os.path.join(outdir, it["name"] + ".md"), tol_px=2.0, tol_uv=2.0, blobs=12, labels=labels if os.path.exists(labels) else None,
                            textures=0, ring_pose=False)
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        ret = D.run(ns)
    row = {"name": it["name"], "line": it.get("line", ""), "pos": it.get("pos", ""), "kind": it.get("kind", ""), "speed": it.get("speed"),
           "orig_frame": of, "impl_frame": iff, "draws_o": len(ret["co"].draws), "draws_i": len(ret["ci"].draws),
           "classes": ret["classes"], "total": ret["total"], "pose": ret["pose"]}
    A, B = ret["A"], ret["B"]
    pa, pb, da, db, ma, mb, dpos, duv = ret["match"]
    # validity flags: the port drew a scene (a loading frame has no plane / masked triangles); the harness camera offset (a 3 mm placement offset makes "exact <= 0.02 px" read 0 of
    # thousands, so the exact counts are also given after the fitted pose); the ground-fill cover (the port's stand-in below the horizon, which hides missing geometry)
    row["scene_tris"] = int(sum(v["tb"] for k, v in ret["classes"].items() if k in ("plane", "masked")))
    if ret["pose"]:
        pz = ret["pose"]
        row["pose_mm"] = float(np.linalg.norm(pz["t"]) * 1000.0)
        row["pose_deg"] = float(np.linalg.norm(pz["r"]))
    aft = ret.get("aft")
    if aft is not None:
        pm_ = np.isin(pa, np.where(np.isin(A.klass, ("plane", "masked")))[0]) & np.isfinite(aft)
        row["pc_matched"] = int(pm_.sum())
        row["pc_exact"] = int((aft[pm_] <= 0.02).sum())
    cntA, cntB = ret["cntA"], ret["cntB"]
    # implementation labels per aggregated triangle
    labs_ok = False
    if ns.labels:
        labs, blk = D.load_labels(ns.labels, iff, len(ret["ci"].draws))
        if labs is not None:
            labs_ok = True
            lab_b = np.array([labs[int(d)] if int(d) < len(labs) else "" for d in B.draw], dtype=object)
            coarse = np.array([l.split(" ")[0] if l else "(hud)" for l in lab_b], dtype=object)
            lt = {}
            for lab in sorted(set(coarse.tolist())):
                m = coarse == lab
                mm = m & mb
                io_ = m & ~mb
                pm = np.isin(pb, np.where(m)[0])
                lt[lab] = dict(tb=int(m.sum()), m=int(mm.sum()), io=int(io_.sum()), vm=int(cntB[mm].sum()), vi=int(cntB[io_].sum()),
                               ex=int(((dpos <= 0.02) & pm).sum()), off=int(((dpos > 0.25) & pm).sum()))
            row["labels"] = lt
            row["ground_fill_vis"] = int(lt.get("ground-fill", {}).get("vm", 0) + lt.get("ground-fill", {}).get("vi", 0))
            fam = collections.OrderedDict()
            for i, lab in enumerate(lab_b):
                mm_ = re.match(r"oki mi=(-?\d+)", str(lab))
                if not mm_:
                    continue
                mid = int(mm_.group(1))
                f = fam_of(str(lab), names)
                e = fam.setdefault(f, dict(tb=0, m=0, io=0, vm=0, vi=0, ex=0, off=0, models=set()))
                e["models"].add(mid)
                e["tb"] += 1
                if mb[i]:
                    e["m"] += 1
                    e["vm"] += int(cntB[i])
                else:
                    e["io"] += 1
                    e["vi"] += int(cntB[i])
            # exact / off per family from the matched pairs
            lab_of_b = {int(y): str(lab_b[int(y)]) for y in pb}
            for x, y, d in zip(pa, pb, dpos):
                mm_ = re.match(r"oki mi=(-?\d+)", lab_of_b[int(y)])
                if not mm_:
                    continue
                mid = int(mm_.group(1))
                f = fam_of(lab_of_b[int(y)], names)
                if d <= 0.02:
                    fam[f]["ex"] += 1
                elif d > 0.25:
                    fam[f]["off"] += 1
            for f in fam.values():
                f["models"] = sorted(f["models"])
            row["oki_families"] = fam
            # the biggest implementation-only oki models by visible pixels
            per = collections.Counter()
            for i, lab in enumerate(lab_b):
                if str(lab).startswith("oki ") and not mb[i]:
                    per[str(lab)] += int(cntB[i])
            row["oki_impl_only_top"] = per.most_common(8)
    row["labels_ok"] = labs_ok
    # the original-only triangles by (class, texture key)
    oo = collections.defaultdict(lambda: [0, 0])
    for i in np.where(~ma)[0]:
        k = "%s | %s" % (A.klass[i], A.tkey[i])
        oo[k][0] += 1
        oo[k][1] += int(cntA[i])
    row["orig_only_by_tkey"] = sorted(([k, v[0], v[1]] for k, v in oo.items()), key=lambda r: -r[2])[:10]
    io2 = collections.defaultdict(lambda: [0, 0])
    for i in np.where(~mb)[0]:
        k = "%s | %s" % (B.klass[i], B.tkey[i])
        io2[k][0] += 1
        io2[k][1] += int(cntB[i])
    row["impl_only_by_tkey"] = sorted(([k, v[0], v[1]] for k, v in io2.items()), key=lambda r: -r[2])[:10]
    # screenshot error by the original's owner class
    if ns.orig_png and ns.impl_png:
        from PIL import Image
        W, H = 1280, 720
        ia = np.asarray(Image.open(ns.orig_png).convert("RGB").resize((W, H))).astype(np.int32)
        ib = np.asarray(Image.open(ns.impl_png).convert("RGB").resize((W, H))).astype(np.int32)
        err = np.abs(ia - ib).mean(axis=2)
        idsA, PA = ret["idsA"], ret["PA"]
        own = np.full((H, W), "(hud/clear)", dtype=object)
        sel = idsA >= 0
        own[sel] = PA.klass[idsA[sel]]
        e = {"mae_full": float(err.mean()), "px_gt8": int((np.abs(ia - ib).max(axis=2) > 8).sum()), "sum": float(err.sum()), "by_class": {}}
        for k in sorted(set(own.ravel().tolist())):
            m = own == k
            e["by_class"][k] = dict(px=int(m.sum()), mae=float(err[m].mean()), share=float(err[m].sum() / err.sum()) if err.sum() else 0.0)
        # the biggest blobs of pixels that differ by more than 12/255 (mean over the channels) inside the original's scene pixels: where the picture really differs, with the
        # original's owner class / texture key and the port's label there (the unmatched-triangle tables count geometry, this counts pixels)
        idsB = ret["idsB"]
        own_tk = np.full((H, W), "", dtype=object)
        own_tk[sel] = PA.tkey[idsA[sel]]
        lab_img = np.full((H, W), "", dtype=object)
        if labs_ok:
            lab_piece = np.array([coarse[i] for i in B.inv], dtype=object)
            sb = idsB >= 0
            lab_img[sb] = lab_piece[idsB[sb]]
        # HUD coverage of either capture (the bounding boxes of the hud triangles; a screen-sized fade quad is no coverage): the HUD owns those pixels, not the scene
        hud = np.zeros((H, W), dtype=bool)
        for P_ in (PA, ret["PB"]):
            hm = np.where(np.char.startswith(P_.klass.astype(str), "hud"))[0]
            for i in hm:
                x0, x1 = int(np.floor(P_.sx[i].min())), int(np.ceil(P_.sx[i].max()))
                y0, y1 = int(np.floor(P_.sy[i].min())), int(np.ceil(P_.sy[i].max()))
                if (x1 - x0) * (y1 - y0) > 0.5 * W * H:
                    continue
                hud[max(y0, 0):max(min(y1, H), 0), max(x0, 0):max(min(x1, W), 0)] = True
        e["hud_px"] = int(hud.sum())
        mask = (err > 12) & sel & ~hud
        blobs = []
        for px, x0, y0, x1, y1 in D.clusters(mask, min_px=60)[:8]:
            reg = mask[y0:y1, x0:x1]
            cls = collections.Counter(own[y0:y1, x0:x1][reg].tolist()).most_common(2)
            tks = collections.Counter(own_tk[y0:y1, x0:x1][reg].tolist()).most_common(2)
            lbs = collections.Counter(lab_img[y0:y1, x0:x1][reg].tolist()).most_common(2)
            blobs.append({"px": int(px), "bbox": [x0, y0, x1, y1], "mean": float(err[y0:y1, x0:x1][reg].mean()), "orig_class": cls, "orig_tkey": tks, "port_label": lbs})
        e["blobs"] = blobs
        e["px_gt12_scene"] = int(mask.sum())
        row["err"] = e
    row["state_diffs"] = ret["state_diffs"]
    with open(os.path.join(outdir, it["name"] + ".json"), "w") as f:
        json.dump(row, f)
    return row


def cmd_run(a):
    items = json.load(open(a.manifest))
    os.makedirs(a.outdir, exist_ok=True)
    names = load_names(a.names)
    only = set(a.only.split(",")) if a.only else None
    for it in items:
        if only and it["name"] not in only:
            continue
        try:
            r = run_item(it, a.outdir, names)
            print("%-24s o frame %d / i frame %d: tris matched %d, orig-only vis %d px, impl-only vis %d px" % (
                it["name"], r["orig_frame"], r["impl_frame"], r["total"]["m"], r["total"]["vo"], r["total"]["vi"]), flush=True)
        except Exception as ex:
            import traceback
            traceback.print_exc()
            print("%-24s FAILED %r" % (it["name"], ex), flush=True)


CLASS_ORDER = ["plane", "masked", "masked-dead", "prop", "flat3d", "sky", "sky2d", "hud-tex", "hud-flat"]


def cmd_table(a):
    rows = []
    for f in sorted(os.listdir(a.outdir)):
        if f.endswith(".json"):
            rows.append(json.load(open(os.path.join(a.outdir, f))))
    if a.sort == "pos":
        rows.sort(key=lambda r: (r["line"], r.get("order", 0), r["name"]))
    L = []
    P = L.append
    P("# Along-route draw-stream census\n")
    P("Per position: `tris o / i` = original / port triangles of the class, `m` matched, `ex` exact (<= 0.02 px), `off` > 0.25 px, `oo` original-only, `io` port-only triangles, "
      "`vis oo / io` the visible pixels the unmatched triangles own in the software id buffer. Scene classes only; `+add` keys (flares, glows) are inside their class.\n")
    P("## 1. all scene classes together (hud and sky dome excluded), per position\n")
    P("`pose` = the camera offset the fit finds (mm / deg: a harness placement offset, not a port fault), `exact after pose` = plane + masked matched triangles within 0.02 px after it, "
      "`ground-fill px` = visible pixels of the port's ground-fill cover (nonzero = geometry the port lacks under the horizon), `scene` = the port drew plane / masked triangles.\n")
    P("| position | line | kind | km/h | scene | pose mm / deg | tris o | tris i | matched | exact | exact after pose | off > 0.25 px | orig-only | port-only | vis px orig-only | vis px port-only | ground-fill px | err MAE (full) |")
    P("|---|---|---|---:|---|---|---:|---:|---:|---:|---|---:|---:|---:|---:|---:|---:|---:|")
    for r in rows:
        tot = collections.Counter()
        for k, v in r["classes"].items():
            if k.startswith("hud") or k in ("sky2d", "sky"):   # the sky dome pairs by phase, not by triangle: its own rows in section 2
                continue
            for n in ("ta", "tb", "m", "ex", "of", "oo", "io", "vo", "vi"):
                tot[n] += v[n]
        P("| %s | %s | %s | %s | %s | %s | %d | %d | %d | %d | %s | %d | %d | %d | %d | %d | %s | %s |" % (
            r["name"], r["line"], r["kind"], "%.0f" % r["speed"] if r.get("speed") is not None else "", "yes" if r.get("scene_tris", 1) > 0 else "NO (loading frame)",
            ("%.1f / %.4f" % (r["pose_mm"], r["pose_deg"])) if r.get("pose_mm") is not None else "-", tot["ta"], tot["tb"], tot["m"], tot["ex"],
            ("%d / %d" % (r["pc_exact"], r["pc_matched"])) if r.get("pc_matched") is not None else "-", tot["of"], tot["oo"], tot["io"],
            tot["vo"], tot["vi"], r.get("ground_fill_vis", "-"), "%.2f" % r["err"]["mae_full"] if r.get("err") else ""))
    P("")
    P("## 2. per draw class\n")
    P("| position | class | tris o / i | matched | exact | off | orig-only | port-only | vis px orig-only | vis px port-only |")
    P("|---|---|---|---:|---:|---:|---:|---:|---:|---:|")
    for r in rows:
        for k in sorted(r["classes"], key=lambda c: CLASS_ORDER.index(c) if c in CLASS_ORDER else 99):
            v = r["classes"][k]
            P("| %s | %s | %d / %d | %d | %d | %d | %d | %d | %d | %d |" % (r["name"], k, v["ta"], v["tb"], v["m"], v["ex"], v["of"], v["oo"], v["io"], v["vo"], v["vi"]))
    P("")
    P("## 3. per port label (DGF_DRAWLABEL): oki / rail / wire-strip / trains / lamps ...\n")
    P("| position | label | port tris | matched | exact | off | port-only | vis px matched | vis px port-only |")
    P("|---|---|---:|---:|---:|---:|---:|---:|---:|")
    for r in rows:
        for k, v in sorted(r.get("labels", {}).items()):
            if k == "(hud)":
                continue
            P("| %s | %s | %d | %d | %d | %d | %d | %d | %d |" % (r["name"], k, v["tb"], v["m"], v["ex"], v["off"], v["io"], v["vm"], v["vi"]))
    P("")
    P("## 4. oki objects by model family (name stem of the model entry)\n")
    P("| position | family | models | port tris | matched | exact | off | port-only | vis px port-only |")
    P("|---|---|---|---:|---:|---:|---:|---:|---:|")
    for r in rows:
        for k, v in sorted(r.get("oki_families", {}).items(), key=lambda kv: -kv[1]["tb"]):
            P("| %s | %s | %s | %d | %d | %d | %d | %d | %d |" % (r["name"], k, ",".join(str(x) for x in v["models"][:6]) + ("..." if len(v["models"]) > 6 else ""), v["tb"], v["m"], v["ex"], v["off"], v["io"], v["vi"]))
    P("")
    P("## 5. original-only geometry by (class | texture key): triangles, visible px (top 6 per position)\n")
    P("| position | class / texture key | tris | vis px |")
    P("|---|---|---:|---:|")
    for r in rows:
        for k, n, px in r["orig_only_by_tkey"][:6]:
            if px:
                P("| %s | %s | %d | %d |" % (r["name"], k, n, px))
    P("")
    P("## 6. port-only geometry by (class | texture key): triangles, visible px (top 6 per position)\n")
    P("| position | class / texture key | tris | vis px |")
    P("|---|---|---:|---:|")
    for r in rows:
        for k, n, px in r["impl_only_by_tkey"][:6]:
            if px:
                P("| %s | %s | %d | %d |" % (r["name"], k, n, px))
    P("")
    P("## 7. screenshot error by the class that owns the pixel in the original (mean abs error inside, share of the summed error)\n")
    P("| position | class | px | MAE inside | share |")
    P("|---|---|---:|---:|---:|")
    for r in rows:
        if r.get("err"):
            for k, v in sorted(r["err"]["by_class"].items(), key=lambda kv: -kv[1]["share"])[:5]:
                P("| %s | %s | %d | %.2f | %.1f%% |" % (r["name"], k, v["px"], v["mae"], 100 * v["share"]))
    P("")
    P("## 8. where the pictures really differ: pixel blobs with a mean channel error > 12/255 inside the original's scene pixels (biggest first)\n")
    P("| position | blob px | bbox | mean err | original owner (class px) | original texture key | port label |")
    P("|---|---:|---|---:|---|---|---|")
    for r in rows:
        if r.get("err"):
            for b in r["err"].get("blobs", [])[:5]:
                P("| %s | %d | %s | %.1f | %s | %s | %s |" % (r["name"], b["px"], ",".join(str(v) for v in b["bbox"]), b["mean"], ", ".join("%s %d" % tuple(c) for c in b["orig_class"]),
                                                            ", ".join("%s %d" % tuple(c) for c in b["orig_tkey"]), ", ".join("%s %d" % tuple(c) for c in b["port_label"])))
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
    t.add_argument("--sort", default="name")
    t.set_defaults(fn=cmd_table)
    a = ap.parse_args()
    a.fn(a)


if __name__ == "__main__":
    main()
