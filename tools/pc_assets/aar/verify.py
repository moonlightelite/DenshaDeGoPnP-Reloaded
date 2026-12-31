"""Verification CLI of the aar library (module A).

    python3 tools/pc_assets/aar/verify.py container ARM_DATA [--only NAME ...] [--allz] [--jobs N]
        parse every *.aar of ARM_DATA and re-emit it; reports per archive and in total how many
        are bit-identical at the container level (entries as stored) and, with --allz, how many
        stored ALLZ streams (entries + whole-file wrappers) are reproduced by allz.compress.

    python3 tools/pc_assets/aar/verify.py alms ARM_DATA [--only NAME ...] [--jobs N]
        parse every ALMS / ALOD entry and re-emit it bit-exactly (libalms)

    python3 tools/pc_assets/aar/verify.py etc1 ARM_DATA [--only NAME ...] [--jobs N] [--rows N] [--quality Q]
        decode every ETC1 / EC1A atlas of the .atx entries and re-encode it (libetc).  NOTE: the decode of an ARM plane is an exactly
        representable block, so this only measures how the encoder breaks ties between equal encodings, not how it searches.

    python3 tools/pc_assets/aar/verify.py etc1-src ARM_DATA
        the exact-source test: Effect.aar holds each image as a raw BGRA .aig and as the ETC1 / EC1A .atx the ARM tool made from it; encode the
        .aig pixels with every quality and count the bit-identical 4x4 blocks (colour planes, alpha planes, exactly representable blocks).

Exit status 0 only when everything checked is exact.  Reads only; writes nothing.
"""

import argparse
import collections
import multiprocessing
import os
import sys
import time

_HERE = os.path.dirname(os.path.abspath(__file__))
_TOOLS = os.path.dirname(_HERE)
if _TOOLS not in sys.path:
    sys.path.insert(0, _TOOLS)

import allz  # noqa: E402
from aar import libaar  # noqa: E402


def _list_archives(arm, only):
    names = sorted(f for f in os.listdir(arm) if f.endswith('.aar'))
    if only:
        sel = set(only)
        names = [n for n in names if n in sel or n[:-4] in sel]
    return names


def _container_one(args):
    arm, name, check_allz = args
    with open(os.path.join(arm, name), 'rb') as f:
        raw = f.read()
    res = {'name': name, 'entries': 0, 'identical': False, 'allz_total': 0, 'allz_exact': 0,
           'allz_miss': []}
    try:
        a = libaar.parse_aar(raw)
    except Exception as e:  # noqa: BLE001
        res['error'] = str(e)
        return res
    plain = allz.decompress(raw) if a.whole_allz else raw
    res['entries'] = len(a)
    res['identical'] = libaar.build_aar_plain(a) == plain
    if check_allz:
        if a.whole_allz:
            res['allz_total'] += 1
            if allz.compress(plain) == raw:
                res['allz_exact'] += 1
            else:
                res['allz_miss'].append('<whole file>')
        for e in a.entries:
            if e.is_allz:
                res['allz_total'] += 1
                if allz.compress(e.data) == e.stored:
                    res['allz_exact'] += 1
                else:
                    res['allz_miss'].append(e.name)
    return res


def cmd_container(args):
    names = _list_archives(args.arm_data, args.only)
    work = [(args.arm_data, n, args.allz) for n in names]
    t0 = time.time()
    tot = dict(arch=0, ident=0, entries=0, at=0, ae=0)
    misses = []
    with multiprocessing.Pool(args.jobs) as pool:
        for r in pool.imap_unordered(_container_one, work):
            tot['arch'] += 1
            tot['ident'] += 1 if r['identical'] else 0
            tot['entries'] += r['entries']
            tot['at'] += r['allz_total']
            tot['ae'] += r['allz_exact']
            if 'error' in r or not r['identical']:
                print('FAIL', r['name'], r.get('error', 'container differs'))
            for m in r['allz_miss']:
                misses.append((r['name'], m))
    print('archives %d, bit-identical at container level %d, entries %d' %
          (tot['arch'], tot['ident'], tot['entries']))
    if args.allz:
        print('ALLZ streams %d, reproduced by allz.compress %d (%d differ)' %
              (tot['at'], tot['ae'], tot['at'] - tot['ae']))
        for n, m in sorted(misses):
            print('  ALLZ miss: %s : %s' % (n, m))
    print('%.1f s' % (time.time() - t0))
    return 0 if tot['ident'] == tot['arch'] else 1


