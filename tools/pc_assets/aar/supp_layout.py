"""Supplement mode, part 2: the ARM-derived intermediate data, computed INSIDE the driver run from the owner's ARM Data (`--arm-data`).

The atlas layout of the ARM build (which PC image sits where in which plane, with which ids), the uv exceptions of the car models and the
small metadata tables are measured on the ARM files by committed code (modules B / C2 / CA: `textures_place`, `models_carfit`,
`models_carcensus`, `textures_placeholder`).  Until now a developer ran those commands by hand and passed the resulting directories to the
driver; here every step is a TASK of a resumable graph with an input fingerprint, run by the driver itself into `WORK/arm/`:

    car.<Sec>.<D|N>   textures_place.place_archive       the car atlas placement (186 maps)            reads the ARM atlas, the PC pack
    line.<Line>.D     textures_place.place_line          the map atlas placement (image search)       reads the ARM planes, the sectxm packs
    line.<Line>.N     textures_place.place_line_variant  the night planes derived from the day layout
    carfit.<Sec>      models_carfit.fit_archive          the completed car maps (C2: `uvfit` records, `tx_blocks`)  reads the ARM car models
    carmap.<Sec>      models_carcensus.exceptions        `uv_exc`: the ARM uv of the vertices no PC rule reproduces (optional)
    meta.ui           textures_placeholder               ui child tables (ids / rectangles / centres)
    meta.planeids     arm_metadata.gen_plane_ids         plane entry ids (only needed with a generated layout)
    meta.sky          textures_special.fit_sky_grades    the grade of the six re-graded skies (only without the entries level)

Nothing is committed and nothing is written outside `WORK/arm/`; a task is skipped when its fingerprint (code of the modules it runs, md5 of
the ARM files and PC files it reads, parameters, fingerprints of the tasks it depends on) and its outputs are unchanged.  `run_tasks` executes
the graph with a fork pool (`--jobs`), longest tasks first.  Not ported (hours of CPU and manual choices, and the texel merge covers their
atlas effect): the T / MA / CA gap passes (`textures_variant`, `textures_census`, `textures_mdb`) and the livery tier: the base maps leave
about 8.5 % of the map-plane texels unexplained (3.07 % after those passes); those texels become ARM blocks.
"""

import hashlib
import json
import multiprocessing
import os
import sys
import time
import traceback

_HERE = os.path.dirname(os.path.abspath(__file__))
_TOOLS = os.path.dirname(_HERE)
if _TOOLS not in sys.path:
    sys.path.insert(0, _TOOLS)

CHAIN_VERSION = 1
# modules the chain executes (their sources are part of every task's fingerprint)
CHAIN_MODULES = ['textures_place', 'textures_oracle', 'textures', 'textures_etc1', 'libetc', 'libaar', 'libalms',
                 'models_carfit', 'models_carcensus', 'models_cars', 'models_geom', 'models_alms', 'models_ps2', 'models',
                 'textures_placeholder', 'textures_special', 'textures_build', 'textures_ids', 'models_carnames']


def code_hash(mods=CHAIN_MODULES):
    h = hashlib.sha1(('chain%d' % CHAIN_VERSION).encode())
    for m in sorted(mods):
        p = os.path.join(_HERE, m + '.py')
        if os.path.exists(p):
            with open(p, 'rb') as f:
                h.update(m.encode() + f.read())
    return h.hexdigest()[:16]


