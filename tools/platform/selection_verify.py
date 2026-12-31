#!/usr/bin/env python3
"""selection_verify.py - is the set of oki records the clean room draws the set the original drew, on one frame?

usage: selection_verify.py FRAME.json DD_ROOT PACKDUMP PROBE_K [--out REPORT.txt]

  FRAME.json  the traced original frame: tools/platform/trace_frame.py output (draws carry 'dd' dump paths)
  DD_ROOT     directory the 'dd' paths are relative to (the per-draw dumps of the traced run)
  PACKDUMP    tools/platform/oki_dump output: the pack's world-space oki records (R and T lines) and the CAB line
  PROBE_K     tools/platform/oki_selection_probe output for the same window cursor (K and D lines)

Method
  * World positions of the original's draws. Float-position draws are world space. Short-position draws carry a
    per-draw MVP = VP * M_obj, where VP is the frame's view-projection (the MVP of a float-position draw, whose model
    matrix is the identity). World = inv(VP) * MVP_draw * [raw, 1]. Triangles are keyed by their sorted vertices
    rounded to 0.05 m, the same key the pack triangles get.
  * "drawn by the original": a pack record with at least one triangle keyed onto a draw triangle.
  * "kept by the clean room": a K line of the probe names the record (slot, origin within 0.002 m).
  * missing     = drawn by the original and not kept (must be 0)
  * extra_view  = kept, not drawn by the original, inside the original's view and distance gate (must be 0)
  * extra_out   = kept, not drawn, outside the view or the gate (culled either way; reported only)
  * deleted_hit = removed by the stage delete list yet drawn by the original (must be 0)
  * gate_miss   = drawn by the original, outside our distance gate (must be 0)
The camera is the original's: VP from the frame, view-space gate x^2 + z^2 <= lim^2 with lim = 210 m (distance class
< 1001) or 300 m (>= 1001), the renderer's okiLim (trRilRendOki's 700/1000 scale x 0.4 x 0.75).
"""
import json
import math
import os
import struct
import sys
from collections import defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import trace_frame as tf  # noqa: E402  (parse_dd: the draw-dump reader)

P11 = 1.0 / math.tan(math.radians(40.0012) / 2.0)   # vertical FOV 40.0012 deg (CAMERA_FOV)
P00 = P11 / (1280.0 / 720.0)                          # 16:9 window


def fl(h):
    return struct.unpack('<f', struct.pack('<I', int(h, 16)))[0]


def to_rows(m):  # column-major 16 floats -> row-major 4x4 (lists)
    return [[m[c * 4 + r] for c in range(4)] for r in range(4)]


def matmul(a, b):
    return [[sum(a[r][k] * b[k][c] for k in range(4)) for c in range(4)] for r in range(4)]


def apply(a, v):
    return [sum(a[r][k] * v[k] for k in range(4)) for r in range(4)]


def inv4(a):
    m = [row[:] for row in a]
    inv = [[1.0 if r == c else 0.0 for c in range(4)] for r in range(4)]
    for col in range(4):
        piv = max(range(col, 4), key=lambda r: abs(m[r][col]))
        if abs(m[piv][col]) < 1e-300:
            raise ValueError('singular view-projection')
        m[col], m[piv] = m[piv], m[col]
        inv[col], inv[piv] = inv[piv], inv[col]
        pv = m[col][col]
        m[col] = [x / pv for x in m[col]]
        inv[col] = [x / pv for x in inv[col]]
        for r in range(4):
            if r != col and m[r][col] != 0.0:
                f = m[r][col]
                m[r] = [m[r][k] - f * m[col][k] for k in range(4)]
                inv[r] = [inv[r][k] - f * inv[col][k] for k in range(4)]
    return inv


def tri_key(a, b, c):
    return tuple(sorted((round(v[0] * 20), round(v[1] * 20), round(v[2] * 20)) for v in (a, b, c)))


def load_dump(path):
    cab = None
    recs = []
    cur = None
    for line in open(path):
        if line.startswith('CAB'):
            p = line.split()
            cab = [float(p[1]), float(p[2]), float(p[3])]
        elif line.startswith('R '):
            p = line.split()
            kv = dict(x.split('=') for x in p[8:] if '=' in x)
            cur = dict(id=int(p[1]), name=p[2], org=(float(p[3]), float(p[4]), float(p[5])),
                       slot=int(kv['mi']), tris=[])
            recs.append(cur)
        elif line.startswith('T ') and cur is not None:
            v = [float(x) for x in line.split()[1:10]]
            cur['tris'].append(((v[0], v[1], v[2]), (v[3], v[4], v[5]), (v[6], v[7], v[8])))
    return cab, recs


