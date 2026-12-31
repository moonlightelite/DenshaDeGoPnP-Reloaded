import os, re, sys
sys.path.insert(0, '/code/densha_de_go_reimplementation/.claude/worktrees/agent-a6016ad4bb03350c5/tools/pc_assets')
import sound_compare as S
import announce_timing as AT
run, tree, arm = sys.argv[1], sys.argv[2], sys.argv[3]
chimes = AT.parse_chimes('/code/densha_de_go_reimplementation/.claude/worktrees/agent-a6016ad4bb03350c5/src/sound/pcm_chime_tbl.h')
def dur(root, code):
    if code in chimes:
        bell, f = chimes[code]
        if bell > 0:
            return bell / 60.0, 'chime %d frames' % bell
        p = os.path.join(root, f) if f else None
    else:
        p = os.path.join(root, 'Voice%04d.asn' % code)
    if p and os.path.exists(p):
        r = S.analyse(p)
        return r['actual'] / r['rate'], 'file'
    return None, 'missing'
cur = None
rows = []
for ln in open(os.path.join(run, 'pcm_poll.log')):
    m = re.match(r'([\d.]+) bgmend=(\d+) lastpcm=(\d+) gc=(\d+)', ln)
    if not m: continue
    t, b, c, g = float(m.group(1)), int(m.group(2)), int(m.group(3)), int(m.group(4))
    if b == 0 and cur is None: cur = (t, c, g)
    elif b == 1 and cur is not None:
        rows.append((cur[0], t - cur[0], cur[1], cur[2])); cur = None
print('%d PCM windows in %s' % (len(rows), run))
print('%7s %7s %5s  %-28s %9s %9s %8s' % ('t s', 'win s', 'code', 'file/chime', 'tree s', 'ARM s', 'win-tree'))
bad = 0
for t, w, c, g in rows:
    dt, kt = dur(tree, c); da, ka = dur(arm, c)
    diff = (w - dt) if dt is not None else None
    flag = ''
    if dt is None: flag = 'NO FILE'; bad += 1
    elif abs(diff) > 0.6: flag = '  <== window differs from the file by %.2f s' % diff
    print('%7.1f %7.2f %5d  %-28s %9s %9s %8s %s' % (t, w, c, kt, ('%.2f' % dt) if dt is not None else '-', ('%.2f' % da) if da is not None else '-', ('%+.2f' % diff) if diff is not None else '-', flag))
print('windows without a file:', bad)
