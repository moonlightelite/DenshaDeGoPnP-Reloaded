"""Train/object model packs (cddata/trm, cddata/trm2) and the verdicts for the
Aqualead 3D / texture classes (*.aar, *.atx).

What this module converts
-------------------------
cddata/trm/<Sec>.dat and cddata/trm2/<Sec>.dat (93 each; day / night variants)
are the PS2 train-model packs.  The PC release carries them in the PS2 layout:

    root DAT, 5 entries
      [0] DAT of 50 small TXM textures (the PS2 car textures, 4/8 bpp + CLUT)
      [1],[2] DAT of PDB car records (4 pass slots each; passes 1..3 start with
              the TDB texture-binding table  u8 flags, u8 count, count x
              {u16 txm index, u16 id0, u16 id1})
      [3],[4] the same for the other model types

The ARM 'Plug & Play' build ships the same files with two edits (measured on all
93 + 93 archives of the owner's ARM Data):

  1. entries [1..4]: the u16 TXM index of EVERY texture-binding record of the
     passes 1..3 is zeroed (980 of 980 entries are byte-identical to the PC
     entry once this is done).  The ARM trains are drawn from <Sec>.aar and
     <Sec>TexD/TexN.aar (ALMS + ETC1 atlas), the PS2 texture index is dead;
     zero keeps it valid for the one-entry texture directory below.
  2. entry [0]: the 50-texture TXM directory is replaced by a DAT with ONE
     entry: a 16-byte TXM header (imageMemoryFormat 0, 64 x H, no CLUT)
     followed by 64*H*4 bytes of image data (H = 0x180 .. 0x2e0 depending on the
     archive).  The pixels are NOT derivable from the PC textures (see
     VERDICTS['cddata.trm.e0']); `initLvlTxmTexture` (0x205920, Ghidra and
     Binary Ninja agree) only sets byte +9 of each directory entry to 0x80 and
     `__maptrain` (0x1b2790) passes entry 0 on to `mapPdb`; the clean-room
     loader (train_model.h loadTrainModelArchive) requires exactly ONE entry.

`mode`
  'arm' (default)  edits 1 and 2: entries 1..4 byte-exact; entry 0 a neutral
                   64x64 RGBA placeholder with the ARM framing.
  'pc'             the PC file unchanged (50-texture directory, PS2 indices):
                   self-consistent PS2 layout, but the clean-room loader
                   rejects it.

Pure Python, standard library only.
"""

import struct

CLASSES = {
    'cddata.trm': 'train model packs, day (PS2 PDB car records + texture directory)',
    'cddata.trm2': 'train model packs, night variant',
}

DEFAULT_MODE = 'arm'

# ---------------------------------------------------------------------------
# What does NOT convert, and why (measured on the owner's ARM Data and the PC
# tree; metrics in local/research/pc_assets_mapping_*.md).  The coordinator
# uses these strings in the coverage report; classes listed here are filled
# from the owner's ARM copy (--fallback-arm-data) or reported missing.
# ---------------------------------------------------------------------------
VERDICTS = {
    'ui.atx': ('not derivable: TitleMenu/OptionMenu/Warning/DiaThumb.atx are Plug&Play-specific '
               '2018 art (logo "PLUG&PLAY", Taito 2018 notice, controller drawings, the legal '
               'warning screens): no PC counterpart exists'),
    'aar.model': ('not derivable as a file: the ALMS meshes are the PS2 PDB models re-exported '
                  'under the same names (PDB name = localmod_*.h define; all 5107 YamanoteA / '
                  '2802 OsakaA local models are present) with positions = PS2 / 1.005, but the '
                  'ALMS v10 blocks, material tables, ids and the atlas UVs are authored by the '
                  'ARM tool chain; PC lacks the atlas packing map'),
    'aar.texture': ('not derivable consistently: ETC1/EC1A atlases (4096 planes) of the PS2 '
                    'sectxm textures; the placement of each texture in a plane (needed by the '
                    'ALMS UVs) is not recoverable from the PC data'),
    'aar.section': ('not derivable as a file: per-car-part ALMS from the PS2 PDB car records '
                    '(record i = part i, positions = PS2 / 1.005) plus authored ALOD records'),
    'aar.section_tex': ('not derivable consistently: EC1A atlas = the PS2 car textures at 1:1 '
                        'with a 1 px gutter, packed by an unknown packer; the ALMS UVs refer to it'),
    'aar.bg': ('partly derivable: 15 of 21 BGTexture entries are ETC1 re-encodes of the PS2 sky '
               'TXMs (MAE 1.8 .. 3.1 on 9 of them); kao and the six 32x256 EC1A placards '
               '(BILD/YAMA) have no PC source; BG*.aar meshes are PS2 sky PDBs re-exported'),
    'aar.effect': ('partly derivable: sun/moon/flare textures are ETC1/EC1A re-encodes of the '
                   'PS2 TXMs (MAE 0.4 .. 2.8); the ALMS/ALOD entries are re-authored'),
}

# ---------------------------------------------------------------------------
# DAT container helpers ("DAT\0", count, count x {offset, size}, 16-byte aligned data)
# ---------------------------------------------------------------------------
DAT_MAGIC = b'DAT\x00'


