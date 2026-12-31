"""All texture archives from the PC data, and the verification report against the ARM archives (module W2).

`build_all` writes, from the PC tree and the placement maps (module B, metadata only):

  * the 186 car atlases `<Sec>Tex<D|N>.aar`,
  * the 58 numbered map atlases `<Line>Texture<D|N><k>.aar` (entry names / ids: `textures_ids`),
  * `OsakaTextureD.aar` when a placement map for it exists,
  * `BGTexture.aar`,
  * the four Plug & Play `.atx` files as marked placeholders (the child tables are ARM metadata: JSON outside git, `--ui-table`),
  * `Effect.images.aar`: the image entries of `Effect.aar` (ids as in the ARM file; the model entries are module C's).

`verify_archive` compares a written archive with the ARM one and tags every difference: the container layer (entry count,
names, ids, size, format), byte identity, the decoded texels over the placed cells (rms, within-tolerance fraction), the share of
the ARM plane's content that lies outside every placed cell (baked images, unmatched images) and the share of PC-flat blocks that
are not flat in the ARM plane (information the PC data does not have: the ARM art is richer than the 4 bit PS2 images).
"""

import glob
import json
import os
import time

import numpy as np

from . import textures_build as bd
from . import textures_ids as ids
from . import textures_oracle as orc
from . import textures_place as pl

TOL = 12


