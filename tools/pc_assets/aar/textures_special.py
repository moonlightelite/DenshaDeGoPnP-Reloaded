"""The image entries of BGTexture.aar and Effect.aar built from PC textures (module B).

Both archives hold one small image per entry (no atlas):

  BGTexture.aar (21 ALTX entries, ids 0x40500000 + k): `kao.atx`, 14 sky textures `bg_<time>_<n>.atx`
      (ETC1 512x304) and six EC1A placards 256x32.
  Effect.aar (22 `.atx` + 21 `.aig` image entries (sun4 has no .aig) next to the ALMS / ALOD entries of module C): sun / moon /
      flare / rain sprites, as ETC1 or EC1A ALTX files and as raw BGRA ALIG images.

What the PC release provides (measured against the ARM files, rms of the colours under the ARM alpha):

  exact (PC texture re-encoded, at the ETC1 floor): kao.atx = cddata/bg/*.dat entry 4; skies morning_1/2,
      evening_1/2/3, noon_1/2/3 = entry 3 of bgMorning1/2, bgEven1/2/3, bgNoon1/2/3; the A placards BILD01A /
      BILD02A / YAMA01A = entries 5 / 6 / 7 (the PC alpha is the silhouette mask); Effect: moon1, moon2, rain32,
      rainn, sun1, sun2, sun3, sun4, sun5, train__front_flare (+ their .aig).
  substitute (the ARM art is different, the PC counterpart of the same name is the closest picture):
      skies morning_3, night_1, night_2, cloudy_1/2/3 = the PC sky of the same name.
  approximate: the night placards BILD01B / BILD02B / YAMA01B = the day placard's silhouette (alpha) with
      darkened colours (the ARM night art has lit windows; no PC source).
  substitute (different ARM art, the PC texture of the same family): Effect sun, sun128, moon0, sun_flare1/3/5/6.
  placeholder (no PC source, `aar.textures_placeholder`): Effect sun_flare4/7, turnli0/1/2 (soft glows).

`bg_entries` / `effect_entries` return [(name, key, kind, rgba, fourcc, origin)]; `entry_bytes` encodes one
entry (ETC1 / EC1A ALTX file or BGRA ALIG).  Entry ids are not decided here: BGTexture's follow the ARM order
(0x40500000 + k); Effect's are tied to the model keys of module C.
"""

import struct

import numpy as np

from . import textures as tx
from . import textures_build as bd
from . import textures_place as pl
from . import textures_placeholder as ph

SKY_FILES = {'morning': 'Morning', 'evening': 'Even', 'noon': 'Noon', 'night': 'Night', 'cloudy': 'Cloudy'}
SKY_ORDER = [('morning', 1), ('morning', 2), ('morning', 3), ('evening', 1), ('evening', 2), ('evening', 3),
             ('noon', 1), ('noon', 2), ('noon', 3), ('night', 1), ('night', 2), ('cloudy', 1), ('cloudy', 2), ('cloudy', 3)]
# The skies whose ARM art differs from the PC one (morning_3, night_1, night_2, cloudy_1 / 2 / 3: the same cloud pictures re-graded and, near the
# horizon, re-authored) use the PC sky OF THE SAME NAME (what the PC game shows for that bg_light_no).  Earlier waves replaced three of them by the
# nearest of the other PC skies, a table measured against the ARM pictures; that is ARM-derived data and was removed: the optional `sky_grades.json`
# metadata (`fit_sky_grades`) supersedes it with a per-row colour grade of the same-name sky.
SKY_SUBSTITUTE = {}
# the sky textures whose ARM picture is the PC one (the others are different art)
SKY_EXACT = {('morning', 1), ('morning', 2), ('evening', 1), ('evening', 2), ('evening', 3), ('noon', 1), ('noon', 2), ('noon', 3)}
PLACARDS = [('BILD01A', 5), ('BILD01B', 5), ('BILD02A', 6), ('BILD02B', 6), ('YAMA01A', 7), ('YAMA01B', 7)]
# night tone of a day placard (fit over the three A/B pairs, opaque texels; only a stand-in for the ARM night art)
NIGHT_GAIN = (0.33, 0.33, 0.28)
NIGHT_OFFSET = (-11.0, -16.0, -14.0)

