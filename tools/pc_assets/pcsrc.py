"""Access to the PC-version game files on the owner's two ISO images.

ISO9660 -> InstallShield cabinet (data1.hdr + data1..3.cab spread over the
discs) -> the application file group (the `cddata/...` tree plus the exes).

`open_pc_source(cd1, cd2)` returns a `PcSource`; `extract_tree()` writes the
application tree to a work directory (resumable, size+md5 checked) and returns
the inventory used by the manifest and by the converters.
"""

import hashlib
import json
import os
import re
import sys
import time

import iso9660
import ishield


class PcSourceError(Exception):
    pass


class PcSource:
    def __init__(self, isos):
        self.isos = isos
        self.cab = None
        self.app_group = None
        self._open()

    def _open(self):
        hdr = None
        vols = {}
        for iso in self.isos:
            for e in iso.files():
                m = re.fullmatch(r'(?:.*/)?data(\d+)\.(cab|hdr)', e.path.lower())
                if not m or '/' in e.path:
                    continue
                n = int(m.group(1))
                if m.group(2) == 'hdr':
                    hdr = e
                else:
                    vols[n] = e
        if hdr is None or not vols:
            raise PcSourceError('data1.hdr / dataN.cab not found on the given ISO images '
                                '(expected the InstallShield cabinet of the PC release)')
        self.cab = ishield.InstallShieldCab(hdr.open, {n: e.open for n, e in vols.items()})
        # the application group is the one that holds the cddata tree
        best = None
        for gname, first, last in self.cab.groups():
            if best is None or (last - first) > (best[2] - best[1]):
                best = (gname, first, last)
        self.app_group = best[0]
        self.files = [f for f in self.cab.files()
                      if f.valid and f.group == self.app_group]

    def inventory_names(self):
        return [f.path for f in self.files]

    def extract_tree(self, dest, log=print, verify=False):
        """Write every application file to dest/<cab path>; resumable.

        Returns [(path, size, md5hex)] sorted by path.
        """
        os.makedirs(dest, exist_ok=True)
        inv_path = os.path.join(dest, '.inventory.json')
        prev = {}
        if os.path.exists(inv_path):
            try:
                prev = {r[0]: r for r in json.load(open(inv_path))}
            except Exception:
                prev = {}
        rows = []
        t0 = time.time()
        done = 0
        total = sum(f.expanded_size for f in self.files)
        got = 0
        for f in self.files:
            out = os.path.join(dest, f.path)
            want_md5 = f.md5.hex()
            ok = False
            if os.path.exists(out) and os.path.getsize(out) == f.expanded_size:
                p = prev.get(f.path)
                if p and p[1] == f.expanded_size and p[2] == want_md5:
                    ok = True
                    if verify:
                        ok = _md5_file(out) == want_md5
            if not ok:
                os.makedirs(os.path.dirname(out), exist_ok=True)
                tmp = out + '.part'
                with open(tmp, 'wb') as w:
                    for chunk in self.cab.iter_file(f):
                        w.write(chunk)
                os.replace(tmp, out)
            rows.append((f.path, f.expanded_size, want_md5))
            done += 1
            got += f.expanded_size
            if log and done % 500 == 0:
                log('  extracted %d/%d files, %.0f/%.0f MB (%.0f s)' % (
                    done, len(self.files), got / 1e6, total / 1e6, time.time() - t0))
        rows.sort()
        tmp = inv_path + '.tmp'
        with open(tmp, 'w') as w:
            json.dump(rows, w)
        os.replace(tmp, inv_path)
        return rows


def _md5_file(path):
    h = hashlib.md5()
    with open(path, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def open_pc_source(cd1, cd2):
    isos = [iso9660.Iso9660(p) for p in (cd1, cd2) if p]
    return PcSource(isos)
