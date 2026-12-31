#!/usr/bin/env python3
"""stop_orig_cam.py [RUN_DIR/gl] TAG [TAG...]  - the camera of the original GL frames of a station-stop capture (RUN_DIR/gl/<tag>/fr_N.jsonl, GL=1 runs of
orig_stop_capture.sh): eye and view axis from the uMVPMatrix of the scene draws (program 16: clip = M * [X Y Z 1], column-major; eye = where clip.x = clip.y =
clip.w = 0; axis = gradient of clip.w); compare with the implementation's DGF_EYE_DBG lines ([eye] (x,y,z) center (x,y,z)), same absolute world frame."""
import collections
import glob
import json
import sys

import numpy as np

ORIG = sys.argv.pop(1) if len(sys.argv) > 2 and sys.argv[1].endswith('/gl') else '$HOME/agent_data/stop_result_orig/st2/gl'
for tag in sys.argv[1:]:
    fr = glob.glob('%s/%s/fr_*.jsonl' % (ORIG, tag))
    if not fr:
        print(tag, 'no frame')
        continue
    cnt = collections.Counter()
    ex = {}
    for line in open(fr[0]):
        r = json.loads(line)
        if r.get('k') != 'draw':
            continue
        u = r.get('uni', {}).get('uMVPMatrix')
        if not u or r.get('prog') != 16:
            continue
        m = np.array(u['v'], dtype=np.float64).reshape(4, 4).T   # row-major: clip = m @ [X Y Z 1]
        if abs(m[3, 0]) + abs(m[3, 1]) + abs(m[3, 2]) < 1e-9:
            continue          # 2D draws
        a = np.array([m[0, :3], m[1, :3], m[3, :3]])
        b = -np.array([m[0, 3], m[1, 3], m[3, 3]])
        try:
            eye = np.linalg.solve(a, b)
        except np.linalg.LinAlgError:
            continue
        ax = m[3, :3] / np.linalg.norm(m[3, :3])
        key = (round(eye[0], 1), round(eye[1], 1), round(eye[2], 1), round(ax[0], 2), round(ax[1], 2), round(ax[2], 2), round(m[1, 1], 3))
        cnt[key] += 1
        ex.setdefault(key, (r['i'] if 'i' in r else r.get('n'), r['prog']))
    print(tag)
    for k, n in cnt.most_common(4):
        print('  n=%-4d eye=(%.1f %.1f %.1f) axis=(%.2f %.2f %.2f) ys=%.3f prog=%s' % (n, *k, ex[k][1]))