# Effect: (entry name, PC source file, PC entry index) for the textures the PC provides
EFFECT_PC = {
    'moon1': ('cddata/3d/effect/sun_flare_txm.dat', 0), 'moon2': ('cddata/3d/effect/sun_flare_txm.dat', 1),
    'rain32': ('cddata/3d/effect/rain_txm.dat', 0), 'rainn': ('cddata/3d/effect/rain_txm.dat', 1),
    'train__front_flare': ('cddata/3d/effect/rain_txm.dat', 2),
    'sun1': ('cddata/3d/effect/sun_flare_txm.dat', 5), 'sun2': ('cddata/3d/effect/sun_flare_txm.dat', 6),
    'sun3': ('cddata/3d/effect/sun_flare_txm.dat', 7), 'sun4': ('cddata/3d/effect/sun_flare_txm.dat', 8),
    'sun5': ('cddata/3d/effect/sun_flare_txm.dat', 9),
}
# effect images whose ARM art differs from the PS2 one: the PC texture of the same family is the closest picture
# (rms 14..40 against the ARM image; entry name -> (PC source, entry)); all ETC1 (no alpha) in the ARM file
EFFECT_SUBSTITUTE = {
    'sun': ('cddata/3d/effect/sun_flare_txm.dat', 6), 'sun128': ('cddata/3d/effect/sun_flare_txm.dat', 6),
    'moon0': ('cddata/3d/effect/sun_flare_txm.dat', 0), 'sun_flare1': ('cddata/3d/effect/sun_flare_txm.dat', 2),
    'sun_flare3': ('cddata/3d/effect/sun_flare_txm.dat', 4), 'sun_flare5': ('cddata/3d/effect/sun_flare_txm.dat', 2),
    'sun_flare6': ('cddata/3d/effect/sun_flare_txm.dat', 3),
}
# (name, width, height, ARM format of the .atx, glow colour) of the effect images without any usable PC source
# colour None = solid black: sun_flare4 / sun_flare7 are additive flare images that the ARM authored (nearly) black (measured mean 2 / 0; the original never
# requests them: `local/research/pc_assets_aar_ma_2026-11-14.md`), so black is the neutral stand-in (rms 6 / 0 against the ARM texels, a glow would be visible)
EFFECT_PLACEHOLDER = [
    ('sun_flare4', 64, 64, 'ETC1', None), ('sun_flare7', 64, 64, 'ETC1', None),
    ('turnli0', 64, 64, 'ETC1', (255, 160, 40)), ('turnli1', 64, 64, 'ETC1', (255, 160, 40)),
    ('turnli2', 64, 64, 'ETC1', (255, 160, 40)),
]


NO_AIG = {'sun4'}                     # the one effect image that has an .atx but no .aig in the ARM file


def _pc_dict(pc_tree, builder):
    return {src: dict(texs) for src, texs in builder(pc_tree)}


def night_placard(rgba_gs):
    """Dark stand-in for the ARM night placard from the day placard (same silhouette alpha)."""
    out = tx.to_rgba8(rgba_gs).astype(np.float32)
    for c in range(3):
        out[:, :, c] = np.clip(out[:, :, c] * NIGHT_GAIN[c] + NIGHT_OFFSET[c], 0, 255)
    return np.clip(np.rint(out), 0, 255).astype(np.uint8)


# ---------------------------------------------------------------------------
# colour grade of the six skies whose ARM picture is a re-graded / re-authored version of a PC sky (optional ARM metadata, `aar.arm_metadata`)
# ---------------------------------------------------------------------------
GRADE_GRID = (64, 38)


