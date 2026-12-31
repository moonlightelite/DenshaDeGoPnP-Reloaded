"""Supplement mode, part 3: what to take from the ARM file, entry by entry (`--arm-data`, levels `entries` and `texels`).

`finish_archive` post-processes the archive the PC converter built (`pc_bytes`, or None when it built nothing) against the owner's ARM
file and returns the merged archive plus a PROVENANCE record.  The ARM directory is the template (ids, names, flags, order, container fields
are the ARM's, written by libaar's bit-exact ALAR writer); per ARM entry:

  .atx / .aig  images.   An entry the PC build labels approximate (a substituted / graded sky, an approximated night placard, a stand-in
               effect texture; `origin` of textures_special) comes from the ARM file with the `entries` level; an exact one is kept
               (`texels`: merged block by block with the ARM atlas, `supp_merge.merge_atx`).
  .ams         models.  The verdict of the PC model against the ARM's (`models_verify.compare_models`, plus `models_draw.render_equal`):
               `byte-identical`, `draw-equal` (the decoded drawn data is equal: model sphere, material / texture, block spheres, the position
               floats, uv and the triangle sequence of every block; only the normals and the vertex numbering may differ), `full` (the triangle
               set equal, positions within 2.2 quantisation steps and uv within 2 units: a different serialisation of the same model: sphere,
               s16 rounding, vertex and triangle order), `geometry` (positions and triangle sets equal; uv / plane differ: `pc-approximate`),
               `untextured` (geometry, and the ARM model has an untextured block), `differs`.  `--supplement-approx exact` (the default) keeps
               the PC model only when it is byte-identical or draw-equal: every other model draws other pixels (measured by ablation of the
               frames of seven replays, tools/pc_assets/README.md, section "Why a PC-derived model draws other pixels") and the ARM entry replaces it; `arm` also keeps the
               `full` models (the ARM entry replaces `geometry` / `untextured` only); `pc` keeps all of them.  The ARM entry replaces it in
               every mode when it is a stand-in (Effect), differs in geometry, belongs to a multi-mesh model (the PC build writes one mesh; the
               whole set: the parent, its ALOD and the extra meshes, is taken together), is a signal-head variant that is not exact (the PC
               build copies the base head) or samples a texture the layout has no block for (all uv zero).  An ARM-only entry is injected when
               the original can reach it (`models_reach`), every one with `--supplement-entries all`.
  .aod         object definitions.  Equal bytes: kept; otherwise the ARM's (a few dozen bytes each).

Stored bytes of ARM entries are copied verbatim (never re-compressed: a handful of ALLZ streams do not reproduce).  Entries the PC build made
that the ARM file does not have are kept.

Provenance labels (the vocabulary of the report): `pc` (derived from the PC data, equal to the ARM's within the codec / quantisation floor),
`pc-approximate` (derived from the PC data, known to differ: a model with geometry-only agreement, a substituted picture),
`arm-supplement` (taken from the ARM file: ARM-only, replacing a stand-in, or a block), `placeholder` (a marked stand-in kept: only without
the `entries` level), `missing` (an ARM-only entry that was not injected: unreachable, or its level is off).
"""

import os
import sys

_HERE = os.path.dirname(os.path.abspath(__file__))
_TOOLS = os.path.dirname(_HERE)
if _TOOLS not in sys.path:
    sys.path.insert(0, _TOOLS)

from aar import libaar, libalms, supp_merge as M  # noqa: E402

SCENERY = ('YamanoteAModel', 'YamanoteBModel', 'ChuoModel', 'OsakaModel', 'TokaidoModel')
APPROX_ORIGINS = ('pc_substitute', 'pc_graded', 'derived_approx', 'placeholder')
LABELS = ('pc', 'pc-approximate', 'arm-supplement', 'placeholder', 'missing')


def _ext(name):
    return name.rsplit('.', 1)[-1].lower() if '.' in name else ''


class Prov:
    """provenance counters of one output file"""

    def __init__(self):
        self.entries = {k: 0 for k in LABELS}
        self.detail = {}
        self.blocks = {'total': 0, 'pc': 0, 'arm-supplement': 0, 'empty': 0, 'identical': 0}
        self.planes = []
        self.children = {'pc': 0, 'arm-supplement': 0}
        self.ids = {}                      # entry id -> label (only the entries that are not plain `pc`, for the report)

    def label(self, eid, lab, why=None):
        self.entries[lab] += 1
        if why:
            self.detail[why] = self.detail.get(why, 0) + 1
        if lab != 'pc':
            self.ids[eid] = lab

    def to_dict(self):
        d = {'entries': {k: v for k, v in self.entries.items() if v}, 'detail': dict(sorted(self.detail.items()))}
        if self.blocks['total']:
            d['blocks'] = dict(self.blocks)
        if self.planes:
            d['planes'] = self.planes
        if sum(self.children.values()):
            d['children'] = {k: v for k, v in self.children.items() if v}
        return d


