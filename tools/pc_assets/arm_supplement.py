"""Supplement mode of pc_iso_to_arm_data.py: `--arm-data ARM_DATA [--supplement files,meta,entries,texels]`.

One command yields a COMPLETE, consistent `Data/` tree: everything the PC release derives comes from the PC data (the PC textures and sounds are the
source wherever they derive the content), and exactly the rest comes from the owner's own ARM `Data` directory, with a provenance report.  The
ARM Data is the owner's copy; the converted tree is their personal copy (nothing here is committed or redistributed, nothing ARM-derived is written
anywhere but the work directory and the output tree).

levels (`--supplement`, comma separated; default: all four when `--arm-data` is given; `--fallback-arm-data X` = `--arm-data X --supplement files`)

  files    whole files the PC data cannot produce (48 ARM-only sound / movie files, the files of a class you ask the ARM copy of with --prefer,
           `OsakaTextureD.aar`, the optional reimplementation table `pdb_uv_cells.bin`)
  meta     the small ARM-derived tables the PC build can use: ui child tables, the grade of the re-graded skies (without `entries`), plane ids
           (with a generated layout), the `uv_exc` table of the car models (with the ARM layout)
  entries  entries of the rebuilt archives and children of the ui sheets: ARM-only / stand-in / differing entries are taken from the ARM file
           by id (see aar/supp_entries.py); needs the ARM LAYOUT (ids and uv of an ARM entry only mean something over the ARM atlases)
  texels   atlas blocks: every 4 x 4 ETC1 / EC1A block of a rebuilt atlas whose decode deviates from the ARM decode by more than a measured
           tolerance is copied from the ARM atlas (aar/supp_merge.py); needs the ARM layout

The ARM layout (where each PC picture sits in the ARM atlases, with the ARM's plane ids) is measured on the ARM atlases by committed code
(aar/supp_layout.py: a resumable graph of tasks run inside the same driver run into WORK/arm), never read from a hand-made directory.
Without `entries` and `texels` the PC-only layout is used (generated from the PC data, `--aar-layout pc`).

`--prefer CLASS=pc|arm` (or a bare `pc` / `arm`): per class (prefix match) which source wins where both exist; the default is `pc` (the PC data is the
higher-fidelity source wherever it derives the content); `arm` keeps the owner's ARM copy of the whole class (the tree is then byte-identical to the
ARM tree for it).  The older `--prefer-arm NAME ...` is `--prefer NAME=arm`.
"""

import collections
import hashlib
import json
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)

LEVELS = ('files', 'meta', 'entries', 'texels')
PORT_EXTRA_SHIPPED = ()           # none of the 11 `port.extra` files is a file of the shipped ARM build
PORT_TABLE = 'pdb_uv_cells.bin'   # the one the reimplementation reads (src/main.cpp); needs the ARM layout
SUPP_VERSION = 4


def parse_levels(spec, have_arm):
    if not spec:
        return list(LEVELS) if have_arm else []
    out = []
    for x in spec.replace(' ', ',').split(','):
        x = x.strip().lower()
        if not x:
            continue
        if x == 'all':
            out += list(LEVELS)
        elif x in LEVELS:
            out.append(x)
        else:
            raise ValueError('unknown supplement level %r (choose from %s, all)' % (x, ', '.join(LEVELS)))
    return [l for l in LEVELS if l in out]


def parse_prefer(specs):
    """['arm', 'aar.texture=pc', ...] -> (default 'pc'|'arm', {class prefix: 'pc'|'arm'})"""
    default, per = 'pc', {}
    for s in specs or []:
        if '=' in s:
            k, v = s.rsplit('=', 1)
            k = k.strip()
        else:
            k, v = '', s
        v = v.strip().lower()
        if v not in ('pc', 'arm'):
            raise ValueError('--prefer: %r is not pc or arm' % s)
        if k:
            per[k.lower()] = v
        else:
            default = v
    return default, per


