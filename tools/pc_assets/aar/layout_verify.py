"""Dev-time check of the PC-derived layout (`layout_pc`) against the ARM atlases' placement maps (module P).

    python3 aar/layout_verify.py cars   --pc-tree PC --placement ARM_PLACEMENT_DIR [--only Chu02_2 ...]
    python3 aar/layout_verify.py maps   --pc-tree PC --placement ARM_PLACEMENT_DIR --layout GENERATED_DIR
    python3 aar/layout_verify.py rule   --placement ARM_PLACEMENT_DIR
    python3 aar/layout_verify.py oracle --pc-tree PC --placement ARM_PLACEMENT_DIR

`cars` / `maps` compare the generated blocks with the blocks module B measured on the ARM atlases (status confirmed / confirmed_loose only: the
images whose position is known): block SIZE equal (lattice rule), POSITION equal (size and x, y equal = "placed exactly"), plane height / format
equal per archive, and archives whose every measured block is placed exactly.  `rule` validates the PACKER alone on the ARM's own rectangle lists:
every rectangle of an atlas is placed by the bottom-left MaxRects rule given the observed positions of all rectangles placed before it (so a
wrong size or a missing rectangle cannot cascade) and counted when the rule puts it where the ARM has it.  Nothing is written.
"""

import collections
import glob
import json
import os
import sys

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(_HERE))


def _arm_cars(placement, only=None):
    out = []
    for p in sorted(glob.glob(os.path.join(placement, '*TexD.json'))):
        sec = os.path.basename(p)[:-9]
        if not only or sec in only:
            out.append((sec, json.load(open(p))))
    return out


def verify_cars(pc_tree, placement, only=None, log=print):
    from aar import layout_pc as L
    tot = collections.Counter()
    for sec, arm in _arm_cars(placement, only):
        day, _night = L.car_layout(pc_tree, sec)
        by_ref = {}
        for im in day['images']:
            for r in im['refs']:
                by_ref[int(r.rsplit('#', 1)[1])] = im['id']
        blk = {t['image']: t for t in day['textures']}
        n = size_ok = pos_ok = 0
        for t in arm['textures']:
            if t['status'] not in ('confirmed', 'confirmed_loose'):
                continue
            m = blk.get(by_ref.get(t['pc_index']))
            n += 1
            if m is None or (m['w'], m['h']) != (t['w'], t['h']):
                continue
            size_ok += 1
            pos_ok += (m['x'], m['y']) == (t['x'], t['y'])
        h_ok = day['planes'][0]['height'] == arm['planes'][0]['height']
        f_ok = day['planes'][0]['format'] == arm['planes'][0]['format']
        complete = pos_ok == n and h_ok and len(day['textures']) == len({(t['x'], t['y'], t['w'], t['h']) for t in arm['textures']}) and not arm['unplaced']
        tot.update(archives=1, blocks=n, size=size_ok, pos=pos_ok, height=h_ok, fmt=f_ok, all_pos=pos_ok == n, whole=complete)
        log('%-9s measured %3d  size equal %3d  placed exactly %3d  height %s  format %s%s' % (
            sec, n, size_ok, pos_ok, 'ok' if h_ok else 'DIFF', 'ok' if f_ok else 'DIFF', '  WHOLE ARCHIVE' if complete else ''))
    log('cars: %(archives)d archives, %(blocks)d measured blocks: size equal %(size)d (%(sp).1f %%), placed exactly %(pos)d (%(pp).1f %%); plane height '
        'equal %(height)d, format equal %(fmt)d, every measured block exact %(all_pos)d, whole archive (also no extra / missing block) %(whole)d' %
        dict(tot, sp=100.0 * tot['size'] / max(1, tot['blocks']), pp=100.0 * tot['pos'] / max(1, tot['blocks'])))
    return tot


def oracle_sizes(pc_tree, placement, log=print):
    """Upper bound of the car layout from the PC data: the block size of every measured block comes from module B's map (the ARM's own size), the
    unmeasured images keep the rule's size, the packer runs from scratch -> how many blocks / archives are then placed exactly (the loss that remains
    is crops, baked composites and unmatched images: rectangles that exist only in the ARM tool's lists)."""
    from aar import layout_pc as L
    tot = collections.Counter()
    for sec, arm in _arm_cars(placement):
        _rel, blocks = L.car_blocks(pc_tree, sec)
        meas = {}
        for t in arm['textures']:
            if t['status'] in ('confirmed', 'confirmed_loose'):
                meas.setdefault(t['pc_index'], t)
        for b in blocks:
            for i in b['idxs']:
                if i in meas:
                    b['w'], b['h'] = meas[i]['w'], meas[i]['h']
                    break
        placed, height = L.pack_blocks(blocks)
        n = ok = 0
        for b, p in zip(blocks, placed):
            t = next((meas[i] for i in b['idxs'] if i in meas), None)
            if t:
                n += 1
                ok += (t['x'], t['y'], t['w'], t['h']) == (p.x, p.y, b['w'], b['h'])
        h_ok = height == arm['planes'][0]['height']
        tot.update(archives=1, blocks=n, ok=ok, height=h_ok, exact=(ok == n and h_ok))
    log('oracle sizes: %(ok)d of %(blocks)d measured blocks placed exactly (%(p).1f %%), plane height equal %(height)d of %(archives)d, archives exact %(exact)d' %
        dict(tot, p=100.0 * tot['ok'] / max(1, tot['blocks'])))
    return tot


