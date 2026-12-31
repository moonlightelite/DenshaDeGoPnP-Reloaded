import csv, sys
# usage: tl.py TIMELINE EV_FROM EV_TO COLS...   (prints rows whose ev in range, only when any listed col changes unless --all)
path, a, b = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
cols = [c for c in sys.argv[4:] if c != '--all']
allrows = '--all' in sys.argv
rows = list(csv.DictReader(open(path)))
prev = None
print('L ev ' + ' '.join(cols))
for r in rows:
    try:
        ev = int(r['ev'])
    except Exception:
        continue
    if ev < a or ev > b:
        continue
    cur = tuple(r[c] for c in cols)
    if allrows or cur != prev:
        print(r['L'], ev, ' '.join(cur))
    prev = cur
