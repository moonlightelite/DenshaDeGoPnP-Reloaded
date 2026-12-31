#!/usr/bin/env python3
"""stop_walk_trace.py - the implementation side of the station-stop chain comparison (counterpart of stop_post.py for the original).

  python3 -I tools/lane/stop_walk_trace.py summary CONSOLE_LOG [key,key,...]
      the first line of every run of identical values of the chosen keys of the DGF_WALK_TRACE=1 lines ("[walk] n=.. swap=.. mmm=.. ..."),
      default keys mmm,srmode,fom,gstate,view,spec,rend,bk,gc,dfade (fom = the fadeOutMap_wait mode)
  python3 -I tools/lane/stop_walk_trace.py marks CONSOLE_LOG ORIG_RUN_DIR master|old
      the DGF_SHOT_SWAPS list that captures the implementation at the frames of every shot of the original run (ORIG_RUN_DIR/post/manifest.json,
      from stop_post.py): the swap that follows the walk row of the same logic frame (the original's ev, frames since the judged frame:
      master's rows count n = ev - 1 from the first walk frame, the older port's n = ev); also written as ORIG_RUN_DIR/post/marks_<kind>.json
      (ev -> tag, row swap, mark) for stop_cmp_shots.py

Capture recipe (tools/lane/rpi5_ab.sh, one run per binary; the first pass learns the swap numbers, the second takes the shots):
  GAME_ARGS='-autostart=0:1 -undead -debugdata' tools/lane/rpi5_ab.sh TAG DEST 2900 dgf walk \\
      "DGF_AUTODRIVE=1 DGF_FIXED_DT_WALK=17 DGF_WALK_TRACE=1 DGF_ARRIVE_DBG=1 DGF_SHOT_SWAPS_DIV=2 DGF_SHOT_SWAPS=/home/USER/impl_lane/out/DIR:SWAPS"
  (the shots land on the RPi5 in DIR, half size; fetch them with rsync)
"""
import json
import os
import re
import sys


def rows_of(log):
    rows = []
    for line in open(log, 'rb'):
        line = line.decode('latin-1')
        if '[walk] n=' not in line:
            continue
        d = dict(re.findall(r'(\w+)=(\S+)', line.split('[walk]', 1)[1]))
        d['fom'] = d.get('fo', '0/0').split('/')[0]
        rows.append(d)
    return rows


def summary(log, keys):
    rows = rows_of(log)
    print(len(rows), 'rows')
    prev = None
    for i, r in enumerate(rows):
        if int(r['n']) == 0:
            print('---- walk start (row %d)' % i)
        k = tuple(r.get(x) for x in keys)
        if k != prev:
            print(' '.join('%s=%s' % (a, b) for a, b in r.items()))
            prev = k
    if rows:
        print('last:', rows[-1])


def marks(log, orig, kind):
    man = json.load(open(os.path.join(orig, 'post', 'manifest.json')))
    first = {}
    for d in rows_of(log):
        if d['mmm'] != '3':
            continue
        first.setdefault(int(d['n']), int(d['swap']))     # the first walk (the first stop) only
    off = 1 if kind == 'master' else 0
    out, ms = [], []
    for r in man:
        ev = r['ev']
        if ev < 1 or ev > 1390 or (ev - off) not in first:
            continue
        sw = first[ev - off]
        out.append(dict(tag=r['tag'], ev=ev, n=ev - off, row_swap=sw, mark=sw + 1))
        ms.append(sw + 1)
    json.dump(out, open(os.path.join(orig, 'post', 'marks_%s.json' % kind), 'w'), indent=1)
    print(','.join(str(m) for m in sorted(set(ms))))
    print(len(set(ms)), 'marks', file=sys.stderr)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'summary':
        summary(sys.argv[2], (sys.argv[3] if len(sys.argv) > 3 else 'mmm,srmode,fom,gstate,view,spec,rend,bk,gc,dfade').split(','))
    elif len(sys.argv) == 5 and sys.argv[1] == 'marks':
        marks(sys.argv[2], sys.argv[3], sys.argv[4])
    else:
        print(__doc__)
        sys.exit(2)