def verify_maps(pc_tree, placement, layout, lines=None, log=print):
    from aar import layout_pc as L
    tot = collections.Counter()
    for line in L.MAP_LINES:
        if lines and line not in lines:
            continue
        mine = {}
        for p in sorted(glob.glob(os.path.join(layout, '%sTextureD[0-9].json' % line))):
            d = json.load(open(p))
            for t in d['textures']:
                for im in d['images']:
                    if im['id'] == t['image']:
                        for r in im['refs']:
                            mine.setdefault(r, t)
        arm_planes = []
        n = size_ok = pos_ok = plane_ok = 0
        for p in sorted(glob.glob(os.path.join(placement, '%sTextureD[0-9].json' % line))):
            d = json.load(open(p))
            arm_planes.append((d['planes'][0]['format'], d['planes'][0]['height']))
            refs = {im['id']: im['refs'] for im in d['images']}
            for t in d['textures']:
                if t['status'] not in ('confirmed', 'confirmed_loose'):
                    continue
                m = next((mine[r] for r in refs[t['image']] if r in mine), None)
                n += 1
                if m is None or (m['w'], m['h']) != (t['w'], t['h']):
                    continue
                size_ok += 1
                plane_ok += m['line_plane'] == t['line_plane']
                pos_ok += (m['line_plane'], m['x'], m['y']) == (t['line_plane'], t['x'], t['y'])
        my_planes = []
        for p in sorted(glob.glob(os.path.join(layout, '%sTextureD[0-9].json' % line))):
            d = json.load(open(p))
            if not d.get('stand_in'):
                my_planes.append((d['planes'][0]['format'], d['planes'][0]['height']))
        tot.update(blocks=n, size=size_ok, plane=plane_ok, pos=pos_ok)
        log('%-10s measured blocks %5d  size equal %5d (%.1f %%)  same plane %5d  placed exactly %4d (%.2f %%)\n           planes ARM %s\n           planes PC  %s' % (
            line, n, size_ok, 100.0 * size_ok / max(1, n), plane_ok, pos_ok, 100.0 * pos_ok / max(1, n), arm_planes, my_planes))
    return tot


def rule_resync(placement, log=print, all_status=False):
    """The bottom-left MaxRects rule on the ARM's own rectangle lists (car atlases, day variant), the state following the observed placement"""
    from aar.libpack import MaxRects
    n = ok = 0
    per = []
    for sec, d in _arm_cars(placement):
        W = d['planes'][0]['width']
        seen = {}
        for t in d['textures']:
            g = t['gutter']
            k = (t['x'] - g, t['y'] - g, t['w'] + 2 * g, t['h'] + 2 * g)
            if (all_status or t['status'] in ('confirmed', 'confirmed_loose')) and k not in seen:
                seen[k] = t['pc_index']
            elif k in seen:
                seen[k] = min(seen[k], t['pc_index'])
        items = sorted(((x, y, w, h, i) for (x, y, w, h), i in seen.items()), key=lambda r: (-r[3], -r[2], r[4]))
        mr = MaxRects(W, 1 << 14)
        a = 0
        for (x, y, w, h, i) in items:
            a += mr.find_bl(w, h) == (x, y)
            mr.place(x, y, w, h)
        n += len(items)
        ok += a
        per.append((sec, a, len(items)))
    log('rule on the ARM rectangle lists (%s blocks, day atlases, resynchronised after every rectangle): %d of %d placed exactly where the rule puts '
        'them (%.1f %%); archives fully explained %d of %d' % ('all' if all_status else 'confirmed', ok, n, 100.0 * ok / max(1, n), sum(1 for _, a, m in per if a == m), len(per)))
    return per


def main(argv=None):
    import argparse
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('what', choices=['cars', 'maps', 'rule', 'oracle'])
    ap.add_argument('--pc-tree')
    ap.add_argument('--placement', required=True, help='the ARM-derived placement maps (module B), dev-time oracle')
    ap.add_argument('--layout', help='maps: the generated layout directory (`layout_pc.py --out`)')
    ap.add_argument('--only', nargs='*')
    ap.add_argument('--all-statuses', action='store_true', help='rule: use every record (the completed maps of agent C2 carry the flat / uvfit blocks too)')
    a = ap.parse_args(argv)
    if a.what == 'cars':
        verify_cars(a.pc_tree, a.placement, a.only)
    elif a.what == 'maps':
        verify_maps(a.pc_tree, a.placement, a.layout, a.only)
    elif a.what == 'oracle':
        oracle_sizes(a.pc_tree, a.placement)
    else:
        rule_resync(a.placement, all_status=a.all_statuses)
    return 0


if __name__ == '__main__':
    sys.exit(main())