def dat_entries(buf, off=0):
    if buf[off:off + 4] != DAT_MAGIC:
        raise ValueError('not a DAT container')
    n = struct.unpack_from('<I', buf, off + 4)[0]
    if n > 10000 or off + 8 + 8 * n > len(buf):
        raise ValueError('implausible DAT entry count %d' % n)
    return [struct.unpack_from('<II', buf, off + 8 + 8 * i) for i in range(n)]


def dat_build(entries):
    """Rebuild a DAT from a list of entry byte strings (data starts after the
    table, rounded up to 16; entries are laid out back to back)."""
    n = len(entries)
    start = (8 + 8 * n + 15) & ~15
    table = bytearray(DAT_MAGIC + struct.pack('<I', n))
    body = bytearray()
    off = start
    for e in entries:
        table += struct.pack('<II', off, len(e))
        pad = (-len(e)) & 15
        body += e + b'\x00' * pad
        off += len(e) + pad
    table += b'\x00' * (start - len(table))
    return bytes(table + body)


def dat_split(buf):
    return [bytes(buf[o:o + s]) for o, s in dat_entries(buf)]


# ---------------------------------------------------------------------------
# edit 1: zero the TXM index of every texture-binding record
# ---------------------------------------------------------------------------
def zero_bindings(branch):
    """branch: bytes of a root entry (DAT directory of PDB car records).

    For every record, passes 1..3 (pass slots at record+0x08+8*pass:
    {offset,size}), the table at the slot start is  u8 flags, u8 count,
    count x 6-byte records; the first u16 of each record is set to 0.
    Returns (new_bytes, number_of_records_zeroed)."""
    b = bytearray(branch)
    n = struct.unpack_from('<I', b, 4)[0]
    zeroed = 0
    for i in range(n):
        o, s = struct.unpack_from('<II', b, 8 + 8 * i)
        if s < 0x28 or b[o:o + 4] == DAT_MAGIC:
            continue
        for p in range(1, 4):
            so, ss = struct.unpack_from('<II', b, o + 8 + 8 * p)
            if ss < 2 or so + ss > s:
                continue
            cnt = b[o + so + 1]
            if cnt > 64 or cnt > (ss - 2) // 6:
                continue
            for k in range(cnt):
                at = o + so + 2 + 6 * k
                if b[at:at + 2] != b'\x00\x00':
                    zeroed += 1
                b[at:at + 2] = b'\x00\x00'
    return bytes(b), zeroed


# ---------------------------------------------------------------------------
# edit 2: the one-entry texture directory
# ---------------------------------------------------------------------------
def placeholder_directory(width=64, height=64):
    """DAT with one entry: TXM header (RGBA8888, w x h, no CLUT) + mid-grey
    pixels.  The ARM files carry a section-specific 64 x H image here whose
    content is not derivable from the PC textures."""
    hdr = struct.pack('<BBhhHBBhhH', 0x00, 0x00, width, height, 0, 0xff, 0x00, 0, 0, 0)
    pix = bytes((0x80, 0x80, 0x80, 0x80)) * (width * height)
    return dat_build([hdr + pix])


def arm_compat(pc_bytes, directory=None):
    """PC trm/trm2 file bytes -> the ARM-form bytes (see the module doc).

    `directory`: bytes of the replacement entry 0 (default placeholder_directory()).
    Returns (bytes, stats dict)."""
    ents = dat_split(pc_bytes)
    if len(ents) < 2:
        raise ValueError('trm pack with fewer than 2 root entries')
    out = [directory if directory is not None else placeholder_directory()]
    zeroed = 0
    for e in ents[1:]:
        if e[:4] == DAT_MAGIC:
            ne, z = zero_bindings(e)
        else:
            ne, z = e, 0
        out.append(ne)
        zeroed += z
    return dat_build(out), {'bindings_zeroed': zeroed, 'entries': len(ents)}


# ---------------------------------------------------------------------------
# jobs
# ---------------------------------------------------------------------------
def _produce(path, out_rel, mode, ctx):
    data = ctx.pc_read(path)
    info = {}
    if mode == 'arm':
        data, st = arm_compat(data)
        info['note'] = ('ARM form: %d texture indices zeroed, entry 0 = neutral 64x64 '
                        'placeholder (ARM pixels not derivable)' % st['bindings_zeroed'])
    else:
        info['note'] = 'PC (PS2) layout unchanged'
    info['raw_md5'] = __import__('hashlib').md5(data).hexdigest()
    ent = ctx.arm_manifest.get(out_rel)
    if ent is not None and ent.allz and ctx.compress == 'allz':
        import allz
        data = allz.compress(data)
    return data, info


def build_jobs(ctx):
    import functools
    from jobs import Job
    mode = getattr(ctx, 'trm_mode', None) or DEFAULT_MODE
    jobs = []
    for klass, sub in (('cddata.trm', 'trm'), ('cddata.trm2', 'trm2')):
        for real in ctx.pc_list('cddata/' + sub):
            if not real.lower().endswith('.dat'):
                continue
            out_rel = real.lower()
            jobs.append(Job(out_rel, klass, [real],
                            functools.partial(_produce, real, out_rel, mode),
                            exact=False,
                            note='entries 1..4 byte-exact; entry 0 not derivable'))
    return jobs
