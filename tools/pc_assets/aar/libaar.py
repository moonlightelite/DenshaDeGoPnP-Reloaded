"""AAR container (the ARM build's `*.aar` archives = ALAR version 2) reader and writer.

Everything here was measured on the 350 ARM archives and verified by re-emitting every one
bit-exactly (`aar.verify roundtrip`); the reader side agrees with `src/assets/alar.h`
(`loadAlarV2`) and with the original's `ALAarArchiveHandler2` (Ghidra and Binary Ninja read
side by side: `GetName` 0x31b5a0, `GetNameHash` 0x31b38c, `GetRangeCount` 0x31b37c,
`IsSorted` 0x31b460, `IsExists` 0x31b3d8).

File layout (little endian)::

    [ALLZ wrapper]      the section car-texture archives (`*TexD.aar`, `*TexN.aar`, 186 files)
                        are one ALLZ stream around the archive below; all others are plain
    +0x00  'ALAR'
    +0x04  u8  version = 2
    +0x05  u8  archive flags = 0x61 (bit 0 = entries carry a name, bit 5 = "sorted", bit 6)
    +0x06  u16 entry count
    +0x08  u32 low id   = min(id & 0xffffff)
    +0x0c  u32 high id  = max(id & 0xffffff) | (0x80000000 in the six scenery model archives
                          ChuoModel / JoinModel / OsakaModel / TokaidoModel / YamanoteAModel /
                          YamanoteBModel, whose entry flag byte is 0xc0 instead of 0x80)
    +0x10  count x 16-byte descriptor {u32 id, u32 payload offset, u32 stored size,
                                       u32 (entry flag byte << 24) | range count (1)}
    then the entries, in DIRECTORY ORDER (directory order == file order)::
        zero padding, 32 byte name (NUL padded, zero filled), u16 name hash, payload
    The payload offset is  align_up(previous_end + 36, A)  where previous_end is the end of the
    previous payload (the end of the directory for the first entry), A = 4 for `.aod`, 32 for
    `.ams` / `.atx` / `.aig` (so the name field starts at least two bytes after the previous
    payload; two zero bytes are the minimum gap).  All padding is zero; no trailing padding.
    Directory order: sorted by (id & 0xffffff ascending, id >> 24 descending).

name hash = `ALShareList::CalcNameHash` over the name WITHOUT its extension (text up to the last '.'):
    h = (h * 31 + byte) & 0xffff     (0x2266c4: both decompilers agree; extension rule measured)

Entry ids are `(type << 24) | key`: type 0x44 = `.ams` (ALMS model), 0x43 = `.aod` (ALOD object
definition), 0x42 = `.aig`?, 0x40 = `.atx` (ALTX texture), key = a per-archive resource key
(the ARM ELF's token tables index entries by it).

Each stored payload is either the plain resource or an ALLZ stream of it (see `allz.py`):
`.aod` always plain; `.ams` ALLZ except in BG.aar, BG0.aar, BG1.aar and Rain.aar; `.atx` plain
except in BGTexture.aar; `.aig` ALLZ.  `default_wrap()` returns that policy.

Pure Python, standard library only.
"""

import os
import re
import struct
import sys

_HERE = os.path.dirname(os.path.abspath(__file__))
_TOOLS = os.path.dirname(_HERE)
if _TOOLS not in sys.path:
    sys.path.insert(0, _TOOLS)

import allz  # noqa: E402

__all__ = ['AarError', 'AarEntry', 'Aar', 'name_hash', 'entry_align', 'directory_sort_key',
           'default_wrap', 'is_whole_allz_name', 'parse_aar', 'build_aar', 'read_aar_file',
           'ARCHIVE_FLAGS', 'ENTRY_FLAG_DEFAULT', 'ENTRY_FLAG_MODEL', 'HI_FLAG_MODEL']

MAGIC = b'ALAR'
VERSION = 2
ARCHIVE_FLAGS = 0x61            # all 350 ARM archives
ENTRY_FLAG_DEFAULT = 0x80       # descriptor high byte: "has inline name"
ENTRY_FLAG_MODEL = 0xc0         # the six scenery model archives (bit 6 additionally)
HI_FLAG_MODEL = 0x80000000      # set in the high-id word of the same six archives
NAME_FIELD = 32

