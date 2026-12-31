"""The ARM asset package: format, reader and writer (`--arm-pack PACK`, `tools/pc_assets/arm_pack.py`).

A pack holds exactly the ARM information the converter's supplement mode consumes (see `supp_source.py`), computed ONCE from the owner's ARM
`Data` directory, so that later builds need neither that directory, nor the 94 minute measurement of the atlas layout, nor scipy.  It contains
the original rights holders' assets (ARM entry payloads, atlas blocks, sound / movie files): it is the owner's personal copy, never committed
and never redistributed.

A pack is a directory (conventionally `NAME.armpack/`) of plain files, so that it can be copied, listed and verified with ordinary tools:

    manifest.json     format name / version, what the pack was made for (converter versions, PC input fingerprint, tolerance, entries mode,
                      media), the component list with size and sha256, a content accounting.  Canonical JSON, no timestamps.
    index.tsv.xz      the ARM file index: relative name, size, md5 of every file of the ARM Data the converter knows (4,985)
    layout.zip        the ARM-derived chain results: `layout/*.json` (atlas placement maps incl. the car `uv_exc`), `meta/*.json` (ui child
                      tables, plane ids, sky grades), `pc_reads.json` (fingerprints of the PC inputs of every task)
    archives.zip      per archive `a/<rel>.json` (the ARM directory as the template: ids, names, flags, order, container fields; the facts
                      the policy derives from ARM bytes; the atlas plane records) and `a/<rel>.pay` (the ARM entries the policy takes: stored
                      bytes verbatim); per cddata/trm[2] pack `t/<rel>.json` + `.pay` (entry 0)
    texels.zip        `x/<rel>.tx`: the ARM atlas blocks the PC composite does not reproduce within the pack tolerance (bitmap + 8 byte blocks)
    entries_all.zip   `a/<rel>.payall`: the ARM-only entries the original cannot reach (only with `--entries all`)
    files.zip         `f/<rel>`: whole ARM files that are not media (OsakaTextureD.aar, pdb_uv_cells.bin, the four ui sheets, `--whole` classes)
    media.zip         `f/<rel>`: the 48 ARM-only sound / movie files (optional: a build without them reports those files as missing)

Every component is a ZIP archive with fixed member order and timestamps (deterministic for the same Python / liblzma).  Facts about ARM files
are bound to the PC build's products: each archive record carries the md5 of the PC product the pack was made against, and a build whose PC
product differs is refused with the file name (the converter, the PC data or an option changed: make the pack again).
"""

import hashlib
import json
import lzma
import os
import re
import shutil
import sys
import zipfile

import numpy as np

_HERE = os.path.dirname(os.path.abspath(__file__))
_TOOLS = os.path.dirname(_HERE)
if _TOOLS not in sys.path:
    sys.path.insert(0, _TOOLS)

import allz  # noqa: E402
from aar import libaar, supp_merge as M  # noqa: E402
from aar.supp_source import PackError, PackLacks, PackMismatch, md5hex  # noqa: E402

APPROX_RANK = {'pc': 0, 'arm': 1, 'exact': 2}     # --supplement-approx / --approx-entries: how many models come from the ARM entries (each level holds the one below)

FORMAT = 'dgf-arm-asset-pack'
FORMAT_VERSION = 1
MEDIA_PREFIXES = ('asn.', 'audio.', 'video.')
COMPONENTS = {
    'layout': ('layout.zip', 'the measured atlas layout and the small tables (placement maps, uv exceptions, ui / plane id / sky tables)'),
    'archives': ('archives.zip', 'ARM archive templates, facts and the ARM entries the supplement takes'),
    'texels': ('texels.zip', 'ARM atlas blocks beyond the pack tolerance'),
    'entries_all': ('entries_all.zip', 'ARM-only entries the original cannot reach (--supplement-entries all)'),
    'files': ('files.zip', 'whole ARM files (not media)'),
    'media': ('media.zip', 'ARM-only sound / movie files'),
}
NEEDED_FOR = {
    'layout': 'meta, entries, texels', 'archives': 'meta, entries, texels', 'texels': 'texels', 'entries_all': '--supplement-entries all',
    'files': 'files (and ui sheets)', 'media': 'files (the 48 sound / movie files)'}


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def tol_values(tol):
    return [tol.max_diff, tol.rms, tol.alpha_max, tol.alpha_rms]


