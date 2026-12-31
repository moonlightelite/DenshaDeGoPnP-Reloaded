"""replay_frame_extract.py CAPDIR FRAME TEXDIR OUT.bin [PERTURB_SEED] : the whole recorded frame of an ORIGINAL gldt capture as one binary script for replay_frame.c.
With PERTURB_SEED the absolute world-space float positions of the merged plane / masked draws (prog 7 / 16 / 17, DrawElements, float positions, |x| or |z| > 1000)
get the measured vertex-bit noise of the port (vertex_precision_2026-11-11.md: x 58.4% identical, 21.9% -1 ulp, 18.4% +1 ulp, 1.4% +-2 ulp; z 70.2 / 13.2 / 15.7 %).

Environment words (2026-11-12, local/research/world_pipeline_2026-11-12.md; every one changes ONE aspect of the replayed frame so its pixel effect can be measured against the unchanged replay):
  DRAWSEL=a-b    only the draws a..b (0-based), after one black clear
  WORLDONLY=1    only the merged world programs (7 / 16 / 17)
  ROT=n          rotate the vertex order of every merged triangle n times (vertex order changes ~10 k one-level pixels)
  VSPATCH=a|b|c  vertex shader text: a = vec4(aPosition.xyz, 1.0) and no `gl_Position.z += uZOffset`, b = no z offset, c = vec4(aPosition.xyz, 1.0)
  FSPATCH=e|m    fragment shader precision: e = highp instead of lowp, m = mediump (this Mesa ignores lowp: 0 pixels change)
  DEPTHPATCH=515 the world draws with GL_LEQUAL instead of GL_LESS
  BLENDOFF=1     blend off on the opaque plane draws        DRAWARRAYS=1  the merged draws expanded to DrawArrays      TEXRGB=1  ETC1 decoded to RGB8 uploads
  SPLICE=capdir:frame  merged world draws without recorded geometry (the sqa ring frames: GLDT_GEOMAX) take it from the same-ordinal merged draw of that capture
replay_frame.c environment: RPFBO=1..5 renders into an FBO (RGBA8 / RGB8 texture, RGBA8 / RGB8 renderbuffer, BGRA texture) instead of the window; RPFLIP=1 with it negates the clip-space y row of every
uMVPMatrix, swaps the winding and reads the image back unflipped (the window surface's viewport convention)."""
import json
import os
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
sys.path.insert(0, HERE)
import gldt_report as R  # noqa: E402

capdir, frame, texdir, out = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
seed = int(sys.argv[5]) if len(sys.argv) > 5 else None
rng = np.random.RandomState(seed) if seed is not None else None
c = R.load(capdir, frame)

recs = []   # (kind, dict)
sel = os.environ.get("DRAWSEL")   # "a-b": only the draws a..b (0-based in the frame), after one black clear
sel_lo, sel_hi = (int(x) for x in sel.split("-")) if sel else (None, None)
nd = 0
if sel:
    recs.append({"k": "clear", "mask": 0x4500, "color": [0, 0, 0, 0], "depth": 1.0, "cmask": [1, 1, 1, 1], "dmask": 1, "scissor_en": 0, "scissor": [0, 0, 0, 0]})
for line in open(os.path.join(capdir, "fr_%d.jsonl" % frame)):
    line = line.strip()
    if not line:
        continue
    r = json.loads(line)
    if r.get("k") == "draw":
        nd += 1
        if sel and not (sel_lo <= nd - 1 <= sel_hi):
            continue
        recs.append(r)
    elif r.get("k") == "clear" and not sel:
        recs.append(r)

shaders = []     # texts
shader_idx = {}


VSPATCH = os.environ.get("VSPATCH", "")


FSPATCH = os.environ.get("FSPATCH", "")


def patch_shader(t):
    if "e" in FSPATCH and "precision lowp float;" in t:
        t = t.replace("precision lowp float;", "precision highp float;").replace("lowp ", "highp ")
    if "m" in FSPATCH and "precision lowp float;" in t:
        t = t.replace("precision lowp float;", "precision mediump float;").replace("lowp ", "mediump ")
    if "gl_Position = uMVPMatrix * aPosition;" not in t:
        return t
    if "a" in VSPATCH or "c" in VSPATCH:
        t = t.replace("gl_Position = uMVPMatrix * aPosition;", "gl_Position = uMVPMatrix * vec4(aPosition.xyz, 1.0);")
    if "a" in VSPATCH or "b" in VSPATCH:
        t = t.replace("gl_Position.z += uZOffset;", "")
    return t


def shader(h):
    if h not in shader_idx:
        shader_idx[h] = len(shaders)
        if h in c.shaders:
            shaders.append(patch_shader(c.shaders[h]))
        else:   # the sqa capture keeps no shaders/ directory: the hash is the FNV-1a of the text, so the o32 capture's copy is the same source
            shaders.append(patch_shader(open("/code/lane_wt/dsd/orig/o32/shaders/%s.glsl" % h, errors="replace").read()))
    return shader_idx[h]


