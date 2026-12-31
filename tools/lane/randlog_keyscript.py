#!/usr/bin/env python3
"""randlog_keyscript.py - the DGF_KEYSCRIPT that replays the keys of an original run's flow.log (orig_randlog.sh) in the port.

    randlog_keyscript.py FLOW_LOG [FIRST_LOOP]

Every `KEY <name> sys=A..B` line becomes `<loop>:<key>:2` with loop = FIRST_LOOP (default 500) + A - A0, A0 = the sys tick of the first key. Run the port with
`DGF_SKIP_WARNING=1 DGF_FIXED_DT_MS=100 DGF_RAND_TRACE=1 DGF_KEYSCRIPT=<the line> DGF_EXIT_AFTER=<last loop + 400>` and compare its `[rand]` lines with the original's
rand.log through tools/lane/rand_compare.py (loop - sys = FIRST_LOOP - A0).
"""
import re
import sys

NAMES = {'Return': 'enter', 'Down': 'down', 'Up': 'up', 'Right': 'right', 'Left': 'left', 'Escape': 'esc', 'c': 'c', 'space': 'space'}


def main(argv):
    if not argv:
        print(__doc__)
        return 2
    first = int(argv[1]) if len(argv) > 1 else 500
    keys = []
    for line in open(argv[0]):
        m = re.search(r'KEY (\S+) sys=(\d+)\.\.(\d+)', line)
        if m:
            keys.append((int(m.group(2)), NAMES[m.group(1)]))
    a0 = keys[0][0]
    print(','.join('%d:%s:2' % (first + a - a0, k) for a, k in keys))
    print('loop - sys = %d; last loop %d' % (first - a0, first + keys[-1][0] - a0), file=sys.stderr)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