_ALIGN_BY_EXT = {'ams': 32, 'aod': 4, 'atx': 32, 'aig': 32}
_UNWRAPPED_ARCHIVES_AMS = ('BG.aar', 'BG0.aar', 'BG1.aar', 'Rain.aar')
_MODEL_ARCHIVES = ('ChuoModel.aar', 'JoinModel.aar', 'OsakaModel.aar', 'TokaidoModel.aar',
                   'YamanoteAModel.aar', 'YamanoteBModel.aar')
_WHOLE_ALLZ_RE = re.compile(r'Tex[DN]\.aar$')


class AarError(ValueError):
    pass


def name_hash(name):
    """The u16 name hash stored in front of every payload (name given as str or bytes)."""
    if isinstance(name, str):
        name = name.encode('latin-1')
    stem = name.rsplit(b'.', 1)[0]
    h = 0
    for c in stem:
        h = (h * 31 + c) & 0xffff
    return h


def _ext(name):
    return name.rsplit('.', 1)[-1].lower() if '.' in name else ''


def entry_align(name):
    """Payload alignment of an entry (by name extension)."""
    return _ALIGN_BY_EXT.get(_ext(name), 4)


def directory_sort_key(entry_id):
    """Sort key of the directory: (low 24 bits ascending, type byte descending)."""
    return (entry_id & 0xffffff, -(entry_id >> 24))


def is_whole_allz_name(archive_name):
    """True for the archives the ARM build stores as one ALLZ stream (`*TexD.aar`, `*TexN.aar`)."""
    return bool(_WHOLE_ALLZ_RE.search(os.path.basename(archive_name)))


def default_wrap(archive_name, entry_name):
    """Whether the ARM build stores this entry ALLZ-wrapped (measured policy, see module doc)."""
    ext = _ext(entry_name)
    base = os.path.basename(archive_name)
    if ext == 'aod':
        return False
    if ext == 'ams':
        return base not in _UNWRAPPED_ARCHIVES_AMS
    if ext == 'atx':
        return base == 'BGTexture.aar'
    if ext == 'aig':
        return True
    return False


def is_model_archive(archive_name):
    return os.path.basename(archive_name) in _MODEL_ARCHIVES


class AarEntry:
    """One archive entry.

    id        u32 resource id
    name      entry name (str, <= 31 bytes)
    stored    bytes exactly as stored in the archive (plain resource or ALLZ stream)
    flags     descriptor high byte (0x80, or 0xc0 in the model archives)
    range_count  low 24 bits of the descriptor's last word (1 everywhere)
    """
    __slots__ = ('id', 'name', 'stored', 'flags', 'range_count', '_data')

    def __init__(self, id, name, stored, flags=ENTRY_FLAG_DEFAULT, range_count=1):
        self.id = id
        self.name = name
        self.stored = bytes(stored)
        self.flags = flags
        self.range_count = range_count
        self._data = None

    @classmethod
    def from_data(cls, id, name, data, wrap=False, flags=ENTRY_FLAG_DEFAULT, allz_kwargs=None):
        """Entry from the plain resource bytes; `wrap=True` stores it as an ALLZ stream."""
        data = bytes(data)
        stored = allz.compress(data, **(allz_kwargs or {})) if wrap else data
        e = cls(id, name, stored, flags)
        e._data = data
        return e

    @property
    def is_allz(self):
        return allz.is_allz(self.stored)

    @property
    def data(self):
        """The plain resource bytes (ALLZ unwrapped)."""
        if self._data is None:
            self._data = allz.decompress(self.stored) if self.is_allz else self.stored
        return self._data

    @property
    def type(self):
        return self.id >> 24

    @property
    def key(self):
        return self.id & 0xffffff

    def __repr__(self):
        return 'AarEntry(%08x %r %d bytes%s)' % (self.id, self.name, len(self.stored),
                                                  ' allz' if self.is_allz else '')


