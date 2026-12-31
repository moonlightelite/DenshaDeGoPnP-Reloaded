#!/usr/bin/env python3
"""cov_exdecel.py PAIR.csv J0 N [EVERY]: the per-tick speed-increment difference (original - port, km/h) of a nat_pair.py --csv file from tick J0 on: where does one side decelerate more than the other.
A constant excess of 0.00092 km/h per tick = 1.70 kgf/t = TunnelRegist 0x1ba524 (coefficient 1 x 1.7): the tunnel flag was up in one build only (coverage census 2026-11-12, section 4.2)."""
import csv, sys
pair = sys.argv[1]; j0 = int(sys.argv[2]); n = int(sys.argv[3]); every = int(sys.argv[4]) if len(sys.argv) > 4 else 12
rows = list(csv.DictReader(open(pair)))
idx = {int(r['j']): i for i, r in enumerate(rows)}
i0 = idx[j0]
out = []
for k in range(i0, min(i0 + n, len(rows) - 1)):
    a = rows[k]; b = rows[k + 1]
    do = float(b['spd_o']) - float(a['spd_o'])
    di = float(b['spd_i']) - float(a['spd_i'])
    out.append((int(b['j']), float(b['run_o']), do - di, do, di, b['notch_o'], b['brake_o'], float(b['ds_o'])))
sel = out[:12] + out[12::every]
for o in sel:
    print(o[0], 'run %.2f' % o[1], 'excess(o-i) %.5f' % o[2], 'do %.5f di %.5f' % (o[3], o[4]), 'notch', o[5], 'brk', o[6], 'ds %.1f' % o[7])
