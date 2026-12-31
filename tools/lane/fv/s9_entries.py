"""List the ARM scenery entries with blocks of a stride other than 13 (untextured / flare kinds) and what the pack tree holds for them."""
import os, sys
sys.path.insert(0, '/code/densha_de_go_reimplementation/.claude/worktrees/agent-a6016ad4bb03350c5/tools/pc_assets')
from aar import libaar, libalms
ARM = '/code/dgtyp3zzzz.tar/Data'
TREE = sys.argv[1]
tot = same = 0
out = []
for name in sorted(f for f in os.listdir(ARM) if f.endswith('Model.aar')) + ['Effect.aar'] + sorted(f for f in os.listdir(ARM) if f.endswith('.aar') and f[:3] in ('Yam', 'Chu', 'Osa', 'Tok') and 'Tex' not in f and 'Model' not in f):
    a = libaar.parse_aar(open(os.path.join(ARM, name), 'rb').read())
    t = libaar.parse_aar(open(os.path.join(TREE, name), 'rb').read())
    tm = {e.id: e for e in t.entries}
    for e in a.entries:
        if not e.name.endswith('.ams'):
            continue
        try:
            m = libalms.parse_alms(e.data)
        except Exception:
            continue
        strides = sorted({b.stride() for b in m.blocks})
        if any(s != 13 for s in strides):
            te = tm.get(e.id)
            tot += 1
            ident = te is not None and te.data == e.data
            same += ident
            out.append((name, e.name, strides, 'IDENT' if ident else ('absent' if te is None else 'differs')))
print('ARM ams entries with a non-stride-13 block: %d; identical in the tree: %d' % (tot, same))
import collections
print(collections.Counter((o[0], o[3]) for o in out))
for o in out:
    if o[3]!='IDENT': print(o)