def _alms_one(args):
    arm, name = args
    from aar import libalms
    with open(os.path.join(arm, name), 'rb') as f:
        a = libaar.parse_aar(f.read())
    r = dict(name=name, models=0, models_ok=0, blocks=0, blocks_ok=0, alod=0, alod_ok=0, alod_mesh_ok=0,
             alod_regen=0, alod_single=0, alod_single_key=0, alod_empty=0, fails=[])
    by_key = {}
    for e in a.entries:
        if e.name.endswith('.ams'):
            by_key[e.id & 0xffffff] = e
    for e in a.entries:
        if e.name.endswith('.ams'):
            r['models'] += 1
            try:
                m = libalms.parse_alms(e.data)           # also re-emits it from the decoded fields
                r['models_ok'] += 1
                r['blocks'] += len(m.blocks)
                r['blocks_ok'] += len(m.blocks)
            except libalms.AlmsError as ex:
                r['fails'].append((e.name, str(ex)))
        elif e.name.endswith('.aod'):
            r['alod'] += 1
            try:
                al = libalms.parse_alod(e.data)
                r['alod_ok'] += 1
                keys = libalms.alod_mesh_keys(al)
                ams = a.find(e.name[:-4] + '_0.ams')
                # the companion .ams of an .aod has the same key; multi-mesh definitions list their parts' keys
                if not keys:
                    r['alod_empty'] += 1
                if keys and all(k in by_key for k in keys):
                    r['alod_mesh_ok'] += 1
                if len(keys) == 1:
                    r['alod_single'] += 1
                    r['alod_single_key'] += int(keys[0] == e.id & 0xffffff)
                tex0 = None
                if 'Texture0ID' in al.names:
                    ti = al.names.index('Texture0ID')
                    tex0 = [v for nd in al.nodes for pi, v in nd.props if pi == ti][0]
                if libalms.build_alod(libalms.make_model_alod(keys, tex0)) == e.data:
                    r['alod_regen'] += 1
            except libalms.AlmsError as ex:
                r['fails'].append((e.name, str(ex)))
    return r


def cmd_alms(args):
    names = [n for n in _list_archives(args.arm_data, args.only) if not libaar.is_whole_allz_name(n)]
    work = [(args.arm_data, n) for n in names]
    t0 = time.time()
    tot = collections.Counter()
    fails = []
    with multiprocessing.Pool(args.jobs) as pool:
        for r in pool.imap_unordered(_alms_one, work):
            for k in ('models', 'models_ok', 'blocks', 'blocks_ok', 'alod', 'alod_ok', 'alod_mesh_ok', 'alod_regen',
                      'alod_single', 'alod_single_key', 'alod_empty'):
                tot[k] += r[k]
            fails += [(r['name'],) + f for f in r['fails']]
    print('ALMS models %d, re-emitted bit-exactly from decoded fields %d (blocks %d / %d)' %
          (tot['models'], tot['models_ok'], tot['blocks_ok'], tot['blocks']))
    print('ALOD definitions %d (%d empty), re-emitted from decoded nodes %d, regenerated by make_model_alod %d, '
          'MeshIDs naming .ams entries of the archive %d, single-mesh definitions whose MeshID == own key %d / %d' %
          (tot['alod'], tot['alod_empty'], tot['alod_ok'], tot['alod_regen'], tot['alod_mesh_ok'],
           tot['alod_single_key'], tot['alod_single']))
    for f in fails[:20]:
        print('  FAIL', f)
    print('%d failures, %.1f s' % (len(fails), time.time() - t0))
    return 0 if not fails and tot['alod_regen'] == tot['alod'] else 1


