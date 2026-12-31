"""Command line of module B (textures): placement maps, plane composition and verification.

    python3 tools/pc_assets/aar/textures_cli.py place-cars   --pc-tree PC --arm-data ARM --out DIR [--only Chu02_2TexD.aar ...]
    python3 tools/pc_assets/aar/textures_cli.py place-lines  --pc-tree PC --arm-data ARM --out DIR [--only YamanoteATextureD ...]
    python3 tools/pc_assets/aar/textures_cli.py place-singles --pc-tree PC --arm-data ARM --out DIR
    python3 tools/pc_assets/aar/textures_cli.py verify       --pc-tree PC --arm-data ARM --placement DIR [--only ARCHIVE ...] [--encode]
    python3 tools/pc_assets/aar/textures_cli.py fix-phases   --pc-tree PC --arm-data ARM --placement DIR [--only ARCHIVE ...]
    python3 tools/pc_assets/aar/textures_cli.py build        --pc-tree PC --placement DIR --out DIR [--arm-data ARM] [--only ARCHIVE ...] [--quality fast|medium]
    python3 tools/pc_assets/aar/textures_cli.py report       --placement DIR

The `place-*` commands read the ARM Data as an ORACLE (development time) and write the placement maps
(JSON, metadata only; keep them out of git).  `verify` composes every plane of the named archives from the
PC textures and the placement map and prints, per archive, how it compares with the ARM plane: composite rms,
the fraction of texels within a tolerance, uncovered non-black texels and, with --encode, the same numbers
after the reference ETC1/EC1A encoder (decode(encode(composite)) against the ARM decode).  numpy + scipy.
"""

import argparse
import glob
import json
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))


from aar import textures_build as bd  # noqa: E402
from aar import textures_etc1 as e1  # noqa: E402
from aar import textures_oracle as orc  # noqa: E402
from aar import textures_place as pl  # noqa: E402


def _dump(obj, path):
    with open(path, 'w') as f:
        json.dump(obj, f, indent=1)


def cmd_place_cars(a):
    os.makedirs(a.out, exist_ok=True)
    secs = sorted(os.path.basename(p)[:-4] for p in glob.glob(os.path.join(a.pc_tree, 'cddata', 'trm', '*.dat')))
    for sec in secs:
        for night in (False, True):
            arch = '%sTex%s.aar' % (sec, 'N' if night else 'D')
            if a.only and arch not in a.only:
                continue
            t = time.time()
            d = pl.place_archive(a.arm_data, arch, pl.car_sources(a.pc_tree, sec, night))
            _dump(d, os.path.join(a.out, arch[:-4] + '.json'))
            print('%s: %d images, %d blocks, %d unplaced (%.1fs)' % (arch, len(d['images']), len(d['textures']),
                                                                  len(d['unplaced']), time.time() - t), flush=True)


def cmd_place_lines(a):
    os.makedirs(a.out, exist_ok=True)
    # OsakaTextureD.aar (never referenced by the original): six planes in one archive, an older layout of the
    # Osaka day textures; addressed as `--only OsakaTextureD.aar`
    if a.only and 'OsakaTextureD.aar' in a.only:
        t = time.time()
        ck = os.path.join(a.out, '.stage1_OsakaTextureD_old.json')

        def prog(n, tot, _t=t):
            if n % 100 == 0:
                print('  OsakaTextureD.aar %d/%d images (%.0fs)' % (n, tot, time.time() - _t), flush=True)
        d = pl.place_archive(a.arm_data, 'OsakaTextureD.aar', pl.map_sources(a.pc_tree, 'Osaka', 'D'), progress=prog,
                             checkpoint=ck, part=a.part, escalate='first')
        if d is None:
            print('OsakaTextureD.aar: slice %d/%d of the image search written (%.0fs)' % (a.part[0], a.part[1], time.time() - t), flush=True)
            return
        _dump(d, os.path.join(a.out, 'OsakaTextureD.json'))
        print('OsakaTextureD.aar: %d images, %d blocks, %d unplaced (%.0fs)' % (
            len(d['images']), len(d['textures']), len(d['unplaced']), time.time() - t), flush=True)
        return
    for line in pl.MAP_LINES:
        for variant in ('D', 'N'):
            name = '%sTexture%s' % (line, variant)
            if a.only and name not in a.only:
                continue
            if not pl.map_archives(a.arm_data, line, variant):
                continue
            t = time.time()
            base = os.path.join(a.out, '%sTextureD.index.json' % line)
            if variant == 'N' and not a.full_night and os.path.exists(base):
                bi = json.load(open(base))
                bp = {x: json.load(open(os.path.join(a.out, x[:-4] + '.json'))) for x in bi['archives']}
                index, per = pl.place_line_variant(a.pc_tree, a.arm_data, line, variant, bi, bp)
            else:
                ck = os.path.join(a.out, '.stage1_%s.json' % name)
                def prog(n, tot, _name=name, _t=t):
                    if n % 200 == 0:
                        print('  %s %d/%d images (%.0fs)' % (_name, n, tot, time.time() - _t), flush=True)
                index, per = pl.place_line(a.pc_tree, a.arm_data, line, variant, progress=prog, checkpoint=ck, part=a.part)
                if index is None:
                    print('%s: slice %d/%d of the image search written (%.0fs)' % (name, a.part[0], a.part[1], time.time() - t), flush=True)
                    continue
            _dump(index, os.path.join(a.out, name + '.index.json'))
            for arch, d in per.items():
                _dump(d, os.path.join(a.out, arch[:-4] + '.json'))
            print('%s: %d images, %d placed, %d blocks (%.0fs)' % (name, index['n_images'], index['n_images_placed'],
                                                                 index['n_blocks'], time.time() - t), flush=True)


