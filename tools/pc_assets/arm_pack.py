#!/usr/bin/env python3
"""ARM asset package: make it once from the owner's ARM Data, then build the complete Data/ tree without that directory.

  python3 arm_pack.py make --arm-data ARM_DATA (--cd1 CD1 --cd2 CD2 | --pc-tree TREE | --no-extract) --work WORK --out PACK
                           [--pack-tolerance MAX[/RMS[/AMAX/ARMS]]] [--entries reachable|all] [--media include|exclude]
                           [--whole CLASS ...] [--jobs N] [--stage DIR] [--resume] [--no-verify] [--keep-stage] [--force]
  python3 arm_pack.py verify PACK            # manifest, component sizes and sha256, zip integrity, record consistency
  python3 arm_pack.py info PACK [--json]     # what the pack holds: sizes per component / class, what it was made for

  python3 pc_iso_to_arm_data.py --cd1 CD1 --cd2 CD2 --work WORK --out OUT --arm-pack PACK [the supplement flags of --arm-data]

`make` runs the supplement of `pc_iso_to_arm_data.py --arm-data` once (all levels; the ARM-derived layout chain is measured, or taken from a
finished WORK/arm of an earlier run, the converter's own resumable task graph) with a recorder attached to the ARM source, then writes exactly
what that run read from the ARM Data into the pack (see `aar/supp_pack.py` for the format), and (unless --no-verify) builds the same archives a
second time from the finished pack and compares every file with the first build.  `--pack-tolerance` is the texel tolerance the pack serves:
it stores the ARM atlas blocks beyond that tolerance; a build with a looser (or equal) --texel-tolerance is exact, a tighter one is refused;
`--pack-tolerance 0` stores everything the exact mode needs (the 245 atlas files byte-identical to the ARM files) and is the largest pack.

The pack holds the original rights holders' assets: personal use of the owner's own copy, never committed, never redistributed.  `make` refuses
to write it inside a git work tree or into the open-source package folder.
"""

import argparse
import collections
import hashlib
import json
import lzma
import os
import shutil
import subprocess
import sys
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)

import armtree  # noqa: E402
from aar import supp_merge as M  # noqa: E402
from aar import supp_pack as SP  # noqa: E402


def log(msg=''):
    print(msg, flush=True)


# ---------------------------------------------------------------------------------------------------------------------
# helpers
# ---------------------------------------------------------------------------------------------------------------------
def _inside_git_or_package(path):
    """why `path` must not hold a pack, or None"""
    p = os.path.abspath(path)
    while True:
        if os.path.exists(os.path.join(p, '.git')):
            return 'inside the git work tree %s (a pack holds copyrighted assets: it must never be committed)' % p
        if 'opensource' in os.path.basename(p).lower():
            return 'inside the open-source package folder %s (never redistribute a pack)' % p
        q = os.path.dirname(p)
        if q == p:
            return None
        p = q


def _walk_files(root):
    out = []
    for dp, dn, fn in os.walk(root):
        dn.sort()
        for f in sorted(fn):
            if not f.endswith('.part'):
                out.append(os.path.join(dp, f))
    return sorted(out)


def _read(p):
    with open(p, 'rb') as f:
        return f.read()


def _compress_choice(data):
    """deterministic per-member method for whole files: incompressible payloads (ALLZ / Vorbis / MPEG) are stored"""
    if len(data) < 64:
        return 'store'
    head = data[:1 << 20]
    return 'store' if len(zlib.compress(head, 1)) > 0.97 * len(head) else 'lzma'


def _pc_fingerprint(pc_md5):
    h = hashlib.sha256()
    for k in sorted(pc_md5):
        h.update(('%s\t%s\n' % (k, pc_md5[k])).encode())
    return h.hexdigest()


def _code_hashes():
    from aar import supp_layout as L
    h = hashlib.sha256()
    for m in ('aar_conv', 'allz', 'model_conv', 'cddata_conv', 'audio_conv', 'movie_conv', 'portextra_conv', 'pc_iso_to_arm_data'):
        p = os.path.join(HERE, m + '.py')
        if os.path.exists(p):
            h.update(m.encode() + _read(p))
    aar = os.path.join(HERE, 'aar')
    for m in sorted(os.listdir(aar)):
        if m.endswith('.py') and not m.startswith('supp_'):
            h.update(m.encode() + _read(os.path.join(aar, m)))
    return L.code_hash(), h.hexdigest()[:16]


