"""wld_fade_cmp.py ORIG_FR.jsonl PORT_FR.jsonl : the fade alpha of the original's direct world draws (uColor.a of the prog 7 / 16 / 17 draws with stride-13 int16 vertices, alpha < 1) against the port's `1 - uFadeOut` (float32)
or its `uFadeAlpha` uniform: how many of the port's distinct alphas are a bit-exact member of the original's set, and the ulp difference of the others (same camera on both sides: the sqa frame p2_252 and the matched port frame).
uFadeAlpha (2026-11-12) removed the 1 - (1 - a) round trip of the former uFadeOut convention."""
import sys, json
import numpy as np
orig = sys.argv[1]; port = sys.argv[2]
oa = []
for line in open(orig):
    r = json.loads(line)
    if r.get('k') != 'draw' or not r['en']['depth']:
        continue
    u = r['uni'].get('uColor')
    if u and r['prog'] in (7, 16, 17) and any(a.get('stride') == 13 for a in r['att'] if a.get('en')):
        oa.append(np.float32(u['v'][3]))
pa = []
for line in open(port):
    r = json.loads(line)
    if r.get('k') != 'draw' or not r['en']['depth']:
        continue
    f = r['uni'].get('uFadeOut')
    if f and f['v'][0] != 0:
        fa = r['uni'].get('uFadeAlpha')   # the exact alpha (2026-11-12); older captures only have uFadeOut = 1 - alpha
        pa.append(np.float32(fa['v'][0]) if fa else np.float32(np.float32(1.0) - np.float32(f['v'][0])))
oa = sorted(set(float(x) for x in oa if x < 1))
pa = sorted(set(float(x) for x in pa))
print("original direct-draw alphas (<1): %d distinct" % len(oa))
print("port 1 - uFadeOut: %d distinct" % len(pa))
oset = set(np.float32(x).view(np.uint32).item() for x in oa)
hit = [x for x in pa if np.float32(x).view(np.uint32).item() in oset]
print("port alphas that are a bit-exact member of the original's set: %d of %d" % (len(hit), len(pa)))
print("original:", [round(x, 6) for x in oa[:24]])
print("port    :", [round(x, 6) for x in pa[:24]])
print("non-exact port alphas: nearest original alpha and ulp difference")
for x in pa:
    if np.float32(x).view(np.uint32).item() in oset:
        continue
    j = min(oa, key=lambda y: abs(y - x))
    ulp = int(np.float32(x).view(np.int32)) - int(np.float32(j).view(np.int32))
    print("  port %.9g  nearest original %.9g  diff %+g  ulp %d" % (x, j, x - j, ulp))
