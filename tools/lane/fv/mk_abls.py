"""ABLS ablation: the pack tree's four archives with the 9 ARM entries that have untextured (non stride-13) blocks and differ taken from the ARM Data."""
import os, sys
sys.path.insert(0, '/code/densha_de_go_reimplementation/.claude/worktrees/agent-a6016ad4bb03350c5/tools/pc_assets')
from aar import libaar, libalms
ARM, TREE, OUT = '/code/dgtyp3zzzz.tar/Data', sys.argv[1], sys.argv[2]
os.makedirs(OUT, exist_ok=True)
n = 0
for name in ('ChuoModel.aar', 'YamanoteAModel.aar', 'YamanoteBModel.aar', 'Effect.aar'):
    araw = open(os.path.join(ARM, name), 'rb').read()
    traw = open(os.path.join(TREE, name), 'rb').read()
    a = libaar.parse_aar(araw); t = libaar.parse_aar(traw)
    am = {e.id: e for e in a.entries}
    cnt = 0
    for i, e in enumerate(t.entries):
        ae = am.get(e.id)
        if ae is None or not ae.name.endswith('.ams'): continue
        try: m = libalms.parse_alms(ae.data)
        except Exception: continue
        if any(b.stride() != 13 for b in m.blocks) and ae.data != e.data:
            t.entries[i] = ae   # the ARM entry, stored bytes verbatim
            cnt += 1
    out = libaar.build_aar(t)
    open(os.path.join(OUT, name), 'wb').write(out)
    n += cnt
    print(name, 'replaced', cnt, 'size', len(traw), '->', len(out))
print('replaced', n)
