import re, sys, collections
def load(p):
    ev = []
    errs = []
    for ln in open(p, errors='replace'):
        m = re.search(r'\[audio\] t=([\d.]+) f=(\d+) play v=(\d+) file=(\S+) gain=(\S+) loop=(\d) dur=([\d.]+)', ln)
        if m:
            ev.append((int(m.group(2)), m.group(4), float(m.group(7)), int(m.group(6))))
        elif re.search(r'alerror|cannot|fail|not found|missing', ln, re.I) and 'Mode: undead' not in ln and '[nat' not in ln:
            errs.append(ln.strip()[:150])
    return ev, errs
a, ea = load(sys.argv[1])
b, eb = load(sys.argv[2])
print('play events: ARM %d, PACK %d; error-like lines: ARM %d, PACK %d' % (len(a), len(b), len(ea), len(eb)))
for e in (ea[:3] + eb[:3]): print('   ', e)
fa = collections.OrderedDict(); fb = collections.OrderedDict()
for f, n, d, l in a: fa.setdefault(n, d)
for f, n, d, l in b: fb.setdefault(n, d)
common = [n for n in fa if n in fb]
print('distinct files played: ARM %d, PACK %d, both %d; only ARM %s; only PACK %s' % (len(fa), len(fb), len(common), [n for n in fa if n not in fb][:6], [n for n in fb if n not in fa][:6]))
diffs = [(n, fa[n], fb[n]) for n in common if abs(fa[n] - fb[n]) > 0.017]
print('files whose decoded duration differs by more than 1/60 s: %d' % len(diffs))
for n, x, y in diffs[:12]: print('   %-20s ARM %.3f s  PACK %.3f s (%+.3f)' % (n, x, y, y - x))
same_order = [n for _, n, _, _ in a] == [n for _, n, _, _ in b]
print('sequence of played files identical:', same_order)
