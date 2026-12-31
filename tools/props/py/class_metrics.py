"""Per-class MAE of an implementation frame vs the original over the oracle's class masks.
usage: class_metrics.py IMPL.png [ORIG.png] [oracle prefix]
"""
import sys, os, json
import numpy as np
from PIL import Image
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import classes
impl = sys.argv[1]
orig = sys.argv[2] if len(sys.argv) > 2 else '$HOME/code/densha_de_go_reimplementation/local/research/captures/2026-10-17_inplay/orig_p0.png'
pre = sys.argv[3] if len(sys.argv) > 3 else os.path.join(HERE, 'oracle1')
a = np.array(Image.open(orig).convert('RGB')).astype(np.float64)
b = np.array(Image.open(impl).convert('RGB')).astype(np.float64)
o = np.array(Image.open(pre + '_rgb.png').convert('RGB')).astype(np.float64)
cls = np.load(pre + '_class.npy'); plane = np.load(pre + '_plane.npy')
rois = json.load(open('$HOME/code/densha_de_go_reimplementation/tools/lane/rois_osaki.json'))
hud = np.zeros(cls.shape, bool)
for k, v in rois.items():
    if k.startswith('hud'):
        x0, y0, x1, y1 = v
        hud[y0:y1, x0:x1] = True
dab = np.abs(a - b).mean(axis=2)
dao = np.abs(a - o).mean(axis=2)
names = classes.NAMES + ['unattributed']
codes = list(range(len(classes.NAMES))) + [254]
print('%-18s %8s %8s %8s   orig mean RGB      impl mean RGB' % ('class', 'pixels', 'MAE impl', 'MAE oracle'))
tot = {'px': 0, 'ab': 0.0, 'ao': 0.0}
props = ['tree', 'bush_hedge', 'fence', 'sign_hanging', 'sign_line', 'billboard', 'pole_post', 'vehicle', 'equipment']
agg = {'px': 0, 'ab': 0.0, 'ao': 0.0}
for nm, c in zip(names, codes):
    m = (cls == c) & ~hud
    n = int(m.sum())
    if n == 0:
        continue
    ab = dab[m].mean(); ao = dao[m].mean()
    print('%-18s %8d %8.2f %8.2f   %s   %s' % (nm, n, ab, ao, np.round(a[m].mean(axis=0)).astype(int), np.round(b[m].mean(axis=0)).astype(int)))
    if nm in props:
        agg['px'] += n; agg['ab'] += ab * n; agg['ao'] += ao * n
if agg['px']:
    print('PROPS (tree, bush, fence, signs, poles, vehicles, equipment): %d px  MAE impl %.2f  MAE oracle %.2f' % (agg['px'], agg['ab'] / agg['px'], agg['ao'] / agg['px']))
m = (cls < 254) & ~hud
print('all covered non-HUD pixels: %d  MAE impl %.2f  oracle %.2f' % (m.sum(), dab[m].mean(), dao[m].mean()))
for p in range(6):
    mm = (plane == p) & ~hud
    if mm.any():
        print('plane D%d: %d px MAE impl %.2f oracle %.2f' % (p, mm.sum(), dab[mm].mean(), dao[mm].mean()))