def cmd_place_singles(a):
    os.makedirs(a.out, exist_ok=True)
    for arch, srcf in (('BGTexture.aar', pl.bg_sources), ('Effect.aar', pl.effect_sources)):
        d = pl.place_singles(a.arm_data, arch, srcf(a.pc_tree))
        _dump(d, os.path.join(a.out, arch[:-4] + '.json'))
        print('%s: %d entries, %d from PC textures, %d ARM-only' % (arch, len(d['planes']), len(d['textures']),
                                                                   len(d['arm_only'])))


def _sources_for(archive, pc_tree):
    """The PC texture sources an archive's placement map refers to."""
    if archive.endswith('TexD.aar') or archive.endswith('TexN.aar'):
        sec = archive[:-8]
        return pl.car_sources(pc_tree, sec, archive.endswith('N.aar'))
    for line in pl.MAP_LINES:
        for v in ('D', 'N'):
            if archive.startswith('%sTexture%s' % (line, v)):
                return pl.map_sources(pc_tree, line, v)
    raise ValueError('no PC source rule for %s' % archive)


def verify_archive(pc_tree, arm_data, placement_dir, archive, encode=False):
    d = json.load(open(os.path.join(placement_dir, archive[:-4] + '.json')))
    planes = orc.read_arm_textures(os.path.join(arm_data, archive))
    images = {im['id']: im['rgba'] for im in pl.collect_images(_sources_for(archive, pc_tree))}
    out = []
    for pi, p in enumerate(planes):
        recs = [r for r in d['textures'] if r['plane'] == pi]
        rgb, al = bd.compose_plane(p['w'], p['h'], recs, bd.with_extra_images(pc_tree, recs, images), with_alpha=p['alpha'] is not None)
        st = bd.verify_plane(rgb, al, p['rgb'], p['alpha'], recs)
        if encode:
            if p['alpha'] is not None:
                s = e1.encode_ec1a(rgb, al)
                dr, da = e1.decode_ec1a(s, p['w'], p['h'])
                st['encoded_bytes'] = len(s)
                st['enc_rms_rgb'] = bd.verify_plane(dr, da, p['rgb'], p['alpha'], recs)['rms_rgb']
            else:
                s = e1.encode_etc1(rgb)
                dr = e1.decode_etc1(s, p['w'], p['h'])
                st['encoded_bytes'] = len(s)
                st['enc_rms_rgb'] = bd.verify_plane(dr, None, p['rgb'], None, recs)['rms_rgb']
        st['plane'] = pi
        st['blocks'] = len(recs)
        out.append(st)
    return out


def cmd_verify(a):
    names = a.only or sorted(os.path.basename(p)[:-5] + '.aar' for p in glob.glob(os.path.join(a.placement, '*.json'))
                             if not p.endswith('.index.json'))
    for arch in names:
        if not os.path.exists(os.path.join(a.placement, arch[:-4] + '.json')):
            continue
        try:
            sts = verify_archive(a.pc_tree, a.arm_data, a.placement, arch, a.encode)
        except ValueError:
            continue
        for st in sts:
            print('%s plane %d: blocks %d, cell texels %d/%d, rms %.2f, within-tol %.3f, uncovered non-black %d%s' % (
                arch, st['plane'], st['blocks'], st['cell_texels'], st['plane_texels'], st['rms_rgb'] or 0,
                st['frac_within_tol'] or 0, st['uncovered_nonblack'],
                (', encoded rms %.2f' % st['enc_rms_rgb']) if 'enc_rms_rgb' in st else ''), flush=True)


