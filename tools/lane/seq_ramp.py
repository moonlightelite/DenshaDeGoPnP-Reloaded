# seq_ramp.py X0,Y0,X1,Y1 EV_LO EV_HI [SHIFT]: per-tick brightness (mean / max) of a box in the original stop shots and the port frames of a sequence (the data paths are the lane convention of the 2026-11-11 intro audit, /code/lane_wt/seq/...; edit them for another run). Finds the tick at which an element peaks / starts in each.
import json, sys, glob
import numpy as np
sys.path.insert(0, '' + __import__("os").path.dirname(__import__("os").path.abspath(__file__)) + '')
import draw_stream_diff_2d as D
box = tuple(int(x) for x in sys.argv[1].split(','))      # x0,y0,x1,y1
lo, hi = int(sys.argv[2]), int(sys.argv[3])
shift = int(sys.argv[4]) if len(sys.argv) > 4 else 1
ts = json.load(open('/code/lane_wt/seq/win1/tagswap.json'))
for t in sorted(ts, key=lambda t: int(t.split('_')[1])):
    ev = int(t.split('_')[1])
    if ev < lo or ev > hi: continue
    o = glob.glob('/code/lane_wt/seq/sqa_full/shots/snap/%s/shot_*.ppm' % t)[0]
    p = '/code/lane_wt/seq/win1/w2_d/sw_%05d.ppm' % (ts[t] + shift)
    a = D.read_ppm(o)[box[1]:box[3], box[0]:box[2]].astype(float)
    b = D.read_ppm(p)[box[1]:box[3], box[0]:box[2]].astype(float)
    print(ev, 'orig mean %.1f max %.0f | port mean %.1f max %.0f | MAE %.1f' % (a.mean(), a.max(), b.mean(), b.max(), np.abs(a - b).mean()))
