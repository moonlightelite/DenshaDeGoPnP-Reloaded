#!/usr/bin/env python3
"""startcheck_poll.py POLL_LOG [--port PORT_CONSOLE] [--sprites]

Decode the `EXAM` lines of poll.log (tools/lane/orig_startcheck_capture.sh): per exam frame ExamState / frame / exproc_alpha / exam_conflg / isdencon / _Noch / _Brake /
sprite count, the attach group (base x, y), the mover (current x, y float words, target, done latch) and with --sprites every sprite record (depth, flags, position,
size, attach trio +0x68 / +0x6c / +0x70, the four corner colours).

--port PORT_CONSOLE: the port's console of a DGF_EXAM_DBG=2 run. The two logs are aligned on (state, frame) of state 2 / 6 and on exproc_alpha in state 3, and the
colour words (set by procExamMenu itself, so atomic within a frame) are compared sprite by sprite; the positions are printed side by side (the original's poll can read
before or after that frame's procSprMove / procSprAttach).
"""
import argparse
import re
import struct
import sys


def words(h, n=None):
    b = bytes.fromhex(h)
    return struct.unpack("<%dI" % (len(b) // 4), b)


def parse_orig(path):
    frames = []
    for line in open(path, errors="replace"):
        if " EXAM " not in line:
            continue
        head, _, rest = line.partition("|")
        m = re.search(r"es=(-?\d+) fr=(-?\d+) al=(-?\d+) cf=(-?\d+) dn=(-?\d+) noch=(-?\d+) brake=(-?\d+) cnt=(-?\d+)", head)
        if not m:
            continue
        t = float(line.split()[0])
        es, fr, al, cf, dn, noch, brake, cnt = (int(x) for x in m.groups())
        f = dict(t=t, es=es, fr=fr, al=al, cf=cf, dn=dn, noch=noch, brake=brake, cnt=cnt, at=None, mv=None, sp={})
        for part in rest.split("|"):
            tok = part.split()
            if not tok:
                continue
            if tok[0] == "AT":
                w = words(tok[1])
                f["at"] = dict(x=struct.unpack("<i", struct.pack("<I", w[0]))[0], y=struct.unpack("<i", struct.pack("<I", w[1]))[0], n=w[2])
            elif tok[0] == "MV":
                w = words(tok[1])
                f["mv"] = dict(curx=struct.unpack("<f", struct.pack("<I", w[0]))[0], cury=struct.unpack("<f", struct.pack("<I", w[1]))[0],
                               tx=struct.unpack("<i", struct.pack("<I", w[9]))[0], ty=struct.unpack("<i", struct.pack("<I", w[10]))[0], done=w[13])
            elif tok[0].startswith("S") and tok[0][1:].isdigit():
                i = int(tok[0][1:])
                w = words(tok[2])
                s32 = lambda v: struct.unpack("<i", struct.pack("<I", v))[0]
                rec = dict(ptr=tok[1], depth=s32(w[2]), flags=w[3], px=s32(w[6]), py=s32(w[7]), w=w[8], h=w[9], c=(w[12], w[14], w[16], w[18]))
                if len(w) >= 29:
                    rec["att"] = (s32(w[26]), s32(w[27]), s32(w[28]))
                f["sp"][i] = rec
        frames.append(f)
    return frames


def parse_port(path):
    out, cur = [], None
    for line in open(path, errors="replace"):
        line = line.rstrip("\n")
        i = line.find("[exam]")        # the RPi5 console log has a time stamp in front
        if i > 0:
            line = line[i:]
        if line.startswith("[exam] swap="):
            m = re.search(r"swap=(\d+) state=(\d+) frame=(\d+) pulse=(\d+) conflg=(\d+) type=(\d+) count=(\d+) noch=(-?\d+) brake=(-?\d+) cross=([0-9a-f]+)", line)
            cur = dict(swap=int(m.group(1)), es=int(m.group(2)), fr=int(m.group(3)), al=int(m.group(4)), cf=int(m.group(5)), type=int(m.group(6)),
                       cnt=int(m.group(7)), cross=int(m.group(10), 16), sp={}, grp=None)
            out.append(cur)
        elif cur is not None and line.startswith("[exam]   group"):
            m = re.search(r"base=\((-?\d+),(-?\d+)\)", line)
            g = dict(x=int(m.group(1)), y=int(m.group(2)))
            m = re.search(r"cur=\((-?[\d.]+),(-?[\d.]+)\) tgt=\((-?\d+),(-?\d+)\) done=(\d+)", line)
            if m:
                g.update(curx=float(m.group(1)), cury=float(m.group(2)), tx=int(m.group(3)), ty=int(m.group(4)), done=int(m.group(5)))
            cur["grp"] = g
        elif cur is not None and line.startswith("[exam]   S"):
            m = re.search(r"S(\d+) depth=(-?\d+) flags=([0-9a-f]+) pos=\((-?\d+),(-?\d+)\) wh=\((\d+),(\d+)\) att=\((-?\d+),(-?\d+),(-?\d+)\) c0=([0-9a-f]+) c1=([0-9a-f]+) c2=([0-9a-f]+) c3=([0-9a-f]+)", line)
            if m:
                g = m.groups()
                cur["sp"][int(g[0])] = dict(depth=int(g[1]), flags=int(g[2], 16), px=int(g[3]), py=int(g[4]), w=int(g[5]), h=int(g[6]),
                                            att=(int(g[7]), int(g[8]), int(g[9])), c=tuple(int(x, 16) for x in g[10:14]))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("poll")
    ap.add_argument("--port")
    ap.add_argument("--sprites", action="store_true")
    a = ap.parse_args()
    fr = parse_orig(a.poll)
    if not a.port:
        t0 = fr[0]["t"] if fr else 0
        for f in fr:
            print("%7.3f es=%d fr=%2d al=%3d cf=%d dn=%d noch=%d brake=%d cnt=%d  grp=%s mv=%s" % (
                f["t"] - t0, f["es"], f["fr"], f["al"], f["cf"], f["dn"], f["noch"], f["brake"], f["cnt"], f["at"],
                ("cur=(%.2f,%.2f) tgt=(%d,%d) done=%d" % (f["mv"]["curx"], f["mv"]["cury"], f["mv"]["tx"], f["mv"]["ty"], f["mv"]["done"])) if f["mv"] else None))
            if a.sprites:
                for i, s in sorted(f["sp"].items()):
                    print("      S%d %s depth=%d flags=%08x pos=(%d,%d) wh=(%d,%d) att=%s c=%s" % (i, s["ptr"], s["depth"], s["flags"], s["px"], s["py"], s["w"], s["h"],
                                                                                              s.get("att"), " ".join("%08x" % c for c in s["c"])))
        return
    pf = parse_port(a.port)
    # align: for every original frame with the same (es, fr) (es 2 / 6) or (es 3, al) find the first port frame
    index = {}
    for p in pf:
        index.setdefault((p["es"], p["fr"], p["al"] if p["es"] == 3 else -1), p)
    seen = set()
    bad = 0
    for f in fr:
        key = (f["es"], f["fr"], f["al"] if f["es"] == 3 else -1)
        if key in seen or key not in index:
            continue
        seen.add(key)
        p = index[key]
        diffs = []
        for i, s in sorted(f["sp"].items()):
            q = p["sp"].get(i)
            if q is None:
                diffs.append("S%d missing in port" % i)
            elif tuple(q["c"]) != tuple(s["c"]):
                diffs.append("S%d colour orig %s port %s" % (i, " ".join("%08x" % c for c in s["c"]), " ".join("%08x" % c for c in q["c"])))
        if f["es"] in (2, 3, 6) and f["at"] and p["grp"] and (f["at"]["x"], f["at"]["y"]) != (p["grp"]["x"], p["grp"]["y"]):
            diffs.append("group base orig (%d,%d) port (%d,%d)" % (f["at"]["x"], f["at"]["y"], p["grp"]["x"], p["grp"]["y"]))
        if f["mv"] and p["grp"] and "tx" in p["grp"] and (f["mv"]["tx"], f["mv"]["ty"]) != (p["grp"]["tx"], p["grp"]["ty"]):
            diffs.append("mover target orig (%d,%d) port (%d,%d)" % (f["mv"]["tx"], f["mv"]["ty"], p["grp"]["tx"], p["grp"]["ty"]))
        if diffs:
            bad += 1
        print("es=%d fr=%2d al=%3d: %s" % (f["es"], f["fr"], f["al"], "OK" if not diffs else "; ".join(diffs)))
    print("%d aligned frames, %d with differences" % (len(seen), bad))


if __name__ == "__main__":
    main()
