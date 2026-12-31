#!/usr/bin/env python3
"""hold_marks.py - the DGF_SHOT_SWAPS marks of a natural-drive replay, chosen from a first (console only) run of the same hold.

    hold_marks.py CONSOLE [--legs 2] [--extra N]  ->  prints `MARKS=<swap,swap,...>` and a labelled table on stderr

The console is the reimplementation's `DGF_NAT_TRACE=1` output ([nat] lines: swap, segment, live row j, mainMapMode, sMode, gc, run distance, speed; with DGF_NAT_PHYS=1 also the
[nat5] lines with the tunnel flag).  Per live segment (= one leg): the departure standstill (j = 0), j = 600, the quarter / half / three-quarter points, the first tunnel row + 30
(when a tunnel flag is seen), the braking approach (rows - 700), and the station stop (the last row); between two legs: the result-screen frames (+60 swaps after the last row, the
middle, the last frame before the next leg's j = 0); before the first leg: the departure intro (the first sim frame + 400 and the last intro frame).
"""
import argparse
import re
import sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('console')
    ap.add_argument('--legs', type=int, default=2)
    ap.add_argument('--plan', help='the hold\'s plan.json: the original\'s rows per live segment (the leg\'s driving length; the port\'s segment goes on with the dwell / result screens, `tail` rows)')
    a = ap.parse_args()
    rows = []   # (swap, seg, j, mmm, sMode, gc, run, spd)
    tun = {}    # (seg, j) -> tunnel flag
    seg_now = -1
    for ln in open(a.console, errors='replace'):
        if ln.startswith('[nat] '):
            m = re.search(r'swap=(\d+) seg=(-?\d+) j=(\d+) mmm=(\d+) sMode=(\d+) .*? run=(\S+) spd=(\S+) .*? gc=(\d+)', ln)
            if m:
                swap, seg, j, mmm, smode, run, spd, gc = int(m.group(1)), int(m.group(2)), int(m.group(3)), int(m.group(4)), int(m.group(5)), float(m.group(6)), float(m.group(7)), int(m.group(8))
                rows.append((swap, seg, j, mmm, smode, gc, run, spd))
                seg_now = seg
        elif ln.startswith('[nat5] '):
            m = re.search(r'j=(\d+) tun=(\d+)', ln)
            if m and seg_now >= 0:
                tun[(seg_now, int(m.group(1)))] = int(m.group(2))
    marks = []   # (swap, label)

    def add(label, pred_row):
        if pred_row is not None:
            marks.append((pred_row[0], label, pred_row))
    live = {}
    for r in rows:
        if r[1] >= 0:
            live.setdefault(r[1], []).append(r)
    segs = sorted(live)[:a.legs]
    pre = [r for r in rows if r[1] == -1 and (not segs or r[0] < live[segs[0]][0][0])]
    if pre:
        add('intro+400', pre[min(400, len(pre) - 1)])
        add('intro-last', pre[-1])
    prows = None
    if a.plan:
        import json
        prows = [x['rows'] for x in json.load(open(a.plan))['segments']]
    for si, s in enumerate(segs):
        L = live[s]
        n = len(L)
        drive = min(n, prows[s]) if prows and s < len(prows) else n
        def at(j):
            return L[min(max(j, 0), n - 1)]
        add('leg%d start (j=0)' % (s + 1), at(0))
        add('leg%d j=600' % (s + 1), at(600))
        for q, nm in ((drive // 4, 'quarter'), (drive // 2, 'half'), (3 * drive // 4, 'three-quarter')):
            add('leg%d %s (j=%d)' % (s + 1, nm, q), at(q))
        t0 = next((r for r in L if tun.get((s, r[2]), 0) == 1), None)
        if t0 is not None:
            add('leg%d tunnel (j=%d+30)' % (s + 1, t0[2]), at(t0[2] + 30))
        add('leg%d approach (j=%d)' % (s + 1, drive - 700), at(drive - 700))
        add('leg%d station stop (j=%d)' % (s + 1, drive - 1), at(drive - 1))
        if n > drive + 100:
            add('leg%d after the stop +60' % (s + 1), at(drive + 60))
            add('leg%d dwell / result mid (j=%d)' % (s + 1, (drive + n) // 2), at((drive + n) // 2))
            add('leg%d last tail row (j=%d)' % (s + 1, n - 1), at(n - 1))
        # between this leg and the next: the non-live frames
        nxt = live[segs[si + 1]][0][0] if si + 1 < len(segs) else None
        gap = [r for r in rows if r[0] > L[-1][0] and r[1] == -1 and (nxt is None or r[0] < nxt)]
        if gap:
            add('after leg%d: result +60' % (s + 1), gap[min(60, len(gap) - 1)])
            add('after leg%d: result mid' % (s + 1), gap[len(gap) // 2])
            add('before leg%d: last intro frame' % (s + 2), gap[-1])
    marks.sort()
    seen, out = set(), []
    for sw, lab, r in marks:
        if sw not in seen:
            seen.add(sw)
            out.append((sw, lab, r))
    for sw, lab, r in out:
        print('%7d  %-34s seg=%d j=%d mmm=%d sMode=%d gc=%d run=%.1f spd=%.1f' % ((sw, lab) + r[1:]), file=sys.stderr)
    print('MARKS=' + ','.join(str(x[0]) for x in out))
    return 0


if __name__ == '__main__':
    sys.exit(main())
