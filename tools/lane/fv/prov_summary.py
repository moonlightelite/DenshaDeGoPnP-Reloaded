import json, sys, collections
d = json.load(open(sys.argv[1] + '/.pc_assets_report.json'))['provenance']
for c in ('aar.model', 'aar.section', 'aar.bg', 'aar.effect', 'ui.atx'):
    agg = collections.Counter(); det = collections.Counter(); n = 0
    for f, r in d['files'].items():
        if r.get('class') != c: continue
        n += 1
        for k, v in (r.get('entries') or {}).items(): agg[k] += v
        for k, v in (r.get('detail') or {}).items(): det[k] += v if isinstance(v, int) else 1
    print('%s: %d files; entries %s' % (c, n, dict(agg)))
    for k, v in det.most_common(12): print('     %6d  %s' % (v, k))
