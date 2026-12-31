#!/usr/bin/env python3
"""Build an ARM-build `Data/` tree from the owner's PC-version ISO images.

  python3 pc_iso_to_arm_data.py --cd1 CD1.iso --cd2 CD2.iso --out OUTDIR
         [--work DIR] [--fallback-arm-data DIR] [--only CLASS ...]
         [--verify-against ARM_DATA_DIR] [--compress allz|none] [--jobs N]
         [--list-classes] [--pc-tree DIR]
         [--arm-data ARM_DATA_DIR | --arm-pack PACK [--supplement files,meta,entries,texels] [--prefer CLASS=pc|arm ...]]

Stages (every stage is deterministic and resumable):
  1. extract   ISO9660 -> InstallShield cabinet -> the application tree
               (work/cab_files, with an inventory of size + md5)
  2. inventory work/pc_inventory.tsv (path, size, md5, type)
  3. convert   one job per expected ARM file, grouped in classes
  4. fallback  files that cannot be produced from the PC data are copied from
               --fallback-arm-data when given
  5. report    coverage per class: identical / equivalent / converted /
               fallback / missing (counts and bytes), written to OUT/.pc_assets_report.json

With --arm-data (supplement mode, see arm_supplement.py) the same run also derives what the PC data cannot
give from the owner's ARM Data: whole files, archive entries, atlas blocks and metadata, with a provenance
report (pc / pc-approximate / arm-supplement / placeholder / missing).  --arm-pack PACK does the same from an
ARM asset package made once from that directory (arm_pack.py): the same tree, without the ARM Data directory.

The ISO images, the extracted tree and the converted files are the owner's
copyrighted material: this tool contains none of it, and nothing it writes
should be committed or redistributed.
"""

import argparse
import collections
import hashlib
import json
import multiprocessing
import os
import shutil
import sys
import time
import traceback

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)

import armtree          # noqa: E402
import jobs as jobmod   # noqa: E402

TOOL_VERSION = 'pc_iso_to_arm_data 5'
CONVERTER_MODULES = ['cddata_conv', 'audio_conv', 'model_conv', 'movie_conv', 'portextra_conv']
AAR_MODULE = 'aar_conv'          # added by --rebuild-aar
STATUS_ORDER = ['identical', 'equivalent', 'converted', 'placeholder', 'fallback', 'missing']


def log(msg=''):
    print(msg, flush=True)


# --------------------------------------------------------------------------
# inventory
# --------------------------------------------------------------------------
_MAGICS = [
    (b'DAT\x00', 'DAT container'), (b'ALLZ', 'ALLZ'), (b'ALAR', 'ALAR archive'),
    (b'TIM2', 'TIM2 texture'), (b'RIFF', 'RIFF/WAVE'), (b'\x00\x00\x01\xba', 'MPEG-PS'),
    (b'MZ', 'PE'), (b'\x7fELF', 'ELF'), (b'BM', 'BMP'), (b'\x13\x13', 'TXM'),
    (b'\x14\x14', 'TXM'), (b'ALSN', 'ALSN'), (b'#def', 'C header'),
]


def sniff(path):
    try:
        with open(path, 'rb') as f:
            head = f.read(8)
    except OSError:
        return '?'
    for m, name in _MAGICS:
        if head.startswith(m):
            return name
    ext = os.path.splitext(path)[1].lower().lstrip('.')
    return ext or 'data'


def _read_inventory(path):
    cache = {}
    try:
        with open(path, encoding='utf-8') as f:
            next(f, None)
            for line in f:
                t = line.rstrip('\n').split('\t')
                if len(t) >= 3:
                    cache[t[0]] = (int(t[1]), t[2])
    except (OSError, ValueError):
        return {}, 0
    return cache, os.path.getmtime(path)


def scan_tree(root, inventory=None):
    """Inventory of an already extracted tree: [(relpath, size, md5)].  Files whose size matches the previous
    inventory (`inventory`, a pc_inventory.tsv) and that are not newer than it keep their recorded md5."""
    cache, stamp = _read_inventory(inventory) if inventory else ({}, 0)
    rows = []
    for dp, dn, fn in os.walk(root):
        dn.sort()
        for f in sorted(fn):
            if f.startswith('.inventory') or f.endswith('.part'):
                continue
            p = os.path.join(dp, f)
            rel = os.path.relpath(p, root).replace(os.sep, '/')
            size = os.path.getsize(p)
            old = cache.get(rel)
            if old and old[0] == size and os.path.getmtime(p) <= stamp:
                rows.append((rel, size, old[1]))
                continue
            h = hashlib.md5()
            with open(p, 'rb') as fh:
                for b in iter(lambda: fh.read(1 << 20), b''):
                    h.update(b)
            rows.append((rel, size, h.hexdigest()))
    rows.sort()
    return rows


def write_inventory(work, root, rows):
    path = os.path.join(work, 'pc_inventory.tsv')
    tmp = path + '.tmp'
    with open(tmp, 'w', encoding='utf-8') as w:
        w.write('path\tsize\tmd5\ttype\n')
        for rel, size, md5 in rows:
            w.write('%s\t%d\t%s\t%s\n' % (rel, size, md5, sniff(os.path.join(root, rel))))
    os.replace(tmp, path)
    return path


# --------------------------------------------------------------------------
# job runner
# --------------------------------------------------------------------------
_G = {}   # worker globals (inherited through fork)


