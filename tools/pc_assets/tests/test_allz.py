"""Tests of tools/pc_assets/allz.py.

Synthetic tests always run.  Tests against the owner's ARM Data tree / the
extracted PC tree run when those exist and are skipped otherwise:

    PC_ASSETS_ARM_DATA   directory of the ARM build's Data tree
    PC_ASSETS_TREE       directory of the extracted PC application tree

Only fingerprints (md5) from tools/pc_assets/arm_tree_manifest.tsv.gz are used
as expectations; no asset bytes are stored in the tests.
"""

import gzip
import hashlib
import os
import random
import struct
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

import allz  # noqa: E402

MANIFEST = os.path.join(os.path.dirname(HERE), 'arm_tree_manifest.tsv.gz')


def _first_dir(env, *cands):
    d = os.environ.get(env)
    if d and os.path.isdir(d):
        return d
    for c in cands:
        if c and os.path.isdir(c):
            return c
    return None


ARM_DATA = _first_dir('PC_ASSETS_ARM_DATA')
PC_TREE = _first_dir('PC_ASSETS_TREE')

# ARM files whose tail the build tool encoded differently (see the module
# notes in allz.py): their decode is exact, the re-encode is not byte-identical.
KNOWN_TAIL_DIFFS = {'cddata/test/kos485_txm.dat', 'cddata/font/jt22.tm2', 'cddata/test/snap001.tm2'}


def _synth(rnd, n, alphabet, rep):
    out = bytearray()
    while len(out) < n:
        if out and rnd.random() < rep:
            d = rnd.randint(1, min(len(out), 3000))
            for _ in range(rnd.randint(2, 40)):
                out.append(out[-d])
        else:
            for _ in range(rnd.randint(1, 20)):
                out.append(rnd.randrange(alphabet))
    return bytes(out[:n])


