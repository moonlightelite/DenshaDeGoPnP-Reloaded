"""Tests of tools/pc_assets/aar/libetc.py (ETC1 / EC1A codec, ALTX atlas container) and libpack.py (atlas packer).

Synthetic tests always run; the ARM-data test (env PC_ASSETS_ARM_DATA) decodes real atlases and re-encodes a band.
Env AAR_CACHE_DIR selects the directory of the compiled C helper (default ~/.cache/pc_assets); AAR_NO_ACCEL=1 forces pure Python.
"""

import math
import os
import random
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)

from aar import libaar, libetc, libpack  # noqa: E402
import _env  # noqa: E402


def smooth_image(w, h, seed=0):
    rnd = random.Random(seed)
    ph = rnd.random() * 6
    out = bytearray()
    for y in range(h):
        for x in range(w):
            out += bytes((int(128 + 90 * math.sin(x / 9.0 + ph)), int(128 + 90 * math.cos(y / 7.0)), (3 * x + 2 * y) & 255, 255))
    return bytes(out)


def psnr(a, b):
    n = len(a) // 4 * 3
    mse = sum((a[i] - b[i]) ** 2 for i in range(len(a)) if i % 4 != 3) / n
    return 99.0 if mse == 0 else 10 * math.log10(255 * 255 / mse)


class CodecTests(unittest.TestCase):
    def test_decode_solid_block(self):
        # differential block, both halves base (8, 8, 8), table 0, all pixel indices 0 (+2): 66 + 2? -> ext5(8) = 66, +2 = 68
        w1 = (8 << 27) | (8 << 19) | (8 << 11) | 2
        blk = w1.to_bytes(4, 'big') + bytes(4)
        px = libetc.decode_etc1(blk, 4, 4, 4)
        self.assertEqual(set(px[i] for i in range(0, 64, 4)), {68})
        self.assertEqual(set(px[i] for i in range(3, 64, 4)), {255})

    def test_c_and_python_decoders_agree(self):
        rnd = random.Random(7)
        w, h = 32, 16
        st = bytes(rnd.getrandbits(8) for _ in range(libetc.etc1_size(w, h)))
        self.assertEqual(libetc.decode_etc1(st, w, h, 4), libetc._decode_py(st, w, h, 4))
        self.assertEqual(libetc.decode_etc1(st, w, h, 1), libetc._decode_py(st, w, h, 1))

    def test_encode_quality(self):
        w, h = 32, 16
        img = smooth_image(w, h)
        for q in ('medium', 'fast', 'exact'):
            enc = libetc.encode_etc1(img, w, h, q)
            self.assertEqual(len(enc), libetc.etc1_size(w, h))
            self.assertGreater(psnr(img, libetc.decode_etc1(enc, w, h, 4)), 22.0, q)
        # the pure Python fallback encoder produces a decodable stream of similar quality
        enc = libetc._encode_py(img, w, h)
        self.assertGreater(psnr(img, libetc.decode_etc1(enc, w, h, 4)), 22.0)

    def test_encode_is_deterministic_and_flat_blocks_exact(self):
        flat = bytes((77, 77, 77, 255)) * (8 * 8)
        for q in libetc.QUALITIES:
            enc = libetc.encode_etc1(flat, 8, 8, q)
            self.assertEqual(enc, libetc.encode_etc1(flat, 8, 8, q))
            dec = libetc.decode_etc1(enc, 8, 8, 4)
            vals = set(dec[i] for i in range(0, len(dec), 4))
            if q == 'fast':              # average colours only: the flat value is hit to within the 5 bit step
                self.assertTrue(all(abs(v - 77) <= 2 for v in vals), (q, vals))
            else:
                self.assertEqual(vals, {77}, q)

    def test_unknown_quality_is_an_error(self):
        self.assertEqual(sorted(libetc.QUALITIES), ['exact', 'fast', 'medium'])
        with self.assertRaises(libetc.EtcError):
            libetc.encode_etc1(bytes(4 * 16), 4, 4, 'slow')

    def test_representable_blocks_are_reproduced_exactly(self):
        # the decode of an encoded block is exactly representable: 'exact' / 'medium' find a zero-error encoding for (nearly) all of them
        rnd = random.Random(5)
        n, ok = 150, {'exact': 0, 'medium': 0}
        for _ in range(n):
            px = bytearray()
            base = [rnd.randrange(256) for _ in range(3)]
            for _p in range(16):
                px += bytes(max(0, min(255, base[k] + rnd.randrange(-30, 31))) for k in range(3)) + b'\xff'
            rep = libetc.decode_etc1(libetc.encode_etc1(bytes(px), 4, 4, 'medium'), 4, 4, 4)
            for q in ok:
                ok[q] += int(libetc.decode_etc1(libetc.encode_etc1(rep, 4, 4, q), 4, 4, 4) == rep)
        for q, v in ok.items():
            self.assertGreaterEqual(v, 0.9 * n, q)

    def test_ec1a_and_atx(self):
        w, h = 16, 8
        img = bytearray(smooth_image(w, h))
        for i in range(w * h):
            img[4 * i + 3] = 255 if (i % 16) < 8 else 0
        pay = libetc.encode_ec1a(bytes(img), w, h)
        self.assertEqual(len(pay), 2 * libetc.etc1_size(w, h))
        out = libetc.decode_ec1a(pay, w, h)
        self.assertGreater(sum(1 for i in range(w * h) if abs(out[4 * i + 3] - img[4 * i + 3]) < 40), 0.9 * w * h)
        atx = libetc.build_atx(w, h, pay)
        self.assertEqual(len(atx), 0x38 + len(pay))
        w2, h2, fourcc, streams = libetc.parse_atx(atx)
        self.assertEqual((w2, h2, fourcc, b''.join(streams)), (w, h, b'EC1A', pay))
        etc = libetc.build_atx(w, h, pay[:libetc.etc1_size(w, h)], b'ETC1')
        self.assertEqual(libetc.parse_atx(etc)[2], b'ETC1')


