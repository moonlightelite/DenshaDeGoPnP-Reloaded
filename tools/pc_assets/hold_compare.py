#!/usr/bin/env python3
"""hold_compare.py - two replays of the same natural-drive hold on two Data trees (the reimplementation, tools/lane/win_nat.sh style runs): sim timeline, console, frames.

    hold_compare.py CONSOLE_A CONSOLE_B [--frames DIR_A DIR_B] [--label-a ARM --label-b PACK] [--orig-timeline TIMELINE.csv] [--csv OUT.csv]

* console: every `[nat]`, `[nat2]`, `[nat3]`, `[seq]` line of A against B (sim state per tick: clock, speed, run distance, lever, route position, life, ATS words, ...):
  number of lines, number of identical lines, first differing line; lines that match `error|missing|fail|cannot|not found|assert` (case-insensitive, the `Mode: undead`
  banner excluded) of each console.
* frames: the same-named `sw_<swap>.ppm` of the two directories: MAE (8-bit levels over RGB), pixels >= 24 levels, structural 4 x 4 cells; labelled by the sim state of the
  `[nat]` line of that swap (segment, live row j, mainMapMode, sMode, gc, speed, run distance).
* --orig-timeline: tools/lane/nat_bitcmp.py of A's and B's console against the original's timeline (Speed / _RunMove bit patterns).
"""
import argparse
import csv
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
LANE = os.path.join(HERE, '..', 'lane')
ERR = re.compile(r'error|missing|fail|cannot|not found|assert', re.I)
NATKEYS = ('[nat]', '[nat2]', '[nat3]', '[seq]')


def read(path):
    nat = []
    err = []
    state = {}
    for ln in open(path, errors='replace'):
        ln = ln.rstrip('\r\n')
        if ln.startswith(NATKEYS):
            nat.append(ln)
            if ln.startswith('[nat] '):
                m = re.search(r'swap=(\d+) seg=(-?\d+) j=(\d+) mmm=(\d+) sMode=(\d+) .*? run=(\S+) spd=(\S+) .*? gc=(\d+)', ln)
                if m:
                    try:
                        state[int(m.group(1))] = dict(seg=int(m.group(2)), j=int(m.group(3)), mmm=int(m.group(4)), sMode=int(m.group(5)), run=float(m.group(6)),
                                                       spd=float(m.group(7)), gc=int(m.group(8)))
                    except ValueError:       # a console line torn by another thread's output ("31.830[main4560]"): not a complete record, skipped like the strict compare does
                        pass
        elif ERR.search(ln) and 'Mode: undead' not in ln:
            err.append(ln[:200])
    return nat, err, state


STRICT = re.compile(r'^\[nat\] f=(\d+) swap=(\d+) seg=(-?\d+) j=(\d+) mmm=(\d+) sMode=(\d+) clk=(\d+) tcnt=(\d+) run=(\S+) spd=(\S+) notch=(\d+) brake=(\d+) rr=(\S+) comp=(\S+) ds=(\S+) life=(-?\d+) gc=(\d+) '
                    r't1=\S+ t2=\S+ .*? ats=(\d+,\d+,\d+,\d+,\d+)\s*$')


def strict(path):
    out = {}
    for ln in open(path, errors='replace'):
        m = STRICT.match(ln)
        if m:
            g = m.groups()
            out[int(g[0])] = (g[1],) + g[2:17] + (g[17],)
    return out


