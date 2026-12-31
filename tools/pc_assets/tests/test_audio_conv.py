"""audio_conv: PC wav/bank files -> ARM ALSN/bank files.

Part 1 needs no assets (synthetic signals): wav parsing, the ALSN header, the SPU-ADPCM codec, the bank layout.
Part 2 needs the extracted PC tree (PC_ASSETS_TREE): the name -> source mapping counts.
Part 3 additionally needs the owner's ARM Data (PC_ASSETS_ARM_DATA) and `ffmpeg` (to decode the ARM Vorbis files):
the converted sounds must correlate with the ARM sounds (SNR of the PCM against the ARM decode).
Nothing here stores asset bytes; the data tests skip when their inputs are absent.
"""

import io
import math
import os
import shutil
import struct
import subprocess
import unittest

import _env
import armtree
import audio_conv as ac
import jobs as jobmod


def synth_wav(rate=22050, ch=1, n=2800, loop=None, freq=440.0):
    pcm = bytearray()
    for i in range(n):
        v = int(9000 * math.sin(2 * math.pi * freq * i / rate) + 3000 * math.sin(2 * math.pi * 3.1 * freq * i / rate))
        for _ in range(ch):
            pcm += struct.pack('<h', v)
    fmt = struct.pack('<HHIIHH', 1, ch, rate, rate * ch * 2, ch * 2, 16)
    body = b'fmt ' + struct.pack('<I', 16) + fmt
    if loop:
        smpl = struct.pack('<9I', 0, 0, 0, 0, 0, 0, 0, 1, 0) + struct.pack('<6I', 0, 0, loop[0], loop[1], 0, 0)
        body += b'smpl' + struct.pack('<I', len(smpl)) + smpl
    body += b'data' + struct.pack('<I', len(pcm)) + bytes(pcm)
    return b'RIFF' + struct.pack('<I', 4 + len(body)) + b'WAVE' + body


def snr_db(a, b):
    n = min(len(a), len(b))
    s = sum(x * x for x in a[:n])
    e = sum((x - y) ** 2 for x, y in zip(a[:n], b[:n]))
    return 99.0 if e == 0 else 10 * math.log10(s / e)


