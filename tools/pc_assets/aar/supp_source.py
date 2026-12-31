"""ARM sources of the supplement mode (part 4): where the ARM-side information comes from.

`--arm-data ARM_DATA` reads the owner's whole ARM `Data` directory (`DirSource`); `--arm-pack PACK` reads an ARM asset package made once from
it (`aar/supp_pack.py`: `PackSource`), a compact set of exactly the ARM information the converter consumes.  Both are implementations of one
interface, so the policy code of the supplement (`supp_entries.ArchivePolicy`, `supp_merge`, `arm_supplement.Supplement`) is shared and cannot
drift apart:

    source.has(rel) / md5(rel) / listdir(pattern) / save()        the ARM file index (names, md5 of the whole files)
    source.archive_view(rel, pc_bytes)                            the ARM archive as the entry policy needs it (`ArmArchiveView`)
    source.trm_view(rel, pc_bytes)                                entry 0 and the entry facts of a cddata/trm[2] pack
    source.file_bytes(rel) / has_file(rel) / place(rel, dst)      whole ARM files (ui sheets, the ARM-only files)
    source.pack_tag()                                             '' for the directory, the pack id for a pack (part of every job fingerprint)

An archive view exposes `aar` (a `libaar.Aar`: the ARM directory as the template: ids, names, flags, order, container fields; the stored
payloads of the entries are read only when the policy takes an entry from the ARM) plus the four facts the policy derives from ARM bytes:

    groups()                    multi-mesh sets (ALOD entries that list several meshes)
    verdict(ae, pe)             `models_verify.compare_models(pc model, ARM model)['verdict']`
    data_equal(ae, pe)          `pe.data == ae.data` (object definitions, raw images)
    merge_atx(ae, pe_data, tol) the texel merge: -> (merged atlas bytes, stats, the merge equals the ARM atlas)

`DirArchive` computes them from the real ARM bytes (behaviour identical to the code before this module existed) and, when a `Recorder` is
attached (`arm_pack.py make`), records exactly what a pack must hold to answer the same questions without the ARM bytes.
"""

import hashlib
import json
import os
import sys

import numpy as np

_HERE = os.path.dirname(os.path.abspath(__file__))
_TOOLS = os.path.dirname(_HERE)
if _TOOLS not in sys.path:
    sys.path.insert(0, _TOOLS)

import allz  # noqa: E402
from aar import libaar, libalms, supp_merge as M  # noqa: E402
from aar.supp_layout import ArmFiles  # noqa: E402

RECORD_VERSION = 1


class PackError(RuntimeError):
    """the ARM pack cannot serve a request"""


class PackLacks(PackError):
    """the pack does not hold something the requested run needs"""


class PackMismatch(PackError):
    """the pack was made for other inputs (PC data, converter or options) than this run"""


def md5hex(b):
    return hashlib.md5(b).hexdigest()


# ---------------------------------------------------------------------------------------------------------------------
# the directory source
# ---------------------------------------------------------------------------------------------------------------------
class DirSource(ArmFiles):
    """the owner's ARM Data directory"""
    kind = 'dir'
    recorder = None

    def pack_tag(self):
        return ''

    def has_file(self, rel):
        return self.has(rel)

    def file_bytes(self, rel):
        with open(self.path(rel), 'rb') as f:
            return f.read()

    def place(self, rel, dst):
        """copy the ARM file `rel` to `dst` unless an identical file is there"""
        import shutil
        src = self.path(rel)
        if os.path.exists(dst) and os.path.getsize(dst) == os.path.getsize(src):
            h = hashlib.md5()
            with open(dst, 'rb') as f:
                for b in iter(lambda: f.read(1 << 20), b''):
                    h.update(b)
            if h.hexdigest() == self.md5(rel):
                return
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        tmp = dst + '.part'
        shutil.copyfile(src, tmp)
        os.replace(tmp, dst)

    def check(self, manifest):
        """compare the directory with the reference manifest: files present, sizes"""
        present = size_ok = 0
        for rel, e in manifest.items():
            p = self.path(rel)
            if os.path.isfile(p):
                present += 1
                if os.path.getsize(p) == e.size:
                    size_ok += 1
        extra = [f for f in os.listdir(self.root) if f not in manifest and os.path.isfile(os.path.join(self.root, f))]
        return {'expected': len(manifest), 'present': present, 'size_equal': size_ok, 'extra_files': sorted(extra)[:40], 'n_extra': len(extra)}

    def archive_view(self, rel, pc_bytes):
        b = self.file_bytes(rel)
        v = DirArchive(b, rel, self.recorder.archive(rel, b) if self.recorder else None)
        v.bind(pc_bytes)
        return v

    def trm_view(self, rel, pc_bytes):
        b = self.file_bytes(rel)
        v = DirTrm(b, rel, self.recorder.trm(rel, b) if self.recorder else None)
        v.bind(pc_bytes)
        return v


