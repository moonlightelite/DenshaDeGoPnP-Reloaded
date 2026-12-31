"""Parser for props_gltrace draws.txt (see tools/props/props_gltrace.c)."""
import re, struct, os

LINE_RE = re.compile(
    r'^F(?P<frame>\d+) S(?P<seq>\d+) (?P<kind>[EA]) m(?P<mode>[0-9a-f]+) '
    r'(?:c(?P<count>\d+) t(?P<type>[0-9a-f]+)|f(?P<first>-?\d+) c(?P<acount>\d+))'
    r'(?P<idx> idx=\S+(?: min\d+ max\d+)?)? '
    r'P(?P<prog>\d+) tex=(?P<tex>.*?) bl(?P<bl>-?\d+) dp(?P<dp>-?\d+) cu(?P<cu>-?\d+) '
    r'bf(?P<bf>[0-9a-f]+/[0-9a-f]+) dm(?P<dm>\d+) cf(?P<cf>[0-9a-f]+) df(?P<df>[0-9a-f]+)'
    r'(?P<attrs>(?: a\d=\S+)+)(?P<vtx> vtx=\S+)?(?P<uni>(?: u\d+\([^)]*\)=\S+)*)\s*$')

ATTR_RE = re.compile(r' a(\d)=(on|off),sz(\d+),t([0-9a-f]+),n(\d+),s(-?\d+),p(\S+),b(\d+)(?:,c(\S+))?')
UNI_RE = re.compile(r' u(\d+)\(([^,)]*),(.)\)=(\S+)')
TEX_RE = re.compile(r'(\d+)\[(\?|(\d+)x(\d+) (\S+)(?: w([0-9a-f]+)/([0-9a-f]+) f([0-9a-f]+)/([0-9a-f]+))?)\]')


def hexf(s):
    return float.fromhex(s)


def parse_draws(path):
    draws = []
    with open(path) as f:
        for ln, line in enumerate(f):
            if line.startswith('#'):
                continue
            m = LINE_RE.match(line.rstrip('\n'))
            if not m:
                continue
            d = m.groupdict()
            rec = {
                'frame': int(d['frame']), 'seq': int(d['seq']), 'kind': d['kind'], 'mode': int(d['mode'], 16),
                'prog': int(d['prog']), 'bl': int(d['bl']), 'dp': int(d['dp']), 'cu': int(d['cu']),
                'bf': d['bf'], 'dm': int(d['dm']), 'cf': d['cf'], 'df': d['df'],
            }
            if d['kind'] == 'E':
                rec['count'] = int(d['count']); rec['type'] = int(d['type'], 16)
                im = re.match(r' idx=(\w+):(\d+) min(\d+) max(\d+)', d['idx'] or '')
                if im:
                    rec['idxhash'] = im.group(1); rec['idxbytes'] = int(im.group(2))
                    rec['minidx'] = int(im.group(3)); rec['maxidx'] = int(im.group(4))
            else:
                rec['first'] = int(d['first']); rec['count'] = int(d['acount'])
            texs = []
            for tm in TEX_RE.finditer(d['tex']):
                if tm.group(2) == '?':
                    texs.append((int(tm.group(1)), None))
                else:
                    smp = tuple(int(x, 16) if x else None for x in tm.groups()[5:9])
                    texs.append((int(tm.group(1)), (int(tm.group(3)), int(tm.group(4)), tm.group(5)) + smp))
            rec['tex'] = texs
            attrs = {}
            for am in ATTR_RE.finditer(d['attrs']):
                attrs[int(am.group(1))] = {'on': am.group(2) == 'on', 'size': int(am.group(3)), 'type': int(am.group(4), 16),
                                           'norm': int(am.group(5)), 'stride': int(am.group(6)), 'ptr': am.group(7),
                                           'buf': int(am.group(8)), 'const': am.group(9)}
            rec['attrs'] = attrs
            vm = re.match(r' vtx=(\w+):(\d+):s(\d+)', d['vtx'] or '')
            if vm:
                rec['vtxhash'] = vm.group(1); rec['vtxbytes'] = int(vm.group(2)); rec['vtxstride'] = int(vm.group(3))
            else:
                rec['vtxraw'] = (d['vtx'] or '').strip()
            uni = {}
            for um in UNI_RE.finditer(d['uni']):
                vals = [hexf(x) for x in um.group(4).split(',')]
                uni[um.group(2)] = (int(um.group(1)), um.group(3), vals)
            rec['uni'] = uni
            draws.append(rec)
    return draws


def load_tex(path):
    tex = {}
    with open(path) as f:
        for line in f:
            p = line.split()
            if len(p) < 7:
                continue
            tex[int(p[0])] = {'w': int(p[1]), 'h': int(p[2]), 'fmt': p[3], 'type': p[4], 'cmp': p[5], 'tok': p[6]}
    return tex
