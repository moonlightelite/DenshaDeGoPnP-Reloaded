"""Atlas builder: compose the planes of an ARM texture archive from PC textures and a placement map
(module B).

`compose_plane` turns the decoded PC images plus the placement records of one plane into the RGB(A)
texel plane that the ETC1 / EC1A encoder (module A's `aar.libetc`, or the reference encoder of
`aar.textures_etc1`) compresses:

    block   = the image (PS2 alpha 0x80 -> 255, optionally stretched by `scale` with the half-pixel
              bilinear filter) repeated periodically and cut to the block rectangle w x h; a crop block
              starts at texel (src_rect[0], src_rect[1]) of the tile (default 0, 0)
    cell    = the block with a `gutter` px border that replicates the block's edge texels (clamp)
    plane   = black (alpha 0) with the cells pasted at (x - gutter, y - gutter)

`verify_plane` compares a composed plane with the decoded ARM plane: rms over the covered cells, the
fraction of cell texels within a tolerance.  numpy only.
"""

import hashlib
import os

import numpy as np

from . import textures as tx
from . import textures_oracle as orc


def orient_image(img, o):
    """the o-th of the 8 dihedral forms of an (h, w, c) image (module MA, cells that the ARM atlas holds mirrored / rotated):
    0 identity, 1 horizontal mirror, 2 rotation by 90 degrees (np.rot90), 3 = 2 + mirror, 4 rotation by 180, 5 = 4 + mirror (vertical mirror), 6 rotation by 270, 7 = 6 + mirror"""
    r = np.rot90(img, (o // 2) % 4)
    return r[:, ::-1] if (o % 2) else r


def apply_line_lut(img, lut):
    """Per-scanline colour table (module CA, ARM-derived metadata `line_lut` of the records that the ARM repainted: livery): `lut` = {"<row of the
    tile>": [[pr, pg, pb, r, g, b], ...]}, every texel of that row whose colour is (pr, pg, pb) becomes (r, g, b); alpha is kept."""
    img = img.copy()
    for row, ents in lut.items():
        r = int(row)
        if r >= img.shape[0]:
            continue
        line = img[r]
        src = line[:, :3].copy()
        for e in ents:
            m = (src[:, 0] == e[0]) & (src[:, 1] == e[1]) & (src[:, 2] == e[2])
            line[m, 0], line[m, 1], line[m, 2] = e[3], e[4], e[5]
    return img


def block_pixels(rgba_gs, rec):
    """RGBA uint8 block (h, w, 4) of one placement record from the PS2 image."""
    if rec.get('blank'):            # module CA: a cell the ARM build blanked (advertisement pictures): transparent black
        return np.zeros((rec['h'], rec['w'], 4), np.uint8)
    img = tx.to_rgba8(rgba_gs)
    if rec.get('orient'):
        img = orient_image(img, rec['orient'])
    sx, sy = rec.get('scale', [1, 1])
    if (sx, sy) != (1, 1):
        img = orc.resize_bilinear(img, img.shape[1] * sx, img.shape[0] * sy)
    if rec.get('line_lut'):
        img = apply_line_lut(img, rec['line_lut'])
    th, tw = img.shape[:2]
    sr = rec.get('src_rect')
    u0, v0 = (sr[0], sr[1]) if sr else (0, 0)
    reps_y = int(np.ceil((v0 + rec['h']) / th))
    reps_x = int(np.ceil((u0 + rec['w']) / tw))
    blk = np.tile(img, (reps_y, reps_x, 1))
    return blk[v0:v0 + rec['h'], u0:u0 + rec['w']]


def ref_image(pc_tree, ref):
    """decoded RGBA (PS2 alpha) of a texture reference '<path in the PC tree>#<index>': an entry of a sectxm / DAT pack or, for the
    train packs (cddata/trm*/<Sec>.dat), an entry of the 50-texture directory (entry 0)."""
    path, idx = ref.rsplit('#', 1)
    with open(os.path.join(pc_tree, path), 'rb') as f:
        b = f.read()
    if '/trm' in path and 'mapdata' not in path:
        base = tx.dat_entries(b)[0][0]
        o, _s = tx.dat_entries(b, base)[int(idx)]
        return tx.decode_txm(b, base + o)[1]
    o, _s = tx.dat_entries(b)[int(idx)]
    return tx.decode_txm(b, o)[1]


def with_extra_images(pc_tree, records, images):
    """`images` ({id: rgba}) plus the pixel sources the records name that it does not hold: a record with `pixels_image` /
    `pixels_source` fills its block with another decoded image than the one the models name (the other variant's twin, an image
    of another section); module `textures_variant`."""
    need = {}
    for r in records:
        pid = r.get('pixels_image')
        if pid and pid not in images and pid not in need:
            need[pid] = r['pixels_source']
    if not need:
        return images
    out = dict(images)
    for pid, ref in need.items():
        out[pid] = ref_image(pc_tree, ref)
    return out


def compose_plane(width, height, records, images, with_alpha=True):
    """records: placement records of ONE plane; images: {image id: rgba_gs}.
    Returns (rgb (h, w, 3), alpha (h, w) or None)."""
    rgb = np.zeros((height, width, 3), np.uint8)
    alpha = np.zeros((height, width), np.uint8) if with_alpha else None
    # an alias shares the cell of its cover record and paints nothing (the cover paints it) unless `repaint`: its own picture fits the
    # ARM cell (alpha included: a shadow decal whose cover is an opaque flat image) better than the cover's, then it is painted last
    ordered = [r for r in records if r.get('status') != 'alias'] + [r for r in records if r.get('status') == 'alias' and r.get('repaint')]
    for rec in ordered:
        blk = block_pixels(images[rec.get('pixels_image') or rec['image']], rec)
        g = rec.get('gutter', 1)
        cell = np.pad(blk, ((g, g), (g, g), (0, 0)), mode='edge') if g else blk
        x0, y0 = rec['x'] - g, rec['y'] - g
        h, w = cell.shape[:2]
        cx0, cy0 = max(0, -x0), max(0, -y0)
        cx1, cy1 = min(w, width - x0), min(h, height - y0)
        if cx1 <= cx0 or cy1 <= cy0:
            continue
        rgb[y0 + cy0:y0 + cy1, x0 + cx0:x0 + cx1] = cell[cy0:cy1, cx0:cx1, :3]
        if with_alpha:
            alpha[y0 + cy0:y0 + cy1, x0 + cx0:x0 + cx1] = cell[cy0:cy1, cx0:cx1, 3]
    return rgb, alpha


def cell_mask(width, height, records):
    """the cells of the ARM-MEASURED records; `generated` records (module T `fill`: blocks placed in empty plane space for images the ARM
    atlas holds in no cell) are not ARM content and never count"""
    m = np.zeros((height, width), bool)
    for rec in records:
        if rec.get('generated'):
            continue
        g = rec.get('gutter', 1)
        m[max(0, rec['y'] - g):rec['y'] + rec['h'] + g, max(0, rec['x'] - g):rec['x'] + rec['w'] + g] = True
    return m


def verify_plane(rgb, alpha, arm_rgb, arm_alpha, records, tol=12):
    """Statistics of a composed plane against the decoded ARM plane over the placed cells."""
    m = cell_mask(rgb.shape[1], rgb.shape[0], records)
    d = rgb.astype(np.float32) - arm_rgb.astype(np.float32)
    n = int(m.sum())
    st = dict(cell_texels=n, plane_texels=int(m.size),
              rms_rgb=float(np.sqrt((d[m] ** 2).mean())) if n else None,
              frac_within_tol=float((np.abs(d[m]).max(axis=1) <= tol).mean()) if n else None)
    if alpha is not None and arm_alpha is not None and n:
        da = alpha.astype(np.float32) - arm_alpha.astype(np.float32)
        st['rms_alpha'] = float(np.sqrt((da[m] ** 2).mean()))
    # texels outside every cell: the ARM plane should be black there
    out = ~m
    st['uncovered_nonblack'] = int((arm_rgb[out].max(axis=1) > 8).sum()) if out.any() else 0
    return st


# ---------------------------------------------------------------------------
# archives: encode + container (module A's libetc / libaar when importable, the reference encoder otherwise)
# ---------------------------------------------------------------------------
def _lib():
    """(libetc, libaar) or (None, None)."""
    try:
        from aar import libaar, libetc
        return libetc, libaar
    except ImportError:
        return None, None


def car_entry(pc_tree, archive):
    """(entry name, entry id) of a car atlas archive '<Sec>Tex<D|N>.aar': '<Sec>_<D|N>.atx' and
    0x40000000 | (0x600000 + 0x200 * rank), rank = index of the section among the sorted names of
    cddata/trm (the rule holds for all 186 ARM archives)."""
    import glob
    import os
    sec, v = archive[:-8], archive[-5]
    names = sorted(os.path.basename(p)[:-4] for p in glob.glob(os.path.join(pc_tree, 'cddata', 'trm', '*.dat')))
    return '%s_%s.atx' % (sec, v), 0x40000000 | (0x600000 + 0x200 * names.index(sec))


def encode_plane(rgb, alpha, fourcc, quality='fast'):
    """Compressed payload of one plane (ETC1 stream, or EC1A = colour stream + alpha stream)."""
    h, w = rgb.shape[:2]
    libetc, _ = _lib()
    if libetc is not None:
        rgba = np.empty((h, w, 4), np.uint8)
        rgba[:, :, :3] = rgb
        rgba[:, :, 3] = alpha if alpha is not None else 255
        if fourcc == 'EC1A':
            return libetc.encode_ec1a(rgba.tobytes(), w, h, quality=quality)
        return libetc.encode_etc1(rgba.tobytes(), w, h, quality=quality)
    from . import textures_etc1 as e1
    return e1.encode_ec1a(rgb, alpha) if fourcc == 'EC1A' else e1.encode_etc1(rgb)


def build_atx(w, h, payload, fourcc):
    """The .atx bytes: ALTX header (one child without bounds) + ALIG mode 1 header + payload (the layout of
    every ARM atlas; libetc.build_atx when available)."""
    libetc, _ = _lib()
    if libetc is not None:
        return libetc.build_atx(w, h, payload, fourcc=fourcc.encode())
    import struct
    head = b'ALTX\x00\x00\x01\x00\x18\x00\x00\x00' + b'\x10\x00' + b'\x00' * 8 + b'\x04\x00'
    alig = b'ALIG' + struct.pack('<BBH', 1, 1 if fourcc == 'EC1A' else 0, 0) + fourcc.encode() + b'\x00' * 4 \
        + struct.pack('<II', w, h) + struct.pack('<HHI', 1, 32, 32)
    return head + alig + payload


def build_texture_archive(pc_tree, archive, placement, images, entry, quality='fast'):
    """Compose, encode and wrap every plane of `placement` (one placement-map dict) into the bytes of the
    .aar; `entry` = [(name, id)] per plane.  Needs module A's libaar for the container."""
    libetc, libaar = _lib()
    if libaar is None:
        raise RuntimeError('aar.libaar (module A) is required to write the .aar container')
    ents = []
    for pi, pln in enumerate(placement['planes']):
        recs = [r for r in placement['textures'] if r['plane'] == pi]
        fourcc = pln['format']
        rgb, al = compose_plane(pln['width'], pln['height'], recs, with_extra_images(pc_tree, recs, images), with_alpha=fourcc == 'EC1A')
        payload = encode_plane(rgb, al, fourcc, quality)
        atx = build_atx(pln['width'], pln['height'], payload, fourcc)
        name, eid = entry[pi]
        ents.append(libaar.AarEntry.from_data(eid, name, atx, wrap=False, flags=0x80))
    a = libaar.Aar(ents, whole_allz=libaar.is_whole_allz_name(archive), hi_flag=0)
    a.sort()
    return libaar.build_aar(a)


def equivalence(stats, rms_max=8.0, within_min=0.90, uncovered_max=0.02):
    """'equivalent' when the rebuilt plane matches the ARM plane texel-wise: rms over the placed cells <=
    rms_max, >= within_min of the cell texels within the tolerance, uncovered non-black texels <=
    uncovered_max of the cell texels."""
    ok = (stats['rms_rgb'] is not None and stats['rms_rgb'] <= rms_max and stats['frac_within_tol'] >= within_min
          and stats['uncovered_nonblack'] <= uncovered_max * max(1, stats['cell_texels']))
    return 'equivalent' if ok else 'differing'
