import json, os, sys, re, collections

# usage: seqsum3d.py ORIG_SNAP PORT_DIR B0 SHIFT PREFIX[,PREFIX...]
# per stop: the sequence of (index count, depth func, blend dst) of the 3D draws (depth test enabled), original vs port; prints per prefix how many stops are equal and the first unequal ones
orig_snap, port_dir, b0, shift = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
prefixes = sys.argv[5].split(',')


def draws(path):
    out = []
    for ln in open(path):
        try:
            r = json.loads(ln)
        except Exception:
            continue
        if r.get('k') != 'draw' or not r['en'].get('depth'):
            continue
        out.append((r['count'], r['depth'][1], r['blend'][1] if r['en']['blend'] else 0))
    return out


for pre in prefixes:
    pre = pre if pre.endswith('_') else pre + '_'
    tot = eq = miss = 0
    bad = []
    for d in sorted(os.listdir(orig_snap)):
        m = re.match(r'(.+_)(\d+)$', d)
        if not m or m.group(1) != pre:
            continue
        ev = int(m.group(2))
        fs = sorted(x for x in os.listdir(os.path.join(orig_snap, d)) if x.startswith('fr_'))
        pp = os.path.join(port_dir, 'fr_%d.jsonl' % (b0 + ev + shift))
        if not fs or not os.path.exists(pp):
            miss += 1
            continue
        O = draws(os.path.join(orig_snap, d, fs[-1]))
        P = draws(pp)
        tot += 1
        if O == P:
            eq += 1
        else:
            bad.append((ev, len(O), sum(c for c, _, _ in O), len(P), sum(c for c, _, _ in P)))
    print('%s stops %d equal %d unpaired %d  first unequal (ev, orig draws, orig idx, port draws, port idx): %s' % (pre, tot, eq, miss, bad[:4]))
