"""Predict which window records the original draws (distance gate + frustum sphere) and compare with the
records actually found in its batched world draws (match_world_res.pkl).
"""
import sys, os, pickle, math, collections, csv
import numpy as np
HERE = os.environ.get('PROPS_WORK', os.path.dirname(os.path.abspath(__file__)))
res = pickle.load(open(os.path.join(HERE, 'match_world_res.pkl'), 'rb'))
# VP from the original trace (flat, column-major as passed to glUniformMatrix4fv)
VPF = (-1.3553681373596191, 0.0, 0.48447084426879883, 0.48043355345726013, 0.0, 2.7473864555358887, 0.0, 0.0,
       0.7424642443656921, 0.0, 0.884401261806488, 0.8770312070846558, -7794.455078125, 0.9890584945678711,
       -5090.80810546875, -5043.38427734375)
M = np.array(VPF).reshape(4, 4).T          # M @ (x,y,z,1)
# camera eye / forward from the matrix structure
f = np.array([0.48043355345726013, 0.8770312070846558])   # horizontal forward (x,z)
s = np.array([-0.8770312, 0.48043356])
a = 5043.38427734375; b = 7794.455078125 / 1.5454
eye_xz = a * f + b * s
print('eye xz', eye_xz, 'eye y', -0.9890584945678711 / 2.7473864555358887)

oki = {int(r['idx']): r for r in csv.DictReader(open(os.path.join(HERE, 'data/packB01/oki.tsv')), delimiter='\t')}
rows = []
for (r, m, slot, x, y, z, rot, best) in res:
    e = oki[r]
    dsc = int(e['dsc'])
    scale = 700.0 if dsc < 1001 else 1000.0
    lim = 0.75 * 0.4 * scale
    dx, dz = x - eye_xz[0], z - eye_xz[1]
    d = math.hypot(dx, dz)
    depth = f[0] * dx + f[1] * dz           # view-space z (along forward)
    clip = M @ np.array([x, y, z, 1.0])
    ndc_x = clip[0] / clip[3] if clip[3] > 1e-6 else None
    inview = clip[3] > 0 and abs(ndc_x) < 1.6
    drawn = best[0] > 0.9
    rows.append((r, m, d, lim, depth, ndc_x, drawn, best[0], dsc))
tot = collections.Counter()
for (r, m, d, lim, depth, ndc, drawn, frac, dsc) in rows:
    gate = 'in' if d <= lim else 'out'
    band = 'band' if (d <= lim and ((lim == 210 and d > 197) or (lim == 300 and d > 287.4))) else ''
    ahead = 'ahead' if depth > 0 else 'behind'
    tot[(gate, band, ahead, drawn)] += 1
print('(gate, band, ahead/behind, drawn-in-original-batch) counts:')
for k, v in sorted(tot.items()):
    print(' ', k, v)
print()
print('records inside the gate, ahead of the camera, NOT in the batch (sample):')
n = 0
for (r, m, d, lim, depth, ndc, drawn, frac, dsc) in sorted(rows, key=lambda t: t[2]):
    if d <= lim and depth > 0 and not drawn and n < 40:
        print('  rec %d model %d d=%.1f lim=%.0f depth=%.1f ndcx=%.2f frac=%.2f dsc=%d' % (r, m, d, lim, depth, ndc if ndc is not None else 9, frac, dsc))
        n += 1
