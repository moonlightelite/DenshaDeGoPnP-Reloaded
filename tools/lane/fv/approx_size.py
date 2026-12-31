import os, sys, lzma
sys.path.insert(0, '/code/densha_de_go_reimplementation/.claude/worktrees/agent-a6016ad4bb03350c5/tools/pc_assets')
from aar import libaar
ARM = '/code/dgtyp3zzzz.tar/Data'
OUT = sys.argv[1]   # ablp_files (the archives with the approximate entries replaced by ARM's)
tot = n = 0
raw = []
for name in ('ChuoModel.aar', 'OsakaModel.aar', 'TokaidoModel.aar', 'YamanoteAModel.aar', 'YamanoteBModel.aar'):
    a = libaar.parse_aar(open(os.path.join(ARM, name), 'rb').read())
    o = libaar.parse_aar(open(os.path.join(OUT, name), 'rb').read())
    t = libaar.parse_aar(open('/code/pc_assets/fv_work/tree_pack/' + name, 'rb').read())
    tm = {e.id: e for e in t.entries}
    for e in o.entries:
        te = tm.get(e.id)
        if te is not None and te.data != e.data:
            n += 1
            tot += len(e.data)
            raw.append(e.data)
blob = b''.join(raw)
print('entries replaced by the ARM entry:', n, 'raw bytes', tot, 'xz', len(lzma.compress(blob, preset=6)))