class Supplement:
    def __init__(self, arm_root, levels, work, out, pc_root, pc_md5, log=print, prefer=None, entries_mode='reachable', tol=None,
                 port_extra='table', jobs=2, verdicts=True, ui_tol=40.0, approx_mode='exact'):
        """`arm_root`: the owner's ARM Data directory (a path), or an ARM source object (`aar/supp_source.py`: `DirSource`, or `PackSource`
        of an ARM asset package, see `arm_pack.py`)"""
        from aar import supp_layout as L
        from aar import supp_merge as M
        from aar import supp_source as SS
        self.levels = set(levels)
        self.work, self.out, self.pc_root, self.pc_md5, self.log = work, out, pc_root, pc_md5, log
        self.prefer_default, self.prefer_per = prefer or ('pc', {})
        self.entries_mode = entries_mode
        self.approx_mode = approx_mode      # 'exact' (default): the PC model stays only when byte-identical or draw-equal; 'arm': the models whose uv / plane differ come from the ARM; 'pc': all PC (pc-approximate)
        self.tol = tol or M.Tol()
        self.port_extra = port_extra
        self.jobs = jobs
        self.verdicts = verdicts
        self.ui_tol = ui_tol
        if isinstance(arm_root, (str, bytes, os.PathLike)):
            self.root = os.path.join(work, 'arm')
            os.makedirs(self.root, exist_ok=True)
            self.arm = SS.DirSource(os.path.abspath(arm_root), os.path.join(self.root, 'arm_inventory.tsv'))
        else:
            self.arm = arm_root
            self.root = os.path.join(work, 'armpack' if self.arm.kind == 'pack' else 'arm')
            os.makedirs(self.root, exist_ok=True)
        self.arm_root = self.arm.root
        self.is_pack = self.arm.kind == 'pack'
        self.P = L.Prep(pc_root, pc_md5, self.arm, self.root, log=log, levels=self.levels, layout_arm=self.layout_arm)
        self.cache = os.path.join(work, 'pc_product')
        self.grades = None
        self.meta_dir = None
        self.placement = None
        self._ui_ids = None

    # -- configuration ---------------------------------------------------------------------------------------------
    @property
    def layout_arm(self):
        return bool(self.levels & {'entries', 'texels'})

    def token(self):
        return 'supp%d:%s:%s:%s:%s%s' % (SUPP_VERSION, ','.join(sorted(self.levels)), self.entries_mode, self.tol.key(), '%g' % self.ui_tol,
                                         (':approx-' + self.approx_mode) if self.approx_mode != 'pc' else '')

    def preference(self, klass, out_rel=''):
        """'pc' | 'arm' for a class / path (longest matching prefix wins)"""
        best, val = -1, self.prefer_default
        for k, v in self.prefer_per.items():
            if klass.lower() == k or klass.lower().startswith(k + '.') or out_rel.lower() == k:
                if len(k) > best:
                    best, val = len(k), v
        return val

    def check_arm(self, manifest):
        """compare the ARM Data directory (or the pack's file index) with the reference manifest: files present, sizes"""
        return self.arm.check(manifest)

    # -- the ARM-derived chain -------------------------------------------------------------------------------------
    def prepare(self, manifest, want_cars=True, want_lines=True, only_cars=None, only_lines=None):
        """run the ARM-derived task graph; -> (placement dir or None, metadata dir).  want_cars / want_lines: which atlas families the run builds
        (the chain is limited to what `--only` / `--aar-only` select); only_cars / only_lines: developer switch, restrict to named car sections /
        lines (the other archives then have no placement map and come from the files level).  With an ARM pack the graph is not run: its results
        (the placement maps, the uv exceptions, the ui / plane id / sky tables) are restored from the pack, after the fingerprints of the PC inputs
        the pack was made for have been compared with this run's"""
        from aar import supp_layout as L
        want_layout = self.layout_arm
        want_ui = 'meta' in self.levels or 'entries' in self.levels
        want_sky = 'meta' in self.levels and 'entries' not in self.levels
        want_planeids = 'meta' in self.levels and not self.layout_arm
        exc = 'meta' in self.levels and want_layout
        tasks = L.build_tasks(self.P, only_cars=only_cars, only_lines=only_lines, want_cars=want_layout and want_cars,
                              want_lines=want_layout and want_lines, want_meta_ui=want_ui, want_planeids=want_planeids,
                              want_sky=want_sky, exc=exc)
        if self.is_pack:
            self.arm.restore_chain(self.P, tasks, want_layout=want_layout, exc=exc, want_ui=want_ui, want_planeids=want_planeids,
                                   want_sky=want_sky, log=self.log)
        else:
            res = L.run_tasks(self.P, tasks, workers=self.jobs, log=self.log)
            errs = {k: v['error'] for k, v in res.items() if v.get('error')}
            if errs:
                for k, v in sorted(errs.items())[:10]:
                    self.log('  ARM chain ERROR %s: %s' % (k, v))
                raise RuntimeError('%d ARM-derived tasks failed' % len(errs))
            if getattr(self.arm, 'recorder', None) is not None:
                self.arm.recorder.chain(self, tasks)
        self.placement = self.P.layout if want_layout else None
        self.meta_dir = self.P.meta
        return self.placement, self.meta_dir

    # -- PC product cache ------------------------------------------------------------------------------------------
    def _pc_key(self, ctx, job, base_version):
        srcs = [[s.lower(), ctx.pc_md5.get(s.lower(), '')] for s in job.sources]
        return hashlib.sha1(json.dumps([base_version, srcs, ctx.compress], sort_keys=True).encode()).hexdigest()

    def _cache_get(self, out_rel, key):
        p = os.path.join(self.cache, out_rel)
        try:
            with open(p + '.key') as f:
                k = json.load(f)
            if k.get('key') == key:
                with open(p, 'rb') as f:
                    return f.read(), k.get('info', {})
        except (OSError, ValueError):
            pass
        return None

    def _cache_put(self, out_rel, key, data, info):
        p = os.path.join(self.cache, out_rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        tmp = p + '.part'
        with open(tmp, 'wb') as f:
            f.write(data)
        os.replace(tmp, p)
        tmp = p + '.key.part'          # replaced, not rewritten in place: a hard-link copy of a work directory stays independent
        with open(tmp, 'w') as f:
            json.dump({'key': key, 'info': {k: v for k, v in info.items() if k in ('status', 'note')}}, f)
        os.replace(tmp, p + '.key')

    # -- jobs ------------------------------------------------------------------------------------------------------
    def wrap_jobs(self, job_list):
        n = 0
        for j in job_list:
            if j.klass.startswith(('aar.', 'ui.')) and self.arm.has(j.out_rel):
                self._wrap(j)
                n += 1
            elif j.klass in ('cddata.trm', 'cddata.trm2') and 'entries' in self.levels and self.arm.has(j.out_rel):
                self._wrap(j)            # entry 0 (the texture directory the PC data cannot give) comes from the ARM file
                n += 1
        self.arm.save()
        return n

    def _wrap(self, job):
        inner = job.produce
        base_version = getattr(job, 'version', 0)
        S = self
        arm_md5 = self.arm.md5(job.out_rel)
        tag = self.arm.pack_tag()
        job.version = '%s:%s:%s' % (base_version, self.token(), arm_md5) + (':' + tag if tag else '')

        def produce(ctx):
            key = S._pc_key(ctx, job, base_version)
            got = S._cache_get(job.out_rel, key)
            if got is None:
                res = inner(ctx)
                data, info = res if isinstance(res, tuple) else (res, {})
                S._cache_put(job.out_rel, key, data, info)
            else:
                data, info = got
            return S.finish(ctx, job, data, info)
        job.produce = produce

    def finish(self, ctx, job, pc_bytes, pc_info):
        from aar import supp_entries as E
        src = self.arm
        arm_md5 = src.md5(job.out_rel)
        if job.klass == 'ui.atx':
            new, prov = self._finish_ui(job, pc_bytes, src.file_bytes(job.out_rel))
        elif job.klass in ('cddata.trm', 'cddata.trm2'):
            new, prov = self._finish_trm(pc_bytes, src.trm_view(job.out_rel, pc_bytes))
        else:
            grades = None
            gp = os.path.join(self.meta_dir, 'sky_grades.json') if self.meta_dir else None
            if job.out_rel == 'BGTexture.aar' and gp and os.path.exists(gp) and 'meta' in self.levels and 'entries' not in self.levels:
                with open(gp) as f:
                    grades = json.load(f)
            new, prov = E.finish_archive(self, job.out_rel, pc_bytes, src.archive_view(job.out_rel, pc_bytes), grades)
        d = prov.to_dict()
        d['class'] = job.klass
        parts_arm = prov.entries['arm-supplement'] + prov.blocks['arm-supplement'] + prov.children['arm-supplement']
        parts_pc = prov.entries['pc'] + prov.entries['pc-approximate'] + prov.blocks['pc'] + prov.children['pc']
        if hashlib.md5(new).hexdigest() == arm_md5:
            status = 'identical'
            # a file that ends up equal to the ARM file is `arm` only when nothing of it came from the PC data (PC entries / blocks that are
            # byte-equal to the ARM's still count as PC-derived: `hybrid`)
            d['source'] = ('hybrid' if parts_pc else 'arm') if parts_arm else 'pc'
        elif parts_arm:
            status = 'supplemented'
            d['source'] = 'hybrid'
        else:
            status = pc_info.get('status', 'converted')
            d['source'] = 'pc'
        note = (pc_info.get('note', '') + ' [supplement: ' + ', '.join('%s %d' % kv for kv in sorted(prov.entries.items()) if kv[1]) +
                ('; blocks pc %d / arm %d / empty %d' % (prov.blocks['pc'], prov.blocks['arm-supplement'], prov.blocks['empty']) if prov.blocks['total'] else '') + ']').strip()
        return new, {'status': status, 'note': note, 'prov': d}

    def _finish_trm(self, pc_bytes, arm):
        """cddata/trm[2]/<Sec>.dat: the PC conversion (entries 1..4 of the ARM form, byte-exact) with the ARM file's entry 0 (the one-entry texture
        directory: ARM pixels the PC textures cannot give; the PC build writes a neutral placeholder there).  `arm`: a trm view of
        `aar/supp_source.py` (the ARM file's entry facts)"""
        import allz
        import model_conv as mc
        from aar import supp_entries as E
        from aar import supp_source as SS
        if isinstance(arm, (bytes, bytearray)):
            arm = SS.DirTrm(bytes(arm))
        prov = E.Prov()
        pc = allz.decompress(pc_bytes) if allz.is_allz(pc_bytes) else pc_bytes
        pe = mc.dat_split(pc)
        if len(pe) != arm.n:
            prov.entries['arm-supplement'] = arm.n
            res = arm.whole()
        else:
            out = []
            for i, p in enumerate(pe):
                eq = arm.entry_equal(i, p)
                if i == 0 and not eq:
                    out.append(arm.entry0())
                    prov.label(i, 'arm-supplement', 'texture directory (entry 0) from the ARM file')
                elif eq:
                    out.append(p)
                    prov.label(i, 'pc')
                else:
                    out.append(p)
                    prov.label(i, 'pc-approximate', 'entry differs from the ARM file')
            new = mc.dat_build(out)
            if arm.matches(new):
                res = arm.finish_equal(new)
            else:
                res = allz.compress(new) if arm.allz else new
        arm.finished()
        return res, prov

    def _ui_ids_pc(self):
        if self._ui_ids is None:
            from aar import textures_ui as U
            self._ui_ids = set(U.alias_records().keys())
        return self._ui_ids

    def _finish_ui(self, job, pc_bytes, arm_bytes):
        """the ui sheets: the ARM file is the base (descriptor table and pixels), `arm_bytes` = the whole ARM file"""
        import allz
        from aar import supp_entries as E
        from aar import supp_merge as M
        prov = E.Prov()
        if 'entries' not in self.levels:
            prov.children['pc'] = 0
            return pc_bytes, prov
        arm_allz = allz.is_allz(arm_bytes)
        arm_body = allz.decompress(arm_bytes) if arm_allz else arm_bytes
        pc_body = allz.decompress(pc_bytes) if allz.is_allz(pc_bytes) else pc_bytes
        pcids = self._ui_ids_pc()
        tol = self.ui_tol

        def decide(k, pa, aa):
            import numpy as np
            if k['id'] not in pcids:
                return 'arm'
            r = float(np.sqrt(((pa.astype(np.float32) - aa.astype(np.float32)) ** 2).mean()))
            return 'pc' if r <= tol else 'arm'
        try:
            body, why, rms = M.merge_ui(pc_body, arm_body, decide)
        except M.SuppError:
            prov.children['arm-supplement'] = len(M.ui_children(arm_body))
            return arm_bytes, prov
        for cid, v in why.items():
            prov.children['pc' if v == 'pc' else 'arm-supplement'] += 1
            if v != 'pc':
                prov.ids[cid] = 'arm-supplement'
        prov.entries['pc' if any(v == 'pc' for v in why.values()) else 'arm-supplement'] += 1
        prov.detail['ui child rms (pc children)'] = round(max([rms[c] for c, v in why.items() if v == 'pc'] or [0.0]), 1)
        if all(v == 'arm' for v in why.values()):
            return arm_bytes, prov
        return (allz.compress(body) if arm_allz else body), prov

    # -- files ---------------------------------------------------------------------------------------------------
    def want_file(self, rel, ent):
        """whether `rel` (an expected file the PC data did not produce) is copied from the ARM Data under the `files` level"""
        if 'files' not in self.levels:
            return False, 'level files is off'
        if ent.klass == 'port.extra':
            if self.port_extra == 'all':
                return True, ''
            if self.port_extra == 'table' and os.path.basename(rel) == PORT_TABLE and self.layout_arm:
                return True, ''
            return False, 'port.extra: not a file of the shipped ARM build (porting artefact)'
        return True, ''


# ---------------------------------------------------------------------------------------------------------------------
# provenance report
# ---------------------------------------------------------------------------------------------------------------------
def _file_record(path, ent, detail, produced, prefer_arm_files):
    st = detail.get(path)
    r = produced.get(path) or {}
    rec = {'class': ent.klass}
    if st == 'missing':
        rec['source'] = 'missing'
    elif st == 'fallback':
        rec['source'] = 'arm'
        rec['why'] = 'prefer arm' if path in prefer_arm_files else 'no PC route / files level'
    elif r.get('prov'):
        rec.update(r['prov'])
        rec['source'] = r['prov'].get('source', 'pc')
        if st == 'placeholder':
            rec['source'] = 'placeholder'
    elif st == 'placeholder':
        rec['source'] = 'placeholder'
    else:
        rec['source'] = 'pc'
    rec['status'] = st
    return rec


def build_provenance(supp, arm_manifest, detail, produced, missing_why, prefer_arm_files):
    files, by = {}, collections.OrderedDict()
    for path, ent in sorted(arm_manifest.items()):
        if path not in detail:
            continue
        rec = _file_record(path, ent, detail, produced, prefer_arm_files)
        if rec['source'] == 'missing' and path in missing_why:
            rec['why'] = missing_why[path]
        files[path] = rec
        c = by.setdefault(ent.klass, {'files': 0, 'pc': 0, 'hybrid': 0, 'arm': 0, 'placeholder': 0, 'missing': 0, 'bytes_pc': 0, 'bytes_arm': 0,
                                      'bytes_hybrid': 0, 'entries': collections.Counter(), 'blocks': collections.Counter(),
                                      'children': collections.Counter()})
        c['files'] += 1
        c[rec['source']] += 1
        size = produced.get(path, {}).get('size') or ent.size
        if rec['source'] in ('pc', 'hybrid', 'arm'):
            c['bytes_' + rec['source']] += size
        for k, v in rec.get('entries', {}).items():
            c['entries'][k] += v
        for k, v in rec.get('blocks', {}).items():
            c['blocks'][k] += v
        for k, v in rec.get('children', {}).items():
            c['children'][k] += v
    for c in by.values():
        for k in ('entries', 'blocks', 'children'):
            c[k] = dict(c[k])
    levels = sorted(supp.levels)
    is_pack = getattr(supp, 'is_pack', False)
    cfg = {'levels': levels, 'prefer': {'default': supp.prefer_default, 'per_class': supp.prefer_per},
           'entries': supp.entries_mode, 'texel_tolerance': supp.tol.key(), 'port_extra': supp.port_extra,
           'layout': ('arm (restored from the ARM pack)' if is_pack else 'arm (measured in this run)') if supp.layout_arm else 'pc (generated)'}
    if getattr(supp, 'approx_mode', 'pc') != 'pc':
        cfg['approx'] = supp.approx_mode           # absent = pc (the report of a build of the older default is unchanged)
    if is_pack:
        pm = supp.arm.m['params']
        cfg['arm_pack'] = {'id': supp.arm.pack_tag(), 'tolerance': pm['tolerance'], 'entries': pm['entries'], 'media': pm['media']}
    return {'config': cfg, 'by_class': by, 'files': files}


def print_provenance(prov, log):
    cfg = prov['config']
    log('provenance (levels %s, layout %s, prefer %s, texel tolerance %s)' % (','.join(cfg['levels']), cfg['layout'],
                                                                               cfg['prefer']['default'], cfg['texel_tolerance']))
    log('%-16s %6s %6s %7s %5s %6s %7s | %-34s | %s' % ('class', 'files', 'pc', 'hybrid', 'arm', 'placeh', 'missing',
                                                        'entries pc/approx/arm/ph/missing', 'atlas blocks pc / arm / empty (pc share of content)'))
    tot = collections.Counter()
    for k, c in prov['by_class'].items():
        e = c['entries']
        b = c['blocks']
        es = '%d/%d/%d/%d/%d' % (e.get('pc', 0), e.get('pc-approximate', 0), e.get('arm-supplement', 0), e.get('placeholder', 0), e.get('missing', 0)) \
            if e else '-'
        bs = '-'
        if b:
            content = b.get('pc', 0) + b.get('arm-supplement', 0)
            bs = '%d / %d / %d (%.1f %%)' % (b.get('pc', 0), b.get('arm-supplement', 0), b.get('empty', 0), 100.0 * b.get('pc', 0) / max(1, content))
        log('%-16s %6d %6d %7d %5d %6d %7d | %-34s | %s' % (k, c['files'], c['pc'], c['hybrid'], c['arm'], c['placeholder'], c['missing'], es, bs))
        for f in ('files', 'pc', 'hybrid', 'arm', 'placeholder', 'missing'):
            tot[f] += c[f]
        for lab, v in e.items():
            tot['e:' + lab] += v
        for lab, v in b.items():
            tot['b:' + lab] += v
    content = tot['b:pc'] + tot['b:arm-supplement']
    log('%-16s %6d %6d %7d %5d %6d %7d | %-34s | %d / %d / %d (%.1f %%)' % (
        'TOTAL', tot['files'], tot['pc'], tot['hybrid'], tot['arm'], tot['placeholder'], tot['missing'],
        '%d/%d/%d/%d/%d' % (tot['e:pc'], tot['e:pc-approximate'], tot['e:arm-supplement'], tot['e:placeholder'], tot['e:missing']),
        tot['b:pc'], tot['b:arm-supplement'], tot['b:empty'], 100.0 * tot['b:pc'] / max(1, content)))
    miss = [p for p, r in prov['files'].items() if r['source'] == 'missing']
    if miss:
        log('missing (%d): %s' % (len(miss), ', '.join(miss[:12]) + (' ...' if len(miss) > 12 else '')))
