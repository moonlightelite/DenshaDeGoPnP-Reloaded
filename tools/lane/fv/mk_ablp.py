"""Ablation by verdict: the pack tree's scenery model archives with the ARM entry for every .ams entry whose models_verify verdict (PC vs ARM) is in WANT (default: geometry = the report's pc-approximate)."""
import os, sys, time, collections, multiprocessing
sys.path.insert(0, '/code/densha_de_go_reimplementation/.claude/worktrees/agent-a6016ad4bb03350c5/tools/pc_assets')
from aar import libaar, models_verify as V
ARM, TREE, OUT = '/code/dgtyp3zzzz.tar/Data', sys.argv[1], sys.argv[2]
WANT = set(sys.argv[3].split(',')) if len(sys.argv) > 3 else {'geometry'}
ARCH = sys.argv[4].split(',') if len(sys.argv) > 4 else ['ChuoModel.aar', 'OsakaModel.aar', 'TokaidoModel.aar', 'YamanoteAModel.aar', 'YamanoteBModel.aar']


def work(a):
    name, eid, pd, ad = a
    try:
        return name, eid, V.compare_models(pd, ad)['verdict']
    except Exception:
        return name, eid, 'error'


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    cnt = collections.Counter()
    for name in ARCH:
        a = libaar.parse_aar(open(os.path.join(ARM, name), 'rb').read())
        t = libaar.parse_aar(open(os.path.join(TREE, name), 'rb').read())
        tm = {e.id: e for e in t.entries}
        jobs = []
        for e in a.entries:
            if not e.name.endswith('.ams'):
                continue
            te = tm.get(e.id)
            if te is None or te.data == e.data:
                continue
            jobs.append((name, e.id, te.data, e.data))
        t0 = time.time()
        with multiprocessing.Pool(3) as p:
            res = p.map(work, jobs, chunksize=64)
        verd = {r[1]: r[2] for r in res}
        cnt.update(verd.values())
        n = 0
        for i, e in enumerate(t.entries):
            if verd.get(e.id) in WANT:
                t.entries[i] = a.by_id(e.id)
                n += 1
        open(os.path.join(OUT, name), 'wb').write(libaar.build_aar(t))
        print(name, 'differing ams entries', len(jobs), dict(collections.Counter(verd.values())), 'replaced', n, '%.0f s' % (time.time() - t0), flush=True)
    print('verdict counts of the differing entries:', dict(cnt))