# ---------------------------------------------------------------------------------------------------------------------
# make
# ---------------------------------------------------------------------------------------------------------------------
def cmd_make(a):
    import pc_iso_to_arm_data as drv
    from aar import supp_layout as L
    why = _inside_git_or_package(a.out)
    if why:
        log('refusing to write the pack %s: %s' % (a.out, why))
        return 2
    out = os.path.abspath(a.out)
    if os.path.exists(out) and os.listdir(out) and not a.force:
        log('%s exists and is not empty (--force replaces it)' % out)
        return 2
    work = os.path.abspath(a.work or (out.rstrip('/') + '.work'))
    stage = os.path.abspath(a.stage or (out.rstrip('/') + '.stage'))
    for d in (work, stage):
        w = _inside_git_or_package(d)
        if w:
            log('refusing %s: %s' % (d, w))
            return 2
    try:
        tol = M.Tol.parse(a.pack_tolerance)
    except ValueError as e:
        log('--pack-tolerance: %s' % e)
        return 2
    if not os.path.isdir(a.arm_data):
        log('--arm-data: %s is not a directory' % a.arm_data)
        return 2
    if os.path.isdir(stage) and not a.resume:
        shutil.rmtree(stage)
    os.makedirs(stage, exist_ok=True)
    t_all = time.time()

    # 1. the recording run: the supplement of `--arm-data`, all levels, at the pack tolerance
    argv = ['--work', work, '--out', os.path.join(stage, 'out'), '--arm-data', a.arm_data, '--supplement', 'all',
            '--supplement-entries', 'reachable', '--texel-tolerance', tol.key(), '--only', 'aar', 'ui.atx', 'cddata.trm', 'cddata.trm2',
            '--jobs', str(a.jobs), '--nice', str(a.nice), '--arm-pack-record', stage, '--aar-quality', a.aar_quality]
    argv += ['--supplement-approx', getattr(a, 'approx_entries', 'exact')]
    if a.compress:
        argv += ['--compress', a.compress]
    if a.pc_tree:
        argv += ['--pc-tree', a.pc_tree]
    elif a.no_extract:
        argv += ['--no-extract']
    elif a.cd1 and a.cd2:
        argv += ['--cd1', a.cd1, '--cd2', a.cd2]
    else:
        log('the PC data: --cd1 / --cd2 (the ISO images), --pc-tree DIR or --no-extract (an existing WORK/cab_files) is required')
        return 2
    log('[make 1/4] recording run (the supplement of --arm-data, texel tolerance %s; the layout chain is measured or taken from %s/arm)' % (tol.key(), work))
    t0 = time.time()
    rc = drv.main(argv)
    if rc:
        log('the recording run failed (rc %s): no pack written' % rc)
        return 1
    log('      recording run done (%.0f s)' % (time.time() - t0))

    # 2. assemble
    log('[make 2/4] assembling the pack')
    t0 = time.time()
    pc_root = os.path.abspath(a.pc_tree) if a.pc_tree else os.path.join(work, 'cab_files')
    tmp = out + '.tmp'
    if os.path.exists(tmp):
        shutil.rmtree(tmp)
    os.makedirs(tmp)
    info = assemble(a, tol, work, stage, pc_root, tmp, L)
    if os.path.exists(out):
        shutil.rmtree(out)
    os.replace(tmp, out)
    log('      pack written: %s (%.1f MB, %.0f s)' % (out, sum(c['size'] for c in info['components'].values()) / 1e6, time.time() - t0))

    # 3. verify the files
    log('[make 3/4] verify (sizes, sha256, zip integrity)')
    rc = cmd_verify(argparse.Namespace(pack=out, quiet=True))
    if rc:
        return rc

    # 4. replay: build the same archives from the pack and compare
    if not a.no_verify:
        log('[make 4/4] replay: the same archives built from the finished pack, compared file by file with the recording run')
        rc = replay(a, out, work, stage, pc_root, tol)
        if rc:
            return rc
    else:
        log('[make 4/4] replay skipped (--no-verify)')
    if not a.keep_stage:
        shutil.rmtree(stage, ignore_errors=True)
    log('done: %s (%.0f s total)' % (out, time.time() - t_all))
    return 0


