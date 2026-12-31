"""`*.aar` / `*.atx` of the ARM build rebuilt from the PC release's data (converter module of
pc_iso_to_arm_data.py, switched on with --rebuild-aar).

Jobs follow the interface of jobs.py (one job per ARM file).  Everything here runs from the PC tree plus the
atlas PLACEMENT MAPS of module B (`<ARMArchive>.json`: where each decoded PC image sits in an ARM atlas; metadata
derived once from the owner's ARM files, never committed, passed with --aar-placement).  Without a map the file is
not produced (the driver then falls back to --fallback-arm-data, or reports it missing).

class            ARM files                      rebuilt from
aar.section      93 car model archives          cddata/trm/<Car>.dat (PS2 PDB records) + the car atlas placement (UVs)
aar.section_tex  186 car atlases (TexD / TexN)  cddata/trm[2]/<Car>.dat textures + placement, libetc encoder
aar.bg           BGTexture.aar                  cddata/bg/*.dat (exact / substitute / approximated entries, see note)
                 BG.aar BG0.aar BG1.aar         (re-authored sky meshes: no PC source, fallback)
aar.texture      map atlases (Yamanote A/B,     sectxm packs + placement   [module B; archive writer: W2]
                 Osaka, Tokaido, Chuo, Join)
aar.model        6 scenery model archives       areapac packs + placement  [module C; assembler: W1]
aar.effect       Effect.aar Rain.aar            sun_flare / rain packs     [W1 / W2]
ui.atx           4 Plug&Play UI atlases         marked placeholders (no PC source)

Status of a produced file (the driver's report): identical = byte-identical to the ARM file (by its md5 in the
manifest), equivalent = verified against the ARM file as the same pictures / geometry (needs --verify-against),
converted = rebuilt from the PC data, not verified, placeholder = a marked stand-in image.
"""

import hashlib
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)

from jobs import Job  # noqa: E402

CLASSES = {
    'aar.section': 'car model archives (ALMS + ALOD) from the PS2 train packs',
    'aar.section_tex': 'car texture atlases (ETC1 / EC1A) from the PS2 train textures',
    'aar.bg': 'BGTexture.aar (sky / face / placard textures); BG*.aar meshes are not derivable',
    'aar.texture': 'scenery texture atlases from the sectxm packs',
    'aar.model': 'scenery model archives from the areapac packs',
    'aar.effect': 'Effect.aar / Rain.aar',
    'ui.atx': 'Plug & Play UI atlases (marked placeholders; no PC source)',
}

CONV_VERSION = 2          # bump when the job logic of this file changes the produced bytes
_CFG = {'placement': None, 'extra_tables': None, 'quality': 'fast', 'aar_only': [], 'ui_atx': 'placeholder', 'threads': 1, 'layout': 'arm',
        'metadata': None, 'layout_dir': None}
STATUSES = ('identical', 'equivalent', 'converted', 'placeholder')


def configure(placement=None, quality='fast', aar_only=None, ui_atx='placeholder', threads=1, extra_tables=None, layout=None, metadata=None,
              layout_dir=None):
    """layout 'arm' = the atlas layout comes from placement maps measured on the ARM atlases (`placement`); 'pc' (default when no placement
    directory is given) = the layout is generated from the PC data alone (`aar.layout_pc`, cached in `layout_dir`).  metadata = optional JSON
    of small ARM-derived tables (`aar.arm_metadata`: map plane ids, ui child tables, alias source tables)."""
    layout = layout or ('arm' if placement else 'pc')
    _CFG.update(placement=placement, extra_tables=extra_tables, quality=quality, aar_only=list(aar_only or []), ui_atx=ui_atx,
                threads=threads, layout=layout, metadata=metadata, layout_dir=layout_dir)


def _selected(klass):
    only = _CFG['aar_only']
    return not only or any(klass == o or klass.startswith(o + '.') or o.startswith(klass + '.') for o in only)