def cmd_build(a):
    """Rebuild texture archives from the PC textures and the placement maps (module A's libetc / libaar)."""
    os.makedirs(a.out, exist_ok=True)
    names = a.only or sorted(os.path.basename(p)[:-5] + '.aar' for p in glob.glob(os.path.join(a.placement, '*.json'))
                             if not p.endswith('.index.json'))
    tot = {'byte-identical': 0, 'equivalent': 0, 'differing': 0}
    for arch in names:
        pj = os.path.join(a.placement, arch[:-4] + '.json')
        if not os.path.exists(pj):
            continue
        try:
            sources = _sources_for(arch, a.pc_tree)
        except ValueError:
            continue
        d = json.load(open(pj))
        images = {im['id']: im['rgba'] for im in pl.collect_images(sources)}
        if arch.endswith('TexD.aar') or arch.endswith('TexN.aar'):
            entry = [bd.car_entry(a.pc_tree, arch)]
        else:
            entry = [(pn['entry'], pn['entry_id_full']) for pn in d['planes']]     # ARM metadata: ids / names have no PC rule yet
        t = time.time()
        data = bd.build_texture_archive(a.pc_tree, arch, d, images, entry, a.quality)
        with open(os.path.join(a.out, arch), 'wb') as f:
            f.write(data)
        line = '%s: %d bytes (%.0fs)' % (arch, len(data), time.time() - t)
        if a.arm_data:
            with open(os.path.join(a.arm_data, arch), 'rb') as f:
                ref = f.read()
            if data == ref:
                verdict = 'byte-identical'
            else:
                mine = orc.read_arm_textures(os.path.join(a.out, arch))
                arm = orc.read_arm_textures(os.path.join(a.arm_data, arch))
                verdict = 'equivalent'
                parts = []
                for pi, (m_, r_) in enumerate(zip(mine, arm)):
                    recs = [r for r in d['textures'] if r['plane'] == pi]
                    st = bd.verify_plane(m_['rgb'], m_['alpha'], r_['rgb'], r_['alpha'], recs)
                    if bd.equivalence(st) != 'equivalent' or (m_['id'], m_['entry'], m_['w'], m_['h'], m_['fourcc']) != \
                            (r_['id'], r_['entry'], r_['w'], r_['h'], r_['fourcc']):
                        verdict = 'differing'
                    parts.append('rms %.2f within-tol %.3f' % (st['rms_rgb'] or 0, st['frac_within_tol'] or 0))
                if len(mine) != len(arm):
                    verdict = 'differing'
                line += ' [%s]' % '; '.join(parts)
            tot[verdict] += 1
            line += ' -> ' + verdict
        print(line, flush=True)
    if a.arm_data:
        print('summary: %s' % ', '.join('%d %s' % (v, k) for k, v in tot.items()))


def cmd_fix_phases(a):
    """Re-derive `src_rect` tile phases of existing placement maps (maps made before the phase was recorded)."""
    names = a.only or sorted(os.path.basename(p)[:-5] + '.aar' for p in glob.glob(os.path.join(a.placement, '*.json'))
                             if not p.endswith('.index.json'))
    for arch in names:
        path = os.path.join(a.placement, arch[:-4] + '.json')
        if not os.path.exists(path):
            continue
        try:
            srcs = _sources_for(arch, a.pc_tree)
        except ValueError:
            continue
        d = json.load(open(path))
        if not any(r.get('tile_w') and (r['w'] > r['tile_w'] or r['h'] > r['tile_h'])
                   for r in d['textures'] if r.get('status') not in ('crop', 'flat')):
            continue
        planes = orc.read_arm_textures(os.path.join(a.arm_data, arch))
        images = {im['id']: im['rgba'] for im in pl.collect_images(srcs)}
        n = pl.fix_block_phases(planes, d['textures'], images)
        print('%s: %d phases changed' % (arch, n), flush=True)
        if n:
            _dump(d, path)


def cmd_gen_ui_table(a):
    from aar import textures_placeholder as ph
    kids = ph.ui_children_from_arm(a.arm_data)
    ph.write_ui_table(kids, a.out)
    print('wrote %s: %s' % (a.out, {k: len(v) for k, v in kids.items()}))


def cmd_build_all(a):
    """Every texture archive from the PC data; with --verify-against the per-archive verification report."""
    from aar import textures_all as ta
    rep = a.report or os.path.join(a.out, 'verify_report.json')
    rows = ta.build_all(a.pc_tree, a.out, a.placement, arm_data=a.verify_against, quality=a.quality, only=a.only,
                        extras=not a.no_extras, report_path=rep if a.verify_against else None, ui_table=a.ui_table)
    if a.verify_against:
        print('summary: %s' % json.dumps(ta.summarize(rows), sort_keys=True))
        with open(os.path.splitext(rep)[0] + '.txt', 'w') as f:
            for r in rows:
                f.write(ta.format_row(r) + '\n' if r.get('planes') else '%s %s\n' % (r['archive'], r['class']))
            f.write('summary: %s\n' % json.dumps(ta.summarize(rows), sort_keys=True))