def _klass_of(rel, manifest):
    e = manifest.get(rel)
    return e.klass if e else '?'


def assemble(a, tol, work, stage, pc_root, tmp, L):
    manifest = armtree.load_manifest()
    # ARM file index: name, size, md5 of every expected file present in the ARM Data
    arm = L.ArmFiles(os.path.abspath(a.arm_data), os.path.join(work, 'arm', 'arm_inventory.tsv'))
    rows = []
    for rel in sorted(manifest):
        if arm.has(rel):
            rows.append('%s\t%d\t%s\n' % (rel, os.path.getsize(arm.path(rel)), arm.md5(rel)))
    arm.save()
    comps = {}
    acct = collections.OrderedDict()

    def finish_zip(name, zw):
        zw.close()
        path = zw.path
        comps[name] = {'file': os.path.basename(path), 'size': os.path.getsize(path), 'sha256': SP.sha256_file(path), 'members': zw.members,
                       'raw_bytes': zw.raw, 'optional': name in ('texels', 'entries_all', 'media'), 'needed_for': SP.NEEDED_FOR[name],
                       'description': SP.COMPONENTS[name][1]}

    # index
    p = os.path.join(tmp, 'index.tsv.xz')
    with lzma.open(p, 'wt', preset=6) as f:
        f.write(''.join(rows))
    comps['index'] = {'file': 'index.tsv.xz', 'size': os.path.getsize(p), 'sha256': SP.sha256_file(p), 'members': 1,
                      'raw_bytes': sum(len(r) for r in rows), 'optional': False, 'needed_for': 'every run',
                      'description': 'the ARM file index (name, size, md5 of the %d expected files)' % len(rows)}

    # layout
    zw = SP.ZipWriter(os.path.join(tmp, 'layout.zip'))
    n_layout = 0
    for p in _walk_files(os.path.join(stage, 'layout')):
        zw.add('layout/' + os.path.relpath(p, os.path.join(stage, 'layout')), _read(p))
        n_layout += 1
    for p in _walk_files(os.path.join(stage, 'meta')):
        zw.add('meta/' + os.path.relpath(p, os.path.join(stage, 'meta')), _read(p))
    zw.add('pc_reads.json', _read(os.path.join(stage, 'pc_reads.json')))
    finish_zip('layout', zw)

    # archives (+ texels, entries_all)
    za = SP.ZipWriter(os.path.join(tmp, 'archives.zip'))
    zt = SP.ZipWriter(os.path.join(tmp, 'texels.zip'))
    zx = SP.ZipWriter(os.path.join(tmp, 'entries_all.zip')) if a.entries == 'all' else None
    cnt = collections.defaultdict(lambda: collections.Counter())
    rec_root = os.path.join(stage, 'rec')
    arch_rels = sorted(os.path.relpath(p, rec_root)[:-5] for p in _walk_files(rec_root) if p.endswith('.json'))
    n_pc_missing = 0
    for rel in arch_rels:
        base = os.path.join(rec_root, rel)
        recb = _read(base + '.json')
        rec = json.loads(recb)
        klass = _klass_of(rel, manifest)
        c = cnt[klass]
        c['archives'] += 1
        c['entries'] += len(rec['entries'])
        c['payload_entries'] += len(rec['pay'])
        c['payload_bytes'] += sum(v[1] for v in rec['pay'].values())
        c['unreachable_entries'] += len(rec['payall'])
        c['unreachable_bytes'] += sum(v[1] for v in rec['payall'].values())
        c['verdicts'] += sum(1 for r in rec['entries'] if r[5] is not None)
        for k, pl in rec['atx'].items():
            if pl['m'] == 'b':
                c['planes_blocks'] += 1
                for s in pl['s']:
                    c['blocks_total'] += s['ns_n'] + s['n']
                    c['blocks_stored'] += s['n']
            else:
                c['planes_' + pl['m']] += 1
        if not rec['pc_md5']:
            n_pc_missing += 1
        za.add('a/%s.json' % rel, recb)
        pay = _read(base + '.pay')
        if pay:
            za.add('a/%s.pay' % rel, pay)
        tx = _read(base + '.tx')
        if tx:
            zt.add('x/%s.tx' % rel, tx)
        pall = _read(base + '.payall')
        if pall and zx is not None:
            zx.add('a/%s.payall' % rel, pall)
    trm_root = os.path.join(stage, 'trm')
    trm_rels = sorted(os.path.relpath(p, trm_root)[:-5] for p in _walk_files(trm_root) if p.endswith('.json')) if os.path.isdir(trm_root) else []
    for rel in trm_rels:
        base = os.path.join(trm_root, rel)
        recb = _read(base + '.json')
        rec = json.loads(recb)
        klass = _klass_of(rel, manifest)
        cnt[klass]['trm_files'] += 1
        cnt[klass]['trm_whole'] += rec['whole'] + (1 if rec['rc'] is False else 0)
        za.add('t/%s.json' % rel, recb)
        za.add('t/%s.pay' % rel, _read(base + '.pay'))
    finish_zip('archives', za)
    finish_zip('texels', zt)
    if zx is not None:
        finish_zip('entries_all', zx)

    # whole files
    with open(os.path.join(stage, 'files.json')) as f:
        recorded = json.load(f)
    whole = dict(recorded)
    for rel, e in manifest.items():
        if e.klass == 'ui.atx':
            whole[rel] = e.klass
        elif any(e.klass == c or e.klass.startswith(c + '.') for c in (a.whole or [])):
            whole[rel] = e.klass
    zf = SP.ZipWriter(os.path.join(tmp, 'files.zip'))
    zm = SP.ZipWriter(os.path.join(tmp, 'media.zip')) if a.media == 'include' else None
    media_missing = []
    for rel in sorted(whole):
        klass = whole[rel]
        if not arm.has(rel):
            continue
        is_media = klass.startswith(SP.MEDIA_PREFIXES)
        if is_media and zm is None:
            media_missing.append(rel)
            continue
        data = _read(arm.path(rel))
        (zm if is_media else zf).add('f/' + rel, data, _compress_choice(data))
        c = cnt[klass]
        c['whole_files'] += 1
        c['whole_bytes'] += len(data)
    finish_zip('files', zf)
    if zm is not None:
        finish_zip('media', zm)

    code_chain, code_product = _code_hashes()
    from arm_supplement import SUPP_VERSION
    import pc_iso_to_arm_data as drv
    with open(os.path.join(work, 'pc_inventory.tsv'), encoding='utf-8') as f:
        next(f, None)
        pc_md5 = {}
        for line in f:
            t = line.rstrip('\n').split('\t')
            if len(t) >= 3:
                pc_md5[t[0].lower()] = t[2]
    man = {
        'format': SP.FORMAT, 'format_version': SP.FORMAT_VERSION,
        'converter': {'tool': drv.TOOL_VERSION, 'supp_version': SUPP_VERSION, 'chain_code': code_chain, 'product_code': code_product,
                      'aar_quality': a.aar_quality, 'compress': a.compress or 'default'},
        'pc': {'fingerprint': _pc_fingerprint(pc_md5), 'files': len(pc_md5)},
        'arm': {'files': len(rows), 'listed_files': len(manifest)},
        'params': {'tolerance': tol.key(), 'tolerance_values': SP.tol_values(tol), 'entries': a.entries, 'approx': getattr(a, 'approx_entries', 'exact'), 'media': a.media,
                   'levels': ['files', 'meta', 'entries', 'texels'], 'whole_classes': sorted(a.whole or []),
                   'media_missing': media_missing},
        'components': comps,
        'accounting': {k: dict(v) for k, v in sorted(cnt.items())},
    }
    with open(os.path.join(tmp, 'manifest.json'), 'w') as f:
        json.dump(man, f, indent=1, sort_keys=True)
        f.write('\n')
    return man


