import sys
sys.path.insert(0, '/code/lane_wt/lmp/py')
M = (1 << 64) - 1
def fast64(b):
    n = len(b)
    h = (0x9E3779B97F4A7C15 ^ n) & M
    i = 0
    while i + 8 <= n:
        w = int.from_bytes(b[i:i + 8], 'little')
        h = ((h ^ w) * 0xFF51AFD7ED558CCD) & M
        h ^= h >> 32
        i += 8
    t = 0
    k = 0
    while i + k < n:
        t |= b[i + k] << (8 * k)
        k += 1
    h = ((h ^ t) * 0xC4CEB9FE1A85EC53) & M
    h ^= h >> 29
    return h
d = open(sys.argv[1], 'rb').read()
want = int(sys.argv[2], 16)
for plane, off in (('colour', 0x38), ('alpha', 0x2038)):
    blk = d[off:off + 8192]
    print(plane, hex(fast64(blk)))
    # block rows: 128/4 = 32 blocks per row, 8 bytes per block => 256 bytes per block row; flip vertically
    rows = [blk[i * 256:(i + 1) * 256] for i in range(32)]
    fl = b''.join(rows[::-1])
    print(plane, 'flipped', hex(fast64(fl)))
    # also with each block's bytes untouched; try ETC1 blocks 4x4 transposed? skip
print('want', hex(want))