def _row_fit(p, a, smooth=6, ridge=50.0):
    """per row and channel affine map (gain, offset) of the PC sky `p` onto the ARM sky `a` (float (h, w, 3)), gain clamped to 0..3, smoothed over rows"""
    h = p.shape[0]
    xm, ym = p.mean(axis=1), a.mean(axis=1)                       # (h, 3)
    cov = ((p - xm[:, None, :]) * (a - ym[:, None, :])).mean(axis=1)
    var = ((p - xm[:, None, :]) ** 2).mean(axis=1)
    g = np.clip(cov / (var + ridge), 0.0, 3.0)
    o = ym - g * xm
    k = np.ones(2 * smooth + 1) / (2 * smooth + 1)
    for arr in (g, o):
        for c in range(3):
            arr[:, c] = np.convolve(np.pad(arr[:, c], smooth, mode='edge'), k, mode='valid')
    return g, o


def _grid(img, w, h):
    from PIL import Image
    return np.asarray(Image.fromarray(np.clip(np.rint(img), 0, 255).astype(np.uint8)).resize((w, h), Image.BOX)).astype(np.float64)


def _up(small, w, h):
    from PIL import Image
    return np.dstack([np.asarray(Image.fromarray(small[:, :, c].astype(np.float32), mode='F').resize((w, h), Image.BICUBIC)) for c in range(3)])


def apply_sky_grade(pc_rgb, grade):
    """the PC sky graded like the ARM picture: per-row affine map, plus the low-resolution colour difference to the ARM picture (grid of GRADE_GRID)"""
    p = pc_rgb.astype(np.float64)
    g, o = np.asarray(grade['gain']), np.asarray(grade['offset'])
    q = np.clip(p * g[:, None, :] + o[:, None, :], 0, 255)
    low = np.asarray(grade['low'], np.float64)                    # ARM picture on the grid
    w, h = GRADE_GRID
    q = np.clip(q + _up(low - _grid(q, w, h), p.shape[1], p.shape[0]), 0, 255)
    return np.rint(q).astype(np.uint8)


def fit_sky_grades(arm_data, pc_tree):
    """Dev time: {entry name: grade} for the skies of `SKY_ORDER` not in `SKY_EXACT`: the PC sky of the same name, per-row affine map + low-resolution
    colour of the ARM picture (numbers only, a 64 x 38 thumbnail: outside git, see `aar.arm_metadata`)"""
    import os
    from . import textures_oracle as orc
    arm = {im['entry']: im for im in orc.read_arm_textures(os.path.join(arm_data, 'BGTexture.aar'))}
    bg = _pc_dict(pc_tree, pl.bg_sources)
    out = {}
    for tod, n in SKY_ORDER:
        if (tod, n) in SKY_EXACT:
            continue
        name = 'bg_%s_%d.atx' % (tod, n)
        p = tx.to_rgba8(bg['cddata/bg/bg%s%d.dat' % (SKY_FILES[tod], n)][3])[:, :, :3].astype(np.float64)
        a = arm[name]['rgb'].astype(np.float64)
        g, o = _row_fit(p, a)
        out[name] = dict(gain=np.round(g, 3).tolist(), offset=np.round(o, 1).tolist(), low=np.rint(_grid(a, *GRADE_GRID)).astype(int).tolist())
    return out


