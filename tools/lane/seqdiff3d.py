import json, os, sys, difflib, collections

# usage: seqdiff3d.py ORIG_SNAP_DIR PORT_DIR B0 PREFIX EV...   (3D draws = depth test enabled)


def draws(path):
    out = []
    for ln in open(path):
        try:
            r = json.loads(ln)
        except Exception:
            continue
        if r.get('k') != 'draw' or not r['en'].get('depth'):
            continue
        uc = r['uni'].get('uColor', {}).get('v')
        mvp = r['uni'].get('uMVPMatrix', r['uni'].get('uMvp', {})).get('v')
        geo = any(a.get('geo') for a in r['att'] if a.get('role') == 'pos')
        out.append(dict(count=r['count'], prog=r['prog'], uc=tuple(round(x, 3) for x in uc) if uc else None,
                        blend=r['blend'][1] if r['en']['blend'] else 0, dm=r['depth'][1], geo=geo, mvp=mvp))
    return out


orig_snap, port_dir, b0, prefix = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
for ev in [int(x) for x in sys.argv[5:]]:
    d = os.path.join(orig_snap, '%s_%d' % (prefix, ev))
    fs = sorted(x for x in os.listdir(d) if x.startswith('fr_'))
    O = draws(os.path.join(d, fs[-1]))
    pp = os.path.join(port_dir, 'fr_%d.jsonl' % (b0 + ev))
    P = draws(pp) if os.path.exists(pp) else []
    ko = [(x['count'], x['dm'], x['blend']) for x in O]
    kp = [(x['count'], x['dm'], x['blend']) for x in P]
    sm = difflib.SequenceMatcher(None, kp, ko, autojunk=False)
    missing = []
    for tag, i1, i2, j1, j2 in sm.get_opcodes():
        if tag in ('delete', 'replace'):
            missing += list(range(i1, i2))
    print('ev', ev, 'orig', len(O), 'port', len(P), 'orig geo draws', sum(1 for x in O if x['geo']), 'port-only idx', missing)
    print('   port seq with missing marked:', ' '.join(('[%d]' % kp[i][0]) if i in missing else str(kp[i][0]) for i in range(len(kp))))
