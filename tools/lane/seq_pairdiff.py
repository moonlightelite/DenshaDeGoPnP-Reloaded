# seq_pairdiff.py ORIGRUN PORT_CONSOLE C [maxlines]: the stops where the state words of the original (stops.jsonl) and the port ([start] lines) disagree, with seq_pair.py's constant offset C (port f = original logic frame + C).
"""pairdiff.py ORIGRUN CONSOLE C [maxlines]: list stops where the state words of orig and port disagree (seq_pair mapping, f = frame + C)."""
import json, re, sys
orig, con, c = sys.argv[1], sys.argv[2], int(sys.argv[3])
mx = int(sys.argv[4]) if len(sys.argv) > 4 else 40
KV = re.compile(r"(\w+)=(\S+)")
port = {}
for ln in open(con, errors='replace'):
    if ln.lstrip().split(' ', 1)[-1].startswith('[start]') or '[start]' in ln[:20]:
        d = dict(KV.findall(ln))
        if 'f' in d: port[int(d['f'])] = d
MAP = [("w_sMode", "sMode"), ("w_sCnt", "sCnt"), ("w_sWait", "sWait"), ("w_sDoor", "sDoor"), ("w_secs", "clk"), ("w_tcnt", "tcnt"), ("w_mmm", "mmm")]
n = 0
for ln in open(orig + '/stops.jsonl'):
    r = json.loads(ln)
    f = int(r['frame']) + c
    p = port.get(f)
    if not p: continue
    bad = [(pw, r[ow], p[pw]) for ow, pw in MAP if str(r[ow]) != str(p[pw])]
    if bad:
        print(r['tag'], 'f', f, bad)
        n += 1
        if n >= mx: break
