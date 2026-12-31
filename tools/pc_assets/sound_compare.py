#!/usr/bin/env python3
"""sound_compare.py - the length, rate and channel count of every sound file of a built Data tree against the ARM Data (or the same file's PC source).

    sound_compare.py TREE ARM_DATA [--csv OUT.csv] [--frames N]

Reads `*.asn` (ALSN container: 32 byte header + payload; payload Ogg Vorbis or RIFF/WAVE) and `*.wav` (plain RIFF) of both trees, by name.
Per file and side: channels, bits, sample rate, the length the ALSN header declares (+0xc, decoded PCM bytes), the length the payload really decodes to
(Vorbis: the granule position of the last Ogg page = what libvorbis delivers; WAV: the data chunk), the loop points, and the 60 Hz frame count
ceil(samples * 60 / rate) that the reimplementation's voice model uses (src/sound/pcm_voice.h).  Prints a summary by file family and the files whose
frame count differs by more than --frames (default 1) frames; the CSV has one row per file.  Pure standard library; no asset bytes are stored.
"""
import argparse
import csv
import os
import struct
import sys
from collections import defaultdict


def ogg_info(buf, off):
    """(channels, rate, samples) of an Ogg Vorbis stream starting at buf[off:]; samples = granule position of the last page."""
    ch = rate = None
    last_gp = 0
    p = off
    n = len(buf)
    first = True
    while p + 27 <= n and buf[p:p + 4] == b'OggS':
        gp = struct.unpack_from('<q', buf, p + 6)[0]
        nseg = buf[p + 26]
        segs = buf[p + 27:p + 27 + nseg]
        body = p + 27 + nseg
        if first:
            first = False
            if buf[body:body + 7] == b'\x01vorbis':
                ch = buf[body + 11]
                rate = struct.unpack_from('<I', buf, body + 12)[0]
        if gp >= 0:
            last_gp = gp
        p = body + sum(segs)
    return ch, rate, last_gp


def riff_info(buf, off):
    """(channels, bits, rate, samples, loop_start, loop_end) of a RIFF/WAVE at buf[off:]."""
    if buf[off:off + 4] != b'RIFF' or buf[off + 8:off + 12] != b'WAVE':
        return None
    p = off + 12
    fmt = None
    data = None
    loop = (None, None)
    while p + 8 <= len(buf):
        cid = buf[p:p + 4]
        sz = struct.unpack_from('<I', buf, p + 4)[0]
        if cid == b'fmt ':
            tag, ch, rate, _, _, bits = struct.unpack_from('<HHIIHH', buf, p + 8)
            fmt = (tag, ch, rate, bits)
        elif cid == b'data':
            data = min(sz, len(buf) - p - 8)
        elif cid == b'smpl' and sz >= 36 + 24:
            nl = struct.unpack_from('<I', buf, p + 8 + 28)[0]
            if nl:
                loop = struct.unpack_from('<II', buf, p + 8 + 36 + 8)
        p += 8 + sz + (sz & 1)
    if fmt is None or data is None:
        return None
    tag, ch, rate, bits = fmt
    samples = data // (ch * (bits // 8)) if ch and bits else 0
    return ch, bits, rate, samples, loop[0], loop[1]


