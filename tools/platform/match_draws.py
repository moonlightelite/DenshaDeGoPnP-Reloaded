#!/usr/bin/env python3
"""match_draws.py frame.json oki_dump.txt  -> table of original draws matched to pack records by screen bbox IoU"""
import json
import math
import re
import struct
import sys

import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import trace_frame as tf


def fl(h):
    return struct.unpack('<f', struct.pack('<I', int(h, 16)))[0]


def mvp_of(d):
    w = d['uni'].get('uMVPMatrix')
    if not w:
        return None
    return [fl(x) for x in w[:16]]


def verts(d):
    dd = d.get('dd')
    if not dd:
        return None
    p = tf.parse_dd(dd)
    out = []
    a2 = [a for a in p['attrs'] if a['idx'] == 2]
    a1 = [a for a in p['attrs'] if a['idx'] == 1]
    if not a2:
        return None
    a2 = a2[0]
    stride = a2['stride']
    n = p['maxi'] + 1
    pos = []
    uv = []
    for i in range(n):
        o = a2['off'] + i * stride
        if o + 6 > len(p['vdata']):
            break
        pos.append(struct.unpack_from('<3h', p['vdata'], o))
        if a1:
            o1 = a1[0]['off'] + i * a1[0]['stride']
            uv.append(struct.unpack_from('<2h', p['vdata'], o1))
    idx = struct.unpack('<%dH' % (len(p['idx']) // 2), p['idx'])
    return pos, uv, idx, p


def proj(m, v):
    x, y, z = v
    c = [m[0 + r] * x + m[4 + r] * y + m[8 + r] * z + m[12 + r] for r in range(4)]
    return c


def bbox_from_clip(clips, W=1280, H=720):
    xs, ys, zs = [], [], []
    for c in clips:
        if c[3] <= 1e-6:
            continue
        xs.append((c[0] / c[3] * 0.5 + 0.5) * W)
        ys.append((1 - (c[1] / c[3] * 0.5 + 0.5)) * H)
        zs.append(c[3])
    if not xs:
        return None
    return (min(xs), min(ys), max(xs), max(ys), min(zs), max(zs))


def iou(a, b):
    x0, y0 = max(a[0], b[0]), max(a[1], b[1])
    x1, y1 = min(a[2], b[2]), min(a[3], b[3])
    iw, ih = max(0, x1 - x0), max(0, y1 - y0)
    inter = iw * ih
    ua = (a[2] - a[0]) * (a[3] - a[1]) + (b[2] - b[0]) * (b[3] - b[1]) - inter
    return inter / ua if ua > 0 else 0


def load_pack_dump(path):
    cab = None
    rails = []
    recs = []
    cur = None
    for line in open(path):
        if line.startswith('CAB'):
            p = line.split(); cab = [float(p[1]), float(p[2]), float(p[3])]
        elif line.startswith('RAILS'):
            for tok in line.split()[1:]:
                rails.append([float(v) for v in tok.split(',')])
        elif line.startswith('R '):
            p = line.split()
            kv = dict(x.split('=') for x in p[8:] if '=' in x)
            cur = dict(id=int(p[1]), name=p[2], pos=(float(p[3]), float(p[4]), float(p[5])), mi=int(kv.get('mi', -1)), tris=[], al=float(kv['al']), lat=float(kv['lat']))
            recs.append(cur)
        elif line.startswith('T '):
            p = line.split()
            cur['tris'].append([float(x) for x in p[1:10]])
    return cab, rails, recs


def make_cam(cab, rails, eyeh=2.64, back=1.30, fov=40.0012):
    best = min(range(len(rails)), key=lambda k: (rails[k][0] - cab[0]) ** 2 + (rails[k][2] - cab[2]) ** 2)
    ahead = rails[min(best + 8, len(rails) - 1)]
    zb = [cab[k] - ahead[k] for k in range(3)]
    n = math.sqrt(sum(c * c for c in zb)); zb = [c / n for c in zb]
    down = (0, -1, 0)
    xb = [zb[1] * down[2] - zb[2] * down[1], zb[2] * down[0] - zb[0] * down[2], zb[0] * down[1] - zb[1] * down[0]]
    n = math.sqrt(sum(c * c for c in xb)); xb = [c / n for c in xb]
    yb = [zb[1] * xb[2] - zb[2] * xb[1], zb[2] * xb[0] - zb[0] * xb[2], zb[0] * xb[1] - zb[1] * xb[0]]
    eye = [cab[k] + yb[k] * eyeh + zb[k] * back for k in range(3)]
    center = [ahead[k] + yb[k] * eyeh + zb[k] * back for k in range(3)]
    fwd = [center[k] - eye[k] for k in range(3)]
    n = math.sqrt(sum(c * c for c in fwd)); fwd = [c / n for c in fwd]
    up0 = (0, 1, 0)
    right = [fwd[1] * up0[2] - fwd[2] * up0[1], fwd[2] * up0[0] - fwd[0] * up0[2], fwd[0] * up0[1] - fwd[1] * up0[0]]
    n = math.sqrt(sum(c * c for c in right)); right = [c / n for c in right]
    upv = [right[1] * fwd[2] - right[2] * fwd[1], right[2] * fwd[0] - right[0] * fwd[2], right[0] * fwd[1] - right[1] * fwd[0]]
    F = 360.0 / math.tan(math.radians(fov) / 2.0)
    return eye, right, upv, fwd, F


def pack_bbox(rec, cam, near=0.3):
    eye, right, upv, fwd, F = cam
    xs, ys, zs = [], [], []
    for t in rec['tris']:
        for k in range(3):
            p = t[k * 3:k * 3 + 3]
            d = [p[i] - eye[i] for i in range(3)]
            zc = sum(d[i] * fwd[i] for i in range(3))
            if zc < near:
                continue
            xc = sum(d[i] * right[i] for i in range(3)); yc = sum(d[i] * upv[i] for i in range(3))
            xs.append(640 + xc / zc * F); ys.append(360 - yc / zc * F); zs.append(zc)
    if not xs:
        return None
    return (min(xs), min(ys), max(xs), max(ys), min(zs), max(zs))


def main():
    frame = json.load(open(sys.argv[1]))
    cab, rails, recs = load_pack_dump(sys.argv[2])
    cam = make_cam(cab, rails)
    pb = {}
    for r in recs:
        b = pack_bbox(r, cam)
        if b:
            pb[r['id']] = b
    rows = []
    for d in frame:
        if d.get('call') != 'glDrawElements':
            continue
        m = mvp_of(d)
        v = verts(d)
        if m is None or v is None:
            rows.append((d, None, None)); continue
        pos, uv, idx, p = v
        clips = [proj(m, q) for q in pos]
        bb = bbox_from_clip(clips)
        best = (0, None)
        if bb:
            for rid, b in pb.items():
                u = iou(bb, b)
                if u > best[0]:
                    best = (u, rid)
        rows.append((d, bb, best))
    recd = {r['id']: r for r in recs}
    for d, bb, best in rows:
        if bb is None:
            print('seq %d prog %d n=%d (no mvp/data)' % (d['seq'], d['prog'], d['count']))
            continue
        u, rid = best
        nm = recd[rid]['name'] if rid in recd else '-'
        t0 = d['tex'].get(0, {}); t1 = d['tex'].get(1, {})
        col = d['uni'].get('uColor')
        colf = [round(fl(x), 3) for x in col] if col else None
        print('seq %d p%d n=%4d bbox=(%.0f,%.0f,%.0f,%.0f) z=(%.1f..%.1f) -> rec %s %s mi=%s iou=%.2f tex0=%s %dx%d tex1=%s uColor=%s' % (
            d['seq'], d['prog'], d['count'], bb[0], bb[1], bb[2], bb[3], bb[4], bb[5], rid, nm, recd[rid]['mi'] if rid in recd else '-', u,
            t0.get('token', '-')[-14:], t0.get('w', 0), t0.get('h', 0), t1.get('token', '-')[-14:], colf))


if __name__ == '__main__':
    main()