def load_probe(path):
    keep, dele = [], []
    for line in open(path):
        p = line.split()
        if not p:
            continue
        if p[0] == 'K':
            keep.append(dict(slot=int(p[1]), org=(float(p[2]), float(p[3]), float(p[4])),
                             dsc=int(p[5]), flags=int(p[6], 16)))
        elif p[0] == 'D':
            dele.append(dict(slot=int(p[1]), org=(float(p[2]), float(p[3]), float(p[4]))))
    return keep, dele


def draw_triangles(d, dd_root, vp_inv):
    """World-space triangles of one traced draw (see the module docstring)."""
    p = tf.parse_dd(os.path.join(dd_root, d['dd']))
    a2 = [a for a in p['attrs'] if a['idx'] == 2][0]
    vd = p['vdata']
    n = p['maxi'] + 1
    mvp = to_rows([fl(x) for x in d['uni']['uMVPMatrix']])
    if a2['type'] == 0x1406:                          # float positions: already world space
        pos = [struct.unpack_from('<3f', vd, a2['off'] + i * a2['stride']) for i in range(n)]
    elif a2['type'] == 0x1402:                        # short positions: model space under MVP = VP * M
        m = matmul(vp_inv, mvp)
        pos = []
        for i in range(n):
            x, y, z = struct.unpack_from('<3h', vd, a2['off'] + i * a2['stride'])
            w4 = apply(m, [x, y, z, 1.0])
            pos.append((w4[0] / w4[3], w4[1] / w4[3], w4[2] / w4[3]))
    else:
        return None
    ib = p['idx']
    if p['type'] == 0x1403:
        idx = struct.unpack('<%dH' % (len(ib) // 2), ib)
    elif p['type'] == 0x1405:
        idx = struct.unpack('<%dI' % (len(ib) // 4), ib)
    else:
        return None
    return [(pos[idx[t]], pos[idx[t + 1]], pos[idx[t + 2]]) for t in range(0, len(idx) - 2, 3)]


def vkey(v):
    return (round(v[0] * 20), round(v[1] * 20), round(v[2] * 20))


def camera_eye(vp):
    """The eye: rows 0, 1 and 3 of VP vanish at the camera centre (clip = (0, 0, b, 0) there)."""
    a = [[vp[0][0], vp[0][1], vp[0][2]], [vp[1][0], vp[1][1], vp[1][2]], [vp[3][0], vp[3][1], vp[3][2]]]
    rhs = [-vp[0][3], -vp[1][3], -vp[3][3]]

    def det3(m):
        return (m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1])
                - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
                + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]))

    d = det3(a)
    eye = []
    for c in range(3):
        m = [row[:] for row in a]
        for r in range(3):
            m[r][c] = rhs[r]
        eye.append(det3(m) / d)
    return eye


def facing(tri, eye):
    """Front-facing from the eye under GL's default (counter-clockwise = front) rule, for the order as stored."""
    a, b, c = tri
    u = [b[k] - a[k] for k in range(3)]
    v = [c[k] - a[k] for k in range(3)]
    n = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]
    cen = [(a[k] + b[k] + c[k]) / 3.0 for k in range(3)]
    return sum(n[k] * (eye[k] - cen[k]) for k in range(3)) > 0.0


def pixel_box(vp, r):
    """Screen bounding box (pixels, 1280x720) of a record's triangles, from the original's view-projection."""
    xs, ys = [], []
    for tri in r['tris']:
        for v in tri:
            c = apply(vp, [v[0], v[1], v[2], 1.0])
            if c[3] > 0.0:
                xs.append((c[0] / c[3] + 1.0) * 640.0)
                ys.append((1.0 - c[1] / c[3]) * 360.0)
    if not xs:
        return None
    return tuple(int(round(v)) for v in (min(xs), min(ys), max(xs), max(ys)))