class SyntheticTest(unittest.TestCase):
    def test_wav_roundtrip_and_loop(self):
        w = ac.parse_wav(synth_wav(12600, 1, 1400, loop=(280, 1400)))
        self.assertEqual((w.rate, w.channels, w.bits, w.frames, w.loop), (12600, 1, 16, 1400, (280, 1400)))

    def test_asn_pcm_header(self):
        w = ac.parse_wav(synth_wav(11025, 1, 560, loop=(56, 560)))
        lb = ac.loop_bytes_for(w)
        self.assertEqual(lb, (112, (560 - 28) * 2))             # start kept, end 28 frames early
        asn, how = ac.make_asn(w, lb, fmt='pcm')
        self.assertEqual(how, 'pcm')
        magic, ver, flags, ch, bits, rate, dec, ls, le, off, res = struct.unpack_from('<4sBBBBIIIIII', asn, 0)
        self.assertEqual((magic, ver, ch, bits, rate, dec, ls, le, off), (b'ALSN', 1, 1, 16, 11025, 1120, 112, 1064, 0x20))
        self.assertEqual(flags & 0x02, 0)                       # bit1 clear: raw PCM payload (ALSoundLoaderAsn::Load)
        self.assertEqual(asn[0x20:], w.data)

    def test_asn_wav_container_uses_the_generic_loader_path(self):
        w = ac.parse_wav(synth_wav(11025, 2, 560, loop=(56, 560)))
        lb = ac.loop_bytes_for(w)
        asn, how = ac.make_asn(w, lb, loop_flag=True, fmt='wav')
        self.assertEqual(how, 'wav')
        magic, ver, flags, ch, bits, rate, dec, ls, le, off, res = struct.unpack_from('<4sBBBBIIIIII', asn, 0)
        self.assertEqual((magic, ver, ch, bits, rate, dec, ls, le, off), (b'ALSN', 1, 2, 16, 11025, 560 * 4, lb[0], lb[1], 0))
        self.assertEqual(flags & 0x02, 0x02)       # bit1 set: ALSoundImp::CreateTry on the payload at +0x20
        self.assertEqual(flags & 0x04, 0)          # bit2 clear
        self.assertEqual(flags & 0x10, 0x10)       # loop
        self.assertEqual(asn[0x20:0x24], b'RIFF')
        self.assertEqual(asn[0x28:0x2c], b'WAVE')
        back = ac.parse_wav(asn[0x20:])
        self.assertEqual((back.rate, back.channels, back.bits, back.data), (11025, 2, 16, w.data))

    def test_loop_from_frame_zero_is_dropped(self):
        w = ac.parse_wav(synth_wav(11025, 1, 560, loop=(0, 560)))
        self.assertEqual(ac.loop_bytes_for(w), (0, 0))

    def test_adpcm_roundtrip_quality(self):
        w = ac.parse_wav(synth_wav(16000, 1, 28 * 40))
        samples = struct.unpack('<%dh' % w.frames, w.data)
        blk = ac.adpcm_encode(samples)
        self.assertEqual(len(blk), (40 + 2) * 16)               # zero block + 40 data blocks + the flag-7 block
        self.assertEqual(blk[:16], bytes(16))
        self.assertEqual(blk[16 * 40 + 1], 1)                   # last data block: end flag
        self.assertEqual(blk[16 * 41 + 1], 7)
        dec = ac.adpcm_decode(blk)
        self.assertGreater(snr_db(samples, dec[28:28 + len(samples)]), 35.0)

    def test_adpcm_loop_flags(self):
        samples = struct.unpack('<%dh' % (28 * 10), ac.parse_wav(synth_wav(16000, 1, 280)).data)
        blk = ac.adpcm_encode(samples, loop=56)
        self.assertEqual(len(blk), (10 + 1) * 16)               # no trailing block when looping
        flags = [blk[16 * i + 1] for i in range(11)]
        self.assertEqual(flags, [0, 2, 2, 6, 2, 2, 2, 2, 2, 2, 3])

    def test_bank_layout(self):
        # a synthetic PC bank: head with two nodes, body = the paths of two wags
        class Ctx:
            def __init__(self, files):
                self.files = files
            def pc_read(self, rel):
                return self.files[rel.lower()]
            def pc_has(self, rel):
                return rel.lower() in self.files
        wag = synth_wav(12600, 1, 28 * 6)
        looped = synth_wav(12600, 1, 28 * 5, loop=(28, 28 * 5))
        paths = [b'cddata\\se\\x\\a.wag', b'cddata\\se\\com\\dummy.wag']
        body = b''.join(p.ljust(32, b'\0') for p in paths)
        head = struct.pack('<IIHHI', 0, 32, 1050, 0, 1244756) + struct.pack('<IIHHI', 32, 32, 250, 0, 1244756)
        head += struct.pack('<IIHHI', 0xffffffff, 0xffffffff, 250, 0, 1244756)
        pc = struct.pack('<8I', 0x544144, 2, 0x20, len(head), 0x20 + len(head), len(body), 0, 0) + head + body
        ctx = Ctx({'cddata/se/t.dat': pc, 'cddata/se/x/a.wag': wag, 'cddata/se/com/dummy.wag': wag})
        out, _note = ac.build_bank(ctx, 'cddata/se/t.dat')
        words, nodes, term, _p = ac.parse_bank_head(out)
        self.assertEqual(nodes[0][:2], (0, (6 + 2) * 16))
        self.assertEqual(nodes[1][:2], ((6 + 2) * 16, 48))      # a dummy node is 3 blocks
        self.assertEqual(words[5], (6 + 2) * 16 + 48)
        self.assertEqual(len(out), words[4] + words[5])
        self.assertEqual(term[1], 0xffffffff)
        ctx.files['cddata/se/x/a.wag'] = looped
        out, _note = ac.build_bank(ctx, 'cddata/se/t.dat')
        self.assertEqual(ac.parse_bank_head(out)[1][0][1], (5 + 1) * 16)

    def test_voice_run_rule_selects_by_rank(self):
        class V(ac._VoiceTable):
            def __init__(self):
                self.v = ['a', 'b', 'c', 'd']
                self.c = ['x']
        t = V()
        old = ac.VOICE_RUNS
        ac.VOICE_RUNS = [(10, 'b'), (20, 'CHIME:x')]
        try:
            self.assertEqual(t.source(10), 'cddata/dengo/voice/b.vag')
            self.assertEqual(t.source(12), 'cddata/dengo/voice/d.vag')
            self.assertIsNone(t.source(13))
            self.assertEqual(t.source(20), 'cddata/dengo/Chime/x.vag')
        finally:
            ac.VOICE_RUNS = old


