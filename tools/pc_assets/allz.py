"""ALLZ codec (the LZ container used by the ARM build's Data files).

Stream layout (all little-endian), 12-byte header + bit/byte stream:

    +0  'ALLZ'
    +4  version        0 or 1
    +5  b_len          base bit count of the match-length varint
    +6  b_dist         base bit count of the back-distance varint
    +7  b_lit          base bit count of the literal-run-length varint
    +8  u32 raw size

The body is an LSB-first bit stream with raw literal bytes interleaved at the
current byte position (the bit reader refills one byte at a time, exactly when
it runs dry, and literal bytes are read from the same byte pointer).  Version
1 starts the stream at +12 with an empty bit buffer; version 0 starts at +13
with the upper 7 bits of byte +12 preloaded.

    varint(base): k ones, a zero, then (base+k) value bits; value is
                  v + (((1 << k) - 1) << base)
    stream: lit_run  { match [consecutive-bit(1) match]* [consecutive-bit(0) lit_run] }
    lit_run = varint(b_lit)+1 bytes ; match = (varint(b_dist)+1 back, varint(b_len)+3 long)
    (no consecutive bit after the last match; self-overlapping matches allowed)

The decoder follows src/assets/allz.h (ALLzDecoder::Decode of the ARM binary).

Encoder rules (found by parsing the ARM build's streams, not guessed):

  * every file is version 1;
  * parse: greedy.  At each position take the longest match of >= 3 bytes
    among the earlier positions at most `window` bytes back (self-overlap
    allowed); among equally long ones the NEAREST.  No match: literal.
    Literal runs end at the next match; a match that reaches the end of the
    data ends the stream (no consecutive-match bit);
  * window: 1 KiB, 2 KiB, ... 512 KiB (powers of two); start at 1 KiB and
    double while the whole output gets strictly smaller (largest window 512
    KiB; the 16 ARM se/kanko*.dat sound banks stop at 256 KiB, use
    max_window_log2=18 for them);
  * header bases b_len / b_dist / b_lit: each one separately, start at 0 and
    increment while the byte-rounded bit cost (ceil(bits / 8)) of that field's
    varints over the whole token list strictly drops;
  * bit layout: LSB first; raw literal bytes sit behind the (partially filled)
    byte that the bit reader has loaded; the last byte is zero padded.

With these rules the encoder is byte-identical to the ARM files for 850 of
the 854 ALLZ files of cddata (16 of them with max_window_log2=18), all 189
whole-file ALLZ archives in the Data root and 50828 of 50854 (99.95 %) ALLZ
entries inside the ARM .aar archives.  The rest differ in one place: the
build tool ended the stream with a longer final literal run than the greedy
parse (it refuses the last few 3-byte matches), or (two files) stopped the
window search one step early.  All of these decode to the same bytes; the
cause is not understood and `compress` does not imitate it.
"""

import os
import struct
import sys
import tempfile

MAGIC = b'ALLZ'

__all__ = ['is_allz', 'header', 'decompress', 'compress', 'AllzError']


class AllzError(ValueError):
    pass


def is_allz(data, offset=0):
    """True when `data` carries a plausible ALLZ header (magic + version < 2)."""
    return (len(data) >= offset + 12 and data[offset:offset + 4] == MAGIC and
            data[offset + 4] < 2)


def header(data, offset=0):
    """(version, b_len, b_dist, b_lit, raw_size) of an ALLZ stream."""
    if len(data) < offset + 12 or data[offset:offset + 4] != MAGIC:
        raise AllzError('not an ALLZ stream')
    ver, bl, bd, bli = data[offset + 4:offset + 8]
    return ver, bl, bd, bli, struct.unpack_from('<I', data, offset + 8)[0]


