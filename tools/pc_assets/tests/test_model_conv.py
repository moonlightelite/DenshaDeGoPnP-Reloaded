"""model_conv: trm/trm2 conversion.

Synthetic tests always run.  The tests on real data skip when the extracted PC
tree (PC_ASSETS_TREE) or the ARM Data (PC_ASSETS_ARM_DATA) are absent.  No asset
bytes live in this file: only counts and md5 fingerprints.
"""

import hashlib
import os
import struct
import unittest

import _env
import model_conv as mc

# md5 over the sorted lines "<var>/<name> <size> <md5> <records zeroed>\n" of the 186
# default (placeholder entry 0) outputs of model_conv.arm_compat on the PC tree
OUTPUT_FINGERPRINT = '4a60a7ab5f2a6bf6e5b91b08e6dbd0e8'
RECORDS_ZEROED = 49315


def _read(path):
    with open(path, 'rb') as f:
        return f.read()


def _record(counts):
    """A synthetic PDB car record: header, slot 0 filler, passes 1..3 with a binding table."""
    slots = []
    body = bytearray()
    base = 0x30
    # slot 0: 0x20 filler
    layout = [(base, 0x20)]
    body += b'\x7f' * 0x20
    for c in counts:
        tab = bytes([0, c]) + b''.join(struct.pack('<HHH', 0x2f + k, 0x0c, 0x22) for k in range(c))
        tab += b'\xee' * 16
        layout.append((base + len(body), len(tab)))
        body += tab
    hdr = bytearray(0x30)
    for i, (o, s) in enumerate(layout):
        struct.pack_into('<II', hdr, 8 + 8 * i, o, s)
    return bytes(hdr + body)


class SyntheticTest(unittest.TestCase):
    def test_dat_roundtrip(self):
        ents = [b'a' * 16, b'b' * 32, b'c' * 48]
        d = mc.dat_build(ents)
        self.assertEqual(mc.dat_split(d), ents)
        self.assertEqual(mc.dat_build(mc.dat_split(d)), d)
        self.assertEqual(struct.unpack_from('<II', d, 0)[1], 3)

    def test_zero_bindings(self):
        rec = _record([2, 0, 3])
        branch = mc.dat_build([rec])
        out, n = mc.zero_bindings(branch)
        self.assertEqual(n, 5)
        self.assertEqual(len(out), len(branch))
        entry = mc.dat_split(out)[0]
        # pass 1: two records, first u16 of each cleared, the other fields untouched
        so, ss = struct.unpack_from('<II', entry, 8 + 8 * 1)
        for k in range(2):
            at = so + 2 + 6 * k
            self.assertEqual(entry[at:at + 2], b'\x00\x00')
            self.assertEqual(struct.unpack_from('<HH', entry, at + 2), (0x0c, 0x22))
        # idempotent
        self.assertEqual(mc.zero_bindings(out)[0], out)

    def test_placeholder_directory(self):
        d = mc.placeholder_directory()
        ents = mc.dat_split(d)
        self.assertEqual(len(ents), 1)
        self.assertEqual(len(ents[0]), 16 + 64 * 64 * 4)
        fmt, tfmt, w, h = struct.unpack_from('<BBhh', ents[0], 0)
        self.assertEqual((fmt, tfmt, w, h), (0, 0, 64, 64))


@_env.need_tree
class RealTreeTest(unittest.TestCase):
    def _files(self):
        out = []
        for var in ('trm', 'trm2'):
            d = os.path.join(_env.TREE, 'cddata', var)
            for fn in sorted(os.listdir(d), key=str.lower):
                out.append((var, fn, os.path.join(d, fn)))
        return out

    def test_framing_roundtrip(self):
        files = self._files()
        self.assertEqual(len(files), 186)
        for var, fn, p in files:
            data = _read(p)
            self.assertEqual(mc.dat_build(mc.dat_split(data)), data, fn)

    def test_output_fingerprint(self):
        lines = []
        zeroed = 0
        for var, fn, p in self._files():
            out, st = mc.arm_compat(_read(p))
            zeroed += st['bindings_zeroed']
            lines.append('%s/%s %d %s %d' % (var, fn.lower(), len(out),
                                              hashlib.md5(out).hexdigest(), st['bindings_zeroed']))
        self.assertEqual(zeroed, RECORDS_ZEROED)
        blob = '\n'.join(lines) + '\n'
        self.assertEqual(hashlib.md5(blob.encode()).hexdigest(), OUTPUT_FINGERPRINT)


@_env.need_tree
@_env.need_arm
class GoldenTest(unittest.TestCase):
    """Against the owner's ARM Data: entries 1..4 must be byte-identical, and the
    whole file too when entry 0 is replaced by the ARM one (framing proof)."""

    def test_golden(self):
        import allz
        full = os.environ.get('PC_ASSETS_FULL') == '1'
        n_files = n_ent = ok_ent = ok_file = 0
        for var in ('trm', 'trm2'):
            d = os.path.join(_env.TREE, 'cddata', var)
            names = sorted(os.listdir(d), key=str.lower)
            if not full:
                names = names[::8]
            for fn in names:
                arm_p = os.path.join(_env.ARM_DATA, 'cddata', var, fn.lower())
                if not os.path.exists(arm_p):
                    continue
                arm = allz.decompress(_read(arm_p))
                pc = _read(os.path.join(d, fn))
                ae = mc.dat_split(arm)
                out, _ = mc.arm_compat(pc, directory=ae[0])
                oe = mc.dat_split(out)
                n_files += 1
                ok_file += (out == arm)
                for k in range(1, len(ae)):
                    n_ent += 1
                    ok_ent += (oe[k] == ae[k])
        self.assertGreater(n_files, 0)
        self.assertEqual(ok_ent, n_ent)
        self.assertEqual(ok_file, n_files)


if __name__ == '__main__':
    unittest.main()
