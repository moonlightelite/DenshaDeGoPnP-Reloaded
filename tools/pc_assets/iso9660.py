"""Minimal pure-Python ISO9660 (+Joliet) reader.

No mounting, no root, no external tools.  Files are exposed as
`IsoEntry` objects that can be opened as seekable, read-only file-like
windows into the image (no copy needed), or extracted to a directory.

Only what the PC-version discs need: mode-1 2048-byte sectors, one extent per
file, directory tree walk, Joliet names (UCS-2BE) preferred over the plain
ISO names (which carry the ";1" version suffix).
"""

import io
import os
import struct

SECTOR = 2048


class _Window(io.RawIOBase):
    """Read-only seekable view of [start, start+size) of an open file."""

    def __init__(self, fobj, start, size):
        self._f = fobj
        self._start = start
        self._size = size
        self._pos = 0

    def readable(self):
        return True

    def seekable(self):
        return True

    def tell(self):
        return self._pos

    def seek(self, off, whence=os.SEEK_SET):
        if whence == os.SEEK_SET:
            p = off
        elif whence == os.SEEK_CUR:
            p = self._pos + off
        else:
            p = self._size + off
        self._pos = max(0, min(p, self._size))
        return self._pos

    def readinto(self, b):
        n = min(len(b), self._size - self._pos)
        if n <= 0:
            return 0
        self._f.seek(self._start + self._pos)
        data = self._f.read(n)
        b[:len(data)] = data
        self._pos += len(data)
        return len(data)

    def close(self):
        # the window does not own the underlying file
        super().close()


class IsoEntry:
    def __init__(self, iso, path, lba, size, is_dir):
        self.iso = iso
        self.path = path          # '/'-joined, no leading slash, no ';1'
        self.lba = lba
        self.size = size
        self.is_dir = is_dir

    def open(self):
        return _Window(self.iso._f, self.lba * SECTOR, self.size)

    def read(self):
        with self.open() as w:
            return w.read()

    def extract_to(self, out_path, chunk=1 << 20):
        os.makedirs(os.path.dirname(out_path) or '.', exist_ok=True)
        tmp = out_path + '.part'
        with open(tmp, 'wb') as out, self.open() as w:
            while True:
                b = w.read(chunk)
                if not b:
                    break
                out.write(b)
        os.replace(tmp, out_path)


class Iso9660:
    def __init__(self, path):
        self.path = path
        self._f = open(path, 'rb')
        self._f.seek(16 * SECTOR)
        self.volume_id = ''
        self.joliet = False
        root = None
        sector = 16
        while True:
            self._f.seek(sector * SECTOR)
            d = self._f.read(SECTOR)
            if len(d) < SECTOR or d[1:6] != b'CD001':
                break
            vtype = d[0]
            if vtype == 255:
                break
            if vtype == 1 and root is None:
                self.volume_id = d[40:72].decode('ascii', 'replace').strip()
                root = d[156:190]
            elif vtype == 2 and d[88:91] in (b'%/@', b'%/C', b'%/E'):
                root = d[156:190]
                self.joliet = True
            sector += 1
        if root is None:
            raise ValueError('%s: no ISO9660 primary volume descriptor' % path)
        self._root = (struct.unpack_from('<I', root, 2)[0],
                      struct.unpack_from('<I', root, 10)[0])
        self._entries = None

    def close(self):
        self._f.close()

    def __enter__(self):
        return self

    def __exit__(self, *a):
        self.close()

    def _read_dir(self, lba, size, prefix, out):
        self._f.seek(lba * SECTOR)
        data = self._f.read(size)
        pos = 0
        while pos < len(data):
            rl = data[pos]
            if rl == 0:                      # padding to the next sector
                pos = (pos // SECTOR + 1) * SECTOR
                continue
            ext = struct.unpack_from('<I', data, pos + 2)[0]
            sz = struct.unpack_from('<I', data, pos + 10)[0]
            flags = data[pos + 25]
            nl = data[pos + 32]
            raw = data[pos + 33:pos + 33 + nl]
            pos += rl
            if raw in (b'\x00', b'\x01'):
                continue
            if self.joliet:
                name = raw.decode('utf-16-be', 'replace')
            else:
                name = raw.decode('ascii', 'replace')
            if ';' in name:
                name = name.split(';')[0]
            if name.endswith('.') and not self.joliet:
                name = name[:-1]
            full = prefix + name
            is_dir = bool(flags & 2)
            out.append(IsoEntry(self, full, ext, sz, is_dir))
            if is_dir:
                self._read_dir(ext, sz, full + '/', out)

    def entries(self):
        if self._entries is None:
            out = []
            self._read_dir(self._root[0], self._root[1], '', out)
            self._entries = out
        return self._entries

    def files(self):
        return [e for e in self.entries() if not e.is_dir]

    def find(self, path):
        """Case-insensitive lookup of a file by its '/'-joined path."""
        want = path.lower()
        for e in self.entries():
            if e.path.lower() == want:
                return e
        return None