def _dump(obj, path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + '.part'
    with open(tmp, 'w') as f:
        json.dump(obj, f)
    os.replace(tmp, path)


def _load(path):
    with open(path) as f:
        return json.load(f)


class ArmFiles:
    """the owner's ARM Data directory: md5 of every file (cached by size + mtime in a tsv inside WORK/arm)"""

    def __init__(self, root, cache_path):
        self.root = root
        self.cache_path = cache_path
        self._md5 = {}
        self._rows = {}
        try:
            with open(cache_path) as f:
                for line in f:
                    t = line.rstrip('\n').split('\t')
                    if len(t) == 4:
                        self._rows[t[0]] = (int(t[1]), int(t[2]), t[3])
        except OSError:
            pass
        self._dirty = False

    def path(self, rel):
        return os.path.join(self.root, rel)

    def has(self, rel):
        return os.path.isfile(self.path(rel))

    def md5(self, rel):
        v = self._md5.get(rel)
        if v:
            return v
        p = self.path(rel)
        st = os.stat(p)
        row = self._rows.get(rel)
        if row and row[0] == st.st_size and row[1] == st.st_mtime_ns:
            v = row[2]
        else:
            h = hashlib.md5()
            with open(p, 'rb') as f:
                for b in iter(lambda: f.read(1 << 20), b''):
                    h.update(b)
            v = h.hexdigest()
            self._rows[rel] = (st.st_size, st.st_mtime_ns, v)
            self._dirty = True
        self._md5[rel] = v
        return v

    def save(self):
        if not self._dirty:
            return
        os.makedirs(os.path.dirname(self.cache_path), exist_ok=True)
        tmp = self.cache_path + '.part'
        with open(tmp, 'w') as f:
            for k in sorted(self._rows):
                r = self._rows[k]
                f.write('%s\t%d\t%d\t%s\n' % (k, r[0], r[1], r[2]))
        os.replace(tmp, self.cache_path)
        self._dirty = False

    def listdir(self, pattern=None):
        import re
        names = sorted(os.listdir(self.root))
        return [n for n in names if re.match(pattern, n)] if pattern else names


class Prep:
    """directories and inputs of the ARM-derived chain"""

    def __init__(self, pc_root, pc_md5, arm, root, log=print, levels=('files', 'meta', 'entries', 'texels'), layout_arm=True):
        self.pc_root, self.pc_md5, self.arm, self.root, self.log = pc_root, pc_md5, arm, root, log
        self.levels = set(levels)
        self.layout_arm = layout_arm
        self.stage1 = os.path.join(root, 'stage1')
        self.c2 = os.path.join(root, 'c2')
        self.layout = os.path.join(root, 'layout')
        self.meta = os.path.join(root, 'meta')

    def pc_group(self, prefix, name_filter=None):
        """fingerprint of the PC files below `prefix` (case-insensitive prefix, optional predicate on the file name)"""
        p = prefix.lower().rstrip('/') + '/'
        rows = sorted((k, v) for k, v in self.pc_md5.items() if k.startswith(p) and (name_filter is None or name_filter(k)))
        return hashlib.sha1(json.dumps(rows).encode()).hexdigest()[:16]

    def pc_file(self, rel):
        return self.pc_md5.get(rel.lower(), '')


class Task:
    def __init__(self, name, fn, args=(), deps=(), reads_arm=(), reads_pc=(), outputs=(), cost=1.0, params=None, mods=None):
        self.name, self.fn, self.args, self.deps = name, fn, tuple(args), tuple(deps)
        self.reads_arm, self.reads_pc, self.outputs = tuple(reads_arm), tuple(reads_pc), tuple(outputs)
        self.cost = cost
        self.params = params or {}
        self.mods = mods
        self.fp = None


# ---------------------------------------------------------------------------------------------------------------------
# task bodies (run in a forked worker; `P` = the Prep)
# ---------------------------------------------------------------------------------------------------------------------
def _t_car(P, sec, v):
    from aar import textures_place as pl
    arch = '%sTex%s.aar' % (sec, v)
    d = pl.place_archive(P.arm.root, arch, pl.car_sources(P.pc_root, sec, v == 'N'))
    _dump(d, os.path.join(P.stage1, arch[:-4] + '.json'))


def _t_line_d(P, line):
    from aar import textures_place as pl
    name = '%sTextureD' % line
    ck = os.path.join(P.root, 'checkpoint', '.stage1_%s.json' % name)
    os.makedirs(os.path.dirname(ck), exist_ok=True)
    index, per = pl.place_line(P.pc_root, P.arm.root, line, 'D', checkpoint=ck)
    _dump(index, os.path.join(P.layout, name + '.index.json'))
    for arch, d in per.items():
        _dump(d, os.path.join(P.layout, arch[:-4] + '.json'))


def _t_line_n(P, line):
    from aar import textures_place as pl
    bi = _load(os.path.join(P.layout, '%sTextureD.index.json' % line))
    bp = {x: _load(os.path.join(P.layout, x[:-4] + '.json')) for x in bi['archives']}
    index, per = pl.place_line_variant(P.pc_root, P.arm.root, line, 'N', bi, bp)
    _dump(index, os.path.join(P.layout, '%sTextureN.index.json' % line))
    for arch, d in per.items():
        _dump(d, os.path.join(P.layout, arch[:-4] + '.json'))


def _t_carfit(P, sec):
    from aar import models_carfit as F
    placement = _load(os.path.join(P.stage1, sec + 'TexD.json'))
    pl, rep = F.fit_archive(P.pc_root, sec, F.arm_alms(P.arm.root, sec), placement)
    _dump(pl, os.path.join(P.c2, sec + 'TexD.json'))
    npath = os.path.join(P.stage1, sec + 'TexN.json')
    if os.path.exists(npath):
        npl, _nadd = F.night_overlay(P.pc_root, sec, pl, _load(npath))
        _dump(npl, os.path.join(P.c2, sec + 'TexN.json'))


def _t_carmap(P, sec, exc):
    """the final car maps of the layout: the completed maps, the day map with the `uv_exc` table when `exc`"""
    d = _load(os.path.join(P.c2, sec + 'TexD.json'))
    if exc:
        from aar import models as M
        from aar import models_carcensus as CC
        allnames = M.car_names(P.pc_root)
        # vertex_rows reads <dir>/<Sec>TexD.json: the completed maps are the c2 directory
        rows, _cp = CC.vertex_rows(P.pc_root, P.arm.root, sec, allnames.index(sec), P.c2)
        d['uv_exc'] = CC.exceptions(rows)
    _dump(d, os.path.join(P.layout, sec + 'TexD.json'))
    npath = os.path.join(P.c2, sec + 'TexN.json')
    if os.path.exists(npath):
        _dump(_load(npath), os.path.join(P.layout, sec + 'TexN.json'))


def _t_meta_ui(P):
    from aar import textures_placeholder as ph
    os.makedirs(P.meta, exist_ok=True)
    ph.write_ui_table(ph.ui_children_from_arm(P.arm.root), os.path.join(P.meta, 'ui_children.json'))


def _t_meta_planeids(P):
    from aar import arm_metadata as AM
    _dump(AM.gen_plane_ids(P.arm.root), os.path.join(P.meta, 'plane_ids.json'))


def _t_meta_sky(P):
    from aar import textures_special as sp
    _dump(sp.fit_sky_grades(P.arm.root, P.pc_root), os.path.join(P.meta, 'sky_grades.json'))


# ---------------------------------------------------------------------------------------------------------------------
# the graph
# ---------------------------------------------------------------------------------------------------------------------
LINES = ['YamanoteA', 'YamanoteB', 'Osaka', 'Tokaido', 'Chuo', 'Join']
LINE_AREAS = {'YamanoteA': ['yamanoteA'], 'YamanoteB': ['yamanoteB'], 'Osaka': ['osakaA', 'osakaB'], 'Tokaido': ['tokaido'],
              'Chuo': ['chuoA'], 'Join': ['join']}


def _map_arm_files(arm, line, v):
    return ['%sTexture%s%d.aar' % (line, v, k) for k in range(16) if arm.has('%sTexture%s%d.aar' % (line, v, k))]


def build_tasks(P, only_cars=None, only_lines=None, want_cars=True, want_lines=True, want_meta_ui=True, want_planeids=False, want_sky=False, exc=True):
    """-> {name: Task}.  want_cars / want_lines: the placement maps of the car atlases / of the map atlases (the ARM layout); exc: add `uv_exc` to the car maps"""
    tasks = {}
    arm = P.arm
    cars = sorted(f[:-4] for f in os.listdir(os.path.join(P.pc_root, 'cddata', 'trm')) if f.lower().endswith('.dat'))
    if only_cars is not None:
        cars = [c for c in cars if c in only_cars]
    trm_group = P.pc_group('cddata/trm') + P.pc_group('cddata/trm2')
    if want_cars:
        for sec in cars:
            for v in 'DN':
                f = '%sTex%s.aar' % (sec, v)
                if not arm.has(f):
                    continue
                t = Task('car.%s.%s' % (sec, v), _t_car, (sec, v), reads_arm=[f],
                         reads_pc=[P.pc_file('cddata/%s/%s.dat' % ('trm2' if v == 'N' else 'trm', sec))],
                         outputs=['stage1/%sTex%s.json' % (sec, v)], cost=0.2)
                tasks[t.name] = t
            if arm.has(sec + '.aar') and ('car.%s.D' % sec) in tasks:
                deps = ['car.%s.D' % sec] + (['car.%s.N' % sec] if ('car.%s.N' % sec) in tasks else [])
                t = Task('carfit.%s' % sec, _t_carfit, (sec,), deps=deps, reads_arm=[sec + '.aar'], reads_pc=[trm_group],
                         outputs=['c2/%sTexD.json' % sec], cost=0.3)
                tasks[t.name] = t
                t = Task('carmap.%s' % sec, _t_carmap, (sec, exc), deps=['carfit.%s' % sec], reads_arm=[sec + '.aar'], reads_pc=[trm_group],
                         outputs=['layout/%sTexD.json' % sec], cost=0.4, params={'exc': bool(exc)})
                tasks[t.name] = t
    if want_lines:
        for line in LINES:
            if only_lines is not None and line not in only_lines:
                continue
            for v in 'DN':
                files = _map_arm_files(arm, line, v)
                if not files:
                    continue
                areas = LINE_AREAS[line]
                pcg = ''.join(P.pc_group('cddata/mapdata/' + (a if line == 'Join' else '%s_%s' % (a, v)),
                                         lambda k: os.path.basename(k).startswith('sectxm')) for a in areas)
                if v == 'D':
                    t = Task('line.%s.D' % line, _t_line_d, (line,), reads_arm=files, reads_pc=[pcg],
                             outputs=['layout/%sTextureD.index.json' % line], cost=60.0)
                else:
                    if ('line.%s.D' % line) not in tasks:
                        continue
                    t = Task('line.%s.N' % line, _t_line_n, (line,), deps=['line.%s.D' % line], reads_arm=files, reads_pc=[pcg],
                             outputs=['layout/%sTextureN.index.json' % line], cost=8.0)
                tasks[t.name] = t
    if want_meta_ui:
        tasks['meta.ui'] = Task('meta.ui', _t_meta_ui, reads_arm=['DiaThumb.atx', 'OptionMenu.atx', 'TitleMenu.atx', 'Warning.atx'],
                                outputs=['meta/ui_children.json'], cost=0.1)
    if want_planeids:
        names = arm.listdir(r'^(YamanoteA|YamanoteB|Chuo|Osaka|Tokaido|Join)Texture[DN]\d\.aar$')
        tasks['meta.planeids'] = Task('meta.planeids', _t_meta_planeids, reads_arm=names, outputs=['meta/plane_ids.json'], cost=0.5)
    if want_sky:
        tasks['meta.sky'] = Task('meta.sky', _t_meta_sky, reads_arm=['BGTexture.aar'], reads_pc=[P.pc_group('cddata/bg')],
                                 outputs=['meta/sky_grades.json'], cost=0.5)
    return tasks


# ---------------------------------------------------------------------------------------------------------------------
# runner
# ---------------------------------------------------------------------------------------------------------------------
_PG = {}


def _fingerprint(P, t, tasks, code):
    parts = [t.name, code if t.mods is None else code_hash(t.mods), t.params, [(f, P.arm.md5(f)) for f in t.reads_arm], list(t.reads_pc),
             [tasks[d].fp for d in t.deps]]
    return hashlib.sha1(json.dumps(parts, sort_keys=True).encode()).hexdigest()


def _run_one(name):
    t = _PG['tasks'][name]
    P = _PG['P']
    t0 = time.time()
    try:
        t.fn(P, *t.args)
    except Exception as e:      # noqa: BLE001
        return name, {'error': '%s: %s' % (type(e).__name__, e), 'trace': traceback.format_exc(limit=6)}
    return name, {'secs': round(time.time() - t0, 1)}


def run_tasks(P, tasks, workers=2, log=print, state_path=None):
    """Execute the graph.  -> {task name: result dict}; a task whose fingerprint and outputs are unchanged is skipped (result['skipped'])."""
    code = code_hash()
    state = {}
    state_path = state_path or os.path.join(P.root, 'prep_state.json')
    try:
        state = _load(state_path)
    except Exception:      # noqa: BLE001
        state = {}
    # topological fingerprints
    order, seen = [], set()

    def visit(n):
        if n in seen:
            return
        seen.add(n)
        for d in tasks[n].deps:
            visit(d)
        order.append(n)
    for n in sorted(tasks):
        visit(n)
    for n in order:
        tasks[n].fp = _fingerprint(P, tasks[n], tasks, code)
    P.arm.save()
    results, done, failed = {}, set(), set()
    for n in order:
        t = tasks[n]
        if state.get(n, {}).get('fp') == t.fp and all(os.path.exists(os.path.join(P.root, o)) for o in t.outputs):
            results[n] = {'skipped': True}
            done.add(n)
    todo = [n for n in order if n not in done]
    log('      ARM-derived chain: %d tasks, %d up to date, %d to run (%s)' % (len(tasks), len(done), len(todo), ', '.join(sorted({n.split('.')[0] for n in todo})) or '-'))
    if not todo:
        return results
    _PG.update(P=P, tasks=tasks)
    use_pool = workers > 1 and 'fork' in multiprocessing.get_all_start_methods()
    pending = set(todo)
    running = {}
    t_start = time.time()
    pool = multiprocessing.get_context('fork').Pool(workers) if use_pool else None

    def save():
        for n, r in results.items():
            if not r.get('error') and not r.get('skipped'):
                state[n] = {'fp': tasks[n].fp, 'secs': r.get('secs')}
        _dump(state, state_path)

    try:
        while pending or running:
            ready = sorted((n for n in pending if all(d in done for d in tasks[n].deps)), key=lambda n: -tasks[n].cost)
            for n in ready:
                if any(d in failed for d in tasks[n].deps):
                    pending.discard(n)
                    failed.add(n)
                    results[n] = {'error': 'dependency failed'}
                    continue
                if pool is not None and len(running) >= workers:
                    break
                pending.discard(n)
                if pool is None:
                    nm, r = _run_one(n)
                    results[nm] = r
                    (failed if r.get('error') else done).add(nm)
                    if r.get('error'):
                        log('  ERROR %s: %s' % (nm, r['error']))
                else:
                    running[n] = pool.apply_async(_run_one, (n,))
            for n in list(running):
                if running[n].ready():
                    nm, r = running.pop(n).get()
                    results[nm] = r
                    (failed if r.get('error') else done).add(nm)
                    if r.get('error'):
                        log('  ERROR %s: %s' % (nm, r['error']))
                    nd = sum(1 for x in results.values() if not x.get('skipped'))
                    if nd % 20 == 0 or nm.startswith('line.'):
                        log('      %s done (%d of %d tasks, %.0f s)' % (nm, nd, len(todo), time.time() - t_start))
                    save()
            if running:
                time.sleep(0.5)
            elif pending and not any(all(d in done for d in tasks[n].deps) for n in pending):
                for n in list(pending):
                    results[n] = {'error': 'unsatisfied dependency'}
                    failed.add(n)
                pending.clear()
    finally:
        if pool is not None:
            pool.close()
            pool.join()
    save()
    return results
