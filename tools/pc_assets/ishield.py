"""Pure-Python InstallShield (ISc( ) cabinet reader, major versions 5..13.

Written against the public cabinet layout used by the `unshield` project
(layout of the .hdr / .cab files: common header, cabinet descriptor, file
table, 0x57-byte v6+ file descriptors, per-volume headers, 16-bit-length
raw-deflate chunks, the XOR/rotate obfuscation).  Multi-volume cabinets are
supported: the header (data1.hdr, or data1.cab when there is no .hdr) indexes
every file; the data of a file lives in the volume named by its descriptor and
may continue into the following volumes (split files).

Volumes are supplied by the caller as `{volume_number: opener}` where opener()
returns a seekable binary file-like object, so the cabinets can be read
straight out of the ISO images (see iso9660.py) without copying them.
"""

import hashlib
import struct
import zlib

SIGNATURE = 0x28635349  # 'ISc('

FILE_SPLIT = 0x1
FILE_OBFUSCATED = 0x2
FILE_COMPRESSED = 0x4
FILE_INVALID = 0x8

LINK_NONE, LINK_PREV, LINK_NEXT, LINK_BOTH = 0, 1, 2, 3

MAX_FILE_GROUP_COUNT = 71
MAX_COMPONENT_COUNT = 71


class CabError(Exception):
    pass


class CabFile:
    __slots__ = ('index', 'name', 'directory', 'flags', 'expanded_size',
                 'compressed_size', 'data_offset', 'md5', 'volume',
                 'link_previous', 'link_next', 'link_flags', 'group')

    @property
    def path(self):
        d = self.directory.replace('\\', '/')
        return (d + '/' + self.name) if d else self.name

    @property
    def valid(self):
        return not (self.flags & FILE_INVALID) and self.data_offset != 0


def _u16(b, o):
    return struct.unpack_from('<H', b, o)[0]


def _u32(b, o):
    return struct.unpack_from('<I', b, o)[0]


def _u64(b, o):
    return struct.unpack_from('<Q', b, o)[0]


def _cstr(b, o, encoding='cp932'):
    e = b.index(b'\x00', o)
    return b[o:e].decode(encoding, 'replace')


def _deobfuscate(buf, seed):
    """unshield_deobfuscate: ror8(b ^ 0xd5, 2) - (seed % 0x47), seed runs on."""
    out = bytearray(len(buf))
    for i, b in enumerate(buf):
        x = b ^ 0xd5
        x = ((x >> 2) | (x << 6)) & 0xff
        out[i] = (x - ((seed + i) % 0x47)) & 0xff
    return bytes(out), seed + len(buf)


