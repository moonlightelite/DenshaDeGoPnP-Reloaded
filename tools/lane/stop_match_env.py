#!/usr/bin/env python3
"""stop_match_env.py RUN_DIR OUT_PREFIX [--chain N] [--no-ring] [--gsflg 0|1]

Writes OUT_PREFIX.inject (the DGF_STOP_INJECT file of src/gamelogic/stop_inject.h) and OUT_PREFIX.ring from a station-stop capture of the original
(RUN_DIR/timeline.csv, tools/lane/orig_stop_capture.sh): the state of the first stop at the judged frame (ev 0) and the replay window the original
played (_RunRoutePos over ev 291 .. 889, one distance per slot). Run the implementation with

    DGF_STOP_INJECT=OUT_PREFIX.inject DGF_AUTODRIVE=1 ...

and the walk starts from the original's stop error, clock, life, score words (the grade stage's pages) and replay window.
--gsflg N: judgeGSensor(int)::flg at the judged frame (0 clear = the smooth-ride bonus 0x26 is awarded by the judge, 1 set = not); a capture made with the `gsflg` word (leg_words.h) is read from the
timeline, otherwise the flag is written only when this option is given (nrr1: 1, the original's total moved by the stop award alone). Without the key the port keeps its own flag.
--chain N is the chain count of the HUD's Chain counter (the capture has no word for it; the original's HUD showed 160 / 1)."""
import csv
import sys

run, out = sys.argv[1], sys.argv[2]
chain = 1
if '--chain' in sys.argv:
    chain = int(sys.argv[sys.argv.index('--chain') + 1])
rows = [r for r in csv.DictReader(open(run + '/timeline.csv'))]
by_ev = {}
for r in rows:
    if int(r['ev']) >= 0:
        by_ev.setdefault(int(r['ev']), r)          # the first walk (the first stop)
r0 = by_ev[0]
inj = []
inj.append(('dist_stop', '%.6f' % float(r0['diststop'])))
inj.append(('secs', r0['secs']))
inj.append(('tcnt', r0['tcnt']))
inj.append(('life', r0['life']))
inj.append(('bonus', r0['bonus']))
inj.append(('chain', str(chain)))
inj.append(('notch', r0['notch']))
inj.append(('brake', r0['brake']))
if '--gsflg' in sys.argv:
    inj.append(('gsensor_flg', sys.argv[sys.argv.index('--gsflg') + 1]))
if 'gsens' in r0 and r0['gsens'] != '':
    inj.append(('gsensor', r0['gsens']))   # getGsensor() 0x1b9610 at the judged frame (leg_words.h `gsens`)
pre_rows = [r for r in rows if int(r['ev']) < 0]
if pre_rows and 'ss08' in pre_rows[-1] and int(r0['ss08']) - int(pre_rows[-1]['ss08']) > 1:
    inj.append(('chain_pre', pre_rows[-1]['ss08']))   # more than one award at the judge: the chain count before it (the cells of the popup are ranked from it)
if '--gsflg' in sys.argv:
    pass
elif 'gsflg' in r0 and r0['gsflg'] != '':
    pre = [r for r in rows if int(r['ev']) < 0]
    inj.append(('gsensor_flg', str(int((pre[-1] if pre else r0)['gsflg']))))   # the flag BEFORE the judge (the last row of the approach)
# the grade stage's words once stageInfoResult ran (ev 330 is inside sr mode 4, gradestg state 3): the chain total and the 15 category sums
# (a FREE_RUN capture has no row per tick after the first free stretch: take the first row inside the grade stage's state 3 with frame >= 2 instead of ev 330)
g = by_ev.get(330) or next(r for r in rows if int(r['ev']) >= 0 and r['gs_state'] == '3' and int(r['gs_frame']) >= 2)
inj.append(('bonus_accum', g['gs_chain']))
for i in range(15):
    v = int(g['gs_%x' % (0x110 + 4 * i)])
    if v != 0:
        inj.append(('pen%d' % i, str(v)))
ring = []
NO_RING = '--no-ring' in sys.argv      # the replay window needs one row per tick over ev 291 .. 889 (a FREE_RUN capture has none: the port then plays its own replay)
if not NO_RING:
    for ev in range(291, 890):
        ring.append(float(by_ev[ev]['rrp_d']))
    inj.append(('ring_route', by_ev[291]['rrp_id']))
import os
if not NO_RING:
    inj.append(('ring', os.path.basename(out) + '.ring'))   # relative to the inject file
    with open(out + '.ring', 'w') as f:
        for d in ring:
            f.write('%.6f\n' % d)
with open(out + '.inject', 'w') as f:
    for k, v in inj:
        f.write('%s %s\n' % (k, v))
print(open(out + '.inject').read())
if ring:
    print('ring: %d slots, %.4f .. %.4f' % (len(ring), ring[0], ring[-1]))