def tol_dominates(tol, pack_values):
    """True when `tol` (supp_merge.Tol) keeps at least every block the pack tolerance keeps: every component >= the pack's"""
    c = tol_values(tol)
    return all(float(a) >= float(b) for a, b in zip(c, pack_values))


# ---------------------------------------------------------------------------------------------------------------------
# writer
# ---------------------------------------------------------------------------------------------------------------------
class ZipWriter:
    """deterministic ZIP writer: members in call order, fixed timestamp / attributes, one compression per member"""

    def __init__(self, path):
        self.path = path
        self.z = zipfile.ZipFile(path, 'w', allowZip64=True)
        self.members = 0
        self.raw = 0

    def add(self, name, data, method='lzma'):
        zi = zipfile.ZipInfo(name, date_time=(2000, 1, 1, 0, 0, 0))
        zi.external_attr = 0o644 << 16
        zi.create_system = 3
        ct = {'lzma': zipfile.ZIP_LZMA, 'deflate': zipfile.ZIP_DEFLATED, 'store': zipfile.ZIP_STORED}[method]
        zi.compress_type = ct
        if ct == zipfile.ZIP_DEFLATED:
            self.z.writestr(zi, data, compress_type=ct, compresslevel=9)
        else:
            self.z.writestr(zi, data, compress_type=ct)
        self.members += 1
        self.raw += len(data)

    def close(self):
        self.z.close()


# ---------------------------------------------------------------------------------------------------------------------
# reader
# ---------------------------------------------------------------------------------------------------------------------
class PackEntry(libaar.AarEntry):
    """an ARM archive entry whose stored bytes live in the pack (read when the policy takes the entry) or are not in the pack at all"""
    __slots__ = ('_loader', '_stored_b', '_allz')

    def __init__(self, eid, name, flags, range_count, allz_flag, loader):
        self.id, self.name, self.flags, self.range_count = eid, name, flags, range_count
        self._data = None
        self._loader, self._stored_b, self._allz = loader, None, bool(allz_flag)

    @property
    def stored(self):
        if self._stored_b is None:
            self._stored_b = self._loader(self.id, self.name)
        return self._stored_b

    @property
    def is_allz(self):
        return self._allz