def decompress(data, offset=0):
    """Decode an ALLZ stream (starting at `offset` of `data`) to bytes."""
    ver, b_len, b_dist, b_lit, usize = header(data, offset)
    if ver >= 2:
        raise AllzError('unsupported ALLZ version %d' % ver)
    if ver == 0:
        pos = offset + 0xD
        buf = data[offset + 0xC] >> 1
        cnt = 7
    else:
        pos = offset + 0xC
        buf = 0
        cnt = 0
    out = bytearray()
    n = 0
    try:
        # initial literal run
        width = b_lit
        while True:                       # unary prefix of varint(b_lit)
            if cnt == 0:
                buf = data[pos]
                pos += 1
                cnt = 8
            t = (~buf & (buf + 1)).bit_length() - 1      # trailing ones
            if t < cnt:
                width += t
                buf >>= t + 1
                cnt -= t + 1
                break
            width += cnt
            buf = 0
            cnt = 0
        while cnt < width:
            buf |= data[pos] << cnt
            pos += 1
            cnt += 8
        v = buf & ((1 << width) - 1)
        buf >>= width
        cnt -= width
        if width > b_lit:
            v += ((1 << (width - b_lit)) - 1) << b_lit
        ll = v + 1
        take = min(ll, usize)
        if pos + take > len(data):
            raise AllzError('truncated ALLZ literal run')
        out += data[pos:pos + take]
        n = take
        pos += ll
        while n < usize:
            # distance varint
            width = b_dist
            while True:
                if cnt == 0:
                    buf = data[pos]
                    pos += 1
                    cnt = 8
                t = (~buf & (buf + 1)).bit_length() - 1
                if t < cnt:
                    width += t
                    buf >>= t + 1
                    cnt -= t + 1
                    break
                width += cnt
                buf = 0
                cnt = 0
            while cnt < width:
                buf |= data[pos] << cnt
                pos += 1
                cnt += 8
            v = buf & ((1 << width) - 1)
            buf >>= width
            cnt -= width
            if width > b_dist:
                v += ((1 << (width - b_dist)) - 1) << b_dist
            dist = v + 1
            # length varint
            width = b_len
            while True:
                if cnt == 0:
                    buf = data[pos]
                    pos += 1
                    cnt = 8
                t = (~buf & (buf + 1)).bit_length() - 1
                if t < cnt:
                    width += t
                    buf >>= t + 1
                    cnt -= t + 1
                    break
                width += cnt
                buf = 0
                cnt = 0
            while cnt < width:
                buf |= data[pos] << cnt
                pos += 1
                cnt += 8
            v = buf & ((1 << width) - 1)
            buf >>= width
            cnt -= width
            if width > b_len:
                v += ((1 << (width - b_len)) - 1) << b_len
            length = v + 3
            if dist > n:
                raise AllzError('bad ALLZ back-reference')
            if n + length > usize:
                length = usize - n
            start = n - dist
            if dist >= length:
                out += out[start:start + length]
            else:                           # self-overlapping run
                pat = out[start:n]
                out += (pat * (length // dist + 1))[:length]
            n += length
            if n >= usize:
                break
            # consecutive-match bit
            if cnt == 0:
                buf = data[pos]
                pos += 1
                cnt = 8
            bit = buf & 1
            buf >>= 1
            cnt -= 1
            if not bit:
                width = b_lit
                while True:
                    if cnt == 0:
                        buf = data[pos]
                        pos += 1
                        cnt = 8
                    t = (~buf & (buf + 1)).bit_length() - 1
                    if t < cnt:
                        width += t
                        buf >>= t + 1
                        cnt -= t + 1
                        break
                    width += cnt
                    buf = 0
                    cnt = 0
                while cnt < width:
                    buf |= data[pos] << cnt
                    pos += 1
                    cnt += 8
                v = buf & ((1 << width) - 1)
                buf >>= width
                cnt -= width
                if width > b_lit:
                    v += ((1 << (width - b_lit)) - 1) << b_lit
                ll = v + 1
                take = min(ll, usize - n)
                if pos + take > len(data):
                    raise AllzError('truncated ALLZ literal run')
                out += data[pos:pos + take]
                n += take
                pos += ll
    except IndexError:
        raise AllzError('truncated ALLZ stream') from None
    return bytes(out[:usize])


# ---------------------------------------------------------------------------
# encoder
# ---------------------------------------------------------------------------

def _vbits(v, base):
    """Bits taken by varint(base) for the value v."""
    return 2 * (((v >> base) + 1).bit_length() - 1) + 1 + base


def _lcp(raw, c, p, maxl):
    """Length of the common prefix of raw[c:] and raw[p:], at most maxl."""
    n = 0
    step = 8
    while n + step <= maxl and raw[c + n:c + n + step] == raw[p + n:p + n + step]:
        n += step
        step <<= 1
    while step > 1:
        step >>= 1
        if n + step <= maxl and raw[c + n:c + n + step] == raw[p + n:p + n + step]:
            n += step
    return n


def _parse_py(raw, window):
    """Greedy parse: at every position the longest match (>= 3 bytes) among the
    positions at most `window` back, the NEAREST one among equally long ones;
    no match -> literal.  Returns [(is_lit, a, b)]: a literal run is
    (1, start, length), a match (0, distance, length)."""
    n = len(raw)
    toks = []
    # Positions by their first 4 bytes hold every candidate of >= 4 bytes; the
    # most recent position per 3-byte key serves the exactly-3-byte case (when
    # no 4-byte candidate exists the nearest 3-byte occurrence is the answer).
    table4 = {}
    last3 = {}
    ins = 0
    p = 0
    lit_start = -1
    end3 = n - 2
    end4 = n - 3
    while p < n:
        while ins < p:
            if ins < end3:
                last3[raw[ins:ins + 3]] = ins
                if ins < end4:
                    k = raw[ins:ins + 4]
                    lst = table4.get(k)
                    if lst is None:
                        table4[k] = [ins]
                    else:
                        lst.append(ins)
            ins += 1
        best_len = 0
        best_dist = 0
        if p < end3:
            if p < end4:
                lst = table4.get(raw[p:p + 4])
                if lst:
                    maxl = n - p
                    lo = p - window
                    for i in range(len(lst) - 1, -1, -1):
                        c = lst[i]
                        if c < lo:
                            break
                        if best_len and p + best_len < n and raw[c + best_len] != raw[p + best_len]:
                            continue
                        l = _lcp(raw, c, p, maxl)
                        if l > best_len:
                            best_len = l
                            best_dist = p - c
                            if l == maxl:
                                break
            if best_len < 4:
                c = last3.get(raw[p:p + 3])
                if c is not None and p - c <= window:
                    best_len = 3
                    best_dist = p - c
        if best_len >= 3:
            if lit_start >= 0:
                toks.append((1, lit_start, p - lit_start))
                lit_start = -1
            toks.append((0, best_dist, best_len))
            p += best_len
        else:
            if lit_start < 0:
                lit_start = p
            p += 1
    if lit_start >= 0:
        toks.append((1, lit_start, n - lit_start))
    return toks


def _choose_params(toks):
    """(b_len, b_dist, b_lit): every base is raised from 0 while the byte-rounded
    bit cost of its own varints strictly drops."""
    dists = [t[1] - 1 for t in toks if not t[0]]
    lens = [t[2] - 3 for t in toks if not t[0]]
    lits = [t[2] - 1 for t in toks if t[0]]

    def climb(vals):
        b = 0
        cost = (sum(_vbits(v, 0) for v in vals) + 7) >> 3
        while b < 24:
            c2 = (sum(_vbits(v, b + 1) for v in vals) + 7) >> 3
            if c2 < cost:
                cost = c2
                b += 1
            else:
                break
        return b
    return climb(lens), climb(dists), climb(lits)


class _BitWriter:
    """LSB-first bit writer whose partially filled byte stays open while raw
    literal bytes are appended behind it (mirrors the decoder's lazy refill)."""

    def __init__(self, out, cur=-1, used=8):
        self.out = out
        self.cur = cur
        self.used = used

    def bits(self, v, n):
        out = self.out
        while n > 0:
            if self.used == 8:
                out.append(0)
                self.cur = len(out) - 1
                self.used = 0
            take = 8 - self.used
            if take > n:
                take = n
            out[self.cur] |= (v & ((1 << take) - 1)) << self.used
            self.used += take
            v >>= take
            n -= take

    def varint(self, v, base):
        k = ((v >> base) + 1).bit_length() - 1
        if k:
            self.bits((1 << k) - 1, k)
        self.bits(0, 1)
        w = base + k
        if w:
            self.bits(v - (((1 << k) - 1) << base), w)


def _header(version, b_len, b_dist, b_lit, size):
    return b'ALLZ' + bytes((version, b_len, b_dist, b_lit)) + struct.pack('<I', size)


def _writer(version, b_len, b_dist, b_lit, size):
    out = bytearray(_header(version, b_len, b_dist, b_lit, size))
    if version == 0:
        out.append(0)            # bit 0 of this byte is never read
        return out, _BitWriter(out, len(out) - 1, 1)
    return out, _BitWriter(out)


def _emit(raw, toks, version, b_len, b_dist, b_lit):
    out, w = _writer(version, b_len, b_dist, b_lit, len(raw))
    nt = len(toks)
    for i, (is_lit, a, b) in enumerate(toks):
        if is_lit:
            w.varint(b - 1, b_lit)
            out += raw[a:a + b]
        else:
            w.varint(a - 1, b_dist)
            w.varint(b - 3, b_len)
            if i + 1 < nt:
                w.bits(0 if toks[i + 1][0] else 1, 1)
    return bytes(out)


# The build tool tries windows of 1 KiB .. 512 KiB (doubling) and keeps the
# last one that still made the output strictly smaller.
MIN_WINDOW_LOG2 = 10
MAX_WINDOW_LOG2 = 19


def _encode_py(raw, window, params):
    toks = _parse_py(raw, window)
    if params is None:
        b_len, b_dist, b_lit = _choose_params(toks)
        version = 1
    else:
        version, b_len, b_dist, b_lit = params
    return _emit(raw, toks, version, b_len, b_dist, b_lit)


def _store(data, params=None):
    """One literal run holding the whole file (no matches).

    The run length is a varint with base 0: k ones, a zero, k value bits (k =
    bit_length(n) - 1).  The decoder's bit buffer is 32 bits wide, so k must
    stay <= 24: files of 32 MiB or more are refused."""
    n = len(data)
    if n >= 1 << 25:
        raise ValueError('store mode supports files below 32 MiB')
    version = 1 if params is None else params[0]
    out, w = _writer(version, 0, 0, 0, n)
    if n:
        w.varint(n - 1, 0)
        out += data
    else:
        out.append(0)
    return bytes(out)


def compress(data, params=None, mode='original', window=None, accel=True,
             max_window_log2=MAX_WINDOW_LOG2):
    """Encode `data` as an ALLZ stream.

    mode 'original'  reproduce the build tool's output: greedy longest/nearest
                     parse inside a window found by doubling 1 KiB..512 KiB
                     while the output shrinks, per-field base-bit hill climb
    mode 'store'     valid stream without matches (one literal run), ~N+14 bytes
    params           (version, b_len, b_dist, b_lit) forces the header fields
    window           forces the match window (bytes) instead of the search
    max_window_log2  largest window of the search, 2**n bytes (19 = 512 KiB;
                     the ARM se/kanko*.dat banks were built with 18)
    accel            use the compiled C helper when it can be built (identical
                     output, ~100x faster); False forces pure Python
    """
    data = bytes(data)
    if mode == 'store':
        return _store(data, params)
    if mode != 'original':
        raise ValueError('unknown mode %r' % (mode,))
    if not data:
        return _store(data, params)
    if accel:
        lib = _accelerator()
        if lib is not None:
            r = _compress_c(lib, data, params, window, max_window_log2)
            if r is not None:
                return r
    if window is not None:
        return _encode_py(data, window, params)
    k = MIN_WINDOW_LOG2
    best = _encode_py(data, 1 << k, params)
    while k < max_window_log2 and (1 << k) < len(data):
        cand = _encode_py(data, 1 << (k + 1), params)
        if len(cand) < len(best):
            best = cand
            k += 1
        else:
            break
    return best


# ---------------------------------------------------------------------------
# optional C accelerator
# ---------------------------------------------------------------------------
# The same greedy parse / parameter climb / window search as the pure-Python
# code above, written in C (own code, no data).  Built on first use with the
# system C compiler into a cache directory (env ALLZ_CACHE_DIR, else
# ~/.cache/pc_assets, else .allz_cache next to this file); loaded with ctypes.
# Set ALLZ_NO_ACCEL=1 to skip it.

_C_SOURCE = r"""
/* ALLZ encoder accelerator: same algorithm as the pure-Python path of allz.py. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t pos, a, b; uint32_t lit; } tok_t;

typedef struct { uint8_t* d; size_t len, cap; long cur; int used; int ok; } wr_t;

static void wr_push(wr_t* w, uint8_t v) {
    if (w->len == w->cap) {
        size_t nc = w->cap ? w->cap * 2 : 4096;
        uint8_t* nd = (uint8_t*)realloc(w->d, nc);
        if (!nd) { w->ok = 0; return; }
        w->d = nd; w->cap = nc;
    }
    w->d[w->len++] = v;
}

static void wr_bits(wr_t* w, uint64_t v, int n) {
    while (n > 0) {
        if (w->used == 8) { wr_push(w, 0); w->cur = (long)w->len - 1; w->used = 0; }
        int take = 8 - w->used; if (take > n) take = n;
        if (w->ok) w->d[w->cur] |= (uint8_t)((v & ((1u << take) - 1)) << w->used);
        w->used += take; v >>= take; n -= take;
    }
}

static int bitlen64(uint64_t x) { int k = 0; while (x) { k++; x >>= 1; } return k; }

static void wr_varint(wr_t* w, uint32_t v, int base) {
    int k = bitlen64(((uint64_t)v >> base) + 1) - 1;
    uint64_t ones = (k >= 64) ? ~0ull : ((1ull << k) - 1);
    wr_bits(w, ones, k);
    wr_bits(w, 0, 1);
    int width = base + k;
    if (width) wr_bits(w, (uint64_t)v - (ones << base), width);
}

static uint64_t vbits(uint32_t v, int base) {
    return 2 * (uint64_t)(bitlen64(((uint64_t)v >> base) + 1) - 1) + 1 + base;
}

#define HBITS_MAX 20

static int64_t parse(const uint8_t* raw, uint32_t n, uint32_t window, tok_t** out_toks) {
    /* Two hash chains: positions by their first 4 bytes (all candidates of >= 4
       bytes are found there) and by their first 3 bytes (only used when no 4-byte
       candidate exists: any 3-byte candidate is then exactly 3 long and the
       nearest one is the answer).  Same result as one exhaustive 3-byte chain walk. */
    int HBITS = 10;
    while (HBITS < HBITS_MAX && ((uint32_t)1 << HBITS) < n) HBITS++;
    int32_t* head4 = (int32_t*)malloc(sizeof(int32_t) << HBITS);
    int32_t* head3 = (int32_t*)malloc(sizeof(int32_t) << HBITS);
    int32_t* prev4 = (int32_t*)malloc(sizeof(int32_t) * (size_t)(n ? n : 1));
    int32_t* prev3 = (int32_t*)malloc(sizeof(int32_t) * (size_t)(n ? n : 1));
    size_t cap = 1024, nt = 0;
    tok_t* toks = (tok_t*)malloc(sizeof(tok_t) * cap);
    if (!head4 || !head3 || !prev4 || !prev3 || !toks) { free(head4); free(head3); free(prev4); free(prev3); free(toks); return -1; }
    memset(head4, 0xff, sizeof(int32_t) << HBITS);
    memset(head3, 0xff, sizeof(int32_t) << HBITS);
    uint32_t ins = 0, p = 0;
    int64_t lit_start = -1;
    while (p < n) {
        while (ins < p) {
            if (ins + 2 < n) {
                uint32_t k3 = raw[ins] | (raw[ins + 1] << 8) | ((uint32_t)raw[ins + 2] << 16);
                uint32_t h3 = (k3 * 2654435761u) >> (32 - HBITS);
                prev3[ins] = head3[h3]; head3[h3] = (int32_t)ins;
                if (ins + 3 < n) {
                    uint32_t k4 = k3 | ((uint32_t)raw[ins + 3] << 24);
                    uint32_t h4 = (k4 * 2654435761u) >> (32 - HBITS);
                    prev4[ins] = head4[h4]; head4[h4] = (int32_t)ins;
                }
            }
            ins++;
        }
        uint32_t best_len = 0, best_dist = 0;
        if (p + 2 < n) {
            uint32_t maxl = n - p;
            uint32_t k3 = raw[p] | (raw[p + 1] << 8) | ((uint32_t)raw[p + 2] << 16);
            if (p + 3 < n) {
                uint32_t k4 = k3 | ((uint32_t)raw[p + 3] << 24);
                int32_t c = head4[(k4 * 2654435761u) >> (32 - HBITS)];
                while (c >= 0) {
                    uint32_t dist = p - (uint32_t)c;
                    if (dist > window) break;
                    if (best_len == 0 || best_len >= maxl || raw[c + best_len] == raw[p + best_len]) {
                        uint32_t l = 0;
                        while (l < maxl && raw[c + l] == raw[p + l]) l++;
                        if (l >= 4 && l > best_len) {
                            best_len = l; best_dist = dist;
                            if (l == maxl) break;
                        }
                    }
                    c = prev4[c];
                }
            }
            if (best_len < 4) {
                int32_t c = head3[(k3 * 2654435761u) >> (32 - HBITS)];
                while (c >= 0) {
                    uint32_t dist = p - (uint32_t)c;
                    if (dist > window) break;
                    if (raw[c] == raw[p] && raw[c + 1] == raw[p + 1] && raw[c + 2] == raw[p + 2]) {
                        best_len = 3; best_dist = dist;
                        break;
                    }
                    c = prev3[c];
                }
            }
        }
        if (best_len >= 3) {
            if (lit_start >= 0) {
                if (nt == cap) { cap *= 2; toks = (tok_t*)realloc(toks, sizeof(tok_t) * cap); if (!toks) { free(head4); free(head3); free(prev4); free(prev3); return -1; } }
                toks[nt].pos = (uint32_t)lit_start; toks[nt].a = p - (uint32_t)lit_start; toks[nt].b = 0; toks[nt].lit = 1; nt++;
                lit_start = -1;
            }
            if (nt == cap) { cap *= 2; toks = (tok_t*)realloc(toks, sizeof(tok_t) * cap); if (!toks) { free(head4); free(head3); free(prev4); free(prev3); return -1; } }
            toks[nt].pos = p; toks[nt].a = best_dist; toks[nt].b = best_len; toks[nt].lit = 0; nt++;
            p += best_len;
        } else {
            if (lit_start < 0) lit_start = p;
            p++;
        }
    }
    if (lit_start >= 0) {
        if (nt == cap) { cap *= 2; toks = (tok_t*)realloc(toks, sizeof(tok_t) * cap); if (!toks) { free(head4); free(head3); free(prev4); free(prev3); return -1; } }
        toks[nt].pos = (uint32_t)lit_start; toks[nt].a = n - (uint32_t)lit_start; toks[nt].b = 0; toks[nt].lit = 1; nt++;
    }
    free(head4); free(head3); free(prev4); free(prev3);
    *out_toks = toks;
    return (int64_t)nt;
}

static int climb(const tok_t* t, size_t nt, int which) {
    /* which: 0 = len (b-3), 1 = dist (a-1), 2 = literal run length (b... a-1) */
    int b = 0;
    uint64_t cost = 0;
    int bb;
    for (bb = 0; bb < 24; bb++) {
        uint64_t s0 = 0, s1 = 0; size_t i;
        for (i = 0; i < nt; i++) {
            uint32_t v;
            if (which == 2) { if (!t[i].lit) continue; v = t[i].a - 1; }
            else { if (t[i].lit) continue; v = which == 0 ? t[i].b - 3 : t[i].a - 1; }
            s0 += vbits(v, bb); s1 += vbits(v, bb + 1);
        }
        if (bb == 0) cost = (s0 + 7) >> 3;
        if (((s1 + 7) >> 3) < cost) { cost = (s1 + 7) >> 3; b = bb + 1; }
        else break;
    }
    return b;
}

/* encode with the given tokens; returns malloc'd buffer */
static uint8_t* emit(const uint8_t* raw, uint32_t n, const tok_t* t, size_t nt, int version,
                     int bl, int bd, int bli, size_t* outlen) {
    wr_t w; memset(&w, 0, sizeof w); w.ok = 1; w.cur = -1; w.used = 8;
    uint8_t hdr[12] = { 'A', 'L', 'L', 'Z', (uint8_t)version, (uint8_t)bl, (uint8_t)bd, (uint8_t)bli };
    memcpy(hdr + 8, &n, 4);
    size_t i;
    for (i = 0; i < 12; i++) wr_push(&w, hdr[i]);
    if (version == 0) { wr_push(&w, 0); w.cur = (long)w.len - 1; w.used = 1; }
    for (i = 0; i < nt; i++) {
        if (t[i].lit) {
            wr_varint(&w, t[i].a - 1, bli);
            size_t j; for (j = 0; j < t[i].a; j++) wr_push(&w, raw[t[i].pos + j]);
        } else {
            wr_varint(&w, t[i].a - 1, bd);
            wr_varint(&w, t[i].b - 3, bl);
            if (i + 1 < nt) wr_bits(&w, t[i + 1].lit ? 0 : 1, 1);
        }
    }
    if (!w.ok) { free(w.d); return NULL; }
    *outlen = w.len;
    return w.d;
}

void allz_free(void* p) { free(p); }

/* window_bytes > 0: that window only; 0: the search 2^10 .. 2^19.
   forced: 1 = use version/bl/bd/bli as given; 0 = choose (version 1).
   returns the stream length (malloc'd buffer in *out) or -1. */
int64_t allz_compress(const uint8_t* raw, uint32_t n, uint32_t window_bytes, int forced, int version,
                      int bl, int bd, int bli, int max_k, uint8_t** out) {
    uint8_t* best = NULL; size_t bestlen = 0;
    int k = 10;
    for (;;) {
        tok_t* toks = NULL;
        uint64_t window = window_bytes ? window_bytes : ((uint64_t)1 << k);
        int64_t nt = parse(raw, n, (uint32_t)window, &toks);
        if (nt < 0) { free(best); return -1; }
        int pl = bl, pd = bd, pli = bli, pv = version;
        if (!forced) {
            pv = 1;
            pl = climb(toks, (size_t)nt, 0);
            pd = climb(toks, (size_t)nt, 1);
            pli = climb(toks, (size_t)nt, 2);
        }
        size_t len = 0;
        uint8_t* e = emit(raw, n, toks, (size_t)nt, pv, pl, pd, pli, &len);
        free(toks);
        if (!e) { free(best); return -1; }
        if (!best) { best = e; bestlen = len; }
        else if (len < bestlen) { free(best); best = e; bestlen = len; }
        else { free(e); break; }
        if (window_bytes) break;
        if (k >= max_k || ((uint64_t)1 << k) >= n) break;
        k++;
    }
    *out = best;
    return (int64_t)bestlen;
}
"""

_ACCEL = None


def _cache_dirs():
    d = os.environ.get('ALLZ_CACHE_DIR')
    if d:
        yield d
    yield os.path.join(os.path.expanduser('~'), '.cache', 'pc_assets')
    yield os.path.join(os.path.dirname(os.path.abspath(__file__)), '.allz_cache')
    yield os.path.join(tempfile.gettempdir(), 'allz_cache_%d' % os.getuid() if hasattr(os, 'getuid') else 'allz_cache')


def _build_accelerator():
    import ctypes
    import hashlib
    import shutil
    import subprocess
    if os.environ.get('ALLZ_NO_ACCEL'):
        return None
    tag = hashlib.sha1(_C_SOURCE.encode()).hexdigest()[:12]
    ext = '.dll' if sys.platform.startswith('win') else '.so'
    name = 'allz_acc_%s_%s%s' % (tag, sys.platform, ext)
    compilers = [os.environ.get('CC')] + ['cc', 'gcc', 'clang']
    for d in _cache_dirs():
        so = os.path.join(d, name)
        try:
            if not os.path.exists(so):
                os.makedirs(d, exist_ok=True)
                cc = next((shutil.which(c) for c in compilers if c and shutil.which(c)), None)
                if cc is None:
                    return None
                srcp = os.path.join(d, 'allz_acc_%s.c' % tag)
                with open(srcp, 'w') as f:
                    f.write(_C_SOURCE)
                tmp = so + '.%d.tmp' % os.getpid()
                r = subprocess.run([cc, '-O2', '-shared', '-fPIC', '-o', tmp, srcp],
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=180)
                if r.returncode != 0:
                    continue
                os.replace(tmp, so)
            lib = ctypes.CDLL(so)
            lib.allz_compress.restype = ctypes.c_int64
            lib.allz_compress.argtypes = [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_int,
                                          ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int,
                                          ctypes.POINTER(ctypes.POINTER(ctypes.c_ubyte))]
            lib.allz_free.argtypes = [ctypes.c_void_p]
            lib.allz_free.restype = None
            return lib
        except (OSError, subprocess.SubprocessError):
            continue
    return None


def _accelerator():
    global _ACCEL
    if _ACCEL is None:
        try:
            _ACCEL = _build_accelerator() or False
        except Exception:
            _ACCEL = False
    return _ACCEL or None


def accelerated():
    """True when the compiled helper is in use."""
    return _accelerator() is not None


def _compress_c(lib, data, params, window, max_k=19):
    import ctypes
    if len(data) >= 1 << 32:
        return None
    out = ctypes.POINTER(ctypes.c_ubyte)()
    if params is None:
        forced, v, bl, bd, bli = 0, 1, 0, 0, 0
    else:
        forced = 1
        v, bl, bd, bli = params
    n = lib.allz_compress(data, len(data), window or 0, forced, v, bl, bd, bli, max_k,
                           ctypes.byref(out))
    if n < 0:
        return None
    try:
        return ctypes.string_at(out, n)
    finally:
        lib.allz_free(out)
