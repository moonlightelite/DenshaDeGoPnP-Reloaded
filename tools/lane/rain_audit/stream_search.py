import ctypes
libc = ctypes.CDLL('libc.so.6')
libc.srand(1)
N = 3000000
r = [libc.rand() for _ in range(N)]
print('first draws', r[:3], '(glibc seed 1: 1804289383, 846930886, 1681692777)')
objs = {'rain A (rot -15, d 37, f 145)': (15, 37, 145), 'rain B (rot 13, d 209, f 370)': (13, 209, 370), 'rain C (rot -6, d 129, f 94)': (6, 129, 94),
        'rain D (f 23)': (None, None, 23), 'rain E (f 113)': (None, None, 113)}
for name, (a, di, f) in objs.items():
    hits = []
    for k in range(N - 8):
        if r[k] % 5 != 0:
            continue
        # pattern with rand(2)
        if a is not None:
            if r[k + 2] % 23 == a and r[k + 3] % 300 == di and r[k + 6] % 500 == f:
                hits.append(('with rand(2)', k, r[k + 1] % 2))
            if r[k + 1] % 23 == a and r[k + 2] % 300 == di and r[k + 5] % 500 == f:
                hits.append(('no rand(2)', k, None))
        else:
            if r[k + 6] % 500 == f and r[k+2] % 23 < 23:
                pass
    print(name, hits[:6])