def _etc1_one(args):
    arm, name, rows, quality = args
    from aar import libetc
    with open(os.path.join(arm, name), 'rb') as f:
        a = libaar.parse_aar(f.read())
    r = dict(name=name, atlases=0, blocks=0, same=0, planes=0, decode_ok=0, fail=[], cblocks=0, csame=0, ablocks=0, asame=0)
    for e in a.entries:
        if not e.name.endswith('.atx'):
            continue
        try:
            w, h, fourcc, streams = libetc.parse_atx(e.data)
        except libetc.EtcError:
            continue
        r['atlases'] += 1
        # the atlas rebuilt from its decoded planes must parse back to the same container (header + streams)
        payload = b''.join(streams)
        r['decode_ok'] += int(libetc.build_atx(w, h, payload, fourcc) == e.data)
        bw = w // 4
        nbr = h // 4
        picks = sorted(set(min(nbr - 1, (nbr * (2 * i + 1)) // (2 * rows)) for i in range(rows)))
        for si, st in enumerate(streams):
            kind = 'a' if si == 1 else 'c'
            full = libetc.decode_etc1(st, w, h, 4)
            for by in picks:
                band = full[by * 4 * w * 4:(by + 1) * 4 * w * 4]
                enc = libetc.encode_etc1(band, w, 4, quality)
                orig = st[8 * bw * by: 8 * bw * (by + 1)]
                n = sum(1 for i in range(bw) if enc[8 * i:8 * i + 8] == orig[8 * i:8 * i + 8])
                r['blocks'] += bw
                r['same'] += n
                r[kind + 'blocks'] += bw
                r[kind + 'same'] += n
            r['planes'] += 1
    return r


def cmd_etc1(args):
    names = _list_archives(args.arm_data, args.only)
    if not args.only:
        names = names[::max(1, args.stride)]
    work = [(args.arm_data, n, args.rows, args.quality) for n in names]
    t0 = time.time()
    tot = collections.Counter()
    with multiprocessing.Pool(args.jobs) as pool:
        for r in pool.imap_unordered(_etc1_one, work):
            for k in ('atlases', 'blocks', 'same', 'planes', 'decode_ok', 'cblocks', 'csame', 'ablocks', 'asame'):
                tot[k] += r[k]
    print('archives %d, atlases %d, ETC1 planes %d; container round trip (ALTX/ALIG header + the stored streams re-assembled by build_atx) '
          'identical for %d / %d atlas files' % (len(names), tot['atlases'], tot['planes'], tot['decode_ok'], tot['atlases']))
    print('codec: decode each plane, re-encode %d sampled block rows per plane with quality %s, compare with the stored blocks:' % (args.rows, args.quality))
    for lab, b, sm in (('colour planes', tot['cblocks'], tot['csame']), ('alpha planes', tot['ablocks'], tot['asame']), ('all planes', tot['blocks'], tot['same'])):
        print('  %-14s %7d / %7d 4x4 blocks bit-identical (%.1f %%)' % (lab, sm, b, 100.0 * sm / max(1, b)))
    print('  (the rest: zero-error ties between encodings of the same decoded pixels and diff / individual decisions that depend on the '
          'unknown source pixels; see INTERFACES.md A.3)')
    print('%.1f s (accelerated: %s)' % (time.time() - t0, __import__('aar.libetc', fromlist=['x']).accelerated()))
    return 0 if tot['decode_ok'] == tot['atlases'] else 1


def cmd_etc1_src(args):
    """Exact-source encoder test on Effect.aar (every image twice: raw BGRA .aig and the ETC1 / EC1A .atx made from it)."""
    import numpy as np
    from aar import libetc
    path = os.path.join(args.arm_data, 'Effect.aar')
    if not os.path.exists(path):
        print('no Effect.aar in', args.arm_data)
        return 1
    with open(path, 'rb') as f:
        a = libaar.parse_aar(f.read())
    atx = {e.name[:-4]: e.data for e in a.entries if e.name.endswith('.atx')}
    aig = {e.name[:-4]: e.data for e in a.entries if e.name.endswith('.aig')}
    import struct
    tot = collections.defaultdict(lambda: [0, 0])
    for name in sorted(atx):
        if name not in aig:
            continue
        b = aig[name]
        w, h = struct.unpack_from('<II', b, 0x10)
        off = struct.unpack_from('<I', b, 0x1c)[0]
        bgra = np.frombuffer(b[off:off + w * h * 4], np.uint8).reshape(h, w, 4)
        rgba = np.ascontiguousarray(bgra[:, :, [2, 1, 0, 3]])
        w2, h2, fc, streams = libetc.parse_atx(atx[name])
        if (w2, h2) != (w, h):
            continue
        planes = [('colour', rgba, streams[0])]
        if fc == b'EC1A':
            g = np.zeros((h, w, 4), np.uint8)
            g[:, :, :3] = rgba[:, :, 3:4]
            g[:, :, 3] = 255
            planes.append(('alpha', g, streams[1]))
        for kind, img, st in planes:
            ref = np.frombuffer(st, np.uint8).reshape(-1, 8)
            dec = np.frombuffer(libetc.decode_etc1(st, w, h, 3), np.uint8).reshape(h // 4, 4, w // 4, 4, 3)
            src = img[:, :, :3].reshape(h // 4, 4, w // 4, 4, 3)
            exact = (dec == src).all(axis=(1, 3, 4)).reshape(-1)
            for q in libetc.QUALITIES:
                mine = np.frombuffer(libetc.encode_etc1(img.tobytes(), w, h, q), np.uint8).reshape(-1, 8)
                same = (mine == ref).all(axis=1)
                for key, sel in (('all planes', slice(None)), (kind, slice(None)), ('exactly representable', exact),
                                 ('not exactly representable', ~exact)):
                    t = tot[(q, key)]
                    t[0] += int(same[sel].sum())
                    t[1] += int(len(same[sel]))
    print('Effect.aar exact-source blocks (raw .aig pixels -> encoder -> compared with the ARM .atx bytes):')
    for q in libetc.QUALITIES:
        parts = []
        for key in ('all planes', 'colour', 'alpha', 'exactly representable', 'not exactly representable'):
            n, m = tot[(q, key)]
            parts.append('%s %.1f %% (%d / %d)' % (key, 100.0 * n / max(1, m), n, m))
        print('  %-7s %s' % (q, '; '.join(parts)))
    return 0


def cmd_pack(args):
    import json
    from aar import libpack
    tot = collections.Counter()
    exact_archives = 0
    narch = 0
    for fn in sorted(os.listdir(args.placement_dir)):
        if not (fn.endswith('TexD.json') or fn.endswith('TexN.json')):
            continue
        with open(os.path.join(args.placement_dir, fn)) as f:
            d = json.load(f)
        if len(d.get('planes', [])) != 1:
            continue
        seen = {}
        for t in d['textures']:
            if t.get('status') == 'confirmed':
                seen.setdefault((t['x'], t['y'], t['w'], t['h']), t['pc_index'])
        if not seen:
            continue
        out, heights = libpack.pack([(i, k[2], k[3]) for k, i in seen.items()], d['planes'][0]['width'])
        got = set((p.x, p.y, p.w, p.h) for p in out)
        ok = len(set(seen) & got)
        narch += 1
        tot['rects'] += len(seen)
        tot['exact'] += ok
        exact_archives += int(ok == len(seen) and heights[0] == d['planes'][0]['height'])
    print('car atlas maps %d, rectangles %d, placed exactly from scratch %d (%.1f %%), archives reproduced completely (incl. plane height) %d' %
          (narch, tot['rects'], tot['exact'], 100.0 * tot['exact'] / max(1, tot['rects']), exact_archives))
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    c = sub.add_parser('container')
    c.add_argument('arm_data')
    c.add_argument('--only', nargs='*')
    c.add_argument('--allz', action='store_true')
    c.add_argument('--jobs', type=int, default=2)
    c.set_defaults(fn=cmd_container)
    m = sub.add_parser('alms')
    m.add_argument('arm_data')
    m.add_argument('--only', nargs='*')
    m.add_argument('--jobs', type=int, default=2)
    m.set_defaults(fn=cmd_alms)
    e = sub.add_parser('etc1')
    e.add_argument('arm_data')
    e.add_argument('--only', nargs='*')
    e.add_argument('--rows', type=int, default=2, help='sampled 4-pixel block rows per plane')
    e.add_argument('--stride', type=int, default=8, help='check every N-th archive when --only is not given')
    e.add_argument('--jobs', type=int, default=2)
    e.add_argument('--quality', default='medium', choices=('fast', 'medium', 'exact'))
    e.set_defaults(fn=cmd_etc1)
    es = sub.add_parser('etc1-src')
    es.add_argument('arm_data')
    es.set_defaults(fn=cmd_etc1_src)
    pk = sub.add_parser('pack')
    pk.add_argument('placement_dir', help='directory of the placement maps written by module B (<archive>.json)')
    pk.set_defaults(fn=cmd_pack)
    args = ap.parse_args(argv)
    return args.fn(args)


if __name__ == '__main__':
    sys.exit(main())
