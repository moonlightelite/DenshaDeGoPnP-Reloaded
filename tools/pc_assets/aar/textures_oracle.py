"""ARM atlas readers (the development-time oracle) and the placement matcher (module B).

The ARM Data tree is only an ORACLE here: the converter that ships never reads it.  This module

  * reads an ARM texture archive (ALAR v2/v3 container -> ALTX -> ALIG ETC1 / EC1A / BGRA image) into
    numpy planes (`read_arm_textures`);
  * finds, for a set of candidate PC textures, where each one sits in a decoded plane
    (`PlaneMatcher`): ETC1-tolerant template matching with an anchor index over the aligned 4x4 block
    statistics of the plane, verified by the RGB rms of the whole template;
  * measures, around a matched tile, how far the periodic repetition of the texture extends
    (`tile_extent`): the ARM tool tiles a texture n x m times where the model's UVs repeat it.

Requires numpy and scipy (scipy.spatial.cKDTree, scipy.signal.fftconvolve).
"""

import os
import struct
import sys

import numpy as np

from . import textures_etc1 as e1

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(_HERE))
import allz  # noqa: E402  (tools/pc_assets/allz.py)


# ---------------------------------------------------------------------------
# ARM archive / ALTX / ALIG reading
# ---------------------------------------------------------------------------
def read_alar(path):
    """-> (data, [entry dict(id, off, size, flags, name)]) of an ALAR v2/v3 archive (ALLZ-wrapped files ok)."""
    with open(path, 'rb') as f:
        d = f.read()
    if d[:4] == b'ALLZ':
        d = allz.decompress(d)
    if d[:4] != b'ALAR':
        raise ValueError('not an ALAR archive: %s' % path)
    ver = d[4]
    n = struct.unpack_from('<H', d, 6)[0]
    ents = []
    for i in range(n):
        if ver == 3:
            o = struct.unpack_from('<H', d, 18 + 2 * i)[0]
        elif ver == 2:
            o = 16 + 16 * i
        else:
            raise ValueError('unsupported ALAR version %d' % ver)
        id_, off, sz, rf = struct.unpack_from('<IIII', d, o)
        name = None
        if rf & 0x80000000:
            if ver == 3:
                e = d.index(b'\0', o + 18)
                name = d[o + 18:e].decode('latin1')
            else:
                e = d.index(b'\0', off - 0x22)
                name = d[off - 0x22:e].decode('latin1')
        ents.append(dict(id=id_, off=off, size=sz, flags=rf, name=name))
    return d, ents


def alar_entry(d, e):
    b = d[e['off']:e['off'] + e['size']]
    if b[:4] == b'ALLZ':
        b = allz.decompress(b)
    return b


def parse_alig(b, off=0):
    """ALIG header -> dict(mode, flags, fourcc, w, h, mips, data_off) (data_off absolute)."""
    if b[off:off + 4] != b'ALIG':
        raise ValueError('not an ALIG image')
    mode = b[off + 4]
    fl = b[off + 5]
    four = bytes(b[off + 8:off + 12])
    if mode == 1:
        w, h = struct.unpack_from('<II', b, off + 0x10)
        mips = struct.unpack_from('<H', b, off + 0x18)[0]
        first = struct.unpack_from('<I', b, off + 0x1c)[0]
    elif mode == 0:
        w, h = struct.unpack_from('<II', b, off + 0x10)
        mips = 1
        first = struct.unpack_from('<H', b, off + 0x1a)[0]
    else:
        raise ValueError('unsupported ALIG layout mode %d' % mode)
    return dict(mode=mode, flags=fl, fourcc=four, w=w, h=h, mips=mips, data_off=off + first)


_LIBETC = []


def _libetc():
    """module A's libetc (compiled decoder) or None."""
    if not _LIBETC:
        try:
            from aar import libetc
            _LIBETC.append(libetc)
        except ImportError:
            _LIBETC.append(None)
    return _LIBETC[0]


