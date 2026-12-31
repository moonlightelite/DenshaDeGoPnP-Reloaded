import json, sys
a = json.load(open(sys.argv[1] + '/.pc_assets_report.json'))
b = json.load(open(sys.argv[2] + '/.pc_assets_report.json'))
fa, fb = a['provenance']['files'], b['provenance']['files']
print('provenance files: A %d, B %d' % (len(fa), len(fb)))
diff = [k for k in sorted(set(fa) | set(fb)) if fa.get(k) != fb.get(k)]
print('records differing: %d' % len(diff))
for k in diff[:10]:
    x, y = fa.get(k), fb.get(k)
    ks = [q for q in set(x or {}) | set(y or {}) if (x or {}).get(q) != (y or {}).get(q)]
    print('  ', k, ks)
print('by_class equal:', a['provenance']['by_class'] == b['provenance']['by_class'])
print('config A', a['provenance']['config'])
print('config B', b['provenance']['config'])
print('coverage files status equal:', a['files'] == b['files'])
print('classes equal:', a['classes'] == b['classes'])