def _index(root):
    idx = {}
    for dp, dn, fn in os.walk(root):
        for f in fn:
            rel = os.path.relpath(os.path.join(dp, f), root).replace(os.sep, '/')
            idx[rel.lower()] = rel
    return idx


# expected number of converted files per class (the rest has no PC counterpart: ARM-only content)
EXPECTED_JOBS = {'asn.voice': 2036, 'asn.setrain': 390, 'asn.se2': 1148, 'asn.se': 76, 'asn.bgm': 12, 'audio.wav': 1,
                 'cddata.se': 40}
EXPECTED_MOVIE_JOBS = 21          # only with ffmpeg on PATH (the audio of the .pss movies is MP2)


@_env.need_tree
class MappingTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        ac.configure(format='pcm')              # these tests read the raw PCM payload back
        cls.arm = armtree.load_manifest()
        cls.ctx = jobmod.Context(_env.TREE, _index(_env.TREE), arm_manifest=cls.arm)
        cls.jobs = ac.build_jobs(cls.ctx)

    def test_job_counts_per_class(self):
        counts = {}
        for j in self.jobs:
            counts[j.klass] = counts.get(j.klass, 0) + 1
        want = dict(EXPECTED_JOBS)
        if shutil.which('ffmpeg'):
            want['asn.movie'] = EXPECTED_MOVIE_JOBS
        self.assertEqual(counts, want)

    def test_every_source_exists(self):
        for j in self.jobs:
            for s in j.sources:
                self.assertTrue(self.ctx.pc_has(s), (j.out_rel, s))

    def test_job_names_are_arm_names(self):
        for j in self.jobs:
            self.assertIn(j.out_rel, self.arm)

    def test_sample_conversion_is_deterministic_and_well_formed(self):
        for j in self.jobs[::97]:
            if j.klass == 'cddata.se':
                continue
            a, info = j.produce(self.ctx)
            b, _ = j.produce(self.ctx)
            self.assertEqual(a, b, j.out_rel)
            if j.klass.startswith('asn'):
                dec = struct.unpack_from('<I', a, 0xc)[0]
                self.assertEqual(len(a), 0x20 + dec, j.out_rel)

    def test_bank_head_matches_pc_table(self):
        out, _n = ac.build_bank(self.ctx, 'cddata/se/se_com.dat')
        pc = self.ctx.pc_read('cddata/se/se_com.dat')
        wo, no, to, _po = ac.parse_bank_head(out)
        wp, np_, tp, _pp = ac.parse_bank_head(pc)
        self.assertEqual(len(no), len(np_))
        self.assertEqual([(n[2], n[3], n[4]) for n in no], [(n[2], n[3], n[4]) for n in np_])   # pitch/type/tail kept


def _have_ffmpeg():
    return shutil.which('ffmpeg') is not None


