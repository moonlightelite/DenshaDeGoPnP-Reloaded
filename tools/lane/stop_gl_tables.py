#!/usr/bin/env python3
"""result_gl_tables.py - per-draw tables of the GL frames orig_result_capture2.sh copied at its stops (GL=1 runs).

    python3 -I tools/lane/result_gl_tables.py SRC_RUN_DIR DEST_DIR [--seed B]

SRC_RUN_DIR is a fetched run directory containing gl/<tag>/{fr_N.jsonl,geo_N.bin,frames_tail.txt} (+ gl/shaders optional) and shots.jsonl.
For every <tag> it writes into DEST_DIR (default layout used for $HOME/agent_data/result_orig/gl/<seed>/):
  <tag>.draws.jsonl   one JSON object per draw call, in draw order (fields below)
  <tag>.draws.txt     the same as aligned text (one line per draw)
  <tag>.tex.txt       the textures bound in the frame (id, size, formats, filters, wrap, content token)
  <tag>.summary.txt   gldt_report --summary output (program kind / blend / depth / cull histogram)
  <tag>.raw.tgz       the raw tools/gldraw_trace.c frame (fr_N.jsonl + geo_N.bin), readable with tools/gldt_report.py (gldt_report.load)
  index.json          tag -> {frame index, counters at the swap (frames.log), draw count, shot label}

Fields of a draw object (all screen coordinates are pixels, top-left origin, 1280x720 viewport, after the draw's MVP / flat-2D projection):
  i call mode count first prog kind        draw index in the frame, GL call, primitive mode (4 = triangles), vertex count, program id / label
  rect [x0,y0,x1,y1]                       bounding box of the draw's triangles (clipped to the viewport); rects = per-quad boxes for batches
                                           of <= 64 quads (6 vertices each); rect_raw is the unclipped box
  uv {min,max} / uvs                       texture coordinate range of the draw (vertex attribute role "uv"); uvs = per quad
  col {first,min,max}                      vertex colour attribute (role "color", normalised 0..1; the original's sprite tint / alpha)
  uColor uAlphaRef ... uniforms            the program uniforms that matter (uColor is a per-draw tint multiplied in the shader)
  blend {en,src,dst,srca,dsta,eq,eqa}      GL blend state (names); depth / cull / scissor / stencil enables
  tex [{unit,id,w,h,fmt,min,mag,wrap_s,wrap_t,tok}]   bound textures (tok = content token of the uploaded data)
"""
import argparse
import json
import os
import shutil
import sys
import tarfile

import numpy as np

RAW_MAX_MB = float(os.environ.get("RAW_MAX_MB", "6"))   # 3D frames (the replay) carry megabytes of vertex data: archive only the small ones
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import gldt_report as G  # noqa: E402

BF = {0: "ZERO", 1: "ONE", 768: "SRC_COLOR", 769: "ONE_MINUS_SRC_COLOR", 770: "SRC_ALPHA", 771: "ONE_MINUS_SRC_ALPHA", 772: "DST_ALPHA",
      773: "ONE_MINUS_DST_ALPHA", 774: "DST_COLOR", 775: "ONE_MINUS_DST_COLOR", 776: "SRC_ALPHA_SATURATE", 32769: "CONSTANT_COLOR",
      32771: "CONSTANT_ALPHA"}
BEQ = {32774: "ADD", 32778: "SUBTRACT", 32779: "REVERSE_SUBTRACT"}
FLT = {9728: "NEAREST", 9729: "LINEAR", 9984: "NEAREST_MIPMAP_NEAREST", 9985: "LINEAR_MIPMAP_NEAREST", 9986: "NEAREST_MIPMAP_LINEAR",
       9987: "LINEAR_MIPMAP_LINEAR"}
WRAP = {33071: "CLAMP", 10497: "REPEAT", 33648: "MIRROR"}
IFMT = {6408: "RGBA", 6407: "RGB", 6406: "ALPHA", 6409: "LUM", 6410: "LUMALPHA", 36196: "ETC1"}
TYPE = {5121: "UBYTE", 32819: "4444", 32820: "5551", 33635: "565", 5123: "USHORT"}
CMP = {36196: "ETC1_RGB8", 37492: "ETC2_RGB8"}
UNIFORMS = ["uColor", "uAlphaRef", "uZOffset", "uTextureMatrix", "uTextureTrans", "uUVOffset", "uMaskAlpha", "uFadeOut", "uResolution"]


