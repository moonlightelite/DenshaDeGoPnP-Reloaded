#!/usr/bin/env python3
"""car_shift.py - where is the neighbouring train in the original's frame, relative to the port's? (natural-drive census, neighbour-train cluster)

    car_shift.py ORIG_DIR ORIG_FRAME IMPL_DIR IMPL_FRAME IMPL_LABELS [--atlas-width 2048]
    car_shift.py --manifest MANIFEST.json [NAME ...]        (census manifests: tools/lane/nat_manifest.py; the original ring frames may be .gz)

For every car body draw (int16 position attribute on the train atlas, index count >= 900) of the two frames, the car's world position is A = VP^-1 * uMVPMatrix (VP = the first merged
world draw of the frame); the positions are taken RELATIVE TO THE SKY DOME DRAW of the same frame (draw 0/1 with 48 / 480 indices: its translation is the eye in the same coordinates).
That subtraction is essential: VP^-1 of the world draw carries a per-frame translation jitter of up to ~1 m (float32 cancellation of the 1e3 .. 1e4 terms of the merged-world matrix) that the
direct draws (cars, sky) do not share, so absolute car positions of consecutive frames scatter by +-0.5 m while the car-minus-sky difference is stable to ~1e-3 m.
Cars are paired by distance to the eye; the shift (original - port) is printed along the car's own forward axis and laterally.

Result of the natural-drive census (Yamanote 01 y01c_fz0 / fz1, original ring frames against the port of the build before the __readwait frame): every car of the moving
neighbour is exactly ONE MOVE of its train (0.3148 m at 70 km/h) further along its track in the port, lateral 0.0002 m; a standing neighbour (leg starts, stops) shows 0.0000.
"""
import argparse
import glob
import gzip
import json
import os
import shutil
import sys

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import gldt_report as R


def mat(dr):
    m = dr['uni'].get('uMVPMatrix', {}).get('v') or dr['uni'].get('uMvp', {}).get('v')
    return np.array(m, dtype=np.float64).reshape(4, 4).T if m and len(m) == 16 else None


def labels_of(path):
    blocks, cur = {}, None
    for line in open(path):
        if line.startswith('F '):
            cur = int(line.split()[1])
            blocks[cur] = []
        elif cur is not None:
            p = line.split(None, 1)
            if len(p) == 2:
                blocks[cur].append((int(p[0]), p[1].strip()))
    return blocks


def label_map(blocks, frame, ndraws):
    lb = blocks.get(frame)
    if lb is None:
        return None
    out = {}
    for k, (i0, name) in enumerate(lb):
        i1 = lb[k + 1][0] if k + 1 < len(lb) else ndraws
        for i in range(i0, i1):
            out[i] = name
    return out


def car_positions(cap, labels, width=2048, mincount=900):
    """(eye reference in VP^-1 coordinates, [(draw index, count, position - eye, forward axis)]) of the car body draws of one frame."""
    vp = None
    for dr in cap.draws:
        a = cap.attr(dr, 'pos')
        if a and a['type'] == 5126 and a['stride'] in (20, 32) and dr['prog'] in (7, 16, 18):
            vp = mat(dr)
            if vp is not None:
                break
    if vp is None:
        return None, []
    vinv = np.linalg.inv(vp)
    ref = None
    for dr in cap.draws[:6]:
        u = mat(dr)
        if u is not None and dr['count'] in (48, 480):
            ref = (vinv @ u)[:3, 3]
            break
    if ref is None:
        return None, []
    out = []
    for i, dr in enumerate(cap.draws):
        if dr['count'] < mincount:
            continue
        if labels is not None:
            if not (labels.get(i, '').startswith('taikou') or labels.get(i, '').startswith('car-body')):
                continue
        else:
            t0 = next((t for t in dr['tex'] if t['u'] == 0), None)
            a = cap.attr(dr, 'pos')
            if not t0 or t0['w'] != width or not a or a['type'] != 5122:
                continue
        u = mat(dr)
        if u is None:
            continue
        am = vinv @ u
        fwd = am[:3, 2] / np.linalg.norm(am[:3, 2])
        out.append((i, dr['count'], am[:3, 3] - ref, fwd))
    return ref, out


