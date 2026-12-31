"""Audio converters: the PC release's sounds -> the ARM build's sound files.

What the two builds contain
---------------------------
PC release (cddata/...):
  * `*.wag` / `*.vag` / `*.int` are plain RIFF/WAVE PCM16 files (the PS2 SPU-ADPCM was decoded when the PC data was
    made).  Looping sounds carry a `smpl` chunk (loop start/end in samples).  Voices and effects are mono, the music
    (`dengo/music/*.int`) is stereo 22050 Hz.
  * `cddata/se/*.dat` are PS2 sound-bank *tables*: a DAT container whose head holds one 16-byte VP_HEAD node per sound
    {offset, size, pitch u16, type u16, u32} and whose body holds, per node, the (32-byte, NUL padded) cp932 PATH of
    the `.wag` that belongs to that node.  The sample data is in the wag files.
ARM build (Data/...):
  * `*.asn` : 32-byte ALSN header + payload.  The shipped files carry Ogg Vorbis (flags & 2) made from the same PCM
    (same sample rates as the PC wags; music resampled 22050 -> 48000).  Header (checked in both Ghidra and Binary
    Ninja pseudo-C of ALSoundLoaderAsn::Load 0x3c2874): +4 version(1), +5 flags, +6 channels, +7 bits, +8 rate,
    +0xc decoded PCM bytes, +0x10 loop start (bytes), +0x14 loop end (bytes), +0x18 payload offset.
    flags bit1 CLEAR = the payload is raw interleaved PCM read from +0x18 (size +0xc): this branch is NOT usable in the
    original (it ends with ALSoundImpOAL::Setup(NULL); measured on the RPi5 with gdb: moviePlay -> CreateTry ->
    ALSoundLoaderAsn::Load -> Setup+6 -> SIGSEGV at the title); bit1 set, bit2 clear = the generic path
    ALSoundImp::CreateTry(stream, +0x20) which dispatches the payload by CONTENT: Ogg Vorbis (the shipped files) or a
    RIFF/WAVE (ALSoundLoaderWav, the loader of the Data/*.wav files); bit3 = mp3 (only with UseMp3Flag); bit4 = loop the
    sound (BGM).  Output formats: 'vorbis' (ffmpeg) and 'wav' (RIFF WAVE inside the ALSN, stdlib only) both use the
    generic path; 'pcm' (raw payload) is only kept for the clean-room reimplementation, which plays it.
  * `cddata/se/*.dat` : the same DAT bank format, but with the SPU-ADPCM sample data merged into the body
    (nodes = {offset,size} into the body; a sound is 1 zero block + n/28 data blocks + (non-loop: 1 block with flag 7)).
    The original's Linux sound path reads only the node table (count + pitch) of these files and plays the `.asn`.

Mapping ARM name -> PC file (derived from the PC `se_*.dat` tables and verified by content correlation against the ARM
files, see tests/test_audio_conv.py):
  Voice####   rank in the sorted list of dengo/voice/*.vag (+ dengo/Chime/*.vag for 3128..3132); VOICE_RUNS below.
  Se2<A|B|D|E>###  A,B,D,E = conductor voice set kanko0..3 (uta/utb/utd/ute); ### = 100*line + node index of
                   kanko<k>_<line>.dat (line: yamanote 0, chuo 1, osaka 2, tokaido 3); common nodes (<183) once.
  SeTrain<NN>###  NN = engine type (the dat of the train, ENGINE_DAT), ### = node index of that dat (slot >= 98).
  Se####     the sound at that slot shared by all trains (SE_COMMON; bank 0, plus the two se_mem sounds as 33/34).
  Bgm####    BGM_MAP (PC music files).

Output formats (OPTIONS):
  'format'   'vorbis' (re-encode with the `ffmpeg` found on PATH: libvorbis or the native vorbis encoder; falls back to
             'wav' per file if it fails), 'wav' (stdlib only: RIFF WAVE payload in the ALSN) or 'pcm' (raw payload, see
             above: crashes the original); the driver picks 'vorbis' when ffmpeg can encode, else 'wav'
  'bgm_rate' 0 = keep the PC rate (22050 Hz, no resampling error) or e.g. 48000 (needs ffmpeg for the resampling)
  'se_bank_body' 'adpcm' (default: SPU-ADPCM body re-encoded from the wags, ARM layout) or 'stub' (the PC table as is)

No asset bytes are stored in this module: only names, rules and counts.
"""

import functools
import hashlib
import os
import re
import shutil
import struct
import subprocess

