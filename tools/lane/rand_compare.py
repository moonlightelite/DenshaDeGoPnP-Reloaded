#!/usr/bin/env python3
"""rand_compare.py - the original's rand() draws (rand_log.c / orig_randlog.sh rand.log) next to the port's (DGF_RAND_TRACE=1 console).

    rand_compare.py ORIG_RAND_LOG PORT_CONSOLE [LOOP_TO_SYS]

The original side: the `R` lines of rand.log (draw index, value, `_SysCount` tick, menu words, the caller address) = the draws the GAME made (the `M` lines are the
host library's, draws 0 .. 31). The port side: `[rand] idx=N val=V loop=L` stderr lines (libcrand::GlibcRand::next; L = the main-loop iteration, the DGF_KEYSCRIPT
counter). LOOP_TO_SYS is the difference loop - sys of the key script that replays the original's flow.log keys (default 126: loop 500 = the first Return at sys 374).
A line prints per original draw: its index / value / sys / menu id / sub-proc next to the port's draw of the same index (and `!` when the value differs or the port made
no such draw), then the port's draws the original did not make. Two stderr lines of another thread can interleave (`val=` followed by text): such a draw shows as missing.
"""
import re
import sys


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    off = int(argv[2]) if len(argv) > 2 else 126
    orig = []
    for line in open(argv[0]):
        f = line.split()
        if f and f[0] == 'R':
            orig.append((int(f[1]), int(f[2]), int(f[3]), f[6], f[7]))
    port = {}
    for line in open(argv[1], errors='replace'):
        m = re.search(r'\[rand\] idx=(\d+) val=(\d+) loop=(\d+)', line)
        if m:
            port[int(m.group(1))] = (int(m.group(2)), int(m.group(3)))
    print('original game draws: %d, port draws: %d' % (len(orig), len(port)))
    bad = 0
    for idx, val, sys_, mgid, subp in orig:
        p = port.get(idx)
        ok = p is not None and p[0] == val
        bad += 0 if ok else 1
        print('%4d %-11d sys %-5d mgid %-10s subp %-3s | %s%s' % (idx, val, sys_, mgid, subp, ('port sys %d' % (p[1] - off)) if p else 'none', '' if ok else '   !'))
    only = sorted(set(port) - {o[0] for o in orig})
    print('differing / missing draws: %d; port-only draws (indices): %s' % (bad, only[:40]))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
