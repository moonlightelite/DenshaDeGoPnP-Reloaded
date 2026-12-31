import struct, os


def parse_alms(b):
    """Decode the ALMS header + direct mesh blocks like decodeAmsOkiBlock (ams_oki.h). Returns dict."""
    if len(b) < 40 or b[:4] != b'ALMS':
        return None
    ver, flags, matCount, texCount, blk = b[4], b[5], b[6], b[7], b[8]
    matWords = b[11]
    bounds = struct.unpack_from('<4f', b, 12)
    matOff = struct.unpack_from('<H', b, 12 + 16)[0]
    tidOff = struct.unpack_from('<H', b, 12 + 18)[0]
    tbl = struct.unpack_from('<H', b, 0x22)[0]
    texIds = []
    if texCount > 0 and tidOff > 0 and tidOff + 4 * texCount <= len(b):
        texIds = list(struct.unpack_from('<%dI' % texCount, b, tidOff))
    matStride = 8
    if ver >= 3:
        matStride = matWords * 4 if ver > 9 else matWords
    if matStride == 0:
        matStride = 8
    mats = []
    if matCount > 0 and matOff > 0:
        for mi in range(matCount):
            mo = matOff + mi * matStride
            if mo + 8 > len(b):
                break
            rec = b[mo:mo + matStride]
            mats.append({'color': tuple(rec[0:3]), 'flags3': rec[3], 'layer': rec[4],
                         'transparent': bool(rec[3] & 0x80), 'raw': rec.hex()})
    offs = []
    if 1 <= blk <= 16 and tbl + 4 * blk <= len(b):
        offs = list(struct.unpack_from('<%dI' % blk, b, tbl))
    scale = bounds[3] / 32768.0
    blocks = []
    for i, o in enumerate(offs):
        rec = (offs[i + 1] - o) if i + 1 < len(offs) else (len(b) - o)
        if o == 0 or rec < 0x50:
            continue
        sub = b[o:o + rec]
        if sub[:4] == b'ALMS':
            blocks.append({'nested': True})
            continue
        w0, w1 = struct.unpack_from('<II', sub, 0x30)
        tag0 = w0 >> 20
        voff = w0 & 0xfffff
        ioff = w1 & 0xfffff
        info = {'matIdx': sub[0], 'tag0': tag0, 'tag1': w1 >> 20, 'voff': voff, 'ioff': ioff, 'rec': rec}
        if tag0 == 0xd0 and voff and ioff > voff and ioff <= rec:
            nv = (ioff - voff) // 13
            idx = [struct.unpack_from('<H', sub, ioff + 2 * k)[0] for k in range((rec - ioff) // 2)]
            # stop at first out-of-range index like decodeAmsV10CarMesh
            good = []
            for v in idx:
                if v >= nv:
                    break
                good.append(v)
            tris = 0
            for t in range(0, len(good) - 2, 3):
                a, bb, c = good[t], good[t + 1], good[t + 2]
                if a == bb or bb == c or c == a:
                    continue
                tris += 1
            xs, ys, zs = [], [], []
            for v in range(nv):
                x, y, z = struct.unpack_from('<3h', sub, voff + 13 * v)
                xs.append(x); ys.append(y); zs.append(z)
            info.update({'nv': nv, 'nidx': len(good), 'tris': tris})
            if nv:
                def law(vals, off):
                    return [v / 4096.0 * 4096.0 * scale + off for v in vals] if scale > 0 else [v / 4096.0 for v in vals]
                X, Y, Z = law(xs, bounds[0]), law(ys, bounds[1]), law(zs, bounds[2])
                info['bbox'] = (min(X), max(X), min(Y), max(Y), min(Z), max(Z))
        blocks.append(info)
    return {'ver': ver, 'matCount': matCount, 'texIds': texIds, 'mats': mats, 'bounds': bounds, 'blocks': blocks,
            'nblk': blk}


def load_entry(entdir, eid):
    p = os.path.join(entdir, '%08x.bin' % eid)
    if not os.path.exists(p):
        return None
    return open(p, 'rb').read()
