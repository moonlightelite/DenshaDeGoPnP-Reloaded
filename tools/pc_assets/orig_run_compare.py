#!/usr/bin/env python3
"""orig_run_compare.py - two runs of the ORIGINAL binary (RPi5, tools/lane/aar_val_orig.sh style, orig_route_multi.sh driver) on two Data trees.

    orig_run_compare.py DIR_A DIR_B [--label-a ARM --label-b PACK]

DIR = the run's output directory (drive.log, captures.jsonl, cap_*.png, pcm_poll.log, strace.txt, summary.txt).  Prints
  * the drive log milestones of each run (leg starts, station stops reached, result screens, end, errors) with their wall times,
  * the PCM windows (pcm_poll.log: _BgmEndFlag 0x6cdac0 = 0 while a voice plays, _LastPcmCode 0x6cdafc): code, wall seconds the flag stayed 0, per run, side by side,
  * the failed opens (ENOENT) of Data files and the process exit lines of each strace,
  * the captures (cap_NNN_<kind>_pNNN.png) paired by kind and order: whole-frame MAE (the original's own run-to-run noise on identical data is 5.9 - 8.5, EA 2026-11-14).
"""
import argparse
import glob
import json
import os
import re
import sys


def drive_milestones(d):
    out = []
    p = os.path.join(d, 'drive.log')
    if not os.path.exists(p):
        return out
    for ln in open(p, errors='replace'):
        if re.search(r'leg \d+ start|station stop reached|at standstill|departure|error|warning|end:|budget|Game Over|life at', ln):
            out.append(ln.rstrip()[:200])
    return out


def pcm_windows(d):
    """one window per play: from the poll line where the voice flag is 0 with a new code to the next line that changes the flag or the code (a playlist hands the next voice over with the flag
    staying 0 for one poll or not at all)"""
    p = os.path.join(d, 'pcm_poll.log')
    res = []
    if not os.path.exists(p):
        return res
    ev = []
    for ln in open(p):
        m = re.match(r'([\d.]+) bgmend=(\d+) lastpcm=(\d+) gc=(\d+)', ln)
        if m:
            ev.append((float(m.group(1)), int(m.group(2)), int(m.group(3)), int(m.group(4))))
    for i, (t, b, c, g) in enumerate(ev):
        if b != 0:
            continue
        if i > 0 and ev[i - 1][1] == 0 and ev[i - 1][2] == c:
            continue                                   # only the gc changed
        j = i + 1
        while j < len(ev) and ev[j][1] == 0 and ev[j][2] == c:
            j += 1
        if j < len(ev):
            res.append((t, ev[j][0] - t, c, g))
    return res


def failed_opens(d):
    p = os.path.join(d, 'strace.txt')
    res = {}
    ex = []
    if not os.path.exists(p):
        return res, ex
    for ln in open(p, errors='replace'):
        if 'ENOENT' in ln and re.search(r'Data/|\.\./Data|\.aar|\.atx|cddata|\.asn|\.wav|\.mp4', ln):
            m = re.search(r'"([^"]*)"', ln)
            if m:
                res[m.group(1)] = res.get(m.group(1), 0) + 1
        if re.search(r'exit_group|SIGSEGV|SIGABRT|SIGBUS|SIGILL|killed by', ln):
            ex.append(ln.rstrip()[:160])
    return res, ex


def caps(d):
    out = []
    p = os.path.join(d, 'captures.jsonl')
    if os.path.exists(p):
        for ln in open(p):
            try:
                j = json.loads(ln)
                out.append((j.get('kind'), j.get('file'), j.get('p_marker'), j.get('wall'), (j.get('pre') or {}).get('gc')))
            except ValueError:
                pass
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('a')
    ap.add_argument('b')
    ap.add_argument('--label-a', default='A')
    ap.add_argument('--label-b', default='B')
    a = ap.parse_args()
    for lab, d in ((a.label_a, a.a), (a.label_b, a.b)):
        print('== %s (%s)' % (lab, d))
        for x in drive_milestones(d)[:40]:
            print('   ' + x)
    print('\n== PCM windows (wall seconds the voice flag was 0): start s, length s, code (hex), gc')
    wa, wb = pcm_windows(a.a), pcm_windows(a.b)
    for i in range(max(len(wa), len(wb))):
        x = wa[i] if i < len(wa) else None
        y = wb[i] if i < len(wb) else None
        print('   %2d  %s: %s   %s: %s' % (i, a.label_a, ('t=%.1f len=%.2f code=%x gc=%d' % (x[0], x[1], x[2], x[3])) if x else '-', a.label_b,
                                         ('t=%.1f len=%.2f code=%x gc=%d' % (y[0], y[1], y[2], y[3])) if y else '-'))
    for lab, d in ((a.label_a, a.a), (a.label_b, a.b)):
        fo, ex = failed_opens(d)
        print('\n== %s: failed opens of Data-like files: %d distinct, %d total' % (lab, len(fo), sum(fo.values())))
        for k, v in sorted(fo.items(), key=lambda kv: -kv[1])[:12]:
            print('   %5d  %s' % (v, k))
        for x in ex[-3:]:
            print('   exit: ' + x)
    print('\n== captures paired by kind and order (MAE of the whole frame)')
    try:
        import numpy as np
        from PIL import Image
    except ImportError:
        print('   (numpy / PIL missing)')
        return 0
    ca, cb = caps(a.a), caps(a.b)
    kinds = sorted({k[0] for k in ca} | {k[0] for k in cb})
    for kind in kinds:
        la = [c for c in ca if c[0] == kind]
        lb = [c for c in cb if c[0] == kind]
        for i in range(max(len(la), len(lb))):
            x = la[i] if i < len(la) else None
            y = lb[i] if i < len(lb) else None
            if x and y:
                ia = np.asarray(Image.open(os.path.join(a.a, x[1])).convert('RGB')).astype(np.int16)
                ib = np.asarray(Image.open(os.path.join(a.b, y[1])).convert('RGB')).astype(np.int16)
                mae = float(np.abs(ia - ib).mean()) if ia.shape == ib.shape else -1
                print('   %-9s #%d  %s p=%s gc=%s | %s p=%s gc=%s | MAE %.2f' % (kind, i, x[1], x[2], x[4], y[1], y[2], y[4], mae))
            else:
                print('   %-9s #%d  %s | %s' % (kind, i, x[1] if x else '-', y[1] if y else '-'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