def bg_entries(pc_tree, grades=None):
    """The 21 entries of BGTexture.aar in ARM order: [(name, key, rgba uint8 (alpha 0..255), fourcc, origin)].  `grades` = optional ARM metadata
    (`fit_sky_grades`): the six skies with different ARM art are then the same-name PC sky with that grade (origin 'pc_graded'), else the nearest
    PC sky unchanged (origin 'pc_substitute')."""
    bg = _pc_dict(pc_tree, pl.bg_sources)
    out = []
    face = bg['cddata/bg/bgNoon1.dat'][4]
    out.append(('kao.atx', 0, tx.to_rgba8(face), 'ETC1', 'pc_exact'))
    k = 1
    for tod, n in SKY_ORDER:
        name = 'bg_%s_%d.atx' % (tod, n)
        if grades and name in grades and (tod, n) not in SKY_EXACT:
            sky = tx.to_rgba8(bg['cddata/bg/bg%s%d.dat' % (SKY_FILES[tod], n)][3])
            sky = np.concatenate([apply_sky_grade(sky[:, :, :3], grades[name]), sky[:, :, 3:]], axis=2)
            out.append((name, k, sky, 'ETC1', 'pc_graded'))
            k += 1
            continue
        sky = bg['cddata/bg/%s.dat' % SKY_SUBSTITUTE.get((tod, n), 'bg%s%d' % (SKY_FILES[tod], n))][3]
        out.append((name, k, tx.to_rgba8(sky), 'ETC1',
                    'pc_exact' if (tod, n) in SKY_EXACT else 'pc_substitute'))
        k += 1
    for name, idx in PLACARDS:
        strip = bg['cddata/bg/bgNoon1.dat'][idx]
        if name.endswith('B'):
            out.append(('%s.atx' % name, k, night_placard(strip), 'EC1A', 'derived_approx'))
        else:
            out.append(('%s.atx' % name, k, tx.to_rgba8(strip), 'EC1A', 'pc_exact'))
        k += 1
    return out


def effect_entries(pc_tree):
    """The image entries of Effect.aar: [(name, kind 'atx'|'aig', rgba uint8, fourcc, origin)]; the ETC1 / EC1A
    format of the .atx follows the ARM file (EC1A when the image has an alpha plane)."""
    srcs = _pc_dict(pc_tree, pl.effect_sources)
    out = []
    for name, (src, idx) in sorted(EFFECT_PC.items()):
        rgba = tx.to_rgba8(srcs[src][idx])
        has_alpha = bool((rgba[:, :, 3] < 255).any())
        out.append((name, 'atx', rgba, 'EC1A' if has_alpha else 'ETC1', 'pc_exact'))
        if name not in NO_AIG:
            out.append((name, 'aig', rgba, 'BGRA', 'pc_exact'))
    for name, (src, idx) in sorted(EFFECT_SUBSTITUTE.items()):
        rgba = tx.to_rgba8(srcs[src][idx])
        rgba[:, :, 3] = 255                                     # the ARM image is ETC1 (no alpha)
        out.append((name, 'atx', rgba, 'ETC1', 'pc_substitute'))
        out.append((name, 'aig', rgba, 'BGRA', 'pc_substitute'))
    for name, w, h, fmt, col in EFFECT_PLACEHOLDER:
        if col is None:
            rgba = np.zeros((h, w, 4), np.uint8)
            rgba[:, :, 3] = 255
            out.append((name, 'atx', rgba, fmt, 'placeholder'))
            out.append((name, 'aig', rgba, 'BGRA', 'placeholder'))
            continue
        rgb, a = ph.glow(w, h, col)
        # the ETC1 effect images carry no alpha: they are blended additively, so the glow is premultiplied on black
        rgb = np.rint(rgb.astype(np.float32) * (a[:, :, None] / 255.0) * 0.5).astype(np.uint8)
        rgba = np.concatenate([rgb, np.full((h, w, 1), 255, np.uint8)], axis=2)
        out.append((name, 'atx', rgba, fmt, 'placeholder'))
        out.append((name, 'aig', rgba, 'BGRA', 'placeholder'))
    return out


def build_aig(rgba):
    """BGRA ALIG file (mode 1, 32 byte header, raw BGRA texels; flags 1 when any alpha < 255)."""
    h, w = rgba.shape[:2]
    flags = 1 if (rgba[:, :, 3] < 255).any() else 0
    head = b'ALIG' + struct.pack('<BBH', 1, flags, 0) + b'BGRA' + b'\x00' * 4 + struct.pack('<II', w, h) \
        + struct.pack('<HHI', 1, 32, 32)
    bgra = np.empty_like(rgba)
    bgra[:, :, 0], bgra[:, :, 1], bgra[:, :, 2], bgra[:, :, 3] = rgba[:, :, 2], rgba[:, :, 1], rgba[:, :, 0], rgba[:, :, 3]
    return head + bgra.tobytes()


