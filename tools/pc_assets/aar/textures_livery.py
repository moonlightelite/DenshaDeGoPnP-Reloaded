"""The ARM-repainted car pieces (livery): per-scanline colour tables, the `approximate` tier (module CA, development-time oracle: reads the ARM Data).

Finding (note `local/research/aar_cars_ca_2026-11-14.md`, section 3): a few pieces of the car atlases (50 of 6,756 records, 0.96 % of the cell texels) are the SAME
drawing as the PS2 picture, repainted by the ARM's artist in axis-aligned rectangles; inside the rectangles the colour is a function of (scanline, PC colour), not of
the PC colour alone (Tok11_1 tx 33: global colour table rms 39.1, (row, colour) table 11.7, PC picture 58.2).  No PC data carries that repaint, so the PC-only build
keeps the PC picture (`approximate: true`); this module measures the table from the ARM atlas and stores it in the record (`line_lut`, read by
`textures_build.block_pixels`), an ARM-DERIVED metadata tier that is reported apart (never in a PC-only figure).

    python3 aar/textures_livery.py fit --pc-tree PC --arm-data ARM --placement DIR --out DIR2 [--only Tok11_1 ...]

For every record marked `approximate` (module CA's `mark_baked`: rms >= 25 against the ARM cell) the record's block is compared with the ARM texels; when a table
`line_lut` (rows of the tile -> [[pr, pg, pb, r, g, b], ...], identity entries left out) lowers the rms of the block to at most `GAIN` of the PC picture's, the table
is stored.  Pieces whose ARM cell is blank (RGB <= 12: the blanked advertisement pictures) get `blank: true` (the cell is built transparent black); the others stay the PC picture.
"""

import argparse
import json
import os
import sys

import numpy as np

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(_HERE))

from aar import textures as T  # noqa: E402
from aar import textures_build as bd  # noqa: E402
from aar import textures_oracle as orc  # noqa: E402
from aar import textures_place as pl  # noqa: E402

MAX_ENTRY_FRAC = 0.08   # a table with more entries than this share of the tile's texels stores the ARM picture, not a recolour of the PC drawing
GAIN = 0.7          # a table is kept when the rms of the recoloured block is below GAIN x the PC picture's rms
MIN_RMS = 25.0      # only pieces that differ from the ARM cell
MIN_DIFF = 6        # table entries that change a channel by less than this are identity


def fit_line_lut(tile_rgba8, arm_rgb, u0, v0, w, h):
    """tile_rgba8: (th, tw, 4) PC tile (0..255 alpha); arm_rgb: (h, w, 3) the ARM cell of the block; (u0, v0) the block's phase inside the tile (src_rect).
    -> ({row: [[pr, pg, pb, r, g, b], ...]}, rms of the PC picture, rms of the recoloured block) over the opaque texels"""
    th, tw = tile_rgba8.shape[:2]
    jj, ii = np.mgrid[0:h, 0:w]
    ty = (jj + v0) % th
    tx = (ii + u0) % tw
    pc = tile_rgba8[ty, tx]                              # (h, w, 4) the block as the builder tiles it
    opaque = pc[:, :, 3] > 100
    if not opaque.any():
        return {}, 0.0, 0.0
    key_rgb = (pc[:, :, 0].astype(np.int64) << 16) | (pc[:, :, 1].astype(np.int64) << 8) | pc[:, :, 2].astype(np.int64)
    key = ty.astype(np.int64) * (1 << 24) + key_rgb
    arm = arm_rgb.astype(np.float64)
    sel = opaque
    k = key[sel]
    a = arm[sel]
    order = np.argsort(k, kind='stable')
    ks, as_ = k[order], a[order]
    bounds = np.flatnonzero(np.diff(ks)) + 1
    starts = np.concatenate([[0], bounds])
    ends = np.concatenate([bounds, [len(ks)]])
    lut = {}
    for s0, e0 in zip(starts, ends):
        m = as_[s0:e0].mean(axis=0)
        kk = int(ks[s0])
        row, rgb = kk >> 24, kk & 0xffffff
        pr, pg, pb = rgb >> 16, (rgb >> 8) & 255, rgb & 255
        if np.abs(m - np.array([pr, pg, pb])).max() >= MIN_DIFF:
            lut.setdefault(str(int(row)), []).append([int(pr), int(pg), int(pb)] + [int(round(c)) for c in m])
    before = float(np.sqrt(((arm[sel] - pc[:, :, :3][sel].astype(np.float64)) ** 2).mean()))
    # recolour through the table as the builder does (table entries only; the rest stays)
    rec_img = bd.apply_line_lut(tile_rgba8, lut)
    rec_blk = rec_img[ty, tx][:, :, :3].astype(np.float64)
    after = float(np.sqrt(((arm[sel] - rec_blk[sel]) ** 2).mean()))
    return lut, before, after


