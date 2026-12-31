"""cddata/** : the PS2-lineage data files.

The ARM build carries the same files as the PC release under the same
(lower-cased) names; most of them are byte-identical to the PC file once the
ARM's ALLZ wrapper is removed.  So the conversion is: take the PC file, wrap it
in ALLZ the way the ARM tree does (the ARM manifest says which files are
stored compressed), write it under the lower-case ARM name.

Where the PC file's content differs from the ARM one (trm/trm2, a few `*_mem`
banks, the sound banks) the job still converts the PC file but the run reports
it as `converted` (content differs) instead of `identical`/`equivalent`.
"""

import functools
import hashlib


CLASSES = {
    'cddata.2d': '2D sprite/background texture banks (TXM, game2d/lect/end mem+vram DAT)',
    'cddata.3d': 'car and effect models (PDB/TXM DAT)',
    'cddata.common': 'common texture memory, pak, lecture data',
    'cddata.font': 'font textures and the jt22 glyph pak',
    'cddata.imagetop': 'image top placeholders',
    'cddata.mapanim': 'signal animation data',
    'cddata.mapdata': 'route maps and area packs (map.dat, areapacNN.dat)',
    'cddata.mcard': 'memory card icon',
    'cddata.menu': 'menu/title texture memory and backgrounds',
    'cddata.se': 'sound effect bank tables (ARM: merged banks)',
    'cddata.taikou': 'diagram (TList) data',
    'cddata.test': 'test textures',
    'cddata.tref': 'effect reference models',
    'cddata.trm': 'train/object model packs (high)',
    'cddata.trm2': 'train/object model packs (low)',
    'cddata.view': 'view/camera macro tables (vma)',
}

# classes whose PC content is known to differ from the ARM copy are produced by
# other modules (audio banks) or flagged here
_PRODUCED_ELSEWHERE = ('cddata.se', 'cddata.trm', 'cddata.trm2')   # audio_conv / model_conv


# The PC release appended entries to three texture-memory packs (indices of the existing entries are
# unchanged).  The original ARM binary sizes its tables for the ARM entry counts, so the converter drops
# the appended entries (the ARM counts below are plain numbers read from the ARM files).
ARM_ENTRY_COUNT = {
    'cddata/common/com_mem.dat': 106,
    'cddata/menu/menu_mem_fj.dat': 294,
    'cddata/menu/menu_mem_us.dat': 706,
}


def dat_truncate(data, count):
    """Rebuild a DAT container keeping its first `count` entries (same layout rule as the files:
    table of {offset,size} after 'DAT\\0' + count, data 16-byte aligned back to back)."""
    import struct
    if data[:4] != b'DAT\x00':
        return data
    n = struct.unpack_from('<I', data, 4)[0]
    if n <= count:
        return data
    ents = [struct.unpack_from('<II', data, 8 + 8 * i) for i in range(count)]
    start = (8 + 8 * count + 15) & ~15
    table = bytearray(b'DAT\x00' + struct.pack('<I', count))
    body = bytearray()
    off = start
    for o, sz in ents:
        table += struct.pack('<II', off, sz)
        pad = (-sz) & 15
        body += data[o:o + sz] + b'\x00' * pad
        off += sz + pad
    table += b'\x00' * (start - len(table))
    return bytes(table + body)


def _produce(path, ctx):
    data = ctx.pc_read(path)
    note = ''
    if path in ARM_ENTRY_COUNT:
        trimmed = dat_truncate(data, ARM_ENTRY_COUNT[path])
        if trimmed is not data:
            note = 'PC entries appended after index %d dropped (the ARM binary sizes its tables for the ARM count)' % (
                ARM_ENTRY_COUNT[path] - 1)
        data = trimmed
    ent = ctx.arm_manifest.get(path)
    info = {'raw_md5': hashlib.md5(data).hexdigest()}
    if note:
        info['note'] = note
    if ent is not None and ent.allz and ctx.compress == 'allz':
        import allz
        # params=None: the encoder's own rule reproduces the ARM bytes (850 of 854 files); the
        # manifest's header parameters are only hints and are slightly less exact
        data = allz.compress(data)
        info['allz'] = True
    return data, info


def build_jobs(ctx):
    from jobs import Job
    jobs = []
    for path, ent in sorted(ctx.arm_manifest.items()):
        if not ent.klass.startswith('cddata.') or ent.klass in _PRODUCED_ELSEWHERE:
            continue
        if not ctx.pc_has(path):
            continue
        jobs.append(Job(path, ent.klass, [ctx.pc_index[path.lower()]], functools.partial(_produce, path),
                        exact=True))
    return jobs
