"""Which entries of the scenery model archives the original binary can reach (module M, wave 3).

The ARM ``<Line>Model.aar`` holds more entries than the shipped binary can ever ask for: the ARM tool packed the *whole name list* of a
line (``globalmod_*.h`` / ``wallid_*.h`` of the PS2 build) into the archive, while the engine only resolves ids through four paths, all of
them derived below from the PC release's area packs and from tables the repository already carries (extracted from the ELF, no asset bytes):

1. **oki placements** (``trRilRendOki`` 0x206ff4): a placed object's ``modelIndex & 0x7fff`` -> ``OkiModelTable`` (area pack entry [2], a
   remap from the line-global model index to the area's catalog slot) -> ``_AssembleOkiModelTable[slot]`` = ``tokens[area][slot]``
   (``src/assets/oki_line_tokens.h``) -> ALOD ``0x43000000 | token``.  Walls (``trRilRendWall2`` 0x206b0c) hop through
   ``WallModelTable`` (entry [3]) to a catalog slot and the same token table; no offset is added.
2. **signal head variants** (``GetSigAnimNo`` -> ``token + 8 * animNo`` in ``trRilRendOki``): ``src/assets/stage_sig_variants.h`` lists, per
   stage row, the raw model index of every head and its number of lit-lamp variants (``animNo`` 1..count).  ``GetAnimOkiID``
   (map animations) returns the records' sequence index at +8, which is 0 in every shipped record: no offset.
3. **rails** (``trRilRendRail`` 0x205de4 / ``trRilRendRailSub``): ``RailModelTable[16 * type + 4 * bit12 + band]`` (``map.dat`` entry
   [3], values 0..119) must be ``< _RailModelMax`` and indexes ``_AssembleRailModelTable`` (``rail_model_tokens.h``) DIRECTLY
   (Ghidra and Binary Ninja agree: ``*(_AssembleRailModelTable + value * 4)``): only ``tokens[0 .. max)`` are reachable, i.e. the first
   32 tokens (RL00..RL07, 28 on Chuo): the table is laid out 16 entries per type but indexed by the value, so four ModelWork types share
   one ARM rail model.
4. **ALOD meshes**: the extra meshes of the 160 / 212 / 264 byte ALODs (``<name>_1.ams`` ...) are drawn with their parent.

Nothing else adds an offset or an id: the model submit sites are ``DALModelAdd`` (callers: ``BgRend``, ``trRilRendRail``, ``trRilRendRailSub``,
``trRilRendWall2``, ``trRilRendOki``) and ``DALObjectAdd`` (``InitFallRain``, ``InitTrainLight``, ``InitSunFlare`` carry an asset id;
``closeObject`` / ``__rendobj`` relay).  For ``Effect.aar`` the ids are ``EFFECT_REACHABLE``.

Everything a name list holds but no area places (Chuo: 1,178 ``globalmod`` indices that no ``OkiModelTable`` maps) can never be drawn:
``census`` prints the numbers; the PC release has no record for them because the PS2 build only stores what an area places.
"""

import collections
import os
import re
import struct
import sys

try:
    from . import models_areas as AR
    from . import models_ps2 as P
except ImportError:
    import models_areas as AR
    import models_ps2 as P

ARCHIVES = ['YamanoteAModel', 'YamanoteBModel', 'ChuoModel', 'OsakaModel', 'TokaidoModel']

# archive -> (rail token table name of rail_model_tokens.h, map directories whose map.dat[2] / [3] feed it)
RAIL_SOURCE = {
    'YamanoteAModel': ('Yamanote', ['yamanoteA_D']),
    'YamanoteBModel': ('Yamanote', ['yamanoteB_D']),
    'ChuoModel': ('Chuo', ['chuoA_D']),
    'OsakaModel': ('Osaka', ['osakaA_D', 'osakaB_D']),
    'TokaidoModel': ('Tokaido', ['tokaido_D']),
    'JoinModel': ('Join', ['join']),
}

# which stage-row signal list (suffix of the kSigVariants_<addr> table in stage_sig_variants.h) a line uses.  PROVENANCE: the list of a stage row
# is the ELF's GetSigAnimTbl record array; the rows 4-5 are Chuo (D / N), 6-9 Osaka (A / B, D / N), 10-12 Tokaido, none for Yamanote and Join
# (kStageSigVariants in stage_sig_variants.h).
SIG_LIST = {'ChuoModel': 'kSigVariants_557350', 'OsakaModel': 'kSigVariants_5671dc', 'TokaidoModel': 'kSigVariants_50fbf0'}

