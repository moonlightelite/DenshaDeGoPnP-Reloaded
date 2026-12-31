"""Minimal ALAR v2 reader for the tests of module C (the full container library is aar.libaar of module A).

read_entries(path) -> [(entry id, entry name, plain resource bytes)], the ALLZ wrapping of the archive and of
the entries undone through allz.decompress.
"""

import struct

import allz


def read_entries(path):
    with open(path, 'rb') as f:
        d = f.read()
    if d[:4] == b'ALLZ':
        d = allz.decompress(d)
    assert d[:4] == b'ALAR' and d[4] == 2
    n = struct.unpack_from('<H', d, 6)[0]
    out = []
    for i in range(n):
        eid, off, size, rf = struct.unpack_from('<IIII', d, 16 + 16 * i)
        name = ''
        if rf & 0x80000000:
            e = d.index(b'\0', off - 0x22)
            name = d[off - 0x22:e].decode('latin1')
        data = d[off:off + size]
        if data[:4] == b'ALLZ':
            data = allz.decompress(data)
        out.append((eid, name, data))
    return out
