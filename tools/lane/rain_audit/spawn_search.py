import sys, struct, itertools
sys.path.insert(0, '/code/densha_de_go_reimplementation/.claude/worktrees/agent-abbfd69f3f73475e3/tools')
import numpy as np
import gldt_report as R

def b2f(u):
    return struct.unpack('<f', struct.pack('<I', u))[0]

line = open('/code/lane_wt/trn/impl/o32x/tkc.txt').readline().split()
vp = np.array([b2f(int(x, 16)) for x in line[14:30]], dtype=np.float64).reshape(4, 4)
# eye in the relative frame: clip x = clip y = clip w = 0
Arows = vp[[0, 1, 3], :3]
bvec = -vp[[0, 1, 3], 3]
eye = np.linalg.solve(Arows, bvec)
print('eye (relative frame)', eye)
# rotation of the camera: forward from w row
fwd = vp[3, :3] / np.linalg.norm(vp[3, :3])
print('forward', fwd)
# the window view matrix rows (PS2 sceVu0CameraMatrix with up=(0,-1,0)): rows (-right, up_cam, forward) -- reproduce with plain numpy
up = np.array([0.0, -1.0, 0.0])
right = np.cross(fwd, up); right /= np.linalg.norm(right)      # forward x up as in the port's sceVu0CameraMatrix (param roles swapped)
print('right-ish', right)
# C rows: we only need C * v for v = R*(0,0,d): C = view rotation (3x3 from sceVu0CameraMatrix)
# port sceVu0CameraMatrix(dst, eye, up_param=forward, forward_param=up): right = cross(forward_param, up_param) = cross(up, fwd)
r = np.cross(up, fwd); r /= np.linalg.norm(r)
col0 = r
col2 = fwd
col1 = np.cross(col2, col0)
Rm = np.stack([col0, col1, col2], axis=1)   # dst before inverse: columns (right, fwd-ish..)
# inverse (transpose of rotation): view = Rm^T
C = Rm.T
print('C rows'); print(C)
data = {
    'rain': [(4.60046845, -3.3549994, 0.49066306), (4.78379983, -2.92000183, 4.14551834), (5.23420025, 6.73600117, 1.68520051)],
    'fog': [(8.01886447, -9.26799168, 14.90810865), (15.98641049, -4.11500747, -1.07557253), (7.98267545, -12.44471519, 8.6832281), (9.39093109, 15.87799889, 0.60431107), (12.35930778, 8.99999847, 7.341617), (14.01476288, -8.17497924, -2.61850803)],
}
def roty(a):
    c, s = np.cos(a), np.sin(a)
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])
for kind, lst in data.items():
    maxrot = 22 if kind == 'rain' else 37
    dmin, dmax, dstep = (5.5, 8.5, 0.01) if kind == 'rain' else (10.0, 20.0, 0.01)
    for (x, y, z) in lst:
        best = None
        for sgn in (1, -1):
            for ri in range(0, maxrot + 1):
                a = ri * sgn * 0.017453292
                for di in range(0, 300 if kind == 'rain' else 1000):
                    d = di * 0.01 + (5.5 if kind == 'rain' else 10.0)
                    p = eye + C @ (roty(a) @ np.array([0, 0, d]))
                    err = abs(p[0] - x) + abs(p[2] - z)
                    if best is None or err < best[0]:
                        best = (err, sgn * ri, di)
        print(kind, (x, z), 'best err %.5f rot %d dist int %d' % best)
