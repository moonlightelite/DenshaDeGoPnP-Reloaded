import csv, glob, os, re
rows = []
for h in ('y01', 'y06', 'c13', 't44', 'o32'):
    p = '/code/pc_assets/fv_work/cmp/%s_ARM_PACK.csv' % h
    if not os.path.exists(p):
        continue
    R = list(csv.DictReader(open(p)))
    mae = [float(r['mae']) for r in R]
    print('%-4s frames %2d  MAE mean %.3f  max %.3f  min %.3f  identical %d   above 0.5: %d   gc/states seen: %s' % (
        h, len(R), sum(mae) / len(mae), max(mae), min(mae), sum(1 for r in R if r['identical'] == 'True'), sum(1 for m in mae if m > 0.5),
        sorted({'gc%s/mmm%s' % (r['gc'], r['mmm']) for r in R})))
