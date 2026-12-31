"""aar.textures / aar.textures_etc1: PS2 texture decode and the reference ETC1 codec.

Synthetic tests always run (numpy required).  The tests on real data skip when the extracted PC
tree (PC_ASSETS_TREE) is absent.  No asset bytes live in this file: only counts, sizes and md5
fingerprints.
"""

import os
import struct
import unittest

import _env

try:
    import numpy as np
except ImportError:                                  # pragma: no cover
    np = None

if np is not None:
    from aar import textures as tx
    from aar import textures_etc1 as e1

need_np = unittest.skipUnless(np is not None, 'numpy not available')


def _txm(fmt, w, h, clut_entries, image, cfmt=0x00, cw=None, ch=None):
    """A synthetic TXM: header + CLUT (rounded to 16) + image."""
    cw = cw if cw is not None else (8 if len(clut_entries) <= 16 else 16)
    ch = ch if ch is not None else len(clut_entries) // cw
    hdr = struct.pack('<BBhhHBBhhH', fmt, fmt, w, h, 0, cfmt, 0, cw, ch, 0)
    clut = b''.join(bytes(c) for c in clut_entries)
    clut += b'\x00' * ((-len(clut)) & 15)
    return hdr + clut + bytes(image)


@need_np
class TxmSynthetic(unittest.TestCase):
    def test_t4_low_nibble_first(self):
        clut = [(i * 16, 255 - i * 16, i, 0x80) for i in range(16)]
        # 4x2 image, indices 0 1 2 3 / 15 14 13 12; two pixels per byte, low nibble = left pixel
        img = bytes([0x10, 0x32, 0xef, 0xcd])
        buf = _txm(0x14, 4, 2, clut, img)
        h, rgba = tx.decode_txm(buf)
        self.assertEqual((h.w, h.h), (4, 2))
        self.assertEqual(rgba.shape, (2, 4, 4))
        for x, idx in enumerate((0, 1, 2, 3)):
            self.assertEqual(tuple(rgba[0, x]), clut[idx])
        for x, idx in enumerate((15, 14, 13, 12)):
            self.assertEqual(tuple(rgba[1, x]), clut[idx])
        self.assertEqual(tx.txm_size(h), len(buf))

    def test_t8_clut_interleave(self):
        # 256-entry CLUT, entry i = (i, 0, 0, 0x80); the texel index t reads entry (t&0xe7)|((t&8)<<1)|((t&0x10)>>1)
        clut = [(i, 0, 0, 0x80) for i in range(256)]
        img = bytes(range(256))
        buf = _txm(0x13, 16, 16, clut, img, cw=16, ch=16)
        h, rgba = tx.decode_txm(buf)
        for t in range(256):
            want = (t & 0xe7) | ((t & 8) << 1) | ((t & 0x10) >> 1)
            self.assertEqual(rgba[t // 16, t % 16, 0], want, t)
        h, raw = tx.decode_txm(buf, t8_swizzle=False)
        for t in (0, 8, 16, 24, 255):
            self.assertEqual(raw[t // 16, t % 16, 0], t)
        self.assertEqual(tx.txm_size(h), len(buf))
        perm = tx.t8_clut_permutation()
        self.assertTrue((perm[perm] == np.arange(256)).all())     # swapping bits 3 and 4 is an involution

    def test_ct32_and_ct16(self):
        px = bytes([1, 2, 3, 0x80, 9, 8, 7, 0])
        h, rgba = tx.decode_txm(_txm(0x00, 2, 1, [], px, cfmt=0xff, cw=0, ch=0))
        self.assertEqual(rgba.tolist(), [[[1, 2, 3, 0x80], [9, 8, 7, 0]]])
        c = (31 << 10) | (16 << 5) | 3 | 0x8000                    # R=3 G=16 B=31 opaque
        h, rgba = tx.decode_txm(_txm(0x02, 1, 1, [], struct.pack('<H', c), cfmt=0xff, cw=0, ch=0))
        self.assertEqual(rgba[0, 0].tolist(), [(3 << 3) | (3 >> 2), (16 << 3) | (16 >> 2), 255, 0x80])

    def test_alpha_rule(self):
        a = np.zeros((1, 3, 4), np.uint8)
        a[0, :, 3] = (0, 0x40, 0x80)
        self.assertEqual(tx.to_rgba8(a)[0, :, 3].tolist(), [0, 128, 255])
        a[0, 2, 3] = 0xff
        self.assertEqual(tx.to_rgba8(a)[0, 2, 3], 255)             # clamped

    def test_dat_entries(self):
        body = b'DAT\x00' + struct.pack('<I', 2) + struct.pack('<II', 24, 4) + struct.pack('<II', 32, 2)
        body += b'abcd' + b'\x00' * 4 + b'xy'
        self.assertEqual(tx.dat_split(body), [b'abcd', b'xy'])
        with self.assertRaises(tx.TextureError):
            tx.dat_entries(b'NOPE' + b'\x00' * 12)


@need_np
class Etc1Reference(unittest.TestCase):
    def test_known_block(self):
        # individual mode, flip 0, base1 = (4,4,4)*17 = 68, base2 = (11,11,11)*17 = 187, tables 0 and 7,
        # pixel codes all 0 (modifier +small): the left half is 68 + 2, the right half 187 + 47
        blk = bytes([0x4b, 0x4b, 0x4b, (0 << 5) | (7 << 2) | (0 << 1) | 0, 0, 0, 0, 0])
        img = e1.decode_etc1(blk, 4, 4)
        self.assertTrue((img[:, :2] == 70).all())
        self.assertTrue((img[:, 2:] == 234).all())

    def test_roundtrip_quality(self):
        y, x = np.mgrid[0:32, 0:48]
        rgb = np.stack([(x * 5) % 256, (y * 7) % 256, ((x + y) * 3) % 256], axis=2).astype(np.uint8)
        s = e1.encode_etc1(rgb)
        self.assertEqual(len(s), e1.stream_size(48, 32))
        dec = e1.decode_etc1(s, 48, 32)
        err = np.sqrt(((dec.astype(float) - rgb) ** 2).mean())
        self.assertLess(err, 6.0)
        self.assertEqual(s, e1.encode_etc1(rgb))                    # deterministic

    def test_flat_and_edges(self):
        rgb = np.full((6, 10, 3), 123, np.uint8)                   # not a multiple of 4: edge padded
        dec = e1.decode_etc1(e1.encode_etc1(rgb), 10, 6)
        self.assertEqual(dec.shape, (6, 10, 3))
        self.assertLessEqual(int(np.abs(dec.astype(int) - 123).max()), 2)

    def test_ec1a_layout(self):
        rgb = np.zeros((8, 8, 3), np.uint8)
        rgb[:, :, 0] = 200
        al = np.zeros((8, 8), np.uint8)
        al[:, 4:] = 255
        s = e1.encode_ec1a(rgb, al)
        self.assertEqual(len(s), 2 * e1.stream_size(8, 8))
        d_rgb, d_al = e1.decode_ec1a(s, 8, 8)
        self.assertLess(int(np.abs(d_al.astype(int) - al).max()), 12)
        self.assertLess(int(np.abs(d_rgb.astype(int) - rgb).max()), 12)


@need_np
@_env.need_tree
class PcData(unittest.TestCase):
    def _read(self, rel):
        with open(os.path.join(_env.TREE, rel), 'rb') as f:
            return f.read()

    def test_car_texture_directory(self):
        b = self._read('cddata/trm/Chu02_3.dat')
        o0 = tx.dat_entries(b)[0][0]
        ents = tx.dat_entries(b, o0)
        self.assertEqual(len(ents), 50)
        sizes = set()
        for o, s in ents:
            h, rgba = tx.decode_txm(b, o0 + o)
            self.assertEqual(rgba.shape, (h.h, h.w, 4))
            self.assertEqual(tx.txm_size(h), s)
            self.assertLessEqual(int(rgba[:, :, 3].max()), 0x80)        # PS2 alpha: 0x80 = opaque
            sizes.add((h.w, h.h))
        self.assertIn((64, 64), sizes)

    def test_sky_txm_t8(self):
        b = self._read('cddata/bg/bgNoon1.dat')
        e = tx.dat_entries(b)
        sub = b[e[3][0]:e[3][0] + e[3][1]]
        o, s = tx.dat_entries(sub)[0]
        h, rgba = tx.decode_txm(sub, o)
        self.assertEqual((h.fmt, h.w, h.h), (0x13, 512, 304))
        self.assertEqual(rgba.shape, (304, 512, 4))

    def test_tim2_equals_txm(self):
        # the same flare texture ships as TIM2 and as TXM: both decode to the same texels
        pics = tx.decode_tim2(self._read('cddata/test/flare16.tm2'))
        h, rgba = tx.decode_txm(self._read('cddata/test/flare16.TXM'))
        self.assertEqual(len(pics), 1)
        w, ht, img = pics[0]
        self.assertEqual((w, ht), (h.w, h.h))
        self.assertTrue((img == rgba).all())

    def test_sectxm_decodes(self):
        b = self._read('cddata/mapdata/yamanoteA_D/sectxm00.dat')
        ents = tx.dat_entries(b)
        self.assertEqual(len(ents), 204)
        for o, s in ents[:40]:
            h, rgba = tx.decode_txm(b, o)
            self.assertEqual(tx.txm_size(h), s)


if __name__ == '__main__':
    unittest.main()
