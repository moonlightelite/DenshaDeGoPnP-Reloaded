import re, struct, collections, sys
# plates.py POLL_LOG PREFIX N0 N1 [DEPTH] [W] : the x / y of the row plate records (depth DEPTH, width W) per stop
log, prefix, n0, n1 = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
depth = int(sys.argv[5]) if len(sys.argv) > 5 else 3
width = int(sys.argv[6]) if len(sys.argv) > 6 else 288
pool = collections.defaultdict(dict)
rx = re.compile(r'\s*[\d.]+ POOL (' + prefix + r'\d+) (\d+) (\S+) ([0-9a-f]+)')
for ln in open(log, errors='replace'):
    m = rx.match(ln)
    if m:
        pool[m.group(1)][int(m.group(2))] = bytes.fromhex(m.group(4))
def w(b, o):
    return struct.unpack_from('<i', b, o)[0]
for n in range(n0, n1 + 1):
    P = pool.get('%s%d' % (prefix, n))
    if not P:
        continue
    pl = [(i, w(r, 0x18), w(r, 0x1c), struct.unpack_from('<I', r, 0x30)[0]) for i, r in sorted(P.items()) if w(r, 8) == depth and w(r, 0x20) == width]
    print('%s%d' % (prefix, n), ' '.join('#%d(%d,%d,%08x)' % p for p in pl[:6]))