tex_payload = {}   # tok -> (kind, w, h, bytes)
tex_idx = {}


def texture(t):
    tok = t["tok"]
    if tok in tex_idx:
        return tex_idx[tok]
    p = os.path.join(texdir, tok + ".bin")
    data = open(p, "rb").read() if os.path.exists(p) else b""
    if t["cmp"] == 1 and t["ifmt"] == 36196:
        kind = 0
    elif t["ifmt"] == 6408 and t["fmt"] == 6408 and t["type"] == 32819:
        kind = 1
    elif t["ifmt"] == 6408 and t["fmt"] == 6408 and t["type"] == 5121:
        kind = 2
    elif t["ifmt"] == 6407 and t["type"] == 5121:
        kind = 3
    else:
        kind = 4
    if not data:
        kind = 5   # missing payload
    elif kind == 0 and os.environ.get("TEXRGB"):
        import dsd_tex
        img = dsd_tex.decode_etc1(data, t["w"], t["h"])
        data = np.ascontiguousarray(img[..., :3]).astype(np.uint8).tobytes()
        kind = 3
    tex_idx[tok] = len(tex_payload)
    tex_payload[tok] = (kind, t["w"], t["h"], data)
    return tex_idx[tok]


def perturb(pos):
    """the measured vertex-bit noise on the absolute float32 world coordinates (x: 58.4/21.9/18.4/1.4 %, z: 70.2/13.2/15.7 %, y untouched)"""
    p = pos.copy()
    bits = p.view(np.uint32)
    for axis, probs in ((0, (0.584, 0.219, 0.184, 0.013)), (2, (0.702, 0.132, 0.157, 0.009))):
        n = p.shape[0]
        u = rng.rand(n)
        step = np.zeros(n, dtype=np.int64)
        step[u >= probs[0]] = -1
        step[u >= probs[0] + probs[1]] = 1
        step[u >= probs[0] + probs[1] + probs[2]] = 2 * np.where(rng.rand((u >= probs[0] + probs[1] + probs[2]).sum()) < 0.5, 1, -1)
        col = bits[:, axis].astype(np.int64)
        neg = (p[:, axis] < 0)
        col = col + np.where(neg, -step, step)   # one ulp toward larger |value| for positive coordinates; mirrored for negative
        bits[:, axis] = col.astype(np.uint32)
    return p


SPL = os.environ.get("SPLICE")   # "capdir:frame": merged world draws without geometry take it from the same-ordinal merged draw of that capture
sc = None
sdraws = []
if SPL:
    sc = R.load(SPL.rsplit(":", 1)[0], int(SPL.rsplit(":", 1)[1]))
    for sd in sc.draws:
        if sd["call"] == "DrawElements" and sd["prog"] in (7, 16, 17) and any(a.get("stride") == 20 and a.get("geo") for a in sd["att"] if a.get("en")):
            sdraws.append(sd)
