#!/usr/bin/env python3
"""trace_frame.py TRACE DDDIR [--frame-from-end N] [--out frame.json]

Replay a glxtrace-format trace and list every draw of one frame (default: the last complete frame) with
program, bound textures (size + upload token), uniforms (decoded by name) and, where a draw dump exists
(glxtrace_dd.c: dd/draw_<seq>.bin, deduplicated by content), the decoded vertex data.
"""
import json
import os
import struct
import sys
from collections import defaultdict


def fl(h):
    return struct.unpack('<f', struct.pack('<I', int(h, 16)))[0]


def sampled_hash(b):
    h = 1469598103934665603
    n = len(b)
    M = (1 << 64) - 1
    for i in range(min(n, 64)):
        h ^= b[i]; h = (h * 1099511628211) & M
    start = n - 64 if n > 64 else 64
    for i in range(start, n):
        h ^= b[i]; h = (h * 1099511628211) & M
    step = n // 4096
    if step == 0:
        step = 1
    for i in range(0, n, step):
        h ^= b[i]; h = (h * 1099511628211) & M
    for i in range(4):
        h ^= (n >> (8 * i)) & 0xff; h = (h * 1099511628211) & M
    return h


def load_dd(dddir):
    """index token -> file; also parse lazily."""
    by_tok = defaultdict(list)
    for fn in os.listdir(dddir):
        if not fn.startswith('draw_'):
            continue
        p = os.path.join(dddir, fn)
        with open(p, 'rb') as f:
            hdr = f.read(40)
            magic, seq, prog, mode, count, typ, stride, maxi, nat, minp = struct.unpack('<10I', hdr)
            f.seek(40 + nat * 24)
            idxbytes, span = struct.unpack('<2I', f.read(8))
            idx = f.read(idxbytes)
        tok = '0x%x@s%016x' % (idxbytes, sampled_hash(idx))
        by_tok[tok].append((seq, minp, p))
    return by_tok


def parse_dd(path):
    d = open(path, 'rb').read()
    magic, seq, prog, mode, count, typ, stride, maxi, nat, minp = struct.unpack_from('<10I', d, 0)
    o = 40
    attrs = []
    for _ in range(nat):
        a = struct.unpack_from('<6I', d, o); o += 24
        attrs.append(dict(idx=a[0], size=a[1], type=a[2], norm=a[3], stride=a[4], off=a[5]))
    idxbytes, span = struct.unpack_from('<2I', d, o); o += 8
    idx = d[o:o + idxbytes]; o += idxbytes
    vdata = d[o:o + span]
    return dict(seq=seq, prog=prog, mode=mode, count=count, type=typ, stride=stride, maxi=maxi, attrs=attrs,
                idx=idx, vdata=vdata)