# ---------------------------------------------------------------------------------------------------------------------
# archive view over real ARM bytes
# ---------------------------------------------------------------------------------------------------------------------
class DirArchive:
    def __init__(self, arm_bytes, rel='', rec=None):
        self.aar = libaar.parse_aar(arm_bytes)
        self.rel = rel
        self.rec = rec

    def bind(self, pc_bytes):
        if self.rec is not None:
            self.rec.pc_md5 = md5hex(pc_bytes) if pc_bytes is not None else ''

    def groups(self):
        """{entry id: frozenset of the ids of its multi-mesh set} (ALOD entries listing several meshes)"""
        out = {}
        for e in self.aar.entries:
            if (e.id >> 24) == 0x43:
                try:
                    keys = libalms.alod_mesh_keys(libalms.parse_alod(e.data))
                except Exception:      # noqa: BLE001
                    keys = []
                if len(keys) > 1:
                    g = frozenset([e.id] + [0x44000000 | (k & 0xffffff) for k in keys])
                    for i in g:
                        out[i] = g
        if self.rec is not None:
            self.rec.groups = sorted({tuple(sorted(g)) for g in out.values()})
        return out

    def verdict(self, ae, pe):
        from aar import models_verify as V
        try:
            v = V.compare_models(pe.data, ae.data)['verdict']
        except Exception:      # noqa: BLE001
            v = 'error'
        if v == 'full':
            from aar import models_draw as D
            if D.render_equal(pe.data, ae.data)[0]:
                v = 'draw-equal'        # the decoded drawn data is equal (models_draw): kept in every --supplement-approx mode
        if v not in ('byte-identical', 'draw-equal', 'full', 'differs', 'error') and self._arm_untextured(ae):
            v = 'untextured'        # geometry-only agreement and the ARM model has a block without a texture layer (stride 9 / 15) that the PC build textures; recorded in packs, treated like 'geometry' (pc-approximate) unless --supplement-approx arm
        if self.rec is not None:
            self.rec.verdicts[ae.id] = v
        return v

    @staticmethod
    def _arm_untextured(ae):
        try:
            return any(b.stride() != 13 for b in libalms.parse_alms(ae.data).blocks)
        except Exception:      # noqa: BLE001
            return False

    def data_equal(self, ae, pe):
        r = pe.data == ae.data
        if self.rec is not None:
            self.rec.eq[ae.id] = r
        return r

    def merge_atx(self, ae, pe_data, tol):
        trace = [] if self.rec is not None else None
        try:
            new, st = M.merge_atx(pe_data, ae.data, tol, prefer='pc', trace=trace)
        except M.SuppError:
            if self.rec is not None:
                self.rec.atx[ae.id] = {'m': 'u'}
            raise
        same = new == ae.data
        if self.rec is not None:
            self.rec.plane(ae, new, st, trace, same, tol)
        return new, st, same

    def finished(self, pol, why):
        if self.rec is not None:
            self.rec.write(self.aar, pol, why)


class DirTrm:
    """a cddata/trm[2]/<Sec>.dat of the ARM tree as `Supplement._finish_trm` needs it"""

    def __init__(self, arm_bytes, rel='', rec=None):
        import model_conv as mc
        self.stored = arm_bytes
        self.allz = allz.is_allz(arm_bytes)
        self.arm = allz.decompress(arm_bytes) if self.allz else arm_bytes
        self.entries = mc.dat_split(self.arm)
        self.n = len(self.entries)
        self.rel, self.rec = rel, rec
        self._eq = []

    def bind(self, pc_bytes):
        if self.rec is not None:
            self.rec.pc_md5 = md5hex(pc_bytes) if pc_bytes is not None else ''

    def whole(self):
        """the whole ARM file (the PC pack has another number of entries)"""
        if self.rec is not None:
            self.rec.whole = True
        return self.stored

    def entry_equal(self, i, p):
        r = p == self.entries[i]
        if self.rec is not None:
            self.rec.eq.append(bool(r))
        return r

    def entry0(self):
        return self.entries[0]

    def matches(self, new_dat):
        r = new_dat == self.arm
        if self.rec is not None:
            self.rec.ne = bool(r)
        return r

    def finish_equal(self, new_dat):
        """the result when the rebuilt pack equals the ARM pack: the ARM file's stored bytes (a recompression need not reproduce them)"""
        if self.rec is not None:
            again = allz.compress(new_dat) if self.allz else new_dat
            self.rec.rc = again == self.stored
        return self.stored

    def finished(self):
        if self.rec is not None:
            self.rec.write(self)