def r2(x):
    return round(float(x), 3)


def sel_rows(cap, d, role):
    """Rows of the decoded attribute that the draw actually indexes (None when not recorded)."""
    arr = cap.verts(d, role)
    if arr is None or len(arr) == 0:
        return None
    a = cap.attr(d, role)
    v0 = a["geo"]["v0"]
    idx = cap.indices(d)
    if idx is None:
        return arr
    sel = idx.astype(np.int64) - v0
    sel = sel[(sel >= 0) & (sel < len(arr))]
    return arr[sel] if len(sel) else arr


def tex_info(t):
    cmpr = bool(t.get("cmp"))
    return {"unit": t["u"], "id": t["id"], "w": t["w"], "h": t["h"],
            "fmt": ("C:" + CMP.get(t["ifmt"], hex(t["ifmt"]))) if cmpr else "%s/%s" % (IFMT.get(t["fmt"], hex(t["fmt"])), TYPE.get(t["type"], hex(t["type"]))),
            "min": FLT.get(t["min"], t["min"]), "mag": FLT.get(t["mag"], t["mag"]), "wrap_s": WRAP.get(t["ws"], t["ws"]),
            "wrap_t": WRAP.get(t["wt"], t["wt"]), "levels": t.get("lv"), "tok": t.get("tok")}


def draw_obj(cap, d):
    e = d["en"]
    b = d["blend"]
    o = {"i": d["fd"], "call": d["call"], "mode": d["mode"], "count": d["count"], "first": d.get("first", 0), "prog": d["prog"],
         "kind": G.prog_label(cap, d), "vp": d.get("vp"), "fbo": d.get("fbo", 0)}
    bb = cap.bbox(d, clip_to_view=True)
    o["rect"] = [r2(x) for x in bb] if bb else None
    braw = cap.bbox(d)
    o["rect_raw"] = [r2(x) for x in braw] if braw else None
    uv = sel_rows(cap, d, "uv")
    if uv is not None:
        o["uv"] = {"min": [r2(x) for x in uv[:, :2].min(axis=0)], "max": [r2(x) for x in uv[:, :2].max(axis=0)]}
    col = sel_rows(cap, d, "color")
    if col is not None:
        o["col"] = {"first": [r2(x) for x in col[0]], "min": [r2(x) for x in col.min(axis=0)], "max": [r2(x) for x in col.max(axis=0)]}
    # per-quad rects / uvs / first colour for small batches of independent quads (6 vertices each)
    if d["mode"] == 4 and d["count"] % 6 == 0 and 6 <= d["count"] <= 6 * 64:
        tris = cap.screen_tris(d)
        nq = d["count"] // 6
        if tris is not None and len(tris) == 2 * nq:
            o["rects"] = [[r2(v) for v in (*tris[2 * q:2 * q + 2].reshape(-1, 2).min(axis=0), *tris[2 * q:2 * q + 2].reshape(-1, 2).max(axis=0))] for q in range(nq)]
        if uv is not None and len(uv) == d["count"]:
            o["uvs"] = [[r2(v) for v in (*uv[6 * q:6 * q + 6, :2].min(axis=0), *uv[6 * q:6 * q + 6, :2].max(axis=0))] for q in range(nq)]
        if col is not None and len(col) == d["count"]:
            o["cols"] = [[r2(v) for v in col[6 * q]] for q in range(nq)]
    for n in UNIFORMS:
        v, _ = cap.uniform(d, n)
        if v:
            o[n] = [r2(x) for x in v]
    mvp = cap.mvp(d)
    if mvp is not None:
        o["mvp_diag"] = [r2(mvp[0, 0]), r2(mvp[1, 1]), r2(mvp[2, 2]), r2(mvp[0, 3]), r2(mvp[1, 3])]
    o["blend"] = {"en": e["blend"], "src": BF.get(b[0], b[0]), "dst": BF.get(b[1], b[1]), "srca": BF.get(b[2], b[2]), "dsta": BF.get(b[3], b[3]),
                  "eq": BEQ.get(b[4], b[4]), "eqa": BEQ.get(b[5], b[5])}
    o["depth"] = {"en": e["depth"], "func": d["depth"][0], "mask": d["depth"][1]}
    o["cull"] = {"en": e["cull"], "mode": d["cull"][0]}
    o["scissor"] = {"en": e["scissor"], "box": d["scissor"]} if e["scissor"] else {"en": 0}
    o["stencil"] = e["stencil"]
    o["cmask"] = d["cmask"]
    o["tex"] = [tex_info(t) for t in d["tex"]]
    return o


