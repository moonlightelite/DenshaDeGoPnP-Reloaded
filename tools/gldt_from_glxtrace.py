#!/usr/bin/env python3
"""gldt_from_glxtrace.py - turn a tools/glxtrace.c call trace into the per-draw JSON frames of
tools/gldraw_trace.c (fr_N.jsonl), so the original's existing 2026-10-16 trace can be analysed with the
same tools (tools/gldt_report.py, tools/gldt_align.py) as a fresh gldraw_trace capture.

The call trace holds no vertex data (only hashes), so the frames have no "geo" blocks: no screen
bounding boxes. Everything else (program, textures, uniforms, state, counts) is reconstructed by
replaying the calls.

Usage: gldt_from_glxtrace.py TRACE OUTDIR [--frames A:B]
  A frame is the run of calls between two eglSwapBuffers/SDL_GL_SwapWindow lines (0-based).
  Without --frames only frames that contain a draw call with the depth test enabled are written.
"""
import argparse
import json
import os
import sys

GL_TEXTURE_2D = 0x0DE1


def h(s):
    return int(s, 16) if s.startswith("0x") else int(s)


def f32(bits):
    import struct
    return struct.unpack("<f", struct.pack("<I", bits & 0xFFFFFFFF))[0]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("trace")
    ap.add_argument("outdir")
    ap.add_argument("--frames", default=None)
    ap.add_argument("--world-only", action="store_true",
                    help="only frames with at least one glDrawElements")
    args = ap.parse_args()
    lo, hi = (None, None)
    if args.frames:
        a, b = args.frames.split(":")
        lo, hi = int(a), int(b)
    os.makedirs(args.outdir, exist_ok=True)

    # ---- state
    en = {"blend": 0, "depth": 0, "cull": 0, "scissor": 0, "stencil": 0, "dither": 1, "polyoff": 0}
    blend = [1, 0, 1, 0, 0x8006, 0x8006]
    depth = [0x201, 1]
    cull = [0x405, 0x901]
    cmask = [1, 1, 1, 1]
    scissor = [0, 0, 0, 0]
    stencil = [0x207, 0, 1, 0x1E00, 0x1E00, 0x1E00]
    vp = [0, 0, 0, 0]
    unit = 0
    bound = {}            # unit -> tex id
    tex = {}              # id -> dict
    prog_cur = 0
    progs = {}            # id -> {"shaders": [...], "unif": {name:loc}, "loc2name": {}}
    shaders = {}          # id -> (type, size)
    unifval = {}          # (prog, loc) -> list
    attribs = {}          # idx -> dict(size,type,norm,stride,ptr,en)
    constattr = {}
    fbo = 0
    frame = 0
    cur = []              # records of the current frame
    ndraw = 0
    cur_seq = 0
    cur_elems = 0
    cur_depth_draws = 0
    wrote = []

    def flush(fr):
        nonlocal cur, cur_elems, cur_depth_draws
        keep = bool(cur)
        if args.world_only and cur_elems == 0:
            keep = False
        if lo is not None:
            keep = lo <= fr < hi
        elif not args.world_only and cur_depth_draws == 0:
            keep = False
        if keep:
            used_tex = {}
            used_prog = set()
            for r in cur:
                if r["k"] == "draw":
                    used_prog.add(r["prog"])
                    for t in r["tex"]:
                        used_tex[t["id"]] = tex.get(t["id"])
            tail = []
            for tid, t in sorted(used_tex.items()):
                if not t:
                    continue
                tail.append({"k": "tex", "id": tid, **{k: t[k] for k in ("w", "h", "ifmt", "fmt", "type", "cmp", "lv", "min", "mag", "ws", "wt", "tok")}})
            for pid in sorted(used_prog):
                p = progs.get(pid, {})
                tail.append({"k": "prog", "id": pid, "vs": p.get("vs", ""), "fs": p.get("fs", ""),
                             "uniforms": [{"name": n, "loc": l} for n, l in sorted(p.get("unif", {}).items(), key=lambda kv: kv[1]) if l >= 0],
                             "attribs": []})
            with open(os.path.join(args.outdir, "fr_%d.jsonl" % fr), "w") as f:
                for r in cur + tail:
                    f.write(json.dumps(r, separators=(",", ":")) + "\n")
            wrote.append(fr)
        cur = []
        cur_elems = 0
        cur_depth_draws = 0

    def newtex(i):
        return {"w": 0, "h": 0, "ifmt": 0, "fmt": 0, "type": 0, "cmp": 0, "lv": 1, "min": 0x2702, "mag": 0x2601,
                "ws": 0x2901, "wt": 0x2901, "tok": "", "uploads": 0}

    def rec_draw(call, mode, first, count, itype, itok):
        nonlocal ndraw, cur_elems, cur_depth_draws, cur_seq
        p = progs.get(prog_cur, {})
        uni = {}
        for name, loc in p.get("unif", {}).items():
            if loc < 0:
                continue
            v = unifval.get((prog_cur, loc))
            uni[name] = {"v": v}
        texs = []
        for u in sorted(bound):
            tid = bound[u]
            if not tid:
                continue
            t = tex.get(tid) or newtex(tid)
            texs.append({"u": u, "id": tid, "w": t["w"], "h": t["h"], "ifmt": t["ifmt"], "fmt": t["fmt"], "type": t["type"],
                         "cmp": t["cmp"], "lv": t["lv"], "min": t["min"], "mag": t["mag"], "ws": t["ws"], "wt": t["wt"],
                         "tok": t["tok"]})
        atts = []
        for loc in range(8):
            a = attribs.get(loc)
            if a and a["en"]:
                atts.append({"loc": loc, "en": 1, "size": a["size"], "type": a["type"], "norm": a["norm"], "stride": a["stride"], "ptr": a["ptr"]})
            elif loc in constattr:
                atts.append({"loc": loc, "en": 0, "const": constattr[loc]})
        r = {"k": "draw", "seq": cur_seq, "n": ndraw, "f": frame, "fd": len([x for x in cur if x["k"] == "draw"]), "call": call, "mode": mode,
             "count": count, "first": first, "itype": itype, "fbo": fbo, "prog": prog_cur, "vs": p.get("vs", ""), "fs": p.get("fs", ""),
             "vp": list(vp), "en": dict(en), "blend": list(blend), "depth": list(depth), "cull": list(cull), "cmask": list(cmask),
             "scissor": list(scissor), "stencil": list(stencil), "tex": texs, "uni": uni, "att": atts}
        if itype:
            r["itok"] = itok
        ndraw += 1
        if call == "DrawElements":
            cur_elems += 1
        if en["depth"]:
            cur_depth_draws += 1
        cur.append(r)

    with open(args.trace) as fh:
        for line in fh:
            if not line or line[0] == "#":
                continue
            parts = line.split()
            if len(parts) < 2 or not parts[0].isdigit():
                continue
            op = parts[1]
            cur_seq = int(parts[0])
            a = parts[2:]
            if op in ("eglSwapBuffers", "SDL_GL_SwapWindow"):
                flush(frame)
                frame += 1
                if hi is not None and frame >= hi:
                    break
                continue
            if op == "glEnable" or op == "glDisable":
                c = h(a[0])
                v = 1 if op == "glEnable" else 0
                key = {0x0BE2: "blend", 0x0B71: "depth", 0x0B44: "cull", 0x0C11: "scissor", 0x0B90: "stencil", 0x0BD0: "dither", 0x8037: "polyoff"}.get(c)
                if key:
                    en[key] = v
            elif op == "glBlendFunc":
                blend[0] = blend[2] = h(a[0]); blend[1] = blend[3] = h(a[1])
            elif op == "glBlendFuncSeparate":
                blend[0], blend[1], blend[2], blend[3] = [h(x) for x in a[:4]]
            elif op == "glBlendEquation":
                blend[4] = blend[5] = h(a[0])
            elif op == "glBlendEquationSeparate":
                blend[4], blend[5] = h(a[0]), h(a[1])
            elif op == "glDepthFunc":
                depth[0] = h(a[0])
            elif op == "glDepthMask":
                depth[1] = 1 if h(a[0]) else 0
            elif op == "glCullFace":
                cull[0] = h(a[0])
            elif op == "glFrontFace":
                cull[1] = h(a[0])
            elif op == "glColorMask":
                cmask = [1 if h(x) else 0 for x in a[:4]]
            elif op == "glScissor":
                scissor = [h(x) for x in a[:4]]
            elif op == "glViewport":
                vp = [h(x) for x in a[:4]]
            elif op == "glStencilFunc":
                stencil[0], stencil[1], stencil[2] = h(a[0]), h(a[1]), h(a[2])
            elif op == "glStencilOp":
                stencil[3], stencil[4], stencil[5] = h(a[0]), h(a[1]), h(a[2])
            elif op == "glActiveTexture":
                unit = h(a[0]) - 0x84C0
            elif op == "glGenTextures":
                n = h(a[0])
                for x in a[1:1 + n]:
                    tex[h(x)] = newtex(h(x))
            elif op == "glDeleteTextures":
                for x in a[1:]:
                    tex.pop(h(x), None)
            elif op == "glBindTexture":
                if h(a[0]) == GL_TEXTURE_2D:
                    bound[unit] = h(a[1])
            elif op == "glTexImage2D":
                if h(a[0]) == GL_TEXTURE_2D and h(a[1]) == 0:
                    t = tex.setdefault(bound.get(unit, 0), newtex(0))
                    t.update(w=h(a[3]), h=h(a[4]), ifmt=h(a[2]), fmt=h(a[6]), type=h(a[7]), cmp=0, tok=a[8], lv=1)
            elif op == "glCompressedTexImage2D":
                if h(a[0]) == GL_TEXTURE_2D and h(a[1]) == 0:
                    t = tex.setdefault(bound.get(unit, 0), newtex(0))
                    t.update(w=h(a[3]), h=h(a[4]), ifmt=h(a[2]), fmt=0, type=0, cmp=1, tok=a[6], lv=1)
            elif op == "glTexParameteri":
                if h(a[0]) == GL_TEXTURE_2D:
                    t = tex.setdefault(bound.get(unit, 0), newtex(0))
                    pn = h(a[1])
                    key = {0x2801: "min", 0x2800: "mag", 0x2802: "ws", 0x2803: "wt"}.get(pn)
                    if key:
                        t[key] = h(a[2])
            elif op == "glCreateShader":
                sid = h(a[-1])
                shaders[sid] = {"type": h(a[0]), "size": 0}
            elif op == "glShaderSource":
                sid = h(a[0])
                tok = a[2] if len(a) > 2 else ""
                if sid in shaders:
                    shaders[sid]["size"] = int(tok.split("@")[0], 16) if "@" in tok else 0
            elif op == "glCreateProgram":
                pid = h(a[-1])
                progs[pid] = {"shaders": [], "unif": {}, "vs": "", "fs": ""}
            elif op == "glAttachShader":
                p = progs.setdefault(h(a[0]), {"shaders": [], "unif": {}, "vs": "", "fs": ""})
                p["shaders"].append(h(a[1]))
            elif op == "glLinkProgram":
                p = progs.setdefault(h(a[0]), {"shaders": [], "unif": {}, "vs": "", "fs": ""})
                for sid in p["shaders"]:
                    s = shaders.get(sid)
                    if s:
                        key = "vs" if s["type"] == 0x8B31 else "fs"
                        p[key] = "size%d" % s["size"]
            elif op == "glGetUniformLocation":
                p = progs.setdefault(h(a[0]), {"shaders": [], "unif": {}, "vs": "", "fs": ""})
                name = a[1]
                loc = int(a[-1])
                p["unif"][name] = loc
            elif op == "glUseProgram":
                prog_cur = h(a[0])
            elif op in ("glUniform1f", "glUniform1i"):
                unifval[(prog_cur, h(a[0]))] = [f32(h(a[1]))] if op == "glUniform1f" else [h(a[1])]
            elif op in ("glUniform2f", "glUniform3f", "glUniform4f"):
                unifval[(prog_cur, h(a[0]))] = [f32(h(x)) for x in a[1:]]
            elif op in ("glUniform1iv",):
                l, n = h(a[0]), h(a[1])
                for i in range(n):
                    unifval[(prog_cur, l + i)] = [h(a[2 + i])]
            elif op in ("glUniform2fv", "glUniform3fv", "glUniform4fv"):
                l, n = h(a[0]), h(a[1])
                k = int(op[9])
                vals = [f32(h(x)) for x in a[2:]]
                for i in range(n):
                    unifval[(prog_cur, l + i)] = vals[i * k:(i + 1) * k]
            elif op in ("glUniformMatrix2fv", "glUniformMatrix3fv", "glUniformMatrix4fv"):
                l, n = h(a[0]), h(a[1])
                k = {"2": 4, "3": 9, "4": 16}[op[15]]
                vals = [f32(h(x)) for x in a[3:]]
                for i in range(n):
                    unifval[(prog_cur, l + i)] = vals[i * k:(i + 1) * k]
            elif op == "glVertexAttribPointer":
                idx = h(a[0])
                attribs.setdefault(idx, {"en": 0})
                attribs[idx].update(size=h(a[1]), type=h(a[2]), norm=h(a[3]), stride=h(a[4]), ptr=int(a[5].replace("0x0x", "0x"), 16) if a[5].startswith("0x") else 0)
            elif op == "glEnableVertexAttribArray":
                attribs.setdefault(h(a[0]), {"en": 0, "size": 0, "type": 0, "norm": 0, "stride": 0, "ptr": 0})["en"] = 1
            elif op == "glDisableVertexAttribArray":
                attribs.setdefault(h(a[0]), {"en": 0, "size": 0, "type": 0, "norm": 0, "stride": 0, "ptr": 0})["en"] = 0
            elif op == "glVertexAttrib4f":
                constattr[h(a[0])] = [f32(h(x)) for x in a[1:5]]
            elif op == "glBindFramebuffer":
                if h(a[0]) in (0x8D40, 0x8CA9):
                    fbo = h(a[1])
            elif op == "glClear":
                cur.append({"k": "clear", "f": frame, "mask": h(a[0])})
            elif op == "glDrawArrays":
                rec_draw("DrawArrays", h(a[0]), h(a[1]), h(a[2]), 0, "")
            elif op == "glDrawElements":
                rec_draw("DrawElements", h(a[0]), 0, h(a[1]), h(a[2]), a[3] if len(a) > 3 else "")
    print("wrote %d frames to %s: %s" % (len(wrote), args.outdir, wrote[:5] + (["..."] if len(wrote) > 5 else []) + wrote[-3:]))


if __name__ == "__main__":
    sys.exit(main())