CLASSES = {
    'asn.voice': 'station/announcement voices Voice####.asn (PC dengo/voice + Chime wavs)',
    'asn.setrain': 'per-train sound effects SeTrain<engine><slot>.asn (PC se/train wavs via the se_*.dat tables)',
    'asn.se2': 'conductor/kanko voice sets Se2<A|B|D|E>###.asn (PC se/kanko0..3 wavs)',
    'asn.se': 'common sound effects Se####.asn (PC se/com, se/train/trcom, se/train/point, se/mem wavs)',
    'asn.bgm': 'music Bgm####.asn (PC dengo/music *.int)',
    'audio.wav': 'plain wav files in the Data root',
    'asn.movie': 'movie sound tracks ED_*/OP asn (PC .pss: MPEG-1 system stream with MP2 audio; needs ffmpeg)',
    'cddata.se': 'sound bank tables cddata/se/*.dat (ARM: tables with merged SPU-ADPCM bodies)',
}

OPTIONS = {'format': 'wav', 'bgm_rate': 0, 'se_bank_body': 'adpcm', 'vorbis_quality': 3}


def configure(**kw):
    for k, v in kw.items():
        if k not in OPTIONS:
            raise KeyError('unknown audio option ' + k)
        OPTIONS[k] = v


# ---------------------------------------------------------------------------
# mapping data (names and rules only)
# ---------------------------------------------------------------------------
# engine type (the NN of SeTrain<NN>###) -> sound bank file stem (ReadDiaDecisionGameData: descriptor {fileId, engineType})
ENGINE_DAT = {0: 'se_115', 1: 'se_183', 2: 'se_201', 3: 'se_205', 5: 'se_253', 6: 'se_E231', 7: 'se_E257',
              8: 'se_E351', 9: 'se_103', 10: 'se_113', 11: 'se_207', 12: 'se_221', 13: 'se_223_0',
              14: 'se_223_2000', 15: 'se_485', 16: 'se_583', 17: 'se_681', 18: 'se_683', 19: 'se_EF81',
              20: 'se_EF66', 21: 'se_kiha181'}

# Se#### (bank 0 common sounds; the two se_mem sounds are codes 33 and 34): code -> PC wag (below cddata/)
SE_COMMON = {
    0: 'se/com/D01START.wag', 2: 'se/com/D02CURSO.wag', 3: 'se/com/D03KETTE.wag', 4: 'se/com/D04KETTE.wag',
    7: 'se/com/D05CANSE.wag', 8: 'se/com/D06NOTSE.wag', 9: 'se/com/D07_MENU.wag', 10: 'se/com/D08GAMEN.wag',
    11: 'se/com/D09WINDO.wag', 12: 'se/com/D10LOADS.wag', 13: 'se/com/D11_PAGE.wag', 14: 'se/com/D12KOKUS.wag',
    15: 'se/com/D13_TYUI.wag', 19: 'se/com/B09PATAP.wag', 20: 'se/com/D27CAMER.wag',
    21: 'se/train/trcom/A01AIRCO.wag', 22: 'se/train/trcom/A02_ATSB.wag', 25: 'se/train/trcom/A05_ATC.wag',
    29: 'se/train/trcom/A15SIGNA.wag', 30: 'se/train/trcom/ATS_Loop.wag', 31: 'se/train/trcom/A17FRONT.wag',
    33: 'se/mem/A172FUSE.wag', 34: 'se/mem/A19_docking.wag', 35: 'se/train/trcom/kie.wag',
    36: 'se/train/trcom/A26AIRLO.wag', 37: 'se/train/trcom/A27AIRHI.wag', 38: 'se/train/trcom/A28BALLA.wag',
    39: 'se/train/trcom/A29SLAB1.wag', 40: 'se/train/trcom/A30BALLA.wag', 41: 'se/train/trcom/A31SLAB2.wag',
    42: 'se/train/trcom/A33BRIDG.wag', 45: 'se/train/trcom/A37_tonnel.wag', 46: 'se/train/trcom/A41_skeel.wag',
    48: 'se/train/trcom/A68_fue01.wag', 49: 'se/train/trcom/A68_fue02.wag', 51: 'se/train/trcom/B01STNNO.wag',
    52: 'se/train/trcom/B02STNNO.wag', 53: 'se/train/trcom/B03STNNO.wag', 54: 'se/train/trcom/B04STNNO.wag',
    55: 'se/train/trcom/B18_fumikiri.wag', 56: 'se/train/trcom/B19_fumikiriB.wag', 57: 'se/train/trcom/D17GAIDO.wag',
    58: 'se/train/trcom/D18GAIDO.wag', 59: 'se/train/trcom/D19GAIDO.wag', 60: 'se/train/trcom/D20GAIDO.wag',
    65: 'se/train/trcom/D25CHINB.wag', 74: 'se/train/trcom/D23_stopwatch.wag',
    75: 'se/train/trcom/D24_dobblescore.wag', 76: 'se/train/trcom/D25_speed_just.wag',
    77: 'se/train/trcom/D26_repair.wag', 78: 'se/train/trcom/D29_timecount.wag',
    79: 'se/train/trcom/D37_tetsu_gate.wag', 80: 'se/train/trcom/D27_seikai.wag',
    81: 'se/train/trcom/D28_fuseikai.wag', 82: 'se/train/trcom/D30_combo1.wag', 83: 'se/train/trcom/D31_combo2.wag',
    84: 'se/train/trcom/D32_combo3.wag', 85: 'se/train/trcom/D33_item1.wag', 86: 'se/train/trcom/D34_item2.wag',
    87: 'se/train/trcom/D35_item3.wag', 88: 'se/train/trcom/bgm12.wag',
    101: 'se/train/point/rail_soft1.wag', 102: 'se/train/point/rail_soft2.wag', 103: 'se/train/point/rail_soft3.wag',
    104: 'se/train/point/rail_soft4.wag', 105: 'se/train/point/rail_soft5.wag', 106: 'se/train/point/rail_soft6.wag',
    107: 'se/train/point/rail_soft7.wag', 108: 'se/train/point/rail_bridgeS1.wag',
    109: 'se/train/point/rail_bridgeS2.wag', 111: 'se/train/point/rail_bridgeH2.wag',
    112: 'se/train/point/rail_bridgeH3.wag', 113: 'se/train/point/rail_hard1.wag', 114: 'se/train/point/rail_hard2.wag',
    115: 'se/train/point/rail_hard3.wag', 116: 'se/train/point/rail_hard4.wag',
}

