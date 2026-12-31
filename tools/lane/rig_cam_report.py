#!/usr/bin/env python3
"""rig_cam_report.py RUN_DIR [IMPL_CONSOLE_LOG ...]

The replay camera of the station-result walk of every stop of an original capture (tools/lane/orig_stop_capture.sh / the rig lane: timeline.csv[.gz] with the
words viewtype, cv_ex..cv_lz = _CameraVec eye / look (setCameraLib writes them), bv_x..bv_z = BaseVector, stn = station_status+8) and, with the console logs
of implementation runs (DGF_WALK_TRACE=1: `[walk] n= ... eye= look= pos= act= camw=`, one run per diagram), the same numbers of the port, side by side.

Per walk (a run of frames with viewtype 4 between the judged frame and the end of the replay): the row (stn + 1), the eye and look at ev 300 / 600 / 880 and
their offsets from the base vector. A stop is the walk's index in the run; the port's walk is its n-th `[walk] n=0` line.

    rig_cam_report.py ~/rig_runs/rgA   run_a.console.log
"""
import csv
import gzip
import os
import re
import sys

run = sys.argv[1]
path = os.path.join(run, 'timeline.csv')
opener = open
if not os.path.exists(path) and os.path.exists(path + '.gz'):
    path, opener = path + '.gz', gzip.open
rows = list(csv.DictReader(l.decode('latin-1') if isinstance(l, bytes) else l for l in opener(path, 'rb' if path.endswith('.gz') else 'r')))
if not rows:
    sys.exit('empty timeline')
cols = rows[0].keys()
need = ['ev', 'viewtype', 'cv_ex', 'cv_ey', 'cv_ez', 'cv_lx', 'cv_ly', 'cv_lz', 'stn']
miss = [c for c in need if c not in cols]
if miss:
    sys.exit('timeline lacks the words %s (a lane built with the camera words: tools/lane/leg_words.h + viewtype / cv_* / bv_*)' % miss)


def f(r, k):
    try:
        return float(r[k])
    except (KeyError, ValueError):
        return float('nan')


def vec(r, a, b, c):
    return (f(r, a), f(r, b), f(r, c))


def sub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def fmt(v):
    return '(%9.2f %7.2f %9.2f)' % v


# the walks: a new walk starts when ev falls back to 0 (the capture's EV counter re-arms at each stop's judged frame)
walks, cur, last_ev = [], None, None
for r in rows:
    ev = int(r['ev'])
    if ev == 0 and (last_ev is None or last_ev != 0):
        cur = {}
        walks.append(cur)
    if cur is not None and ev >= 0:
        cur.setdefault(ev, r)
    last_ev = ev

print('original %s: %d walks' % (run, len(walks)))
orig = []
for i, w in enumerate(walks, 1):
    line = 'stop %d  stn=%s' % (i, w[0]['stn'] if 0 in w else '?')
    ent = {}
    for ev in (300, 600, 880):
        r = w.get(ev)
        if r is None or int(r['viewtype']) != 4:
            line += '\n   ev %4d: no replay camera (viewtype %s)' % (ev, r['viewtype'] if r else '-')
            continue
        eye, look = vec(r, 'cv_ex', 'cv_ey', 'cv_ez'), vec(r, 'cv_lx', 'cv_ly', 'cv_lz')
        bv = vec(r, 'bv_x', 'bv_y', 'bv_z')
        ent[ev] = (eye, look, bv)
        line += '\n   ev %4d: eye %s look %s  bv %s  eye-look %s' % (ev, fmt(eye), fmt(look), fmt(bv), fmt(sub(eye, look)))
    orig.append(ent)
    print(line)

# the port's walks
for log in sys.argv[2:]:
    print('\nimplementation %s' % log)
    walks_i, cur = [], None
    pat = re.compile(r'\[walk\] n=(\d+) .*? eye=(\S+) look=(\S+) pos=(\S+) act=(\d+) camw=(\d+)')
    for l in open(log, 'rb'):
        m = pat.search(l.decode('latin-1'))
        if not m:
            continue
        n = int(m.group(1))
        if n == 0:
            cur = {}
            walks_i.append(cur)
        if cur is not None:
            e = tuple(float(x) for x in m.group(2).split(','))
            lk = tuple(float(x) for x in m.group(3).split(','))
            cur[n] = (e, lk, m.group(4), int(m.group(5)), int(m.group(6)))
    for i, w in enumerate(walks_i, 1):
        line = 'stop %d  act=%s camw=%s' % (i, w[0][3] if 0 in w else '?', w[0][4] if 0 in w else '?')
        for n in (300, 600, 880):
            if n not in w:
                continue
            e, lk, pos, act, camw = w[n]
            line += '\n   n %4d: eye %s look %s  pos %s act %d camw %d  eye-look %s' % (n, fmt(e), fmt(lk), pos, act, camw, fmt(sub(e, lk)))
        print(line)
