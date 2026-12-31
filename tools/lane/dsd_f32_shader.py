"""dsd_f32_shader.py CAPTURE_DIR FRAME - the error of the GPU's float32 evaluation of `uMvp * aPosition` for the recorded data of ONE capture.

For every depth-tested world vertex of a capture: the screen position from the recorded float32 matrix and vertices evaluated (a) in float64 and (b) with
float32 multiply-adds in the order a GPU does (((x*m0 + y*m1) + z*m2) + m3), then the pixel difference by view depth w. Absolute world coordinates (|x|, |z| up to
2e4 m) make the translation column of the matrix as large as 2e4, so the sum cancels terms of that size: an error of about 1e-3 m.
CORRECTION (2026-11-11): the original's merged world geometry is absolute too (vertices up to 2e4, uMVPMatrix translation of the same size), so the ORIGINAL has this
GPU rounding as well; and draw_stream_diff.py evaluates both captures in float64, so its residual contains none of it. The diff's near-range residual is the difference of
the two captures' input bits (tools/lane/dsd_bits.py, local/research/vertex_precision_2026-11-11.md), not this.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import numpy as np
import gldt_report as R

c = R.load(sys.argv[1], int(sys.argv[2]))
rows = []
for d in c.draws:
    m = c.mvp(d)
    if m is None or (abs(m[3, 3] - 1.0) < 1e-6 and abs(m[3, 0]) < 1e-9): continue
    if not d['en']['depth']: continue
    pos = c.verts(d, 'pos')
    if pos is None or len(pos) == 0: continue
    p = pos[:, :3].astype(np.float32)
    M = m.astype(np.float32)
    P64 = p.astype(np.float64); M64 = m.astype(np.float64)
    c64 = P64 @ M64[:, :3].T + M64[:, 3]
    # float32, GPU order: ((x*m0 + y*m1) + z*m2) + m3 per output row
    def row32(r):
        a = p[:, 0] * M[r, 0]
        a = a + p[:, 1] * M[r, 1]
        a = a + p[:, 2] * M[r, 2]
        return a + M[r, 3]
    c32 = np.stack([row32(0), row32(1), row32(2), row32(3)], 1).astype(np.float64)
    w64 = c64[:, 3]
    ok = w64 > 0.5
    x64 = (c64[ok, 0] / w64[ok] * 0.5 + 0.5) * 1280; y64 = (c64[ok, 1] / w64[ok] * 0.5 + 0.5) * 720
    w32 = c32[ok, 3]
    x32 = (c32[ok, 0] / w32 * 0.5 + 0.5) * 1280; y32 = (c32[ok, 1] / w32 * 0.5 + 0.5) * 720
    rows.append(np.stack([w64[ok], np.hypot(x32 - x64, y32 - y64)], 1))
r = np.concatenate(rows)
print('vertices', len(r))
for lo, hi in ((0, 10), (10, 30), (30, 80), (80, 200), (200, 1e9)):
    s = (r[:, 0] >= lo) & (r[:, 0] < hi)
    if s.sum():
        print('w in [%g,%g): n %d, float32-vs-float64 shader evaluation: p50 %.4f p90 %.4f max %.3f px' % (lo, hi, s.sum(), *np.percentile(r[s, 1], [50, 90, 100])))