def near(state, swap):
    best = None
    for s in range(swap, max(0, swap - 40), -1):
        if s in state:
            return s, state[s]
    return best, None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('a')
    ap.add_argument('b')
    ap.add_argument('--frames', nargs=2)
    ap.add_argument('--label-a', default='A')
    ap.add_argument('--label-b', default='B')
    ap.add_argument('--orig-timeline')
    ap.add_argument('--csv')
    a = ap.parse_args()
    na, ea, sa = read(a.a)
    nb, eb, sb = read(a.b)
    print('console %s: %d sim lines, %d error-like lines; %s: %d sim lines, %d error-like lines' % (a.label_a, len(na), len(ea), a.label_b, len(nb), len(eb)))
    sa_, sb_ = strict(a.a), strict(a.b)
    common = sorted(set(sa_) & set(sb_))
    bad = [f for f in common if sa_[f][1:] != sb_[f][1:]]
    swap_bad = [f for f in common if sa_[f][0] != sb_[f][0]]
    print('strict [nat] records (one per sim frame, complete lines only; fields: seg j mmm sMode clk tcnt run spd notch brake rr comp ds life gc ats): %s %d, %s %d, common %d'
          % (a.label_a, len(sa_), a.label_b, len(sb_), len(common)))
    print('sim state identical on %d of %d common sim frames (%s); swap number identical on %d of %d' % (len(common) - len(bad), len(common),
                                                                                                   'EQUAL' if not bad else 'DIFFER, first f=%d' % bad[0], len(common) - len(swap_bad), len(common)))
    for f in bad[:3]:
        print('   f=%d  %s: %s\n         %s: %s' % (f, a.label_a, ' '.join(sa_[f][1:]), a.label_b, ' '.join(sb_[f][1:])))
    for lab, e in ((a.label_a, ea), (a.label_b, eb)):
        for x in e[:6]:
            print('  [%s] %s' % (lab, x))
    rows = []
    if a.frames:
        import numpy as np
        from PIL import Image
        da, db = a.frames
        rois = json.load(open(os.path.join(LANE, 'rois_osaki.json')))
        hud = np.zeros((720, 1280), bool)
        for k, v in rois.items():
            if k.startswith('hud_'):
                hud[v[1]:v[3], v[0]:v[2]] = True
        names = sorted(set(os.listdir(da)) & set(os.listdir(db)))
        print('\nframes in both: %d (only %s: %d, only %s: %d)' % (len(names), a.label_a, len(set(os.listdir(da)) - set(os.listdir(db))), a.label_b, len(set(os.listdir(db)) - set(os.listdir(da)))))
        print('%-12s %-4s %-6s %-3s %-3s %-6s %-9s %-8s | %8s %8s %6s %8s %8s' % ('frame', 'seg', 'j', 'mmm', 'gc', 'sMode', 'run', 'speed', 'MAE', 'px>=24', 'cells', 'MAE-hud', 'MAE-rest'))
        for n in names:
            if not n.endswith('.ppm'):
                continue
            im_a = np.asarray(Image.open(os.path.join(da, n)).convert('RGB')).astype(np.int16)
            im_b = np.asarray(Image.open(os.path.join(db, n)).convert('RGB')).astype(np.int16)
            if im_a.shape != im_b.shape:
                print(n, 'size mismatch')
                continue
            d = np.abs(im_a - im_b)
            dm = d.mean(axis=2)
            H, W = dm.shape
            cells = dm[:H // 4 * 4, :W // 4 * 4].reshape(H // 4, 4, W // 4, 4).mean(axis=(1, 3))
            swap = int(re.search(r'(\d+)', n).group(1))
            s0, st = near(sa, swap)
            st = st or {}
            s1, st_b = near(sb, swap)
            shifted = (st_b is None) != (not st) or (st_b is not None and st and (st_b.get('seg'), st_b.get('j'), st_b.get('gc')) != (st.get('seg'), st.get('j'), st.get('gc')))
            mae_hud = float(dm[hud].mean()) if dm.shape == hud.shape else -1.0
            mae_scene = float(dm[~hud].mean()) if dm.shape == hud.shape else -1.0
            row = dict(frame=n, shifted=shifted, mae_hud=round(mae_hud, 4), mae_scene=round(mae_scene, 4), swap=swap, seg=st.get('seg'), j=st.get('j'), mmm=st.get('mmm'), gc=st.get('gc'), sMode=st.get('sMode'), run=st.get('run'), spd=st.get('spd'),
                       mae=round(float(dm.mean()), 4), px24=int((d.max(axis=2) >= 24).sum()), cells=int((cells > 14).sum()), identical=bool((d == 0).all()))
            rows.append(row)
            print('%-12s %-4s %-6s %-3s %-3s %-6s %-9s %-8s | %8.4f %8d %6d %8.4f %8.4f' % (n, row['seg'], row['j'], row['mmm'], row['gc'], row['sMode'],
                                                                              '%.1f' % row['run'] if row['run'] is not None else '-', '%.2f' % row['spd'] if row['spd'] is not None else '-',
                                                                              row['mae'], row['px24'], row['cells'], mae_hud, mae_scene) + ('  SHIFTED (the two runs are in other sim states at this swap)' if shifted else ''))
        if rows:
            print('frames: %d, identical %d, max MAE %.4f, mean MAE %.4f' % (len(rows), sum(r['identical'] for r in rows), max(r['mae'] for r in rows), sum(r['mae'] for r in rows) / len(rows)))
    if a.orig_timeline:
        for lab, p in ((a.label_a, a.a), (a.label_b, a.b)):
            print('\nnat_bitcmp %s vs the original timeline:' % lab)
            r = subprocess.run([sys.executable, os.path.join(LANE, 'nat_bitcmp.py'), a.orig_timeline, p], capture_output=True, text=True)
            print(r.stdout.strip()[:1500] or r.stderr.strip()[:500])
    if a.csv and rows:
        with open(a.csv, 'w', newline='') as f:
            w = csv.DictWriter(f, list(rows[0].keys()))
            w.writeheader()
            w.writerows(rows)
    return 0


if __name__ == '__main__':
    sys.exit(main())