def main():
    trace, dddir = sys.argv[1], sys.argv[2]
    frame_from_end = 1
    out = None
    a = sys.argv[3:]
    i = 0
    while i < len(a):
        if a[i] == '--frame-from-end':
            frame_from_end = int(a[i + 1]); i += 2
        elif a[i] == '--out':
            out = a[i + 1]; i += 2
        else:
            i += 1
    dd = load_dd(dddir)
    print('dd draws indexed by token:', len(dd), file=sys.stderr)

    # pass 1: find swap line numbers
    swaps = []
    with open(trace) as f:
        for ln, line in enumerate(f, 1):
            if ' eglSwapBuffers' in line[:40]:
                swaps.append(ln)
    # frame k: lines (swaps[-k-1], swaps[-k]]
    end = swaps[-frame_from_end]
    start = swaps[-frame_from_end - 1]
    print('frame lines %d..%d' % (start + 1, end), file=sys.stderr)

    locname = {}
    prog = 0
    uni = defaultdict(dict)       # prog -> loc -> words
    unit = 0
    bound = {}
    tex = {}                      # name -> dict(w,h,token)
    attr = {}
    attr_en = defaultdict(bool)
    attrc = {}
    en = defaultdict(bool)
    st = dict(blend=(0x302, 0x303), cull=0x405, depthmask=1)
    draws = []
    with open(trace) as f:
        for ln, line in enumerate(f, 1):
            p = line.split()
            if len(p) < 2:
                continue
            name = p[1]
            args = p[2:]
            if name == 'glGetUniformLocation':
                pr = int(args[0], 16)
                loc = int(args[-1])
                if loc >= 0:
                    locname[(pr, loc)] = args[1]
            elif name == 'glUseProgram':
                prog = int(args[0], 16)
            elif name.startswith('glUniform'):
                loc = int(args[0], 16)
                words = args[1:]
                if name.endswith('v'):
                    # fv: loc count [transpose] words...
                    if name.startswith('glUniformMatrix'):
                        words = words[2:]
                    else:
                        words = words[1:]
                uni[prog][loc] = words
            elif name == 'glActiveTexture':
                unit = int(args[0], 16) - 0x84c0
            elif name == 'glBindTexture':
                if int(args[0], 16) == 0xde1:
                    bound[unit] = int(args[1], 16)
            elif name == 'glTexImage2D':
                n = bound.get(unit, 0)
                tex[n] = dict(w=int(args[3], 16), h=int(args[4], 16), token=args[8], comp=0)
            elif name == 'glCompressedTexImage2D':
                n = bound.get(unit, 0)
                tex[n] = dict(w=int(args[3], 16), h=int(args[4], 16), token=args[6], comp=1)
            elif name == 'glTexSubImage2D':
                n = bound.get(unit, 0)
                if n in tex:
                    tex[n] = dict(tex[n]); tex[n]['token'] = args[8] + '+sub'
            elif name == 'glVertexAttribPointer':
                attr[int(args[0], 16)] = dict(size=int(args[1], 16), type=int(args[2], 16), norm=int(args[3], 16),
                                              stride=int(args[4], 16), ptr=int(args[5].split('x')[-1], 16))
            elif name == 'glEnableVertexAttribArray':
                attr_en[int(args[0], 16)] = True
            elif name == 'glDisableVertexAttribArray':
                attr_en[int(args[0], 16)] = False
            elif name == 'glVertexAttrib4f':
                attrc[int(args[0], 16)] = [fl(x) for x in args[1:5]]
            elif name == 'glEnable':
                en[int(args[0], 16)] = True
            elif name == 'glDisable':
                en[int(args[0], 16)] = False
            elif name == 'glBlendFunc':
                st['blend'] = (int(args[0], 16), int(args[1], 16))
            elif name == 'glCullFace':
                st['cull'] = int(args[0], 16)
            elif name == 'glDepthMask':
                st['depthmask'] = int(args[0], 16)
            elif name in ('glDrawElements', 'glDrawArrays') and start < ln <= end:
                d = dict(seq=ln, call=name, prog=prog)
                if name == 'glDrawElements':
                    d['mode'] = int(args[0], 16); d['count'] = int(args[1], 16); d['itype'] = int(args[2], 16); d['itok'] = args[3]
                else:
                    d['mode'] = int(args[0], 16); d['first'] = int(args[1], 16); d['count'] = int(args[2], 16)
                d['tex'] = {u: dict(name=n, **tex.get(n, {})) for u, n in bound.items() if u < 4}
                un = {}
                for loc, words in uni[prog].items():
                    nm = locname.get((prog, loc), 'loc%d' % loc)
                    un[nm] = words
                d['uni'] = un
                d['attr'] = {k: dict(v, en=attr_en[k]) for k, v in attr.items()}
                d['attrc'] = dict(attrc)
                d['depth'] = en[0xb71]; d['blend'] = en[0xbe2]; d['cull'] = en[0xb44]
                d['blendfunc'] = st['blend']; d['cullmode'] = st['cull']; d['depthmask'] = st['depthmask']
                draws.append(d)
    # attach dd data
    nfound = 0
    for d in draws:
        tok = d.get('itok')
        if not tok or tok not in dd:
            continue
        # minimum enabled attribute pointer = the dump's anchor
        ptrs = [a['ptr'] for k, a in d['attr'].items() if a['en']]
        if not ptrs:
            continue
        mp = min(ptrs)
        cands = [c for c in dd[tok] if c[1] == mp and c[0] <= d['seq']]
        if not cands:
            cands = [c for c in dd[tok] if c[1] == mp]
        if cands:
            d['dd'] = max(cands)[2]; nfound += 1
    print('draws in frame: %d, with dd: %d' % (len(draws), nfound), file=sys.stderr)
    if out:
        json.dump(draws, open(out, 'w'), default=str)
    return draws


if __name__ == '__main__':
    main()
