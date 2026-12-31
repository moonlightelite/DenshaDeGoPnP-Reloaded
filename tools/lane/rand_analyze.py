#!/usr/bin/env python3
"""rand_analyze.py - summarise a rand.log of tools/lane/rand_log.c (the ORIGINAL's libc rand() calls) by call site.

    rand_analyze.py RAND_LOG [ELF] [--all]

Every line `R n rv sys tm tmc mgid subp f28 bgw bgc lr lr2 lr3 lr4 0` is resolved to the function that contains the return address (the ELF's FUNC
symbols, Thumb bit stripped; default /code/dgtyp3zzzz.tar/dgf, the shipped binary) and, for getRand 0x1b1c94 / getRandom 0x1b1ca8, to the caller of that
function (lr2). The report: the draw index range and the _SysCount / title state of the first and the last draw of every call-site run, so the
consumers of the stream (the menu photograph procAutoBgPic, initTitle, _putmenuopen0, ...) and their order are visible. --all prints one line per draw.
"""
import re
import subprocess
import sys

ELF = '/code/dgtyp3zzzz.tar/dgf'


def load_syms(elf):
    out = subprocess.run(['readelf', '-sW', elf], capture_output=True, text=True).stdout
    syms = []
    for line in out.splitlines():
        p = line.split()
        if len(p) >= 8 and p[3] == 'FUNC' and int(p[2]) > 0:
            syms.append((int(p[1], 16) & ~1, int(p[2]), p[7]))
    syms.sort()
    return syms


def demangle(names):
    try:
        out = subprocess.run(['c++filt'], input='\n'.join(names), capture_output=True, text=True).stdout.splitlines()
        return dict(zip(names, out))
    except Exception:
        return {n: n for n in names}


def seed1_positions(count=20000):
    """position of each value in glibc's seed-1 rand() sequence (TYPE_3 additive feedback generator, the port's list_open_proc.h GlibcRand)"""
    w = [0] * 34
    w[0] = 1
    for i in range(1, 31):
        v = (16807 * w[i - 1]) % 2147483647
        w[i] = v + 2147483647 if v < 0 else v
    for i in range(31, 34):
        w[i] = w[i - 31]
    ring = [x & 0xffffffff for x in w]
    pos = 0

    def raw():
        nonlocal pos
        v = (ring[(pos + 3) % 34] + ring[(pos + 31) % 34]) & 0xffffffff
        ring[pos] = v
        pos = (pos + 1) % 34
        return v

    for _ in range(310):
        raw()
    out = {}
    for i in range(count):
        out.setdefault(raw() >> 1, i)
    return out


def main(argv):
    flags = [a for a in argv if a.startswith('--')]
    args = [a for a in argv if not a.startswith('--')]
    log = args[0]
    elf = args[1] if len(args) > 1 else ELF
    syms = load_syms(elf)
    starts = [s[0] for s in syms]
    import bisect

    cache = {}

    def func(addr):
        if addr == 0:
            return '-'
        if addr in cache:
            return cache[addr]
        i = bisect.bisect_right(starts, addr & ~1) - 1
        name = '?'
        if i >= 0 and syms[i][0] <= (addr & ~1) < syms[i][0] + syms[i][1]:
            name = syms[i][2]
        cache[addr] = name
        return name

    rows = []
    for line in open(log, errors='replace'):
        p = line.split()
        if len(p) < 16 or p[0] not in ('R', 'S', 'M', 'T'):
            continue
        rows.append(dict(kind=p[0], n=int(p[1]), rv=int(p[2]), sys=int(p[3]), tm=int(p[4]), tmc=int(p[5]), mgid=p[6], subp=int(p[7]), f28=int(p[8]),
                         bgw=int(p[9]), bgc=int(p[10]), lr=int(p[11], 16), lr2=int(p[12], 16), lr3=int(p[13], 16), lr4=int(p[14], 16)))
    names = sorted({func(r[k]) for r in rows for k in ('lr', 'lr2', 'lr3')})
    dm = demangle(names)

    def site(r):
        f = func(r['lr'])
        if f in ('_Z7getRandi', '_Z9getRandomi'):
            return '%s <- %s' % (dm.get(f, f), dm.get(func(r['lr2']), func(r['lr2'])))
        return dm.get(f, f)

    spos = seed1_positions()
    for r in rows:
        r['pos'] = spos.get(r['rv'], -1)
    if '--all' in flags:
        for r in rows:
            print('%-4s n=%-4d pos=%-4d rv=%-11d mod4=%d sys=%-6d tm=%d tmc=%-4d mgid=%s subp=%-3d f28=%-3d %s' %
                  (r['kind'], r['n'], r['pos'], r['rv'], r['rv'] % 4, r['sys'], r['tm'], r['tmc'], r['mgid'], r['subp'], r['f28'], site(r)))
        return 0
    run = None
    out = []
    for r in rows:
        s = (r['kind'], site(r))
        if run and run[0] == s:
            run[2] = r
            run[3] += 1
        else:
            if run:
                out.append(run)
            run = [s, r, r, 1]
    if run:
        out.append(run)
    print('%d rand calls, %d runs' % (len(rows), len(out)))
    for s, a, b, cnt in out:
        print('n=%-4d..%-4d pos=%d..%d x%-3d sys=%d..%d tm=%d mgid=%s subp=%d  %s %s' %
              (a['n'], b['n'], a['pos'], b['pos'], cnt, a['sys'], b['sys'], a['tm'], a['mgid'], a['subp'], s[0], s[1]))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