def decode_alig(b, off=0):
    """Decode mip 0 of an ALIG image -> dict(fourcc, w, h, rgb, alpha or None)."""
    a = parse_alig(b, off)
    w, h, p = a['w'], a['h'], a['data_off']
    four = a['fourcc']
    lib = _libetc()
    if four == b'ETC1':
        if lib is not None:      # module A's compiled decoder (identical result, ~50x faster)
            rgb = np.frombuffer(lib.decode_etc1(bytes(memoryview(b)[p:p + w * h // 2]), w, h, channels=3), np.uint8).reshape(h, w, 3)
            return dict(fourcc=four, w=w, h=h, rgb=rgb.copy(), alpha=None)
        return dict(fourcc=four, w=w, h=h, rgb=e1.decode_etc1(memoryview(b)[p:], w, h), alpha=None)
    if four == b'EC1A':
        if lib is not None:
            rgba = np.frombuffer(lib.decode_ec1a(bytes(memoryview(b)[p:p + w * h]), w, h), np.uint8).reshape(h, w, 4)
            return dict(fourcc=four, w=w, h=h, rgb=rgba[:, :, :3].copy(), alpha=rgba[:, :, 3].copy())
        rgb, al = e1.decode_ec1a(memoryview(b)[p:], w, h)
        return dict(fourcc=four, w=w, h=h, rgb=rgb, alpha=al)
    if four == b'BGRA':
        px = np.frombuffer(b, np.uint8, w * h * 4, p).reshape(h, w, 4)
        return dict(fourcc=four, w=w, h=h, rgb=px[:, :, 2::-1].copy(), alpha=px[:, :, 3].copy())
    raise ValueError('unsupported ALIG fourcc %r' % four)


def altx_image_offset(b):
    if b[:4] != b'ALTX':
        raise ValueError('not an ALTX container')
    return struct.unpack_from('<I', b, 8)[0]


def parse_altx_children(b):
    """The child descriptors of an ALTX container (the loader's law: src/assets/altx_atlas.h):
    [dict(id, flags, bounds [(x, y, w, h)], centers [(cx, cy)])]."""
    if b[:4] != b'ALTX':
        raise ValueError('not an ALTX container')
    mode = b[4]
    count = struct.unpack_from('<H', b, 6)[0]
    kids = []
    running = 0
    for i in range(count):
        e = struct.unpack_from('<H', b, 12 + 2 * i)[0]
        if mode == 0:
            p = e
        else:
            running += e
            p = running
        cid, nb = struct.unpack_from('<IH', b, p)
        fl = b[p + 6]
        bounds = [struct.unpack_from('<4H', b, p + 8 + 8 * k) for k in range(nb)]
        centers = []
        if fl & 2:
            q = p + (nb + 1) * 8
            centers = [struct.unpack_from('<2h', b, q + 4 * k) for k in range(nb)]
        kids.append(dict(id=cid, flags=fl, bounds=bounds, centers=centers))
    return kids


def read_arm_textures(path, only_altx=True):
    """Decode every image entry of an ARM texture archive.

    -> [dict(entry, id, fourcc, w, h, rgb, alpha)] (ALTX entries; ALIG entries too unless only_altx)."""
    d, ents = read_alar(path)
    out = []
    for e in ents:
        b = alar_entry(d, e)
        if b[:4] == b'ALTX':
            img = decode_alig(b, altx_image_offset(b))
        elif b[:4] == b'ALIG' and not only_altx:
            img = decode_alig(b, 0)
        else:
            continue
        img.update(entry=e['name'], id=e['id'])
        out.append(img)
    return out


# ---------------------------------------------------------------------------
# metrics
# ---------------------------------------------------------------------------
def rms(a, b):
    return float(np.sqrt(((a.astype(np.float32) - b.astype(np.float32)) ** 2).mean()))


# ---------------------------------------------------------------------------
# resampling used by the ARM tool for some tiled textures (measured: x2 bilinear)
# ---------------------------------------------------------------------------
def resize_bilinear(img, new_w, new_h):
    """Half-pixel-centre bilinear resize of a uint8 (h, w, c) image (the filter of PIL's BILINEAR for
    upscaling); used to test the 'stretched tile' hypothesis."""
    h, w = img.shape[:2]
    if (w, h) == (new_w, new_h):
        return img
    x = (np.arange(new_w) + 0.5) * w / new_w - 0.5
    y = (np.arange(new_h) + 0.5) * h / new_h - 0.5
    x0 = np.clip(np.floor(x).astype(int), 0, w - 1)
    x1 = np.clip(x0 + 1, 0, w - 1)
    y0 = np.clip(np.floor(y).astype(int), 0, h - 1)
    y1 = np.clip(y0 + 1, 0, h - 1)
    fx = np.clip(x - np.floor(x), 0, 1)[None, :, None]
    fy = np.clip(y - np.floor(y), 0, 1)[:, None, None]
    f = img.astype(np.float32)
    top = f[y0][:, x0] * (1 - fx) + f[y0][:, x1] * fx
    bot = f[y1][:, x0] * (1 - fx) + f[y1][:, x1] * fx
    return np.clip(np.rint(top * (1 - fy) + bot * fy), 0, 255).astype(np.uint8)


# ---------------------------------------------------------------------------
# anchor-indexed template matching on a decoded plane
# ---------------------------------------------------------------------------
class PlaneMatcher:
    """Locate templates in decoded RGB planes, tolerant to the ETC1 error of the planes.

    The planes are indexed by the statistics of their aligned 4x4 blocks (the four 2x2 quadrant means of
    each colour channel, 12 numbers; one KD-tree over all planes).  A template placed at an unknown
    offset (X, Y) shows, for each of the 16 classes of (X mod 4, Y mod 4), its own 4x4 windows at block
    alignment; a few distinctive windows per class are looked up in the index and vote for (plane, X, Y);
    the votes are verified by the rms of the whole template against the plane."""

    def __init__(self, planes):
        from scipy.spatial import cKDTree
        if isinstance(planes, np.ndarray):
            planes = [planes]
        self.planes = list(planes)
        feats, self.dims, self.starts = [], [], [0]
        for rgb in self.planes:
            H, W = rgb.shape[:2]
            bx, by = W // 4, H // 4
            feats.append(self._block_features(rgb[:by * 4, :bx * 4]))
            self.dims.append((H, W, bx, by))
            self.starts.append(self.starts[-1] + bx * by)
        self.starts = np.array(self.starts)
        self.feat = np.concatenate(feats) if len(feats) > 1 else feats[0]
        self.tree = cKDTree(self.feat)

    def _gid(self, idx):
        """index into the tree -> global aligned-block number (identity unless a subset of the blocks is indexed)"""
        return idx

    @staticmethod
    def _block_features(img):
        h, w = img.shape[:2]
        f = img.astype(np.float32).reshape(h // 4, 2, 2, w // 4, 2, 2, 3)   # by, qy, ry, bx, qx, rx, c
        q = f.mean(axis=(2, 5))                                              # by, qy, bx, qx, c
        return q.transpose(0, 2, 1, 3, 4).reshape(-1, 12)

    @staticmethod
    def window_features(img):
        """features of every 4x4 window of a template at every offset: shape (h-3, w-3, 12)."""
        f = img.astype(np.float32)
        h, w = f.shape[:2]
        c = np.pad(f.cumsum(0).cumsum(1), ((1, 0), (1, 0), (0, 0)))

        def box(y, x, hh, ww):
            return (c[y + hh:y + hh + (h - 3), x + ww:x + ww + (w - 3)] - c[y:y + (h - 3), x + ww:x + ww + (w - 3)]
                    - c[y + hh:y + hh + (h - 3), x:x + (w - 3)] + c[y:y + (h - 3), x:x + (w - 3)]) / (hh * ww)
        out = np.empty((h - 3, w - 3, 12), np.float32)
        k = 0
        for qy in (0, 2):
            for qx in (0, 2):
                out[:, :, k * 3:(k + 1) * 3] = box(qy, qx, 2, 2)
                k += 1
        return out

    @staticmethod
    def _anchor_scores(wf):
        """How informative is each window of the template: distance (in feature space) to the nearest
        *different* window feature, zero when the same feature (to 1 level) occurs more than once in the
        template (repetitive structure -- window rows of a carriage side, brick courses, flat areas --
        would flood the index lookup with ties), plus a quarter of the window's own contrast.  Computed on
        every second window position; returns an array shaped like wf's two leading dimensions."""
        from scipy.spatial import cKDTree
        hh, ww = wf.shape[:2]
        sub = wf[::2, ::2]
        h2, w2 = sub.shape[:2]
        flat = sub.reshape(-1, 12)
        contrast = flat.reshape(-1, 4, 3).std(axis=1).sum(axis=1)
        q = np.rint(flat).astype(np.int16)
        uq, inv, cnt = np.unique(q, axis=0, return_inverse=True, return_counts=True)
        inv = inv.reshape(-1)
        if len(uq) > 1:
            dist, _ = cKDTree(uq.astype(np.float32)).query(uq.astype(np.float32), k=2)
            near = dist[:, 1]
        else:
            near = np.zeros(1)
        uniq = np.where(cnt[inv] == 1, near[inv], 0.0)
        score2 = (uniq + 0.25 * contrast).reshape(h2, w2)
        yy = np.minimum(np.arange(hh) // 2, h2 - 1)
        xx = np.minimum(np.arange(ww) // 2, w2 - 1)
        return score2[np.ix_(yy, xx)]

    DEFAULTS = dict(anchors=4, radius=24.0, knn=24)

    def find(self, tpl, anchors=None, radius=None, knn=None, max_cand=300, thr=14.0):
        """-> [(rms, plane, x, y)] sorted by rms for the positions where `tpl` (uint8 (h, w, 3)) matches
        with an rms below `thr` (all copies when a plane tiles the texture)."""
        th, tw = tpl.shape[:2]
        if th < 4 or tw < 4:
            return []
        anchors = self.DEFAULTS['anchors'] if anchors is None else anchors
        radius = self.DEFAULTS['radius'] if radius is None else radius
        knn = self.DEFAULTS['knn'] if knn is None else knn
        wf = self.window_features(tpl)
        score = self._anchor_scores(wf)
        keys = []
        for fy in range(4):
            for fx in range(4):
                sub = wf[fy::4, fx::4]
                if sub.size == 0:
                    continue
                flat = sub.reshape(-1, 12)
                order = np.argsort(-score[fy::4, fx::4].reshape(-1))[:anchors]
                gy, gx = np.divmod(order, sub.shape[1])
                dist, idx = self.tree.query(flat[order], k=knn, distance_upper_bound=radius)
                fin = np.isfinite(dist)
                u0 = (fx + 4 * gx)[:, None]
                v0 = (fy + 4 * gy)[:, None]
                ii = np.where(fin, self._gid(idx), 0)
                pi = np.searchsorted(self.starts, ii, side='right') - 1
                loc = ii - self.starts[pi]
                bxs = np.array([d[2] for d in self.dims])[pi]
                by, bx = loc // bxs, loc % bxs
                X = 4 * bx - u0
                Y = 4 * by - v0
                k = (pi.astype(np.int64) << 44) | ((X + (1 << 20)).astype(np.int64) << 22) | (Y + (1 << 20)).astype(np.int64)
                keys.append(k[fin])
        if not keys:
            return []
        allk, cnt = np.unique(np.concatenate(keys), return_counts=True)
        if allk.size == 0:
            return []
        need = 2 if anchors >= 2 else 1
        top = np.argsort(-cnt)[:max_cand]
        cands = []
        for j in top:
            if cnt[j] < need:
                break
            kk = int(allk[j])
            cands.append(((kk >> 44, ((kk >> 22) & 0x3fffff) - (1 << 20), (kk & 0x3fffff) - (1 << 20)), int(cnt[j])))
        res = []
        sub_t = tpl[::3, ::3].astype(np.int16)
        for (pi, x, y), v in cands:
            H, W = self.dims[pi][:2]
            if v < need or x < 0 or y < 0 or x + tw > W or y + th > H:
                continue
            reg = self.planes[pi][y:y + th, x:x + tw]
            # cheap prefilter on every third texel in both directions
            d = reg[::3, ::3].astype(np.int16) - sub_t
            if np.sqrt((d.astype(np.float32) ** 2).mean()) > thr * 2.0 + 4.0:
                continue
            r = rms(reg, tpl)
            if r < thr:
                res.append((r, pi, x, y))
        res.sort()
        return res


class MaskedPlaneMatcher(PlaneMatcher):
    """PlaneMatcher whose index holds only the aligned 4x4 blocks that are fully valid in `valid` (one bool mask per plane,
    e.g. 'texels not yet explained by a placed cell') and not (nearly) black (`min_level`): the lookups of a dark or low-contrast template then compete
    with the unexplained content only, not with the thousands of near-identical black / flat blocks of the planes (the
    plain index returns the 24 nearest of them and misses the true block).  `find` verifies against the unmasked planes."""

    def __init__(self, planes, valid, min_level=3):
        from scipy.spatial import cKDTree
        if isinstance(planes, np.ndarray):
            planes, valid = [planes], [valid]
        self.planes = list(planes)
        feats, gids, self.dims, self.starts = [], [], [], [0]
        for rgb, vm in zip(self.planes, valid):
            H, W = rgb.shape[:2]
            bx, by = W // 4, H // 4
            f = self._block_features(rgb[:by * 4, :bx * 4])
            ok = vm[:by * 4, :bx * 4].reshape(by, 4, bx, 4).all(axis=(1, 3)).reshape(-1)
            if min_level:
                # blocks that are (nearly) black are every empty corner of the plane: they would crowd out the true neighbours
                lvl = rgb[:by * 4, :bx * 4].max(axis=2).reshape(by, 4, bx, 4).max(axis=(1, 3)).reshape(-1)
                ok &= lvl >= min_level
            feats.append(f[ok])
            gids.append(np.nonzero(ok)[0] + self.starts[-1])
            self.dims.append((H, W, bx, by))
            self.starts.append(self.starts[-1] + bx * by)
        self.starts = np.array(self.starts)
        self.feat = np.concatenate(feats)
        self.gid = np.concatenate(gids)
        self.tree = cKDTree(self.feat) if len(self.feat) else None

    def _gid(self, idx):
        return self.gid[np.minimum(idx, len(self.gid) - 1)]

    def find(self, tpl, **kw):
        if self.tree is None or len(self.feat) == 0:
            return []
        return PlaneMatcher.find(self, tpl, **kw)