# ---------------------------------------------------------------------------------------------------------------------
# PC-side facts the build knows (origins of the image entries, stand-in meshes, reachability)
# ---------------------------------------------------------------------------------------------------------------------
def image_origins(pc_root, archive, grades=None):
    """{entry name: origin} of the image / mesh entries of BGTexture.aar / Effect.aar / Rain.aar (textures_special / models_misc)"""
    out = {}
    base = os.path.basename(archive)
    if base == 'BGTexture.aar':
        from aar import textures_special as sp
        for name, _k, _rgba, _fourcc, origin in sp.bg_entries(pc_root, grades):
            out[name] = origin
    elif base in ('Effect.aar', 'Rain.aar'):
        from aar import textures_special as sp
        for name, kind, _rgba, _fourcc, origin in sp.effect_entries(pc_root):
            out['%s.%s' % (name, kind)] = origin
        from aar import models_misc as mm
        ents = mm.effect_model_entries(pc_root) if base == 'Effect.aar' else mm.rain_model_entries(pc_root)
        for _i, name, _d, origin in ents:
            out[name] = 'pc_exact' if origin == 'pc' else origin
    return out


def reach_for(pc_root, archive):
    """({key: reasons} the original can resolve, True) for the five scenery model archives, (None, False) = every entry is reachable"""
    name = os.path.basename(archive)[:-4]
    if name in SCENERY:
        from aar import models_reach as R
        return R.reachable(pc_root, name), True
    return None, False


