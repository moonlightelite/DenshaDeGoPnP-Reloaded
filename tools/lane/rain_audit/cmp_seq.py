import sys
sys.path.insert(0, '/code/densha_de_go_reimplementation/.claude/worktrees/agent-abbfd69f3f73475e3/tools')
import gldt_report as R
oc = R.load(sys.argv[1], int(sys.argv[2]))
ic = R.load(sys.argv[3], int(sys.argv[4]))
rain_o = [int(x) for x in sys.argv[5].split(',')]
rain_i = [int(x) for x in sys.argv[6].split(',')]

def seq(cap, wid=2048, hh=520):
    s = []
    for i, dr in enumerate(cap.draws):
        t0 = next((t for t in dr['tex'] if t['u'] == 0), None)
        if t0 and t0['w'] == wid and t0['h'] == hh:
            z = dr['uni'].get('uZOffset', {}).get('v', [0])[0]
            s.append((i, dr['count'], z))
    return s

so, si = seq(oc), seq(ic)
print('orig counts', ' '.join('%d%s' % (c, 'z' if z else '') for i, c, z in so))
print('impl counts', ' '.join('%d%s' % (c, 'z' if z else '') for i, c, z in si))
print('equal sequences:', [(c, bool(z)) for i, c, z in so] == [(c, bool(z)) for i, c, z in si])

def show(cap, idxs):
    for i in idxs:
        d = cap.draws[i]
        u = d['uni']
        print(i, d['call'], 'cnt', d['count'], 'blend', d.get('blend')[:2], 'depth', d.get('depth'), 'cull', d.get('cull'), 'en', {k: v for k, v in d['en'].items() if k in ('blend', 'depth', 'cull')},
              'uColor', [round(x, 4) for x in u['uColor']['v']] if 'uColor' in u else None, 'tex0', [(t['id'], t['w'], t['h'], t['ifmt'], t['min'], t['mag'], t['ws']) for t in d['tex'] if t['u'] == 0])

print('--- orig')
show(oc, rain_o)
print('--- impl')
show(ic, rain_i)