def replay(a, pack, work, stage, pc_root, tol):
    """build the aar / atx / trm archives again, from the pack, into a fresh output and compare with the recording run's output"""
    out2 = os.path.join(stage, 'out_replay')
    shutil.rmtree(out2, ignore_errors=True)
    argv = [sys.executable, os.path.join(HERE, 'pc_iso_to_arm_data.py'), '--work', work, '--out', out2, '--arm-pack', pack, '--supplement', 'all',
            '--texel-tolerance', tol.key(), '--only', 'aar', 'ui.atx', 'cddata.trm', 'cddata.trm2', '--jobs', str(a.jobs), '--nice', str(a.nice),
            '--aar-quality', a.aar_quality]
    argv += ['--supplement-approx', getattr(a, 'approx_entries', 'exact')]
    if a.compress:
        argv += ['--compress', a.compress]
    argv += ['--pc-tree', pc_root] if a.pc_tree else ['--no-extract']
    t0 = time.time()
    with open(os.path.join(stage, 'replay.log'), 'w') as lf:
        rc = subprocess.call(argv, stdout=lf, stderr=subprocess.STDOUT)
    if rc:
        log('      the replay build failed (rc %d); see %s' % (rc, os.path.join(stage, 'replay.log')))
        return 1
    ref = os.path.join(stage, 'out')
    n = bad = 0
    mism = []
    for p in _walk_files(ref):
        rel = os.path.relpath(p, ref)
        if os.path.basename(rel).startswith('.'):
            continue
        q = os.path.join(out2, rel)
        if not rel.endswith(('.aar', '.atx', '.dat')):
            continue
        n += 1
        if not os.path.exists(q) or _read(p) != _read(q):
            bad += 1
            mism.append(rel)
    log('      replay: %d files compared, %d differ (%.0f s)' % (n, bad, time.time() - t0))
    if bad:
        for r in mism[:20]:
            log('        MISMATCH ' + r)
        log('the pack does not reproduce the recording run: not usable (see %s)' % os.path.join(stage, 'replay.log'))
        return 1
    shutil.rmtree(out2, ignore_errors=True)
    return 0