def cmd_merge_reports(a):
    from aar import textures_all as ta
    rows = ta.merge_reports(a.reports, a.out)
    print('%d archives; summary: %s' % (len(rows), json.dumps(ta.summarize(rows), sort_keys=True)))


def cmd_report(a):
    cars = [json.load(open(p)) for p in sorted(glob.glob(os.path.join(a.placement, '*Tex[DN].json')))]
    if cars:
        n = sum(len(c['images']) for c in cars)
        placed = sum(len({t['image'] for t in c['textures']}) for c in cars)
        print('car atlases: %d archives, %d unique images, %d placed (%.2f %%)' % (len(cars), n, placed, 100.0 * placed / n))
    for p in sorted(glob.glob(os.path.join(a.placement, '*.index.json'))):
        d = json.load(open(p))
        print('%s: %d images, %d placed (%.2f %%), %d blocks, planes %s' % (
            os.path.basename(p)[:-11], d['n_images'], d['n_images_placed'], 100.0 * d['n_images_placed'] / d['n_images'],
            d['n_blocks'], d['plane_cell_coverage']))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    for name, fn in (('place-cars', cmd_place_cars), ('place-lines', cmd_place_lines), ('place-singles', cmd_place_singles),
                     ('verify', cmd_verify), ('fix-phases', cmd_fix_phases), ('build', cmd_build), ('report', cmd_report)):
        p = sub.add_parser(name)
        p.set_defaults(fn=fn)
        if name != 'report':
            p.add_argument('--pc-tree', required=True, help='the extracted PC tree (contains cddata/)')
            p.add_argument('--arm-data', required=(name != 'build'),
                           help="the ARM Data directory (oracle, development time; for build: only to verify against)")
        if name.startswith('place') or name == 'build':
            p.add_argument('--out', required=True)
        if name in ('verify', 'report', 'build', 'fix-phases'):
            p.add_argument('--placement', required=True, help='directory of the placement maps')
        if name == 'build':
            p.add_argument('--quality', default='fast', choices=('fast', 'medium', 'exact'),
                           help="libetc ETC1 quality ('fast' default; 'exact' = the closest model of the ARM tool, slower; 'medium' = the engine's ETCPACK search)")
        if name == 'verify':
            p.add_argument('--encode', action='store_true', help='also run the reference ETC1/EC1A encoder (slow on 4096 planes)')
        if name in ('place-cars', 'place-lines', 'verify', 'build', 'fix-phases'):
            p.add_argument('--only', nargs='*', help='archive (or line+variant) names')
        if name == 'place-lines':
            p.add_argument('--part', type=lambda v: tuple(int(x) for x in v.split('/')), default=None,
                           help="K/N: run only slice K of N of the (slow) image search of the day planes; run again without "
                                "--part after all N slices exist to merge them and run the residual pass")
            p.add_argument('--full-night', action='store_true',
                           help='search the night planes from scratch instead of deriving them from the day placement')
    g = sub.add_parser('gen-ui-table', help='dev time: write the ARM .atx descriptor tables as JSON (keep outside git)')
    g.set_defaults(fn=cmd_gen_ui_table)
    g.add_argument('--arm-data', required=True)
    g.add_argument('--out', required=True, help='JSON path, e.g. PLACEMENT/ui_children.json')
    b = sub.add_parser('build-all', help='write every texture archive from the PC data (+ verification report)')
    b.set_defaults(fn=cmd_build_all)
    b.add_argument('--pc-tree', required=True)
    b.add_argument('--placement', required=True)
    b.add_argument('--out', required=True)
    b.add_argument('--verify-against', default=None, help='ARM Data directory: write verify_report.json / .txt (byte / texel-equivalent / differing)')
    b.add_argument('--report', default=None, help='path of the JSON report (default OUT/verify_report.json)')
    b.add_argument('--quality', default='fast', choices=('fast', 'medium', 'exact'))
    b.add_argument('--only', nargs='*')
    b.add_argument('--no-extras', action='store_true', help='skip BGTexture / ui .atx / Effect images')
    b.add_argument('--ui-table', default=None, help='JSON of the ui .atx child tables (default: $PC_ASSETS_UI_TABLE or PLACEMENT/ui_children.json; none = one child per file)')
    m = sub.add_parser('merge-reports', help='merge verify_report json files (later ones win per archive) into one report + .txt')
    m.set_defaults(fn=cmd_merge_reports)
    m.add_argument('reports', nargs='+')
    m.add_argument('--out', required=True, help='merged json path (a .txt table is written next to it)')
    a = ap.parse_args(argv)
    a.fn(a)


if __name__ == '__main__':
    main()
