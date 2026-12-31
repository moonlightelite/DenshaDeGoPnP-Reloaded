"""ETC1 and EC1A textures and the ALTX / ALIG atlas container of the ARM build (module A).

Formats (measured on the 295 `.atx` entries of the ARM archives; `src/assets/altx_atlas.h`, `texture_mesh.h`):

ALTX atlas file written by `build_atx` (every atlas of the aar archives has exactly this shape)::

    +0x00 'ALTX', u8 0 (absolute descriptor offsets), u8 0, u16 1 (one child), u32 0x18 (image offset)
    +0x0c u16 0x10 (descriptor offset), u16 0
    +0x10 child descriptor: u32 0 (resource id), u16 0 (no bounds), u8 0x04 (linear filter), u8 0
    +0x18 'ALIG' u8 1 (layout mode) u8 flags (1 for EC1A, 0 for ETC1) u16 0, fourcc 'EC1A' | 'ETC1', u32 0,
          u32 width, u32 height, u16 1 (mips), u16 0x20, u32 0x20 (pixel data offset from the ALIG header)
    +0x38 the ETC1 stream of the colour (w * h / 2 bytes), for EC1A followed by a SECOND ETC1 stream of the same size whose red
          channel is the alpha of the texture (the original's ALETC1AlphaImageImp::AssignColorAlphaMain 0x3c2b9c copies the colour
          image and the alpha image, both ALETC1ImageImp 'ETC1', one after the other: Ghidra and Binary Ninja agree; the 4-bpp nibble
          reading of the alpha plane in older notes is wrong).

ETC1 block (8 bytes, two big-endian words, 4x4 pixels, blocks row-major): the standard Khronos layout (flip, differential mode,
table codewords, pixel index bits at x * 4 + y).  Decoder: the standard one; differential deltas that leave 0..31 are clamped.

Encoder: the original binary contains Ericsson's ETCPACK in ALImageHandlerETC.cpp (compressBlockDiffFlip*), and its
`ALETC1ImageImp::CompressMain` (0x3d0d4c) calls compressBlockDiffFlipMediumPerceptual (0x3cd368).  Calling those functions natively
(tools/lane/etc1_oracle.c, tools/pc_assets/aar/etc1_oracle.py) shows that the shipped compressors are DEGENERATE: they ignore the modifier
table (every block comes out with table 0 and all pixel indices 3), so they cannot have produced the ARM atlases, whose ETC1 data come from
an offline tool.  Ground truth for that tool: Effect.aar holds every image as a raw BGRA `.aig` next to the `.atx` made from it (13,888 blocks,
colour and alpha planes).  Measured (note local/research/aar_etc1_encoder_2026-11-14.md): quality 'fast' (average colours, best table, perceptual
weights) reproduces 75.7 % of the ARM bytes, 'medium' (the +-3 search of the decompiled routine) 65 %, 'exact' (fast, but an exactly representable
block takes the medium search's zero-error encoding) 76.0 %; 100 % of the exactly representable blocks.  The ARM tool's base colour search is not
identified, so no quality is bit-exact on blocks that need one.  etc1.c carries the provenance / licence note (ETCPACK is (c) Ericsson AB; no
ETCPACK source text is reproduced).

Speed: a C helper (etc1.c) is compiled at first use with the system C compiler into a cache directory (env AAR_CACHE_DIR, else
~/.cache/pc_assets); `OMP_NUM_THREADS` / `threads=` select the OpenMP thread count when the compiler supports `-fopenmp`.
Without a compiler a pure Python decoder and a simple (average colour) Python encoder are used.
"""

import ctypes
import hashlib
import os
import shutil
import struct
import subprocess
import sys
import tempfile

__all__ = ['accelerated', 'decode_etc1', 'encode_etc1', 'decode_ec1a', 'encode_ec1a', 'build_atx', 'parse_atx',
           'etc1_size', 'EtcError', 'QUALITIES']

_HERE = os.path.dirname(os.path.abspath(__file__))


class EtcError(ValueError):
    pass