# SeTrain files whose slot is a dummy in the train's own PC table but which the ARM build fills with a sound that
# the PC release keeps in another slot / train (content-matched, 9..20 dB SNR against the ARM decode)
SETRAIN_OVERRIDES = {
    'SeTrain00136': 'se/train/engine/west/113_VAG/113_breaki.wag',
    'SeTrain01136': 'se/train/engine/east/115_VAG/115_air.wag',
    'SeTrain02136': 'se/train/engine/east/209_500_VAG/209_breaki.wag',
    'SeTrain05136': 'se/train/engine/west/221_VAG/221_breaki.wag',
    'SeTrain06136': 'se/train/engine/west/221_VAG/221_breaki.wag',
    'SeTrain06166': 'se/train/engine/east/E231_VAG/E231_pass.wag',
    'SeTrain07166': 'se/train/engine/west/113_VAG/113_pass.wag',
    'SeTrain08166': 'se/train/engine/west/113_VAG/113_pass.wag',
    'SeTrain09136': 'se/train/engine/west/221_VAG/221_breaki.wag',
    'SeTrain12136': 'se/train/engine/west/103_VAG/103_air.wag',
    'SeTrain15136': 'se/train/engine/east/115_VAG/115_air.wag',
    'SeTrain16136': 'se/train/engine/west/583_VAG/583_break_kaijyo.wag',
    'SeTrain19136': 'se/train/engine/west/EF81_VAG/EF81_break_kaijyo.wag',
    'SeTrain21136': 'se/train/engine/west/キハ181_VAG/181_air.wag',
}

# Voice IDs: (first id, first file stem); within a run the ids follow the case-insensitive sorted file list of the
# directory (PC-only files in VOICE_SKIP take no id).  'CHIME:' = dengo/Chime.
VOICE_RUNS = [(691, 'yam_f_a001'), (1270, 'chu_m_a001'), (2075, 'tetu001b'), (2076, 'amsp00'), (2101, 'cond00'),
              (2174, 'pass00'), (2176, 'sped02'), (2179, 'sect00'), (2225, 'tetu003'), (2362, 'osa_f_a001'),
              (2847, 'tok_m_a001'), (3128, 'CHIME:osaka_kyoto11LtdExp'), (3129, 'CHIME:shinosaka_kobe15local')]
VOICE_SKIP = {'yam_f_e044b', 'osa_f_e006', 'pass02', 'pass03', 'pass04'}

# Bgm id -> PC music file (the two pairs Bgm0540/2301 and Bgm1948/3271 are identical files on both sides)
BGM_MAP = {23: 'BGM004', 24: 'BGM18', 27: 'BGM05', 28: 'BGM17', 540: 'BGM07_OSA', 1948: 'BGM08_CHU', 2231: 'BGM009',
           2301: 'BGM07_YAM', 3271: 'BGM08_TOK', 3412: 'BGM011', 3413: 'BGM06', 3414: 'BGM22'}

KANKO_LINES = ['yamanote', 'chuo', 'osaka', 'tokaido']
KANKO_LETTER = {'A': 0, 'B': 1, 'D': 2, 'E': 3}
KANKO_COMMON_NODES = 183            # nodes below this index are the sounds shared by all lines

WAV_MAP = {'yamchu_stmt_a046.wav': 'cddata/dengo/voice/yamchu_stmt_a046.vag'}

# movie sound tracks: ARM name stem -> PC movie (other names: the same stem, case-insensitive)
MOVIE_MAP = {'East_OP_Take2_1280': 'East_OP', 'WestOP_Take2_1280': 'West_OP'}
MP2_DECODER_DELAY = 481             # frames the ARM tracks start after the PC stream (ffmpeg MP2 decode, 1152-sample frames)


