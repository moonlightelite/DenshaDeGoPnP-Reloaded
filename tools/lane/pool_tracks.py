#!/usr/bin/env python3
"""pool_tracks.py - per-tick tracks of classes of pool records, original (mg_tt POOL lines) against the port (DGF_POOL_DUMP), next to tools/lane/pool_compare.py.

    pool_tracks.py KIND POLL CONSOLE PREFIX N0 N1 OFFSET

KIND:
  appear   the visible records that appear / disappear per tick, by (depth, size, crop) class (the first row wave, the title swap, the ring chain ...)
  rings    the head of each title ring (the 104 x 104 records, lowest depth per rotation word): position and alpha
  title    visible records, rings, title labels and the title word (x, alpha) per tick
  coin     the credit coin records (40 x 40, crop 20, y > 300)
  bg       the backdrop photograph records (600 x 420): depth and colour words

The original side is the stop PREFIX_n (n = N0 .. N1), the port side the dump of tick n + OFFSET (fit OFFSET with pool_compare.py's first appearing record, or
with the best total of its `only-orig / only-port` columns). The original's stop n shows the state AFTER the tick; the port's dump is taken before the tick's
sprite processing (docs/ORIGINAL_MENU_NAVIGATION_RE.md, section 16): objects whose fields procSprMove / procSprAttach / procSprShade write differ by that point.
"""
import os
import sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pool_compare as pc  # noqa: E402


def cls(k):
    return (k[0] if k[0] < 0x50 else 0x50, k[4], k[5], k[7], k[8])


def appear(side, ns, get):
    prev = None
    for n in ns:
        cur = Counter(cls(k) for k in get(n) if pc.visible(k))
        if prev is not None:
            new, gone = cur - prev, prev - cur
            fmt = lambda c: ' '.join('%dx[d%x %dx%d c%d,%d]' % (v, *k) for k, v in sorted(c.items()))
            print('  %s n=%d vis=%d new: %s | gone: %s' % (side, n, sum(cur.values()), fmt(new), fmt(gone)))
        prev = cur


def rings(recs):
    byrot = {}
    for k in recs:
        if k[4] == 104 and k[5] == 104 and (k[11] not in byrot or k[0] < byrot[k[11]][0]):
            byrot[k[11]] = k
    return ' | '.join('r%x d%x (%d,%d) a%s' % (r, byrot[r][0], byrot[r][2], byrot[r][3], byrot[r][6][:2]) for r in sorted(byrot))


def title(recs):
    v = [k for k in recs if pc.visible(k)]
    words = [k for k in v if k[0] == 0x3c and k[4] >= 300]
    return 'vis=%d rings=%d labels=%d word=%s' % (len(v), sum(1 for k in v if k[4] == 104 and k[5] == 104), sum(1 for k in v if k[0] == 0x3c and k[4] == 104),
                                                   ' '.join('(%d,%d,a%s)' % (k[2], k[3], k[6][:2]) for k in words))


def coin(recs):
    c = sorted(k for k in recs if k[4] == 40 and k[5] == 40 and k[8] == 20 and k[0] < 0x20 and k[3] > 300)
    return '%d recs ' % len(c) + ' '.join('d%x(%d,%d,a%s,r%x)' % (k[0], k[2], k[3], k[6][:2], k[11]) for k in c[:4])


def bg(recs):
    return ' '.join('d%x %s pos=(%d,%d)' % (k[0], k[6], k[2], k[3]) for k in recs if k[4] == 600 and k[5] == 420)


def main(argv):
    if len(argv) != 7:
        print(__doc__)
        return 2
    kind, poll, console, prefix = argv[:4]
    n0, n1, off = int(argv[4]), int(argv[5]), int(argv[6])
    ns = list(range(max(n0 - 1, 0) if kind == 'appear' else n0, n1 + 1))
    orig = pc.load_orig(poll, ['%s_%d' % (prefix, n) for n in ns])
    port = pc.load_port(console)
    get_o = lambda n: orig['%s_%d' % (prefix, n)]
    get_p = lambda n: port.get(n + off, [])
    if kind == 'appear':
        appear('O', ns, get_o)
        appear('P', ns, get_p)
        return 0
    fn = {'rings': rings, 'title': title, 'coin': coin, 'bg': bg}[kind]
    for n in ns:
        print('n=%d O %s' % (n, fn(get_o(n))))
        print('       P %s' % fn(get_p(n)))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