def compare(ocap, icap, ilabels, width=2048, verbose=True):
    _, co = car_positions(ocap, None, width)
    _, ci = car_positions(icap, ilabels, width)
    co.sort(key=lambda r: np.hypot(r[2][0], r[2][2]))
    ci.sort(key=lambda r: np.hypot(r[2][0], r[2][2]))
    rows = []
    f0 = ci[0][3] if ci else None
    for a, b in zip(co, ci):
        d = a[2] - b[2]
        fw = b[3] if float(np.dot(b[3], f0)) >= 0 else -b[3]   # cars of a flipped model have a reversed forward axis: orient every car like the nearest one
        rows.append((a[1], b[1], d, d[0] * fw[0] + d[2] * fw[2], -d[0] * fw[2] + d[2] * fw[0], a[2], b[2]))
        if verbose:
            print('cnt %d/%d  rel_o (%.3f %.3f) rel_p (%.3f %.3f)  shift o-p (%+.4f %+.4f %+.4f)  along heading %+.4f  lateral %+.4f' % (
                a[1], b[1], a[2][0], a[2][2], b[2][0], b[2][2], d[0], d[1], d[2], rows[-1][3], rows[-1][4]))
    print('cars orig %d port %d paired %d' % (len(co), len(ci), len(rows)))
    return rows


def prep(d, fr, scratch, tag):
    dst = os.path.join(scratch, tag)
    os.makedirs(dst, exist_ok=True)
    for base, ext in (('fr_%d' % fr, '.jsonl'), ('geo_%d' % fr, '.bin')):
        p, out = os.path.join(d, base + ext), os.path.join(dst, base + ext)
        if os.path.exists(out):
            continue
        if os.path.exists(p):
            shutil.copy(p, out)
        elif os.path.exists(p + '.gz'):
            with gzip.open(p + '.gz', 'rb') as f, open(out, 'wb') as g:
                shutil.copyfileobj(f, g)
        else:
            return None
    return dst


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('args', nargs='*')
    ap.add_argument('--manifest')
    ap.add_argument('--scratch', default='/tmp/car_shift_frames')
    ap.add_argument('--atlas-width', type=int, default=2048)
    a = ap.parse_args()
    if a.manifest:
        for e in json.load(open(a.manifest)):
            if a.args and e['name'] not in a.args:
                continue
            od = prep(e['orig']['dir'], e['orig']['frame'], a.scratch, e['name'] + '_o')
            idr = prep(e['impl']['dir'], e['impl']['frame'], a.scratch, e['name'] + '_i')
            if od is None or idr is None:
                print(e['name'], 'frame files missing')
                continue
            print('==', e['name'], 'speed %.1f km/h' % e.get('speed', 0))
            oc, ic = R.load(od, e['orig']['frame']), R.load(idr, e['impl']['frame'])
            rows = compare(oc, ic, label_map(labels_of(e['impl']['labels']), e['impl']['frame'], len(ic.draws)), a.atlas_width, verbose=False)
            if rows:
                al = [r[3] for r in rows]
                la = [r[4] for r in rows]
                print('   along-heading shift mean %+.4f std %.4f   lateral mean %+.4f std %.4f   (n=%d)' % (np.mean(al), np.std(al), np.mean(la), np.std(la), len(rows)))
        return
    od, ofr, idr, ifr, ilab = a.args[0], int(a.args[1]), a.args[2], int(a.args[3]), a.args[4]
    oc, ic = R.load(od, ofr), R.load(idr, ifr)
    compare(oc, ic, label_map(labels_of(ilab), ifr, len(ic.draws)), a.atlas_width)


if __name__ == '__main__':
    main()