def _decode_arm_asn(path):
    """PCM samples of an ARM ALSN (Ogg) file through ffmpeg."""
    with open(path, 'rb') as f:
        d = f.read()
    p = subprocess.run(['ffmpeg', '-v', 'error', '-nostdin', '-f', 'ogg', '-i', 'pipe:0', '-f', 's16le', 'pipe:1'],
                       input=d[0x20:], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    n = len(p.stdout) // 2
    return struct.unpack('<%dh' % n, p.stdout[:n * 2])


@_env.need_tree
@_env.need_arm
@unittest.skipUnless(_have_ffmpeg(), 'ffmpeg needed to decode the ARM Vorbis files')
class AgainstArmTest(unittest.TestCase):
    """The converted PCM must correlate with the decoded ARM sounds (Vorbis is lossy: ~20 dB SNR is typical)."""

    @classmethod
    def setUpClass(cls):
        ac.configure(format='pcm')
        cls.arm = armtree.load_manifest()
        cls.ctx = jobmod.Context(_env.TREE, _index(_env.TREE), arm_ref=_env.ARM_DATA, arm_manifest=cls.arm)
        cls.jobs = {j.out_rel: j for j in ac.build_jobs(cls.ctx)}

    def _check(self, name, min_snr=8.0):
        j = self.jobs[name]
        a, _ = j.produce(self.ctx)
        ours = struct.unpack('<%dh' % ((len(a) - 0x20) // 2), a[0x20:])
        theirs = _decode_arm_asn(os.path.join(_env.ARM_DATA, name))
        self.assertGreater(snr_db(ours, theirs), min_snr, name)
        # same sample rate / channels as the ARM header
        with open(os.path.join(_env.ARM_DATA, name), 'rb') as f:
            ah = struct.unpack('<4sBBBBI', f.read(12))
        oh = struct.unpack('<4sBBBBI', a[:12])
        self.assertEqual((oh[3], oh[4], oh[5]), (ah[3], ah[4], ah[5]), name)

    def test_common_effects(self):
        for n in ('Se0000.asn', 'Se0021.asn', 'Se0031.asn', 'Se0088.asn'):
            self._check(n)

    def test_train_effects(self):
        for n in ('SeTrain06100.asn', 'SeTrain00143.asn', 'SeTrain09135.asn', 'SeTrain19153.asn'):
            if n in self.jobs:
                self._check(n)

    def test_conductor_and_voices(self):
        for n in ('Se2A000.asn', 'Se2B100.asn' if 'Se2B100.asn' in self.jobs else 'Se2B001.asn', 'Se2E510.asn',
                  'Voice0691.asn', 'Voice1270.asn', 'Voice2362.asn', 'Voice2847.asn', 'Voice3130.asn'):
            if n in self.jobs:
                self._check(n)

    def test_loop_region_of_common_sounds_matches_arm(self):
        for n in ('Se0021.asn', 'Se0031.asn', 'Se0045.asn'):
            a, _ = self.jobs[n].produce(self.ctx)
            with open(os.path.join(_env.ARM_DATA, n), 'rb') as f:
                arm = f.read(0x20)
            self.assertEqual(struct.unpack_from('<II', a, 0x10), struct.unpack_from('<II', arm, 0x10), n)

    def test_bank_structure_equals_arm(self):
        import allz
        for stem in ('se_com', 'se_mem'):
            name = 'cddata/se/%s.dat' % stem
            out, _n = ac.build_bank(self.ctx, name)
            with open(os.path.join(_env.ARM_DATA, name), 'rb') as f:
                arm = f.read()
            if allz.is_allz(arm):
                arm = allz.decompress(arm)
            wa, na, ta, _ = ac.parse_bank_head(arm)
            wo, no, to, _ = ac.parse_bank_head(out)
            self.assertEqual(wa, wo, stem)                       # header words incl. body size
            self.assertEqual(na, no, stem)                       # every node: offset, size, pitch, type, tail
            self.assertEqual(len(arm), len(out), stem)


if __name__ == '__main__':
    unittest.main()
