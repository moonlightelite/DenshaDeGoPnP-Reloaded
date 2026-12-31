"""`port.extra`: the files of the reference ARM Data directory that are NOT part of the original game (EA, round 4).

The reference ARM `Data/` directory the reimplementation was developed against also holds eleven files that no shipped ARM build contains:
debugging artefacts and caches of the porting work.  Which of them follow from the PC data:

  derivable (bit-identical to the reference file, verified by md5):
    cddata/mapdata/<line>/map.dat.decoded        the ALLZ-decoded map.dat = the PC `map.dat` byte for byte (chuoa_d)
    cddata/mapdata/<line>/map.dat.tile14.ppm     a P6 dump of texture 14 of the map's texture pack (map.dat entry 1) as RGB
                                                  (chuoa_d 64 x 32, osakaa_d / tokaido_d / yamanotea_d 64 x 64)

  not derivable (marked as such; the report lists them as missing without --fallback-arm-data):
    pdb_uv_cells.bin, pdb_uv_cells_merged.bin    the reimplementation's per-(pack, model) texture-cell table (cell = the ALTX bounds rectangle
                                                  of the ARM atlas layout + the areapac local uv, a derived research table, see
                                                  docs/SESSION_LOG.md 'PdbUvCellTable'); optional: without it the loader falls back to the legacy
                                                  quad uv path.  The two files are identical; it depends on the ARM atlas layout, not on the PC data
    pdb_uv_cells.bin.bak, *.bak_<ts>, *.pre_chuo.bak   earlier states of the same table (backups of the porting work)
    Tok31_3.aar.bak                              an earlier state of the car archive Tok31_3.aar (40 of 80 entries differ from the shipped one)

`map.dat.tile14.ppm` needs numpy (aar.textures); without it those four jobs are not offered.
"""

import functools
import hashlib
import re

CLASSES = {'port.extra': 'files of the reference Data directory that are not part of the original game (porting artefacts)'}

_MAP_RE = re.compile(r'^cddata/mapdata/([^/]+)/map\.dat\.(decoded|tile14\.ppm)$')


def _map_dat(ctx, line):
    return ctx.pc_read('cddata/mapdata/%s/map.dat' % line)


def _produce_decoded(line, ctx):
    data = _map_dat(ctx, line)
    return data, {'raw_md5': hashlib.md5(data).hexdigest(), 'note': 'the PC map.dat (= the ALLZ-decoded ARM map.dat)'}


def _produce_tile14(line, ctx):
    import os
    import sys
    here = os.path.dirname(os.path.abspath(__file__))
    if here not in sys.path:
        sys.path.insert(0, here)
    from aar import textures as tx
    b = _map_dat(ctx, line)
    top = tx.dat_entries(b)
    o, _s = top[1]                                   # the map's texture pack
    sub = tx.dat_entries(b, o)
    _hdr, img = tx.decode_txm(b, o + sub[14][0])
    rgb = tx.to_rgba8(img)[:, :, :3]
    h, w = rgb.shape[:2]
    data = b'P6\n%d %d\n255\n' % (w, h) + rgb.tobytes()
    return data, {'raw_md5': hashlib.md5(data).hexdigest(), 'note': 'texture 14 of map.dat entry 1 as RGB P6'}


def build_jobs(ctx):
    from jobs import Job
    try:
        import numpy  # noqa: F401
        have_numpy = True
    except ImportError:
        have_numpy = False
    jobs = []
    for path, ent in sorted(ctx.arm_manifest.items()):
        if ent.klass != 'port.extra':
            continue
        m = _MAP_RE.match(path)
        if not m or not ctx.pc_has('cddata/mapdata/%s/map.dat' % m.group(1)):
            continue
        line, kind = m.group(1), m.group(2)
        src = ctx.pc_index['cddata/mapdata/%s/map.dat' % line]
        if kind == 'decoded':
            jobs.append(Job(path, 'port.extra', [src], functools.partial(_produce_decoded, line), exact=True))
        elif have_numpy:
            jobs.append(Job(path, 'port.extra', [src], functools.partial(_produce_tile14, line), exact=True))
    return jobs