class Aar:
    """An archive: ordered entries plus the header fields that are not derivable from them."""

    def __init__(self, entries=None, archive_flags=ARCHIVE_FLAGS, hi_flag=0, whole_allz=False,
                 low_id=None, high_id=None):
        self.entries = list(entries or [])
        self.archive_flags = archive_flags
        self.hi_flag = hi_flag            # bits above the 24 bit key range of the high-id word
        self.whole_allz = whole_allz      # the file is one ALLZ stream around the archive
        self.low_id = low_id              # None = derived from the ids
        self.high_id = high_id

    def find(self, name):
        for e in self.entries:
            if e.name == name:
                return e
        return None

    def by_id(self, id):
        for e in self.entries:
            if e.id == id:
                return e
        return None

    def names(self):
        return [e.name for e in self.entries]

    def sort(self):
        self.entries.sort(key=lambda e: directory_sort_key(e.id))

    def header_ids(self):
        keys = [e.id & 0xffffff for e in self.entries] or [0]
        lo = self.low_id if self.low_id is not None else min(keys)
        hi = self.high_id if self.high_id is not None else (max(keys) | self.hi_flag)
        return lo, hi

    def __len__(self):
        return len(self.entries)


def _align_up(v, a):
    return (v + a - 1) // a * a


def parse_aar(data):
    """Parse an archive file (plain or whole-file ALLZ) into an `Aar`.

    The layout rule (offsets, zero padding) is NOT enforced here: compare `build_aar_plain` with
    the input to check it.  Raises AarError on malformed input."""
    data = bytes(data)
    whole = False
    if allz.is_allz(data):
        data = allz.decompress(data)
        whole = True
    if len(data) < 16 or data[:4] != MAGIC:
        raise AarError('not an ALAR archive')
    ver, flags, count = data[4], data[5], struct.unpack_from('<H', data, 6)[0]
    if ver != VERSION:
        raise AarError('unsupported ALAR version %d' % ver)
    lo, hi = struct.unpack_from('<II', data, 8)
    if 16 + 16 * count > len(data):
        raise AarError('directory exceeds file')
    entries = []
    for i in range(count):
        eid, off, size, rf = struct.unpack_from('<IIII', data, 16 + 16 * i)
        if off + size > len(data):
            raise AarError('entry %d payload exceeds file' % i)
        name = ''
        if rf & 0x80000000:
            if off < 34:
                raise AarError('entry %d: name before file start' % i)
            raw = data[off - 34: off - 2]
            z = raw.find(b'\0')
            name = (raw if z < 0 else raw[:z]).decode('latin-1')
        entries.append(AarEntry(eid, name, data[off:off + size], flags=rf >> 24,
                                range_count=rf & 0xffffff))
    keys = [e.id & 0xffffff for e in entries] or [0]
    a = Aar(entries, archive_flags=flags, hi_flag=hi & 0xff000000,
            whole_allz=whole)
    a.low_id = None if lo == min(keys) else lo
    a.high_id = None if hi == (max(keys) | a.hi_flag) else hi
    return a


def read_aar_file(path):
    with open(path, 'rb') as f:
        return parse_aar(f.read())


def build_aar_plain(aar):
    """The ALAR bytes (without the optional whole-file ALLZ wrapper)."""
    n = len(aar.entries)
    if n > 0xffff:
        raise AarError('too many entries')
    lo, hi = aar.header_ids()
    out = bytearray(MAGIC)
    out += struct.pack('<BBHII', VERSION, aar.archive_flags, n, lo, hi)
    out += bytes(16 * n)                 # directory, patched below
    pos = len(out)
    desc = []
    for e in aar.entries:
        if len(e.name.encode('latin-1')) >= NAME_FIELD:
            raise AarError('entry name too long: %r' % e.name)
        off = _align_up(pos + 36, entry_align(e.name))
        out += bytes(off - 34 - pos)
        nm = e.name.encode('latin-1')
        out += nm + bytes(NAME_FIELD - len(nm))
        out += struct.pack('<H', name_hash(nm))
        out += e.stored
        desc.append((e.id, off, len(e.stored), (e.flags << 24) | e.range_count))
        pos = off + len(e.stored)
    for i, d in enumerate(desc):
        struct.pack_into('<IIII', out, 16 + 16 * i, *d)
    return bytes(out)


def build_aar(aar, allz_kwargs=None):
    """Serialise `aar` (wrapping the file in ALLZ when `aar.whole_allz`)."""
    body = build_aar_plain(aar)
    if aar.whole_allz:
        return allz.compress(body, **(allz_kwargs or {}))
    return body
