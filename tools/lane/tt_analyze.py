import re, struct, sys, collections
# tt_analyze.py POLL_LOG [N0 N1] : the title -> TOP capture (orig_submenu_capture.sh MODE title): per stop tt_N the title record, the BgPic slots,
# the fade colour and the active sprite pool records
log = sys.argv[1]
n0 = int(sys.argv[2]) if len(sys.argv) > 2 else 0
n1 = int(sys.argv[3]) if len(sys.argv) > 3 else 10 ** 9

vm = collections.defaultdict(dict)
pool = collections.defaultdict(dict)
poolv = {}
for ln in open(log, errors='replace'):
    m = re.match(r'\s*[\d.]+ VMEM tt_(\d+) (\S+) (\S+) ([0-9a-f]+)', ln)
    if m:
        vm[int(m.group(1))][m.group(2)] = bytes.fromhex(m.group(4))
        continue
    m = re.match(r'\s*[\d.]+ POOL tt_(\d+) (\d+) (\S+) ([0-9a-f]+)', ln)
    if m:
        pool[int(m.group(1))][int(m.group(2))] = (int(m.group(3), 16), bytes.fromhex(m.group(4)))
        continue
    m = re.match(r'\s*[\d.]+ POOLV tt_(\d+) (.*)', ln)
    if m:
        poolv[int(m.group(1))] = m.group(2)

def w(b, off):
    return struct.unpack_from('<I', b, off)[0]

def sw(b, off):
    return struct.unpack_from('<i', b, off)[0]

def fl(b, off):
    return struct.unpack_from('<f', b, off)[0]

prev_pool = None
for n in sorted(vm):
    if n < n0 or n > n1:
        continue
    d = vm[n]
    tm = d.get('tmrec', b'\0' * 0x48)
    bg = d.get('bgslots', b'\0' * 0x170)
    col = d.get('bgcol', b'\0' * 0x24)
    print('tt_%d tm=%d S=%d cnt=%d S3=%d done=%d | fadeen=%d col=(%d,%d,%d) tgt=(%d,%d,%d,%d)' % (
        n, w(tm, 0), w(tm, 8), w(tm, 0xc), w(tm, 0x10), w(tm, 0x14), w(col, 0x1c), w(col, 0x10), w(col, 0x14), w(col, 0x18), w(col, 0), w(col, 4), w(col, 8), w(col, 0xc)))
    for s in range(2):
        b = bg[s * 0xb8:(s + 1) * 0xb8]
        print('   slot%d entry=%x state=%d state2=%d cnt=%d spr=%x pstate=%d pcnt=%d pspr=%x pic=%d req=%d' % (
            s, w(b, 0), w(b, 4), w(b, 8), w(b, 0xc), w(b, 0x30), w(b, 0x54), w(b, 0x5c), w(b, 0x80), w(b, 0xa0), w(b, 0xa4)))
    cur = {}
    for i, (a, rec) in sorted(pool.get(n, {}).items()):
        cur[i] = rec
    chg = []
    for i, rec in sorted(cur.items()):
        if prev_pool is None or prev_pool.get(i) != rec:
            col0 = w(rec, 0x30)
            chg.append('      #%d @%x depth=%d flags=%x pos=(%d,%d) size=(%d,%d) col=%08x/%08x/%08x/%08x tex=%x scale=(%d,%d) rot=%d' % (
                i, pool[n][i][0], sw(rec, 8), w(rec, 0xc), sw(rec, 0x18), sw(rec, 0x1c), sw(rec, 0x20), sw(rec, 0x24),
                w(rec, 0x30), w(rec, 0x38), w(rec, 0x40), w(rec, 0x48), w(rec, 0x50), sw(rec, 0x5c), sw(rec, 0x60), sw(rec, 0x64)))
    gone = [i for i in (prev_pool or {}) if i not in cur]
    print('   pool: %d active, %d changed, gone %s' % (len(cur), len(chg), gone))
    for c in chg[:40]:
        print(c)
    prev_pool = cur