def _flat_stats(rgb, arm_rgb, mask):
    """Blocks (4x4, aligned) that lie fully inside placed cells: how many are flat in the composite, and how many of those are not
    flat in the ARM plane (range over the block > 6 in any channel)."""
    h, w = rgb.shape[:2]
    bm = mask.reshape(h // 4, 4, w // 4, 4).all(axis=(1, 3))
    c = rgb.reshape(h // 4, 4, w // 4, 4, 3).astype(np.int16)
    a = arm_rgb.reshape(h // 4, 4, w // 4, 4, 3).astype(np.int16)
    flat_c = (c.max(axis=(1, 3)) - c.min(axis=(1, 3))).max(axis=2) == 0
    nonflat_a = (a.max(axis=(1, 3)) - a.min(axis=(1, 3))).max(axis=2) > 6
    black = (c.max(axis=(1, 3)).max(axis=2) == 0)
    sel = bm & flat_c & ~black
    return int(bm.sum()), int(sel.sum()), int((sel & nonflat_a).sum())


def plane_stats(rgb, alpha, arm, recs):
    """Statistics of one composed (or decoded rebuilt) plane against the decoded ARM plane."""
    h, w = rgb.shape[:2]
    recs = [r for r in recs if not r.get('generated')]
    mask = bd.cell_mask(w, h, recs)
    st = bd.verify_plane(rgb, alpha, arm['rgb'], arm['alpha'], recs, tol=TOL)
    # block interior vs gutter ring
    inner = np.zeros((h, w), bool)
    for r in recs:
        inner[r['y']:r['y'] + r['h'], r['x']:r['x'] + r['w']] = True
    ring = mask & ~inner
    d = (rgb.astype(np.float32) - arm['rgb'].astype(np.float32)) ** 2
    st['rms_block'] = float(np.sqrt(d[inner].mean())) if inner.any() else None
    st['rms_gutter'] = float(np.sqrt(d[ring].mean())) if ring.any() else None
    nb, nflat, nbad = _flat_stats(rgb, arm['rgb'], mask)
    st['covered_blocks'] = nb
    st['pc_flat_blocks'] = nflat
    st['pc_flat_arm_not_flat'] = nbad
    nonblack = arm['rgb'].max(axis=2) > 8
    st['arm_nonblack'] = int(nonblack.sum())
    st['uncovered_frac_cells'] = st['uncovered_nonblack'] / max(1, st['cell_texels'])
    st['uncovered_frac_plane'] = st['uncovered_nonblack'] / float(h * w)
    if alpha is not None and arm['alpha'] is not None:
        da = np.abs(alpha.astype(np.int16) - arm['alpha'].astype(np.int16))
        st['alpha_equal_frac'] = float((da[mask] == 0).mean()) if mask.any() else None
    return st


def verdict(container_ok, identical, stats, rms_max=8.0, within_min=0.90, uncovered_max=0.02):
    """-> (class, [reasons]): 'byte-identical' | 'texel-equivalent' | 'differing' and why."""
    if identical:
        return 'byte-identical', []
    reasons = []
    if not container_ok:
        reasons.append('container')
    for st in stats:
        if st['rms_rgb'] is not None and st['rms_rgb'] > rms_max:
            reasons.append('rms>%g' % rms_max)
        if st['frac_within_tol'] is not None and st['frac_within_tol'] < within_min:
            reasons.append('within<%g' % within_min)
        if st['uncovered_frac_cells'] > uncovered_max:
            reasons.append('uncovered>%d%%' % round(100 * uncovered_max))
    reasons = sorted(set(reasons))
    return ('texel-equivalent' if not reasons else 'differing'), reasons


def layer_equal(mine_bytes, arm_bytes):
    """True when everything of the two archives except the entry payloads is identical: the ALAR header (flags, count, low / high id),
    the directory, the zero padding, the 32 byte name fields and the name hashes (and the file / payload sizes).  Whole-file ALLZ
    wrappers (the car atlases) are removed first."""
    import struct
    import allz
    a = allz.decompress(mine_bytes) if allz.is_allz(mine_bytes) else mine_bytes
    b = allz.decompress(arm_bytes) if allz.is_allz(arm_bytes) else arm_bytes
    if a[:4] != b'ALAR' or b[:4] != b'ALAR':
        return False
    if len(a) != len(b):
        return None                      # ALLZ-wrapped entries (BGTexture): the stored sizes depend on the pixels, no layer comparison
    n = struct.unpack_from('<H', b, 6)[0]
    cut = bytearray(b'\x01' * len(b))
    for i in range(n):
        _eid, off, size, _rf = struct.unpack_from('<IIII', b, 16 + 16 * i)
        cut[off:off + size] = b'\x00' * size
    keep = np.frombuffer(bytes(cut), np.uint8).astype(bool)
    return bool((np.frombuffer(a, np.uint8)[keep] == np.frombuffer(b, np.uint8)[keep]).all())


def container_check(mine, arm):
    """True when entry count, names, ids, image sizes and formats are equal."""
    if len(mine) != len(arm):
        return False
    return all((m['entry'], m['id'], m['w'], m['h'], m['fourcc']) == (a['entry'], a['id'], a['w'], a['h'], a['fourcc'])
               for m, a in zip(mine, arm))


def verify_archive(arch_path, arm_path, placement, rebuilt_planes=None):
    """Compare a written archive with the ARM archive.  Returns a dict row.  `placement`: the placement map dict (None for archives
    without one: BGTexture, ui)."""
    with open(arch_path, 'rb') as f:
        data = f.read()
    with open(arm_path, 'rb') as f:
        ref = f.read()
    mine = orc.read_arm_textures(arch_path)
    arm = orc.read_arm_textures(arm_path)
    cok = container_check(mine, arm)
    row = dict(archive=os.path.basename(arch_path), bytes=len(data), arm_bytes=len(ref), container_ok=cok, identical=data == ref, planes=[],
               layer_equal=layer_equal(data, ref))
    stats = []
    for pi, (m_, a_) in enumerate(zip(mine, arm)):
        if (m_['w'], m_['h']) != (a_['w'], a_['h']):
            continue
        recs = [r for r in placement['textures'] if r['plane'] == pi] if placement else None
        if recs:
            st = plane_stats(m_['rgb'], m_['alpha'], a_, recs)
        else:                                                    # whole-plane comparison (single image entries)
            full = [dict(x=0, y=0, w=a_['w'], h=a_['h'], gutter=0)]
            st = plane_stats(m_['rgb'], m_['alpha'], a_, full)
            st['uncovered_frac_cells'] = 0.0
            if a_['alpha'] is not None:                          # single images: the colours under the ARM alpha (what is seen)
                vis = a_['alpha'] >= 16
                if vis.any():
                    d = (m_['rgb'].astype(np.float32) - a_['rgb'].astype(np.float32))[vis]
                    st['rms_rgb_all'] = st['rms_rgb']
                    st['rms_rgb'] = float(np.sqrt((d ** 2).mean()))
                    st['frac_within_tol'] = float((np.abs(d).max(axis=1) <= TOL).mean())
        st['plane'] = pi
        st['entry'] = a_['entry']
        row['planes'].append(st)
        stats.append(st)
    row['class'], row['reasons'] = verdict(cok, row['identical'], stats)
    return row


def verify_atx(path, arm_path):
    """Row for a stand-alone .atx (the four Plug & Play files): container layer (child table, image size / format, ALLZ wrapping)
    against the ARM file; the pixels are placeholders (no PC source), so the class is 'placeholder'."""
    import allz
    with open(path, 'rb') as f:
        data = f.read()
    with open(arm_path, 'rb') as f:
        ref = f.read()
    raw = allz.decompress(data) if allz.is_allz(data) else data
    arm = allz.decompress(ref) if allz.is_allz(ref) else ref
    kids_m, kids_a = orc.parse_altx_children(raw), orc.parse_altx_children(arm)
    im_m = orc.parse_alig(raw, orc.altx_image_offset(raw))
    im_a = orc.parse_alig(arm, orc.altx_image_offset(arm))
    cok = (kids_m == kids_a and (im_m['w'], im_m['h'], im_m['fourcc']) == (im_a['w'], im_a['h'], im_a['fourcc'])
           and allz.is_allz(data) == allz.is_allz(ref) and raw[:orc.altx_image_offset(raw) + 32] == arm[:orc.altx_image_offset(arm) + 32])
    return {'archive': os.path.basename(path), 'bytes': len(data), 'arm_bytes': len(ref), 'container_ok': cok, 'identical': data == ref,
            'layer_equal': cok, 'planes': [], 'class': 'byte-identical' if data == ref else ('placeholder' if cok else 'differing'),
            'reasons': [] if data == ref else (['arm-only art'] if cok else ['container'])}


def verify_effect_images(path, arm_path):
    """Row for `Effect.images.aar` against the image entries (.atx / .aig) of the ARM `Effect.aar`: per entry id / name / format
    and, for the decoded colours under the ARM alpha, the rms; the .aig raw images also by byte identity."""
    from . import libaar
    mine = libaar.parse_aar(open(path, 'rb').read())
    arm = libaar.parse_aar(open(arm_path, 'rb').read())
    ai = {e.id: e for e in arm.entries if (e.id >> 24) in (0x40, 0x42)}
    row = {'archive': os.path.basename(path), 'bytes': os.path.getsize(path), 'container_ok': True, 'identical': False, 'planes': [],
           'layer_equal': True, 'reasons': [], 'entries': []}
    n_bad = n_exact = 0
    for e in mine.entries:
        a = ai.get(e.id)
        if a is None or a.name != e.name:
            row['container_ok'] = False
            continue
        info = {'entry': e.name, 'bytes_equal': e.data == a.data}
        try:
            im_m = orc.decode_alig(e.data, orc.altx_image_offset(e.data) if e.data[:4] == b'ALTX' else 0)
            im_a = orc.decode_alig(a.data, orc.altx_image_offset(a.data) if a.data[:4] == b'ALTX' else 0)
            if (im_m['w'], im_m['h'], im_m['fourcc']) != (im_a['w'], im_a['h'], im_a['fourcc']):
                row['container_ok'] = False
            else:
                vis = im_a['alpha'] >= 16 if im_a['alpha'] is not None else np.ones(im_a['rgb'].shape[:2], bool)
                d = (im_m['rgb'].astype(np.float32) - im_a['rgb'].astype(np.float32))[vis]
                info['rms'] = float(np.sqrt((d ** 2).mean())) if d.size else 0.0
        except Exception as ex:                              # pragma: no cover
            info['error'] = str(ex)
        n_exact += info['bytes_equal']
        n_bad += info.get('rms', 0.0) > 8.0
        row['entries'].append(info)
    row['class'] = 'differing' if (n_bad or not row['container_ok']) else 'texel-equivalent'
    row['reasons'] = ['%d of %d entries rms>8 (substitute / placeholder art)' % (n_bad, len(row['entries'])), '%d bytes equal' % n_exact]
    return row


def format_row(row):
    sts = row['planes']
    rms = max((s['rms_rgb'] or 0) for s in sts) if sts else 0
    wi = min((s['frac_within_tol'] or 0) for s in sts) if sts else 0
    unc = max(s['uncovered_frac_cells'] for s in sts) if sts else 0
    flat = sum(s['pc_flat_arm_not_flat'] for s in sts)
    nf = sum(s['pc_flat_blocks'] for s in sts)
    return '%-28s %-17s rms %5.2f within %.3f uncovered %5.1f%% pc-flat-but-arm-textured %d/%d  container %s layer %s  %s' % (
        row['archive'], row['class'], rms, wi, 100 * unc, flat, nf, 'ok' if row['container_ok'] else 'DIFF',
        {True: 'ok', False: 'DIFF', None: 'n/a'}[row.get('layer_equal')], ','.join(row['reasons']))


def summarize(rows):
    """{class group: {verdict: n}} with groups cars / maps / osaka-old / bg / ui / effect"""
    out = {}
    for r in rows:
        n = r['archive']
        g = 'cars' if n.endswith(('TexD.aar', 'TexN.aar')) else 'maps' if ids.split_map_name(n) else 'osaka-old' if n == 'OsakaTextureD.aar' \
            else 'bg' if n.startswith('BG') else 'effect' if n.startswith('Effect') else 'ui'
        out.setdefault(g, {}).setdefault(r['class'], 0)
        out[g][r['class']] += 1
    return out


def list_archives(placement_dir, pc_tree):
    names = sorted(os.path.basename(p)[:-5] + '.aar' for p in glob.glob(os.path.join(placement_dir, '*.json'))
                   if not p.endswith('.index.json'))
    return [n for n in names if (n.endswith(('TexD.aar', 'TexN.aar')) or ids.split_map_name(n) or n == 'OsakaTextureD.aar')]


def _flush_print(msg):
    print(msg, flush=True)


def build_all(pc_tree, out_dir, placement_dir, arm_data=None, quality='fast', only=None, extras=True, log=_flush_print, report_path=None,
              ui_table=None):
    """Write every texture archive (see the module doc); with `arm_data` verify each one against the ARM file.
    Returns the list of report rows (verify_archive dicts; archives without an ARM counterpart have class 'written')."""
    os.makedirs(out_dir, exist_ok=True)
    rows = []
    cache = {}                                              # (line, variant) -> images

    def images_for(arch):
        if arch.endswith(('TexD.aar', 'TexN.aar')):
            return {im['id']: im['rgba'] for im in pl.collect_images(pl.car_sources(pc_tree, arch[:-8], arch[-5] == 'N'))}
        if arch == 'OsakaTextureD.aar':
            key = ('Osaka', 'D')
        else:
            sm = ids.split_map_name(arch)
            key = (sm[0], sm[1])
        if key not in cache:
            cache.clear()
            cache[key] = {im['id']: im['rgba'] for im in pl.collect_images(pl.map_sources(pc_tree, key[0], key[1]))}
        return cache[key]

    def write_check(arch, data, plac):
        path = os.path.join(out_dir, arch)
        with open(path, 'wb') as f:
            f.write(data)
        if arm_data and os.path.exists(os.path.join(arm_data, arch)):
            row = verify_atx(path, os.path.join(arm_data, arch)) if arch.endswith('.atx') else verify_archive(path, os.path.join(arm_data, arch), plac)
        else:
            row = {'archive': arch, 'bytes': len(data), 'class': 'written', 'reasons': [], 'planes': [], 'container_ok': True,
                   'identical': False}
        rows.append(row)
        log(format_row(row) if row['planes'] else '%s: %d bytes written%s' % (arch, len(data), (' [%s: %s]' % (row['class'], ','.join(row['reasons'])))
                                                                                if row['class'] != 'written' else ''))
        if report_path:
            with open(report_path, 'w') as f:
                json.dump(dict(rows=rows, summary=summarize(rows)), f, indent=1)

    for arch in list_archives(placement_dir, pc_tree):
        if only and arch not in only:
            continue
        t = time.time()
        with open(os.path.join(placement_dir, arch[:-4] + '.json')) as f:
            plac = json.load(f)
        entries = ids.entries_for(pc_tree, arch, plac)
        data = bd.build_texture_archive(pc_tree, arch, plac, images_for(arch), entries, quality)
        write_check(arch, data, plac)
        log('   (%.0fs)' % (time.time() - t))
    if extras:
        from . import textures_special as sp
        from . import textures_placeholder as ph
        if not only or 'BGTexture.aar' in only:
            write_check('BGTexture.aar', sp.build_bgtexture(pc_tree, quality), None)
        ui_table = ui_table or os.environ.get('PC_ASSETS_UI_TABLE') or os.path.join(placement_dir, 'ui_children.json')
        ui_children = ph.load_ui_children(ui_table)
        if not ui_children:
            log('no ui descriptor table (%s): the ui .atx placeholders get ONE child each' % ui_table)
        for name, data in sorted(ph.ui_atx_files(ui_children).items()):
            if not only or name in only:
                write_check(name, data, None)
        if not only or 'Effect.images.aar' in only:
            data = sp.build_effect_images(pc_tree, quality)
            with open(os.path.join(out_dir, 'Effect.images.aar'), 'wb') as f:
                f.write(data)
            log('Effect.images.aar: %d bytes written (image entries only)' % len(data))
            if arm_data and os.path.exists(os.path.join(arm_data, 'Effect.aar')):
                row = verify_effect_images(os.path.join(out_dir, 'Effect.images.aar'), os.path.join(arm_data, 'Effect.aar'))
                rows.append(row)
                log('Effect.images.aar          %s  %s' % (row['class'], '; '.join(row['reasons'])))
    if report_path:
        with open(report_path, 'w') as f:
            json.dump(dict(rows=rows, summary=summarize(rows)), f, indent=1)
    return rows


def merge_reports(paths, out_json):
    """Merge several verify_report json files (later files win per archive) into one report + a text table + the summary; returns rows."""
    by = {}
    for p in paths:
        with open(p) as f:
            for r in json.load(f)['rows']:
                by[r['archive']] = r
    rows = [by[k] for k in sorted(by)]
    with open(out_json, 'w') as f:
        json.dump(dict(rows=rows, summary=summarize(rows)), f, indent=1)
    with open(os.path.splitext(out_json)[0] + '.txt', 'w') as f:
        for r in rows:
            f.write((format_row(r) if r.get('planes') else '%-28s %-17s %s' % (r['archive'], r['class'], ','.join(r.get('reasons', [])))) + '\n')
        f.write('summary: %s\n' % json.dumps(summarize(rows), sort_keys=True))
    return rows