def fmt_rect(r):
    return "[%7.1f %7.1f %7.1f %7.1f]" % tuple(r) if r else "[   none               ]"


def line(o):
    t = " ".join("u%d:%dx%d:%s" % (x["unit"], x["w"], x["h"], x["fmt"]) for x in o["tex"])
    uv = ""
    if "uv" in o:
        uv = " uv[%.3f %.3f %.3f %.3f]" % (*o["uv"]["min"], *o["uv"]["max"])
    col = ""
    if "col" in o:
        col = " col0(%.3f %.3f %.3f %.3f)" % tuple(o["col"]["first"])
    b = o["blend"]
    bl = ("%s,%s" % (b["src"], b["dst"])) if b["en"] else "noblend"
    uc = " uColor(%s)" % ",".join("%.3f" % x for x in o["uColor"]) if "uColor" in o else ""
    return "%4d %-12s m%d n%-5d %-10s rect%s%s%s%s | %s | d%d/%d c%d | %s" % (
        o["i"], o["call"], o["mode"], o["count"], o["kind"], fmt_rect(o["rect"]), uv, col, uc, bl, o["depth"]["en"], o["depth"]["mask"], o["cull"]["en"], t)


def band_check(cap, label_rp, label_cnt):
    """Self-check of the frame label with the game's own arithmetic (procGameResult 0x1fceb4, state 2): the highlight band (entryFastBox1, a flat
    2D quad x 0..599, y 145+50r .. 159+50r in game coordinates) of row r is submitted for the local time t = cnt - 0x10*r (row 4: cnt - 0x68)
    in 0..0x3b. Observed (dense run rsE, picture per cnt): it is ON SCREEN for t = 0..0x3c, i.e. 61 pictures: it starts exactly at label t = 0 and the
    last submitted entry (t = 0x3b) is drawn in the next picture as well (an immediate-mode entry is drawn in the picture of its own update and
    of the following one). The check therefore expects t in 0..0x3c; the start edge (label 0 / 16 / 32 ...) only passes when the label is the
    draw-time cnt."""
    if label_rp != 2 or label_cnt is None:
        return None
    exp = set()
    for r in range(5):
        t = label_cnt - 0x10 * r - (0x28 if r == 4 else 0)
        if 0 <= t <= 0x3c:
            exp.add(r)
    obs = set()
    for d in cap.draws:
        if G.prog_label(cap, d) != "flat2d-mvp":
            continue
        pos = cap.verts(d, "pos")
        if pos is None or len(pos) == 0:
            continue
        y0, x1 = float(pos[:, 1].min()), float(pos[:, 0].max())
        for r in range(5):
            if abs(y0 - (145 + 50 * r)) < 0.5 and abs(x1 - 599) < 0.5:
                obs.add(r)
    return {"label_cnt": label_cnt, "expected_band_rows": sorted(exp), "observed_band_rows": sorted(obs), "ok": exp == obs}