class PackTests(unittest.TestCase):
    def test_pack_valid_layout(self):
        rnd = random.Random(11)
        items = [(i, rnd.choice((16, 32, 64, 128)), rnd.choice((16, 32, 64, 128))) for i in range(60)]
        out, heights = libpack.pack(items, 512)
        self.assertEqual(len(out), len(items))
        rects = [(p.x - 1, p.y - 1, p.w + 2, p.h + 2) for p in out]
        for i, a in enumerate(rects):
            self.assertTrue(a[0] >= 0 and a[1] >= 0 and a[0] + a[2] <= 512)
            for b in rects[i + 1:]:
                self.assertTrue(a[0] + a[2] <= b[0] or b[0] + b[2] <= a[0] or a[1] + a[3] <= b[1] or b[1] + b[3] <= a[1])
        self.assertEqual(heights[0] % 8, 0)
        self.assertGreaterEqual(heights[0], max(r[1] + r[3] for r in rects))

    def test_pack_rule(self):
        # tallest first, then widest; bottom-left: the second item sits right of the first
        out, heights = libpack.pack([(0, 64, 32), (1, 32, 128)], 2048)
        self.assertEqual((out[1].x, out[1].y), (1, 1))
        self.assertEqual((out[0].x, out[0].y), (35, 1))
        # overflow goes to the next plane
        out, heights = libpack.pack([(i, 126, 126) for i in range(5)], 256, max_height=256)
        self.assertEqual(sorted(set(p.plane for p in out)), [0, 1])


@_env.need_arm
class ArmDataTests(unittest.TestCase):
    def test_atlas_container_and_reencode(self):
        a = libaar.read_aar_file(os.path.join(_env.ARM_DATA, 'Chu02_2TexD.aar'))
        e = [x for x in a.entries if x.name.endswith('.atx')][0]
        w, h, fourcc, streams = libetc.parse_atx(e.data)
        self.assertEqual(fourcc, b'EC1A')
        self.assertEqual(libetc.build_atx(w, h, b''.join(streams), fourcc), e.data)
        full = libetc.decode_etc1(streams[0], w, h, 4)
        by = 24
        band = full[by * 4 * w * 4:(by + 1) * 4 * w * 4]
        enc = libetc.encode_etc1(band, w, 4, 'medium')
        orig = streams[0][8 * (w // 4) * by: 8 * (w // 4) * (by + 1)]
        same = sum(1 for i in range(w // 4) if enc[8 * i:8 * i + 8] == orig[8 * i:8 * i + 8])
        self.assertGreater(same, 0.4 * (w // 4))
        self.assertGreater(psnr(libetc.decode_etc1(enc, w, 4, 4), band), 40.0)

    def test_exact_source_effect_images(self):
        """Effect.aar holds each image as a raw BGRA .aig and as the ETC1 / EC1A .atx made from it: the ground truth of the ARM encoder.
        Loose floors (measured 75.7 / 65.6 / 76.1 % of all 13,888 blocks for fast / medium / exact; 100 % of exactly representable blocks
        for medium and exact)."""
        import struct
        import numpy as np
        path = os.path.join(_env.ARM_DATA, 'Effect.aar')
        if not os.path.exists(path):
            self.skipTest('no Effect.aar')
        a = libaar.read_aar_file(path)
        atx = {e.name[:-4]: e.data for e in a.entries if e.name.endswith('.atx')}
        aig = {e.name[:-4]: e.data for e in a.entries if e.name.endswith('.aig')}
        tot = {q: [0, 0, 0, 0] for q in libetc.QUALITIES}      # same, blocks, same on representable, representable
        for name in sorted(atx):
            if name not in aig:
                continue
            w, h = struct.unpack_from('<II', aig[name], 0x10)
            off = struct.unpack_from('<I', aig[name], 0x1c)[0]
            bgra = np.frombuffer(aig[name][off:off + w * h * 4], np.uint8).reshape(h, w, 4)
            rgba = np.ascontiguousarray(bgra[:, :, [2, 1, 0, 3]])
            w2, h2, fc, streams = libetc.parse_atx(atx[name])
            if (w2, h2) != (w, h):
                continue
            dec = np.frombuffer(libetc.decode_etc1(streams[0], w, h, 3), np.uint8).reshape(h // 4, 4, w // 4, 4, 3)
            exact = (dec == rgba[:, :, :3].reshape(h // 4, 4, w // 4, 4, 3)).all(axis=(1, 3, 4)).reshape(-1)
            ref = np.frombuffer(streams[0], np.uint8).reshape(-1, 8)
            for q in libetc.QUALITIES:
                mine = np.frombuffer(libetc.encode_etc1(rgba.tobytes(), w, h, q), np.uint8).reshape(-1, 8)
                same = (mine == ref).all(axis=1)
                t = tot[q]
                t[0] += int(same.sum()); t[1] += len(same); t[2] += int(same[exact].sum()); t[3] += int(exact.sum())
        for q, t in tot.items():
            self.assertGreater(t[1], 5000)
            self.assertGreater(t[0] / t[1], {'fast': 0.65, 'medium': 0.55, 'exact': 0.65}[q], q)
        self.assertEqual(tot['exact'][2], tot['exact'][3])        # exactly representable blocks: bit-identical
        self.assertEqual(tot['medium'][2], tot['medium'][3])
        self.assertGreaterEqual(tot['exact'][0], tot['fast'][0])


if __name__ == '__main__':
    unittest.main()