_CODE_GROUPS = {          # which modules a class' output depends on (a change re-runs only these jobs)
    'models': ('models', 'libalms', 'libaar'),
    'textures': ('textures', 'libetc', 'etc1', 'libaar', 'libpack'),
}


def _code_version(group):
    """sha1 over the sources of the modules `group` depends on and of this file"""
    h = hashlib.sha1()
    d = os.path.join(HERE, 'aar')
    for fn in sorted(os.listdir(d)):
        if fn.endswith(('.py', '.c')) and fn.split('.')[0].split('_')[0] in _CODE_GROUPS[group] \
                or fn.split('.')[0] in _CODE_GROUPS[group]:
            with open(os.path.join(d, fn), 'rb') as f:
                h.update(fn.encode() + f.read())
    h.update(('conv%d' % CONV_VERSION).encode())
    return h.hexdigest()[:16]


def _md5_file(path):
    h = hashlib.md5()
    with open(path, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def _threads_env():
    os.environ['OMP_NUM_THREADS'] = str(max(1, int(_CFG.get('threads') or 1)))


def _arm_ref(ctx, rel):
    p = ctx.arm_path(rel) if ctx.arm_ref else None
    return p


# ---------------------------------------------------------------------------------------------------------------------
# verification against the owner's ARM file (only with --verify-against; the converter never reads it otherwise)
# ---------------------------------------------------------------------------------------------------------------------
CAR_VERIFY_VERSION = 2          # part of the car jobs' version: the criterion below decides the status stored in the state
CAR_EQUIV_SHARE = 0.9           # share of the blocks whose triangle set AND uv are exact that a car archive needs to be 'equivalent'


def _verify_car_models(ctx, rel, data):
    """'equivalent' needs more than module C's 'functional' verdict (same ids and the same triangle count in every block): at least
    CAR_EQUIV_SHARE of the blocks must also have the ARM triangle set (under vertex matching) and exact uv.  The uv are bounded by the
    placement maps (crops, unplaced flats, baked body sides): a 'functional' archive can still show wrong stripes on the car."""
    p = _arm_ref(ctx, rel)
    if not p or _CFG.get('layout') == 'pc':          # a generated layout differs from the ARM atlases by design: uv cannot be compared (layout_verify.py measures it)
        return None, ''
    from aar import libaar, models
    with open(p, 'rb') as f:
        arm = f.read()
    t = models.verify_car_archive(data, arm, libaar)
    v = models.verdict(t)
    nb = t['blocks'] or 1
    tri, uv = t['block triangle set equal'] / nb, t['block uv exact'] / nb
    ok = v in ('byte-identical', 'entry-identical') or (v == 'functional' and tri >= CAR_EQUIV_SHARE and uv >= CAR_EQUIV_SHARE)
    return ok, 'module verdict %s (ids==%s, %d blocks: triangle set equal %.0f %%, uv exact %.0f %%; equivalent needs both >= %.0f %%)' % (
        v, bool(t['ids identical']), t['blocks'], 100 * tri, 100 * uv, 100 * CAR_EQUIV_SHARE)


def _verify_texture_archive(ctx, rel, data, placement):
    p = _arm_ref(ctx, rel)
    if not p or _CFG.get('layout') == 'pc':          # see _verify_car_models
        return None, ''
    import tempfile
    from aar import textures_build as bd
    from aar import textures_oracle as orc
    with tempfile.NamedTemporaryFile(prefix='aarv_', dir=os.environ.get('AAR_CACHE_DIR') or None,
                                     suffix='.aar', delete=True) as tf:
        tf.write(data)
        tf.flush()
        mine = orc.read_arm_textures(tf.name)
    arm = orc.read_arm_textures(p)
    if len(mine) != len(arm):
        return False, 'plane count %d vs %d' % (len(mine), len(arm))
    ok, parts = True, []
    for pi, (m_, r_) in enumerate(zip(mine, arm)):
        recs = [r for r in placement['textures'] if r['plane'] == pi]
        st = bd.verify_plane(m_['rgb'], m_['alpha'], r_['rgb'], r_['alpha'], recs)
        same = (m_['id'], m_['entry'], m_['w'], m_['h'], m_['fourcc']) == (r_['id'], r_['entry'], r_['w'], r_['h'], r_['fourcc'])
        if bd.equivalence(st) != 'equivalent' or not same:
            ok = False
        parts.append('rms %.1f within %.2f uncovered %d' % (st['rms_rgb'] or 0, st['frac_within_tol'] or 0,
                                                            st['uncovered_nonblack']))
    return ok, '; '.join(parts)


ARM_PLACEMENT_TAG = '[ARM-derived placement map]'
PC_LAYOUT_TAG = '[layout generated from the PC data]'


def _result(data, ok, note, arm_placement=True):
    """status 'equivalent' only when the verification against the ARM file passed; every file built from a placement map measured on the ARM
    atlases carries ARM_PLACEMENT_TAG (see the README); with `layout='pc'` the layout is generated from the PC data (PC_LAYOUT_TAG)"""
    if arm_placement:
        note = note + ' ' + (ARM_PLACEMENT_TAG if _CFG.get('layout') != 'pc' else PC_LAYOUT_TAG)
    if ok is True:
        return data, {'status': 'equivalent', 'note': note}
    return data, {'status': 'converted', 'note': (note + ' [differs from the ARM file beyond the equivalence limits]')
                  if ok is False else note}


# ---------------------------------------------------------------------------------------------------------------------
# producers
# ---------------------------------------------------------------------------------------------------------------------
def _placement_path(name):
    return os.path.join(_CFG['placement'], name + '.json')


def _produce_car_model(ctx, name, rank):
    _threads_env()
    from aar import models, models_cars
    data = models_cars.build_car_archive(ctx.pc_root, name, rank, models.placement_uvmaps(_placement_path(name + 'TexD')))
    ok, note = _verify_car_models(ctx, name + '.aar', data)
    return _result(data, ok, 'car models from cddata/trm/%s.dat; %s' % (name, note) if note
                   else 'car models from cddata/trm/%s.dat' % name)


def _produce_car_texture(ctx, archive):
    _threads_env()
    from aar import textures_build as bd
    from aar import textures_place as pl
    pj = _placement_path(archive[:-4])
    with open(pj) as f:
        d = json.load(f)
    sec, night = archive[:-8], archive.endswith('N.aar')
    images = {im['id']: im['rgba'] for im in pl.collect_images(pl.car_sources(ctx.pc_root, sec, night))}
    entry = [bd.car_entry(ctx.pc_root, archive)]
    data = bd.build_texture_archive(ctx.pc_root, archive, d, images, entry, _CFG['quality'])
    ok, note = _verify_texture_archive(ctx, archive, data, d)
    return _result(data, ok, 'car atlas from cddata/%s/%s.dat, ETC1 %s%s' % (
        'trm2' if night else 'trm', sec, _CFG['quality'], ('; ' + note) if note else ''))


def _produce_bgtexture(ctx):
    _threads_env()
    from aar import textures_special as sp
    gp = _metadata_file('sky_grades.json')
    grades = None
    if gp:
        with open(gp) as f:
            grades = json.load(f)
    data = sp.build_bgtexture(ctx.pc_root, _CFG['quality'], grades)
    ents = sp.bg_entries(ctx.pc_root, grades)
    origins = {}
    for e in ents:
        origins[e[4]] = origins.get(e[4], 0) + 1
    note = 'BGTexture from cddata/bg: ' + ', '.join('%d %s' % (v, k) for k, v in sorted(origins.items()))
    # a file with substituted / approximated entries is never reported as equivalent
    return data, {'status': 'converted', 'note': note}


_MAP_CACHE = {}


def _map_images(ctx, line, variant):
    """decoded unique images of the sectxm packs of one line / variant (per worker process cache)"""
    k = (line, variant)
    if k not in _MAP_CACHE:
        from aar import layout_pc
        _MAP_CACHE.clear()          # one line at a time: the decoded images of a line take a few hundred MB
        _MAP_CACHE[k] = layout_pc.map_images(ctx.pc_root, line, variant)     # the sectxm packs and the rail textures (map.dat[1])
    return _MAP_CACHE[k]


def _produce_map_texture(ctx, archive, line, variant):
    _threads_env()
    from aar import textures_build as bd
    with open(_placement_path(archive[:-4])) as f:
        d = json.load(f)
    images = _map_images(ctx, line, variant)
    # the plane's entry name and id come from the placement map (synthetic for a generated layout, the ARM's for a measured one)
    from aar import textures_ids as ids
    entry = ids.entries_for(ctx.pc_root, archive, d)
    data = bd.build_texture_archive(ctx.pc_root, archive, d, images, entry, _CFG['quality'])
    ok, note = _verify_texture_archive(ctx, archive, data, d)
    return _result(data, ok, 'map atlas of %s %s from the sectxm packs, ETC1 %s%s' % (
        line, variant, _CFG['quality'], ('; ' + note) if note else ''))


def _produce_scenery_models(ctx, archive):
    """<Line>Model.aar from the area packs (models_lines, module C / W1) and the map atlas placements of the day planes"""
    _threads_env()
    from collections import Counter
    from aar import models_lines as L
    name = archive[:-4]
    from aar import models_extra as X
    pl = L.PlacementIndex(_CFG['placement'], name, 'D')
    st = Counter()
    images = X.ImageIndex(_CFG['placement'], name, 'D')
    extra = list(X.rail_entries(ctx.pc_root, name, images))              # RL rails: complete from the PC data (map.dat)
    # placed heads whose own PS2 record has no packets (7 Osaka signal heads: ~420 placements): the same-name record of another pack
    extra += list(X.empty_record_entries(ctx.pc_root, name, images))
    n_alias = 0
    tpath = os.path.join(_CFG['extra_tables'], name + '.json') if _CFG.get('extra_tables') else None
    if tpath and os.path.exists(tpath):                                  # alias entries: source rows measured on the ARM files
        with open(tpath) as f:
            alias = list(X.alias_entries(ctx.pc_root, json.load(f)['rows'], images))
        n_alias = len(alias)
        extra += alias
    data = L.build_model_archive(ctx.pc_root, name, pl, jobs=1, stats=st, extra=extra)
    note = 'scenery models from the area packs: %d models, %d with an unplaced texture, +%d signal head variants (stage lists, base head copies), +%d extra entries (rails from map.dat%s)' % (
        st['models'], st['models with an unplaced texture'], st['signal head variants'], len(extra), ', %d alias entries from ARM-derived source tables' % n_alias if n_alias else '')
    ok = None
    p = _arm_ref(ctx, archive)
    if p:
        from aar import libaar
        from aar import models_verify as V
        with open(p, 'rb') as f:
            arm = f.read()
        t = V.verify_model_archive(data, arm, libaar, jobs=1)
        n = t['ams compared'] or 1
        good = t['verdict byte-identical'] + t['verdict full']
        note += '; vs ARM: entries %d/%d in both %d, models with geometry + plane + uv equal %d of %d' % (
            t['entries mine'], t['entries arm'], t['entries in both'], good, n)
        ok = t['entries only in arm'] == 0 and good >= 0.95 * n
    return _result(data, ok, note)


def _misc_verdicts(ctx, archive, data):
    """verification of a BG / Effect / Rain / JoinModel archive: per ARM model entry verdicts of models_misc.verify_archive"""
    p = _arm_ref(ctx, archive)
    if not p:
        return None, ''
    from collections import Counter
    from aar import models_misc as X
    with open(p, 'rb') as f:
        v = X.verify_archive(data, f.read())
    c = Counter(x.split('+')[0] for x in v.values())
    ok = c['missing'] == 0 and c['differs'] == 0 and c['aod-differs'] == 0
    return ok, 'vs ARM model entries: ' + ', '.join('%d %s' % (n, k) for k, n in sorted(c.items()))


def _produce_misc_models(ctx, archive):
    """BG.aar / BG0.aar / BG1.aar, Effect.aar, Rain.aar, JoinModel.aar (models_misc, W1)"""
    _threads_env()
    from aar import models_misc as X
    name = archive[:-4]
    if name in ('BG', 'BG0', 'BG1'):
        data = X.build_bg_archive(ctx.pc_root, name)
        note = 'sky meshes from cddata/bg (texture ids are ARM tables)'
    elif name == 'Effect':
        data = X.build_effect_archive(ctx.pc_root, True, _CFG['quality'])
        note = 'effect meshes (8 of 23 from the PC data, 15 marked stand-ins) and images (see aar.textures_special origins)'
    elif name == 'Rain':
        data = X.build_rain_archive(ctx.pc_root, True, _CFG['quality'])
        note = 'rain meshes and images from cddata/3d/effect'
    elif name == 'JoinModel':
        from aar import models_lines as L
        data = X.build_join_archive(ctx.pc_root, L.PlacementIndex(_CFG['placement'], 'JoinModel', 'D'))
        note = 'join map models (92 of 223 entry pairs have a PC record; rail / wall / train-part entries are not rebuilt)'
    else:
        raise KeyError(archive)
    ok, vn = _misc_verdicts(ctx, archive, data)
    if name in ('Effect', 'Rain', 'JoinModel'):
        ok = False if ok else ok            # never claimed equivalent: stand-ins / missing entries by construction
    return _result(data, ok, note + ('; ' + vn if vn else ''), arm_placement=(name == 'JoinModel'))


_UI_CACHE = {}


def _metadata_file(*names):
    """path of an optional ARM-derived metadata file (`configure(metadata=DIR)`), or None"""
    d = _CFG.get('metadata')
    if d:
        for n in names:
            p = os.path.join(d, n)
            if os.path.exists(p):
                return p
    return None


def _produce_ui_atx(ctx, name):
    """The four ui atlases: PC pictures where the PC packs have the counterpart (DiaThumb, OptionMenu: textures_ui), marked placeholders otherwise;
    the child ids come from the ELF's replace tables (menu_alias_atlas.h), the rectangles are generated (or the ARM's with the metadata file)"""
    from aar import textures_placeholder as ph
    from aar import textures_ui as ui
    key = ctx.pc_root
    if key not in _UI_CACHE:
        _UI_CACHE.clear()
        p = _metadata_file('ui_children.json')
        arm_children = ph.load_ui_children(p) if p else None
        _UI_CACHE[key] = (ui.ui_files(ctx.pc_root, arm_children=arm_children), bool(arm_children))
    files, with_meta = _UI_CACHE[key]
    note = {'DiaThumb.atx': '33 photographs from cddata/menu/menu_mem_us.dat (the slots the original replaces by these children)',
            'OptionMenu.atx': '40 pictures from the PC menu packs (controller, icons, name plates of the PS2 trains), 1 marked placeholder',
            'TitleMenu.atx': 'PC title photograph and logo, PC PUSH START strip (the Plug & Play logo / photograph have no PC source)',
            'Warning.atx': 'marked placeholder pages (the legal warning screens have no PC source)'}[name]
    return files[name], {
        'status': 'placeholder' if name == 'Warning.atx' else 'converted',
        'note': note + ('; child rectangles / centres from the ARM metadata file' if with_meta else '; generated child table (ids from the ELF replace tables)')}


# ---------------------------------------------------------------------------------------------------------------------
# job list
# ---------------------------------------------------------------------------------------------------------------------
def _ensure_pc_layout(ctx):
    """directory of the placement maps generated from the PC data (`aar.layout_pc`), regenerated when its code (or the plane-id metadata) changed"""
    import hashlib
    from aar import layout_pc
    d = _CFG.get('layout_dir') or os.path.join(getattr(ctx, 'work', None) or '.', 'aar_layout_pc')
    pid = None
    p = _metadata_file('plane_ids.json')
    if p:
        with open(p) as f:
            pid = json.load(f)
    ver = layout_pc.layout_version() + (hashlib.sha1(json.dumps(pid, sort_keys=True).encode()).hexdigest()[:8] if pid else '')
    stamp = os.path.join(d, '.layout_version')
    if not (os.path.exists(stamp) and open(stamp).read().strip() == ver):
        ctx.log('      generating the atlas layout from the PC data into %s (about 5 minutes) ...' % d)
        counts = [a for a, e in ctx.arm_manifest.items() if e.klass == 'aar.texture']
        layout_pc.write_layouts(ctx.pc_root, d, plane_counts=counts, plane_ids=pid, log=ctx.log)
        with open(stamp, 'w') as f:
            f.write(ver + '\n')
    return d


def build_jobs(ctx):
    skipped = getattr(ctx, 'skipped', None)
    if skipped is None:
        skipped = ctx.skipped = {}
    if _CFG['layout'] == 'pc':
        _CFG['placement'] = _ensure_pc_layout(ctx)          # the layout is generated from the PC data (no ARM file)
        if _CFG['extra_tables'] is None and _metadata_file('extra_sources/ChuoModel.json'):
            _CFG['extra_tables'] = os.path.dirname(_metadata_file('extra_sources/ChuoModel.json'))
    placement = _CFG['placement']
    vers = {'models': _code_version('models') + ':' + _CFG['quality'], 'textures': _code_version('textures') + ':' + _CFG['quality']}
    vers['both'] = vers['models'] + vers['textures']
    jobs = []

    def add(out_rel, klass, sources, produce, extra=''):
        j = Job(out_rel, klass, sources, produce, exact=False)
        group = 'both' if klass == 'aar.effect' else \
            'models' if klass in ('aar.section', 'aar.model') or out_rel in ('BG.aar', 'BG0.aar', 'BG1.aar') else 'textures'
        j.version = vers[group] + ':' + extra + (':c%d' % CAR_VERIFY_VERSION if klass == 'aar.section' else '')
        jobs.append(j)

    def need_placement(out_rel, klass, pname):
        """the placement map path when it exists, else records the reason"""
        if not placement:
            skipped[out_rel] = 'no --aar-placement directory'
            return None
        p = os.path.join(placement, pname + '.json')
        if not os.path.exists(p):
            skipped[out_rel] = 'no placement map %s.json' % pname
            return None
        return _md5_file(p)

    manifest = ctx.arm_manifest
    cars = sorted(os.path.basename(p)[:-4] for p in ctx.pc_list('cddata/trm') if p.lower().endswith('.dat'))
    if _selected('aar.section'):
        for rank, name in enumerate(cars):
            out_rel = name + '.aar'
            if out_rel not in manifest:
                continue
            h = need_placement(out_rel, 'aar.section', name + 'TexD')
            if h is None:
                continue
            add(out_rel, 'aar.section', ['cddata/trm/%s.dat' % name],
                lambda c, n=name, r=rank: _produce_car_model(c, n, r), h)
    if _selected('aar.section_tex'):
        for name in cars:
            for v in 'DN':
                arch = '%sTex%s.aar' % (name, v)
                if arch not in manifest:
                    continue
                h = need_placement(arch, 'aar.section_tex', arch[:-4])
                if h is None:
                    continue
                add(arch, 'aar.section_tex', ['cddata/%s/%s.dat' % ('trm2' if v == 'N' else 'trm', name)],
                    lambda c, a=arch: _produce_car_texture(c, a), h)
    if _selected('aar.texture'):
        from aar import textures_ids as ids
        from aar import textures_place as pl
        for arch in sorted(a for a, e in manifest.items() if e.klass == 'aar.texture'):
            sm = ids.split_map_name(arch)
            if sm:
                line, variant = sm[0], sm[1]
            elif arch == 'OsakaTextureD.aar':
                line, variant = 'Osaka', 'D'
            else:
                skipped[arch] = 'no entry rule'
                continue
            h = need_placement(arch, 'aar.texture', arch[:-4])
            if h is None:
                if arch == 'OsakaTextureD.aar':
                    skipped[arch] = 'older, unreferenced layout of the Osaka day textures: no placement map'
                continue
            areas = [a if line == 'Join' else '%s_%s' % (a, variant) for a in pl.MAP_LINES[line]]
            srcs = [p for a in areas for p in ctx.pc_list('cddata/mapdata/' + a) if os.path.basename(p).lower().startswith('sectxm')]
            add(arch, 'aar.texture', srcs, lambda c, a=arch, l=line, v=variant: _produce_map_texture(c, a, l, v), h)
    if _selected('aar.model'):
        try:
            from aar import models_areas as AR
            packs = AR.ARCHIVE_PACKS
        except ImportError:
            packs = {}
        for arch in sorted(a for a, e in manifest.items() if e.klass == 'aar.model'):
            name = arch[:-4]
            if name not in packs:
                continue          # JoinModel: models_misc below
            h = need_placement(arch, 'aar.model', name.replace('Model', 'TextureD0'))
            if h is None:
                continue
            srcs = [p for pk, _t in packs[name] for p in ctx.pc_list('cddata/mapdata/' + pk)]
            et = _CFG.get('extra_tables')
            tp = os.path.join(et, name + '.json') if et else None
            add(arch, 'aar.model', srcs, lambda c, a=arch: _produce_scenery_models(c, a), h + (_md5_file(tp) if tp and os.path.exists(tp) else ''))
    if _selected('aar.bg') and 'BGTexture.aar' in manifest:
        srcs = [p for p in ctx.pc_list('cddata/bg') if p.lower().endswith('.dat')]
        gp = _metadata_file('sky_grades.json')
        add('BGTexture.aar', 'aar.bg', srcs, _produce_bgtexture, _md5_file(gp) if gp else '')
    misc = [('BG.aar', 'aar.bg', 'cddata/bg'), ('BG0.aar', 'aar.bg', 'cddata/bg'), ('BG1.aar', 'aar.bg', 'cddata/bg'),
            ('Effect.aar', 'aar.effect', 'cddata/3d/effect'), ('Rain.aar', 'aar.effect', 'cddata/3d/effect'),
            ('JoinModel.aar', 'aar.model', 'cddata/mapdata/join')]
    for arch, klass, srcdir in misc:
        if arch not in manifest or not _selected(klass):
            continue
        if arch == 'JoinModel.aar' and need_placement(arch, klass, 'JoinTextureD0') is None:
            continue
        try:
            import aar.models_misc  # noqa: F401
        except ImportError as e:
            skipped[arch] = 'models_misc not importable (%s)' % e
            continue
        srcs = [p for p in ctx.pc_list(srcdir)]
        add(arch, klass, srcs, lambda c, a=arch: _produce_misc_models(c, a),
            _md5_file(os.path.join(placement, 'JoinTextureD0.json')) if arch == 'JoinModel.aar' else '')
    if _selected('ui.atx') and _CFG['ui_atx'] == 'placeholder':
        from aar import textures_placeholder as ph
        for name in sorted(ph.UI_ATX):
            if name in manifest:
                srcs = [r for r in ctx.pc_list('cddata/menu') if r.lower().endswith(('.dat', '.txm'))] + \
                    [r for r in ('cddata/2d/lect_mem.dat',) if ctx.pc_has(r)] if _CFG['layout'] == 'pc' else []
                mp = _metadata_file('ui_children.json')
                add(name, 'ui.atx', srcs, lambda c, n=name: _produce_ui_atx(c, n), _md5_file(mp) if mp else '')
    return jobs