class PackArchive:
    """an ARM archive as the pack records it (the policy's view of it, see `supp_source`)"""

    def __init__(self, src, rel, rec):
        self.src, self.rel, self.rec = src, rel, rec
        self._pay = None
        self._payall = None
        self._tx = None
        self._pc_md5 = None
        entries = [PackEntry(r[0], r[1], r[2], r[3], r[4], self._load) for r in rec['entries']]
        c = rec['container']
        self.aar = libaar.Aar(entries, archive_flags=c[0], hi_flag=c[1], whole_allz=bool(c[2]), low_id=c[3], high_id=c[4])
        self._by_id = {r[0]: r for r in rec['entries']}

    # -- payloads ----------------------------------------------------------------------------------------------------
    def _member(self, comp, kind):
        return self.src.read(comp, 'a/%s.%s' % (self.rel, kind))

    def _load(self, eid, name):
        k = str(eid)
        ref = self.rec['pay'].get(k)
        if ref is not None:
            if self._pay is None:
                self._pay = self._member('archives', 'pay')
            return bytes(self._pay[ref[0]:ref[0] + ref[1]])
        ref = self.rec['payall'].get(k)
        if ref is not None and self.src.has_component('entries_all'):
            if self._payall is None:
                self._payall = self._member('entries_all', 'payall')
            return bytes(self._payall[ref[0]:ref[0] + ref[1]])
        raise PackLacks('%s: the entry %08x %s is needed from the ARM file but the pack does not hold it%s' % (
            self.rel, eid, name, ' (an ARM-only entry the original cannot reach: --supplement-entries all needs a pack made with --entries all)'
            if k in self.rec['payall'] else ''))

    def _tx_bytes(self):
        if self._tx is None:
            self._tx = self.src.read('texels', 'x/%s.tx' % self.rel)
        return self._tx

    # -- the view ------------------------------------------------------------------------------------------------------
    def bind(self, pc_bytes):
        """remember the PC product this build has; the facts below are bound to the PC product the pack was made against and are checked
        when one is used (the ARM directory template, the container fields and the stored payloads do not depend on it)"""
        self._pc_md5 = md5hex(pc_bytes) if pc_bytes is not None else ''

    def _facts(self):
        if self._pc_md5 != self.rec['pc_md5']:
            raise PackMismatch('%s: the PC product of this archive (md5 %s) is not the one the ARM pack was made against (%s): the PC data, '
                               'the converter or an option (--aar-quality, --compress, --supplement levels that change the PC build such as '
                               'meta without entries, which adds the graded skies) changed since; make the pack again with arm_pack.py make, '
                               'or build with the options it was made for' % (self.rel, self._pc_md5, self.rec['pc_md5']))

    def groups(self):
        out = {}
        for g in self.rec['groups']:
            fs = frozenset(g)
            for i in fs:
                out[i] = fs
        return out

    def verdict(self, ae, pe):
        self._facts()
        v = self._by_id[ae.id][5]
        if v is None:
            raise PackLacks('%s: no model verdict recorded for entry %08x' % (self.rel, ae.id))
        return v

    def data_equal(self, ae, pe):
        self._facts()
        v = self._by_id[ae.id][6]
        if v is None:
            raise PackLacks('%s: no equality fact recorded for entry %08x' % (self.rel, ae.id))
        return bool(v)

    def finished(self, pol, why):
        pass

    # -- texel merge ---------------------------------------------------------------------------------------------------
    def merge_atx(self, ae, pe_data, tol):
        self._facts()
        rec = self.rec['atx'].get(str(ae.id))
        if rec is None:
            raise PackLacks('%s: no atlas record for entry %08x %s (the pack has no texel facts for it)' % (self.rel, ae.id, ae.name))
        if rec['m'] == 'u':
            raise M.SuppError('atlas not mergeable (as recorded in the pack)')
        if rec['m'] == 'w':
            new, st = M.merge_atx(pe_data, ae.data, tol, prefer='pc')
            return new, st, new == ae.data
        if not tol_dominates(tol, self.rec['tolv']):
            raise PackError('%s: the texel tolerance %s is lower than the pack tolerance %s (the pack stores the ARM blocks beyond that '
                            'tolerance only): use a pack made with a lower --pack-tolerance (0 = everything)' % (
                                self.rel, tol.key(), self.rec['tol']))
        pc = M.Atx(pe_data)
        virtual = self._virtual(rec, pc)
        new, st = M.merge_atx(pe_data, virtual, tol, prefer='pc')
        same_tol = tuple(float(x) for x in tol_values(tol)) == tuple(float(x) for x in self.rec['tolv'])
        ns_same = True
        for i, nm in enumerate(('colour', 'alpha')[:rec['k']]):
            s = rec['s'][i]
            if same_tol:
                st[nm] = dict(s['st'])                       # exactly the statistics of the merge the pack was made from
            else:
                x = st[nm]
                x['same'] = x['same'] - s['ns_n'] + s['ns_same']
                x['identical'] = x['identical'] - s['ns_n'] + s['ns_same']
                x['empty'] = x['empty'] - s['ns_blank'] + s['ns_empty']
                x['pc'] = x['total'] - x['arm'] - x['empty']
                x['dev_max'] = max(x['dev_max'], s.get('ns_dev_max', 0))      # (dev_rms stays the stored blocks' only: it is not reported)
            ns_same = ns_same and s['ns_same'] == s['ns_n']
        same = ns_same and new == virtual
        if same and rec['drv']:
            same = False            # the writer reproduces the ARM entry's stored bytes from `new` (checked when the pack was made)
        return new, st, same

    def _virtual(self, rec, pc):
        """the ARM atlas as far as the merge can tell: the ARM bytes of the blocks the pack holds, the PC composite's bytes elsewhere (those
        blocks are PC blocks under this tolerance or a looser one, or blank blocks with equal bytes)"""
        tx = self._tx_bytes()
        w, h = rec['w'], rec['h']
        nb = (w // 4) * (h // 4)
        parts = [bytes(tx[rec['hdr'][0]:rec['hdr'][0] + rec['hdr'][1]])]
        for i, s in enumerate(rec['s']):
            blk = np.frombuffer(pc.streams[i], np.uint8).reshape(nb, 8).copy()
            if s['n']:
                bm = np.unpackbits(np.frombuffer(tx, np.uint8, s['bm'][1], s['bm'][0]))[:nb].astype(bool)
                blk[bm] = np.frombuffer(tx, np.uint8, s['bl'][1], s['bl'][0]).reshape(-1, 8)
            parts.append(blk.tobytes())
        parts.append(bytes(tx[rec['tail'][0]:rec['tail'][0] + rec['tail'][1]]))
        return b''.join(parts)


class PackTrm:
    """a cddata/trm[2] pack as the pack records it"""

    def __init__(self, src, rel, rec):
        self.src, self.rel, self.rec = src, rel, rec
        self.n = rec['n']
        self.allz = bool(rec['allz'])
        self._pay = None
        self._i = 0

    def _payload(self, ref):
        if self._pay is None:
            self._pay = self.src.read('archives', 't/%s.pay' % self.rel)
        return bytes(self._pay[ref[0]:ref[0] + ref[1]])

    def bind(self, pc_bytes):
        got = md5hex(pc_bytes) if pc_bytes is not None else ''
        if got != self.rec['pc_md5']:
            raise PackMismatch('%s: the PC product of this pack (md5 %s) is not the one the ARM pack was made against (%s): make the pack '
                               'again with arm_pack.py make' % (self.rel, got, self.rec['pc_md5']))

    def whole(self):
        if not self.rec['stored']:
            raise PackLacks('%s: the whole ARM file is needed but the pack does not hold it' % self.rel)
        return self._payload(self.rec['stored'])

    def entry_equal(self, i, p):
        return bool(self.rec['eq'][i])

    def entry0(self):
        return self._payload(self.rec['e0'])

    def matches(self, new_dat):
        return bool(self.rec['ne'])

    def finish_equal(self, new_dat):
        if self.rec['rc']:
            out = allz.compress(new_dat) if self.allz else new_dat
            if md5hex(out) != self.rec['md5']:
                raise PackMismatch('%s: the rebuilt pack does not reproduce the ARM file (md5 %s, expected %s)' % (self.rel, md5hex(out), self.rec['md5']))
            return out
        if not self.rec['stored']:
            raise PackLacks('%s: the ARM file is needed whole but the pack does not hold it' % self.rel)
        return self._payload(self.rec['stored'])

    def finished(self):
        pass


class PackSource:
    """an ARM asset package opened for a build (see the module docstring)"""
    kind = 'pack'
    recorder = None

    def __init__(self, path):
        path = os.path.abspath(path)
        if os.path.isfile(path) and os.path.basename(path) == 'manifest.json':
            path = os.path.dirname(path)
        mp = os.path.join(path, 'manifest.json')
        if not os.path.isfile(mp):
            raise PackError('%s is not an ARM asset package (no manifest.json)' % path)
        with open(mp) as f:
            try:
                self.m = json.load(f)
            except ValueError as e:
                raise PackError('%s: manifest.json is not valid JSON (%s)' % (path, e))
        if self.m.get('format') != FORMAT:
            raise PackError('%s: not an ARM asset package (format %r)' % (path, self.m.get('format')))
        if self.m.get('format_version') != FORMAT_VERSION:
            raise PackError('%s: pack format version %r, this converter reads version %d: make the pack again (arm_pack.py make) or use the '
                            'converter version the pack was made with' % (path, self.m.get('format_version'), FORMAT_VERSION))
        self.root = path
        self._zips = {}
        self._names = {}
        for name, c in self.m['components'].items():
            p = os.path.join(path, c['file'])
            if not os.path.isfile(p):
                if c.get('optional'):
                    continue
                raise PackError('%s: component %s (%s) is missing' % (path, name, c['file']))
            if os.path.getsize(p) != c['size']:
                raise PackError('%s: component %s has size %d, the manifest says %d: the pack is damaged or incomplete (arm_pack.py verify)' % (
                    path, name, os.path.getsize(p), c['size']))
        self.index = {}
        with lzma.open(os.path.join(path, self.m['components']['index']['file']), 'rt') as f:
            for line in f:
                t = line.rstrip('\n').split('\t')
                if len(t) == 3:
                    self.index[t[0]] = (int(t[1]), t[2])
        ids = ''.join(self.m['components'][n]['sha256'] for n in sorted(self.m['components']) if n not in ('media',))
        self._tag = 'pk' + hashlib.sha256(ids.encode()).hexdigest()[:12]

    # -- components --------------------------------------------------------------------------------------------------------
    def has_component(self, name):
        c = self.m['components'].get(name)
        return bool(c) and os.path.isfile(os.path.join(self.root, c['file']))

    def _zip(self, comp):
        key = (os.getpid(), comp)          # a forked worker must not share the parent's file offset
        z = self._zips.get(key)
        if z is None:
            if not self.has_component(comp):
                raise PackLacks('the pack has no %s component (%s)' % (comp, COMPONENTS.get(comp, ('', ''))[1]))
            z = zipfile.ZipFile(os.path.join(self.root, self.m['components'][comp]['file']))
            self._zips[key] = z
        return z

    def read(self, comp, member):
        try:
            return self._zip(comp).read(member)
        except KeyError:
            raise PackLacks('the pack component %s has no member %s' % (comp, member))

    def names(self, comp):
        key = (os.getpid(), comp)
        n = self._names.get(key)
        if n is None:
            n = self._names[key] = set(self._zip(comp).namelist()) if self.has_component(comp) else set()
        return n

    # -- the ARM file index ----------------------------------------------------------------------------------------------
    def has(self, rel):
        return rel in self.index

    def md5(self, rel):
        return self.index[rel][1]

    def listdir(self, pattern=None):
        names = sorted(k for k in self.index if '/' not in k)
        return [n for n in names if re.match(pattern, n)] if pattern else names

    def save(self):
        pass

    def path(self, rel):
        raise PackError('the ARM pack has no directory (asked for the path of %s)' % rel)

    def pack_tag(self):
        return self._tag

    def check(self, manifest):
        present = sum(1 for r in manifest if r in self.index)
        size_ok = sum(1 for r, e in manifest.items() if r in self.index and self.index[r][0] == e.size)
        return {'expected': len(manifest), 'present': present, 'size_equal': size_ok, 'extra_files': [],
                'n_extra': sum(1 for r in self.index if r not in manifest)}

    # -- whole files -------------------------------------------------------------------------------------------------------
    def _file_comp(self, rel):
        for comp in ('files', 'media'):
            if self.has_component(comp) and ('f/' + rel) in self.names(comp):
                return comp
        return None

    def has_file(self, rel):
        return self._file_comp(rel) is not None

    def file_bytes(self, rel):
        comp = self._file_comp(rel)
        if comp is None:
            raise PackLacks('the ARM file %s is not in the pack (%s)' % (rel, self.why_no_file(rel)))
        return self.read(comp, 'f/' + rel)

    def why_no_file(self, rel):
        media = self.m['params'].get('media_missing') or []
        if rel in media:
            return 'the pack was made with --media exclude: ARM-only sound / movie files are not in it'
        return 'make the pack with --whole CLASS for the class of this file'

    def place(self, rel, dst):
        data = self.file_bytes(rel)
        if os.path.exists(dst) and os.path.getsize(dst) == len(data):
            with open(dst, 'rb') as f:
                if hashlib.md5(f.read()).hexdigest() == md5hex(data):
                    return
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        tmp = dst + '.part'
        with open(tmp, 'wb') as f:
            f.write(data)
        os.replace(tmp, dst)

    # -- views ---------------------------------------------------------------------------------------------------------------
    def archive_view(self, rel, pc_bytes):
        try:
            rec = json.loads(self.read('archives', 'a/%s.json' % rel))
        except PackLacks:
            raise PackLacks('%s: the pack holds no record of this ARM archive' % rel)
        v = PackArchive(self, rel, rec)
        v.bind(pc_bytes)
        return v

    def trm_view(self, rel, pc_bytes):
        try:
            rec = json.loads(self.read('archives', 't/%s.json' % rel))
        except PackLacks:
            raise PackLacks('%s: the pack holds no record of this ARM file' % rel)
        v = PackTrm(self, rel, rec)
        v.bind(pc_bytes)
        return v

    # -- requirements of a run ---------------------------------------------------------------------------------------------
    def describe(self):
        p = self.m['params']
        return 'ARM pack %s (format %d, made for texel tolerance %s, entries %s, media %s, id %s)' % (
            self.root, self.m['format_version'], p['tolerance'], p['entries'], p['media'], self._tag)

    def require(self, levels, entries_mode, tol, prefer_arm_files=(), log=print, approx='exact'):
        """check that the pack can serve a run with these parameters; raises PackLacks / PackError with the reason, returns warnings"""
        warn = []
        lv = set(levels)
        p = self.m['params']
        conv = self.m.get('converter', {})
        for comp in ('layout', 'archives'):
            if not self.has_component(comp):
                raise PackLacks('the pack has no %s component, needed by the supplement levels %s' % (comp, ','.join(sorted(lv))))
        if not {'meta', 'entries'} <= lv:
            raise PackError('--supplement %s: the ARM pack serves the level sets that contain meta and entries (plus optionally texels / files; the '
                            'default is all four). The other combinations rebuild the PC archives differently (a layout without the car uv exceptions, '
                            'the generated layout, the graded skies; `files` alone copies every ARM file whole, the archives included) than the build '
                            'the pack\'s facts are bound to: use --arm-data for them' % ','.join(sorted(lv)))
        if 'texels' in lv:
            if not self.has_component('texels'):
                raise PackLacks('the pack has no texels component: the level texels is not available')
            if not tol_dominates(tol, p['tolerance_values']):
                raise PackError('--texel-tolerance %s is lower than the tolerance %s the pack was made for: the pack stores the ARM atlas blocks '
                                'beyond that tolerance only. Use --texel-tolerance %s or higher, or make a pack with a lower --pack-tolerance '
                                '(--pack-tolerance 0 stores everything the exact mode needs)' % (tol.key(), p['tolerance'], p['tolerance']))
        if 'entries' in lv and entries_mode == 'all' and not self.has_component('entries_all'):
            raise PackLacks('--supplement-entries all needs a pack made with --entries all (this one holds the reachable ARM-only entries only)')
        have = p.get('approx', 'pc')
        if 'entries' in lv and APPROX_RANK[approx] > APPROX_RANK.get(have, 0):
            raise PackLacks('--supplement-approx %s needs a pack made with --approx-entries %s or stricter (this one was made with %s: it holds %s); use '
                            '--supplement-approx %s or make the pack again' % (
                                approx, approx, have, {'pc': 'the PC-approximate and equivalent models as the PC build derives them',
                                                       'arm': 'the ARM entries of the geometry-only models; the models whose decoded data differs stay PC'}.get(have, have),
                                have))
        if 'files' in lv and not self.has_component('media'):
            n = len(p.get('media_missing') or [])
            warn.append('the pack has no ARM-only media (made with --media exclude): %d sound / movie files stay missing in the tree' % n)
        for rel in prefer_arm_files:
            if not self.has_file(rel):
                raise PackLacks('--prefer ...=arm needs the whole ARM file %s, which the pack does not hold (%s)' % (rel, self.why_no_file(rel)))
        if conv.get('supp_version') is not None:
            from arm_supplement import SUPP_VERSION
            if conv['supp_version'] != SUPP_VERSION:
                raise PackMismatch('the pack was made by supplement version %s, this converter is version %s: make the pack again' % (
                    conv['supp_version'], SUPP_VERSION))
        return warn

    def restore_chain(self, P, tasks, want_layout, exc, want_ui, want_planeids, want_sky, log=print):
        """stand-in for running the ARM-derived task graph: compare the PC inputs of the tasks with the pack's record, then write the layout /
        metadata directories (`P.layout`, `P.meta`) exactly as the chain would have left them for these levels"""
        reads = json.loads(self.read('layout', 'pc_reads.json'))
        bad = []
        for n, t in sorted(tasks.items()):
            if n not in reads:
                bad.append('%s (not in the pack)' % n)
            elif list(t.reads_pc) != reads[n]:
                bad.append('%s (PC inputs differ)' % n)
        if bad:
            raise PackMismatch('the PC data of this run is not the one the ARM pack was made for: %d of %d layout tasks differ, e.g. %s' % (
                len(bad), len(tasks), ', '.join(bad[:6])))
        for d in (P.layout, P.meta):
            shutil.rmtree(d, ignore_errors=True)
        n_layout = 0
        if want_layout:
            os.makedirs(P.layout, exist_ok=True)
            for m in sorted(self.names('layout')):
                if m.startswith('layout/'):
                    data = self.read('layout', m)
                    if not exc and b'"uv_exc"' in data:
                        d = json.loads(data)
                        d.pop('uv_exc', None)
                        data = json.dumps(d).encode()
                    with open(os.path.join(P.layout, m[len('layout/'):]), 'wb') as f:
                        f.write(data)
                    n_layout += 1
        os.makedirs(P.meta, exist_ok=True)
        for flag, name in ((want_ui, 'ui_children.json'), (want_planeids, 'plane_ids.json'), (want_sky, 'sky_grades.json')):
            if flag:
                with open(os.path.join(P.meta, name), 'wb') as f:
                    f.write(self.read('layout', 'meta/' + name))
        log('      ARM-derived chain: restored from the ARM pack (%d tasks fingerprint-checked, %d placement maps written, no measurement)' % (
            len(tasks), n_layout))