# ---------------------------------------------------------------------------------------------------------------------
# the policy
# ---------------------------------------------------------------------------------------------------------------------
class ArchivePolicy:
    def __init__(self, S, archive, pc_bytes, arm, grades=None):
        """`arm`: the ARM archive (bytes of the file, or an archive view of `supp_source`: a directory view over real bytes, or a pack view)"""
        from aar import supp_source as SS
        self.S, self.archive = S, os.path.basename(archive)
        self.entries_on = 'entries' in S.levels
        self.texels_on = 'texels' in S.levels
        self.prov = Prov()
        self.origins = image_origins(S.pc_root, archive, grades)
        self.reach, self.has_reach = reach_for(S.pc_root, archive)
        self.verdicts = {}
        self.zero_uv = set()
        self.groups = {}                    # entry id -> multi-mesh group (frozenset of ids)
        self.group_dec = {}
        self.view = SS.DirArchive(arm, os.path.basename(archive)) if isinstance(arm, (bytes, bytearray)) else arm
        self.view.bind(pc_bytes)
        self.pc = libaar.parse_aar(pc_bytes) if pc_bytes is not None else None
        self.arm = self.view.aar
        self.pce = {}
        if self.pc:
            for e in self.pc.entries:
                self.pce.setdefault(e.id, e)
        self._prepare_models()

    # -- model facts ----------------------------------------------------------------------------------------------
    def _prepare_models(self):
        # multi-mesh sets
        self.groups = dict(self.view.groups())
        if self.S.verdicts:
            for e in self.arm.entries:
                pe = self.pce.get(e.id)
                if (e.id >> 24) != 0x44 or pe is None:
                    continue
                self.verdicts[e.id] = self.view.verdict(e, pe)
        for eid, pe in self.pce.items():
            if (eid >> 24) != 0x44:
                continue
            try:
                m = libalms.parse_alms(pe.data)
            except Exception:      # noqa: BLE001
                continue
            for b in m.blocks:
                mt = m.materials[b.material]
                if b.uv and mt.raw[0] != 0xb0 and all(tuple(u) == (0, 0) for u in b.uv):
                    self.zero_uv.add(eid)
                    break

    def _reachable(self, eid):
        if not self.has_reach or self.S.entries_mode == 'all':
            return True
        key = eid & 0xffffff
        if key in self.reach:
            return True
        g = self.groups.get(eid)
        return bool(g) and any((i & 0xffffff) in self.reach for i in g)

    # -- entry decision -------------------------------------------------------------------------------------------
    def decide(self, ae, pe):
        ext = _ext(ae.name)
        if ext in ('atx', 'aig'):
            return self._image(ae, pe, ext)
        if ext == 'ams':
            return self._ams(ae, pe)
        if ext == 'aod':
            return self._aod(ae, pe)
        return self._other(ae, pe)

    def _arm(self, ae, lab='arm-supplement', why=None):
        self.prov.label(ae.id, lab, why)
        return 'arm'

    def _add_or_skip(self, ae):
        """an ARM entry the PC build lacks"""
        if not self.entries_on:
            self.prov.label(ae.id, 'missing', 'ARM-only, entries level off')
            return 'skip'
        if not self._reachable(ae.id):
            self.prov.label(ae.id, 'missing', 'ARM-only, unreachable (not injected)')
            return 'skip'
        return self._arm(ae, why='ARM-only entry injected')

    def _other(self, ae, pe):
        if pe is None:
            return self._add_or_skip(ae)
        self.prov.label(ae.id, 'pc')
        return 'pc'

    def _image(self, ae, pe, ext):
        origin = self.origins.get(ae.name, 'pc_exact')
        if pe is None:
            return self._add_or_skip(ae)
        if origin in APPROX_ORIGINS:
            if self.entries_on:
                return self._arm(ae, why='stand-in / approximate image replaced (%s)' % origin)
            self.prov.label(ae.id, 'placeholder' if origin == 'placeholder' else 'pc-approximate', 'image %s kept' % origin)
            return 'pc'
        if ext == 'aig':
            if self.view.data_equal(ae, pe):
                self.prov.label(ae.id, 'pc')
                return 'pc'
            if self.entries_on:
                return self._arm(ae, why='raw image differs from the ARM')
            self.prov.label(ae.id, 'pc-approximate')
            return 'pc'
        # .atx: texel merge
        if self.texels_on:
            try:
                new, st, same = self.view.merge_atx(ae, pe.data, self.S.tol)
            except M.SuppError:
                return self._arm(ae, why='atlas plane not mergeable (format / size)') if self.entries_on else self._keep(ae)
            rec = dict(id=ae.id, name=ae.name, kind=st['kind'], w=st['w'], h=st['h'], fourcc=st['fourcc'])
            for nm in ('colour', 'alpha'):
                if nm in st:
                    rec[nm] = {k: st[nm][k] for k in ('total', 'pc', 'arm', 'empty', 'identical', 'dev_max')}
            self.prov.planes.append(rec)
            tot = M.sum_stats([st])
            self.prov.blocks['total'] += tot['total']
            self.prov.blocks['pc'] += tot['pc']
            self.prov.blocks['arm-supplement'] += tot['arm']
            self.prov.blocks['empty'] += tot['empty']
            self.prov.blocks['identical'] += tot['identical']
            self.prov.label(ae.id, 'pc' if st['kind'] == 'merged' else 'arm-supplement', None if st['kind'] == 'merged' else 'plane taken whole')
            if same:
                return 'arm'                     # every block is the ARM's: keep the stored bytes exactly
            return libaar.AarEntry.from_data(ae.id, ae.name, new, wrap=ae.is_allz, flags=ae.flags)
        return self._keep(ae)

    def _keep(self, ae):
        self.prov.label(ae.id, 'pc')
        return 'pc'

    def _ams(self, ae, pe):
        g = self.groups.get(ae.id)
        if pe is None:
            return self._add_or_skip(ae)
        v = self.verdicts.get(ae.id)
        if not self.entries_on:
            if self.origins.get(ae.name) == 'placeholder':
                self.prov.label(ae.id, 'placeholder')
            elif v in (None, 'byte-identical', 'draw-equal', 'full'):
                self.prov.label(ae.id, 'pc')
            else:
                self.prov.label(ae.id, 'pc-approximate')
            return 'pc'
        if self.origins.get(ae.name) in APPROX_ORIGINS:
            return self._arm(ae, why='stand-in mesh replaced')
        if g:
            return self._arm(ae, why='multi-mesh model taken whole')
        reasons = self.reach.get(ae.id & 0xffffff, ()) if self.has_reach else ()
        if v in ('differs', 'error'):
            return self._arm(ae, why='PC geometry differs from the ARM entry')
        if 'variant' in reasons and v not in ('byte-identical', 'draw-equal', 'full'):
            return self._arm(ae, why='signal head variant (the PC build copies the base head)')
        if ae.id in self.zero_uv and v not in ('byte-identical', 'draw-equal', 'full'):
            return self._arm(ae, why='texture without an atlas block (all uv zero)')
        mode = getattr(self.S, 'approx_mode', 'pc')
        if v in ('geometry', 'untextured') and mode in ('arm', 'exact'):
            return self._arm(ae, why='geometry equal, uv / plane differ: the ARM entry (--supplement-approx %s)' % mode)
        if v == 'full' and mode == 'exact':
            return self._arm(ae, why='the same model serialised differently (sphere, s16 rounding, vertex / triangle order, uv rounding): other pixels; the ARM entry (--supplement-approx exact)')
        if v in (None, 'byte-identical', 'draw-equal', 'full'):
            self.prov.label(ae.id, 'pc')
        else:
            self.prov.label(ae.id, 'pc-approximate', 'geometry equal, uv / plane differ')
        return 'pc'

    def _aod(self, ae, pe):
        if pe is None:
            return self._add_or_skip(ae)
        if self.view.data_equal(ae, pe):
            self.prov.label(ae.id, 'pc')
            return 'pc'
        if not self.entries_on:
            self.prov.label(ae.id, 'pc-approximate', 'object definition differs')
            return 'pc'
        return self._arm(ae, why='object definition replaced')


def finish_archive(S, archive, pc_bytes, arm, grades=None):
    """-> (merged archive bytes, Prov); `arm` = the ARM file's bytes or an archive view (see `supp_source`)"""
    pol = ArchivePolicy(S, archive, pc_bytes, arm, grades)
    new, why, _a = M.merge_archive(pc_bytes, pol.arm, pol.decide)
    pol.view.finished(pol, why)
    return new, pol.prov