def fit_map(pc_tree, arm_data, name, night, placement):
    """annotate the `approximate` records of one car map (dict) with `line_lut`; -> (n records fitted, [(pc_index, before, after)])"""
    planes = orc.read_arm_textures(os.path.join(arm_data, '%sTex%s.aar' % (name, 'N' if night else 'D')))
    rgb = planes[0]['rgb']
    tiles = {}
    for _src, lst in pl.car_sources(pc_tree, name, night):
        for i, rgba in lst:
            tiles[i] = T.to_rgba8(rgba)
    done = []
    for r in placement['textures']:
        if not r.get('approximate') or r.get('scale', [1, 1]) != [1, 1]:
            continue
        tile = tiles.get(r['pc_index'])
        if tile is None:
            continue
        x, y, w, h = r['x'], r['y'], r['w'], r['h']
        if y + h > rgb.shape[0] or x + w > rgb.shape[1]:
            continue
        cell = rgb[y:y + h, x:x + w]
        if cell.max() <= 12:            # blank in the ARM (blanked advertisement): the cell is painted transparent black (`blank`, textures_build.block_pixels)
            r['blank'] = True
            done.append((r['pc_index'], 'blank', 0, 0))
            continue
        sr = r.get('src_rect') or [0, 0, w, h]
        lut, before, after = fit_line_lut(tile, cell, sr[0], sr[1], w, h)
        nent = sum(len(v) for v in lut.values())
        if before >= MIN_RMS and lut and after <= GAIN * before and nent <= MAX_ENTRY_FRAC * tile.shape[0] * tile.shape[1]:
            r['line_lut'] = lut
            r['line_lut_rms'] = [round(before, 1), round(after, 1)]
            done.append((r['pc_index'], round(before, 1), round(after, 1), nent))
    return len(done), done


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    f = sub.add_parser('fit')
    f.add_argument('--pc-tree', required=True)
    f.add_argument('--arm-data', required=True)
    f.add_argument('--placement', required=True, help='directory of <Car>Tex{D,N}.json whose pieces carry `approximate`')
    f.add_argument('--out', required=True)
    f.add_argument('--only', nargs='*')
    a = ap.parse_args(argv)
    os.makedirs(a.out, exist_ok=True)
    tot = 0
    for fn in sorted(os.listdir(a.placement)):
        if not (fn.endswith('TexD.json') or fn.endswith('TexN.json')) or fn.startswith(('Yamanote', 'Chuo', 'Osaka', 'Tokaido', 'Join')):
            continue
        name = fn[:-9]
        if a.only and name not in a.only:
            continue
        with open(os.path.join(a.placement, fn)) as fh:
            d = json.load(fh)
        if not any(r.get('approximate') for r in d['textures']):
            continue
        n, done = fit_map(a.pc_tree, a.arm_data, name, fn.endswith('TexN.json'), d)
        if n:
            with open(os.path.join(a.out, fn), 'w') as fh:
                json.dump(d, fh)
            print('%s: %d pieces with a line table %s' % (fn, n, done))
            tot += n
    print('total', tot)
    return 0


if __name__ == '__main__':
    sys.exit(main())