# ---------------------------------------------------------------------------------------------------------------------
# the recorder (arm_pack.py make): what a pack must hold
# ---------------------------------------------------------------------------------------------------------------------
def _dump_atomic(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + '.part'
    with open(tmp, 'wb') as f:
        f.write(data)
    os.replace(tmp, path)


class Recorder:
    """writes, for every archive / trm pack the supplement post-processes, a record (json) and its payloads into the stage directory.
    Used from the worker processes of the driver; everything is written atomically per file."""

    def __init__(self, stage, tol):
        self.stage = stage
        self.tol = tol

    def archive(self, rel, arm_bytes):
        return ArchiveRecorder(self, rel, arm_bytes)

    def trm(self, rel, arm_bytes):
        return TrmRecorder(self, rel, arm_bytes)

    def path(self, kind, rel, ext):
        return os.path.join(self.stage, kind, rel + ext)

    def save_json(self, name, obj):
        _dump_atomic(os.path.join(self.stage, name), json.dumps(obj, sort_keys=True).encode())

    def chain(self, supp, tasks):
        """after the ARM-derived chain of a recording run: keep its results (placement maps incl. `uv_exc`, the ui table), run the two small
        tables the levels of this run do not need (plane ids, sky grades) in a directory of their own, and record the fingerprints of the PC
        inputs of every task (what a build from the pack compares with its own PC tree)"""
        from aar import supp_layout as L
        reads = {n: list(t.reads_pc) for n, t in tasks.items()}
        P2 = L.Prep(supp.pc_root, supp.pc_md5, supp.arm, os.path.join(supp.work, 'arm_extra'), log=supp.log, levels=supp.levels, layout_arm=False)
        extra = L.build_tasks(P2, want_cars=False, want_lines=False, want_meta_ui=False, want_planeids=True, want_sky=True, exc=False)
        # forked workers (workers > 1): the parent must not run numpy code before it forks the conversion pool (OpenMP / BLAS threads of the
        # parent deadlock the children)
        res = L.run_tasks(P2, extra, workers=max(2, len(extra)), log=supp.log)
        errs = {k: v['error'] for k, v in res.items() if v.get('error')}
        if errs:
            raise RuntimeError('ARM pack: the plane id / sky grade tasks failed: %s' % errs)
        for n, t in extra.items():
            reads[n] = list(t.reads_pc)
        self.save_json('pc_reads.json', reads)
        import shutil
        for sub in ('layout', 'meta'):
            shutil.rmtree(os.path.join(self.stage, sub), ignore_errors=True)
        for src_dir, sub in ((supp.P.layout, 'layout'), (supp.P.meta, 'meta'), (P2.meta, 'meta')):
            if not os.path.isdir(src_dir):
                continue
            for f in sorted(os.listdir(src_dir)):
                if f.endswith('.json'):
                    with open(os.path.join(src_dir, f), 'rb') as fh:
                        _dump_atomic(os.path.join(self.stage, sub, f), fh.read())
        supp.log('      ARM pack recorder: %d placement maps, %d meta tables, %d task fingerprints' % (
            len(os.listdir(os.path.join(self.stage, 'layout'))), len(os.listdir(os.path.join(self.stage, 'meta'))), len(reads)))


class ArchiveRecorder:
    def __init__(self, parent, rel, arm_bytes):
        self.parent, self.rel = parent, rel
        self.arm_md5, self.arm_size = md5hex(arm_bytes), len(arm_bytes)
        self.pc_md5 = ''
        self.groups = []
        self.verdicts, self.eq, self.atx = {}, {}, {}
        self.drv = set()
        self.tx = bytearray()

    # -- one atlas plane ----------------------------------------------------------------------------------------------
    def plane(self, ae, new, st, trace, same, tol):
        if st['kind'] != 'merged':            # the ARM plane is taken whole (the PC atlas is absent / has other dimensions)
            self.atx[ae.id] = {'m': 'w'}
            return
        arm = M.Atx(ae.data)
        k = len(arm.streams)
        n_blocks = (arm.w // 4) * (arm.h // 4)

        def put(b):
            off = len(self.tx)
            self.tx += b
            return [off, len(b)]
        rec = {'m': 'b', 'w': arm.w, 'h': arm.h, 'k': k, 'hdr': put(arm.header), 'tail': put(arm.tail), 's': []}
        for i, nm in enumerate(('colour', 'alpha')[:k]):
            t = trace[i]
            stored = (~t['ok']) | (t['empty'] & ~t['same'])      # blocks whose ARM bytes the merge needs under this tolerance or a looser one
            ns = ~stored
            flat = stored.reshape(-1)
            blocks = np.frombuffer(arm.streams[i], np.uint8).reshape(n_blocks, 8)[flat]
            s = {'n': int(flat.sum()), 'bm': put(np.packbits(flat).tobytes()) if flat.any() else None,
                 'bl': put(blocks.tobytes()) if flat.any() else None,
                 'ns_n': int(ns.sum()), 'ns_same': int((ns & t['same']).sum()), 'ns_empty': int((ns & t['empty']).sum()),
                 'ns_blank': int((ns & t['blank_pc']).sum()), 'st': st[nm]}
            taken_ns = ns & ~t['same'] & ~t['empty']          # PC blocks kept under any looser tolerance too: their deviation is fixed
            s['ns_dev_max'] = int(t['mx'][taken_ns].max()) if taken_ns.any() else 0
            rec['s'].append(s)
        drv = False
        if same:
            # equal to the ARM plane: the policy keeps the stored bytes verbatim; derivable from the merge result when the stored form
            # is what the writer produces from it
            drv = (allz.compress(new) if ae.is_allz else new) == ae.stored
            if drv:
                self.drv.add(ae.id)
        rec['drv'] = int(drv)
        self.atx[ae.id] = rec

    # -- finish ------------------------------------------------------------------------------------------------------
    def write(self, aar, pol, why):
        ids = [e.id for e in aar.entries]
        if len(set(ids)) != len(ids):
            raise PackError('%s: duplicate entry ids in the ARM archive' % self.rel)
        pay, payall = bytearray(), bytearray()
        ref, refall = {}, {}
        unreach = {i for i, lab in pol.prov.ids.items() if lab == 'missing'}
        for e in aar.entries:
            if why.get(e.id) == 'arm' and e.id not in self.drv:
                ref[str(e.id)] = [len(pay), len(e.stored)]
                pay += e.stored
            elif e.id in unreach:
                refall[str(e.id)] = [len(payall), len(e.stored)]
                payall += e.stored
        rows = [[e.id, e.name, e.flags, e.range_count, int(e.is_allz), self.verdicts.get(e.id), (None if e.id not in self.eq else int(self.eq[e.id]))]
                for e in aar.entries]
        rec = {'v': RECORD_VERSION, 'rel': self.rel, 'size': self.arm_size, 'md5': self.arm_md5, 'pc_md5': self.pc_md5,
               'tol': self.parent.tol.key(), 'tolv': [self.parent.tol.max_diff, self.parent.tol.rms, self.parent.tol.alpha_max, self.parent.tol.alpha_rms],
               'container': [aar.archive_flags, aar.hi_flag, int(bool(aar.whole_allz)), aar.low_id, aar.high_id],
               'entries': rows, 'groups': [list(g) for g in self.groups], 'pay': ref, 'payall': refall, 'atx': {str(k): v for k, v in self.atx.items()}}
        P = self.parent
        _dump_atomic(P.path('rec', self.rel, '.json'), json.dumps(rec, sort_keys=True, separators=(',', ':')).encode())
        _dump_atomic(P.path('rec', self.rel, '.pay'), bytes(pay))
        _dump_atomic(P.path('rec', self.rel, '.payall'), bytes(payall))
        _dump_atomic(P.path('rec', self.rel, '.tx'), bytes(self.tx))


class TrmRecorder:
    def __init__(self, parent, rel, arm_bytes):
        self.parent, self.rel = parent, rel
        self.arm_md5, self.arm_size = md5hex(arm_bytes), len(arm_bytes)
        self.pc_md5 = ''
        self.eq = []
        self.ne = None
        self.rc = None
        self.whole = False

    def write(self, view):
        pay = bytearray()
        e0 = [0, len(view.entries[0])]
        pay += view.entries[0]
        stored = None
        if self.whole or self.rc is False:
            stored = [len(pay), len(view.stored)]
            pay += view.stored
        rec = {'v': RECORD_VERSION, 'rel': self.rel, 'size': self.arm_size, 'md5': self.arm_md5, 'pc_md5': self.pc_md5, 'n': view.n,
               'allz': int(view.allz), 'e0': e0, 'eq': [int(x) for x in self.eq], 'ne': self.ne, 'rc': self.rc, 'whole': int(self.whole),
               'stored': stored}
        P = self.parent
        _dump_atomic(P.path('trm', self.rel, '.json'), json.dumps(rec, sort_keys=True, separators=(',', ':')).encode())
        _dump_atomic(P.path('trm', self.rel, '.pay'), bytes(pay))