spl_i = 0
nskip = 0
body = bytearray()
nperturbed = 0
for r in recs:
    if r["k"] == "clear":
        body += struct.pack("<I", 1)
        col = r["color"]
        a3 = col[3] if abs(col[3]) > 1e-30 else 0.0
        body += struct.pack("<I4ff4III4i", r["mask"], col[0], col[1], col[2], a3, float(r["depth"]), *r["cmask"], r["dmask"], r["scissor_en"], *r["scissor"])
        continue
    d = r
    if os.environ.get("WORLDONLY") and d["prog"] not in (7, 16, 17):
        nskip += 1
        continue
    if d["call"] == "DrawElements" and "geoidx" not in d and not (sc is not None and d["prog"] in (7, 16, 17) and any(a.get("stride") == 20 for a in d["att"] if a.get("en"))):
        print("warning: DrawElements without geometry skipped: prog", d["prog"], "count", d["count"])
        nskip += 1
        continue
    if d["fbo"] != 0:
        print("warning: draw with fbo", d["fbo"], "skipped")
        nskip += 1
        continue
    body += struct.pack("<I", 2)
    en = d["en"]
    world = d["call"] == "DrawElements" and d["prog"] in (7, 16, 17) and d["mode"] == 4 and len(d["tex"]) > 0 and en["depth"]
    if os.environ.get("DEPTHPATCH") and en["depth"] and d["depth"][0] == 513:
        d["depth"][0] = int(os.environ["DEPTHPATCH"])
    if os.environ.get("BLENDOFF") and world and d["prog"] == 16 and d["uni"]["uColor"]["v"][3] == 1.0:
        en["blend"] = 0
    expand = bool(os.environ.get("DRAWARRAYS")) and world
    if expand:
        _idx = c.indices(d)
        d = dict(d)
        d["call"] = "DrawArrays"
        d["count"] = int(len(_idx))
        d["first"] = 0
    body += struct.pack("<10I", 0 if d["call"] == "DrawArrays" else 1, d["mode"], d["count"], d["first"], shader(d["vs"]), shader(d["fs"]), d["prog"], en["blend"], en["depth"], en["cull"])
    body += struct.pack("<2I6I", en["scissor"], en["dither"], *d["blend"])
    body += struct.pack("<2I2I4I4i4i", d["depth"][0], d["depth"][1], d["cull"][0], d["cull"][1], *d["cmask"], *d["scissor"], *d["vp"])
    texs = [t for t in d["tex"]]
    body += struct.pack("<I", len(texs))
    for t in texs:
        body += struct.pack("<7I", t["u"], texture(t), t["min"], t["mag"], t["ws"], t["wt"], t.get("sub", 0))
    unis = []
    for name, v in d["uni"].items():
        vals = v["v"]
        unis.append((name, v["t"], vals))
    body += struct.pack("<I", len(unis))
    for name, ty, vals in unis:
        nb = name.encode()[:31]
        body += nb + b"\0" * (32 - len(nb))
        fl = np.zeros(16, dtype="<f4")
        vals = list(np.array(vals, dtype=np.float32).flatten())
        fl[:len(vals)] = np.array(vals, dtype=np.float32)
        body += struct.pack("<II", ty, len(vals)) + fl.tobytes()
    cg = c
    if sc is not None and d["call"] == "DrawElements" and d["prog"] in (7, 16, 17) and any(a.get("stride") == 20 and not a.get("geo") for a in d["att"] if a.get("en")):
        sd = sdraws[spl_i]
        spl_i += 1
        assert sd["count"] == d["count"], (sd["count"], d["count"])
        d = dict(d)
        d["att"] = sd["att"]
        d["geoidx"] = sd["geoidx"]
        cg = sc
    atts = d["att"]
    idx = cg.indices(d)
    rot = int(os.environ.get("ROT", "0"))
    if rot and d["call"] == "DrawElements" and d["prog"] in (7, 16, 17) and d["mode"] == 4 and len(idx) % 3 == 0:
        t = idx.reshape(-1, 3)
        for _ in range(rot):
            t = t[:, [1, 2, 0]]
        idx = np.ascontiguousarray(t).reshape(-1)
    nvtx = (int(idx.max()) + 1) if ((d["call"] == "DrawElements" or expand) and idx is not None and len(idx)) else d["first"] + d["count"]
    body += struct.pack("<I", len(atts))
    is_world = d["call"] == "DrawElements" and d["prog"] in (7, 16, 17)
    for a in atts:
        nb = a["name"].encode()[:15]
        body += struct.pack("<I", a["loc"]) + nb + b"\0" * (16 - len(nb))
        if not a.get("en") or not a.get("geo"):
            cst = a.get("const", [0, 0, 0, 1])
            body += struct.pack("<II", 0, 0) + np.array(cst + [0] * (4 - len(cst)), dtype="<f4").tobytes() + struct.pack("<II", 0, 0)
            continue
        g = a["geo"]
        arr = cg._floats(g["off"], g["n"] * g["dim"]).reshape(g["n"], g["dim"]).astype("<f4")
        full = np.zeros((nvtx, g["dim"]), dtype="<f4")
        full[g["v0"]:g["v0"] + g["n"]] = arr
        if expand:
            full = full[idx.astype(np.int64)]
        if rng is not None and a["role"] == "pos" and is_world and g["dim"] >= 3 and (np.abs(full[:, 0]).max() > 1000 or np.abs(full[:, 2]).max() > 1000):
            full = perturb(full)
            nperturbed += 1
        body += struct.pack("<II", 1, a["size"]) + np.zeros(4, dtype="<f4").tobytes() + struct.pack("<II", full.shape[0], g["dim"]) + full.tobytes()
    if d["call"] == "DrawElements":
        body += struct.pack("<I", len(idx)) + idx.astype("<u2").tobytes() + (b"\0\0" if len(idx) % 2 else b"")
    else:
        body += struct.pack("<I", 0)

with open(out, "wb") as f:
    f.write(struct.pack("<4sI", b"RPL1", len(shaders)))
    for s in shaders:
        b = s.encode()
        f.write(struct.pack("<I", len(b)) + b + b"\0" * ((4 - len(b) % 4) % 4))
    f.write(struct.pack("<I", len(tex_payload)))
    for tok, i in sorted(tex_idx.items(), key=lambda kv: kv[1]):
        kind, w, h, data = tex_payload[tok]
        f.write(struct.pack("<5I", kind, w, h, len(data), 0) + data + b"\0" * ((4 - len(data) % 4) % 4))
    f.write(struct.pack("<I", len(recs) - nskip))
    f.write(body)
print("frame blob", out, "records", len(recs), "shaders", len(shaders), "textures", len(tex_payload), "perturbed position arrays", nperturbed, "kinds", sorted(set(v[0] for v in tex_payload.values())))
