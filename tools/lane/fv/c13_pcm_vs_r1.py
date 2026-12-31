import sys, re
sys.path.insert(0, '/code/densha_de_go_reimplementation/.claude/worktrees/agent-a6016ad4bb03350c5/tools/pc_assets')
import orig_run_compare as O
fvp = O.pcm_windows(sys.argv[1])
r1 = []
for ln in open('/code/lane_wt/shimaudit/runs/r1/pcm_windows.txt'):
    p = ln.split()
    if len(p) >= 4 and re.fullmatch(r'[0-9a-f]+', p[0]) and p[2].isdigit():
        r1.append((int(p[1]), float(p[3])))
print('r1 (ARM Data, unpatched original, hold r1): %d plays; pack-tree run: %d windows' % (len(r1), len(fvp)))
# match by code, in order
used = [False] * len(fvp)
print('%5s %9s %9s %8s' % ('code', 'r1 wall s', 'pack s', 'diff'))
n = 0
sd = 0.0
for code, w in r1[:40]:
    for i, (t, l, c, g) in enumerate(fvp):
        if not used[i] and c == code:
            used[i] = True
            n += 1
            sd += abs(l - w)
            print('%5d %9.2f %9.2f %+8.2f' % (code, w, l, l - w))
            break
print('matched %d plays; mean |diff| %.2f s' % (n, sd / max(1, n)))