def _file_md5(path):
    h = hashlib.md5()
    with open(path, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def _fingerprint(job, ctx):
    srcs = []
    for s in job.sources:
        srcs.append([s.lower(), ctx.pc_md5.get(s.lower(), '')])
    ent = ctx.arm_manifest.get(job.out_rel)
    parts = [TOOL_VERSION, getattr(job, 'version', 0), srcs, ctx.compress,
             getattr(ctx, 'audio_format', '') if job.klass.startswith(('asn.', 'audio.')) else '',
             ent.params if ent else '', ent.md5 if ent else '']
    if job.klass.startswith(('aar.', 'ui.')):
        # the status of an aar file depends on whether it was verified against the ARM file; appended only for
        # these classes so that the fingerprints (state files) of every other job stay as they were
        parts.append(bool(ctx.arm_ref))
    blob = json.dumps(parts, sort_keys=True)
    return hashlib.sha1(blob.encode()).hexdigest()


def _classify(ctx, job, size, md5, info):
    ent = ctx.arm_manifest.get(job.out_rel)
    st = info.get('status')
    if ent is not None and md5 == ent.md5 and st != 'placeholder':
        return 'identical'               # byte-identical to the ARM file, whatever the converter claims
    if st:
        return st
    if ent is not None:
        if info.get('raw_md5') and info['raw_md5'] == ent.raw_md5:
            return 'equivalent'
    return 'converted'


def _run_job(idx):
    job = _G['jobs'][idx]
    ctx = _G['ctx']
    out = os.path.join(_G['out'], job.out_rel)
    state = _G['state'].get(job.out_rel)
    fp = _fingerprint(job, ctx)
    if state and state.get('fp') == fp and os.path.exists(out) \
            and os.path.getsize(out) == state['size']:
        r = dict(state)
        r['skipped'] = True
        return idx, r
    t0 = time.time()
    try:
        res = job.produce(ctx)
    except Exception as e:      # noqa: BLE001 - reported per file
        return idx, {'error': '%s: %s' % (type(e).__name__, e),
                     'trace': traceback.format_exc(limit=4)}
    if isinstance(res, tuple):
        data, info = res
    else:
        data, info = res, {}
    if data is None:
        return idx, {'error': 'converter returned no data'}
    os.makedirs(os.path.dirname(out), exist_ok=True)
    tmp = out + '.part'
    with open(tmp, 'wb') as f:
        f.write(data)
    os.replace(tmp, out)
    md5 = hashlib.md5(data).hexdigest()
    r = {'fp': fp, 'size': len(data), 'md5': md5, 'src': list(job.sources),
         'status': _classify(ctx, job, len(data), md5, info),
         'note': info.get('note', ''), 'secs': round(time.time() - t0, 2)}
    if info.get('prov'):
        r['prov'] = info['prov']
    return idx, r


def run_jobs(ctx, job_list, out, state, workers, checkpoint=None):
    _G.update(jobs=job_list, ctx=ctx, out=out, state=state)
    results = {}
    todo = list(range(len(job_list)))
    t0 = time.time()
    done = 0
    total = len(todo)

    def note(idx, r):
        nonlocal done
        results[job_list[idx].out_rel] = r
        done += 1
        if r.get('error'):
            log('  ERROR %s: %s' % (job_list[idx].out_rel, r['error']))
        if done % 200 == 0 or done == total:
            log('  converted %d/%d (%.0f s, %d up to date)' % (
                done, total, time.time() - t0, sum(1 for x in results.values() if x.get('skipped'))))
        if checkpoint is not None and done % 25 == 0:
            checkpoint(results)         # an interrupted run keeps the finished jobs (resumable)

    use_pool = workers > 1 and 'fork' in multiprocessing.get_all_start_methods()
    if use_pool:
        mp = multiprocessing.get_context('fork')
        with mp.Pool(workers) as pool:
            for idx, r in pool.imap_unordered(_run_job, todo, chunksize=4):
                note(idx, r)
    else:
        for idx in todo:
            note(*_run_job(idx))
    return results


# --------------------------------------------------------------------------
# main
# --------------------------------------------------------------------------
def load_converters(log_fn):
    mods = []
    for name in CONVERTER_MODULES:
        try:
            mods.append(__import__(name))
        except ImportError as e:
            log_fn('note: converter module %s not available (%s)' % (name, e))
    return mods


class _DirFallback:
    """--fallback-arm-data DIR: copy a file of that directory unless an identical one is already in the output"""

    def __init__(self, root):
        self.root = root

    def has_file(self, rel):
        return os.path.isfile(os.path.join(self.root, rel))

    def place(self, rel, dst):
        src = os.path.join(self.root, rel)
        if not (os.path.exists(dst) and os.path.getsize(dst) == os.path.getsize(src) and _file_md5(dst) == _file_md5(src)):
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            tmp = dst + '.part'
            shutil.copyfile(src, tmp)
            os.replace(tmp, dst)


def class_selected(klass, only):
    if not only:
        return True
    return any(klass == o or klass.startswith(o + '.') for o in only)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--cd1', help='ISO image of disc 1 (DENGO_FINAL..._CD1.iso)')
    ap.add_argument('--cd2', help='ISO image of disc 2')
    ap.add_argument('--out', help='output directory: the ARM-format Data tree')
    ap.add_argument('--work', help='work directory for the extracted PC tree '
                                   '(default: OUT.work); needs ~2.8 GB')
    ap.add_argument('--pc-tree', help='use an already extracted application tree instead of '
                                      'reading the ISO images')
    ap.add_argument('--fallback-arm-data', help='ARM Data directory; fills every file that cannot '
                                                'be produced from the PC data')
    ap.add_argument('--verify-against', help='ARM Data directory to compare converted files with '
                                             '(byte compare; decoded compare for ALLZ files)')
    ap.add_argument('--only', nargs='+', default=[], metavar='CLASS',
                    help='only these classes (prefix match: cddata, cddata.mapdata, asn, ...)')
    ap.add_argument('--prefer-arm', nargs='+', default=[], metavar='NAME',
                    help='keep the owner\'s ARM copy for these classes or relative paths (e.g. '
                         'cddata.trm cddata/2d/game2d_mem.dat) instead of the PC conversion; '
                         'needs --fallback-arm-data or --arm-data (same as --prefer NAME=arm)')
    ap.add_argument('--arm-data', metavar='ARM_DATA',
                    help="supplement mode: the owner's ARM Data directory. ONE command then gives a complete, consistent Data/ tree: the PC "
                         "data wherever it derives the content, the ARM content for exactly the rest, with a provenance report (see "
                         "--supplement; implies --rebuild-aar unless only the level 'files' is asked for). Everything ARM-derived (the atlas "
                         "layout, the placement maps, uv exceptions, ui tables, the block comparison) is computed inside the run into WORK/arm; "
                         "nothing ARM-derived is written anywhere else. --fallback-arm-data X is --arm-data X --supplement files")
    ap.add_argument('--arm-pack', metavar='PACK',
                    help="supplement mode from an ARM asset package (made once from the owner's ARM Data with arm_pack.py make) instead of the "
                         "ARM Data directory: the same tree, byte for byte, without that directory, without the layout measurement (the "
                         "94 minute chain) and without scipy. Same levels / flags as --arm-data (--supplement, --prefer, --supplement-entries, "
                         "--texel-tolerance, --include-port-extra); the pack limits what is possible (texel tolerance not below the pack's, "
                         "--supplement-entries all needs a pack made with --entries all, the ARM-only media files need a pack with media). "
                         "Alternative to --arm-data")
    ap.add_argument('--arm-pack-record', metavar='DIR', help=argparse.SUPPRESS)   # arm_pack.py make: record what a pack must hold into DIR
    ap.add_argument('--supplement', metavar='LEVELS',
                    help="with --arm-data: comma separated levels (default: all): files = whole files the PC data cannot produce (48 sound / "
                         "movie files, OsakaTextureD.aar, ...); meta = ARM ids / ui child tables / sky grades / car uv exceptions; entries = "
                         "ARM-only, stand-in and differing entries of the rebuilt archives and ui children (needs the ARM layout); texels = "
                         "atlas blocks the PC composite does not reproduce within --texel-tolerance (needs the ARM layout)")
    ap.add_argument('--supplement-entries', choices=['reachable', 'all'], default='reachable',
                    help="ARM-only model entries to inject: only those the original binary can reach (default; the scenery archives hold ~2,460 "
                         "name-list entries nothing places) or all of them")
    ap.add_argument('--supplement-approx', choices=['pc', 'arm', 'exact'], default='exact',
                    help="which scenery / car / effect models stay the PC-derived ones. exact (default): only those byte-identical to the ARM entry or equal in every "
                         "decoded drawn field (models_draw); every other model draws other pixels (a different serialisation of the same model: sphere, s16 rounding, "
                         "vertex / triangle order, uv rounding; or uv / plane differ) and the ARM entry replaces it, so the frames are pixel-identical to the ARM tree's "
                         "(tens of thousands of entries; with --arm-pack the pack must have been made with --approx-entries exact). arm: the models whose uv / plane "
                         "differ come from the ARM (about 11,000, 52 MB), the others stay PC (frame MAE 0.10 - 0.68 mean, max 1.0). pc: all stay PC")
    ap.add_argument('--prefer', nargs='+', default=[], metavar='SPEC',
                    help="where PC and ARM both exist, per class (prefix match) which source wins: CLASS=pc|arm, or a bare pc / arm for "
                         "everything. Default pc (the PC data is the higher-fidelity source wherever it derives the content); arm keeps the whole "
                         "ARM file of the class (byte-identical to the ARM tree)")
    ap.add_argument('--texel-tolerance', metavar='MAX[/RMS[/AMAX/ARMS]]',
                    help="texel level: a PC block is kept when its decode deviates from the ARM block's decode by at most MAX levels in any "
                         "channel and RMS over the block (default 32/12/32/12: the ETC1 encoder floor measured on Effect.aar, whose images "
                         "exist as raw BGRA next to the ARM's ETC1 file)")
    ap.add_argument('--arm-chain-only', nargs='+', metavar='NAME', default=None, help=argparse.SUPPRESS)   # developer / test switch: limit the ARM-derived chain to these car sections / lines
    ap.add_argument('--include-port-extra', choices=['table', 'all', 'none'], default='table',
                    help="files level: the 11 port.extra files of the reference directory are porting artefacts, not shipped game files: "
                         "'table' (default) copies only pdb_uv_cells.bin (read by the reimplementation, valid over the ARM layout), 'all' "
                         "copies the backups too, 'none' nothing")
    ap.add_argument('--audio-format', choices=['auto', 'vorbis', 'wav', 'pcm'], default='auto',
                    help="sound files: 'vorbis' = Ogg Vorbis payload like the ARM tree (needs ffmpeg), "
                         "'wav' = RIFF WAVE PCM payload in the ALSN container (stdlib only; loaded through "
                         "the original's WAV loader), 'pcm' = raw PCM payload (the reimplementation plays it; "
                         "the ORIGINAL CRASHES on it). Default 'auto' = wav: deterministic, no external tool, "
                         "verified through a full run of the original (~0.8 GB); vorbis is ~0.3 GB but its "
                         "bytes depend on the ffmpeg version")
    ap.add_argument('--compress', choices=['allz', 'none'], default=None,
                    help='store files ALLZ-compressed where the ARM tree does (byte-identical to it; '
                         'needs a C compiler for speed) or raw (both consumers accept raw files). '
                         'Default: allz when the accelerator is available, else none')
    ap.add_argument('--trm-mode', choices=['arm', 'pc'], default='arm',
                    help="train model packs: 'arm' = the ARM form (texture indices zeroed, one-entry "
                         "texture directory; default) or 'pc' = the PC file unchanged")
    ap.add_argument('--rebuild-aar', action='store_true',
                    help='rebuild the *.aar / *.atx files the PC data can produce (car models + atlases, BGTexture, '
                         'map atlases, scenery models, effects, UI placeholders; see aar_conv.py) instead of taking '
                         'all of them from --fallback-arm-data. Files without a PC route (or without a placement '
                         'map) still come from --fallback-arm-data')
    ap.add_argument('--aar-only', nargs='+', default=[], metavar='CLASS',
                    help='with --rebuild-aar: rebuild only these aar classes (aar.section aar.section_tex aar.bg '
                         'aar.texture aar.model aar.effect ui.atx; prefix match, e.g. aar); the others stay on the ARM copy')
    ap.add_argument('--aar-placement', metavar='DIR',
                    help='directory of the atlas placement maps (<ARMArchive>.json, module B; metadata derived from the '
                         "owner's ARM files, keep it out of git). Default: $PC_ASSETS_AAR_PLACEMENT, else WORK/aar_placement")
    ap.add_argument('--aar-layout', choices=['pc', 'arm'], default=None,
                    help="with --rebuild-aar: where the atlas layout (which image sits where in which plane) comes from. 'pc' = generated from the "
                         "PC data alone (aar/layout_pc.py; the default when no --aar-placement is given; needs NO ARM file); 'arm' = the placement "
                         "maps measured on the ARM atlases (--aar-placement; the default when one is given; exact UVs / positions)")
    ap.add_argument('--aar-metadata', metavar='DIR',
                    help='with --rebuild-aar: optional directory of small ARM-derived tables (plane_ids.json, ui_children.json, extra_sources/; '
                         'written by aar/arm_metadata.py from the owner\'s ARM Data, keep it out of git). With it the plane ids / ui child '
                         'rectangles / alias entries equal the ARM files; without it the PC-only synthetic ones are used')
    ap.add_argument('--aar-extra-tables', metavar='DIR',
                    help='directory of <Line>Model.json source tables of the scenery archives\' ARM-only alias entries (module W1; ARM-derived '
                         'metadata like the placement maps). Default: $PC_ASSETS_AAR_EXTRA, else <placement dir>/../extra_sources when it exists')
    ap.add_argument('--aar-quality', choices=['fast', 'medium', 'exact'], default='fast',
                    help="ETC1 encoder of the rebuilt atlases: 'fast' = average colours only (default; against the ARM decode of the "
                         "real PC sources it is closer than 'medium' and 3-7x faster; 75.7 %% of the ARM bytes on exact sources); "
                         "'exact' = the closest model of the ARM tool found (fast, plus the zero-error search of 'medium' for exactly "
                         "representable blocks; 76.1 %%; 5-8x slower than fast; still NOT bit-exact); 'medium' = the ETCPACK "
                         "'medium perceptual' search as read from the original (65.6 %%, slowest). See local/research/aar_etc1_encoder_2026-11-14.md")
    ap.add_argument('--ui-atx', choices=['placeholder', 'arm'], default='placeholder',
                    help="the four Plug & Play UI atlases (no PC source): marked 'placeholder' images, or leave them to "
                         "--fallback-arm-data ('arm')")
    ap.add_argument('--nice', type=int, default=10,
                    help='with --rebuild-aar: lower the priority of this process and its workers by N (default 10; 0 = off)')
    ap.add_argument('--jobs', type=int, default=min(4, os.cpu_count() or 1))
    ap.add_argument('--list-classes', action='store_true')
    ap.add_argument('--no-extract', action='store_true',
                    help='reuse the work/cab_files tree as it is (no ISO needed)')
    a = ap.parse_args(argv)

    supp_levels, prefer = [], ('pc', {})
    arm_src = None                      # the ARM source of the supplement: the directory (None: Supplement opens it) or a pack
    supp_mode = bool(a.arm_data or a.arm_pack)
    if a.arm_data and a.arm_pack:
        ap.error('--arm-data and --arm-pack are alternatives: the ARM Data directory or the ARM asset package made from it, not both')
    if supp_mode:
        import arm_supplement
        if a.fallback_arm_data:
            ap.error('--arm-data / --arm-pack replace --fallback-arm-data (--fallback-arm-data X is --arm-data X --supplement files)')
        if a.arm_pack_record and not a.arm_data:
            ap.error('--arm-pack-record needs --arm-data')
        if a.arm_data and not os.path.isdir(a.arm_data):
            ap.error('--arm-data: %s is not a directory' % a.arm_data)
        if a.arm_pack:
            from aar import supp_pack
            try:
                arm_src = supp_pack.PackSource(a.arm_pack)
            except supp_pack.PackError as e:
                ap.error('--arm-pack: %s' % e)
        try:
            supp_levels = arm_supplement.parse_levels(a.supplement, True)
            prefer = arm_supplement.parse_prefer(a.prefer + ['%s=arm' % x for x in a.prefer_arm])
        except ValueError as e:
            ap.error(str(e))
        if a.supplement_approx == 'exact' and not any('ui.atx'.startswith(k) for k in prefer[1]):
            # the ui sheets (DiaThumb.atx: diagram thumbnails): the PC pictures within the ui tolerance render slightly differently (diagram / line select screens, MAE 0.01 - 0.08), the ARM sheet whole does not
            prefer[1]['ui.atx'] = 'arm'
            print('--supplement-approx exact: the ui sheets come from the ARM file whole (--prefer ui.atx=arm; give --prefer ui.atx=pc to keep the PC pictures)', file=sys.stderr)
        if set(supp_levels) & {'entries', 'texels', 'meta'}:
            a.rebuild_aar = True              # the supplement fills the rebuilt archives (see arm_supplement.py)
        if a.aar_layout == 'pc' and set(supp_levels) & {'entries', 'texels'}:
            ap.error("--aar-layout pc cannot be combined with the supplement levels 'entries' / 'texels' (ARM entries and blocks mean "
                     "something over the ARM layout only)")
        if arm_src is not None:
            from aar import supp_merge as _sm
            try:
                pack_warnings = arm_src.require(supp_levels, a.supplement_entries, _sm.Tol.parse(a.texel_tolerance), approx=a.supplement_approx)
            except supp_pack.PackError as e:
                ap.error('--arm-pack: %s' % e)
    else:
        if a.supplement or a.prefer or a.texel_tolerance:
            ap.error('--supplement / --prefer / --texel-tolerance need --arm-data or --arm-pack')
    mods = load_converters(log)
    if a.rebuild_aar and a.nice > 0 and hasattr(os, 'nice'):
        try:
            os.nice(a.nice)        # the workers (fork) inherit it: the ETC1 encoding of the atlases is CPU bound for an hour
        except OSError:
            pass
    if a.rebuild_aar:
        try:
            mods.append(__import__(AAR_MODULE))
        except ImportError as e:
            ap.error('--rebuild-aar: %s is not importable (%s); the aar rebuild needs numpy' % (AAR_MODULE, e))
    audio_fmt = ''
    for m in mods:
        if m.__name__ == 'audio_conv':
            fmt = a.audio_format
            if fmt == 'auto':
                fmt = 'wav'
            m.configure(format=fmt)
            audio_fmt = fmt
    classes = {}
    for m in mods:
        classes.update(getattr(m, 'CLASSES', {}))
    arm = armtree.load_manifest()
    if a.list_classes:
        per = collections.Counter(e.klass for e in arm.values())
        for k in sorted(set(classes) | set(per)):
            log('%-18s %5d expected files  %s' % (k, per.get(k, 0), classes.get(k, '')))
        return 0
    if not a.out:
        ap.error('--out is required')
    out = os.path.abspath(a.out)
    work = os.path.abspath(a.work or (out.rstrip('/') + '.work'))
    os.makedirs(out, exist_ok=True)
    os.makedirs(work, exist_ok=True)

    # 1. extract
    t0 = time.time()
    if a.pc_tree:
        pc_root = os.path.abspath(a.pc_tree)
        log('[1/5] using the extracted tree %s' % pc_root)
        rows = scan_tree(pc_root, os.path.join(work, 'pc_inventory.tsv'))
    else:
        pc_root = os.path.join(work, 'cab_files')
        if a.no_extract:
            log('[1/5] reusing %s' % pc_root)
            rows = scan_tree(pc_root, os.path.join(work, 'pc_inventory.tsv'))
        else:
            if not (a.cd1 and a.cd2):
                ap.error('--cd1 and --cd2 are required (or --pc-tree / --no-extract)')
            import pcsrc
            log('[1/5] reading the ISO images and the InstallShield cabinet ...')
            src = pcsrc.open_pc_source(a.cd1, a.cd2)
            log('      cabinet: %d application files in group "%s"' % (len(src.files), src.app_group))
            rows = src.extract_tree(pc_root, log=log)
    log('      %d PC files, %.1f MB (%.0f s)' % (len(rows), sum(r[1] for r in rows) / 1e6,
                                               time.time() - t0))

    # 2. inventory
    inv = write_inventory(work, pc_root, rows)
    log('[2/5] inventory: %s' % inv)
    pc_index = {r[0].lower(): r[0] for r in rows}
    pc_md5 = {r[0].lower(): r[2] for r in rows}

    compress = a.compress
    if compress != 'none':
        import allz
        fast = allz.accelerated()
        if compress is None:
            compress = 'allz' if fast else 'none'
            if not fast:
                log('note: no C compiler for the ALLZ accelerator: writing raw (uncompressed) files; '
                    'pass --compress allz to force the (very slow) pure-Python encoder')
        elif not fast:
            log('warning: the ALLZ accelerator is unavailable; the pure-Python encoder runs at '
                'about 0.02 MB/s (use --compress none to skip compression)')
    ctx = jobmod.Context(pc_root, pc_index, arm_ref=None,   # converters never read the ARM tree: only its fingerprints
                         log=log, arm_manifest=arm, compress=compress)
    ctx.pc_md5 = pc_md5
    ctx.skipped = {}                 # {out_rel: reason}: files a converter could not produce
    supp = None
    if supp_mode:
        if os.environ.get('AAR_CACHE_DIR') is None:
            os.environ['AAR_CACHE_DIR'] = os.path.join(work, 'aar_bin')
        from aar import supp_merge
        supp = arm_supplement.Supplement(
            arm_src if arm_src is not None else a.arm_data, supp_levels, work, out, pc_root, pc_md5, log=log, prefer=prefer,
            entries_mode=a.supplement_entries, tol=supp_merge.Tol.parse(a.texel_tolerance), port_extra=a.include_port_extra,
            jobs=max(1, a.jobs), approx_mode=a.supplement_approx)
        if a.arm_pack_record:
            from aar import supp_source
            supp.arm.recorder = supp_source.Recorder(os.path.abspath(a.arm_pack_record), supp.tol)
        chk = supp.check_arm(arm)
        if supp.is_pack:
            log('[2b/5] supplement from %s: levels %s, prefer %s, entries %s; %d of %d expected files known to the pack (%d with the expected size)' % (
                arm_src.describe(), ','.join(supp_levels) or '-', prefer[0] if not prefer[1] else '%s %s' % (prefer[0], prefer[1]),
                a.supplement_entries, chk['present'], chk['expected'], chk['size_equal']))
            for w in pack_warnings:
                log('      note: ' + w)
        else:
            log('[2b/5] supplement from %s: levels %s, prefer %s, entries %s; %d of %d expected files present (%d with the expected size), %d other files' % (
                supp.arm_root, ','.join(supp_levels) or '-', prefer[0] if not prefer[1] else '%s %s' % (prefer[0], prefer[1]),
                a.supplement_entries, chk['present'], chk['expected'], chk['size_equal'], chk['n_extra']))
        if chk['present'] < chk['expected']:
            log('      warning: %d expected ARM files are not in %s: those stay missing' % (chk['expected'] - chk['present'], supp.arm_root))
    if a.rebuild_aar:
        # the ARM tree is read ONLY to verify rebuilt aar files (status 'equivalent'), never to produce them
        ctx.arm_ref = os.path.abspath(a.verify_against) if a.verify_against else None
        import aar_conv
        threads = max(1, (os.cpu_count() or 1) // max(1, a.jobs))
        if supp is not None:
            # supplement mode: the ARM-derived layout / tables are computed by the driver itself (no hand-made directories, no environment
            # lookup of placement or alias tables)
            def _aar_wanted(k):
                # a class the owner takes whole from the ARM copy (--prefer CLASS=arm) needs no layout
                return class_selected(k, a.only) and supp.preference(k) != 'arm' and \
                    (not a.aar_only or any(k == o or k.startswith(o + '.') or o.startswith(k + '.') for o in a.aar_only))
            chain = [x for x in (a.arm_chain_only or [])]
            placement, meta_dir = supp.prepare(
                arm, want_cars=_aar_wanted('aar.section') or _aar_wanted('aar.section_tex'),
                want_lines=_aar_wanted('aar.texture') or _aar_wanted('aar.model'),
                only_cars=[x for x in chain if x not in ('YamanoteA', 'YamanoteB', 'Osaka', 'Tokaido', 'Chuo', 'Join')] or None if chain else None,
                only_lines=[x for x in chain if x in ('YamanoteA', 'YamanoteB', 'Osaka', 'Tokaido', 'Chuo', 'Join')] if chain else None)
            layout = 'arm' if supp.layout_arm else 'pc'
            extra = None
            metadata = meta_dir if (('meta' in supp_levels or 'entries' in supp_levels) and os.path.isdir(meta_dir)) else None
            if a.aar_metadata:
                log('      note: --aar-metadata is ignored in supplement mode (the tables are computed from --arm-data)')
        else:
            placement = a.aar_placement or os.environ.get('PC_ASSETS_AAR_PLACEMENT')
            if not placement and os.path.isdir(os.path.join(work, 'aar_placement')):
                placement = os.path.join(work, 'aar_placement')
            extra = a.aar_extra_tables or os.environ.get('PC_ASSETS_AAR_EXTRA')
            if not extra and placement and os.path.isdir(os.path.join(os.path.dirname(os.path.abspath(placement)), 'extra_sources')):
                extra = os.path.join(os.path.dirname(os.path.abspath(placement)), 'extra_sources')
            layout = a.aar_layout or ('arm' if placement else 'pc')
            if layout == 'arm' and not placement:
                ap.error('--aar-layout arm needs --aar-placement')
            if layout == 'pc':
                placement = None                    # the layout is generated from the PC data (aar.layout_pc), nothing of the ARM files is read
                extra = a.aar_extra_tables or os.environ.get('PC_ASSETS_AAR_EXTRA')       # no implicit ARM-derived alias tables
            metadata = os.path.abspath(a.aar_metadata) if a.aar_metadata else None
        aar_conv.configure(placement=os.path.abspath(placement) if placement else None, quality=a.aar_quality,
                           aar_only=a.aar_only, ui_atx=a.ui_atx, threads=min(threads, 4),
                           extra_tables=os.path.abspath(extra) if extra else None, layout=layout,
                           metadata=os.path.abspath(metadata) if metadata else None,
                           layout_dir=os.path.join(work, 'aar_layout_pc'))
        if os.environ.get('AAR_CACHE_DIR') is None:
            os.environ['AAR_CACHE_DIR'] = os.path.join(work, 'aar_bin')
        log('      --rebuild-aar: layout %s, placement maps %s, ETC1 %s, classes %s' % (
            layout, placement or '(generated from the PC data)', a.aar_quality, ' '.join(a.aar_only) or 'all'))
    ctx.work = work
    ctx.trm_mode = a.trm_mode
    ctx.audio_format = audio_fmt

    # 3. convert
    log('[3/5] converting ...')
    job_list = []
    all_job_files = set()              # every file some converter produces (before --only): the others are the ARM Data's to give
    for m in mods:
        try:
            for j in m.build_jobs(ctx):
                all_job_files.add(j.out_rel)
                if class_selected(j.klass, a.only):
                    job_list.append(j)
        except Exception as e:   # noqa: BLE001
            log('ERROR building jobs of %s: %s' % (m.__name__, e))
            traceback.print_exc()
    prefer_arm_files = set()              # supplement mode: files whose class the owner wants from the ARM copy
    if supp is not None and (prefer[0] == 'arm' or prefer[1]):
        n0 = len(job_list)
        keep_jobs = []
        for j in job_list:
            if supp.preference(j.klass, j.out_rel) == 'arm' and supp.arm.has(j.out_rel):
                prefer_arm_files.add(j.out_rel)
            else:
                keep_jobs.append(j)
        job_list = keep_jobs
        log('      --prefer arm: %d files left to the ARM copy' % (n0 - len(job_list)))
        if supp.is_pack:
            lacking = sorted(p for p in prefer_arm_files if not supp.arm.has_file(p))
            if lacking:
                ap.error('--prefer ...=arm: the ARM pack does not hold the whole ARM files of %d files (%s%s): %s' % (
                    len(lacking), ', '.join(lacking[:5]), ' ...' if len(lacking) > 5 else '', supp.arm.why_no_file(lacking[0])))
    elif a.prefer_arm and supp is None:
        if not a.fallback_arm_data:
            ap.error('--prefer-arm needs --fallback-arm-data (or --arm-data)')
        keep = [x.lower() for x in a.prefer_arm]

        def kept(j):
            return any(j.klass.lower() == k or j.klass.lower().startswith(k + '.') or
                       j.out_rel.lower() == k for k in keep)
        n0 = len(job_list)
        job_list = [j for j in job_list if not kept(j)]
        log('      --prefer-arm: %d files left to the ARM copy' % (n0 - len(job_list)))
    seen = {}
    for j in job_list:
        if j.out_rel in seen:
            log('warning: %s produced by two converters (%s and %s); keeping the first' % (
                j.out_rel, seen[j.out_rel].klass, j.klass))
        else:
            seen[j.out_rel] = j
    job_list = list(seen.values())
    job_list.sort(key=lambda j: j.out_rel)
    if supp is not None:
        n_wrapped = supp.wrap_jobs(job_list)
        log('      supplement: %d rebuilt archives / sheets are post-processed against the ARM files (the PC products are cached in %s)' % (
            n_wrapped, supp.cache))

    state_path = os.path.join(out, '.pc_assets_state.json')
    try:
        with open(state_path) as f:
            state = json.load(f)
    except Exception:       # noqa: BLE001
        state = {}
    def save_state(res):
        for k, r in res.items():
            if not r.get('error'):
                state[k] = {x: r[x] for x in ('fp', 'size', 'md5', 'status', 'note', 'src', 'prov') if x in r}
        tmp = state_path + '.tmp'
        with open(tmp, 'w') as f:
            json.dump(state, f, sort_keys=True)
        os.replace(tmp, state_path)

    results = run_jobs(ctx, job_list, out, state, max(1, a.jobs), checkpoint=save_state)
    save_state(results)

    # 4. fallback + accounting
    log('[4/5] fallback and coverage ...')
    rep = collections.OrderedDict()

    status_cols = STATUS_ORDER + (['supplemented'] if supp is not None else [])

    def cell(klass):
        return rep.setdefault(klass, {s: [0, 0] for s in status_cols + ['expected']})

    produced = {}
    for k, r in results.items():
        if r.get('error'):
            continue
        produced[k] = r
    errors = {k: r['error'] for k, r in results.items() if r.get('error')}
    fb = supp.arm if supp is not None else (_DirFallback(a.fallback_arm_data) if a.fallback_arm_data else None)
    record = bool(supp is not None and getattr(supp.arm, 'recorder', None) is not None)
    recorded_files = {}                   # arm_pack.py make: the files the files level would copy (nothing is copied)
    detail = {}
    sources = {}
    missing_why = {}
    for path, ent in sorted(arm.items()):
        # --only limits what is converted; with a fallback directory the rest of the tree is
        # still completed from it, without one only the selected classes are accounted
        if not fb and not class_selected(ent.klass, a.only):
            continue
        c = cell(ent.klass)
        c['expected'][0] += 1
        c['expected'][1] += ent.size
        r = produced.get(path)
        if r is not None:
            st = r['status']
            c[st][0] += 1
            c[st][1] += r['size']
            detail[path] = st
            sources[path] = r.get('src', [])
            continue
        if fb:
            want = True
            if supp is not None:
                if path in prefer_arm_files or supp.preference(ent.klass, path) == 'arm':
                    want = True
                else:
                    want, why = supp.want_file(path, ent)
                    if not want:
                        missing_why[path] = why
            if want and fb.has_file(path):
                if record:
                    if path not in all_job_files:           # a file of a class this run did not select is no ARM file to keep
                        recorded_files[path] = ent.klass
                else:
                    fb.place(path, os.path.join(out, path))
                c['fallback'][0] += 1
                c['fallback'][1] += ent.size
                detail[path] = 'fallback'
                continue
            if want and supp is not None and supp.is_pack:
                missing_why[path] = 'not in the ARM pack: ' + supp.arm.why_no_file(path)
        c['missing'][0] += 1
        c['missing'][1] += ent.size
        detail[path] = 'missing'
    if record:
        supp.arm.recorder.save_json('files.json', recorded_files)

    # 5. verify + report
    verify = None
    if a.verify_against:
        verify = verify_against(out, a.verify_against, detail, arm)
    print_report(rep, errors, verify, pc_index, arm, a, ctx.skipped, produced, status_cols)
    notes = {k: r.get('note', '') for k, r in produced.items() if r.get('note') and k.endswith(('.aar', '.atx'))}
    rpt = {'tool': TOOL_VERSION, 'classes': rep, 'errors': errors, 'files': detail, 'sources': sources,
           'verify': verify, 'notes': notes, 'skipped': dict(sorted(ctx.skipped.items()))}
    if supp is not None:
        prov = arm_supplement.build_provenance(supp, arm, detail, produced, missing_why, prefer_arm_files)
        arm_supplement.print_provenance(prov, log)
        rpt['provenance'] = prov
    tmp = os.path.join(out, '.pc_assets_report.json.tmp')
    with open(tmp, 'w') as f:
        json.dump(rpt, f, indent=1, sort_keys=True)
    os.replace(tmp, os.path.join(out, '.pc_assets_report.json'))
    return 1 if errors else 0


def verify_against(out, ref, detail, arm):
    """Compare produced files with the owner's ARM tree."""
    res = collections.Counter()
    differing = []
    for path, st in detail.items():
        if st in ('fallback', 'missing'):
            continue
        a = os.path.join(out, path)
        b = os.path.join(ref, path)
        if not os.path.isfile(b):
            res['no reference'] += 1
            continue
        if os.path.getsize(a) == os.path.getsize(b) and _file_md5(a) == _file_md5(b):
            res['byte-identical'] += 1
        else:
            res['differs'] += 1
            differing.append(path)
    return {'counts': dict(res), 'differing': sorted(differing)[:2000]}


def print_report(rep, errors, verify, pc_index, arm, a, skipped=None, produced=None, status_cols=None):
    log('[5/5] coverage report')
    cols = list(status_cols or STATUS_ORDER)
    hdr = '%-16s %8s' % ('class', 'expected') + ''.join(' %11s' % s for s in cols)
    log(hdr)
    tot = {s: [0, 0] for s in cols + ['expected']}
    for klass, c in rep.items():
        log('%-16s %8d' % (klass, c['expected'][0]) +
            ''.join(' %11d' % c[s][0] for s in cols))
        for s in tot:
            tot[s][0] += c[s][0]
            tot[s][1] += c[s][1]
    log('%-16s %8d' % ('TOTAL', tot['expected'][0]) + ''.join(' %11d' % tot[s][0] for s in cols))
    log('bytes (MB):')
    aar_rows = [(k, c) for k, c in rep.items() if k.startswith(('aar.', 'ui.'))]
    for klass, c in aar_rows:
        log('%-16s %8.1f' % (klass, c['expected'][1] / 1e6) + ''.join(' %11.1f' % (c[s][1] / 1e6) for s in cols))
    log('%-16s %8.1f' % ('TOTAL', tot['expected'][1] / 1e6) + ''.join(' %11.1f' % (tot[s][1] / 1e6) for s in cols))
    if aar_rows:
        log('aar / atx files: identical = byte-identical to the ARM file, equivalent = rebuilt from the PC data and verified as '
            'the same pictures / geometry (--verify-against), converted = rebuilt from the PC data (not verified or not '
            'equivalent), placeholder = marked stand-in image, fallback = the ARM copy (no PC route)')
    if produced and aar_rows:
        dep = collections.Counter(arm[k].klass for k, r in produced.items()
                                  if k in arm and arm[k].klass.startswith(('aar.', 'ui.')) and 'ARM-derived placement' in r.get('note', ''))
        if dep:
            log('rebuilt files that depend on ARM-derived placement maps (where each PC image sits in the ARM atlas: measured once on the '
                "owner's ARM files, not derivable from the PC data alone): " + ', '.join('%s %d' % kv for kv in sorted(dep.items())))
    if skipped:
        by = collections.Counter(skipped.values())
        log('not produced from the PC data (%d files): %s' % (
            len(skipped), '; '.join('%s: %d' % (r, n) for r, n in by.most_common(6))))
    if verify:
        log('verification against %s: %s' % (a.verify_against, verify['counts']))
    if errors:
        log('%d jobs failed:' % len(errors))
        for k, v in sorted(errors.items())[:20]:
            log('  %s: %s' % (k, v))
    arm_l = {p.lower() for p in arm}
    extra = [r for r in pc_index.values() if r.lower() not in arm_l]
    log('PC files without an ARM counterpart by name: %d (see work/pc_inventory.tsv)' % len(extra))


if __name__ == '__main__':
    sys.exit(main())