# ---------------------------------------------------------------------------
# RIFF/WAVE
# ---------------------------------------------------------------------------
class Wav:
    __slots__ = ('rate', 'channels', 'bits', 'data', 'loop')

    def __init__(self, rate, channels, bits, data, loop):
        self.rate = rate
        self.channels = channels
        self.bits = bits
        self.data = data            # interleaved little-endian PCM bytes
        self.loop = loop            # (start, end) in sample FRAMES or None

    @property
    def frames(self):
        return len(self.data) // (self.channels * (self.bits // 8))


def parse_wav(b):
    if len(b) < 12 or b[:4] != b'RIFF' or b[8:12] != b'WAVE':
        raise ValueError('not a RIFF/WAVE file')
    pos = 12
    fmt = data = loop = None
    while pos + 8 <= len(b):
        cid = b[pos:pos + 4]
        sz = struct.unpack_from('<I', b, pos + 4)[0]
        body = b[pos + 8:pos + 8 + sz]
        if cid == b'fmt ':
            tag, ch, rate, _br, _al, bits = struct.unpack_from('<HHIIHH', body, 0)
            if tag != 1:
                raise ValueError('only PCM wav files are supported (format tag %d)' % tag)
            fmt = (rate, ch, bits)
        elif cid == b'data':
            data = body
        elif cid == b'smpl' and len(body) >= 36:
            nloops = struct.unpack_from('<I', body, 28)[0]
            if nloops and len(body) >= 36 + 24:
                _id, _typ, start, end = struct.unpack_from('<4I', body, 36)
                loop = (start, end)
        pos += 8 + sz + (sz & 1)
    if fmt is None or data is None:
        raise ValueError('wav file without fmt/data chunk')
    frame = fmt[1] * (fmt[2] // 8)
    data = data[:len(data) // frame * frame]
    return Wav(fmt[0], fmt[1], fmt[2], bytes(data), loop)


# ---------------------------------------------------------------------------
# ALSN container
# ---------------------------------------------------------------------------
def asn_header(flags, channels, bits, rate, pcm_bytes, loop_start, loop_end, payload_off):
    return struct.pack('<4sBBBBIIIIII', b'ALSN', 1, flags, channels, bits, rate, pcm_bytes,
                       loop_start, loop_end, payload_off, 0)


def make_asn_pcm(wav, loop_bytes=(0, 0), loop_flag=False):
    """ALSN with a raw PCM payload (flags bit1 clear: ALSoundLoaderAsn::Load takes the PCM at +0x18)."""
    flags = 0x01 | (0x10 if loop_flag else 0)
    return asn_header(flags, wav.channels, wav.bits, wav.rate, len(wav.data),
                      loop_bytes[0], loop_bytes[1], 0x20) + wav.data


def vorbis_available():
    """True when ffmpeg can encode Ogg Vorbis (libvorbis or the native encoder)."""
    if not shutil.which('ffmpeg'):
        return False
    try:
        encode_vorbis(Wav(22050, 1, 16, bytes(2 * 4096), None))
        return True
    except Exception:       # noqa: BLE001
        return False


def have_ffmpeg():
    return shutil.which('ffmpeg')


def _ffmpeg(args, data):
    p = subprocess.run([shutil.which('ffmpeg'), '-v', 'error', '-nostdin'] + args, input=data,
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if p.returncode != 0:
        raise RuntimeError('ffmpeg failed: ' + p.stderr.decode('utf-8', 'replace')[:200])
    return p.stdout


def encode_vorbis(wav):
    """Ogg Vorbis bytes of `wav` via ffmpeg (libvorbis, else the native vorbis encoder)."""
    base = ['-f', 's16le', '-ar', str(wav.rate), '-ac', str(wav.channels), '-i', 'pipe:0']
    q = str(OPTIONS['vorbis_quality'])
    try:
        return _ffmpeg(base + ['-c:a', 'libvorbis', '-q:a', q, '-f', 'ogg', 'pipe:1'], wav.data)
    except RuntimeError:
        return _ffmpeg(base + ['-c:a', 'vorbis', '-strict', '-2', '-q:a', q, '-f', 'ogg', 'pipe:1'], wav.data)


def resample(wav, rate):
    """Resample with ffmpeg (needed only for OPTIONS['bgm_rate'])."""
    out = _ffmpeg(['-f', 's16le', '-ar', str(wav.rate), '-ac', str(wav.channels), '-i', 'pipe:0',
                   '-ar', str(rate), '-f', 's16le', 'pipe:1'], wav.data)
    loop = None
    if wav.loop:
        loop = (wav.loop[0] * rate // wav.rate, wav.loop[1] * rate // wav.rate)
    return Wav(rate, wav.channels, wav.bits, out, loop)


def make_riff_wav(wav):
    """Plain RIFF/WAVE (PCM) bytes of `wav` (no smpl chunk: the ALSN header carries the loop)."""
    bps = wav.bits // 8
    fmt = struct.pack('<HHIIHH', 1, wav.channels, wav.rate, wav.rate * wav.channels * bps,
                      wav.channels * bps, wav.bits)
    body = b'WAVE' + b'fmt ' + struct.pack('<I', len(fmt)) + fmt + b'data' + struct.pack('<I', len(wav.data)) + wav.data
    if len(wav.data) & 1:
        body += b'\x00'
    return b'RIFF' + struct.pack('<I', len(body)) + body


def make_asn_wav(wav, loop_bytes=(0, 0), loop_flag=False):
    """ALSN (flags bit1 set: the generic ALSoundImp::CreateTry path) around a RIFF/WAVE PCM payload at +0x20.

    The original dispatches the payload by content: 'RIFF'/'WAVE' goes to ALSoundLoaderWav (the loader that
    plays the Data/*.wav files), which is a tested path; the ALSN header then sets loop start/end and the loop
    flag.  The direct raw-PCM branch of ALSoundLoaderAsn::Load (flags bit1 clear) is NOT usable: it ends with a
    call of ALSoundImpOAL::Setup(NULL) and the game crashes there (gdb backtrace: moviePlay -> CreateTry ->
    ALSoundLoaderAsn::Load -> ALSoundImpOAL::Setup+6 -> SIGSEGV)."""
    flags = 0x03 | (0x10 if loop_flag else 0)
    return asn_header(flags, wav.channels, wav.bits, wav.rate, len(wav.data), loop_bytes[0],
                      loop_bytes[1], 0) + make_riff_wav(wav)


def make_asn(wav, loop_bytes=(0, 0), loop_flag=False, fmt=None):
    """ALSN bytes for `wav`; (bytes, note)."""
    fmt = fmt or OPTIONS['format']
    if fmt == 'wav':
        return make_asn_wav(wav, loop_bytes, loop_flag), 'wav'
    if fmt == 'vorbis' and have_ffmpeg():
        try:
            ogg = encode_vorbis(wav)
            flags = 0x03 | (0x10 if loop_flag else 0)
            return (asn_header(flags, wav.channels, wav.bits, wav.rate, len(wav.data), loop_bytes[0],
                               loop_bytes[1], 0) + ogg, 'vorbis')
        except RuntimeError:
            return make_asn_wav(wav, loop_bytes, loop_flag), 'wav'
    if fmt == 'vorbis':
        return make_asn_wav(wav, loop_bytes, loop_flag), 'wav'
    return make_asn_pcm(wav, loop_bytes, loop_flag), 'pcm'


def loop_bytes_for(wav, style=None):
    """ARM loop region (bytes of decoded PCM) from the wav's smpl loop.

    The ARM files keep the PC loop start and end the loop a few samples before the end of the data (the amount
    differs per file because the ARM build re-encoded and trimmed the audio: 28 frames, the last SPU-ADPCM block,
    is the most common value and matches the common sounds exactly).  A loop that starts at frame 0 is not stored
    (ARM: loop region 0/0 = no loop)."""
    if not wav.loop or wav.loop[0] <= 0:
        return (0, 0)
    fb = wav.channels * (wav.bits // 8)
    start, end = wav.loop
    end = min(end, wav.frames) - 28
    if end <= start:
        return (0, 0)
    return (start * fb, end * fb)


# ---------------------------------------------------------------------------
# PC side helpers
# ---------------------------------------------------------------------------
def _norm(path):
    return path.replace('\\', '/')


def parse_bank_head(data):
    """(header words, [(offset, size, pitch, type, tail)], terminator, [path of each node]) of a DAT sound bank."""
    if data[:4] != b'DAT\x00':
        raise ValueError('not a DAT sound bank')
    words = struct.unpack_from('<8I', data, 0)
    head_off, body_off = words[2], words[4]
    nodes = []
    paths = []
    o = head_off
    term = None
    while o + 16 <= len(data):
        off, size, pitch, typ, tail = struct.unpack_from('<IIHHI', data, o)
        if struct.unpack_from('<i', data, o + 4)[0] < 0:
            term = (off, size, pitch, typ, tail)
            break
        nodes.append((off, size, pitch, typ, tail))
        raw = data[body_off + off:body_off + off + size]
        paths.append(_norm(raw.split(b'\x00')[0].decode('cp932', 'replace')))
        o += 16
    return words, nodes, term, paths


def _is_dummy(path):
    return os.path.basename(path).lower().startswith('dummy')


class _Banks:
    """Parsed PC sound banks of one context (cached)."""

    def __init__(self, ctx):
        self.ctx = ctx
        self._c = {}

    def paths(self, stem):
        if stem not in self._c:
            rel = 'cddata/se/%s.dat' % stem
            if not self.ctx.pc_has(rel):
                self._c[stem] = None
            else:
                self._c[stem] = parse_bank_head(self.ctx.pc_read(rel))[3]
        return self._c[stem]


_BANKS = {}


def banks(ctx):
    b = _BANKS.get(id(ctx))
    if b is None or b.ctx is not ctx:
        b = _BANKS[id(ctx)] = _Banks(ctx)
    return b


# ---------------------------------------------------------------------------
# name -> PC source rules
# ---------------------------------------------------------------------------
def _sorted_dir(ctx, d):
    names = [os.path.basename(p) for p in ctx.pc_list(d)]
    return sorted(names, key=str.lower)


class _VoiceTable:
    def __init__(self, ctx):
        self.v = [n[:-4] for n in _sorted_dir(ctx, 'cddata/dengo/voice') if n.lower().endswith('.vag')]
        self.v = [n for n in self.v if n not in VOICE_SKIP]
        self.c = [n[:-4] for n in _sorted_dir(ctx, 'cddata/dengo/Chime') if n.lower().endswith('.vag')]

    def source(self, vid):
        run = None
        for r in VOICE_RUNS:
            if r[0] <= vid:
                run = r
        if run is None:
            return None
        first = run[1]
        if first.startswith('CHIME:'):
            lst, stem, d = self.c, first[6:], 'cddata/dengo/Chime/'
        else:
            lst, stem, d = self.v, first, 'cddata/dengo/voice/'
        if stem not in lst:
            return None
        k = lst.index(stem) + (vid - run[0])
        return d + lst[k] + '.vag' if k < len(lst) else None


def voice_source(ctx, vid):
    t = getattr(ctx, '_audio_voice', None)
    if t is None:
        t = _VoiceTable(ctx)
        try:
            ctx._audio_voice = t
        except Exception:
            pass
    return t.source(vid)


def kanko_source(ctx, letter, slot):
    """PC wag of Se2<letter><slot>, or None (dummy in the PC tables).

    slot = 100 * line + node index of the line's bank (yamanote 0 .. tokaido 3); the nodes below
    KANKO_COMMON_NODES are common to all lines and exported once, with line 0."""
    k = KANKO_LETTER[letter]
    b = banks(ctx)
    for li in (3, 2, 1, 0):
        j = slot - 100 * li
        paths = b.paths('kanko%d_%s' % (k, KANKO_LINES[li]))
        if paths is None or j < 0 or j >= len(paths):
            continue
        if li > 0 and j < KANKO_COMMON_NODES:
            continue
        p = paths[j]
        if li == 0 and j < KANKO_COMMON_NODES and _is_dummy(p):
            # the yamanote table has dummies where another line carries the sound
            for ln in KANKO_LINES[1:]:
                other = b.paths('kanko%d_%s' % (k, ln))
                if other and j < len(other) and not _is_dummy(other[j]):
                    return other[j]
            return None
        return None if _is_dummy(p) else p
    return None


def setrain_source(ctx, nn, slot, name):
    if name in SETRAIN_OVERRIDES:
        return 'cddata/' + SETRAIN_OVERRIDES[name]
    stem = ENGINE_DAT.get(nn)
    if stem is None:
        return None
    paths = banks(ctx).paths(stem)
    if paths is None or slot >= len(paths) or _is_dummy(paths[slot]):
        return None
    return paths[slot]


def se_source(slot):
    p = SE_COMMON.get(slot)
    return 'cddata/' + p if p else None


# ---------------------------------------------------------------------------
# jobs
# ---------------------------------------------------------------------------
def _read_wav(ctx, rel):
    return parse_wav(ctx.pc_read(rel))


def _produce_wag(rel, style, ctx):
    wav = _read_wav(ctx, rel)
    asn, how = make_asn(wav, loop_bytes_for(wav, style))
    return asn, {'status': 'converted', 'note': '%s from %s' % (how, rel)}


def _produce_voice(rel, ctx):
    wav = _read_wav(ctx, rel)
    asn, how = make_asn(wav)
    return asn, {'status': 'converted', 'note': '%s from %s' % (how, rel)}


def _produce_bgm(rel, ctx):
    wav = _read_wav(ctx, rel)
    rate = int(OPTIONS['bgm_rate'] or 0)
    note = 'pcm %d Hz' % wav.rate
    if rate and rate != wav.rate:
        if have_ffmpeg():
            wav = resample(wav, rate)
            note = 'resampled to %d Hz with ffmpeg' % rate
        else:
            note = 'ffmpeg not found: kept %d Hz' % wav.rate
    asn, how = make_asn(wav, (0, 0), loop_flag=True)
    return asn, {'status': 'converted', 'note': '%s, %s from %s' % (how, note, rel)}


def _produce_movie_audio(rel, ctx):
    """48 kHz stereo ASN of the audio stream of a PC .pss movie (decoded with ffmpeg)."""
    pcm = _ffmpeg(['-i', ctx.pc_path(rel), '-vn', '-f', 's16le', '-acodec', 'pcm_s16le', '-ar', '48000', '-ac', '2',
                   'pipe:1'], None)
    pcm = pcm[MP2_DECODER_DELAY * 4:]
    wav = Wav(48000, 2, 16, pcm, None)
    asn, how = make_asn(wav)       # the configured payload format (vorbis / wav / pcm)
    return asn, {'status': 'converted', 'note': '%s 48000 Hz from the MP2 track of %s' % (how, rel)}


def _produce_wavfile(rel, ctx):
    return ctx.pc_read(rel), {'status': 'converted', 'note': 'PC wav copied from ' + rel}


def build_jobs(ctx):
    from jobs import Job
    arm = ctx.arm_manifest
    jobs = []
    names = sorted(p for p, e in arm.items() if e.klass in ('asn.voice', 'asn.setrain', 'asn.se2', 'asn.se',
                                                           'asn.bgm', 'asn.movie', 'audio.wav'))
    for name in names:
        ent = arm[name]
        src = None
        fn = None
        m = re.fullmatch(r'Voice(\d{4})\.asn', name)
        if m:
            src = voice_source(ctx, int(m.group(1)))
            fn = functools.partial(_produce_voice, src)
        m = re.fullmatch(r'Se2([ABDE])(\d{3})\.asn', name)
        if m:
            src = kanko_source(ctx, m.group(1), int(m.group(2)))
            fn = functools.partial(_produce_wag, src, 'train')
        m = re.fullmatch(r'SeTrain(\d\d)(\d{3})\.asn', name)
        if m:
            src = setrain_source(ctx, int(m.group(1)), int(m.group(2)), name[:-4])
            fn = functools.partial(_produce_wag, src, 'train')
        m = re.fullmatch(r'Se(\d{4})\.asn', name)
        if m:
            src = se_source(int(m.group(1)))
            fn = functools.partial(_produce_wag, src, 'se')
        m = re.fullmatch(r'Bgm(\d{4})\.asn', name)
        if m:
            stem = BGM_MAP.get(int(m.group(1)))
            src = 'cddata/dengo/music/%s.int' % stem if stem else None
            fn = functools.partial(_produce_bgm, src)
        if ent.klass == 'asn.movie':
            stem = MOVIE_MAP.get(name[:-4], name[:-4]).lower()
            src = None
            if have_ffmpeg():
                for p in ctx.pc_list('cddata/dengo/Movie'):
                    if os.path.basename(p).lower() == stem + '.pss':
                        src = 'cddata/dengo/Movie/' + os.path.basename(p)
            fn = functools.partial(_produce_movie_audio, src)
        if name in WAV_MAP:
            src = WAV_MAP[name]
            fn = functools.partial(_produce_wavfile, src)
        if not src or not ctx.pc_has(src):
            continue
        job = Job(name, ent.klass, [src], fn, exact=False,
                  note='lossy/PCM re-container of the PC wav (see audio_conv docstring)')
        job.version = 1
        jobs.append(job)
    # sound banks
    for name in sorted(p for p, e in arm.items() if e.klass == 'cddata.se'):
        if not ctx.pc_has(name):
            continue
        job = Job(name, 'cddata.se', [name], functools.partial(_produce_bank, name), exact=False,
                  note='PC bank table + SPU-ADPCM body re-encoded from the wags')
        job.version = 1
        jobs.append(job)
    return jobs


# ---------------------------------------------------------------------------
# SPU-ADPCM (PS2/PS1 VAG blocks) encoder and decoder
# ---------------------------------------------------------------------------
_COEF = ((0, 0), (60, 0), (115, -52), (98, -55), (122, -60))


def adpcm_decode(blocks):
    """Decode SPU-ADPCM blocks (bytes, 16 per block) to a list of int samples (flags ignored)."""
    h1 = h2 = 0
    out = []
    for b in range(0, len(blocks) - 15, 16):
        pred = (blocks[b] >> 4) % 5
        shift = blocks[b] & 15
        c0, c1 = _COEF[pred]
        for i in range(28):
            byte = blocks[b + 2 + (i >> 1)]
            n = (byte >> 4) if (i & 1) else (byte & 15)
            s = ((n << 12) ^ 0x8000) - 0x8000
            s = (s >> shift) + ((h1 * c0 + h2 * c1 + 32) >> 6)
            s = -32768 if s < -32768 else 32767 if s > 32767 else s
            out.append(s)
            h2 = h1
            h1 = s
    return out


def _encode_block(x, h1, h2):
    """Encode 28 samples; returns (16 bytes with flags 0, h1, h2)."""
    best = None
    for f in range(5):
        c0, c1 = _COEF[f]
        pa, pb = h1, h2
        lo = hi = 0
        for v in x:
            r = v - ((pa * c0 + pb * c1 + 32) >> 6)
            if r < lo:
                lo = r
            elif r > hi:
                hi = r
            pb = pa
            pa = v
        s = 12
        while s > 0 and (hi > 7 * (1 << (12 - s)) or lo < -8 * (1 << (12 - s))):
            s -= 1
        step = 1 << (12 - s)
        a, b2 = h1, h2
        err = 0
        nibs = []
        for v in x:
            p = (a * c0 + b2 * c1 + 32) >> 6
            n = (v - p + (step >> 1)) // step
            n = -8 if n < -8 else 7 if n > 7 else n
            d = p + n * step
            d = -32768 if d < -32768 else 32767 if d > 32767 else d
            e = v - d
            err += e * e
            nibs.append(n & 15)
            b2 = a
            a = d
        if best is None or err < best[0]:
            best = (err, f, s, nibs, a, b2)
            if err == 0:
                break
    _err, f, s, nibs, a, b2 = best
    blk = bytearray(16)
    blk[0] = (f << 4) | s
    for i in range(14):
        blk[2 + i] = nibs[2 * i] | (nibs[2 * i + 1] << 4)
    return bytes(blk), a, b2


def adpcm_encode(samples, loop=None):
    """Samples (int list) -> SPU-ADPCM blocks in the ARM bank layout.

    block 0: zero block; data blocks 1..n/28 (flags: 2 inside a loop, 6 on the loop-start block, 3 on the last
    one; without a loop 0 and 1 on the last one); without a loop one extra block (flags 7, 0x77 filler) follows."""
    n = len(samples)
    pad = (-n) % 28
    if pad:
        samples = list(samples) + [0] * pad
    nblk = len(samples) // 28
    out = bytearray(16)
    h1 = h2 = 0
    for k in range(nblk):
        x = samples[k * 28:(k + 1) * 28]
        if not any(x) and h1 == 0 and h2 == 0:
            blk, h1, h2 = bytes(16), 0, 0
        else:
            blk, h1, h2 = _encode_block(x, h1, h2)
        blk = bytearray(blk)
        if loop is not None:
            blk[1] = 2
            if k == loop // 28:
                blk[1] = 6
            if k == nblk - 1:
                blk[1] = 3
        elif k == nblk - 1:
            blk[1] = 1
        out += blk
    if loop is None:
        out += bytes([0, 7]) + bytes([0x77] * 14)
    return bytes(out)


_DUMMY_NODE = bytes(16) + bytes([0, 1]) + bytes(14) + bytes([0, 7]) + bytes(14)


_ADPCM_CACHE = {}


def _wag_blocks(raw, loop):
    """SPU-ADPCM blocks of one wag (cached per process: the banks share most of their sounds)."""
    key = (hashlib.md5(raw).hexdigest(), loop)
    blk = _ADPCM_CACHE.get(key)
    if blk is None:
        wav = parse_wav(raw)
        if wav.channels != 1 or wav.bits != 16:
            raise ValueError('bank sounds must be mono 16-bit')
        samples = struct.unpack('<%dh' % wav.frames, wav.data)
        blk = adpcm_encode(samples, loop=loop[0] if loop else None)
        if len(_ADPCM_CACHE) > 600:
            _ADPCM_CACHE.pop(next(iter(_ADPCM_CACHE)))
        _ADPCM_CACHE[key] = blk
    return blk


def build_bank(ctx, rel, body='adpcm'):
    """ARM-layout sound bank from the PC bank table `rel` ('cddata/se/xx.dat') and the wags it names."""
    data = ctx.pc_read(rel)
    words, nodes, term, paths = parse_bank_head(data)
    if body == 'stub':
        return data, 'PC table as is'
    head_off = words[2]
    blocks = []
    pos = 0
    head = bytearray()
    for (off, size, pitch, typ, tail), p in zip(nodes, paths):
        if _is_dummy(p) or not ctx.pc_has(p):
            blk = _DUMMY_NODE
        else:
            raw = ctx.pc_read(p)
            wav = parse_wav(raw)
            loop = wav.loop if wav.loop and wav.loop[0] >= 0 and wav.loop[1] > wav.loop[0] else None
            blk = _wag_blocks(raw, loop)
        head += struct.pack('<IIHHI', pos, len(blk), pitch, typ, tail)
        blocks.append(blk)
        pos += len(blk)
    head += struct.pack('<IIHHI', *term)
    body_off = head_off + len(head)
    hdr = struct.pack('<8I', words[0], words[1], head_off, len(head), body_off, pos, 0, 0)
    hdr = hdr + bytes(head_off - len(hdr))
    return hdr + bytes(head) + b''.join(blocks), 'ADPCM body re-encoded from %d wags' % len(nodes)


def _produce_bank(rel, ctx):
    out, note = build_bank(ctx, rel, OPTIONS['se_bank_body'])
    ent = ctx.arm_manifest.get(rel)
    if ent is not None and ent.allz and ctx.compress == 'allz':
        import allz
        # the ARM build's tool stops the window search at 256 KiB for the kanko banks
        out = allz.compress(out, max_window_log2=18 if rel.lower().rsplit('/', 1)[-1].startswith('kanko') else 19)
    return out, {'status': 'converted', 'note': note}
