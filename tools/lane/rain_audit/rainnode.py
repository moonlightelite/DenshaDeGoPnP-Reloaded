import sys
sys.path.insert(0, '/code/densha_de_go_reimplementation/.claude/worktrees/agent-abbfd69f3f73475e3/tools')
import numpy as np
import gldt_report as R
np.set_printoptions(precision=5, suppress=True, linewidth=200)
d = sys.argv[1]
frames = [int(x) for x in sys.argv[2:] if not x.startswith('--')]
# ALMS 0x530000 L law: scale = extent*(1/32767)*? (0x38000100), offset = bounds
b = np.array([-0.433303, -0.00458279, 0.130311, 4.08119], dtype=np.float64)
s = b[3] * np.float32(np.frombuffer(np.uint32(0x38000100).tobytes(), dtype=np.float32)[0])
print('scale', s, 'extent/32767', b[3] / 32767)
L = np.diag([s, s, s, 1.0])
L[:3, 3] = b[:3]
for fr in frames:
    cap = R.load(d, fr)
    W = None
    for i, dr in enumerate(cap.draws):
        a = cap.attr(dr, 'pos')
        if a and a['type'] == 5126 and a['stride'] == 20 and dr['prog'] in (7, 16):
            m = dr['uni'].get('uMVPMatrix', {}).get('v')
            W = np.array(m, dtype=np.float64).reshape(4, 4).T
            break
    Winv = np.linalg.inv(W)
    print('frame', fr)
    for i, dr in enumerate(cap.draws):
        t0 = next((t for t in dr['tex'] if t['u'] == 0), None)
        if not t0 or t0['w'] != 128 or t0['h'] != 128 or dr['count'] != 600:
            continue
        U = np.array(dr['uni']['uMVPMatrix']['v'], dtype=np.float64).reshape(4, 4).T
        A = Winv @ U
        M = A @ np.linalg.inv(L)
        a = dr['uni']['uColor']['v'][3]
        print(i, 'alpha %.4f' % a, 'pos', M[:3, 3], 'cols', np.linalg.norm(M[:3, 0]), np.linalg.norm(M[:3, 1]), np.linalg.norm(M[:3, 2]))
        if '--rot' in sys.argv:
            print(M[:3, :3])