# Effect.aar mesh keys the original requests (DALObjectAdd id carriers): InitFallRain 0x1cb1c0 (rain and fog objects), InitTrainLight 0x1db6a8,
# InitSunFlare 0x210cd4 (switch over the flare object's pdb index 0..4).  The other 16 meshes of Effect.aar are never asked for by id.
EFFECT_REACHABLE = {
    0x530000: 'rain3D050 (InitFallRain: every rain and fog object)',
    0x530030: 'moon1 (InitSunFlare k = 3)',
    0x530040: 'moon2 (InitSunFlare k = 4)',
    0x530050: 'sun (InitSunFlare k = 0)',
    0x530060: 'sun0 (InitSunFlare k = 1)',
    0x5300a0: 'sun2 (InitSunFlare k = 2)',
    0x530120: 'train__front_flare (InitTrainLight)',
}


def _read(path):
    with open(path, 'rb') as f:
        return f.read()


def _header_text(name):
    return _read(os.path.join(AR.repo_root(), 'src', 'assets', name)).decode('utf-8', 'replace')


# ---------------------------------------------------------------------------
# oki placements
# ---------------------------------------------------------------------------
def area_tables(pc_root, packdir, area):
    """(oki records [(modelIndex, x, y, z)], OkiModelTable remap [s16], WallModelTable entries [s16]) of an area pack.

    areapacNN.dat [0] = u32 railStart + a nested DAT whose entry [7] is the OkiTable (24 byte records, high bit of modelIndex = terminator);
    [2] = u16 leading word + s16 remap; [3] = u16 count + s16 wall model ids."""
    ents = AR.area_pack(pc_root, packdir, area)
    scenery = P.dat_split(ents[0][4:])
    oki = scenery[7]
    recs = []
    for i in range(len(oki) // 24):
        _flags, x, y, z, _rot, mi, _ds = struct.unpack_from('<IffffHH', oki, 24 * i)
        recs.append((mi, x, y, z))
    remap = struct.unpack_from('<%dh' % ((len(ents[2]) - 2) // 2), ents[2], 2)
    wn = struct.unpack_from('<H', ents[3], 0)[0]
    walls = struct.unpack_from('<%dh' % wn, ents[3], 2)
    return recs, remap, walls


def placement_counts(pc_root, archive):
    """(Counter {token: oki placements}, {token: set of (packdir, area) walls reference it}, Counter of census facts) over every area pack of
    the archive's lines"""
    cnt = collections.Counter()
    walls = collections.defaultdict(set)
    facts = collections.Counter()
    for packdir, table in AR.ARCHIVE_PACKS[archive]:
        toks = AR.oki_tokens(table)
        for area in range(len(toks)):
            recs, remap, wentries = area_tables(pc_root, packdir, area)
            for mi, _x, _y, _z in recs:
                if mi & 0x8000:
                    facts['terminators'] += 1
                    continue
                m = mi & 0x7fff
                if m >= len(remap):
                    facts['index beyond OkiModelTable'] += 1
                    continue
                c = remap[m]
                if c < 0 or c >= len(toks[area]):
                    facts['unmapped'] += 1
                    continue
                cnt[toks[area][c] & 0xffffff] += 1
                facts['placements'] += 1
            for c in wentries:
                if 0 <= c < len(toks[area]):
                    walls[toks[area][c] & 0xffffff].add((packdir, area))
    return cnt, walls, facts


# ---------------------------------------------------------------------------
# signal head variants
# ---------------------------------------------------------------------------
def sig_lists():
    """{table name: [(raw model index, number of variants)]} of stage_sig_variants.h (ELF GetSigAnimTbl records)"""
    out = {}
    for m in re.finditer(r'(kSigVariants_\w+)\[\d+\] = \{(.*?)\};', _header_text('stage_sig_variants.h'), re.S):
        out[m.group(1)] = [(int(a), int(b)) for a, b in re.findall(r'\{(-?\d+), (\d+)\}', m.group(2)) if int(a) >= 0]
    return out


def sig_variants(pc_root, archive):
    """{variant key: (base key, animNo k, raw model index)} the heads of the line's stage list that some area places, with ``token + 8 * k`` for
    k = 1..count (what ``trRilRendOki`` draws when ``GetSigAnimNo`` returns k).  Empty for lines without a stage list (Yamanote)."""
    name = SIG_LIST.get(archive)
    if name is None:
        return {}
    lst = sig_lists()[name]
    out = {}
    for packdir, table in AR.ARCHIVE_PACKS[archive]:
        toks = AR.oki_tokens(table)
        for area in range(len(toks)):
            _recs, remap, _w = area_tables(pc_root, packdir, area)
            for raw, count in lst:
                if raw >= len(remap):
                    continue
                c = remap[raw]
                if c < 0 or c >= len(toks[area]):
                    continue
                base = toks[area][c] & 0xffffff
                for k in range(1, count + 1):
                    out.setdefault(base + 8 * k, (base, k, raw))
    return out


def variant_stem(base_stem, k):
    """entry stem of variant k of a head: ``a0sig31`` -> ``a0sig31_a``, ``a0sig51`` -> ``a0sig51a`` (the ARM's naming: letter a..e, the
    underscore is omitted after ``51``; checked against all 80 variant entries of the three archives, case aside)"""
    return base_stem + ('' if base_stem.endswith('51') else '_') + chr(96 + k)


def variant_entries(entries, variants, taken=None):
    """[(kind, id, name, bytes)] of the signal head variants: a variant is its base head (same geometry, same atlas cells: the lit-lamp images
    of the ARM have no PC source, see the note) under the id ``base + 8 * k``.  ``entries`` = the (kind, id, name, bytes) tuples that can serve
    as bases (the oki models and the heads built from another pack's record); a variant whose base is absent or whose id is in ``taken``
    (default: the ids of ``entries``) is skipped."""
    try:
        from . import models_cars as C
    except ImportError:
        import models_cars as C
    have = set(e[1] for e in entries) if taken is None else set(taken)
    ams = {e[1] & 0xffffff: e for e in entries if e[0] == 'ams'}
    out = []
    for vk in sorted(variants):
        base, k, _raw = variants[vk]
        be = ams.get(base)
        if be is None or (0x44000000 | vk) in have:
            continue
        stem = variant_stem(re.sub(r'_0\.ams$', '', be[2]), k)
        out.append(('ams', 0x44000000 | vk, stem + '_0.ams', be[3]))
        out.append(('aod', 0x43000000 | vk, stem + '.aod', C.build_car_aod(vk)))
    return out


# ---------------------------------------------------------------------------
# rails
# ---------------------------------------------------------------------------
def rail_tokens(table):
    """the u32 tokens of ``k<table>RailTokens`` in rail_model_tokens.h"""
    txt = _header_text('rail_model_tokens.h')
    m = re.search(r'k%sRailTokens\[(\d+)\] = \{([^}]*)\}' % table, txt, re.S)
    return [int(x, 16) for x in re.findall(r'0x[0-9a-fA-F]+', m.group(2))]


def reached_rail_tokens(pc_root, archive):
    """{token: number of RailModelTable cells that reach it}: ``tokens[v]`` for every value v of ``map.dat`` entry [3] with 0 <= v < _RailModelMax
    (= the number of ModelWork records, ``map.dat`` entry [2])"""
    table, packs = RAIL_SOURCE[archive]
    toks = rail_tokens(table)
    out = collections.Counter()
    for pack in packs:
        ents = P.dat_split(_read(os.path.join(pc_root, 'cddata', 'mapdata', pack, 'map.dat')))
        model_max = len(P.dat_entries(ents[2]))
        n = struct.unpack_from('<h', ents[3], 0)[0]
        for v in struct.unpack_from('<%dh' % n, ents[3], 2):
            if 0 <= v < model_max and v < len(toks):
                out[toks[v] & 0xffffff] += 1
    return out


# ---------------------------------------------------------------------------
# the reachable set
# ---------------------------------------------------------------------------
def reachable(pc_root, archive):
    """{key (low 24 bits): set of reasons} of every ams key the original can resolve in ``<archive>.aar`` (without ALOD extra meshes)"""
    out = collections.defaultdict(set)
    cnt, walls, _facts = placement_counts(pc_root, archive)
    for k in cnt:
        out[k].add('oki')
    for k in walls:
        out[k].add('wall')
    for k in sig_variants(pc_root, archive):
        out[k].add('variant')
    for k in reached_rail_tokens(pc_root, archive):
        out[k].add('rail')
    return out


def census(pc_root, archive, arm_entries=None, built_ids=None):
    """summary Counter of the archive: placements, distinct placed / reachable keys by reason; with ``arm_entries`` ({key: name} of the ARM's ams)
    and ``built_ids`` (set of keys the converter produced) also the reachable-not-built and unreachable counts"""
    cnt, walls, facts = placement_counts(pc_root, archive)
    reach = reachable(pc_root, archive)
    t = collections.Counter(facts)
    t['distinct placed tokens'] = len(cnt)
    t['reachable keys'] = len(reach)
    for k, why in reach.items():
        for w in why:
            t['reachable by ' + w] += 1
    if arm_entries is not None:
        t['ARM ams'] = len(arm_entries)
        t['reachable keys absent from the ARM'] = len([k for k in reach if k not in arm_entries])
        t['ARM ams unreachable'] = len([k for k in arm_entries if k not in reach])
    if built_ids is not None:
        t['reachable keys not built'] = len([k for k in reach if k not in built_ids])
        t['placed tokens not built'] = len([k for k in cnt if k not in built_ids])
    return t


def unplaced_use(pc_root, archive, placement_dir, variant='D'):
    """work list for the atlas side: the PS2 textures of the PLACED models that no atlas block of ``placement_dir`` (module B's / T's maps) covers.

    -> (Counter {(sectxm path, texture index): placements of the models that use it}, {token: (name, placements, unplaced textures, textures)},
    placements of all placed models).  The caller can map a (path, index) to its decoded image through ``images[].refs`` of the placement index."""
    try:
        from . import models_geom as G
        from . import models_lines as L
    except ImportError:
        import models_geom as G
        import models_lines as L
    cnt, _walls, _facts = placement_counts(pc_root, archive)
    pl = L.PlacementIndex(placement_dir, archive, variant)
    use = collections.Counter()
    models = {}
    for packdir, area, items in L.plan_models(archive):
        recs = AR.area_records(pc_root, packdir, area)
        names = AR.local_names(pc_root, packdir, area)
        src = L.tex_source(packdir, area)
        for slot, key in items:
            if key not in cnt or slot >= len(recs):
                continue
            pr = P.decode_record(recs[slot])
            txs = set()
            for ps in pr.passes:
                for pk in ps.packets:
                    bi = G.packet_binding(pk)
                    if bi < len(ps.bindings):
                        txs.add(ps.bindings[bi][0])
            un = [tx for tx in txs if not pl.candidates(src, tx)]
            if un:
                models[key] = (names.get(slot, '').lower(), cnt[key], len(un), len(txs))
                for tx in un:
                    use[(src, tx)] += cnt[key]
    return use, models, sum(cnt.values())


def main(argv=None):
    import argparse
    ap = argparse.ArgumentParser(description='reachability census of the scenery model archives (PC data + ELF tables; optional ARM / built trees)')
    ap.add_argument('--pc-root', required=True)
    ap.add_argument('--arm-data', help='dev-time oracle: ARM Data (names of the ARM entries)')
    ap.add_argument('--tree', help='a built tree: report reachable keys it lacks')
    ap.add_argument('--only', nargs='*')
    ap.add_argument('--placement-dir', help='module B / T placement maps: also report the placed models with an unplaced texture')
    a = ap.parse_args(argv)
    try:
        from . import libaar
    except ImportError:
        sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
        from aar import libaar
    for arch in a.only or ARCHIVES:
        arm = None
        built = None
        if a.arm_data:
            arm = {e.id & 0xffffff: e.name for e in libaar.parse_aar(_read(os.path.join(a.arm_data, arch + '.aar'))).entries if (e.id >> 24) == 0x44}
        if a.tree:
            built = set(e.id & 0xffffff for e in libaar.parse_aar(_read(os.path.join(a.tree, arch + '.aar'))).entries if (e.id >> 24) == 0x44)
        t = census(a.pc_root, arch, arm, built)
        print(arch, dict(sorted(t.items())))
        if a.placement_dir:
            use, models, total = unplaced_use(a.pc_root, arch, a.placement_dir)
            w = sum(m[1] for m in models.values())
            print('   placed models with an unplaced texture: %d, placements on them %d of %d (%.1f %%); %d distinct (sectxm, index) refs, top %s' % (
                len(models), w, total, 100.0 * w / max(total, 1), len(use), use.most_common(3)))


if __name__ == '__main__':
    main()