def etc1_size(w, h):
    return (w // 4) * (h // 4) * 8


# ----------------------------------------------------------------------------------------------------- C accelerator

_LIB = None
_LIB_TRIED = False


def _cache_dirs():
    d = os.environ.get('AAR_CACHE_DIR')
    if d:
        yield d
    yield os.path.join(os.path.expanduser('~'), '.cache', 'pc_assets')
    yield os.path.join(_HERE, '.cache')
    yield os.path.join(tempfile.gettempdir(), 'aar_cache_%d' % (os.getuid() if hasattr(os, 'getuid') else 0))


def _build_lib():
    if os.environ.get('AAR_NO_ACCEL'):
        return None
    src_path = os.path.join(_HERE, 'etc1.c')
    try:
        with open(src_path, 'rb') as f:
            src = f.read()
    except OSError:
        return None
    tag = hashlib.sha1(src).hexdigest()[:12]
    ext = '.dll' if sys.platform.startswith('win') else '.so'
    compilers = [os.environ.get('CC')] + ['cc', 'gcc', 'clang']
    cc = next((shutil.which(c) for c in compilers if c and shutil.which(c)), None)
    for d in _cache_dirs():
        for omp in (True, False):
            so = os.path.join(d, 'aar_etc1_%s_%s%s%s' % (tag, sys.platform, '_omp' if omp else '', ext))
            try:
                if not os.path.exists(so):
                    if cc is None:
                        return None
                    os.makedirs(d, exist_ok=True)
                    tmp = so + '.%d.tmp' % os.getpid()
                    cmd = [cc, '-O2', '-ffp-contract=off', '-shared', '-fPIC', '-o', tmp, src_path]
                    if omp:
                        cmd.insert(2, '-fopenmp')
                    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=300)
                    if r.returncode != 0:
                        continue
                    os.replace(tmp, so)
                lib = ctypes.CDLL(so)
                lib.etc1_decode.argtypes = [ctypes.c_char_p, ctypes.c_int, ctypes.c_int, ctypes.c_void_p, ctypes.c_int]
                lib.etc1_decode.restype = ctypes.c_int
                lib.etc1_encode.argtypes = [ctypes.c_char_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int,
                                            ctypes.c_int, ctypes.c_void_p]
                lib.etc1_encode.restype = ctypes.c_int
                lib.etc1_encode_block_medium.argtypes = [ctypes.c_char_p, ctypes.c_int, ctypes.c_int, ctypes.c_void_p]
                lib.etc1_encode_block_fast.argtypes = [ctypes.c_char_p, ctypes.c_int, ctypes.c_void_p]
                return lib
            except (OSError, subprocess.SubprocessError):
                continue
    return None


def _lib():
    global _LIB, _LIB_TRIED
    if not _LIB_TRIED:
        _LIB_TRIED = True
        try:
            _LIB = _build_lib()
        except Exception:  # noqa: BLE001
            _LIB = None
    return _LIB


def accelerated():
    """True when the compiled helper is in use."""
    return _lib() is not None


def _set_threads(threads):
    if threads:
        os.environ['OMP_NUM_THREADS'] = str(int(threads))


# ----------------------------------------------------------------------------------------------------- Python fallback

_CP = ((-8, -2, 2, 8), (-17, -5, 5, 17), (-29, -9, 9, 29), (-42, -13, 13, 42),
       (-60, -18, 18, 60), (-80, -24, 24, 80), (-106, -33, 33, 106), (-183, -47, 47, 183))


def _clamp255(v):
    return 0 if v < 0 else (255 if v > 255 else v)


def _decode_block_py(blk):
    w1, w2 = struct.unpack('>II', blk)
    diff, flip, t1, t2 = (w1 >> 1) & 1, w1 & 1, (w1 >> 5) & 7, (w1 >> 2) & 7
    e5 = lambda v: (v << 3) | (v >> 2)
    e4 = lambda v: (v << 4) | v
    if diff:
        r1, g1, b1 = w1 >> 27, (w1 >> 19) & 31, (w1 >> 11) & 31
        d = [(w1 >> s) & 7 for s in (24, 16, 8)]
        d = [x - 8 if x > 3 else x for x in d]
        s5 = lambda v: 0 if v < 0 else (31 if v > 31 else v)
        c1 = (e5(r1), e5(g1), e5(b1))
        c2 = (e5(s5(r1 + d[0])), e5(s5(g1 + d[1])), e5(s5(b1 + d[2])))
    else:
        c1 = (e4(w1 >> 28), e4((w1 >> 20) & 15), e4((w1 >> 12) & 15))
        c2 = (e4((w1 >> 24) & 15), e4((w1 >> 16) & 15), e4((w1 >> 8) & 15))
    out = [None] * 16
    for x in range(4):
        for y in range(4):
            bit = x * 4 + y
            idx = (((w2 >> (16 + bit)) & 1) << 1) | ((w2 >> bit) & 1)
            sub = (y >= 2) if flip else (x >= 2)
            c, t = (c2, t2) if sub else (c1, t1)
            m = _CP[t][(2, 3, 1, 0)[idx]]
            out[y * 4 + x] = (_clamp255(c[0] + m), _clamp255(c[1] + m), _clamp255(c[2] + m))
    return out