def entry_bytes(rgba, fourcc, kind='atx', quality='fast'):
    """Bytes of one image entry: an ALTX file (ETC1 / EC1A) or a BGRA ALIG image."""
    h, w = rgba.shape[:2]
    if kind == 'aig' or fourcc == 'BGRA':
        return build_aig(rgba)
    if (w % 4) or (h % 4):
        raise ValueError('ETC1 images need sizes that are multiples of 4')
    payload = bd.encode_plane(rgba[:, :, :3], rgba[:, :, 3] if fourcc == 'EC1A' else None, fourcc, quality)
    return bd.build_atx(w, h, payload, fourcc)


def build_bgtexture(pc_tree, quality='fast', grades=None):
    """Bytes of the whole BGTexture.aar (needs module A's libaar): the 21 image entries of `bg_entries`,
    ids 0x40500000 + k, names as in the ARM file, ALLZ wrapping per `libaar.default_wrap`."""
    libetc, libaar = bd._lib()
    if libaar is None:
        raise RuntimeError('aar.libaar (module A) is required to write the .aar container')
    ents = []
    for name, key, rgba, fourcc, origin in bg_entries(pc_tree, grades):
        data = entry_bytes(rgba, fourcc, 'atx', quality)
        ents.append(libaar.AarEntry.from_data(0x40500000 + key, name, data,
                                              wrap=libaar.default_wrap('BGTexture.aar', name), flags=0x80))
    a = libaar.Aar(ents, whole_allz=libaar.is_whole_allz_name('BGTexture.aar'), hi_flag=0)
    a.sort()
    return libaar.build_aar(a)


# ---------------------------------------------------------------------------
# Effect.aar: the image entries (ids measured on the ARM file; the ALMS / ALOD entries are module C's)
# ---------------------------------------------------------------------------
# .atx id = 0x40530000 + index of the name in the ALPHABETICAL list of the 22 names; .aig id = 0x42530000 + 0x10 * position in the
# authoring order below (sun4 has no .aig but keeps its slot; the first two are 0x00 / 0x10, the rest follow with step 0x10)
EFFECT_AIG_ORDER = ['rain32', 'rainn', 'moon0', 'moon1', 'moon2', 'sun', 'sun2', 'sun3', 'sun1', 'sun128', 'sun5', 'sun4',
                    'sun_flare1', 'sun_flare3', 'sun_flare4', 'sun_flare5', 'sun_flare6', 'sun_flare7', 'train__front_flare',
                    'turnli0', 'turnli1', 'turnli2']


def effect_ids(name, kind):
    """Full entry id of an Effect.aar image entry ('atx' | 'aig')."""
    if kind == 'atx':
        return 0x40530000 + sorted(EFFECT_AIG_ORDER).index(name)
    return 0x42530000 + 0x10 * EFFECT_AIG_ORDER.index(name)


def build_effect_images(pc_tree, quality='fast'):
    """Bytes of `Effect.images.aar`: the 22 .atx and 21 .aig image entries of Effect.aar (ids / names / wrapping as in the ARM file);
    module C's model entries are merged in by the caller."""
    libetc, libaar = bd._lib()
    if libaar is None:
        raise RuntimeError('aar.libaar (module A) is required to write the .aar container')
    ents = []
    for name, kind, rgba, fourcc, origin in effect_entries(pc_tree):
        data = entry_bytes(rgba, fourcc, kind, quality)
        fn = '%s.%s' % (name, kind)
        ents.append(libaar.AarEntry.from_data(effect_ids(name, kind), fn, data, wrap=libaar.default_wrap('Effect.aar', fn), flags=0x80))
    a = libaar.Aar(ents, whole_allz=False, hi_flag=0)
    a.sort()
    return libaar.build_aar(a)
