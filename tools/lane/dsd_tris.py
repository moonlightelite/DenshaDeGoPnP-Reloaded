#!/usr/bin/env python3
"""dsd_tris.py - per-triangle view of a tools/gldraw_trace.c capture (library of tools/lane/draw_stream_diff.py).

A GLDT capture is a list of draw calls whose structure differs between the original (a few DrawElements per atlas plane)
and the implementation (many small DrawArrays), so draws cannot be compared one to one. This module turns every draw into
SCREEN-SPACE TRIANGLES with everything the rasteriser needs, in units that do not depend on how the draws were batched:

    sx, sy      (T,3)  window-space pixel position (top-left origin) of the three vertices after the MVP, uZOffset and the viewport
    z           (T,3)  window depth (0..1)
    u, v        (T,3)  texture coordinate in TEXELS of the unit-0 texture (the original's uTextureMatrix / uTextureTrans / uUVOffset applied)
    rgb, alpha  (T,3), (T)  effective vertex colour (aColor * uColor.rgb) and fade alpha (uColor.a, or 1 - uFadeOut)
    draw        (T)    index of the draw in the capture
    tkey        (T)    texture key: unit-0 size "WxH", plus "+WxH" for the mask plane of the alpha-tested programs

Triangles are clipped against the near plane (attributes interpolated in clip space) so the ground that runs under the camera
keeps its real shape. Triangles with a vertex behind the eye are split, the pieces keep the draw index.
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import gldt_report as R  # noqa: E402
import gldt_state_diff as SD  # noqa: E402

# GL enums
GL_ONE = 1
GL_SRC_ALPHA = 0x302
GL_ONE_MINUS_SRC_ALPHA = 0x303


def uni(d, *names):
    """First uniform value (list) among names, or None. Case-insensitive."""
    u = d.get("uni", {})
    low = {k.lower(): v for k, v in u.items()}
    for n in names:
        v = low.get(n.lower())
        if v is not None:
            return v.get("v")
    return None


def draw_alpha(d):
    """The draw-level fade alpha: uColor.a (the original) or 1 - uFadeOut (the implementation's texlit programs), else 1."""
    uc = uni(d, "uColor")
    fo = uni(d, "uFadeOut")
    a = 1.0
    if uc and len(uc) >= 4:
        a *= float(uc[3])
    if fo is not None:
        a *= 1.0 - float(fo[0])
    return a


def tex_of(d, unit):
    return next((t for t in d["tex"] if t["u"] == unit), None)


def prog_features(cap, d):
    """Names of the active uniforms and attributes of the draw's program (lower case)."""
    p = cap.progs.get(d["prog"], {})
    un = {u["name"].lower() for u in p.get("uniforms", []) if u.get("loc", -1) >= 0}
    return un


def is_two_sampler(cap, d):
    """The alpha-tested EC1A programs sample a mask plane on unit 1 (orig prog 7 / impl uMask programs with the mask bound)."""
    un = prog_features(cap, d)
    if ("ualpharef" in un) or ("umask" in un):
        return True
    # the original's ring program (prog 17) has no alpha reference but its fragment shader reads the second sampler
    return "s_texture[1]" in cap.shaders.get(d.get("fs", ""), "")


def has_sampler(cap, d):
    un = prog_features(cap, d)
    return bool(un & {"s_texture", "utex", "umask", "utexture"})


def tex_key(cap, d):
    t0 = tex_of(d, 0)
    # a program without a sampler ignores whatever is bound; a 1x1 texture is the white texel the implementation binds for flat colour
    if t0 is None or not has_sampler(cap, d) or (t0["w"] == 1 and t0["h"] == 1):
        return "-"
    k = "%dx%d" % (t0["w"], t0["h"])
    t1 = tex_of(d, 1)
    if t1 and is_two_sampler(cap, d) and t1["w"] > 1:
        k += "+%dx%d" % (t1["w"], t1["h"])
    return k


def draw_uv(cap, d, vcount):
    """(n,2) final texture coordinates of the draw's vertex range in normalised units, or None."""
    uv = cap.verts(d, "uv")
    if uv is None:
        return None
    uv = uv[:, :2].astype(np.float64)
    tm = uni(d, "uTextureMatrix")
    if tm and len(tm) == 4:
        # GLSL mat2 is column major: (a,b,c,d) -> u' = a*u + c*v, v' = b*u + d*v
        a, b, c, dd = tm
        uv = np.stack([a * uv[:, 0] + c * uv[:, 1], b * uv[:, 0] + dd * uv[:, 1]], axis=1)
    for n in ("uTextureTrans", "uUVOffset"):
        t = uni(d, n)
        if t and len(t) >= 2:
            uv = uv + np.array(t[:2], dtype=np.float64)
    return uv


def draw_color(cap, d, n):
    """(n,3) effective vertex colour rgb and (n,) alpha: the aColor attribute (array or constant, 4 components carry vertex alpha) times uColor,
    or 1 - uFadeOut where the program has the fade uniform instead."""
    rgb = np.ones((n, 3), dtype=np.float64)
    av = np.ones(n, dtype=np.float64)
    a = cap.attr(d, "color")
    if a is not None:
        cv = cap.verts(d, "color")
        if cv is not None and len(cv) == n:
            rgb = cv[:, :3].astype(np.float64)
            if cv.shape[1] >= 4:
                av = cv[:, 3].astype(np.float64)
    else:
        for at in d["att"]:
            if at.get("role") == "color" and not at.get("en") and at.get("const"):
                c = at["const"]
                rgb = np.tile(np.array(c[:3], dtype=np.float64), (n, 1))
                if len(c) >= 4:
                    av = np.full(n, float(c[3]))
    uc = uni(d, "uColor")
    if uc and len(uc) >= 4:
        rgb = rgb * np.array(uc[:3], dtype=np.float64)
        av = av * float(uc[3])
    fo = uni(d, "uFadeOut")
    if fo is not None:
        av = av * (1.0 - float(fo[0]))
    return rgb, av


class Tris:
    pass


def extract(cap, W=1280, H=720):
    """All triangles of the capture as flat numpy arrays (see the module docstring)."""
    out = {k: [] for k in ("sx", "sy", "z", "w", "u", "v", "rgb", "alpha", "draw", "tkey", "kind", "cls", "src")}
    nsrc = 0
    ncull = 0
    for di, d in enumerate(cap.draws):
        cs = cap.clipspace(d)
        tr = cap.triangles(d)
        if cs is None or tr is None:
            continue
        c, v0 = cs
        tr = tr - v0
        ok = (tr >= 0).all(axis=1) & (tr < len(c)).all(axis=1)
        tr = tr[ok]
        if len(tr) == 0:
            continue
        n = len(c)
        uvn = draw_uv(cap, d, n)
        t0 = tex_of(d, 0)
        if uvn is not None and t0:
            uvn = uvn * np.array([t0["w"], t0["h"]], dtype=np.float64)
        rgb, alpha_v = draw_color(cap, d, n)
        vp = d.get("vp") or [0, 0, W, H]
        Hh = vp[3] if vp[3] else H
        # per-vertex attribute matrix: x y z w u v r g b
        att = np.zeros((n, 10))
        att[:, :4] = c
        if uvn is not None and len(uvn) == n:
            att[:, 4:6] = uvn
        att[:, 6:9] = rgb
        att[:, 9] = alpha_v
        tc = att[tr]                                    # (T,3,9)
        inside = (tc[:, :, 2] + tc[:, :, 3]) > 1e-9      # z + w > 0 : in front of the near plane
        full = inside.all(axis=1)
        polys = [tc[full]] if full.any() else []
        srcs = [nsrc + np.arange(int(full.sum()))] if full.any() else []
        nsrc += int(full.sum())
        part = np.where(~full & inside.any(axis=1))[0]
        extra = []
        extra_src = []
        for i in part:
            poly = [tc[i, 0], tc[i, 1], tc[i, 2]]
            res = []
            for p0, p1 in zip(poly, poly[1:] + poly[:1]):
                d0, d1 = p0[2] + p0[3], p1[2] + p1[3]
                if d0 > 1e-9:
                    res.append(p0)
                if (d0 > 1e-9) != (d1 > 1e-9):
                    res.append(p0 + (p1 - p0) * (d0 / (d0 - d1)))
            for k in range(1, len(res) - 1):
                extra.append(np.stack([res[0], res[k], res[k + 1]]))
                extra_src.append(nsrc)
            nsrc += 1                                    # the pieces of one near-clipped triangle share a source id
        if extra:
            polys.append(np.stack(extra))
            srcs.append(np.array(extra_src))
        if not polys:
            continue
        P = np.concatenate(polys, axis=0)                 # (T',3,9)
        w = P[:, :, 3]
        ndc = P[:, :, :3] / w[..., None]
        sx = vp[0] + (ndc[:, :, 0] * 0.5 + 0.5) * vp[2]
        sy = Hh - (vp[1] + (ndc[:, :, 1] * 0.5 + 0.5) * vp[3])
        z = ndc[:, :, 2] * 0.5 + 0.5
        src_all = np.concatenate(srcs).astype(np.int64)
        # face culling: a triangle the recorded cull state removes never reaches the rasteriser (the original lets GL cull the back faces of its wall strips, the
        # port culls them on the CPU), so it takes no part in the comparison; GL front = counter-clockwise on screen (negative area in these top-left-origin coordinates)
        if d["en"]["cull"]:
            area = (sx[:, 1] - sx[:, 0]) * (sy[:, 2] - sy[:, 0]) - (sx[:, 2] - sx[:, 0]) * (sy[:, 1] - sy[:, 0])
            front = (area < 0) == (d["cull"][1] != 0x900)
            mode = d["cull"][0]
            culled = (front if mode == 0x404 else ~front if mode == 0x405 else np.ones(len(P), dtype=bool)) | (area == 0)
        else:
            culled = np.zeros(len(P), dtype=bool)
        ncull += int(culled.sum())
        if culled.any():
            k = np.where(~culled)[0]
            if len(k) == 0:
                continue
            P, sx, sy, z, w, src_all = P[k], sx[k], sy[k], z[k], w[k], src_all[k]
        m = len(P)
        out["sx"].append(sx)
        out["sy"].append(sy)
        out["z"].append(z)
        out["w"].append(w)
        out["u"].append(P[:, :, 4])
        out["v"].append(P[:, :, 5])
        out["rgb"].append(P[:, :, 6:9].mean(axis=1))
        out["alpha"].append(P[:, :, 9].mean(axis=1))
        out["draw"].append(np.full(m, di, dtype=np.int32))
        out["src"].append(src_all)
        out["tkey"].append(np.array([tex_key(cap, d)] * m, dtype=object))
        out["kind"].append(np.array([R.prog_label(cap, d)] * m, dtype=object))
        out["cls"].append(np.array([SD.classify(cap, d, di == 0)] * m, dtype=object))
    T = Tris()
    for k, lst in out.items():
        setattr(T, k, np.concatenate(lst, axis=0) if lst else np.zeros((0, 3)))
    T.n = len(T.draw) if hasattr(T, "draw") and len(out["draw"]) else 0
    T.culled = ncull
    return T


def clipped_area(sx, sy, W=1280, H=720):
    """Area in pixels of every triangle after clipping to the screen rectangle (Sutherland-Hodgman, vectorised per edge loop)."""
    n = len(sx)
    res = np.zeros(n)
    for i in range(n):
        poly = [(sx[i, k], sy[i, k]) for k in range(3)]
        for edge in range(4):
            if not poly:
                break
            new = []
            for (x0, y0), (x1, y1) in zip(poly, poly[1:] + poly[:1]):
                def inside(x, y):
                    return (x >= 0, y >= 0, x <= W, y <= H)[edge]
                a_in, b_in = inside(x0, y0), inside(x1, y1)
                if a_in:
                    new.append((x0, y0))
                if a_in != b_in:
                    if edge in (0, 2):
                        xe = 0 if edge == 0 else W
                        t = (xe - x0) / (x1 - x0) if x1 != x0 else 0
                        new.append((xe, y0 + (y1 - y0) * t))
                    else:
                        ye = 0 if edge == 1 else H
                        t = (ye - y0) / (y1 - y0) if y1 != y0 else 0
                        new.append((x0 + (x1 - x0) * t, ye))
            poly = new
        if len(poly) >= 3:
            a = 0.0
            for (x0, y0), (x1, y1) in zip(poly, poly[1:] + poly[:1]):
                a += x0 * y1 - x1 * y0
            res[i] = abs(a) * 0.5
    return res


def tri_area(sx, sy):
    return 0.5 * np.abs((sx[:, 1] - sx[:, 0]) * (sy[:, 2] - sy[:, 0]) - (sx[:, 2] - sx[:, 0]) * (sy[:, 1] - sy[:, 0]))
