import json, sys
# tkview.py tk.txt SECS_FROM [n]: the other-train slots' runState (first word of each slot record) of the first n logged sim frames from the first frame with secs == SECS_FROM
p, s0 = sys.argv[1], int(sys.argv[2])
n = int(sys.argv[3]) if len(sys.argv) > 3 else 40
started = False
shown = 0
prev = None
for line in open(p):
    try:
        j = json.loads(line)
    except Exception:
        continue
    if 'slots' not in j:
        continue
    if not started and j.get('secs') == s0 and j.get('mode') in (0, 1):
        started = True
    if not started:
        continue
    st = tuple(s[0] for s in j['slots'])
    key = (st, j.get('mode'))
    if key != prev:
        print('sf=%s secs=%s tcnt=%s mode=%s gc=%s runDist=%.1f stn=%s slots=%s' % (j['sf'], j['secs'], j['tcnt'], j['mode'], j['gc'], j['runDist'], j['stn'], st))
        prev = key
        shown += 1
        if shown >= n:
            break
