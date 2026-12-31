import re, sys
# pollview.py poll.log T0 T1 [fields]: the poll lines of t in [T0, T1], consecutive lines whose chosen fields are equal collapsed
p, t0, t1 = sys.argv[1], float(sys.argv[2]), float(sys.argv[3])
fields = sys.argv[4].split(',') if len(sys.argv) > 4 else ['secs', 'tmode', 'sched', 'sSave', 'mmm', 'gc', 'stn', 'st24', 'st28', 'life', 'score', 'w08', 'w0c', 'retr', 'w14', 'rrid', 'rrd', 'tk', 'timeInit', 'sMode']
prev = None
n = 0
for line in open(p):
    m = re.match(r'(\d+\.\d+) (.*)', line)
    if not m:
        continue
    t = float(m.group(1))
    if t < t0 or t > t1:
        continue
    kv = dict(x.split('=', 1) for x in m.group(2).split() if '=' in x)
    key = tuple(kv.get(f) for f in fields)
    if key != prev:
        print('%9.3f ' % t + ' '.join('%s=%s' % (f, kv.get(f)) for f in fields) + '  tcnt=%s rd=%s' % (kv.get('tcnt'), kv.get('rd')))
        prev = key
        n += 1
print('(%d changes)' % n)