def main():
    args = sys.argv[1:]
    if len(args) < 4:
        print(__doc__)
        return 2
    frame_path, dd_root, dump_path, probe_path = args[:4]
    out_path = args[args.index('--out') + 1] if '--out' in args else None

    frame = json.load(open(frame_path))
    draws = [d for d in frame if d.get('call') == 'glDrawElements' and d.get('dd')]
    float_draws = [d for d in draws if [a for a in tf.parse_dd(os.path.join(dd_root, d['dd']))['attrs']
                                        if a['idx'] == 2][0]['type'] == 0x1406]
    if not float_draws:
        print('no float-position draw to take the view-projection from')
        return 1
    vp = to_rows([fl(x) for x in float_draws[0]['uni']['uMVPMatrix']])
    spread = 0.0
    for d in float_draws[1:]:
        m2 = to_rows([fl(x) for x in d['uni']['uMVPMatrix']])
        spread = max(spread, max(abs(vp[r][c] - m2[r][c]) for r in range(4) for c in range(4)))
    vp_inv = inv4(vp)

    tri_index = defaultdict(list)
    draw_tris = 0
    for d in draws:
        tris = draw_triangles(d, dd_root, vp_inv)
        if tris is None:
            continue
        draw_tris += len(tris)
        for a, b, c in tris:
            tri_index[tri_key(a, b, c)].append(tuple(vkey(v) for v in (a, b, c)))

    cab, recs = load_dump(dump_path)
    keep, dele = load_probe(probe_path)
    by_slot = defaultdict(list)
    for r in recs:
        by_slot[r['slot']].append(r)

    def find(slot, org):
        for r in by_slot.get(slot, []):
            if all(abs(r['org'][k] - org[k]) < 0.002 for k in range(3)):
                return r
        return None

    matched = {}
    tris_hit = 0
    same_w = opp_w = both_w = 0
    wind_rec = {}
    for r in recs:
        hit = 0
        rs = ro = 0
        for a, b, c in r['tris']:
            cands = tri_index.get(tri_key(a, b, c))
            if not cands:
                continue
            hit += 1
            ka, kb, kc = vkey(a), vkey(b), vkey(c)
            has_same = has_opp = False
            for qa, qb, qc in cands:
                if (qa, qb, qc) in ((ka, kb, kc), (kb, kc, ka), (kc, ka, kb)):
                    has_same = True
                elif (qa, qb, qc) in ((ka, kc, kb), (kc, kb, ka), (kb, ka, kc)):
                    has_opp = True
            # the original may draw both codings of one triangle (authored front+back pairs): then both sides
            # are drawn in both orders and the winding cannot change what is visible
            if has_same and has_opp:
                both_w += 1
            elif has_same:
                same_w += 1
                rs += 1
            elif has_opp:
                opp_w += 1
                ro += 1
        if hit:
            matched[r['id']] = hit
            wind_rec[r['id']] = (rs, ro)
        tris_hit += hit
    dump_tris = sum(len(r['tris']) for r in recs)
    eye = camera_eye(vp)

    kept_ids = set()
    kept_nomesh = 0
    nomesh_list = []
    kept_dupes = 0
    seen = set()
    keep_flags = {}
    for k in keep:
        r = find(k['slot'], k['org'])
        if r is None:
            kept_nomesh += 1
            nomesh_list.append(k)
            continue
        if r['id'] in seen:
            kept_dupes += 1
        seen.add(r['id'])
        kept_ids.add(r['id'])
        keep_flags[r['id']] = k

    def in_view_and_gate(r, dsc):
        """Original camera: the record's triangles reach the 1280x720 window and the record origin passes okiLim."""
        o = apply(vp, [r['org'][0], r['org'][1], r['org'][2], 1.0])
        gate_lim = 210.0 if (dsc & 0x1fff) < 1001 else 300.0
        xv = o[0] / P00                       # clip x = P00 * x_view: sign-free
        gate = (xv * xv + o[3] * o[3]) <= gate_lim * gate_lim   # the engine tests x^2 + z^2: sign-free
        xs, ys = [], []
        for tri in r['tris']:
            for v in tri:
                c = apply(vp, [v[0], v[1], v[2], 1.0])
                if c[3] > 0.0:
                    xs.append(c[0] / c[3])
                    ys.append(c[1] / c[3])
        if not xs:
            return False, gate
        inside = min(xs) <= 1.0 and max(xs) >= -1.0 and min(ys) <= 1.0 and max(ys) >= -1.0
        return inside, gate

    missing, gate_miss, extra_view, extra_out = [], [], [], []
    for rid, hit in matched.items():
        if rid not in kept_ids:
            missing.append(rid)
        r = next(x for x in recs if x['id'] == rid)
        dsc = keep_flags[rid]['dsc'] if rid in keep_flags else 0
        _, gate = in_view_and_gate(r, dsc if rid in keep_flags else 0)
        if rid in kept_ids and not gate:
            gate_miss.append(rid)
    extra_back = []
    for rid in kept_ids:
        if rid in matched:
            continue
        r = next(x for x in recs if x['id'] == rid)
        view, gate = in_view_and_gate(r, keep_flags[rid]['dsc'])
        if view and gate:
            front = any(facing(t, eye) for t in r['tris'])
            (extra_view if front else extra_back).append(rid)
        else:
            extra_out.append(rid)

    deleted_hit = []
    for dl in dele:
        r = find(dl['slot'], dl['org'])
        if r is not None and r['id'] in matched:
            deleted_hit.append(r['id'])

    rec_by_id = {r['id']: r for r in recs}
    lines = []
    lines.append('camera: P11=%.5f P00=%.5f  VP spread over float draws=%.2e' % (P11, P00, spread))
    lines.append('pack records in dump: %d (triangles %d)' % (len(recs), dump_tris))
    lines.append('traced draws with dumps: %d, world triangles %d, pack triangles keyed onto them %d'
                 % (len(draws), draw_tris, tris_hit))
    lines.append('original drew (any triangle matched): %d records' % len(matched))
    drawn_view = 0
    for rid in matched:
        dsc_r = keep_flags[rid]['dsc'] if rid in keep_flags else 0
        if in_view_and_gate(rec_by_id[rid], dsc_r)[0]:
            drawn_view += 1
    lines.append('  of which on screen inside the distance gate: %d' % drawn_view)
    lines.append('clean room kept (K lines naming a dump record): %d unique records, %d duplicates, %d K lines without a dump record'
                 % (len(kept_ids), kept_dupes, kept_nomesh))
    lines.append('stage delete list: %d placements removed' % len(dele))
    lines.append('missing     (drawn by original, not kept):          %d' % len(missing))
    lines.append('gate_miss   (drawn by original, outside our gate):  %d' % len(gate_miss))
    lines.append('deleted_hit (deleted by us, drawn by original):     %d' % len(deleted_hit))
    lines.append('extra_view  (kept, not drawn, in view and gate):    %d' % len(extra_view))
    lines.append('extra_back  (kept, not drawn, in view and gate, back-facing only): %d' % len(extra_back))
    lines.append('extra_out   (kept, not drawn, out of view or gate): %d' % len(extra_out))
    lines.append('winding of matched triangles: one order only, same as the original %d, opposite %d; both orders drawn %d'
                 % (same_w, opp_w, both_w))
    for rid, (rs, ro) in sorted(wind_rec.items(), key=lambda kv: -kv[1][1])[:12]:
        if ro == 0:
            break
        r = rec_by_id[rid]
        lines.append('  OPPOSITE_WINDING id=%d %s slot=%d org=(%.2f,%.2f,%.2f) same=%d opposite=%d' % (
            rid, r['name'], r['slot'], *r['org'], rs, ro))
    for rid in sorted(missing)[:40]:
        r = rec_by_id[rid]
        lines.append('  MISSING id=%d %s slot=%d org=(%.2f,%.2f,%.2f) matched=%d' % (
            rid, r['name'], r['slot'], *r['org'], matched[rid]))
    for rid in sorted(gate_miss)[:20]:
        r = rec_by_id[rid]
        lines.append('  GATE_MISS id=%d %s slot=%d org=(%.2f,%.2f,%.2f) dsc=%d flags=%x' % (
            rid, r['name'], r['slot'], *r['org'], keep_flags[rid]['dsc'], keep_flags[rid]['flags']))
    for rid in sorted(extra_view)[:40]:
        r = rec_by_id[rid]
        lines.append('  EXTRA_VIEW id=%d %s slot=%d org=(%.2f,%.2f,%.2f) dsc=%d px_box=%s' % (
            rid, r['name'], r['slot'], *r['org'], keep_flags[rid]['dsc'], pixel_box(vp, r)))
    for k in nomesh_list[:20]:
        lines.append('  KEPT_NO_DUMP slot=%d org=(%.2f,%.2f,%.2f) dsc=%d flags=%x' % (
            k['slot'], *k['org'], k['dsc'], k['flags']))
    if '--wind-re' in args:
        import re
        wre = re.compile(args[args.index('--wind-re') + 1])
        for rid, (rs, ro) in sorted(wind_rec.items()):
            r = rec_by_id[rid]
            if wre.search(r['name']):
                lines.append('  WIND id=%d %s slot=%d org=(%.2f,%.2f,%.2f) same=%d opposite=%d' % (
                    rid, r['name'], r['slot'], *r['org'], rs, ro))
    text = '\n'.join(lines)
    print(text)
    if out_path:
        with open(out_path, 'w') as f:
            f.write(text + '\n')
    return 0


if __name__ == '__main__':
    sys.exit(main())
