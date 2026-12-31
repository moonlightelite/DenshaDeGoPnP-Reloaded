#!/usr/bin/env python3
"""pool_compare.py - compare the sprite pool of the port with the original's pool dumps, tick by tick.

The original side: the POOL lines of an original capture's poll log (the mg_tt captures: `<ts> POOL <tag> <pool idx> <addr> <0x78 bytes hex>` at every stop
<PREFIX>_<n>). The port side: the console of a run with DGF_POOL_DUMP=<from>:<to> (graphics/gl_renderer.h poolDumpTick: one `[pool] t=<tick> idx=...` line per
active record at the start of every menu tick in the range: the state after the previous tick, i.e. what the frame between the two ticks shows).

    pool_compare.py POLL_LOG CONSOLE PREFIX N0 N1 OFFSET [--visible] [--show] [--step S]

compares, for every stop n = N0 .. N1, the multiset of the records (depth, flags, position, size, the four colour words, crop, scale, rotation; texture handles,
links and pool indices ignored) of the original stop PREFIX_n and of the port tick n + OFFSET. OFFSET is the alignment of the two runs (fit it once with the
first record that appears: a list's plate has a unique size 288 x 57). `--visible` keeps the records that can show (alpha > 0, size > 0, on the 600 x 420
screen: the original's pool also holds 128 invisible 264 x 26 kanji records and the pad prompt off screen); `--show` prints the unmatched records of both sides.

The report line `only-orig / only-port` counts the records without a partner; the port's own helpers show up as `only-port` (the backdrop quad at depth 0xff,
the pre-change copies of graphics/record_ghost.h at depth + 1).
"""
import re
import struct
import sys
from collections import Counter

PAT_PORT = re.compile(r'\[pool\] t=(\d+) idx=(\d+) link=(\S+) dep=(\S+) fl=(\S+) pos=\((-?\d+),(-?\d+)\) wh=\((-?\d+),(-?\d+)\) c=(\S+) '
                      r'crop=\((-?\d+),(-?\d+)\) sc=\((\S+),(\S+)\) rot=(\S+) tex=(\S+)')
PAT_ORIG = re.compile(r'^[0-9.]+ POOL (\S+) (\d+) ([0-9a-f]+) ([0-9a-f]+)$')


def s32(v):
    return v - (1 << 32) if v >> 31 else v


def key_of_words(w):
    return (w[2], w[3], s32(w[6]), s32(w[7]), s32(w[8]), s32(w[9]), '%08x,%08x,%08x,%08x' % (w[12], w[14], w[16], w[18]), s32(w[21]), s32(w[22]), w[23], w[24], w[25])


def visible(key):
    x, y, w, h = key[2], key[3], key[4], key[5]
    alpha = int(key[6].split(',')[0], 16) >> 24
    return alpha > 0 and w > 0 and h > 0 and x + w > 0 and x < 600 and y + h > 0 and y < 420


def load_port(path):
    out = {}
    for line in open(path, errors='replace'):
        m = PAT_PORT.search(line)
        if not m:
            continue
        key = (int(m.group(4), 16), int(m.group(5), 16), int(m.group(6)), int(m.group(7)), int(m.group(8)), int(m.group(9)), m.group(10), int(m.group(11)),
               int(m.group(12)), int(m.group(13), 16), int(m.group(14), 16), int(m.group(15), 16))
        out.setdefault(int(m.group(1)), []).append(key)
    return out


def load_orig(path, tags):
    want = set(tags)
    out = {t: [] for t in tags}
    with open(path, errors='replace') as f:
        for line in f:
            if ' POOL ' not in line:
                continue
            m = PAT_ORIG.match(line.strip())
            if not m or m.group(1) not in want:
                continue
            raw = bytes.fromhex(m.group(4))
            out[m.group(1)].append(key_of_words(struct.unpack('<%dI' % (len(raw) // 4), raw)))
    return out


def fmt(k, c):
    return 'x%d dep=%x fl=%08x pos=(%d,%d) wh=(%d,%d) c=%s crop=(%d,%d) sc=(%x,%x) rot=%x' % ((c,) + k)


def main(argv):
    flags = [a for a in argv if a.startswith('--')]
    args = [a for a in argv if not a.startswith('--')]
    if len(args) < 6:
        print(__doc__)
        return 2
    poll, console, prefix = args[0], args[1], args[2]
    n0, n1, off = int(args[3]), int(args[4]), int(args[5])
    step = 1
    if '--step' in flags:
        step = int(argv[argv.index('--step') + 1])
        args = [a for a in args if a != argv[argv.index('--step') + 1]]
    only_visible = '--visible' in flags
    show = '--show' in flags
    ns = list(range(n0, n1 + 1, step))
    tags = ['%s_%d' % (prefix, n) for n in ns]
    port = load_port(console)
    orig = load_orig(poll, tags)
    for n, tag in zip(ns, tags):
        if not orig[tag]:
            continue
        o = Counter(k for k in orig[tag] if not only_visible or visible(k))
        p = Counter(k for k in port.get(n + off, []) if not only_visible or visible(k))
        only_o, only_p = o - p, p - o
        print('n=%d orig=%d port=%d only-orig=%d only-port=%d' % (n, sum(o.values()), sum(p.values()), sum(only_o.values()), sum(only_p.values())))
        if show:
            for k, c in sorted(only_o.items())[:16]:
                print('   O only ' + fmt(k, c))
            for k, c in sorted(only_p.items())[:16]:
                print('   P only ' + fmt(k, c))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
