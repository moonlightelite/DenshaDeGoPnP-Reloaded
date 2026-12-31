"""Hybrid tree against the ARM tree: how much of each rebuilt archive is byte-identical, by class (dev / validation tool; reads both trees).

    python3 tools/pc_assets/aar/supp_compare.py --hybrid OUT --arm ARM_DATA [--only CLASS ...] [--json FILE] [--jobs N] [--tol 12]

Per `*.aar` / `*.atx` file: byte-identical?  Per archive: entries in both / only in one / stored bytes identical; per atlas plane: 4 x 4 blocks
byte-identical (colour and alpha streams), and the TEXEL equivalence of the decode (mean absolute difference, rms, maximum, share of texels within
`--tol` levels).  The table is by coverage class (aar.section, aar.section_tex, aar.texture, aar.model, aar.bg, aar.effect, ui.atx).
"""

import argparse
import collections
import json
import multiprocessing
import os
import sys

import numpy as np

_HERE = os.path.dirname(os.path.abspath(__file__))
_TOOLS = os.path.dirname(_HERE)
if _TOOLS not in sys.path:
    sys.path.insert(0, _TOOLS)

import armtree  # noqa: E402
from aar import libaar, libetc, supp_merge as M  # noqa: E402


def _atx_stats(h, a, tol):
    out = {}
    try:
        ph, ah = M.Atx(h), M.Atx(a)
    except M.SuppError:
        return None
    if (ph.w, ph.h, ph.fourcc) != (ah.w, ah.h, ah.fourcc):
        return {'shape_mismatch': True}
    w, hh = ah.w, ah.h
    n = (w // 4) * (hh // 4)
    out['blocks'] = n * len(ah.streams)
    out['blocks_identical'] = 0
    tot_abs, tot_sq, cnt, within, mx = 0.0, 0.0, 0, 0, 0
    for i, (sp, sa) in enumerate(zip(ph.streams, ah.streams)):
        out['blocks_identical'] += int((M._blocks(sp, w, hh) == M._blocks(sa, w, hh)).all(axis=2).sum())
        ch = 3 if i == 0 else 1
        dp = np.frombuffer(libetc.decode_etc1(sp, w, hh, channels=ch), np.uint8).astype(np.int16)
        da = np.frombuffer(libetc.decode_etc1(sa, w, hh, channels=ch), np.uint8).astype(np.int16)
        d = np.abs(dp - da)
        tot_abs += float(d.sum())
        tot_sq += float((d.astype(np.int64) ** 2).sum())
        cnt += d.size
        within += int((d <= tol).sum())
        mx = max(mx, int(d.max()) if d.size else 0)
    out.update(texel_mean_abs=tot_abs / max(1, cnt), texel_rms=(tot_sq / max(1, cnt)) ** 0.5, texel_within=within / max(1, cnt), texel_max=mx)
    return out


def compare_file(args):
    rel, hyb_root, arm_root, tol = args
    hp, ap = os.path.join(hyb_root, rel), os.path.join(arm_root, rel)
    rec = {'file': rel, 'class': armtree.arm_class(rel)}
    if not os.path.isfile(hp):
        rec['missing'] = True
        return rec
    with open(hp, 'rb') as f:
        h = f.read()
    with open(ap, 'rb') as f:
        a = f.read()
    rec['identical'] = h == a
    rec['size'] = (len(h), len(a))
    if rel.endswith('.atx'):
        try:
            import allz
            hb = allz.decompress(h) if allz.is_allz(h) else h
            ab = allz.decompress(a) if allz.is_allz(a) else a
            rec['body_identical'] = hb == ab
        except Exception:      # noqa: BLE001
            pass
        return rec
    try:
        ha, aa = libaar.parse_aar(h), libaar.parse_aar(a)
    except Exception as e:      # noqa: BLE001
        rec['error'] = str(e)
        return rec
    he, ae = {e.id: e for e in ha.entries}, {e.id: e for e in aa.entries}
    rec['entries'] = {'arm': len(ae), 'hybrid': len(he), 'both': len(set(he) & set(ae)), 'only_arm': len(set(ae) - set(he)), 'only_hybrid': len(set(he) - set(ae)),
                      'identical': sum(1 for i in ae if i in he and he[i].stored == ae[i].stored),
                      'names_equal': sum(1 for i in ae if i in he and he[i].name == ae[i].name)}
    ext = collections.Counter()
    for i in ae:
        k = ae[i].name.rsplit('.', 1)[-1]
        ext[k] += 1
        if i in he and he[i].stored == ae[i].stored:
            ext[k + ':identical'] += 1
    rec['by_ext'] = dict(ext)
    if any(e.name.endswith('.atx') for e in aa.entries):
        planes = []
        for i, e in ae.items():
            if e.name.endswith('.atx') and i in he:
                s = _atx_stats(he[i].data, e.data, tol)
                if s:
                    planes.append(s)
        if planes:
            rec['atx'] = {k: sum(p.get(k, 0) for p in planes) for k in ('blocks', 'blocks_identical')}
            tw = sum(p.get('blocks', 0) for p in planes) or 1
            for k in ('texel_mean_abs', 'texel_rms', 'texel_within'):
                rec['atx'][k] = sum(p.get(k, 0) * p.get('blocks', 0) for p in planes) / tw
            rec['atx']['texel_max'] = max(p.get('texel_max', 0) for p in planes)
    return rec


def summarize(rows):
    by = collections.OrderedDict()
    for r in rows:
        c = by.setdefault(r['class'], collections.Counter())
        c['files'] += 1
        c['identical'] += bool(r.get('identical'))
        c['missing'] += bool(r.get('missing'))
        e = r.get('entries')
        if e:
            for k in ('arm', 'both', 'identical', 'only_arm', 'only_hybrid'):
                c['entries ' + k] += e[k]
        a = r.get('atx')
        if a:
            c['blocks'] += a['blocks']
            c['blocks identical'] += a['blocks_identical']
            c['texel_n'] += a['blocks']
            for k in ('texel_mean_abs', 'texel_rms', 'texel_within'):
                c[k] += a[k] * a['blocks']
            c['texel_max'] = max(c['texel_max'], a['texel_max'])
    return by


def format_table(by):
    lines = ['%-16s %5s %9s | %8s %8s %9s | %10s %10s %7s | %9s %8s %10s' % (
        'class', 'files', 'identical', 'entries', 'in both', 'identical', 'blocks', 'identical', 'share', 'mean|d|', 'rms', 'within tol')]
    for k, c in by.items():
        sh = 100.0 * c['blocks identical'] / c['blocks'] if c['blocks'] else 0
        n = c['texel_n'] or 1
        lines.append('%-16s %5d %9d | %8d %8d %9d | %10d %10d %6.1f%% | %9.2f %8.2f %9.1f%%' % (
            k, c['files'], c['identical'], c['entries arm'], c['entries both'], c['entries identical'], c['blocks'], c['blocks identical'], sh,
            c['texel_mean_abs'] / n, c['texel_rms'] / n, 100.0 * c['texel_within'] / n))
    return '\n'.join(lines)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--hybrid', required=True)
    ap.add_argument('--arm', required=True)
    ap.add_argument('--only', nargs='*', default=[])
    ap.add_argument('--json')
    ap.add_argument('--jobs', type=int, default=2)
    ap.add_argument('--tol', type=int, default=12)
    a = ap.parse_args(argv)
    names = sorted(f for f in os.listdir(a.arm) if f.endswith(('.aar', '.atx')))
    if a.only:
        names = [n for n in names if any(armtree.arm_class(n) == o or armtree.arm_class(n).startswith(o + '.') for o in a.only)]
    work = [(n, a.hybrid, a.arm, a.tol) for n in names]
    if a.jobs > 1:
        with multiprocessing.get_context('fork').Pool(a.jobs) as pool:
            rows = pool.map(compare_file, work, chunksize=2)
    else:
        rows = [compare_file(w) for w in work]
    by = summarize(rows)
    print(format_table(by))
    tot = collections.Counter()
    for c in by.values():
        tot['files'] += c['files']
        tot['identical'] += c['identical']
    print('files %d, byte-identical %d' % (tot['files'], tot['identical']))
    if a.json:
        with open(a.json, 'w') as f:
            json.dump({'rows': rows, 'by_class': {k: dict(v) for k, v in by.items()}}, f, indent=1, sort_keys=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