def compare_png(a_path, b_path):
    try:
        from PIL import Image, ImageChops
    except Exception:
        return None
    try:
        a = Image.open(a_path).convert("RGB")
        b = Image.open(b_path).convert("RGB")
    except Exception as ex:
        return {"err": str(ex)}
    if a.size != b.size:
        return {"err": "size %s vs %s" % (a.size, b.size)}
    d = ImageChops.difference(a, b)
    arr = np.asarray(d)
    return {"diff_px": int((arr.max(axis=2) > 0).sum()), "max": int(arr.max()), "mae": round(float(arr.mean()), 4)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("src")
    ap.add_argument("dest")
    ap.add_argument("--seed", default="")
    a = ap.parse_args()
    gl = os.path.join(a.src, "gl")
    tags = sorted(t for t in os.listdir(gl) if os.path.isdir(os.path.join(gl, t)) and t != "shaders")
    os.makedirs(a.dest, exist_ok=True)
    shaders = os.path.join(gl, "shaders")
    labels = {}
    sp = os.path.join(a.src, "shots.jsonl")
    if os.path.exists(sp):
        for ln in open(sp):
            r = json.loads(ln)
            labels[r["tag"]] = r
    index = {}
    for tag in tags:
        td = os.path.join(gl, tag)
        if not any(f.startswith("fr_") for f in os.listdir(td)):
            continue
        if os.path.isdir(shaders) and not os.path.exists(os.path.join(td, "shaders")):
            shutil.copytree(shaders, os.path.join(td, "shaders"))
        cap = G.load(td)
        objs = [draw_obj(cap, d) for d in cap.draws]
        with open(os.path.join(a.dest, tag + ".draws.jsonl"), "w") as f:
            for o in objs:
                f.write(json.dumps(o, sort_keys=True) + "\n")
        with open(os.path.join(a.dest, tag + ".draws.txt"), "w") as f:
            r = labels.get(tag, {})
            f.write("# seed=%s tag=%s frame=%d draws=%d clears=%d label=%s post=%s\n" % (a.seed or r.get("seed"), tag, cap.frame, len(objs), len(cap.clears), r.get("label"), r.get("post")))
            for o in objs:
                f.write(line(o) + "\n")
        with open(os.path.join(a.dest, tag + ".tex.txt"), "w") as f:
            for k, t in sorted(cap.tex.items()):
                ti = tex_info(dict(t, u=0))
                f.write("tex %d %dx%d %s min=%s mag=%s wrap=%s/%s levels=%s tok=%s\n" % (k, t["w"], t["h"], ti["fmt"], ti["min"], ti["mag"], ti["wrap_s"], ti["wrap_t"], t.get("lv"), t.get("tok")))
        import contextlib
        import io
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            G.summary(cap)
        open(os.path.join(a.dest, tag + ".summary.txt"), "w").write(buf.getvalue())
        raw_mb = sum(os.path.getsize(os.path.join(td, nm)) for nm in os.listdir(td) if nm.startswith(("fr_", "geo_"))) / 1e6
        if raw_mb <= RAW_MAX_MB:
            with tarfile.open(os.path.join(a.dest, tag + ".raw.tgz"), "w:gz") as tf:
                for nm in os.listdir(td):
                    if nm.startswith(("fr_", "geo_", "frames_tail")):
                        tf.add(os.path.join(td, nm), arcname=os.path.join(tag, nm))
        else:
            print("  %s: raw frame %.1f MB > %.1f MB, not archived (the tables carry the draws)" % (tag, raw_mb, RAW_MAX_MB))
        ft = ""
        try:
            ft = open(os.path.join(td, "frames_tail.txt")).read().strip().splitlines()[-1]
        except Exception:
            pass
        lab = labels.get(tag, {}).get("label") or {}
        index[tag] = {"frame": cap.frame, "draws": len(objs), "clears": len(cap.clears), "frames_log_last": ft,
                      "label": labels.get(tag, {}).get("label"), "post": labels.get(tag, {}).get("post"),
                      "band_check": band_check(cap, lab.get("rp"), lab.get("cnt"))}
        ppm = os.path.join(td, "shot_%d.ppm" % cap.frame)
        if os.path.exists(ppm):
            try:
                from PIL import Image
                png_back = os.path.join(a.dest, tag + ".backbuffer.png")
                Image.open(ppm).save(png_back, optimize=True)
                index[tag]["scrot_vs_backbuffer"] = compare_png(os.path.join(a.src, tag + ".png"), png_back)
            except Exception as ex:
                index[tag]["scrot_vs_backbuffer"] = {"err": str(ex)}
        print(tag, cap.frame, len(objs), "draws", index[tag].get("band_check"), index[tag].get("scrot_vs_backbuffer"))
    json.dump(index, open(os.path.join(a.dest, "index.json"), "w"), indent=1, sort_keys=True)


if __name__ == "__main__":
    main()