class SyntheticTests(unittest.TestCase):
    def test_roundtrip_and_python_equals_c(self):
        rnd = random.Random(2024)
        for n in (0, 1, 2, 3, 5, 17, 100, 1000, 5000, 20000):
            raw = _synth(rnd, n, rnd.choice([2, 4, 16, 256]), rnd.choice([0.2, 0.6, 0.9])) if n else b''
            a = allz.compress(raw, accel=True)
            b = allz.compress(raw, accel=False)
            self.assertEqual(a, b, 'C and Python encoders differ for n=%d' % n)
            self.assertEqual(allz.decompress(a), raw)
            self.assertTrue(allz.is_allz(a))
            self.assertEqual(allz.header(a)[4], n)

    def test_forced_params_and_versions(self):
        rnd = random.Random(5)
        raw = _synth(rnd, 6000, 16, 0.6)
        for params in ((1, 3, 9, 1), (0, 2, 7, 0), (1, 0, 15, 2)):
            for accel in (True, False):
                enc = allz.compress(raw, params=params, accel=accel)
                self.assertEqual(allz.header(enc)[:4], params)
                self.assertEqual(allz.decompress(enc), raw)

    def test_window_limit_option(self):
        rnd = random.Random(31)
        raw = _synth(rnd, 30000, 8, 0.7)
        a = allz.compress(raw, max_window_log2=10, accel=True)
        b = allz.compress(raw, max_window_log2=10, accel=False)
        self.assertEqual(a, b)
        self.assertEqual(allz.decompress(a), raw)

    def test_store_mode(self):
        rnd = random.Random(9)
        for n in (0, 1, 2, 1000, 70000, 300000):
            raw = bytes(rnd.randrange(256) for _ in range(n))
            enc = allz.compress(raw, mode='store')
            self.assertEqual(allz.decompress(enc), raw)
            self.assertLessEqual(len(enc), n + 20)
            self.assertEqual(allz.header(enc)[4], n)
        with self.assertRaises(ValueError):
            allz._store(b'\0' * (1 << 25))

    def test_corrupt_streams_raise(self):
        raw = b'abcabcabcabc' * 50
        enc = allz.compress(raw)
        with self.assertRaises(allz.AllzError):
            allz.decompress(enc[:len(enc) // 2])
        with self.assertRaises(allz.AllzError):
            allz.decompress(b'NOPE' + enc[4:])
        self.assertFalse(allz.is_allz(b'ALLZ\x02' + enc[5:]))


def _manifest_rows():
    rows = []
    if not os.path.exists(MANIFEST):
        return rows
    with gzip.open(MANIFEST, 'rt') as f:
        for line in f:
            p = line.rstrip('\n').split('\t')
            if len(p) >= 7 and p[3] == '1':
                rows.append({'path': p[0], 'size': int(p[1]), 'md5': p[2], 'params': p[4],
                             'raw_size': int(p[5]), 'raw_md5': p[6]})
    return rows


@unittest.skipUnless(ARM_DATA and os.path.exists(MANIFEST), 'ARM Data tree / manifest not available')
class ArmGoldenTests(unittest.TestCase):
    def test_decode_and_reencode_cddata_sample(self):
        rows = [r for r in _manifest_rows() if r['path'].startswith('cddata/') and r['size'] < 120000]
        rows.sort(key=lambda r: (r['size'], r['path']))
        sample = rows[::max(1, len(rows) // 60)]
        self.assertGreater(len(sample), 20)
        exact = 0
        for r in sample:
            with open(os.path.join(ARM_DATA, r['path']), 'rb') as f:
                arm = f.read()
            self.assertEqual(hashlib.md5(arm).hexdigest(), r['md5'], r['path'] + ': not the expected ARM file')
            raw = allz.decompress(arm)
            self.assertEqual(hashlib.md5(raw).hexdigest(), r['raw_md5'], r['path'])
            ver, bl, bd, bli, usize = allz.header(arm)
            self.assertEqual('%d:%d:%d:%d' % (ver, bl, bd, bli), r['params'])
            enc = allz.compress(raw)
            if enc == arm:
                exact += 1
            else:
                self.assertIn(r['path'], KNOWN_TAIL_DIFFS, r['path'] + ': re-encode differs')
        self.assertGreaterEqual(exact, len(sample) - 3)

    def test_kanko_bank_window_cap(self):
        # the ARM se/kanko*.dat banks were built with a 256 KiB largest window
        rows = [r for r in _manifest_rows() if r['path'].startswith('cddata/se/kanko')]
        if not rows:
            self.skipTest('no kanko rows in the manifest')
        r = min(rows, key=lambda r: r['size'])
        with open(os.path.join(ARM_DATA, r['path']), 'rb') as f:
            arm = f.read()
        raw = allz.decompress(arm)
        self.assertEqual(allz.compress(raw, max_window_log2=18), arm)

    def test_aar_entries_sample(self):
        found = 0
        exact = 0
        for fn in sorted(os.listdir(ARM_DATA)):
            if not fn.endswith('.aar'):
                continue
            with open(os.path.join(ARM_DATA, fn), 'rb') as f:
                d = f.read()
            if d[:4] != b'ALAR' or d[4] != 2:
                continue
            n = struct.unpack_from('<H', d, 6)[0]
            for i in range(0, n, 7):
                _id, off, csz, _rng = struct.unpack_from('<4I', d, 16 + 16 * i)
                if d[off:off + 4] != b'ALLZ':
                    continue
                arm = d[off:off + csz]
                raw = allz.decompress(arm)
                found += 1
                exact += allz.compress(raw) == arm
            if found > 400:
                break
        self.assertGreater(found, 100)
        # 99.95 % of all ALLZ entries of the ARM archives re-encode byte-identically
        self.assertGreaterEqual(exact / found, 0.99)


@unittest.skipUnless(ARM_DATA and PC_TREE and os.path.exists(MANIFEST), 'ARM Data / PC tree not available')
class PcToArmTests(unittest.TestCase):
    def test_pc_raw_compresses_to_the_arm_file(self):
        rows = [r for r in _manifest_rows() if r['path'].startswith('cddata/taikou/') or r['path'].startswith('cddata/view/')]
        rows.sort(key=lambda r: r['path'])
        index = {}
        for dp, _dn, fn in os.walk(PC_TREE):
            for f in fn:
                full = os.path.join(dp, f)
                index[os.path.relpath(full, PC_TREE).replace(os.sep, '/').lower()] = full
        checked = 0
        for r in rows[::4]:
            pc = index.get(r['path'].lower())
            if pc is None:
                continue
            with open(pc, 'rb') as f:
                raw = f.read()
            self.assertEqual(hashlib.md5(raw).hexdigest(), r['raw_md5'], r['path'])
            with open(os.path.join(ARM_DATA, r['path']), 'rb') as f:
                arm = f.read()
            self.assertEqual(allz.compress(raw), arm, r['path'])
            checked += 1
        self.assertGreater(checked, 5)


if __name__ == '__main__':
    unittest.main()