# ---------------------------------------------------------------------------------------------------------------------
# verify / info
# ---------------------------------------------------------------------------------------------------------------------
def cmd_verify(a):
    import json as _json
    import zipfile
    quiet = getattr(a, 'quiet', False)
    try:
        src = SP.PackSource(a.pack)
    except SP.PackError as e:
        log('FAIL: %s' % e)
        return 1
    errs = []
    m = src.m
    for name, c in sorted(m['components'].items()):
        p = os.path.join(src.root, c['file'])
        if not os.path.isfile(p):
            if not c.get('optional'):
                errs.append('component %s (%s) missing' % (name, c['file']))
            continue
        if os.path.getsize(p) != c['size']:
            errs.append('%s: size %d != manifest %d' % (c['file'], os.path.getsize(p), c['size']))
            continue
        if SP.sha256_file(p) != c['sha256']:
            errs.append('%s: sha256 differs from the manifest' % c['file'])
            continue
        if c['file'].endswith('.zip'):
            with zipfile.ZipFile(p) as z:
                bad = z.testzip()
                if bad:
                    errs.append('%s: member %s is corrupt' % (c['file'], bad))
                if len(z.namelist()) != c['members']:
                    errs.append('%s: %d members, the manifest says %d' % (c['file'], len(z.namelist()), c['members']))
    # record consistency
    if not errs and src.has_component('archives'):
        z = src._zip('archives')
        sizes = {i.filename: i.file_size for i in z.infolist()}
        for name in z.namelist():
            if not name.endswith('.json'):
                continue
            rec = _json.loads(z.read(name))
            pay = sizes.get(name[:-5] + '.pay', 0)
            for k, ref in list(rec.get('pay', {}).items()):
                if ref[0] + ref[1] > pay:
                    errs.append('%s: payload of %s outside the member' % (name, k))
                    break
            if name.startswith('a/'):
                tx = sizes.get('x/' + name[2:-5] + '.tx', 0) if src.has_component('texels') else None
                if tx is not None:
                    zt = src._zip('texels')
                    txs = {i.filename: i.file_size for i in zt.infolist()}
                    tx = txs.get('x/' + name[2:-5] + '.tx', 0)
                    for k, pl in rec['atx'].items():
                        if pl['m'] == 'b' and tx:
                            ends = [pl['hdr'], pl['tail']] + [s[x] for s in pl['s'] for x in ('bm', 'bl') if s[x]]
                            if any(r[0] + r[1] > tx for r in ends):
                                errs.append('%s: atlas record %s outside the texel member' % (name, k))
                                break
                        elif pl['m'] == 'b':
                            errs.append('%s: atlas record %s without texel member' % (name, k))
                            break
    if errs:
        for e in errs[:30]:
            log('FAIL: ' + e)
        return 1
    if not quiet:
        log('OK: %s (%d components, %.1f MB)' % (src.root, len(m['components']), sum(c['size'] for c in m['components'].values()) / 1e6))
    else:
        log('      OK (%d components, sizes and sha256 match the manifest, zip members intact)' % len(m['components']))
    return 0