def analyse(path):
    buf = open(path, 'rb').read()
    r = {'size': len(buf), 'kind': '?', 'ch': None, 'bits': None, 'rate': None, 'declared': None, 'actual': None, 'loop0': None, 'loop1': None, 'flags': None}
    if buf[:4] == b'ALSN':
        ver, flags, ch, bits, rate, pcm, l0, l1, poff = struct.unpack_from('<BBBBIIIII', buf, 4)
        r.update(flags=flags, ch=ch, bits=bits, rate=rate, loop0=l0, loop1=l1)
        bps = max(1, ch * (bits // 8))
        r['declared'] = pcm // bps
        off = 0x20 if not poff else poff
        if buf[off:off + 4] == b'OggS':
            r['kind'] = 'ogg'
            c2, r2, n = ogg_info(buf, off)
            r['actual'] = n
            r['pay_ch'], r['pay_rate'] = c2, r2
        elif buf[off:off + 4] == b'RIFF':
            r['kind'] = 'wav'
            w = riff_info(buf, off)
            if w:
                r['actual'] = w[3]
                r['pay_ch'], r['pay_rate'] = w[0], w[2]
        else:
            r['kind'] = 'raw' if not (flags & 2) else 'other'
            r['actual'] = r['declared']
    elif buf[:4] == b'RIFF':
        w = riff_info(buf, 0)
        r['kind'] = 'riff'
        if w:
            r.update(ch=w[0], bits=w[1], rate=w[2], declared=w[3], actual=w[3], loop0=w[4], loop1=w[5])
    return r


def frames(samples, rate):
    if not samples or not rate:
        return None
    return (samples * 60 + rate - 1) // rate


def family(name):
    for pre in ('SeTrain', 'Se2', 'Se', 'Voice', 'Bgm', 'ED_', 'yamchu', 'new_bell', 'TITLE_CALL'):
        if name.startswith(pre):
            return pre
    return name.split('.')[0][:10]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('tree')
    ap.add_argument('arm')
    ap.add_argument('--csv')
    ap.add_argument('--frames', type=int, default=1)
    a = ap.parse_args()

    def names(root):
        return {f for f in os.listdir(root) if f.endswith('.asn') or f.endswith('.wav')}
    T, A = names(a.tree), names(a.arm)
    rows = []
    for name in sorted(T | A):
        row = {'name': name, 'family': family(name)}
        rt = analyse(os.path.join(a.tree, name)) if name in T else None
        ra = analyse(os.path.join(a.arm, name)) if name in A else None
        for pre, r in (('t_', rt), ('a_', ra)):
            if r:
                for k, v in r.items():
                    row[pre + k] = v
                row[pre + 'frames'] = frames(r['actual'], r['rate'])
                row[pre + 'dframes'] = frames(r['declared'], r['rate'])
                row[pre + 'sec'] = round(r['actual'] / r['rate'], 4) if r['actual'] and r['rate'] else None
        rows.append(row)
    cols = ['name', 'family'] + [p + k for p in ('t_', 'a_') for k in ('kind', 'flags', 'ch', 'bits', 'rate', 'declared', 'actual', 'sec', 'frames', 'dframes', 'loop0', 'loop1', 'size')]
    if a.csv:
        with open(a.csv, 'w', newline='') as f:
            w = csv.DictWriter(f, cols, extrasaction='ignore')
            w.writeheader()
            w.writerows(rows)
    both = [r for r in rows if 't_kind' in r and 'a_kind' in r]
    print('files: tree %d, ARM %d, both %d, only tree %d, only ARM %d' % (len(T), len(A), len(both), len(T - A), len(A - T)))
    fam = defaultdict(lambda: defaultdict(int))
    big = []
    for r in both:
        f = fam[r['family']]
        f['n'] += 1
        f['rate_diff'] += r['t_rate'] != r['a_rate']
        f['ch_diff'] += r['t_ch'] != r['a_ch']
        f['bits_diff'] += r['t_bits'] != r['a_bits']
        f['kind_' + r['t_kind'] + '_vs_' + r['a_kind']] += 1
        tf, af = r.get('t_frames'), r.get('a_frames')
        if tf is None or af is None:
            f['unreadable'] += 1
            continue
        d = tf - af
        if d != 0:
            f['frames_differ'] += 1
        if abs(d) > a.frames:
            f['frames_differ_gt%d' % a.frames] += 1
            big.append((abs(d), d, r))
        td, ad = r.get('t_dframes'), r.get('a_dframes')
        if td is not None and ad is not None and abs(td - ad) > a.frames:
            f['declared_differ_gt%d' % a.frames] += 1
        f['t_decl_vs_actual_gt1'] += (r['t_declared'] is not None and r['t_actual'] is not None and abs(frames(r['t_declared'], r['t_rate']) - frames(r['t_actual'], r['t_rate'])) > 1)
        f['a_decl_vs_actual_gt1'] += (r['a_declared'] is not None and r['a_actual'] is not None and abs(frames(r['a_declared'], r['a_rate']) - frames(r['a_actual'], r['a_rate'])) > 1)
    print('\nper family (both sides): n, rate / channel / bits differ, frame counts differ (>0, >%d), declared-length differs >%d, header-vs-payload length gap >1 frame (tree / ARM)' % (a.frames, a.frames))
    for k in sorted(fam):
        f = fam[k]
        print('  %-10s n=%-5d rate!=%-4d ch!=%-4d bits!=%-4d frames!=%-5d >%d: %-5d decl>%d: %-5d  hdr-gap: %d / %d   kinds: %s' % (
            k, f['n'], f['rate_diff'], f['ch_diff'], f['bits_diff'], f['frames_differ'], a.frames, f['frames_differ_gt%d' % a.frames], a.frames,
            f['declared_differ_gt%d' % a.frames], f['t_decl_vs_actual_gt1'], f['a_decl_vs_actual_gt1'],
            ', '.join('%s=%d' % (x[5:], f[x]) for x in sorted(f) if x.startswith('kind_'))))
    big.sort(key=lambda x: (-x[0], x[2]['name']))
    print('\nfiles whose 60 Hz frame count differs by more than %d: %d' % (a.frames, len(big)))
    for _, d, r in big[:60]:
        print('  %-22s tree %s %dch %dHz %s fr / ARM %s %dch %dHz %s fr (diff %+d)' % (r['name'], r['t_kind'], r['t_ch'] or 0, r['t_rate'] or 0, r.get('t_frames'),
                                                                                   r['a_kind'], r['a_ch'] or 0, r['a_rate'] or 0, r.get('a_frames'), d))
    return 0


if __name__ == '__main__':
    sys.exit(main())
