#!/usr/bin/env python3
"""Reader for the glxtrace_dd draw dumps (draw_<seq>.bin): client-array draws with index + vertex data.

Header (little endian u32): magic 'DGDR', seq, prog, mode, count, type, stride, maxIdx, nattr, minPtr
then nattr x (idx, size, type, norm, stride, offset), then idxBytes, vtxBytes, idx data, vtx data.
"""
import struct, os, sys, glob
import numpy as np

GL_BYTE, GL_UBYTE, GL_SHORT, GL_USHORT, GL_FLOAT = 0x1400, 0x1401, 0x1402, 0x1403, 0x1406
_DT = {GL_BYTE: np.int8, GL_UBYTE: np.uint8, GL_SHORT: np.int16, GL_USHORT: np.uint16, GL_FLOAT: np.float32}


def read_draw(path):
    with open(path, 'rb') as f:
        raw = f.read()
    h = struct.unpack_from('<10I', raw, 0)
    assert h[0] == 0x52444744, 'bad magic'
    seq, prog, mode, count, itype, stride, maxi, nat, minp = h[1:10]
    off = 40
    attrs = []
    for i in range(nat):
        a = struct.unpack_from('<6I', raw, off)
        off += 24
        attrs.append(dict(idx=a[0], size=a[1], type=a[2], norm=a[3], stride=a[4], offset=a[5]))
    idxb, vtxb = struct.unpack_from('<2I', raw, off)
    off += 8
    idx = np.frombuffer(raw, dtype=np.uint16 if itype == GL_USHORT else np.uint32, count=count, offset=off)
    off += idxb
    vtx = raw[off:off + vtxb]
    return dict(seq=seq, prog=prog, mode=mode, count=count, itype=itype, stride=stride, maxIdx=maxi,
                attrs=attrs, idx=idx, vtx=vtx, minptr=minp)


def attr_array(d, idxattr):
    """Return an (nverts, size) numpy array (raw values, not normalized) of attribute idxattr."""
    a = [x for x in d['attrs'] if x['idx'] == idxattr]
    if not a:
        return None
    a = a[0]
    dt = np.dtype(_DT[a['type']])
    n = d['maxIdx'] + 1
    out = np.zeros((n, a['size']), dtype=dt)
    vtx = d['vtx']
    stride = a['stride'] if a['stride'] else a['size'] * dt.itemsize
    for i in range(n):
        o = a['offset'] + i * stride
        if o + a['size'] * dt.itemsize > len(vtx):
            out = out[:i]
            break
        out[i] = np.frombuffer(vtx, dtype=dt, count=a['size'], offset=o)
    return out


def attr_array_fast(d, idxattr):
    a = [x for x in d['attrs'] if x['idx'] == idxattr]
    if not a:
        return None
    a = a[0]
    dt = np.dtype(_DT[a['type']])
    n = d['maxIdx'] + 1
    stride = a['stride'] if a['stride'] else a['size'] * dt.itemsize
    buf = np.frombuffer(d['vtx'], dtype=np.uint8)
    # gather rows
    rows = np.arange(n) * stride + a['offset']
    need = a['size'] * dt.itemsize
    ok = rows + need <= len(buf)
    rows = rows[ok]
    gather = buf[rows[:, None] + np.arange(need)[None, :]]
    return np.ascontiguousarray(gather).view(dt).reshape(len(rows), a['size'])


def load_dir(dirpath):
    out = {}
    for p in sorted(glob.glob(os.path.join(dirpath, 'draw_*.bin'))):
        try:
            d = read_draw(p)
        except Exception as e:  # noqa
            print('bad', p, e)
            continue
        out[d['seq']] = d
    return out


if __name__ == '__main__':
    ds = load_dir(sys.argv[1])
    print(len(ds), 'dumped draws')
    for seq, d in list(ds.items())[:10]:
        print(seq, 'prog', d['prog'], 'count', d['count'], 'stride', d['stride'], 'nverts', d['maxIdx'] + 1,
              [(a['idx'], a['size'], hex(a['type']), a['stride'], a['offset']) for a in d['attrs']])