def _member_class(name, manifest):
    if name.startswith('layout/'):
        b = name[7:]
        if b.endswith('.index.json'):
            return 'layout: map atlas index'
        if 'Tex' in b and not b.startswith(('Yamanote', 'Chuo', 'Osaka', 'Tokaido', 'Join')):
            return 'layout: car atlas maps (with uv_exc)'
        return 'layout: map atlas placement'
    if name.startswith('meta/'):
        return 'layout: meta tables'
    if name == 'pc_reads.json':
        return 'layout: PC input fingerprints'
    if name[:2] in ('a/', 't/', 'x/', 'f/'):
        rel = name[2:]
        for ext in ('.json', '.pay', '.payall', '.tx'):
            if rel.endswith(ext):
                rel = rel[:-len(ext)]
                break
        return _klass_of(rel, manifest)
    return '?'


def cmd_info(a):
    import zipfile
    try:
        src = SP.PackSource(a.pack)
    except SP.PackError as e:
        log('FAIL: %s' % e)
        return 1
    m = src.m
    manifest = armtree.load_manifest()
    rows = []
    for name, c in sorted(m['components'].items()):
        p = os.path.join(src.root, c['file'])
        if not os.path.isfile(p):
            rows.append((name, c['file'], 0, 0, 0, 'absent'))
            continue
        rows.append((name, c['file'], os.path.getsize(p), c['raw_bytes'], c['members'], c['needed_for']))
    detail = collections.defaultdict(lambda: [0, 0, 0])
    for name, c in m['components'].items():
        p = os.path.join(src.root, c['file'])
        if c['file'].endswith('.zip') and os.path.isfile(p):
            with zipfile.ZipFile(p) as z:
                for i in z.infolist():
                    d = detail[(name, _member_class(i.filename, manifest), i.filename.split('/')[0] + ('.pay' if i.filename.endswith(('.pay', '.payall')) else ''))]
                    d[0] += 1
                    d[1] += i.file_size
                    d[2] += i.compress_size
    if a.json:
        print(json.dumps({'manifest': m, 'components': rows, 'detail': {'|'.join(k): v for k, v in detail.items()}}, indent=1, sort_keys=True))
        return 0
    log(src.describe())
    p = m['params']
    c = m['converter']
    log('made by %s, supplement version %s, chain code %s, product code %s (aar quality %s, compress %s)' % (
        c['tool'], c['supp_version'], c['chain_code'], c['product_code'], c['aar_quality'], c['compress']))
    log('PC input fingerprint %s (%d files); ARM files in the index %d of %d expected' % (m['pc']['fingerprint'][:16], m['pc']['files'],
                                                                                       m['arm']['files'], m['arm']['listed_files']))
    log('serves: texel tolerance >= %s, --supplement-entries %s%s, media %s%s' % (
        p['tolerance'], 'reachable and all' if p['entries'] == 'all' else 'reachable', '', p['media'],
        ' (%d sound / movie files left out)' % len(p['media_missing']) if p['media_missing'] else ''))
    log('')
    log('%-12s %-17s %12s %12s %8s  %s' % ('component', 'file', 'bytes', 'raw bytes', 'members', 'needed for'))
    tot = [0, 0]
    for name, fn, size, raw, mem, need in rows:
        log('%-12s %-17s %12d %12d %8d  %s' % (name, fn, size, raw, mem, need))
        tot[0] += size
        tot[1] += raw
    log('%-12s %-17s %12d %12d' % ('TOTAL', '', tot[0], tot[1]))
    log('')
    log('%-12s %-34s %-10s %7s %13s %13s' % ('component', 'class / kind', 'part', 'members', 'raw bytes', 'packed bytes'))
    for (comp, klass, part), (n, raw, packed) in sorted(detail.items()):
        log('%-12s %-34s %-10s %7d %13d %13d' % (comp, klass, part, n, raw, packed))
    log('')
    log('accounting (counts recorded when the pack was made):')
    for klass, c in m['accounting'].items():
        log('  %-16s %s' % (klass, ', '.join('%s %d' % kv for kv in sorted(c.items()))))
    return 0