class InstallShieldCab:
    def __init__(self, header_opener, volume_openers, encoding='cp932', version=None):
        """header_opener: callable -> file-like of data1.hdr (or data1.cab)."""
        with header_opener() as f:
            f.seek(0)
            self.hdr = f.read()
        self.volumes = volume_openers
        self.encoding = encoding
        h = self.hdr
        sig, ver, vinfo, cab_off, cab_size = struct.unpack_from('<5I', h, 0)
        if sig != SIGNATURE:
            raise CabError('not an InstallShield header (signature %08x)' % sig)
        self.common_version = ver
        if version is not None:
            self.major = version
        elif ver >> 24 == 1:
            self.major = (ver >> 12) & 0xf
        elif ver >> 24 in (2, 4):
            self.major = (ver & 0xffff) // 100
        else:
            self.major = 0
        if self.major < 5:
            raise CabError('unsupported InstallShield version %#x' % ver)
        self.cab_off = cab_off
        p = cab_off + 0xc
        self.file_table_offset = _u32(h, p); p += 8
        self.file_table_size = _u32(h, p); p += 4
        p += 4
        self.directory_count = _u32(h, p); p += 4
        p += 8
        self.file_count = _u32(h, p); p += 4
        self.file_table_offset2 = _u32(h, p); p += 4
        p += 0xe
        self.group_offsets = [_u32(h, p + 4 * i) for i in range(MAX_FILE_GROUP_COUNT)]
        n = self.directory_count + self.file_count
        base = cab_off + self.file_table_offset
        self.file_table = [_u32(h, base + 4 * i) for i in range(n)]
        self._files = None
        self._groups = None

    # --- strings -------------------------------------------------------
    def _file_table_string(self, off):
        return _cstr(self.hdr, self.cab_off + self.file_table_offset + off, self.encoding)

    def directories(self):
        return [self._file_table_string(self.file_table[i])
                for i in range(self.directory_count)]

    def groups(self):
        """[(name, first_file, last_file)] of the file groups."""
        if self._groups is None:
            h = self.hdr
            res = []
            for start in self.group_offsets:
                nxt = start
                while nxt:
                    node = self.cab_off + nxt
                    desc = _u32(h, node + 4)
                    nxt = _u32(h, node + 8)
                    p = self.cab_off + desc
                    gname = _cstr(h, _u32(h, p) + self.cab_off, self.encoding)
                    p += 4 + (0x48 if self.major <= 5 else 0x12)
                    first = struct.unpack_from('<i', h, p)[0]
                    last = struct.unpack_from('<i', h, p + 4)[0]
                    res.append((gname, first, last))
            self._groups = res
        return self._groups

    # --- file descriptors ---------------------------------------------
    def _descriptor(self, index):
        h = self.hdr
        d = CabFile()
        d.index = index
        d.link_previous = d.link_next = 0
        d.link_flags = LINK_NONE
        if self.major in (5,):
            p = (self.cab_off + self.file_table_offset +
                 self.file_table[self.directory_count + index])
            d.volume = 1
            name_off = _u32(h, p); p += 4
            dir_idx = _u16(h, p); p += 4
            d.flags = _u16(h, p); p += 2
            d.expanded_size = _u32(h, p); p += 4
            d.compressed_size = _u32(h, p); p += 4
            p += 0x14
            d.data_offset = _u32(h, p); p += 4
            d.md5 = bytes(h[p:p + 16])
        else:
            p = (self.cab_off + self.file_table_offset +
                 self.file_table_offset2 + index * 0x57)
            d.flags = _u16(h, p); p += 2
            d.expanded_size = _u64(h, p); p += 8
            d.compressed_size = _u64(h, p); p += 8
            d.data_offset = _u64(h, p); p += 8
            d.md5 = bytes(h[p:p + 16]); p += 0x10
            p += 0x10
            name_off = _u32(h, p); p += 4
            dir_idx = _u16(h, p); p += 2
            p += 0xc
            d.link_previous = _u32(h, p); p += 4
            d.link_next = _u32(h, p); p += 4
            d.link_flags = h[p]; p += 1
            d.volume = _u16(h, p)
        d.name = self._file_table_string(name_off) if name_off else ''
        dirs = self.directory_count
        d.directory = self._file_table_string(self.file_table[dir_idx]) if dir_idx < dirs else ''
        d.group = ''
        return d

    def files(self):
        if self._files is None:
            files = [self._descriptor(i) for i in range(self.file_count)]
            for gname, first, last in self.groups():
                for i in range(max(first, 0), min(last, self.file_count - 1) + 1):
                    files[i].group = gname
            self._files = files
        return self._files

    # --- data ----------------------------------------------------------
    def _volume_header(self, f):
        f.seek(0)
        common = f.read(20)
        if len(common) != 20 or _u32(common, 0) != SIGNATURE:
            raise CabError('bad volume signature')
        if self.major <= 5:
            v = struct.unpack('<10I', f.read(40))
            return dict(data_offset=v[0], first_file_index=v[2], last_file_index=v[3],
                        first_file_offset=v[4], first_file_size_expanded=v[5],
                        first_file_size_compressed=v[6], last_file_offset=v[7] or 0x7fffffff,
                        last_file_size_expanded=v[8], last_file_size_compressed=v[9])
        v = struct.unpack('<16I', f.read(64))
        return dict(data_offset=v[0], first_file_index=v[2], last_file_index=v[3],
                    first_file_offset=v[4] | (v[5] << 32),
                    first_file_size_expanded=v[6] | (v[7] << 32),
                    first_file_size_compressed=v[8] | (v[9] << 32),
                    last_file_offset=v[10] | (v[11] << 32),
                    last_file_size_expanded=v[12] | (v[13] << 32),
                    last_file_size_compressed=v[14] | (v[15] << 32))

    class _Reader:
        def __init__(self, cab, fd):
            self.cab = cab
            self.fd = fd
            self.vol = None
            self.f = None
            self.left = 0
            self.seed = 0
            self.open_volume(fd.volume)

        def open_volume(self, vol):
            if self.f is not None:
                self.f.close()
            opener = self.cab.volumes.get(vol)
            if opener is None:
                raise CabError('volume %d of the cabinet is not available' % vol)
            self.f = opener()
            vh = self.cab._volume_header(self.f)
            fd = self.fd
            if fd.flags & FILE_SPLIT:
                if fd.index == vh['last_file_index'] and vh['last_file_offset'] != 0x7fffffff:
                    off = vh['last_file_offset']
                    exp = vh['last_file_size_expanded']
                    comp = vh['last_file_size_compressed']
                elif fd.index == vh['first_file_index']:
                    off = vh['first_file_offset']
                    exp = vh['first_file_size_expanded']
                    comp = vh['first_file_size_compressed']
                else:
                    raise CabError('file %d is not in volume %d' % (fd.index, vol))
            else:
                off, exp, comp = fd.data_offset, fd.expanded_size, fd.compressed_size
            self.left = comp if fd.flags & FILE_COMPRESSED else exp
            self.f.seek(off)
            self.vol = vol

        def read(self, size):
            out = []
            need = size
            while True:
                n = min(need, self.left)
                if n == 0:
                    raise CabError('unexpected end of volume data')
                b = self.f.read(n)
                if len(b) != n:
                    raise CabError('short read from volume %d' % self.vol)
                out.append(b)
                need -= n
                self.left -= n
                if need == 0:
                    break
                self.open_volume(self.vol + 1)
            data = b''.join(out)
            if self.fd.flags & FILE_OBFUSCATED:
                data, self.seed = _deobfuscate(data, self.seed)
            return data

        def close(self):
            if self.f is not None:
                self.f.close()
                self.f = None

    def iter_file(self, cf, block=1 << 16):
        """Yield the expanded content of `cf` in chunks (md5 verified at the end)."""
        if not cf.valid:
            raise CabError('file %d (%s) is marked invalid' % (cf.index, cf.name))
        if cf.link_flags & LINK_PREV:
            yield from self.iter_file(self.files()[cf.link_previous], block)
            return
        rd = self._Reader(self, cf)
        md5 = hashlib.md5()
        total = 0
        try:
            if cf.flags & FILE_COMPRESSED:
                left = cf.compressed_size
                while left > 0:
                    n = _u16(rd.read(2), 0)
                    if n == 0:
                        raise CabError('zero chunk length in %s' % cf.path)
                    comp = rd.read(n)
                    d = zlib.decompressobj(-15)
                    out = d.decompress(comp) + d.flush()
                    md5.update(out)
                    total += len(out)
                    yield out
                    left -= 2 + n
            else:
                left = cf.expanded_size
                while left > 0:
                    n = min(left, block)
                    out = rd.read(n)
                    md5.update(out)
                    total += n
                    yield out
                    left -= n
        finally:
            rd.close()
        if total != cf.expanded_size:
            raise CabError('%s: expanded %d bytes, expected %d' % (cf.path, total, cf.expanded_size))
        if cf.md5 != b'\x00' * 16 and md5.digest() != cf.md5:
            raise CabError('%s: md5 mismatch' % cf.path)

    def read_file(self, cf):
        return b''.join(self.iter_file(cf))
