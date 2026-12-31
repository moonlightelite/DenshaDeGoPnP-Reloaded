"""The expected ARM 'Densha de GO! Plug & Play' Data tree, as fingerprints.

`arm_tree_manifest.tsv.gz` (next to this file) lists, for every file of the
reference ARM Data directory, its relative path, size, md5 and - for files that
are ALLZ-compressed - the ALLZ header parameters plus the size and md5 of the
decompressed content.  It holds NO asset bytes, only names and hashes.  It is
used to (a) know which files the ARM build expects, (b) decide whether a file is
stored ALLZ-compressed, (c) report whether a converted file is byte-identical
to the reference.
"""

import gzip
import os
import re

MANIFEST = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'arm_tree_manifest.tsv.gz')


class ArmEntry:
    __slots__ = ('path', 'size', 'md5', 'allz', 'params', 'raw_size', 'raw_md5', 'klass')

    def __init__(self, path, size, md5, allz, params, raw_size, raw_md5):
        self.path = path
        self.size = size
        self.md5 = md5
        self.allz = allz
        self.params = params          # 'version:b_len:b_dist:b_lit' or ''
        self.raw_size = raw_size
        self.raw_md5 = raw_md5
        self.klass = arm_class(path)


def arm_class(path):
    """Coverage class of an ARM Data relative path."""
    p = path.replace('\\', '/')
    if p.startswith('cddata/'):
        parts = p.split('/')
        if len(parts) > 2:
            if re.search(r'\.(ppm|decoded)$', p):
                return 'port.extra'
            return 'cddata.' + parts[1]
        return 'cddata.root'
    base = p
    low = base.lower()
    if '.bak' in low or low.startswith('pdb_uv_cells'):
        return 'port.extra'
    if low.endswith('.aar'):
        if low in ('bg.aar', 'bg0.aar', 'bg1.aar', 'bgtexture.aar'):
            return 'aar.bg'
        if low in ('effect.aar', 'rain.aar'):
            return 'aar.effect'
        if low.endswith('model.aar'):
            return 'aar.model'
        if re.search(r'texture[dn]?\d*\.aar$', low):
            return 'aar.texture'
        if re.search(r'tex[dn]\.aar$', low):
            return 'aar.section_tex'
        return 'aar.section'
    if low.endswith('.asn'):
        if low.startswith('voice'):
            return 'asn.voice'
        if low.startswith('setrain'):
            return 'asn.setrain'
        if re.match(r'se2[a-e]\d', low):
            return 'asn.se2'
        if re.match(r'se\d', low):
            return 'asn.se'
        if low.startswith('bgm'):
            return 'asn.bgm'
        return 'asn.movie'
    if low.endswith('.mp4'):
        return 'video.mp4'
    if low.endswith('.atx'):
        return 'ui.atx'
    if low.endswith('.wav'):
        return 'audio.wav'
    return 'other'


def load_manifest(path=MANIFEST):
    entries = {}
    with gzip.open(path, 'rt', encoding='utf-8') as f:
        for line in f:
            t = line.rstrip('\n').split('\t')
            if len(t) < 7:
                continue
            e = ArmEntry(t[0], int(t[1]), t[2], t[3] == '1', t[4], int(t[5] or 0), t[6])
            entries[e.path] = e
    return entries


def write_manifest(rows, path=MANIFEST):
    """rows: iterable of (path,size,md5,allz,params,raw_size,raw_md5); deterministic gzip."""
    import io
    buf = io.BytesIO()
    with gzip.GzipFile(fileobj=buf, mode='wb', mtime=0, compresslevel=9) as g:
        for r in sorted(rows):
            g.write(('\t'.join([r[0], str(r[1]), r[2], '1' if r[3] else '0', r[4],
                                str(r[5]), r[6]]) + '\n').encode('utf-8'))
    with open(path, 'wb') as f:
        f.write(buf.getvalue())