def _decode_py(data, w, h, stride):
    out = bytearray(w * h * stride)
    bw = w // 4
    for by in range(h // 4):
        for bx in range(bw):
            o = 8 * (by * bw + bx)
            px = _decode_block_py(data[o:o + 8])
            for y in range(4):
                for x in range(4):
                    p = px[y * 4 + x]
                    d = ((by * 4 + y) * w + bx * 4 + x) * stride
                    if stride == 1:
                        out[d] = p[0]
                    else:
                        out[d:d + 3] = bytes(p)
                        if stride == 4:
                            out[d + 3] = 255
    return bytes(out)


def _encode_py(rgba, w, h):
    """Simple encoder without the C helper: individual mode, average colours, best table per half (quality well below 'medium')."""
    out = bytearray()
    bw = w // 4
    for by in range(h // 4):
        for bx in range(bw):
            px = [[rgba[((by * 4 + y) * w + bx * 4 + x) * 4 + k] for k in range(3)] for y in range(4) for x in range(4)]
            best = None
            for flip in (0, 1):
                halves = []
                for hf in range(2):
                    idxs = [(y * 4 + x) for y in range(4) for x in range(4) if ((y >> 1) if flip else (x >> 1)) == hf]
                    avg = [sum(px[i][k] for i in idxs) / 8.0 for k in range(3)]
                    c4 = [min(15, int(a * 15 / 255.0 + 0.5)) for a in avg]
                    base = [(v << 4) | v for v in c4]
                    bt = None
                    for t in range(8):
                        err = 0
                        bits = {}
                        for i in idxs:
                            be = None
                            for q in range(4):
                                e = sum((px[i][k] - _clamp255(base[k] + _CP[t][q])) ** 2 for k in range(3))
                                if be is None or e < be[0]:
                                    be = (e, q)
                            err += be[0]
                            bits[i] = be[1]
                        if bt is None or err < bt[0]:
                            bt = (err, t, bits)
                    halves.append((bt, c4))
                err = halves[0][0][0] + halves[1][0][0]
                if best is None or err < best[0]:
                    best = (err, flip, halves)
            err, flip, halves = best
            scr = (3, 2, 0, 1)
            msb = lsb = 0
            for hf in range(2):
                for i, q in halves[hf][0][2].items():
                    y, x = divmod(i, 4)
                    bit = x * 4 + y
                    msb |= (scr[q] >> 1) << bit
                    lsb |= (scr[q] & 1) << bit
            c0, c1 = halves[0][1], halves[1][1]
            w1 = (c0[0] << 28) | (c1[0] << 24) | (c0[1] << 20) | (c1[1] << 16) | (c0[2] << 12) | (c1[2] << 8) | \
                 (halves[0][0][1] << 5) | (halves[1][0][1] << 2) | flip
            out += struct.pack('>II', w1, (msb << 16) | lsb)
    return bytes(out)


# ----------------------------------------------------------------------------------------------------- public codec

def decode_etc1(stream, w, h, channels=3, threads=None):
    """ETC1 stream -> bytes with `channels` per pixel: 3 = RGB, 4 = RGBA (alpha 255), 1 = the red channel only."""
    if w % 4 or h % 4 or w <= 0 or h <= 0:
        raise EtcError('size must be a positive multiple of 4')
    if len(stream) < etc1_size(w, h):
        raise EtcError('stream too short')
    lib = _lib()
    if lib is None:
        return _decode_py(stream, w, h, channels)
    _set_threads(threads)
    out = ctypes.create_string_buffer(w * h * channels)
    if lib.etc1_decode(bytes(stream[:etc1_size(w, h)]), w, h, out, channels) != 0:
        raise EtcError('decode failed')
    return out.raw


QUALITIES = {'fast': 0, 'medium': 1, 'exact': 2}


def encode_etc1(rgba, w, h, quality='fast', percep=True, threads=None):
    """RGBA bytes (4 per pixel, row-major) -> ETC1 stream.  quality 'fast' = average colours only (the build default), 'medium' = the
    ETCPACK medium-perceptual search as read from the engine, 'exact' = the closest model of the ARM tool (see the module docstring);
    percep=False: unweighted error."""
    if quality not in QUALITIES:
        raise EtcError('unknown quality %r (fast | medium | exact)' % (quality,))
    if w % 4 or h % 4 or w <= 0 or h <= 0:
        raise EtcError('size must be a positive multiple of 4')
    if len(rgba) < w * h * 4:
        raise EtcError('pixel buffer too short')
    lib = _lib()
    if lib is None:
        return _encode_py(rgba, w, h)
    _set_threads(threads)
    out = ctypes.create_string_buffer(etc1_size(w, h))
    q = QUALITIES[quality]
    if lib.etc1_encode(bytes(rgba[:w * h * 4]), w, h, q, 1 if percep else 0, 0, out) != 0:
        raise EtcError('encode failed')
    return out.raw


def decode_ec1a(stream, w, h, threads=None):
    """EC1A payload (colour stream + alpha stream) -> RGBA bytes (alpha = the red channel of the second stream)."""
    n = etc1_size(w, h)
    if len(stream) < 2 * n:
        raise EtcError('EC1A stream too short')
    rgb = decode_etc1(stream[:n], w, h, 4, threads)
    alpha = decode_etc1(stream[n:2 * n], w, h, 1, threads)
    out = bytearray(rgb)
    out[3::4] = alpha
    return bytes(out)


def encode_ec1a(rgba, w, h, quality='fast', threads=None):
    """RGBA bytes -> EC1A payload: ETC1 of the colour, then ETC1 of the alpha as a grey image."""
    col = encode_etc1(rgba, w, h, quality, True, threads)
    grey = bytearray(w * h * 4)
    a = rgba[3:w * h * 4:4]
    grey[0::4] = a
    grey[1::4] = a
    grey[2::4] = a
    grey[3::4] = b'\xff' * (w * h)
    return col + encode_etc1(bytes(grey), w, h, quality, True, threads)


# ----------------------------------------------------------------------------------------------------- ALTX container

def build_atx(w, h, payload, fourcc=b'EC1A'):
    """The `.atx` file (ALTX with one child + ALIG mode 1) around an ETC1 / EC1A payload."""
    n = etc1_size(w, h)
    if fourcc == b'EC1A':
        if len(payload) != 2 * n:
            raise EtcError('EC1A payload must be two ETC1 streams')
        flags = 1
    elif fourcc == b'ETC1':
        if len(payload) != n:
            raise EtcError('ETC1 payload size')
        flags = 0
    else:
        raise EtcError('unsupported fourcc')
    out = bytearray(b'ALTX')
    out += struct.pack('<BBHI', 0, 0, 1, 0x18)
    out += struct.pack('<HH', 0x10, 0)
    out += struct.pack('<IHBB', 0, 0, 0x04, 0)
    out += b'ALIG' + bytes((1, flags, 0, 0)) + fourcc + struct.pack('<I', 0)
    out += struct.pack('<IIHHI', w, h, 1, 0x20, 0x20)
    out += payload
    return bytes(out)


def parse_atx(d):
    """(width, height, fourcc, [streams]) of an atlas `.atx` of the shape `build_atx` writes (also reads other child counts)."""
    d = bytes(d)
    if d[:4] != b'ALTX':
        raise EtcError('not an ALTX file')
    imgoff = struct.unpack_from('<I', d, 8)[0]
    if d[imgoff:imgoff + 4] != b'ALIG' or d[imgoff + 4] != 1:
        raise EtcError('unsupported ALIG layout')
    fourcc = d[imgoff + 8:imgoff + 12]
    w, h = struct.unpack_from('<II', d, imgoff + 0x10)
    mips, _, dataoff = struct.unpack_from('<HHI', d, imgoff + 0x18)
    start = imgoff + dataoff
    n = etc1_size(w, h)
    k = 2 if fourcc == b'EC1A' else 1
    if fourcc not in (b'EC1A', b'ETC1') or len(d) < start + k * n:
        raise EtcError('unsupported or truncated image')
    return w, h, fourcc, [d[start + i * n: start + (i + 1) * n] for i in range(k)]