# ---------------------------------------------------------------------------------------------------------------------
def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    mk = sub.add_parser('make', help="make a pack from the owner's ARM Data")
    mk.add_argument('--arm-data', required=True, help="the owner's ARM Data directory")
    mk.add_argument('--out', required=True, help='the pack directory to write (not inside a git work tree)')
    mk.add_argument('--work', help='work directory of the converter run (extracted PC tree, PC products, the ARM-derived chain); default OUT.work. '
                                   'A WORK/arm of an earlier --arm-data run with finished chain tasks is reused (no 94 minute re-measure)')
    mk.add_argument('--cd1')
    mk.add_argument('--cd2')
    mk.add_argument('--pc-tree', help='an already extracted PC application tree')
    mk.add_argument('--no-extract', action='store_true', help='reuse WORK/cab_files as it is')
    mk.add_argument('--pack-tolerance', metavar='MAX[/RMS[/AMAX/ARMS]]', help='texel tolerance the pack serves (default: the converter default 32/12/32/12; '
                                                                           '0 = everything the exact mode needs)')
    mk.add_argument('--entries', choices=['reachable', 'all'], default='reachable',
                    help='ARM-only model entries to keep: the reachable ones (default) or also the ~6,800 unreachable ones (--supplement-entries all)')
    mk.add_argument('--approx-entries', choices=['pc', 'arm', 'exact'], default='exact',
                    help="which ARM model entries the pack keeps: exact (default) = every model that is not byte-identical or draw-equal to the PC-derived one "
                         "(a build then has frames pixel-identical to the ARM tree's; tens of thousands of entries); arm = only the models whose uv / plane "
                         "differ (about 11,000 entries, 52 MB raw / 11 MB packed); pc = none of these (the PC-approximate models stay PC). A build needs "
                         "--supplement-approx of the same or a lower level")
    mk.add_argument('--media', choices=['include', 'exclude'], default='include',
                    help='the 48 ARM-only sound / movie files (default include; exclude: a build from the pack reports them missing)')
    mk.add_argument('--whole', nargs='+', default=[], metavar='CLASS',
                    help='also keep the whole ARM files of these classes (for --prefer CLASS=arm; e.g. aar.bg ui cddata.menu)')
    mk.add_argument('--aar-quality', choices=['fast', 'medium', 'exact'], default='fast')
    mk.add_argument('--compress', choices=['allz', 'none'], default=None)
    mk.add_argument('--jobs', type=int, default=min(4, os.cpu_count() or 1))
    mk.add_argument('--nice', type=int, default=10)
    mk.add_argument('--stage', help='scratch directory of the recording run (default OUT.stage; removed at the end unless --keep-stage)')
    mk.add_argument('--resume', action='store_true', help='continue an interrupted recording run in the stage directory')
    mk.add_argument('--no-verify', action='store_true', help='skip the replay (building the same archives from the finished pack and comparing)')
    mk.add_argument('--keep-stage', action='store_true')
    mk.add_argument('--force', action='store_true', help='replace an existing pack')
    vf = sub.add_parser('verify', help='check the manifest, component sizes / sha256, zip integrity')
    vf.add_argument('pack')
    inf = sub.add_parser('info', help='what the pack holds')
    inf.add_argument('pack')
    inf.add_argument('--json', action='store_true')
    a = ap.parse_args(argv)
    if a.cmd == 'make':
        return cmd_make(a)
    if a.cmd == 'verify':
        return cmd_verify(a)
    return cmd_info(a)


if __name__ == '__main__':
    sys.exit(main())
