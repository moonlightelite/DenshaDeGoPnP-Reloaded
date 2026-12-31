import sys, os
from PIL import Image
import numpy as np
# cmp_shift.py ORIG_DIR PREFIX PORT_DIR SWAP0 N,N,N... SHIFTS(comma) [DIV]: MAE of the original stops PREFIX<n> against the port swaps SWAP0 + n + shift
orig, prefix, port, swap0 = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4])
ns = [int(x) for x in sys.argv[5].split(',')]
shifts = [int(x) for x in sys.argv[6].split(',')]
div = int(sys.argv[7]) if len(sys.argv) > 7 else 2
print('n     ' + ' '.join('s=%+d  ' % s for s in shifts))
tot = {s: [] for s in shifts}
for n in ns:
    fo = '%s/v_%s%d.png' % (orig, prefix, n)
    if not os.path.exists(fo):
        continue
    a = Image.open(fo).convert('RGB')
    if div > 1:
        a = a.reduce(div)
    row = []
    for s in shifts:
        fp = '%s/sw_%05d.ppm' % (port, swap0 + n + s)
        if not os.path.exists(fp):
            row.append('  -   ')
            continue
        b = Image.open(fp).convert('RGB')
        d = np.abs(np.asarray(a, dtype=np.int16) - np.asarray(b, dtype=np.int16)).mean()
        row.append('%5.2f ' % d)
        tot[s].append(d)
    print('%-5d %s' % (n, ' '.join(row)))
print('mean  ' + ' '.join('%5.2f ' % (sum(v) / len(v)) if v else '  -   ' for v in (tot[s] for s in shifts)))
